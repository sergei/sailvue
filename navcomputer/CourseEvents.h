#ifndef SAILVUE_COURSEEVENTS_H
#define SAILVUE_COURSEEVENTS_H

#include <cstdint>
#include <string>
#include <vector>
#include "AisTrack.h"
#include "GpxRoute.h"
#include "InstrumentInput.h"
#include "RaceResults.h"

// What our race is known from. Indices are into the instrument vector, the end included.
struct CourseEventsInput {
    const std::vector<InstrumentInput> *instruments = nullptr;
    uint64_t raceStartIdx = 0;
    uint64_t raceEndIdx = 0;
    SailedRoute route;                // May be empty
    OfficialTimes official;           // From the results, may be empty
    int64_t gunUtcMs = -1;            // When the user already set it; -1 to find it
    double startBeforeMin = 15;       // As in RaceTracksSettings
    double startAfterMin = 30;
};

struct MarkPass {
    int64_t utcMs = 0;
    std::string name;
    double lat = 0, lon = 0;          // Of the mark
};

struct CourseEvents {
    int64_t gunUtcMs = -1;            // -1 if unknown
    std::string gunFrom;              // Where it is from, for the user: "the race results"
    bool gunIsSignal = false;         // It is the time of a signal, so one can be heard there: not only when we started
    std::vector<MarkPass> marks;      // Our closest passes by the course marks, without the finish
    int64_t finishUtcMs = -1;         // -1 if unknown
    std::string finishFrom;
    std::string finishMissing;        // Why there is no finish
};

namespace CourseEventsFinder {
    constexpr int64_t LINE_TOLERANCE_MS = 15000;   // We may seem to cross the line this early: GPS and line errors

    CourseEvents find(const CourseEventsInput &in);

    // Our GPS track, a point every 2 s
    std::vector<AisPoint> ownTrack(const std::vector<InstrumentInput> &instruments, uint64_t startIdx, uint64_t endIdx);

    // When the race timer went through zero, ascending. It may be a rolling timer: a zero every few minutes.
    std::vector<int64_t> timerZeros(const std::vector<InstrumentInput> &instruments, uint64_t startIdx, uint64_t endIdx);

    // The start line pinged on the boat, as the instruments had it at utcMs, or {} if it can't be this race's
    StartLine pingedLine(const std::vector<InstrumentInput> &instruments, const SailedRoute &route, int64_t utcMs);

    // The last time the track crossed the line from fromUtcMs to toUtcMs; -1 if never
    int64_t lastLineCrossing(const std::vector<AisPoint> &track, const StartLine &line, int64_t fromUtcMs, int64_t toUtcMs);
}

#endif //SAILVUE_COURSEEVENTS_H
