#include <cmath>
#include <deque>
#include <future>
#include <QThreadPool>
#include <QtCore/private/qthreadpool_p.h>
#include <iostream>
#include <QPolygonF>
#include <QRadialGradient>
#include "MapAnimation.h"
#include "ColorPalette.h"

const QColor MapAnimation::WATER_COLOR = QColor::fromString("#1D3B4A");

static constexpr double MAX_MOSAIC_PIXELS = 120e6;

// Unlike QRectF::united, keeps zero-size rectangles (one point, or points on a line)
static QRectF boundingRect(const std::vector<QPointF> &points) {
    if (points.empty()) return {};
    double x0 = points[0].x(), x1 = x0, y0 = points[0].y(), y1 = y0;
    for (const auto &p: points) {
        x0 = std::min(x0, p.x()); x1 = std::max(x1, p.x());
        y0 = std::min(y0, p.y()); y1 = std::max(y1, p.y());
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

MapAnimation::MapAnimation(int width, int height, double fps, double durationSec, double rotationDeg)
    : m_width(width), m_height(height), m_fps(fps), m_durationSec(durationSec), m_rotationDeg(rotationDeg) {
    makeVignette();
}

void MapAnimation::fitOverview(const std::vector<QPointF> &world0, double margin, double minSizeM) {
    m_rotOrigin = boundingRect(world0).center();

    // Extent in rotated coordinates, so the overview fits the points as they are shown
    std::vector<QPointF> rotated;
    for (const auto &w: world0) rotated.push_back(toRotated(w));
    QRectF rot = boundingRect(rotated);
    double lat = WebMercator::yToLat(m_rotOrigin.y(), 0);
    double world0PerM = 256.0 / (40075016.686 * std::cos(lat * M_PI / 180));
    double minSize = minSizeM * world0PerM;
    QPointF c = rot.center();
    double w = std::max(rot.width(), minSize) * (1 + 2 * margin);
    double h = std::max(rot.height(), minSize) * (1 + 2 * margin);

    m_overviewScale = std::min(m_width / w, m_height / h);
    m_overviewRot = QRectF(c.x() - m_width / m_overviewScale / 2, c.y() - m_height / m_overviewScale / 2,
                           m_width / m_overviewScale, m_height / m_overviewScale);
    m_overviewCenter = fromRotated(c);
}

QPointF MapAnimation::toRotated(QPointF world0) const {
    return QTransform().rotate(-m_rotationDeg).map(world0 - m_rotOrigin);
}

QPointF MapAnimation::fromRotated(QPointF rotated) const {
    return QTransform().rotate(m_rotationDeg).map(rotated) + m_rotOrigin;
}

QTransform MapAnimation::transformFor(QPointF center, double scale) const {
    QTransform t;
    t.translate(m_width / 2.0, m_height / 2.0);
    t.scale(scale, scale);
    t.rotate(-m_rotationDeg);
    t.translate(-center.x(), -center.y());
    return t;
}

bool MapAnimation::loadMosaic(MapSource &source, double maxScale, const std::function<bool(int, int)> &progress) {
    // Area seen in the overview, in world0
    QPolygonF corners;
    corners << fromRotated(m_overviewRot.topLeft()) << fromRotated(m_overviewRot.topRight())
            << fromRotated(m_overviewRot.bottomRight()) << fromRotated(m_overviewRot.bottomLeft());
    QRectF area = corners.boundingRect();
    area.adjust(-area.width() * 0.02, -area.height() * 0.02, area.width() * 0.02, area.height() * 0.02);

    // About one map pixel per output pixel at the closest view, but not more than the source has
    int zoom = std::clamp(int(std::ceil(std::log2(maxScale))), 0, source.maxZoom());
    while (zoom > 0 && area.width() * area.height() * std::ldexp(1.0, 2 * zoom) > MAX_MOSAIC_PIXELS) {
        zoom--;
    }
    double k = std::ldexp(1.0, zoom);

    bool stopped = false;
    m_mosaic = source.mosaic(zoom, QRectF(area.topLeft() * k, area.size() * k), WATER_COLOR,
                             [&](int done, int total) {
                                 stopped = progress && progress(done, total);
                                 return stopped;
                             });
    m_attribution = source.attribution();
    m_mosaicRect0 = QRectF(m_mosaic.origin / k, QSizeF(m_mosaic.image.size()) / k);

    // Darken and desaturate the imagery a little, so what is drawn on it stands out
    m_styledMap = m_mosaic.image.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < m_styledMap.height(); y++) {
        auto *line = reinterpret_cast<QRgb *>(m_styledMap.scanLine(y));
        for (int x = 0; x < m_styledMap.width(); x++) {
            QRgb p = line[x];
            double gray = 0.3 * qRed(p) + 0.59 * qGreen(p) + 0.11 * qBlue(p);
            auto f = [gray](int v) { return std::clamp(int((v * 0.7 + gray * 0.3) * 0.85), 0, 255); };
            line[x] = qRgb(f(qRed(p)), f(qGreen(p)), f(qBlue(p)));
        }
    }
    // The overview, as every frame of the race clip and the ends of the route clip show it, is drawn once
    m_overviewMap = QImage();
    QImage overview(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&overview);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    drawMap(painter, overviewTransform());
    painter.end();
    m_overviewMap = overview;

    std::cout << "Map animation: map zoom " << zoom << ", " << m_mosaic.image.width() << "x"
              << m_mosaic.image.height() << " px" << std::endl;
    return !stopped;
}

GeoBounds MapAnimation::area() const {
    QPolygonF corners;
    corners << fromRotated(m_overviewRot.topLeft()) << fromRotated(m_overviewRot.topRight())
            << fromRotated(m_overviewRot.bottomRight()) << fromRotated(m_overviewRot.bottomLeft());
    QRectF r = corners.boundingRect();
    return {WebMercator::yToLat(r.bottom(), 0), WebMercator::yToLat(r.top(), 0),
            WebMercator::xToLon(r.left(), 0), WebMercator::xToLon(r.right(), 0)};
}

void MapAnimation::setCurrents(std::shared_ptr<const CurrentField> field, const CurrentStyle &style) {
    m_currents.reset();
    if (!style.show || !field || field->empty()) return;
    m_currents = std::make_unique<CurrentParticles>(
        std::move(field), style, m_width, m_height, m_fps,
        [this](int idx) { return CurrentParticles::View{transformAt(idx), currentsUtcAt(idx)}; });
}

void MapAnimation::drawCurrents(QPainter &painter, int idx) const {
    if (m_currents) m_currents->draw(painter, idx);
}

void MapAnimation::prepareCurrents(int from, int to) const {
    if (m_currents) m_currents->prepare(from, to);
}

void MapAnimation::makeVignette() {
    const int W = m_width, H = m_height;
    m_vignette = QImage(W, H, QImage::Format_ARGB32_Premultiplied);
    m_vignette.fill(Qt::transparent);
    QPainter p(&m_vignette);
    QRadialGradient g(QPointF(W / 2.0, H / 2.0), std::hypot(W, H) / 2);
    g.setColorAt(0.0, QColor(0, 0, 0, 0));
    g.setColorAt(0.6, QColor(0, 0, 0, 0));
    g.setColorAt(1.0, QColor(0, 0, 0, 140));
    p.fillRect(m_vignette.rect(), g);
}

int MapAnimation::frameCount() const {
    return std::max(2, int(std::lround(m_durationSec * m_fps)));
}

void MapAnimation::drawMap(QPainter &painter, const QTransform &t) const {
    if (!m_overviewMap.isNull() && t == overviewTransform()) {
        painter.drawImage(0, 0, m_overviewMap);
        return;
    }
    painter.fillRect(0, 0, m_width, m_height, WATER_COLOR);
    if (!m_styledMap.isNull()) {
        painter.setTransform(t);
        painter.drawImage(m_mosaicRect0, m_styledMap);
        painter.resetTransform();
    }
    painter.drawImage(0, 0, m_vignette);
}

void MapAnimation::drawShadowText(QPainter &painter, const QPointF &pos, const QString &text, const QColor &color,
                                  double k, int flags, const QRectF &box) {
    painter.setPen(QColor(0, 0, 0, 170));
    QPointF off(2 * k, 2 * k);
    if (box.isNull()) {
        painter.drawText(pos + off, text);
        painter.setPen(color);
        painter.drawText(pos, text);
    } else {
        painter.drawText(box.translated(off), flags, text);
        painter.setPen(color);
        painter.drawText(box, flags, text);
    }
}

void MapAnimation::drawCredit(QPainter &painter) const {
    const double k = this->k();
    QFont creditFont(FONT_FAMILY_LABEL);
    creditFont.setPixelSize(int(18 * k));
    painter.setFont(creditFont);
    QRectF box(0, 0, m_width - 20 * k, m_height - 12 * k);
    std::string credit = m_attribution;
    if (m_currents) credit += std::string(credit.empty() ? "" : " · ") + CurrentSource::ATTRIBUTION;
    drawShadowText(painter, {}, QString::fromStdString(credit), QColor(255, 255, 255, 200), k / 2,
                   Qt::AlignRight | Qt::AlignBottom, box);
}

bool MapAnimation::render(const std::filesystem::path &movPath, FfmpegProgressListener &progressListener) {
    std::filesystem::create_directories(movPath.parent_path());
    // Encode into a temporary file, so a stopped render never leaves a clip that looks complete
    std::filesystem::path partPath = movPath;
    partPath += ".part";

    FFMpeg ffmpeg;
    if (!ffmpeg.initializeEncoder(partPath.string(), m_width, m_height, m_fps, 0)) {
        std::cerr << "Failed to initialize encoder for " << partPath << std::endl;
        return false;
    }

    AVFrame *avFrame = av_frame_alloc();
    avFrame->format = AV_PIX_FMT_BGRA;
    avFrame->width = m_width;
    avFrame->height = m_height;
    if (av_frame_get_buffer(avFrame, 32) < 0) {
        av_frame_free(&avFrame);
        return false;
    }

    // Frames are drawn ahead on several threads and encoded in order. The particles are simulated in order,
    // a batch ahead of the frames that draw them.
    // The threads are those of Qt's own pool for painting: from any other thread, QPainter hands large fills
    // to that pool and waits, and frames drawn on threads of our own would queue behind each other's fills.
    QThreadPool *pool = QThreadPoolPrivate::qtGuiInstance();
    const int N = frameCount();
    const int ahead = std::clamp(pool ? pool->maxThreadCount() : 1, 1, 16);
    std::deque<std::future<QImage>> drawing;
    int next = 0, prepared = 0;
    auto launch = [&]() {
        while (next < N && int(drawing.size()) < ahead) {
            if (next >= prepared) {
                prepared = std::min(N, next + ahead);
                prepareCurrents(next, prepared);
            }
            auto promise = std::make_shared<std::promise<QImage>>();
            drawing.push_back(promise->get_future());
            if (pool) {
                pool->start([this, promise, idx = next]() { promise->set_value(frame(idx)); });
            } else {
                promise->set_value(frame(next));
            }
            next++;
        }
    };

    bool ok = true;
    for (int i = 0; i < N && ok; i++) {
        launch();
        const QImage drawn = drawing.front().get();
        drawing.pop_front();
        // The frames are opaque, where premultiplied and straight alpha are the same bytes: no conversion
        const QImage img = drawn.format() == QImage::Format_ARGB32_Premultiplied
            ? QImage(drawn.constBits(), drawn.width(), drawn.height(), drawn.bytesPerLine(), QImage::Format_ARGB32)
            : drawn;
        if (av_frame_make_writable(avFrame) < 0 || !ffmpeg.copyQImageToAVFrame(img, avFrame) ||
            !ffmpeg.encodeFrame(avFrame)) {
            std::cerr << "Failed to encode frame " << i << std::endl;
            ok = false;
        }
        if (ok && progressListener.ffmpegProgress(uint64_t((i + 1) * 1000 / m_fps))) {
            ok = false;  // Stopped
        }
    }
    for (auto &f: drawing) f.wait();   // Frames still being drawn when stopped
    bool finalized = ffmpeg.finalizeEncoding();
    av_frame_free(&avFrame);

    if (ok && finalized) {
        std::filesystem::rename(partPath, movPath);
        std::cout << "Map animation: wrote " << movPath << std::endl;
        return true;
    }
    std::filesystem::remove(partPath);
    return false;
}
