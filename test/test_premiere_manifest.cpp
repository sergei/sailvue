#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "adobe_premiere/PremiereManifest.h"
#include "adobe_premiere/PremiereTemplate.h"
#include <zlib.h>

namespace fs = std::filesystem;

// Instrument epochs every second; idx == seconds since T0
static const uint64_t T0 = 1765655400000ULL;

class PremiereManifestTest : public ::testing::Test {
protected:
    fs::path m_dir;
    std::vector<InstrumentInput> m_instr;
    std::list<CameraClipInfo *> m_clips;
    std::list<Chapter *> m_chapters;

    void SetUp() override {
        m_dir = fs::temp_directory_path() / ("sailvue-manifest-test-" + std::to_string(::getpid()));
        fs::remove_all(m_dir);
        fs::create_directories(m_dir / "50-INSTR-OVERLAYS");
        fs::create_directories(m_dir / "40-PILOTS");
        for (int i = 0; i < 1000; i++) {
            InstrumentInput ii;
            ii.utc = UtcTime::fromUnixTimeMs(T0 + uint64_t(i) * 1000);
            m_instr.push_back(ii);
        }
    }

    void TearDown() override {
        for (auto c: m_clips) delete c;
        for (auto c: m_chapters) delete c;
        fs::remove_all(m_dir);
    }

    static void touch(const fs::path &p) { std::ofstream(p) << "x"; }

    // Clip covering [startSec, endSec) after T0; creates the clip file and optionally overlay/pilot
    void addClip(const std::string &name, uint64_t startSec, uint64_t endSec, bool withOverlay = true, bool withPilot = true) {
        touch(m_dir / name);
        if (withOverlay) touch(PremiereManifest::overlayPath(m_dir, name));
        if (withPilot) touch(PremiereManifest::pilotPath(m_dir, name));
        m_clips.push_back(new CameraClipInfo(name, T0 + startSec * 1000, T0 + endSec * 1000, nullptr, 5760, 2880));
    }

    Chapter *addChapter(const std::string &name, uint64_t startIdx, uint64_t endIdx) {
        auto *ch = new Chapter(startIdx, endIdx);
        ch->SetName(name);
        m_chapters.push_back(ch);
        return ch;
    }
};

TEST_F(PremiereManifestTest, ClipsSortedAndMissingSkipped) {
    addClip("VID_B_00_002.insv", 200, 300);
    addClip("VID_A_00_001.insv", 0, 100, false, true);
    m_clips.push_back(new CameraClipInfo("missing.insv", T0, T0 + 1000, nullptr, 1, 1));

    std::vector<std::string> warnings;
    auto clips = PremiereManifest::build(m_chapters, m_instr, m_clips, m_dir, 0, &warnings);

    ASSERT_EQ(clips.size(), 2u);
    EXPECT_EQ(fs::path(clips[0].path).filename(), "VID_A_00_001.insv");
    EXPECT_EQ(clips[0].durationMs, 100000u);
    EXPECT_FALSE(clips[0].overlay.has_value());
    EXPECT_TRUE(clips[0].pilot.has_value());
    EXPECT_EQ(fs::path(clips[1].path).filename(), "VID_B_00_002.insv");
    EXPECT_TRUE(clips[1].overlay.has_value());
    auto has = [&warnings](const std::string &text) {
        return std::any_of(warnings.begin(), warnings.end(), [&](const auto &w) { return w.find(text) != std::string::npos; });
    };
    EXPECT_TRUE(has("missing.insv"));
    EXPECT_TRUE(has("No overlay for"));

    // The plan of a narration comes before the overlays are made
    warnings.clear();
    PremiereManifest::build(m_chapters, m_instr, m_clips, m_dir, 0, &warnings, false);
    EXPECT_TRUE(has("missing.insv"));
    EXPECT_FALSE(has("No overlay for"));
    EXPECT_FALSE(has("No pilot clip for"));
}

TEST_F(PremiereManifestTest, ChapterInsideOneClipKeepsNameAndMs) {
    addClip("c1.insv", 10, 110);
    auto *ch = addChapter("Start", 20, 50);
    ch->setChapterType(ChapterTypes::START);

    auto clips = PremiereManifest::build(m_chapters, m_instr, m_clips, m_dir, 250);  // camera 250 ms behind

    ASSERT_EQ(clips[0].markers.size(), 1u);
    const auto &m = clips[0].markers[0];
    EXPECT_EQ(m.name, "Start");
    EXPECT_EQ(m.inMs, 10000u - 250u);   // ms precision, offset applied
    EXPECT_EQ(m.outMs, 40000u - 250u);
    EXPECT_EQ(m.type, int(ChapterTypes::START));
    EXPECT_EQ(m.uuid, ch->getUuid().toStdString());
    EXPECT_EQ(m.part, 1);
    EXPECT_EQ(m.parts, 1);
}

TEST_F(PremiereManifestTest, ChapterSpanningClipsIsSplitAndGapDropped) {
    addClip("c1.insv", 0, 100);
    addClip("c2.insv", 120, 300);   // 20 s gap between clips
    auto *ch = addChapter("Upwind 1", 80, 150);

    std::vector<std::string> warnings;
    auto clips = PremiereManifest::build(m_chapters, m_instr, m_clips, m_dir, 0, &warnings);

    ASSERT_EQ(clips[0].markers.size(), 1u);
    ASSERT_EQ(clips[1].markers.size(), 1u);
    const auto &a = clips[0].markers[0];
    const auto &b = clips[1].markers[0];
    EXPECT_EQ(a.name, "Upwind 1 (1/2)");
    EXPECT_EQ(a.inMs, 80000u);
    EXPECT_EQ(a.outMs, 100000u);
    EXPECT_EQ(b.name, "Upwind 1 (2/2)");
    EXPECT_EQ(b.inMs, 0u);
    EXPECT_EQ(b.outMs, 30000u);
    EXPECT_EQ(a.uuid, b.uuid);
    EXPECT_EQ(a.uuid, ch->getUuid().toStdString());
    EXPECT_EQ(b.part, 2);
    EXPECT_EQ(b.parts, 2);
    EXPECT_FALSE(warnings.empty());  // gap part dropped
}

TEST_F(PremiereManifestTest, ChapterOutsideClipsSkipped) {
    addClip("c1.insv", 0, 100);
    addChapter("Later", 500, 600);
    auto clips = PremiereManifest::build(m_chapters, m_instr, m_clips, m_dir, 0);
    EXPECT_TRUE(clips[0].markers.empty());
}

TEST_F(PremiereManifestTest, WriteJson) {
    addClip("c1.insv", 0, 100, false, true);
    addChapter("Mark", 10, 20);
    auto clips = PremiereManifest::build(m_chapters, m_instr, m_clips, m_dir, 0);
    auto jsonFile = PremiereManifest::manifestPathFor(m_dir / "RACE.prproj");
    EXPECT_EQ(jsonFile.filename(), "RACE.sailvue-premiere.json");
    PremiereManifest::write(clips, jsonFile, "/p/project.json", m_dir);

    QFile f(QString::fromStdString(jsonFile.string()));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    auto root = QJsonDocument::fromJson(f.readAll()).object();
    EXPECT_EQ(root["version"].toInt(), 2);
    EXPECT_FALSE(root.contains("cut"));
    EXPECT_EQ(root["sailvueProject"].toString(), "/p/project.json");
    auto jc = root["clips"].toArray()[0].toObject();
    EXPECT_TRUE(jc["overlay"].isNull());
    EXPECT_TRUE(jc["pilot"].isString());
    EXPECT_EQ(jc["durationMs"].toInteger(), 100000);
    auto jm = jc["markers"].toArray()[0].toObject();
    EXPECT_EQ(jm["name"].toString(), "Mark");
    EXPECT_EQ(jm["inMs"].toInteger(), 10000);
    EXPECT_EQ(jm["parts"].toInt(), 1);
    EXPECT_TRUE(root["route"].isNull());
    EXPECT_TRUE(root["race"].isNull());
}

TEST_F(PremiereManifestTest, WriteRouteAndRaceClips) {
    addClip("c1.insv", 0, 100);
    auto clips = PremiereManifest::build(m_chapters, m_instr, m_clips, m_dir, 0);
    auto jsonFile = PremiereManifest::manifestPathFor(m_dir / "RACE2.prproj");
    PremiereManifest::write(clips, jsonFile, "/p/project.json", m_dir, "/p/30-ROUTE/route.mov", "/p/35-RACE/race.mov");
    QFile f(QString::fromStdString(jsonFile.string()));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    auto root = QJsonDocument::fromJson(f.readAll()).object();
    EXPECT_EQ(root["route"].toString(), "/p/30-ROUTE/route.mov");
    EXPECT_EQ(root["race"].toString(), "/p/35-RACE/race.mov");
}

// The objects and references of a Premiere project that matter, as SAILVUE-V3 has them
TEST_F(PremiereManifestTest, IntroOfTheTemplate) {
    auto sequence = [](const std::string &name, int video) {
        return "<Sequence ObjectUID=\"s" + name + "\"><Node><Properties><Name>x</Name></Properties></Node><TrackGroups>"
               "<TrackGroup Index=\"0\"><Second ObjectRef=\"" + std::to_string(video) + "\"/></TrackGroup>"
               "<TrackGroup Index=\"1\"><Second ObjectRef=\"9\"/></TrackGroup></TrackGroups><Name>" + name + "</Name></Sequence>";
    };
    auto group = [](int id, const std::string &tracks) {
        return "<VideoTrackGroup ObjectID=\"" + std::to_string(id) + "\"><TrackGroup><Tracks>" + tracks + "</Tracks></TrackGroup></VideoTrackGroup>";
    };
    auto track = [](const std::string &uid, const std::string &items) {
        return "<VideoClipTrack ObjectUID=\"" + uid + "\"><ClipTrack><Track><ID>1</ID></Track><ClipItems><TrackItems>" + items +
               "</TrackItems></ClipItems></ClipTrack></VideoClipTrack>";
    };
    auto clip = [](const std::string &type, int id, const std::string &end) {
        return "<" + type + " ObjectID=\"" + std::to_string(id) + "\"><ClipTrackItem><TrackItem><End>" + end +
               "</End></TrackItem><SubClip ObjectRef=\"1\"/></ClipTrackItem></" + type + ">";
    };
    auto write = [this](const std::string &xml) {
        const fs::path file = m_dir / "template.prproj";
        gzFile gz = gzopen(file.string().c_str(), "wb");
        gzwrite(gz, xml.data(), unsigned(xml.size()));
        gzclose(gz);
        return file;
    };
    const std::string head = "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n<PremiereData Version=\"3\"><Project ObjectRef=\"1\"/>";
    const std::string objects = group(2, "<Track Index=\"0\" ObjectURef=\"a\"/><Track Index=\"1\" ObjectURef=\"b\"/>")
            + group(3, "<Track Index=\"0\" ObjectURef=\"c\"/>")
            + track("a", "<TrackItem Index=\"0\" ObjectRef=\"20\"/><TrackItem Index=\"1\" ObjectRef=\"21\"/>")
            + track("b", "") + track("c", "<TrackItem Index=\"0\" ObjectRef=\"22\"/>")
            + clip("VideoClipTrackItem", 20, "2150700552000") + clip("VideoClipTrackItem", 21, "1000")
            + clip("VideoClipTrackItem", 22, "254016000000000") + clip("AudioClipTrackItem", 23, "254016000000000");

    const auto intro = PremiereTemplate::introSec(write(head + sequence("02-OTHER", 3) + sequence("01-FIRST-CUT", 2) + objects + "</PremiereData>"));
    ASSERT_TRUE(intro.has_value());
    EXPECT_NEAR(*intro, 8.467, 0.001);
    EXPECT_EQ(PremiereTemplate::introSec(write(head + sequence("01-FIRST-CUT", 4) + group(4, "") + "</PremiereData>")), 0.);
    EXPECT_FALSE(PremiereTemplate::introSec(write(head + sequence("02-OTHER", 3) + objects + "</PremiereData>")).has_value());
    EXPECT_FALSE(PremiereTemplate::introSec(write(head + sequence("01-FIRST-CUT", 2))).has_value());   // Cut short
    EXPECT_FALSE(PremiereTemplate::introSec(m_dir / "none.prproj").has_value());
}
