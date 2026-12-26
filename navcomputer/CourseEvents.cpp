#include "CourseEvents.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "RaceTrackFilter.h"

namespace CourseEventsFinder {

std::vector<AisPoint> ownTrack(const std::vector<InstrumentInput> &instruments, uint64_t startIdx, uint64_t endIdx) {
    std::vector<AisPoint> track;
    for (uint64_t i = startIdx; i <= endIdx && i < instruments.size(); i++) {
        const auto &ii = instruments[i];
        uint64_t utc = ii.utc.getUnixTimeMs();
        if (!ii.loc.isValid(utc)) continue;
        if (!track.empty() && utc < track.back().utcMs + 2000) continue;
        track.push_back({utc, ii.loc.getLat(), ii.loc.getLon(), -1, -1});
    }
    return track;
}

std::vector<int64_t> timerZeros(const std::vector<InstrumentInput> &instruments, uint64_t startIdx, uint64_t endIdx) {
    std::vector<int64_t> zeros;
    bool havePrev = false;
    int64_t prevUtc = 0, prevTimer = 0;
    for (uint64_t i = startIdx; i <= endIdx && i < instruments.size(); i++) {
        if (instruments[i].raceTimer == INT64_MIN) continue;
        const auto utc = int64_t(instruments[i].utc.getUnixTimeMs());
        const int64_t timer = instruments[i].raceTimer;
        // Counting through zero, not set to another time: it went on as much as the clock did
        if (havePrev && prevTimer < 0 && timer >= 0 && utc - prevUtc < 10000 &&
            std::llabs((timer - prevTimer) - (utc - prevUtc)) < 3000) {
            zeros.push_back(std::min(prevUtc - prevTimer, utc));
        }
        havePrev = true;
        prevUtc = utc;
        prevTimer = timer;
    }
    return zeros;
}

StartLine pingedLine(const std::vector<InstrumentInput> &instruments, const SailedRoute &route, int64_t utcMs) {
    if (route.isEmpty() || utcMs < 0 || instruments.empty()) return {};
    // The epoch at that time, and the line the instruments had then: they repeat it in every epoch
    auto it = std::lower_bound(instruments.begin(), instruments.end(), uint64_t(utcMs),
                               [](const InstrumentInput &ii, uint64_t utc) { return ii.utc.getUnixTimeMs() < utc; });
    size_t idx = std::min<size_t>(it - instruments.begin(), instruments.size() - 1);
    // Look back a minute at most, for an epoch with both ends
    for (size_t i = idx + 1; i-- > 0;) {
        const InstrumentInput &ii = instruments[i];
        uint64_t utc = ii.utc.getUnixTimeMs();
        if (utc + 60000 < uint64_t(utcMs)) break;
        if (ii.startLinePortEnd.isValid(utc) && ii.startLineStbdEnd.isValid(utc)) {
            StartLine line{ii.startLinePortEnd.getLat(), ii.startLinePortEnd.getLon(),
                           ii.startLineStbdEnd.getLat(), ii.startLineStbdEnd.getLon()};
            for (const auto &p: route.points()) {
                if (p.name == route.startName()) return RaceTrackFilter::plausibleStartLine(line, p);
            }
            return RaceTrackFilter::plausibleStartLine(line, route.points().front());
        }
    }
    return {};
}

int64_t lastLineCrossing(const std::vector<AisPoint> &track, const StartLine &line, int64_t fromUtcMs, int64_t toUtcMs) {
    if (!line.valid()) return -1;
    // Meters around the port end: x and y along and across are enough over a start area
    const double kx = 111320.0 * std::cos(line.portLat * M_PI / 180), ky = 110540.0;
    const double lx = (line.stbdLon - line.portLon) * kx, ly = (line.stbdLat - line.portLat) * ky;
    const double len2 = lx * lx + ly * ly;
    if (len2 <= 0) return -1;
    int64_t last = -1;
    for (size_t i = 0; i + 1 < track.size(); i++) {
        const auto &a = track[i], &b = track[i + 1];
        if (int64_t(a.utcMs) < fromUtcMs) continue;
        if (int64_t(b.utcMs) > toUtcMs) break;
        const double ax = (a.lon - line.portLon) * kx, ay = (a.lat - line.portLat) * ky;
        const double bx = (b.lon - line.portLon) * kx, by = (b.lat - line.portLat) * ky;
        const double sa = lx * ay - ly * ax, sb = lx * by - ly * bx;   // Which side of the line
        if ((sa < 0) == (sb < 0)) continue;
        const double f = sa / (sa - sb);
        const double along = ((ax + f * (bx - ax)) * lx + (ay + f * (by - ay)) * ly) / len2;
        // A pinged end is where the antenna was, not the mark itself
        if (along < -0.1 || along > 1.1) continue;
        last = int64_t(a.utcMs) + int64_t(f * double(b.utcMs - a.utcMs));
    }
    return last;
}

// The latest of the times, ascending, at which we had not started yet
static int64_t latestBefore(const std::vector<int64_t> &times, int64_t startedUtcMs) {
    int64_t latest = -1;
    for (auto t: times) {
        if (t <= startedUtcMs + LINE_TOLERANCE_MS) latest = t;
    }
    return latest;
}

CourseEvents find(const CourseEventsInput &in) {
    CourseEvents ev;
    const auto &v = *in.instruments;
    if (v.empty() || in.raceStartIdx >= v.size()) return ev;
    const uint64_t endIdx = std::min<uint64_t>(in.raceEndIdx, v.size() - 1);
    const auto raceStart = int64_t(v[in.raceStartIdx].utc.getUnixTimeMs());
    const auto raceEnd = int64_t(v[endIdx].utc.getUnixTimeMs());
    const AisTrack own{0, "", -1, ownTrack(v, in.raceStartIdx, endIdx)};
    const bool haveCourse = !in.route.isEmpty();

    if (in.gunUtcMs >= 0) {
        ev.gunUtcMs = in.gunUtcMs;
        ev.gunFrom = "your Start chapter";
        ev.gunIsSignal = true;
    } else if (in.official.boatFound) {
        ev.gunUtcMs = in.official.startUtcMs;
        ev.gunFrom = "the race results";
        ev.gunIsSignal = true;
    } else {
        const auto zeros = timerZeros(v, in.raceStartIdx, endIdx);
        if (haveCourse) {
            // When we started: the last crossing of the line before the first mark, else when we left the start.
            // The gun is not known yet, so the start may be any time in the race.
            RaceTrackFilterParams any;
            any.gunUtcMs = raceStart;
            any.startBeforeMin = 0;
            any.startAfterMin = double(raceEnd - raceStart) / 60000;
            auto r = RaceTrackFilter::evaluate(own, in.route, any);
            if (r.started) {
                StartLine line = in.route.startLine().over(pingedLine(v, in.route, r.startUtcMs));
                int64_t crossed = lastLineCrossing(own.points, line, raceStart, r.markUtcMs.front());
                const int64_t started = crossed >= 0 ? crossed : r.startUtcMs;
                if (int64_t t = latestBefore(in.official.fleetStarts, started); t >= 0) {
                    ev.gunUtcMs = t;
                    ev.gunFrom = "the last fleet start before ours in the race results";
                    ev.gunIsSignal = true;
                } else if (t = latestBefore(zeros, started); t >= 0) {
                    ev.gunUtcMs = t;
                    ev.gunFrom = "the race timer";
                    ev.gunIsSignal = true;
                } else {
                    ev.gunUtcMs = started;
                    ev.gunFrom = crossed >= 0 ? "when we crossed the line" : "when we left the start area";
                }
            }
        } else if (zeros.size() == 1) {
            ev.gunUtcMs = zeros.front();
            ev.gunFrom = "the race timer";
            ev.gunIsSignal = true;
        }
    }

    BoatRaceResult sailed;
    if (haveCourse && ev.gunUtcMs >= 0) {
        RaceTrackFilterParams params;
        params.gunUtcMs = ev.gunUtcMs;
        params.startBeforeMin = in.startBeforeMin;
        params.startAfterMin = in.startAfterMin;
        sailed = RaceTrackFilter::evaluate(own, in.route, params);
        const size_t marks = in.route.points().size() - 2;   // Without the start and the finish
        for (size_t i = 0; i < sailed.markUtcMs.size() && i < marks; i++) {
            const auto &mark = in.route.points()[i + 1];
            ev.marks.push_back({sailed.markUtcMs[i], mark.name, mark.lat, mark.lon});
        }
    }

    if (in.official.boatFound) {
        if (in.official.finishUtcMs > ev.gunUtcMs) {
            ev.finishUtcMs = in.official.finishUtcMs;
            ev.finishFrom = "the race results";
        } else {
            ev.finishMissing = "the race results have no finish for us";
        }
    } else if (sailed.finished) {
        ev.finishUtcMs = sailed.finishUtcMs;
        ev.finishFrom = "our closest GPS pass";
    } else if (!haveCourse) {
        ev.finishMissing = "no course GPX, and our boat is not in the race results";
    } else {
        ev.finishMissing = "our GPS did not reach the finish after the marks";
    }
    return ev;
}

}
