#include "ToneDetector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numeric>

namespace ToneDetector {

static constexpr int SIZE = 512, HOP = 160;              // Of the spectra: 32 ms, one every 10 ms
static constexpr int LOW = 18, HIGH = 160;               // Their bins from 560 Hz, above the engine and the water, to 5 kHz
static constexpr int BINS = HIGH - LOW, LINES = 25;      // How many bins the overtones fill, at least
static constexpr int BEFORE = 45, HALF = 28, SETTLE = 3; // The sound before it, and the two halves of the tone: spectra

static void fft(std::vector<std::complex<double>> &a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; i++) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const auto step = std::polar(1., -2 * M_PI / double(len));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w = 1;
            for (size_t k = 0; k < len / 2; k++, w *= step) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}

std::vector<Tone> find(const std::vector<float> &samples) {
    const int count = int(samples.size()) < SIZE ? 0 : (int(samples.size()) - SIZE) / HOP + 1;
    if (count < BEFORE + SETTLE + 2 * HALF + 1) return {};

    // Loudness in dB, and its sums over time for the means
    std::vector<std::array<double, BINS>> level(count), sum(count + 1);
    sum[0].fill(0);
    std::vector<std::complex<double>> spectrum(SIZE);
    for (int t = 0; t < count; t++) {
        for (int i = 0; i < SIZE; i++)
            spectrum[i] = samples[t * HOP + i] * (0.5 - 0.5 * std::cos(2 * M_PI * i / SIZE));
        fft(spectrum);
        for (int b = 0; b < BINS; b++) {
            level[t][b] = 10 * std::log10(std::norm(spectrum[LOW + b]) + 1e-7);
            sum[t + 1][b] = sum[t][b] + level[t][b];
        }
    }
    auto mean = [&](int from, int n, int b) { return (sum[from + n][b] - sum[from][b]) / n; };

    // How far the strongest bins rise over what was before, in both halves of the tone, less how much they change
    std::vector<double> score(count, 0);
    std::array<double, BINS> rise{};
    auto riseAt = [&](int t) {
        double change = 0;
        for (int b = 0; b < BINS; b++) {
            const double one = mean(t + SETTLE, HALF, b), two = mean(t + SETTLE + HALF, HALF, b);
            rise[b] = std::min(one, two) - mean(t - BEFORE, BEFORE - 5, b);
            change += std::abs(one - two) / BINS;
        }
        return change;
    };
    const int last = count - SETTLE - 2 * HALF;
    for (int t = BEFORE; t < last; t++) {
        const double change = riseAt(t);
        std::nth_element(rise.begin(), rise.begin() + LINES, rise.end(), std::greater<>());
        score[t] = std::accumulate(rise.begin(), rise.begin() + LINES, 0.) / LINES - change;
    }

    std::vector<int> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return score[a] > score[b]; });
    std::vector<int> peaks;
    for (int t: order) {
        if (score[t] < MIN_SCORE) break;
        if (std::all_of(peaks.begin(), peaks.end(), [t](int p) { return std::abs(p - t) >= 150; })) peaks.push_back(t);
    }

    std::vector<Tone> tones;
    for (int p: peaks) {
        // It begins where its own bins rise most steeply
        riseAt(p);
        std::array<int, BINS> bins{};
        std::iota(bins.begin(), bins.end(), 0);
        std::nth_element(bins.begin(), bins.begin() + LINES, bins.end(), [&](int a, int b) { return rise[a] > rise[b]; });
        int at = p;
        double steepest = -1e9;
        for (int t = std::max(5, p - 30); t < std::min(count - 5, p + 30); t++) {
            double step = 0;
            for (int i = 0; i < LINES; i++) step += mean(t, 5, bins[i]) - mean(t - 5, 5, bins[i]);
            if (step > steepest) {
                steepest = step;
                at = t;
            }
        }
        tones.push_back({(at * HOP + SIZE / 2.) / RATE, score[p]});
    }
    std::sort(tones.begin(), tones.end(), [](const Tone &a, const Tone &b) { return a.atSec < b.atSec; });
    return tones;
}

}
