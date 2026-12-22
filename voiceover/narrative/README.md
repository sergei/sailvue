# Narrative

AI-written Pirate Joe and Shirley narration of a race, as an `.srt` for the Premiere first cut.
Design: `design/feature-create-narrative.md`.

## Set up once

```bash
cd voiceover/narrative
python3 -m venv .venv && .venv/bin/pip install anthropic numpy
ant auth login        # or set ANTHROPIC_API_KEY
```

Needs `ffprobe`, and `wgrib2` at `~/bin/wgrib/wgrib2` for HRRR.

## The style examples

`style-examples.txt` holds the past narrations with both Joe and Shirley that show Claude the style, one per race.
It is plain text: edit it by hand, or add a narration under its own `=== Narration N ===` line, with a
`[mm:ss.s] Joe: ...` or `[mm:ss.s] Shirley: ...` line for each cue. All of it goes into the prompt.

The `.srt` and YouTube `.sbv` files it was made from are in `~/SailingVideos/NARRATIVE-CORPUS/srt/`, not in git.

## The guidelines

`guidelines.md` says how Joe and Shirley should be: characters, how they talk together, what to avoid. It goes into
every prompt and wins over the examples where they differ. Keep it to about a page; when you correct the same thing
in two narrations, add a line. If an example contradicts it, fix the example too.

## A race

1. In sailvue, Export to Adobe Premiere Pro: besides the manifest it writes `<take>.sailvue-race-facts.json`.
2. Put the NOR, SI and results in the race info folder chosen in sailvue (File > Project settings, before the
   export; without one, `<race>/20-DATA/30-RACE-INFO/`), as the organizer published them: PDF, CSV
   (jibeset.net or any other), a web page saved as HTML, or text. A results file may hold the whole series.
   `race_info.py` (run by make_narrative.py) has Claude pick this race by its date and fill in
   `<race>/60-VOICEOVER/<take>-AI/race-info.json`: our fleet, our result, the fleet's results, the other fleets.
   Check it; when no results were published, fill in what you know by hand. It is read back on the next run
   (`--refresh-race-info` reads the documents again). `--boat` / `--sail` if the results name us differently.
3. Optional: write `<race>/20-DATA/narrative-notes.md`, in any form: what the instruments can't know (what broke,
   who did what, a joke to make) and what to leave out. It is taken as fact, over the other material.
4. `.venv/bin/python make_narrative.py <race>/00-PROJECTS/<take>.sailvue-premiere.json --intro-sec <template intro>`
   (`--dry-run` writes the prompt only). It fetches the HRRR forecast (`weather.py`), reads the Tidetech
   currents from `~/currents` (`grib1.py`), and writes `<race>/60-VOICEOVER/<take>-AI/<take>-narrative.srt`.
5. `../elevenlabs/make_voiceover.py --srt-name <that srt> --output-dir <its folder>`, then "Insert Voiceover".

Tests: `.venv/bin/python -m unittest test_narrative`.
