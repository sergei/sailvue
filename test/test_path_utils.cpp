#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include "utils/PathUtils.h"

namespace fs = std::filesystem;

class PathUtilsTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_dir = fs::temp_directory_path() / "sailvue_test_path_utils";
        fs::remove_all(m_dir);
        fs::create_directories(m_dir / "a" / "b");
    }
    void TearDown() override { fs::remove_all(m_dir); }
    fs::path m_dir;
    const fs::path m_fallback = "/fallback";
};

TEST_F(PathUtilsTest, ExistingFolderIsKept) {
    EXPECT_EQ(existingFolder(m_dir / "a" / "b", m_fallback), m_dir / "a" / "b");
}

TEST_F(PathUtilsTest, MissingFolderGoesUpToExistingParent) {
    EXPECT_EQ(existingFolder(m_dir / "a" / "gone" / "deeper", m_fallback), m_dir / "a");
}

TEST_F(PathUtilsTest, FileGivesItsFolder) {
    std::ofstream(m_dir / "a" / "file.txt") << "x";
    EXPECT_EQ(existingFolder(m_dir / "a" / "file.txt", m_fallback), m_dir / "a");
}

TEST_F(PathUtilsTest, EmptyOrRelativeGivesFallback) {
    EXPECT_EQ(existingFolder("", m_fallback), m_fallback);
    EXPECT_EQ(existingFolder("no-such-relative-folder", m_fallback), m_fallback);
}

TEST_F(PathUtilsTest, MissingVolumeGoesUpToRoot) {
    EXPECT_EQ(existingFolder("/Volumes/no-such-volume-sailvue/x", m_fallback), fs::path("/Volumes"));
}
