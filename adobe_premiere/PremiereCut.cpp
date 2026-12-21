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

std::vector<NamedSpan> roundingSpans(const std::vector<NamedTime> &passes,
                                     const std::vector<NamedSpan> &roundingChapters) {
    std::vector<NamedSpan> spans;
    for (const auto &c: roundingChapters)
        spans.push_back({std::min(c.fromUtcMs, c.toUtcMs), std::max(c.fromUtcMs, c.toUtcMs), c.name});
    for (const auto &g: gpsRoundings(passes, roundingChapters)) spans.push_back(g);
    std::stable_sort(spans.begin(), spans.end(),
                     [](const NamedSpan &a, const NamedSpan &b) { return a.fromUtcMs < b.fromUtcMs; });
    return spans;
}

namespace {
// Where the cut is made, instrument UTC
struct Moment {
    enum Type { PRESTART_END, EVENT, ROUNDING_START, ROUNDING_END, FINISH };
    int64_t utcMs;
    Type type;
    std::string name;
    bool map() const { return type == EVENT || type == ROUNDING_START || type == FINISH; }
};

// A map waiting for its place in the cut
struct PendingMap {
    int64_t atMs;          // Camera UTC: it goes before the first camera piece starting there or later
    CutEntry entry;
};
}

std::vector<CutEntry> build(const CutMoments &m, const std::vector<ManifestClip> &clips, int64_t timeAdjustmentMs,
                            const RaceClipTiming &race, std::vector<std::string> *warnings) {
    auto warn = [warnings](const std::string &msg) {
        if (warnings) warnings->push_back(msg);
    };
    const int64_t gun = m.gunUtcMs;
    auto inRace = [&](int64_t utc) { return utc > gun + MIN_LEG_MS && utc < race.endUtcMs; };

    std::vector<Moment> moments;
    if (m.start) moments.push_back({std::min(m.start->fromUtcMs, m.start->toUtcMs), Moment::PRESTART_END, m.start->name});
    for (const auto &e: m.events) {
        auto from = std::min(e.fromUtcMs, e.toUtcMs);
        if (!inRace(from)) {
            warn("Event " + e.name + " is outside the race after the start, skipping it");
            continue;
        }
        moments.push_back({from, Moment::EVENT, e.name});
    }
    for (const auto &r: m.roundings) {
        auto from = std::min(r.fromUtcMs, r.toUtcMs), to = std::max(r.fromUtcMs, r.toUtcMs);
        if (!inRace(from)) {
            warn("Mark rounding " + r.name + " is outside the race after the start, skipping it");
            continue;
        }
        moments.push_back({from, Moment::ROUNDING_START, r.name});
        moments.push_back({to, Moment::ROUNDING_END, r.name});
    }
    if (m.finish) {
        auto to = std::max(m.finish->fromUtcMs, m.finish->toUtcMs);
        if (to > gun) moments.push_back({to, Moment::FINISH, m.finish->name});
        else warn("The Finish chapter ends before the gun, the final map goes after the last clip");
    }
    std::stable_sort(moments.begin(), moments.end(),
                     [](const Moment &a, const Moment &b) { return a.utcMs < b.utcMs; });

    // The maps, each from where the previous one ends to its moment
    std::vector<PendingMap> maps;
    int64_t mapFrom = gun;
    std::string mapFromName = m.start ? m.start->name : "Start";
    bool finished = false;
    auto addMap = [&](int64_t atUtc, int64_t toUtc, const std::string &toName, const char *role) {
        CutEntry e;
        e.kind = CutEntry::RACE;
        e.role = role;
        e.inSec = race.secAt(mapFrom);
        e.outSec = toUtc < 0 ? race.durationSec : race.secAt(toUtc);
        e.from = mapFromName;
        e.to = toName;
        e.fromUtcMs = mapFrom;
        e.toUtcMs = toUtc;
        e.marker = "> " + mapFromName;
        if (e.outSec - e.inSec >= MIN_RACE_SEC) maps.push_back({atUtc == INT64_MAX ? atUtc : atUtc - timeAdjustmentMs, e});
    };
    for (const auto &mo: moments) {
        if (finished) {
            if (mo.map()) warn(mo.name + " is after the Finish chapter, no map for it");
            continue;
        }
        switch (mo.type) {
            case Moment::EVENT:
            case Moment::ROUNDING_START:
                if (mo.utcMs > mapFrom) {
                    addMap(mo.utcMs, mo.utcMs, mo.name, "leg");
                    mapFrom = mo.utcMs;
                    mapFromName = mo.name;
                }
                break;
            case Moment::ROUNDING_END:
                if (mo.utcMs > mapFrom) {   // The rounding is seen live only
                    mapFrom = mo.utcMs;
                    mapFromName = mo.name;
                }
                break;
            case Moment::FINISH:
                addMap(mo.utcMs, -1, mo.name, "final");
                finished = true;
                break;
            case Moment::PRESTART_END:
                break;
        }
    }
    if (!finished) addMap(INT64_MAX, -1, "Finish", "final");

    // Camera UTC of every cut, ascending
    std::vector<int64_t> edits;
    for (const auto &mo: moments) edits.push_back(mo.utcMs - timeAdjustmentMs);

    // What a camera piece starting at camera UTC t is: from the moments around it
    auto describe = [&](CutEntry &e, int64_t t) {
        const int64_t utc = t + timeAdjustmentMs;
        const Moment *prev = nullptr, *next = nullptr;
        for (const auto &mo: moments) {
            if (mo.utcMs <= utc) prev = &mo;
            else if (!next) next = &mo;
        }
        if (prev && prev->type == Moment::ROUNDING_START) e.role = "rounding";
        else if (prev && prev->type == Moment::FINISH) e.role = "after";
        else if (next && next->type == Moment::FINISH) e.role = "finish";
        else if (next && next->type == Moment::PRESTART_END) e.role = "prestart";
        else e.role = "live";
        e.from = prev ? prev->name : "";
        e.to = next ? next->name : "";
    };

    std::vector<CutEntry> cut;
    size_t nextMap = 0;
    // Maps whose place is at or before upToMs go in now: one whose place falls in a gap between clips goes
    // before the next clip
    auto flushMaps = [&](int64_t upToMs) {
        while (nextMap < maps.size() && maps[nextMap].atMs <= upToMs) cut.push_back(maps[nextMap++].entry);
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
            flushMaps(pieceBounds[b]);
            CutEntry e;
            e.kind = CutEntry::CAMERA;
            e.clip = c;
            e.inMs = uint64_t(pieceBounds[b] - cs);
            e.outMs = uint64_t(pieceBounds[b + 1] - cs);
            describe(e, pieceBounds[b]);
            cut.push_back(e);
        }
    }
    flushMaps(INT64_MAX);
    return cut;
}

}
