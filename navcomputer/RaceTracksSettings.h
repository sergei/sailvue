#ifndef SAILVUE_RACETRACKSSETTINGS_H
#define SAILVUE_RACETRACKSSETTINGS_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <QJsonObject>
#include "CurrentStyle.h"

// A group of boats drawn in one color, made by the user
struct RaceTrackGroup {
    std::string name;
    std::string color;       // #RRGGBB, or #AARRGGBB when transparent
    bool showNames = false;  // Names next to the boats
};

// How the start line is drawn
struct StartLineStyle {
    bool show = true;
    std::string color = "#FFFFFF";   // #AARRGGBB when transparent
    double widthPx = 4;              // At 1080p, scaled with the clip

    bool operator==(const StartLineStyle &o) const { return show == o.show && color == o.color && widthPx == o.widthPx; }
};

// The race animation's choices, saved in the project under "raceTracks".
// The AIS tracks themselves are not saved: they are read from the YDVR files and cached.
struct RaceTracksSettings {
    // One gun: a boat must leave the start between gun - startBeforeMin and gun + startAfterMin
    double startBeforeMin = 15;
    double startAfterMin = 30;
    double durationSec = 300;
    double tailMin = 5;                // Bright tail behind each boat, in race minutes; 0: none
    std::string ownName;               // Shown next to our boat; empty: the AIS name, if our transponder is heard
    std::string ownColor = "#FF8C00";  // Orange; #AARRGGBB when transparent
    std::vector<RaceTrackGroup> groups{{"Fleet", "#4FC3F7"}};
    std::map<uint32_t, int> boats;     // Selected boats: MMSI -> group index
    StartLineStyle startLine;
    CurrentStyle currents;             // Tidal current particles

    // The user has picked the boats: an empty selection made by the user is kept as such
    bool selectionMade = false;

    [[nodiscard]] QJsonObject toJson() const;
    static RaceTracksSettings fromJson(const QJsonObject &json);
    bool operator==(const RaceTracksSettings &o) const;
};

#endif //SAILVUE_RACETRACKSSETTINGS_H
