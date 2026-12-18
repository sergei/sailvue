# Race animation

This feature creates the clip showing the sailboat race. 

## Prerequisties
- User already selected the YDVR folder
- User already created the start chapter specifying the start time 
- User selected the race route 

## How feature works
- When user clicks "create race tracks..." the YDVR reader goes through all YDVR files and extracts AIS data 
- The AIS data has GPS tracks for all boats in the vicinity, so we need to filterout only the boats that sailed the race route. 
- After selection was made, user should have the opportunity to fine tune the selection.
- User should also be able to assign the colors to the different groups of the boats. 
- The color for the main track should be selected separatly and be orange by default. 

## Decisions made
- One gun for all boats, but fleets start at different times: a boat counts as started if it leaves the start
  between gun − 15 min and gun + 30 min (both editable in the dialog, saved in the project).
- Groups are made by hand only. Our boat has its own color, orange by default.
- The camera holds one fixed overview for the whole clip.
- AIS is decoded directly from the YDVR records, not through canboat (canboat's string extraction drops the last
  character of 20-character names). Each report gets the time of the last GNSS fix (129029).

## Done
**Read AIS** (`n2k/AisReader`, `navcomputer/AisTrack`)
- Positions from 129038/129039/129040, names and ship types from 129794/129809/129810/129040, from any source.
- Reads a generous window (at least 60 min before the gun, in 30 min steps, to race end + 30 min), cached as one CSV
  in the app's cache folder (`.../ais/`); "Read again" in the dialog ignores the cache.

**Pick the boats** (`navcomputer/RaceTrackFilter`)
- A boat started if it came within 300 m of the start waypoint in the start window and then reached the first mark
  (closest approach on the segments between reports, within 150 m; reports up to 10 min apart are joined).
  Marks must be reached in order; the finish is the last course point, within 300 m. A boat enters that circle
  well before it crosses the line, so its finish time is its closest pass in that visit.
- Auto-selected: started, whatever it reached after. On the YRA mid-winter race 2 most racers' AIS ends before they
  finish (the recording stops), so "partial" usually means "data ends", shown as such in the dialog.
- Our boat is the AIS track that stays within 50 m of our GPS; it is drawn from the GPS, not from the AIS.

**Create race tracks… dialog** (File menu, enabled once the project has a route and YDVR logs; `RaceTracksDialog.qml`)
- Start window, boat list (marks reached, start time from the gun, finished / data ends, group), "Show all AIS
  targets", "Auto-select"; our boat's name (defaults to its AIS name) and color; groups with names and colors,
  and per group whether the boats' names are shown (off by default); the color picker has an alpha channel, the
  opacity (shown in % next to each color) applies to the boats, their tracks and names;
  preview of any moment of the clip; duration (default 300 s); tail length (default 5 min of race time, 0 for none); Render… to a produce folder.
- Saved in the project JSON under an optional `raceTracks` key (start window, duration, our boat, groups, selected
  MMSIs with their group). Old projects open without it.

**Render** (`movie/RaceAnimationMaker`, on the shared `movie/MapAnimation` base also used by the route animation)
- The course and the tracks near it (within 1 km) are framed with the route's "up is" rotation.
- Race time from 2 min before the first start to 2 min after the last finish (within the race), compressed into the clip.
- Each boat: faint track so far, bright tail (5 min by default), triangle along its heading, its name if its group shows names;
  boats are never stopped: they sail on after their finish to the end of the clip; only when a boat's AIS data
  ends does it stay faded where it was last seen. Our boat on top, larger, always with its name. Race clock (time from the gun), legend of our boat
  and the groups in use, imagery credit.
- `<produce>/35-RACE/race.mov`, ProRes 4444 through a `.part` file.
- Export to Adobe Premiere Pro makes the race clip if boats were picked and the clip is missing, lists it in the
  manifest as `race`; Build First Cut puts it on V1 after the route clip, in bin `10-FOOTAGE/35-RACE`.

**Tests** (`test_race_tracks.cpp`)
- AIS decoding, CSV round trip, interpolation; the filter on synthetic boats and on the real race: the AIS of the boats
  near course MW-13 is in `test/data/race-tracks/ais-tracks.csv` (from `YDVR0002`, written again with
  `SAILVUE_WRITE_AIS_FIXTURE=1`); a test reads the recording itself when it is on the machine, and is skipped otherwise.
  Of the 14 boats picked by hand, the 12 in AIS range are found; FARAH II and MERLIN never came within 6 km in the AIS.
- Settings JSON, the clip plan, frames and a full render from the tiles in `test/data/race-tracks/tiles`
  (`SAILVUE_FETCH_TILES=1` to fetch them again). Frames go to `test/overlays_race`.

### Mark positions

The GPX positions of the marks are not always where the marks were: in race 2, YRA-6 was 70 m south and
YRA-16 140 m west of where the GPX put them. "Adjust marks..." in the race tracks dialog opens `MarksDialog.qml`.
- It shows each mark close up on the imagery (`movie/MarkCloseUpMaker`, north up, 250 m to 2 km across), with the
  picked boats' tracks and their AIS reports as dots.
- Clicking the picture puts the mark there.
- "Fit to tracks" (`RaceTrackFilter::fitMark`) moves the mark to the point within 300 m of it that the picked
  boats' tracks pass closest to. Each boat's distance is capped at 100 m, so a boat that rounded wide or had few
  AIS reports doesn't pull the mark away. It is off for the start and finish, which are lines rather than marks.
- "Reset to GPX" puts the mark back.
- A mark that appears twice in the course moves everywhere it appears. The GPX position is kept in the route
  (`gpxLat`/`gpxLon`, written only for moved marks), and the moved position is used everywhere: the boat filter,
  the route animation and the race animation. Closing the dialog re-runs the boat filter.

### Start line

- A B&G H5000 sends the start line ends it pinged in PGN 130824, keys 0x114–0x117. `YdvrReader` already put them
  in `InstrumentInput::startLinePortEnd`/`startLineStbdEnd`. `RaceTreeModel::pingedStartLine` takes the line the
  instruments had at the gun.
- The H5000 keeps the last line across power cycles: on 2026-12-13 it reported a line from an earlier session
  near the city front until the ends were pinged at 19:49 and 19:51 UTC. `RaceTrackFilter::plausibleStartLine`
  therefore keeps the line only when both ends are within 1.5 km of the start mark.
- The user can move either end in "Adjust marks..." (the first entry, "Start line"), or place both when there
  was no ping. The placed ends are saved with the route as `startLine` and drawn over the pinged ones; "Reset
  to pinged" drops them.
- The race tracks dialog sets whether the line is shown, its color with transparency, and its width (pixels at
  1080p), saved in `raceTracks.startLine`. The race animation draws the line with the pin as a round end and the
  committee boat as a square, under the boats, and frames it with the course.
