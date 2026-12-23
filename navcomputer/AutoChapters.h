#ifndef SAILVUE_AUTOCHAPTERS_H
#define SAILVUE_AUTOCHAPTERS_H

#include <cstdint>
#include <list>
#include <string>
#include <vector>
#include "CourseEvents.h"
#include "InstrumentInput.h"
#include "RaceData.h"
#include "SurfDetector.h"

struct AutoChaptersResult {
    std::vector<Chapter *> removed;   // No longer in the race; the caller deletes them
    std::vector<std::string> notes;   // For the user: what was added, what was skipped and why
};

// The chapters found in the data: the start, the mark roundings and the finish from the course (CourseEvents),
// the tacks and gybes, and the surfs. They are marked as auto until the user edits them.
namespace AutoChapters {
    constexpr int64_t START_BEFORE_MS = 60000, START_AFTER_MS = 60000;
    constexpr int64_t MARK_BEFORE_MS = 90000, MARK_AFTER_MS = 60000;
    constexpr int64_t FINISH_BEFORE_MS = 90000, FINISH_AFTER_MS = 30000;

    // A turn this near a mark, and this long before or after our closest pass, is part of its rounding. The mark may be
    // off by as much, and then so is the pass.
    constexpr double MARK_TURN_M = 150;
    constexpr int64_t MARK_TURN_MS = 3 * 60000;

    // Replaces the auto chapters of the race; those found again unchanged stay as they are. The user's chapters are
    // kept, and nothing is added where the user already has a chapter for it, before the gun or after the finish. No surfs when polars is null.
    // course.gunUtcMs is the user's gun when the race has a Start chapter of the user's: see userGunUtcMs.
    AutoChaptersResult update(RaceData &race, std::vector<InstrumentInput> &instruments, const CourseEvents &course,
                              Polars *polars, const SurfParams &surfParams);

    // The gun of the race's own Start chapter, not an auto one; -1 if none
    int64_t userGunUtcMs(RaceData &race, const std::vector<InstrumentInput> &instruments);
}

#endif //SAILVUE_AUTOCHAPTERS_H
