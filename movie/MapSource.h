#ifndef SAILVUE_MAPSOURCE_H
#define SAILVUE_MAPSOURCE_H

#include <filesystem>
#include <functional>
#include <string>
#include <tuple>
#include <vector>
#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRectF>

// Web Mercator ("slippy map") pixel coordinates: at zoom z the world is 256 * 2^z pixels wide,
// x grows east from 180°W, y grows south from 85.05°N.
namespace WebMercator {
    constexpr int TILE_SIZE = 256;
    double lonToX(double lon, int zoom);
    double latToY(double lat, int zoom);
    double xToLon(double x, int zoom);
    double yToLat(double y, int zoom);
    QPointF toWorld(double lat, double lon, int zoom);
    // Highest zoom at which worldRect0 (pixels at zoom 0) is at least minPixels wide or high,
    // clamped to [0, maxZoom]
    int zoomForSize(const QRectF &worldRect0, double minPixels, int maxZoom);
}

// Stitched tiles covering an area at one zoom level
struct MapMosaic {
    QImage image;
    int zoom = 0;
    QPointF origin;        // World pixel (at zoom) of the image's top left corner
    int missingTiles = 0;  // Tiles that could not be loaded, left as background
    int totalTiles = 0;
};

// A source of XYZ map tiles. Tiles are cached on disk and fetched once.
class MapSource {
public:
    explicit MapSource(std::filesystem::path cacheDir) : m_cacheDir(std::move(cacheDir)) {}
    virtual ~MapSource() = default;

    [[nodiscard]] virtual std::string id() const = 0;           // Cache sub folder
    [[nodiscard]] virtual std::string attribution() const = 0;  // Credit shown in the clip
    [[nodiscard]] virtual int maxZoom() const = 0;
    [[nodiscard]] virtual std::string tileUrl(int z, int x, int y) const = 0;

    // Offline: use only the tiles already in the cache
    void setOffline(bool offline) { m_offline = offline; }

    // Tiles covering worldRect (world pixels at zoom), stitched into one image.
    // progress(done, total) returns true to stop.
    MapMosaic mosaic(int zoom, const QRectF &worldRect, QColor background,
                     const std::function<bool(int, int)> &progress = {});

    [[nodiscard]] std::filesystem::path tilePath(int z, int x, int y) const;

private:
    // Downloads the tiles missing from the cache, in parallel
    void download(const std::vector<std::tuple<int, int, int>> &tiles, const std::function<bool(int, int)> &progress);

    std::filesystem::path m_cacheDir;
    bool m_offline = false;
};

// USGS The National Map orthoimagery (NAIP and others): public domain, US only, zoom up to 16
class UsgsImagerySource : public MapSource {
public:
    explicit UsgsImagerySource(const std::filesystem::path &cacheDir) : MapSource(cacheDir) {}
    [[nodiscard]] std::string id() const override { return "usgs-imagery"; }
    [[nodiscard]] std::string attribution() const override { return "Imagery: USDA, USGS The National Map"; }
    [[nodiscard]] int maxZoom() const override { return 16; }
    [[nodiscard]] std::string tileUrl(int z, int x, int y) const override;
};

#endif //SAILVUE_MAPSOURCE_H
