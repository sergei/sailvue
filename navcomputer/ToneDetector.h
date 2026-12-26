#ifndef SAILVUE_TONEDETECTOR_H
#define SAILVUE_TONEDETECTOR_H

#include <vector>

// Finds the tones of a race committee's start signals on the radio, or a horn: a steady pitch with its overtones that
// begins at once and lasts at least 0.6 s. A voice slides from pitch to pitch, and the wind has none.
namespace ToneDetector {
    constexpr double RATE = 16000;        // Of the sound it works on
    constexpr double MIN_SCORE = 14;      // dB. On the YRA race 2 of 2026-12-13 the start tones have 19 and more

    struct Tone {
        double atSec = 0;                 // When it begins
        double score = 0;                 // How far its overtones stand out of the sound before it, dB
    };

    // samples: mono, at RATE. In time order, 1.5 s apart or more.
    std::vector<Tone> find(const std::vector<float> &samples);
}

#endif //SAILVUE_TONEDETECTOR_H
