#include "GyroSync.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace GyroSync {

static constexpr double STEP = GyroTrack::STEP_SEC;
static constexpr float NONE = std::numeric_limits<float>::quiet_NaN();
static constexpr int COARSE = 5;               // Steps between the samples of the first, wide search
static constexpr double FINE_SEC = 3;          // The pieces are looked for this far from where the wide search puts them
static constexpr int64_t MAX_GAP_MS = 3000;    // Longer gaps in the heading are not bridged
static constexpr double MAX_DRIFT = 50e-6;     // No camera's clock is further off its rate

// The mean over 1.1 s, twice. The same for both sides, so it does not shift one against the other. NaN where any is.
static std::vector<float> smooth(std::vector<float> v) {
    constexpr int HALF = 5;
    const int n = int(v.size());
    for (int pass = 0; pass < 2; pass++) {
        std::vector<float> out(v.size(), NONE);
        double sum = 0;
        int missing = 0;
        for (int i = 0; i < n; i++) {
            if (std::isnan(v[i])) missing++; else sum += v[i];
            if (const int gone = i - 2 * HALF - 1; gone >= 0) {
                if (std::isnan(v[gone])) missing--; else sum -= v[gone];
            }
            if (i >= 2 * HALF && missing == 0) out[i - HALF] = float(sum / (2 * HALF + 1));
        }
        v = std::move(out);
    }
    return v;
}

// The boat's rate of turn from the compass: n samples from fromMs, one every STEP
static std::vector<float> compassRate(const std::vector<InstrumentInput> &instruments, int64_t fromMs, int n) {
    constexpr int64_t STEP_MS = int64_t(STEP * 1000);
    std::vector<double> heading(n, NONE);
    auto it = std::lower_bound(instruments.begin(), instruments.end(), fromMs - MAX_GAP_MS,
                               [](const InstrumentInput &ii, int64_t ms) { return int64_t(ii.utc.getUnixTimeMs()) < ms; });
    bool have = false;
    int64_t prevMs = 0;
    double prev = 0;   // Not wrapped at 360
    for (; it != instruments.end(); ++it) {
        const auto utc = int64_t(it->utc.getUnixTimeMs());
        if (utc > fromMs + n * STEP_MS + MAX_GAP_MS) break;
        if (!it->mag.isValid(uint64_t(utc)) || (have && utc <= prevMs)) continue;
        double h = it->mag.getDegrees();
        if (have) h = prev + std::remainder(h - prev, 360.);
        if (have && utc - prevMs <= MAX_GAP_MS) {
            for (int64_t i = std::max<int64_t>(0, (prevMs - fromMs + STEP_MS - 1) / STEP_MS); i < n; i++) {
                const int64_t t = fromMs + i * STEP_MS;
                if (t > utc) break;
                if (t >= prevMs) heading[i] = prev + (h - prev) * double(t - prevMs) / double(utc - prevMs);
            }
        }
        have = true;
        prevMs = utc;
        prev = h;
    }
    std::vector<float> rate(n, NONE);
    for (int i = 1; i + 1 < n; i++) rate[i] = float((heading[i + 1] - heading[i - 1]) / (2 * STEP));
    return smooth(std::move(rate));
}

// The correlation of count samples, NaN when too many are missing or nothing turns
static double correlation(const float *a, const float *b, int count, int step) {
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    int n = 0;
    for (int i = 0; i < count; i += step) {
        const double x = a[i], y = b[i];
        if (std::isnan(x) || std::isnan(y)) continue;
        sa += x; sb += y; saa += x * x; sbb += y * y; sab += x * y;
        n++;
    }
    if (n * step < count * 0.8) return NONE;
    const double va = saa - sa * sa / n, vb = sbb - sb * sb / n;
    return va > 1e-9 && vb > 1e-9 ? (sab - sa * sb / n) / std::sqrt(va * vb) : NONE;
}

static double median(std::vector<double> v) {
    std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
    return v[v.size() / 2];
}

// "Zero" below is the instrument UTC, in seconds, at which the camera's clock was zero: one number for a recording
struct Piece {
    double cameraSec, zeroSec;
};

Result match(const std::vector<GyroTrack> &clips, const std::vector<InstrumentInput> &instruments) {
    Result result;
    result.offsetMs.resize(clips.size());

    std::vector<std::vector<float>> camera, boat;
    std::map<std::string, std::vector<size_t>> recordings;
    constexpr int MARGIN = int(MAX_OFFSET_SEC / STEP);
    // boat[c][MARGIN + i] is at camera[c][i] if the camera's UTC is right
    auto utcMs = [&](size_t c) { return clips[c].startUtcMs + std::llround((clips[c].t0Sec - clips[c].firstFrameSec) * 1000); };
    for (size_t c = 0; c < clips.size(); c++) {
        camera.push_back(smooth(clips[c].turnRate));
        boat.push_back(compassRate(instruments, utcMs(c) - MAX_OFFSET_SEC * 1000, int(camera[c].size()) + 2 * MARGIN));
        recordings[clips[c].recording].push_back(c);
    }

    std::vector<double> distances;
    for (const auto &[name, members]: recordings) {
        // Each clip whole, far and wide. The one that stands out best tells where the pieces are to be looked for.
        double best = 0, zeroSec = 0;
        for (size_t c: members) {
            const int n = int(camera[c].size());
            std::vector<double> r;
            for (int lag = 0; lag <= 2 * MARGIN; lag += COARSE)
                r.push_back(correlation(camera[c].data(), boat[c].data() + lag, n, COARSE));
            int top = -1;
            for (int i = 0; i < int(r.size()); i++) {
                if (!std::isnan(r[i]) && (top < 0 || r[i] > r[top])) top = i;
            }
            if (top < 0 || r[top] < 0.5) continue;
            double second = 0;
            for (int i = 0; i < int(r.size()); i++) {
                if (std::abs(i - top) * COARSE * STEP > 10 && r[i] > second) second = r[i];
            }
            if (r[top] - second < 0.15 || r[top] - second < best) continue;
            best = r[top] - second;
            zeroSec = double(utcMs(c)) / 1000 + (top * COARSE - MARGIN) * STEP - clips[c].t0Sec;
        }
        if (best == 0) continue;

        std::vector<Piece> pieces;
        for (size_t c: members) {
            constexpr int LENGTH = int(WINDOW_SEC / STEP), REACH = int(FINE_SEC / STEP);
            const int n = int(camera[c].size());
            const int lag0 = MARGIN + int(std::lround((zeroSec + clips[c].t0Sec - double(utcMs(c)) / 1000) / STEP));
            if (lag0 < REACH || lag0 + REACH > 2 * MARGIN) continue;
            for (int from = 0; from + LENGTH <= n; from += LENGTH) {
                std::vector<double> r;
                for (int d = -REACH; d <= REACH; d++)
                    r.push_back(correlation(&camera[c][from], &boat[c][from + lag0 + d], LENGTH, 1));
                if (std::any_of(r.begin(), r.end(), [](double x) { return std::isnan(x); })) continue;
                const auto top = int(std::max_element(r.begin(), r.end()) - r.begin());
                if (r[top] < MIN_CORRELATION || top == 0 || top == 2 * REACH) continue;
                // Between the samples: the top of the parabola through the three
                const double bend = r[top - 1] - 2 * r[top] + r[top + 1];
                const double peak = top + (bend < 0 ? 0.5 * (r[top - 1] - r[top + 1]) / bend : 0);
                const double lagSec = (lag0 - REACH + peak - MARGIN) * STEP;
                pieces.push_back({clips[c].t0Sec + (from + LENGTH / 2) * STEP,
                                  double(utcMs(c)) / 1000 + lagSec - clips[c].t0Sec});
            }
        }
        if (pieces.empty()) continue;

        // The camera's clock is a little fast or slow: a line through the pieces, not led astray by a few bad ones
        // (Theil-Sen). A few pieces close together can't tell.
        std::vector<double> times, slopes;
        for (const auto &p: pieces) times.push_back(p.cameraSec);
        const double mid = median(times);
        double drift = 0;
        if (pieces.size() >= 10 && pieces.back().cameraSec - pieces.front().cameraSec > 1800) {
            for (size_t i = 0; i < pieces.size(); i++) {
                for (size_t j = i + 1; j < pieces.size(); j++) {
                    slopes.push_back((pieces[j].zeroSec - pieces[i].zeroSec) / (pieces[j].cameraSec - pieces[i].cameraSec));
                }
            }
            drift = std::clamp(median(slopes), -MAX_DRIFT, MAX_DRIFT);
        }
        std::vector<double> zeros, off;
        for (const auto &p: pieces) zeros.push_back(p.zeroSec - drift * (p.cameraSec - mid));
        const double zero = median(zeros);
        for (double z: zeros) off.push_back(std::abs(z - zero));
        if (median(off) > 0.25) continue;   // They don't agree: chance matches

        for (size_t c: members) {
            const double clipMid = clips[c].t0Sec + double(clips[c].turnRate.size()) * STEP / 2;
            const double utcSec = zero + drift * (clipMid - mid) + clips[c].firstFrameSec;
            result.offsetMs[c] = std::llround(utcSec * 1000 - double(clips[c].startUtcMs));
        }
        result.pieces += int(pieces.size());
        distances.insert(distances.end(), off.begin(), off.end());
    }
    if (!distances.empty()) result.spreadSec = median(distances);
    return result;
}

}
