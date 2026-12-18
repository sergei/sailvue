#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <QDateTime>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QTimeZone>
#include <QUrlQuery>
#include "CurrentSource.h"

static const char *API = "https://api.tidetech.org/v1/";
static const char *SETTINGS_KEY = "tidetechApiKey";
static const char *ARCHIVE_KEY = "currentsArchiveDir";
static constexpr int64_t HOUR_MS = 3600 * 1000;
static constexpr int64_t DAY_MS = 24 * HOUR_MS;
static constexpr int64_t FORECAST_DAYS = 5;
static constexpr auto DATASETS_MAX_AGE = std::chrono::hours(24 * 7);
static constexpr auto DOWNLOAD_AGAIN_AFTER = std::chrono::hours(3);

static std::string dayName(int64_t utcMs) {
    return QDateTime::fromMSecsSinceEpoch(utcMs, QTimeZone::UTC).date().toString(Qt::ISODate).toStdString();
}

static int64_t dayStart(int64_t utcMs) {
    return utcMs - ((utcMs % DAY_MS) + DAY_MS) % DAY_MS;
}

static bool olderThan(const std::filesystem::path &p, std::chrono::hours age) {
    std::error_code ec;
    auto t = std::filesystem::last_write_time(p, ec);
    if (ec) return true;
    return std::filesystem::file_time_type::clock::now() - t > age;
}

static std::string formatUtc(int64_t utcMs) {
    return QDateTime::fromMSecsSinceEpoch(utcMs, QTimeZone::UTC).toString("yyyy-MM-dd HH:mm 'UTC'").toStdString();
}

CurrentSource::CurrentSource(std::filesystem::path cacheDir, std::string apiKey, std::filesystem::path archiveDir)
    : m_cacheDir(std::move(cacheDir)), m_apiKey(std::move(apiKey)), m_archiveDir(std::move(archiveDir)) {}

std::filesystem::path CurrentSource::archiveDir() {
    QString dir = QSettings().value(ARCHIVE_KEY).toString();
    if (dir.isEmpty()) {
        QString home = QDir::home().filePath("currents");
        if (QDir(home).exists()) dir = home;
    }
    return dir.toStdString();
}

void CurrentSource::setArchiveDir(const std::filesystem::path &dir) {
    QSettings().setValue(ARCHIVE_KEY, QString::fromStdString(dir.string()));
}

std::string CurrentSource::apiKey() {
    QString key = QSettings().value(SETTINGS_KEY).toString().trimmed();
    if (key.isEmpty()) key = qEnvironmentVariable("SAILVUE_TIDETECH_KEY").trimmed();
    return key.toStdString();
}

void CurrentSource::setApiKey(const std::string &key) {
    QSettings().setValue(SETTINGS_KEY, QString::fromStdString(key).trimmed());
}

bool CurrentSource::get(const std::string &url, std::string &body, const Progress &progress,
                        std::string &error) const {
    QNetworkAccessManager nam;
    QEventLoop loop;
    QUrl qurl(QString::fromStdString(url));
    QUrlQuery query(qurl);
    query.addQueryItem("api_key", QString::fromStdString(m_apiKey));
    qurl.setQuery(query);
    QNetworkRequest req(qurl);
    req.setHeader(QNetworkRequest::UserAgentHeader, "sailvue");
    req.setTransferTimeout(120000);
    QNetworkReply *reply = nam.get(req);
    bool stopped = false;
    QObject::connect(reply, &QNetworkReply::downloadProgress, &loop, [&](qint64 done, qint64 total) {
        if (progress && progress(done, total)) {
            stopped = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QByteArray data = reply->readAll();
    reply->deleteLater();
    if (stopped) {
        error = "Stopped";
        return false;
    }
    if (status == 401 || status == 403) {
        error = "Tidetech refused the API key";
        return false;
    }
    if (reply->error() != QNetworkReply::NoError || status != 200) {
        error = "Tidetech: " + (status ? "HTTP " + std::to_string(status) + " " : std::string()) +
                reply->errorString().toStdString();
        return false;
    }
    body.assign(data.constData(), size_t(data.size()));
    return true;
}

std::string CurrentSource::datasetFor(double lat, double lon, std::string &error) {
    auto listPath = m_cacheDir / "datasets.json";
    if ((!std::filesystem::exists(listPath) || olderThan(listPath, DATASETS_MAX_AGE)) && hasKey()) {
        std::string body, err;
        if (get(std::string(API) + "metadata/", body, {}, err)) {
            std::filesystem::create_directories(m_cacheDir);
            std::ofstream(listPath, std::ios::binary) << body;
        } else {
            std::cerr << "Currents: cannot list the datasets: " << err << std::endl;
        }
    }
    QFile f(QString::fromStdString(listPath.string()));
    if (!f.open(QIODevice::ReadOnly)) {
        error = hasKey() ? "Cannot list the Tidetech datasets" : "Set the Tidetech API key";
        return "";
    }
    QJsonArray list = QJsonDocument::fromJson(f.readAll()).array();
    std::string best;
    double bestRes = 1e9;
    for (const auto &item: list) {
        QJsonObject d = item.toObject();
        if (d["group"].toString() != "Currents") continue;
        QJsonArray ring = d["geom"].toObject()["coordinates"].toArray().first().toArray();
        if (ring.isEmpty()) continue;
        double w = 1e9, e = -1e9, s = 1e9, n = -1e9;
        for (const auto &c: ring) {
            double x = c.toArray()[0].toDouble(), y = c.toArray()[1].toDouble();
            w = std::min(w, x); e = std::max(e, x); s = std::min(s, y); n = std::max(n, y);
        }
        if (lon < w || lon > e || lat < s || lat > n) continue;
        double res = d["resolution_degrees"].toVariant().toDouble();
        if (res <= 0) res = 1;
        if (res < bestRes) {
            bestRes = res;
            best = d["name"].toString().toStdString();
        }
    }
    if (best.empty()) error = "No Tidetech current model covers this area";
    return best;
}

bool CurrentSource::store(const std::string &dataset, const std::string &gribBytes, std::string &error) {
    std::vector<Grib1Message> messages;
    if (!Grib1::parse(gribBytes, messages, error, false)) return false;
    std::map<std::string, std::string> days;
    for (const auto &m: messages) {
        days[dayName(m.validUtcMs)].append(gribBytes, m.offset, m.length);
    }
    auto dir = datasetDir(dataset);
    std::filesystem::create_directories(dir);
    for (const auto &[day, bytes]: days) {
        auto path = dir / (day + ".grb");
        auto part = path;
        part += ".part";
        {
            std::ofstream out(part, std::ios::binary);
            out.write(bytes.data(), std::streamsize(bytes.size()));
            if (!out) {
                error = "Cannot write " + part.string();
                return false;
            }
        }
        std::filesystem::rename(part, path);
    }
    std::ofstream(dir / "last-download") << formatUtc(QDateTime::currentMSecsSinceEpoch()) << std::endl;
    std::cout << "Currents: " << dataset << ", " << messages.size() << " messages, days " << days.begin()->first
              << " to " << days.rbegin()->first << std::endl;
    return true;
}

bool CurrentSource::download(const std::string &dataset, const Progress &progress, std::string &error) {
    if (!hasKey()) {
        error = "Set the Tidetech API key";
        return false;
    }
    std::string body;
    if (!get(std::string(API) + "dataset/" + dataset + "/data/?file_format=grb", body, progress, error)) return false;
    return store(dataset, body, error);
}

std::shared_ptr<CurrentField> CurrentSource::load(const std::string &dataset, const GeoBounds &area,
                                                  int64_t fromUtcMs, int64_t toUtcMs) const {
    auto field = std::make_shared<CurrentField>();
    // The days of the window, and the step either side of it
    for (int64_t day = dayStart(fromUtcMs - HOUR_MS); day <= toUtcMs + HOUR_MS; day += DAY_MS) {
        auto path = datasetDir(dataset) / (dayName(day) + ".grb");
        if (!std::filesystem::exists(path)) continue;
        std::vector<Grib1Message> messages;
        std::string error;
        if (!Grib1::read(path, messages, error)) {
            std::cerr << "Currents: " << path << ": " << error << std::endl;
            continue;
        }
        field->add(messages, area.latS, area.latN, area.lonW, area.lonE, fromUtcMs, toUtcMs);
    }
    return field;
}

std::shared_ptr<CurrentField> CurrentSource::loadFromArchive(const std::string &dataset, const GeoBounds &area,
                                                             int64_t fromUtcMs, int64_t toUtcMs) const {
    std::error_code ec;
    if (m_archiveDir.empty() || !std::filesystem::is_directory(m_archiveDir, ec)) return std::make_shared<CurrentField>();
    // Forecasts by the day they were issued; each starts at 00:00 UTC that day
    const QRegularExpression re(QString("^%1-(\\d{4}-\\d{2}-\\d{2})(-\\d{2})?\\.grb$")
                                    .arg(QRegularExpression::escape(QString::fromStdString(dataset))));
    std::vector<std::pair<int64_t, std::filesystem::path>> forecasts;
    for (const auto &e: std::filesystem::directory_iterator(m_archiveDir, ec)) {
        auto m = re.match(QString::fromStdString(e.path().filename().string()));
        if (!m.hasMatch()) continue;
        QDate day = QDate::fromString(m.captured(1), Qt::ISODate);
        if (!day.isValid()) continue;
        int64_t issued = QDateTime(day, QTime(0, 0), QTimeZone::UTC).toMSecsSinceEpoch();
        if (issued <= fromUtcMs) forecasts.emplace_back(issued, e.path());
    }
    std::sort(forecasts.begin(), forecasts.end(), [](const auto &a, const auto &b) { return a.first > b.first; });

    std::shared_ptr<CurrentField> best = std::make_shared<CurrentField>();
    for (const auto &[issued, path]: forecasts) {
        if (fromUtcMs - issued > FORECAST_DAYS * DAY_MS) break;   // Older ones end before the clip
        std::vector<Grib1Message> messages;
        std::string error;
        // Only the steps of the window are decoded
        if (!Grib1::read(path, messages, error, true, fromUtcMs - HOUR_MS, toUtcMs + HOUR_MS) || messages.empty()) {
            std::cerr << "Currents: " << path << ": " << error << std::endl;
            continue;
        }
        if (!error.empty()) std::cerr << "Currents: " << path << ": " << error << ", using what is before" << std::endl;
        auto field = std::make_shared<CurrentField>();
        field->add(messages, area.latS, area.latN, area.lonW, area.lonE, fromUtcMs, toUtcMs);
        if (field->covers(fromUtcMs, toUtcMs)) {
            std::cout << "Currents: " << path.filename() << ", " << field->stepCount() << " steps" << std::endl;
            return field;
        }
        if (field->stepCount() > best->stepCount()) best = field;
    }
    return best;
}

std::shared_ptr<CurrentField> CurrentSource::fetch(const GeoBounds &area, int64_t fromUtcMs, int64_t toUtcMs,
                                                   const Progress &progress, std::string &message) {
    std::string error;
    std::string dataset = datasetFor(area.centerLat(), area.centerLon(), error);
    if (dataset.empty()) {
        // Offline without the dataset list: the models in the archive
        std::set<std::string> archived;
        std::error_code ec;
        if (!m_archiveDir.empty() && std::filesystem::is_directory(m_archiveDir, ec)) {
            static const std::regex re(R"(^(.+)-\d{4}-\d{2}-\d{2}(-\d{2})?\.grb$)");
            for (const auto &e: std::filesystem::directory_iterator(m_archiveDir, ec)) {
                std::smatch m;
                std::string name = e.path().filename().string();
                if (std::regex_match(name, m, re)) archived.insert(m[1]);
            }
        }
        for (const auto &d: archived) {
            auto field = loadFromArchive(d, area, fromUtcMs, toUtcMs);
            if (field->covers(fromUtcMs, toUtcMs)) return field;
        }
        message = "No currents: " + error;
        return nullptr;
    }
    auto field = load(dataset, area, fromUtcMs, toUtcMs);
    if (field->covers(fromUtcMs, toUtcMs)) return field;
    auto archived = loadFromArchive(dataset, area, fromUtcMs, toUtcMs);
    if (archived->covers(fromUtcMs, toUtcMs)) return archived;
    if (archived->stepCount() > field->stepCount()) field = archived;

    // The forecast runs from 00:00 UTC today for about five days
    const int64_t now = QDateTime::currentMSecsSinceEpoch();
    const int64_t forecastStart = dayStart(now), forecastEnd = forecastStart + FORECAST_DAYS * DAY_MS;
    const bool inForecast = toUtcMs >= forecastStart && fromUtcMs < forecastEnd;
    if (inForecast && hasKey() && olderThan(datasetDir(dataset) / "last-download", DOWNLOAD_AGAIN_AFTER)) {
        if (download(dataset, progress, error)) {
            auto downloaded = load(dataset, area, fromUtcMs, toUtcMs);
            if (downloaded->covers(fromUtcMs, toUtcMs)) return downloaded;
            if (downloaded->stepCount() > field->stepCount()) field = downloaded;
        } else {
            message = "Currents not downloaded: " + error;
            return field->empty() ? nullptr : field;
        }
    }
    std::string why = "Tidetech gives only the forecast from today on: download the currents on race day "
                      "(or up to four days before), or keep the daily forecasts in the archive folder";
    if (!hasKey()) why = "set the Tidetech API key and download them on race day";
    if (field->empty()) {
        message = "No tidal current data for " + formatUtc(fromUtcMs) + ": " + why;
        return nullptr;
    }
    message = "Tidal current data covers only " + formatUtc(field->firstUtcMs()) + " to " +
              formatUtc(field->lastUtcMs());
    return field;
}
