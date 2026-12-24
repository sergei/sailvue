#include <gtest/gtest.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include "gui/Project.h"
#include "gui/Workflow.h"
#include "movie/RaceAnimationMaker.h"
#include "movie/RouteAnimationMaker.h"

static void write(const QString &path, const QByteArray &text) {
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write(text);
}

static const QByteArray LINES = "1\n00:00:08,500 --> 00:00:10,000\n[Joe]: Hello\n\n"
                                "2\n00:00:12,000 --> 00:00:13,000\n[+Shirley]: Hi\n\n";

// A race folder with one project that went through all the steps
class WorkflowTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = QFileInfo(dir.path()).canonicalFilePath() + "/RACE";
        file = root + "/80-SAILVUE/10-PROJECTS/take3.json";
        write(file, "{}");
        project.setProjectName(file);
        project.setLogsType("YDVR");
        project.setRoute(SailedRoute({"Course", {{"M1", 37.8, -122.4}, {"M2", 37.8, -122.5}}}, {"A", 37.81, -122.45}));
        RaceTracksSettings tracks;
        tracks.ownName = "Sun Dragon";
        tracks.boats = {{123, 0}};
        tracks.selectionMade = true;
        project.setRaceTracks(tracks);
        race = new RaceData(0, 1000);
        chapter = new Chapter(QUuid::createUuid(), 100, 200);
        chapter->SetName("M1");
        chapter->setChapterType(ChapterTypes::MARK_ROUNDING);
        chapter->SetGunIdx(150);
        race->insertChapter(chapter);
        races.push_back(race);
    }
    void TearDown() override {
        for ( auto *r : races ) delete r;
    }

    QJsonObject inputs() { return Workflow::inputs(project, race, {}); }
    QString manifest() { return Workflow::findManifest(project.premiereManifest(), project.projectName()); }

    QString exportFrom(const QString &name, const QString &owner, const QString &folder) {
        const QString path = root + "/00-PROJECTS/" + name + ".sailvue-premiere.json";
        write(path, QJsonDocument(QJsonObject{{"sailvueProject", owner}, {"produceFolder", folder}}).toJson());
        write(root + "/00-PROJECTS/" + name + ".sailvue-race-facts.json", "{}");
        return path;
    }

    void doAll() {
        const std::filesystem::path folder = Workflow::produceFolder(project, "").toStdString();
        project.setMadeFrom("marks", Workflow::inputsOf("marks", inputs()));
        project.setMadeFrom("chapters", Workflow::inputsOf("chapters", inputs()));
        for ( const auto &[step, clip] : {std::pair{"route", RouteAnimationMaker::clipPath(folder)},
                                          std::pair{"race", RaceAnimationMaker::clipPath(folder)}} ){
            write(QString::fromStdString(clip.string()), "clip");
            ASSERT_TRUE(Workflow::writeClipRecord(clip, Workflow::clipRecord(project, step, inputs())));
        }
        // The narration comes before the export
        srt = Workflow::newNarrationFile(project, "");
        ASSERT_EQ(srt, root + "/60-VOICEOVER/take3/take3-narrative.srt");
        write(Workflow::planFile(project, ""), QJsonDocument(QJsonObject{{"sailvueProject", file}}).toJson());
        write(srt, LINES);
        QJsonObject narration = Workflow::inputsOf("narration", inputs());
        narration["srt"] = srt;
        project.setMadeFrom("narration", narration);
        write(Workflow::adjustedFile(srt), LINES);
        write(root + "/60-VOICEOVER/take3/001-Hello-3e6723f987eab67dbb0c17d2abe70f1c.mp3", "x");
        project.setMadeFrom("voices", {{"srt", srt}, {"stamp", Workflow::fileStamp(srt)}});
        project.setPremiereManifest(exportFrom("take3", file, QString::fromStdString(folder.string())));
        QJsonObject now = inputs();
        now["voices"] = Workflow::fileStamp(Workflow::adjustedFile(srt));
        project.setMadeFrom("export", Workflow::inputsOf("export", now));
    }

    // The steps in a state, and the reason of the first
    QString in(const QString &state) {
        QStringList keys;
        reason = "";
        for ( const auto &step : Workflow::steps(project, inputs(), manifest()) ){
            if ( step.state != state ) continue;
            if ( keys.isEmpty() ) reason = step.reason;
            keys << step.key;
        }
        return keys.join(" ");
    }

    QTemporaryDir dir;
    QString root, file, srt, reason;
    std::list<RaceData *> races;
    Project project{races};
    RaceData *race = nullptr;
    Chapter *chapter = nullptr;
};

TEST_F(WorkflowTest, NewProject) {
    EXPECT_EQ(in("todo"), "marks route race narration voices export");
    EXPECT_EQ(in("redo"), "");
    race->getChapters().clear();
    project.setRaceTracks({});
    EXPECT_EQ(in("todo"), "marks boats chapters route race narration voices export");
    project.setRoute({});
    EXPECT_EQ(in("none"), "marks route race");
    delete chapter;
}

TEST_F(WorkflowTest, OnlyWhatDependsOnTheChange) {
    doAll();
    EXPECT_EQ(in("done"), Workflow::STEPS.join(" "));

    project.route().moveMark("M2", 37.801, -122.5);
    EXPECT_EQ(in("redo"), "chapters route race narration export");
    EXPECT_EQ(reason, "M2 was moved since");
    project.route().resetMark("M2");
    EXPECT_EQ(in("redo"), "");                      // Undone

    chapter->setEndIdx(210);
    EXPECT_EQ(in("redo"), "narration export");
    chapter->setEndIdx(200);
    chapter->setNotes("What a rounding");
    EXPECT_EQ(in("redo"), "narration");
    chapter->setNotes("");

    RaceTracksSettings tracks = project.raceTracks();
    tracks.ownName = "Other";
    project.setRaceTracks(tracks);
    EXPECT_EQ(in("redo"), "chapters race narration export");
    tracks.ownName = "Sun Dragon";
    tracks.ownColor = "#FFFFFF";
    project.setRaceTracks(tracks);
    EXPECT_EQ(in("redo"), "race");
    tracks.ownColor = RaceTracksSettings().ownColor;
    tracks.boats[456] = 0;
    project.setRaceTracks(tracks);
    EXPECT_EQ(in("redo"), "race narration export");
    tracks.boats.erase(456);
    project.setRaceTracks(tracks);

    write(srt, "1 corrected\n");
    EXPECT_EQ(in("redo"), "voices");
    project.setMadeFrom("voices", {{"srt", srt}, {"stamp", Workflow::fileStamp(srt)}});
    write(Workflow::adjustedFile(srt), "1 corrected\n");
    EXPECT_EQ(in("redo"), "export");                 // Its first cut has the earlier voices
    EXPECT_EQ(reason, "The voices were made again since");
    EXPECT_EQ(in("todo"), "");
}

TEST_F(WorkflowTest, SurvivesSaving) {
    doAll();
    ASSERT_TRUE(project.save());
    std::list<RaceData *> loadedRaces;
    Project loaded(loadedRaces);
    ASSERT_TRUE(loaded.load(QUrl::fromLocalFile(file).toString()));
    for ( const auto &step : Workflow::steps(loaded, Workflow::inputs(loaded, loadedRaces.front(), {}), manifest()) )
        EXPECT_EQ(step.state, "done") << step.key.toStdString() << ": " << step.reason.toStdString();
    for ( auto *r : loadedRaces ) delete r;
}

TEST_F(WorkflowTest, OlderProjectsAreUnknownNotOutdated) {
    doAll();
    for ( const QString &step : Workflow::STEPS ) project.setMadeFrom(step, {});
    const std::filesystem::path folder = Workflow::produceFolder(project, manifest()).toStdString();
    Workflow::writeClipRecord(RouteAnimationMaker::clipPath(folder), {});
    Workflow::writeClipRecord(RaceAnimationMaker::clipPath(folder), {});
    EXPECT_EQ(in("redo"), "");
    EXPECT_EQ(in("todo"), "marks");
    EXPECT_EQ(in("done"), "boats chapters route race narration voices export");
}

TEST_F(WorkflowTest, NeverTheExportOfAnotherProject) {
    const QString other = root + "/80-SAILVUE/10-PROJECTS/take2.json";
    write(other, "{}");
    const QString take10 = exportFrom("take10", other, root + "/80-SAILVUE/20-OVERLAYS/TAKE-10");
    EXPECT_EQ(manifest(), "");
    EXPECT_EQ(Workflow::findManifest("", other), take10);
    EXPECT_EQ(in("todo"), "marks route race narration voices export");
    EXPECT_TRUE(Workflow::isForeign(take10, "", file));

    // A copy of take2 made in the Finder has its last export, but it isn't the copy's
    EXPECT_EQ(Workflow::findManifest(take10, file), "");
    QFile::remove(other);                                   // take2 was renamed to take3
    EXPECT_EQ(Workflow::findManifest(take10, file), take10);

    EXPECT_EQ(Workflow::findManifest("", "Untitled"), "");
}

TEST_F(WorkflowTest, SaveAsStartsWithoutTheOldFiles) {
    doAll();
    project.setProduceFolder("/somewhere");
    const QString copy = root + "/80-SAILVUE/10-PROJECTS/take4.json";
    ASSERT_TRUE(project.saveAs(QUrl::fromLocalFile(copy).toString()));
    EXPECT_EQ(manifest(), "");
    EXPECT_EQ(Workflow::produceFolder(project, ""), root + "/80-SAILVUE/20-OVERLAYS/take4");
    EXPECT_EQ(in("todo"), "route race narration voices export");
    EXPECT_EQ(in("done"), "marks boats chapters");
    // Saving again under its own name keeps everything
    project.setProduceFolder("/somewhere");
    ASSERT_TRUE(project.saveAs(QUrl::fromLocalFile(copy).toString()));
    EXPECT_EQ(project.produceFolder(), "/somewhere");
}

TEST_F(WorkflowTest, FoldersAndNames) {
    const QString folder = root + "/80-SAILVUE/20-OVERLAYS/take3";
    EXPECT_EQ(Workflow::produceFolder(project, ""), folder);
    EXPECT_EQ(Workflow::newPremiereProject(file), root + "/00-PROJECTS/take3.prproj");
    write(root + "/00-PROJECTS/take3.prproj", "x");
    exportFrom("take3-2", file, folder);
    EXPECT_EQ(Workflow::newPremiereProject(file), root + "/00-PROJECTS/take3-3.prproj");
    EXPECT_EQ(Workflow::newPremiereProject("/no/race/a.json"), "");
    EXPECT_EQ(Workflow::otherOwners(folder, file), QStringList());
    write(folder + "/x", "x");
    exportFrom("take10", root + "/80-SAILVUE/10-PROJECTS/take2.json", folder);
    EXPECT_EQ(Workflow::otherOwners(folder, file), QStringList{"take2"});
}

TEST_F(WorkflowTest, ClipsAreMadeAgainWhenOutdated) {
    const std::filesystem::path clip = (root + "/route.mov").toStdString();
    auto job = [&] { return QJsonObject{{"record", Workflow::clipRecord(project, "route", inputs())}}; };
    EXPECT_FALSE(Workflow::clipIsCurrent(clip, job()));     // Not there
    write(root + "/route.mov", "clip");
    EXPECT_TRUE(Workflow::clipIsCurrent(clip, job()));      // Unknown: used, as before
    ASSERT_TRUE(Workflow::writeClipRecord(clip, job()["record"].toObject()));
    EXPECT_TRUE(Workflow::clipIsCurrent(clip, job()));
    chapter->setEndIdx(210);
    EXPECT_TRUE(Workflow::clipIsCurrent(clip, job()));
    project.route().moveMark("M1", 37.81, -122.4);
    EXPECT_FALSE(Workflow::clipIsCurrent(clip, job()));
}

TEST_F(WorkflowTest, MovedMarksByName) {
    const QJsonObject was = inputs();
    project.route().moveMark("M1", 37.81, -122.4);
    project.route().moveMark("M2", 37.81, -122.5);
    EXPECT_EQ(Workflow::movedMarks(was, inputs()), (QStringList{"M1", "M2"}));
    EXPECT_EQ(Workflow::changes(was, inputs()), QStringList{"M1, M2 were moved"});
    EXPECT_EQ(Workflow::movedMarks({}, inputs()), QStringList());
}

TEST_F(WorkflowTest, NeverTheNarrationOfAnotherProject) {
    doAll();
    EXPECT_EQ(Workflow::narrationFile(project, manifest()), srt);
    // A copy of the project made in the Finder has its records, but not its narration
    const QString copy = root + "/80-SAILVUE/10-PROJECTS/take4.json";
    write(copy, "{}");
    project.setProjectName(copy);
    EXPECT_EQ(Workflow::narrationFile(project, ""), root + "/60-VOICEOVER/take4/take4-narrative.srt");
    QFile::remove(file);                                    // take3 was renamed to take4
    EXPECT_EQ(Workflow::narrationFile(project, ""), srt);
    EXPECT_EQ(Workflow::newNarrationFile(project, ""), root + "/60-VOICEOVER/take4/take4-narrative.srt");
}

TEST_F(WorkflowTest, NarrationOfAnEarlierExport) {
    const QString old = root + "/60-VOICEOVER/take10-AI/take10-narrative.srt";
    write(old, LINES);
    EXPECT_EQ(Workflow::narrationFile(project, ""), root + "/60-VOICEOVER/take3/take3-narrative.srt");
    const QString take10 = exportFrom("take10", file, root + "/80-SAILVUE/20-OVERLAYS/TAKE-10");
    EXPECT_EQ(Workflow::narrationFile(project, take10), old);
    write(root + "/60-VOICEOVER/take3/take3-narrative.srt", LINES);     // Written again: in the project's folder
    EXPECT_EQ(Workflow::narrationFile(project, take10), root + "/60-VOICEOVER/take3/take3-narrative.srt");
}

TEST_F(WorkflowTest, IntroOfTheNarration) {
    doAll();
    EXPECT_EQ(Workflow::narrationIntroSec(project, srt), -1);       // From before
    QJsonObject from = project.madeFrom("narration");
    from["introSec"] = 8;
    project.setMadeFrom("narration", from);
    EXPECT_EQ(Workflow::narrationIntroSec(project, srt), 8);
    EXPECT_EQ(Workflow::narrationIntroSec(project, srt + ".other"), -1);
    write(srt + ".sailvue.json", "{\"introSec\": 30.0}");           // As make_narrative.py writes it
    EXPECT_EQ(Workflow::narrationIntroSec(project, srt), 30);
    project.setMadeFrom("narration", {});                           // Closed without saving
    EXPECT_EQ(Workflow::narrationIntroSec(project, srt), 30);
}

TEST_F(WorkflowTest, VoicesForThePanel) {
    doAll();
    const QJsonObject v = Workflow::voiceover(Workflow::adjustedFile(srt), 8);
    EXPECT_EQ(v["introSec"].toDouble(), 8);
    EXPECT_EQ(v["missing"].toInt(), 1);                     // Line 2 has no MP3
    ASSERT_EQ(v["lines"].toArray().size(), 1);
    const QJsonObject line = v["lines"].toArray()[0].toObject();
    EXPECT_EQ(line["number"].toInt(), 1);
    EXPECT_DOUBLE_EQ(line["startSec"].toDouble(), 8.5);
    EXPECT_TRUE(QFileInfo::exists(line["file"].toString()));
    EXPECT_FALSE(Workflow::voiceover(Workflow::adjustedFile(srt), -1).contains("introSec"));
    EXPECT_TRUE(Workflow::voiceover(srt + ".none", 8).isEmpty());

    EXPECT_FALSE(line.contains("joined"));
    write(Workflow::adjustedFile(srt), "1\n00:00:08,500 --> 00:00:10,000\n[Joe]: Hello\n\n2\n00:00:10,000 --> 00:00:11,000\n[+Shirley]: Hi\n\n");
    write(root + "/60-VOICEOVER/take3/002-Hi-3e6723f987eab67dbb0c17d2abe70f1c.mp3", "x");
    const QJsonArray lines = Workflow::voiceover(Workflow::adjustedFile(srt), 8)["lines"].toArray();
    ASSERT_EQ(lines.size(), 2);
    EXPECT_FALSE(lines[0].toObject()["joined"].toBool());
    EXPECT_TRUE(lines[1].toObject()["joined"].toBool());
}
