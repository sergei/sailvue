#include <cmath>
#include <QFile>
#include <QJsonArray>
#include <QXmlStreamReader>
#include "GpxRoute.h"

static RoutePoint readPoint(QXmlStreamReader &xml) {
    // Positioned on <wpt> or <rtept>
    RoutePoint p;
    p.lat = xml.attributes().value("lat").toDouble();
    p.lon = xml.attributes().value("lon").toDouble();
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("name")) {
            p.name = xml.readElementText().trimmed().toStdString();
        } else {
            xml.skipCurrentElement();
        }
    }
    return p;
}

bool GpxFile::load(const std::string &path, std::string &error) {
    m_routes.clear();
    m_waypoints.clear();

    QFile f(QString::fromStdString(path));
    if (!f.open(QIODevice::ReadOnly)) {
        error = "Cannot open " + path;
        return false;
    }

    QXmlStreamReader xml(&f);
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("gpx")) {
        error = path + " is not a GPX file";
        return false;
    }

    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("wpt")) {
            m_waypoints.push_back(readPoint(xml));
        } else if (xml.name() == QLatin1String("rte")) {
            GpxRoute route;
            while (xml.readNextStartElement()) {
                if (xml.name() == QLatin1String("name")) {
                    route.name = xml.readElementText().trimmed().toStdString();
                } else if (xml.name() == QLatin1String("rtept")) {
                    route.points.push_back(readPoint(xml));
                } else {
                    xml.skipCurrentElement();
                }
            }
            if (route.name.empty()) {
                route.name = "Route " + std::to_string(m_routes.size() + 1);
            }
            m_routes.push_back(route);
        } else {
            xml.skipCurrentElement();
        }
    }

    if (xml.hasError()) {
        error = path + ": " + xml.errorString().toStdString();
        return false;
    }
    if (m_routes.empty()) {
        error = path + " has no routes";
        return false;
    }
    return true;
}

const GpxRoute *GpxFile::findRoute(const std::string &name) const {
    for (const auto &r: m_routes) {
        if (r.name == name) return &r;
    }
    return nullptr;
}

const RoutePoint *GpxFile::findWaypoint(const std::string &name) const {
    for (const auto &w: m_waypoints) {
        if (w.name == name) return &w;
    }
    return nullptr;
}

SailedRoute::SailedRoute(const GpxRoute &route, const RoutePoint &start)
    : m_routeName(route.name), m_startName(start.name) {
    m_points.push_back(start);
    for (size_t i = 0; i < route.points.size(); i++) {
        const auto &p = route.points[i];
        if (i == 0 && distanceM(p, start) < 1) {
            continue;  // The route already begins at the start
        }
        m_points.push_back(p);
    }
}

static QJsonObject pointToJson(const RoutePoint &p) {
    QJsonObject j;
    j["name"] = QString::fromStdString(p.name);
    j["lat"] = p.lat;
    j["lon"] = p.lon;
    if (p.moved()) {
        j["gpxLat"] = p.gpxLat;
        j["gpxLon"] = p.gpxLon;
    }
    return j;
}

QJsonObject SailedRoute::toJson() const {
    QJsonObject json;
    json["routeName"] = QString::fromStdString(m_routeName);
    json["startName"] = QString::fromStdString(m_startName);
    QJsonArray points;
    for (const auto &p: m_points) {
        points.append(pointToJson(p));
    }
    json["points"] = points;

    QJsonObject anim;
    anim["durationSec"] = m_animation.durationSec;
    anim["rotationDeg"] = m_animation.rotationDeg;
    anim["currents"] = m_animation.currents.toJson();
    json["animation"] = anim;
    if (!m_startLine.empty()) json["startLine"] = m_startLine.toJson();
    return json;
}

SailedRoute SailedRoute::fromJson(const QJsonObject &json) {
    SailedRoute r;
    r.m_routeName = json["routeName"].toString().toStdString();
    r.m_startName = json["startName"].toString().toStdString();
    for (const auto &v: json["points"].toArray()) {
        QJsonObject j = v.toObject();
        RoutePoint p{j["name"].toString().toStdString(), j["lat"].toDouble(), j["lon"].toDouble()};
        if (j["gpxLat"].isDouble() && j["gpxLon"].isDouble()) {
            p.gpxLat = j["gpxLat"].toDouble();
            p.gpxLon = j["gpxLon"].toDouble();
        }
        r.m_points.push_back(p);
    }
    QJsonObject anim = json["animation"].toObject();
    r.m_animation.durationSec = anim["durationSec"].toDouble(r.m_animation.durationSec);
    r.m_animation.rotationDeg = anim["rotationDeg"].toDouble(r.m_animation.rotationDeg);
    // Optional: routes saved before the currents have none
    r.m_animation.currents = CurrentStyle::fromJson(anim["currents"].toObject());
    r.m_startLine = StartLine::fromJson(json["startLine"].toObject());
    return r;
}

void SailedRoute::setStartLineEnd(bool port, double lat, double lon) {
    if (port) {
        m_startLine.portLat = lat;
        m_startLine.portLon = lon;
    } else {
        m_startLine.stbdLat = lat;
        m_startLine.stbdLon = lon;
    }
}

double StartLine::lengthM() const {
    return valid() ? SailedRoute::distanceM({"", portLat, portLon}, {"", stbdLat, stbdLon}) : 0;
}

StartLine StartLine::over(const StartLine &fallback) const {
    StartLine l = fallback;
    if (hasPort()) {
        l.portLat = portLat;
        l.portLon = portLon;
    }
    if (hasStbd()) {
        l.stbdLat = stbdLat;
        l.stbdLon = stbdLon;
    }
    return l;
}

QJsonObject StartLine::toJson() const {
    QJsonObject j;
    if (hasPort()) {
        j["portLat"] = portLat;
        j["portLon"] = portLon;
    }
    if (hasStbd()) {
        j["stbdLat"] = stbdLat;
        j["stbdLon"] = stbdLon;
    }
    return j;
}

StartLine StartLine::fromJson(const QJsonObject &j) {
    StartLine l;
    if (j["portLat"].isDouble() && j["portLon"].isDouble()) {
        l.portLat = j["portLat"].toDouble();
        l.portLon = j["portLon"].toDouble();
    }
    if (j["stbdLat"].isDouble() && j["stbdLon"].isDouble()) {
        l.stbdLat = j["stbdLat"].toDouble();
        l.stbdLon = j["stbdLon"].toDouble();
    }
    return l;
}

bool StartLine::operator==(const StartLine &o) const {
    auto same = [](double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; };
    return same(portLat, o.portLat) && same(portLon, o.portLon) && same(stbdLat, o.stbdLat) && same(stbdLon, o.stbdLon);
}

bool SailedRoute::moveMark(const std::string &name, double lat, double lon) {
    bool found = false;
    for (auto &p: m_points) {
        if (p.name != name) continue;
        if (!p.moved()) {
            p.gpxLat = p.lat;
            p.gpxLon = p.lon;
        }
        p.lat = lat;
        p.lon = lon;
        found = true;
    }
    return found;
}

bool SailedRoute::resetMark(const std::string &name) {
    bool found = false;
    for (auto &p: m_points) {
        if (p.name != name) continue;
        if (p.moved()) {
            p.lat = p.gpxLat;
            p.lon = p.gpxLon;
            p.gpxLat = p.gpxLon = NAN;
        }
        found = true;
    }
    return found;
}

static constexpr double EARTH_RADIUS_M = 6371008.8;

double SailedRoute::distanceM(const RoutePoint &a, const RoutePoint &b) {
    double lat1 = a.lat * M_PI / 180, lat2 = b.lat * M_PI / 180;
    double dLat = lat2 - lat1;
    double dLon = (b.lon - a.lon) * M_PI / 180;
    double h = std::sin(dLat / 2) * std::sin(dLat / 2) +
               std::cos(lat1) * std::cos(lat2) * std::sin(dLon / 2) * std::sin(dLon / 2);
    return 2 * EARTH_RADIUS_M * std::asin(std::min(1.0, std::sqrt(h)));
}

double SailedRoute::bearingDeg(const RoutePoint &a, const RoutePoint &b) {
    double lat1 = a.lat * M_PI / 180, lat2 = b.lat * M_PI / 180;
    double dLon = (b.lon - a.lon) * M_PI / 180;
    double y = std::sin(dLon) * std::cos(lat2);
    double x = std::cos(lat1) * std::sin(lat2) - std::sin(lat1) * std::cos(lat2) * std::cos(dLon);
    double deg = std::atan2(y, x) * 180 / M_PI;
    return std::fmod(deg + 360, 360);
}
