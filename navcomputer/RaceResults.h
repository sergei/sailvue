#ifndef SAILVUE_RACERESULTS_H
#define SAILVUE_RACERESULTS_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <QTimeZone>

// One boat in one race, from the results of the race committee
struct ResultRow {
    std::string boat;
    int64_t startUtcMs = -1;    // Of its fleet
    int64_t finishUtcMs = -1;   // -1 if it did not finish
};

// The official times of our race
struct OfficialTimes {
    bool boatFound = false;     // Our boat is in the results: startUtcMs is ours
    int64_t startUtcMs = -1;
    int64_t finishUtcMs = -1;   // -1 if we did not finish, or are not in the results
    // The starts of all the fleets within the race, ascending: for when our boat is not found
    std::vector<int64_t> fleetStarts;
};

// The results in the race info folder: CSV files as Jibeset exports them, with the columns Boat, Race-date
// (month/day/year), Start_time and Finish Time or Elapsed Time, times of day in the zone given
namespace RaceResults {
    std::vector<ResultRow> parse(const std::string &csv, const QTimeZone &zone);
    // Every *.csv in the folder with these columns; others are ignored
    std::vector<ResultRow> readFolder(const std::filesystem::path &folder, const QTimeZone &zone);
    // The rows whose start is within the race. The boat name is compared without case, spaces or punctuation.
    OfficialTimes find(const std::vector<ResultRow> &rows, const std::string &boat, int64_t raceStartUtcMs,
                       int64_t raceEndUtcMs);
}

#endif //SAILVUE_RACERESULTS_H
