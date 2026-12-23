#include <cmath>
#include <iostream>
#include <QDate>
#include <QPainter>
#include <QPainterPath>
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

static const QColor ROUTE_COLOR = POLAR_ARM_COLOR;
static const QColor BOAT_COLOR = POLAR_HISTORY_COLOR;

static double smooth(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

static QPointF lerp(QPointF a, QPointF b, double f) {
    return a + (b - a) * f;
}

static double magneticDeclination(double lat, double lon) {
    QDate d = QDate::currentDate();
    return computeMagDecl(lat, lon, d.year() + (d.dayOfYear() - 1) / double(d.daysInYear()));
}

RouteAnimationMaker::RouteAnimationMaker(const SailedRoute &route, const RouteAnimationParams &params)
    : MapAnimation(params.width, params.height, params.fps, params.durationSec, params.rotationDeg),
      m_route(route), m_params(params) {
    const auto &pts = m_route.points();
    for (size_t i = 0; i < pts.size(); i++) {
        m_world0.push_back(WebMercator::toWorld(pts[i].lat, pts[i].lon, 0));
        m_cumDistM.push_back(i == 0 ? 0 : m_cumDistM.back() + SailedRoute::distanceM(pts[i - 1], pts[i]));
    }
    m_totalDistM = m_cumDistM.empty() ? 0 : m_cumDistM.back();
    // Once, not per frame: the magnetic model reads its coefficients from a file on every call
    for (size_t i = 1; i < pts.size(); i++) {
        double mag = SailedRoute::bearingDeg(pts[i - 1], pts[i]) - magneticDeclination(pts[i - 1].lat, pts[i - 1].lon);
        m_legMagBearingDeg.push_back(std::fmod(mag + 360, 360));
    }
    fitOverview(m_world0, OVERVIEW_MARGIN, MIN_COURSE_SIZE_M);
    m_overview = {m_overviewCenter, m_overviewScale};
    m_closeScale = m_overviewScale * CLOSE_ZOOM;
}

std::filesystem::path RouteAnimationMaker::clipPath(const std::filesystem::path &produceFolder) {
    return produceFolder / "30-ROUTE" / "route.mov";
}

bool RouteAnimationMaker::loadMap(MapSource &source, const std::function<bool(int, int)> &progress) {
    return loadMosaic(source, m_closeScale, progress);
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

double RouteAnimationMaker::clipFraction(int idx) const {
    const int N = frameCount();
    return double(std::clamp(idx, 0, N - 1)) / (N - 1);
}

QTransform RouteAnimationMaker::transformAt(int idx) const {
    double progress = 0;
    Camera cam = cameraAt(clipFraction(idx), progress);
    return transformFor(cam.center, cam.scale);
}

std::pair<int64_t, int64_t> RouteAnimationMaker::currentsWindow() const {
    if (m_params.gunUtcMs < 0 || m_params.vmcKn <= 0) return {1, 0};
    return {m_params.gunUtcMs, m_params.gunUtcMs + int64_t(std::llround(m_totalDistM / (m_params.vmcKn * 1852 / 3600) * 1000))};
}

int64_t RouteAnimationMaker::currentsUtcAt(int idx) const {
    auto [from, to] = currentsWindow();
    if (from > to) return 0;
    double progress = 0;
    (void) cameraAt(clipFraction(idx), progress);   // Only for the progress
    return from + int64_t(std::llround(progress * double(to - from)));
}

QImage RouteAnimationMaker::frame(int idx) const {
    double u = clipFraction(idx);
    double progress = 0;
    Camera cam = cameraAt(u, progress);
    QTransform t = transformFor(cam.center, cam.scale);

    QImage img(m_params.width, m_params.height, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setRenderHint(QPainter::Antialiasing);
    drawMap(painter, t);
    drawCurrents(painter, idx);
    drawOverlay(painter, t, progress, u);
    painter.end();
    return img;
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
        double magBearing = m_legMagBearingDeg[leg - 1];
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

    drawCredit(painter);
}
