# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

Sailvue is a macOS Qt 6 / QML desktop app (C++17) that prepares sailing race videos. It takes Insta360 `.insv` footage (plus the `.lrv` proxies the camera writes beside it) and boat instrument logs (YDVR NMEA 2000 `.DAT` or Expedition CSV). It syncs the two by time, finds the start, finish and maneuvers (tacks, gybes, mark roundings, surfs) as editable "chapters", renders instrument overlays and pilot clips with libav, and exports an Adobe Premiere Pro project with a JSON manifest.

## Build and test

Dependencies: Qt 6 (6.5.2 in CI: Positioning, Location, Multimedia, ShaderTools, Quick), FFmpeg libs via pkg-config (libavcodec, libavformat, libavutil, libswscale), and Boost headers (for libInterpolate). Git submodules are required: `n2k/canboat`, `cxxopts`, `libInterpolate`.

```bash
git submodule update --init
cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target sailvue        # the app (build/sailvue.app)
cmake --build build --target TestPolars     # the single gtest binary for all tests
cd build && ctest                            # runs TestPolars with cwd = test/
```

Local dev uses CLion's build dirs, `cmake-build-debug` / `cmake-build-release`. `make-package.sh` builds the release app and makes a DMG with `macdeployqt`. CI (`.github/workflows/cmake-single-platform.yml`) runs only on tag pushes and publishes the DMG to a GitHub release.

To run a single test: run the binary from `test/`, because tests open `data/...` relative to the working directory:

```bash
cd test && ../build/test/TestPolars --gtest_filter='PolarTests.*'
```

All test sources (`test/test_*.cpp`) compile into the one `TestPolars` target, and every app source they need is listed by hand in `test/CMakeLists.txt`. **When you add a .cpp file, add it to the root `CMakeLists.txt` (the right `*_SRC` list) and, if tests use it, to `test/CMakeLists.txt` as well.** QML files, images and shaders must also be listed in the root `CMakeLists.txt` resource blocks. The overlay tests write images and clips into `test/overlays_*` and `test/clip_overlays` for visual checking.

Other targets: `ydvr2csv` (a CLI that converts YDVR `.DAT` to CSV) and `ffmpeg_test`.

## Architecture

Data flows **readers → `InstrumentInput` epochs → navcomputer → chapters → movie/overlay makers → Premiere export**.

- **`navcomputer/InstrumentInput.h`** is the central record: one epoch of all instrument values (UTC, position, wind, heading, rudder, autopilot, etc.), using the typed quantities in `n2k/geo/` (`Angle`, `Direction`, `Speed`, `GeoLoc`, `UtcTime`, each with an invalid state). The `ITEM_*` constants are the CSV column names used for caches and exports.
- **Instrument readers** implement `InstrDataReader` (`InstrDataReader.h`): `n2k/YdvrReader` decodes YDVR files with the vendored CANboat analyzer (`n2k/canboat`, a fork; set up in `n2k/InitCanBoat.c`), and `n2k/ExpeditionReader` reads Expedition logs.
- **Cameras**: `cameras/CameraBase` scans a clips directory, reads the instrument data for each clip's time span, and caches it per clip (CSV cache + summary in the work dir; `bIgnoreCache` forces a re-read). `Insta360/Insta360` is the only camera now (GoPro was removed); it maps each `.insv` to its LRV proxy for preview.
- **navcomputer**: `RaceData` (a race = index range into the instrument vector, plus its `Chapter`s), `NavStats` (maneuver detection, reported through `NavStatsEventsListener`), `SurfDetector`, `Polars` (`.csv` / `.pol` polar files, target speeds), `TimeDeltaComputer`, `Calibration`, and WMM magnetic variation in `magnetic/`.
- **GUI** (`gui/`): `main.cpp` only loads `qrc:/gui/main.qml`. C++ types are exposed through the `sails` QML module (`qt_add_qml_module` in the root CMakeLists). `RaceTreeModel` is the hub: it owns the project (`Project`, saved as JSON), the instrument vector, camera clips and race list, and exposes the `Q_INVOKABLE` API QML calls. Long jobs run on a `Worker` (a QObject on a separate thread) that reports progress through `IProgressListener` → Qt signals. The 360° preview reprojects the dual-fisheye video with the shader `gui/shaders/dfisheye2flat.frag`; camera-to-instrument time sync is per clip, found by matching the camera's gyro with the compass (`Insta360/Insta360Gyro`, `navcomputer/GyroSync`, `CameraClipInfo::setShiftMs`), with `Project::cameraUtcOffset` as a trim on top, or as the whole offset by hand when the gyro sync is off. With it, `navcomputer/ToneDetector` finds the start signal in the video's sound. See `design/feature-video-sync.md`.
- **Auto chapters**: the one button that finds chapters (`RaceTreeModel::autoChapters`). `navcomputer/RaceResults` reads the official start and finish from the Jibeset CSVs in the race info folder, `navcomputer/CourseEvents` finds the gun, the mark passes and the finish from them, the course, our GPS and the race timer, and `navcomputer/AutoChapters` makes the chapters. They are flagged `auto` until edited; a new run replaces only those. See `design/feature-auto-chapters.md`.
- **Make video**: `gui/MakeVideoWizard.qml` (File > Make video...) goes through marks, boats, chapters, both animations, the narration, the voices and the Premiere export. `gui/Workflow` says which are done or better done again, from what each was made from (`madeFrom` in the project, `<clip>.sailvue.json` beside the map clips), and finds the project's own narration and export. A new input of a step goes in `Workflow::inputs` and `inputsOf`. See `design/feature-make-video.md`.
- **Project inputs**: `gui/ProjectSettingsDialog.qml` asks for the footage, logs, course GPX and race info folder, for a new project and to edit them later; `RaceTreeModel::applyProjectSettings` applies them, and keeps the races and chapters after a re-read only if the instrument data is the same.
- **movie/**: `OverlayMaker` subclasses (`PolarOverlayMaker`, `RudderOverlayMaker`, `InstrOverlayMaker`, `StartTimerOverlayMaker`, `PilotClipOverlayMaker`) draw frames with QPainter; `MovieProducer` drives them per clip and encodes through `ffmpeg/FFMpeg.cpp` (libav, no external ffmpeg binary). Overlays are made for the current race only.
- **Route animation**: a GPX route (`navcomputer/GpxRoute`, stored in the project JSON) is rendered by `movie/RouteAnimationMaker` on USGS satellite tiles fetched and cached by `movie/MapSource`, into `<produce>/30-ROUTE/route.mov`. See `design/feature-add-route-animation.md`.
- **Race animation**: `n2k/AisReader` reads the AIS targets from the YDVR files, `navcomputer/RaceTrackFilter` picks the boats that sailed the route after the gun, the user groups them in `RaceTracksPage.qml` (saved as `raceTracks` in the project), and `movie/RaceAnimationMaker` renders `<produce>/35-RACE/race.mov`. Both map clips share `movie/MapAnimation`. See `design/feature-race-animation.md`.
- **Tidal currents**: `movie/CurrentSource` downloads Tidetech's current forecast (v1 API, GRIB1, forecast only, so each download is kept per UTC day in the cache; past races read the archive of daily forecasts in `~/currents`), `navcomputer/CurrentField` decodes and interpolates it, and `movie/CurrentParticles` draws drifting particles in both map clips (`raceTracks.currents`, `route.animation.currents`; the route clip times them by a 5 kn VMC from the gun).
- **Premiere export**: `Worker::exportPremiere` makes any missing overlays and pilot clips, copies a template `.prproj`, and `adobe_premiere/PremiereManifest` writes `<project>.sailvue-premiere.json` (clips sorted by time, chapters split across clips). The CEP panel in `adobe_premiere/extensions/SailvuePanel` (ExtendScript in `jsx/PPRO/Premiere.jsx`) reads that manifest to build the `01-FIRST-CUT` sequence. Premiere loads it through a symlink in `~/Library/Application Support/Adobe/CEP/extensions/`. `adobe_premiere/examples/SailvuePanel-full` is a reference copy only, not loaded. See `adobe_premiere/README.md` and `design/feature-export-to-adobe-premiere-project.md`.
- **Narration** (`voiceover/`, Python): `narrative/make_narrative.py` writes the `.srt` with Claude and `elevenlabs/make_voiceover.py` makes its MP3s with ElevenLabs. `gui/NarrationRunner` runs both from the repo for two steps of Make video (`gui/NarrationPage.qml`), before the export: `Worker::planCut` writes the same cut and race facts into `60-VOICEOVER/<project>/`; notes on chapters and races reach them through the race facts. See `design/feature-create-narrative.md`. The export lists the voices in the manifest and Build First Cut places them; the panel's "Insert Voiceover" does it in a project already built.

## Repo conventions

- `design/` holds the design notes and specs for features (`feature-*.md`, `project-cleanup.md`). Read the relevant one before changing that area, and update its "Done" section when finishing one.
- Old project JSON files must still open: when removing a field, stop reading it in `Project::fromJson` and stop writing it, so it is ignored on load and dropped on the next save (as was done for `goproPath`).
- Vendored code (`n2k/canboat`, `libInterpolate`, `cxxopts`, `Eigen`, `pugixml-1.14`, `magnetic/` WMM) should not be edited unless the change is deliberate; `n2k/canboat` is the author's own fork.
