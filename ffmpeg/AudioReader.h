#ifndef SAILVUE_AUDIOREADER_H
#define SAILVUE_AUDIOREADER_H

#include <string>
#include <vector>

namespace AudioReader {
    // The sound of a video from fromSec for durationSec, its channels mixed into one, at 16 kHz. What the file does not
    // have is silent. Empty if it has no sound that can be read. The file is read there only.
    std::vector<float> read(const std::string &fileName, double fromSec, double durationSec);
}

#endif //SAILVUE_AUDIOREADER_H
