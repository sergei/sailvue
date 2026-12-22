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

### Currents animation
The chart should have an overlay showing tidal currents. The currents should be shown as moving particles.
The source of these currents should be the GRIB files downloaded from https://tidetechmarinedata.com/
The grib file can be downloaded using the request like that:
```
https://api.tidetech.org/v1/dataset/san-francisco-currents/data/?api_key=${API_KEY}" 
```
The API key is located in keys/tidetech-key.txt (gitigonred)

### Integration with Adobe Premiere Pro
The sailvue panel must not insert the race clip in its entirety.
Instead, it should insert the race clips segments into the timeline.
The edit points are the mark roundings. The panel should create the edit points in the Insa360 clips and overlay around mark roundings 
(2 minutes before and two minutes after). 
Then inset the time intervals from race.mov corresponding to sailing between these marks  

Changed by [feature-map-track.md](feature-map-track.md): each map now follows the live coverage it shows, as a
recap, on its own `maps` track, and the cuts are at the start of events and the start and end of roundings.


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

### Currents animation (race and route clips)

**The data** (`movie/CurrentSource`, `navcomputer/CurrentField`)
- The key in `keys/tidetech-key.txt` works only with Tidetech's v1 API. v2 takes a date range and an area but needs
  a key and a secret, and the site doesn't give out a secret. v1 returns only the latest forecast of a model: one
  GRIB1 file of about 100 MB, from 00:00 UTC today for 5 days in 30 min steps (u and v current in m/s, 0.001°
  grid, land masked by the bitmap). It needs `file_format=grb` and has no date or area choice. A past race can't be
  fetched, so every download is kept: its messages are split by UTC day into
  `.../Caches/.../currents/<dataset>/<YYYY-MM-DD>.grb`, and a newer download replaces the days it covers.
  **Download the currents on race day** (or up to four days before).
- Past races: the forecast archive folder (default `~/currents`, "Forecast archive" in the dialog, QSettings
  `currentsArchiveDir`) holds whole daily forecasts downloaded earlier, named `<dataset>-YYYY-MM-DD-HH.grb` by the
  day they were issued. They are read in place, not copied: a clip takes the newest forecast issued on or before
  its day that covers it, and only that window's steps are decoded. The YRA mid-winter race 2 (2026-12-13) takes
  `san-francisco-currents-2026-12-12-11.grb`. A file cut off by an interrupted download gives the messages before
  the cut. Without a key or a dataset list (offline) the model is the one named in the archive files.
- Order: the day cache, then the archive, then a download when the clip falls in today's forecast.
- The model is the finest of the "Currents" datasets in `/v1/metadata/` (list cached for a week) whose extent
  contains the course (`san-francisco-currents` for the bay).
- A small GRIB1 decoder of our own (regular lat/lon grid, simple packing, bitmap), so there is no library to
  bundle. `CurrentField` keeps only the clip's area and steps, and interpolates bilinearly in space and linearly in
  time. A cell with a land corner gives no current, and so does a time more than an hour outside the steps.
- When the cache doesn't cover the clip, rendering or previewing downloads the forecast first. That happens only if
  the clip falls in today's forecast, the key is set, and the last download is over 3 hours old. Otherwise the
  dialog says why there are no currents.
- The API key is an app setting (QSettings `tidetechApiKey`, else `SAILVUE_TIDETECH_KEY`), set in the dialog.

**The particles** (`movie/CurrentParticles`, shared through `movie/MapAnimation`)
- 1400 particles at 1080p (times the density) live on the map, drift with the current, and fade in and out over
  1.5–4 s with a 10-frame trail. Each one is as opaque as the current is strong (full from 0.7 m/s), so slack
  water is faint. They are drawn over the imagery, under the course and the boats.
- Their speed on screen is the current's speed times 70 px/s per m/s at 1080p (times the speed setting). It doesn't
  follow the clip's time compression or the zoom: true drift would be a blur in a compressed race and still in a
  wide view.
- Frames are simulated in order from a fixed seed, so a preview of any frame and the render match.
- "Currents: Tidetech" is added to the credit.
- "Tidal currents" in the race tracks dialog: show (on by default, also in projects saved before the currents), color with transparency, density, speed,
  API key, "Download forecast". Saved as `raceTracks.currents`, and old projects open without it. The race clip
  uses the race time of each frame.

**Tests** (`test_currents.cpp`, plus `DrawsCurrents` in the race and route tests)
- `test/data/currents/san-francisco-currents.grb`: the first 2 hours (4 steps) of a real forecast, full grid.
  `SAILVUE_FETCH_CURRENTS=1` fetches it again through the whole download path (needs `keys/tidetech-key.txt`).
- Decoding, interpolation, land, cutting to an area, the day cache, the archive (newest forecast before the
  clip, truncated files), style JSON, particle determinism. `CurrentsFromTheArchive` renders the real race with
  its own currents from `~/currents` when it is on the machine (`archive_currents_frame_*.png`), skipped otherwise. The race
  and route frames lay the fixture's day over the race and go to `test/overlays_race` and `test/overlays_route`
  (`currents_frame_*.png`).

### Rendering speed (race and route clips)

A 5-minute race clip at 1080p (9000 frames) with currents took about 8 minutes (release build) to 11 minutes (debug); it now takes 15 to 30 seconds. Measured on the race fixture, per frame: 54 ms → 2 ms release, 76 ms → 3 ms debug. Encoding was never the cost (under 1 ms a frame).

- `MapAnimation::render` draws frames ahead on all cores and encodes them in order. The frames run on Qt's own painting pool (`QThreadPoolPrivate::qtGuiInstance()`, private API, hence `Qt::CorePrivate`): QPainter on any other thread hands its large fills to that pool and waits, so frames on threads of our own queued behind each other and got slower than one thread.
- The particles are simulated in order (`CurrentParticles::prepare`, a batch ahead) and drawn in any order. They are blended straight into the frame's pixels as anti-aliased round-ended lines: QPainter takes a global lock for every line it fills, and a frame has about 12,000 of them. Other images (another format, a transform or a clip on the painter) still get QPainter lines.
- Frames are `Format_ARGB32_Premultiplied` (Qt's fast path; opaque, so the same bytes as the straight ARGB32 the encoder reads), the styled map is `RGB32`, and the overview map with its vignette is drawn once and copied into each race frame.
- The route clip worked out each leg's magnetic bearing every frame, and the WMM model reads its coefficient file on every call: now once per leg in the constructor.

### Integration with Adobe Premiere Pro

- Decided after trying the ±2 min cut in Premiere: the race animation goes in **leg by leg**, and each leg is seen twice, animated and then live. No race after the gun is left out.
- The export writes the cut as `cut` in the manifest, version 2 (`adobe_premiere/PremiereCut`); the panel's `buildRaceCut` places the pieces. See `feature-export-to-adobe-premiere-project.md` for the format.
- **Cuts in the camera footage:** at the end of the START chapter (at the gun without one), and at the end of each mark rounding. No camera footage is dropped: every camera clip, its overlay and its pilot clip go in whole and in time order, in pieces between the cuts.
- **Roundings** end at the end of the user's MARK_ROUNDING chapter, else 2 min after our GPS pass by the mark (`BoatRaceResult::markUtcMs`: our closest pass by each course point between the start and the finish, the marks as the user moved them). A rounding chapter replaces a pass only when the pass is during it, give or take 2 min; every other rounding chapter and every other pass is a rounding of its own.
- **Events:** a chapter of the type EVENT ("Event" in the race tree), added for this: something that happened on board, like a sail change, that is neither a maneuver nor a mark. It ends a leg at its end and never stands for a mark. In the MW-13 race the code 0 was deployed on the way to YRA-6 and dropped after YRA-16, two events: start → Deploy code 0 → YRA-6 → YRA-16 → Drop code 0 → finish, five legs. EVENT is the last value of `ChapterTypes`, so the types saved in projects keep their numbers.
- **Race legs:** from the gun to the first rounding, from there to the next, …, and from the last rounding to the end of `race.mov`. Each goes in at the cut where its camera footage begins: the first one at the end of the start. A cut in a gap between clips puts its leg before the next clip. The part of `race.mov` before the gun is left out.
- **GPS roundings marked like chapters:** a rounding only the GPS saw (no rounding chapter during it) gets a chapter marker on the overlay and pilot clips, as a MARK_ROUNDING chapter would: named by the mark (`YRA-6`), from 2 min before the pass to 2 min after it (where its leg ends), split `(n/N)` across clips (`PremiereCut::gpsRoundings`, `PremiereManifest::addMarker`).
- **Markers:** each leg of `race.mov` gets a clip marker over its span, `> ` and where the leg begins: `> Start` (the start chapter's name), then the chapter's name or the mark's (`> Deploy code 0`, `> YRA-6`, …). Leg ends a moment apart are one, named `A + B`.
- Race time maps to `race.mov` seconds with `RaceAnimationMaker::clipSecAt`, the inverse of `utcAt`, from the current race tracks settings: delete `race.mov` after changing them, so it is rendered again and matches.
- Without race tracks (no `race.mov`) the manifest has no `cut` and the first cut is as before: the whole camera clips. Without roundings there is one leg, from the gun to the end.
- Tests: `test_premiere_cut.cpp` (rounding ends from chapters and passes, legs animated then live with the race whole from the gun, a cut in a gap, the camera offset, roundings outside the race, the manifest JSON); `RaceAnimationTest.ClipSecondsOfRaceTime`; `RaceTrackFilterTest.MarkPassesOfOurBoat`. The panel built the first ±2 min cut of take12 in Premiere 26.5.4; after a "Refresh panel", as the script context was stale.
