# Adobe Premiere Pro production workflow

## First cut
1. In sailvue: File → `Export to Adobe Premiere Pro...`, select the produce folder, then where to save the `.prproj`.
   Missing overlays and pilot clips are made, SAILVUE-V3 is copied to the `.prproj`, and the manifest
   `<project>.sailvue-premiere.json` is written next to it.
2. Open that `.prproj` in Premiere Pro. In SailvuePanel click `Build First Cut from sailvue...`.
   The panel fills `01-FIRST-CUT`: Insta360 clips with Reframe, overlays, pilot clips, and chapter markers, then saves.
3. Turn on Direction Lock by hand, one clip at a time (Source Settings is greyed out for a multi-selection):
   for each `.insv` clip in bin `10-FOOTAGE/10-INSTA-360`, right-click → Modify → Source Settings..., tick Direction Lock, Confirm.

Details: [feature-export-to-adobe-premiere-project.md](../design/feature-export-to-adobe-premiere-project.md)

## Panel
SailvuePanel lives in [extensions/SailvuePanel](extensions/SailvuePanel/README.md).
[examples/SailvuePanel-full](examples/SailvuePanel-full/README.md) is a reference copy of the full Adobe sample panel; it is not installed.

Scripting guide link [here](https://ppro-scripting.docsforadobe.dev/index.html)
