#ifndef SAILVUE_MOVIEPRODUCER_H
#define SAILVUE_MOVIEPRODUCER_H

#include "navcomputer/Polars.h"

#include <filesystem>
#include <list>
#include <utility>

#include "navcomputer/IProgressListener.h"
#include "Worker.h"
#include "ffmpeg/FFMpeg.h"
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
    MovieProducer(const std::string &path, const std::string &polarPath,
                  std::vector<InstrumentInput> &instrDataVector,
                  std::list<RaceData *> &raceList, IProgressListener &rProgressListener);

    void makePilotClips(std::list<CameraClipInfo *> &rCameraClipsList);
    void makeOverlaysForAllClips(std::list<CameraClipInfo *> &rCameraClipsList);
    // Instrument UTC = camera UTC + offset
    void setCameraUtcOffsetMs(int64_t offsetMs) { m_cameraUtcOffsetMs = offsetMs; }
    // Overlay frames of a clip: one epoch per second of video, at clip start + offset + k seconds
    [[nodiscard]] std::vector<InstrumentInput> clipEpochs(const CameraClipInfo *clip) const;

    // The overlay or pilot clip is there, and its record says it was made with this camera sync. Without a record it is
    // made again: it may have another sync, or be cut short by a cancelled export.
    [[nodiscard]] bool isCurrent(const std::filesystem::path &file, const CameraClipInfo &clip) const;

private:
    static std::filesystem::path partPath(const std::filesystem::path &file);
    // Puts the encoded part in the place of the file, with its record
    [[nodiscard]] bool finishFile(const std::filesystem::path &file, const CameraClipInfo &clip) const;

    int64_t m_cameraUtcOffsetMs = 0;
    bool m_stopRequested = false;

    const std::string &m_moviePath;
    IProgressListener& m_rProgressListener;
    std::vector<InstrumentInput> &m_rInstrDataVector;
    std::list<RaceData *> &m_RaceDataList;

    Polars m_polars;
};


#endif //SAILVUE_MOVIEPRODUCER_H
