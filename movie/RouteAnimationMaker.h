#ifndef SAILVUE_ROUTEANIMATIONMAKER_H
#define SAILVUE_ROUTEANIMATIONMAKER_H

#include <filesystem>
#include <string>
#include <vector>
#include <QImage>
#include <QPointF>
#include <QTransform>
#include "navcomputer/GpxRoute.h"
#include "MapSource.h"
#include "ffmpeg/FFMpeg.h"

// Renders the clip that shows the course of a race on satellite imagery:
// the whole course, a zoom to the start, a fly-along of the legs with a boat marker,
// and a zoom out to the whole course again.
// Map coordinates are Web Mercator world pixels at zoom 0 ("world0").
class RouteAnimationMaker {
public:
    RouteAnimationMaker(const SailedRoute &route, const RouteAnimationParams &params);

    // Fetches the imagery the clip needs. progress(done, total) returns true to stop.
    // Returns false if stopped.
    bool loadMap(MapSource &source, const std::function<bool(int, int)> &progress = {});

    [[nodiscard]] int frameCount() const;
    [[nodiscard]] QImage frame(int idx) const;

    // Renders and encodes all frames into a ProRes .mov. Returns false on failure or stop.
    bool render(const std::filesystem::path &movPath, FfmpegProgressListener &progressListener);

    // Where the clip goes in the produce folder
    static std::filesystem::path clipPath(const std::filesystem::path &produceFolder);

    [[nodiscard]] const MapMosaic &mosaic() const { return m_mosaic; }

private:
    struct Camera {
        QPointF center;   // world0
        double scale;     // Output pixels per world0 pixel
    };

    [[nodiscard]] QPointF positionAt(double p) const;        // Boat position, p in [0, 1] of total distance
    [[nodiscard]] QPointF smoothedPositionAt(double p) const;
    [[nodiscard]] QPointF clampCenter(QPointF center, double scale) const;
    [[nodiscard]] Camera cameraAt(double u, double &progress) const;
    [[nodiscard]] QTransform transformFor(const Camera &cam) const;
    [[nodiscard]] QPointF toRotated(QPointF world0) const;
    [[nodiscard]] QPointF fromRotated(QPointF rotated) const;
    void drawOverlay(QPainter &painter, const QTransform &t, double progress, double u) const;
    void makeVignette();

    SailedRoute m_route;
    RouteAnimationParams m_params;
    std::vector<QPointF> m_world0;        // Route points
    std::vector<double> m_cumDistM;       // Distance from the start to each point
    double m_totalDistM = 0;

    QPointF m_rotOrigin;                  // Rotation pivot, world0
    QRectF m_overviewRot;                 // Overview view rectangle in rotated world0 coordinates
    Camera m_overview{};
    double m_closeScale = 0;

    MapMosaic m_mosaic;
    QImage m_styledMap;
    QRectF m_mosaicRect0;                 // Mosaic area in world0
    QImage m_vignette;
    std::string m_attribution;
};

#endif //SAILVUE_ROUTEANIMATIONMAKER_H
