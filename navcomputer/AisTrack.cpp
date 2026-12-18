#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include "AisTrack.h"

namespace AisTracks {

bool writeCsv(const std::filesystem::path &path, const std::vector<AisTrack> &tracks) {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    if (!out) return false;
    out << "mmsi,name,shipType,utcMs,lat,lon,sogKn,cogDeg\n";
    out.precision(10);
    for (const auto &t: tracks) {
        std::string name = t.name;
        std::replace(name.begin(), name.end(), ',', ';');
        for (const auto &p: t.points) {
            out << t.mmsi << ',' << name << ',' << t.shipType << ',' << p.utcMs << ',' << p.lat << ','
                << p.lon << ',' << p.sogKn << ',' << p.cogDeg << '\n';
        }
    }
    return bool(out);
}

bool readCsv(const std::filesystem::path &path, std::vector<AisTrack> &tracks) {
    std::ifstream in(path);
    if (!in) return false;
    std::map<uint32_t, size_t> index;
    tracks.clear();
    std::string line;
    std::getline(in, line);  // Header
    while (std::getline(in, line)) {
        std::stringstream ss(line);
        std::string f[8];
        for (auto &s: f) std::getline(ss, s, ',');
        try {
            auto mmsi = uint32_t(std::stoul(f[0]));
            auto it = index.find(mmsi);
            if (it == index.end()) {
                it = index.emplace(mmsi, tracks.size()).first;
                tracks.push_back(AisTrack{mmsi, f[1], std::stoi(f[2]), {}});
            }
            tracks[it->second].points.push_back(
                {std::stoull(f[3]), std::stod(f[4]), std::stod(f[5]), std::stod(f[6]), std::stod(f[7])});
        } catch (const std::exception &) {
            return false;
        }
    }
    return true;
}

bool positionAt(const AisTrack &track, uint64_t utcMs, uint64_t maxGapMs, double &lat, double &lon) {
    const auto &pts = track.points;
    if (pts.empty() || utcMs < pts.front().utcMs || utcMs > pts.back().utcMs) return false;
    auto it = std::lower_bound(pts.begin(), pts.end(), utcMs,
                               [](const AisPoint &p, uint64_t t) { return p.utcMs < t; });
    if (it->utcMs == utcMs) {
        lat = it->lat;
        lon = it->lon;
        return true;
    }
    const AisPoint &b = *it, &a = *(it - 1);
    if (b.utcMs - a.utcMs > maxGapMs) return false;
    double f = double(utcMs - a.utcMs) / double(b.utcMs - a.utcMs);
    lat = a.lat + (b.lat - a.lat) * f;
    lon = a.lon + (b.lon - a.lon) * f;
    return true;
}

}
