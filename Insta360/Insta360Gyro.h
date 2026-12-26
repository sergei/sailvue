#ifndef SAILVUE_INSTA360GYRO_H
#define SAILVUE_INSTA360GYRO_H

#include <optional>
#include <string>
#include "navcomputer/GyroSync.h"

// Reads the gyro that the camera writes at the end of its .insv and .lrv files. Only that end is read, not the video.
// The format is from telemetry-parser (src/insta360), checked with an X5.
namespace Insta360Gyro {
    // The turn rate about the vertical over the clip; none, with an error, if the file has no gyro
    std::optional<GyroTrack> read(const std::string &fileName, std::string &error);
}

#endif //SAILVUE_INSTA360GYRO_H
