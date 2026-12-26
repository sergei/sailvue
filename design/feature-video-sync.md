# Video sync

## Goal
The Insta360 internal clock is not synchronized to GPS, so users need to adjust the sync between the instrument overlays and the video.
It used to be set only in the menu Tools → Options → Calibration → Camera time adjustment, where the user typed the time difference between the Insta360 camera and GPS time.
The app now finds it by itself, with the camera's gyro. Without a match the user syncs the overlays by hand, with one of
two methods:
- **Start gun**: listen to the audio. When the race start gun is heard, the user knows what time it is, and adjusts the instrument time to match, for example from 11:55:15 to 11:55:00.
- **Tack**: watch the tack. When the headsail luffs, TWA must be 0°, so the user moves the time offset until TWA is 0°.

## Sync by the gyro
The camera records its gyro at 1 kHz at the end of each `.insv` file. Its turns are matched with the compass heading.
- **Each clip has its own offset.** The camera's own clock runs evenly from clip to clip (14 ppm off on the X5), but the UTC
  it writes as the start of each clip (`first_gps_timestamp`) is off by up to a second either way. On MW Race 2 the
  offsets are 5.3 to 6.4 s, so no single one is right.
- `Insta360/Insta360Gyro` reads the gyro and the start of the clip by the camera's clock (`first_frame_timestamp`). Only
  the end of the file is read. What the camera turns about the vertical, which the accelerometer shows, is the boat's
  rate of turn, however the camera is mounted, as long as it is fixed to the boat.
- `navcomputer/GyroSync` looks for each clip up to 10 min either way, then matches pieces of 3 min on their own. All the
  pieces of a recording together give one line, instrument time by the camera's clock, and each clip's offset is read
  from it. So a clip with no turns, or without logs, goes by the others.
- `Worker::syncCameraClips` runs it after each reading of the data (0.3 s for the 9 clips of a race).
  `RaceTreeModel::applyCameraSync` shifts the clips: `CameraClipInfo::getClipStartUtcMs` is then instrument time, and
  everything that uses it needs no change.
- On top there is a **trim**, for all clips, 0 unless the user moves it. It is kept apart from the offset by hand, which
  is still there when the gyro sync is turned off. Clips of a recording that did not match have the offset by hand.
- The compass's own delay is in the result: two compasses and a motion sensor on the boat agree to 0.2 s.
- The gyro sampling rate is 994 Hz, not 1000, and the YDVR's clock is 0.36% fast: go by the time stamps of both, never by
  counting samples.

### Finding the gun
With the video synced, the start signal can be heard at its true time. `ffmpeg/AudioReader` reads the sound around the gun
and `navcomputer/ToneDetector` finds a steady tone that begins at once and lasts 0.6 s or more, within 4 s of the time.
- **Find the gun** in the sync panel moves the gun of the Start chapter there. Auto chapters does it for a Start chapter of
  its own, and only tells when the user's gun is elsewhere.
- The gun is not on the minute. On MW Race 2 the committee's clock was 2.2 s late: the tone is at 12:05:02.2, and the
  results have 12:05:02. Syncing the video to a gun at 12:05:00 puts it 2.2 s off.
- The YRA starts are called on the VHF radio, with no delay. The sound of a real gun or horn is late by 0.3 s for
  every 100 m, and a gun is no tone: it isn't found.

## The offset by hand
(With the gyro sync off, or without a match.)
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
The gyro sync is on unless turned off with **Sync by the camera's gyro** in the sync panel. By hand:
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
The next export makes the overlays (`50-INSTR-OVERLAYS/*.overlay.mov`) and pilot clips (`40-PILOTS/*.pilot.mov`) of the clips whose sync changed again: the record beside each has the whole offset it was made with, the gyro's and the trim.

## Files
- `gui/Project.{h,cpp}`: cached offset.
- `gui/ClipMediaPlayer.{h,cpp}`: the player applies the offset, follows offset changes while paused, and provides `currentCameraUtcMs()`.
- `gui/RaceTreeModel.{h,cpp}`: `getInstrValues(idx)` (time, TWA, AWA) and `gunUtcMs()`.
- `gui/RaceVideo.qml`: the sync panel.
- `movie/MovieProducer.{h,cpp}`, `gui/Worker.cpp`: overlays and pilot clips use the offset.
- `Insta360/Insta360Gyro`, `navcomputer/GyroSync`, `navcomputer/ToneDetector`, `ffmpeg/AudioReader`: the gyro sync and the gun.

## Done
- 2026-12-26: the sync by the gyro and finding the gun, checked on MW Race 2 of 2026-12-13. Tests: `test_gyro_sync.cpp`,
  `test_tone_detector.cpp`, `test_overlays.cpp`.
