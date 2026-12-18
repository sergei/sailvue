#ifndef SAILVUE_MAPANIMATION_H
#define SAILVUE_MAPANIMATION_H

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <QImage>
#include <QPainter>
#include <QPointF>
#include <QRectF>
#include <QTransform>
#include "MapSource.h"
#include "CurrentParticles.h"
#include "CurrentSource.h"
#include "ffmpeg/FFMpeg.h"

// What the clips drawn on satellite imagery share: the overview framing of an area turned so that
// a chosen bearing points up, one styled mosaic of tiles for the whole clip, a vignette, the imagery credit,
// and the ProRes encoding.
// Map coordinates are Web Mercator world pixels at zoom 0 ("world0").
class MapAnimation {
public:
    MapAnimation(int width, int height, double fps, double durationSec, double rotationDeg);
    virtual ~MapAnimation() = default;

    [[nodiscard]] int frameCount() const;
    [[nodiscard]] virtual QImage frame(int idx) const = 0;

    // Renders and encodes all frames into a ProRes .mov, through a .part file. Returns false on failure or stop.
    // Frames are drawn on several threads at once, so frame() must be safe to call from any thread.
    bool render(const std::filesystem::path &movPath, FfmpegProgressListener &progressListener);

    [[nodiscard]] const MapMosaic &mosaic() const { return m_mosaic; }

    // Area the clip can show, in degrees: what the currents are needed for
    [[nodiscard]] GeoBounds area() const;
    // Time span of the clip's currents; from > to when the clip has none
    [[nodiscard]] virtual std::pair<int64_t, int64_t> currentsWindow() const { return {1, 0}; }
    // Draws particles drifting with the current, as styled. A null or empty field: none.
    void setCurrents(std::shared_ptr<const CurrentField> field, const CurrentStyle &style);
    [[nodiscard]] bool hasCurrents() const { return m_currents != nullptr; }

    static const QColor WATER_COLOR;

protected:
    // Frames the points: turned by the rotation, with a margin on each side, at least minSizeM across
    void fitOverview(const std::vector<QPointF> &world0, double margin, double minSizeM);
    [[nodiscard]] QPointF toRotated(QPointF world0) const;
    [[nodiscard]] QPointF fromRotated(QPointF rotated) const;
    // Output pixels per world0 pixel and view center to world0 -> output pixels
    [[nodiscard]] QTransform transformFor(QPointF center, double scale) const;

    // Fetches the imagery under the overview at a zoom good for up to maxScale output pixels per world0 pixel.
    // progress(done, total) returns true to stop. Returns false if stopped.
    bool loadMosaic(MapSource &source, double maxScale, const std::function<bool(int, int)> &progress);

    // Water, imagery and vignette
    void drawMap(QPainter &painter, const QTransform &t) const;
    // The current particles of frame idx, if any
    void drawCurrents(QPainter &painter, int idx) const;
    // Simulates the particles of frames [from, to) now, so that those frames can be drawn in parallel
    void prepareCurrents(int from, int to) const;
    // What frame idx shows: world0 -> output pixels, and the time of its currents
    [[nodiscard]] virtual QTransform transformAt(int idx) const { return overviewTransform(); }
    [[nodiscard]] QTransform overviewTransform() const { return transformFor(m_overviewCenter, m_overviewScale); }
    [[nodiscard]] virtual int64_t currentsUtcAt(int idx) const { return 0; }
    void drawCredit(QPainter &painter) const;
    static void drawShadowText(QPainter &painter, const QPointF &pos, const QString &text, const QColor &color,
                               double k, int flags = 0, const QRectF &box = {});
    // Output pixels per 1080 lines
    [[nodiscard]] double k() const { return m_height / 1080.0; }

    int m_width;
    int m_height;
    double m_fps;
    double m_durationSec;
    double m_rotationDeg;

    QPointF m_rotOrigin;    // Rotation pivot, world0
    QRectF m_overviewRot;   // Overview in rotated world0 coordinates
    QPointF m_overviewCenter;
    double m_overviewScale = 1;

private:
    void makeVignette();

    MapMosaic m_mosaic;
    QImage m_styledMap;
    QRectF m_mosaicRect0;   // Mosaic area in world0
    QImage m_vignette;
    QImage m_overviewMap;   // What drawMap draws at the overview transform
    std::string m_attribution;
    std::unique_ptr<CurrentParticles> m_currents;
};

#endif //SAILVUE_MAPANIMATION_H
