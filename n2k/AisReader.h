#ifndef SAILVUE_AISREADER_H
#define SAILVUE_AISREADER_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "navcomputer/AisTrack.h"
#include "navcomputer/IProgressListener.h"

// Reads the AIS targets recorded by a YDVR-04: position reports (PGN 129038, 129039, 129040)
// and static data with names (129794, 129809, 129810, 129040).
// AIS PGNs carry no date, so each report gets the time of the last GNSS fix (129029) before it.
// AIS is accepted from any source address.
class AisReader {
public:
    explicit AisReader(IProgressListener &progressListener) : m_progress(progressListener) {}

    // Reads all .DAT files in ydvrDir and its sub folders, keeps positions in [startUtcMs, endUtcMs].
    // Tracks are sorted by MMSI. Returns false if stopped.
    bool read(const std::string &ydvrDir, uint64_t startUtcMs, uint64_t endUtcMs, std::vector<AisTrack> &tracks);

    // What read() does, in steps, for tests: begin, decode messages, then take the tracks
    void begin(uint64_t startUtcMs, uint64_t endUtcMs);
    void processMessage(uint32_t pgn, const uint8_t *data, size_t len);
    std::vector<AisTrack> takeTracks();

private:
    // Returns false once the file is past endUtcMs
    bool readDatFile(const std::string &path);
    AisTrack &track(uint32_t mmsi);

    IProgressListener &m_progress;
    uint64_t m_startUtcMs = 0;
    uint64_t m_endUtcMs = UINT64_MAX;
    uint64_t m_gpsTimeMs = 0;  // Time of the last GNSS fix
    std::map<uint32_t, AisTrack> m_tracks;
};

#endif //SAILVUE_AISREADER_H
