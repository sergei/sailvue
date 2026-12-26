#include <cmath>
#include <random>
#include <gtest/gtest.h>
#include "ffmpeg/AudioReader.h"
#include "navcomputer/ToneDetector.h"

static std::vector<float> wind(double sec) {
    std::mt19937 random(1);
    std::normal_distribution<float> noise(0, 0.002f);
    std::vector<float> s(size_t(sec * ToneDetector::RATE));
    for (auto &x: s) x = noise(random);
    return s;
}

// Overtones of 390 Hz, as the radio had it; slide: Hz a second, as in a voice
static void add(std::vector<float> &s, double atSec, double durationSec, double slide = 0) {
    for (int i = 0; i < int(durationSec * ToneDetector::RATE); i++) {
        const double t = i / ToneDetector::RATE;
        for (int k = 2; k <= 12; k++)
            s[size_t(atSec * ToneDetector::RATE) + i] += 0.01f * float(std::sin(2 * M_PI * k * (390 + slide * t / 2) * t));
    }
}

TEST(ToneDetectorTest, FindsWhenAToneBegins) {
    auto s = wind(12);
    for (double at: {1.2, 2.2, 3.2}) add(s, at, 0.3, 500);   // The count down
    add(s, 6.43, 1.0);
    auto tones = ToneDetector::find(s);
    ASSERT_EQ(tones.size(), 1);
    EXPECT_NEAR(tones[0].atSec, 6.43, 0.03);
}

TEST(ToneDetectorTest, NotTheWindNorAVoiceNorABeep) {
    EXPECT_TRUE(ToneDetector::find({}).empty());
    EXPECT_TRUE(ToneDetector::find(wind(0.5)).empty());
    auto s = wind(12);
    EXPECT_TRUE(ToneDetector::find(s).empty());
    add(s, 3, 0.2);
    add(s, 6, 0.8, 600);
    EXPECT_TRUE(ToneDetector::find(s).empty());
}

TEST(ToneDetectorTest, NoSoundInAFileThatIsNone) {
    EXPECT_TRUE(AudioReader::read("./data/polars-arkana.csv", 0, 1).empty());
    EXPECT_TRUE(AudioReader::read("./data/none.lrv", 0, 1).empty());
}
