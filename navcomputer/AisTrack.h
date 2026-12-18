#ifndef SAILVUE_AISTRACK_H
#define SAILVUE_AISTRACK_H

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// One AIS position report
struct AisPoint {
    uint64_t utcMs = 0;
    double lat = 0;
    double lon = 0;
    double sogKn = -1;   // Negative if not available
    double cogDeg = -1;  // True, negative if not available
};

// Position reports of one vessel, in time order
struct AisTrack {
    uint32_t mmsi = 0;
    std::string name;    // Empty until a static data report is heard
    int shipType = -1;   // AIS ship type, -1 if unknown (36 sailing, 37 pleasure craft)
    std::vector<AisPoint> points;
};

namespace AisTracks {
    // One CSV for all tracks: mmsi,name,shipType,utcMs,lat,lon,sogKn,cogDeg
    bool writeCsv(const std::filesystem::path &path, const std::vector<AisTrack> &tracks);
    // Returns false if the file can't be read
    bool readCsv(const std::filesystem::path &path, std::vector<AisTrack> &tracks);

    // Position at utcMs, linear between reports. Returns false before the first report, after the last one,
    // or inside a gap between reports longer than maxGapMs.
    bool positionAt(const AisTrack &track, uint64_t utcMs, uint64_t maxGapMs, double &lat, double &lon);
}

#endif //SAILVUE_AISTRACK_H
