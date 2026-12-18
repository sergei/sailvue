#include <QJsonObject>
#include <QPainterPath>
#include "MarkCloseUpMaker.h"
#include "ColorPalette.h"

static const QColor MARK_COLOR = POLAR_ARM_COLOR;

MarkCloseUpMaker::MarkCloseUpMaker(const SailedRoute &route, const std::string &markName, std::vector<RaceBoat> boats,
                                   double viewWidthM, int width, int height, const StartLine &pingedLine,
                                   const StartLineStyle &lineStyle)
    : MapAnimation(width, height, 1, 1, 0), m_route(route), m_markName(markName), m_boats(std::move(boats)),
      m_pingedLine(pingedLine), m_line(route.startLine().over(pingedLine)), m_lineStyle(lineStyle) {
    m_lineStyle.show = true;
    QPointF center;
    const std::string &centerMark = markName == START_LINE ? m_route.startName() : markName;
    for (const auto &p: m_route.points()) {
        if (p.name == centerMark) {
            center = WebMercator::toWorld(p.lat, p.lon, 0);
            break;
        }
    }
    if (markName == START_LINE) {
        // The line's middle, or the end that is known
        if (m_line.valid()) {
            center = (WebMercator::toWorld(m_line.portLat, m_line.portLon, 0) +
                      WebMercator::toWorld(m_line.stbdLat, m_line.stbdLon, 0)) / 2;
        } else if (m_line.hasPort()) {
            center = WebMercator::toWorld(m_line.portLat, m_line.portLon, 0);
        } else if (m_line.hasStbd()) {
            center = WebMercator::toWorld(m_line.stbdLat, m_line.stbdLon, 0);
        }
        // The whole line fits, with room around it
        viewWidthM = std::max(viewWidthM, m_line.lengthM() * 1.6 * width / height);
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

    // The start line, as the race animation draws it
    const bool lineView = m_markName == START_LINE;
    if (m_line.valid()) {
        drawStartLine(painter, toScreen(m_line.portLat, m_line.portLon), toScreen(m_line.stbdLat, m_line.stbdLon),
                      m_lineStyle, k);
    }
    if (lineView) {
        const StartLine &user = m_route.startLine();
        auto end = [&](bool known, double lat, double lon, bool moved, double pLat, double pLon, const char *name) {
            if (!known) return;
            QPointF e = toScreen(lat, lon);
            if (moved) {
                QPointF g = toScreen(pLat, pLon);
                painter.setPen(QPen(Qt::white, 2 * k, Qt::DashLine));
                painter.drawLine(g, e);
                painter.setPen(QPen(Qt::white, 2.5 * k));
                painter.drawEllipse(g, 8 * k, 8 * k);
                drawShadowText(painter, g + QPointF(12 * k, 20 * k), "pinged", Qt::white, k);
            }
            drawShadowText(painter, e + QPointF(14 * k, -12 * k), name, MARK_COLOR, k);
        };
        // An end is shown as moved when the user placed it away from where it was pinged
        auto movedPort = user.hasPort() && m_pingedLine.hasPort() &&
                         (user.portLat != m_pingedLine.portLat || user.portLon != m_pingedLine.portLon);
        auto movedStbd = user.hasStbd() && m_pingedLine.hasStbd() &&
                         (user.stbdLat != m_pingedLine.stbdLat || user.stbdLon != m_pingedLine.stbdLon);
        end(m_line.hasPort(), m_line.portLat, m_line.portLon, movedPort, m_pingedLine.portLat, m_pingedLine.portLon, "Port");
        end(m_line.hasStbd(), m_line.stbdLat, m_line.stbdLon, movedStbd, m_pingedLine.stbdLat, m_pingedLine.stbdLon, "Stbd");
        if (m_line.hasPort() != m_line.hasStbd()) {
            // One end only: show it so the user can place the other
            QPointF e = m_line.hasPort() ? toScreen(m_line.portLat, m_line.portLon) : toScreen(m_line.stbdLat, m_line.stbdLon);
            painter.setPen(QPen(Qt::black, 2 * k));
            painter.setBrush(MARK_COLOR);
            painter.drawEllipse(e, 7 * k, 7 * k);
            painter.setBrush(Qt::NoBrush);
        }
    }
    for (const auto &p: pts) {
        if (lineView) break;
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
