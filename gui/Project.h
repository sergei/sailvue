#ifndef SAILVUE_PROJECT_H
#define SAILVUE_PROJECT_H


#include <iostream>
#include <qqml.h>
#include <QJsonObject>
#include <QSettings>
#include "navcomputer/RaceData.h"
#include "navcomputer/SurfDetector.h"
#include "navcomputer/GpxRoute.h"
#include "navcomputer/RaceTracksSettings.h"
#include "Settings.h"

class Project {
public:
    explicit Project(std::list<RaceData *> &mRaceDataList);

    void setProjectName(const QString &name){
        m_projectName = name;
        m_isDirty = true;
    }

    void setInsta360Path(const QString &path){
        m_insta360Path = path;
        m_isDirty = true;
        std::cout << "set insta 360 path to " << path.toStdString() << std::endl;
    }

    void setNmeaPath(const QString &path){
        m_nmeaPath = path;
        m_isDirty = true;
        std::cout << "set nmea path to " << path.toStdString() << std::endl;
    }

    void setLogsType(const QString &logsType){
        m_logsType = logsType;
        m_isDirty = true;
        std::cout << "set log type to " << m_logsType.toStdString() << std::endl;
    }

    void setPolarPath(const QString &path);

    // Insta360 preview view direction, degrees
    void setInsta360View(double yaw, double pitch, double roll, double hfov){
        if ( yaw == m_viewYaw && pitch == m_viewPitch && roll == m_viewRoll && hfov == m_viewHfov )
            return;
        m_viewYaw = yaw;
        m_viewPitch = pitch;
        m_viewRoll = roll;
        m_viewHfov = hfov;
        m_isDirty = true;
    }
    [[nodiscard]] double viewYaw() const { return m_viewYaw; }
    [[nodiscard]] double viewPitch() const { return m_viewPitch; }
    [[nodiscard]] double viewRoll() const { return m_viewRoll; }
    [[nodiscard]] double viewHfov() const { return m_viewHfov; }

    // Course sailed, imported from GPX; empty if none
    void setRoute(const SailedRoute &route){
        m_route = route;
        m_isDirty = true;
    }
    void setRouteAnimation(double durationSec, double rotationDeg){
        if ( durationSec == m_route.animation().durationSec && rotationDeg == m_route.animation().rotationDeg )
            return;
        m_route.animation().durationSec = durationSec;
        m_route.animation().rotationDeg = rotationDeg;
        m_isDirty = true;
    }
    [[nodiscard]] const SailedRoute &route() const { return m_route; }
    SailedRoute &route() { return m_route; }
    void routeChanged(){
        m_isDirty = true;
    }

    // The GPX file the route was imported from, as a URL; empty if none (or imported before it was saved).
    // Only to show it and to pick again from it: the route itself is in the project.
    void setGpxPath(const QString &path){
        if ( path == m_gpxPath )
            return;
        m_gpxPath = path;
        m_isDirty = true;
    }
    [[nodiscard]] QString gpxPath() const { return m_gpxPath; }

    // Folder with the NOR, SI and results of the race for the narration, as a URL; empty if none
    void setRaceInfoPath(const QString &path){
        if ( path == m_raceInfoPath )
            return;
        m_raceInfoPath = path;
        m_isDirty = true;
    }
    [[nodiscard]] QString raceInfoPath() const { return m_raceInfoPath; }

    // The manifest of the last export to Premiere, as a path: the take the narration is made for; empty if none
    void setPremiereManifest(const QString &path){
        if ( path == m_premiereManifest )
            return;
        m_premiereManifest = path;
        m_isDirty = true;
    }
    [[nodiscard]] QString premiereManifest() const { return m_premiereManifest; }

    // Where the clips of this project go, as a path; empty for the usual place (Workflow::produceFolder)
    void setProduceFolder(const QString &folder){
        if ( folder == m_produceFolder )
            return;
        m_produceFolder = folder;
        m_isDirty = true;
    }
    [[nodiscard]] QString produceFolder() const { return m_produceFolder; }

    // What a step of making the video was made from (see Workflow); empty if it isn't known
    void setMadeFrom(const QString &step, const QJsonObject &inputs){
        if ( m_madeFrom[step].toObject() == inputs )
            return;
        m_madeFrom[step] = inputs;
        m_isDirty = true;
    }
    [[nodiscard]] QJsonObject madeFrom(const QString &step) const { return m_madeFrom[step].toObject(); }

    // Race animation: boats picked from the AIS, groups and colors
    void setRaceTracks(const RaceTracksSettings &raceTracks){
        if ( raceTracks == m_raceTracks )
            return;
        m_raceTracks = raceTracks;
        m_isDirty = true;
    }
    [[nodiscard]] const RaceTracksSettings &raceTracks() const { return m_raceTracks; }

    [[nodiscard]] QString projectName() const{
        return m_projectName;
    }

    [[nodiscard]] bool isDirty() const {
        return m_isDirty;
    }

    [[nodiscard]] QString insta360Path() const{
        return m_insta360Path;
    }

    [[nodiscard]] QString nmeaPath() const{
        return m_nmeaPath;
    }

    [[nodiscard]] QString logsType() const{
        return m_logsType;
    }

    [[nodiscard]] QString polarPath() const{
        return m_polarPath;
    }

    // Back to an untitled project without data. The races are the caller's; the app-wide settings stay.
    void reset();

    bool load(const QString &path);
    bool save();
    // The new project starts without the exports, clips and narration of the old one: they stay the old one's
    bool saveAs(const QString &path);

    void fromJson(const  QJsonObject &json);
    [[nodiscard]] QJsonObject toJson() const;

    void raceDataChanged(){
        m_isDirty = true;
    }

    static void setTwaOffset(const double twaOffset);
    static double twaOffset();

    // Instrument UTC = clip UTC + this. By hand it is the whole difference of the clocks. When the clips are synced by the
    // gyro their times are right already, and it is a trim on top, kept apart.
    static void setCameraUtcOffset(const int cameraUtcOffsetMs);
    static int cameraUtcOffset();
    static int manualCameraUtcOffset();
    // The user wants the gyro sync, on unless turned off
    static void setGyroSyncWanted(bool wanted);
    static bool gyroSyncWanted();
    // The clips now loaded are synced by it (RaceTreeModel::applyCameraSync)
    static void setGyroSynced(bool synced);
    static bool gyroSynced();
    // The sync, to see if it changed: the offset by hand as a number, else a text
    static QJsonValue cameraSyncKey();

    static void setSurfParams(const SurfParams &params);
    static SurfParams surfParams();

private:
    std::list<RaceData *> &m_RaceDataList;
    QString m_projectName = "Untitled";
    QString m_insta360Path = "";
    QString m_nmeaPath = "";
    QString m_logsType = "";
    QString m_polarPath = "";
    double m_viewYaw = 0;
    double m_viewPitch = 0;
    double m_viewRoll = 0;
    double m_viewHfov = 90;
    SailedRoute m_route;
    QString m_gpxPath = "";
    QString m_raceInfoPath = "";
    QString m_premiereManifest = "";
    QString m_produceFolder = "";
    QJsonObject m_madeFrom;
    RaceTracksSettings m_raceTracks;
    bool m_isDirty = false;

    bool storeProject(const QString path);
};


#endif //SAILVUE_PROJECT_H
