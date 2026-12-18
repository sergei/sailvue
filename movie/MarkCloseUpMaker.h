#ifndef SAILVUE_MARKCLOSEUPMAKER_H
#define SAILVUE_MARKCLOSEUPMAKER_H

#include <string>
#include <vector>
#include "MapAnimation.h"
#include "RaceAnimationMaker.h"
#include "navcomputer/GpxRoute.h"

// A north-up close-up of one mark on the imagery, with the boats' tracks, the mark where it is now and,
// if it was moved, where the GPX had it. The user clicks on it to place the mark where the boats rounded it.
// With markName START_LINE it shows the start line instead, with the line pinged on the boat where the user
// moved an end.
class MarkCloseUpMaker : public MapAnimation {
public:
    static constexpr const char *START_LINE = "Start line";

    MarkCloseUpMaker(const SailedRoute &route, const std::string &markName, std::vector<RaceBoat> boats,
                     double viewWidthM, int width = 960, int height = 600, const StartLine &pingedLine = {},
                     const StartLineStyle &lineStyle = {});

    bool loadMap(MapSource &source, const std::function<bool(int, int)> &progress = {});
    [[nodiscard]] QImage frame(int idx = 0) const override;

    // The position of an image pixel
    [[nodiscard]] RoutePoint positionAt(QPointF pixel) const;
    // The view, so that positionAt can be done again later: {"centerX", "centerY" (world0), "scale", "width", "height"}
    [[nodiscard]] QJsonObject geometry() const;
    static RoutePoint positionAt(const QJsonObject &geometry, double fx, double fy);

private:
    SailedRoute m_route;
    std::string m_markName;
    std::vector<RaceBoat> m_boats;
    StartLine m_pingedLine;
    StartLine m_line;         // As drawn: the user's ends over the pinged ones
    StartLineStyle m_lineStyle;
};

#endif //SAILVUE_MARKCLOSEUPMAKER_H
