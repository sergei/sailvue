#include <cmath>
#include <iostream>
#include <QEventLoop>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include "MapSource.h"

namespace WebMercator {
    static double worldSize(int zoom) { return TILE_SIZE * std::ldexp(1.0, zoom); }

    double lonToX(double lon, int zoom) {
        return (lon + 180.0) / 360.0 * worldSize(zoom);
    }

    double latToY(double lat, int zoom) {
        double rad = lat * M_PI / 180.0;
        return (1.0 - std::log(std::tan(rad) + 1.0 / std::cos(rad)) / M_PI) / 2.0 * worldSize(zoom);
    }

    double xToLon(double x, int zoom) {
        return x / worldSize(zoom) * 360.0 - 180.0;
    }

    double yToLat(double y, int zoom) {
        double n = M_PI - 2.0 * M_PI * y / worldSize(zoom);
        return 180.0 / M_PI * std::atan(std::sinh(n));
    }

    QPointF toWorld(double lat, double lon, int zoom) {
        return {lonToX(lon, zoom), latToY(lat, zoom)};
    }

    int zoomForSize(const QRectF &worldRect0, double minPixels, int maxZoom) {
        double size0 = std::max(worldRect0.width(), worldRect0.height());
        if (size0 <= 0) return maxZoom;
        int zoom = int(std::ceil(std::log2(minPixels / size0)));
        return std::clamp(zoom, 0, maxZoom);
    }
}

std::string UsgsImagerySource::tileUrl(int z, int x, int y) const {
    // ArcGIS REST tile order is z/y/x
    return "https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer/tile/"
           + std::to_string(z) + "/" + std::to_string(y) + "/" + std::to_string(x);
}

std::filesystem::path MapSource::tilePath(int z, int x, int y) const {
    return m_cacheDir / id() / std::to_string(z) / std::to_string(x) / (std::to_string(y) + ".tile");
}

MapMosaic MapSource::mosaic(int zoom, const QRectF &worldRect, QColor background,
                            const std::function<bool(int, int)> &progress) {
    const int T = WebMercator::TILE_SIZE;
    const int n = 1 << zoom;
    int tx0 = int(std::floor(worldRect.left() / T));
    int tx1 = int(std::floor(worldRect.right() / T));
    int ty0 = std::max(0, int(std::floor(worldRect.top() / T)));
    int ty1 = std::min(n - 1, int(std::floor(worldRect.bottom() / T)));

    std::vector<std::tuple<int, int, int>> tiles;
    for (int tx = tx0; tx <= tx1; tx++) {
        for (int ty = ty0; ty <= ty1; ty++) {
            tiles.emplace_back(zoom, tx, ty);
        }
    }

    std::vector<std::tuple<int, int, int>> missing;
    for (auto [z, tx, ty]: tiles) {
        int wx = ((tx % n) + n) % n;  // Wrap around the antimeridian
        if (!std::filesystem::exists(tilePath(z, wx, ty))) missing.emplace_back(z, wx, ty);
    }
    if (!missing.empty() && !m_offline) {
        download(missing, progress);
    }

    MapMosaic m;
    m.zoom = zoom;
    m.origin = QPointF(tx0 * T, ty0 * T);
    m.totalTiles = int(tiles.size());
    m.image = QImage((tx1 - tx0 + 1) * T, (ty1 - ty0 + 1) * T, QImage::Format_ARGB32);
    m.image.fill(background);

    QPainter painter(&m.image);
    for (auto [z, tx, ty]: tiles) {
        int wx = ((tx % n) + n) % n;
        QImage tile(QString::fromStdString(tilePath(z, wx, ty).string()));
        if (tile.isNull()) {
            m.missingTiles++;
            continue;
        }
        painter.drawImage((tx - tx0) * T, (ty - ty0) * T, tile);
    }
    painter.end();

    if (m.missingTiles > 0) {
        std::cerr << "Map: " << m.missingTiles << " of " << m.totalTiles << " tiles missing at zoom " << zoom
                  << ", drawn as background" << std::endl;
    }
    return m;
}

void MapSource::download(const std::vector<std::tuple<int, int, int>> &tiles,
                         const std::function<bool(int, int)> &progress) {
    QNetworkAccessManager nam;
    QEventLoop loop;
    const int total = int(tiles.size());
    int done = 0;
    int failed = 0;
    bool stop = false;
    size_t next = 0;
    int inFlight = 0;
    const int MAX_IN_FLIGHT = 6;

    std::function<void()> startMore = [&]() {
        while (!stop && inFlight < MAX_IN_FLIGHT && next < tiles.size()) {
            // Not a structured binding: C++17 lambdas can't capture those
            const auto &tile = tiles[next++];
            const int z = std::get<0>(tile), x = std::get<1>(tile), y = std::get<2>(tile);
            QNetworkRequest req(QUrl(QString::fromStdString(tileUrl(z, x, y))));
            req.setHeader(QNetworkRequest::UserAgentHeader, "sailvue");
            req.setTransferTimeout(30000);
            QNetworkReply *reply = nam.get(req);
            inFlight++;
            QObject::connect(reply, &QNetworkReply::finished, &loop, [&, reply, z, x, y]() {
                inFlight--;
                done++;
                int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                QByteArray data = reply->readAll();
                QImage check;
                if (reply->error() == QNetworkReply::NoError && status == 200 && check.loadFromData(data)) {
                    auto path = tilePath(z, x, y);
                    std::filesystem::create_directories(path.parent_path());
                    QFile f(QString::fromStdString(path.string()));
                    if (f.open(QIODevice::WriteOnly)) {
                        f.write(data);
                    }
                } else {
                    failed++;
                }
                reply->deleteLater();
                if (progress && progress(done, total)) {
                    stop = true;
                }
                startMore();
                if (inFlight == 0) {
                    loop.quit();
                }
            });
        }
    };

    startMore();
    if (inFlight > 0) {
        loop.exec();
    }
    std::cout << "Map: downloaded " << done - failed << " of " << total << " tiles";
    if (failed > 0) std::cout << ", " << failed << " failed";
    std::cout << std::endl;
}
