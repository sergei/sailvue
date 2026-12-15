#ifndef SAILVUE_MOVIEPRODUCER_H
#define SAILVUE_MOVIEPRODUCER_H

#include "navcomputer/Polars.h"

#include <list>
#include <utility>

#include "navcomputer/IProgressListener.h"
#include "Worker.h"
#include "ffmpeg/FFMpeg.h"
#include "TargetsOverlayMaker.h"
#include "OverlayMaker.h"

class EncodingProgressListener : public FfmpegProgressListener{
public:
    EncodingProgressListener(std::string mPrefix, const uint64_t mTotalDurationMs,
                             IProgressListener &rProgressListener)
    :m_prefix(std::move(mPrefix)), m_totalDurationMs (mTotalDurationMs), m_rProgressListener(rProgressListener)
    {
        m_prevPercent = -1;
    }
    [[nodiscard]] bool isStopRequested() const { return m_stopRequested; };
    bool ffmpegProgress(uint64_t msEncoded) override;

private:
    const std::string m_prefix;
    const uint64_t m_totalDurationMs;
    IProgressListener &m_rProgressListener;
    bool m_stopRequested=false;
private:
    int m_prevPercent = -1;
};

class MovieProducer  {
public:
    MovieProducer(const std::string &path, const std::string &polarPath, std::list<GoProClipInfo> &clipsList,
                  std::vector<InstrumentInput> &instrDataVector, std::map<uint64_t, Performance> &performanceVector,
                  std::list<RaceData *> &raceList, IProgressListener &rProgressListener);

    void produce();
    void makePilotClips(std::list<CameraClipInfo *> &rCameraClipsList);
    void makeOverlaysForAllClips(std::list<CameraClipInfo *> &rCameraClipsList);
    std::string produceChapter(OverlayMaker &overlayMaker, Chapter &chapter, int chapterNum, int totalChapters);
    // Instrument UTC = camera UTC + offset
    void setCameraUtcOffsetMs(int64_t offsetMs) { m_cameraUtcOffsetMs = offsetMs; }
    // Overlay frames of a clip: one epoch per second of video, at clip start + offset + k seconds
    [[nodiscard]] std::vector<InstrumentInput> clipEpochs(const CameraClipInfo *clip) const;

private:
    void findGoProClipFragments(std::list<ClipFragment> &clipFragments, uint64_t startUtcMs, uint64_t stopUtcMs);
    void makeRaceVideo(const std::filesystem::path &raceFolder, std::list<std::string> &chaptersList);
    void makeChapterDescription(std::ofstream &df, const Chapter *chapter, uint64_t sec) ;
    bool isClipCacheValid(const std::filesystem::path &summaryFile, Chapter &chapter);

private:

    int64_t m_cameraUtcOffsetMs = 0;
    bool m_stopRequested = false;
    uint64_t m_totalRaceDuration = 0;

    const std::string &m_moviePath;
    IProgressListener& m_rProgressListener;
    std::list<GoProClipInfo> &m_rGoProClipInfoList;
    std::vector<InstrumentInput> &m_rInstrDataVector;
    std::map<uint64_t, Performance> &m_rPerformanceVector;
    std::list<RaceData *> &m_RaceDataList;

    Polars m_polars;

    static void makeSummaryFile(const std::filesystem::path &summaryFile, const Chapter &chapter) ;
};


#endif //SAILVUE_MOVIEPRODUCER_H
