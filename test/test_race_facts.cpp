#include <gtest/gtest.h>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "adobe_premiere/RaceFacts.h"

namespace fs = std::filesystem;

static constexpr int64_t MIN = 60000;
static const int64_t GUN = 1797192300000LL;

// 40 minutes at 1 Hz from 10 min before the gun: 10 kn of wind from 270 true (variation 13 E, so heading
// magnetic 257 + TWA = 270 - 13 ...). Upwind (TWA 45) to the mark at +15 min, a tack at +7, then downwind
// (TWA 150) with a gybe at +22, finishing at +28. The wind builds from 8 to 14 kn over the race.
static std::vector<InstrumentInput> race() {
    std::vector<InstrumentInput> v;
    double lat = 37.81, lon = -122.45;
    for (int s = -600; s <= 1800; s++) {
        uint64_t t = uint64_t(GUN + int64_t(s) * 1000);
        InstrumentInput ii;
        ii.utc = UtcTime::fromUnixTimeMs(t);
        double min = s / 60.0;
        double twa = min < 7 ? 45 : min < 15 ? -45 : min < 22 ? 150 : -150;
        double twdTrue = 270, var = 13;
        double hdgMag = std::fmod(twdTrue - twa - var + 720, 360);
        ii.mag = Direction::fromDegrees(hdgMag, t);
        ii.twa = Angle::fromDegrees(twa, t);
        if (s % 10 == 0) ii.magVar = Angle::fromDegrees(var, t);   // Not every epoch carries it
        ii.tws = Speed::fromKnots(8 + 6 * std::max(0.0, std::min(1.0, (min + 10) / 40)), t);
        ii.sog = Speed::fromKnots(6, t);
        ii.sow = Speed::fromKnots(5.5, t);
        double course = (hdgMag + var) * M_PI / 180;
        lat += 6 * 1852.0 / 3600 / 111320 * std::cos(course);
        lon += 6 * 1852.0 / 3600 / (111320 * std::cos(lat * M_PI / 180)) * std::sin(course);
        ii.loc = GeoLoc::fromDegrees(lat, lon, t);
        v.push_back(ii);
    }
    return v;
}

static size_t idx(int64_t utcMs) { return size_t((utcMs - (GUN - 10 * MIN)) / 1000); }

static RaceFactsInput input(const std::vector<InstrumentInput> &v) {
    RaceFactsInput in;
    in.projectName = "test";
    in.instruments = &v;
    in.raceStartIdx = 0;
    in.raceEndIdx = v.size() - 1;
    in.gunUtcMs = GUN;
    in.finishUtcMs = GUN + 28 * MIN;
    in.chapters = {
        {"Start", 2, idx(GUN - 2 * MIN), idx(GUN), idx(GUN + MIN)},
        {"Tack", 0, idx(GUN + 6 * MIN), idx(GUN + 7 * MIN), idx(GUN + 8 * MIN)},
        {"Gybe", 0, idx(GUN + 21 * MIN), idx(GUN + 22 * MIN + 30000), idx(GUN + 23 * MIN)},
        {"Deploy spinnaker", 5, idx(GUN + 15 * MIN), idx(GUN + 16 * MIN), idx(GUN + 17 * MIN)},
    };
    in.legEnds = {{GUN + 15 * MIN, "M1"}};
    BoatRaceResult a;
    a.name = "SLOW";
    a.started = a.finished = true;
    a.finishUtcMs = GUN + 31 * MIN;
    a.marksRounded = a.marksTotal = 2;
    a.markUtcMs = {GUN + 16 * MIN, GUN + 31 * MIN};
    BoatRaceResult b;
    b.name = "QUICK";
    b.started = b.finished = true;
    b.finishUtcMs = GUN + 25 * MIN;
    b.marksRounded = b.marksTotal = 2;
    BoatRaceResult c;
    c.name = "GONE";
    c.started = true;
    c.marksRounded = 1;
    c.marksTotal = 2;
    c.lastUtcMs = GUN + 20 * MIN;
    BoatRaceResult own;
    own.name = "US";
    own.own = own.started = own.finished = true;
    own.finishUtcMs = GUN + 28 * MIN;
    own.marksRounded = own.marksTotal = 2;
    in.fleet = {a, c, own, b};
    return in;
}

TEST(RaceFactsTest, TrueWindDirectionNeedsVariation) {
    auto v = race();
    EXPECT_NEAR(RaceFacts::trueWindDirection(v[0]), 270, 1e-9);
    EXPECT_TRUE(std::isnan(RaceFacts::trueWindDirection(v[1])));
}

TEST(RaceFactsTest, LegsChaptersFleetAndWind) {
    auto v = race();
    QJsonObject f = RaceFacts::build(input(v));

    EXPECT_EQ(f["version"].toInt(), 1);
    QJsonObject ours = f["ours"].toObject();
    EXPECT_EQ(ours["tacks"].toInt(), 1);
    EXPECT_EQ(ours["gybes"].toInt(), 1);
    EXPECT_NEAR(ours["elapsedSec"].toDouble(), 28 * 60, 1e-9);
    // 28 min at 6 kn
    EXPECT_NEAR(ours["conditions"].toObject()["sailedNm"].toDouble(), 2.8, 0.05);

    QJsonArray legs = f["legs"].toArray();
    ASSERT_EQ(legs.size(), 2);
    QJsonObject up = legs[0].toObject(), down = legs[1].toObject();
    EXPECT_EQ(up["from"].toString(), "Start");
    EXPECT_EQ(up["to"].toString(), "M1");
    EXPECT_EQ(down["to"].toString(), "Finish");
    EXPECT_EQ(up["pointOfSail"].toString(), "upwind");
    EXPECT_EQ(down["pointOfSail"].toString(), "downwind");
    EXPECT_EQ(up["tacks"].toInt(), 1);
    EXPECT_EQ(up["gybes"].toInt(), 0);
    EXPECT_EQ(down["gybes"].toInt(), 1);
    EXPECT_NEAR(up["twdDeg"].toDouble(), 270, 1);
    EXPECT_NEAR(down["twdDeg"].toDouble(), 270, 1);
    EXPECT_LT(up["twsKn"].toDouble(), down["twsKn"].toDouble());   // The wind built

    QJsonArray chapters = f["chapters"].toArray();
    ASSERT_EQ(chapters.size(), 4);
    EXPECT_EQ(chapters[0].toObject()["type"].toString(), "start");
    EXPECT_EQ(chapters[1].toObject()["maneuver"].toString(), "tack");
    EXPECT_EQ(chapters[2].toObject()["type"].toString(), "event");   // In time order
    EXPECT_EQ(chapters[3].toObject()["maneuver"].toString(), "gybe");
    EXPECT_EQ(chapters[1].toObject()["before"].toObject()["twaDeg"].toInt(), 45);
    EXPECT_EQ(chapters[1].toObject()["after"].toObject()["twaDeg"].toInt(), -45);

    // Finishers by time, then the others
    QJsonArray fleet = f["fleet"].toArray();
    ASSERT_EQ(fleet.size(), 4);
    EXPECT_EQ(fleet[0].toObject()["name"].toString(), "QUICK");
    EXPECT_EQ(fleet[1].toObject()["name"].toString(), "US");
    EXPECT_TRUE(fleet[1].toObject()["own"].toBool());
    EXPECT_EQ(fleet[1].toObject()["aisPosition"].toInt(), 2);
    EXPECT_EQ(fleet[2].toObject()["name"].toString(), "SLOW");
    EXPECT_EQ(fleet[3].toObject()["name"].toString(), "GONE");
    EXPECT_FALSE(fleet[3].toObject().contains("aisPosition"));
    EXPECT_TRUE(fleet[3].toObject().contains("aisEndsUtc"));

    // Every minute from 10 min before the gun (the data starts there) to the finish
    QJsonArray wind = f["windLog"].toArray();
    EXPECT_EQ(wind.size(), 38);
    EXPECT_TRUE(wind[0].toObject().contains("lat"));
    EXPECT_NEAR(wind[0].toObject()["twdDeg"].toDouble(), 270, 1);
}

TEST(RaceFactsTest, FinishChapterHasItsType) {
    auto v = race();
    auto in = input(v);
    in.chapters = {{"Finish", 6, idx(GUN + 26 * MIN), idx(GUN + 28 * MIN), idx(GUN + 29 * MIN)},
                   {"New", 7, idx(GUN + 27 * MIN), idx(GUN + 28 * MIN), idx(GUN + 29 * MIN)}};
    QJsonArray chapters = RaceFacts::build(in)["chapters"].toArray();
    EXPECT_EQ(chapters[0].toObject()["type"].toString(), "finish");
    EXPECT_EQ(chapters[1].toObject()["type"].toString(), "other");
}

TEST(RaceFactsTest, StandingsAtTheMarks) {
    auto v = race();
    auto in = input(v);
    // US rounds the first mark at 15 min, SLOW at 16, GONE at 17; QUICK has no mark times
    for (auto &boat: in.fleet) {
        if (boat.name == "US") boat.markUtcMs = {GUN + 15 * MIN, GUN + 28 * MIN};
        if (boat.name == "GONE") boat.markUtcMs = {GUN + 17 * MIN};
    }
    QJsonArray marks = RaceFacts::build(in)["standingsAtMarks"].toArray();
    ASSERT_EQ(marks.size(), 2);
    QJsonArray first = marks[0].toObject()["order"].toArray();
    ASSERT_EQ(first.size(), 3);
    EXPECT_EQ(first[0].toObject()["name"].toString(), "US");
    EXPECT_TRUE(first[0].toObject()["own"].toBool());
    EXPECT_EQ(first[1].toObject()["name"].toString(), "SLOW");
    EXPECT_DOUBLE_EQ(first[1].toObject()["behindFirstSec"].toDouble(), 60);
    EXPECT_EQ(first[2].toObject()["name"].toString(), "GONE");
    EXPECT_DOUBLE_EQ(first[2].toObject()["behindFirstSec"].toDouble(), 120);
    QJsonArray second = marks[1].toObject()["order"].toArray();
    ASSERT_EQ(second.size(), 2);
    EXPECT_DOUBLE_EQ(second[1].toObject()["behindFirstSec"].toDouble(), 180);   // SLOW at 31 min
}

TEST(RaceFactsTest, RaceInfoFolderOnlyWhenChosen) {
    auto v = race();
    RaceFactsInput in = input(v);
    EXPECT_FALSE(RaceFacts::build(in).contains("raceInfoFolder"));
    in.raceInfoFolder = "/races/one/30-RACE-INFO";
    EXPECT_EQ(RaceFacts::build(in)["raceInfoFolder"].toString(), "/races/one/30-RACE-INFO");
}

TEST(RaceFactsTest, WithoutStartOrFinish) {
    auto v = race();
    RaceFactsInput in = input(v);
    in.gunUtcMs = -1;
    in.finishUtcMs = -1;
    in.legEnds.clear();
    in.fleet.clear();
    QJsonObject f = RaceFacts::build(in);
    QJsonArray legs = f["legs"].toArray();
    ASSERT_EQ(legs.size(), 1);
    EXPECT_EQ(legs[0].toObject()["to"].toString(), "End");
    EXPECT_FALSE(f["ours"].toObject().contains("gunUtc"));
}

TEST(RaceFactsTest, WritesBesideTheProject) {
    auto dir = fs::temp_directory_path() / "sailvue_race_facts";
    fs::create_directories(dir);
    auto file = RaceFacts::pathFor(dir / "take1.prproj");
    EXPECT_EQ(file.filename(), "take1.sailvue-race-facts.json");
    auto v = race();
    RaceFacts::write(RaceFacts::build(input(v)), file);
    std::ifstream in(file);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    QJsonObject back = QJsonDocument::fromJson(QByteArray::fromStdString(text)).object();
    EXPECT_EQ(back["project"].toString(), "test");
    EXPECT_FALSE(fs::exists(file.string() + ".part"));
}

TEST(RaceFactsTest, CrewNotes) {
    auto v = race();
    RaceData r(0, v.size() - 1);
    Chapter tack(idx(GUN + 6 * MIN), idx(GUN + 8 * MIN)), blank(idx(GUN), idx(GUN + MIN));
    tack.SetName("Tack");
    tack.SetGunIdx(idx(GUN + 7 * MIN));
    tack.setNotes("The sheet jammed");
    blank.setNotes(" \n");
    r.insertChapter(&tack);
    r.insertChapter(&blank);
    r.setNotes("We were late", "");

    RaceFactsInput in = input(v);
    EXPECT_FALSE(RaceFacts::build(in).contains("crewNotes"));
    in.notes = CrewNotes::of(r, v);
    QJsonObject facts = RaceFacts::build(in);
    QJsonObject notes = facts["crewNotes"].toObject();
    EXPECT_EQ(notes["beforeStart"].toString(), "We were late");
    EXPECT_FALSE(notes.contains("afterFinish"));
    ASSERT_EQ(notes["chapters"].toArray().size(), 1);
    QJsonObject note = notes["chapters"].toArray()[0].toObject();
    EXPECT_EQ(note["note"].toString(), "The sheet jammed");
    EXPECT_EQ(note["atUtc"], facts["chapters"].toArray()[1].toObject()["atUtc"]);

    // Notes changed after the export
    auto dir = fs::temp_directory_path() / "sailvue_crew_notes";
    fs::create_directories(dir);
    auto file = dir / "take1.sailvue-race-facts.json";
    RaceFacts::write(facts, file);
    auto read = [&file] {
        std::ifstream f(file);
        std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        return QJsonDocument::fromJson(QByteArray::fromStdString(text)).object();
    };
    r.setNotes("", "Beer");
    int64_t from = GUN - 10 * MIN, to = GUN + 30 * MIN;
    EXPECT_EQ(RaceFacts::updateNotes(file, CrewNotes::of(r, v), from, to), "");
    QJsonObject updated = read();
    EXPECT_FALSE(updated["crewNotes"].toObject().contains("beforeStart"));
    EXPECT_EQ(updated["crewNotes"].toObject()["afterFinish"].toString(), "Beer");
    EXPECT_EQ(updated["legs"], facts["legs"]);   // The rest stays

    // Another race's export, or none
    EXPECT_NE(RaceFacts::updateNotes(file, {}, to + MIN, to + 60 * MIN), "");
    EXPECT_EQ(read(), updated);
    EXPECT_NE(RaceFacts::updateNotes(dir / "none.json", {}, from, to), "");
    EXPECT_EQ(RaceFacts::updateNotes(file, {}, from, to), "");
    EXPECT_FALSE(read().contains("crewNotes"));
}
