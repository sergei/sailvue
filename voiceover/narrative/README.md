# Narrative

AI-written Pirate Joe and Shirley narration of a race, as an `.srt` for the Premiere first cut.
Design: `design/feature-create-narrative.md`.

## Set up once

```bash
cd voiceover/narrative
python3 -m venv .venv && .venv/bin/pip install anthropic numpy
ant auth login        # or set ANTHROPIC_API_KEY
```

Needs `aws` (profile `sailvue`) for the corpus, `ffprobe`, and `wgrib2` at `~/bin/wgrib/wgrib2` for HRRR.

## The style corpus

The past narrations are in S3 Deep Archive. `fetch_corpus.py restore` asks for them back (Bulk, within 48 h),
`download` copies what is local and what is restored (run it again later), `normalize` writes
`~/SailingVideos/NARRATIVE-CORPUS/corpus.jsonl` and `files.json`. It also reads captions downloaded from YouTube
(`.sbv`) put anywhere under `NARRATIVE-CORPUS/srt/`, e.g. `srt/FROM-YOTUBE/`. Narrations with both Joe and Shirley are the
style examples, only the newest of each race (a race is the folder above `60-VOICEOVER` / `90-EXPORTS`, or
the file itself for YouTube captions), since the older ones are earlier cuts of the same narration.

## A race

1. In sailvue, Export to Adobe Premiere Pro: besides the manifest it writes `<take>.sailvue-race-facts.json`.
2. Put the NOR, SI and results in `<race>/20-DATA/30-RACE-INFO/`, as the organizer published them: PDF, CSV
   (jibeset.net or any other), a web page saved as HTML, or text. A results file may hold the whole series.
   `race_info.py` (run by make_narrative.py) has Claude pick this race by its date and fill in
   `<race>/60-VOICEOVER/<take>-AI/race-info.json`: our fleet, our result, the fleet's results, the other fleets.
   Check it; when no results were published, fill in what you know by hand. It is read back on the next run
   (`--refresh-race-info` reads the documents again). `--boat` / `--sail` if the results name us differently.
3. `.venv/bin/python make_narrative.py <race>/00-PROJECTS/<take>.sailvue-premiere.json --intro-sec <template intro>`
   (`--dry-run` writes the prompt only). It fetches the HRRR forecast (`weather.py`), reads the Tidetech
   currents from `~/currents` (`grib1.py`), and writes `<race>/60-VOICEOVER/<take>-AI/<take>-narrative.srt`.
4. `../elevenlabs/make_voiceover.py --srt-name <that srt> --output-dir <its folder>`, then "Insert Voiceover".

Tests: `.venv/bin/python -m unittest test_narrative`.
