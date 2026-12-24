#include <algorithm>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include "Workflow.h"
#include "SrtModel.h"
#include "movie/RaceAnimationMaker.h"
#include "movie/RouteAnimationMaker.h"

static const QString MANIFEST_SUFFIX = ".sailvue-premiere.json";
static const QString NARRATION_SUFFIX = "-narrative.srt";
static const QString UNKNOWN = "Made before sailvue kept track of changes";

static QJsonObject readJson(const QString &path) {
    if ( path.isEmpty() ) return {};
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

static QString text(const std::string &s) { return QString::fromStdString(s); }

QJsonObject Workflow::inputs(const Project &project, RaceData *race, const std::vector<InstrumentInput> &instruments) {
    const SailedRoute &route = project.route();
    const RaceTracksSettings &tracks = project.raceTracks();
    auto position = [](double lat, double lon) { return QString::asprintf("%.6f,%.6f", lat, lon); };
    QJsonObject in;

    QJsonObject marks;
    QStringList course{text(route.routeName())};
    for ( const auto &p : route.points() ){
        marks[text(p.name)] = position(p.lat, p.lon);
        course << text(p.name) + "@" + (p.moved() ? position(p.gpxLat, p.gpxLon) : position(p.lat, p.lon));
    }
    in["marks"] = marks;
    in["course"] = course.join(";");
    in["startLine"] = route.startLine().toJson();
    in["ownName"] = text(tracks.ownName);
    in["raceInfo"] = project.raceInfoPath();
    in["cameraOffset"] = Project::cameraUtcOffset();

    QJsonObject look = tracks.toJson();
    in["boats"] = look.take("boats");
    look.remove("ownName");
    look.remove("selectionMade");
    in["raceLook"] = look;
    const RouteAnimationParams &animation = route.animation();
    in["routeLook"] = QJsonObject{{"durationSec", animation.durationSec}, {"rotationDeg", animation.rotationDeg},
                                  {"currents", animation.currents.toJson()}};
    in["durations"] = QJsonArray{animation.durationSec, tracks.durationSec};

    qint64 gun = -1;
    if ( race != nullptr ){
        in["race"] = QString("%1-%2").arg(race->getStartIdx()).arg(race->getEndIdx());
        QJsonArray chapters;
        QStringList notes{text(race->getNotesBeforeStart()), text(race->getNotesAfterFinish())};
        for ( const Chapter *c : race->getChapters() ){
            chapters.append(QString("%1|%2|%3|%4|%5").arg(text(c->getName())).arg(int(c->getChapterType()))
                                    .arg(c->getStartIdx()).arg(c->getEndIdx()).arg(c->getGunIdx()));
            if ( !c->getNotes().empty() ) notes << text(c->getName()) + ": " + text(c->getNotes());
            if ( gun < 0 && c->getChapterType() == ChapterTypes::START && c->getGunIdx() < instruments.size() )
                gun = qint64(instruments[c->getGunIdx()].utc.getUnixTimeMs());
        }
        in["chapters"] = chapters;
        in["notes"] = notes.join("\n");
    }
    in["gun"] = gun;
    if ( animation.currents.show ) in["currentsGun"] = gun;   // The route clip only times its currents by it
    // As it will be read back: 5.0 is 5 then
    return QJsonDocument::fromJson(QJsonDocument(in).toJson()).object();
}

QJsonObject Workflow::inputsOf(const QString &step, const QJsonObject &inputs) {
    static const QStringList cut{"race", "marks", "startLine", "ownName", "boats", "chapters", "cameraOffset", "durations"};
    static const QHash<QString, QStringList> keys{
            {"marks", {"course"}},
            {"chapters", {"race", "marks", "startLine", "ownName", "raceInfo"}},
            {"route", {"marks", "routeLook", "currentsGun"}},
            {"race", {"race", "marks", "startLine", "ownName", "boats", "raceLook", "gun"}},
            {"narration", cut + QStringList{"raceInfo", "notes"}},
            {"export", cut + QStringList{"voices"}}};
    QJsonObject part;
    for ( const QString &key : keys.value(step) ){
        if ( inputs.contains(key) ) part[key] = inputs[key];
    }
    return part;
}

QStringList Workflow::movedMarks(const QJsonObject &was, const QJsonObject &now) {
    QStringList moved;
    const QJsonObject before = was["marks"].toObject(), after = now["marks"].toObject();
    for ( const QString &name : after.keys() ){
        if ( before.contains(name) && before[name] != after[name] ) moved << name;
    }
    return moved;
}

QStringList Workflow::changes(const QJsonObject &was, const QJsonObject &now) {
    static const QList<std::pair<QString, QString>> texts{
            {"race", "the race starts or ends elsewhere"},
            {"course", "the course was changed"},
            {"startLine", "the start line was moved"},
            {"ownName", "our boat's name was changed"},
            {"boats", "other boats were picked"},
            {"raceInfo", "the race info folder was changed"},
            {"chapters", "the chapters were changed"},
            {"gun", "the gun time was changed"},
            {"currentsGun", "the gun time was changed"},
            {"cameraOffset", "the camera sync was changed"},
            {"routeLook", "its settings were changed"},
            {"raceLook", "its settings were changed"},
            {"durations", "a map clip got another length"},
            {"notes", "the notes were changed"},
            {"voices", "the voices were made again"}};
    QStringList list;
    if ( was.contains("marks") ){
        if ( was["marks"].toObject().keys() != now["marks"].toObject().keys() ){
            list << "the course was changed";
        } else if ( const QStringList moved = movedMarks(was, now); !moved.isEmpty() ){
            list << moved.join(", ") + (moved.size() > 1 ? " were moved" : " was moved");
        }
    }
    for ( const auto &[key, what] : texts ){
        if ( was.contains(key) && was[key] != now[key] && !list.contains(what) ) list << what;
    }
    return list;
}

static Workflow::Step redo(const QString &key, const QStringList &changes) {
    QString reason = changes.join(", ");
    reason[0] = reason[0].toUpper();
    return {key, "redo", reason + " since"};
}

std::vector<Workflow::Step> Workflow::steps(const Project &project, const QJsonObject &inputsNow, const QString &manifest) {
    const SailedRoute &route = project.route();
    const RaceTracksSettings &tracks = project.raceTracks();
    const bool hasAis = project.logsType() != "EXPEDITION" && !route.isEmpty();
    const QString folder = produceFolder(project, manifest);
    QJsonObject now = inputsNow;
    const QString srt = narrationFile(project, manifest);
    now["voices"] = fileStamp(adjustedFile(srt));
    auto changed = [&](const QString &step) { return changes(project.madeFrom(step), inputsOf(step, now)); };

    std::vector<Step> steps;
    // Marks: looked at, or at least one is moved
    if ( route.isEmpty() ){
        steps.push_back({"marks", "none", "The project has no course GPX: File > Project settings"});
    } else if ( std::any_of(route.points().begin(), route.points().end(), [](const auto &p) { return p.moved(); })
                || (!project.madeFrom("marks").isEmpty() && changed("marks").isEmpty()) ){
        steps.push_back({"marks", "done", ""});
    } else {
        steps.push_back({"marks", "todo", "All marks are where the GPX has them, which may be 100 m off"});
    }

    if ( tracks.ownName.empty() )
        steps.push_back({"boats", "todo", "Our boat has no name, so it is not found in the race results"});
    else if ( hasAis && !tracks.selectionMade )
        steps.push_back({"boats", "todo", "No boats are picked for the race animation"});
    else
        steps.push_back({"boats", "done", ""});

    const QJsonObject chaptersFrom = project.madeFrom("chapters");
    if ( !chaptersFrom.isEmpty() && chaptersFrom["race"] == now["race"] ){
        const QStringList what = changed("chapters");
        steps.push_back(what.isEmpty() ? Step{"chapters", "done", ""} : redo("chapters", what));
    } else if ( now["chapters"].toArray().isEmpty() ){
        steps.push_back({"chapters", "todo", "The race has no chapters"});
    } else {
        steps.push_back({"chapters", "done", UNKNOWN});
    }

    auto clip = [&](const QString &step, const std::filesystem::path &file, const QString &impossible) {
        if ( !impossible.isEmpty() ) return Step{step, "none", impossible};
        if ( folder.isEmpty() || !std::filesystem::exists(file) ) return Step{step, "todo", "Not made yet"};
        const QJsonObject record = readClipRecord(file);
        if ( record.isEmpty() ) return Step{step, "done", UNKNOWN};
        const QStringList what = changes(record["madeFrom"].toObject(), inputsOf(step, now));
        return what.isEmpty() ? Step{step, "done", ""} : redo(step, what);
    };
    const std::filesystem::path dir = folder.toStdString();
    steps.push_back(clip("route", RouteAnimationMaker::clipPath(dir), route.isEmpty() ? "The project has no course GPX" : ""));
    steps.push_back(clip("race", RaceAnimationMaker::clipPath(dir),
                         hasAis ? "" : "It needs a course GPX and the AIS of YDVR logs"));

    const bool written = QFileInfo::exists(srt);
    if ( !written )
        steps.push_back({"narration", "todo", "Not written yet"});
    else if ( const QStringList what = changed("narration"); !what.isEmpty() )
        steps.push_back(redo("narration", what));
    else
        steps.push_back({"narration", "done", project.madeFrom("narration").isEmpty() ? UNKNOWN : ""});

    const QFileInfo adjusted(adjustedFile(srt));
    const QJsonObject voices = project.madeFrom("voices");
    if ( !written || !adjusted.exists() )
        steps.push_back({"voices", "todo", written ? "Not made yet" : "They are made from the narration"});
    else if ( voices["srt"].toString() == srt ? voices["stamp"].toString() != fileStamp(srt)
                                              : QFileInfo(srt).lastModified() > adjusted.lastModified() )
        steps.push_back({"voices", "redo", "The lines were changed since"});
    else
        steps.push_back({"voices", "done", ""});

    if ( manifest.isEmpty() )
        steps.push_back({"export", "todo", "Not exported yet"});
    else if ( project.madeFrom("export").isEmpty() )
        steps.push_back({"export", "done", UNKNOWN});
    else if ( const QStringList what = changed("export"); !what.isEmpty() )
        steps.push_back(redo("export", what));
    else
        steps.push_back({"export", "done", ""});
    return steps;
}

// ---- The narration

// <race>/60-VOICEOVER, empty if no race folder is known
static QString voiceoverFolder(const Project &project, const QString &manifest) {
    QString root = Workflow::raceRoot(project.projectName());
    if ( root.isEmpty() ) root = Workflow::raceRoot(Workflow::produceFolder(project, manifest));
    return root.isEmpty() ? "" : root + "/60-VOICEOVER";
}

static QString newNarrationStem(const Project &project, const QString &manifest) {
    const QString folder = voiceoverFolder(project, manifest);
    const QString name = QFileInfo(project.projectName()).completeBaseName();
    return folder.isEmpty() ? "" : folder + "/" + name + "/" + name;
}

QString Workflow::planFile(const Project &project, const QString &manifest) {
    const QString stem = newNarrationStem(project, manifest);
    return stem.isEmpty() ? "" : stem + MANIFEST_SUFFIX;
}

QString Workflow::newNarrationFile(const Project &project, const QString &manifest) {
    const QString stem = newNarrationStem(project, manifest);
    return stem.isEmpty() ? "" : stem + NARRATION_SUFFIX;
}

QString Workflow::narrationFile(const Project &project, const QString &manifest) {
    // The one recorded may be under the project's old name. A copy of a project made in the Finder has the record too,
    // so the plan beside the .srt has to be of this project.
    const QString recorded = project.madeFrom("narration")["srt"].toString();
    if ( recorded.endsWith(NARRATION_SUFFIX) && QFileInfo::exists(recorded) ){
        const QString plan = recorded.chopped(NARRATION_SUFFIX.size()) + MANIFEST_SUFFIX;
        if ( QFileInfo::exists(plan) && !isForeign(plan, plan, project.projectName()) ) return recorded;
    }
    const QString own = newNarrationFile(project, manifest);
    if ( QFileInfo::exists(own) || !manifest.endsWith(MANIFEST_SUFFIX) ) return own;
    // Before 2026-12-23 it was written for an export
    const QString take = QFileInfo(manifest).fileName().chopped(MANIFEST_SUFFIX.size());
    const QString old = voiceoverFolder(project, manifest) + "/" + take + "-AI/" + take + NARRATION_SUFFIX;
    return QFileInfo::exists(old) ? old : own;
}

QString Workflow::adjustedFile(const QString &srt) {
    return srt.isEmpty() ? "" : srt.chopped(4) + "_adjusted.srt";
}

double Workflow::narrationIntroSec(const Project &project, const QString &srt) {
    if ( const QJsonValue v = readClipRecord(srt.toStdString())["introSec"]; v.isDouble() ) return v.toDouble();
    const QJsonObject from = project.madeFrom("narration");
    return from["srt"].toString() == srt ? from["introSec"].toDouble(-1) : -1;
}

QJsonObject Workflow::voiceover(const QString &adjustedSrt, double introSec) {
    SrtModel srt;
    if ( !QFileInfo::exists(adjustedSrt) || !srt.load(adjustedSrt).isEmpty() ) return {};
    static const QRegularExpression name("^(\\d+)-.*\\.mp3$", QRegularExpression::CaseInsensitiveOption);
    const QDir dir = QFileInfo(adjustedSrt).dir();
    QHash<int, QString> files;
    for ( const QString &file : dir.entryList(QDir::Files, QDir::Name) ){
        if ( const auto m = name.match(file); m.hasMatch() ) files[m.captured(1).toInt()] = dir.absoluteFilePath(file);
    }
    QJsonArray lines;
    int missing = 0;
    for ( int row = 0; row < srt.count(); row++ ){
        const int number = srt.data(srt.index(row), SrtModel::NumberRole).toInt();
        if ( !files.contains(number) ){
            missing++;
            continue;
        }
        QJsonObject line{{"number", number}, {"file", files[number]},
                         {"startSec", srt.data(srt.index(row), SrtModel::StartSecRole).toDouble()}};
        if ( srt.data(srt.index(row), SrtModel::JoinedRole).toBool() ) line["joined"] = true;
        lines.append(line);
    }
    QJsonObject o{{"srt", adjustedSrt}, {"lines", lines}, {"missing", missing}};
    if ( introSec >= 0 ) o["introSec"] = introSec;
    return o;
}

QString Workflow::fileStamp(const QString &path) {
    QFile file(path);
    if ( path.isEmpty() || !file.open(QIODevice::ReadOnly) ) return "";
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Md5).toHex();
}

// ---- Map clips

static QString recordPath(const std::filesystem::path &clip) {
    return text(clip.string()) + ".sailvue.json";
}

QJsonObject Workflow::clipRecord(const Project &project, const QString &step, const QJsonObject &inputs) {
    return {{"project", project.projectName()}, {"madeFrom", inputsOf(step, inputs)}};
}

bool Workflow::writeClipRecord(const std::filesystem::path &clip, const QJsonObject &record) {
    if ( record.isEmpty() ) {   // Better unknown than the last clip's
        QFile::remove(recordPath(clip));
        return true;
    }
    QSaveFile file(recordPath(clip));
    return file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(record).toJson()) > 0 && file.commit();
}

QJsonObject Workflow::readClipRecord(const std::filesystem::path &clip) {
    return readJson(recordPath(clip));
}

bool Workflow::clipIsCurrent(const std::filesystem::path &clip, const QJsonObject &job) {
    if ( !std::filesystem::exists(clip) ) return false;
    const QJsonObject was = readClipRecord(clip)["madeFrom"].toObject();
    const QJsonObject now = job["record"].toObject()["madeFrom"].toObject();
    return now.isEmpty() || changes(was, now).isEmpty();
}

// ---- Files

QString Workflow::raceRoot(const QString &path) {
    for ( QDir dir(path); ; ){
        if ( dir.dirName() == "80-SAILVUE" )
            return QFileInfo(dir.absolutePath()).path();
        const QString parent = QFileInfo(dir.absolutePath()).path();
        if ( parent == dir.absolutePath() || parent == "." )
            return "";
        dir.setPath(parent);
    }
}

bool Workflow::sameFile(const QString &a, const QString &b) {
    if ( a.isEmpty() || b.isEmpty() ) return false;
    auto path = [](const QString &p) {
        const QString canonical = QFileInfo(p).canonicalFilePath();   // Empty if it doesn't exist
        return canonical.isEmpty() ? QDir::cleanPath(QFileInfo(p).absoluteFilePath()) : canonical;
    };
    return path(a) == path(b);
}

bool Workflow::isForeign(const QString &manifest, const QString &lastExport, const QString &projectFile) {
    const QString from = readJson(manifest)["sailvueProject"].toString();
    if ( sameFile(from, projectFile) ) return false;
    // The project's own last export, made before its file was renamed or moved. If that file is still there, this
    // one is a copy of it, made in the Finder.
    return !(sameFile(manifest, lastExport) && !QFileInfo::exists(from));
}

QString Workflow::findManifest(const QString &lastExport, const QString &projectFile) {
    if ( !lastExport.isEmpty() && QFileInfo::exists(lastExport) && !isForeign(lastExport, lastExport, projectFile) )
        return lastExport;
    const QString root = raceRoot(projectFile);
    if ( root.isEmpty() ) return "";
    const auto found = QDir(root + "/00-PROJECTS").entryInfoList({"*" + MANIFEST_SUFFIX}, QDir::Files, QDir::Time);
    for ( const QFileInfo &file : found ){
        if ( sameFile(readJson(file.absoluteFilePath())["sailvueProject"].toString(), projectFile) )
            return file.absoluteFilePath();
    }
    return "";
}

QString Workflow::produceFolder(const Project &project, const QString &manifest) {
    if ( !project.produceFolder().isEmpty() ) return project.produceFolder();
    if ( const QString folder = readJson(manifest)["produceFolder"].toString(); !folder.isEmpty() ) return folder;
    const QString root = raceRoot(project.projectName());
    return root.isEmpty() ? "" : root + "/80-SAILVUE/20-OVERLAYS/" + QFileInfo(project.projectName()).completeBaseName();
}

QStringList Workflow::otherOwners(const QString &produceFolder, const QString &projectFile) {
    QStringList owners;
    auto add = [&](const QString &owner) {
        const QString name = QFileInfo(owner).completeBaseName();
        if ( !owner.isEmpty() && !sameFile(owner, projectFile) && !owners.contains(name) ) owners << name;
    };
    if ( produceFolder.isEmpty() || !QFileInfo::exists(produceFolder) ) return owners;
    const std::filesystem::path dir = produceFolder.toStdString();
    for ( const auto &clip : {RouteAnimationMaker::clipPath(dir), RaceAnimationMaker::clipPath(dir)} )
        add(readClipRecord(clip)["project"].toString());
    if ( const QString root = raceRoot(produceFolder); !root.isEmpty() ){
        for ( const QFileInfo &file : QDir(root + "/00-PROJECTS").entryInfoList({"*" + MANIFEST_SUFFIX}, QDir::Files) ){
            const QJsonObject manifest = readJson(file.absoluteFilePath());
            if ( sameFile(manifest["produceFolder"].toString(), produceFolder) ) add(manifest["sailvueProject"].toString());
        }
    }
    return owners;
}

QString Workflow::newPremiereProject(const QString &projectFile) {
    const QString root = raceRoot(projectFile);
    if ( root.isEmpty() ) return "";
    const QString stem = root + "/00-PROJECTS/" + QFileInfo(projectFile).completeBaseName();
    for ( int n = 1; ; n++ ){
        const QString name = n == 1 ? stem : stem + "-" + QString::number(n);
        if ( !QFileInfo::exists(name + ".prproj") && !QFileInfo::exists(name + MANIFEST_SUFFIX) ) return name + ".prproj";
    }
}
