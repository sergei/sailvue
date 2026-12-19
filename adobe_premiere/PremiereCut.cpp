#include "PremiereCut.h"

#include <algorithm>
#include <climits>
#include <cstdlib>
#include <deque>
#include "PremiereManifest.h"

namespace PremiereCut {

std::vector<NamedSpan> gpsRoundings(const std::vector<NamedTime> &passes, const std::vector<NamedSpan> &chapters) {
    std::vector<NamedSpan> spans;
    // A pass during a chapter is the rounding that chapter shows: the chapter replaces it
    for (const auto &pass: passes) {
        bool shown = std::any_of(chapters.begin(), chapters.end(), [&pass](const NamedSpan &c) {
            return pass.utcMs >= std::min(c.fromUtcMs, c.toUtcMs) - CHAPTER_MATCH_MS &&
                   pass.utcMs <= std::max(c.fromUtcMs, c.toUtcMs) + CHAPTER_MATCH_MS;
        });
        if (!shown) spans.push_back({pass.utcMs - AFTER_PASS_MS, pass.utcMs + AFTER_PASS_MS, pass.name});
    }
    return spans;
}

std::vector<NamedTime> roundings(const std::vector<NamedTime> &passes, const std::vector<NamedSpan> &chapters,
                                 const std::vector<NamedSpan> &eventChapters) {
    std::vector<NamedTime> ends;
    for (const auto &c: chapters) ends.push_back({std::max(c.fromUtcMs, c.toUtcMs), c.name});
    for (const auto &c: eventChapters) ends.push_back({std::max(c.fromUtcMs, c.toUtcMs), c.name});
    for (const auto &g: gpsRoundings(passes, chapters)) ends.push_back({g.toUtcMs, g.name});
    std::stable_sort(ends.begin(), ends.end(),
                     [](const NamedTime &a, const NamedTime &b) { return a.utcMs < b.utcMs; });
    // Ends a moment apart are one, with both names
    std::vector<NamedTime> merged;
    for (const auto &e: ends) {
        if (merged.empty() || e.utcMs - merged.back().utcMs >= MIN_LEG_MS) {
            merged.push_back(e);
        } else if (!e.name.empty()) {
            merged.back().name += (merged.back().name.empty() ? "" : " + ") + e.name;
        }
    }
    return merged;
}

std::vector<CutEntry> build(int64_t startEndUtcMs, int64_t gunUtcMs, const std::string &startName,
                            const std::vector<NamedTime> &roundings,
                            const std::vector<ManifestClip> &clips, int64_t timeAdjustmentMs,
                            const RaceClipTiming &race, std::vector<std::string> *warnings) {
    auto warn = [warnings](const std::string &msg) {
        if (warnings) warnings->push_back(msg);
    };

    // The legs: from the gun to the first rounding, then from rounding to rounding, the last one to the end of
    // the race animation. Each starts in the camera footage at its cut: the end of the start, then the rounding.
    std::vector<int64_t> cuts{startEndUtcMs};          // Instrument UTC, where each leg's camera footage begins
    std::vector<int64_t> bounds{gunUtcMs};             // and where its race animation begins
    std::vector<std::string> names{startName};         // and what it begins with
    for (const auto &r: roundings) {
        if (r.utcMs <= std::max(startEndUtcMs, gunUtcMs) + MIN_LEG_MS || r.utcMs >= race.endUtcMs) {
            warn("Leg end " + r.name + " is outside the race after the start, skipping it");
            continue;
        }
        cuts.push_back(r.utcMs);
        bounds.push_back(r.utcMs);
        names.push_back(r.name);
    }

    struct RaceLeg {
        int64_t cutMs;   // Camera UTC
        double inSec, outSec;
        std::string marker;
    };
    std::deque<RaceLeg> pending;
    for (size_t i = 0; i < bounds.size(); i++) {
        double in = race.secAt(bounds[i]);
        double out = i + 1 < bounds.size() ? race.secAt(bounds[i + 1]) : race.durationSec;
        if (out - in >= MIN_RACE_SEC) pending.push_back({cuts[i] - timeAdjustmentMs, in, out, "> " + names[i]});
    }

    std::vector<int64_t> edits;   // Camera UTC
    for (auto c: cuts) edits.push_back(c - timeAdjustmentMs);

    std::vector<CutEntry> cut;
    // Race legs whose cut is at or before upToMs go in now: one whose cut falls in a gap between clips goes
    // before the next clip
    auto flushRace = [&](int64_t upToMs) {
        while (!pending.empty() && pending.front().cutMs <= upToMs) {
            CutEntry e;
            e.kind = CutEntry::RACE;
            e.inSec = pending.front().inSec;
            e.outSec = pending.front().outSec;
            e.marker = pending.front().marker;
            cut.push_back(e);
            pending.pop_front();
        }
    };
    // Every clip whole, in pieces between the cuts inside it
    for (size_t c = 0; c < clips.size(); c++) {
        const auto cs = int64_t(clips[c].startUtcMs);
        const auto ce = cs + int64_t(clips[c].durationMs);
        std::vector<int64_t> pieceBounds{cs};
        for (auto e: edits) {
            if (e > cs && e < ce && e != pieceBounds.back()) pieceBounds.push_back(e);
        }
        pieceBounds.push_back(ce);
        for (size_t b = 0; b + 1 < pieceBounds.size(); b++) {
            flushRace(pieceBounds[b]);
            CutEntry e;
            e.kind = CutEntry::CAMERA;
            e.clip = c;
            e.inMs = uint64_t(pieceBounds[b] - cs);
            e.outMs = uint64_t(pieceBounds[b + 1] - cs);
            cut.push_back(e);
        }
    }
    flushRace(INT64_MAX);
    return cut;
}

}
