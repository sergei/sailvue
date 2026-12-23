#include <gtest/gtest.h>
#include <filesystem>
#include <list>
#include "navcomputer/IProgressListener.h"
#include "n2k/YdvrReader.h"

// data/ydvr-gun/00020059.DAT is 4 s around the gun of the YRA mid-winter race 2, cut from the boat's YDVR recording of
// 2026-12-13. It has the records YdvrReader uses, as recorded, the product information of the devices that sent them
// (taken from the files next to it), and for the first second the other traffic too, but no AIS. The values expected
// here were decoded from the bytes by a separate script.
class YdvrReaderTest : public ::testing::Test {
protected:
    class Listener : public IProgressListener {
    public:
        void progress(const std::string &, int) override {}
        bool stopRequested() override { return false; }
    };

    void SetUp() override {
        cache = std::filesystem::path(testing::TempDir()) / "sailvue-ydvr-test";
        std::filesystem::remove_all(cache);
    }
    void TearDown() override { std::filesystem::remove_all(cache); }

    std::list<InstrumentInput> read() {
        YdvrReader reader("data/ydvr-gun", cache.string(), "data/ydvr-gun/pgn-sources.csv", false, false, listener);
        std::list<InstrumentInput> epochs;
        reader.read(0, 0xFFFFFFFFFFF, epochs);
        return epochs;
    }

    Listener listener;
    std::filesystem::path cache;
    static constexpr int64_t GUN = 1797192302000;   // 2026-12-13T20:05:02Z
};

TEST_F(YdvrReaderTest, ReadsTheInstruments) {
    const auto epochs = read();
    // Our antenna's fixes are at -1.5, -0.5, 0.5 and 1.5 s from the gun, and its positions between them at 10 Hz
    ASSERT_EQ(epochs.size(), 31);
    int64_t utc = GUN - 1500;
    for (const auto &e : epochs) {
        EXPECT_EQ(int64_t(e.utc.getUnixTimeMs()), utc);
        utc += 100;
    }

    const InstrumentInput &e = epochs.back();
    EXPECT_NEAR(e.loc.getLat(), 37.810157, 1e-5);
    EXPECT_NEAR(e.loc.getLon(), -122.447499, 1e-5);
    // Several devices send these: the ones in pgn-sources.csv count. The other compass has 55.6, the other wind
    // sensor -45.9 and the other rudder 187.7.
    EXPECT_NEAR(e.mag.getDegrees(), 66.62, 0.1);
    EXPECT_NEAR(e.awa.getDegrees(), -48.97, 0.1);
    EXPECT_NEAR(e.aws.getKnots(), 5.50, 0.01);
    EXPECT_NEAR(e.twa.getDegrees(), -73.21, 0.1);
    EXPECT_NEAR(e.tws.getKnots(), 3.87, 0.01);
    EXPECT_NEAR(e.sow.getKnots(), 2.37, 0.01);
    EXPECT_NEAR(e.sog.getKnots(), 2.86, 0.01);
    EXPECT_NEAR(e.rdr.getDegrees(), -8.08, 0.01);
    EXPECT_NEAR(e.magVar.getDegrees(), 12.48, 0.05);
}

// The B&G key-value messages come in pieces that have to be put together
TEST_F(YdvrReaderTest, ReadsTheRaceTimerAndTheStartLine) {
    const auto epochs = read();
    ASSERT_FALSE(epochs.empty());
    EXPECT_EQ(epochs.front().raceTimer, -2822);   // Before the gun, then after it
    EXPECT_EQ(epochs.back().raceTimer, 1378);
    const InstrumentInput &e = epochs.back();
    EXPECT_NEAR(e.startLinePortEnd.getLat(), 37.8106943, 1e-5);
    EXPECT_NEAR(e.startLinePortEnd.getLon(), -122.4469690, 1e-5);
    EXPECT_NEAR(e.startLineStbdEnd.getLat(), 37.8084685, 1e-5);
    EXPECT_NEAR(e.startLineStbdEnd.getLon(), -122.4464735, 1e-5);
}

TEST_F(YdvrReaderTest, TheCacheGivesTheSame) {
    const auto first = read();
    ASSERT_TRUE(std::filesystem::exists(cache / "ydvr/cache/ydvr-gun/00020059.DAT.csv"));
    const auto second = read();
    ASSERT_EQ(first.size(), second.size());
    for (auto a = first.begin(), b = second.begin(); a != first.end(); ++a, ++b)
        EXPECT_EQ(static_cast<std::string>(*a), static_cast<std::string>(*b));
}
