#ifndef SAILVUE_RACETREEMODEL_H
#define SAILVUE_RACETREEMODEL_H

#include <map>
#include <qqml.h>
#include <QAbstractItemModel>
#include <QThread>
#include <QGeoPath>
#include <QDateTime>
#include <QItemSelection>
#include "navcomputer/RaceData.h"
#include "Project.h"
#include "navcomputer/CourseEvents.h"
#include "navcomputer/NavStatsEventsListener.h"
#include "navcomputer/Performance.h"
#include "cameras/CameraBase.h"

class TreeItem
{
public:
    explicit TreeItem(RaceData *m_pRaceData= nullptr, Chapter *m_pChapter = nullptr, TreeItem *parentItem = nullptr);
    ~TreeItem();

    void appendChild(TreeItem *child);
    int insertChapterChild(TreeItem *child);
    void removeChild(TreeItem *child);
    void removeChildren(int i, int n);
    TreeItem *child(int row);
    [[nodiscard]] int childCount() const;
    static int columnCount() ;
    [[nodiscard]] QVariant data(int column) const;
    bool setData(const QVariant &value, int column);
    [[nodiscard]] int row() const;
    TreeItem *parentItem();

    [[nodiscard]] bool isRace() const { return m_pChapter == nullptr; }
    [[nodiscard]] RaceData *getRaceData() ;
    [[nodiscard]] Chapter *getChapter() ;



private:
    QList<TreeItem *> m_childItems;
    TreeItem *m_parentItem;
    RaceData *m_pRaceData = nullptr;
    Chapter *m_pChapter = nullptr;
};

class RaceTreeModel  : public QAbstractItemModel {
    Q_OBJECT

    QML_ELEMENT
    QML_ADDED_IN_MINOR_VERSION(1)

    Q_PROPERTY(QString projectName READ projectName NOTIFY projectNameChanged)
    Q_PROPERTY(bool isDirty READ isDirty NOTIFY isDirtyChanged)

    Q_PROPERTY(QString insta360Path READ insta360Path WRITE setInsta360Path NOTIFY insta360PathChanged)
    Q_PROPERTY(QVariantMap insta360View READ insta360View NOTIFY insta360ViewChanged)

    Q_PROPERTY(QString nmeaPath READ nmeaPath WRITE setNmeaPath NOTIFY nmeaPathChanged)
    Q_PROPERTY(QString logsType READ logsType WRITE setLogsType NOTIFY logsTypeChanged)
    Q_PROPERTY(QString polarPath READ polarPath WRITE setPolarPath NOTIFY polarPathChanged)
    Q_PROPERTY(float twaOffset READ twaOffset WRITE setTwaOffset NOTIFY twaOffsetChanged)
    Q_PROPERTY(int cameraUtcOffsetMs READ cameraUtcOffsetMs WRITE setCameraUtcOffsetMs NOTIFY cameraUtcOffsetMsChanged)
    Q_PROPERTY(QVariantMap gyroSync READ gyroSync NOTIFY cameraUtcOffsetMsChanged)
    Q_PROPERTY(QString gitHash READ gitHash )
    Q_PROPERTY(QVariantMap route READ route NOTIFY routeChanged)
    // Where this project's clips go, as a URL; empty if not known
    Q_PROPERTY(QString produceFolder READ produceFolder WRITE setProduceFolder NOTIFY produceFolderChanged)


public:
// Required QAbstractItemModel methods
    explicit RaceTreeModel(QObject *parent = nullptr);
    ~RaceTreeModel() override;

    Q_INVOKABLE [[nodiscard]] QModelIndex index(int row, int column,
                                          const QModelIndex &parent) const override;

    Q_INVOKABLE  [[nodiscard]] QModelIndex parent(const QModelIndex &child) const override;


    [[nodiscard]] int rowCount(const QModelIndex &) const override;

    [[nodiscard]] int columnCount(const QModelIndex &) const override;

    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]]  bool setData(const QModelIndex &dataIndex, const QVariant &value, int role) override;

    [[nodiscard]] QHash<int, QByteArray> roleNames() const override
    {
        return { {Qt::DisplayRole, "display"} };
    }

    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex &index) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                        int role) const override;

// QAbstractItemModel Class extension

    void setProjectName(const QString &name){
        m_project.setProjectName(name);
        emit projectNameChanged();
        emit isDirtyChanged();
    }


    void setInsta360Path(const QString &path){
        m_project.setInsta360Path(path);
        emit insta360PathChanged();
        emit isDirtyChanged();
    }

    Q_INVOKABLE void setInsta360View(double yaw, double pitch, double roll, double hfov){
        bool wasDirty = m_project.isDirty();
        m_project.setInsta360View(yaw, pitch, roll, hfov);
        emit insta360ViewChanged();
        if ( m_project.isDirty() != wasDirty )
            emit isDirtyChanged();
    }

    [[nodiscard]] QVariantMap insta360View() const {
        return {{"yaw", m_project.viewYaw()}, {"pitch", m_project.viewPitch()},
                {"roll", m_project.viewRoll()}, {"hfov", m_project.viewHfov()}};
    }

    void setNmeaPath(const QString &path){
        m_project.setNmeaPath(path);
        emit nmeaPathChanged();
        emit isDirtyChanged();
    }

    void setLogsType(const QString &logsType){
        m_project.setLogsType(logsType);
        emit logsTypeChanged();
        emit isDirtyChanged();
    }

    void setPolarPath(const QString &path){
        m_project.setPolarPath(path);
        emit polarPathChanged();
    }

    void setTwaOffset(const double twaOffset){
        m_project.setTwaOffset(twaOffset);
        emit twaOffsetChanged();
    }

    void setCameraUtcOffsetMs(const int cameraUtcOffsetMs){
        m_project.setCameraUtcOffset(cameraUtcOffsetMs);
        emit cameraUtcOffsetMsChanged();
    }

    [[nodiscard]] int cameraUtcOffsetMs() const { return m_project.cameraUtcOffset(); }

    // The sync of the camera by its gyro: {"available" (some clip matched), "on", "message"}. While it is on,
    // cameraUtcOffsetMs is a trim on top of it.
    [[nodiscard]] QVariantMap gyroSync() const;
    Q_INVOKABLE void setGyroSync(bool on);

    [[nodiscard]] QString projectName() const { return m_project.projectName(); }
    [[nodiscard]] bool isDirty() const { return m_project.isDirty(); }
    [[nodiscard]] QString insta360Path() const{ return m_project.insta360Path(); }
    [[nodiscard]] QString nmeaPath() const{ return m_project.nmeaPath(); }
    [[nodiscard]] QString logsType() const{ return m_project.logsType(); }
    [[nodiscard]] QString polarPath() const{ return m_project.polarPath(); }
    [[nodiscard]] double twaOffset() const{ return m_project.twaOffset(); }
    [[nodiscard]] QString gitHash() const { return GIT_HASH; }

    Q_INVOKABLE void setSelectionModel(QItemSelectionModel *selectionModel) { m_selectionModel = selectionModel;}
    Q_INVOKABLE void load(const QString &path);
    // The project's inputs, for the project settings dialog:
    // {"insta360Path", "nmeaPath", "logsType", "gpxPath", "raceInfoPath"}, the paths as URLs
    Q_INVOKABLE [[nodiscard]] QVariantMap projectSettings() const;
    // Starts a new project, or changes the current one. Besides the keys of projectSettings():
    // "routeName" and "startName" (in the GPX file last read), "importRoute" (false keeps the current route with
    // its moved marks), "ignoreCache". Reads the footage and logs if they are new, changed or ignoreCache is set.
    // Returns an error message, empty on success; nothing is changed after an error.
    Q_INVOKABLE QString applyProjectSettings(const QVariantMap &settings, bool newProject);
    Q_INVOKABLE void save();
    Q_INVOKABLE void saveAs(const QString &path);

    Q_INVOKABLE void showRaceData();
    Q_INVOKABLE void stopDataProcessing();
    Q_INVOKABLE void seekToRacePathIdx(uint64_t idx);
    Q_INVOKABLE void currentChanged(QModelIndex current, QModelIndex previous);
    Q_INVOKABLE void selectionChanged(QItemSelection selected, QItemSelection deselected);

    Q_INVOKABLE void splitRace();
    Q_INVOKABLE void addChapter();
    // Finds the start, the mark roundings, the finish, the maneuvers and the surfs of the current race. Replaces what
    // the last run found, but not what the user edited (see AutoChapters). Returns what was added, for the user.
    Q_INVOKABLE QString autoChapters();
    // How surfs are found, app settings; durations in seconds
    Q_INVOKABLE void setSurfParams(const QVariantMap &params);
    Q_INVOKABLE [[nodiscard]] QVariantMap surfParams() const;
    Q_INVOKABLE [[nodiscard]] QVariantMap defaultSurfParams() const;
    Q_INVOKABLE void updateChapter(const QString &uuid, const QString &chapterName, ChapterTypes::ChapterType chapterType,
                                   uint64_t startIdx, uint64_t endIdx, uint64_t gunIdx);


    Q_INVOKABLE void updateChapterStartIdx(uint64_t idx);
    Q_INVOKABLE void updateChapterEndIdx(uint64_t idx);
    Q_INVOKABLE void updateChapterGunIdx(uint64_t idx);
    Q_INVOKABLE void updateRace(const QString &raceName);

    Q_INVOKABLE [[nodiscard]] bool isRaceSelected() const ;
    Q_INVOKABLE [[nodiscard]] bool isChapterSelected() const;
    Q_INVOKABLE [[nodiscard]] QString getSelectedName() const;
    Q_INVOKABLE [[nodiscard]] QString getTimeString(uint64_t idx) const;
    // Instrument time (with tenths of a second), TWA and AWA in degrees (NaN if invalid) at idx
    Q_INVOKABLE [[nodiscard]] QVariantMap getInstrValues(qint64 idx) const;
    // UTC of the gun of the selected START chapter, or of the first START chapter of the current race; -1 if none
    Q_INVOKABLE [[nodiscard]] qint64 gunUtcMs() const;
    // Moves the gun of that chapter to the start signal heard in the video near it. Only with the gyro sync: by hand,
    // the video may have been synced to that very gun. Returns what it did, for the user.
    Q_INVOKABLE QString findGun();
    Q_INVOKABLE [[nodiscard]] qint64 getIdxOffsetByMs(qint64 ms) const;
    Q_INVOKABLE [[nodiscard]] qint64 moveIdxByMs(qint64 idx, qint64 ms) const;
    Q_INVOKABLE void exportToPremiere(const QString &produceFolder, const QString &prprojFile, bool withNarration);
    // What the Premiere export would do, for its dialog:
    // {"raceName" (empty if no race is selected), "chapters", "hasRoute", "templatePath", "templateExists",
    //  "projectPath" (with .prproj added, empty if none chosen), "projectExists",
    //  "suggestedProject" (a new one of this project's name, as a URL; may be empty),
    //  "otherOwners" (projects that have clips in the produce folder), "remade" (outdated clips it makes again),
    //  "narrationLines" (with a voice, to place in the first cut), "narrationNote" (what is wrong with it, or why none)}
    Q_INVOKABLE QVariantMap premiereExportInfo(const QString &prprojUrl) const;

    // The crew's notes for the narration, saved with the chapters and the races.
    // Of what is selected: {"kind": "chapter", "race" or "" (nothing), "name", "uuid" and "notes" of a chapter,
    // "beforeStart" and "afterFinish" of a race}
    Q_INVOKABLE [[nodiscard]] QVariantMap selectedNotes() const;
    Q_INVOKABLE void setChapterNotes(const QString &uuid, const QString &notes);
    // Of the current race: {"beforeStart", "afterFinish", "chapterNotes" (how many chapters have some)}
    Q_INVOKABLE [[nodiscard]] QVariantMap raceNotes() const;
    Q_INVOKABLE void setRaceNotes(const QString &beforeStart, const QString &afterFinish);
    // The narration of this project: {"srt", "srtExists", "newSrt" (where writing it puts it), "planFile", "notesFile"
    // (notes on the whole race), "error" (why it can't be written, empty if it can)}
    Q_INVOKABLE [[nodiscard]] QVariantMap narration() const;
    // The length of the intro in the Premiere template, sec; -1 if it can't be read
    Q_INVOKABLE [[nodiscard]] double templateIntroSec() const;
    // Plans the cut to write a narration for, into its planFile; ends with narrationPlanned
    Q_INVOKABLE void planNarration();
    // The manifest of this project's export to Premiere, as a path; empty if none. Never another project's.
    Q_INVOKABLE [[nodiscard]] QString premiereManifest() const;

    // The steps of making the video, see Workflow: [{"key", "state", "reason"}]
    Q_INVOKABLE [[nodiscard]] QVariantList workflow() const;
    // The state of the project that the steps depend on. Take it when a long step starts, for stepDone.
    Q_INVOKABLE [[nodiscard]] QVariantMap stepInputs() const;
    // A step was done, from these inputs. srt: the narration, for the steps "narration" and "voices"; introSec: the
    // length of the template's intro it was written with
    Q_INVOKABLE void stepDone(const QString &step, const QVariantMap &inputs, const QString &srt = "", double introSec = -1);
    // The user keeps what an outdated step made: it counts as made from what there is now
    Q_INVOKABLE void keepStep(const QString &step);
    [[nodiscard]] QString produceFolder() const;
    void setProduceFolder(const QString &url);
    // What to do before the chapters are found: [{"step", "text"}], empty if nothing
    Q_INVOKABLE [[nodiscard]] QVariantList beforeAutoChapters() const;
    // Of the current race: [{"name", "time", "auto"}]
    Q_INVOKABLE [[nodiscard]] QVariantList chapterList() const;

    // Route animation
    // Reads a GPX file: {"error": "", "routes": [{"name", "points"}], "waypoints": [names]}
    Q_INVOKABLE QVariantMap readGpx(const QString &url);
    Q_INVOKABLE void setRouteAnimation(double durationSec, double rotationDeg);
    Q_INVOKABLE void previewRouteAnimation();
    Q_INVOKABLE void makeRouteAnimation(const QString &produceFolder);
    // Tidal current particles of the route animation: CurrentStyle::toJson()
    Q_INVOKABLE void setRouteCurrents(const QVariantMap &style);
    // {"hasRoute", "routeName", "startName", "points": [{"name", "lat", "lon"}], "durationSec", "rotationDeg",
    //  "currents": CurrentStyle::toJson(), "hasGun"}
    [[nodiscard]] QVariantMap route() const;

    // Tidal currents from Tidetech: the API key (an app setting) and a download of the latest forecast
    // of the model covering the route, reported through currentsDownloaded
    Q_INVOKABLE [[nodiscard]] QString tidetechApiKey() const;
    Q_INVOKABLE void setTidetechApiKey(const QString &key);
    Q_INVOKABLE void downloadCurrents();
    // Folder of whole forecasts downloaded earlier (<dataset>-YYYY-MM-DD-HH.grb), as a URL; empty if none
    Q_INVOKABLE [[nodiscard]] QString currentsArchive() const;
    Q_INVOKABLE void setCurrentsArchive(const QString &folderUrl);

    // Race animation
    // {"canCreate", "reason" (why not), "gunUtcMs", "settings": RaceTracksSettings::toJson()}
    Q_INVOKABLE [[nodiscard]] QVariantMap raceTracksInfo() const;
    // Saves the settings, then reads the AIS and reports every target through raceTracksFound
    Q_INVOKABLE void findRaceTracks(const QVariantMap &settings, bool ignoreCache);
    Q_INVOKABLE void setRaceTracks(const QVariantMap &settings);
    // A frame of the clip at atFraction (0 to 1) of it, through raceAnimationPreviewReady
    Q_INVOKABLE void previewRaceAnimation(double atFraction);
    Q_INVOKABLE void makeRaceAnimation(const QString &produceFolder);

    // Mark positions: the GPX ones may be off. A mark that appears twice in the course moves everywhere.
    // {"name", "lat", "lon", "moved", "movedM" (from the GPX position), "isStart"} for each mark once
    Q_INVOKABLE [[nodiscard]] QVariantList marks() const;
    Q_INVOKABLE void moveMark(const QString &name, double lat, double lon);
    Q_INVOKABLE void resetMark(const QString &name);
    // A close-up of the mark, viewWidthM across, through markPreviewReady
    Q_INVOKABLE void previewMark(const QString &name, double viewWidthM);
    // Moves the mark to the click at (fx, fy), fractions of the close-up with this geometry
    Q_INVOKABLE void moveMarkToImagePoint(const QString &name, const QVariantMap &geometry, double fx, double fy);
    // Finds where the picked boats rounded the mark, through markFitted; the mark is not moved
    Q_INVOKABLE void fitMark(const QString &name);

    // The start line: pinged on the boat (B&G H5000), with the ends the user placed over it.
    // {"pinged", "valid", "lengthM", "hasPort", "hasStbd", "portMovedM", "stbdMovedM", "userPlaced"}
    Q_INVOKABLE [[nodiscard]] QVariantMap startLineInfo() const;
    // Moves an end to the click at (fx, fy), fractions of the close-up with this geometry
    Q_INVOKABLE void moveStartLineEndToImagePoint(bool port, const QVariantMap &geometry, double fx, double fy);
    // Back to the pinged line
    Q_INVOKABLE void resetStartLine();
    // The name previewMark takes for the start line
    Q_INVOKABLE [[nodiscard]] QString startLineName() const;

    std::list<CameraClipInfo *> *getCameraClipList()  {return &m_CameraClipsList;};

    [[nodiscard]] Chapter *getSelectedChapter() const;
    [[nodiscard]] RaceData *getSelectedRace() const;
    [[nodiscard]] uint64_t getUtcForIdx(qint64 idx) const {return m_InstrDataVector[idx].utc.getUnixTimeMs();};
    qint64 getIdxForUtc(uint64_t ulUtcMs);


public slots:
    void handleNewInstrDataVector();
    void handleProgress(const QString &state, int progress);



    void handleExportPremiereStarted();
    void handleExportPremiereFinished(const QString &moviePathUrl, const QString &message, const QString &manifestPath);


signals:
#pragma clang diagnostic push
#pragma ide diagnostic ignored "NotImplementedFunctions"
    void insta360PathChanged();
    void insta360ViewChanged();
    void isDirtyChanged();
    void projectNameChanged();
    void nmeaPathChanged();
    void logsTypeChanged();
    void polarPathChanged();
    void twaOffsetChanged();
    void cameraUtcOffsetMsChanged();
    void routeChanged();
    void produceFolderChanged();
    void notesChanged();
    void routePreviewReady(const QString &pngUrl, const QString &message);
    void currentsDownloaded(const QString &message);
    void downloadCurrentsSignal(const QJsonObject &route);
    void previewRouteAnimationSignal(const QJsonObject &route, const QString &pngPath);
    // boats: [{"mmsi", "name", "shipType", "own", "started", "finished", "autoSelected", "marksRounded",
    //          "marksTotal", "startSec", "finishSec", "lastSec"}], times in seconds from the gun, null if none
    void raceTracksFound(const QVariantList &boats, const QString &message);
    void raceAnimationPreviewReady(const QString &pngUrl, const QString &message);
    void markPreviewReady(const QString &pngUrl, const QString &markName, const QJsonObject &geometry, const QString &message);
    void markFitted(const QString &markName, bool ok, double lat, double lon, const QString &message);
    void previewMarkSignal(const QJsonObject &job, const QString &markName, const QString &pngPath, double viewWidthM);
    void fitMarkSignal(const QJsonObject &job, const QString &markName);
    void findRaceTracksSignal(const QJsonObject &job, bool ignoreCache);
    void previewRaceAnimationSignal(const QJsonObject &job, const QString &pngPath, double atFraction);
    void makeRaceAnimationSignal(const QString &produceFolder, const QJsonObject &job);
    void makeRouteAnimationSignal(const QString &produceFolder, const QJsonObject &route);

    void readData(const QString &insta360Dir, const QString &logsType, const QString &nmeaDir, const QString &polarFile, bool ignoreCache);
    void stop();
    void progressStatus(const QString &state, int progress);
    void fullPathReady(const QGeoPath fullPath);
    void loadStarted();
    void loadFinished();
    void racePathIdxChanged(uint64_t racePathIdx);

    void chapterSelected(QString uuid, QString chapterName, ChapterTypes::ChapterType chapterType, uint64_t startIdx, uint64_t endIdx, uint64_t gunIdx);
    void chapterUnSelected(QString uuid);
    void chapterAdded(QString uuid, QString chapterName, ChapterTypes::ChapterType chapterType, uint64_t startIdx, uint64_t endIdx, uint64_t gunIdx);
    void chapterUpdated(QString uuid, QString chapterName, ChapterTypes::ChapterType chapterType, uint64_t startIdx, uint64_t endIdx, uint64_t gunIdx);
    void chapterDeleted(QString uuid);

    void raceSelected(QString raceName, uint64_t startIdx, uint64_t endIdx);
    void raceUnSelected();

    // Production related signals
    void exportPremiere(const QString &produceFolder, const QString &prprojFile, const QString &polarFile, int cameraUtcOffsetMs, const QString &projectName, qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route, const QJsonObject &raceJob, const QString &raceInfoUrl, const QJsonObject &voiceover);
    void planCut(const QString &planFile, const QString &produceFolder, int cameraUtcOffsetMs, const QString &projectName, qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route, const QJsonObject &raceJob, const QString &raceInfoUrl);
    void narrationPlanned(const QString &error, const QStringList &warnings);

    void exportStarted();
    void exportFinished(const QString &message);

    void exportPremiereStarted();
    // manifestPath: empty if the export failed
    void exportPremiereFinished(const QString &message, const QString &manifestPath = "");

    void exportStats(const QString &polarUrl, const QString &path);
    void exportGpx(const QString &path);
    void exportExpeditionCsvSignal(const QString &path);

#pragma clang diagnostic pop

private:
    void makeRaceList();
    // Makes a route from the GPX file last read; returns an error message, empty on success
    QString routeFromGpx(const QString &routeName, const QString &startName, SailedRoute &route) const;
    // Reads the footage and logs, keeping the races if the data turns out to be the same (see racesFitData)
    void readKeepingRaces(bool ignoreCache);
    // Before the tree is rebuilt: the selection points into it. Takes the race's chapters off the map.
    void clearSelection();
    [[nodiscard]] bool racesFitData() const;
    // The race animation job for the worker; empty, with the reason, if it can't be made
    [[nodiscard]] QJsonObject raceJob(QString *reason = nullptr) const;
    [[nodiscard]] QJsonObject exportRaceJob() const;   // Empty if the user picked no boats
    [[nodiscard]] QJsonObject inputsNow() const;       // For Workflow, with the voices
    // The route animation job: the route and the gun of the current race, if known
    [[nodiscard]] QJsonObject routeJob() const;
    // What is known of the current race for finding its gun, marks and finish
    [[nodiscard]] CourseEventsInput courseEventsInput() const;
    // The gun of the Start chapter, else the one Auto chapters would find: the boats and the marks come before the
    // chapters. -1 if unknown.
    [[nodiscard]] qint64 gunOrFoundUtcMs() const;
    // The start line the instruments had at the gun, if it was pinged near the start mark; else {}
    [[nodiscard]] StartLine pingedStartLine() const;

private:
    Project m_project;
    GpxFile m_gpxFile;  // Last GPX file read, for importRoute
    int m_previewCount = 0;
    QJsonObject m_exportInputs;   // Of the export under way
    mutable QString m_foundGunKey;  // What m_foundGunUtcMs was found from
    mutable qint64 m_foundGunUtcMs = -1;
    // The instrument data before readKeepingRaces: the races are index ranges into it
    struct DataSpan {
        size_t count = 0;
        uint64_t firstUtcMs = 0, lastUtcMs = 0;
        bool operator==(const DataSpan &o) const {
            return count == o.count && firstUtcMs == o.firstUtcMs && lastUtcMs == o.lastUtcMs;
        }
    };
    [[nodiscard]] DataSpan dataSpan() const;
    DataSpan m_spanBeforeRead;
    bool m_checkRacesAfterRead = false;
    bool m_readStopped = false;
    TreeItem *rootItem;
    QThread workerThread;
    QGeoPath m_geoPath;

    // Gives the clips the times found by the gyro, or their own back
    void applyCameraSync();
    // The start signal heard in the video within a few seconds of the time, in instrument UTC; -1 if none
    [[nodiscard]] qint64 heardGunUtcMs(qint64 nearUtcMs) const;
    // The chapter gunUtcMs() is of, null if none
    [[nodiscard]] Chapter *gunChapter() const;
    std::list<CameraClipInfo *> m_CameraClipsList;
    std::vector<InstrumentInput> m_InstrDataVector;
    std::map<uint64_t, Performance> m_PerformanceMap;

    std::list<RaceData *> m_RaceDataList;

    QModelIndex m_selectedTreeIdx = QModelIndex();

    RaceData *m_pCurrentRace = nullptr;
    uint64_t m_ulCurrentInstrDataIdx = 0;
    QItemSelectionModel *m_selectionModel = nullptr;

    void deleteItem(QModelIndex itemIndex);
    void deleteAllRaces();
    void computeStats();
    void selectFirstChapter();

};


#endif //SAILVUE_RACETREEMODEL_H
