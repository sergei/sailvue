#ifndef SAILVUE_RACEANIMATIONMAKER_H
#define SAILVUE_RACEANIMATIONMAKER_H

#include <filesystem>
#include <string>
#include <vector>
#include <QColor>
#include "MapAnimation.h"
#include "navcomputer/AisTrack.h"
#include "navcomputer/GpxRoute.h"
#include "navcomputer/RaceTracksSettings.h"

// A boat drawn in the race animation
struct RaceBoat {
    AisTrack track;
    QColor color;       // Its alpha makes the boat and its track transparent
    bool own = false;   // Drawn last, larger, always with its name
    bool showName = false;
};

// A line of the legend: a group of boats and its color
struct RaceLegendEntry {
    std::string name;
    QColor color;
};

struct RaceAnimationParams {
    int width = 1920;
    int height = 1080;
    double fps = 30;
    double durationSec = 300;
    double rotationDeg = 0;      // Bearing (true) that points up, as in the route animation
    int64_t gunUtcMs = 0;
    int64_t startUtcMs = 0;      // Race time shown in the clip
    int64_t endUtcMs = 0;
    double tailMin = 5;          // Bright tail behind each boat; the rest of its track is faint
    double maxGapMin = 10;       // A boat is hidden in longer gaps between AIS reports
    StartLine startLine;         // Drawn when valid
    StartLineStyle startLineStyle;
    CurrentStyle currents;
};

// The start line between its screen ends, as styled; k scales the width (1 at 1080p)
void drawStartLine(QPainter &painter, QPointF port, QPointF stbd, const StartLineStyle &style, double k);

// Renders the race on satellite imagery from a fixed overview: the course, and every boat moving
// along its AIS track with race time compressed into the clip.
class RaceAnimationMaker : public MapAnimation {
public:
    RaceAnimationMaker(const SailedRoute &route, std::vector<RaceBoat> boats, std::vector<RaceLegendEntry> legend,
                       const RaceAnimationParams &params);

    bool loadMap(MapSource &source, const std::function<bool(int, int)> &progress = {});

    [[nodiscard]] QImage frame(int idx) const override;
    // Race time shown in frame idx
    [[nodiscard]] int64_t utcAt(int idx) const;
    // Where race time utcMs is shown in the clip, in seconds from its start: the inverse of utcAt. Times
    // before the start or after the end are where the clip holds on them, its first and last race frames.
    [[nodiscard]] double clipSecAt(int64_t utcMs) const;
    [[nodiscard]] double clipDurationSec() const { return frameCount() / m_fps; }
    [[nodiscard]] int64_t startUtcMs() const { return m_params.startUtcMs; }
    [[nodiscard]] int64_t endUtcMs() const { return m_params.endUtcMs; }
    [[nodiscard]] std::pair<int64_t, int64_t> currentsWindow() const override {
        return {m_params.startUtcMs, m_params.endUtcMs};
    }

    static std::filesystem::path clipPath(const std::filesystem::path &produceFolder);

protected:
    [[nodiscard]] int64_t currentsUtcAt(int idx) const override { return utcAt(idx); }

private:
    void drawCourse(QPainter &painter, const QTransform &t) const;
    void drawBoat(QPainter &painter, const QTransform &t, const RaceBoat &boat, int64_t utcMs) const;
    void drawLabels(QPainter &painter, int64_t utcMs) const;

    SailedRoute m_route;
    std::vector<RaceBoat> m_boats;
    std::vector<RaceLegendEntry> m_legend;
    RaceAnimationParams m_params;
    std::vector<QPointF> m_course0;   // Course points, world0
};

// What goes into the clip, from the AIS tracks and the user's choices
struct RaceAnimationPlan {
    std::vector<RaceBoat> boats;
    std::vector<RaceLegendEntry> legend;
    RaceAnimationParams params;
    std::string message;   // Why there is nothing to show, empty if there is
};

// ownTrack is our GPS track: our boat is drawn from it, not from our own AIS reports.
// The clip runs from shortly before the first start to shortly after the last finish, within the race.
// pingedLine is the start line from the instruments; the ends the user placed in the route take precedence.
RaceAnimationPlan planRaceAnimation(const SailedRoute &route, const std::vector<AisTrack> &tracks,
                                    const std::vector<AisPoint> &ownTrack, const RaceTracksSettings &settings,
                                    int64_t gunUtcMs, int64_t raceEndUtcMs, const StartLine &pingedLine = {});

#endif //SAILVUE_RACEANIMATIONMAKER_H
