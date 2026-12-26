#include "movie/MovieProducer.h" // WTF Should be the first file otherwise the Eigen compilation fails

#include <QCoreApplication>
#include <QUrl>
#include <QStandardPaths>
#include <qsettings.h>
#include "Worker.h"
#include "navcomputer/CourseEvents.h"
#include "n2k/YdvrReader.h"
#include "Settings.h"
#include "navcomputer/TimeDeltaComputer.h"
#include "Project.h"
#include "navcomputer/Calibration.h"
#include "n2k/ExpeditionReader.h"
#include "adobe_premiere/PremiereManifest.h"
#include "Workflow.h"
#include "adobe_premiere/RaceFacts.h"
#include "Insta360/Insta360.h"
#include "Insta360/Insta360Gyro.h"
#include "navcomputer/GyroSync.h"
#include "movie/MapSource.h"
#include "movie/CurrentSource.h"
#include "movie/RouteAnimationMaker.h"
#include "movie/RaceAnimationMaker.h"
#include "movie/MarkCloseUpMaker.h"
#include "n2k/AisReader.h"
#include "navcomputer/RaceTrackFilter.h"
#include "navcomputer/RaceTracksSettings.h"

#include <map>
#include <cmath>
#include <cstdint>

void Worker::readData(const QString &insta360Dir, const QString &logsType, const QString &nmeaDir, const QString &polarFile, bool bIgnoreCache){
    std::cout << "insta360Dir " + insta360Dir.toStdString() << std::endl;
    std::cout << "logsType " + nmeaDir.toStdString() << std::endl;
    std::cout << "nmeaDir " + nmeaDir.toStdString() << std::endl;
    std::cout << "polarFile " + polarFile.toStdString() << std::endl;

    std::string stYdvrDir = QUrl(nmeaDir).toLocalFile().toStdString();
    const std::string &stInsta360Dir = QUrl(insta360Dir).toLocalFile().toStdString();

    std::string stCacheDir = "/tmp/sailvue";

    bool bSummaryOnly = false;
    bool bMappingOnly = false;

    QSettings settings;
    QString pgnSrcCsvPath = settings.value(SETTINGS_KEY_PGN_CSV, "").toString();
    std::string stPgnSrcCsv;

    double twaOffset = Project::twaOffset();
    Calibration calibration(twaOffset);

    if ( !pgnSrcCsvPath.isEmpty() ){
        stPgnSrcCsv = QUrl(pgnSrcCsvPath).toLocalFile().toStdString();
    } else {
        std::cerr << "No PGN sources file found" << std::endl;
        return;
    }

    if ( bIgnoreCache ){
        std::cout << "Deleting cached files" << std::endl;
        std::filesystem::remove_all(stCacheDir);
    }

    InstrDataReader * reader = nullptr;
    bool useExpedition = logsType == "EXPEDITION";
    if ( useExpedition ){
        ExpeditionReader *expReader = new ExpeditionReader(stYdvrDir, stCacheDir,   *this);
        reader = expReader;
    }else{
        YdvrReader *ydvrReader = new YdvrReader(stYdvrDir, stCacheDir, stPgnSrcCsv, bSummaryOnly, bMappingOnly,  *this);
        reader = ydvrReader;
    }

    int pointsCount = 0;
    int clipCount = 0;
    if (!stInsta360Dir.empty() ) {

        m_pCamera = new Insta360(*reader, *this);
        m_pCamera->processClipsDir(stInsta360Dir, stCacheDir);

        m_rInstrDataVector.clear();
        m_rCameraClipsList.clear();
        for (auto clip: m_pCamera->getClipList()) {
            m_rCameraClipsList.push_back(clip);
            clipCount++;
            for (auto &ii: *clip->getInstrData()) {
                calibration.calibrate(ii);
                m_rInstrDataVector.push_back(ii);
                pointsCount++;
            }
        }
        syncCameraClips();
    }

    // Make performance vector the same size as the instr data vector
    m_rPerformanceMap.clear();

    delete reader;

    std::cout << "clipCount " << clipCount << std::endl;
    std::cout << "pointsCount " << pointsCount << std::endl;

    emit pathAvailable();

}

void Worker::syncCameraClips() {
  std::vector<CameraClipInfo *> clips;
  std::vector<GyroTrack> tracks;
  int done = 0;
  for (auto clip: m_rCameraClipsList) {
    progress("Syncing the camera by its gyro", 100 * done++ / int(m_rCameraClipsList.size()));
    std::string error;
    if (auto track = Insta360Gyro::read(clip->getFileName(), error)) {
      track->startUtcMs = int64_t(clip->getClipStartUtcMs());   // As the clip has it: what the offset is added to
      clips.push_back(clip);
      tracks.push_back(std::move(*track));
    } else {
      std::cerr << "Gyro sync: " << clip->getFileName() << " " << error << std::endl;
    }
  }
  const auto result = GyroSync::match(tracks, m_rInstrDataVector);
  for (size_t i = 0; i < clips.size(); i++) {
    clips[i]->gyroOffsetMs = result.offsetMs[i];
    std::cout << "Gyro sync: " << clips[i]->getFileName() << " "
              << (result.offsetMs[i] ? std::to_string(*result.offsetMs[i]) + " ms" : std::string("no match")) << std::endl;
  }
  std::cout << "Gyro sync: " << result.pieces << " pieces matched, spread " << result.spreadSec << " s" << std::endl;
  progress("Syncing the camera by its gyro", 100);
}

void Worker::stopWork() {
    std::cout << "stopWork " << std::endl;
    b_keepRunning = false;
}

void Worker::progress(const std::string &state, int progress) {
    emit ProgressStatus(QString::fromStdString(state), progress);
}

bool Worker::stopRequested() {
    QCoreApplication::processEvents();
    return !b_keepRunning;
}

std::list<CameraClipInfo *> Worker::raceClips(qint64 raceStartIdx, qint64 raceEndIdx) const {
  std::list<CameraClipInfo *> clips;
  if (raceStartIdx < 0 || raceEndIdx >= qint64(m_rInstrDataVector.size()) || raceStartIdx > raceEndIdx) {
    return clips;
  }
  auto raceStartUtcMs = int64_t(m_rInstrDataVector[raceStartIdx].utc.getUnixTimeMs());
  auto raceEndUtcMs = int64_t(m_rInstrDataVector[raceEndIdx].utc.getUnixTimeMs());
  int64_t offsetMs = Project::cameraUtcOffset();
  for (auto clip: m_rCameraClipsList) {
    auto clipStartUtcMs = int64_t(clip->getClipStartUtcMs()) + offsetMs;
    auto clipEndUtcMs = int64_t(clip->getClipEndUtcMs()) + offsetMs;
    if (clipStartUtcMs < raceEndUtcMs && clipEndUtcMs > raceStartUtcMs) {
      clips.push_back(clip);
    }
  }
  return clips;
}

void Worker::exportPremiere(const QString &moviePathUrl, const QString &prprojUrl, const QString &polarUrl,
                            int cameraUtcOffsetMs, const QString &projectName,
                            qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route,
                            const QJsonObject &raceJob, const QString &raceInfoUrl, const QJsonObject &voiceover) {
  std::cout << "exportPremiere " << moviePathUrl.toStdString() << " -> " << prprojUrl.toStdString() << std::endl;

  std::string moviePath = QUrl(moviePathUrl).toLocalFile().toStdString();
  std::string polarPath = QUrl(polarUrl).toLocalFile().toStdString();
  std::filesystem::path prprojFile = PremiereManifest::prprojPathFor(QUrl(prprojUrl).toLocalFile().toStdString());
  auto manifestFile = PremiereManifest::manifestPathFor(prprojFile);

  std::filesystem::path templateFile = PremiereManifest::templatePath();

  b_keepRunning = true;
  emit exportPremiereStarted();

  // Check before the long overlay/pilot generation
  if (std::filesystem::exists(prprojFile)) {
    emit exportPremiereFinished(moviePathUrl, QString("Export refused: %1 already exists. Choose a different name.")
        .arg(QString::fromStdString(prprojFile.string())));
    return;
  }
  if (!std::filesystem::exists(templateFile)) {
    emit exportPremiereFinished(moviePathUrl, QString("Export failed: template %1 not found.")
        .arg(QString::fromStdString(templateFile.string())));
    return;
  }

  std::list<CameraClipInfo *> clips = raceClips(raceStartIdx, raceEndIdx);
  if (clips.empty()) {
    emit exportPremiereFinished(moviePathUrl, "Export failed: no clips in the current race.");
    return;
  }

  computeStats(polarUrl);

  // Overlays and pilot clips are made only if they don't exist yet, or were made with another camera sync
  MovieProducer movieProducer(moviePath, polarPath, m_rInstrDataVector, m_RaceDataList, *this);
  movieProducer.setCameraUtcOffsetMs(Project::cameraUtcOffset());
  movieProducer.makeOverlaysForAllClips(clips);
  movieProducer.makePilotClips(clips);

  std::vector<std::string> warnings;

  // The route animation is made if the project has a route and the clip doesn't exist, or is out of date
  std::optional<std::string> routeClip;
  if (!SailedRoute::fromJson(route).isEmpty()) {
    auto routePath = RouteAnimationMaker::clipPath(moviePath);
    QString routeMessage;
    if (Workflow::clipIsCurrent(routePath, route) || renderRouteAnimation(moviePath, route, routeMessage)) {
      routeClip = routePath.string();
    } else {
      warnings.push_back(routeMessage.toStdString());
      if (std::filesystem::exists(routePath)) routeClip = routePath.string();   // The old one, still whole
    }
  }

  // The race animation is made if boats were picked for it and the clip doesn't exist, or is out of date
  std::optional<std::string> raceClip;
  if (!raceJob.isEmpty()) {
    auto racePath = RaceAnimationMaker::clipPath(moviePath);
    QString raceMessage;
    if (Workflow::clipIsCurrent(racePath, raceJob) || renderRaceAnimation(moviePath, raceJob, raceMessage)) {
      raceClip = racePath.string();
    } else {
      warnings.push_back(raceMessage.toStdString());
      if (std::filesystem::exists(racePath)) raceClip = racePath.string();
    }
  }

  if (stopRequested()) {   // No project with overlays or maps missing
    emit exportPremiereFinished(moviePathUrl, "Export cancelled");
    return;
  }

  QString message, madeManifest;
  try {
    QJsonObject extra;
    if (!voiceover.isEmpty()) extra["voiceover"] = voiceover;
    const size_t clipCount = writeCut(prprojFile, moviePath, clips, cameraUtcOffsetMs, projectName, raceStartIdx,
                                      raceEndIdx, route, raceJob, raceInfoUrl, routeClip, raceClip, extra, true, warnings);
    std::filesystem::copy_file(templateFile, prprojFile);
    message = QString("Created %1 with %2 clips%3.\nOpen it in Premiere Pro and click 'Build First Cut from sailvue' in SailvuePanel.")
        .arg(QString::fromStdString(prprojFile.string())).arg(clipCount)
        .arg(voiceover.isEmpty() ? QString() : QString(" and %1 lines of narration").arg(voiceover["lines"].toArray().size()));
    for (const auto &w: warnings) message += "\n" + QString::fromStdString(w);
    madeManifest = QString::fromStdString(manifestFile.string());
  } catch (const std::exception &e) {
    message = QString("Export failed: ") + e.what();
  }

  emit exportPremiereFinished(moviePathUrl, message, madeManifest);
}

void Worker::planCut(const QString &planFile, const QString &moviePathUrl, int cameraUtcOffsetMs, const QString &projectName,
                     qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route, const QJsonObject &raceJob,
                     const QString &raceInfoUrl) {
  b_keepRunning = true;
  const std::filesystem::path moviePath = QUrl(moviePathUrl).toLocalFile().toStdString();
  auto clips = raceClips(raceStartIdx, raceEndIdx);
  if (clips.empty()) {
    emit cutPlanned("There are no camera clips in the current race", {});
    return;
  }
  // The export will make the map clips that are missing or out of date: with the lengths they are set to
  QJsonObject extra;
  std::optional<std::string> routeClip, raceClip;
  if (auto sailedRoute = SailedRoute::fromJson(route); !sailedRoute.isEmpty()) {
    auto path = RouteAnimationMaker::clipPath(moviePath);
    routeClip = path.string();
    if (!Workflow::clipIsCurrent(path, route)) extra["routeSec"] = sailedRoute.animation().durationSec;
  }
  if (!raceJob.isEmpty()) {
    auto path = RaceAnimationMaker::clipPath(moviePath);
    raceClip = path.string();
    if (!Workflow::clipIsCurrent(path, raceJob))
      extra["raceSec"] = RaceTracksSettings::fromJson(raceJob["settings"].toObject()).durationSec;
  }
  std::vector<std::string> warnings;
  QString error;
  const std::filesystem::path stem = QString(planFile).replace(".sailvue-premiere.json", ".prproj").toStdString();
  try {
    std::filesystem::remove(RaceFacts::pathFor(stem));   // Never those of an earlier plan
    writeCut(stem, moviePath, clips, cameraUtcOffsetMs, projectName, raceStartIdx, raceEndIdx, route, raceJob,
             raceInfoUrl, routeClip, raceClip, extra, false, warnings);
    if (!std::filesystem::exists(RaceFacts::pathFor(stem)))
      error = "The cut was not planned: " + QString::fromStdString(warnings.back());
  } catch (const std::exception &e) {
    error = QString("The cut was not planned: ") + e.what();
  }
  if (stopRequested()) error = "Cancelled";
  QStringList texts;
  for (const auto &w: warnings) texts << QString::fromStdString(w);
  emit cutPlanned(error, texts);
}

size_t Worker::writeCut(const std::filesystem::path &prprojFile, const std::filesystem::path &produceFolder,
                        const std::list<CameraClipInfo *> &clips, int cameraUtcOffsetMs, const QString &projectName,
                        qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route, const QJsonObject &raceJob,
                        const QString &raceInfoUrl, const std::optional<std::string> &routeClip,
                        const std::optional<std::string> &raceClip, const QJsonObject &extra, bool overlaysMade,
                        std::vector<std::string> &warnings) {
  std::filesystem::create_directories(prprojFile.parent_path());

  // Chapters and notes of the current race
  std::list<Chapter *> chapters;
  CrewNotes notes;
  for (auto race: m_RaceDataList) {
    if (qint64(race->getStartIdx()) == raceStartIdx && qint64(race->getEndIdx()) == raceEndIdx) {
      for (auto chapter: race->getChapters()) {
        chapters.push_back(chapter);
      }
      notes = CrewNotes::of(*race, m_rInstrDataVector);
    }
  }

  auto manifestClips = PremiereManifest::build(chapters, m_rInstrDataVector, clips, produceFolder,
                                               cameraUtcOffsetMs, &warnings, overlaysMade);

  // The race animation in pieces between our mark roundings, the camera clips split around them
  std::vector<CutEntry> cut;
  RaceCutInfo cutInfo;
  if (raceClip) cut = raceCut(raceJob, chapters, manifestClips, cameraUtcOffsetMs, warnings, &cutInfo);
  writeRaceFacts(prprojFile, projectName.toStdString(), raceStartIdx, raceEndIdx, chapters, route, cameraUtcOffsetMs,
                 cutInfo, QUrl(raceInfoUrl).toLocalFile().toStdString(), notes, warnings);
  for (const auto &w: warnings) {
    std::cerr << "exportPremiere: " << w << std::endl;
  }
  PremiereManifest::write(manifestClips, PremiereManifest::manifestPathFor(prprojFile), projectName.toStdString(),
                          produceFolder, routeClip, raceClip, cut, extra);
  return manifestClips.size();
}

static std::filesystem::path tileCacheDir() {
  return std::filesystem::path(QStandardPaths::writableLocation(QStandardPaths::CacheLocation).toStdString()) / "map-tiles";
}

static std::filesystem::path currentsCacheDir() {
  return std::filesystem::path(QStandardPaths::writableLocation(QStandardPaths::CacheLocation).toStdString()) / "currents";
}

bool Worker::addCurrents(MapAnimation &maker, const CurrentStyle &style, QString &note) {
  if (!style.show) return true;
  auto [from, to] = maker.currentsWindow();
  if (from > to) {
    note = "No currents: add a start chapter with the gun time to the race";
    return true;
  }
  CurrentSource source(currentsCacheDir(), CurrentSource::apiKey(), CurrentSource::archiveDir());
  std::string message;
  progress("Loading tidal currents", 0);
  auto field = source.fetch(maker.area(), from, to, [this](int64_t done, int64_t total) {
    progress("Downloading tidal currents", total > 0 ? int(done * 100 / total) : 0);
    return stopRequested();
  }, message);
  if (stopRequested()) return false;
  note = QString::fromStdString(message);
  maker.setCurrents(field, style);
  return true;
}

void Worker::downloadCurrents(const QJsonObject &route) {
  b_keepRunning = true;
  SailedRoute sailedRoute = SailedRoute::fromJson(route);
  if (sailedRoute.isEmpty()) {
    emit currentsDownloaded("Import the route first");
    return;
  }
  double lat = 0, lon = 0;
  for (const auto &p: sailedRoute.points()) {
    lat += p.lat / double(sailedRoute.points().size());
    lon += p.lon / double(sailedRoute.points().size());
  }
  CurrentSource source(currentsCacheDir(), CurrentSource::apiKey(), CurrentSource::archiveDir());
  std::string error;
  std::string dataset = source.datasetFor(lat, lon, error);
  if (dataset.empty()) {
    emit currentsDownloaded(QString::fromStdString(error));
    return;
  }
  progress("Downloading tidal currents", 0);
  bool ok = source.download(dataset, [this](int64_t done, int64_t total) {
    progress("Downloading tidal currents", total > 0 ? int(done * 100 / total) : 0);
    return stopRequested();
  }, error);
  progress("Tidal currents", 100);
  if (!ok) {
    emit currentsDownloaded("Currents not downloaded: " + QString::fromStdString(error));
    return;
  }
  // The days now in the cache
  std::vector<std::string> days;
  for (const auto &e: std::filesystem::directory_iterator(source.datasetDir(dataset))) {
    if (e.path().extension() == ".grb") days.push_back(e.path().stem().string());
  }
  std::sort(days.begin(), days.end());
  QString message = QString("Currents of %1 downloaded").arg(QString::fromStdString(dataset));
  if (!days.empty()) {
    message += QString(", kept for %1 to %2").arg(QString::fromStdString(days.front()), QString::fromStdString(days.back()));
  }
  emit currentsDownloaded(message);
}

bool Worker::renderRouteAnimation(const std::filesystem::path &produceFolder, const QJsonObject &route, QString &message) {
  SailedRoute sailedRoute = SailedRoute::fromJson(route);
  if (sailedRoute.isEmpty()) {
    message = "The project has no route. Choose its course GPX in File > Project settings.";
    return false;
  }

  UsgsImagerySource source(tileCacheDir());
  RouteAnimationParams params = sailedRoute.animation();
  params.gunUtcMs = route["gunUtcMs"].toInteger(-1);
  RouteAnimationMaker maker(sailedRoute, params);
  QString currentsNote;
  if (!addCurrents(maker, params.currents, currentsNote)) {
    message = "Route animation stopped";
    return false;
  }
  progress("Downloading satellite imagery", 0);
  bool loaded = maker.loadMap(source, [this](int done, int total) {
    progress("Downloading satellite imagery", done * 100 / std::max(1, total));
    return stopRequested();
  });
  if (!loaded) {
    message = "Route animation stopped";
    return false;
  }

  auto movPath = RouteAnimationMaker::clipPath(produceFolder);
  auto durationMs = uint64_t(sailedRoute.animation().durationSec * 1000);
  EncodingProgressListener listener("Rendering route animation", std::max<uint64_t>(1, durationMs), *this);
  if (!maker.render(movPath, listener)) {
    message = listener.isStopRequested() ? "Route animation stopped" : "Route animation failed, see the log";
    return false;
  }

  Workflow::writeClipRecord(movPath, route["record"].toObject());
  message = QString("Created %1").arg(QString::fromStdString(movPath.string()));
  if (maker.mosaic().missingTiles > 0) {
    message += QString("\n%1 of %2 imagery tiles were missing (offline, or outside the US) and are drawn as plain water.")
        .arg(maker.mosaic().missingTiles).arg(maker.mosaic().totalTiles);
  }
  if (!currentsNote.isEmpty()) message += "\n" + currentsNote;
  return true;
}

void Worker::makeRouteAnimation(const QString &produceFolder, const QJsonObject &route) {
  b_keepRunning = true;
  emit exportStarted();
  std::filesystem::path folder = QUrl(produceFolder).toLocalFile().toStdString();
  // Render again on request: the old clip is replaced only once the new one is complete
  QString message;
  renderRouteAnimation(folder, route, message);
  emit exportFinished(message);
}

void Worker::previewRouteAnimation(const QJsonObject &route, const QString &pngPath) {
  b_keepRunning = true;
  SailedRoute sailedRoute = SailedRoute::fromJson(route);
  if (sailedRoute.isEmpty()) {
    emit routePreviewReady("", "The project has no route");
    return;
  }
  UsgsImagerySource source(tileCacheDir());
  RouteAnimationParams params = sailedRoute.animation();
  params.gunUtcMs = route["gunUtcMs"].toInteger(-1);
  RouteAnimationMaker maker(sailedRoute, params);
  QString currentsNote;
  addCurrents(maker, params.currents, currentsNote);
  maker.loadMap(source);
  // The first frame: the whole course, as framed by the rotation
  QImage img = maker.frame(0);
  if (!img.save(pngPath)) {
    emit routePreviewReady("", "Cannot write " + pngPath);
    return;
  }
  QStringList notes;
  if (maker.mosaic().missingTiles > 0) {
    notes << QString("%1 of %2 imagery tiles missing").arg(maker.mosaic().missingTiles).arg(maker.mosaic().totalTiles);
  }
  if (!currentsNote.isEmpty()) notes << currentsNote;
  QString message = notes.join("\n");
  emit routePreviewReady(QUrl::fromLocalFile(pngPath).toString(), message);
}

// ---- Race animation ----

static std::filesystem::path aisCacheDir() {
  return std::filesystem::path(QStandardPaths::writableLocation(QStandardPaths::CacheLocation).toStdString()) / "ais";
}

bool Worker::loadAisTracks(const QJsonObject &job, bool ignoreCache, QString &message) {
  std::string ydvrDir = job["ydvrDir"].toString().toStdString();
  auto settings = RaceTracksSettings::fromJson(job["settings"].toObject());
  auto gun = job["gunUtcMs"].toInteger();
  auto raceEnd = job["raceEndUtcMs"].toInteger();
  // Read a generous window, in 30 min steps, so a small change of the start window needs no new read
  auto beforeMin = std::max<int64_t>(60, (int64_t(std::ceil((settings.startBeforeMin + 10) / 30)) * 30));
  auto start = uint64_t(gun - beforeMin * 60000);
  auto end = uint64_t(std::max(raceEnd, gun) + 30 * 60000);
  std::string key = ydvrDir + "|" + std::to_string(start) + "|" + std::to_string(end);

  if (!ignoreCache && key == m_aisKey && !m_aisTracks.empty()) return true;

  std::stringstream name;
  name << std::hex << std::hash<std::string>{}(key) << ".csv";
  auto cacheFile = aisCacheDir() / name.str();
  m_aisKey.clear();
  m_aisTracks.clear();
  if (!ignoreCache && std::filesystem::exists(cacheFile) && AisTracks::readCsv(cacheFile, m_aisTracks)) {
    std::cout << "AIS: " << m_aisTracks.size() << " targets from " << cacheFile << std::endl;
  } else {
    if (!std::filesystem::is_directory(ydvrDir)) {
      message = QString("YDVR folder %1 not found").arg(QString::fromStdString(ydvrDir));
      return false;
    }
    AisReader reader(*this);
    if (!reader.read(ydvrDir, start, end, m_aisTracks)) {
      message = "Reading AIS stopped";
      m_aisTracks.clear();
      return false;
    }
    AisTracks::writeCsv(cacheFile, m_aisTracks);
    std::cout << "AIS: " << m_aisTracks.size() << " targets read, cached in " << cacheFile << std::endl;
  }
  if (m_aisTracks.empty()) {
    message = "No AIS targets in the YDVR files around the race";
    return false;
  }
  m_aisKey = key;
  return true;
}

std::vector<AisPoint> Worker::ownTrack(qint64 raceStartIdx, qint64 raceEndIdx) const {
  if (raceEndIdx < 0) return {};
  return CourseEventsFinder::ownTrack(m_rInstrDataVector, uint64_t(std::max<qint64>(0, raceStartIdx)), uint64_t(raceEndIdx));
}

void Worker::findRaceTracks(const QJsonObject &job, bool ignoreCache) {
  b_keepRunning = true;
  QString message;
  QVariantList boats;
  if (!loadAisTracks(job, ignoreCache, message)) {
    emit raceTracksFound(boats, message);
    return;
  }
  SailedRoute route = SailedRoute::fromJson(job["route"].toObject());
  auto settings = RaceTracksSettings::fromJson(job["settings"].toObject());
  RaceTrackFilterParams fp;
  fp.gunUtcMs = job["gunUtcMs"].toInteger();
  fp.startBeforeMin = settings.startBeforeMin;
  fp.startAfterMin = settings.startAfterMin;
  auto own = ownTrack(job["raceStartIdx"].toInteger(), job["raceEndIdx"].toInteger());
  auto results = RaceTrackFilter::evaluate(m_aisTracks, route, fp, own);

  auto relSec = [&](int64_t utc) { return utc < 0 ? QVariant() : QVariant(double(utc - fp.gunUtcMs) / 1000); };
  int picked = 0;
  for (const auto &r: results) {
    boats.append(QVariantMap{
        {"mmsi", qint64(r.mmsi)}, {"name", QString::fromStdString(r.name)}, {"shipType", r.shipType},
        {"own", r.own}, {"started", r.started}, {"finished", r.finished}, {"autoSelected", r.autoSelected()},
        {"marksRounded", r.marksRounded}, {"marksTotal", r.marksTotal},
        {"startSec", relSec(r.startUtcMs)}, {"finishSec", relSec(r.finishUtcMs)}, {"lastSec", relSec(r.lastUtcMs)}});
    if (r.autoSelected()) picked++;
  }
  message = QString("%1 AIS targets, %2 sailed the course").arg(results.size()).arg(picked);
  progress("AIS read", 100);
  emit raceTracksFound(boats, message);
}

// When the Finish chapter says we finished, instrument UTC; -1 without one, or when its time is not set
static int64_t chapterFinishUtcMs(const std::list<Chapter *> &chapters, const std::vector<InstrumentInput> &instruments) {
  for (const auto *c: chapters) {
    if (c->getChapterType() == ChapterTypes::FINISH && c->hasGunIdx() && c->getGunIdx() < instruments.size())
      return int64_t(instruments[c->getGunIdx()].utc.getUnixTimeMs());
  }
  return -1;
}

static std::unique_ptr<RaceAnimationMaker> makeRaceMaker(const QJsonObject &job, const std::vector<AisTrack> &tracks,
                                                          const std::vector<AisPoint> &own, QString &message) {
  SailedRoute route = SailedRoute::fromJson(job["route"].toObject());
  auto settings = RaceTracksSettings::fromJson(job["settings"].toObject());
  auto plan = planRaceAnimation(route, tracks, own, settings, job["gunUtcMs"].toInteger(),
                                job["raceEndUtcMs"].toInteger(), StartLine::fromJson(job["pingedLine"].toObject()));
  if (!plan.message.empty()) {
    message = QString::fromStdString(plan.message);
    return nullptr;
  }
  return std::make_unique<RaceAnimationMaker>(route, plan.boats, plan.legend, plan.params);
}

std::vector<CutEntry> Worker::raceCut(const QJsonObject &raceJob, const std::list<Chapter *> &chapters,
                                      std::vector<ManifestClip> &clips, int64_t timeAdjustmentMs,
                                      std::vector<std::string> &warnings, RaceCutInfo *info) {
  QString message;
  if (!loadAisTracks(raceJob, false, message)) {
    warnings.push_back("Race animation not cut at the mark roundings: " + message.toStdString());
    return {};
  }
  auto own = ownTrack(raceJob["raceStartIdx"].toInteger(), raceJob["raceEndIdx"].toInteger());
  auto maker = makeRaceMaker(raceJob, m_aisTracks, own, message);
  if (!maker) {
    warnings.push_back("Race animation not cut at the mark roundings: " + message.toStdString());
    return {};
  }

  // Our GPS passes by the marks between the start and the finish
  SailedRoute route = SailedRoute::fromJson(raceJob["route"].toObject());
  auto settings = RaceTracksSettings::fromJson(raceJob["settings"].toObject());
  RaceTrackFilterParams fp;
  fp.gunUtcMs = raceJob["gunUtcMs"].toInteger();
  fp.startBeforeMin = settings.startBeforeMin;
  fp.startAfterMin = settings.startAfterMin;
  auto result = RaceTrackFilter::evaluate(AisTrack{0, "", -1, own}, route, fp);
  std::vector<NamedTime> passes;
  const size_t roundable = route.points().size() >= 2 ? route.points().size() - 2 : 0;   // Not the finish
  for (size_t i = 0; i < result.markUtcMs.size() && i < roundable; i++) {
    passes.push_back({result.markUtcMs[i], route.points()[i + 1].name});
  }

  // The first cut is made at the chapters: the start, the events, the mark roundings and the finish
  std::vector<NamedSpan> roundingChapters, eventChapters;
  CutMoments moments;
  moments.gunUtcMs = fp.gunUtcMs;
  for (const auto *c: chapters) {
    if (c->getStartIdx() >= m_rInstrDataVector.size() || c->getEndIdx() >= m_rInstrDataVector.size()) continue;
    auto from = int64_t(m_rInstrDataVector[c->getStartIdx()].utc.getUnixTimeMs());
    auto to = int64_t(m_rInstrDataVector[c->getEndIdx()].utc.getUnixTimeMs());
    NamedSpan span{std::min(from, to), std::max(from, to), c->getName()};
    if (c->getChapterType() == ChapterTypes::MARK_ROUNDING) roundingChapters.push_back(span);
    if (c->getChapterType() == ChapterTypes::EVENT) eventChapters.push_back(span);
    if (c->getChapterType() == ChapterTypes::START) moments.start = span;
    if (c->getChapterType() == ChapterTypes::FINISH) moments.finish = span;
  }
  moments.events = eventChapters;
  moments.roundings = roundingChapters;
  for (const auto &mark: PremiereCut::marksWithoutChapter(passes, roundingChapters)) {
    warnings.push_back("No mark rounding chapter for " + mark + ", so no cut there: Auto chapters can add it");
  }

  if (info) {
    info->legEnds = PremiereCut::roundings(roundingChapters, eventChapters);
    // The Finish chapter has the official time, or the one the user set
    if (auto utc = chapterFinishUtcMs(chapters, m_rInstrDataVector); utc >= 0) {
      if (result.finished) result.markUtcMs.back() = utc;
      result.finished = true;
      result.finishUtcMs = utc;
    }
    if (result.finished) info->ownFinishUtcMs = result.finishUtcMs;
    // The picked boats, and ours from our GPS
    std::string ownAisName;
    for (const auto &t: m_aisTracks) {
      if (RaceTrackFilter::isOwnTrack(t, own, fp.ownMaxDistanceM)) {
        ownAisName = t.name;
        continue;
      }
      if (!settings.boats.count(t.mmsi)) continue;
      info->fleet.push_back(RaceTrackFilter::evaluate(t, route, fp));
    }
    result.own = true;
    result.name = !settings.ownName.empty() ? settings.ownName : !ownAisName.empty() ? ownAisName : "Our boat";
    info->fleet.push_back(result);
  }

  RaceClipTiming timing{maker->startUtcMs(), maker->endUtcMs(), maker->clipDurationSec(),
                        [&maker](int64_t utc) { return maker->clipSecAt(utc); }};
  auto cut = PremiereCut::build(moments, clips, timeAdjustmentMs, timing, &warnings);
  std::cout << "exportPremiere: " << passes.size() << " GPS mark passes, " << roundingChapters.size()
            << " mark rounding chapters, " << eventChapters.size() << " event chapters, " << cut.size() << " pieces in the cut" << std::endl;
  return cut;
}

void Worker::writeRaceFacts(const std::filesystem::path &prprojFile, const std::string &projectName,
                            qint64 raceStartIdx, qint64 raceEndIdx, const std::list<Chapter *> &chapters,
                            const QJsonObject &route, int64_t cameraUtcOffsetMs, const RaceCutInfo &info,
                            const std::string &raceInfoFolder, const CrewNotes &notes,
                            std::vector<std::string> &warnings) {
  RaceFactsInput in;
  in.raceInfoFolder = raceInfoFolder;
  in.notes = notes;
  in.cameraUtcOffsetMs = cameraUtcOffsetMs;
  in.projectName = projectName;
  in.instruments = &m_rInstrDataVector;
  in.raceStartIdx = size_t(raceStartIdx);
  in.raceEndIdx = size_t(raceEndIdx);
  in.route = SailedRoute::fromJson(route);
  std::vector<NamedSpan> roundingChapters, eventChapters;
  for (const auto *c: chapters) {
    in.chapters.push_back({c->getName(), int(c->getChapterType()), size_t(c->getStartIdx()), size_t(c->getGunIdx()),
                           size_t(c->getEndIdx())});
    if (c->getStartIdx() >= m_rInstrDataVector.size() || c->getEndIdx() >= m_rInstrDataVector.size()) continue;
    auto from = int64_t(m_rInstrDataVector[c->getStartIdx()].utc.getUnixTimeMs());
    auto to = int64_t(m_rInstrDataVector[c->getEndIdx()].utc.getUnixTimeMs());
    if (c->getChapterType() == ChapterTypes::START && c->getGunIdx() < m_rInstrDataVector.size())
      in.gunUtcMs = int64_t(m_rInstrDataVector[c->getGunIdx()].utc.getUnixTimeMs());
    if (c->getChapterType() == ChapterTypes::MARK_ROUNDING) roundingChapters.push_back({from, to, c->getName()});
    if (c->getChapterType() == ChapterTypes::EVENT) eventChapters.push_back({from, to, c->getName()});
  }
  // Without the race animation the legs end at the user's rounding and event chapters only
  in.legEnds = !info.legEnds.empty() ? info.legEnds : PremiereCut::roundings(roundingChapters, eventChapters);
  in.finishUtcMs = info.ownFinishUtcMs >= 0 ? info.ownFinishUtcMs : chapterFinishUtcMs(chapters, m_rInstrDataVector);
  in.fleet = info.fleet;
  auto file = RaceFacts::pathFor(prprojFile);
  try {
    RaceFacts::write(RaceFacts::build(in), file);
    std::cout << "exportPremiere: race facts in " << file << std::endl;
  } catch (const std::exception &e) {
    warnings.push_back(std::string("Race facts not written: ") + e.what());
  }
}

bool Worker::renderRaceAnimation(const std::filesystem::path &produceFolder, const QJsonObject &job, QString &message) {
  if (!loadAisTracks(job, false, message)) return false;
  auto maker = makeRaceMaker(job, m_aisTracks, ownTrack(job["raceStartIdx"].toInteger(), job["raceEndIdx"].toInteger()),
                             message);
  if (!maker) return false;
  QString currentsNote;
  if (!addCurrents(*maker, RaceTracksSettings::fromJson(job["settings"].toObject()).currents, currentsNote)) {
    message = "Race animation stopped";
    return false;
  }

  UsgsImagerySource source(tileCacheDir());
  progress("Downloading satellite imagery", 0);
  bool loaded = maker->loadMap(source, [this](int done, int total) {
    progress("Downloading satellite imagery", done * 100 / std::max(1, total));
    return stopRequested();
  });
  if (!loaded) {
    message = "Race animation stopped";
    return false;
  }

  auto movPath = RaceAnimationMaker::clipPath(produceFolder);
  auto settings = RaceTracksSettings::fromJson(job["settings"].toObject());
  auto durationMs = uint64_t(settings.durationSec * 1000);
  EncodingProgressListener listener("Rendering race animation", std::max<uint64_t>(1, durationMs), *this);
  if (!maker->render(movPath, listener)) {
    message = listener.isStopRequested() ? "Race animation stopped" : "Race animation failed, see the log";
    return false;
  }
  Workflow::writeClipRecord(movPath, job["record"].toObject());
  message = QString("Created %1").arg(QString::fromStdString(movPath.string()));
  if (maker->mosaic().missingTiles > 0) {
    message += QString("\n%1 of %2 imagery tiles were missing (offline, or outside the US) and are drawn as plain water.")
        .arg(maker->mosaic().missingTiles).arg(maker->mosaic().totalTiles);
  }
  if (!currentsNote.isEmpty()) message += "\n" + currentsNote;
  return true;
}

void Worker::makeRaceAnimation(const QString &produceFolder, const QJsonObject &job) {
  b_keepRunning = true;
  emit exportStarted();
  std::filesystem::path folder = QUrl(produceFolder).toLocalFile().toStdString();
  QString message;
  renderRaceAnimation(folder, job, message);
  emit exportFinished(message);
}

void Worker::previewRaceAnimation(const QJsonObject &job, const QString &pngPath, double atFraction) {
  b_keepRunning = true;
  QString message;
  if (!loadAisTracks(job, false, message)) {
    emit raceAnimationPreviewReady("", message);
    return;
  }
  auto maker = makeRaceMaker(job, m_aisTracks, ownTrack(job["raceStartIdx"].toInteger(), job["raceEndIdx"].toInteger()),
                             message);
  if (!maker) {
    emit raceAnimationPreviewReady("", message);
    return;
  }
  QString currentsNote;
  addCurrents(*maker, RaceTracksSettings::fromJson(job["settings"].toObject()).currents, currentsNote);
  UsgsImagerySource source(tileCacheDir());
  maker->loadMap(source);
  int idx = int(std::lround(std::clamp(atFraction, 0.0, 1.0) * (maker->frameCount() - 1)));
  QImage img = maker->frame(idx);
  if (!img.save(pngPath)) {
    emit raceAnimationPreviewReady("", "Cannot write " + pngPath);
    return;
  }
  QStringList notes;
  if (maker->mosaic().missingTiles > 0) {
    notes << QString("%1 of %2 imagery tiles missing").arg(maker->mosaic().missingTiles).arg(maker->mosaic().totalTiles);
  }
  if (!currentsNote.isEmpty()) notes << currentsNote;
  message = notes.join("\n");
  emit raceAnimationPreviewReady(QUrl::fromLocalFile(pngPath).toString(), message);
}

// The picked boats, with their colors, and our boat from the GPS
static std::vector<RaceBoat> pickedBoats(const QJsonObject &job, const std::vector<AisTrack> &tracks,
                                         const std::vector<AisPoint> &own) {
  auto plan = planRaceAnimation(SailedRoute::fromJson(job["route"].toObject()), tracks, own,
                                RaceTracksSettings::fromJson(job["settings"].toObject()), job["gunUtcMs"].toInteger(),
                                job["raceEndUtcMs"].toInteger());
  return plan.boats;
}

void Worker::previewMark(const QJsonObject &job, const QString &markName, const QString &pngPath, double viewWidthM) {
  b_keepRunning = true;
  QString message;
  std::vector<RaceBoat> boats;
  if (loadAisTracks(job, false, message)) {
    boats = pickedBoats(job, m_aisTracks, ownTrack(job["raceStartIdx"].toInteger(), job["raceEndIdx"].toInteger()));
  }
  MarkCloseUpMaker maker(SailedRoute::fromJson(job["route"].toObject()), markName.toStdString(), boats, viewWidthM,
                         960, 600, StartLine::fromJson(job["pingedLine"].toObject()),
                         RaceTracksSettings::fromJson(job["settings"].toObject()).startLine);
  UsgsImagerySource source(tileCacheDir());
  maker.loadMap(source);
  if (!maker.frame().save(pngPath)) {
    emit markPreviewReady("", markName, {}, "Cannot write " + pngPath);
    return;
  }
  if (maker.mosaic().missingTiles > 0) {
    message = QString("%1 of %2 imagery tiles missing").arg(maker.mosaic().missingTiles).arg(maker.mosaic().totalTiles);
  }
  emit markPreviewReady(QUrl::fromLocalFile(pngPath).toString(), markName, maker.geometry(), message);
}

void Worker::fitMark(const QJsonObject &job, const QString &markName) {
  b_keepRunning = true;
  QString message;
  if (!loadAisTracks(job, false, message)) {
    emit markFitted(markName, false, 0, 0, message);
    return;
  }
  SailedRoute route = SailedRoute::fromJson(job["route"].toObject());
  const RoutePoint *mark = nullptr;
  for (const auto &p: route.points()) {
    if (p.name == markName.toStdString()) mark = &p;
  }
  if (mark == nullptr) {
    emit markFitted(markName, false, 0, 0, "No mark " + markName + " in the route");
    return;
  }
  std::vector<AisTrack> tracks;
  for (const auto &b: pickedBoats(job, m_aisTracks,
                                  ownTrack(job["raceStartIdx"].toInteger(), job["raceEndIdx"].toInteger()))) {
    tracks.push_back(b.track);
  }
  auto fit = RaceTrackFilter::fitMark(tracks, *mark);
  if (!fit.ok) {
    emit markFitted(markName, false, 0, 0,
                    QString("Only %1 of the picked boats came within 300 m of %2: place it by hand")
                        .arg(fit.boats).arg(markName));
    return;
  }
  emit markFitted(markName, true, fit.lat, fit.lon,
                  QString("Moved %1 m to where %2 boats rounded it").arg(fit.movedM, 0, 'f', 0).arg(fit.boats));
}

// Surf chapters overlap the legs, so they are not part of the stats
static std::list<Chapter *> legChapters(RaceData *race) {
    std::list<Chapter *> chapters;
    for (Chapter *chapter: race->getChapters()) {
        if (chapter->getChapterType() != ChapterTypes::SURF)
            chapters.push_back(chapter);
    }
    return chapters;
}

void Worker::computeStats(const QString &polarUrl){

    int totalLen = 0;
    for ( auto *r: m_RaceDataList) {
        for (auto chapter: legChapters(r)) {
            totalLen += int(chapter->getEndIdx() - chapter->getStartIdx());
        }
    }
    int prevPerc = 0;
    int count = 0;

    Polars polars;
    polars.loadPolar(QUrl(polarUrl).toLocalFile().toStdString());

    m_rPerformanceMap.clear();

    int raceIdx = 0;
    TimeDeltaComputer timeDeltaComputer(polars, m_rInstrDataVector);

    for ( RaceData *race: m_RaceDataList) {
        std::list<Chapter *> chapters = legChapters(race);

        // Go through the list of chapters and determine if they are fetches or not
        for(auto it = chapters.begin(); it != chapters.end(); it++) {
            Chapter *chapter = *it;

            auto nextIt = it;
            auto prevIt = it;
            nextIt++;
            bool isFetch = false;
            // Entire chapter is a fetch if it goes directly from mark to mark or start to mark
            if (it != chapters.begin() && nextIt != chapters.end()) {
                prevIt--;
                isFetch = ((*prevIt)->getChapterType() == ChapterTypes::START ||
                           (*prevIt)->getChapterType() == ChapterTypes::MARK_ROUNDING)
                          && (*nextIt)->getChapterType() == ChapterTypes::MARK_ROUNDING;
            }
            chapter->setFetch(isFetch);
        }

        timeDeltaComputer.startRace();
        int chapterIdx = 0;
        for(auto it = chapters.begin(); it != chapters.end(); it++, chapterIdx++) {
            Chapter *chapter = *it;

            auto nextIt = it;
            auto prevIt = it;
            nextIt++;

            timeDeltaComputer.startLeg();
            for( uint64_t idx= chapter->getStartIdx(); idx < chapter->getEndIdx(); idx++){
                int perc = count * 100 / int(totalLen);
                if( perc != prevPerc){
                    progress("Computing stats", perc);
                    if ( stopRequested() ){
                        break;
                    }
                    prevPerc = perc;
                }
                count ++;

                // In case of mark rounding we decide separately if we are fetching or not before and after the mark
                // depending on the previous and next chapters are fetches or not
                bool isFetch = chapter->isFetch();
                if ( chapter->getChapterType() == ChapterTypes::MARK_ROUNDING ) {
                    if (idx < chapter->getGunIdx()) {
                        if ( it!=chapters.begin() ) {
                            isFetch = (*prevIt)->isFetch();
                        }
                    }else{
                        if( nextIt != chapters.end() ){
                            isFetch = (*nextIt)->isFetch();
                        }
                    }
                }

                auto utcMs = m_rInstrDataVector[idx].utc.getUnixTimeMs();
                m_rPerformanceMap[utcMs].raceIdx = raceIdx;
                m_rPerformanceMap[utcMs].legIdx = chapterIdx;
                bool beforeStart = chapter->getChapterType() == ChapterTypes::ChapterType::START && idx < chapter->getGunIdx();
                if ( beforeStart ){
                    m_rPerformanceMap[utcMs].isValid = false;
                    m_rPerformanceMap[utcMs].legDistLostToTargetMeters = 0;
                    m_rPerformanceMap[utcMs].legTimeLostToTargetSec = 0;
                }else{
                    timeDeltaComputer.updatePerformance(idx, m_rPerformanceMap[utcMs], isFetch);
                }
            }
        }
        raceIdx ++;
    }

}

void Worker::computeStatsForCsv(const QString &polarUrl){
    Polars polars;
    polars.loadPolar(QUrl(polarUrl).toLocalFile().toStdString());

    m_rPerformanceMap.clear();
    int raceIdx = 0;

    uint64_t raceStartIdx = 0;
    for ( RaceData *race: m_RaceDataList) {
        // Find race start index
        for(auto it = race->getChapters().begin(); it != race->getChapters().end(); it++) {
            Chapter *chapter = *it;
            for( uint64_t idx= chapter->getStartIdx(); idx < chapter->getEndIdx(); idx++){
                if ( chapter->getChapterType() == ChapterTypes::ChapterType::START && idx == chapter->getGunIdx() ) {
                    raceStartIdx = idx;
                    break;
                }
            }
            if ( raceStartIdx != 0 ) {
                break;
            }
        }

        // Some inits
        TimeDeltaComputer timeDeltaComputer(polars, m_rInstrDataVector);
        timeDeltaComputer.startRace();
        timeDeltaComputer.startLeg();
        int totalLen = race->getEndIdx() - race->getStartIdx();
        int prevPerc = 0;
        int count = 0;

        for ( auto idx = race->getStartIdx(); idx < race->getEndIdx(); idx ++ ){
            int perc = count * 100 / int(totalLen);
            if( perc != prevPerc){
                progress("Computing CSV stats", perc);
                if ( stopRequested() ){
                    break;
                }
                prevPerc = perc;
            }
            count ++;

            auto utcMs = m_rInstrDataVector[idx].utc.getUnixTimeMs();
            if ( idx < raceStartIdx  ){
                m_rPerformanceMap[utcMs].isValid = false;
                m_rPerformanceMap[utcMs].legDistLostToTargetMeters = 0;
                m_rPerformanceMap[utcMs].legTimeLostToTargetSec = 0;
            }else {
                m_rPerformanceMap[utcMs].raceIdx = raceIdx;
                m_rPerformanceMap[utcMs].legIdx = 0;
                timeDeltaComputer.updatePerformance(idx, m_rPerformanceMap[m_rInstrDataVector[idx].utc.getUnixTimeMs()], false);
            }
        }
        raceIdx ++;
    }

}



void Worker::exportGpx(const QString &path) {
    std::string gpxName = QUrl(path).toLocalFile().toStdString();
    QFile gpxFile(QUrl(path).toLocalFile());
    if (!gpxFile.open(QIODevice::WriteOnly | QIODevice::Text)){
        std::cerr << "Failed to open  " << gpxName << std::endl;
        return;
    }
    int totalLen = 0;
    for ( auto *r: m_RaceDataList) {
        totalLen += int(r->getEndIdx() - r->getStartIdx());
    }
    int prevPerc = 0;
    int count = 0;

    std::cout << "exporting GPX to  " << gpxName << std::endl;

    progress("Exporting GPX", 0);
    emit exportStarted();
    QXmlStreamWriter s(&gpxFile);
    s.setAutoFormatting(true);
    s.writeStartDocument();

    s.writeStartElement("gpx");
    s.writeAttribute("xmlns", "http://www.topografix.com/GPX/1/1");
    for ( auto *race: m_RaceDataList) {
        s.writeStartElement("trk");
        s.writeTextElement("name", race->getName());
        std::map<uint64_t, std::pair<uint64_t, uint64_t>> points;
        for(auto idx = race->getStartIdx(); idx < race->getEndIdx(); idx ++){
            int perc = count * 100 / int(totalLen);
            if( perc != prevPerc){
                progress("Exporting GPX", perc);
                if ( stopRequested() ){
                    break;
                }
                prevPerc = perc;
            }
            count ++;

            auto ii = m_rInstrDataVector[idx];
            uint64_t ms = ii.utc.getUnixTimeMs();
            uint64_t sec = round(ms / 1000.0);
            uint64_t diff = abs(static_cast<int64_t>(ms) - static_cast<int64_t>(sec) * 1000);
            auto it = points.find(sec);
            if (it == points.end() || diff < it->second.second) {
                points[sec] = {idx, diff};
            }
        }

        s.writeStartElement("trkseg");
        for (auto& p : points) {
            auto ii = m_rInstrDataVector[p.second.first];
            uint64_t sec = p.first;
            s.writeStartElement("trkpt");
            char acBuff[80];
            snprintf(acBuff,sizeof(acBuff), "%.5f", ii.loc.getLat());
            s.writeAttribute("lat", acBuff);
            snprintf(acBuff, sizeof(acBuff), "%.5f", ii.loc.getLon());
            s.writeAttribute("lon", acBuff);

            QDateTime time = QDateTime::fromMSecsSinceEpoch(qint64(sec * 1000)).toUTC();
            QString txt = time.toString("yyyy-MM-ddThh:mm:ssZ");
            s.writeTextElement("time", txt);

            s.writeEndElement(); // </trkpt>
        }

        s.writeEndElement(); // </trkseg>
        s.writeEndElement(); // </trk>
    }

    s.writeEndElement();

    s.writeEndDocument();
    gpxFile.close();

    progress("Exporting GPX", 100);
    std::cout << "Export complete" << std::endl;
    emit exportFinished("GPX export complete");
}

void Worker::exportStats(const QString &polarUrl, const QString &path) {

    std::cout << "Computing stats" << std::endl;
    emit exportStarted();
    progress("Computing stats for CSV", 0);

    computeStatsForCsv(polarUrl);

    progress("Exporting CSV", 0);

    // Store stats as a CSV file
    std::string csvName = QUrl(path).toLocalFile().toStdString();
    std::cout << "exporting stats to  " << csvName << std::endl;
    std::ofstream ofs(csvName);

    ofs << m_rInstrDataVector[0].toCsv(true);
    ofs << ",";
    ofs << m_rPerformanceMap[0].toCsv(true, m_rInstrDataVector[0].utc);
    ofs << std::endl;

    auto totalLen = m_rInstrDataVector.size();
    int prevPerc = 0;
    int count = 0;
    for(auto & ii : m_rInstrDataVector){
        int perc = count * 100 / int(totalLen);
        if( perc != prevPerc){
            progress("Exporting CSV", perc);
            if ( stopRequested() ){
                break;
            }
            prevPerc = perc;
        }
        ofs << ii.toCsv(false);
        ofs << ",";
        auto utcMs = ii.utc.getUnixTimeMs();
        ofs << m_rPerformanceMap[utcMs].toCsv(false, ii.utc);
        ofs << std::endl;
        count ++;
    }

    ofs.close();
    emit exportFinished("CSV export complete");

    progress("Exporting CSV", 100);
    std::cout << "Export complete" << std::endl;
}

void Worker::exportExpeditionCsv(const QString &path) {
    // For each race iterate over instrument data
    std::string csvName = QUrl(path).toLocalFile().toStdString();
    std::cout << "exporting expedition csv to  " << csvName << std::endl;
    std::ofstream ofs(csvName);

    // Write Expedition header
    ofs << "Utc,Bsp,Awa,Aws,Twa,Tws,Twd,Rudder2,Leeway,Set,Drift,Hdg,AirTmp,SeaTmp,Baro,Depth,Heel,Trim,Rudder,Tab,"
           "Forestay,Downhaul,MastAng,FrstyLen,MastButt,StbJmpr,PrtJmpr,Rake,Volts,ROT,"
           "GpsQual,PDOP,GpsNum,GpsAge,GpsGeoHt,GpsAntHt,GpsPosFx,Lat,Lon,Cog,Sog" << std::endl;

    for (const auto *race: m_RaceDataList) {
        for(auto idx = race->getStartIdx(); idx < race->getEndIdx(); idx ++){
            auto  ii = m_rInstrDataVector[idx];
            // Convert UNIX ms to string Excel format like 38249.70139
            double excelDate = ii.utc.getUnixTimeMs() / 86400000.0 + 25569.0;
            ofs << std::fixed << std::setprecision(5) << excelDate << ",";
            ofs << ii.sow.toString(ii.utc.getUnixTimeMs()) << ","; // sow
            ofs << ii.awa.toString(ii.utc.getUnixTimeMs()) << ","; // awa
            ofs << ii.aws.toString(ii.utc.getUnixTimeMs()) << ","; // aws
            ofs << ii.twa.toString(ii.utc.getUnixTimeMs()) << ","; // twa
            ofs << ii.tws.toString(ii.utc.getUnixTimeMs()) << ","; // tws
            Direction twd = Direction::fromDegrees(ii.twa.getDegrees() + ii.mag.getDegrees(), ii.utc.getUnixTimeMs());
            ofs << twd.toString(ii.utc.getUnixTimeMs()) << ","; // twd
            ofs <<  ","; // rudder2
            ofs << ii.leeway.toString(ii.utc.getUnixTimeMs()) << ","; // leeway
            ofs << ","; // set
            ofs << ","; // drift
            ofs << ","; // hdg
            ofs << ","; // airTmp
            ofs << ","; // seaTmp
            ofs << ","; // baro
            ofs << ","; // depth
            ofs << ","; // heel
            ofs <<",";  // trim
            ofs << ","; // rudder
            ofs << ","; // tab
            ofs << ","; // forestay
            ofs << ","; // downhaul
            ofs << ","; // mastAng
            ofs << ","; // frstyLen
            ofs << ","; // mastButt
            ofs << ","; // stbJmpr
            ofs << ","; // prtJmpr
            ofs << ","; // rake
            ofs << ","; // volts
            ofs << ","; // rot
            ofs << ","; // gpsQual
            ofs << ","; // pdop
            ofs << ","; // gpsNum
            ofs << ","; // gpsAge
            ofs << ","; // gpsGeoHt
            ofs << ","; // gpsAntHt
            ofs << ","; // gpsPosFx
            ofs << ii.loc.getLat() << ",";
            ofs << ii.loc.getLon() << ",";
            ofs << ii.cog.toString(ii.utc.getUnixTimeMs()) << ",";
            ofs << ii.sog.toString(ii.utc.getUnixTimeMs()) << std::endl;
        }
    }
}
