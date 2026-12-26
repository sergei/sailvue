#ifndef SAILVUE_GYROSYNC_H
#define SAILVUE_GYROSYNC_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "InstrumentInput.h"

// How fast the camera turned about the vertical during a clip. The times are of the camera's own clock, which runs on
// from clip to clip of a recording. The UTC the camera gives each clip does not: it is off by up to a second either way.
struct GyroTrack {
    static constexpr double STEP_SEC = 0.1;

    std::string recording;            // The clips of one recording have the same
    int64_t startUtcMs = 0;           // Of the first frame, as the camera has it
    double firstFrameSec = 0;         // The same moment by the camera's clock
    double t0Sec = 0;                 // Of turnRate[0], camera's clock; then one every STEP_SEC
    std::vector<float> turnRate;      // Clockwise from above is positive, any unit; NaN if unknown
};

// Finds the time of the camera clips by matching the camera's turns with the compass (see feature-video-sync.md)
namespace GyroSync {
    constexpr int MAX_OFFSET_SEC = 600;       // The camera's clock is looked for this far from the instruments'
    constexpr int WINDOW_SEC = 180;           // Each piece of this length is matched on its own
    constexpr double MIN_CORRELATION = 0.8;   // Of a piece, to be used

    struct Result {
        // For each clip: instrument UTC = the camera's UTC + this; none if its recording did not match
        std::vector<std::optional<int64_t>> offsetMs;
        int pieces = 0;                       // That matched
        double spreadSec = 0;                 // Of the pieces: the median distance from the result
    };

    // instruments: in time order, may have gaps
    Result match(const std::vector<GyroTrack> &clips, const std::vector<InstrumentInput> &instruments);
}

#endif //SAILVUE_GYROSYNC_H
