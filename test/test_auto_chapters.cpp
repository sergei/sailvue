#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include "navcomputer/AutoChapters.h"
#include "navcomputer/CourseEvents.h"
#include "navcomputer/RaceResults.h"

namespace fs = std::filesystem;
using Type = ChapterTypes::ChapterType;

static constexpr int64_t S = 1000, MIN = 60000;
static constexpr int64_t GUN = 1797192302000LL;   // 2026-12-13 12:05:02 in San Francisco

static QTimeZone sf() { return QTimeZone("America/Los_Angeles"); }

static const char *const HEADER =
    "Fleet #,Sail #,Skipper,Boat,Finish Time,Elapsed Time,Race-date,Start_time,Race_no\n";

// Two races, two fleets in the second
static std::string results() {
    return std::string(HEADER) +
           "02,33070,Frank,Sun Dragon,13:20:13,01:20:08,11/15/26,12:00:05,1\n"
           "1,37,\"Yahalom, Rafi\",Tri Jolie,13:33:24,01:33:22,12/13/26,12:00:02,2\n"
           "2,33070,Frank,Sun Dragon,13:27:49,01:22:47,12/13/26,12:05:02,2\n"
           "2,36,Chris,Sweet De,,,12/13/26,12:05:02,2\n"
           "3,1,Late,Last Fleet,13:59:00,01:49:00,12/13/26,12:10:00,2\n";
}

TEST(RaceResultsTest, OurStartAndFinish) {
    auto rows = RaceResults::parse(results(), sf());
    ASSERT_EQ(rows.size(), 5);
    auto t = RaceResults::find(rows, "SUN-DRAGON", GUN - 60 * MIN, GUN + 120 * MIN);
    EXPECT_TRUE(t.boatFound);
    EXPECT_EQ(t.startUtcMs, GUN);
    EXPECT_EQ(t.finishUtcMs, GUN + (82 * 60 + 47) * S);
    std::vector<int64_t> starts{GUN - 5 * MIN, GUN, GUN + 298 * S};   // Of this race only
    EXPECT_EQ(t.fleetStarts, starts);
}

TEST(RaceResultsTest, BoatNotFoundOrNotFinished) {
    auto rows = RaceResults::parse(results(), sf());
    for (const char *boat: {"", "Another"}) {
        auto t = RaceResults::find(rows, boat, GUN - 60 * MIN, GUN + 120 * MIN);
        EXPECT_FALSE(t.boatFound) << boat;
        EXPECT_EQ(t.startUtcMs, -1);
        EXPECT_EQ(t.fleetStarts.size(), 3);
    }
    auto dnf = RaceResults::find(rows, "Sweet De", GUN - 60 * MIN, GUN + 120 * MIN);
    EXPECT_TRUE(dnf.boatFound);
    EXPECT_EQ(dnf.finishUtcMs, -1);
}

TEST(RaceResultsTest, FinishAfterMidnight) {
    // By the elapsed time, and by the time of day without one
    auto rows = RaceResults::parse(std::string(HEADER) + "1,1,A,Long,,30:00:00,12/13/26,12:00:00,1\n"
                                                         "1,2,B,Night,01:00:00,,2026-12-13,23:00:00,1\n", sf());
    ASSERT_EQ(rows.size(), 2);
    EXPECT_EQ(rows[0].finishUtcMs - rows[0].startUtcMs, 30 * 60 * MIN);
    EXPECT_EQ(rows[1].finishUtcMs - rows[1].startUtcMs, 120 * MIN);
}

TEST(RaceResultsTest, ReadsTheFolder) {
    auto dir = fs::temp_directory_path() / "sailvue_race_results";
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::ofstream(dir / "results.CSV") << results();
    std::ofstream(dir / "other.csv") << "a,b\n1,2\n";
    std::ofstream(dir / "notes.txt") << results();
    EXPECT_EQ(RaceResults::readFolder(dir, sf()).size(), 5);
    EXPECT_TRUE(RaceResults::readFolder(dir / "none", sf()).empty());
}

// A course 1 NM east, 2 NM back west, then to the start
static SailedRoute course() {
    const double lat = 37.81, nm = 1.0 / 60 / std::cos(lat * M_PI / 180);
    RoutePoint start{"A", lat, -122.45};
    return {GpxRoute{"C", {{"M1", lat, -122.45 + nm}, {"M2", lat, -122.45 - nm}, start}}, start};
}

enum Timer { NO_TIMER, ONE_ZERO, ROLLING };

// One epoch a second from 20 min before the gun: waits by the start, crosses it 40 s after the gun, sails the course
// at 6 kn (10 min to M1, 20 to M2, 10 to the finish) and sails on. The timer is 3 s off the gun.
// A tack 5 min after the start, between the marks.
static std::vector<InstrumentInput> race(Timer timer) {
    std::vector<InstrumentInput> v;
    const double lat = 37.81, nm = 1.0 / 60 / std::cos(lat * M_PI / 180);
    for (int64_t t = GUN - 20 * MIN; t < GUN + 60 * MIN; t += S) {
        InstrumentInput ii;
        ii.utc = UtcTime::fromUnixTimeMs(t);
        const double sailed = double(t - GUN - 40 * S) / double(10 * MIN);   // NM
        double x;
        if (sailed < -0.1) x = -0.1;
        else if (sailed < 1) x = sailed;
        else if (sailed < 3) x = 2 - sailed;
        else x = sailed - 4;
        ii.loc = GeoLoc::fromDegrees(lat, -122.45 + x * nm, t);
        const double twa = t < GUN + 340 * S ? 40 : t < GUN + 640 * S ? -40 : 150;
        ii.twa = Angle::fromDegrees(twa, t);
        const int64_t rel = t - (GUN + 3 * S);
        if (timer == ONE_ZERO) ii.raceTimer = rel;
        if (timer == ROLLING) {
            int64_t r = (rel % (5 * MIN) + 5 * MIN) % (5 * MIN);   // -4 min to 1 min
            ii.raceTimer = r < MIN ? r : r - 5 * MIN;
        }
        v.push_back(ii);
    }
    return v;
}

static CourseEventsInput input(const std::vector<InstrumentInput> &v, const SailedRoute &route = course()) {
    CourseEventsInput in;
    in.instruments = &v;
    in.raceEndIdx = v.size() - 1;
    in.route = route;
    return in;
}

// The line across our way at the start, 100 m either side
static SailedRoute withLine() {
    SailedRoute r = course();
    r.setStartLineEnd(true, 37.81 + 0.0009, -122.45);
    r.setStartLineEnd(false, 37.81 - 0.0009, -122.45);
    return r;
}

TEST(CourseEventsTest, TimerZeros) {
    auto rolling = race(ROLLING);
    auto zeros = CourseEventsFinder::timerZeros(rolling, 0, rolling.size() - 1);
    EXPECT_EQ(zeros.size(), 16);   // Every 5 min of 80
    EXPECT_NE(std::find(zeros.begin(), zeros.end(), GUN + 3 * S), zeros.end());
    auto none = race(NO_TIMER);
    EXPECT_TRUE(CourseEventsFinder::timerZeros(none, 0, none.size() - 1).empty());
    // Set from -4 min to +1 min: not a zero
    auto set = race(ONE_ZERO);
    for (auto &ii: set) ii.raceTimer = ii.raceTimer < 0 ? -4 * MIN : MIN;
    EXPECT_TRUE(CourseEventsFinder::timerZeros(set, 0, set.size() - 1).empty());
}

TEST(CourseEventsTest, GunFromTheTimerZeroBeforeTheLine) {
    auto v = race(ROLLING);
    auto ev = CourseEventsFinder::find(input(v, withLine()));
    EXPECT_EQ(ev.gunUtcMs, GUN + 3 * S);
    EXPECT_EQ(ev.gunFrom, "the race timer");
    // Without a line: the zero before we left the start area
    EXPECT_EQ(CourseEventsFinder::find(input(v)).gunUtcMs, GUN + 3 * S);
}

TEST(CourseEventsTest, GunFromTheLineWithoutATimer) {
    auto v = race(NO_TIMER);
    auto ev = CourseEventsFinder::find(input(v, withLine()));
    EXPECT_NEAR(double(ev.gunUtcMs), double(GUN + 40 * S), 2000);
    EXPECT_EQ(ev.gunFrom, "when we crossed the line");
    EXPECT_FALSE(ev.gunIsSignal);
}

TEST(CourseEventsTest, ResultsWinOverTheTimer) {
    auto v = race(ROLLING);
    auto in = input(v, withLine());
    in.official.boatFound = true;
    in.official.startUtcMs = GUN;
    in.official.finishUtcMs = GUN + 40 * MIN;
    auto ev = CourseEventsFinder::find(in);
    EXPECT_EQ(ev.gunUtcMs, GUN);
    EXPECT_EQ(ev.finishUtcMs, GUN + 40 * MIN);
    // Our boat not in them: the last fleet start before we crossed the line, and the finish from the GPS
    in.official = {false, -1, -1, {GUN - 5 * MIN, GUN, GUN + 5 * MIN}};
    ev = CourseEventsFinder::find(in);
    EXPECT_EQ(ev.gunUtcMs, GUN);
    EXPECT_NEAR(double(ev.finishUtcMs), double(GUN + 40 * S + 40 * MIN), 3000);
    // In them without a finish: we did not finish, wherever we sailed
    in.official = {true, GUN, -1, {GUN}};
    ev = CourseEventsFinder::find(in);
    EXPECT_EQ(ev.finishUtcMs, -1);
    EXPECT_FALSE(ev.finishMissing.empty());
    // The user's gun wins over all
    in.gunUtcMs = GUN + S;
    EXPECT_EQ(CourseEventsFinder::find(in).gunUtcMs, GUN + S);
}

TEST(CourseEventsTest, MarksAndFinishFromTheGps) {
    auto v = race(ROLLING);
    auto ev = CourseEventsFinder::find(input(v, withLine()));
    ASSERT_EQ(ev.marks.size(), 2);   // The finish is not one of them
    EXPECT_EQ(ev.marks[0].name, "M1");
    EXPECT_NEAR(double(ev.marks[0].utcMs), double(GUN + 40 * S + 10 * MIN), 3000);
    EXPECT_EQ(ev.marks[1].name, "M2");
    EXPECT_NEAR(double(ev.marks[1].utcMs), double(GUN + 40 * S + 30 * MIN), 3000);
    EXPECT_NEAR(double(ev.finishUtcMs), double(GUN + 40 * S + 40 * MIN), 3000);
}

TEST(CourseEventsTest, WithoutACourse) {
    auto one = race(ONE_ZERO), rolling = race(ROLLING);
    auto ev = CourseEventsFinder::find(input(one, {}));
    EXPECT_EQ(ev.gunUtcMs, GUN + 3 * S);
    EXPECT_EQ(ev.finishUtcMs, -1);
    EXPECT_TRUE(ev.marks.empty());
    EXPECT_EQ(CourseEventsFinder::find(input(rolling, {})).gunUtcMs, -1);   // Which zero is it?
}

// The race with its chapters; owns them
struct Fixture {
    std::vector<InstrumentInput> v = race(ROLLING);
    RaceData data{0, v.size() - 1};

    ~Fixture() { for (auto *c: data.getChapters()) delete c; }

    AutoChaptersResult run() {
        auto in = input(v, withLine());
        in.gunUtcMs = AutoChapters::userGunUtcMs(data, v);
        auto r = AutoChapters::update(data, v, CourseEventsFinder::find(in), nullptr, {});
        for (auto *c: r.removed) delete c;
        return r;
    }
    std::vector<std::string> names() {
        std::vector<std::string> n;
        for (auto *c: data.getChapters()) n.push_back(c->getName());
        return n;
    }
    Chapter *get(const std::string &name) {
        for (auto *c: data.getChapters()) if (c->getName() == name) return c;
        return nullptr;
    }
    int64_t utc(uint64_t idx) const { return int64_t(v[idx].utc.getUnixTimeMs()); }
};

TEST(AutoChaptersTest, WholeRace) {
    Fixture f;
    f.run();
    // The turn downwind at M1 is the rounding, not another chapter
    std::vector<std::string> expected{"Start", "Tack", "M1", "M2", "Finish"};
    ASSERT_EQ(f.names(), expected);
    for (auto *c: f.data.getChapters()) EXPECT_TRUE(c->isAuto());
    auto *start = f.get("Start"), *mark = f.get("M1"), *finish = f.get("Finish");
    EXPECT_EQ(start->getChapterType(), Type::START);
    EXPECT_EQ(f.utc(start->getGunIdx()), GUN + 3 * S);
    EXPECT_EQ(f.utc(start->getStartIdx()), GUN - 57 * S);
    EXPECT_EQ(f.utc(start->getEndIdx()), GUN + 63 * S);
    EXPECT_EQ(mark->getChapterType(), Type::MARK_ROUNDING);
    EXPECT_NEAR(double(f.utc(mark->getGunIdx()) - f.utc(mark->getStartIdx())), 90.0 * S, 1001);
    EXPECT_NEAR(double(f.utc(mark->getEndIdx()) - f.utc(mark->getGunIdx())), 60.0 * S, 1001);
    EXPECT_EQ(finish->getChapterType(), Type::FINISH);
    EXPECT_TRUE(finish->hasGunIdx());
}

TEST(AutoChaptersTest, SecondRunChangesNothing) {
    Fixture f;
    f.run();
    auto before = std::vector<Chapter *>(f.data.getChapters().begin(), f.data.getChapters().end());
    EXPECT_TRUE(f.run().removed.empty());
    auto after = std::vector<Chapter *>(f.data.getChapters().begin(), f.data.getChapters().end());
    EXPECT_EQ(before, after);   // The same chapters, with their clips
}

TEST(AutoChaptersTest, KeepsWhatTheUserEdited) {
    Fixture f;
    f.run();
    // Moved, renamed and retyped, as the GUI does: no longer auto
    auto *start = f.get("Start"), *mark = f.get("M1"), *mark2 = f.get("M2"), *tack = f.get("Tack");
    start->SetGunIdx(start->getGunIdx() - 3);
    start->setAuto(false);
    mark->SetName("Windward");
    mark->setAuto(false);
    mark2->setChapterType(Type::TACK_GYBE);
    mark2->setAuto(false);
    tack->setNotes("The sheet jammed");
    tack->setAuto(false);
    f.run();
    std::vector<std::string> expected{"Start", "Tack", "Windward", "M2", "Finish"};
    EXPECT_EQ(f.names(), expected);
    EXPECT_EQ(f.get("Start"), start);
    EXPECT_EQ(f.utc(start->getGunIdx()), GUN);
    EXPECT_EQ(f.get("Windward"), mark);
    EXPECT_EQ(f.get("M2"), mark2);
    EXPECT_EQ(f.get("Tack"), tack);
}

TEST(AutoChaptersTest, RetypedChapterIsNotFoundAgain) {
    Fixture f;
    f.run();
    auto *tack = f.get("Tack"), *mark = f.get("M1");
    tack->setChapterType(Type::EVENT);
    tack->setAuto(false);
    mark->setChapterType(Type::EVENT);
    mark->SetName("Hoist");
    mark->setAuto(false);
    f.run();
    std::vector<std::string> expected{"Start", "Tack", "Hoist", "M2", "Finish"};
    EXPECT_EQ(f.names(), expected);
}

TEST(AutoChaptersTest, NothingBeforeTheStartOrAfterTheFinish) {
    Fixture f;
    // A tack 12 min before the gun, and a gybe 50 min after it, 9 min after the finish
    for (auto &ii: f.v) {
        auto t = int64_t(ii.utc.getUnixTimeMs());
        if (t < GUN - 12 * MIN) ii.twa = Angle::fromDegrees(-40, t);
        if (t > GUN + 50 * MIN) ii.twa = Angle::fromDegrees(-150, t);
    }
    // They are found when neither the gun nor the finish is known
    RaceData bare(0, f.v.size() - 1);
    AutoChapters::update(bare, f.v, {}, nullptr, {});
    int tacks = 0, gybes = 0;
    for (auto *c: bare.getChapters()) {
        tacks += c->getName() == "Tack";
        gybes += c->getName() == "Gybe";
        delete c;
    }
    EXPECT_EQ(tacks, 2);
    EXPECT_EQ(gybes, 1);

    f.run();
    std::vector<std::string> expected{"Start", "Tack", "M1", "M2", "Finish"};
    EXPECT_EQ(f.names(), expected);

    // The user's own chapter before the start stays, and the user's finish without a time still ends the race
    auto *own = new Chapter(100, 200);
    own->SetName("Hoist");
    f.data.insertChapter(own);
    auto *finish = f.get("Finish");
    finish->SetGunIdx(0);
    finish->setAuto(false);
    f.run();
    expected.insert(expected.begin(), "Hoist");
    EXPECT_EQ(f.names(), expected);
}

TEST(AutoChaptersTest, TurnNearAMarkIsItsRounding) {
    // We tack 80 s after our closest pass by M1, 120 m from where the course has it: slowly, at 3 kn
    Fixture f;
    CourseEvents ev;
    ev.gunUtcMs = GUN;
    const uint64_t tackAt = 20 * 60 + 340;   // Where the fixture tacks
    ev.finishUtcMs = f.utc(f.v.size() - 1);
    MarkPass m{f.utc(tackAt) - 80 * S, "M", 0, 0};
    m.lat = f.v[tackAt].loc.getLat() + 120 / 110540.0;
    m.lon = f.v[tackAt].loc.getLon();
    ev.marks = {m};
    auto run = [&] {
        for (auto *c: AutoChapters::update(f.data, f.v, ev, nullptr, {}).removed) delete c;
    };
    run();
    EXPECT_EQ(f.get("Tack"), nullptr);
    auto *r = f.get("M");
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(f.utc(r->getGunIdx()), m.utcMs);
    EXPECT_EQ(f.utc(r->getStartIdx()), m.utcMs - 90 * S);
    EXPECT_GE(f.utc(r->getEndIdx()), f.utc(tackAt) + 45 * S);   // The turn whole

    // The user's own rounding there: the turn is not added beside it either
    r->setEndIdx(r->getGunIdx() + 10);
    r->setAuto(false);
    run();
    EXPECT_EQ(f.get("Tack"), nullptr);
    EXPECT_EQ(f.get("M"), r);

    // Farther from the mark it is a tack of its own
    r->setAuto(true);
    ev.marks[0].lat += 60 / 110540.0;
    run();
    EXPECT_NE(f.get("Tack"), nullptr);
}

TEST(AutoChaptersTest, StaleAutoChaptersGo) {
    Fixture f;
    auto *old = new Chapter(100, 200);
    old->SetName("Gybe");
    old->setAuto(true);
    f.data.insertChapter(old);
    auto *event = new Chapter(1300, 1400);
    event->SetName("Hoist");
    event->setChapterType(Type::EVENT);
    f.data.insertChapter(event);
    EXPECT_EQ(f.run().removed.size(), 1);
    EXPECT_EQ(f.get("Gybe"), nullptr);
    EXPECT_NE(f.get("Hoist"), nullptr);
}
