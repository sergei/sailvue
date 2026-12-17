# Video sync

## Goal
The Insta360 internal clock is not synchronized to GPS, so users need to adjust the sync between the instrument overlays and the video.
It used to be set only in the menu Tools → Options → Calibration → Camera time adjustment, where the user typed the time difference between the Insta360 camera and GPS time.
This feature makes the adjustment easier. The user syncs the overlays with one of two methods:
- **Start gun**: listen to the audio. When the race start gun is heard, the user knows what time it is, and adjusts the instrument time to match, for example from 11:55:15 to 11:55:00.
- **Tack**: watch the tack. When the headsail luffs, TWA must be 0°, so the user moves the time offset until TWA is 0°.

## The offset
- One value in ms, **camera time offset**: instrument UTC = camera UTC + offset.
- It is stored globally in QSettings (`cameraUtcOffsetMs`), not in the project, and is shared by all projects.
- `Project::cameraUtcOffset()` caches it in memory. The player reads it on every position update, and the worker thread reads it when producing.
- The Options dialog field (Camera time adjustment, ms) still edits the same value.

Everything that maps between video and instruments uses it:

| Where | How |
|-------|-----|
| Preview player (`gui/ClipMediaPlayer.cpp`) | Video position → instrument index uses clip start + position + offset. Seeking from the map, timeline or chapters uses instrument UTC − offset to find the clip and position. |
| Instrument overlays and pilot clips (`movie/MovieProducer.cpp`) | The overlay of a clip shows the instrument epochs in [clip start + offset, clip end + offset] (`MovieProducer::clipEpochs`). |
| Premiere manifest (`adobe_premiere/PremiereManifest.cpp`) | Chapter times are converted to camera time with instrument UTC − offset, as before. |

### Overlay frame timing
Overlay and pilot clips are encoded at exactly 1 fps. `MovieProducer::clipEpochs` places frame k at clip start + offset + k seconds, holding the latest instrument epoch at or before that time.

Before this fix, frames were picked as "the first epoch at least 1 s after the previous frame" and encoded at count / duration fps.
- Gaps in the instrument data made frames 1.0–1.2 s apart, so the overlay drifted against the video.
- In clip `_003` of MW Race 2 the drift was 7 s at the gun (the overlay showed 12:04:53 at the 12:05:00 gun), and it came back to zero at the clip end.
- Overlays made before the fix drift even with a correct offset.

## Usage
1. Open the project and press **Sync** in the video controls. A panel opens above the controls with:
   - the instrument time (tenths of a second), TWA and AWA for the current video frame;
   - the current offset, and the buttons −1s, −0.1s, +0.1s, +1s;
   - the **Gun is now** button.
2. **Start gun method**:
   1. Select the race, or its Start chapter.
   2. Play the video to the moment the gun is heard, and press **Gun is now**.
   3. The video pauses, and the offset is set so that this frame is at the gun time of the selected Start chapter. If no Start chapter is selected, the first Start chapter of the race is used.
3. **Tack method**:
   1. Pause the video on the frame where the headsail luffs during a tack.
   2. Press the nudge buttons until the TWA shown is 0°.
   3. The video frame stays still, while the instrument time, the readout and the map marker move.
4. The offset is saved as soon as it changes.

### After changing the offset
The producer skips overlay (`50-INSTR-OVERLAYS/*.overlay.mov`) and pilot (`40-PILOTS/*.pilot.mov`) files that already exist. Delete them after changing the offset so they are made again with the new sync.

## Files
- `gui/Project.{h,cpp}`: cached offset.
- `gui/ClipMediaPlayer.{h,cpp}`: the player applies the offset, follows offset changes while paused, and provides `currentCameraUtcMs()`.
- `gui/RaceTreeModel.{h,cpp}`: `getInstrValues(idx)` (time, TWA, AWA) and `gunUtcMs()`.
- `gui/RaceVideo.qml`: the sync panel.
- `movie/MovieProducer.{h,cpp}`, `gui/Worker.cpp`: overlays and pilot clips use the offset.
