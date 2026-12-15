#include <gtest/gtest.h>
#include <fstream>

#include "navcomputer/InstrumentInput.h"
#include "../navcomputer/Polars.h"
#include "movie/PolarOverlayMaker.h"
#include "movie/OverlayMaker.h"
#include "movie/RudderOverlayMaker.h"
#include "movie/TargetsOverlayMaker.h"
#include "movie/InstrOverlayMaker.h"
#include "navcomputer/Performance.h"
#include "movie/PerformanceOverlayMaker.h"
#include "movie/StartTimerOverlayMaker.h"
#include "movie/MovieProducer.h"
#include "movie/PilotClipOverlayMaker.h"

class ProgressListener: public IProgressListener {
public:
  virtual void progress(const std::string& state, int progress) {};
  virtual bool stopRequested() { return false;};
};

TEST(MedianTests, PolarTest)
{
    std::vector<InstrumentInput> iiVector;

    std::string iiFile = "./data/ii-polar.csv";
    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    Polars polars;

    polars.loadPolar("./data/polars-arkana.csv");

    Chapter chapter(0, iiVector.size()-1);
    std::list<InstrumentInput> chapterEpochs;
    for(auto & epoch: iiVector) {
        chapterEpochs.push_back(epoch);
    }

    PolarOverlayMaker polarOverlayMaker(polars, iiVector, 400, 400, 0, 0);

    const char *const overlayDir = "./overlays_polar";
    std::filesystem::remove_all(overlayDir);
    OverlayMaker overlayMaker(overlayDir, 1920, 1080);

    overlayMaker.addOverlayElement(polarOverlayMaker);
    overlayMaker.setChapter(chapter, chapterEpochs);

    for(int i = 0;  i < iiVector.size() && i < 3; i++) {
        overlayMaker.addEpoch(iiVector[i], true);
    }

}

TEST(MedianTests, RudderTest) {
    std::vector<InstrumentInput> iiVector;

    std::string iiFile = "./data/ii.csv";
    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    Chapter chapter(0, iiVector.size()-1);
    std::list<InstrumentInput> chapterEpochs;
    for(auto & epoch: iiVector) {
        chapterEpochs.push_back(epoch);
    }

    RudderOverlayMaker rudderOverlayMaker(400, 200, 0, 0);

    const char *const overlayDir = "./overlays_rudder";
    std::filesystem::remove_all(overlayDir);
    OverlayMaker overlayMaker(overlayDir, 1920, 1080);

    overlayMaker.addOverlayElement(rudderOverlayMaker);
    overlayMaker.setChapter(chapter, chapterEpochs);

    for(int i = 0;  i < iiVector.size() && i < 50; i++) {
        overlayMaker.addEpoch(iiVector[i], true);
    }

}

TEST(MedianTests, TargetsOverlayTest) {
    std::vector<InstrumentInput> iiVector;

    std::string iiFile = "./data/ii.csv";
    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    Chapter chapter(0, iiVector.size()-1);
    std::list<InstrumentInput> chapterEpochs;
    for(auto & epoch: iiVector) {
        chapterEpochs.push_back(epoch);
    }

    Polars polars;
    polars.loadPolar("./data/polars-arkana.csv");

    int movieWidth = 1920;
    int target_ovl_width = movieWidth;
    int target_ovl_height = 128;

    int startIdx = 0;
    int endIdx = int(iiVector.size());
    TargetsOverlayMaker targetsOverlayMaker(polars, iiVector, target_ovl_width, target_ovl_height, 0, 0,
                                            startIdx, endIdx);

    const char *const overlayDir = "./overlays_targets";
    std::filesystem::remove_all(overlayDir);
    OverlayMaker overlayMaker(overlayDir, 1920, 1080);

    overlayMaker.addOverlayElement(targetsOverlayMaker);
    overlayMaker.setChapter(chapter, chapterEpochs);

    for(int i = 0;  i < iiVector.size() && i < 200; i++) {
        overlayMaker.addEpoch(iiVector[i], true);
    }

}

TEST(MedianTests, InstrumentsOverlayTest) {
    std::vector<InstrumentInput> iiVector;

    std::string iiFile = "./data/ii.csv";
    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    Chapter chapter(0, iiVector.size()-1);
    std::list<InstrumentInput> chapterEpochs;
    for(auto & epoch: iiVector) {
        chapterEpochs.push_back(epoch);
    }

    int movieWidth = 1920;
    int target_ovl_width = movieWidth;
    int target_ovl_height = 128;

    InstrOverlayMaker instrumentsOverlayMaker(iiVector, target_ovl_width, target_ovl_height, 0, 0);
    const char *const overlayDir = "./overlays_instruments";
    std::filesystem::remove_all(overlayDir);
    OverlayMaker overlayMaker(overlayDir, 1920, 1080);

    overlayMaker.addOverlayElement(instrumentsOverlayMaker);
    overlayMaker.setChapter(chapter, chapterEpochs);

    for(int i = 0; i < iiVector.size() && i < 200; i++) {
        overlayMaker.addEpoch(iiVector[i], true);
    }

}

TEST(MedianTests, PerformanceOverlayTest) {
    std::vector<InstrumentInput> iiVector;

    std::string iiFile = "./data/ii.csv";
    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    Chapter chapter(0, iiVector.size()-1);
    std::list<InstrumentInput> chapterEpochs;
    for(auto & epoch: iiVector) {
        chapterEpochs.push_back(epoch);
    }

    Performance bad;
    bad.raceTimeLostToTargetSec = 10;
    bad.legTimeLostToTargetSec = 5;
    bad.legDistLostToTargetMeters = 15;
    bad.isValid = true;
    Performance good;
    good.raceTimeLostToTargetSec = -10;
    good.legTimeLostToTargetSec = -5;
    good.legDistLostToTargetMeters = -6;
    good.isValid = true;
    std::map<uint64_t, Performance> performanceMap;
    performanceMap[iiVector[0].utc.getUnixTimeMs()] = bad;
    performanceMap[iiVector[1].utc.getUnixTimeMs()] = good;

    PerformanceOverlayMaker performanceOverlayMaker(performanceMap, 200, 200, 0, 0);
    const char *const overlayDir = "./overlays_performance";
    std::filesystem::remove_all(overlayDir);
    OverlayMaker overlayMaker(overlayDir, 1920, 1080);

    overlayMaker.addOverlayElement(performanceOverlayMaker);
    overlayMaker.setChapter(chapter, chapterEpochs);

    overlayMaker.addEpoch(iiVector[0], true);
    overlayMaker.addEpoch(iiVector[1], true);
}

TEST(MedianTests, DescriptionFormatTest) {
    std::stringstream ss;
    double tws;
    tws = 10.1;
    ss << "TWS " << std::fixed << std::setprecision(0) << tws;
    ASSERT_EQ(ss.str(), "TWS 10");
}



TEST(MedianTests, StartTest) {
//  test_tmcd();
//  return;
    std::vector<InstrumentInput> iiVector;

    std::string iiFile = "./data/ii-start.csv";
    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    Chapter chapter(0, iiVector.size()-1);
    chapter.setChapterType(ChapterTypes::START);
    chapter.SetGunIdx(110);

    std::list<InstrumentInput> chapterEpochs;
    for(auto & epoch: iiVector) {
        chapterEpochs.push_back(epoch);
    }

    Polars polars;
    const std::string  polarPath = "./data/polars-arkana.csv";
    polars.loadPolar(polarPath);

    int width = 480;
    int height = 256;
    StartTimerOverlayMaker startTimerOverlayMaker(polars, iiVector, width, height, 0, 0);


    const char *const overlayDir = "./overlays_start";
    std::filesystem::remove_all(overlayDir);
    OverlayMaker overlayMaker(overlayDir, 1920, 1080);

    overlayMaker.addOverlayElement(startTimerOverlayMaker);
    overlayMaker.setChapter(chapter, chapterEpochs);

    for(int i = 0;  i < iiVector.size() && i < 50; i++) {
        overlayMaker.addEpoch(iiVector[i], true);
    }

    std::list<GoProClipInfo> clipsList;
    ProgressListener progressListener;
    std::map<uint64_t, Performance> performanceVector;
    std::list<RaceData *> raceList;
    MovieProducer movieProducer(overlayDir, polarPath, clipsList, iiVector, performanceVector, raceList, progressListener );

    movieProducer.produceChapter(overlayMaker, chapter, 1, 1);

}
TEST(MedianTests, PilotClipOverlayTest) {
    std::vector<InstrumentInput> iiVector;

    std::string iiFile = "./data/ii.csv";
    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    Chapter chapter(0, iiVector.size()-1);
    std::list<InstrumentInput> chapterEpochs;
    for(auto & epoch: iiVector) {
        chapterEpochs.push_back(epoch);
    }

    int width = 1920;
    int height = 1080;

    PilotClipOverlayMaker pilotClipOverlayMaker(width, height, 0, 0);

    const char *const overlayDir = "./overlays_pilot_clip";
    std::filesystem::remove_all(overlayDir);
    OverlayMaker overlayMaker(overlayDir, width, height);

    overlayMaker.addOverlayElement(pilotClipOverlayMaker);
    overlayMaker.setChapter(chapter, chapterEpochs);

    for(int i = 0; i < iiVector.size() && i < 50; i++) {
        overlayMaker.addEpoch(iiVector[i], true);
    }

  std::list<GoProClipInfo> clipsList;
  ProgressListener progressListener;
  std::map<uint64_t, Performance> performanceVector;
  std::list<RaceData *> raceList;
  const std::string  polarPath = "./data/polars-arkana.csv";
  MovieProducer movieProducer(overlayDir, polarPath, clipsList, iiVector, performanceVector, raceList, progressListener );

  movieProducer.produceChapter(overlayMaker, chapter, 1, 1);


}

TEST(MedianTests, ClipOverlayTest) {
    std::vector<InstrumentInput> iiVector;

    const char *const overlayDir = "./clip_overlays";
    std::string iiFile = "./data/VID_20260131_094112_00_011.insv.csv";
    std::string clipFileName = "/Users/sergei/SailingVideos/2026-3BF/10-FOOTAGE/01-INSTA-360/VID_20260131_094112_00_011.insv";


    std::cout << "Reading data file: " << iiFile << std::endl;
    std::ifstream cache (iiFile, std::ios::in);
    std::string line;
    while (std::getline(cache, line)) {
        std::stringstream ss(line);
        std::string item;
        std::getline(ss, item, ',');
        InstrumentInput ii = InstrumentInput::fromString(line);
        iiVector.push_back(ii);
    }
    ASSERT_FALSE(iiVector.empty());

    std::list instrDataList(iiVector.begin(), iiVector.end());
    CameraClipInfo cameraClip(clipFileName, iiVector[0].utc.getUnixTimeMs(),
                              iiVector.back().utc.getUnixTimeMs(), &instrDataList, 1920, 1080);
    std::list<CameraClipInfo *> cameraClipsList;
    cameraClipsList.push_back(&cameraClip);

    std::filesystem::remove_all(overlayDir);

    std::list<GoProClipInfo> clipsList;
    ProgressListener progressListener;
    std::map<uint64_t, Performance> performanceVector;
    std::list<RaceData *> raceList;
    const std::string  polarPath = "./data/polars-arkana.csv";
    MovieProducer movieProducer(overlayDir, polarPath, clipsList, iiVector, performanceVector, raceList, progressListener );
    movieProducer.makeOverlaysForAllClips(cameraClipsList);


}
// Overlay frames must stay on an exact 1 s grid from the clip start + offset, even when the
// instrument data has gaps; otherwise the overlay drifts against the video.
TEST(OverlaysTest, ClipEpochsOnOneSecondGrid) {
    const uint64_t clipStartMs = 1797191401792;
    const int64_t offsetMs = 4314;

    // 100 ms instrument data for 30 s, with a 2.5 s gap from 10 s to 12.5 s.
    // sow (knots) encodes the epoch time in seconds since the first epoch.
    std::vector<InstrumentInput> iiVector;
    const uint64_t dataStartMs = clipStartMs + offsetMs - 50;
    for (uint64_t t = 0; t <= 30000; t += 100) {
        if (t > 10000 && t < 12500) continue;
        InstrumentInput ii;
        ii.utc = UtcTime::fromUnixTimeMs(dataStartMs + t);
        ii.sow = Speed::fromKnots(double(t) / 1000, dataStartMs + t);
        iiVector.push_back(ii);
    }

    CameraClipInfo clip("clip.insv", clipStartMs, clipStartMs + 20000, nullptr, 1, 1);

    std::string movieDir = ".";
    std::list<GoProClipInfo> clipsList;
    ProgressListener progressListener;
    std::map<uint64_t, Performance> performanceVector;
    std::list<RaceData *> raceList;
    MovieProducer movieProducer(movieDir, "", clipsList, iiVector, performanceVector, raceList, progressListener);
    movieProducer.setCameraUtcOffsetMs(offsetMs);

    auto epochs = movieProducer.clipEpochs(&clip);
    ASSERT_EQ(epochs.size(), 21);   // 0 s .. 20 s
    for (size_t k = 0; k < epochs.size(); k++) {
        EXPECT_EQ(epochs[k].utc.getUnixTimeMs(), clipStartMs + offsetMs + k * 1000) << "frame " << k;
    }
    // Frame 5 holds the epoch 50 ms before its grid point
    EXPECT_NEAR(epochs[5].sow.getKnots(), 5.0, 1e-6);
    // Frames 11 and 12 fall in the gap and hold the last epoch before it
    EXPECT_NEAR(epochs[11].sow.getKnots(), 10.0, 1e-6);
    EXPECT_NEAR(epochs[12].sow.getKnots(), 10.0, 1e-6);
    // After the gap the frames are back on time
    EXPECT_NEAR(epochs[13].sow.getKnots(), 13.0, 1e-6);
}
