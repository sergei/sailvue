# Auto chapters

One button, "Auto chapters", finds the chapters of the current race: the start, the mark roundings, the finish, the
tacks and gybes, and the surfs. It replaced "Detect maneuvers" and "Detect surfing".

## Where the times come from
- **Gun**: the user's Start chapter if there is one; else our start in the race results; else, going by when we
  crossed the line (the user's line over the pinged one; without a line, when we left the start area): the last
  fleet start in the results before it, the last zero of the race timer before it, or the crossing itself.
- When the video is synced by the gyro, a gun from the results or the timer is moved to the start signal heard in the video
  within 4 s of it (see `feature-video-sync.md`). The user's gun stays, with a note when the signal is elsewhere.
- **The race timer may be a rolling one.** On the YRA race 2 of 2026-12-13 it went through zero every 5 minutes all
  day, so a zero alone says nothing. Without a course it is used only if it has a single zero in the race.
- **Marks**: our closest GPS pass by each course point (`RaceTrackFilter::evaluate`, as the race animation does).
  Without passes the roundings are found by the wind angle (`NavStats`), as before.
- **Finish**: the race results, else our closest GPS pass by the finish. In the results without a finish: we did not
  finish, and there is no chapter.
- **Race results**: `*.csv` in the race info folder with the Jibeset columns `Boat`, `Race-date`, `Start_time` and
  `Elapsed Time` or `Finish Time`. Times of day are in the computer's time zone. Only starts within the race count, as
  a file may have the whole series. Our boat is found by "our boat's name" in Race Tracks.

## The chapters
- Start: 1 min either side of the gun. Mark: 90 s before the pass to 60 s after, named by the mark. Finish: 90 s
  before to 30 s after, of the type FINISH.
- A tack or gybe within 150 m of a mark and 3 min of our pass is the rounding: one chapter, made longer to show the
  turn whole. A mark's GPX position can be 100 m off, and then the closest pass is well before or after the turn: at
  YRA-16 of the YRA race 2 it was 1.5 min early, until the mark was moved.
- Nothing is added before the gun or after the finish (by the middle of the chapter), when they are known. The user's
  own chapters there stay.
- A tack or gybe whose middle is in a start, a rounding or a finish is left out. Surfs may overlap anything.
- A chapter it makes is flagged `auto` in the project. Renaming, retyping, moving it or writing notes on it clears the
  flag. The next run replaces the flagged ones and leaves the others, and adds nothing where the user has a chapter
  for it. One found again unchanged stays the same chapter. A deleted one comes back.
- The surf settings are in Options > Surfing.

## The export
- The mark rounding chapters are the only roundings: the GPS passes no longer make cuts or markers of their own. The
  export warns about a mark we passed without a chapter.
- The finish time in the race facts is the Finish chapter's "Finish at", else the GPS one.

## Old projects
- Their chapters have no flag, so they count as the user's.
- The finish was the last chapter named "Finish", of any type. On load it gets the type FINISH and its time is
  unknown (gun index 0), as its old one was the middle of the final tack. Drag the marker in the timeline to set it.

## Done
- 2026-12-23: all of the above. Tests: `test_auto_chapters.cpp`, `test_premiere_cut.cpp`, `test_project.cpp`.
