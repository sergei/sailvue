#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <QDateTime>
#include <QTimeZone>
#include "CurrentField.h"

static constexpr int PARAM_U = 49;
static constexpr int PARAM_V = 50;
// How far outside its steps the field is still used, and the longest gap between steps it spans
static constexpr int64_t TIME_TOLERANCE_MS = 3600 * 1000;

namespace {
    uint32_t u2(const uint8_t *b) { return (uint32_t(b[0]) << 8) | b[1]; }
    uint32_t u3(const uint8_t *b) { return (uint32_t(b[0]) << 16) | (uint32_t(b[1]) << 8) | b[2]; }
    // GRIB1 signed numbers: the top bit is the sign, the rest the magnitude
    int32_t s2(const uint8_t *b) { auto v = int32_t(u2(b)); return v & 0x8000 ? -(v & 0x7fff) : v; }
    int32_t s3(const uint8_t *b) { auto v = int32_t(u3(b)); return v & 0x800000 ? -(v & 0x7fffff) : v; }

    // IBM System/360 single precision float
    double ibmFloat(const uint8_t *b) {
        int sign = b[0] & 0x80 ? -1 : 1;
        int exp = (b[0] & 0x7f) - 64;
        double mant = double(u3(b + 1)) / double(1 << 24);
        return sign * mant * std::pow(16.0, exp);
    }

    // Forecast offset in ms of n time units
    bool unitMs(int unit, int64_t &ms) {
        switch (unit) {
            case 0: ms = 60000; return true;          // Minute
            case 1: ms = 3600000; return true;        // Hour
            case 2: ms = 86400000; return true;       // Day
            case 10: ms = 3 * 3600000; return true;   // 3 hours
            case 11: ms = 6 * 3600000; return true;
            case 12: ms = 12 * 3600000; return true;
            case 254: ms = 1000; return true;         // Second
            default: return false;
        }
    }
}

bool Grib1::read(const std::filesystem::path &path, std::vector<Grib1Message> &messages, std::string &error,
                 bool withValues, int64_t valuesFromUtcMs, int64_t valuesToUtcMs) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "Cannot open " + path.string();
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return parse(ss.str(), messages, error, withValues, valuesFromUtcMs, valuesToUtcMs);
}

bool Grib1::parse(const std::string &bytes, std::vector<Grib1Message> &messages, std::string &error,
                  bool withValues, int64_t valuesFromUtcMs, int64_t valuesToUtcMs) {
    const auto *data = reinterpret_cast<const uint8_t *>(bytes.data());
    const size_t size = bytes.size();
    size_t pos = 0;
    while (pos + 8 <= size) {
        if (bytes.compare(pos, 4, "GRIB") != 0) {
            // Padding between messages: look for the next one
            size_t next = bytes.find("GRIB", pos + 1);
            if (next == std::string::npos) break;
            pos = next;
            continue;
        }
        const uint8_t *m = data + pos;
        size_t total = u3(m + 4);
        if (m[7] != 1) {
            error = "Not GRIB edition 1";
            return false;
        }
        if (total < 8 + 28) {
            error = "Bad GRIB message";
            return false;
        }
        if (pos + total > size) {
            // An interrupted download: the complete messages before it are good
            error = "Truncated GRIB message";
            if (messages.empty()) return false;
            break;
        }
        const uint8_t *end = m + total;
        Grib1Message msg;
        msg.offset = pos;
        msg.length = total;

        // Product definition
        const uint8_t *pds = m + 8;
        size_t pdsLen = u3(pds);
        if (pdsLen < 28 || pds + pdsLen > end) {
            error = "Bad GRIB product section";
            return false;
        }
        const int flags = pds[7];
        msg.param = pds[8];
        int century = pds[24];
        int year = (century - 1) * 100 + pds[12];
        QDateTime ref(QDate(year, pds[13], pds[14]), QTime(pds[15], pds[16]), QTimeZone::UTC);
        int64_t unit;
        if (!ref.isValid() || !unitMs(pds[17], unit)) {
            error = "Unsupported GRIB time";
            return false;
        }
        int64_t offset;
        switch (pds[20]) {
            case 1: offset = 0; break;
            case 10: offset = int64_t(u2(pds + 18)); break;
            case 2: case 3: case 4: case 5: offset = pds[19]; break;   // End of the period
            default: offset = pds[18]; break;
        }
        msg.validUtcMs = ref.toMSecsSinceEpoch() + offset * unit;
        const int decimalScale = s2(pds + 26);

        // Grid
        const uint8_t *p = pds + pdsLen;
        if (!(flags & 0x80)) {
            error = "GRIB message without a grid section";
            return false;
        }
        size_t gdsLen = u3(p);
        if (gdsLen < 28 || p + gdsLen > end || p[5] != 0) {
            error = "Only regular lat/lon GRIB grids are supported";
            return false;
        }
        msg.ni = int(u2(p + 6));
        msg.nj = int(u2(p + 8));
        msg.lat1 = s3(p + 10) / 1000.0;
        msg.lon1 = s3(p + 13) / 1000.0;
        msg.lat2 = s3(p + 17) / 1000.0;
        msg.lon2 = s3(p + 20) / 1000.0;
        const int scan = p[27];
        if ((scan & 0x80) || (scan & 0x20)) {
            error = "Unsupported GRIB scanning mode";
            return false;
        }
        msg.northToSouth = !(scan & 0x40);
        uint32_t di = u2(p + 23), dj = u2(p + 25);
        msg.di = di != 0xffff && di != 0 ? di / 1000.0 : std::abs(msg.lon2 - msg.lon1) / std::max(1, msg.ni - 1);
        msg.dj = dj != 0xffff && dj != 0 ? dj / 1000.0 : std::abs(msg.lat2 - msg.lat1) / std::max(1, msg.nj - 1);
        // The steps in thousandths of a degree are rounded: the corners are exact
        if (msg.ni > 1) msg.di = std::abs(msg.lon2 - msg.lon1) / (msg.ni - 1);
        if (msg.nj > 1) msg.dj = std::abs(msg.lat2 - msg.lat1) / (msg.nj - 1);
        p += gdsLen;

        // Bitmap
        const uint8_t *bitmap = nullptr;
        if (flags & 0x40) {
            size_t bmsLen = u3(p);
            if (bmsLen < 6 || p + bmsLen > end || u2(p + 4) != 0) {
                error = "Unsupported GRIB bitmap";
                return false;
            }
            bitmap = p + 6;
            if (size_t(msg.ni) * msg.nj > (bmsLen - 6) * 8) {
                error = "GRIB bitmap too short";
                return false;
            }
            p += bmsLen;
        }

        // Data
        size_t bdsLen = u3(p);
        if (bdsLen < 11 || p + bdsLen > end) {
            error = "Bad GRIB data section";
            return false;
        }
        if (p[3] & 0xc0) {
            error = "Only simple packing of GRIB grid values is supported";
            return false;
        }
        if (withValues && msg.validUtcMs >= valuesFromUtcMs && msg.validUtcMs <= valuesToUtcMs) {
            const int binaryScale = s2(p + 4);
            const double ref0 = ibmFloat(p + 6);
            const int nBits = p[10];
            const uint8_t *packed = p + 11;
            const size_t packedBits = (bdsLen - 11) * 8;
            const double bScale = std::ldexp(1.0, binaryScale);
            const double dScale = std::pow(10.0, -decimalScale);
            const size_t n = size_t(msg.ni) * msg.nj;
            msg.values.assign(n, NAN);
            size_t k = 0;   // Packed values used
            for (size_t i = 0; i < n; i++) {
                if (bitmap && !(bitmap[i >> 3] & (0x80 >> (i & 7)))) continue;
                uint64_t x = 0;
                if (nBits > 0) {
                    size_t bit = k * nBits;
                    if (bit + nBits > packedBits) {
                        error = "GRIB data shorter than its grid";
                        return false;
                    }
                    for (int b = 0; b < nBits; b++, bit++) {
                        x = (x << 1) | ((packed[bit >> 3] >> (7 - (bit & 7))) & 1);
                    }
                }
                k++;
                msg.values[i] = float((ref0 + double(x) * bScale) * dScale);
            }
        }
        messages.push_back(std::move(msg));
        pos += total;
    }
    if (messages.empty()) {
        error = "No GRIB messages";
        return false;
    }
    return true;
}

void CurrentField::add(const std::vector<Grib1Message> &messages, double latS, double latN, double lonW, double lonE,
                       int64_t fromUtcMs, int64_t toUtcMs) {
    // u and v by time
    std::map<int64_t, std::pair<const Grib1Message *, const Grib1Message *>> byTime;
    for (const auto &m: messages) {
        if (m.values.empty()) continue;
        if (m.param == PARAM_U) byTime[m.validUtcMs].first = &m;
        if (m.param == PARAM_V) byTime[m.validUtcMs].second = &m;
    }
    std::vector<std::pair<int64_t, std::pair<const Grib1Message *, const Grib1Message *>>> pairs;
    for (const auto &[t, uv]: byTime) {
        if (uv.first && uv.second) pairs.emplace_back(t, uv);
    }
    if (pairs.empty()) return;

    // The steps in the window, and the one before and after it
    size_t first = 0, last = pairs.size() - 1;
    for (size_t i = 0; i < pairs.size(); i++) {
        if (pairs[i].first <= fromUtcMs) first = i;
    }
    for (size_t i = pairs.size(); i-- > 0;) {
        if (pairs[i].first >= toUtcMs) last = i;
    }
    if (last < first) return;

    const Grib1Message &g = *pairs[first].second.first;
    const double rowLat0 = g.lat1;   // Latitude of row 0
    const double rowDir = g.northToSouth ? -1 : 1;
    auto colOf = [&](double lon) { return (lon - g.lon1) / g.di; };
    auto rowOf = [&](double lat) { return (lat - rowLat0) / (rowDir * g.dj); };
    // The area, one cell wider each side, within the grid
    int c0 = std::clamp(int(std::floor(colOf(lonW))) - 1, 0, g.ni - 1);
    int c1 = std::clamp(int(std::ceil(colOf(lonE))) + 1, 0, g.ni - 1);
    double rS = rowOf(latS), rN = rowOf(latN);
    int r0 = std::clamp(int(std::floor(std::min(rS, rN))) - 1, 0, g.nj - 1);
    int r1 = std::clamp(int(std::ceil(std::max(rS, rN))) + 1, 0, g.nj - 1);
    if (c1 <= c0 || r1 <= r0) return;

    const int nLon = c1 - c0 + 1, nLat = r1 - r0 + 1;
    const double lonW0 = g.lon1 + c0 * g.di;
    // Our rows run from south to north
    const int southRow = g.northToSouth ? r1 : r0;
    const double latS0 = rowLat0 + southRow * rowDir * g.dj;
    if (m_steps.empty()) {
        m_latS = latS0; m_lonW = lonW0; m_dLat = g.dj; m_dLon = g.di; m_nLat = nLat; m_nLon = nLon;
    } else if (std::abs(m_latS - latS0) > 1e-9 || std::abs(m_lonW - lonW0) > 1e-9 || m_nLat != nLat ||
               m_nLon != nLon) {
        return;   // Another grid: not mixed in
    }

    for (size_t i = first; i <= last; i++) {
        const auto *mu = pairs[i].second.first, *mv = pairs[i].second.second;
        if (mu->ni != g.ni || mu->nj != g.nj || mv->ni != g.ni || mv->nj != g.nj) continue;
        Step s;
        s.utcMs = pairs[i].first;
        s.u.resize(size_t(nLat) * nLon);
        s.v.resize(size_t(nLat) * nLon);
        for (int r = 0; r < nLat; r++) {
            int srcRow = g.northToSouth ? r1 - r : r0 + r;
            for (int c = 0; c < nLon; c++) {
                size_t src = size_t(srcRow) * g.ni + c0 + c;
                s.u[size_t(r) * nLon + c] = mu->values[src];
                s.v[size_t(r) * nLon + c] = mv->values[src];
            }
        }
        auto it = std::lower_bound(m_steps.begin(), m_steps.end(), s.utcMs,
                                   [](const Step &a, int64_t t) { return a.utcMs < t; });
        if (it != m_steps.end() && it->utcMs == s.utcMs) {
            *it = std::move(s);
        } else {
            m_steps.insert(it, std::move(s));
        }
    }
}

void CurrentField::addStep(int64_t utcMs, double latS, double lonW, double dLat, double dLon, int nLat, int nLon,
                           const std::vector<float> &u, const std::vector<float> &v) {
    if (m_steps.empty()) {
        m_latS = latS; m_lonW = lonW; m_dLat = dLat; m_dLon = dLon; m_nLat = nLat; m_nLon = nLon;
    }
    Step s{utcMs, u, v};
    auto it = std::lower_bound(m_steps.begin(), m_steps.end(), utcMs,
                               [](const Step &a, int64_t t) { return a.utcMs < t; });
    m_steps.insert(it, std::move(s));
}

bool CurrentField::covers(int64_t fromUtcMs, int64_t toUtcMs) const {
    if (m_steps.empty() || firstUtcMs() > fromUtcMs || lastUtcMs() < toUtcMs) return false;
    for (size_t i = 1; i < m_steps.size(); i++) {
        if (m_steps[i].utcMs > fromUtcMs && m_steps[i - 1].utcMs < toUtcMs &&
            m_steps[i].utcMs - m_steps[i - 1].utcMs > TIME_TOLERANCE_MS)
            return false;
    }
    return true;
}

void CurrentField::shiftTime(int64_t deltaMs) {
    for (auto &s: m_steps) s.utcMs += deltaMs;
}

CurrentField::Velocity CurrentField::sample(const Step &s, double lat, double lon) const {
    double x = (lon - m_lonW) / m_dLon, y = (lat - m_latS) / m_dLat;
    // A point on the edge stays in, whatever the rounding
    const double eps = 1e-6;
    if (x < -eps || y < -eps || x > m_nLon - 1 + eps || y > m_nLat - 1 + eps) return {};
    x = std::clamp(x, 0.0, double(m_nLon - 1));
    y = std::clamp(y, 0.0, double(m_nLat - 1));
    int c = std::min(int(x), m_nLon - 2), r = std::min(int(y), m_nLat - 2);
    if (c < 0 || r < 0) return {};
    double fx = x - c, fy = y - r;
    size_t i00 = size_t(r) * m_nLon + c, i01 = i00 + 1, i10 = i00 + m_nLon, i11 = i10 + 1;
    auto lerp2 = [&](const std::vector<float> &a) {
        return (a[i00] * (1 - fx) + a[i01] * fx) * (1 - fy) + (a[i10] * (1 - fx) + a[i11] * fx) * fy;
    };
    double u = lerp2(s.u), v = lerp2(s.v);
    // A NaN corner (land) makes the point invalid
    if (std::isnan(u) || std::isnan(v)) return {};
    return {u, v, true};
}

CurrentField::Velocity CurrentField::at(double lat, double lon, int64_t utcMs) const {
    if (m_steps.empty()) return {};
    if (utcMs <= m_steps.front().utcMs) {
        return m_steps.front().utcMs - utcMs <= TIME_TOLERANCE_MS ? sample(m_steps.front(), lat, lon) : Velocity{};
    }
    if (utcMs >= m_steps.back().utcMs) {
        return utcMs - m_steps.back().utcMs <= TIME_TOLERANCE_MS ? sample(m_steps.back(), lat, lon) : Velocity{};
    }
    auto it = std::upper_bound(m_steps.begin(), m_steps.end(), utcMs,
                               [](int64_t t, const Step &s) { return t < s.utcMs; });
    const Step &b = *it, &a = *(it - 1);
    if (b.utcMs - a.utcMs > TIME_TOLERANCE_MS) return {};
    Velocity va = sample(a, lat, lon), vb = sample(b, lat, lon);
    if (!va.valid || !vb.valid) return {};
    double f = double(utcMs - a.utcMs) / double(b.utcMs - a.utcMs);
    return {va.east + (vb.east - va.east) * f, va.north + (vb.north - va.north) * f, true};
}
