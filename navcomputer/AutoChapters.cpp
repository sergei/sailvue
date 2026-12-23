#include "AutoChapters.h"

#include <algorithm>
#include <cstdlib>
#include <iomanip>
#include <memory>
#include <sstream>
#include "NavStats.h"

namespace {

using Type = ChapterTypes::ChapterType;

// Tacks, gybes and roundings by the wind angle, as chapters
class Maneuvers : public NavStatsEventsListener {
public:
    Maneuvers(uint64_t firstIdx, uint64_t lastIdx) : m_first(firstIdx), m_last(lastIdx) {}

    void onTack(uint32_t fromIdx, uint32_t toIdx, bool isTack, double) override {
        turns.push_back(make(fromIdx, toIdx, isTack ? "Tack" : "Gybe", Type::TACK_GYBE));
    }

    void onMarkRounding(uint32_t eventIdx, uint32_t fromIdx, uint32_t toIdx, bool isWindward) override {
        roundings.push_back(make(fromIdx, toIdx, isWindward ? "Windward mark" : "Leeward mark", Type::MARK_ROUNDING));
        roundings.back()->SetGunIdx(eventIdx);
    }

    std::vector<std::unique_ptr<Chapter>> turns, roundings;

private:
    std::unique_ptr<Chapter> make(uint64_t from, uint64_t to, const char *name, Type type) const {
        auto c = std::make_unique<Chapter>(std::max(from, m_first), std::min(to, m_last));
        c->SetName(name);
        c->setChapterType(type);
        return c;
    }

    uint64_t m_first, m_last;
};

uint64_t middle(const Chapter &c) { return (c.getStartIdx() + c.getEndIdx()) / 2; }
bool contains(const Chapter &c, uint64_t idx) { return idx >= c.getStartIdx() && idx <= c.getEndIdx(); }
bool overlap(const Chapter &a, const Chapter &b) {
    return a.getStartIdx() <= b.getEndIdx() && b.getStartIdx() <= a.getEndIdx();
}

std::string trimmed(const std::string &s) {
    auto from = s.find_first_not_of(" \t"), to = s.find_last_not_of(" \t");
    return from == std::string::npos ? "" : s.substr(from, to - from + 1);
}

bool same(const Chapter &a, const Chapter &b) {
    return a.getChapterType() == b.getChapterType() && a.getStartIdx() == b.getStartIdx() &&
           a.getEndIdx() == b.getEndIdx() && a.getGunIdx() == b.getGunIdx() && a.getName() == b.getName();
}

}

namespace AutoChapters {

int64_t userGunUtcMs(RaceData &race, const std::vector<InstrumentInput> &instruments) {
    for (const Chapter *c: race.getChapters()) {
        if (c->getChapterType() == Type::START && !c->isAuto() && c->getGunIdx() < instruments.size())
            return int64_t(instruments[c->getGunIdx()].utc.getUnixTimeMs());
    }
    return -1;
}

AutoChaptersResult update(RaceData &race, std::vector<InstrumentInput> &instruments, const CourseEvents &course,
                          Polars *polars, const SurfParams &surfParams) {
    AutoChaptersResult result;
    if (instruments.empty() || race.getStartIdx() >= instruments.size()) return result;
    const uint64_t first = race.getStartIdx();
    const uint64_t last = std::min<uint64_t>(race.getEndIdx(), instruments.size() - 1);

    std::vector<Chapter *> old, kept;
    for (Chapter *c: race.getChapters()) (c->isAuto() ? old : kept).push_back(c);

    auto idxAt = [&](int64_t utcMs) {
        auto from = instruments.begin() + long(first), to = instruments.begin() + long(last);
        auto it = std::lower_bound(from, to, utcMs, [](const InstrumentInput &ii, int64_t utc) {
            return int64_t(ii.utc.getUnixTimeMs()) < utc;
        });
        // The nearer of the two epochs around it
        if (it != from && utcMs - int64_t((it - 1)->utc.getUnixTimeMs()) < int64_t(it->utc.getUnixTimeMs()) - utcMs) --it;
        return uint64_t(it - instruments.begin());
    };
    auto around = [&](int64_t utcMs, int64_t beforeMs, int64_t afterMs, const std::string &name, Type type) {
        auto c = std::make_unique<Chapter>(idxAt(utcMs - beforeMs), idxAt(utcMs + afterMs));
        c->SetName(name);
        c->setChapterType(type);
        c->SetGunIdx(idxAt(utcMs));
        return c;
    };
    auto hasOwn = [&](Type type) {
        return std::any_of(kept.begin(), kept.end(), [type](const Chapter *c) { return c->getChapterType() == type; });
    };

    // An auto chapter the user only retyped or renamed: whatever it is now, it stands for the one found there again
    auto edited = [&](const Chapter &found) {
        return std::any_of(kept.begin(), kept.end(), [&found](const Chapter *c) {
            return c->getStartIdx() == found.getStartIdx() && c->getEndIdx() == found.getEndIdx();
        });
    };

    // Nothing is added before the gun or after the finish, as far as they are known. The user's finish wins; when its
    // time is not set and nothing else tells it, it is where the chapter ends.
    const uint64_t gunIdx = course.gunUtcMs >= 0 ? idxAt(course.gunUtcMs) : first;
    uint64_t finishIdx = course.finishUtcMs >= 0 ? idxAt(course.finishUtcMs) : last;
    for (const Chapter *c: kept) {
        if (c->getChapterType() != Type::FINISH) continue;
        if (c->hasGunIdx()) finishIdx = c->getGunIdx();
        else if (course.finishUtcMs < 0) finishIdx = c->getEndIdx();
    }
    auto inRace = [&](const Chapter &c) { return middle(c) >= gunIdx && middle(c) <= finishIdx; };

    std::vector<std::unique_ptr<Chapter>> found;

    // The start
    if (hasOwn(Type::START)) {
        result.notes.emplace_back("Start: kept yours");
    } else if (course.gunUtcMs >= 0) {
        found.push_back(around(course.gunUtcMs, START_BEFORE_MS, START_AFTER_MS, "Start", Type::START));
        result.notes.push_back("Start: the gun is from " + course.gunFrom);
    } else {
        result.notes.emplace_back("No start: the gun was not found in the race results, the GPS or the race timer");
    }

    // The finish
    if (hasOwn(Type::FINISH)) {
        result.notes.emplace_back("Finish: kept yours");
    } else if (course.finishUtcMs >= 0) {
        found.push_back(around(course.finishUtcMs, FINISH_BEFORE_MS, FINISH_AFTER_MS, "Finish", Type::FINISH));
        result.notes.push_back("Finish: the time is from " + course.finishFrom);
    } else {
        result.notes.push_back("No finish: " + course.finishMissing);
    }

    // The maneuvers, and the roundings: at the course marks, else by the wind angle
    Maneuvers maneuvers(first, last);
    NavStats navStats(instruments, maneuvers);
    for (uint64_t i = first; i < last; i++) navStats.update(i, instruments[i]);

    std::vector<std::unique_ptr<Chapter>> roundings;
    for (const auto &m: course.marks)
        roundings.push_back(around(m.utcMs, MARK_BEFORE_MS, MARK_AFTER_MS, m.name, Type::MARK_ROUNDING));
    // The turn at a mark and its rounding are one chapter: the rounding goes on to show the turn whole
    auto atMark = [&](const Chapter &turn, const MarkPass &m) {
        const InstrumentInput &ii = instruments[middle(turn)];
        const auto utc = ii.utc.getUnixTimeMs();
        return std::llabs(int64_t(utc) - m.utcMs) <= MARK_TURN_MS && ii.loc.isValid(utc) &&
               SailedRoute::distanceM({"", ii.loc.getLat(), ii.loc.getLon()}, {"", m.lat, m.lon}) <= MARK_TURN_M;
    };
    auto &allTurns = maneuvers.turns;
    allTurns.erase(std::remove_if(allTurns.begin(), allTurns.end(), [&](const auto &t) {
        for (size_t i = 0; i < course.marks.size(); i++) {
            if (!atMark(*t, course.marks[i])) continue;
            const auto utc = int64_t(instruments[middle(*t)].utc.getUnixTimeMs());
            Chapter &r = *roundings[i];
            r.setStartIdx(std::min<uint64_t>(r.getStartIdx(), t->getStartIdx()));
            r.setEndIdx(std::max({uint64_t(r.getEndIdx()), uint64_t(t->getEndIdx()), idxAt(utc + MARK_AFTER_MS)}));
            return true;
        }
        return false;
    }), allTurns.end());
    if (course.marks.empty()) roundings = std::move(maneuvers.roundings);
    int added = 0, own = 0;
    for (auto &r: roundings) {
        if (!inRace(*r)) continue;
        // The user's rounding, or the user's chapter of another type named by the mark
        bool have = edited(*r) || std::any_of(kept.begin(), kept.end(), [&](const Chapter *c) {
            return overlap(*c, *r) && (c->getChapterType() == Type::MARK_ROUNDING || trimmed(c->getName()) == r->getName());
        });
        if (have) {
            own++;
            continue;
        }
        found.push_back(std::move(r));
        added++;
    }
    auto count = [](int n, const std::string &one, const std::string &many) {
        return std::to_string(n) + " " + (n == 1 ? one : many);
    };
    result.notes.push_back(count(added, "mark rounding", "mark roundings") +
                           (course.marks.empty() ? " by the wind angle: no course marks to go by" : " from the course and our GPS") +
                           (own ? ", kept " + std::to_string(own) + " of yours" : ""));

    // Tacks and gybes, but not the ones a start, a rounding or a finish shows
    int turns = 0;
    std::vector<const Chapter *> shown;
    auto isPlace = [](const Chapter &c) {
        return c.getChapterType() == Type::START || c.getChapterType() == Type::MARK_ROUNDING || c.getChapterType() == Type::FINISH;
    };
    for (const auto &c: found) shown.push_back(c.get());
    for (const Chapter *c: kept) {
        if (isPlace(*c) || c->getChapterType() == Type::TACK_GYBE) shown.push_back(c);
    }
    for (auto &t: maneuvers.turns) {
        if (!inRace(*t)) continue;
        bool have = edited(*t) || std::any_of(shown.begin(), shown.end(), [&](const Chapter *c) { return contains(*c, middle(*t)); });
        if (have) continue;
        found.push_back(std::move(t));
        turns++;
    }
    result.notes.push_back(count(turns, "tack or gybe", "tacks and gybes"));

    // Surfs: they may overlap the others
    if (polars) {
        int surfs = 0;
        for (const auto &e: SurfDetector(*polars, instruments, surfParams).detect(first, last)) {
            std::ostringstream name;
            name << "Surf " << std::fixed << std::setprecision(1) << e.maxSpeedKts << " kts";
            auto c = std::make_unique<Chapter>(e.startIdx, e.endIdx);
            c->SetName(name.str());
            c->setChapterType(Type::SURF);
            if (!inRace(*c)) continue;
            bool have = edited(*c) || std::any_of(kept.begin(), kept.end(), [&](const Chapter *k) {
                return k->getChapterType() == Type::SURF && overlap(*k, *c);
            });
            if (have) continue;
            found.push_back(std::move(c));
            surfs++;
        }
        result.notes.push_back(count(surfs, "surf", "surfs"));
    } else {
        result.notes.emplace_back("No surfs: choose the polar file in the options first");
    }

    // An auto chapter found again as it was stays, with its clip
    for (Chapter *o: old) {
        auto again = std::find_if(found.begin(), found.end(), [o](const auto &c) { return same(*c, *o); });
        if (again != found.end()) {
            found.erase(again);
        } else {
            race.getChapters().remove(o);
            result.removed.push_back(o);
        }
    }
    for (auto &c: found) {
        c->setAuto(true);
        race.insertChapter(c.release());
    }
    return result;
}

}
