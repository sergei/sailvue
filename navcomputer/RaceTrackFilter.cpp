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
            // The boat enters the circle well before it is at the mark: the rounding (or the finish) is its
            // closest pass in this visit
            const double radius = last ? params.startRadiusM : params.markRadiusM;
            double best = d;
            int64_t bestUtc = int64_t(t);
            for (size_t j = i + 1; j + 1 < pts.size(); j++) {
                const AisPoint &c = pts[j], &e = pts[j + 1];
                if (e.utcMs - c.utcMs > maxGapMs) break;
                double dj;
                uint64_t tj;
                closestApproach(flat, c, e, marks[next], dj, tj);
                if (dj > radius) break;
                if (dj < best) {
                    best = dj;
                    bestUtc = int64_t(tj);
                }
            }
            r.markUtcMs.push_back(bestUtc);
            if (last) {
                r.finished = true;
                r.finishUtcMs = bestUtc;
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

MarkFit fitMark(const std::vector<AisTrack> &tracks, const RoutePoint &mark, double searchRadiusM,
                double maxGapMin, int minBoats) {
    // The mark is where the tracks pass closest: the point that minimizes the sum of each track's closest
    // approach, each capped so that a boat with sparse AIS at the rounding, or one that rounded wide,
    // does not pull the mark away. Searched on a grid around the given position, then finer.
    static constexpr double CAP_M = 100;
    MarkFit fit;
    const auto maxGapMs = uint64_t(maxGapMin * 60000);
    Flat flat(mark.lat);
    const double mx = flat.x(mark.lon), my = flat.y(mark.lat);

    // Segments near the mark, in meters around it, per track
    struct Seg { double ax, ay, bx, by; };
    std::vector<std::vector<Seg>> near;
    for (const auto &t: tracks) {
        std::vector<Seg> segs;
        bool close = false;
        for (size_t i = 0; i + 1 < t.points.size(); i++) {
            const AisPoint &a = t.points[i], &b = t.points[i + 1];
            if (b.utcMs - a.utcMs > maxGapMs) continue;
            double d;
            uint64_t tm;
            closestApproach(flat, a, b, mark, d, tm);
            if (d > searchRadiusM + CAP_M) continue;
            if (d <= searchRadiusM) close = true;
            segs.push_back({flat.x(a.lon) - mx, flat.y(a.lat) - my, flat.x(b.lon) - mx, flat.y(b.lat) - my});
        }
        if (close) near.push_back(std::move(segs));
    }
    fit.boats = int(near.size());
    if (fit.boats < minBoats) return fit;

    auto cost = [&](double px, double py) {
        double sum = 0;
        for (const auto &segs: near) {
            double best = CAP_M;
            for (const auto &s: segs) {
                double dx = s.bx - s.ax, dy = s.by - s.ay;
                double len2 = dx * dx + dy * dy;
                double f = len2 > 0 ? std::clamp(((px - s.ax) * dx + (py - s.ay) * dy) / len2, 0.0, 1.0) : 0.0;
                best = std::min(best, std::hypot(s.ax + f * dx - px, s.ay + f * dy - py));
            }
            sum += best;
        }
        return sum;
    };
    double bx = 0, by = 0, bestCost = cost(0, 0);
    auto search = [&](double cx, double cy, double half, double step) {
        for (double y = cy - half; y <= cy + half + 1e-9; y += step) {
            for (double x = cx - half; x <= cx + half + 1e-9; x += step) {
                if (std::hypot(x, y) > searchRadiusM) continue;
                double c = cost(x, y);
                // Ties go to the point nearer the given position
                if (c < bestCost - 1e-9 || (std::fabs(c - bestCost) < 1e-9 && std::hypot(x, y) < std::hypot(bx, by))) {
                    bestCost = c;
                    bx = x;
                    by = y;
                }
            }
        }
    };
    search(0, 0, searchRadiusM, 10);
    search(bx, by, 15, 2);

    fit.ok = true;
    fit.lat = (my + by) / flat.ky;
    fit.lon = (mx + bx) / flat.kx;
    fit.movedM = std::hypot(bx, by);
    return fit;
}

StartLine plausibleStartLine(const StartLine &pinged, const RoutePoint &start, double maxFromStartM) {
    if (!pinged.valid()) return {};
    double len = pinged.lengthM();
    if (len < 10 || len > 5000) return {};
    if (SailedRoute::distanceM({"", pinged.portLat, pinged.portLon}, start) > maxFromStartM ||
        SailedRoute::distanceM({"", pinged.stbdLat, pinged.stbdLon}, start) > maxFromStartM) {
        return {};
    }
    return pinged;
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
