# Insta360 video preview support

## Goal
sailvue used to have GoPro support: it showed the video in the preview player, and the position of the video was synchronized with the position on the GPS track.
The same feature was never implemented for Insta360.
This feature implements it for Insta360 videos.

Unlike GoPro, Insta360 records 360° video in the `.insv` format.
The preview player projects it to a flat 16:9 view, and the user controls the reprojection with the mouse.

GoPro preview is no longer supported: the player plays only the camera clips (Insta360). GoPro support was later removed entirely (see `project-cleanup.md`).

## Investigation

### The footage
- `VID_<date>_<time>_00_<n>.insv` is an MP4 with **two HEVC video tracks**, one fisheye per lens, plus AAC audio. The tracks are 3840x3840 at about 122 Mbit/s on the current camera; older footage has 2880x2880 at about 74 Mbit/s.
  `QMediaPlayer` shows only one video track, and decoding two 8K HEVC streams is far too heavy for interactive scrubbing.
- Next to each `.insv` the camera writes an **LRV proxy**, `LRV_<date>_<time>_01_<n>.lrv`. It holds one H.264 stream at 1664x832 with both fisheyes side by side (dual fisheye), audio, and the same duration as the `.insv`.
  - The left half is the forward lens (bow), the right half is the aft lens (wake).
  - Each fisheye circle fills its 832x832 half.

### Options considered
- **Insta360 Media SDK**: rejected. Access must be requested from Insta360, it targets Windows and Linux export and stitching (not real-time preview on macOS), and it would be a heavy dependency.
- **ffmpeg `v360` filter** (`dfisheye` → `flat`): it works, but it is too slow for interactive playback of the `.insv`. It is used as the reference to check the shader math.
- **VLC**: not needed; Qt Multimedia already plays the LRV.
- **Chosen**: play the LRV proxy with Qt Multimedia, and reproject it on the GPU with a QML `ShaderEffect`.
  The default macOS (darwin) Qt Multimedia backend opens `.lrv` files as they are, seeks in them, and decodes 1664x832 frames at about 30 fps. No backend change is needed.

## Design

### Clips and sync
- `CameraClipInfo` (`cameras/CameraBase.h`) has a preview file name. An empty name means the clip has no preview.
- `CameraBase::processClipsDir` sets the preview of each clip with the virtual `findPreviewFile`. Insta360 overrides it with `Insta360::findLrvProxy`, which maps `VID_..._00_<n>.insv` to `LRV_..._01_<n>.lrv` in the same folder.
  If the LRV is missing, a warning is logged and the clip has **no video**. The player shows `<clip> (no preview)` and skips to the next clip during playback.
- The clip start and end times come from the `.insv` (gyro2bb `first_gps_timestamp`), and the LRV covers the same span, so player position → UTC → race path index works as it did for GoPro.

### Player
- `gui/ClipMediaPlayer.{h,cpp}` (renamed from `GoProMediaPlayer`) plays the clips from `RaceTreeModel::getCameraClipList()`.
- Playing, pausing, seeking from the map, timeline and chapters, the `<<` `<` `>` `>>` buttons, and rolling over to the next clip work as they did for GoPro.

### Reprojection
- `gui/shaders/dfisheye2flat.frag` is compiled to `.qsb` with `qt6_add_shaders` (Qt ShaderTools) and served at `qrc:/gui/shaders/dfisheye2flat.frag.qsb`.
- In `gui/RaceVideo.qml`, a hidden `VideoOutput` decodes the frame at its native 1664x832. A `ShaderEffectSource` turns it into a texture, and a 16:9 `ShaderEffect`, letterboxed in the pane, draws the flat view.
- Shader model:
  - The world frame has +z along the forward lens axis, +y up and +x right. The aft lens looks along -z, so its x axis is mirrored.
  - Each output pixel becomes a ray of a rectilinear camera with field of view `hfov`. The ray is rotated by roll, then pitch, then yaw.
  - The ray samples the front or back lens with the equidistant fisheye model, r = θ / (lensFov/2) · radius. `lensFov` is 200°.
  - The two lenses are blended over about ±5° around the seam.
- Its output matches ffmpeg `v360=dfisheye:flat:ih_fov=200:iv_fov=200` with yaw shifted by 180° (ffmpeg treats the right half as the front). The seam is softer than ffmpeg's.

### Controls
- Drag to look around, scroll to zoom (horizontal field of view 30°–150°), double-click to reset to straight ahead at 90°.
- The clip name and elapsed time / clip duration are on the top row, and the playback buttons are centred below them.

### Saving the view
- The view is stored in the project file:
  ```json
  "insta360View": { "yaw": 0, "pitch": 0, "roll": 0, "hfov": 90 }
  ```
- It is committed when the mouse is released, or 0.5 s after the wheel stops, through `RaceTreeModel::setInsta360View`, and marks the project as changed. It is restored when a project is loaded.
- Older project files have no `insta360View`; they open with the default view, and the entry is added on the next save.

### Other fixes
- `Worker::readData` clears the camera clip list before reading, so loading data again no longer adds the clips twice.

## Files
- `cameras/CameraBase.{h,cpp}`, `Insta360/Insta360.{h,cpp}`: preview file and LRV lookup.
- `gui/ClipMediaPlayer.{h,cpp}`: the player.
- `gui/RaceVideo.qml`, `gui/shaders/dfisheye2flat.frag`: reprojection and controls.
- `gui/Project.{h,cpp}`, `gui/RaceTreeModel.{h,cpp}`: saving the view.
- `gui/Worker.cpp`, `CMakeLists.txt`.
- `test/test_insta360.cpp`: tests for `findLrvProxy`.

## Verification
- Unit tests: `Insta360LrvTest.*` in `TestPolars` (matching proxy found, missing proxy, unexpected file name).
- Tested in the app with `2026-2027-YRA-MW-RACE-2/80-SAILVUE/10-PROJECTS/2027-dh-mw-race-2.json` (9 clips, `VID_20261213_115002_00_001..009.insv`):
  - flat view;
  - map marker follows playback;
  - seeking from chapters, map and timeline;
  - rollover to the next clip;
  - mouse controls;
  - the view is restored after save and reopen.
