# Narrative

AI-written Pirate Joe and Shirley narration of a race, as an `.srt` for the Premiere first cut.
Design: `design/feature-create-narrative.md`.

## Set up once

One Python environment serves this folder and `../elevenlabs`:

```bash
cd voiceover
python3.13 -m venv .venv && .venv/bin/pip install -r requirements.txt
ant auth login        # or set ANTHROPIC_API_KEY
```

The ElevenLabs key goes in sailvue (Tools > Options > Narration), in `ELEVENLABS_API_KEY`, or in
`elevenlabs/elevenlabs-key.txt`. **Check** in the same options tab (`check_setup.py`) says what is missing, free of charge.

Needs `ffmpeg` and `ffprobe`, and `wgrib2` at `~/bin/wgrib/wgrib2` for HRRR.

## The style examples

`style-examples.txt` holds the past narrations with both Joe and Shirley that show Claude the style, one per race.
It is plain text: edit it by hand, or add a narration under its own `=== Narration N ===` line, with a
`[mm:ss.s] Joe: ...` or `[mm:ss.s] Shirley: ...` line for each cue. All of it goes into the prompt.

The `.srt` and YouTube `.sbv` files it was made from are in `~/SailingVideos/NARRATIVE-CORPUS/srt/`, not in git.

## The guidelines

`guidelines.md` says how Joe and Shirley should be: characters, how they talk together, what to avoid. It goes into
every prompt and wins over the examples where they differ. Keep it to about a page; when you correct the same thing
in two narrations, add a line. If an example contradicts it, fix the example too.

## A race, in sailvue

1. While editing, write notes for the narration: select a chapter for its own, or the race for before the start and
   after the finish. They are taken as fact, and are saved in the project.
2. Put the NOR, SI and results in the race info folder (below).
3. In File > Make video..., step **Narration**: set the intro length, add notes on the whole race, and click Write
   narration (paid: Claude). It is written for the first cut as it would be exported now.
4. In the next step, **Voices**: correct or delete lines in the list, tick **Join** on a reply that should follow the line
   before with no pause, then Make voices (paid: ElevenLabs, only for new and edited lines).
5. In the next step, **Premiere export**: Build First Cut in SailvuePanel then places the voices and the captions. For a
   Premiere project you already have, select the `60-VOICEOVER` bin, Insert Voiceover, and choose
   `<project>-narrative_adjusted.srt`.

The narration and its MP3s are in `<race>/60-VOICEOVER/<project>/`.

In the `.srt`, a joined line has a `+` before its speaker: `[+Joe]: Hello Shirley.` It costs no new voice, and is kept in
`_adjusted.srt`. You can add it by hand to any narration and make its voices again.

Writing again keeps the old `.srt` in `previous/`. If some lines get no voice, make the voices again: the ones made
are kept.

## The same from the command line

1. In sailvue, do the Premiere export (File > Make video...): besides the manifest it writes `<take>.sailvue-race-facts.json`.
   (Write narration makes both too, in `<race>/60-VOICEOVER/<project>/`.)
2. Put the NOR, SI and results in the race info folder chosen in sailvue (File > Project settings, before the
   export; without one, `<race>/20-DATA/30-RACE-INFO/`), as the organizer published them: PDF, CSV
   (jibeset.net or any other), a web page saved as HTML, or text. A results file may hold the whole series.
   `race_info.py` (run by make_narrative.py) has Claude pick this race by its date and fill in
   `<race>/60-VOICEOVER/<take>-AI/race-info.json`: our fleet, our result, the fleet's results, the other fleets.
   Check it; when no results were published, fill in what you know by hand. It is read back on the next run
   (`--refresh-race-info` reads the documents again). `--boat` / `--sail` if the results name us differently.
3. Optional: write `<race>/20-DATA/narrative-notes.md`, in any form: what the instruments can't know (what broke,
   who did what, a joke to make) and what to leave out. It is taken as fact, over the other material.
4. `../.venv/bin/python make_narrative.py <race>/00-PROJECTS/<take>.sailvue-premiere.json --intro-sec <template intro>`
   (`--dry-run` writes the prompt only). It fetches the HRRR forecast (`weather.py`), reads the Tidetech
   currents from `~/currents` (`grib1.py`), and writes `<race>/60-VOICEOVER/<take>-AI/<take>-narrative.srt`.
5. `../.venv/bin/python ../elevenlabs/make_voiceover.py --srt-name <that srt> --output-dir <its folder>`, then "Insert Voiceover".

Tests: `../.venv/bin/python -m unittest test_narrative` here, `test_voiceover` in `../elevenlabs`.
