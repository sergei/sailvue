#ifndef SAILVUE_PREMIERECUT_H
#define SAILVUE_PREMIERECUT_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

struct ManifestClip;

// One piece of the first cut, in timeline order
struct CutEntry {
    enum Kind { RACE, CAMERA };
    Kind kind = CAMERA;
    double inSec = 0, outSec = 0;     // RACE: the span of race.mov
    size_t clip = 0;                  // CAMERA: index into the manifest's clips
    uint64_t inMs = 0, outMs = 0;     // CAMERA: the span of that clip, its overlay and its pilot clip
    std::string marker;               // RACE: the clip marker on that span, "> " and where the leg begins
    // What the piece is in the story (see feature-map-track.md):
    // CAMERA: "prestart", "live", "rounding", "finish" (the approach and the finish) or "after" (after the finish);
    // RACE: "leg" (a recap of the live piece before it, setting up the moment after it) or "final"
    std::string role;
    std::string from, to;             // The moments it runs between: "Start", an event, a mark, "Finish"; "" for none
    int64_t fromUtcMs = -1, toUtcMs = -1;   // RACE: the race time it shows, instrument UTC; -1 to the end
};

// A moment of the race with a name: a GPS mark pass, where a leg ends
struct NamedTime {
    int64_t utcMs = 0;
    std::string name;
};

// A chapter, in instrument UTC
struct NamedSpan {
    int64_t fromUtcMs = 0;
    int64_t toUtcMs = 0;
    std::string name;
};

// The race animation as the cut sees it
struct RaceClipTiming {
    int64_t startUtcMs = 0;                 // Race time of its first and last race frames
    int64_t endUtcMs = 0;
    double durationSec = 0;
    std::function<double(int64_t)> secAt;  // Race time -> seconds into the clip
};

// The moments the cut is made at, instrument UTC
struct CutMoments {
    int64_t gunUtcMs = 0;
    std::optional<NamedSpan> start;       // The Start chapter: the prestart ends where it begins
    std::vector<NamedSpan> events;        // Event chapters: a map before each, where it begins
    std::vector<NamedSpan> roundings;     // Mark roundings, chapters or GPS (gpsRoundings): a map before each, and
                                          // the rounding live on its own
    std::optional<NamedSpan> finish;      // The Finish chapter: the final map where it ends
};

// The first cut with the race animation: every camera clip whole and in time order, and the maps of the race
// animation as recaps, each after the live coverage it shows (see feature-map-track.md):
// - live to live, no map: where the Start chapter begins (prestart, then the start), and where a rounding ends;
// - a map: where each event and each rounding begins, showing the race from the previous map's end (the gun for
//   the first, the rounding's end after a rounding) to there; the final map where the Finish chapter ends (after
//   the last clip without one), from the previous map's end to the end of race.mov.
// No race after the gun is left out of the maps but the roundings, which are seen live only.
namespace PremiereCut {
    constexpr int64_t AFTER_PASS_MS = 2 * 60000;      // A rounding seen only by the GPS: this long either side of the pass
    constexpr int64_t CHAPTER_MATCH_MS = 2 * 60000;   // A GPS pass this close to a chapter's span is its rounding
    constexpr int64_t MIN_LEG_MS = 1000;              // Roundings closer than this are one
    constexpr double MIN_RACE_SEC = 0.5;              // Shorter race pieces are left out

    // The mark roundings only the GPS saw: each pass that no rounding chapter shows (see roundings), as a span of
    // AFTER_PASS_MS either side of it, named by the mark. The export marks them on the clips like chapters.
    std::vector<NamedSpan> gpsRoundings(const std::vector<NamedTime> &passes,
                                        const std::vector<NamedSpan> &roundingChapters);

    // Where the legs end, in instrument UTC and time order, named by the chapter or the mark.
    // - A mark rounding ends at the end of the user's MARK_ROUNDING chapter, else AFTER_PASS_MS after our GPS
    //   pass by the mark. A rounding chapter replaces the passes during it, give or take CHAPTER_MATCH_MS; any
    //   other rounding chapter, and any other pass, is a rounding of its own.
    // - An EVENT chapter ends a leg at its end, and replaces no pass.
    std::vector<NamedTime> roundings(const std::vector<NamedTime> &passes,
                                     const std::vector<NamedSpan> &roundingChapters,
                                     const std::vector<NamedSpan> &eventChapters = {});

    // The roundings for CutMoments: the user's rounding chapters and the ones only the GPS saw, in time order
    std::vector<NamedSpan> roundingSpans(const std::vector<NamedTime> &passes,
                                         const std::vector<NamedSpan> &roundingChapters);

    // The cut. Moments in instrument UTC; timeAdjustmentMs is subtracted from them to get camera UTC, as in
    // PremiereManifest::build. Events and roundings outside the race after the gun are skipped with a warning.
    std::vector<CutEntry> build(const CutMoments &moments, const std::vector<ManifestClip> &clips,
                                int64_t timeAdjustmentMs, const RaceClipTiming &race,
                                std::vector<std::string> *warnings = nullptr);
}

#endif //SAILVUE_PREMIERECUT_H
