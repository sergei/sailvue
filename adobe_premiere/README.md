# Adobe Premiere Pro production workflow

## First cut
1. In sailvue: File → `Export to Adobe Premiere Pro...`, select the produce folder, then where to save the `.prproj`.
   Missing overlays and pilot clips are made, SAILVUE-V3 is copied to the `.prproj`, and the manifest
   `<project>.sailvue-premiere.json` is written next to it.
2. Open that `.prproj` in Premiere Pro. In SailvuePanel click `Build First Cut from sailvue...`.
   The panel fills `01-FIRST-CUT`: Insta360 clips with Reframe, overlays, pilot clips, and chapter markers,
   with the race animation cut in leg by leg if there is one (see [Race cut](#race-cut)), then saves.
3. Turn on Direction Lock by hand, one clip at a time (Source Settings is greyed out for a multi-selection):
   for each `.insv` clip in bin `10-FOOTAGE/10-INSTA-360`, right-click → Modify → Source Settings..., tick Direction Lock, Confirm.

## Race cut
When the produce folder has a race animation (`35-RACE/race.mov`, rendered from Race Tracks), the first cut
shows each leg of the race twice: first the leg of `race.mov`, then the live footage of the same leg.

- The camera footage is cut at the end of the Start chapter (at the gun without one) and at the end of each leg.
  No camera footage is dropped; trim it by hand.
- A leg ends at:
  - each mark rounding: the GPS finds our boat's closest pass by each mark, and the leg ends 2 min after it.
    A Mark rounding chapter within 2 min of the pass replaces it, and the leg ends where the chapter ends;
  - the end of each Event chapter (e.g. "Deploy code 0", "Drop code 0"). Use Event, not Mark rounding, for
    things that happen between marks: an event never replaces a rounding.
- `race.mov` before the gun is left out; none of it after the gun is lost.
- Markers:
  - each leg of `race.mov` gets a clip marker `> ` and where the leg begins: `> Start`, `> Deploy code 0`, `> YRA-6`, …;
  - a rounding only the GPS saw is marked on the overlay and pilot clips like a Mark rounding chapter,
    named by the mark, 2 min either side of the pass.
- Without `race.mov` the clips are placed whole, as before.

The cut is the manifest's `cut` list (version 2), made by `PremiereCut` in sailvue; see
[feature-race-animation.md](../design/feature-race-animation.md), "Integration with Adobe Premiere Pro".
After updating the panel's script, click `Refresh panel` in Premiere before `Build First Cut`.

Details: [feature-export-to-adobe-premiere-project.md](../design/feature-export-to-adobe-premiere-project.md)

## Panel
SailvuePanel lives in [extensions/SailvuePanel](extensions/SailvuePanel/README.md).
[examples/SailvuePanel-full](examples/SailvuePanel-full/README.md) is a reference copy of the full Adobe sample panel; it is not installed.

Scripting guide link [here](https://ppro-scripting.docsforadobe.dev/index.html)
