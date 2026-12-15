#include <filesystem>
#include <fstream>
#include "gtest/gtest.h"
#include "Insta360/Insta360.h"

namespace fs = std::filesystem;

class Insta360LrvTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_dir = fs::temp_directory_path() / "sailvue_test_insta360";
        fs::remove_all(m_dir);
        fs::create_directories(m_dir);
    }
    void TearDown() override {
        fs::remove_all(m_dir);
    }
    void touch(const std::string &name) {
        std::ofstream(m_dir / name) << "x";
    }
    fs::path m_dir;
};

TEST_F(Insta360LrvTest, FindsMatchingProxy) {
    touch("VID_20261213_115002_00_001.insv");
    touch("LRV_20261213_115002_01_001.lrv");
    touch("LRV_20261213_115002_01_002.lrv");

    std::string lrv = Insta360::findLrvProxy((m_dir / "VID_20261213_115002_00_001.insv").string());
    EXPECT_EQ(fs::path(lrv), m_dir / "LRV_20261213_115002_01_001.lrv");
}

TEST_F(Insta360LrvTest, MissingProxyGivesEmpty) {
    touch("VID_20261213_115002_00_003.insv");
    touch("LRV_20261213_115002_01_001.lrv");

    EXPECT_EQ(Insta360::findLrvProxy((m_dir / "VID_20261213_115002_00_003.insv").string()), "");
}

TEST_F(Insta360LrvTest, UnexpectedNameGivesEmpty) {
    touch("clip.insv");
    touch("clip.lrv");

    EXPECT_EQ(Insta360::findLrvProxy((m_dir / "clip.insv").string()), "");
}
