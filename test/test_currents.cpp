#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <gtest/gtest.h>
#include <QDateTime>
#include <QImage>
#include <QPainter>
#include <QTimeZone>
#include "navcomputer/CurrentField.h"
#include "navcomputer/CurrentStyle.h"
#include "navcomputer/GpxRoute.h"
#include "navcomputer/RaceTracksSettings.h"
#include "movie/CurrentParticles.h"
#include "movie/CurrentSource.h"
#include "movie/MapSource.h"

namespace fs = std::filesystem;

// The first two hours (four steps of 30 min, u and v) of a Tidetech San Francisco forecast, full grid.
// Fetch it again with SAILVUE_FETCH_CURRENTS=1: that needs the API key in ../keys/tidetech-key.txt.
static const char *const CURRENTS_FIXTURE = "data/currents/san-francisco-currents.grb";
static const char *const KEY_FILE = "../keys/tidetech-key.txt";

static std::string readFile(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static int64_t utc(int y, int mo, int d, int h, int mi) {
    return QDateTime(QDate(y, mo, d), QTime(h, mi), QTimeZone::UTC).toMSecsSinceEpoch();
}

// Writes the fixture from a fresh download, when asked to
TEST(CurrentsFixture, FetchAgain) {
    if (std::getenv("SAILVUE_FETCH_CURRENTS") == nullptr) GTEST_SKIP() << "SAILVUE_FETCH_CURRENTS not set";
    std::string key = readFile(KEY_FILE);
    key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
    ASSERT_FALSE(key.empty()) << "No key in " << KEY_FILE;
    fs::path cache = fs::temp_directory_path() / "sailvue_test_currents_fetch";
    fs::remove_all(cache);
    CurrentSource source(cache, key);
    std::string error;
    std::string dataset = source.datasetFor(37.81, -122.45, error);
    ASSERT_EQ(dataset, "san-francisco-currents") << error;
    ASSERT_TRUE(source.download(dataset, {}, error)) << error;

    // The first day's first eight messages
    std::vector<fs::path> days;
    for (const auto &e: fs::directory_iterator(source.datasetDir(dataset))) {
        if (e.path().extension() == ".grb") days.push_back(e.path());
    }
    ASSERT_FALSE(days.empty());
    std::sort(days.begin(), days.end());
    std::string bytes = readFile(days.front());
    std::vector<Grib1Message> messages;
    ASSERT_TRUE(Grib1::parse(bytes, messages, error, false)) << error;
    ASSERT_GE(messages.size(), 8);
    std::ofstream(CURRENTS_FIXTURE, std::ios::binary) << bytes.substr(0, messages[7].offset + messages[7].length);
}

TEST(Grib1Test, ReadsTidetechCurrents) {
    std::vector<Grib1Message> messages;
    std::string error;
    ASSERT_TRUE(Grib1::read(CURRENTS_FIXTURE, messages, error)) << error;
    ASSERT_EQ(messages.size(), 8);
    for (size_t i = 0; i < messages.size(); i++) {
        const auto &m = messages[i];
        EXPECT_EQ(m.param, i % 2 == 0 ? 49 : 50);
        EXPECT_EQ(m.ni, 441);
        EXPECT_EQ(m.nj, 501);
        EXPECT_DOUBLE_EQ(m.lat1, 38.16);
        EXPECT_DOUBLE_EQ(m.lon1, -122.6);
        EXPECT_DOUBLE_EQ(m.lat2, 37.66);
        EXPECT_DOUBLE_EQ(m.lon2, -122.16);
        EXPECT_NEAR(m.di, 0.001, 1e-12);
        EXPECT_TRUE(m.northToSouth);
        // Steps of 30 min from midnight UTC
        EXPECT_EQ(m.validUtcMs - messages[0].validUtcMs, int64_t(i / 2) * 1800000);
        EXPECT_EQ(messages[0].validUtcMs % (24 * 3600000LL), 0);

        // Water only where the bitmap says so, and tidal speeds
        size_t water = 0;
        float maxAbs = 0;
        for (float v: m.values) {
            if (std::isnan(v)) continue;
            water++;
            maxAbs = std::max(maxAbs, std::abs(v));
        }
        EXPECT_GT(water, 80000);
        EXPECT_LT(water, m.values.size() / 2);
        EXPECT_GT(maxAbs, 0.2);
        EXPECT_LT(maxAbs, 4);
    }
}

TEST(Grib1Test, HeadersOnly) {
    std::vector<Grib1Message> messages;
    std::string error;
    ASSERT_TRUE(Grib1::read(CURRENTS_FIXTURE, messages, error, false)) << error;
    ASSERT_EQ(messages.size(), 8);
    EXPECT_TRUE(messages[0].values.empty());
    EXPECT_EQ(messages[1].offset, messages[0].length);
}

TEST(Grib1Test, RejectsWhatItCannotRead) {
    std::vector<Grib1Message> messages;
    std::string error;
    EXPECT_FALSE(Grib1::parse("not a grib file", messages, error));
    // GRIB2
    std::string g2 = "GRIB";
    g2 += std::string("\0\0\x02", 3);
    g2 += std::string(12, '\0');
    EXPECT_FALSE(Grib1::parse(g2, messages, error));
    // Truncated
    std::string bytes = readFile(CURRENTS_FIXTURE);
    messages.clear();
    EXPECT_FALSE(Grib1::parse(bytes.substr(0, 1000), messages, error));
}

// A 3 x 3 grid at 37.80..37.82 N, 122.46..122.44 W: u = column, v = row (m/s)
static void addTestStep(CurrentField &f, int64_t t, float scale, bool landCorner = false) {
    std::vector<float> u, v;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            u.push_back(float(c) * scale);
            v.push_back(float(r) * scale);
        }
    }
    if (landCorner) u[8] = v[8] = NAN;
    f.addStep(t, 37.80, -122.46, 0.01, 0.01, 3, 3, u, v);
}

TEST(CurrentFieldTest, InterpolatesInSpaceAndTime) {
    CurrentField f;
    const int64_t t0 = utc(2026, 12, 13, 20, 0);
    addTestStep(f, t0, 1);
    addTestStep(f, t0 + 1800000, 2);
    auto a = f.at(37.805, -122.455, t0);
    ASSERT_TRUE(a.valid);
    EXPECT_NEAR(a.east, 0.5, 1e-6);
    EXPECT_NEAR(a.north, 0.5, 1e-6);
    // Half way to the next step: speeds half way between
    auto b = f.at(37.815, -122.445, t0 + 900000);
    ASSERT_TRUE(b.valid);
    EXPECT_NEAR(b.east, 1.5 * 1.5, 1e-6);
    EXPECT_NEAR(b.north, 1.5 * 1.5, 1e-6);
    // On a node
    auto c = f.at(37.82, -122.44, t0 + 1800000);
    ASSERT_TRUE(c.valid);
    EXPECT_NEAR(c.east, 4, 1e-6);

    // Outside the grid, or long before and after
    EXPECT_FALSE(f.at(37.83, -122.45, t0).valid);
    EXPECT_FALSE(f.at(37.81, -122.47, t0).valid);
    EXPECT_TRUE(f.at(37.81, -122.45, t0 - 1800000).valid);
    EXPECT_FALSE(f.at(37.81, -122.45, t0 - 2 * 3600000).valid);
    EXPECT_FALSE(f.at(37.81, -122.45, t0 + 3 * 3600000).valid);

    EXPECT_TRUE(f.covers(t0, t0 + 1800000));
    EXPECT_FALSE(f.covers(t0 - 60000, t0 + 1800000));
    EXPECT_FALSE(f.covers(t0, t0 + 1800000 + 60000));
}

TEST(CurrentFieldTest, LandIsInvalid) {
    CurrentField f;
    const int64_t t0 = utc(2026, 12, 13, 20, 0);
    addTestStep(f, t0, 1, true);
    EXPECT_FALSE(f.at(37.815, -122.445, t0).valid);   // The cell with the land corner
    EXPECT_TRUE(f.at(37.805, -122.455, t0).valid);
}

TEST(CurrentFieldTest, CutsTheGribToTheArea) {
    std::vector<Grib1Message> messages;
    std::string error;
    ASSERT_TRUE(Grib1::read(CURRENTS_FIXTURE, messages, error)) << error;
    const int64_t t0 = messages[0].validUtcMs;

    CurrentField f;
    // Around the Golden Gate and the city front, from the second step to the third
    f.add(messages, 37.78, 37.84, -122.52, -122.40, t0 + 2000000, t0 + 3000000);
    ASSERT_EQ(f.stepCount(), 2);
    EXPECT_EQ(f.firstUtcMs(), t0 + 1800000);
    EXPECT_EQ(f.lastUtcMs(), t0 + 3600000);

    // A grid node under the Golden Gate Bridge: the value of the message
    const double lat = 37.820, lon = -122.478;
    int col = int(std::lround((lon - messages[0].lon1) / messages[0].di));
    int row = int(std::lround((messages[0].lat1 - lat) / messages[0].dj));
    float u = messages[2].values[size_t(row) * 441 + col], v = messages[3].values[size_t(row) * 441 + col];
    ASSERT_FALSE(std::isnan(u));
    auto c = f.at(lat, lon, t0 + 1800000);
    ASSERT_TRUE(c.valid);
    EXPECT_NEAR(c.east, u, 1e-5);
    EXPECT_NEAR(c.north, v, 1e-5);

    // Ashore in the Presidio, and outside the area cut
    EXPECT_FALSE(f.at(37.795, -122.460, t0 + 1800000).valid);
    EXPECT_FALSE(f.at(37.90, -122.45, t0 + 1800000).valid);
}

TEST(CurrentSourceTest, KeepsDownloadsByDay) {
    fs::path cache = fs::temp_directory_path() / "sailvue_test_currents_cache";
    fs::remove_all(cache);
    CurrentSource source(cache, "");
    std::string error;
    ASSERT_TRUE(source.store("sf", readFile(CURRENTS_FIXTURE), error)) << error;

    std::vector<Grib1Message> messages;
    ASSERT_TRUE(Grib1::read(CURRENTS_FIXTURE, messages, error, false));
    const int64_t t0 = messages[0].validUtcMs;
    std::string day = QDateTime::fromMSecsSinceEpoch(t0, QTimeZone::UTC).date().toString(Qt::ISODate).toStdString();
    EXPECT_TRUE(fs::exists(cache / "sf" / (day + ".grb")));
    EXPECT_EQ(fs::file_size(cache / "sf" / (day + ".grb")), fs::file_size(CURRENTS_FIXTURE));

    GeoBounds area{37.78, 37.84, -122.52, -122.40};
    auto field = source.load("sf", area, t0 + 600000, t0 + 4000000);
    ASSERT_TRUE(field);
    EXPECT_EQ(field->stepCount(), 4);
    EXPECT_TRUE(field->covers(t0 + 600000, t0 + 4000000));
    // Another day: nothing
    EXPECT_TRUE(source.load("sf", area, t0 - 3 * 86400000LL, t0 - 2 * 86400000LL)->empty());
}

TEST(CurrentSourceTest, ArchivePicksTheNewestForecastBeforeTheClip) {
    fs::path archive = fs::temp_directory_path() / "sailvue_test_currents_archive";
    fs::remove_all(archive);
    fs::create_directories(archive);
    std::string bytes = readFile(CURRENTS_FIXTURE);
    std::vector<Grib1Message> messages;
    std::string error;
    ASSERT_TRUE(Grib1::parse(bytes, messages, error, false));
    const int64_t t0 = messages[0].validUtcMs;
    std::string day = QDateTime::fromMSecsSinceEpoch(t0, QTimeZone::UTC).date().toString(Qt::ISODate).toStdString();
    std::string after = QDateTime::fromMSecsSinceEpoch(t0 + 86400000, QTimeZone::UTC).date().toString(Qt::ISODate).toStdString();
    // The forecast of the day, one issued the day after and cut off in its fifth message by an interrupted
    // download, and other files
    std::ofstream(archive / ("sf-" + day + "-11.grb"), std::ios::binary) << bytes;
    std::ofstream(archive / ("sf-" + after + "-11.grb"), std::ios::binary) << bytes.substr(0, bytes.size() / 2 + 1000);
    std::ofstream(archive / ("other-" + day + "-11.grb"), std::ios::binary) << "junk";
    std::ofstream(archive / ".DS_Store") << "junk";

    CurrentSource source(fs::temp_directory_path() / "sailvue_test_currents_none", "", archive);
    GeoBounds area{37.78, 37.84, -122.52, -122.40};
    auto field = source.loadFromArchive("sf", area, t0 + 600000, t0 + 4000000);
    EXPECT_EQ(field->stepCount(), 4);
    EXPECT_TRUE(field->covers(t0 + 600000, t0 + 4000000));
    // Issued after the clip: not used
    EXPECT_TRUE(source.loadFromArchive("sf", area, t0 - 86400000 + 600000, t0 - 86400000 + 4000000)->empty());

    // A truncated forecast gives the messages before the cut
    messages.clear();
    EXPECT_TRUE(Grib1::read(archive / ("sf-" + after + "-11.grb"), messages, error));
    EXPECT_EQ(messages.size(), 4);
    EXPECT_EQ(error, "Truncated GRIB message");
}

TEST(CurrentStyleTest, Json) {
    CurrentStyle s;
    s.show = false;
    s.color = "#80FFEE00";
    s.density = 2.5;
    s.speed = 0.5;
    EXPECT_EQ(CurrentStyle::fromJson(s.toJson()), s);
    // Saved before the currents: shown, as in a new project
    EXPECT_TRUE(CurrentStyle::fromJson({}).show);
    EXPECT_EQ(CurrentStyle::fromJson({}), CurrentStyle());

    RaceTracksSettings rt;
    rt.currents = s;
    EXPECT_EQ(RaceTracksSettings::fromJson(rt.toJson()).currents, s);
    QJsonObject old = rt.toJson();
    old.remove("currents");
    EXPECT_EQ(RaceTracksSettings::fromJson(old).currents, CurrentStyle());

    GpxRoute gpx{"R", {{"A", 37.81, -122.45}, {"B", 37.82, -122.44}}};
    SailedRoute route(gpx, gpx.points[0]);
    route.animation().currents = s;
    EXPECT_EQ(SailedRoute::fromJson(route.toJson()).animation().currents, s);
}

// Particles over the Golden Gate in a fixed view
class CurrentParticlesTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::vector<Grib1Message> messages;
        std::string error;
        ASSERT_TRUE(Grib1::read(CURRENTS_FIXTURE, messages, error)) << error;
        m_t0 = messages[0].validUtcMs;
        auto f = std::make_shared<CurrentField>();
        f->add(messages, 37.76, 37.86, -122.55, -122.38, m_t0, m_t0 + 5400000);
        m_field = f;
        // 320 x 180 output over the area
        QPointF c = WebMercator::toWorld(37.81, -122.465, 0);
        double scale = 320 / (WebMercator::lonToX(-122.40, 0) - WebMercator::lonToX(-122.53, 0));
        m_view.translate(160, 90);
        m_view.scale(scale, scale);
        m_view.translate(-c.x(), -c.y());
        m_style.show = true;
        m_style.color = "#FFFFFFFF";
    }

    CurrentParticles make() {
        return {m_field, m_style, 320, 180, 10, [this](int idx) {
            return CurrentParticles::View{m_view, m_t0 + int64_t(idx) * 60000};
        }};
    }

    // As the clips draw them: on a premultiplied frame, straight into its pixels
    QImage drawn(CurrentParticles &p, int idx, QImage::Format format = QImage::Format_ARGB32_Premultiplied) {
        QImage img(320, 180, format);
        img.fill(Qt::black);
        QPainter painter(&img);
        p.draw(painter, idx);
        return img;
    }

    int64_t m_t0 = 0;
    std::shared_ptr<const CurrentField> m_field;
    QTransform m_view;
    CurrentStyle m_style;
};

static int litPixels(const QImage &img) {
    int n = 0;
    for (int y = 0; y < img.height(); y++) {
        for (int x = 0; x < img.width(); x++) {
            if (qRed(img.pixel(x, y)) > 30) n++;
        }
    }
    return n;
}

TEST_F(CurrentParticlesTest, SameFrameWhicheverWayItIsReached) {
    CurrentParticles a = make();
    QImage direct = drawn(a, 20);
    EXPECT_GT(litPixels(direct), 50);

    CurrentParticles b = make();
    drawn(b, 35);
    QImage back = drawn(b, 20);   // Going back starts again
    EXPECT_EQ(direct, back);

    CurrentParticles c = make();
    for (int i = 0; i < 20; i++) drawn(c, i);
    EXPECT_EQ(direct, drawn(c, 20));
}

TEST_F(CurrentParticlesTest, PreparedFramesDrawnInAnyOrderFromThreads) {
    CurrentParticles a = make();
    std::vector<QImage> inOrder;
    for (int i = 0; i < 12; i++) inOrder.push_back(drawn(a, i));

    CurrentParticles b = make();
    b.prepare(0, 12);
    std::vector<QImage> parallel(12);
    std::vector<std::thread> threads;
    for (int i = 11; i >= 0; i--) threads.emplace_back([&, i]() { parallel[i] = drawn(b, i); });
    for (auto &t: threads) t.join();
    for (int i = 0; i < 12; i++) EXPECT_EQ(parallel[i], inOrder[i]) << "frame " << i;
}

TEST_F(CurrentParticlesTest, DrawsThroughQPainterOnOtherImages) {
    CurrentParticles a = make();
    QImage straight = drawn(a, 20, QImage::Format_ARGB32);
    CurrentParticles b = make();
    QImage premultiplied = drawn(b, 20);
    // The same particles, drawn by QPainter instead: about as many pixels lit
    EXPECT_NEAR(double(litPixels(straight)), double(litPixels(premultiplied)), 0.5 * litPixels(premultiplied));
}

TEST_F(CurrentParticlesTest, DensityScalesTheCount) {
    CurrentParticles one = make();
    m_style.density = 2;
    CurrentParticles two = make();
    EXPECT_NEAR(double(two.particleCount()), 2.0 * double(one.particleCount()), 1.0);
}

TEST_F(CurrentParticlesTest, NothingWithoutData) {
    // Long after the data ends
    CurrentParticles p(m_field, m_style, 320, 180, 10, [this](int) {
        return CurrentParticles::View{m_view, m_t0 + 24 * 3600000LL};
    });
    EXPECT_EQ(litPixels(drawn(p, 10)), 0);
}
