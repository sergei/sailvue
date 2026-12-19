#ifndef SAILVUE_RACETRACKFILTER_H
#define SAILVUE_RACETRACKFILTER_H

#include <cstdint>
#include <string>
#include <vector>
#include "AisTrack.h"
#include "GpxRoute.h"

struct RaceTrackFilterParams {
    int64_t gunUtcMs = 0;
    // One gun for all, but fleets start before or after it: a boat must leave the start in this window
    double startBeforeMin = 15;
    double startAfterMin = 30;
    double startRadiusM = 300;     // The start and finish are lines; the waypoint is near one end
    double markRadiusM = 150;      // Closest approach that counts as rounding a mark
    double maxGapMin = 10;         // Longer gaps between AIS reports are not interpolated
    double ownMaxDistanceM = 50;   // An AIS track this close to our own GPS track is our boat
};

// How one AIS track matches the course
struct BoatRaceResult {
    uint32_t mmsi = 0;
    std::string name;
    int shipType = -1;
    bool own = false;           // Our boat, heard through our own transponder
    bool started = false;       // Left the start within the start window and reached the first mark
    int64_t startUtcMs = -1;    // Last time near the start, before heading to the first mark
    int marksRounded = 0;       // Course points reached after the start, the finish included
    int marksTotal = 0;
    bool finished = false;
    int64_t finishUtcMs = -1;   // Closest pass by the finish waypoint
    int64_t lastUtcMs = -1;     // Last AIS report: a track that ends before the finish may just be out of data
    // Closest pass by each course point reached after the start: markUtcMs[i] for point i + 1, the finish last
    std::vector<int64_t> markUtcMs;

    [[nodiscard]] bool sailedCourse() const { return started && finished && !own; }
    [[nodiscard]] bool partial() const { return started && !finished && !own; }
    // Picked before the user fine tunes the selection
    [[nodiscard]] bool autoSelected() const { return started && !own; }
};

// Where the boats rounded a mark
struct MarkFit {
    bool ok = false;       // Too few boats came near the mark
    double lat = 0;
    double lon = 0;
    int boats = 0;         // Tracks that rounded it
    double movedM = 0;     // From the position given
};

namespace RaceTrackFilter {
    // One result per track, in the same order. ownTrack is our boat's GPS track, may be empty.
    std::vector<BoatRaceResult> evaluate(const std::vector<AisTrack> &tracks, const SailedRoute &route,
                                         const RaceTrackFilterParams &params,
                                         const std::vector<AisPoint> &ownTrack = {});

    BoatRaceResult evaluate(const AisTrack &track, const SailedRoute &route, const RaceTrackFilterParams &params);

    // Where the tracks pass closest to each other near the mark, within searchRadiusM of it: the point that
    // minimizes the sum of each track's closest approach (capped at 100 m). Needs minBoats tracks near the mark.
    MarkFit fitMark(const std::vector<AisTrack> &tracks, const RoutePoint &mark, double searchRadiusM = 300,
                    double maxGapMin = 10, int minBoats = 3);

    // The line pinged on the boat, or {} if it can't be this race's: the instruments keep the last line pinged,
    // which may be from another day and another place. Both ends must be within maxFromStartM of the start mark.
    StartLine plausibleStartLine(const StartLine &pinged, const RoutePoint &start, double maxFromStartM = 1500);

    // True if the track follows ownTrack: most of its reports are within maxDistanceM of our position then
    bool isOwnTrack(const AisTrack &track, const std::vector<AisPoint> &ownTrack, double maxDistanceM);
}

#endif //SAILVUE_RACETRACKFILTER_H
