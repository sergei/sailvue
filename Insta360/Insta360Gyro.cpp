#include "Insta360Gyro.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>

// The end of the file: the records, each followed by {format u8, id u8, size u32}, then {32 bytes, size of it all u32,
// version u32, MAGIC}. The last record is an index of the others: {id u8, format u8, size u32, offset u32}. All little
// endian, as are the computers this runs on.
static constexpr char MAGIC[] = "8db42d694ccc418790edff439fe026bf";
static constexpr int64_t TAIL = 72, RECORD_END = 6;
static constexpr uint8_t ID_INDEX = 0, ID_METADATA = 1, ID_GYRO = 3;
// Of the metadata, a protobuf message
static constexpr uint64_t FIELD_SERIAL = 1, FIELD_FIRST_FRAME = 24, FIELD_UTC_MS = 36, FIELD_RAW_GYRO = 62;

struct Record {
    int64_t offset = 0;
    uint32_t size = 0;
};

template<typename T>
static T get(const char *p) {
    T v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

static std::map<uint8_t, Record> readRecords(std::ifstream &file, int64_t fileSize) {
    std::array<char, TAIL + RECORD_END> tail{};
    if (fileSize < int64_t(tail.size())) return {};
    file.seekg(fileSize - int64_t(tail.size()));
    if (!file.read(tail.data(), tail.size()) || std::memcmp(&tail[tail.size() - 32], MAGIC, 32) != 0) return {};
    const int64_t begin = fileSize - get<uint32_t>(&tail[RECORD_END + 32]);
    if (begin < 0) return {};

    std::map<uint8_t, Record> records;
    int64_t end = fileSize - TAIL;   // Of the record and what follows it
    std::array<char, RECORD_END> head{};
    while (end - RECORD_END > begin) {
        file.seekg(end - RECORD_END);
        if (!file.read(head.data(), head.size())) return {};
        const auto id = uint8_t(head[1]);
        const auto size = get<uint32_t>(&head[2]);
        const int64_t offset = end - RECORD_END - size;
        if (offset < begin) break;
        if (id == ID_INDEX) {
            std::vector<char> index(size);
            file.seekg(offset);
            if (!file.read(index.data(), size)) return {};
            for (size_t i = 0; i + 10 <= index.size(); i += 10) {
                const Record r{begin + get<uint32_t>(&index[i + 6]), get<uint32_t>(&index[i + 2])};
                if (index[i] != 0 && r.offset + r.size <= fileSize) records[uint8_t(index[i])] = r;
            }
            return records;
        }
        records[id] = {offset, size};
        end = offset;
    }
    return records;
}

struct Metadata {
    std::string serial;
    int64_t firstFrame = -1;
    int64_t utcMs = -1;
    bool rawGyro = false;
};

static bool varint(const std::vector<char> &data, size_t &pos, uint64_t &value) {
    value = 0;
    for (int shift = 0; pos < data.size() && shift < 64; shift += 7) {
        const auto byte = uint8_t(data[pos++]);
        value |= uint64_t(byte & 0x7F) << shift;
        if (byte < 0x80) return true;
    }
    return false;
}

static Metadata parseMetadata(const std::vector<char> &data) {
    Metadata m;
    size_t pos = 0;
    uint64_t key, value;
    while (varint(data, pos, key)) {
        const uint64_t field = key >> 3;
        size_t skip = 0;
        switch (key & 7) {
            case 0:
                if (!varint(data, pos, value)) return m;
                if (field == FIELD_FIRST_FRAME) m.firstFrame = int64_t(value);
                if (field == FIELD_UTC_MS) m.utcMs = int64_t(value);
                if (field == FIELD_RAW_GYRO) m.rawGyro = value != 0;
                break;
            case 1: skip = 8; break;
            case 2:
                if (!varint(data, pos, value) || value > data.size() - pos) return m;
                if (field == FIELD_SERIAL) m.serial.assign(&data[pos], value);
                skip = value;
                break;
            case 5: skip = 4; break;
            default: return m;
        }
        if (skip > data.size() - pos) return m;
        pos += skip;
    }
    return m;
}

// VID_20261213_115002_00_003 -> VID_20261213_115002: the clips of a recording are named by its start
static std::string recordingOf(const std::string &fileName) {
    const std::string stem = std::filesystem::path(fileName).stem().string();
    const auto clip = stem.rfind('_');
    const auto lens = clip == std::string::npos || clip == 0 ? std::string::npos : stem.rfind('_', clip - 1);
    return lens == std::string::npos ? stem : stem.substr(0, lens);
}

std::optional<GyroTrack> Insta360Gyro::read(const std::string &fileName, std::string &error) {
    std::ifstream file(fileName, std::ios::binary | std::ios::ate);
    if (!file) {
        error = "can't be read";
        return std::nullopt;
    }
    const auto records = readRecords(file, int64_t(file.tellg()));
    if (!records.count(ID_METADATA) || !records.count(ID_GYRO)) {
        error = "has no gyro data";
        return std::nullopt;
    }
    std::vector<char> data(records.at(ID_METADATA).size);
    file.clear();
    file.seekg(records.at(ID_METADATA).offset);
    file.read(data.data(), std::streamsize(data.size()));
    const Metadata meta = parseMetadata(data);
    if (!file || meta.firstFrame < 0 || meta.utcMs <= 0) {
        error = "has no start time";
        return std::nullopt;
    }

    // Each sample: the time u64, then the accelerometer and the gyro, x y z each
    const size_t valueSize = meta.rawGyro ? 2 : 8, sampleSize = 8 + 6 * valueSize;
    const double secPerTick = meta.rawGyro ? 1e-6 : 1e-3;
    data.resize(records.at(ID_GYRO).size);
    file.seekg(records.at(ID_GYRO).offset);
    file.read(data.data(), std::streamsize(data.size()));
    const size_t count = data.size() / sampleSize;
    if (!file || count < 2) {
        error = "has no gyro data";
        return std::nullopt;
    }
    auto time = [&](size_t i) { return double(get<uint64_t>(&data[i * sampleSize])) * secPerTick; };

    // The means around each step of the grid
    constexpr double STEP = GyroTrack::STEP_SEC;
    GyroTrack track;
    track.recording = meta.serial + "/" + recordingOf(fileName);
    track.startUtcMs = meta.utcMs;
    track.firstFrameSec = double(meta.firstFrame) * secPerTick;
    const auto first = std::llround(time(0) / STEP), last = std::llround(time(count - 1) / STEP);
    if (last <= first || last - first > int64_t(24 * 3600 / STEP)) {
        error = "has gyro data with wrong times";
        return std::nullopt;
    }
    track.t0Sec = double(first) * STEP;
    struct Sums { std::array<double, 6> v{}; int n = 0; };
    std::vector<Sums> bins(size_t(last - first + 1));
    for (size_t i = 0; i < count; i++) {
        const auto bin = std::llround(time(i) / STEP) - first;
        if (bin < 0 || bin >= int64_t(bins.size())) continue;
        const char *p = &data[i * sampleSize + 8];
        for (int k = 0; k < 6; k++)
            bins[bin].v[k] += meta.rawGyro ? double(get<uint16_t>(p + 2 * k)) - 32768. : get<double>(p + 8 * k);
        bins[bin].n++;
    }

    // The accelerometer over 20 s shows where up is: waves and turns average out. What the gyro turns about it is
    // counterclockwise.
    constexpr int HALF = int(10 / STEP);
    const int n = int(bins.size());
    std::array<double, 3> up{};
    auto addUp = [&](int i, double sign) {
        if (i < 0 || i >= n || bins[i].n == 0) return;
        for (int k = 0; k < 3; k++) up[k] += sign * bins[i].v[k] / bins[i].n;
    };
    for (int i = 0; i < HALF; i++) addUp(i, 1);
    track.turnRate.resize(bins.size(), std::numeric_limits<float>::quiet_NaN());
    for (int i = 0; i < n; i++) {
        addUp(i + HALF, 1);
        addUp(i - HALF - 1, -1);
        const double length = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
        if (bins[i].n == 0 || length < 1e-9) continue;
        double rate = 0;
        for (int k = 0; k < 3; k++) rate -= bins[i].v[k + 3] / bins[i].n * up[k] / length;
        track.turnRate[i] = float(rate);
    }
    return track;
}
