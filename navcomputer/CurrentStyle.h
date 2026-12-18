#ifndef SAILVUE_CURRENTSTYLE_H
#define SAILVUE_CURRENTSTYLE_H

#include <algorithm>
#include <string>
#include <QJsonObject>

// How the tidal current particles are drawn in a map clip.
// Saved with the race tracks (raceTracks.currents) and with the route animation (route.animation.currents).
struct CurrentStyle {
    bool show = true;                  // Also in projects saved before the currents
    std::string color = "#B3FFFFFF";   // #AARRGGBB: the alpha applies to all particles
    double density = 1.0;              // Particles on screen, relative to the default number
    double speed = 1.0;                // On-screen particle speed, relative to the default

    [[nodiscard]] QJsonObject toJson() const {
        return {{"show", show}, {"color", QString::fromStdString(color)}, {"density", density}, {"speed", speed}};
    }

    static CurrentStyle fromJson(const QJsonObject &json) {
        CurrentStyle s;
        s.show = json["show"].toBool(s.show);
        s.color = json["color"].toString(QString::fromStdString(s.color)).toStdString();
        s.density = std::clamp(json["density"].toDouble(s.density), 0.1, 5.0);
        s.speed = std::clamp(json["speed"].toDouble(s.speed), 0.1, 10.0);
        return s;
    }

    bool operator==(const CurrentStyle &o) const {
        return show == o.show && color == o.color && density == o.density && speed == o.speed;
    }
};

#endif //SAILVUE_CURRENTSTYLE_H
