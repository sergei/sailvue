# Maps on their own track, legs as recaps, and selecting a map with its voiceover

Three changes, so the map clips of `01-FIRST-CUT` can be cut and moved on their own and the live coverage never
goes back in time:
1. "Build First Cut" puts the map clips on their own video track, `maps`, instead of on V1 with the live coverage.
2. Each race animation leg goes at the end of its leg's live coverage, as a recap, instead of at its start.
3. A new button, "Select map with voiceover", selects the voiceover that belongs to the selected map clip, so the
   map can be moved or cut together with its narration.

## Why

After the voiceover and captions are in, editing `01-FIRST-CUT` is hard:
- The map clips (the route animation `30-ROUTE/route.mov` and the race animation legs `35-RACE/race.mov`) are on V1
  between pieces of live coverage, and each race animation leg is placed at the start of its leg. After it, the live
  coverage goes back to before the end of the leg the map has just shown.
- When the editor moves a map clip, its voiceover lines on the `voiceover` audio track and the captions stay
  where they were.

Linking the voiceover to its clip (Clip > Link) and making the captions from the voiceover at the end were
considered and rejected: the captions are put in with the voiceover because the editor navigates the timeline by
them, so they have to be there while editing.

## 1. The `maps` track

Today `buildFirstCut` / `buildRaceCut` put the route animation and each race animation leg on V1, between the
pieces of live coverage, with the instrument overlay on `sailvue` and the pilot clip on `pilots` above the camera
pieces only.

New:
- The route animation and the race animation legs go on the video track named `maps`, at the same times as
  today. V1 keeps only the camera pieces, with an empty stretch where a map is; `sailvue` and `pilots` don't change.
  So the sequence looks and plays the same, `make_narrative.py`'s timeline doesn't change, and the narration and
  captions of existing takes still fit.
- `maps` is the top video track, above `sailvue` and `pilots`: a map moved over live coverage hides the camera
  and its overlays.
- The template `.prproj` gets the `maps` track (added by hand in Premiere: ExtendScript can't add or name tracks).
  If the template has no `maps` track, the panel puts the maps on V1 as now and warns.
- Without `race.mov` (the clips placed whole, manifest version 1) the route animation goes on `maps` too.
- The check that refuses to build a first cut twice looks at V1's camera clips, as now.

The editor can then move, trim or delete a map without touching V1, and close the empty stretch on V1 when it is
no longer needed (ripple delete the gap).

## 2. Race animation legs as recaps

Today `PremiereCut::build` puts each leg of `race.mov` where that leg's live coverage begins: the Start leg at the
end of the Start chapter, the next leg at the first rounding, and so on. After the map the live coverage goes back
to the start of the leg the map has just shown. A leg ends at the end of an Event chapter, or at the end of a Mark
rounding chapter (2 min after the GPS pass when there is no chapter).

New: the live coverage runs in time order, and each map follows the live piece it recaps and sets up the moment
that comes next. The prestart and each mark rounding are live pieces of their own, with no map after them; the
race ends with the approach and finish live, then a final map.

Sequence example. L is live coverage on V1 (with its overlay on `sailvue` and pilot clip on `pilots`), M a map on
`maps`; the span is camera time for L and race time in `race.mov` for M; N is what the narration does there.
1. M course review: all of `route.mov`. N: introduce the race, the course, the forecast.
2. L prestart: from the start of the first clip to the start of the Start chapter. N: free.
3. L start: from the start of the Start chapter (the gun is inside it) to the start of event 1. N: free.
4. M leg: from the gun to the start of event 1. N: recap of the start and what followed, set up event 1.
5. L: from the start of event 1 to the start of event 2. N: free (event 1 is seen live here).
6. M leg: from the start of event 1 to the start of event 2. N: recap, set up event 2.
7. L: from the start of event 2 to the start of the mark rounding. N: free.
8. M leg: from the start of event 2 to the start of the mark rounding. N: recap, set up the rounding.
9. L rounding: from the start to the end of the mark rounding (the chapter, or 2 min either side of the GPS
   pass). N: free, and the standings at the mark. No map after it.
10. L: from the end of the mark rounding to the start of event 3. N: free.
11. M leg: from the end of the mark rounding to the start of event 3. N: recap, set up event 3.
12. ... the same for each further event and rounding ...
13. L approach and finish: from the last cut to the end of the Finish chapter. N: free.
14. M final: from the last cut to the end of `race.mov`, the finish included. N: free (the results, how the race
    went).
15. L after the finish: from the end of the Finish chapter to the end of the last clip, if there is any.

For Race 2 of the 2026-2027 YRA midwinters (take17) that is: course review; prestart; start; map Start to Deploy
code 0; live Deploy code 0 to YRA-6; map of the same; live rounding of YRA-6; live YRA-6 to YRA-16; map of the
same; live rounding of YRA-16; live YRA-16 to Drop code 0; map of the same; live Drop code 0 to the end of the
finish; final map; live after the finish.

### The cut points
Live to live (an edit point, no map between):
- Prestart to start: where the Start chapter begins, not at the gun. Without a Start chapter there is no cut:
  the prestart and the start are one live piece.
- Mark rounding: where the rounding begins and where it ends: the Mark rounding chapter's start and end, or 2 min
  either side of the GPS pass when no chapter shows it (`gpsRoundings`, as now).

Live, then a map:
- Event (a chapter of type Event, e.g. "Deploy code 0"): where the chapter begins, so the setup on the map comes
  just before the event is seen live. Today the leg ends at the chapter's end.
- The start of a mark rounding: the map of the leg before it goes there, then the live rounding.
- Finish: where the Finish chapter ends: the final map goes there. Live footage after it (sailing home) stays
  after the final map. Without a Finish chapter the final map goes after the last clip.

The maps:
- Each map is the span of `race.mov` from the previous cut that has a map (the gun for the first one) to its own
  cut. A live-to-live cut doesn't start a new map: the map after the rounding starts where the rounding ends, so
  the rounding itself is only seen live.
- The final map runs from where the previous map ends (or the last rounding ends) to the end of `race.mov`, the
  finish included.
- A cut that falls in a gap between clips: the map goes before the next clip, as now.

### The manifest
- Each piece in `cut` gets a `kind` and the names of the cut points it runs between (`from`, `to`, e.g. "YRA-6",
  "Deploy code 0"). Camera pieces: `prestart`, `live`, `rounding`, `finish` (the approach and the finish),
  `after` (after the finish).
  Race pieces: `leg` (a recap, and what comes next) and `final`.
- Only fields are added: the panel builds the cut as now, from the same `race` and `camera` spans.

### The narration (`make_narrative.py`)
- The timeline labels each piece with its role: the route animation "course review: introduce the race";
  the prestart and the other live pieces "live: narrate what happens"; a map leg "recap of <from> to <to>, then
  set up <next moment>"; a live rounding "live rounding of <mark>: narrate it, and the standings"; the approach
  and finish "live"; the final map "the final map: narrate freely" (the results, how the race went).
- Standings at a mark need the order the boats passed it: the race facts have only the AIS finish order today.
  `RaceFacts` adds, for each mark, the boats of the race animation in the order they passed it (closest approach
  of each AIS track to the mark, as `RaceTrackFilter` does for the route) with their times behind the leader.
- The prompt's timing and boundary rules stay: a cue doesn't run across a piece.

### What changes
- `adobe_premiere/PremiereCut.cpp/.h`: the cut points (the start, event starts, rounding start and end, the
  finish), which of them get a map, and the order (map after its live piece); `test/test_premiere_cut.cpp`.
- `adobe_premiere/PremiereManifest`: the `kind` and names of each piece; `test/test_premiere_manifest.cpp`.
- `adobe_premiere/RaceFacts`: the standings at each mark; `test/test_race_facts.cpp`.
- `voiceover/narrative/make_narrative.py`: the roles in the timeline and the prompt; `test_narrative.py`.
- The panel: nothing for the order (it follows `cut`), apart from the `maps` track (part 1).
- Docs: the "Race cut" section of `adobe_premiere/README.md` and "Integration with Adobe Premiere Pro" in
  `feature-race-animation.md`.
- Projects exported before keep their cut; a new export makes the new one.

## 3. What the button does

"Select map with voiceover", next to "Insert Voiceover":

1. Find the selected clips on the `maps` track (or, in a sequence built before it, on any video track, whose
   project item is in the `10-FOOTAGE/30-ROUTE` or `10-FOOTAGE/35-RACE` bin). No map clip selected: say so in the
   panel and do nothing.
2. On the audio track named `voiceover`, select every clip that starts at or after the map clip's start and before
   its end. A line that starts on the map and runs past its end belongs to the map; one that starts before it
   doesn't.
3. Set the sequence In and Out points to the map clip's start and end, so the caption cues to add to the
   selection are marked on the timeline.
4. Keep the map clip selected; leave other selected clips as they are. With several map clips selected, do this for
   each; In and Out go from the first one's start to the last one's end.
5. Report in the panel: "Selected <map> (<start>–<end>) and N voiceover lines; In/Out set. Add the captions in
   that range with Shift-click."

The editor then Shift-clicks the caption cues between In and Out and drags the selection, or cuts it (Cmd-X)
and pastes it elsewhere.

## Captions

The panel cannot select captions. It is a CEP panel with ExtendScript, and ExtendScript has no access to caption
tracks; Adobe has said there will be no new ExtendScript APIs. The UXP API has `CaptionTrack.getTrackItems` since
Premiere 25.6, but as of 2026 nothing documented reads a cue's time or selects it, and moving the panel to UXP is a
rewrite. So the panel marks the range (In/Out), and the editor adds the cues by hand.

Other ways to keep captions with the edit, without the button:
- Inserting time (e.g. making the route animation longer): ripple edit (Ripple Edit tool B, or Clip >
  Speed/Duration with "Ripple Edit, Shifting Trailing Clips"); clips on tracks with sync lock on move later,
  captions included if the caption track's sync lock is on (to be checked).
- Moving everything after a point: the Track Select Forward tool (A) selects all tracks to the right of the click,
  captions included.

## ExtendScript

- Tracks are found by name, as `sailvue` and `pilots` are (`findVideoTrackByName`).
- `placePiece` already takes the track to put a piece on: the race pieces get the `maps` track instead of V1.
- Selection: `TrackItem.isSelected()` and `TrackItem.setSelected(true, updateUI)`; the sequence's
  `getSelection()` lists the selected track items.
- In/Out: `Sequence.setInPoint(seconds)` / `setOutPoint(seconds)`.
- Times are `Time` objects: compare `start.seconds` / `end.seconds` with a small tolerance (one frame), since a
  voiceover line that was placed at the map's start may sit a fraction of a frame before it.
- The voiceover track is found by name, as `insertSailVueVoiceOver` does.

## Later, separately

Not part of this feature, noted because it came up with it:
- Live coverage on V1 without the empty stretches, the maps covering it: then a map hides some live footage, and
  the narration timeline changes.

## Done
**`maps` track** (`Premiere.jsx`: `buildFirstCut`, `buildRaceCut`)
- The route animation and the race animation pieces go on the video track `maps`; V1 has only the camera pieces.
  A template without `maps` gets the maps on V1, with a warning.

**Recap cut** (`adobe_premiere/PremiereCut`, `gui/Worker.cpp`)
- `PremiereCut::build` takes `CutMoments`: the gun, the Start chapter, the event chapters, the roundings
  (`roundingSpans`: the chapters and the GPS-only ones) and the Finish chapter.
- The Finish chapter is the last chapter named "Finish" (case and spaces ignored), of any type: there is no
  Finish chapter type, and on the YRA race 2 it is the final tack. It is left out of the roundings and events.
- Each piece has `role`, `from`, `to`; maps also `fromUtcMs`, `toUtcMs` (none for the final map: to the end).
- Events and roundings outside the race after the gun are skipped with a warning; maps for moments after the
  Finish chapter too.
- Tests: `test_premiere_cut.cpp` (the sequence example, without Start/Finish chapters, camera offset, gaps,
  moments outside the race, the manifest).

**Standings** (`adobe_premiere/RaceFacts`)
- `standingsAtMarks` in the race facts: for each mark, the picked boats and ours in the order the AIS (our GPS
  for us) saw them pass it, with seconds behind the first. Test: `StandingsAtTheMarks`.

**Narration** (`voiceover/narrative/make_narrative.py`)
- The timeline reads the pieces' roles: each piece gets a `narration` (course review, live, recap and setup of
  the next moment, rounding with the standings, finish, final map), and maps carry the race time they show from
  the manifest instead of matching the facts' legs in order. Manifests without roles are read as before.
- The prompt tells the model to follow each piece's `narration`.

**Select map with voiceover** (`Premiere.jsx`: `selectMapWithVoiceover`, button in `index.html`)
- Map clips: selected clips on `maps`, or on any video track whose item is in `30-ROUTE` / `35-RACE` or is
  `route.mov` / `race.mov`. Selects the `voiceover` clips that start on them (0.05 s tolerance), sets In/Out to
  their span, and reports in the panel's event messages.

Checked in Premiere (2026-12-21): with the `maps` track added to the template, Build First Cut puts the maps on
it and the cut edits as intended. Not yet confirmed on their own: the Select map with voiceover button, and
whether the caption track stays in sync with ripple edits.
