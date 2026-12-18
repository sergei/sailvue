#ifndef SAILVUE_GPXROUTE_H
#define SAILVUE_GPXROUTE_H

#include <cmath>
#include <string>
#include <vector>
#include <QJsonObject>

struct RoutePoint {
    std::string name;
    double lat = 0;
    double lon = 0;
    // Where the GPX put the mark, when the user moved it to where the boats rounded it; NaN if not moved
    double gpxLat = NAN;
    double gpxLon = NAN;

    [[nodiscard]] bool moved() const { return !std::isnan(gpxLat); }
};

// A named list of points, as found in a GPX <rte>
struct GpxRoute {
    std::string name;
    std::vector<RoutePoint> points;
};

// Routes and waypoints of one GPX file
class GpxFile {
public:
    // Returns false and sets error if the file can't be read or parsed
    bool load(const std::string &path, std::string &error);

    [[nodiscard]] const std::vector<GpxRoute> &routes() const { return m_routes; }
    [[nodiscard]] const std::vector<RoutePoint> &waypoints() const { return m_waypoints; }

    [[nodiscard]] const GpxRoute *findRoute(const std::string &name) const;
    [[nodiscard]] const RoutePoint *findWaypoint(const std::string &name) const;

private:
    std::vector<GpxRoute> m_routes;
    std::vector<RoutePoint> m_waypoints;
};

// Parameters of the route animation clip, stored with the route in the project
struct RouteAnimationParams {
    int width = 1920;
    int height = 1080;
    double fps = 30;
    double durationSec = 15;
    double rotationDeg = 0;   // Bearing (true) that points up in the clip, 0 = north up
};

// The course sailed in a race: the start waypoint followed by the points of a GPX route
class SailedRoute {
public:
    SailedRoute() = default;
    // The start is prepended unless the route already begins at it
    SailedRoute(const GpxRoute &route, const RoutePoint &start);

    [[nodiscard]] bool isEmpty() const { return m_points.size() < 2; }
    [[nodiscard]] const std::string &routeName() const { return m_routeName; }
    [[nodiscard]] const std::string &startName() const { return m_startName; }
    [[nodiscard]] const std::vector<RoutePoint> &points() const { return m_points; }

    RouteAnimationParams &animation() { return m_animation; }
    [[nodiscard]] const RouteAnimationParams &animation() const { return m_animation; }

    [[nodiscard]] QJsonObject toJson() const;
    static SailedRoute fromJson(const QJsonObject &json);

    // Moves every point with this name (a mark rounded twice, a start that is also the finish).
    // The GPX position is kept for resetMark. Returns false if there is no such point.
    bool moveMark(const std::string &name, double lat, double lon);
    // Back to the GPX position
    bool resetMark(const std::string &name);

    // Great circle distance in meters and initial true bearing in degrees between two points
    static double distanceM(const RoutePoint &a, const RoutePoint &b);
    static double bearingDeg(const RoutePoint &a, const RoutePoint &b);

private:
    std::string m_routeName;
    std::string m_startName;
    std::vector<RoutePoint> m_points;
    RouteAnimationParams m_animation;
};

#endif //SAILVUE_GPXROUTE_H
