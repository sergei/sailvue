#ifndef SAILVUE_CURRENTSOURCE_H
#define SAILVUE_CURRENTSOURCE_H

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include "navcomputer/CurrentField.h"

// Area of a clip, in degrees
struct GeoBounds {
    double latS = 0, latN = 0, lonW = 0, lonE = 0;
    [[nodiscard]] double centerLat() const { return (latS + latN) / 2; }
    [[nodiscard]] double centerLon() const { return (lonW + lonE) / 2; }
};

// Tidal currents from Tidetech (api.tidetech.org, data API v1).
// v1 gives only the latest forecast of a model: about five days from 00:00 UTC today, as one GRIB file.
// So each download is kept: its messages are split by UTC day into <cache>/<dataset>/<YYYY-MM-DD>.grb,
// a newer download replacing the days it covers. A race is covered when the data was fetched on race day
// or up to about four days before.
// An archive folder of whole forecasts downloaded earlier, named <dataset>-YYYY-MM-DD-HH.grb by the day they were
// issued, is read as it is: for a clip, the newest forecast issued on or before its day that covers it.
class CurrentSource {
public:
    CurrentSource(std::filesystem::path cacheDir, std::string apiKey, std::filesystem::path archiveDir = {});

    // progress(done, total) in bytes, returns true to stop
    using Progress = std::function<bool(int64_t, int64_t)>;

    // The current model covering a point: the finest of the "Currents" datasets whose extent contains it.
    // The dataset list is cached for a week. Empty with error set if there is none.
    std::string datasetFor(double lat, double lon, std::string &error);

    // Downloads the dataset's latest forecast into the cache. Returns false with error set on failure or stop.
    bool download(const std::string &dataset, const Progress &progress, std::string &error);

    // The cached currents over the area for [fromUtcMs, toUtcMs]; empty when none
    std::shared_ptr<CurrentField> load(const std::string &dataset, const GeoBounds &area, int64_t fromUtcMs,
                                       int64_t toUtcMs) const;
    // The same from the archive folder: the newest forecast issued on or before fromUtcMs's day that covers
    // the window, else the one that covers most of it; empty when none
    std::shared_ptr<CurrentField> loadFromArchive(const std::string &dataset, const GeoBounds &area,
                                                  int64_t fromUtcMs, int64_t toUtcMs) const;

    // The currents for a clip: loads them from the cache, downloading the forecast first when the cache
    // doesn't cover the window, the forecast may and it wasn't downloaded in the last hours.
    // Returns null with message saying why when there is no data for the whole window;
    // message may also carry a note when there is data.
    std::shared_ptr<CurrentField> fetch(const GeoBounds &area, int64_t fromUtcMs, int64_t toUtcMs,
                                        const Progress &progress, std::string &message);

    // Splits a downloaded GRIB file by UTC day into the dataset's cache folder
    bool store(const std::string &dataset, const std::string &gribBytes, std::string &error);

    [[nodiscard]] std::filesystem::path datasetDir(const std::string &dataset) const { return m_cacheDir / dataset; }
    [[nodiscard]] bool hasKey() const { return !m_apiKey.empty(); }

    // The API key: the app setting, else SAILVUE_TIDETECH_KEY in the environment
    static std::string apiKey();
    static void setApiKey(const std::string &key);
    // The archive folder: the app setting, else ~/currents when it exists; empty if none
    static std::filesystem::path archiveDir();
    static void setArchiveDir(const std::filesystem::path &dir);

    static constexpr const char *ATTRIBUTION = "Currents: Tidetech";

private:
    bool get(const std::string &url, std::string &body, const Progress &progress, std::string &error) const;

    std::filesystem::path m_cacheDir;
    std::string m_apiKey;
    std::filesystem::path m_archiveDir;
};

#endif //SAILVUE_CURRENTSOURCE_H
