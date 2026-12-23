#include "RaceResults.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>
#include <QDate>
#include <QDateTime>
#include <QRegularExpression>
#include <QString>
#include <QTime>

namespace fs = std::filesystem;

namespace {

// Lowercase letters and digits only
std::string normalized(const std::string &s) {
    std::string out;
    for (unsigned char c: s) {
        if (std::isalnum(c) || c >= 0x80) out += char(std::tolower(c));
    }
    return out;
}

// Records of a CSV; quoted fields may hold commas, quotes and line ends
std::vector<std::vector<std::string>> records(const std::string &csv) {
    std::vector<std::vector<std::string>> all;
    std::vector<std::string> record;
    std::string field;
    bool quoted = false;
    auto endRecord = [&]() {
        record.push_back(field);
        field.clear();
        if (record.size() > 1 || !record[0].empty()) all.push_back(record);
        record.clear();
    };
    for (size_t i = 0; i < csv.size(); i++) {
        char c = csv[i];
        if (quoted) {
            if (c != '"') field += c;
            else if (i + 1 < csv.size() && csv[i + 1] == '"') field += csv[++i];
            else quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == ',') {
            record.push_back(field);
            field.clear();
        } else if (c == '\n') {
            endRecord();
        } else if (c != '\r') {
            field += c;
        }
    }
    if (!field.empty() || !record.empty()) endRecord();
    return all;
}

QDate parseDate(const std::string &s) {
    static const QRegularExpression us(R"(^\s*(\d{1,2})/(\d{1,2})/(\d{2}|\d{4})\s*$)");
    auto m = us.match(QString::fromStdString(s));
    if (!m.hasMatch()) return QDate::fromString(QString::fromStdString(s).trimmed(), Qt::ISODate);
    int year = m.captured(3).toInt();
    return {year < 100 ? 2000 + year : year, m.captured(1).toInt(), m.captured(2).toInt()};
}

// Seconds of h:mm:ss, more than 24 hours too; -1 if it is something else, like DNF
int64_t parseSeconds(const std::string &s) {
    static const QRegularExpression hms(R"(^\s*(\d{1,3}):(\d{2}):(\d{2})\s*$)");
    auto m = hms.match(QString::fromStdString(s));
    if (!m.hasMatch()) return -1;
    return m.captured(1).toInt() * 3600 + m.captured(2).toInt() * 60 + m.captured(3).toInt();
}

int64_t utcMs(const QDate &date, int64_t secondOfDay, const QTimeZone &zone) {
    if (!date.isValid() || secondOfDay < 0 || secondOfDay >= 24 * 3600) return -1;
    return QDateTime(date, QTime(0, 0).addSecs(int(secondOfDay)), zone).toMSecsSinceEpoch();
}

}

namespace RaceResults {

std::vector<ResultRow> parse(const std::string &csv, const QTimeZone &zone) {
    std::vector<ResultRow> rows;
    auto all = records(csv);
    if (all.empty()) return rows;
    auto column = [&](const std::string &name) {
        for (size_t i = 0; i < all[0].size(); i++) {
            if (normalized(all[0][i].substr(all[0][i].rfind("\xEF\xBB\xBF", 0) == 0 ? 3 : 0)) == name) return int(i);
        }
        return -1;
    };
    const int boat = column("boat"), date = column("racedate"), start = column("starttime");
    const int finish = column("finishtime"), elapsed = column("elapsedtime");
    if (boat < 0 || date < 0 || start < 0) return rows;

    for (size_t i = 1; i < all.size(); i++) {
        auto cell = [&](int c) { return c >= 0 && c < int(all[i].size()) ? all[i][c] : std::string(); };
        ResultRow row;
        row.boat = cell(boat);
        QDate day = parseDate(cell(date));
        row.startUtcMs = utcMs(day, parseSeconds(cell(start)), zone);
        if (row.startUtcMs < 0) continue;
        // The elapsed time is right for a race over midnight too
        if (int64_t sec = parseSeconds(cell(elapsed)); sec > 0) {
            row.finishUtcMs = row.startUtcMs + sec * 1000;
        } else if (int64_t at = parseSeconds(cell(finish)); at >= 0) {
            row.finishUtcMs = utcMs(day, at, zone);
            if (row.finishUtcMs >= 0 && row.finishUtcMs < row.startUtcMs)
                row.finishUtcMs = utcMs(day.addDays(1), at, zone);
        }
        rows.push_back(row);
    }
    return rows;
}

std::vector<ResultRow> readFolder(const fs::path &folder, const QTimeZone &zone) {
    std::vector<ResultRow> rows;
    std::error_code ec;
    std::set<fs::path> files;   // In a fixed order
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::string ext = it->path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (ext == ".csv" && it->path().filename().string()[0] != '.') files.insert(it->path());
    }
    for (const auto &file: files) {
        std::ifstream in(file, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto more = parse(text, zone);
        rows.insert(rows.end(), more.begin(), more.end());
    }
    return rows;
}

OfficialTimes find(const std::vector<ResultRow> &rows, const std::string &boat, int64_t raceStartUtcMs,
                   int64_t raceEndUtcMs) {
    OfficialTimes times;
    const std::string ours = normalized(boat);
    std::set<int64_t> starts;
    for (const auto &row: rows) {
        if (row.startUtcMs < raceStartUtcMs || row.startUtcMs > raceEndUtcMs) continue;
        starts.insert(row.startUtcMs);
        if (times.boatFound || ours.empty() || normalized(row.boat) != ours) continue;
        times.boatFound = true;
        times.startUtcMs = row.startUtcMs;
        if (row.finishUtcMs > row.startUtcMs && row.finishUtcMs <= raceEndUtcMs) times.finishUtcMs = row.finishUtcMs;
    }
    times.fleetStarts.assign(starts.begin(), starts.end());
    return times;
}

}
