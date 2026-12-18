#ifndef SAILVUE_CURRENTFIELD_H
#define SAILVUE_CURRENTFIELD_H

#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

// One GRIB edition 1 message, as Tidetech writes its current models: a regular lat/lon grid,
// simple packing, a bitmap for land.
struct Grib1Message {
    int param = 0;            // 49: u (eastward) current, 50: v (northward), m/s
    int64_t validUtcMs = 0;   // Reference time plus the forecast offset
    int ni = 0, nj = 0;       // Columns (west to east) and rows
    double lat1 = 0, lon1 = 0, lat2 = 0, lon2 = 0;   // First and last grid point, degrees
    double di = 0, dj = 0;    // Grid steps, degrees
    bool northToSouth = true; // Rows go from lat1 south
    std::vector<float> values;   // ni * nj, row by row from lat1; NaN where the bitmap has no value

    size_t offset = 0;        // Where the message is in its file
    size_t length = 0;
};

namespace Grib1 {
    // Every message of a GRIB1 file. withValues false reads only the headers (time, parameter, grid);
    // values are decoded only for messages valid in [valuesFromUtcMs, valuesToUtcMs].
    // A file cut off in a message (an interrupted download) gives the messages before it.
    // Returns false and sets error when the file is not GRIB1 or uses packing we can't read.
    constexpr int64_t ALL_FROM = std::numeric_limits<int64_t>::min();
    constexpr int64_t ALL_TO = std::numeric_limits<int64_t>::max();
    bool read(const std::filesystem::path &path, std::vector<Grib1Message> &messages, std::string &error,
              bool withValues = true, int64_t valuesFromUtcMs = ALL_FROM, int64_t valuesToUtcMs = ALL_TO);
    bool parse(const std::string &bytes, std::vector<Grib1Message> &messages, std::string &error,
               bool withValues = true, int64_t valuesFromUtcMs = ALL_FROM, int64_t valuesToUtcMs = ALL_TO);
}

// Tidal current on a lat/lon grid at a series of times
class CurrentField {
public:
    struct Velocity {
        double east = 0;    // m/s
        double north = 0;
        bool valid = false;
    };

    // The u/v messages in [fromUtcMs, toUtcMs] (plus one step either side, when there),
    // cut to the area. Messages must share one grid.
    void add(const std::vector<Grib1Message> &messages, double latS, double latN, double lonW, double lonE,
             int64_t fromUtcMs, int64_t toUtcMs);

    [[nodiscard]] bool empty() const { return m_steps.empty(); }
    [[nodiscard]] size_t stepCount() const { return m_steps.size(); }
    [[nodiscard]] int64_t firstUtcMs() const { return m_steps.empty() ? 0 : m_steps.front().utcMs; }
    [[nodiscard]] int64_t lastUtcMs() const { return m_steps.empty() ? 0 : m_steps.back().utcMs; }
    // True when every moment of [fromUtcMs, toUtcMs] lies between two steps (or on one)
    [[nodiscard]] bool covers(int64_t fromUtcMs, int64_t toUtcMs) const;

    // Bilinear in space, linear in time. Invalid on land, outside the grid, or more than one step
    // before the first time or after the last.
    [[nodiscard]] Velocity at(double lat, double lon, int64_t utcMs) const;

    // Moves every time by deltaMs: tests lay a sample day over a race on another day
    void shiftTime(int64_t deltaMs);

    // Values on a plain test grid: u and v of nLat x nLon points, row by row from latS north
    void addStep(int64_t utcMs, double latS, double lonW, double dLat, double dLon, int nLat, int nLon,
                 const std::vector<float> &u, const std::vector<float> &v);

private:
    struct Step {
        int64_t utcMs = 0;
        std::vector<float> u, v;   // m_nLat x m_nLon, row by row from m_latS north
    };
    [[nodiscard]] Velocity sample(const Step &s, double lat, double lon) const;

    double m_latS = 0, m_lonW = 0, m_dLat = 0, m_dLon = 0;
    int m_nLat = 0, m_nLon = 0;
    std::vector<Step> m_steps;   // By time
};

#endif //SAILVUE_CURRENTFIELD_H
