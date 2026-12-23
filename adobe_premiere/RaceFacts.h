#ifndef SAILVUE_RACEFACTS_H
#define SAILVUE_RACEFACTS_H

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <QJsonObject>
#include "navcomputer/InstrumentInput.h"
#include "navcomputer/GpxRoute.h"
#include "navcomputer/RaceTrackFilter.h"
#include "navcomputer/RaceData.h"
#include "PremiereCut.h"

// The facts of one race for the narrative generator (voiceover/narrative): what happened and when, from our
// instruments and the AIS, written beside the Premiere manifest as <project>.sailvue-race-facts.json.
// All times are instrument UTC; the generator maps them onto the first cut with the manifest.

struct FactChapter {
    std::string name;
    int type = 0;            // ChapterTypes::ChapterType
    size_t startIdx = 0, gunIdx = 0, endIdx = 0;   // Into the instruments
};

// What the crew wrote in sailvue for the narration: on chapters, and on what happened before the start and after
// the finish. In the facts as "crewNotes".
struct CrewNotes {
    struct ChapterNote {
        std::string name, note;
        int64_t atUtcMs = 0, startUtcMs = 0, endUtcMs = 0;
    };
    std::string beforeStart, afterFinish;
    std::vector<ChapterNote> chapters;

    static CrewNotes of(RaceData &race, const std::vector<InstrumentInput> &instruments);
    [[nodiscard]] QJsonObject toJson() const;   // Empty when there are none
};

struct RaceFactsInput {
    std::string projectName;
    std::string raceInfoFolder;      // NOR, SI and results, for the generator to read; may be empty
    const std::vector<InstrumentInput> *instruments = nullptr;
    size_t raceStartIdx = 0, raceEndIdx = 0;
    std::vector<FactChapter> chapters;
    SailedRoute route;               // May be empty
    int64_t gunUtcMs = -1;           // -1: no start chapter
    std::vector<NamedTime> legEnds;  // Where our legs end: mark roundings and events (PremiereCut::roundings)
    int64_t finishUtcMs = -1;        // Our finish, -1 if unknown (then the end of the race)
    std::vector<BoatRaceResult> fleet;   // The boats picked for the race animation, our boat included
    CrewNotes notes;
    int64_t cameraUtcOffsetMs = 0;   // Instrument UTC = camera UTC + this (as in the manifest's markers)
    int windStepSec = 60;            // Wind log step
    int windBeforeGunMin = 30;       // Wind log from this long before the gun
};

namespace RaceFacts {
    QJsonObject build(const RaceFactsInput &in);
    void write(const QJsonObject &facts, const std::filesystem::path &file);
    // Replaces the crew's notes in facts written earlier, so that notes added after the export count.
    // The race [raceStartUtcMs, raceEndUtcMs] must be the one of the facts. Returns an error, empty on success.
    std::string updateNotes(const std::filesystem::path &file, const CrewNotes &notes, int64_t raceStartUtcMs,
                            int64_t raceEndUtcMs);
    std::filesystem::path pathFor(const std::filesystem::path &prprojFile);

    // True wind direction in degrees (0..360) of one epoch, from magnetic heading + TWA + variation;
    // NaN when any is missing
    double trueWindDirection(const InstrumentInput &ii);
}

#endif //SAILVUE_RACEFACTS_H
