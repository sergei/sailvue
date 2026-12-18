#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include "AisReader.h"
#include "YdvrReader.h"  // YDVR_FAST_PACKET_PGNS

namespace fs = std::filesystem;

static uint32_t u16(const uint8_t *d) { return d[0] | (d[1] << 8); }
static uint32_t u32(const uint8_t *d) { return d[0] | (d[1] << 8) | (d[2] << 16) | (uint32_t(d[3]) << 24); }
static int32_t i32(const uint8_t *d) { return int32_t(u32(d)); }

// AIS text: 6-bit ASCII padded with '@' or spaces, or 0xFF / 0 on N2K
static std::string aisText(const uint8_t *d, size_t len) {
    std::string s;
    for (size_t i = 0; i < len && d[i] != 0 && d[i] != 0xFF && d[i] != '@'; i++) {
        s += char(d[i]);
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(0, 1);
    return s;
}

AisTrack &AisReader::track(uint32_t mmsi) {
    auto &t = m_tracks[mmsi];
    t.mmsi = mmsi;
    return t;
}

void AisReader::processMessage(uint32_t pgn, const uint8_t *d, size_t len) {
    switch (pgn) {
        case 129029: {  // GNSS Position Data: the clock for the AIS reports
            if (len < 32) return;
            uint32_t date = u16(d + 1);           // Days since 1970
            uint32_t time = u32(d + 3);           // 1e-4 s since midnight
            int method = d[31] >> 4;              // 0 = no fix
            if (method == 0 || date > 40000 || time > 864000000) return;
            m_gpsTimeMs = uint64_t(date) * 86400000 + time / 10;
            return;
        }
        case 129038:  // Class A position report
        case 129039:  // Class B position report
        case 129040: {  // Class B extended position report
            if (len < 18) return;
            uint32_t mmsi = u32(d + 1);
            if (pgn == 129040 && len >= 52) {
                auto &t = track(mmsi);
                if (d[20] != 0 && d[20] != 0xFF) t.shipType = d[20];
                std::string name = aisText(d + 32, 20);
                if (!name.empty()) t.name = name;
            }
            if (m_gpsTimeMs == 0 || m_gpsTimeMs < m_startUtcMs || m_gpsTimeMs > m_endUtcMs) return;
            int32_t lonRaw = i32(d + 5), latRaw = i32(d + 9);
            if (lonRaw == 0x7FFFFFFF || latRaw == 0x7FFFFFFF) return;
            double lon = lonRaw * 1e-7, lat = latRaw * 1e-7;
            if (std::fabs(lat) > 90 || std::fabs(lon) > 180 || (lat == 0 && lon == 0)) return;  // 91/181: not available
            uint32_t cog = u16(d + 14), sog = u16(d + 16);
            AisPoint p{m_gpsTimeMs, lat, lon,
                       sog < 0xFFFD ? sog * 0.01 * 3600 / 1852 : -1,
                       cog < 0xFFFD ? cog * 1e-4 * 180 / M_PI : -1};
            auto &t = track(mmsi);
            // Several receivers or repeats can report the same position at the same time
            if (!t.points.empty() && t.points.back().utcMs == p.utcMs && t.points.back().lat == p.lat &&
                t.points.back().lon == p.lon)
                return;
            t.points.push_back(p);
            return;
        }
        case 129794: {  // Class A static and voyage related data
            if (len < 37) return;
            auto &t = track(u32(d + 1));
            std::string name = aisText(d + 16, 20);
            if (!name.empty()) t.name = name;
            if (d[36] != 0 && d[36] != 0xFF) t.shipType = d[36];
            return;
        }
        case 129809: {  // Class B static data, part A: name
            if (len < 25) return;
            std::string name = aisText(d + 5, 20);
            if (!name.empty()) track(u32(d + 1)).name = name;
            return;
        }
        case 129810: {  // Class B static data, part B: ship type
            if (len < 6) return;
            if (d[5] != 0 && d[5] != 0xFF) track(u32(d + 1)).shipType = d[5];
            return;
        }
        default:
            return;
    }
}

bool AisReader::readDatFile(const std::string &path) {
    std::ifstream fs(path, std::ios::binary);
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(fs)), std::istreambuf_iterator<char>());
    const size_t size = buf.size();
    const uint8_t *b = buf.data();
    size_t o = 0;
    while (o + 6 <= size) {
        uint32_t id = u32(b + o + 2);  // After the 2 byte timestamp
        o += 6;
        if (id == 0xFFFFFFFF) {  // Service record
            o += 8;
            continue;
        }
        uint8_t pf = (id >> 16) & 0xFF, ps = (id >> 8) & 0xFF;
        uint32_t pgn = (((id >> 24) & 1) << 16) | (pf << 8) | (pf >= 240 ? ps : 0);
        if (pgn == 59904) {
            o += 3;
        } else if (YDVR_FAST_PACKET_PGNS.count(pgn)) {  // Stored assembled: sequence, length, payload
            if (o + 2 > size) break;
            size_t len = b[o + 1];
            if (o + 2 + len > size) break;
            processMessage(pgn, b + o + 2, len);
            o += 2 + len;
            if (pgn == 129029 && m_gpsTimeMs > m_endUtcMs) return false;
        } else {
            o += 8;
        }
    }
    return true;
}

bool AisReader::read(const std::string &ydvrDir, uint64_t startUtcMs, uint64_t endUtcMs,
                     std::vector<AisTrack> &tracks) {
    begin(startUtcMs, endUtcMs);

    std::vector<fs::path> files;
    if (fs::is_directory(ydvrDir)) {
        for (const auto &e: fs::recursive_directory_iterator(ydvrDir)) {
            if (e.path().extension() == ".DAT") files.push_back(e.path());
        }
    }
    // File names are in recording order
    std::sort(files.begin(), files.end(), [](const fs::path &a, const fs::path &b) {
        return a.filename() < b.filename();
    });

    bool stopped = false;
    for (size_t i = 0; i < files.size(); i++) {
        m_progress.progress("Reading AIS " + files[i].filename().string(), int(i * 100 / files.size()));
        if (m_progress.stopRequested()) {
            stopped = true;
            break;
        }
        if (!readDatFile(files[i].string())) break;  // Past the end of the window
    }

    tracks = takeTracks();
    m_progress.progress("AIS read", 100);
    return !stopped;
}

void AisReader::begin(uint64_t startUtcMs, uint64_t endUtcMs) {
    m_startUtcMs = startUtcMs;
    m_endUtcMs = endUtcMs;
    m_gpsTimeMs = 0;
    m_tracks.clear();
}

std::vector<AisTrack> AisReader::takeTracks() {
    std::vector<AisTrack> tracks;
    for (auto &[mmsi, t]: m_tracks) {
        if (t.points.empty()) continue;
        std::stable_sort(t.points.begin(), t.points.end(),
                         [](const AisPoint &a, const AisPoint &b) { return a.utcMs < b.utcMs; });
        tracks.push_back(std::move(t));
    }
    m_tracks.clear();
    return tracks;
}
