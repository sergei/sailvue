#include "movie/MovieProducer.h" // WTF Should be the first file otherwise the Eigen compilation fails

#include <QCoreApplication>
#include <QUrl>
#include <QStandardPaths>
#include <qsettings.h>
#include "Worker.h"
#include "n2k/YdvrReader.h"
#include "Settings.h"
#include "navcomputer/TimeDeltaComputer.h"
#include "Project.h"
#include "navcomputer/Calibration.h"
#include "n2k/ExpeditionReader.h"
#include "adobe_premiere/PremiereManifest.h"
#include "Insta360/Insta360.h"
#include "movie/MapSource.h"
#include "movie/RouteAnimationMaker.h"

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
    }

    // Make performance vector the same size as the instr data vector
    m_rPerformanceMap.clear();

    delete reader;

    std::cout << "clipCount " << clipCount << std::endl;
    std::cout << "pointsCount " << pointsCount << std::endl;

    emit pathAvailable();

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
                            qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route) {
  std::cout << "exportPremiere " << moviePathUrl.toStdString() << " -> " << prprojUrl.toStdString() << std::endl;

  std::string moviePath = QUrl(moviePathUrl).toLocalFile().toStdString();
  std::string polarPath = QUrl(polarUrl).toLocalFile().toStdString();
  std::filesystem::path prprojFile = QUrl(prprojUrl).toLocalFile().toStdString();
  if (prprojFile.extension() != ".prproj") {
    prprojFile += ".prproj";
  }
  auto manifestFile = PremiereManifest::manifestPathFor(prprojFile);

  // SAILVUE-V3 lives in Premiere's user Project Templates folder
  std::filesystem::path templateFile =
      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation).toStdString();
  templateFile /= "Adobe/Common/Assets/Project Templates/SAILVUE-V3.prproj";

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

  // Overlays and pilot clips are made only if their files don't exist yet
  MovieProducer movieProducer(moviePath, polarPath, m_rInstrDataVector, m_RaceDataList, *this);
  movieProducer.setCameraUtcOffsetMs(Project::cameraUtcOffset());
  movieProducer.makeOverlaysForAllClips(clips);
  movieProducer.makePilotClips(clips);

  // The route animation is made if the project has a route and the clip doesn't exist yet
  std::optional<std::string> routeClip;
  if (!SailedRoute::fromJson(route).isEmpty()) {
    auto routePath = RouteAnimationMaker::clipPath(moviePath);
    QString routeMessage;
    if (std::filesystem::exists(routePath) || renderRouteAnimation(moviePath, route, routeMessage)) {
      routeClip = routePath.string();
    } else {
      std::cerr << "exportPremiere: " << routeMessage.toStdString() << std::endl;
    }
  }

  // Chapters of the current race
  std::list<Chapter *> chapters;
  for (auto race: m_RaceDataList) {
    if (qint64(race->getStartIdx()) == raceStartIdx && qint64(race->getEndIdx()) == raceEndIdx) {
      for (auto chapter: race->getChapters()) {
        chapters.push_back(chapter);
      }
    }
  }

  std::vector<std::string> warnings;
  auto manifestClips = PremiereManifest::build(chapters, m_rInstrDataVector, clips, moviePath,
                                               cameraUtcOffsetMs, &warnings);
  for (const auto &w: warnings) {
    std::cerr << "exportPremiere: " << w << std::endl;
  }

  QString message;
  try {
    PremiereManifest::write(manifestClips, manifestFile, projectName.toStdString(), moviePath, routeClip);
    std::filesystem::create_directories(prprojFile.parent_path());
    std::filesystem::copy_file(templateFile, prprojFile);
    message = QString("Created %1 with %2 clips.\nOpen it in Premiere Pro and click 'Build First Cut from sailvue' in SailvuePanel.")
        .arg(QString::fromStdString(prprojFile.string())).arg(manifestClips.size());
    if (!warnings.empty()) {
      message += QString("\n%1 warning(s), see the log").arg(warnings.size());
    }
  } catch (const std::exception &e) {
    message = QString("Export failed: ") + e.what();
  }

  emit exportPremiereFinished(moviePathUrl, message);
}

static std::filesystem::path tileCacheDir() {
  return std::filesystem::path(QStandardPaths::writableLocation(QStandardPaths::CacheLocation).toStdString()) / "map-tiles";
}

bool Worker::renderRouteAnimation(const std::filesystem::path &produceFolder, const QJsonObject &route, QString &message) {
  SailedRoute sailedRoute = SailedRoute::fromJson(route);
  if (sailedRoute.isEmpty()) {
    message = "The project has no route. Import one with File > Import route from GPX.";
    return false;
  }

  UsgsImagerySource source(tileCacheDir());
  RouteAnimationMaker maker(sailedRoute, sailedRoute.animation());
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

  message = QString("Created %1").arg(QString::fromStdString(movPath.string()));
  if (maker.mosaic().missingTiles > 0) {
    message += QString("\n%1 of %2 imagery tiles were missing (offline, or outside the US) and are drawn as plain water.")
        .arg(maker.mosaic().missingTiles).arg(maker.mosaic().totalTiles);
  }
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
  RouteAnimationMaker maker(sailedRoute, sailedRoute.animation());
  maker.loadMap(source);
  // The first frame: the whole course, as framed by the rotation
  QImage img = maker.frame(0);
  if (!img.save(pngPath)) {
    emit routePreviewReady("", "Cannot write " + pngPath);
    return;
  }
  QString message;
  if (maker.mosaic().missingTiles > 0) {
    message = QString("%1 of %2 imagery tiles missing").arg(maker.mosaic().missingTiles).arg(maker.mosaic().totalTiles);
  }
  emit routePreviewReady(QUrl::fromLocalFile(pngPath).toString(), message);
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
