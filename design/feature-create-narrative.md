# Create narrative

This feature allows the user to create a narrative for the sailboat race. The narrative will be AI-generated. 
This chanel already has a lot of videos narrated by fictional personajes Pirate Joe and Shirley. 

As a first step, we need to extratct the .SRT from all these past videos. 
Theste .SRT files were backed up by the script ~/bin/aws-video-sync.sh 

The AI-produced naration should follow the style of these human-produced narrations.

Another input would be the race information. It will contain NOR, SI, results.
The current and wind gribs should be obtained prior to .SRT generation.



## Decisions made
- The generator is a Python tool outside the app (`voiceover/narrative`), calling Claude (Opus 5.5) with a Claude API key.
- Style examples: every past narration with both Pirate Joe and Shirley.
- Wind: the HRRR forecast for the weather before the race, our instruments for what happened, compared with it.

## Done
**Style corpus** (`voiceover/narrative/style-examples.txt`)
- 53 human `.srt` in `s3://sundragon-sailingvideos` (the `_adjusted` ones are make_voiceover.py's own output and
  are left out); 18 were on this machine, the other 35 are Deep Archive and were asked back (Bulk) on 2026-12-19.
- Parsed, duplicates dropped, speakers from `[Name]:` (`Pirate` = Joe). The source files stay outside, in
  `~/SailingVideos/NARRATIVE-CORPUS/srt/`.
- The captions of 11 published videos, downloaded from YouTube as `.sbv`, are in its `FROM-YOTUBE/` and read
  the same way (2026-12-20): with them 17 narrations have both Joe and Shirley, about 130 k characters.
- Only the newest narration of each race (by file time) is a style example: the
  six Pacific Cup cuts were versions of one narration. 12 examples, about 68 k characters.
- Only these examples are kept in the repo, without file names (2026-12-22). No more imports are planned, so
  the script that fetched and parsed the files (`fetch_corpus.py`) was removed.

**Guidelines from the crew** (2026-12-22)
- `voiceover/narrative/guidelines.md`: standing guidelines for Joe and Shirley, in every prompt after the examples
  (which stay cached when it is edited); it wins over the examples, not over the rules on facts and timing.
- `<race>/20-DATA/narrative-notes.md`, optional: notes on one race, taken as fact and followed.

**Race facts** (`adobe_premiere/RaceFacts`, written by Export to Adobe Premiere Pro as `<take>.sailvue-race-facts.json`)
- The course, our gun, finish, tacks and gybes; each leg (gun → roundings and events → finish): time, sailed
  distance, SOG/STW, TWS mean/min/max, TWD (magnetic heading + TWA + variation), point of sail, maneuvers;
  each chapter with the conditions before and after; the picked boats in AIS finish order (not handicap places);
  our wind and position every minute from 30 min before the gun; the camera clock offset.
- Tests: `test_race_facts.cpp`.

**Weather** (`voiceover/narrative/weather.py`)
- HRRR from NOAA's public archive (`noaa-hrrr-bdp-pds`), the run 6 h before the gun, only 10 m U/V and gust
  (range reads, ~6 MB an hour), read with wgrib2 at the course points and our position, rotated from the
  Lambert grid to earth winds. Compared hour by hour with our TWS/TWD.
- Race 2: the 14Z run forecast NE 8 kn at 19Z (we had 40° 5 kn), but the wind went E, S, then W 282° by 22Z.

**Currents**: Tidetech from the forecast archive, at our position at the start, middle and end of each leg.

**Generator** (`voiceover/narrative/make_narrative.py`)
- Rebuilds the first cut's timeline from the manifest (template intro, route clip, camera pieces and race legs),
  places the chapters on it, and sends the style examples (cached), the NOR/SI/results PDFs and CSV, the facts, forecast
  and currents to Claude with a JSON schema for the cues. Checks the cues (order, overlaps, words per second
  at 2.5 w/s) and writes `[Joe]:` / `[Shirley]:` lines for make_voiceover.py.
- Tests: `test_narrative.py`.

**Race info folder** (2026-12-22)
- Chosen in sailvue, in File > New Project or Project settings (`raceInfoPath` in the project). The Premiere export
  writes it to the race facts as `raceInfoFolder`; make_narrative.py reads that folder unless `--race-info` is given,
  and falls back to `<race>/20-DATA/30-RACE-INFO`.

**Fleet and results** (`voiceover/narrative/race_info.py`)
- Results come in no fixed format (jibeset.net CSV, PDF, web pages, or none yet), and a file can hold the whole
  series: the YRA file has races 1 and 2, and Sun Dragon was 2nd in Spinnaker 1 in both. Claude reads everything
  in `30-RACE-INFO` (PDF as documents, CSV/text, HTML as text; the GPX is skipped) and fills a fixed form for the
  race on the gun's local date: our fleet (name, rating band, start, boats), our result, every result of our
  fleet, the other fleets and winners, whether results were found, and notes (provisional, protests).
- Saved as `race-info.json` beside the narration for the user to check or fill in; read back on the next run.
- The narration must name our fleet and, when there are results, our place (and corrected time, the fleet winner);
  without results it gives no place. A narration that leaves either out gets one more turn to say it; still
  missing is reported. The AIS boats are tagged with their fleet by name, so the race animation can tell our
  competitors from the other fleets; AIS finish order is never called a place.

**Narrating the unedited first cut**
- Decided: the voiceover goes on the unedited first cut (2.6 h for race 2), and the user then edits the footage
  and the narration together by hand. So the narration talks at the moments worth keeping (route animation,
  start, race animation legs, maneuvers, roundings, sail changes, wind changes, finish) and is quiet between
  them; each line or short exchange stands on its own next to its footage, with no thread across long gaps.
- No cue runs across an edit point (the boundary between two pieces of the timeline: camera piece, race
  animation leg, route clip): `check` ends cues 0.2 s before the next one and reports a cue whose words don't
  fit before it.

**Narration from sailvue** (2026-12-22)
- `gui/NarrationDialog.qml` (File > Make narration, and offered after an export) goes from an export to the MP3s:
  notes, writing, correcting the lines, voices. Writing and voices are apart because each new line of voice is paid for.
- The Python scripts stay, and are used from the repo: `gui/NarrationRunner` runs them as child processes with
  `--progress-json` (`voiceover/script_progress.py`) and gives them a `PATH` with Homebrew, which an app opened from
  the Finder lacks. The folder and Python can be changed in Tools > Options > Narration.
- `gui/SrtModel` holds the lines to correct. Lines keep their numbers when others are deleted, so MP3 names stay.
- Notes on chapters (`notes`), before the start and after the finish (`notesBeforeStart`, `notesAfterFinish` of the
  race) are in the project JSON, and go to the race facts as `crewNotes` at the export and again before each writing.
  make_narrative.py says where the video shows each one, and warns about a chapter that isn't in it.
- The project remembers its last export (`premiereManifest`); without one, the newest in `<race>/00-PROJECTS` is used.
- The MP3s go beside the `.srt`, where the panel's Insert Voiceover looks for them.
- make_voiceover.py: a failed line no longer stops the others, no `_adjusted.srt` is written while lines are missing,
  and a line said twice gets a file for each.
- Tests: `test_narration.cpp` (with fake scripts), `test_project.cpp`, `test_race_facts.cpp`, `test_narrative.py`,
  `test_voiceover.py`.

**Joined lines** (2026-12-23)
- `[+Joe]: ...` in the `.srt` joins a line to the one before: it starts right as that one ends. The voices stay on v2,
  which has no dialogue, so the pauses between separate MP3s were what made exchanges sound choppy.
- The `+` stays in `_adjusted.srt`, as that file is corrected and voiced again. It is no part of the text an MP3 is
  known by, so adding or removing it costs nothing.
- One MP3 per line, placed touching, so that a voice can still be moved or replaced in Premiere. make_voiceover.py trims
  the silence where two lines meet, leaving 0.1 s on each side; the `trimmed` tag in the MP3 says which ends are done.
  It warns when a join moves a line by more than 10 s: replies in the YRA race 2 narrations were up to 7 s late.
- Claude marks the replies (`joined`). `check` undoes a join across an edit point, and gives an exchange the room until
  the next line that isn't joined, as does the "too long" mark in sailvue. There, each line has a Join box; deleting
  the line that an exchange starts with unjoins the next.
