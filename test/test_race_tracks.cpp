#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <set>
#include <gtest/gtest.h>
#include <QJsonArray>
#include "navcomputer/AisTrack.h"
#include "navcomputer/RaceTrackFilter.h"
#include "navcomputer/GpxRoute.h"
#include "n2k/AisReader.h"

namespace fs = std::filesystem;

// The YRA mid-winter race 2 (2026-12-13), course MW-13 started and finished at YRA-A.
// The recording is too big for the repo: tests that need it are skipped when it is missing.
// The AIS tracks of the boats that started are kept in the fixture; write it again with SAILVUE_WRITE_AIS_FIXTURE=1.
static const char *const COURSE_GPX = "data/race-tracks/course.gpx";
static const char *const AIS_FIXTURE = "data/race-tracks/ais-tracks.csv";
static const int64_t GUN_UTC_MS = 1797192300000;  // About 20:05 UTC

static fs::path ydvrDir() {
    const char *home = std::getenv("HOME");
    return fs::path(home ? home : "") / "SailingVideos/2026-2027-YRA-MW-RACE-2/20-DATA/10-YDVR/YDVR0002";
}

// Boats picked by hand from the AIS of this race, our boat (Sun Dragon) included
static const std::set<std::string> RACERS = {
    "BACCHANAL", "C SQUARED", "CRAZY RHYTHM", "FARAH II", "ILARIA", "KNOT WORK", "MERLIN", "NANCY",
    "ONDINE", "SIR EDMUND", "SUN DRAGON", "SWEET DE", "SYNCOPATION", "TRI JOLIE"};

// In the race, but never within 6 km of the course in the AIS: only the user can pick them
static const std::set<std::string> FAR_AWAY = {"FARAH II", "MERLIN"};
// Started and rounded the first mark, but not picked by hand
static const std::set<std::string> OTHER_FLEET = {"SHAKE N BAKE", "QUIXOTE"};

class NullProgress : public IProgressListener {
public:
    void progress(const std::string &, int) override {}
    bool stopRequested() override { return false; }
};

static SailedRoute mw13() {
    GpxFile gpx;
    std::string error;
    EXPECT_TRUE(gpx.load(COURSE_GPX, error)) << error;
    const GpxRoute *route = gpx.findRoute("MW-13");
    const RoutePoint *start = gpx.findWaypoint("YRA-A");
    if (route == nullptr || start == nullptr) return {};
    return {*route, *start};
}

static RaceTrackFilterParams params() {
    RaceTrackFilterParams p;
    p.gunUtcMs = GUN_UTC_MS;
    return p;
}

static void putLe(uint8_t *d, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; i++) d[i] = (v >> (8 * i)) & 0xFF;
}

TEST(AisReaderTest, DecodesPositionNameAndType) {
    NullProgress np;
    AisReader reader(np);
    reader.begin(0, UINT64_MAX);
    const uint32_t mmsi = 338000001;

    uint8_t pos[27] = {};
    putLe(pos + 1, mmsi, 4);
    putLe(pos + 5, uint32_t(int32_t(-122.45 * 1e7)), 4);
    putLe(pos + 9, uint32_t(int32_t(37.81 * 1e7)), 4);
    putLe(pos + 14, uint16_t(M_PI / 2 * 1e4), 2);  // COG 90°
    putLe(pos + 16, 309, 2);                       // SOG 3.09 m/s = 6.0 kn
    reader.processMessage(129039, pos, sizeof pos);  // Before any GNSS fix: no time, dropped

    // GNSS fix 2026-12-13 20:00:00 UTC: day 20800 since 1970, 72000 s
    uint8_t gps[43] = {};
    putLe(gps + 1, 20800, 2);
    putLe(gps + 3, 72000u * 10000u, 4);
    gps[31] = 0x10;
    reader.processMessage(129029, gps, sizeof gps);
    reader.processMessage(129039, pos, sizeof pos);
    reader.processMessage(129039, pos, sizeof pos);  // Heard twice: kept once

    uint8_t name[27] = {};
    putLe(name + 1, mmsi, 4);
    memcpy(name + 5, "TEST BOAT@@@@@@@@@@@", 20);
    reader.processMessage(129809, name, sizeof name);
    uint8_t type[35] = {};
    putLe(type + 1, mmsi, 4);
    type[5] = 36;
    reader.processMessage(129810, type, sizeof type);

    auto tracks = reader.takeTracks();
    ASSERT_EQ(tracks.size(), 1);
    EXPECT_EQ(tracks[0].mmsi, mmsi);
    EXPECT_EQ(tracks[0].name, "TEST BOAT");
    EXPECT_EQ(tracks[0].shipType, 36);
    ASSERT_EQ(tracks[0].points.size(), 1);
    const auto &p = tracks[0].points[0];
    EXPECT_EQ(p.utcMs, 1797192000000ull);
    EXPECT_NEAR(p.lat, 37.81, 1e-7);
    EXPECT_NEAR(p.lon, -122.45, 1e-7);
    EXPECT_NEAR(p.cogDeg, 90.0, 0.01);
    EXPECT_NEAR(p.sogKn, 6.0, 0.01);
}

TEST(AisTrackTest, CsvRoundTripAndInterpolation) {
    AisTrack t{338000001, "A, B", 37, {{1000, 37.0, -122.0, 5, 10}, {3000, 37.002, -122.002, 6, 20}}};
    fs::path csv = fs::temp_directory_path() / "sailvue_test_ais.csv";
    ASSERT_TRUE(AisTracks::writeCsv(csv, {t}));
    std::vector<AisTrack> tracks;
    ASSERT_TRUE(AisTracks::readCsv(csv, tracks));
    ASSERT_EQ(tracks.size(), 1);
    EXPECT_EQ(tracks[0].name, "A; B");
    EXPECT_EQ(tracks[0].shipType, 37);
    ASSERT_EQ(tracks[0].points.size(), 2);
    EXPECT_NEAR(tracks[0].points[1].lat, 37.002, 1e-9);

    double lat, lon;
    ASSERT_TRUE(AisTracks::positionAt(t, 2000, 5000, lat, lon));
    EXPECT_NEAR(lat, 37.001, 1e-9);
    EXPECT_NEAR(lon, -122.001, 1e-9);
    EXPECT_FALSE(AisTracks::positionAt(t, 2000, 1000, lat, lon));  // Gap too long
    EXPECT_FALSE(AisTracks::positionAt(t, 500, 5000, lat, lon));
    EXPECT_FALSE(AisTracks::positionAt(t, 3500, 5000, lat, lon));
}

// A boat that sails the course: points every 30 s along straight legs between the course points
static AisTrack sailCourse(uint32_t mmsi, const SailedRoute &route, int64_t startUtcMs, double speedKn = 6) {
    AisTrack t{mmsi, "SYNTH", 36, {}};
    const auto &pts = route.points();
    uint64_t utc = startUtcMs;
    double mps = speedKn * 1852 / 3600;
    for (size_t i = 1; i < pts.size(); i++) {
        double legS = SailedRoute::distanceM(pts[i - 1], pts[i]) / mps;
        for (double s = 0; s < legS; s += 30) {
            double f = s / legS;
            t.points.push_back({utc + uint64_t(s * 1000), pts[i - 1].lat + (pts[i].lat - pts[i - 1].lat) * f,
                                pts[i - 1].lon + (pts[i].lon - pts[i - 1].lon) * f, speedKn, -1});
        }
        utc += uint64_t(legS * 1000);
    }
    t.points.push_back({utc, pts.back().lat, pts.back().lon, speedKn, -1});
    return t;
}

TEST(RaceTrackFilterTest, SyntheticBoats) {
    SailedRoute route = mw13();
    ASSERT_EQ(route.points().size(), 4);  // YRA-A, YRA-6, YRA-16, YRA-A

    // Starts 10 min after the gun and sails the whole course
    auto r = RaceTrackFilter::evaluate(sailCourse(1, route, GUN_UTC_MS + 600000), route, params());
    EXPECT_TRUE(r.started);
    EXPECT_TRUE(r.finished);
    EXPECT_EQ(r.marksRounded, 3);
    EXPECT_EQ(r.marksTotal, 3);
    // The start is when it leaves the start area: 300 m at 6 kn is about 100 s
    EXPECT_NEAR(double(r.startUtcMs), double(GUN_UTC_MS + 600000), 120000);
    EXPECT_TRUE(r.sailedCourse());

    // Starts 14 min before the gun: inside the default window; 20 min before: outside, even though it is
    // near the start in the window when it finishes
    EXPECT_TRUE(RaceTrackFilter::evaluate(sailCourse(2, route, GUN_UTC_MS - 14 * 60000), route, params()).started);
    EXPECT_FALSE(RaceTrackFilter::evaluate(sailCourse(3, route, GUN_UTC_MS - 20 * 60000), route, params()).started);
    auto wider = params();
    wider.startBeforeMin = 25;
    EXPECT_TRUE(RaceTrackFilter::evaluate(sailCourse(3, route, GUN_UTC_MS - 20 * 60000), route, wider).sailedCourse());

    // Stops after the first mark: partial
    AisTrack dnf = sailCourse(4, route, GUN_UTC_MS);
    double toMark1 = SailedRoute::distanceM(route.points()[0], route.points()[1]) / (6 * 1852 / 3600.0);
    while (!dnf.points.empty() && dnf.points.back().utcMs > uint64_t(GUN_UTC_MS + int64_t(toMark1 * 1000) + 300000))
        dnf.points.pop_back();
    r = RaceTrackFilter::evaluate(dnf, route, params());
    EXPECT_TRUE(r.partial());
    EXPECT_EQ(r.marksRounded, 1);

    // Sails the marks in another order: never reaches YRA-16 after YRA-6, so it does not finish
    SailedRoute other(GpxRoute{"other", {route.points()[2], route.points()[1], route.points()[3]}}, route.points()[0]);
    r = RaceTrackFilter::evaluate(sailCourse(5, other, GUN_UTC_MS), route, params());
    EXPECT_FALSE(r.finished);

    // Near the start in the window, then away from the course: not started
    AisTrack spectator{8, "SPECTATOR", 37, {}};
    for (int i = 0; i < 40; i++) {
        spectator.points.push_back({uint64_t(GUN_UTC_MS + i * 30000), route.points()[0].lat + i * 0.0005,
                                    route.points()[0].lon, 5, 0});
    }
    r = RaceTrackFilter::evaluate(spectator, route, params());
    EXPECT_FALSE(r.started);
    EXPECT_FALSE(r.autoSelected());
}

TEST(RaceTrackFilterTest, OwnBoatIsRecognized) {
    SailedRoute route = mw13();
    AisTrack own = sailCourse(6, route, GUN_UTC_MS);
    // Our GPS, every second, 10 m off the AIS positions
    std::vector<AisPoint> gps;
    for (size_t i = 0; i + 1 < own.points.size(); i++) {
        const auto &a = own.points[i], &b = own.points[i + 1];
        for (uint64_t t = a.utcMs; t < b.utcMs; t += 1000) {
            double f = double(t - a.utcMs) / double(b.utcMs - a.utcMs);
            gps.push_back({t, a.lat + (b.lat - a.lat) * f + 0.00009, a.lon + (b.lon - a.lon) * f, -1, -1});
        }
    }
    AisTrack other = sailCourse(7, route, GUN_UTC_MS + 120000);
    auto results = RaceTrackFilter::evaluate({own, other}, route, params(), gps);
    EXPECT_TRUE(results[0].own);
    EXPECT_FALSE(results[0].sailedCourse());
    EXPECT_FALSE(results[1].own);
    EXPECT_TRUE(results[1].sailedCourse());
}

static void checkAgainstRacers(const std::vector<AisTrack> &tracks) {
    SailedRoute route = mw13();
    auto results = RaceTrackFilter::evaluate(tracks, route, params());
    std::set<std::string> found;
    for (const auto &r: results) {
        if (r.started) {
            std::cout << (r.finished ? "  sailed  " : "  partial ") << r.mmsi << " " << r.name << " type "
                      << r.shipType << " marks " << r.marksRounded << "/" << r.marksTotal << " start "
                      << (r.startUtcMs - GUN_UTC_MS) / 1000 << " s" << std::endl;
        }
        if (r.autoSelected()) found.insert(r.name);
    }
    for (const auto &name: RACERS) {
        if (FAR_AWAY.count(name)) continue;
        EXPECT_TRUE(found.count(name)) << name << " not found";
    }
    for (const auto &name: found) {
        EXPECT_TRUE(RACERS.count(name) || OTHER_FLEET.count(name)) << name << " is not a racer";
    }
}

TEST(RaceTrackFilterTest, FindsTheRacersInTheFixture) {
    std::vector<AisTrack> tracks;
    ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, tracks));
    checkAgainstRacers(tracks);
}

// The boat is inside the finish circle well before it crosses the line: the finish is its closest pass
TEST(RaceTrackFilterTest, FinishIsTheClosestPass) {
    std::vector<AisTrack> tracks;
    ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, tracks));
    for (const auto &t: tracks) {
        if (t.name != "SUN DRAGON") continue;
        auto r = RaceTrackFilter::evaluate(t, mw13(), params());
        ASSERT_TRUE(r.finished);
        EXPECT_NEAR(double(r.finishUtcMs), 1797197267000.0, 30000);  // 21:27:47 UTC, 42 m from YRA-A
        return;
    }
    FAIL() << "SUN DRAGON not in the fixture";
}

TEST(RaceTrackFilterTest, FindsTheRacersInTheRecording) {
    if (!fs::exists(ydvrDir())) GTEST_SKIP() << ydvrDir() << " not found";
    NullProgress np;
    AisReader reader(np);
    std::vector<AisTrack> tracks;
    auto p = params();
    uint64_t start = GUN_UTC_MS - int64_t((p.startBeforeMin + 10) * 60000);
    uint64_t end = GUN_UTC_MS + 3 * 3600 * 1000;
    ASSERT_TRUE(reader.read(ydvrDir().string(), start, end, tracks));
    std::cout << tracks.size() << " AIS targets" << std::endl;
    EXPECT_GT(tracks.size(), 50);
    checkAgainstRacers(tracks);

    if (std::getenv("SAILVUE_WRITE_AIS_FIXTURE")) {
        // Keep the boats that came within 500 m of a course point, decoys included; thin to one report in 5 s
        std::vector<AisTrack> near;
        SailedRoute route = mw13();
        for (const auto &t: tracks) {
            bool close = false;
            for (const auto &pt: t.points) {
                for (const auto &m: route.points()) {
                    if (SailedRoute::distanceM({"", pt.lat, pt.lon}, m) < 500) close = true;
                }
            }
            if (!close) continue;
            AisTrack thin = t;
            thin.points.clear();
            for (const auto &pt: t.points) {
                if (thin.points.empty() || pt.utcMs >= thin.points.back().utcMs + 5000) thin.points.push_back(pt);
            }
            near.push_back(thin);
        }
        ASSERT_TRUE(AisTracks::writeCsv(AIS_FIXTURE, near));
        std::cout << "Wrote " << near.size() << " tracks to " << AIS_FIXTURE << std::endl;
    }
}

// ---- Race animation ----

#include "movie/MapSource.h"
#include "movie/RaceAnimationMaker.h"

// The start line the H5000 had at the gun: starboard end pinged at 19:49:28, port end at 19:51:43 UTC
static const StartLine RACE_LINE{37.8106943, -122.446969, 37.8084685, -122.4464735};
// The line it reported at power-on that day: from an earlier session near the city front
static const StartLine STALE_LINE{37.7797012, -122.3863623, 37.7788988, -122.3865894};

static const char *const RACE_OUT_DIR = "overlays_race";
// Tiles for the race area, so the test runs without network. Fetch them again with SAILVUE_FETCH_TILES=1.
static const char *const RACE_TILE_DIR = "data/race-tracks/tiles";

class NoFfmpegProgress : public FfmpegProgressListener {
public:
    bool ffmpegProgress(uint64_t) override { return false; }
};

class RaceAnimationTest : public ::testing::Test {
protected:
    void SetUp() override {
        m_route = mw13();
        std::vector<AisTrack> tracks;
        ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, tracks));
        auto results = RaceTrackFilter::evaluate(tracks, m_route, params());
        // The clip ends a little after the last finish
        int64_t end = GUN_UTC_MS;
        for (const auto &r: results) {
            if (r.autoSelected() && r.finished) end = std::max(end, r.finishUtcMs + 120000);
        }
        for (size_t i = 0; i < tracks.size(); i++) {
            bool own = tracks[i].name == "SUN DRAGON";
            if (!results[i].autoSelected()) continue;
            // Two groups, as a user could make them
            bool groupB = tracks[i].name < "M";
            // Group A to L with names, M to Z half transparent
            m_boats.push_back({tracks[i], own ? QColor("#FF8C00") : (groupB ? QColor("#4FC3F7") : QColor("#80F06292")),
                               own, groupB && !own});
        }
        m_legend = {{"Sun Dragon", QColor("#FF8C00")}, {"A to L", QColor("#4FC3F7")}, {"M to Z", QColor("#80F06292")}};
        m_params.width = 640;
        m_params.height = 360;
        m_params.fps = 10;
        m_params.durationSec = 3;
        m_params.gunUtcMs = GUN_UTC_MS;
        m_params.startUtcMs = GUN_UTC_MS - 5 * 60000;
        m_params.endUtcMs = end;
        m_params.startLine = RACE_LINE;
        m_params.startLineStyle = {true, "#C0FFEB3B", 4};
        fs::create_directories(RACE_OUT_DIR);
    }

    SailedRoute m_route;
    std::vector<RaceBoat> m_boats;
    std::vector<RaceLegendEntry> m_legend;
    RaceAnimationParams m_params;
};

TEST_F(RaceAnimationTest, TimeRunsFromStartToEnd) {
    RaceAnimationMaker maker(m_route, m_boats, m_legend, m_params);
    ASSERT_EQ(maker.frameCount(), 30);
    EXPECT_EQ(maker.utcAt(0), m_params.startUtcMs);
    EXPECT_EQ(maker.utcAt(29), m_params.endUtcMs);
    for (int i = 1; i < 30; i++) EXPECT_GE(maker.utcAt(i), maker.utcAt(i - 1));
}

TEST_F(RaceAnimationTest, ClipSecondsOfRaceTime) {
    RaceAnimationMaker maker(m_route, m_boats, m_legend, m_params);
    const int N = maker.frameCount();
    int moving = 0;
    for (int i = 0; i < N; i++) {
        int64_t utc = maker.utcAt(i);
        if (utc <= m_params.startUtcMs || utc >= m_params.endUtcMs) continue;   // Holds: many frames, one time
        EXPECT_NEAR(maker.clipSecAt(utc) * m_params.fps, i, 0.01) << "frame " << i;
        moving++;
    }
    EXPECT_GT(moving, 20);
    EXPECT_GT(maker.clipSecAt(m_params.startUtcMs), 0);   // After the hold on the first race time
    EXPECT_NEAR(maker.clipSecAt(m_params.endUtcMs), (N - 1) * 0.9 / m_params.fps, 1e-9);
    EXPECT_EQ(maker.clipSecAt(m_params.startUtcMs - 3600000), maker.clipSecAt(m_params.startUtcMs));
    EXPECT_DOUBLE_EQ(maker.clipDurationSec(), 3.0);
}

TEST(RaceTrackFilterTest, MarkPassesOfOurBoat) {
    std::vector<AisTrack> tracks;
    ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, tracks));
    auto it = std::find_if(tracks.begin(), tracks.end(), [](const AisTrack &t) { return t.name == "SUN DRAGON"; });
    ASSERT_NE(it, tracks.end());
    auto r = RaceTrackFilter::evaluate(*it, mw13(), params());
    ASSERT_TRUE(r.finished);
    ASSERT_EQ(int(r.markUtcMs.size()), r.marksRounded);
    EXPECT_EQ(r.markUtcMs.back(), r.finishUtcMs);
    int64_t prev = r.startUtcMs;
    for (auto t: r.markUtcMs) {
        EXPECT_GT(t, prev);
        prev = t;
        std::cout << "  pass " << (t - GUN_UTC_MS) / 1000 << " s after the gun" << std::endl;
    }
}

TEST_F(RaceAnimationTest, RendersFramesAndClip) {
    ASSERT_GE(m_boats.size(), 12);
    UsgsImagerySource source(RACE_TILE_DIR);
    source.setOffline(std::getenv("SAILVUE_FETCH_TILES") == nullptr);
    RaceAnimationMaker maker(m_route, m_boats, m_legend, m_params);
    ASSERT_TRUE(maker.loadMap(source));
    EXPECT_GT(maker.mosaic().totalTiles, 0);
    EXPECT_EQ(maker.mosaic().missingTiles, 0) << "Tile fixture incomplete, run with SAILVUE_FETCH_TILES=1";

    for (int idx: {0, 6, 12, 18, 24, 29}) {
        QImage img = maker.frame(idx);
        ASSERT_EQ(img.size(), QSize(640, 360));
        fs::path png = fs::path(RACE_OUT_DIR) / ("frame_" + std::to_string(idx) + ".png");
        EXPECT_TRUE(img.save(QString::fromStdString(png.string())));
    }

    fs::path produce = fs::path(RACE_OUT_DIR) / "produce";
    fs::remove_all(produce);
    NoFfmpegProgress progress;
    ASSERT_TRUE(maker.render(RaceAnimationMaker::clipPath(produce), progress));
    EXPECT_TRUE(fs::exists(produce / "35-RACE" / "race.mov"));
    EXPECT_FALSE(fs::exists(produce / "35-RACE" / "race.mov.part"));
}

// The fixture's currents of another day, laid over the race
static std::shared_ptr<CurrentField> currentsOver(const GeoBounds &area, int64_t fromUtcMs) {
    std::vector<Grib1Message> messages;
    std::string error;
    EXPECT_TRUE(Grib1::read("data/currents/san-francisco-currents.grb", messages, error)) << error;
    auto field = std::make_shared<CurrentField>();
    if (messages.empty()) return field;
    field->add(messages, area.latS, area.latN, area.lonW, area.lonE, messages.front().validUtcMs,
               messages.back().validUtcMs);
    field->shiftTime(fromUtcMs - field->firstUtcMs());
    return field;
}

TEST_F(RaceAnimationTest, DrawsCurrents) {
    UsgsImagerySource source(RACE_TILE_DIR);
    source.setOffline(true);
    RaceAnimationMaker plain(m_route, m_boats, m_legend, m_params);
    plain.loadMap(source);
    EXPECT_FALSE(plain.hasCurrents());

    m_params.currents.show = true;
    RaceAnimationMaker maker(m_route, m_boats, m_legend, m_params);
    auto [from, to] = maker.currentsWindow();
    EXPECT_EQ(from, m_params.startUtcMs);
    EXPECT_EQ(to, m_params.endUtcMs);
    auto field = currentsOver(maker.area(), from);
    ASSERT_FALSE(field->empty());
    CurrentStyle hidden;
    hidden.show = false;
    maker.setCurrents(field, hidden);
    EXPECT_FALSE(maker.hasCurrents());   // Not shown
    maker.setCurrents(field, m_params.currents);
    EXPECT_TRUE(maker.hasCurrents());
    maker.loadMap(source);

    for (int idx: {0, 15}) {
        QImage img = maker.frame(idx);
        EXPECT_NE(img, plain.frame(idx));
        fs::path png = fs::path(RACE_OUT_DIR) / ("currents_frame_" + std::to_string(idx) + ".png");
        EXPECT_TRUE(img.save(QString::fromStdString(png.string())));
    }
}

// The real currents of the race, from the archive of daily forecasts when it is on the machine
TEST_F(RaceAnimationTest, CurrentsFromTheArchive) {
    const char *home = std::getenv("HOME");
    fs::path archive = fs::path(home ? home : "") / "currents";
    if (!fs::exists(archive / "san-francisco-currents-2026-12-12-11.grb")) GTEST_SKIP() << "No forecast archive";
    m_params.currents.show = true;
    RaceAnimationMaker maker(m_route, m_boats, m_legend, m_params);
    auto [from, to] = maker.currentsWindow();
    // No key and no dataset list: the model is found in the archive
    fs::path cache = fs::temp_directory_path() / "sailvue_test_currents_archive_cache";
    fs::remove_all(cache);
    CurrentSource source(cache, "", archive);
    std::string message;
    auto field = source.fetch(maker.area(), from, to, {}, message);
    ASSERT_TRUE(field) << message;
    EXPECT_TRUE(field->covers(from, to));
    maker.setCurrents(field, m_params.currents);
    UsgsImagerySource tiles(RACE_TILE_DIR);
    tiles.setOffline(true);
    maker.loadMap(tiles);
    for (int idx: {0, 15, 29}) {
        fs::path png = fs::path(RACE_OUT_DIR) / ("archive_currents_frame_" + std::to_string(idx) + ".png");
        EXPECT_TRUE(maker.frame(idx).save(QString::fromStdString(png.string())));
    }
}

TEST(RaceTracksSettingsTest, JsonRoundTrip) {
    RaceTracksSettings s;
    s.startBeforeMin = 20;
    s.startAfterMin = 40;
    s.durationSec = 45;
    s.tailMin = 12;
    s.ownName = "Sun Dragon";
    s.groups = {{"Doublehanded", "#123456", true}, {"Singlehanded", "#80ABCDEF", false}};
    s.boats = {{338485964, 0}, {338498185, 1}};
    s.selectionMade = true;
    EXPECT_EQ(RaceTracksSettings::fromJson(s.toJson()), s);
    // Defaults when the keys are missing; a group index out of range falls back to the first group
    RaceTracksSettings d = RaceTracksSettings::fromJson(QJsonObject{});
    EXPECT_EQ(d, RaceTracksSettings());
    QJsonObject j = s.toJson();
    j["groups"] = QJsonArray{QJsonObject{{"name", "Only"}, {"color", "#000000"}}};
    EXPECT_EQ(RaceTracksSettings::fromJson(j).boats.at(338498185), 0);
}

TEST(RaceAnimationPlanTest, OwnBoatFromGpsAndLegendOfUsedGroups) {
    SailedRoute route = mw13();
    std::vector<AisTrack> tracks;
    ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, tracks));
    // Our GPS: the AIS track of Sun Dragon stands in for it
    std::vector<AisPoint> gps;
    RaceTracksSettings s;
    s.groups = {{"Fleet", "#4FC3F7"}, {"Empty", "#F06292"}};
    s.groups[0].showNames = true;
    for (const auto &t: tracks) {
        if (t.name == "SUN DRAGON") gps = t.points;
        if (t.name == "TRI JOLIE" || t.name == "C SQUARED" || t.name == "SUN DRAGON") s.boats[t.mmsi] = 0;
    }
    ASSERT_FALSE(gps.empty());
    int64_t raceEnd = GUN_UTC_MS + 3 * 3600000;
    auto plan = planRaceAnimation(route, tracks, gps, s, GUN_UTC_MS, raceEnd);
    EXPECT_TRUE(plan.message.empty());
    ASSERT_EQ(plan.boats.size(), 3);   // Sun Dragon's AIS is recognized as ours and drawn from the GPS once
    EXPECT_TRUE(plan.boats.back().own);
    EXPECT_TRUE(plan.boats.front().showName);  // From the group
    EXPECT_EQ(plan.boats.back().track.name, "SUN DRAGON");  // The AIS name of our transponder
    ASSERT_EQ(plan.legend.size(), 2);  // Our boat and the group in use
    EXPECT_EQ(plan.legend[1].name, "Fleet");
    EXPECT_LT(plan.params.startUtcMs, GUN_UTC_MS + 5 * 60000);
    EXPECT_LT(plan.params.endUtcMs, raceEnd);  // Shortly after the last finish
    EXPECT_GT(plan.params.endUtcMs, GUN_UTC_MS + 3600000);
    EXPECT_EQ(plan.params.tailMin, 5);  // The default

    s.boats.clear();
    plan = planRaceAnimation(route, tracks, {}, s, GUN_UTC_MS, raceEnd);
    EXPECT_FALSE(plan.message.empty());
}

// ---- Mark positions ----

TEST(MarkTest, MoveAndResetKeepTheGpxPosition) {
    SailedRoute route = mw13();
    const RoutePoint a = route.points()[0];
    ASSERT_EQ(a.name, "YRA-A");
    EXPECT_FALSE(a.moved());
    // YRA-A is the start and the finish: both move
    ASSERT_TRUE(route.moveMark("YRA-A", a.lat + 0.001, a.lon - 0.001));
    EXPECT_TRUE(route.points().front().moved());
    EXPECT_DOUBLE_EQ(route.points().back().lat, a.lat + 0.001);
    EXPECT_DOUBLE_EQ(route.points().back().gpxLat, a.lat);
    // Moved again: the GPX position is still the first one
    route.moveMark("YRA-A", a.lat + 0.002, a.lon);
    EXPECT_DOUBLE_EQ(route.points().front().gpxLat, a.lat);

    SailedRoute loaded = SailedRoute::fromJson(route.toJson());
    EXPECT_DOUBLE_EQ(loaded.points().front().lat, a.lat + 0.002);
    EXPECT_DOUBLE_EQ(loaded.points().front().gpxLon, a.lon);
    EXPECT_FALSE(loaded.points()[1].moved());

    ASSERT_TRUE(loaded.resetMark("YRA-A"));
    EXPECT_FALSE(loaded.points().back().moved());
    EXPECT_DOUBLE_EQ(loaded.points().back().lat, a.lat);
    EXPECT_FALSE(loaded.moveMark("NO SUCH MARK", 0, 0));
    // Not moved: no GPX position in the JSON, as before
    EXPECT_FALSE(loaded.toJson()["points"].toArray()[0].toObject().contains("gpxLat"));
}

// Median distance of each boat's closest pass to the mark
static double medianPassM(const std::vector<AisTrack> &tracks, const RoutePoint &m) {
    std::vector<double> d;
    for (const auto &t: tracks) {
        double best = 1e9;
        for (const auto &p: t.points) best = std::min(best, SailedRoute::distanceM({"", p.lat, p.lon}, m));
        if (best < 500) d.push_back(best);
    }
    std::sort(d.begin(), d.end());
    return d.empty() ? 1e9 : d[d.size() / 2];
}

TEST(MarkTest, FitToTheBoatsThatRoundedIt) {
    SailedRoute route = mw13();
    std::vector<AisTrack> all;
    ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, all));
    auto results = RaceTrackFilter::evaluate(all, route, params());
    // Where the boats turned (the median of each boat's sharpest turn near the mark), measured from the GPX
    // position in meters east and north: the GPX has YRA-6 70 m too far north, YRA-16 140 m too far east
    struct Expected { int idx; double eastM, northM; };
    for (Expected e: {Expected{1, 3, -71}, Expected{2, -141, 3}}) {
        const RoutePoint &gpx = route.points()[e.idx];
        std::vector<AisTrack> racers;  // The boats that rounded it
        for (size_t j = 0; j < all.size(); j++) {
            if (results[j].started && results[j].marksRounded >= e.idx) racers.push_back(all[j]);
        }
        auto fit = RaceTrackFilter::fitMark(racers, gpx);
        ASSERT_TRUE(fit.ok) << gpx.name;
        RoutePoint fitted{gpx.name, fit.lat, fit.lon};
        RoutePoint turned{gpx.name, gpx.lat + e.northM / 110540,
                          gpx.lon + e.eastM / (111320 * std::cos(gpx.lat * M_PI / 180))};
        std::cout << gpx.name << ": moved " << fit.movedM << " m by " << fit.boats << " boats, median pass "
                  << medianPassM(racers, gpx) << " m -> " << medianPassM(racers, fitted) << " m, "
                  << SailedRoute::distanceM(fitted, turned) << " m from where they turned" << std::endl;
        EXPECT_GE(fit.boats, 10);
        EXPECT_LT(SailedRoute::distanceM(fitted, turned), 30);
        EXPECT_LT(medianPassM(racers, fitted), medianPassM(racers, gpx));
    }
    // Too few boats
    EXPECT_FALSE(RaceTrackFilter::fitMark({}, route.points()[1]).ok);
}

#include "movie/MarkCloseUpMaker.h"

TEST(MarkTest, CloseUpPixelsMapToPositions) {
    SailedRoute route = mw13();
    route.moveMark("YRA-6", route.points()[1].lat - 0.0006, route.points()[1].lon);
    std::vector<AisTrack> tracks;
    ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, tracks));
    std::vector<RaceBoat> boats;
    for (const auto &t: tracks) boats.push_back({t, QColor("#4FC3F7"), t.name == "SUN DRAGON"});
    MarkCloseUpMaker maker(route, "YRA-6", boats, 500, 640, 400);
    // The image center is the mark
    RoutePoint c = maker.positionAt(QPointF(320, 200));
    EXPECT_LT(SailedRoute::distanceM(c, route.points()[1]), 1);
    // 500 m across
    RoutePoint w = maker.positionAt(QPointF(0, 200)), e = maker.positionAt(QPointF(640, 200));
    EXPECT_NEAR(SailedRoute::distanceM(w, e), 500, 5);
    // The same from the saved geometry, with the click as a fraction of the image
    RoutePoint g = MarkCloseUpMaker::positionAt(maker.geometry(), 0.25, 0.75);
    RoutePoint p = maker.positionAt(QPointF(160, 300));
    EXPECT_NEAR(g.lat, p.lat, 1e-9);
    EXPECT_NEAR(g.lon, p.lon, 1e-9);

    UsgsImagerySource source(RACE_TILE_DIR);
    source.setOffline(std::getenv("SAILVUE_FETCH_TILES") == nullptr);
    maker.loadMap(source);
    EXPECT_EQ(maker.mosaic().missingTiles, 0) << "Tile fixture incomplete, run with SAILVUE_FETCH_TILES=1";
    EXPECT_TRUE(maker.frame().save(QString(RACE_OUT_DIR) + "/mark_YRA-6.png"));
}

// ---- Start line ----

TEST(StartLineTest, OnlyALinePingedNearTheStartIsUsed) {
    SailedRoute route = mw13();
    const RoutePoint &start = route.points().front();
    ASSERT_EQ(start.name, "YRA-A");
    EXPECT_NEAR(RACE_LINE.lengthM(), 250, 5);
    EXPECT_TRUE(RaceTrackFilter::plausibleStartLine(RACE_LINE, start).valid());
    EXPECT_FALSE(RaceTrackFilter::plausibleStartLine(STALE_LINE, start).valid());
    EXPECT_FALSE(RaceTrackFilter::plausibleStartLine({}, start).valid());
    StartLine half = RACE_LINE;
    half.stbdLat = NAN;
    EXPECT_FALSE(RaceTrackFilter::plausibleStartLine(half, start).valid());
}

TEST(StartLineTest, UserEndsOverThePingedOnesAndJson) {
    SailedRoute route = mw13();
    EXPECT_TRUE(route.startLine().empty());
    // Not placed: nothing in the JSON, as in older projects
    EXPECT_FALSE(route.toJson().contains("startLine"));

    route.setStartLineEnd(false, 37.8085, -122.4466);  // The committee boat moved
    SailedRoute loaded = SailedRoute::fromJson(route.toJson());
    EXPECT_TRUE(loaded.startLine().hasStbd());
    EXPECT_FALSE(loaded.startLine().hasPort());
    StartLine drawn = loaded.startLine().over(RACE_LINE);
    EXPECT_TRUE(drawn.valid());
    EXPECT_DOUBLE_EQ(drawn.portLat, RACE_LINE.portLat);
    EXPECT_DOUBLE_EQ(drawn.stbdLon, -122.4466);
    // No pinged line: the user places both ends
    EXPECT_FALSE(loaded.startLine().over({}).valid());
    loaded.setStartLineEnd(true, 37.8107, -122.4470);
    EXPECT_TRUE(loaded.startLine().over({}).valid());

    loaded.resetStartLine();
    EXPECT_TRUE(loaded.startLine().empty());
    EXPECT_TRUE(loaded.startLine().over(RACE_LINE) == RACE_LINE);
}

TEST(StartLineTest, StyleInSettingsAndPlan) {
    RaceTracksSettings s;
    EXPECT_TRUE(s.startLine.show);
    s.startLine = {true, "#80FF0000", 7.5};
    auto loaded = RaceTracksSettings::fromJson(s.toJson());
    EXPECT_TRUE(loaded == s);
    EXPECT_EQ(loaded.startLine.color, "#80FF0000");
    EXPECT_DOUBLE_EQ(loaded.startLine.widthPx, 7.5);
    // Older projects have no style: the default
    QJsonObject old = s.toJson();
    old.remove("startLine");
    EXPECT_TRUE(RaceTracksSettings::fromJson(old).startLine == StartLineStyle{});

    SailedRoute route = mw13();
    std::vector<AisPoint> own{{uint64_t(GUN_UTC_MS), 37.81, -122.45, 5, 90}, {uint64_t(GUN_UTC_MS + 60000), 37.81, -122.449, 5, 90}};
    auto plan = planRaceAnimation(route, {}, own, s, GUN_UTC_MS, GUN_UTC_MS + 3600000, RACE_LINE);
    EXPECT_TRUE(plan.params.startLine == RACE_LINE);
    EXPECT_EQ(plan.params.startLineStyle.color, "#80FF0000");
    route.setStartLineEnd(true, 37.8107, -122.4470);
    plan = planRaceAnimation(route, {}, own, s, GUN_UTC_MS, GUN_UTC_MS + 3600000, RACE_LINE);
    EXPECT_DOUBLE_EQ(plan.params.startLine.portLat, 37.8107);
    EXPECT_DOUBLE_EQ(plan.params.startLine.stbdLat, RACE_LINE.stbdLat);
    // Hidden
    s.startLine.show = false;
    plan = planRaceAnimation(route, {}, own, s, GUN_UTC_MS, GUN_UTC_MS + 3600000, RACE_LINE);
    EXPECT_FALSE(plan.params.startLine.valid());
}

TEST(StartLineTest, CloseUpCentersOnTheLine) {
    SailedRoute route = mw13();
    route.setStartLineEnd(false, RACE_LINE.stbdLat - 0.0003, RACE_LINE.stbdLon);  // Moved 33 m south
    std::vector<AisTrack> tracks;
    ASSERT_TRUE(AisTracks::readCsv(AIS_FIXTURE, tracks));
    std::vector<RaceBoat> boats;
    for (const auto &t: tracks) boats.push_back({t, QColor("#4FC3F7"), t.name == "SUN DRAGON"});
    MarkCloseUpMaker maker(route, MarkCloseUpMaker::START_LINE, boats, 500, 640, 400, RACE_LINE,
                           {true, "#C0FFEB3B", 4});
    StartLine drawn = route.startLine().over(RACE_LINE);
    RoutePoint c = maker.positionAt(QPointF(320, 200));
    RoutePoint mid{"", (drawn.portLat + drawn.stbdLat) / 2, (drawn.portLon + drawn.stbdLon) / 2};
    EXPECT_LT(SailedRoute::distanceM(c, mid), 2);

    UsgsImagerySource source(RACE_TILE_DIR);
    source.setOffline(std::getenv("SAILVUE_FETCH_TILES") == nullptr);
    maker.loadMap(source);
    EXPECT_EQ(maker.mosaic().missingTiles, 0) << "Tile fixture incomplete, run with SAILVUE_FETCH_TILES=1";
    EXPECT_TRUE(maker.frame().save(QString(RACE_OUT_DIR) + "/start_line.png"));
}
