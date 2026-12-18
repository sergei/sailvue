#include <algorithm>
#include <QJsonArray>
#include "RaceTracksSettings.h"

QJsonObject RaceTracksSettings::toJson() const {
    QJsonObject json;
    json["startBeforeMin"] = startBeforeMin;
    json["startAfterMin"] = startAfterMin;
    json["durationSec"] = durationSec;
    json["tailMin"] = tailMin;
    json["ownName"] = QString::fromStdString(ownName);
    json["ownColor"] = QString::fromStdString(ownColor);
    QJsonArray groupsJson;
    for (const auto &g: groups) {
        groupsJson.append(QJsonObject{{"name", QString::fromStdString(g.name)},
                                      {"color", QString::fromStdString(g.color)},
                                      {"showNames", g.showNames}});
    }
    json["groups"] = groupsJson;
    QJsonArray boatsJson;
    for (const auto &[mmsi, group]: boats) {
        boatsJson.append(QJsonObject{{"mmsi", qint64(mmsi)}, {"group", group}});
    }
    json["boats"] = boatsJson;
    json["selectionMade"] = selectionMade;
    json["startLine"] = QJsonObject{{"show", startLine.show}, {"color", QString::fromStdString(startLine.color)},
                                    {"widthPx", startLine.widthPx}};
    json["currents"] = currents.toJson();
    return json;
}

RaceTracksSettings RaceTracksSettings::fromJson(const QJsonObject &json) {
    RaceTracksSettings s;
    s.startBeforeMin = json["startBeforeMin"].toDouble(s.startBeforeMin);
    s.startAfterMin = json["startAfterMin"].toDouble(s.startAfterMin);
    s.durationSec = json["durationSec"].toDouble(s.durationSec);
    s.tailMin = json["tailMin"].toDouble(s.tailMin);
    s.ownName = json["ownName"].toString().toStdString();
    s.ownColor = json["ownColor"].toString(QString::fromStdString(s.ownColor)).toStdString();
    if (json["groups"].isArray() && !json["groups"].toArray().isEmpty()) {
        s.groups.clear();
        for (const auto &g: json["groups"].toArray()) {
            s.groups.push_back({g.toObject()["name"].toString().toStdString(),
                                g.toObject()["color"].toString("#4FC3F7").toStdString(),
                                g.toObject()["showNames"].toBool(false)});
        }
    }
    for (const auto &b: json["boats"].toArray()) {
        int group = b.toObject()["group"].toInt();
        if (group < 0 || group >= int(s.groups.size())) group = 0;
        s.boats[uint32_t(b.toObject()["mmsi"].toInteger())] = group;
    }
    s.selectionMade = json["selectionMade"].toBool(false);
    QJsonObject line = json["startLine"].toObject();
    s.startLine.show = line["show"].toBool(s.startLine.show);
    s.startLine.color = line["color"].toString(QString::fromStdString(s.startLine.color)).toStdString();
    s.startLine.widthPx = std::clamp(line["widthPx"].toDouble(s.startLine.widthPx), 0.5, 40.0);
    // Optional: projects made before the currents have none
    s.currents = CurrentStyle::fromJson(json["currents"].toObject());
    return s;
}

bool RaceTracksSettings::operator==(const RaceTracksSettings &o) const {
    auto sameGroups = groups.size() == o.groups.size() &&
                      std::equal(groups.begin(), groups.end(), o.groups.begin(),
                                 [](const RaceTrackGroup &a, const RaceTrackGroup &b) {
                                     return a.name == b.name && a.color == b.color && a.showNames == b.showNames;
                                 });
    return startBeforeMin == o.startBeforeMin && startAfterMin == o.startAfterMin && durationSec == o.durationSec &&
           tailMin == o.tailMin &&
           ownName == o.ownName && ownColor == o.ownColor && sameGroups && boats == o.boats &&
           selectionMade == o.selectionMade && startLine == o.startLine && currents == o.currents;
}
