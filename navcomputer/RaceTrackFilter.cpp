#include <algorithm>
#include <cmath>
#include "RaceTrackFilter.h"

namespace {

// Local flat projection in meters around a reference latitude: good enough over a race course
struct Flat {
    double kx, ky;
    explicit Flat(double lat0) : kx(111320.0 * std::cos(lat0 * M_PI / 180)), ky(110540.0) {}
    [[nodiscard]] double x(double lon) const { return lon * kx; }
    [[nodiscard]] double y(double lat) const { return lat * ky; }
};

// Closest approach of the segment a->b to point m: distance in meters and time at it
void closestApproach(const Flat &f, const AisPoint &a, const AisPoint &b, const RoutePoint &m,
                     double &distM, uint64_t &utcMs) {
    double ax = f.x(a.lon), ay = f.y(a.lat), bx = f.x(b.lon), by = f.y(b.lat);
    double mx = f.x(m.lon), my = f.y(m.lat);
    double dx = bx - ax, dy = by - ay;
    double len2 = dx * dx + dy * dy;
    double t = len2 > 0 ? std::clamp(((mx - ax) * dx + (my - ay) * dy) / len2, 0.0, 1.0) : 0.0;
    distM = std::hypot(ax + t * dx - mx, ay + t * dy - my);
    utcMs = a.utcMs + uint64_t(t * double(b.utcMs - a.utcMs));
}

}

namespace RaceTrackFilter {

BoatRaceResult evaluate(const AisTrack &track, const SailedRoute &route, const RaceTrackFilterParams &params) {
    BoatRaceResult r;
    r.mmsi = track.mmsi;
    r.name = track.name;
    r.shipType = track.shipType;
    const auto &marks = route.points();
    if (marks.size() < 2) return r;
    r.marksTotal = int(marks.size()) - 1;

    const auto winStart = params.gunUtcMs - int64_t(params.startBeforeMin * 60000);
    const auto winEnd = params.gunUtcMs + int64_t(params.startAfterMin * 60000);
    const auto maxGapMs = uint64_t(params.maxGapMin * 60000);
    Flat flat(marks.front().lat);

    // The next course point to reach: 0 is the start
    size_t next = 0;
    const auto &pts = track.points;
    if (!pts.empty()) r.lastUtcMs = int64_t(pts.back().utcMs);
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        const AisPoint &a = pts[i], &b = pts[i + 1];
        if (b.utcMs - a.utcMs > maxGapMs) continue;
        double d;
        uint64_t t;

        // Still near the start inside the window, before the first mark: the start is later
        if (next <= 1) {
            closestApproach(flat, a, b, marks[0], d, t);
            if (d <= params.startRadiusM && int64_t(t) >= winStart && int64_t(t) <= winEnd) {
                r.startUtcMs = int64_t(t);
                next = 1;
                // The segment may still go on to the first mark
            }
            if (next == 0) continue;
        }

        // Course points can be reached one after another on the same segment
        while (next < marks.size()) {
            bool last = next == marks.size() - 1;
            closestApproach(flat, a, b, marks[next], d, t);
            if (d > (last ? params.startRadiusM : params.markRadiusM)) break;
            // A mark next to the start is not rounded while the boat is still starting
            if (next == 1 && int64_t(t) < r.startUtcMs) break;
            r.marksRounded++;
            if (last) {
                r.finished = true;
                r.finishUtcMs = int64_t(t);
                // The boat enters the finish circle well before it crosses the line: the finish is its closest
                // pass in this visit
                double best = d;
                for (size_t j = i + 1; j + 1 < pts.size(); j++) {
                    const AisPoint &c = pts[j], &e = pts[j + 1];
                    if (e.utcMs - c.utcMs > maxGapMs) break;
                    double dj;
                    uint64_t tj;
                    closestApproach(flat, c, e, marks[next], dj, tj);
                    if (dj > params.startRadiusM) break;
                    if (dj < best) {
                        best = dj;
                        r.finishUtcMs = int64_t(tj);
                    }
                }
            }
            next++;
        }
        if (next == marks.size()) break;
    }
    // Near the start in the window, but never went on to the first mark: not in this race
    r.started = r.marksRounded > 0;
    if (!r.started) r.startUtcMs = -1;
    return r;
}

bool isOwnTrack(const AisTrack &track, const std::vector<AisPoint> &ownTrack, double maxDistanceM) {
    if (ownTrack.size() < 2 || track.points.empty()) return false;
    AisTrack own{0, "", -1, ownTrack};
    Flat flat(ownTrack.front().lat);
    int compared = 0, close = 0;
    for (const auto &p: track.points) {
        double lat, lon;
        if (!AisTracks::positionAt(own, p.utcMs, 60000, lat, lon)) continue;
        compared++;
        if (std::hypot(flat.x(p.lon - lon), flat.y(p.lat - lat)) <= maxDistanceM) close++;
    }
    return compared >= 10 && close >= compared * 9 / 10;
}

std::vector<BoatRaceResult> evaluate(const std::vector<AisTrack> &tracks, const SailedRoute &route,
                                     const RaceTrackFilterParams &params, const std::vector<AisPoint> &ownTrack) {
    std::vector<BoatRaceResult> results;
    results.reserve(tracks.size());
    for (const auto &t: tracks) {
        BoatRaceResult r = evaluate(t, route, params);
        r.own = isOwnTrack(t, ownTrack, params.ownMaxDistanceM);
        results.push_back(r);
    }
    return results;
}

}
