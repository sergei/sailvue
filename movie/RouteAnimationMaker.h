#ifndef SAILVUE_ROUTEANIMATIONMAKER_H
#define SAILVUE_ROUTEANIMATIONMAKER_H

#include <filesystem>
#include <string>
#include <vector>
#include <QImage>
#include <QPointF>
#include <QTransform>
#include "navcomputer/GpxRoute.h"
#include "MapAnimation.h"

// Renders the clip that shows the course of a race on satellite imagery:
// the whole course, a zoom to the start, a fly-along of the legs with a boat marker,
// and a zoom out to the whole course again.
// Map coordinates are Web Mercator world pixels at zoom 0 ("world0").
class RouteAnimationMaker : public MapAnimation {
public:
    RouteAnimationMaker(const SailedRoute &route, const RouteAnimationParams &params);

    // Fetches the imagery the clip needs. progress(done, total) returns true to stop.
    // Returns false if stopped.
    bool loadMap(MapSource &source, const std::function<bool(int, int)> &progress = {});

    [[nodiscard]] QImage frame(int idx) const override;
    // From the gun to the boat's arrival at the finish at the VMC; none without a gun
    [[nodiscard]] std::pair<int64_t, int64_t> currentsWindow() const override;
    // Time of the currents in frame idx: the gun until the boat leaves, then the boat's time at the VMC
    [[nodiscard]] int64_t currentsUtcAt(int idx) const override;

    // Where the clip goes in the produce folder
    static std::filesystem::path clipPath(const std::filesystem::path &produceFolder);

protected:
    [[nodiscard]] QTransform transformAt(int idx) const override;

private:
    struct Camera {
        QPointF center;   // world0
        double scale;     // Output pixels per world0 pixel
    };

    [[nodiscard]] QPointF positionAt(double p) const;        // Boat position, p in [0, 1] of total distance
    [[nodiscard]] QPointF smoothedPositionAt(double p) const;
    [[nodiscard]] QPointF clampCenter(QPointF center, double scale) const;
    [[nodiscard]] Camera cameraAt(double u, double &progress) const;
    [[nodiscard]] double clipFraction(int idx) const;
    void drawOverlay(QPainter &painter, const QTransform &t, double progress, double u) const;

    SailedRoute m_route;
    RouteAnimationParams m_params;
    std::vector<QPointF> m_world0;        // Route points
    std::vector<double> m_cumDistM;       // Distance from the start to each point
    double m_totalDistM = 0;
    std::vector<double> m_legMagBearingDeg;   // Magnetic bearing of each leg, from point i to i + 1

    Camera m_overview{};
    double m_closeScale = 0;
};

#endif //SAILVUE_ROUTEANIMATIONMAKER_H
