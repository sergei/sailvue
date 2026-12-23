#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimeZone>
#include "RaceFacts.h"

namespace fs = std::filesystem;

namespace {
    constexpr double NM_M = 1852.0;
    // ChapterTypes::ChapterType, without pulling the QML type in
    const char *const CHAPTER_TYPES[] = {"tack_gybe", "speed_performance", "start", "mark_rounding", "surf", "event", "finish"};

    QString iso(int64_t utcMs) {
        return QDateTime::fromMSecsSinceEpoch(utcMs, QTimeZone::UTC).toString(Qt::ISODateWithMs);
    }

    double round1(double v) { return std::round(v * 10) / 10; }

    // Haversine distance in meters
    double distanceM(double lat1, double lon1, double lat2, double lon2) {
        const double r = 6371000.0, d2r = M_PI / 180;
        double dLat = (lat2 - lat1) * d2r, dLon = (lon2 - lon1) * d2r;
        double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                   std::cos(lat1 * d2r) * std::cos(lat2 * d2r) * std::sin(dLon / 2) * std::sin(dLon / 2);
        return 2 * r * std::asin(std::min(1.0, std::sqrt(a)));
    }

    // Sums of a span of epochs, for averages
    struct Stats {
        int n = 0;
        double sog = 0, stw = 0, tws = 0, twsMin = INFINITY, twsMax = -INFINITY, absTwa = 0;
        int nSog = 0, nStw = 0, nTws = 0, nTwa = 0, nTwd = 0;
        double twdSin = 0, twdCos = 0;
        double distanceM = 0;

        void addTwd(double twd) {
            if (std::isnan(twd)) return;
            twdSin += std::sin(twd * M_PI / 180);
            twdCos += std::cos(twd * M_PI / 180);
            nTwd++;
        }

        [[nodiscard]] QJsonObject json() const {
            QJsonObject o;
            if (nSog) o["sogKn"] = round1(sog / nSog);
            if (nStw) o["stwKn"] = round1(stw / nStw);
            if (nTws) {
                o["twsKn"] = round1(tws / nTws);
                o["twsMinKn"] = round1(twsMin);
                o["twsMaxKn"] = round1(twsMax);
            }
            if (nTwa) o["twaAbsDeg"] = std::round(absTwa / nTwa);
            if (nTwd) o["twdDeg"] = std::round(std::fmod(std::atan2(twdSin, twdCos) * 180 / M_PI + 360, 360));
            return o;
        }
    };

    class Epochs {
    public:
        explicit Epochs(const RaceFactsInput &in) : m_in(in), m_v(*in.instruments) {}

        [[nodiscard]] int64_t utc(size_t i) const { return int64_t(m_v[i].utc.getUnixTimeMs()); }

        // First epoch at or after utcMs within the race, or raceEndIdx
        [[nodiscard]] size_t indexAt(int64_t utcMs) const {
            size_t lo = m_in.raceStartIdx, hi = std::min(m_in.raceEndIdx, m_v.size() - 1);
            while (lo < hi) {
                size_t mid = (lo + hi) / 2;
                if (utc(mid) < utcMs) lo = mid + 1; else hi = mid;
            }
            return lo;
        }

        // True wind direction with the last variation seen when this epoch has none
        double twd(size_t i) {
            const auto &e = m_v[i];
            const uint64_t t = e.utc.getUnixTimeMs();
            if (e.magVar.isValid(t)) m_lastVarDeg = e.magVar.getDegrees();
            if (!e.mag.isValid(t) || !e.twa.isValid(t) || std::isnan(m_lastVarDeg)) return NAN;
            return std::fmod(e.mag.getDegrees() + e.twa.getDegrees() + m_lastVarDeg + 720, 360);
        }

        Stats stats(size_t from, size_t to) {
            Stats s;
            to = std::min(to, m_v.size() - 1);
            // The variation before the span, looked for once
            if (!m_varSearched) {
                m_varSearched = true;
                for (size_t i = from; i-- > m_in.raceStartIdx && std::isnan(m_lastVarDeg);) twd(i);
            }
            double lastLat = NAN, lastLon = NAN;
            for (size_t i = from; i <= to; i++) {
                const auto &e = m_v[i];
                const uint64_t t = e.utc.getUnixTimeMs();
                s.n++;
                if (e.sog.isValid(t)) { s.sog += e.sog.getKnots(); s.nSog++; }
                if (e.sow.isValid(t)) { s.stw += e.sow.getKnots(); s.nStw++; }
                if (e.tws.isValid(t)) {
                    double k = e.tws.getKnots();
                    s.tws += k; s.nTws++;
                    s.twsMin = std::min(s.twsMin, k);
                    s.twsMax = std::max(s.twsMax, k);
                }
                if (e.twa.isValid(t)) { s.absTwa += std::fabs(e.twa.getDegrees()); s.nTwa++; }
                s.addTwd(twd(i));
                if (e.loc.isValid(t)) {
                    if (!std::isnan(lastLat)) s.distanceM += distanceM(lastLat, lastLon, e.loc.getLat(), e.loc.getLon());
                    lastLat = e.loc.getLat();
                    lastLon = e.loc.getLon();
                }
            }
            return s;
        }

        // The conditions at one epoch
        QJsonObject at(size_t i) {
            const auto &e = m_v[i];
            const uint64_t t = e.utc.getUnixTimeMs();
            QJsonObject o;
            if (e.loc.isValid(t)) { o["lat"] = e.loc.getLat(); o["lon"] = e.loc.getLon(); }
            if (e.sog.isValid(t)) o["sogKn"] = round1(e.sog.getKnots());
            if (e.sow.isValid(t)) o["stwKn"] = round1(e.sow.getKnots());
            if (e.tws.isValid(t)) o["twsKn"] = round1(e.tws.getKnots());
            if (e.twa.isValid(t)) o["twaDeg"] = std::round(e.twa.getDegrees());
            double d = twd(i);
            if (!std::isnan(d)) o["twdDeg"] = std::round(d);
            return o;
        }

    private:
        const RaceFactsInput &m_in;
        const std::vector<InstrumentInput> &m_v;
        double m_lastVarDeg = NAN;
        bool m_varSearched = false;
    };

    QString pointOfSail(const Stats &s) {
        if (!s.nTwa) return "";
        double twa = s.absTwa / s.nTwa;
        return twa < 70 ? "upwind" : twa < 120 ? "reach" : "downwind";
    }
}

static bool isBlank(const std::string &s) { return s.find_first_not_of(" \t\r\n") == std::string::npos; }

CrewNotes CrewNotes::of(RaceData &race, const std::vector<InstrumentInput> &instruments) {
    CrewNotes notes;
    if (!isBlank(race.getNotesBeforeStart())) notes.beforeStart = race.getNotesBeforeStart();
    if (!isBlank(race.getNotesAfterFinish())) notes.afterFinish = race.getNotesAfterFinish();
    for (const Chapter *c: race.getChapters()) {
        const size_t from = c->getStartIdx(), to = c->getEndIdx(), gun = c->getGunIdx();
        if (isBlank(c->getNotes()) || from >= instruments.size() || to >= instruments.size()) continue;
        auto utc = [&](size_t i) { return int64_t(instruments[i].utc.getUnixTimeMs()); };
        // The same moment as "atUtc" of the chapter in the facts
        notes.chapters.push_back({c->getName(), c->getNotes(),
                                  utc(gun > 0 && gun < instruments.size() ? gun : from), utc(from), utc(to)});
    }
    std::sort(notes.chapters.begin(), notes.chapters.end(), [](auto &a, auto &b) { return a.atUtcMs < b.atUtcMs; });
    return notes;
}

QJsonObject CrewNotes::toJson() const {
    QJsonObject o;
    if (!beforeStart.empty()) o["beforeStart"] = QString::fromStdString(beforeStart);
    if (!afterFinish.empty()) o["afterFinish"] = QString::fromStdString(afterFinish);
    QJsonArray a;
    for (const auto &c: chapters) {
        a.append(QJsonObject{{"name", QString::fromStdString(c.name)}, {"note", QString::fromStdString(c.note)},
                             {"atUtc", iso(c.atUtcMs)}, {"startUtc", iso(c.startUtcMs)}, {"endUtc", iso(c.endUtcMs)}});
    }
    if (!a.isEmpty()) o["chapters"] = a;
    return o;
}

std::string RaceFacts::updateNotes(const fs::path &file, const CrewNotes &notes, int64_t raceStartUtcMs,
                                   int64_t raceEndUtcMs) {
    std::ifstream in(file);
    if (!in) return file.string() + " not found: export the race to Premiere again";
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    QJsonObject facts = QJsonDocument::fromJson(QByteArray::fromStdString(text)).object();
    if (facts.isEmpty()) return file.string() + " can't be read: export the race to Premiere again";
    auto utcMs = [&](const char *key) {
        return QDateTime::fromString(facts[key].toString(), Qt::ISODateWithMs).toMSecsSinceEpoch();
    };
    if (utcMs("raceEndUtc") < raceStartUtcMs || utcMs("raceStartUtc") > raceEndUtcMs)
        return "This export is of another race than the one selected";
    QJsonObject o = notes.toJson();
    if (facts["crewNotes"].toObject() == o) return "";
    if (o.isEmpty()) facts.remove("crewNotes"); else facts["crewNotes"] = o;
    try {
        write(facts, file);
    } catch (const std::exception &e) {
        return e.what();
    }
    return "";
}

double RaceFacts::trueWindDirection(const InstrumentInput &e) {
    const uint64_t t = e.utc.getUnixTimeMs();
    if (!e.mag.isValid(t) || !e.twa.isValid(t) || !e.magVar.isValid(t)) return NAN;
    return std::fmod(e.mag.getDegrees() + e.twa.getDegrees() + e.magVar.getDegrees() + 720, 360);
}

QJsonObject RaceFacts::build(const RaceFactsInput &in) {
    QJsonObject facts;
    facts["version"] = 1;
    facts["project"] = QString::fromStdString(in.projectName);
    if (!in.raceInfoFolder.empty()) facts["raceInfoFolder"] = QString::fromStdString(in.raceInfoFolder);
    facts["cameraUtcOffsetMs"] = qint64(in.cameraUtcOffsetMs);
    if (QJsonObject notes = in.notes.toJson(); !notes.isEmpty()) facts["crewNotes"] = notes;
    const auto &v = *in.instruments;
    if (v.empty() || in.raceStartIdx >= v.size() || in.raceEndIdx < in.raceStartIdx) return facts;
    Epochs ep(in);
    const size_t lastIdx = std::min(in.raceEndIdx, v.size() - 1);
    const int64_t raceStart = ep.utc(in.raceStartIdx), raceEnd = ep.utc(lastIdx);
    facts["raceStartUtc"] = iso(raceStart);
    facts["raceEndUtc"] = iso(raceEnd);

    // The course
    if (!in.route.isEmpty()) {
        QJsonObject course;
        course["name"] = QString::fromStdString(in.route.routeName());
        QJsonArray points;
        double total = 0;
        const auto &pts = in.route.points();
        for (size_t i = 0; i < pts.size(); i++) {
            QJsonObject p{{"name", QString::fromStdString(pts[i].name)}, {"lat", pts[i].lat}, {"lon", pts[i].lon}};
            if (i > 0) {
                double d = SailedRoute::distanceM(pts[i - 1], pts[i]);
                total += d;
                p["legNm"] = std::round(d / NM_M * 100) / 100;
                p["legBearingTrueDeg"] = std::round(SailedRoute::bearingDeg(pts[i - 1], pts[i]));
            }
            points.append(p);
        }
        course["points"] = points;
        course["lengthNm"] = std::round(total / NM_M * 100) / 100;
        facts["course"] = course;
    }

    // Our race: from the gun to the finish
    const int64_t gun = in.gunUtcMs >= 0 ? in.gunUtcMs : raceStart;
    const int64_t finish = in.finishUtcMs >= 0 ? in.finishUtcMs : raceEnd;
    QJsonObject ours;
    if (in.gunUtcMs >= 0) ours["gunUtc"] = iso(in.gunUtcMs);
    if (in.finishUtcMs >= 0) {
        ours["finishUtc"] = iso(in.finishUtcMs);
        ours["elapsedSec"] = double(in.finishUtcMs - gun) / 1000;
    }
    {
        Stats s = ep.stats(ep.indexAt(gun), ep.indexAt(finish));
        QJsonObject o = s.json();
        o["sailedNm"] = std::round(s.distanceM / NM_M * 100) / 100;
        ours["conditions"] = o;
    }
    facts["ours"] = ours;

    // Chapters, in time order
    std::vector<FactChapter> chapters = in.chapters;
    std::sort(chapters.begin(), chapters.end(), [](auto &a, auto &b) { return a.startIdx < b.startIdx; });
    QJsonArray chapterArray;
    int tacks = 0, gybes = 0;
    std::vector<std::pair<int64_t, bool>> maneuvers;   // utc, is a tack
    for (const auto &c: chapters) {
        if (c.startIdx >= v.size() || c.endIdx >= v.size()) continue;
        QJsonObject o;
        o["name"] = QString::fromStdString(c.name);
        o["type"] = c.type >= 0 && c.type < int(std::size(CHAPTER_TYPES)) ? CHAPTER_TYPES[c.type] : "other";
        o["startUtc"] = iso(ep.utc(c.startIdx));
        o["endUtc"] = iso(ep.utc(c.endIdx));
        size_t key = c.gunIdx > 0 && c.gunIdx < v.size() ? c.gunIdx : c.startIdx;
        o["atUtc"] = iso(ep.utc(key));
        // Before and after, for maneuvers: what changed
        o["before"] = ep.at(c.startIdx);
        o["after"] = ep.at(c.endIdx);
        if (c.type == 0) {
            // Tack or gybe by the true wind angle in the middle: through the wind or downwind
            const auto &e = v[key];
            bool tack = !e.twa.isValid(e.utc.getUnixTimeMs()) || std::fabs(e.twa.getDegrees()) < 90;
            o["maneuver"] = tack ? "tack" : "gybe";
            (tack ? tacks : gybes)++;
            maneuvers.emplace_back(ep.utc(key), tack);
        }
        chapterArray.append(o);
    }
    facts["chapters"] = chapterArray;
    ours["tacks"] = tacks;
    ours["gybes"] = gybes;
    facts["ours"] = ours;

    // Legs: from the gun to each leg end, the last one to the finish
    std::vector<NamedTime> ends;
    for (const auto &e: in.legEnds) {
        if (e.utcMs > gun && e.utcMs < finish) ends.push_back(e);
    }
    std::sort(ends.begin(), ends.end(), [](auto &a, auto &b) { return a.utcMs < b.utcMs; });
    ends.push_back({finish, in.finishUtcMs >= 0 ? "Finish" : "End"});
    QJsonArray legs;
    int64_t from = gun;
    std::string fromName = "Start";
    for (const auto &e: ends) {
        Stats s = ep.stats(ep.indexAt(from), ep.indexAt(e.utcMs));
        QJsonObject leg = s.json();
        leg["from"] = QString::fromStdString(fromName);
        leg["to"] = QString::fromStdString(e.name);
        leg["fromUtc"] = iso(from);
        leg["toUtc"] = iso(e.utcMs);
        leg["durationSec"] = double(e.utcMs - from) / 1000;
        leg["sailedNm"] = std::round(s.distanceM / NM_M * 100) / 100;
        leg["pointOfSail"] = pointOfSail(s);
        int legTacks = 0, legGybes = 0;
        for (auto &[t, tack]: maneuvers) {
            if (t >= from && t < e.utcMs) (tack ? legTacks : legGybes)++;
        }
        leg["tacks"] = legTacks;
        leg["gybes"] = legGybes;
        legs.append(leg);
        from = e.utcMs;
        fromName = e.name;
    }
    facts["legs"] = legs;

    // The fleet: finishers by elapsed time from the gun, then the others by marks rounded
    std::vector<const BoatRaceResult *> boats;
    for (const auto &b: in.fleet) boats.push_back(&b);
    std::stable_sort(boats.begin(), boats.end(), [](const BoatRaceResult *a, const BoatRaceResult *b) {
        if (a->finished != b->finished) return a->finished;
        if (a->finished) return a->finishUtcMs < b->finishUtcMs;
        return a->marksRounded > b->marksRounded;
    });
    QJsonArray fleet;
    int position = 0;
    for (const auto *b: boats) {
        QJsonObject o;
        o["name"] = QString::fromStdString(b->name);
        o["mmsi"] = qint64(b->mmsi);
        if (b->own) o["own"] = true;
        o["started"] = b->started;
        if (b->startUtcMs >= 0) o["startUtc"] = iso(b->startUtcMs);
        o["marksRounded"] = b->marksRounded;
        o["marksTotal"] = b->marksTotal;
        o["finished"] = b->finished;
        if (b->finished) {
            o["finishUtc"] = iso(b->finishUtcMs);
            o["elapsedFromGunSec"] = double(b->finishUtcMs - gun) / 1000;
            o["aisPosition"] = ++position;   // By AIS finish time, not corrected for handicap
        } else if (b->lastUtcMs >= 0) {
            o["aisEndsUtc"] = iso(b->lastUtcMs);   // Often the recording ending, not a retirement
        }
        QJsonArray marks;
        for (size_t i = 0; i < b->markUtcMs.size(); i++) {
            if (b->markUtcMs[i] < 0) continue;
            QJsonObject m;
            if (!in.route.isEmpty() && i + 1 < in.route.points().size())
                m["mark"] = QString::fromStdString(in.route.points()[i + 1].name);
            m["utc"] = iso(b->markUtcMs[i]);
            marks.append(m);
        }
        o["marks"] = marks;
        fleet.append(o);
    }
    facts["fleet"] = fleet;

    // The standings at each mark: the boats in the order the AIS saw them pass it, and how far behind the first.
    // The narration gives them at the live rounding.
    QJsonArray standings;
    size_t markCount = 0;
    for (const auto &b: in.fleet) markCount = std::max(markCount, b.markUtcMs.size());
    for (size_t i = 0; i < markCount; i++) {
        std::vector<std::pair<int64_t, const BoatRaceResult *>> passed;
        for (const auto &b: in.fleet) {
            if (i < b.markUtcMs.size() && b.markUtcMs[i] >= 0) passed.emplace_back(b.markUtcMs[i], &b);
        }
        if (passed.empty()) continue;
        std::stable_sort(passed.begin(), passed.end(), [](auto &x, auto &y) { return x.first < y.first; });
        QJsonObject mark;
        if (!in.route.isEmpty() && i + 1 < in.route.points().size())
            mark["mark"] = QString::fromStdString(in.route.points()[i + 1].name);
        QJsonArray order;
        for (const auto &[utc, b]: passed) {
            QJsonObject o;
            o["name"] = QString::fromStdString(b->name);
            if (b->own) o["own"] = true;
            o["utc"] = iso(utc);
            o["behindFirstSec"] = double(utc - passed.front().first) / 1000;
            order.append(o);
        }
        mark["order"] = order;
        standings.append(mark);
    }
    facts["standingsAtMarks"] = standings;

    // Our wind and position every step, from before the gun to the finish: the generator compares it with the
    // forecast and looks up the currents
    QJsonArray wind;
    const int64_t step = int64_t(std::max(1, in.windStepSec)) * 1000;
    const int64_t logFrom = std::max(raceStart, gun - int64_t(in.windBeforeGunMin) * 60000);
    for (int64_t t = logFrom; t < finish; t += step) {
        size_t a = ep.indexAt(t), b = ep.indexAt(t + step);
        if (a >= b) continue;
        Stats s = ep.stats(a, b - 1);
        QJsonObject o = s.json();
        o.remove("twsMinKn");
        QJsonObject here = ep.at(a);
        if (here.contains("lat")) {
            o["lat"] = here["lat"];
            o["lon"] = here["lon"];
        }
        o["utc"] = iso(t);
        wind.append(o);
    }
    facts["windLog"] = wind;
    return facts;
}

void RaceFacts::write(const QJsonObject &facts, const fs::path &file) {
    auto part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary);
        out << QJsonDocument(facts).toJson(QJsonDocument::Indented).toStdString();
        if (!out) throw std::runtime_error("Cannot write " + part.string());
    }
    fs::rename(part, file);
}

fs::path RaceFacts::pathFor(const fs::path &prprojFile) {
    auto p = prprojFile;
    p.replace_extension(".sailvue-race-facts.json");
    return p;
}
