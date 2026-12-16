#ifndef SAILVUE_WORKER_H
#define SAILVUE_WORKER_H

#include <map>
#include <QObject>
#include <iostream>
#include <QGeoPath>
#include "navcomputer/IProgressListener.h"
#include "navcomputer/InstrumentInput.h"
#include "navcomputer/RaceData.h"
#include "navcomputer/Performance.h"
#include "cameras/CameraBase.h"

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
    void exportPremiere(const QString &produceFolder, const QString &prprojFile, const QString &polarFile, int cameraUtcOffsetMs, const QString &projectName, qint64 raceStartIdx, qint64 raceEndIdx);
    void exportStats(const QString &polarUrl, const QString &path);
    void exportGpx(const QString &path);
    void exportExpeditionCsv(const QString &path);
signals:
    void ProgressStatus(const QString &state, int progress);
    void pathAvailable();

    void exportPremiereStarted();
    void exportPremiereFinished(const QString &moviePathUrl, const QString &message);

    // GPX and CSV exports
    void exportStarted();
    void exportFinished(const QString &message);

private:
    // Camera clips whose time, shifted by the camera offset, overlaps the race [raceStartIdx, raceEndIdx]
    std::list<CameraClipInfo *> raceClips(qint64 raceStartIdx, qint64 raceEndIdx) const;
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
