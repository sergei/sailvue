# Project cleanup

## Goal
Remove unused features
- GoPro support
- Remove the following menu items
  - Import Adobe Pr makers ...
  - Export Adobe Pr makers ...
  - Produce...
- Remove "Make analytics"  
- All items form Sailvue Panel that are not in Sailvue category, like "New in ..." ( except refresh panel)
- Keep old sailvue panel just an example, but it should not be loaded ro Adobe PR
- Remove N2K simulator


## Done
All items above are removed, together with the code that only they used.

**sailvue (C++/QML)**
- GoPro: `gopro/` with the `gpmf-parser` submodule; the GoPro folder in the New Project dialog; `goproPath` in the project file (old projects still open, and the key is dropped on the next save).
- File menu: Import Adobe Pr markers, Export Adobe Pr markers, Produce. With them went:
  - `adobe_premiere/MarkerReader.*`, `adobe_premiere/ClipMarker.*`, and the chapter import helpers in `RaceTreeModel`;
  - `MovieProducer::produce` / `produceChapter` and the race-video helpers;
  - `TargetsOverlayMaker`, `PerformanceOverlayMaker`;
  - the FFMpeg command-line helpers (clip cutting, chapter joining).
- Make analytics: the button, `RaceTreeModel::makeAnalytics` and `ChapterMaker::makePerformanceChapter`. Existing PERFORMANCE chapters in projects still load.
- N2K simulator: `net_sim/` and the `n2k/NMEA2000` submodule. The app no longer broadcasts UDP on start, and quits without the 1 s wait.
- File → Make pilot clips: Export to Adobe Premiere Pro already makes the missing overlays and pilot clips.
- GPX and CSV exports keep their progress dialog, through the `exportStarted` / `exportFinished` signals.

**SailvuePanel (Premiere)**
- Only "Refresh panel" and the Sailvue section are left: Build First Cut from sailvue, Insert Voiceover, Export sequence markers (.txt).
- Import/Export Sailvue markers and Export markers for current sequence are removed; their sailvue side is gone.
- Insert Sailvue overlays and Insert Pilot Clips are removed: Build First Cut places the overlays and pilot clips.
- `Premiere.jsx` keeps the 13 functions these buttons need (out of 159), plus `silenceSampleEventHandlers`, which rebinds the sample's selection and sequence event handlers to no-ops so their pop-up messages stop. The unused libraries (jQuery, Vulcan) and the sample payloads are removed.
- The full panel as it was is kept in `adobe_premiere/examples/SailvuePanel-full`, with its own bundle id. Premiere doesn't load it.

**Bundled ffmpeg**
- The `ffmpeg` / `ffprobe` binaries (`ffmpeg/bin/osx`), their copy into the app bundle, and `FFMpeg::setBinDir`, which made the app exit at startup if they were missing. Nothing ran them any more: the overlays and pilot clips are encoded with libav (`ffmpeg/FFMpeg.cpp`, kept).
