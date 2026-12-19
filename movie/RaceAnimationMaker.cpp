#include <algorithm>
#include <cmath>
#include <QPainterPath>
#include "RaceAnimationMaker.h"
#include "ColorPalette.h"
#include "navcomputer/RaceTrackFilter.h"

static constexpr double OVERVIEW_MARGIN = 0.08;
static constexpr double MIN_AREA_SIZE_M = 600;
static constexpr double HOLD_START = 0.04;   // Clip fraction held on the first race time
static constexpr double HOLD_END = 0.10;     // and on the last one
static constexpr double NEAR_COURSE_M = 1000; // Track points framed with the course

static const QColor COURSE_COLOR = POLAR_ARM_COLOR;

RaceAnimationMaker::RaceAnimationMaker(const SailedRoute &route, std::vector<RaceBoat> boats,
                                       std::vector<RaceLegendEntry> legend, const RaceAnimationParams &params)
    : MapAnimation(params.width, params.height, params.fps, params.durationSec, params.rotationDeg),
      m_route(route), m_boats(std::move(boats)), m_legend(std::move(legend)), m_params(params) {
    // Our boat is drawn on top of the others
    std::stable_partition(m_boats.begin(), m_boats.end(), [](const RaceBoat &b) { return !b.own; });

    std::vector<QPointF> area;
    for (const auto &p: m_route.points()) {
        m_course0.push_back(WebMercator::toWorld(p.lat, p.lon, 0));
        area.push_back(m_course0.back());
    }
    // The tracks near the course, as they are shown: a boat that sails off is left to leave the frame
    const double lat0 = m_route.points().empty() ? 0 : m_route.points().front().lat;
    const double world0PerM = 256.0 / (40075016.686 * std::cos(lat0 * M_PI / 180));
    const double nearW0 = NEAR_COURSE_M * world0PerM;
    auto nearCourse = [&](QPointF w) {
        for (size_t i = 0; i + 1 < m_course0.size(); i++) {
            QPointF a = m_course0[i], d = m_course0[i + 1] - a;
            double len2 = QPointF::dotProduct(d, d);
            double f = len2 > 0 ? std::clamp(QPointF::dotProduct(w - a, d) / len2, 0.0, 1.0) : 0.0;
            QPointF c = a + d * f;
            if (std::hypot(w.x() - c.x(), w.y() - c.y()) <= nearW0) return true;
        }
        return m_course0.size() == 1 && std::hypot(w.x() - m_course0[0].x(), w.y() - m_course0[0].y()) <= nearW0;
    };
    if (m_params.startLine.valid()) {
        area.push_back(WebMercator::toWorld(m_params.startLine.portLat, m_params.startLine.portLon, 0));
        area.push_back(WebMercator::toWorld(m_params.startLine.stbdLat, m_params.startLine.stbdLon, 0));
    }
    for (const auto &b: m_boats) {
        for (const auto &p: b.track.points) {
            if (int64_t(p.utcMs) < m_params.startUtcMs) continue;
            QPointF w = WebMercator::toWorld(p.lat, p.lon, 0);
            if (nearCourse(w)) area.push_back(w);
        }
    }
    fitOverview(area, OVERVIEW_MARGIN, MIN_AREA_SIZE_M);
}

std::filesystem::path RaceAnimationMaker::clipPath(const std::filesystem::path &produceFolder) {
    return produceFolder / "35-RACE" / "race.mov";
}

bool RaceAnimationMaker::loadMap(MapSource &source, const std::function<bool(int, int)> &progress) {
    return loadMosaic(source, m_overviewScale, progress);
}

int64_t RaceAnimationMaker::utcAt(int idx) const {
    const int N = frameCount();
    double u = double(std::clamp(idx, 0, N - 1)) / (N - 1);
    double f = std::clamp((u - HOLD_START) / (1 - HOLD_START - HOLD_END), 0.0, 1.0);
    return m_params.startUtcMs + int64_t(std::llround(f * double(m_params.endUtcMs - m_params.startUtcMs)));
}

double RaceAnimationMaker::clipSecAt(int64_t utcMs) const {
    const int N = frameCount();
    const double span = double(m_params.endUtcMs - m_params.startUtcMs);
    double f = span > 0 ? std::clamp(double(utcMs - m_params.startUtcMs) / span, 0.0, 1.0) : 0.0;
    double u = HOLD_START + f * (1 - HOLD_START - HOLD_END);
    return u * (N - 1) / m_fps;
}

QImage RaceAnimationMaker::frame(int idx) const {
    QTransform t = overviewTransform();
    int64_t utc = utcAt(idx);

    QImage img(m_width, m_height, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&img);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setRenderHint(QPainter::Antialiasing);
    drawMap(painter, t);
    drawCurrents(painter, idx);
    drawCourse(painter, t);
    for (const auto &b: m_boats) drawBoat(painter, t, b, utc);
    drawLabels(painter, utc);
    drawCredit(painter);
    painter.end();
    return img;
}

void drawStartLine(QPainter &painter, QPointF port, QPointF stbd, const StartLineStyle &style, double k) {
    if (!style.show) return;
    QColor color(QString::fromStdString(style.color));
    if (!color.isValid()) color = Qt::white;
    // The color's alpha applies to the line and its ends as one, so they don't add up where they overlap
    const double alpha = color.alphaF();
    color.setAlpha(255);
    painter.save();
    painter.setOpacity(painter.opacity() * alpha);
    const double w = style.widthPx * k;
    painter.setPen(QPen(QColor(0, 0, 0, 140), w + 3 * k, Qt::SolidLine, Qt::FlatCap));
    painter.drawLine(port, stbd);
    painter.setPen(QPen(color, w, Qt::SolidLine, Qt::FlatCap));
    painter.drawLine(port, stbd);
    // The ends: the pin a round buoy, the committee boat a square
    const double r = std::max(w * 0.9, 6 * k);
    painter.setPen(QPen(QColor(0, 0, 0, 200), 2 * k));
    painter.setBrush(color);
    painter.drawEllipse(port, r, r);
    painter.drawRect(QRectF(stbd - QPointF(r, r), stbd + QPointF(r, r)));
    painter.restore();
}

void RaceAnimationMaker::drawCourse(QPainter &painter, const QTransform &t) const {
    const double k = this->k();
    if (m_course0.size() < 2) return;
    QPolygonF s;
    for (const auto &w: m_course0) s << t.map(w);
    painter.setPen(QPen(QColor(255, 255, 255, 110), 3 * k, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(s);
    if (const auto &l = m_params.startLine; l.valid()) {
        drawStartLine(painter, t.map(WebMercator::toWorld(l.portLat, l.portLon, 0)),
                      t.map(WebMercator::toWorld(l.stbdLat, l.stbdLon, 0)), m_params.startLineStyle, k);
    }

    QFont labelFont(FONT_FAMILY_LABEL);
    labelFont.setPixelSize(int(24 * k));
    labelFont.setBold(true);
    painter.setFont(labelFont);
    std::vector<QPointF> labelled;
    const auto &pts = m_route.points();
    for (int i = 0; i < s.size(); i++) {
        painter.setPen(QPen(QColor(0, 0, 0, 200), 3 * k));
        painter.setBrush(COURSE_COLOR);
        painter.drawEllipse(s[i], 8 * k, 8 * k);
        // A mark rounded twice, or a start that is also the finish, gets one label
        bool dup = std::any_of(labelled.begin(), labelled.end(),
                               [&](const QPointF &l) { return QLineF(l, s[i]).length() < 5 * k; });
        if (!dup && !pts[i].name.empty()) {
            drawShadowText(painter, s[i] + QPointF(14 * k, -12 * k), QString::fromStdString(pts[i].name),
                           Qt::white, k);
            labelled.push_back(s[i]);
        }
    }
    painter.setBrush(Qt::NoBrush);
}

void RaceAnimationMaker::drawBoat(QPainter &painter, const QTransform &t, const RaceBoat &boat, int64_t utcMs) const {
    const double k = this->k();
    const auto &pts = boat.track.points;
    if (pts.empty() || utcMs < int64_t(pts.front().utcMs)) return;
    const auto maxGapMs = uint64_t(m_params.maxGapMin * 60000);
    const auto tailStart = utcMs - int64_t(m_params.tailMin * 60000);
    auto toScreen = [&](double lat, double lon) { return t.map(WebMercator::toWorld(lat, lon, 0)); };
    // The color's alpha makes the whole boat transparent: draw it opaque with the painter's opacity
    const double alpha = boat.color.alphaF();
    QColor color = boat.color;
    color.setAlpha(255);
    painter.setOpacity(alpha);

    // The track so far, split at gaps; faint before the tail, bright in it
    QPolygonF faint, bright;
    QColor faintColor = color;
    faintColor.setAlpha(boat.own ? 110 : 70);
    auto flush = [&]() {
        if (faint.size() > 1) {
            painter.setPen(QPen(faintColor, (boat.own ? 3 : 2) * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(faint);
        }
        if (bright.size() > 1) {
            painter.setPen(QPen(QColor(0, 0, 0, 110), (boat.own ? 8 : 6) * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(bright);
            painter.setPen(QPen(color, (boat.own ? 5 : 3.5) * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(bright);
        }
        faint.clear();
        bright.clear();
    };
    // Only the race shown in the clip: no pre-start wandering from before it
    for (size_t i = 0; i < pts.size() && int64_t(pts[i].utcMs) <= utcMs; i++) {
        if (int64_t(pts[i].utcMs) < m_params.startUtcMs) continue;
        if (i > 0 && pts[i].utcMs - pts[i - 1].utcMs > maxGapMs) flush();
        QPointF s = toScreen(pts[i].lat, pts[i].lon);
        if (int64_t(pts[i].utcMs) < tailStart) {
            faint << s;
        } else {
            if (bright.isEmpty() && !faint.isEmpty()) bright << faint.back();
            bright << s;
        }
    }

    double lat, lon;
    bool visible = AisTracks::positionAt(boat.track, uint64_t(utcMs), maxGapMs, lat, lon);
    // Boats sail on after their finish; only when its data ends (out of AIS range) does a boat stay where it
    // was last seen, faded
    bool ended = utcMs > int64_t(pts.back().utcMs);
    if (ended) {
        lat = pts.back().lat;
        lon = pts.back().lon;
        visible = int64_t(pts.back().utcMs) >= m_params.startUtcMs;
    }
    QPointF pos;
    if (visible) {
        pos = toScreen(lat, lon);
        if (m_params.tailMin <= 0) {
            faint << pos;  // No tail: the whole track is faint
        } else {
            // Now is always in the tail
            if (bright.isEmpty() && !faint.isEmpty()) bright << faint.back();
            bright << pos;
        }
    }
    flush();
    if (!visible) {
        painter.setOpacity(1.0);
        return;
    }

    // Heading: where the boat came from in the last 30 s, else its last course over ground
    QPointF dir(0, -1);
    double plat, plon;
    bool haveDir = false;
    const int64_t headingUtc = ended ? int64_t(pts.back().utcMs) : utcMs;
    if (AisTracks::positionAt(boat.track, uint64_t(headingUtc - 30000), maxGapMs, plat, plon)) {
        QPointF d = pos - toScreen(plat, plon);
        double len = std::hypot(d.x(), d.y());
        if (len > 0.5) {
            dir = d / len;
            haveDir = true;
        }
    }
    if (!haveDir) {
        auto it = std::upper_bound(pts.begin(), pts.end(), uint64_t(headingUtc),
                                   [](uint64_t v, const AisPoint &p) { return v < p.utcMs; });
        if (it != pts.begin() && (it - 1)->cogDeg >= 0) {
            QPointF ahead = toScreen((it - 1)->lat + 0.001 * std::cos((it - 1)->cogDeg * M_PI / 180),
                                     (it - 1)->lon + 0.001 * std::sin((it - 1)->cogDeg * M_PI / 180));
            QPointF here = toScreen((it - 1)->lat, (it - 1)->lon);
            QPointF d = ahead - here;
            double len = std::hypot(d.x(), d.y());
            if (len > 0) dir = d / len;
        }
    }

    double size = (boat.own ? 1.5 : 1.0) * k;
    QPointF perp(-dir.y(), dir.x());
    QPolygonF tri;
    tri << pos + dir * 20 * size << pos - dir * 10 * size + perp * 10 * size << pos - dir * 10 * size - perp * 10 * size;
    painter.setOpacity(alpha * (ended ? 0.55 : 1.0));
    painter.setPen(QPen(boat.own ? Qt::white : QColor(0, 0, 0, 200), 2.5 * k, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(color);
    painter.drawPolygon(tri);
    painter.setBrush(Qt::NoBrush);

    if ((boat.own || boat.showName) && !boat.track.name.empty()) {
        QFont f(FONT_FAMILY_LABEL);
        f.setPixelSize(int((boat.own ? 28 : 20) * k));
        f.setBold(boat.own);
        painter.setFont(f);
        drawShadowText(painter, pos + QPointF((boat.own ? 22 : 14) * k, (boat.own ? 10 : 7) * k),
                       QString::fromStdString(boat.track.name), Qt::white, k);
    }
    painter.setOpacity(1.0);
}

static QString raceClock(int64_t msSinceGun) {
    int64_t s = std::llabs(msSinceGun) / 1000;
    return QString("%1%2:%3:%4").arg(msSinceGun < 0 ? "−" : "")
        .arg(s / 3600).arg((s / 60) % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

void RaceAnimationMaker::drawLabels(QPainter &painter, int64_t utcMs) const {
    const double k = this->k();
    const double margin = 48 * k;

    QFont titleFont(FONT_FAMILY_LABEL);
    titleFont.setPixelSize(int(52 * k));
    titleFont.setBold(true);
    painter.setFont(titleFont);
    drawShadowText(painter, QPointF(margin, margin + 52 * k), QString::fromStdString(m_route.routeName()), Qt::white, k);

    // Race clock: time since the gun
    QFont clockFont(FONT_FAMILY_LABEL);
    clockFont.setPixelSize(int(44 * k));
    clockFont.setBold(true);
    painter.setFont(clockFont);
    drawShadowText(painter, QPointF(margin, margin + 110 * k), raceClock(utcMs - m_params.gunUtcMs), COURSE_COLOR, k);

    // Legend, bottom left
    QFont legendFont(FONT_FAMILY_LABEL);
    legendFont.setPixelSize(int(28 * k));
    painter.setFont(legendFont);
    double y = m_height - margin - (double(m_legend.size()) - 1) * 40 * k;
    for (const auto &e: m_legend) {
        painter.setPen(QPen(QColor(0, 0, 0, 200), 2 * k));
        painter.setBrush(e.color);
        painter.drawRoundedRect(QRectF(margin, y - 20 * k, 26 * k, 20 * k), 4 * k, 4 * k);
        painter.setBrush(Qt::NoBrush);
        drawShadowText(painter, QPointF(margin + 38 * k, y), QString::fromStdString(e.name), Qt::white, k);
        y += 40 * k;
    }
}

RaceAnimationPlan planRaceAnimation(const SailedRoute &route, const std::vector<AisTrack> &tracks,
                                    const std::vector<AisPoint> &ownTrack, const RaceTracksSettings &settings,
                                    int64_t gunUtcMs, int64_t raceEndUtcMs, const StartLine &pingedLine) {
    static const int64_t LEAD_MS = 120000;   // Shown before the first start and after the last finish

    RaceAnimationPlan plan;
    RaceTrackFilterParams fp;
    fp.gunUtcMs = gunUtcMs;
    fp.startBeforeMin = settings.startBeforeMin;
    fp.startAfterMin = settings.startAfterMin;
    auto results = RaceTrackFilter::evaluate(tracks, route, fp, ownTrack);

    std::string ownName = settings.ownName;
    for (size_t i = 0; i < tracks.size() && ownName.empty(); i++) {
        if (results[i].own) ownName = tracks[i].name;
    }
    if (ownName.empty()) ownName = "Our boat";

    int64_t first = INT64_MAX, last = INT64_MIN;
    auto account = [&](const BoatRaceResult &r) {
        if (r.started) first = std::min(first, r.startUtcMs);
        if (r.finished) last = std::max(last, r.finishUtcMs);
    };

    std::vector<bool> groupUsed(settings.groups.size(), false);
    for (size_t i = 0; i < tracks.size(); i++) {
        auto it = settings.boats.find(tracks[i].mmsi);
        if (it == settings.boats.end() || results[i].own) continue;  // Our boat comes from the GPS
        int group = std::clamp(it->second, 0, int(settings.groups.size()) - 1);
        if (group < 0) continue;
        groupUsed[group] = true;
        RaceBoat b{tracks[i], QColor(QString::fromStdString(settings.groups[group].color)), false};
        b.showName = settings.groups[group].showNames;
        plan.boats.push_back(b);
        account(results[i]);
    }

    if (ownTrack.size() > 1) {
        AisTrack own{0, ownName, -1, ownTrack};
        auto r = RaceTrackFilter::evaluate(own, route, fp);
        RaceBoat b{own, QColor(QString::fromStdString(settings.ownColor)), true};
        plan.boats.push_back(b);
        account(r);
        plan.legend.push_back({ownName, b.color});
    }
    for (size_t g = 0; g < settings.groups.size(); g++) {
        if (groupUsed[g]) plan.legend.push_back({settings.groups[g].name, QColor(QString::fromStdString(settings.groups[g].color))});
    }

    auto &p = plan.params;
    p.durationSec = settings.durationSec;
    p.tailMin = std::max(0.0, settings.tailMin);
    p.rotationDeg = route.animation().rotationDeg;
    p.gunUtcMs = gunUtcMs;
    p.startLineStyle = settings.startLine;
    p.currents = settings.currents;
    if (settings.startLine.show) p.startLine = route.startLine().over(pingedLine);
    p.startUtcMs = first != INT64_MAX ? first - LEAD_MS : gunUtcMs;
    p.endUtcMs = last != INT64_MIN ? std::min(last + LEAD_MS, raceEndUtcMs) : raceEndUtcMs;
    if (p.endUtcMs <= p.startUtcMs) p.endUtcMs = p.startUtcMs + 60000;

    if (plan.boats.empty()) plan.message = "No boats to show: pick some, or check the start window";
    return plan;
}
