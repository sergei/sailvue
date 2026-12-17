#include <cmath>
#include <iostream>
#include <QDate>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include "RouteAnimationMaker.h"
#include "ColorPalette.h"
#include "magnetic/wmm.h"

// Timeline, as fractions of the clip
static constexpr double OVERVIEW_END = 0.10;   // Whole course
static constexpr double ZOOM_IN_END = 0.22;    // Zoom to the start
static constexpr double LEGS_END = 0.85;       // Fly along the legs
static constexpr double ZOOM_OUT_END = 0.95;   // Zoom out, then hold on the whole course

static constexpr double OVERVIEW_MARGIN = 0.15;   // Around the course, each side
static constexpr double CLOSE_ZOOM = 2.2;         // Fly-along scale relative to the overview
static constexpr double MIN_COURSE_SIZE_M = 600;  // Smallest area shown
static constexpr double MAX_MOSAIC_PIXELS = 120e6;

static const QColor WATER_COLOR = QColor::fromString("#1D3B4A");
static const QColor ROUTE_COLOR = POLAR_ARM_COLOR;
static const QColor BOAT_COLOR = POLAR_HISTORY_COLOR;

static double smooth(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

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

static QPointF lerp(QPointF a, QPointF b, double f) {
    return a + (b - a) * f;
}

RouteAnimationMaker::RouteAnimationMaker(const SailedRoute &route, const RouteAnimationParams &params)
    : m_route(route), m_params(params) {
    const auto &pts = m_route.points();
    for (size_t i = 0; i < pts.size(); i++) {
        m_world0.push_back(WebMercator::toWorld(pts[i].lat, pts[i].lon, 0));
        m_cumDistM.push_back(i == 0 ? 0 : m_cumDistM.back() + SailedRoute::distanceM(pts[i - 1], pts[i]));
    }
    m_totalDistM = m_cumDistM.empty() ? 0 : m_cumDistM.back();
    m_rotOrigin = boundingRect(m_world0).center();

    // Course extent in rotated coordinates, so the overview fits the course as it is shown
    std::vector<QPointF> rotated;
    for (const auto &w: m_world0) rotated.push_back(toRotated(w));
    QRectF rot = boundingRect(rotated);
    double lat = pts.empty() ? 0 : pts.front().lat;
    double world0PerM = 256.0 / (40075016.686 * std::cos(lat * M_PI / 180));
    double minSize = MIN_COURSE_SIZE_M * world0PerM;
    QPointF c = rot.center();
    double w = std::max(rot.width(), minSize) * (1 + 2 * OVERVIEW_MARGIN);
    double h = std::max(rot.height(), minSize) * (1 + 2 * OVERVIEW_MARGIN);

    double scale = std::min(m_params.width / w, m_params.height / h);
    m_overviewRot = QRectF(c.x() - m_params.width / scale / 2, c.y() - m_params.height / scale / 2,
                           m_params.width / scale, m_params.height / scale);
    m_overview = {fromRotated(c), scale};
    m_closeScale = scale * CLOSE_ZOOM;

    makeVignette();
}

QPointF RouteAnimationMaker::toRotated(QPointF world0) const {
    return QTransform().rotate(-m_params.rotationDeg).map(world0 - m_rotOrigin);
}

QPointF RouteAnimationMaker::fromRotated(QPointF rotated) const {
    return QTransform().rotate(m_params.rotationDeg).map(rotated) + m_rotOrigin;
}

std::filesystem::path RouteAnimationMaker::clipPath(const std::filesystem::path &produceFolder) {
    return produceFolder / "30-ROUTE" / "route.mov";
}

bool RouteAnimationMaker::loadMap(MapSource &source, const std::function<bool(int, int)> &progress) {
    // Area seen in the overview, in world0
    QPolygonF corners;
    corners << fromRotated(m_overviewRot.topLeft()) << fromRotated(m_overviewRot.topRight())
            << fromRotated(m_overviewRot.bottomRight()) << fromRotated(m_overviewRot.bottomLeft());
    QRectF area = corners.boundingRect();
    area.adjust(-area.width() * 0.02, -area.height() * 0.02, area.width() * 0.02, area.height() * 0.02);

    // About one map pixel per output pixel in the fly-along, but not more than the source has
    int zoom = std::clamp(int(std::ceil(std::log2(m_closeScale))), 0, source.maxZoom());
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

    // Darken and desaturate the imagery a little, so the route stands out
    m_styledMap = m_mosaic.image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < m_styledMap.height(); y++) {
        auto *line = reinterpret_cast<QRgb *>(m_styledMap.scanLine(y));
        for (int x = 0; x < m_styledMap.width(); x++) {
            QRgb p = line[x];
            double gray = 0.3 * qRed(p) + 0.59 * qGreen(p) + 0.11 * qBlue(p);
            auto f = [gray](int v) { return std::clamp(int((v * 0.7 + gray * 0.3) * 0.85), 0, 255); };
            line[x] = qRgb(f(qRed(p)), f(qGreen(p)), f(qBlue(p)));
        }
    }
    std::cout << "Route animation: map zoom " << zoom << ", " << m_mosaic.image.width() << "x"
              << m_mosaic.image.height() << " px" << std::endl;
    return !stopped;
}

void RouteAnimationMaker::makeVignette() {
    const int W = m_params.width, H = m_params.height;
    m_vignette = QImage(W, H, QImage::Format_ARGB32_Premultiplied);
    m_vignette.fill(Qt::transparent);
    QPainter p(&m_vignette);
    QRadialGradient g(QPointF(W / 2.0, H / 2.0), std::hypot(W, H) / 2);
    g.setColorAt(0.0, QColor(0, 0, 0, 0));
    g.setColorAt(0.6, QColor(0, 0, 0, 0));
    g.setColorAt(1.0, QColor(0, 0, 0, 140));
    p.fillRect(m_vignette.rect(), g);
}

int RouteAnimationMaker::frameCount() const {
    return std::max(2, int(std::lround(m_params.durationSec * m_params.fps)));
}

QPointF RouteAnimationMaker::positionAt(double p) const {
    if (m_world0.empty()) return {};
    if (m_world0.size() == 1 || m_totalDistM <= 0) return m_world0.front();
    double d = std::clamp(p, 0.0, 1.0) * m_totalDistM;
    for (size_t i = 1; i < m_world0.size(); i++) {
        if (d <= m_cumDistM[i] || i == m_world0.size() - 1) {
            double legLen = m_cumDistM[i] - m_cumDistM[i - 1];
            double f = legLen > 0 ? (d - m_cumDistM[i - 1]) / legLen : 1.0;
            return lerp(m_world0[i - 1], m_world0[i], std::clamp(f, 0.0, 1.0));
        }
    }
    return m_world0.back();
}

// The camera follows an average of nearby positions, so it turns smoothly at the marks
QPointF RouteAnimationMaker::smoothedPositionAt(double p) const {
    const int N = 9;
    const double window = 0.04;
    QPointF sum;
    for (int i = 0; i < N; i++) {
        sum += positionAt(p - window + 2 * window * i / (N - 1));
    }
    return sum / N;
}

// Keeps the view inside the overview area, where the imagery is
QPointF RouteAnimationMaker::clampCenter(QPointF center, double scale) const {
    QPointF q = toRotated(center);
    double hw = m_params.width / scale / 2, hh = m_params.height / scale / 2;
    const QRectF &ov = m_overviewRot;
    q.setX(2 * hw >= ov.width() ? ov.center().x() : std::clamp(q.x(), ov.left() + hw, ov.right() - hw));
    q.setY(2 * hh >= ov.height() ? ov.center().y() : std::clamp(q.y(), ov.top() + hh, ov.bottom() - hh));
    return fromRotated(q);
}

RouteAnimationMaker::Camera RouteAnimationMaker::cameraAt(double u, double &progress) const {
    const double over = m_overview.scale, close = m_closeScale;
    auto zoomScale = [&](double f) { return over * std::pow(close / over, f); };

    if (u < OVERVIEW_END) {
        progress = 0;
        return m_overview;
    }
    if (u < ZOOM_IN_END) {
        progress = 0;
        double f = smooth((u - OVERVIEW_END) / (ZOOM_IN_END - OVERVIEW_END));
        double s = zoomScale(f);
        QPointF target = clampCenter(smoothedPositionAt(0), close);
        return {clampCenter(lerp(m_overview.center, target, f), s), s};
    }
    if (u < LEGS_END) {
        progress = smooth((u - ZOOM_IN_END) / (LEGS_END - ZOOM_IN_END));
        return {clampCenter(smoothedPositionAt(progress), close), close};
    }
    progress = 1;
    if (u < ZOOM_OUT_END) {
        double f = smooth((u - LEGS_END) / (ZOOM_OUT_END - LEGS_END));
        double s = zoomScale(1 - f);
        QPointF from = clampCenter(smoothedPositionAt(1), close);
        return {clampCenter(lerp(from, m_overview.center, f), s), s};
    }
    return m_overview;
}

QTransform RouteAnimationMaker::transformFor(const Camera &cam) const {
    QTransform t;
    t.translate(m_params.width / 2.0, m_params.height / 2.0);
    t.scale(cam.scale, cam.scale);
    t.rotate(-m_params.rotationDeg);
    t.translate(-cam.center.x(), -cam.center.y());
    return t;
}

QImage RouteAnimationMaker::frame(int idx) const {
    const int N = frameCount();
    double u = double(std::clamp(idx, 0, N - 1)) / (N - 1);
    double progress = 0;
    Camera cam = cameraAt(u, progress);
    QTransform t = transformFor(cam);

    QImage img(m_params.width, m_params.height, QImage::Format_ARGB32);
    img.fill(WATER_COLOR);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setRenderHint(QPainter::Antialiasing);
    if (!m_styledMap.isNull()) {
        painter.setTransform(t);
        painter.drawImage(m_mosaicRect0, m_styledMap);
        painter.resetTransform();
    }
    painter.drawImage(0, 0, m_vignette);
    drawOverlay(painter, t, progress, u);
    painter.end();
    return img;
}

static void drawShadowText(QPainter &painter, const QPointF &pos, const QString &text, const QColor &color,
                           double k, int flags = 0, const QRectF &box = {}) {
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

static double magneticDeclination(double lat, double lon) {
    QDate d = QDate::currentDate();
    return computeMagDecl(lat, lon, d.year() + (d.dayOfYear() - 1) / double(d.daysInYear()));
}

void RouteAnimationMaker::drawOverlay(QPainter &painter, const QTransform &t, double progress, double u) const {
    const double k = m_params.height / 1080.0;
    const auto &pts = m_route.points();
    if (m_world0.size() < 2) return;

    std::vector<QPointF> s;
    for (const auto &w: m_world0) s.push_back(t.map(w));

    // Whole course, dashed
    QPen dashed(QColor(255, 255, 255, 120), 3 * k, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(dashed);
    painter.drawPolyline(s.data(), int(s.size()));

    // Sailed so far
    double dist = progress * m_totalDistM;
    size_t leg = 1;  // Leg the boat is on: from point leg-1 to point leg
    while (leg < m_cumDistM.size() - 1 && dist > m_cumDistM[leg]) leg++;
    QPointF boat = t.map(positionAt(progress));
    QPolygonF sailed;
    for (size_t i = 0; i < leg; i++) sailed << s[i];
    sailed << boat;
    if (progress > 0) {
        painter.setPen(QPen(QColor(0, 0, 0, 120), 11 * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(sailed);
        painter.setPen(QPen(ROUTE_COLOR, 6 * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(sailed);
    }

    // Marks
    QFont labelFont(FONT_FAMILY_LABEL);
    labelFont.setPixelSize(int(26 * k));
    labelFont.setBold(true);
    painter.setFont(labelFont);
    std::vector<QPointF> labelled;
    for (size_t i = 0; i < s.size(); i++) {
        // A mark rounded twice is reached from the first rounding on
        bool reached = false;
        for (size_t j = 0; j < s.size(); j++) {
            if (QLineF(s[j], s[i]).length() < 1 && m_cumDistM[j] <= dist + 1e-6 && (progress > 0 || j == 0))
                reached = true;
        }
        painter.setPen(QPen(QColor(0, 0, 0, 200), 3 * k));
        painter.setBrush(reached ? ROUTE_COLOR : QColor(255, 255, 255));
        painter.drawEllipse(s[i], 9 * k, 9 * k);

        // A mark rounded twice gets one label
        bool dup = false;
        for (const auto &l: labelled) {
            if (QLineF(l, s[i]).length() < 5 * k) dup = true;
        }
        if (!dup && !pts[i].name.empty()) {
            drawShadowText(painter, s[i] + QPointF(16 * k, -14 * k), QString::fromStdString(pts[i].name),
                           Qt::white, k);
            labelled.push_back(s[i]);
        }
    }

    // Boat, pointing along its leg
    if (u >= OVERVIEW_END) {
        QPointF dir = s[leg] - s[leg - 1];
        double len = std::hypot(dir.x(), dir.y());
        dir = len > 0 ? dir / len : QPointF(0, -1);
        QPointF perp(-dir.y(), dir.x());
        QPolygonF tri;
        tri << boat + dir * 22 * k << boat - dir * 12 * k + perp * 12 * k << boat - dir * 12 * k - perp * 12 * k;
        painter.setPen(QPen(Qt::white, 3 * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(BOAT_COLOR);
        painter.drawPolygon(tri);
    }
    painter.setBrush(Qt::NoBrush);

    // Title
    const double margin = 48 * k;
    QFont titleFont(FONT_FAMILY_LABEL);
    titleFont.setPixelSize(int(52 * k));
    titleFont.setBold(true);
    painter.setFont(titleFont);
    drawShadowText(painter, QPointF(margin, margin + 52 * k), QString::fromStdString(m_route.routeName()),
                   Qt::white, k);
    QFont subFont(FONT_FAMILY_LABEL);
    subFont.setPixelSize(int(30 * k));
    painter.setFont(subFont);
    size_t legs = m_world0.size() - 1;
    drawShadowText(painter, QPointF(margin, margin + 100 * k),
                   QString("%1 leg%2 · %3 nm").arg(legs).arg(legs == 1 ? "" : "s")
                       .arg(m_totalDistM / 1852, 0, 'f', 1),
                   QColor(255, 255, 255, 220), k);

    // Current leg, while flying along
    if (u >= ZOOM_IN_END && u < LEGS_END) {
        const auto &a = pts[leg - 1], &b = pts[leg];
        double magBearing = SailedRoute::bearingDeg(a, b) - magneticDeclination(a.lat, a.lon);
        magBearing = std::fmod(magBearing + 360, 360);
        QFont legFont(FONT_FAMILY_LABEL);
        legFont.setPixelSize(int(40 * k));
        legFont.setBold(true);
        painter.setFont(legFont);
        double y = m_params.height - margin - 50 * k;
        drawShadowText(painter, QPointF(margin, y),
                       QString("Leg %1/%2  %3 → %4").arg(leg).arg(legs)
                           .arg(QString::fromStdString(a.name), QString::fromStdString(b.name)),
                       Qt::white, k);
        painter.setFont(subFont);
        drawShadowText(painter, QPointF(margin, y + 44 * k),
                       QString("%1 nm  %2°M").arg(SailedRoute::distanceM(a, b) / 1852, 0, 'f', 1)
                           .arg(int(std::lround(magBearing)) % 360, 3, 10, QChar('0')),
                       ROUTE_COLOR, k);
    }

    // Imagery credit
    QFont creditFont(FONT_FAMILY_LABEL);
    creditFont.setPixelSize(int(18 * k));
    painter.setFont(creditFont);
    QRectF box(0, 0, m_params.width - 20 * k, m_params.height - 12 * k);
    drawShadowText(painter, {}, QString::fromStdString(m_attribution), QColor(255, 255, 255, 200), k / 2,
                   Qt::AlignRight | Qt::AlignBottom, box);
}

bool RouteAnimationMaker::render(const std::filesystem::path &movPath, FfmpegProgressListener &progressListener) {
    std::filesystem::create_directories(movPath.parent_path());
    // Encode into a temporary file, so a stopped render never leaves a clip that looks complete
    std::filesystem::path partPath = movPath;
    partPath += ".part";

    FFMpeg ffmpeg;
    if (!ffmpeg.initializeEncoder(partPath.string(), m_params.width, m_params.height, m_params.fps, 0)) {
        std::cerr << "Failed to initialize encoder for " << partPath << std::endl;
        return false;
    }

    AVFrame *avFrame = av_frame_alloc();
    avFrame->format = AV_PIX_FMT_BGRA;
    avFrame->width = m_params.width;
    avFrame->height = m_params.height;
    if (av_frame_get_buffer(avFrame, 32) < 0) {
        av_frame_free(&avFrame);
        return false;
    }

    bool ok = true;
    const int N = frameCount();
    for (int i = 0; i < N && ok; i++) {
        QImage img = frame(i);
        if (av_frame_make_writable(avFrame) < 0 || !ffmpeg.copyQImageToAVFrame(img, avFrame) ||
            !ffmpeg.encodeFrame(avFrame)) {
            std::cerr << "Failed to encode frame " << i << std::endl;
            ok = false;
        }
        if (ok && progressListener.ffmpegProgress(uint64_t((i + 1) * 1000 / m_params.fps))) {
            ok = false;  // Stopped
        }
    }
    bool finalized = ffmpeg.finalizeEncoding();
    av_frame_free(&avFrame);

    if (ok && finalized) {
        std::filesystem::rename(partPath, movPath);
        std::cout << "Route animation: wrote " << movPath << std::endl;
        return true;
    }
    std::filesystem::remove(partPath);
    return false;
}
