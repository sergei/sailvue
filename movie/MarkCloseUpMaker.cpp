#include <QJsonObject>
#include <QPainterPath>
#include "MarkCloseUpMaker.h"
#include "ColorPalette.h"

static const QColor MARK_COLOR = POLAR_ARM_COLOR;

MarkCloseUpMaker::MarkCloseUpMaker(const SailedRoute &route, const std::string &markName, std::vector<RaceBoat> boats,
                                   double viewWidthM, int width, int height)
    : MapAnimation(width, height, 1, 1, 0), m_route(route), m_markName(markName), m_boats(std::move(boats)) {
    QPointF center;
    for (const auto &p: m_route.points()) {
        if (p.name == markName) {
            center = WebMercator::toWorld(p.lat, p.lon, 0);
            break;
        }
    }
    // The view is viewWidthM across
    double world0PerM = 256.0 / (40075016.686 * std::cos(WebMercator::yToLat(center.y(), 0) * M_PI / 180));
    double halfW = viewWidthM * world0PerM / 2, halfH = halfW * height / width;
    fitOverview({center - QPointF(halfW, halfH), center + QPointF(halfW, halfH)}, 0, 0);
}

bool MarkCloseUpMaker::loadMap(MapSource &source, const std::function<bool(int, int)> &progress) {
    return loadMosaic(source, m_overviewScale, progress);
}

RoutePoint MarkCloseUpMaker::positionAt(QPointF pixel) const {
    QPointF w = transformFor(m_overviewCenter, m_overviewScale).inverted().map(pixel);
    return {m_markName, WebMercator::yToLat(w.y(), 0), WebMercator::xToLon(w.x(), 0)};
}

QJsonObject MarkCloseUpMaker::geometry() const {
    return {{"centerX", m_overviewCenter.x()}, {"centerY", m_overviewCenter.y()}, {"scale", m_overviewScale},
            {"width", m_width}, {"height", m_height}};
}

RoutePoint MarkCloseUpMaker::positionAt(const QJsonObject &g, double fx, double fy) {
    double scale = g["scale"].toDouble(1);
    double x = g["centerX"].toDouble() + (fx - 0.5) * g["width"].toDouble() / scale;
    double y = g["centerY"].toDouble() + (fy - 0.5) * g["height"].toDouble() / scale;
    return {"", WebMercator::yToLat(y, 0), WebMercator::xToLon(x, 0)};
}

QImage MarkCloseUpMaker::frame(int) const {
    const double k = m_height / 600.0;
    QTransform t = transformFor(m_overviewCenter, m_overviewScale);
    auto toScreen = [&](double lat, double lon) { return t.map(WebMercator::toWorld(lat, lon, 0)); };

    QImage img(m_width, m_height, QImage::Format_ARGB32);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setRenderHint(QPainter::Antialiasing);
    drawMap(painter, t);

    // The course near the mark
    const auto &pts = m_route.points();
    QPolygonF course;
    for (const auto &p: pts) course << toScreen(p.lat, p.lon);
    painter.setPen(QPen(QColor(255, 255, 255, 110), 2 * k, Qt::DashLine));
    painter.drawPolyline(course);

    // Tracks, with a dot at each report: the reports are what the fit uses
    for (const auto &b: m_boats) {
        QColor c = b.color;
        c.setAlpha(255);
        QPolygonF line;
        for (const auto &p: b.track.points) line << toScreen(p.lat, p.lon);
        painter.setPen(QPen(c, (b.own ? 2.5 : 1.5) * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(line);
        if (!b.own) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(c);
            for (const auto &q: line) {
                if (img.rect().contains(q.toPoint())) painter.drawEllipse(q, 2 * k, 2 * k);
            }
            painter.setBrush(Qt::NoBrush);
        }
    }

    QFont font(FONT_FAMILY_LABEL);
    font.setPixelSize(int(20 * k));
    font.setBold(true);
    painter.setFont(font);
    for (const auto &p: pts) {
        if (p.name != m_markName) continue;
        // Where the GPX had it
        if (p.moved()) {
            QPointF g = toScreen(p.gpxLat, p.gpxLon);
            painter.setPen(QPen(Qt::white, 2 * k, Qt::DashLine));
            painter.drawLine(g, toScreen(p.lat, p.lon));
            painter.setPen(QPen(Qt::white, 2.5 * k));
            painter.drawEllipse(g, 8 * k, 8 * k);
            drawShadowText(painter, g + QPointF(12 * k, 20 * k), "GPX", Qt::white, k);
        }
        QPointF m = toScreen(p.lat, p.lon);
        painter.setPen(QPen(Qt::black, 2.5 * k));
        painter.setBrush(MARK_COLOR);
        painter.drawEllipse(m, 9 * k, 9 * k);
        painter.setBrush(Qt::NoBrush);
        drawShadowText(painter, m + QPointF(14 * k, -12 * k), QString::fromStdString(p.name), MARK_COLOR, k);
        break;
    }

    // Scale bar: 50 m
    double pxPerM = m_overviewScale * 256.0 / (40075016.686 * std::cos(WebMercator::yToLat(m_overviewCenter.y(), 0) * M_PI / 180));
    QPointF s0(20 * k, m_height - 24 * k), s1 = s0 + QPointF(50 * pxPerM, 0);
    painter.setPen(QPen(Qt::white, 3 * k));
    painter.drawLine(s0, s1);
    font.setPixelSize(int(16 * k));
    painter.setFont(font);
    drawShadowText(painter, s0 + QPointF(0, -8 * k), "50 m", Qt::white, k);
    drawCredit(painter);
    painter.end();
    return img;
}
