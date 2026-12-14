# Adobe Premiere Pro production workflow

## First cut (recommended)
1. In sailvue: File → `Export to Adobe Premiere Pro...`, select the produce folder, then where to save the `.prproj`.
   Missing overlays and pilot clips are made, SAILVUE-V3 is copied to the `.prproj`, and the manifest
   `<project>.sailvue-premiere.json` is written next to it.
2. Open that `.prproj` in Premiere Pro. In SailvuePanel click `Build First Cut from sailvue...`.
   The panel fills `01-FIRST-CUT`: Insta360 clips with Reframe, overlays, pilot clips, and chapter markers, then saves.
3. Turn on Direction Lock by hand, one clip at a time (Source Settings is greyed out for a multi-selection):
   for each `.insv` clip in bin `10-FOOTAGE/10-INSTA-360`, right-click → Modify → Source Settings..., tick Direction Lock, Confirm.

Details: [feature-export-to-adobe-premiere-project.md](../feature-export-to-adobe-premiere-project.md)

## Manual marker round trip
1. Add video track called "sailvue" to the Adobe Premiere Pro timeline
2. Use sailvue to generate/edit markers for the video
3. Optionally generate the video overlays
4. Import the markers to the Adobe Premiere Pro if marker has overlay import it too and put to the "sailvue" track
5. Add/Edit markers in the Adobe Premiere Pro
6. Export the markers from the Adobe Premiere Pro
7. Import the markers to the sailvue 
8. If necessary, repeat the process from step 2
9. Make cuts at the markers in and out points 

Scripting guide link [here](https://ppro-scripting.docsforadobe.dev/index.html)
