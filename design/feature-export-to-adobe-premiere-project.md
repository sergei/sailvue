# Export to Adobe Premiere Pro Project

Build a ready-to-edit Adobe Premiere Pro project (`.prproj`) from a saved sailvue project.
The export covers the **current race**: the race selected in the race tree, or the first race if none is selected.
- A camera clip is part of the race when its time, shifted by the camera time offset, overlaps the race.
- Clips outside the race, and the chapters of other races, are left out.

The project is based on the SAILVUE-V3 template, and its `01-FIRST-CUT` sequence is filled with:
- the Insta360 clips,
- the instrument overlays,
- the pilot clips,
- chapter markers.

The Insta360 Reframe effect is applied and configured on every Insta360 clip. Direction Lock is a manual step after the build (see *Direction Lock*).

## Architecture

The work is split between the two existing parts of sailvue:

| Step | Where | What |
|------|-------|------|
| 1 | **sailvue** (C++/Qt), File → `Make video…`, step Premiere export | Make any missing instrument overlays and pilot clips, copy the SAILVUE-V3 template to the chosen `.prproj`, and write a JSON manifest next to it. |
| 2 | **User** | Open the new `.prproj` in Premiere. Premiere enables extension panels only once a project is open, so the project has to exist before the panel can run. |
| 3 | **SailvuePanel** (CEP extension in Premiere), button `Build First Cut from sailvue…` | Fill `01-FIRST-CUT` of the open project according to the manifest, then save. |
| 4 | **User**, in Premiere | Turn on Direction Lock in the Source Settings of each Insta360 clip, one clip at a time. |

Why the work is split this way:
- The `.prproj` format is undocumented, and the Insta360 Reframe effect is a third-party plugin. Premiere's own scripting API can create and configure everything except Direction Lock. Writing a `.prproj` from C++ would depend on internals that change with each Premiere version.
- Direction Lock is a clip *Source Setting*, and Premiere's scripting cannot reach it. Patching the saved project file was tried and proved unreliable (see *Direction Lock*), so it stays manual.

## Prerequisites

- The sailvue project is saved.
- Adobe Premiere Pro, with the Insta360 Premiere plugin installed. This provides `.insv` import and the `Insta360 Reframe V2` effect.
- The SailvuePanel extension is installed. It doesn't need Node.js.
- The SAILVUE-V3 template is in Premiere's user Project Templates folder, the one the New Project dialog lists:
  `~/Documents/Adobe/Common/Assets/Project Templates/SAILVUE-V3.prproj`.
  sailvue copies it from this fixed path; if the file isn't there, the export stops with an error before generating anything. The template must contain:
  - the `01-FIRST-CUT` sequence, 1920×1080, at the frame rate of the footage;
  - video tracks named `sailvue` (instrument overlays) and `pilots` (pilot clips). Premiere's scripting cannot add tracks, so the template must provide them;
  - the bin `10-FOOTAGE`, with the sub-bins `10-INSTA-360`, `40-PILOTS` and `50-INSTR-OVERLAYS`. Note the hyphen in the bin name `10-INSTA-360`; the folder on disk is `10-INSTA360`. A missing sub-bin is created with `getOrCreateBinByPath`.

## Usage

### In sailvue
1. File → `Make video…`, step Premiere export ([feature-make-video.md](feature-make-video.md)). It needs a saved project.
2. It shows the race being exported (the selected race) and asks for:
   - **Produce folder**, which holds `40-PILOTS/` and `50-INSTR-OVERLAYS/`. It is the project's own, `20-OVERLAYS/<project>` at first;
   - **Premiere Pro project to create**, filled in as `00-PROJECTS/<project>.prproj`. It must not already exist.
   The page explains each choice and keeps Export disabled until both are chosen. It also says why, if no race is selected, the project already exists, or the SAILVUE-V3 template is missing. sailvue checks the project and template again before generating anything.
3. sailvue then:
   - makes the instrument overlays (`50-INSTR-OVERLAYS/<clip>.overlay.mov`) and pilot clips (`40-PILOTS/<clip>.pilot.mov`) for every camera clip of the current race **whose file doesn't exist yet or was made with another camera sync**. The sync is in `<file>.sailvue.json` beside it; a file without one is made again. To regenerate a clip for another reason, delete its file;
   - if the project has a route (see [feature-add-route-animation.md](feature-add-route-animation.md)), makes the route animation `30-ROUTE/route.mov` if it doesn't exist yet or is out of date, and the same for the race animation;
   - writes the manifest next to the project: `RACE2.prproj` → `RACE2.sailvue-premiere.json`;
   - copies SAILVUE-V3 to `RACE2.prproj`, the same as Premiere's *New Project from template*. The template itself is never modified.

### In Premiere Pro
1. Open `RACE2.prproj` (double-click it, or File → Open Project).
2. In SailvuePanel, click `Build First Cut from sailvue…`. The panel finds the manifest next to the open project; if it isn't there, it asks for it.
3. The panel builds `01-FIRST-CUT` (see below) and saves the project. It refuses a project whose `01-FIRST-CUT` already has one of the manifest's Insta360 clips on V1, so running it twice can't double the timeline. Other clips already in the template (e.g. an intro) are kept.
4. Follow the reminder in the final alert: for each `.insv` clip in bin `10-FOOTAGE/10-INSTA-360`, right-click → Modify → **Source Settings…**, tick **Direction Lock**, and Confirm. This has to be done one clip at a time: Premiere greys out Source Settings when several clips are selected.

## What gets built in `01-FIRST-CUT`

- **V1, route animation:** if the manifest has a `route`, it goes on V1 where the template's content ends, and the camera clips follow it. It's imported into `10-FOOTAGE/30-ROUTE`.
- **V1, race animation, version 2:** with a race animation, the manifest has a `cut` and the panel follows it instead of placing whole clips; see below and `feature-race-animation.md`. Without a `cut`, `race.mov` goes on V1 whole after the route animation.
- **V1 / A1, Insta360 clips:** every camera clip in the sailvue project, sorted by start time and placed **back to back** with no gaps, starting where the template's existing content ends (the end of the last clip on any video track, e.g. the intro; 00:00:00:00 if the sequence is empty). Template clips are never overwritten. Each clip is imported into the bin `10-FOOTAGE/10-INSTA-360`.
- **`sailvue` track, instrument overlays:** each `<clip>.overlay.mov` starts at the same time as its Insta360 clip on V1. It's imported into `10-FOOTAGE/50-INSTR-OVERLAYS`. The overlay has the same duration as its source clip.
- **`pilots` track, pilot clips:** each `<clip>.pilot.mov` starts at the same time as its Insta360 clip. It's imported into `10-FOOTAGE/40-PILOTS`. The track is hidden at the end of the build; its eye shows it.
- **Chapter markers:** **clip markers** on the overlay and pilot project items only. Premiere cannot attach markers to tracks, and the `.insv` clips get **no** markers. Each chapter of the current race becomes a marker on the overlay and pilot clips of every camera clip it overlaps:
  - **A chapter that spans several camera clips is split:** one marker per overlapped clip, each limited to that clip's range. Any part that falls in a gap between recordings has no footage and is dropped. All parts keep the chapter's `uuid`; the name gets a ` (n/N)` suffix, e.g. `Upwind 1 (1/2)` and `Upwind 1 (2/2)`. A chapter inside one clip keeps its plain name;
  - In/Out times are relative to the start of the clip, in milliseconds;
  - name: the chapter name;
  - type: Segmentation;
  - comments: `<chapterType>,<uuid>,<chapterClipFileName>`;
  - color: by chapter type (type 1 → 4, otherwise 2).
- **Insta360 Reframe V2** is applied to every Insta360 clip on V1 with the following values. The plugin's default values differ when the effect is applied by script, so **all** values must be set explicitly:

  | # | Property | Value | Meaning |
  |---|----------|-------|---------|
  | 0 | Resolution | 1 | 1080P (1920×1080) |
  | 1 | Custom | 0,0 | |
  | 2 | Projection | 0 | No Distortion |
  | 3 | Preset | 2 | Dewarp |
  | 4 | Preset | 1 | |
  | 5 | View Control | 51.8218650817871 | |
  | 6 | Pan | 180 | degrees |
  | 7 | Tilt | 0 | |
  | 8 | Roll | 0 | |
  | 9 | FOV Control | 100 | |
  | 10 | Distortion Control | 0.4 | |
  | 11 | Helps | false | |
  | 12 | Version V2.4.8 | false | |

  This table is for plugin version V2.4.8. Store these values in the panel code, keyed by property index and checked against the display name. If the names don't match after a plugin update, stop with an error rather than setting the wrong properties.

- **Source Settings:** left at the plugin defaults. The user turns on Direction Lock afterwards (Usage step 4).

## Manifest (`<project>.sailvue-premiere.json`)

```json
{
  "version": 2,
  "sailvueProject": "<sailvue project name>",
  "produceFolder": "/path/to/produce",
  "route": "/path/to/produce/30-ROUTE/route.mov",
  "race": "/path/to/produce/35-RACE/race.mov",
  "clips": [
    {
      "path": "/abs/path/VID_20261213_115002_00_001.insv",
      "startUtcMs": 1765655402000,
      "durationMs": 457000,
      "overlay": "/abs/path/50-INSTR-OVERLAYS/VID_20261213_115002_00_001.insv.overlay.mov",
      "pilot": "/abs/path/40-PILOTS/VID_20261213_115002_00_001.insv.pilot.mov",
      "markers": [
        { "name": "Start", "inMs": 12000, "outMs": 95000, "type": 1,
          "uuid": "2653a535-...", "chapterClipFileName": "...", "part": 1, "parts": 1 }
      ]
    }
  ],
  "cut": [
    { "camera": { "clip": 0, "inMs": 0, "outMs": 954208 } },
    { "race": { "inSec": 14.2, "outSec": 61.5, "marker": "> Start" } },
    { "camera": { "clip": 0, "inMs": 954208, "outMs": 1421808 } },
    { "race": { "inSec": 61.5, "outSec": 150.8, "marker": "> Deploy code 0" } },
    { "camera": { "clip": 0, "inMs": 1421808, "outMs": 1798000 } }
  ]
}
```

- `cut` (version 2, only with a race animation): the pieces of V1 in timeline order, placed back to back after the route animation. The race animation goes in leg by leg, each leg before its camera footage; see `feature-race-animation.md`.
  - `race`: a span of `race.mov`, in seconds. `marker` names the leg by where it begins; the panel puts it on `race.mov` as a clip marker over that span, so it shows on the piece.
  - `camera`: a span of `clips[clip]`, in milliseconds from its start; the overlay and pilot clip get the same span on their tracks. The camera pieces of a clip follow each other and cover it whole.
  - The panel places a piece through the project item's in and out points, cleared again afterwards. Overlays and pilot clips (1 fps, of which Premiere takes only whole seconds) are placed in whole seconds that cover the span, in step with the camera, and razored to it (`placeSlowPiece`); before, they left gaps of up to a second and lagged as much. Markers stay on the overlay and pilot project items as before.
- The panel reads versions 1 and 2. Version 1 has no `race` and no `cut`.

- `route` is `null` if the project has no route, or the route animation couldn't be made. Panels older than this field ignore it.
- Clips are listed in time order. `overlay` and `pilot` are `null` if the file couldn't be produced, for example when the clip has no valid instrument epochs.
- Chapters are already split per clip in the manifest; `part` / `parts` describe the split, and the name already carries the ` (n/N)` suffix when `parts > 1`.
- Marker times are in milliseconds.

## Direction Lock

Direction Lock is set by hand after the build. Automating it was tried and dropped.

- Scripting can't reach it: it is a clip *Source Setting* of the Insta360 importer, not an effect parameter.
- The settings live in the `.prproj` as a 708-byte base64 `<ImporterPrefs>` blob on each `.insv` `<Media>` element; byte 157 is Direction Lock. A freshly imported clip has no blob until its Source Settings are changed.
- The spike showed that flipping byte 157 in a blob Premiere itself wrote works. The full build was different: it patched or inserted blobs on all 9 clips of a real project, and the file was verified correct, but Premiere showed Direction Lock ON for some clips and OFF for others, even after a restart. Clip 1, whose Source Settings had previously been confirmed with Direction Lock OFF, stayed OFF. No per-file store outside the project was found (Premiere media and metadata caches, plugin folders, temp folders, file attributes).
- Editing an undocumented format that works only sometimes is worse than a short manual step, so the patch was removed.

## Error handling

| Condition | Behavior |
|-----------|----------|
| sailvue project not saved | Menu item disabled |
| Camera clip file missing on disk | Skip the clip and log a warning; it is left out of the manifest |
| Overlay or pilot can't be produced | `null` in the manifest; the panel leaves the gap on that track and logs it |
| No chapters | Build the sequence without markers |
| Chapter spans several camera clips | Split into one marker per clip (see *Chapter markers*); parts falling in gaps are dropped and logged |
| Output `.prproj` already exists | sailvue refuses before generating anything; choose a different name |
| `01-FIRST-CUT` already has one of the manifest's Insta360 clips on V1 | The panel refuses; the first cut was already built in this project |
| Manifest not next to the open project | The panel asks for it |
| Template missing | sailvue stops with an error before generating anything |
| `01-FIRST-CUT`, `sailvue`, `pilots` or `10-FOOTAGE` not found in the open project | The panel aborts with a message naming what is missing |
| `Insta360 Reframe V2` not installed, or property names don't match | Abort before changing anything |

## Spike results (2026-12-14, Premiere 26.5.4, Insta360 Reframe V2.4.8)

| Item | Scriptable? | How |
|------|-------------|-----|
| Apply effect | yes | QE DOM: `qe.project.getVideoEffectByName("Insta360 Reframe V2")` → `qeTrackItem.addVideoEffect()`; matchName `AE.ADBE Insta360 Reframe V2` |
| All 13 effect properties | yes | `trackItem.components[i].properties[j].setValue(v, true)`; the values read back correctly and the render matches the manually configured clip |
| Direction Lock | not via the API | Patching byte 157 of `ImporterPrefs` worked in the spike but not in the full build; now a manual step (see *Direction Lock*) |

## Decisions

- Chapter markers go on the overlay and pilot clips only, never on the `.insv` clips.
- A chapter that spans several camera clips is split across them.
- sailvue does not launch Premiere. The user opens Premiere and clicks the panel button.
- Direction Lock is a manual step after the build; the panel's final alert says how.
- sailvue creates the `.prproj` from the template, because Premiere enables extension panels only once a project is open.
