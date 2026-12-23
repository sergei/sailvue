#include <gtest/gtest.h>
#include <list>
#include <QJsonArray>
#include <QJsonObject>
#include "gui/Project.h"

static SailedRoute course() {
    GpxRoute r{"Course 8", {{"M1", 37.82, -122.46}, {"Finish", 37.81, -122.44}}};
    return {r, RoutePoint{"Start", 37.81, -122.45}};
}

TEST(ProjectTest, KeepsTheGpxFileAndRaceInfoFolder) {
    std::list<RaceData *> races;
    Project p(races);
    p.setRoute(course());
    p.setGpxPath("file:///race/20-GPX/course.gpx");
    p.setRaceInfoPath("file:///race/30-RACE-INFO");

    Project back(races);
    back.fromJson(p.toJson());
    EXPECT_EQ(back.gpxPath(), p.gpxPath());
    EXPECT_EQ(back.raceInfoPath(), p.raceInfoPath());
    EXPECT_EQ(back.route().routeName(), "Course 8");
}

TEST(ProjectTest, OldProjectsHaveNeither) {
    std::list<RaceData *> races;
    Project p(races);
    p.setGpxPath("file:///other.gpx");
    p.setRaceInfoPath("file:///other");
    QJsonObject old{{"nmeaPath", "file:///ydvr"}};
    p.fromJson(old);
    EXPECT_TRUE(p.gpxPath().isEmpty());
    EXPECT_TRUE(p.raceInfoPath().isEmpty());
    EXPECT_FALSE(p.toJson().contains("gpxPath"));
    EXPECT_FALSE(p.toJson().contains("raceInfoPath"));
}

TEST(ProjectTest, KeepsTheNotesForTheNarration) {
    std::list<RaceData *> races;
    Project p(races);
    RaceData race(0, 100);
    race.setNotes("We were late", "Beer\nand a \"trophy\"");
    Chapter tack(10, 20), quiet(30, 40);
    tack.setNotes("The sheet jammed");
    race.insertChapter(&tack);
    race.insertChapter(&quiet);
    races.push_back(&race);
    QJsonObject json = p.toJson();
    EXPECT_FALSE(json["races"].toArray()[0].toObject()["chapters"].toArray()[1].toObject().contains("notes"));

    std::list<RaceData *> loaded;
    Project back(loaded);
    back.fromJson(json);
    ASSERT_EQ(loaded.size(), 1);
    EXPECT_EQ(loaded.front()->getNotesBeforeStart(), "We were late");
    EXPECT_EQ(loaded.front()->getNotesAfterFinish(), "Beer\nand a \"trophy\"");
    ASSERT_EQ(loaded.front()->getChapters().size(), 2);
    EXPECT_EQ(loaded.front()->getChapters().front()->getNotes(), "The sheet jammed");
    EXPECT_EQ(loaded.front()->getChapters().back()->getNotes(), "");
}

TEST(ProjectTest, ResetLeavesNothingOfTheOldProject) {
    std::list<RaceData *> races;
    Project p(races);
    QJsonObject untouched = p.toJson();
    p.setProjectName("/race/take1.json");
    p.setInsta360Path("file:///clips");
    p.setNmeaPath("file:///ydvr");
    p.setLogsType("EXPEDITION");
    p.setInsta360View(10, 20, 30, 60);
    p.setRoute(course());
    p.setGpxPath("file:///course.gpx");
    p.setRaceInfoPath("file:///info");
    p.setPremiereManifest("/race/take1.sailvue-premiere.json");
    p.reset();
    EXPECT_EQ(p.projectName(), "Untitled");   // Else Save would overwrite the old project
    EXPECT_FALSE(p.isDirty());
    EXPECT_EQ(p.toJson(), untouched);
}

TEST(ProjectTest, OldFinishChapterGetsItsType) {
    std::list<RaceData *> races;
    Project p(races);
    RaceData race(0, 100);
    Chapter tack(10, 20), finish(80, 90);
    finish.SetName("finish ");
    finish.setChapterType(ChapterTypes::TACK_GYBE);
    finish.SetGunIdx(85);
    tack.setAuto(true);
    race.insertChapter(&tack);
    race.insertChapter(&finish);
    races.push_back(&race);
    QJsonObject json = p.toJson();

    std::list<RaceData *> loaded;
    Project back(loaded);
    back.fromJson(json);
    const auto &chapters = loaded.front()->getChapters();
    ASSERT_EQ(chapters.size(), 2);
    EXPECT_TRUE(chapters.front()->isAuto());
    EXPECT_FALSE(chapters.back()->isAuto());   // Made by the user: no flag in the file
    EXPECT_EQ(chapters.back()->getChapterType(), ChapterTypes::FINISH);
    EXPECT_FALSE(chapters.back()->hasGunIdx());   // The old index was not the finish

    // With a chapter of the type, another one named Finish stays what it is
    finish.setChapterType(ChapterTypes::FINISH);
    tack.SetName("Finish");
    std::list<RaceData *> again;
    Project third(again);
    third.fromJson(p.toJson());
    EXPECT_EQ(again.front()->getChapters().front()->getChapterType(), ChapterTypes::TACK_GYBE);
    EXPECT_EQ(again.front()->getChapters().back()->getGunIdx(), 85);
}
