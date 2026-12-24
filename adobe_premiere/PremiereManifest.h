#ifndef SAILVUE_PREMIEREMANIFEST_H
#define SAILVUE_PREMIEREMANIFEST_H

#include <cstdint>
#include <filesystem>
#include <list>
#include <optional>
#include <string>
#include <vector>
#include <QJsonObject>
#include "navcomputer/Chapter.h"
#include "navcomputer/InstrumentInput.h"
#include "cameras/CameraBase.h"
#include "PremiereCut.h"

// Describes the first cut that SailvuePanel builds in Adobe Premiere Pro.
// See feature-export-to-adobe-premiere-project.md for the format.

struct ManifestMarker {
    std::string name;
    uint64_t inMs = 0;   // relative to clip start
    uint64_t outMs = 0;  // relative to clip start
    int type = 0;
    std::string uuid;
    std::string chapterClipFileName;
    int part = 1;
    int parts = 1;
};

struct ManifestClip {
    std::string path;
    uint64_t startUtcMs = 0;
    uint64_t durationMs = 0;
    std::optional<std::string> overlay;
    std::optional<std::string> pilot;
    std::vector<ManifestMarker> markers;
};

class PremiereManifest {
public:
    static constexpr int MANIFEST_VERSION = 2;   // 2: the cut with the race animation
    // The camera starts a new file every 30 min, a second or two after the last one ends: a chapter across
    // such a gap loses only that, so it is not warned about
    static constexpr int64_t MAX_CLIP_GAP_MS = 5000;
    // The manifest sits next to the Premiere project: RACE.prproj -> RACE.sailvue-premiere.json
    static std::filesystem::path manifestPathFor(const std::filesystem::path &prprojFile);
    // SAILVUE-V3, in Premiere's user Project Templates folder
    static std::filesystem::path templatePath();
    // The project file the export writes: ".prproj" is added if missing
    static std::filesystem::path prprojPathFor(const std::filesystem::path &chosenFile);

    // Builds the clip list in time order. Clips whose file doesn't exist are skipped.
    // Chapters spanning several clips are split into one marker per clip ("name (n/N)");
    // parts that fall in gaps between clips are dropped.
    // timeAdjustmentMs is subtracted from instrument UTC to get camera UTC.
    // overlaysMade: false for the plan of a narration, before the export makes the overlays and the pilot clips: then
    // it is no news that they are missing.
    static std::vector<ManifestClip> build(const std::list<Chapter *> &chapters,
                                           const std::vector<InstrumentInput> &instrDataVector,
                                           const std::list<CameraClipInfo *> &cameraClips,
                                           const std::filesystem::path &produceFolder,
                                           int64_t timeAdjustmentMs,
                                           std::vector<std::string> *warnings = nullptr,
                                           bool overlaysMade = true);

    // routeClip: the route animation, placed before the camera clips; null if there is none
    // raceClip: the race animation; null if there is none
    // cut: the first cut, live coverage with the maps of the race animation as recaps (PremiereCut::build); each
    // piece has its role and the moments it runs between;
    // extra: more keys for the top level: "voiceover" (Workflow::voiceover) of an export; "routeSec" and "raceSec" of a
    // plan, the lengths of map clips that are still to be made
    // cut empty: the race animation whole after the route animation, then the camera clips whole
    static void write(const std::vector<ManifestClip> &clips,
                      const std::filesystem::path &jsonFile,
                      const std::string &sailvueProject,
                      const std::filesystem::path &produceFolder,
                      const std::optional<std::string> &routeClip = std::nullopt,
                      const std::optional<std::string> &raceClip = std::nullopt,
                      const std::vector<CutEntry> &cut = {},
                      const QJsonObject &extra = {});

    // Adds a chapter marker to the clips it overlaps, as build does for each chapter: one part per clip,
    // named "name (n/N)" when there are several. Times in camera UTC.
    static void addMarker(std::vector<ManifestClip> &clips, const std::string &name, int type, const std::string &uuid,
                          const std::string &chapterClipFileName, int64_t fromUtcMs, int64_t toUtcMs,
                          std::vector<std::string> *warnings = nullptr);

    static std::filesystem::path overlayPath(const std::filesystem::path &produceFolder, const std::string &clipFileName);
    static std::filesystem::path pilotPath(const std::filesystem::path &produceFolder, const std::string &clipFileName);
};

#endif //SAILVUE_PREMIEREMANIFEST_H
