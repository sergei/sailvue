#include <gtest/gtest.h>
#include <filesystem>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "adobe_premiere/PremiereCut.h"
#include "adobe_premiere/PremiereManifest.h"

namespace fs = std::filesystem;

static constexpr int64_t MIN = 60000;
static const int64_t T0 = 1797192300000LL;   // Times below are minutes after T0

// The race clip shows T0 - 5 min to T0 + 25 min, 10 s of race a second of clip, no holds
static RaceClipTiming raceClip() {
    return {T0 - 5 * MIN, T0 + 25 * MIN, 180.0, [](int64_t utc) { return double(utc - (T0 - 5 * MIN)) / 10000.0; }};
}

// Leg ends or GPS passes, unnamed
static std::vector<NamedTime> at(std::initializer_list<int64_t> times) {
    std::vector<NamedTime> v;
    for (auto t: times) v.push_back({t, ""});
    return v;
}

static std::vector<int64_t> times(const std::vector<NamedTime> &v) {
    std::vector<int64_t> t;
    for (const auto &e: v) t.push_back(e.utcMs);
    return t;
}

static ManifestClip clip(int64_t fromMin, int64_t toMin) {
    ManifestClip c;
    c.path = "c" + std::to_string(fromMin) + ".insv";
    c.startUtcMs = uint64_t(T0 + fromMin * MIN);
    c.durationMs = uint64_t((toMin - fromMin) * MIN);
    return c;
}

static CutEntry race(double in, double out) {
    CutEntry e;
    e.kind = CutEntry::RACE;
    e.inSec = in;
    e.outSec = out;
    return e;
}

static CutEntry camera(size_t c, int64_t inMin, int64_t outMin) {
    CutEntry e;
    e.clip = c;
    e.inMs = uint64_t(inMin * MIN);
    e.outMs = uint64_t(outMin * MIN);
    return e;
}

static void expectCut(const std::vector<CutEntry> &cut, const std::vector<CutEntry> &expected) {
    ASSERT_EQ(cut.size(), expected.size());
    for (size_t i = 0; i < cut.size(); i++) {
        EXPECT_EQ(cut[i].kind, expected[i].kind) << "piece " << i;
        if (expected[i].kind == CutEntry::RACE) {
            EXPECT_NEAR(cut[i].inSec, expected[i].inSec, 1e-6) << "piece " << i;
            EXPECT_NEAR(cut[i].outSec, expected[i].outSec, 1e-6) << "piece " << i;
        } else {
            EXPECT_EQ(cut[i].clip, expected[i].clip) << "piece " << i;
            EXPECT_EQ(cut[i].inMs, expected[i].inMs) << "piece " << i;
            EXPECT_EQ(cut[i].outMs, expected[i].outMs) << "piece " << i;
        }
    }
}

// The camera pieces of each clip follow each other from its start to its end
static void expectClipsWhole(const std::vector<CutEntry> &cut, const std::vector<ManifestClip> &clips) {
    std::vector<uint64_t> reached(clips.size(), 0);
    for (const auto &e: cut) {
        if (e.kind != CutEntry::CAMERA) continue;
        EXPECT_EQ(e.inMs, reached[e.clip]) << "clip " << e.clip;
        reached[e.clip] = e.outMs;
    }
    for (size_t c = 0; c < clips.size(); c++) EXPECT_EQ(reached[c], clips[c].durationMs) << "clip " << c;
}

TEST(PremiereCutTest, RoundingsEndWithTheChapterElseAfterThePass) {
    // The pass at 16 min is during the chapter 15..17: the chapter's end is the rounding's. The pass at 30 has no
    // chapter: its rounding ends 2 min after it. The chapter at 40 has no pass: a rounding of its own.
    auto r = PremiereCut::roundings(at({T0 + 16 * MIN, T0 + 30 * MIN}),
                                    {{T0 + 15 * MIN, T0 + 17 * MIN}, {T0 + 40 * MIN, T0 + 41 * MIN}});
    std::vector<int64_t> expected{T0 + 17 * MIN, T0 + 32 * MIN, T0 + 41 * MIN};
    EXPECT_EQ(times(r), expected);
}

TEST(PremiereCutTest, PassJustAfterTheChapterIsItsRounding) {
    auto r = PremiereCut::roundings(at({T0 + 18 * MIN}), {{T0 + 15 * MIN, T0 + 17 * MIN}});
    std::vector<int64_t> expected{T0 + 17 * MIN};
    EXPECT_EQ(times(r), expected);
}

TEST(PremiereCutTest, EventsAndMarksEndLegs) {
    // The MW-13 race of 2026-12-13: the code 0 is deployed on the way to YRA-6 and dropped after YRA-16, two
    // EVENT chapters, and the GPS passes YRA-6 at 976 s and YRA-16 at 2815 s. Four legs after the start.
    const int64_t S = 1000;
    auto r = PremiereCut::roundings({{T0 + 976 * S, "YRA-6"}, {T0 + 2815 * S, "YRA-16"}}, {},
                                    {{T0 + 424 * S, T0 + 524 * S, "Deploy code 0"}, {T0 + 3146 * S, T0 + 3246 * S, "Drop code 0"}});
    std::vector<int64_t> expected{T0 + 524 * S, T0 + 1096 * S, T0 + 2935 * S, T0 + 3246 * S};
    EXPECT_EQ(times(r), expected);
    ASSERT_EQ(r.size(), 4);
    EXPECT_EQ(r[0].name, "Deploy code 0");
    EXPECT_EQ(r[1].name, "YRA-6");
    EXPECT_EQ(r[2].name, "YRA-16");
    EXPECT_EQ(r[3].name, "Drop code 0");

    // The maps of that race as recaps: each marked with where it begins, the roundings live only
    CutMoments m;
    m.gunUtcMs = T0;
    m.start = NamedSpan{T0 - 60 * S, T0 + 60 * S, "Start"};
    m.events = {{T0 + 424 * S, T0 + 524 * S, "Deploy code 0"}, {T0 + 3146 * S, T0 + 3246 * S, "Drop code 0"}};
    m.roundings = PremiereCut::roundingSpans({{T0 + 976 * S, "YRA-6"}, {T0 + 2815 * S, "YRA-16"}}, {});
    m.finish = NamedSpan{T0 + 4380 * S, T0 + 4480 * S, "Finish"};
    std::vector<ManifestClip> clips{clip(-10, 80)};
    auto cut = PremiereCut::build(m, clips, 0,
                                  {T0 - 5 * MIN, T0 + 85 * MIN, 300, [](int64_t utc) { return double(utc - (T0 - 5 * MIN)) / 18000.0; }});
    std::vector<std::string> markers, roles;
    for (const auto &e: cut) {
        if (e.kind == CutEntry::RACE) markers.push_back(e.marker);
        roles.push_back(e.role + ":" + e.from + ">" + e.to);
    }
    std::vector<std::string> expectedMarkers{"> Start", "> Deploy code 0", "> YRA-6", "> YRA-16", "> Drop code 0"};
    EXPECT_EQ(markers, expectedMarkers);
    std::vector<std::string> expectedRoles{
        "prestart:>Start", "live:Start>Deploy code 0", "leg:Start>Deploy code 0",
        "live:Deploy code 0>YRA-6", "leg:Deploy code 0>YRA-6", "rounding:YRA-6>YRA-6",
        "live:YRA-6>YRA-16", "leg:YRA-6>YRA-16", "rounding:YRA-16>YRA-16",
        "live:YRA-16>Drop code 0", "leg:YRA-16>Drop code 0", "finish:Drop code 0>Finish",
        "final:Drop code 0>Finish", "after:Finish>"};
    EXPECT_EQ(roles, expectedRoles);
}

TEST(PremiereCutTest, RoundingsOnlyTheGpsSaw) {
    // YRA-6 is shown by a rounding chapter, YRA-16 only by the GPS; events don't count
    auto g = PremiereCut::gpsRoundings({{T0 + 16 * MIN, "YRA-6"}, {T0 + 47 * MIN, "YRA-16"}},
                                       {{T0 + 15 * MIN, T0 + 17 * MIN, "Round YRA-6"}});
    ASSERT_EQ(g.size(), 1);
    EXPECT_EQ(g[0].name, "YRA-16");
    EXPECT_EQ(g[0].fromUtcMs, T0 + 45 * MIN);
    EXPECT_EQ(g[0].toUtcMs, T0 + 49 * MIN);
    // Its leg ends where its span does
    auto r = PremiereCut::roundings({{T0 + 47 * MIN, "YRA-16"}}, {});
    EXPECT_EQ(r[0].utcMs, g[0].toUtcMs);
}

TEST(PremiereCutTest, GpsRoundingMarkedLikeAChapter) {
    // A rounding across two clips: one marker on each, named as chapters are, in time order
    std::vector<ManifestClip> clips{clip(0, 10), clip(10, 20)};
    clips[1].markers.push_back({"Tack", uint64_t(5 * MIN), uint64_t(6 * MIN), 0, "t", "", 1, 1});
    PremiereManifest::addMarker(clips, "YRA-16", int(3), "gps-rounding:YRA-16", "", T0 + 8 * MIN, T0 + 12 * MIN);
    ASSERT_EQ(clips[0].markers.size(), 1);
    EXPECT_EQ(clips[0].markers[0].name, "YRA-16 (1/2)");
    EXPECT_EQ(clips[0].markers[0].inMs, uint64_t(8 * MIN));
    EXPECT_EQ(clips[0].markers[0].outMs, uint64_t(10 * MIN));
    EXPECT_EQ(clips[0].markers[0].type, 3);
    ASSERT_EQ(clips[1].markers.size(), 2);
    EXPECT_EQ(clips[1].markers[0].name, "YRA-16 (2/2)");
    EXPECT_EQ(clips[1].markers[0].outMs, uint64_t(2 * MIN));
    EXPECT_EQ(clips[1].markers[1].name, "Tack");
}

TEST(PremiereCutTest, ShortGapBetweenClipsNotWarned) {
    // The camera's next file starts 1 s after the last ends: a chapter across it is not warned about
    std::vector<ManifestClip> clips{clip(0, 10), clip(10, 20)};
    clips[1].startUtcMs += 1000;
    clips[1].durationMs -= 1000;
    std::vector<std::string> warnings;
    PremiereManifest::addMarker(clips, "YRA-6", 3, "u", "", T0 + 9 * MIN, T0 + 11 * MIN, &warnings);
    EXPECT_TRUE(warnings.empty());
    EXPECT_EQ(clips[0].markers.size(), 1);
    EXPECT_EQ(clips[1].markers.size(), 1);
    // A long gap, or a chapter running past the last clip, still is
    clips[1].startUtcMs += 10000;
    clips[1].durationMs -= 10000;
    PremiereManifest::addMarker(clips, "YRA-6", 3, "u", "", T0 + 9 * MIN, T0 + 11 * MIN, &warnings);
    EXPECT_EQ(warnings.size(), 1);
    PremiereManifest::addMarker(clips, "Finish", 0, "u", "", T0 + 19 * MIN, T0 + 21 * MIN, &warnings);
    EXPECT_EQ(warnings.size(), 2);
}

TEST(PremiereCutTest, EndsAMomentApartAreOne) {
    auto r = PremiereCut::roundings({{T0 + 16 * MIN, "YRA-6"}}, {}, {{T0 + 15 * MIN, T0 + 18 * MIN, "Hoist"}});
    // The pass ends its rounding 2 min after it, at 18 min, where the event ends too
    ASSERT_EQ(r.size(), 1);
    EXPECT_EQ(r[0].name, "Hoist + YRA-6");
}

TEST(PremiereCutTest, EventAtTheMarkKeepsTheRounding) {
    // A sail change while rounding: the event and the rounding both end a leg
    auto r = PremiereCut::roundings(at({T0 + 16 * MIN}), {}, {{T0 + 15 * MIN, T0 + 17 * MIN}});
    std::vector<int64_t> expected{T0 + 17 * MIN, T0 + 18 * MIN};
    EXPECT_EQ(times(r), expected);
}

static CutMoments moments(std::vector<NamedSpan> events = {}, std::vector<NamedSpan> roundings = {}) {
    CutMoments m;
    m.gunUtcMs = T0;
    m.events = std::move(events);
    m.roundings = std::move(roundings);
    return m;
}

static NamedSpan span(int64_t fromMin, int64_t toMin, const std::string &name = "") {
    return {T0 + fromMin * MIN, T0 + toMin * MIN, name};
}

static CutEntry role(CutEntry e, const std::string &r) {
    e.role = r;
    return e;
}

static void expectRoles(const std::vector<CutEntry> &cut, const std::vector<CutEntry> &expected) {
    ASSERT_EQ(cut.size(), expected.size());
    for (size_t i = 0; i < cut.size(); i++) EXPECT_EQ(cut[i].role, expected[i].role) << "piece " << i;
}

TEST(PremiereCutTest, MapsAreRecapsAfterTheLiveCoverage) {
    // Clips -10..0, 0..10 and 10..20 min. Start chapter -2..1, an event at 3..4, a rounding 6..8, an event at
    // 12..13, the Finish chapter 16..17.
    std::vector<ManifestClip> clips{clip(-10, 0), clip(0, 10), clip(10, 20)};
    auto m = moments({span(3, 4, "E1"), span(12, 13, "E2")}, {span(6, 8, "M")});
    m.start = span(-2, 1, "Start");
    m.finish = span(16, 17, "Finish");
    auto cut = PremiereCut::build(m, clips, 0, raceClip());
    auto sec = raceClip().secAt;
    std::vector<CutEntry> expected{
        role(camera(0, 0, 8), "prestart"),
        role(camera(0, 8, 10), "live"), role(camera(1, 0, 3), "live"),
        role(race(sec(T0), sec(T0 + 3 * MIN)), "leg"),                  // From the gun to the event
        role(camera(1, 3, 6), "live"),
        role(race(sec(T0 + 3 * MIN), sec(T0 + 6 * MIN)), "leg"),        // To where the rounding begins
        role(camera(1, 6, 8), "rounding"),                              // Live only
        role(camera(1, 8, 10), "live"), role(camera(2, 0, 2), "live"),
        role(race(sec(T0 + 8 * MIN), sec(T0 + 12 * MIN)), "leg"),       // From where the rounding ends
        role(camera(2, 2, 7), "finish"),
        role(race(sec(T0 + 12 * MIN), 180), "final"),                   // To the end of the race animation
        role(camera(2, 7, 10), "after")};
    expectCut(cut, expected);
    expectRoles(cut, expected);
    expectClipsWhole(cut, clips);
    EXPECT_EQ(cut[3].fromUtcMs, T0);
    EXPECT_EQ(cut[3].toUtcMs, T0 + 3 * MIN);
    EXPECT_EQ(cut[11].toUtcMs, -1);
}

TEST(PremiereCutTest, WithoutStartAndFinishChapters) {
    // No prestart cut, and the final map after the last clip
    std::vector<ManifestClip> clips{clip(-5, 10)};
    auto cut = PremiereCut::build(moments({span(4, 5, "E")}), clips, 0, raceClip());
    auto sec = raceClip().secAt;
    std::vector<CutEntry> expected{role(camera(0, 0, 9), "live"), role(race(sec(T0), sec(T0 + 4 * MIN)), "leg"),
                                   role(camera(0, 9, 15), "live"), role(race(sec(T0 + 4 * MIN), 180), "final")};
    expectCut(cut, expected);
    expectRoles(cut, expected);
}

TEST(PremiereCutTest, CameraTimeIsShiftedByTheOffset) {
    // The camera clock is 30 s behind: instrument UTC - 30 s
    std::vector<ManifestClip> clips{clip(0, 10)};
    auto cut = PremiereCut::build(moments({span(5, 6)}), clips, 30000, raceClip());
    ASSERT_EQ(cut.size(), 4);
    EXPECT_EQ(cut[0].outMs, uint64_t(5 * MIN - 30000));
    EXPECT_EQ(cut[1].kind, CutEntry::RACE);
    expectClipsWhole(cut, clips);
}

TEST(PremiereCutTest, CutInAGapBetweenClips) {
    // Clips 0..10 and 15..25 min, an event at 12: its map goes before the second clip
    std::vector<ManifestClip> clips{clip(0, 10), clip(15, 25)};
    auto cut = PremiereCut::build(moments({span(12, 13)}), clips, 0, raceClip());
    auto sec = raceClip().secAt;
    expectCut(cut, {camera(0, 0, 10), race(sec(T0), sec(T0 + 12 * MIN)), camera(1, 0, 10),
                    race(sec(T0 + 12 * MIN), 180)});
    expectClipsWhole(cut, clips);
}

TEST(PremiereCutTest, MomentsOutsideTheRace) {
    std::vector<ManifestClip> clips{clip(0, 10)};
    std::vector<std::string> warnings;
    // An event before the gun and a rounding after the race animation: one map from the gun to the end
    auto cut = PremiereCut::build(moments({span(-3, -2, "Early")}, {span(30, 32, "Late")}), clips, 0, raceClip(),
                                  &warnings);
    EXPECT_EQ(warnings.size(), 2);
    expectCut(cut, {camera(0, 0, 10), race(raceClip().secAt(T0), 180)});
}

TEST(PremiereCutTest, WrittenInTheManifest) {
    fs::path dir = fs::temp_directory_path() / ("sailvue-cut-test-" + std::to_string(::getpid()));
    std::vector<ManifestClip> clips{clip(0, 10)};
    auto cut = PremiereCut::build(moments({span(5, 6, "Hoist")}), clips, 0, raceClip());
    auto jsonFile = dir / "RACE.sailvue-premiere.json";
    PremiereManifest::write(clips, jsonFile, "/p/project.json", dir, std::nullopt, "/p/35-RACE/race.mov", cut);
    QFile f(QString::fromStdString(jsonFile.string()));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    auto root = QJsonDocument::fromJson(f.readAll()).object();
    EXPECT_EQ(root["version"].toInt(), 2);
    auto jCut = root["cut"].toArray();
    ASSERT_EQ(jCut.size(), int(cut.size()));
    auto first = jCut[0].toObject()["camera"].toObject();
    EXPECT_EQ(first["clip"].toInt(), 0);
    EXPECT_EQ(first["inMs"].toInteger(), 0);
    EXPECT_EQ(first["outMs"].toInteger(), 5 * MIN);
    EXPECT_EQ(first["role"].toString(), "live");
    EXPECT_EQ(first["to"].toString(), "Hoist");
    auto second = jCut[1].toObject()["race"].toObject();
    EXPECT_DOUBLE_EQ(second["inSec"].toDouble(), cut[1].inSec);
    EXPECT_DOUBLE_EQ(second["outSec"].toDouble(), cut[1].outSec);
    EXPECT_EQ(second["marker"].toString(), "> Start");
    EXPECT_EQ(second["role"].toString(), "leg");
    EXPECT_EQ(second["from"].toString(), "Start");
    EXPECT_EQ(second["to"].toString(), "Hoist");
    EXPECT_EQ(second["fromUtcMs"].toInteger(), T0);
    EXPECT_EQ(second["toUtcMs"].toInteger(), T0 + 5 * MIN);
    auto last = jCut[3].toObject()["race"].toObject();
    EXPECT_EQ(last["role"].toString(), "final");
    EXPECT_FALSE(last.contains("toUtcMs"));
    f.close();

    // No cut: none written
    PremiereManifest::write(clips, jsonFile, "/p/project.json", dir);
    QFile g(QString::fromStdString(jsonFile.string()));
    ASSERT_TRUE(g.open(QIODevice::ReadOnly));
    EXPECT_FALSE(QJsonDocument::fromJson(g.readAll()).object().contains("cut"));
    fs::remove_all(dir);
}
