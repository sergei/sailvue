#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>
#include "navcomputer/GpxRoute.h"
#include "movie/MapSource.h"
#include "movie/RouteAnimationMaker.h"

namespace fs = std::filesystem;

static const char *const ROUTE_OUT_DIR = "overlays_route";
// Tiles for the test route, so the test runs without network.
// To fetch them again, run the test with SAILVUE_FETCH_TILES=1.
static const char *const TILE_FIXTURE_DIR = "data/route/tiles";

TEST(WebMercatorTest, WorldCorners) {
    EXPECT_DOUBLE_EQ(WebMercator::lonToX(-180, 0), 0);
    EXPECT_DOUBLE_EQ(WebMercator::lonToX(180, 0), 256);
    EXPECT_NEAR(WebMercator::latToY(0, 0), 128, 1e-9);
    EXPECT_NEAR(WebMercator::latToY(85.0511287798, 0), 0, 1e-6);
    EXPECT_DOUBLE_EQ(WebMercator::lonToX(0, 3), 1024);
}

TEST(WebMercatorTest, RoundTrip) {
    for (int zoom: {0, 10, 16}) {
        QPointF w = WebMercator::toWorld(37.8113, -122.4690, zoom);
        EXPECT_NEAR(WebMercator::yToLat(w.y(), zoom), 37.8113, 1e-9);
        EXPECT_NEAR(WebMercator::xToLon(w.x(), zoom), -122.4690, 1e-9);
    }
}

TEST(WebMercatorTest, TileOfAKnownPlace) {
    // Alcatraz is in tile 15/5240/12659
    QPointF w = WebMercator::toWorld(37.8267, -122.4230, 15);
    EXPECT_EQ(int(w.x()) / 256, 5240);
    EXPECT_EQ(int(w.y()) / 256, 12659);
}

TEST(WebMercatorTest, ZoomForSize) {
    QRectF rect0(0, 0, 0.01, 0.005);  // 0.01 px at zoom 0 -> 2^z * 0.01 px at zoom z
    int zoom = WebMercator::zoomForSize(rect0, 1000, 20);
    EXPECT_EQ(zoom, 17);              // 2^17 * 0.01 = 1310 >= 1000, 2^16 * 0.01 = 655 < 1000
    EXPECT_EQ(WebMercator::zoomForSize(rect0, 1000, 16), 16);
    EXPECT_EQ(WebMercator::zoomForSize(QRectF(0, 0, 256, 256), 10, 16), 0);
}

TEST(MapSourceTest, MissingTilesDrawnAsBackground) {
    fs::path cache = fs::temp_directory_path() / "sailvue_test_empty_tile_cache";
    fs::remove_all(cache);
    UsgsImagerySource source(cache);
    source.setOffline(true);
    MapMosaic m = source.mosaic(10, QRectF(100, 100, 300, 200), Qt::blue);
    EXPECT_EQ(m.totalTiles, 4);  // Tiles 0..1 x 0..1 cover 100..400 x 100..300
    EXPECT_EQ(m.missingTiles, 4);
    EXPECT_EQ(m.image.size(), QSize(512, 512));
    EXPECT_EQ(m.origin, QPointF(0, 0));
    EXPECT_EQ(QColor(m.image.pixel(10, 10)), QColor(Qt::blue));
}

class RouteAnimationTest : public ::testing::Test {
protected:
    void SetUp() override {
        GpxFile gpx;
        std::string error;
        ASSERT_TRUE(gpx.load("data/route/races.gpx", error)) << error;
        m_route = SailedRoute(*gpx.findRoute("Race 1"), *gpx.findWaypoint("Start"));
        m_params.width = 640;
        m_params.height = 360;
        m_params.fps = 10;
        m_params.durationSec = 3;
        m_params.rotationDeg = 30;
        fs::create_directories(ROUTE_OUT_DIR);
    }

    SailedRoute m_route;
    RouteAnimationParams m_params;
};

class NoProgress : public FfmpegProgressListener {
public:
    bool ffmpegProgress(uint64_t) override { return false; }
};

TEST_F(RouteAnimationTest, RendersFramesFromCachedTiles) {
    UsgsImagerySource source(TILE_FIXTURE_DIR);
    source.setOffline(std::getenv("SAILVUE_FETCH_TILES") == nullptr);

    RouteAnimationMaker maker(m_route, m_params);
    ASSERT_TRUE(maker.loadMap(source));
    EXPECT_GT(maker.mosaic().totalTiles, 0);
    EXPECT_EQ(maker.mosaic().missingTiles, 0) << "Tile fixture incomplete, run with SAILVUE_FETCH_TILES=1";

    ASSERT_EQ(maker.frameCount(), 30);
    for (int idx: {0, 5, 12, 18, 27, 29}) {
        QImage img = maker.frame(idx);
        ASSERT_EQ(img.size(), QSize(640, 360));
        fs::path png = fs::path(ROUTE_OUT_DIR) / ("frame_" + std::to_string(idx) + ".png");
        EXPECT_TRUE(img.save(QString::fromStdString(png.string())));
    }
}

TEST_F(RouteAnimationTest, RenderWritesMov) {
    UsgsImagerySource source(TILE_FIXTURE_DIR);
    source.setOffline(true);
    RouteAnimationMaker maker(m_route, m_params);
    maker.loadMap(source);

    fs::path produce = fs::path(ROUTE_OUT_DIR) / "produce";
    fs::remove_all(produce);
    NoProgress progress;
    ASSERT_TRUE(maker.render(RouteAnimationMaker::clipPath(produce), progress));
    EXPECT_TRUE(fs::exists(produce / "30-ROUTE" / "route.mov"));
    EXPECT_FALSE(fs::exists(produce / "30-ROUTE" / "route.mov.part"));
}

TEST_F(RouteAnimationTest, CurrentsTimedByVmc) {
    RouteAnimationMaker noGun(m_route, m_params);
    auto [nf, nt] = noGun.currentsWindow();
    EXPECT_GT(nf, nt);   // No gun: no currents

    m_params.gunUtcMs = 1797192300000;
    m_params.vmcKn = 5;
    RouteAnimationMaker maker(m_route, m_params);
    double distM = 0;
    for (size_t i = 1; i < m_route.points().size(); i++)
        distM += SailedRoute::distanceM(m_route.points()[i - 1], m_route.points()[i]);
    auto [from, to] = maker.currentsWindow();
    EXPECT_EQ(from, m_params.gunUtcMs);
    EXPECT_NEAR(double(to - from), distM / (5 * 1852.0 / 3600) * 1000, 1);
    // The gun while the camera shows the course and zooms in, the finish at the end
    EXPECT_EQ(maker.currentsUtcAt(0), from);
    EXPECT_EQ(maker.currentsUtcAt(maker.frameCount() - 1), to);
    for (int i = 1; i < maker.frameCount(); i++) EXPECT_GE(maker.currentsUtcAt(i), maker.currentsUtcAt(i - 1));
    EXPECT_GT(maker.currentsUtcAt(maker.frameCount() / 2), from);
    EXPECT_LT(maker.currentsUtcAt(maker.frameCount() / 2), to);
}

TEST_F(RouteAnimationTest, DrawsCurrents) {
    UsgsImagerySource source(TILE_FIXTURE_DIR);
    source.setOffline(true);
    m_params.gunUtcMs = 1797192300000;
    m_params.currents.show = true;
    RouteAnimationMaker maker(m_route, m_params);
    auto [from, to] = maker.currentsWindow();

    std::vector<Grib1Message> messages;
    std::string error;
    ASSERT_TRUE(Grib1::read("data/currents/san-francisco-currents.grb", messages, error)) << error;
    auto field = std::make_shared<CurrentField>();
    GeoBounds a = maker.area();
    field->add(messages, a.latS, a.latN, a.lonW, a.lonE, messages.front().validUtcMs, messages.back().validUtcMs);
    field->shiftTime(from - field->firstUtcMs());   // The fixture's day laid over the race
    maker.setCurrents(field, m_params.currents);
    ASSERT_TRUE(maker.hasCurrents());
    maker.loadMap(source);

    RouteAnimationMaker plain(m_route, m_params);
    plain.loadMap(source);
    for (int idx: {0, 12, 18, 29}) {
        QImage img = maker.frame(idx);
        EXPECT_NE(img, plain.frame(idx));
        fs::path png = fs::path(ROUTE_OUT_DIR) / ("currents_frame_" + std::to_string(idx) + ".png");
        EXPECT_TRUE(img.save(QString::fromStdString(png.string())));
    }
}

class StopAtOnce : public FfmpegProgressListener {
public:
    bool ffmpegProgress(uint64_t) override { return true; }
};

TEST_F(RouteAnimationTest, StoppedRenderLeavesNoClip) {
    UsgsImagerySource source(TILE_FIXTURE_DIR);
    source.setOffline(true);
    RouteAnimationMaker maker(m_route, m_params);
    maker.loadMap(source);

    fs::path produce = fs::path(ROUTE_OUT_DIR) / "produce-stopped";
    fs::remove_all(produce);
    StopAtOnce stop;
    EXPECT_FALSE(maker.render(RouteAnimationMaker::clipPath(produce), stop));
    EXPECT_FALSE(fs::exists(produce / "30-ROUTE" / "route.mov"));
    EXPECT_FALSE(fs::exists(produce / "30-ROUTE" / "route.mov.part"));
}
