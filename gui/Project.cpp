#include <atomic>
#include <QJsonObject>
#include <QJsonValue>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include "Project.h"

Project::Project(std::list<RaceData *> &mRaceDataList)
:m_RaceDataList(mRaceDataList) {

    QSettings settings;
    QString polarFile = settings.value(SETTINGS_KEY_POLAR_FILE, "").toString();
    if (polarFile != "" ){
        setPolarPath(polarFile);
    }

}

// Polar path is not part of the project anymore but a global setting
void Project::setPolarPath(const QString &path) {
    m_polarPath = path;
    QSettings settings;
    settings.setValue(SETTINGS_KEY_POLAR_FILE, path);
    std::cout << "set polar path to " << path.toStdString() << std::endl;
}

void Project::reset() {
    m_projectName = "Untitled";
    m_insta360Path = "";
    m_nmeaPath = "";
    m_logsType = "";
    m_viewYaw = m_viewPitch = m_viewRoll = 0;
    m_viewHfov = 90;
    m_route = SailedRoute();
    m_gpxPath = "";
    m_raceInfoPath = "";
    m_premiereManifest = "";
    m_produceFolder = "";
    m_madeFrom = {};
    m_raceTracks = RaceTracksSettings();
    m_isDirty = false;
}

// Before there was a type for it, the finish was the last chapter named "Finish", of any type. Its gun index was not
// the finish, so the time is left unknown.
static void upgradeFinishChapter(RaceData &race) {
    Chapter *finish = nullptr;
    for( Chapter *chapter: race.getChapters() ){
        if( chapter->getChapterType() == ChapterTypes::FINISH )
            return;
        if( QString::fromStdString(chapter->getName()).trimmed().compare("Finish", Qt::CaseInsensitive) == 0 )
            finish = chapter;
    }
    if( finish != nullptr ){
        finish->setChapterType(ChapterTypes::FINISH);
        finish->SetGunIdx(0);
    }
}

void Project::fromJson(const QJsonObject &json){

    if(  QJsonValue v = json["insta360Path"]; v.isString()){
        setInsta360Path(v.toString());
    }

    if(  QJsonValue v = json["insta360View"]; v.isObject()){
        QJsonObject view = v.toObject();
        setInsta360View(view["yaw"].toDouble(0), view["pitch"].toDouble(0),
                        view["roll"].toDouble(0), view["hfov"].toDouble(90));
    }

    // Optional: projects made before route animation have no route
    m_route = SailedRoute();
    if(  QJsonValue v = json["route"]; v.isObject()){
        setRoute(SailedRoute::fromJson(v.toObject()));
    }

    // Optional: projects made before the project settings dialog have neither
    setGpxPath(json["gpxPath"].toString());
    setRaceInfoPath(json["raceInfoPath"].toString());
    setPremiereManifest(json["premiereManifest"].toString());

    // Optional: projects made before Make video have neither
    setProduceFolder(json["produceFolder"].toString());
    m_madeFrom = json["madeFrom"].toObject();

    // Optional: projects made before the race animation have no race tracks
    m_raceTracks = RaceTracksSettings();
    if(  QJsonValue v = json["raceTracks"]; v.isObject()){
        setRaceTracks(RaceTracksSettings::fromJson(v.toObject()));
    }

    if(  QJsonValue v = json["nmeaPath"]; v.isString()){
        setNmeaPath(v.toString());
    }

    if(  QJsonValue v = json["logsType"]; v.isString()){
        setLogsType(v.toString());
    }

    if(  QJsonValue v = json["races"]; v.isArray()){
        QJsonArray racesArray = v.toArray();
        for( QJsonValue raceJson: racesArray  ){
            QString raceName = raceJson["name"].toString();
            int startIdx = raceJson["startIdx"].toInt();
            int endIdx = raceJson["endIdx"].toInt();
            auto raceData = new RaceData(startIdx, endIdx);
            raceData->SetName(raceName.toStdString());
            // Optional: races without notes, and projects made before the notes, have none
            raceData->setNotes(raceJson["notesBeforeStart"].toString().toStdString(),
                               raceJson["notesAfterFinish"].toString().toStdString());

            if(  QJsonValue c = raceJson["chapters"]; c.isArray()){
                QJsonArray chaptersArray = c.toArray();
                for( QJsonValue chapterJson: chaptersArray  ){
                    QString chapterName = chapterJson["name"].toString();
                    int chapterStartIdx = chapterJson["startIdx"].toInt();
                    int chapterEndIdx = chapterJson["endIdx"].toInt();
                    int chapterGunIdx = chapterJson["gunIdx"].toInt();
                    int chapterType = chapterJson["type"].toInt();
                    QUuid uuid = QUuid(chapterJson["uuid"].toString());
                    QString clipPath = chapterJson["clipPath"].toString();

                    auto chapter = new Chapter(uuid, chapterStartIdx, chapterEndIdx);
                    chapter->SetName(chapterName.toStdString());
                    chapter->SetGunIdx(chapterGunIdx);
                    chapter->setChapterType(ChapterTypes::ChapterType(chapterType));
                    chapter->setChapterClipFileName(clipPath.toStdString());
                    chapter->setNotes(chapterJson["notes"].toString().toStdString());
                    // Optional: chapters made before Auto chapters count as the user's
                    chapter->setAuto(chapterJson["auto"].toBool());

                    raceData->insertChapter(chapter);
                }
            }
            upgradeFinishChapter(*raceData);
            m_RaceDataList.push_back(raceData);
        }
    }
}

QJsonObject Project::toJson() const {
    QJsonObject json;
    json["insta360Path"] = insta360Path();
    QJsonObject view;
    view["yaw"] = m_viewYaw;
    view["pitch"] = m_viewPitch;
    view["roll"] = m_viewRoll;
    view["hfov"] = m_viewHfov;
    json["insta360View"] = view;
    json["nmeaPath"] = nmeaPath();
    json["logsType"] = logsType();
    if ( !m_route.isEmpty() ){
        json["route"] = m_route.toJson();
    }
    if ( !m_gpxPath.isEmpty() ){
        json["gpxPath"] = m_gpxPath;
    }
    if ( !m_raceInfoPath.isEmpty() ){
        json["raceInfoPath"] = m_raceInfoPath;
    }
    if ( !m_premiereManifest.isEmpty() ){
        json["premiereManifest"] = m_premiereManifest;
    }
    if ( !m_produceFolder.isEmpty() ){
        json["produceFolder"] = m_produceFolder;
    }
    if ( !m_madeFrom.isEmpty() ){
        json["madeFrom"] = m_madeFrom;
    }
    if ( !(m_raceTracks == RaceTracksSettings()) ){
        json["raceTracks"] = m_raceTracks.toJson();
    }

    QJsonArray racesArray;

    for( auto raceData : m_RaceDataList){
        QJsonObject raceJson;
        raceJson["name"] = QString::fromStdString(raceData->getName());
        raceJson["startIdx"] = qint64(raceData->getStartIdx());
        raceJson["endIdx"] = qint64(raceData->getEndIdx());
        if ( !raceData->getNotesBeforeStart().empty() )
            raceJson["notesBeforeStart"] = QString::fromStdString(raceData->getNotesBeforeStart());
        if ( !raceData->getNotesAfterFinish().empty() )
            raceJson["notesAfterFinish"] = QString::fromStdString(raceData->getNotesAfterFinish());

        QJsonArray chaptersArray;
        for(auto chapter: raceData->getChapters()){
            QJsonObject chapterJson;
            chapterJson["name"] = QString::fromStdString(chapter->getName());
            chapterJson["type"] = qint8 (chapter->getChapterType());
            chapterJson["startIdx"] = qint64(chapter->getStartIdx());
            chapterJson["endIdx"] = qint64(chapter->getEndIdx());
            chapterJson["gunIdx"] = qint64(chapter->getGunIdx());
            chapterJson["uuid"] = chapter->getUuid();
            chapterJson["clipPath"] = QString::fromStdString(chapter->getChapterClipFileName());
            if ( !chapter->getNotes().empty() )
                chapterJson["notes"] = QString::fromStdString(chapter->getNotes());

            if ( chapter->isAuto() )
                chapterJson["auto"] = true;

            chaptersArray.append(chapterJson);
        }
        raceJson["chapters"] = chaptersArray;
        racesArray.append(raceJson);
    }

    json["races"] = racesArray;

    return json;
}

bool Project::load(const QString &url) {
    QString path = QUrl(url).toLocalFile();
    setProjectName(path);
    QFile loadFile(path);

    if( ! loadFile.exists()){
        qWarning("File %s does not exist", path.toStdString().c_str());
        return false;
    }

    if (!loadFile.open(QIODevice::ReadOnly)) {
        qWarning("Couldn't open save file.");
        return false;
    }

    QByteArray saveData = loadFile.readAll();
    QJsonDocument loadDoc(QJsonDocument::fromJson(saveData));

    fromJson(loadDoc.object());

    m_isDirty = false;

    return true;
}

bool Project::save()  {
    return storeProject(m_projectName);
}

bool Project::saveAs(const QString &url)  {
    QString path = QUrl(url).toLocalFile();
    if ( m_projectName != "Untitled" && path != m_projectName ){
        m_premiereManifest = "";
        m_produceFolder = "";
        for ( const char *step : {"export", "narration", "voices"} ) m_madeFrom.remove(step);
    }
    return storeProject(path);
}

bool Project::storeProject(const QString path) {
    QFile saveFile(path);

    if (!saveFile.open(QIODevice::WriteOnly)) {
        qWarning("Couldn't open save file.");
        return false;
    }

    QJsonObject obj = toJson();
    QJsonDocument saveDoc(obj);
    if ( saveFile.write(saveDoc.toJson()) < 0 || !saveFile.flush() ) {
        qWarning("Couldn't write save file.");
        return false;
    }
    m_projectName = path;
    m_isDirty = false;

    return true;
}

void Project::setTwaOffset(const double twaOffset) {
    QSettings settings;
    settings.setValue(SETTINGS_TWA_OFFSET, twaOffset);
    std::cout << "set TWA offset to path to " << std::to_string(twaOffset) << std::endl;

}

double Project::twaOffset() {
    QSettings settings;
    double twaOffset = settings.value(SETTINGS_TWA_OFFSET, 0).toDouble();
    std::cout << "Use TWA offset of " << std::to_string(twaOffset) << " degrees" << std::endl;
    return twaOffset;
}

// Read on every player position update, so kept in memory once loaded. Atomic because the worker thread reads them too.
static std::atomic<int> s_cameraUtcOffsetMs{0}, s_gyroTrimMs{0};
static std::atomic<bool> s_cameraUtcOffsetLoaded{false}, s_gyroSynced{false};

static void loadCameraUtcOffset() {
    if ( s_cameraUtcOffsetLoaded ) return;
    QSettings settings;
    s_cameraUtcOffsetMs = settings.value(SETTINGS_CAMERA_UTC_OFFSET_MS, 0).toInt();
    s_gyroTrimMs = settings.value(SETTINGS_CAMERA_GYRO_TRIM_MS, 0).toInt();
    s_cameraUtcOffsetLoaded = true;
}

void Project::setCameraUtcOffset(const int cameraUtcOffsetMs) {
    loadCameraUtcOffset();
    QSettings settings;
    settings.setValue(s_gyroSynced ? SETTINGS_CAMERA_GYRO_TRIM_MS : SETTINGS_CAMERA_UTC_OFFSET_MS, cameraUtcOffsetMs);
    (s_gyroSynced ? s_gyroTrimMs : s_cameraUtcOffsetMs) = cameraUtcOffsetMs;
    std::cout << "Set Camera UTC offset to " << std::to_string(cameraUtcOffsetMs) << " ms" << std::endl;
}

int Project::cameraUtcOffset() {
    loadCameraUtcOffset();
    return s_gyroSynced ? s_gyroTrimMs : s_cameraUtcOffsetMs;
}

int Project::manualCameraUtcOffset() {
    loadCameraUtcOffset();
    return s_cameraUtcOffsetMs;
}

void Project::setGyroSyncWanted(bool wanted) { QSettings().setValue(SETTINGS_CAMERA_GYRO_SYNC, wanted); }

bool Project::gyroSyncWanted() { return QSettings().value(SETTINGS_CAMERA_GYRO_SYNC, true).toBool(); }

void Project::setGyroSynced(bool synced) { s_gyroSynced = synced; }

bool Project::gyroSynced() { return s_gyroSynced; }

QJsonValue Project::cameraSyncKey() {
    return s_gyroSynced ? QJsonValue(QString("gyro%1").arg(cameraUtcOffset(), 0, 10)) : QJsonValue(cameraUtcOffset());
}


void Project::setSurfParams(const SurfParams &params) {
    QSettings settings;
    settings.setValue(SETTINGS_SURF_MIN_TWA_DEG, params.minTwaDeg);
    settings.setValue(SETTINGS_SURF_ENTER_RATIO, params.enterRatio);
    settings.setValue(SETTINGS_SURF_EXIT_RATIO, params.exitRatio);
    settings.setValue(SETTINGS_SURF_MIN_DURATION_SEC, double(params.minDurationMs) / 1000.);
    settings.setValue(SETTINGS_SURF_MERGE_GAP_SEC, double(params.mergeGapMs) / 1000.);
    settings.setValue(SETTINGS_SURF_MAX_PER_RACE, qulonglong(params.maxPerRace));
    settings.setValue(SETTINGS_SURF_MIN_SPACING_SEC, double(params.minSpacingMs) / 1000.);
    settings.setValue(SETTINGS_SURF_PRE_ROLL_SEC, double(params.preRollMs) / 1000.);
    settings.setValue(SETTINGS_SURF_POST_ROLL_SEC, double(params.postRollMs) / 1000.);
}

SurfParams Project::surfParams() {
    QSettings settings;
    SurfParams d;
    SurfParams params;
    params.minTwaDeg = settings.value(SETTINGS_SURF_MIN_TWA_DEG, d.minTwaDeg).toDouble();
    params.enterRatio = settings.value(SETTINGS_SURF_ENTER_RATIO, d.enterRatio).toDouble();
    params.exitRatio = settings.value(SETTINGS_SURF_EXIT_RATIO, d.exitRatio).toDouble();
    params.minDurationMs = uint64_t(settings.value(SETTINGS_SURF_MIN_DURATION_SEC, double(d.minDurationMs) / 1000.).toDouble() * 1000);
    params.mergeGapMs = uint64_t(settings.value(SETTINGS_SURF_MERGE_GAP_SEC, double(d.mergeGapMs) / 1000.).toDouble() * 1000);
    params.maxPerRace = settings.value(SETTINGS_SURF_MAX_PER_RACE, qulonglong(d.maxPerRace)).toULongLong();
    params.minSpacingMs = uint64_t(settings.value(SETTINGS_SURF_MIN_SPACING_SEC, double(d.minSpacingMs) / 1000.).toDouble() * 1000);
    params.preRollMs = uint64_t(settings.value(SETTINGS_SURF_PRE_ROLL_SEC, double(d.preRollMs) / 1000.).toDouble() * 1000);
    params.postRollMs = uint64_t(settings.value(SETTINGS_SURF_POST_ROLL_SEC, double(d.postRollMs) / 1000.).toDouble() * 1000);
    return params;
}
