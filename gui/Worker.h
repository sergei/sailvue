#ifndef SAILVUE_WORKER_H
#define SAILVUE_WORKER_H

#include "adobe_premiere/PremiereManifest.h"
#include "adobe_premiere/RaceFacts.h"
#include <map>
#include <QObject>
#include <iostream>
#include <QGeoPath>
#include <QJsonObject>
#include "navcomputer/IProgressListener.h"
#include "navcomputer/InstrumentInput.h"
#include "navcomputer/RaceData.h"
#include "navcomputer/Performance.h"
#include "cameras/CameraBase.h"
#include "navcomputer/AisTrack.h"
#include "navcomputer/RaceTrackFilter.h"
#include "navcomputer/CurrentStyle.h"

class MapAnimation;

class Worker : public QObject, IProgressListener  {
    Q_OBJECT

public:
    explicit Worker(std::list<CameraClipInfo *> &rCameraClipsList,
                    std::vector<InstrumentInput> &rInstrDataVector,
                    std::map<uint64_t, Performance> &rPerformanceMap,
                    std::list<RaceData *> &raceDataList)
                    : m_rCameraClipsList(rCameraClipsList),
                      m_rInstrDataVector(rInstrDataVector),
                      m_rPerformanceMap(rPerformanceMap),
                      m_RaceDataList(raceDataList)
                    {}
    void progress(const std::string& state, int progress) override;
    bool stopRequested() override;

public slots:
    void readData(const QString &insta360Dir, const QString &logsType, const QString &nmeaDir, const QString &polarFile, bool bIgnoreCache);
    void stopWork() ;
    // raceJob: the race animation job (see RaceTreeModel::raceJob), empty if the project has none
    void exportPremiere(const QString &produceFolder, const QString &prprojFile, const QString &polarFile, int cameraUtcOffsetMs, const QString &projectName, qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route, const QJsonObject &raceJob, const QString &raceInfoUrl, const QJsonObject &voiceover);
    // Writes the manifest and the race facts as an export would, for the narration. Makes no clips. planFile: the
    // manifest to write. The other parameters are as in exportPremiere.
    void planCut(const QString &planFile, const QString &produceFolder, int cameraUtcOffsetMs, const QString &projectName, qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route, const QJsonObject &raceJob, const QString &raceInfoUrl);
    // Race animation. job: {"ydvrDir", "route", "gunUtcMs", "raceEndUtcMs", "raceStartIdx", "raceEndIdx", "settings"}
    void findRaceTracks(const QJsonObject &job, bool ignoreCache);
    void previewRaceAnimation(const QJsonObject &job, const QString &pngPath, double atFraction);
    void makeRaceAnimation(const QString &produceFolder, const QJsonObject &job);
    // Mark positions: a close-up of a mark with the picked boats' tracks, and the fit of a mark to them
    void previewMark(const QJsonObject &job, const QString &markName, const QString &pngPath, double viewWidthM);
    void fitMark(const QJsonObject &job, const QString &markName);
    // Tidal currents: downloads the latest forecast of the current model covering the route
    void downloadCurrents(const QJsonObject &route);
    // Route animation: route is SailedRoute::toJson(), plus "gunUtcMs" of the race when known
    void makeRouteAnimation(const QString &produceFolder, const QJsonObject &route);
    void previewRouteAnimation(const QJsonObject &route, const QString &pngPath);
    void exportStats(const QString &polarUrl, const QString &path);
    void exportGpx(const QString &path);
    void exportExpeditionCsv(const QString &path);
signals:
    void ProgressStatus(const QString &state, int progress);
    void pathAvailable();

    void exportPremiereStarted();
    // manifestPath: what the narration is made from; empty if the export failed
    void exportPremiereFinished(const QString &moviePathUrl, const QString &message, const QString &manifestPath = "");
    void cutPlanned(const QString &error, const QStringList &warnings);

    // pngUrl is empty if the preview failed
    void routePreviewReady(const QString &pngUrl, const QString &message);

    // One map per AIS target, see RaceTreeModel::raceTracksFound
    void raceTracksFound(const QVariantList &boats, const QString &message);
    void raceAnimationPreviewReady(const QString &pngUrl, const QString &message);
    // geometry: MarkCloseUpMaker::geometry(), to turn a click into a position
    void markPreviewReady(const QString &pngUrl, const QString &markName, const QJsonObject &geometry, const QString &message);
    void markFitted(const QString &markName, bool ok, double lat, double lon, const QString &message);

    // GPX and CSV exports, route animation
    void currentsDownloaded(const QString &message);
    void exportStarted();
    void exportFinished(const QString &message);

private:
    // Finds the time of each camera clip by its gyro and the compass, see GyroSync
    void syncCameraClips();
    // Camera clips whose time, shifted by the camera offset, overlaps the race [raceStartIdx, raceEndIdx]
    std::list<CameraClipInfo *> raceClips(qint64 raceStartIdx, qint64 raceEndIdx) const;
    // Renders the route animation into the produce folder. Returns false with a message on failure or stop.
    bool renderRouteAnimation(const std::filesystem::path &produceFolder, const QJsonObject &route, QString &message);
    // AIS tracks for the job, from the cache or the YDVR files. Returns false with a message if none.
    bool loadAisTracks(const QJsonObject &job, bool ignoreCache, QString &message);
    // Our GPS track over the race, one point every 2 s
    [[nodiscard]] std::vector<AisPoint> ownTrack(qint64 raceStartIdx, qint64 raceEndIdx) const;
    // What raceCut found, for the race facts
    struct RaceCutInfo {
        std::vector<NamedTime> legEnds;      // Our mark roundings and events, as the cut uses them
        int64_t ownFinishUtcMs = -1;
        std::vector<BoatRaceResult> fleet;   // The picked boats and ours
    };
    // Writes the manifest and the race facts beside the Premiere project, which need not exist: the first cut, the
    // same for the narration's plan and for the export. Returns how many camera clips it has; throws if not written.
    size_t writeCut(const std::filesystem::path &prprojFile, const std::filesystem::path &produceFolder,
                    const std::list<CameraClipInfo *> &clips, int cameraUtcOffsetMs, const QString &projectName,
                    qint64 raceStartIdx, qint64 raceEndIdx, const QJsonObject &route, const QJsonObject &raceJob,
                    const QString &raceInfoUrl, const std::optional<std::string> &routeClip,
                    const std::optional<std::string> &raceClip, const QJsonObject &extra, bool overlaysMade,
                    std::vector<std::string> &warnings);
    // The first cut with the race animation leg by leg between the start and our mark roundings
    std::vector<CutEntry> raceCut(const QJsonObject &raceJob, const std::list<Chapter *> &chapters,
                                  std::vector<ManifestClip> &clips, int64_t timeAdjustmentMs,
                                  std::vector<std::string> &warnings, RaceCutInfo *info = nullptr);
    // Writes <project>.sailvue-race-facts.json for the narrative generator
    void writeRaceFacts(const std::filesystem::path &prprojFile, const std::string &projectName,
                        qint64 raceStartIdx, qint64 raceEndIdx, const std::list<Chapter *> &chapters,
                        const QJsonObject &route, int64_t cameraUtcOffsetMs, const RaceCutInfo &info,
                        const std::string &raceInfoFolder, const CrewNotes &notes,
                        std::vector<std::string> &warnings);
    bool renderRaceAnimation(const std::filesystem::path &produceFolder, const QJsonObject &job, QString &message);
    // Gives the clip its tidal currents when the style shows them. note: why there are none, or other news.
    // Returns false only when stopped.
    bool addCurrents(MapAnimation &maker, const CurrentStyle &style, QString &note);
    std::string m_aisKey;              // What m_aisTracks were read for
    std::vector<AisTrack> m_aisTracks;
    bool b_keepRunning = true;
    std::list<CameraClipInfo *> &m_rCameraClipsList;
    std::vector<InstrumentInput> &m_rInstrDataVector;
    std::map<uint64_t, Performance> &m_rPerformanceMap;
    std::list<RaceData *> &m_RaceDataList;
    CameraBase *m_pCamera = nullptr;

    void computeStats(const QString &polarUrl);
    void computeStatsForCsv(const QString &polarUrl);
};


#endif //SAILVUE_WORKER_H
