# Adobe Premiere Pro production workflow

## First cut
1. In sailvue: File → `Make video...`, step Premiere export. The folder for the clips and the `.prproj` are filled in from the project's name.
   Missing overlays and pilot clips are made, map clips that are out of date are made again, SAILVUE-V3 is copied to the `.prproj`, and the manifest
   `<project>.sailvue-premiere.json` is written next to it.
2. Open that `.prproj` in Premiere Pro. In SailvuePanel click `Build First Cut`.
   The panel fills `01-FIRST-CUT`: Insta360 clips with Reframe, overlays, pilot clips, and chapter markers,
   with the race animation cut in leg by leg if there is one (see [Race cut](#race-cut)), and the narration's voices and
   captions if it was exported with one, then saves. The voices go on the audio track `voiceover`.
   The captions are read from `<project>-narrative.srt`, written with the times of the placed voices to the frame, so
   that removing the footage between two lines leaves no gap.
   Lines that are not joined are at least 2 s apart (set in the panel): those after a shorter pause begin later.
   All footage (video tracks and camera sound) is cut where each line begins and ends, for editing. Lines joined with
   `[+Joe]` count as one. There are no cuts within a chapter, only at its ends.
   With a narration it also makes `02-SECOND-CUT` in the bin `30-SEQUENCES`, with its own captions (`<project>-narrative-second-cut.srt`): a copy
   with all before the first voice, the voices, and every chapter whole. Other pauses over 2 s (set in the panel) are
   shortened to 2 s, half after the one line and half before the next. `01-FIRST-CUT` still has everything.
3. Turn on Direction Lock by hand, one clip at a time (Source Settings is greyed out for a multi-selection):
   for each `.insv` clip in bin `10-FOOTAGE/10-INSTA-360`, right-click → Modify → Source Settings..., tick Direction Lock, Confirm.

## Race cut
When the produce folder has a race animation (`35-RACE/race.mov`, rendered in Make video), the first cut
tells the race in time order: the live footage of a stretch of the race, then the map of the same stretch as a
recap, then the live footage carries on from there. A mark rounding is seen live only.

- The live footage (V1, with the overlays and pilot clips) is cut at:
  - the start of the Start chapter: the prestart, then the start;
  - the start of each Event chapter (e.g. "Deploy code 0", "Drop code 0"): the map before it sets the event up;
  - the start and the end of each Mark rounding chapter. The map before it sets the rounding up. A course mark
    without a chapter is not cut at, and the export warns: `Auto chapters` in sailvue adds them;
  - the end of the Finish chapter (the chapter of type Finish): the final map goes there, and any footage after the finish after it. Without one, the final map goes after the
    last clip.
  No camera footage is dropped; trim it by hand.
- The overlays and pilot clips have one frame a second, and Premiere takes only whole seconds of them. The panel
  places whole seconds in step with the camera and cuts off what is too much. It warns if Premiere didn't cut them.
- Each map shows the race from where the previous one ended (the gun for the first, the end of the rounding
  after a rounding) to its cut; the final map runs to the end of `race.mov`. `race.mov` before the gun is left
  out.
- The maps (and the route animation) go on the video track `maps`, above the others, so they can be moved without
  touching V1. The template needs that track: add a video track named `maps` above `sailvue` and `pilots` in
  `SAILVUE-V3.prproj` once. Without it the maps go on V1 and the panel warns.
- Markers:
  - each map gets a clip marker `> ` and where it begins: `> Start`, `> Deploy code 0`, `> YRA-6`, ….
- Without `race.mov` the clips are placed whole, as before.
- Each piece of the cut has a role (`prestart`, `live`, `rounding`, `finish`, `after`; maps `leg`, `final`) and
  the moments it runs between; the narration generator writes for those roles.

## Select map with voiceover
Select a map clip (or several) and click `Select map with voiceover`: the voiceover lines that start on it are
selected too, and In/Out are set to its span. Shift-click the caption cues between In and Out (scripts can't
select captions), then move or cut the selection.

The cut is the manifest's `cut` list (version 2), made by `PremiereCut` in sailvue; see
[feature-map-track.md](../design/feature-map-track.md).
After updating the panel's script, click `Refresh panel` in Premiere before `Build First Cut`.

Details: [feature-export-to-adobe-premiere-project.md](../design/feature-export-to-adobe-premiere-project.md)

## Panel
SailvuePanel lives in [extensions/SailvuePanel](extensions/SailvuePanel/README.md).
[examples/SailvuePanel-full](examples/SailvuePanel-full/README.md) is a reference copy of the full Adobe sample panel; it is not installed.

Scripting guide link [here](https://ppro-scripting.docsforadobe.dev/index.html)
