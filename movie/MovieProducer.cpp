#include <algorithm>
#include <fstream>
#include "MovieProducer.h"
#include "navcomputer/IProgressListener.h"
#include "Worker.h"
#include "InstrOverlayMaker.h"
#include "PolarOverlayMaker.h"
#include "StartTimerOverlayMaker.h"
#include "utils/Caffeine.h"
#include "OverlayMaker.h"
#include "RudderOverlayMaker.h"
#include "PilotClipOverlayMaker.h"
#include "gui/Workflow.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
}

MovieProducer::MovieProducer(const std::string &path, const std::string &polarPath,
                             std::vector<InstrumentInput> &instrDataVector,
                             std::list<RaceData *> &raceList,
                             IProgressListener &rProgressListener)
  : m_moviePath(path)
    , m_rInstrDataVector(instrDataVector)
    , m_RaceDataList(raceList)
    , m_rProgressListener(rProgressListener) {
  m_polars.loadPolar(polarPath);
}

std::vector<InstrumentInput> MovieProducer::clipEpochs(const CameraClipInfo *clip) const {
  // One epoch per second of video, on an exact 1 s grid starting at the clip start.
  // The overlay is encoded at 1 fps, so frame k is shown k seconds into the clip.
  // Each grid point holds the latest instrument epoch at or before it, so gaps in the
  // instrument data don't shift the frames that follow.
  auto startUtcMs = int64_t(clip->getClipStartUtcMs()) + m_cameraUtcOffsetMs;
  auto endUtcMs = int64_t(clip->getClipEndUtcMs()) + m_cameraUtcOffsetMs;

  // First epoch at or before the clip start (or the first one after it, if there is none before)
  auto it = std::upper_bound(m_rInstrDataVector.begin(), m_rInstrDataVector.end(), startUtcMs,
                             [](int64_t utcMs, const InstrumentInput &epoch) {
                               return utcMs < int64_t(epoch.utc.getUnixTimeMs());
                             });
  if (it != m_rInstrDataVector.begin()) {
    --it;
  }

  std::vector<InstrumentInput> epochs;
  if (m_rInstrDataVector.empty() || int64_t(it->utc.getUnixTimeMs()) > endUtcMs) {
    return epochs;
  }
  for (int64_t gridUtcMs = startUtcMs; gridUtcMs <= endUtcMs; gridUtcMs += 1000) {
    while (std::next(it) != m_rInstrDataVector.end() && int64_t(std::next(it)->utc.getUnixTimeMs()) <= gridUtcMs) {
      ++it;
    }
    InstrumentInput epoch = *it;
    epoch.utc = UtcTime::fromUnixTimeMs(gridUtcMs);
    epochs.push_back(epoch);
  }
  return epochs;
}

static const char *const RECORD_CAMERA_OFFSET = "cameraUtcOffsetMs";

// The record has the whole difference of the clocks: the shift of the clip by the gyro and the offset
bool MovieProducer::isCurrent(const std::filesystem::path &file, const CameraClipInfo &clip) const {
  if (!std::filesystem::exists(file)) return false;
  const QJsonValue madeWith = Workflow::readClipRecord(file)[RECORD_CAMERA_OFFSET];
  return madeWith.isDouble() && madeWith.toInteger() == clip.getShiftMs() + m_cameraUtcOffsetMs;
}

std::filesystem::path MovieProducer::partPath(const std::filesystem::path &file) {
  return file.parent_path() / (file.stem().string() + ".part" + file.extension().string());
}

bool MovieProducer::finishFile(const std::filesystem::path &file, const CameraClipInfo &clip) const {
  // Without a record while it is replaced: better made once more than taken for current
  Workflow::writeClipRecord(file, {});
  std::error_code ec;
  std::filesystem::rename(partPath(file), file, ec);
  if (ec) {
    std::cerr << "Failed to write " << file << ": " << ec.message() << std::endl;
    return false;
  }
  if (!Workflow::writeClipRecord(file, {{RECORD_CAMERA_OFFSET, qint64(clip.getShiftMs() + m_cameraUtcOffsetMs)}}))
    std::cerr << "No record of the camera sync for " << file << ", it will be made again" << std::endl;
  return true;
}

void MovieProducer::makePilotClips(std::list<CameraClipInfo *> &rCameraClipsList) {
  Caffeine caffeine; // Prevent Mac from going to sleep while this variable is in scope
  std::filesystem::path raceFolder = std::filesystem::path(m_moviePath) / "40-PILOTS";
  std::cout << "Creating race folder " << raceFolder << std::endl;
  std::filesystem::create_directories(raceFolder);

  for (const auto &clip: rCameraClipsList) {
    int width = 1920;
    int height = 1080;

    PilotClipOverlayMaker pilotClipOverlayMaker(width, height, 0, 0);
    OverlayMaker overlayMaker(raceFolder, width, height);
    overlayMaker.addOverlayElement(pilotClipOverlayMaker);

    std::cout << "Making pilot clip for " << clip->getFileName() << std::endl;
    std::filesystem::path clipPath = std::filesystem::path(m_moviePath) / clip->getFileName();
    if (!std::filesystem::exists(clipPath)) {
      std::cerr << "Clip file " << clipPath << " does not exist, skipping" << std::endl;
      continue;
    }

    auto clipBaseName = std::filesystem::path(clip->getFileName()).filename();
    auto pilotClipName = std::filesystem::path(clip->getFileName() + ".pilot.mov").filename();
    // Skip if it is there already, made with this camera sync (delete it to regenerate)
    if (isCurrent(raceFolder / pilotClipName, *clip)) {
      std::cout << "Pilot clip " << raceFolder / pilotClipName << " is up to date, skipping" << std::endl;
      continue;
    }

    const std::vector<InstrumentInput> epochs = clipEpochs(clip);
    if (epochs.size() < 2) {
      std::cerr << "Clip file " << clipPath << " has no instrument data, skipping" << std::endl;
      continue;
    }
    uint64_t startTimeMs = epochs.front().utc.getUnixTimeMs();
    uint64_t endTimeMs = epochs.back().utc.getUnixTimeMs();
    int totalCount = 0;

    // Start timing image creation
    auto startImageGeneration = std::chrono::high_resolution_clock::now();

    EncodingProgressListener epochsProgressListener("Epochs for " +
                                                    std::filesystem::path(clip->getFileName()).filename().string(),
                                                    endTimeMs - startTimeMs,
                                                    m_rProgressListener);

    uint64_t nextEpochMs = startTimeMs;
    for (const auto &epoch: epochs) {
      if (epoch.utc.getUnixTimeMs() >= nextEpochMs) {
        epochsProgressListener.ffmpegProgress(nextEpochMs - startTimeMs);
        overlayMaker.addEpoch(epoch, true);
        nextEpochMs = epoch.utc.getUnixTimeMs() + 1000;
        totalCount++;
      }
      m_stopRequested = epochsProgressListener.isStopRequested();
      if (m_stopRequested) {
        return;
      }
    }

    if (totalCount < 2) {
      std::cerr << "Clip file " << clipPath << " has too few epochs, skipping" << std::endl;
      continue;
    }

    // End timing image creation
    auto endImageGeneration = std::chrono::high_resolution_clock::now();
    auto imageGenerationTime = std::chrono::duration_cast<std::chrono::milliseconds>(
      endImageGeneration - startImageGeneration).count();
    std::cout << "Generated " << overlayMaker.getImageQueue().size() << " frames in "
        << imageGenerationTime << "ms ("
        << (!overlayMaker.getImageQueue().empty() ? imageGenerationTime / overlayMaker.getImageQueue().size() : 0)
        << "ms per frame)" << std::endl;

    // clipEpochs() gives one epoch per second of video
    auto presentationDuration = float(totalCount);
    float overlaysFps = 1.0f;

    std::filesystem::path clipFulPathName = raceFolder / pilotClipName;

    // Convert startTimeMs from UTC to local so it matches time shown in the instrument cell
    QDateTime time = QDateTime::fromMSecsSinceEpoch(qint64(startTimeMs));
    QTimeZone tz = time.timeZone();
    int offsetSec = tz.offsetFromUtc(time);


    // Under another name until it is whole, so a cancelled export leaves the file from before
    const std::filesystem::path part = partPath(clipFulPathName);
    FFMpeg ffmpeg;
    std::cout << "Initializing encoder..." << std::endl;
    bool initSuccess = ffmpeg.initializeEncoder(
      part.string(),
      overlayMaker.getWidth(),
      overlayMaker.getHeight(),
      overlaysFps,
      startTimeMs + offsetSec * 1000
    );

    // Start timing encoding process
    auto startEncoding = std::chrono::high_resolution_clock::now();
    if (!initSuccess) {
      std::cerr << "Failed to initialize encoder for " << clipFulPathName.string() << std::endl;
      return;
    }

    uint64_t clipDurationMs = presentationDuration * 1000;
    EncodingProgressListener
        progressListener("Creating " + pilotClipName.string(), clipDurationMs, m_rProgressListener);

    // Encode all images from the queue
    std::cout << "Starting encoding of " << overlayMaker.getImageQueue().size() << " frames..." << std::endl;
    bool encodingSuccess = ffmpeg.encodeQImageSequence(overlayMaker.getImageQueue(), overlaysFps, progressListener);

    // End timing encoding process
    auto endEncoding = std::chrono::high_resolution_clock::now();
    auto encodingTime = std::chrono::duration_cast<std::chrono::milliseconds>(
      endEncoding - startEncoding).count();
    std::cout << "Encoded " << overlayMaker.getImageQueue().size() << " frames in "
        << encodingTime << "ms ("
        << (overlayMaker.getImageQueue().size() > 0 ? encodingTime / overlayMaker.getImageQueue().size() : 0)
        << "ms per frame)" << std::endl;

    if (!encodingSuccess) {
      std::cerr << "Failed to encode image sequence" << std::endl;
      m_stopRequested = true;
      std::filesystem::remove(part);
      return;
    }

    m_stopRequested = progressListener.isStopRequested();

    if (m_stopRequested) {
      std::filesystem::remove(part);
      return;
    }
    if (!finishFile(clipFulPathName, *clip)) {
      return;
    }
  }
}

void MovieProducer::makeOverlaysForAllClips(std::list<CameraClipInfo *> &rCameraClipsList) {
  Caffeine caffeine; // Prevent Mac from going to sleep while this variable is in scope
  std::filesystem::path raceFolder = std::filesystem::path(m_moviePath) / "50-INSTR-OVERLAYS";
  std::cout << "Creating race folder " << raceFolder << std::endl;
  std::filesystem::create_directories(raceFolder);

  uint64_t gunIdx = UINT64_MAX;

  // Determine the start time by iteartin over all chapters in all races and finding the one that has type == RaceStart
  for (auto &race : m_RaceDataList) {
    for (auto &chapter : race->getChapters()) {
      if (chapter->getChapterType() == ChapterTypes::START) {
        gunIdx = chapter->getGunIdx();
        break;
      }
    }
    if (gunIdx != UINT64_MAX) {
      break;
    }
  }

  for (const auto &clip: rCameraClipsList) {
    int movieWidth = 1920;
    int movieHeight = 1080;

    int instr_ovl_width = movieWidth;
    int instrOvlHeight = 128;

    int polar_ovl_width = 400;
    int polar_ovl_height = polar_ovl_width;

    int rudder_ovl_width = 400;
    int rudder_ovl_height = 200;

    int timerHeight = 256;
    int timerWidth = 360;
    int timerX = -1; // Right aligned

    InstrOverlayMaker instrOverlayMaker(m_rInstrDataVector, instr_ovl_width, instrOvlHeight, 0,
                                        movieHeight - instrOvlHeight);
    instrOverlayMaker.initHistory(m_rInstrDataVector);

    PolarOverlayMaker polarOverlayMaker(m_polars, m_rInstrDataVector, polar_ovl_width, polar_ovl_height, 0, 0);
    polarOverlayMaker.initHistory(m_rInstrDataVector);

    RudderOverlayMaker rudderOverlayMaker(rudder_ovl_width, rudder_ovl_height, 0, polar_ovl_height);
    rudderOverlayMaker.initHistory(m_rInstrDataVector);

    StartTimerOverlayMaker startTimerOverlayMaker(m_polars, m_rInstrDataVector, timerWidth, timerHeight, timerX, 0);
    startTimerOverlayMaker.initStartEpochs(gunIdx);

    OverlayMaker overlayMaker(raceFolder, movieWidth, movieHeight);

    overlayMaker.addOverlayElement(instrOverlayMaker);
    overlayMaker.addOverlayElement(polarOverlayMaker);
    overlayMaker.addOverlayElement(rudderOverlayMaker);
    overlayMaker.addOverlayElement(startTimerOverlayMaker);


    std::cout << "Making overlay for " << clip->getFileName() << std::endl;
    std::filesystem::path clipPath = std::filesystem::path(m_moviePath) / clip->getFileName();
    if (!std::filesystem::exists(clipPath)) {
      std::cerr << "Clip file " << clipPath << " does not exist, skipping" << std::endl;
      continue;
    }

    auto clipBaseName = std::filesystem::path(clip->getFileName()).filename();
    auto pilotClipName = std::filesystem::path(clip->getFileName() + ".overlay.mov").filename();
    std::filesystem::path clipFulPathName = raceFolder / pilotClipName;
    // Skip if it is there already, made with this camera sync (delete it to regenerate)
    if (isCurrent(clipFulPathName, *clip)) {
      std::cout << "Overlay clip " << clipFulPathName << " is up to date, skipping" << std::endl;
      continue;
    }


    const std::vector<InstrumentInput> epochs = clipEpochs(clip);
    if (epochs.size() < 2) {
      std::cerr << "Clip file " << clipPath << " has no instrument data, skipping" << std::endl;
      continue;
    }
    uint64_t startTimeMs = epochs.front().utc.getUnixTimeMs();
    uint64_t endTimeMs = epochs.back().utc.getUnixTimeMs();
    int totalCount = 0;

    // Start timing image creation
    auto startImageGeneration = std::chrono::high_resolution_clock::now();

    EncodingProgressListener epochsProgressListener("Epochs for " +
                                                    std::filesystem::path(clip->getFileName()).filename().string(),
                                                    endTimeMs - startTimeMs,
                                                    m_rProgressListener);

    uint64_t nextEpochMs = startTimeMs;
    for (const auto &epoch: epochs) {
      if (epoch.utc.getUnixTimeMs() >= nextEpochMs) {
        epochsProgressListener.ffmpegProgress(nextEpochMs - startTimeMs);
        overlayMaker.addEpoch(epoch, true);
        nextEpochMs = epoch.utc.getUnixTimeMs() + 1000;
        totalCount++;
      }
      m_stopRequested = epochsProgressListener.isStopRequested();
      if (m_stopRequested) {
        return;
      }
    }

    if (totalCount < 2) {
      std::cerr << "Clip file " << clipPath << " has too few epochs, skipping" << std::endl;
      continue;
    }

    // End timing image creation
    auto endImageGeneration = std::chrono::high_resolution_clock::now();
    auto imageGenerationTime = std::chrono::duration_cast<std::chrono::milliseconds>(
      endImageGeneration - startImageGeneration).count();
    std::cout << "Generated " << overlayMaker.getImageQueue().size() << " frames in "
        << imageGenerationTime << "ms ("
        << (!overlayMaker.getImageQueue().empty() ? imageGenerationTime / overlayMaker.getImageQueue().size() : 0)
        << "ms per frame)" << std::endl;

    // clipEpochs() gives one epoch per second of video
    auto presentationDuration = float(totalCount);
    float overlaysFps = 1.0f;


    // Convert startTimeMs from UTC to local so it matches time shown in the instrument cell
    QDateTime time = QDateTime::fromMSecsSinceEpoch(qint64(startTimeMs));
    QTimeZone tz = time.timeZone();
    int offsetSec = tz.offsetFromUtc(time);


    // Under another name until it is whole, so a cancelled export leaves the file from before
    const std::filesystem::path part = partPath(clipFulPathName);
    FFMpeg ffmpeg;
    std::cout << "Initializing encoder..." << std::endl;
    bool initSuccess = ffmpeg.initializeEncoder(
      part.string(),
      overlayMaker.getWidth(),
      overlayMaker.getHeight(),
      overlaysFps,
      startTimeMs + offsetSec * 1000
    );

    // Start timing encoding process
    auto startEncoding = std::chrono::high_resolution_clock::now();
    if (!initSuccess) {
      std::cerr << "Failed to initialize encoder for " << clipFulPathName.string() << std::endl;
      return;
    }

    uint64_t clipDurationMs = presentationDuration * 1000;
    EncodingProgressListener
        progressListener("Creating " + pilotClipName.string(), clipDurationMs, m_rProgressListener);

    // Encode all images from the queue
    std::cout << "Starting encoding of " << overlayMaker.getImageQueue().size() << " frames..." << std::endl;
    bool encodingSuccess = ffmpeg.encodeQImageSequence(overlayMaker.getImageQueue(), overlaysFps, progressListener);

    // End timing encoding process
    auto endEncoding = std::chrono::high_resolution_clock::now();
    auto encodingTime = std::chrono::duration_cast<std::chrono::milliseconds>(
      endEncoding - startEncoding).count();
    std::cout << "Encoded " << overlayMaker.getImageQueue().size() << " frames in "
        << encodingTime << "ms ("
        << (overlayMaker.getImageQueue().size() > 0 ? encodingTime / overlayMaker.getImageQueue().size() : 0)
        << "ms per frame)" << std::endl;

    if (!encodingSuccess) {
      std::cerr << "Failed to encode image sequence" << std::endl;
      m_stopRequested = true;
      std::filesystem::remove(part);
      return;
    }

    m_stopRequested = progressListener.isStopRequested();

    if (m_stopRequested) {
      std::filesystem::remove(part);
      return;
    }
    if (!finishFile(clipFulPathName, *clip)) {
      return;
    }
  }
}

bool checkProResAvailable() {
  const AVCodec *codec = avcodec_find_encoder_by_name("prores_ks");
  if (!codec) {
    std::cerr << "ProRes codec not available. Please install or verify your FFmpeg build includes ProRes support." <<
        std::endl;
    return false;
  }
  return true;
}

bool EncodingProgressListener::ffmpegProgress(uint64_t msEncoded) {
  int progress = int(msEncoded * 100 / m_totalDurationMs);
  if (m_prevPercent != progress) {
    uint64_t secEncoded = msEncoded / 1000;
    uint64_t seconds = secEncoded / 60;
    uint64_t minutes = secEncoded % 60;

    std::ostringstream oss;
    oss << std::setw(2) << std::setfill('0') << seconds << ":" << std::setw(2) << std::setfill('0') << minutes;

    m_rProgressListener.progress(m_prefix + " " + oss.str() + " encoded", progress);
    m_stopRequested = m_rProgressListener.stopRequested();
    return m_stopRequested;
  } else {
    return false;
  }
}
