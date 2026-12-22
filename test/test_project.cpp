#include <gtest/gtest.h>
#include <list>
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
    p.reset();
    EXPECT_EQ(p.projectName(), "Untitled");   // Else Save would overwrite the old project
    EXPECT_FALSE(p.isDirty());
    EXPECT_EQ(p.toJson(), untouched);
}
