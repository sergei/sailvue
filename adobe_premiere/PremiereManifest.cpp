#include "PremiereManifest.h"

#include <algorithm>
#include <QFile>
#include <QStandardPaths>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace fs = std::filesystem;

fs::path PremiereManifest::templatePath() {
    fs::path p = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation).toStdString();
    return p / "Adobe/Common/Assets/Project Templates/SAILVUE-V3.prproj";
}

fs::path PremiereManifest::prprojPathFor(const fs::path &chosenFile) {
    fs::path p = chosenFile;
    if (p.extension() != ".prproj") {
        p += ".prproj";
    }
    return p;
}

fs::path PremiereManifest::overlayPath(const fs::path &produceFolder, const std::string &clipFileName) {
    // Same naming as MovieProducer::makeOverlaysForAllClips
    return produceFolder / "50-INSTR-OVERLAYS" / fs::path(clipFileName + ".overlay.mov").filename();
}

fs::path PremiereManifest::pilotPath(const fs::path &produceFolder, const std::string &clipFileName) {
    // Same naming as MovieProducer::makePilotClips
    return produceFolder / "40-PILOTS" / fs::path(clipFileName + ".pilot.mov").filename();
}

fs::path PremiereManifest::manifestPathFor(const fs::path &prprojFile) {
    auto p = prprojFile;
    p.replace_extension(".sailvue-premiere.json");
    return p;
}

static std::optional<std::string> existingOrNull(const fs::path &p) {
    if (fs::exists(p)) {
        return p.string();
    }
    return std::nullopt;
}

std::vector<ManifestClip> PremiereManifest::build(const std::list<Chapter *> &chapters,
                                                  const std::vector<InstrumentInput> &instrDataVector,
                                                  const std::list<CameraClipInfo *> &cameraClips,
                                                  const fs::path &produceFolder,
                                                  int64_t timeAdjustmentMs,
                                                  std::vector<std::string> *warnings,
                                                  bool overlaysMade) {
    auto warn = [warnings](const std::string &msg) {
        if (warnings) warnings->push_back(msg);
    };

    // Clips in time order, skipping missing files
    std::vector<CameraClipInfo *> clips;
    for (auto *clip: cameraClips) {
        fs::path clipPath = produceFolder / clip->getFileName();  // absolute file names stay as they are
        if (!fs::exists(clipPath)) {
            warn("Clip file " + clipPath.string() + " does not exist, skipping");
            continue;
        }
        clips.push_back(clip);
    }
    std::stable_sort(clips.begin(), clips.end(), [](const CameraClipInfo *a, const CameraClipInfo *b) {
        return a->getClipStartUtcMs() < b->getClipStartUtcMs();
    });

    std::vector<ManifestClip> result;
    for (auto *clip: clips) {
        ManifestClip mc;
        mc.path = (produceFolder / clip->getFileName()).string();
        mc.startUtcMs = clip->getClipStartUtcMs();
        mc.durationMs = clip->getClipEndUtcMs() - clip->getClipStartUtcMs();
        mc.overlay = existingOrNull(overlayPath(produceFolder, clip->getFileName()));
        mc.pilot = existingOrNull(pilotPath(produceFolder, clip->getFileName()));
        if (!mc.overlay && overlaysMade) warn("No overlay for " + clip->getFileName());
        if (!mc.pilot && overlaysMade) warn("No pilot clip for " + clip->getFileName());
        result.push_back(mc);
    }

    for (const auto *chapter: chapters) {
        if (chapter->getStartIdx() >= instrDataVector.size() || chapter->getEndIdx() >= instrDataVector.size()) {
            warn("Chapter " + chapter->getName() + " has out of range epochs, skipping");
            continue;
        }
        auto chStart = int64_t(instrDataVector[chapter->getStartIdx()].utc.getUnixTimeMs()) - timeAdjustmentMs;
        auto chEnd = int64_t(instrDataVector[chapter->getEndIdx()].utc.getUnixTimeMs()) - timeAdjustmentMs;
        addMarker(result, chapter->getName(), int(chapter->getChapterType()), chapter->getUuid().toStdString(),
                  chapter->getChapterClipFileName(), chStart, chEnd, warnings);
    }

    return result;
}

void PremiereManifest::addMarker(std::vector<ManifestClip> &clips, const std::string &name, int type,
                                 const std::string &uuid, const std::string &chapterClipFileName,
                                 int64_t fromUtcMs, int64_t toUtcMs, std::vector<std::string> *warnings) {
    auto warn = [warnings](const std::string &msg) {
        if (warnings) warnings->push_back(msg);
    };
    // Find the parts: intersections with each clip
    struct Part { size_t clipIdx; int64_t s; int64_t e; };
    std::vector<Part> parts;
    int64_t covered = 0;
    for (size_t i = 0; i < clips.size(); i++) {
        auto cs = int64_t(clips[i].startUtcMs);
        auto ce = cs + int64_t(clips[i].durationMs);
        auto s = std::max(cs, fromUtcMs);
        auto e = std::min(ce, toUtcMs);
        if (s < e) {
            parts.push_back({i, s, e});
            covered += e - s;
        }
    }
    if (parts.empty()) {
        warn("Chapter " + name + " is not covered by any clip, skipping");
        return;
    }
    // Uncovered before the first clip, after the last, or in a long gap between clips; a short gap where the
    // camera starts its next file is not worth a warning
    bool longGap = false;
    for (size_t p = 1; p < parts.size(); p++) {
        if (parts[p].s - parts[p - 1].e > MAX_CLIP_GAP_MS) longGap = true;
    }
    if (covered < toUtcMs - fromUtcMs && (parts.front().s > fromUtcMs || parts.back().e < toUtcMs || longGap)) {
        warn("Chapter " + name + " is partly outside of clips; uncovered part dropped");
    }

    int n = 1;
    int total = int(parts.size());
    for (const auto &part: parts) {
        ManifestMarker m;
        m.name = total > 1 ? name + " (" + std::to_string(n) + "/" + std::to_string(total) + ")" : name;
        auto cs = int64_t(clips[part.clipIdx].startUtcMs);
        m.inMs = uint64_t(part.s - cs);
        m.outMs = uint64_t(part.e - cs);
        m.type = type;
        m.uuid = uuid;
        m.chapterClipFileName = chapterClipFileName;
        m.part = n;
        m.parts = total;
        auto &markers = clips[part.clipIdx].markers;
        // In time order
        markers.insert(std::upper_bound(markers.begin(), markers.end(), m,
                                        [](const ManifestMarker &a, const ManifestMarker &b) { return a.inMs < b.inMs; }),
                       m);
        n++;
    }
}

static QJsonValue optString(const std::optional<std::string> &s) {
    return s ? QJsonValue(QString::fromStdString(*s)) : QJsonValue(QJsonValue::Null);
}

void PremiereManifest::write(const std::vector<ManifestClip> &clips,
                             const fs::path &jsonFile,
                             const std::string &sailvueProject,
                             const fs::path &produceFolder,
                             const std::optional<std::string> &routeClip,
                             const std::optional<std::string> &raceClip,
                             const std::vector<CutEntry> &cut,
                             const QJsonObject &extra) {
    QJsonArray jClips;
    for (const auto &c: clips) {
        QJsonArray jMarkers;
        for (const auto &m: c.markers) {
            QJsonObject jm;
            jm["name"] = QString::fromStdString(m.name);
            jm["inMs"] = qint64(m.inMs);
            jm["outMs"] = qint64(m.outMs);
            jm["type"] = m.type;
            jm["uuid"] = QString::fromStdString(m.uuid);
            jm["chapterClipFileName"] = QString::fromStdString(m.chapterClipFileName);
            jm["part"] = m.part;
            jm["parts"] = m.parts;
            jMarkers.append(jm);
        }
        QJsonObject jc;
        jc["path"] = QString::fromStdString(c.path);
        jc["startUtcMs"] = qint64(c.startUtcMs);
        jc["durationMs"] = qint64(c.durationMs);
        jc["overlay"] = optString(c.overlay);
        jc["pilot"] = optString(c.pilot);
        jc["markers"] = jMarkers;
        jClips.append(jc);
    }

    QJsonObject root = extra;
    root["version"] = MANIFEST_VERSION;
    root["sailvueProject"] = QString::fromStdString(sailvueProject);
    root["produceFolder"] = QString::fromStdString(produceFolder.string());
    root["route"] = optString(routeClip);
    root["race"] = optString(raceClip);
    root["clips"] = jClips;
    if (!cut.empty()) {
        QJsonArray jCut;
        for (const auto &e: cut) {
            QJsonObject piece;
            if (!e.role.empty()) piece["role"] = QString::fromStdString(e.role);
            piece["from"] = QString::fromStdString(e.from);
            piece["to"] = QString::fromStdString(e.to);
            if (e.kind == CutEntry::RACE) {
                piece["inSec"] = e.inSec;
                piece["outSec"] = e.outSec;
                piece["marker"] = QString::fromStdString(e.marker);
                if (e.fromUtcMs >= 0) piece["fromUtcMs"] = qint64(e.fromUtcMs);
                if (e.toUtcMs >= 0) piece["toUtcMs"] = qint64(e.toUtcMs);
                jCut.append(QJsonObject{{"race", piece}});
            } else {
                piece["clip"] = qint64(e.clip);
                piece["inMs"] = qint64(e.inMs);
                piece["outMs"] = qint64(e.outMs);
                jCut.append(QJsonObject{{"camera", piece}});
            }
        }
        root["cut"] = jCut;
    }

    fs::create_directories(jsonFile.parent_path());
    QFile f(QString::fromStdString(jsonFile.string()));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        throw std::runtime_error("Cannot write " + jsonFile.string());
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
}
