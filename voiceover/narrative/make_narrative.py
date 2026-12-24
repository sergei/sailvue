"""Write the Pirate Joe and Shirley narration of a race as an .srt for the first cut, with Claude.

Inputs, all found from the manifest sailvue wrote: the plan of the cut, made as the narration is written, or the one
beside a Premiere project (an export):
  <take>.sailvue-premiere.json     the first cut: route clip, camera pieces, race animation legs
  <take>.sailvue-race-facts.json   what happened: legs, chapters, fleet, our wind every minute
  <race>/20-DATA/30-RACE-INFO/     NOR, SI and results in any format (race_info.py reads them into
                                   race-info.json: our fleet and results, to check or fill in by hand)
  HRRR forecast (weather.py), Tidetech currents from the forecast archive (~/currents)
  style-examples.txt: past narrations with both Joe and Shirley
  guidelines.md: how Joe and Shirley should be, written by hand; wins over the examples
  <race>/20-DATA/narrative-notes.md   optional: what to say or leave out in this race, written by hand
  crewNotes in the race facts      optional: the notes on chapters, before the start and after the finish, from sailvue

    python3 make_narrative.py MANIFEST [--intro-sec 12.5] [--out FILE.srt] [--dry-run]

sailvue runs it too (File > Make video, Narration), before the export, with --progress-json. An .srt that is already there is kept in previous/.

--dry-run writes the prompt beside the output and calls nothing. Credentials: `ant auth login`, or
ANTHROPIC_API_KEY. Then make the MP3s with ../elevenlabs/make_voiceover.py. The export of sailvue has them placed
in the first cut; the panel's "Insert Voiceover" places them in a project that is already built.
"""
import argparse
import datetime as dt
import json
import math
import os
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent)]
import grib1  # noqa: E402
import race_info  # noqa: E402
import script_progress  # noqa: E402
import weather  # noqa: E402

EXAMPLES = HERE / 'style-examples.txt'
GUIDELINES = HERE / 'guidelines.md'
CURRENTS_ARCHIVE = Path.home() / 'currents'
MODEL = 'claude-opus-5-5'
WORDS_PER_SEC = 2.5      # ElevenLabs voices speak at about 150 words a minute
SPEAKERS = ['Joe', 'Shirley']


# ---- Inputs ---------------------------------------------------------------------------------------------

def utc(s):
    return dt.datetime.fromisoformat(s.replace('Z', '+00:00')).astimezone(dt.timezone.utc)


def iso(t):
    return t.astimezone(dt.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')


def race_info_dir(facts, root, chosen=None):
    """The folder with NOR, SI and results: --race-info, else the one chosen in the sailvue project, else the
    usual place."""
    return Path(chosen or facts.get('raceInfoFolder') or root / '20-DATA' / '30-RACE-INFO')


def facts_path(manifest_path):
    return Path(str(manifest_path).replace('.sailvue-premiere.json', '.sailvue-race-facts.json'))


def race_root(manifest):
    """The race folder: the one above 80-SAILVUE in the produce folder."""
    p = Path(manifest['produceFolder'])
    for parent in [p, *p.parents]:
        if parent.name == '80-SAILVUE':
            return parent.parent
    return p.parent


def duration_sec(path):
    out = subprocess.run(['ffprobe', '-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', path],
                         capture_output=True, text=True)
    try:
        return float(out.stdout.strip())
    except ValueError:
        return None


# ---- The first cut's timeline ---------------------------------------------------------------------------

def timeline(manifest, facts, intro_sec):
    """Pieces of 01-FIRST-CUT in order, as the panel builds it: [{start, end, kind, label, utcFrom, utcTo}].

    Sequence seconds from 0. Camera pieces carry the instrument UTC they show; race animation legs the race time
    they compress; the route clip shows the course before the race.
    """
    offset = facts.get('cameraUtcOffsetMs', 0) / 1000
    legs = facts.get('legs', [])
    pieces, t = [], intro_sec
    if intro_sec > 0:
        pieces.append({'start': 0, 'end': intro_sec, 'kind': 'intro', 'label': 'Channel intro (template)'})
    # routeSec, raceSec: the clip is still to be made, or made again, with that length
    if manifest.get('route'):
        d = manifest.get('routeSec') or duration_sec(manifest['route']) or 15
        pieces.append({'start': t, 'end': t + d, 'kind': 'route',
                       'label': 'Route animation: the course on the satellite map',
                       'narration': 'Course review: introduce the race, the course and the forecast'})
        t += d

    def camera(c, in_ms, out_ms):
        clip = manifest['clips'][c]
        start_utc = clip['startUtcMs'] / 1000 + offset
        return {'kind': 'camera', 'label': f'Onboard 360 camera, clip {c + 1}',
                'utcFrom': iso(dt.datetime.fromtimestamp(start_utc + in_ms / 1000, dt.timezone.utc)),
                'utcTo': iso(dt.datetime.fromtimestamp(start_utc + out_ms / 1000, dt.timezone.utc))}

    if manifest.get('cut') and manifest.get('race'):
        leg = 0
        for piece in manifest['cut']:
            if 'race' in piece and piece['race'].get('role'):
                # The cut with roles: maps as recaps after the live coverage they show (feature-map-track.md)
                r = piece['race']
                p = map_piece(r, facts)
                d = r['outSec'] - r['inSec']
            elif 'race' in piece:
                r = piece['race']
                p = {'kind': 'race-animation', 'label': f"Race animation, leg {r.get('marker', '').strip('> ').strip()}"}
                if leg < len(legs):
                    p['utcFrom'], p['utcTo'] = legs[leg]['fromUtc'], legs[leg]['toUtc']
                    p['label'] = f"Race animation of the fleet, {legs[leg]['from']} to {legs[leg]['to']}"
                leg += 1
                d = r['outSec'] - r['inSec']
            else:
                cam = piece['camera']
                p = camera(cam['clip'], cam['inMs'], cam['outMs'])
                if cam.get('role'):
                    p['role'] = cam['role']
                    p['narration'] = LIVE_NARRATION.get(cam['role'], LIVE_NARRATION['live']).format(
                        frm=cam.get('from') or 'the start of the footage', to=cam.get('to') or 'the end')
                d = (cam['outMs'] - cam['inMs']) / 1000
            p['start'], p['end'] = t, t + d
            pieces.append(p)
            t += d
    else:
        if manifest.get('race'):
            d = manifest.get('raceSec') or duration_sec(manifest['race']) or 300
            pieces.append({'start': t, 'end': t + d, 'kind': 'race-animation', 'label': 'Race animation, whole race',
                           'utcFrom': facts['ours'].get('gunUtc'), 'utcTo': facts['ours'].get('finishUtc')})
            t += d
        for c, clip in enumerate(manifest['clips']):
            p = camera(c, 0, clip['durationMs'])
            p['start'], p['end'] = t, t + clip['durationMs'] / 1000
            pieces.append(p)
            t = p['end']
    for p in pieces:
        p['start'], p['end'] = round(p['start'], 1), round(p['end'], 1)
    return pieces


# What the narration does on each live piece of the cut with roles, by its role
LIVE_NARRATION = {
    'prestart': 'Live: the prestart, up to the narrators',
    'live': 'Live, from {frm} to {to}: narrate what happens, up to the narrators',
    'rounding': 'Live: the rounding of {frm}. Narrate it, and give the standings at the mark (standingsAtMarks)',
    'finish': 'Live: the approach and the finish',
    'after': 'Live: after the finish',
}


def map_piece(r, facts):
    """A map of the cut with roles: a recap of the live piece before it, or the final map."""
    to_utc = r.get('toUtcMs')
    if to_utc is None:   # The final map runs to the end of the race animation: the finish, or the end of the race
        ours = facts.get('ours', {})
        legs = facts.get('legs', [])
        end = ours.get('finishUtc') or (legs[-1]['toUtc'] if legs else None)
    else:
        end = iso(dt.datetime.fromtimestamp(to_utc / 1000, dt.timezone.utc))
    p = {'kind': 'race-animation', 'role': r['role'],
         'utcFrom': iso(dt.datetime.fromtimestamp(r['fromUtcMs'] / 1000, dt.timezone.utc))}
    if end:
        p['utcTo'] = end
    if r['role'] == 'final':
        p['label'] = f"Final map of the fleet, {r.get('from')} to the finish"
        p['narration'] = 'The final map: up to the narrators (the results, how the race went)'
    else:
        p['label'] = f"Map of the fleet, {r.get('from')} to {r.get('to')}"
        p['narration'] = (f"Recap of {r.get('from')} to {r.get('to')}, just seen live: how the fleet sailed it; "
                          f"then set up {r.get('to')}, which comes next")
    return p


def seq_time(pieces, when, kinds=('camera',)):
    """Sequence second where the camera shows instrument time `when`, or None."""
    for p in pieces:
        if p['kind'] in kinds and 'utcFrom' in p and utc(p['utcFrom']) <= when <= utc(p['utcTo']):
            span = (utc(p['utcTo']) - utc(p['utcFrom'])).total_seconds()
            f = (when - utc(p['utcFrom'])).total_seconds() / span if span > 0 else 0
            return round(p['start'] + f * (p['end'] - p['start']), 1)
    return None


def events_on_timeline(facts, pieces):
    """Chapters and leg ends placed where they show in the first cut."""
    out = []
    for c in facts.get('chapters', []):
        s = seq_time(pieces, utc(c['atUtc']))
        if s is not None:
            out.append({'seqSec': s, 'utc': c['atUtc'], 'what': c.get('maneuver') or c['type'], 'name': c['name'],
                        'before': c.get('before'), 'after': c.get('after')})
    for leg in facts.get('legs', []):
        s = seq_time(pieces, utc(leg['toUtc']))
        if s is not None:
            out.append({'seqSec': s, 'utc': leg['toUtc'], 'what': 'leg end', 'name': leg['to']})
    return sorted(out, key=lambda e: e['seqSec'])


def notes_on_timeline(facts, pieces):
    """(the crew's notes from sailvue with where the video shows their moment, the names of the chapters with a note
    that the video doesn't show)."""
    crew = facts.get('crewNotes', {})
    ours = facts.get('ours', {})
    first = next((p['end'] for p in pieces if p['kind'] == 'intro'), 0)
    last = pieces[-1]['end'] if pieces else 0
    placed, unseen = [], []

    def shown(when):
        return seq_time(pieces, utc(when)) if when else None

    if crew.get('beforeStart'):
        gun = shown(ours.get('gunUtc'))
        camera = next((p['start'] for p in pieces if p['kind'] == 'camera'), first)
        where = (f'{camera:.0f}-{gun:.0f} s, the footage before the gun' if gun is not None and gun > camera
                 else 'before the start, or in the opening')
        placed.append({'about': 'Before the start', 'where': where, 'note': crew['beforeStart']})
    for c in crew.get('chapters', []):
        s = next((t for t in map(shown, (c.get('atUtc'), c.get('startUtc'), c.get('endUtc'))) if t is not None), None)
        if s is not None:
            where = f'at {s} s, on the onboard camera'
        else:
            s = seq_time(pieces, utc(c['atUtc']), kinds=('race-animation',))
            where = (f'at {s} s, on the race animation' if s is not None
                     else 'not shown in the video: use it only where it fits what is on screen')
            if s is None:
                unseen.append(c['name'])
        placed.append({'about': f"Chapter \"{c['name']}\"", 'utc': c['atUtc'], 'where': where, 'note': c['note']})
    if crew.get('afterFinish'):
        finish = shown(ours.get('finishUtc'))
        where = (f'{finish:.0f}-{last:.0f} s, from the finish to the end' if finish is not None
                 else 'after the finish, or in the closing')
        placed.append({'about': 'After the finish', 'where': where, 'note': crew['afterFinish']})
    return placed, unseen


# ---- Currents -------------------------------------------------------------------------------------------

def currents(facts, archive=CURRENTS_ARCHIVE):
    """Tidal current at the start and along each leg, from the newest archived forecast issued on or before the
    race day; [] when there is none."""
    pts = {p['name']: p for p in facts.get('course', {}).get('points', [])}
    legs = facts.get('legs', [])
    if not legs or not pts or not archive.is_dir():
        return [], None
    gun = utc(facts['ours'].get('gunUtc') or facts['raceStartUtc'])
    files = []
    for f in archive.glob('*.grb'):
        m = re.match(r'^(.+)-(\d{4}-\d{2}-\d{2})(-\d{2})?\.grb$', f.name)
        if m and dt.date.fromisoformat(m.group(2)) <= gun.date():
            files.append((m.group(2), f))
    for _, f in sorted(files, reverse=True)[:5]:
        buf = f.read_bytes()
        lats = [p['lat'] for p in pts.values()] + [w['lat'] for w in facts.get('windLog', []) if 'lat' in w]
        lons = [p['lon'] for p in pts.values()] + [w['lon'] for w in facts.get('windLog', []) if 'lat' in w]
        try:
            field = grib1.Field(buf, area=(min(lats) - 0.02, max(lats) + 0.02, min(lons) - 0.02, max(lons) + 0.02),
                                t_from=gun - dt.timedelta(hours=1), t_to=utc(legs[-1]['toUtc']) + dt.timedelta(hours=1))
        except (ValueError, KeyError):
            continue
        log = [w for w in facts.get('windLog', []) if 'lat' in w]

        def where(t, fallback):
            """Our position at t from the wind log (within 5 min), else the mark."""
            near = min(log, key=lambda w: abs((utc(w['utc']) - t).total_seconds()), default=None)
            if near and abs((utc(near['utc']) - t).total_seconds()) <= 300:
                return near['lat'], near['lon']
            return (fallback['lat'], fallback['lon']) if fallback else None

        names = list(pts.values())
        out = []
        for leg in legs:
            a = names[0] if leg['from'] == 'Start' else pts.get(leg['from'])
            b = names[-1] if leg['to'] in ('Finish', 'End') else pts.get(leg['to'])
            t0, t1 = utc(leg['fromUtc']), utc(leg['toUtc'])
            samples = []
            for k in range(3):   # Start, middle and end of the leg, where we were then
                t = t0 + (t1 - t0) * (k / 2)
                mark = a if k == 0 else b if k == 2 else None
                pos = where(t, mark)
                if pos is None and a and b:   # Mid leg without a log: halfway between the marks
                    pos = ((a['lat'] + b['lat']) / 2, (a['lon'] + b['lon']) / 2)
                if pos is None:
                    continue
                u, v = field.at(pos[0], pos[1], t)
                if not math.isnan(u):
                    kn, setdeg = grib1.speed_set(u, v)
                    samples.append({'where': ['leg start', 'mid leg', 'leg end'][k], 'kn': round(kn, 2),
                                    'setTrueDeg': round(setdeg)})
            out.append({'leg': f"{leg['from']} to {leg['to']}", 'samples': samples})
        return out, f.name
    return [], None


# ---- Style examples and race documents --------------------------------------------------------------------------

def examples(path=EXAMPLES):
    """Past narrations with both Joe and Shirley, one of each race, as plain dialogue with times, longest first."""
    return [t.strip() for t in re.split(r'^(?==== )', path.read_text(), flags=re.M) if t.strip()]


def hand_written(path):
    """The text of a file written by hand, or '' when there is none."""
    return path.read_text(encoding='utf-8').strip() if path.exists() else ''


# ---- The request ----------------------------------------------------------------------------------------

SYSTEM = """You write the voiceover narration for the sailing videos of the boat Sun Dragon (a SunFast 3300).
The narrators are two fictional characters, Shirley Knot and Pirate Joe: a race commentary duo. Their voices,
humour, sailing knowledge, the way they hand over to each other and how much they talk are in the past
narrations below, written by the people who make the channel. Match that style closely; it is more important
than covering everything. When the channel's guidelines follow the narrations, they come first: where a past
narration does otherwise, follow the guidelines. Neither changes the rules about facts and timing.

Facts come only from the race material in the request: the race facts, the official race information (fleet and
results, taken from the organizer's documents), the weather forecast, the tidal currents, and the crew's notes on
this race when there are any. Never invent a boat, a person, a time, a position, a wind speed or a sail. When the material doesn't say, leave it out or keep it general. Our boat's crew is named in the
results; refer to them as the past narrations refer to the crew."""

INSTRUCTIONS = """Write the narration for this video, 01-FIRST-CUT, whose timeline is below. It is the unedited first cut
({length}): the voiceover goes on it as it is, and then the editor cuts the footage down to the length of the
past narrations and edits the narration along with it, keeping the lines of the moments that stay.

How the video goes: {timeline_summary}

Timing rules:
- Times are seconds from the start of the sequence. Each cue has a start and an end; a voice speaks about
  {wps} words a second, so a cue's text must fit: words <= {wps} x (end - start).
- Cues must not overlap, and leave at least 0.5 s between them, unless joined. Nothing before {first_sec} s (the channel intro)
  or after {last_sec} s.
- A cue with "joined": true is spoken right as the cue before it ends, with no pause, whatever its start says: use it
  for an answer, an interruption or a quick reaction to the line before, so that Joe and Shirley sound as if they talk
  to each other. Not for a new subject, nor for a line that must wait for something on screen, nor for the first cue
  of a piece of the timeline.
- Speak about what is on screen at that moment (see the timeline): the route animation is the moment to introduce
  the race, the course and the forecast; the race animation legs to tell how the fleet sailed that leg; the onboard
  footage to talk about what we were doing, the maneuvers at the times listed, and the conditions. When a piece
  of the timeline has a "narration", do what it says there: a map comes after the live coverage of the same
  stretch of the race, as its recap, and sets up the moment that comes next.
- So write for the cut that will be made: talk at the moments worth keeping (the route animation, the minutes
  before the start and the gun, each race animation leg, maneuvers, mark roundings, sail changes, the finish,
  changes in the wind) and leave the long stretches between them quiet. Don't spread lines evenly over the hours.
- Each line, or short exchange between Joe and Shirley, must stand on its own next to the footage it talks
  about, because the footage between moments will be cut out: no "as we just saw ten minutes ago", no thread
  that runs across a long gap. The opening and the closing may refer to the whole race.
- Never let a cue run across the boundary between two pieces of the timeline: those are edit points.
- Weather: tell the forecast before the race (HRRR, issued {hrrr_run}), and later compare it with the wind we
  really had, where they differed.
- Fleet and results, from officialRaceInfo: {fleet_line} {result_line} The race animation
  positions (aisPosition) are by AIS finish time, not corrected for handicap: never call them places. In the race
  animation, aisBoatsByFleet tells which boats on screen are in our fleet; when it gives a resultsName, that
  is the same boat under its entry name: call it by that name.
- Every cue is spoken by Joe or Shirley. Open as the past narrations do, and close the video.
"""

SCHEMA = {
    'type': 'object',
    'properties': {
        'cues': {
            'type': 'array',
            'items': {
                'type': 'object',
                'properties': {
                    'start_sec': {'type': 'number'},
                    'end_sec': {'type': 'number'},
                    'speaker': {'type': 'string', 'enum': SPEAKERS},
                    'joined': {'type': 'boolean'},
                    'text': {'type': 'string'},
                },
                'required': ['start_sec', 'end_sec', 'speaker', 'joined', 'text'],
                'additionalProperties': False,
            },
        },
    },
    'required': ['cues'],
    'additionalProperties': False,
}


def result_lines(info, boat):
    f, r = info['ourFleet'], info['ourResult']
    if f['name']:
        boats = f"{f['boatsEntered']} boats" if f['boatsEntered'] else 'the number of boats is not known'
        fleet_line = (f"Joe and Shirley must say that {boat} raced in the {f['name']} fleet ({f['description']}; "
                      f"{boats}), by that published name, early on, when the race is introduced.")
    else:
        fleet_line = f"Which fleet {boat} raced in is not known: name no fleet."

    if info.get('resultsFound') and r['place']:
        result_line = (f"Say how {boat} did: place {r['place']} in the fleet, elapsed {r['elapsedTime'] or '?'}, "
                       f"corrected {r['correctedTime'] or '?'}, and who won the fleet; near the end of the video, "
                       f"as the finish shows.")
    else:
        result_line = ('The results are not known: do not give a place or a winner; you may say the results '
                       'were not out yet.')
    return fleet_line, result_line


def build_request(manifest, facts, pieces, wx, cur, cur_file, info, boat, ex, guidelines='', notes=''):
    first_sec = next((p['end'] for p in pieces if p['kind'] == 'intro'), 0)
    last_sec = pieces[-1]['end'] if pieces else 0
    summary = '; '.join(f"{p['start']:.0f}-{p['end']:.0f} s {p['label']}" for p in pieces[:6])
    if len(pieces) > 6:
        summary += f'; ... {len(pieces)} pieces in all, see the timeline'
    facts_small = {k: v for k, v in facts.items() if k not in ('windLog', 'raceInfoFolder', 'crewNotes')}
    material = {
        'timeline': pieces,
        'eventsOnTimeline': events_on_timeline(facts, pieces),
        'raceFacts': facts_small,
        'windEvery5Min': facts.get('windLog', [])[::5],
        'forecastVsActual': wx,
        'tidalCurrents': {'source': f'Tidetech forecast {cur_file}' if cur_file else None, 'legs': cur},
        'officialRaceInfo': info,
        'aisBoatsByFleet': race_info.match_ais(info, facts),
    }
    system = [{'type': 'text', 'text': SYSTEM},
              {'type': 'text', 'text': 'Past narrations by the channel:\n\n' + '\n\n'.join(ex),
               'cache_control': {'type': 'ephemeral', 'ttl': '1h'}}]
    if guidelines:   # After the examples, so that editing them leaves the examples cached
        system.append({'type': 'text', 'text': "The channel's guidelines for Joe and Shirley:\n\n" + guidelines})
    fleet_line, result_line = result_lines(info, boat)
    content = []
    content.append({'type': 'text', 'text': 'Race material:\n' + json.dumps(material, indent=1)})
    moments, _ = notes_on_timeline(facts, pieces)
    if notes or moments:
        parts = [notes] if notes else []
        parts += [f"[{m['about']}; {m['where']}]\n{m['note']}" for m in moments]
        notes = '\n\n'.join(parts)
        if moments:
            notes = ('A note that starts with [..] is about one moment of the race, and says where the video shows it: '
                     'use it there.\n\n' + notes)
        content.append({'type': 'text', 'text': (
            "The crew's notes on this race. They were there: take what the notes say as fact, also where the material "
            "above says otherwise, and do what they ask to say or to leave out.\n\n" + notes)})
    content.append({'type': 'text', 'text': INSTRUCTIONS.format(
        length=f'{last_sec / 3600:.1f} hours' if last_sec >= 3600 else f'{last_sec / 60:.0f} minutes',
        timeline_summary=summary, wps=WORDS_PER_SEC, first_sec=first_sec, last_sec=last_sec, boat=boat,
        fleet_line=fleet_line, result_line=result_line,
        hrrr_run=(wx or {}).get('runUtc', 'unknown'))})
    return system, [{'role': 'user', 'content': content}], first_sec, last_sec


def call_claude(system, messages, on_line=lambda n: None):
    """(cues, the assistant turn to append when asking for a revision). on_line(n) is called as line n is written."""
    import anthropic
    client = anthropic.Anthropic()
    with client.beta.messages.stream(
        model=MODEL,
        max_tokens=64000,
        betas=['server-side-fallback-2026-07-01'],
        fallbacks='default',
        thinking={'type': 'adaptive'},
        output_config={'effort': 'high', 'format': {'type': 'json_schema', 'schema': SCHEMA}},
        system=system,
        messages=messages,
    ) as stream:
        written, lines = '', 0
        for text in stream.text_stream:
            written += text
            if written.count('"speaker"') > lines:
                lines = written.count('"speaker"')
                on_line(lines)
        response = stream.get_final_message()
    u = response.usage
    print(f'Claude: {response.model}, stop {response.stop_reason}, input {u.input_tokens} '
          f'(+{u.cache_read_input_tokens or 0} cached, {u.cache_creation_input_tokens or 0} written), '
          f'output {u.output_tokens}')
    if response.stop_reason == 'refusal':
        raise RuntimeError(f'Claude declined: {response.stop_details}')
    if response.stop_reason == 'max_tokens':
        raise RuntimeError('The narration was cut off at max_tokens')
    text = next(b.text for b in response.content if b.type == 'text')
    return json.loads(text)['cues'], {'role': 'assistant', 'content': response.content}


# ---- Checking and writing -------------------------------------------------------------------------------

def check(cues, first_sec, last_sec, edit_points=()):
    """Fixes what can be fixed (order, small overlaps, too-long cues stretched into the gap after them, cues
    trimmed to end before the next edit point, joins across one undone, joined cues put right after the one before)
    and returns (cues, problems). edit_points: sequence seconds where one piece of the timeline ends and the next
    begins."""
    cues = sorted(cues, key=lambda c: c['start_sec'])
    cuts = sorted(edit_points)
    problems = []
    for i, c in enumerate(cues):   # By the times as written, before any is moved
        c['joined'] = bool(c.get('joined')) and i > 0 and not any(
            cues[i - 1]['start_sec'] + 0.1 < t <= c['start_sec'] + 0.1 for t in cuts)
    nxt, limit = last_sec, 'the next cue'
    for i, c in enumerate(cues):
        followed = i + 1 < len(cues) and cues[i + 1]['joined']   # The next cue starts when this one ends
        if c['joined']:
            c['start_sec'] = cues[i - 1]['end_sec']
        else:   # The room for this cue and the ones joined to it
            after = next((n for n in cues[i + 1:] if not n['joined']), None)
            nxt, limit = after['start_sec'] if after else last_sec, 'the next cue'
            # The next edit point after the cue starts is a wall too: the footage after it may be cut away
            wall = next((t for t in cuts if t > c['start_sec'] + 0.1), None)
            if wall is not None and wall + 0.3 < nxt:
                nxt, limit = wall + 0.3, f'the edit point at {wall} s'   # Ends at least 0.2 s before it
        if c['speaker'] not in SPEAKERS:
            problems.append(f"cue {i + 1}: unknown speaker {c['speaker']}")
        if c['start_sec'] < first_sec:
            problems.append(f'cue {i + 1}: starts at {c["start_sec"]} s, in the intro')
        need = len(c['text'].split()) / WORDS_PER_SEC
        # Long enough for its words, but not into the next cue or across the next edit point
        end = c['start_sec'] + need if followed else max(c['end_sec'], c['start_sec'] + need)
        c['end_sec'] = min(end, nxt - 0.5)
        if c['end_sec'] - c['start_sec'] < need - 0.5:
            problems.append(f'cue {i + 1} at {c["start_sec"]:g} s: {len(c["text"].split())} words need '
                            f'{need:.1f} s, only {c["end_sec"] - c["start_sec"]:.1f} s before {limit}')
        if c['end_sec'] > last_sec:
            problems.append(f'cue {i + 1}: ends after the video')
    return cues, problems


def srt_time(s):
    ms = int(round(s * 1000))
    return f'{ms // 3600000:02d}:{ms // 60000 % 60:02d}:{ms // 1000 % 60:02d},{ms % 1000:03d}'


def write_srt(cues, path):
    with open(path, 'w', encoding='utf-8') as f:
        for i, c in enumerate(cues, 1):
            f.write(f"{i}\n{srt_time(c['start_sec'])} --> {srt_time(c['end_sec'])}\n"
                    f"[{'+' if c.get('joined') else ''}{c['speaker']}]: {c['text']}\n\n")


def keep_previous(path):
    """Moves an earlier narration, which may have been corrected by hand, to previous/ with its time; returns where."""
    if not path.exists():
        return None
    when = dt.datetime.fromtimestamp(path.stat().st_mtime)
    kept = path.parent / 'previous' / f'{path.stem}-{when:%Y%m%d-%H%M%S}{path.suffix}'
    kept.parent.mkdir(exist_ok=True)
    os.replace(path, kept)
    return kept


def write_with_intro(cues, out, intro_sec):
    """The .srt, and beside it the intro it was written for: the export needs it if the template gets another one"""
    record = Path(str(out) + '.sailvue.json')
    record.unlink(missing_ok=True)   # Never the intro of another narration
    write_srt(cues, out)
    record.write_text(json.dumps({'introSec': intro_sec}))


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('manifest')
    ap.add_argument('--intro-sec', type=float, default=0,
                    help='Length of what the Premiere template already holds before the route clip (the intro)')
    ap.add_argument('--race-info', help='Folder with NOR, SI and results '
                         '(default: the one chosen in the sailvue project, else <race>/20-DATA/30-RACE-INFO)')
    ap.add_argument('--boat', help='Our boat as the results name it (default: our AIS name, else Sun Dragon)')
    ap.add_argument('--sail', help='Our sail number, to find us in the results')
    ap.add_argument('--refresh-race-info', action='store_true',
                    help='Read the race documents again instead of the saved race-info.json')
    ap.add_argument('--hrrr-run', help='HRRR run to use, e.g. 2026-12-13T12 (default: 6 h before the gun)')
    ap.add_argument('--out', help='The .srt (default <race>/60-VOICEOVER/<take>-AI/<take>-narrative.srt)')
    ap.add_argument('--dry-run', action='store_true', help='Write the prompt, call nothing')
    script_progress.add_argument(ap)
    a = ap.parse_args(argv)
    progress = script_progress.Progress(a.progress_json)

    manifest_path = Path(a.manifest)
    manifest = json.loads(manifest_path.read_text())
    fp = facts_path(manifest_path)
    if not fp.exists():
        sys.exit(f'{fp} not found: export the project to Premiere again with this version of sailvue')
    facts = json.loads(fp.read_text())
    root = race_root(manifest)
    take = manifest_path.name.replace('.sailvue-premiere.json', '')
    out = Path(a.out) if a.out else root / '60-VOICEOVER' / f'{take}-AI' / f'{take}-narrative.srt'
    out.parent.mkdir(parents=True, exist_ok=True)

    pieces = timeline(manifest, facts, a.intro_sec)
    progress.step(f'Timeline: {len(pieces)} pieces, {pieces[-1]["end"]:.0f} s', 2)
    progress.step('Getting the wind forecast', 5)
    run = dt.datetime.fromisoformat(a.hrrr_run).replace(tzinfo=dt.timezone.utc) if a.hrrr_run else None
    try:
        wx = weather.forecast_vs_actual(facts, run, str(out.parent / 'hrrr-cache'))
        print(f"Weather: HRRR run {wx['runUtc']}, {len(wx['hours'])} hours")
    except Exception as e:   # The narration can go without it
        progress.warning(f'no wind forecast: {e}')
        wx = None
    progress.step('Reading the tidal currents', 20)
    cur, cur_file = currents(facts)
    print(f'Currents: {cur_file or "none"}')
    if not cur_file:
        progress.warning('no tidal current forecast for the race day')
    info_dir = race_info_dir(facts, root, a.race_info)
    print(f'Race info folder: {info_dir}')
    boat = race_info.our_boat(facts, a.boat)
    info_file = out.parent / 'race-info.json'
    if a.dry_run and not info_file.exists():
        blocks, skipped = race_info.documents(info_dir)
        print(f'Race documents: {", ".join(b["title"] for b in blocks) or "none"} (not read in a dry run)')
        info = race_info.empty('dry run: race documents not read')
    else:
        progress.step('Reading the race info' if info_file.exists() and not a.refresh_race_info
                      else 'Claude is reading the race documents', 25)
        info, fresh = race_info.load_or_extract(facts, info_dir, info_file, boat, a.sail, a.refresh_race_info)
        f, r = info['ourFleet'], info['ourResult']
        print(f"Race info ({'read from the documents' if fresh else 'from'} {info_file}): fleet {f['name'] or '?'}, "
              f"{f['boatsEntered']} boats; place {r['place'] or '?'}, corrected {r['correctedTime'] or '?'}")
    for p in race_info.problems(info):
        progress.warning(p)
    ex = examples()
    guidelines = hand_written(GUIDELINES)
    notes_file = root / '20-DATA' / 'narrative-notes.md'
    notes = hand_written(notes_file)
    print(f'Style examples: {len(ex)} narrations; guidelines: {GUIDELINES.name if guidelines else "none"}')
    print(f'Race notes: {notes_file if notes else f"none ({notes_file})"}')
    placed, unseen = notes_on_timeline(facts, pieces)
    print(f'Notes from sailvue: {", ".join(n["about"] for n in placed) or "none"}')
    for name in unseen:
        progress.warning(f'the chapter "{name}" has a note but is not in the video')

    system, messages, first_sec, last_sec = build_request(manifest, facts, pieces, wx, cur, cur_file, info, boat, ex,
                                                          guidelines, notes)
    if a.dry_run:
        dump = out.with_suffix('.prompt.json')
        slim = json.loads(json.dumps(messages))
        for b in slim[0]['content']:
            if b['type'] == 'document' and b['source']['type'] == 'base64':
                b['source']['data'] = f'<{len(b["source"]["data"])} base64 chars>'
        dump.write_text(json.dumps({'model': MODEL, 'system': system, 'messages': slim}, indent=1))
        print(f'Prompt in {dump}')
        return
    progress.step('Claude is writing the narration')
    cues, turn = call_claude(system, messages, lambda n: progress.step(f'Claude is writing: line {n}'))
    missing = race_info.narration_mentions(info, cues)
    if missing:   # One more turn: the fleet and the result are not optional
        progress.step('Claude is revising: the narration leaves out ' + ' and '.join(missing))
        messages += [turn, {'role': 'user', 'content': (
            f"The narration leaves out {' and '.join(missing)}. Give the whole narration again with that said "
            f"clearly by Joe or Shirley, keeping everything else.")}]
        cues, turn = call_claude(system, messages, lambda n: progress.step(f'Claude is revising: line {n}'))
        missing = race_info.narration_mentions(info, cues)
    edit_points = [p['end'] for p in pieces[:-1]]
    cues, problems = check(cues, first_sec, last_sec, edit_points)
    problems += [f'the narration still leaves out {m_}' for m_ in missing]
    kept = keep_previous(out)
    if kept:
        print(f'The previous narration is in {kept}')
    write_with_intro(cues, out, a.intro_sec)
    progress.step(f'{len(cues)} lines in {out}', 100)
    for p in problems:
        progress.warning(p)
    progress.result(srt=str(out), lines=len(cues), previous=str(kept) if kept else '')


if __name__ == '__main__':
    script_progress.run(main, sys.argv[1:])
