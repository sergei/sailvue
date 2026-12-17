#include <gtest/gtest.h>
#include "navcomputer/GpxRoute.h"

static const char *const GPX = "data/route/races.gpx";

TEST(GpxRouteTest, ReadsRoutesAndWaypoints) {
    GpxFile gpx;
    std::string error;
    ASSERT_TRUE(gpx.load(GPX, error)) << error;
    ASSERT_EQ(gpx.routes().size(), 2);
    EXPECT_EQ(gpx.routes()[0].name, "Race 1");
    EXPECT_EQ(gpx.routes()[0].points.size(), 4);
    EXPECT_EQ(gpx.routes()[1].name, "Race 2");
    EXPECT_EQ(gpx.waypoints().size(), 5);
    const RoutePoint *harding = gpx.findWaypoint("Harding");
    ASSERT_NE(harding, nullptr);
    EXPECT_DOUBLE_EQ(harding->lat, 37.8355);
    EXPECT_DOUBLE_EQ(harding->lon, -122.4466);
    EXPECT_EQ(gpx.findRoute("No such race"), nullptr);
}

TEST(GpxRouteTest, StartIsPrepended) {
    GpxFile gpx;
    std::string error;
    ASSERT_TRUE(gpx.load(GPX, error)) << error;
    SailedRoute route(*gpx.findRoute("Race 1"), *gpx.findWaypoint("Start"));
    ASSERT_EQ(route.points().size(), 5);
    EXPECT_EQ(route.points()[0].name, "Start");
    EXPECT_EQ(route.points()[1].name, "Blackaller");
    EXPECT_EQ(route.routeName(), "Race 1");
    EXPECT_EQ(route.startName(), "Start");
}

TEST(GpxRouteTest, StartNotDuplicatedWhenRouteBeginsThere) {
    GpxFile gpx;
    std::string error;
    ASSERT_TRUE(gpx.load(GPX, error)) << error;
    SailedRoute route(*gpx.findRoute("Race 2"), *gpx.findWaypoint("Start"));
    ASSERT_EQ(route.points().size(), 4);
    EXPECT_EQ(route.points()[0].name, "Start");
    EXPECT_EQ(route.points()[1].name, "Southampton");
}

TEST(GpxRouteTest, NotAGpxFile) {
    GpxFile gpx;
    std::string error;
    EXPECT_FALSE(gpx.load("data/route/not-gpx.kml", error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(gpx.load("data/route/missing.gpx", error));
}

TEST(GpxRouteTest, JsonRoundTrip) {
    GpxFile gpx;
    std::string error;
    ASSERT_TRUE(gpx.load(GPX, error)) << error;
    SailedRoute route(*gpx.findRoute("Race 1"), *gpx.findWaypoint("Start"));
    route.animation().durationSec = 12;
    route.animation().rotationDeg = 45;

    SailedRoute copy = SailedRoute::fromJson(route.toJson());
    EXPECT_EQ(copy.routeName(), "Race 1");
    EXPECT_EQ(copy.startName(), "Start");
    ASSERT_EQ(copy.points().size(), route.points().size());
    for (size_t i = 0; i < copy.points().size(); i++) {
        EXPECT_EQ(copy.points()[i].name, route.points()[i].name);
        EXPECT_DOUBLE_EQ(copy.points()[i].lat, route.points()[i].lat);
        EXPECT_DOUBLE_EQ(copy.points()[i].lon, route.points()[i].lon);
    }
    EXPECT_DOUBLE_EQ(copy.animation().durationSec, 12);
    EXPECT_DOUBLE_EQ(copy.animation().rotationDeg, 45);

    EXPECT_TRUE(SailedRoute::fromJson(QJsonObject()).isEmpty());
}

TEST(GpxRouteTest, DistanceAndBearing) {
    RoutePoint a{"a", 37.0, -122.0};
    RoutePoint north{"n", 37.0 + 1.0 / 60, -122.0};  // One minute of latitude is about one nautical mile
    EXPECT_NEAR(SailedRoute::distanceM(a, north), 1852, 10);
    EXPECT_NEAR(SailedRoute::bearingDeg(a, north), 0, 0.01);

    RoutePoint east{"e", 37.0, -121.99};
    EXPECT_NEAR(SailedRoute::bearingDeg(a, east), 90, 0.1);
    EXPECT_NEAR(SailedRoute::bearingDeg(east, a), 270, 0.1);
}
