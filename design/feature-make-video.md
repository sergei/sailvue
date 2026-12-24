# Make video

One window goes through everything between a new project and the voices, in order: File > Make video..., which also opens
by itself once a new project is read. It replaced the menu items for the route animation, the race tracks, the Premiere
export and the narration.

It exists because of two mistakes that were easy to repeat: a narration written for the Premiere project of *another*
sailvue project (the newest export in the folder was taken), and chapters made before the marks were moved to where they
really were.

| Step | Depends on |
|------|------------|
| 1 Marks | the course |
| 2 Boats, and the name of ours | the course, the logs |
| 3 Chapters | marks, our boat's name |
| 4 Route animation | marks, its look |
| 5 Race animation | marks, boats, start line, its look |
| 6 Narration | marks, boats, chapters, notes |
| 7 Voices | the narration's lines |
| 8 Premiere export | marks, boats, chapters, voices |

- A step is **done**, **to do**, or **redo suggested** with the reason ("YRA-6 was moved since"). It opens at the first
  step that needs the user.
- It suggests and never forces: any step can be opened, "Keep as it is" clears a suggestion, and nothing is made again by
  itself. Paid steps (narration, voices) start only by their own button.
- The window is beside the main one, which stays usable: chapters are corrected there, where the video is.

## Done

**Steps** (2026-12-23)
- `gui/Workflow` works out the steps from what each was made from. `Workflow::inputs` is a JSON of everything a step may
  depend on, `inputsOf` the part one step does. It is stored when the step is done, and compared later, so undoing a
  change clears the suggestion.
- It is stored in the project (`madeFrom`), except for the two map clips: theirs is beside the clip
  (`route.mov.sailvue.json`), as the clip can be replaced from elsewhere.
- Projects and clips from before have no record. They count as done, "Made before sailvue kept track of changes".
- `gui/MakeVideoWizard.qml` is the window. The former dialogs are its pages (`MarksPage`, `RaceTracksPage` for steps 2 and
  5, `ChaptersPage`, `RouteAnimationPage`, `ExportPremierePage`, `NarrationPage` for steps 6 and 7). A page has
  `activate()`, `leave()` (false if something could not be saved) and, for the button at the bottom, `run()`.
- The boats and their groups are in Race animation too: colors are chosen looking at who is in which group. Our boat's
  name and the start window are only in Boats.
- Fitting marks needs the boats' tracks, and picking boats needs the gun. So the Marks page picks the boats that sailed the
  course until the user has chosen, and the gun is found from the race results when there is no Start chapter.

**The narration before the export** (2026-12-23)
- The narration needs the order and timing of the first cut and the race facts, not the Premiere project. So
  `Worker::planCut` writes the manifest and the facts as an export would, without making clips, and both go through
  `Worker::writeCut`: the times are the same. Map clips still to be made count with the length they are set to
  (`routeSec`, `raceSec` in the plan).
- There is one narration per project, in `<race>/60-VOICEOVER/<project>/`, with its plan (`<project>.sailvue-premiere.json`)
  and MP3s. Exporting again uses the same voices, so nothing is paid twice.
- `Workflow::narrationFile` never gives another project's: a recorded narration counts only if the plan beside it is of
  this project. A project from before uses the narration of its own export (`<take>-AI`) until it is written again.
- The export lists the voices in the manifest (`voiceover`: the adjusted `.srt`, each line's MP3 and start), and Build
  First Cut places them on the audio track `voiceover` with captions timed to the frame by the placed voices
  (`writeFittedSrt`), and cuts the footage where each line begins and ends, but not between joined lines (`joined` in
  the manifest). Lines that are not joined are kept at least 2 s apart, and chapters are not cut. It then makes
  `02-SECOND-CUT` (`buildSecondCut`): the voices, the chapters whole, and short pauses (`secondCutPieces`). It is a
  clone made before the captions, as scripts can neither move nor remove captions. `introSec` is the intro the narration was
  written
  with: if the template's is another, everything is moved by the difference (with a shifted copy of the `.srt` beside the
  Premiere project). Not known for narrations from before, which are not moved;
  the export page says so.
- The intro is read from the template (`PremiereTemplate::introSec`): where the last video clip of `01-FIRST-CUT` ends.
  The page asks for it only if it can't be read. `make_narrative.py` keeps it in `<narration>.srt.sailvue.json`, as the
  project loses it if closed without saving.
- The narration is optional: a box on the export page leaves it out. The page says when it was written for an earlier cut,
  or when lines have no voice.
- "Open another..." opens any narration to correct and voice it. It is named in orange, and the export doesn't use it.

**Which export**
- The project remembers its export, or has the newest whose manifest names it as `sailvueProject`; never another's.
- Save As starts without an export, a folder or a narration: those belong to the project it was copied from.

**Folders and names**
- One folder per project for its clips (`produceFolder`), used by both animations and the export:
  `20-OVERLAYS/<project>` unless the project has an export or another was chosen. It warns when another project's export
  uses it.
- The Premiere project is named after the sailvue project: `00-PROJECTS/<project>.prproj`, then `-2`, `-3`.
- The export makes map clips that are out of date again and lists them first. If that fails the old clip is used, and
  the message at the end says so. Overlays and pilot clips are made again if the camera
  sync was changed since (`<file>.sailvue.json` beside each), or if they have no record; to make one again for another
  reason, delete it.

**Auto chapters** stays in the race list. It says first when no mark was moved or our boat has no name. Edited chapters
stay, and are named if their mark moved. Our boat's name is filled in from the last project, or from its AIS.

Tests: `test_workflow.cpp`.
