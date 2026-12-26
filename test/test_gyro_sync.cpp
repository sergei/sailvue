#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <gtest/gtest.h>
#include "Insta360/Insta360Gyro.h"
#include "cameras/CameraBase.h"
#include "navcomputer/GyroSync.h"

namespace fs = std::filesystem;

static constexpr int64_t T0 = 1797187800000LL;

// How a boat turns: many swings, slow and quick, that never come together again the same way. Degrees.
static double headingAt(double sec) {
    static const auto swings = [] {
        std::mt19937 random(7);   // The same on every computer, unlike the distributions
        auto fraction = [&] { return double(random()) / 4294967296.; };
        std::vector<std::array<double, 3>> v;
        for (int i = 0; i < 80; i++) v.push_back({3 + 60 * fraction(), 2 * M_PI * fraction(), 0});
        for (auto &w: v) w[2] = w[0] / 12;   // The slow ones are wider
        return v;
    }();
    double heading = 200;
    for (const auto &[period, phase, width]: swings) heading += width * std::sin(2 * M_PI * sec / period + phase);
    return heading;
}
static double rateAt(double sec) { return (headingAt(sec + 0.01) - headingAt(sec - 0.01)) / 0.02; }

static std::vector<InstrumentInput> compass(int fromSec, int toSec) {
    std::vector<InstrumentInput> v;
    for (int64_t ms = fromSec * 1000LL; ms < toSec * 1000LL; ms += 100) {
        InstrumentInput ii;
        ii.utc = UtcTime::fromUnixTimeMs(T0 + ms);
        // Whole degrees, 0 to 360, as in the cache
        ii.mag = Direction::fromDegrees(std::fmod(std::round(headingAt(double(ms) / 1000)) + 720, 360), T0 + ms);
        v.push_back(ii);
    }
    return v;
}

// A clip that begins at startSec after T0; the camera's UTC of it is late by lateMs, and its clock was started at bootSec
static GyroTrack clip(double startSec, double durationSec, int64_t lateMs, double bootSec = -7, bool turning = true) {
    GyroTrack t;
    t.recording = "a";
    t.startUtcMs = T0 + std::llround(startSec * 1000) + lateMs;
    t.firstFrameSec = startSec - bootSec;
    t.t0Sec = t.firstFrameSec - 1.3;   // The gyro begins before the video
    for (int i = 0; i < int(durationSec / GyroTrack::STEP_SEC); i++) {
        const double sec = t.t0Sec + i * GyroTrack::STEP_SEC + bootSec;
        t.turnRate.push_back(turning ? float(rateAt(sec) * 16 + 3) : 0.f);   // Another unit, and a bias
    }
    return t;
}

TEST(GyroSyncTest, FindsTheTimeOfEachClip) {
    // The camera's clock is 5 s behind, and it is off by another half a second from clip to clip
    auto r = GyroSync::match({clip(100, 900, -5000), clip(1000, 900, -5480), clip(1900, 900, -4630)}, compass(0, 3000));
    ASSERT_EQ(r.offsetMs.size(), 3);
    const int64_t expected[] = {5000, 5480, 4630};
    for (int i = 0; i < 3; i++) {
        ASSERT_TRUE(r.offsetMs[i]) << i;
        EXPECT_NEAR(*r.offsetMs[i], expected[i], 30) << i;
    }
    EXPECT_GE(r.pieces, 12);
    EXPECT_LT(r.spreadSec, 0.05);
}

TEST(GyroSyncTest, FarOffAndEitherWay) {
    for (int64_t late: {-500000LL, 500000LL}) {
        auto r = GyroSync::match({clip(700, 900, late)}, compass(0, 2400));
        ASSERT_TRUE(r.offsetMs[0]) << late;
        EXPECT_NEAR(*r.offsetMs[0], -late, 30);
    }
}

TEST(GyroSyncTest, ClipWithoutDataGoesByTheOthersOfItsRecording) {
    // The logs end before the second clip; the third is of another recording
    auto other = clip(1000, 900, -5480);
    other.recording = "b";
    auto r = GyroSync::match({clip(50, 900, -5000), clip(1000, 900, -5480), other}, compass(0, 960));
    ASSERT_TRUE(r.offsetMs[0] && r.offsetMs[1]);
    EXPECT_NEAR(*r.offsetMs[1], 5480, 30);
    EXPECT_FALSE(r.offsetMs[2]);
}

TEST(GyroSyncTest, GapsInTheLogs) {
    auto v = compass(0, 1200);
    v.erase(std::remove_if(v.begin(), v.end(), [](const InstrumentInput &ii) {
        const auto sec = (int64_t(ii.utc.getUnixTimeMs()) - T0) / 1000;
        return (sec >= 300 && sec < 302) || (sec >= 700 && sec < 760);
    }), v.end());
    auto r = GyroSync::match({clip(100, 900, -5000)}, v);
    ASSERT_TRUE(r.offsetMs[0]);
    EXPECT_NEAR(*r.offsetMs[0], 5000, 40);
}

TEST(GyroSyncTest, NoMatch) {
    EXPECT_TRUE(GyroSync::match({}, compass(0, 100)).offsetMs.empty());
    EXPECT_FALSE(GyroSync::match({clip(100, 900, 0)}, {}).offsetMs[0]);
    EXPECT_FALSE(GyroSync::match({clip(100, 900, 0, -7, false)}, compass(0, 1200)).offsetMs[0]);   // Tied to the dock
    auto wrongWay = clip(100, 900, 0);   // Turns against the compass, so not this boat
    for (auto &r: wrongWay.turnRate) r = -r;
    EXPECT_FALSE(GyroSync::match({wrongWay}, compass(0, 1200)).offsetMs[0]);
}

TEST(GyroSyncTest, ShiftMovesTheClip) {
    CameraClipInfo info("a.insv", 10000, 20000, nullptr, 1, 1);
    info.setShiftMs(-1500);
    EXPECT_EQ(info.getClipStartUtcMs(), 8500);
    EXPECT_EQ(info.getClipEndUtcMs(), 18500);
    info.setShiftMs(0);
    EXPECT_EQ(info.getClipStartUtcMs(), 10000);
}

// ---- The end of an .insv file

class Insta360GyroTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_dir = fs::temp_directory_path() / "sailvue_test_gyro";
        fs::remove_all(m_dir);
        fs::create_directories(m_dir);
    }
    void TearDown() override { fs::remove_all(m_dir); }

    template<typename T>
    static void put(std::string &s, T v) { s.append(reinterpret_cast<const char *>(&v), sizeof(v)); }
    static void varint(std::string &s, uint64_t v) {
        for (; v >= 0x80; v >>= 7) s += char(v | 0x80);
        s += char(v);
    }
    static std::string metadata() {
        std::string m;
        varint(m, 1 << 3 | 2); varint(m, 6); m += "SERIAL";
        varint(m, 24 << 3); varint(m, 5000000);           // The first frame, us
        varint(m, 25 << 3 | 1); put(m, 21.2);
        varint(m, 36 << 3); varint(m, T0);
        varint(m, 62 << 3); varint(m, 1);
        return m;
    }
    // 994 samples a second for 60 s from 4 s, the camera on its side: up is -x. It turns clockwise at 90 of the unit.
    static std::string gyro() {
        std::string g;
        for (int i = 0; i < 60 * 994; i++) {
            put(g, uint64_t(4e6 + i * 1e6 / 994));
            for (int v: {-1024, 0, 0, 90, 500, -700}) put(g, uint16_t(32768 + v));
        }
        return g;
    }
    std::string write(const std::string &name, bool withIndex, const std::string &gyroData) {
        std::string s = "video", index;
        const size_t begin = s.size();
        auto add = [&](uint8_t id, const std::string &data) {
            put(index, id); put(index, uint8_t(0)); put(index, uint32_t(data.size())); put(index, uint32_t(s.size() - begin));
            s += data;
            put(s, uint8_t(0)); put(s, id); put(s, uint32_t(data.size()));
        };
        add(3, gyroData);
        add(1, metadata());
        if (withIndex) add(0, std::string(index));
        s += std::string(32, '\0');
        put(s, uint32_t(s.size() - begin + 40)); put(s, uint32_t(3));
        s += "8db42d694ccc418790edff439fe026bf";
        const auto path = (m_dir / name).string();
        std::ofstream(path, std::ios::binary) << s;
        return path;
    }
    fs::path m_dir;
};

TEST_F(Insta360GyroTest, ReadsTheTurnRate) {
    for (bool withIndex: {true, false}) {
        std::string error;
        auto t = Insta360Gyro::read(write("VID_20261213_115002_00_003.insv", withIndex, gyro()), error);
        ASSERT_TRUE(t) << error;
        EXPECT_EQ(t->recording, "SERIAL/VID_20261213_115002");
        EXPECT_EQ(t->startUtcMs, T0);
        EXPECT_NEAR(t->firstFrameSec, 5, 1e-9);
        EXPECT_NEAR(t->t0Sec, 4, 1e-9);
        ASSERT_NEAR(t->turnRate.size(), 601, 1);   // By their times, not by their number
        for (float r: t->turnRate) ASSERT_NEAR(r, 90, 1e-3);
    }
}

TEST_F(Insta360GyroTest, NoGyro) {
    std::string error;
    EXPECT_FALSE(Insta360Gyro::read((m_dir / "none.insv").string(), error));
    EXPECT_EQ(error, "can't be read");
    std::ofstream(m_dir / "small.insv") << "x";
    std::ofstream(m_dir / "other.insv") << std::string(1000, 'x');
    for (const char *name: {"small.insv", "other.insv"}) {
        EXPECT_FALSE(Insta360Gyro::read((m_dir / name).string(), error)) << name;
        EXPECT_EQ(error, "has no gyro data");
    }
    EXPECT_FALSE(Insta360Gyro::read(write("empty.insv", true, ""), error));
    // Cut short in the middle
    const auto whole = write("cut.insv", true, gyro());
    fs::resize_file(whole, fs::file_size(whole) / 2);
    EXPECT_FALSE(Insta360Gyro::read(whole, error));
}
