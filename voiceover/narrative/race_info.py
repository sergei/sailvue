"""The race's official information for the narration: which fleet our boat sailed in and the results.

Whatever the organizer published goes in <race>/20-DATA/30-RACE-INFO/ as it came: NOR and SI (PDF), results as
a CSV (jibeset.net or another), a PDF, an HTML page saved from the browser, or text. Nothing assumes a format:
Claude reads the documents and fills in a fixed JSON form, picking this race by its date (a results file may
hold a whole series). The form is saved as race-info.json beside the narration, for the user to check or fill
in by hand when no results were published; it is read back instead of asking again.

    python3 race_info.py FACTS.json [--race-info DIR] [--boat "Sun Dragon"] [--out race-info.json] [--refresh]
"""
import argparse
import base64
import datetime as dt
import html
import json
import re
import sys
import unicodedata
from pathlib import Path

MODEL = 'claude-opus-5-5'
TEXT_TYPES = {'.csv', '.txt', '.md', '.json', '.tsv'}
HTML_TYPES = {'.html', '.htm'}

_RESULT = {
    'type': 'object',
    'properties': {
        'place': {'type': 'string', 'description': 'Place in the fleet as published: "2", "DNF", "**", "" if unknown'},
        'boat': {'type': 'string'},
        'sailNumber': {'type': 'string'},
        'skipper': {'type': 'string'},
        'crew': {'type': 'string'},
        'design': {'type': 'string', 'description': 'Make or model of the boat'},
        'rating': {'type': 'string'},
        'finishTime': {'type': 'string', 'description': 'Local time of day as published'},
        'elapsedTime': {'type': 'string'},
        'correctedTime': {'type': 'string'},
        'status': {'type': 'string', 'description': 'FINISHED, DNF, DNS, DSQ, RET, ... as published'},
    },
    'required': ['place', 'boat', 'sailNumber', 'skipper', 'crew', 'design', 'rating', 'finishTime', 'elapsedTime',
                 'correctedTime', 'status'],
    'additionalProperties': False,
}

SCHEMA = {
    'type': 'object',
    'properties': {
        'race': {
            'type': 'object',
            'properties': {
                'event': {'type': 'string', 'description': 'Regatta or series name'},
                'organizer': {'type': 'string'},
                'raceNumber': {'type': 'string'},
                'date': {'type': 'string', 'description': 'YYYY-MM-DD'},
                'course': {'type': 'string', 'description': 'Course name or number as the SI give it'},
                'scoring': {'type': 'string', 'description': 'Handicap system, e.g. PHRF time on time'},
            },
            'required': ['event', 'organizer', 'raceNumber', 'date', 'course', 'scoring'],
            'additionalProperties': False,
        },
        'ourFleet': {
            'type': 'object',
            'properties': {
                'name': {'type': 'string', 'description': 'As published, e.g. "Spinnaker 1"'},
                'description': {'type': 'string', 'description': 'e.g. "PHRF ratings below 69"'},
                'startTime': {'type': 'string', 'description': 'Local time of day of the fleet start'},
                'boatsEntered': {'type': 'integer', 'description': '0 if unknown'},
                'boatsFinished': {'type': 'integer', 'description': '0 if unknown'},
            },
            'required': ['name', 'description', 'startTime', 'boatsEntered', 'boatsFinished'],
            'additionalProperties': False,
        },
        'ourResult': _RESULT,
        'fleetResults': {'type': 'array', 'items': _RESULT,
                         'description': 'Every boat of our fleet in this race, in place order'},
        'otherFleets': {
            'type': 'array',
            'items': {
                'type': 'object',
                'properties': {'name': {'type': 'string'}, 'boats': {'type': 'array', 'items': {'type': 'string'}},
                               'winner': {'type': 'string'}},
                'required': ['name', 'boats', 'winner'],
                'additionalProperties': False,
            },
        },
        'resultsFound': {'type': 'boolean', 'description': 'True only if results for THIS race were in the documents'},
        'fleetFound': {'type': 'boolean', 'description': 'True if the documents say which fleet our boat sailed in'},
        'notes': {'type': 'string', 'description': 'What was missing, ambiguous, provisional or protested'},
        'sources': {'type': 'array', 'items': {'type': 'string'}, 'description': 'Document titles used'},
    },
    'required': ['race', 'ourFleet', 'ourResult', 'fleetResults', 'otherFleets', 'resultsFound', 'fleetFound',
                 'notes', 'sources'],
    'additionalProperties': False,
}

PROMPT = """These are the documents the organizer published for a sailboat race series: notice of race, sailing
instructions, results, in whatever format they came. Fill in the form for ONE race only:

- Our boat: {boat}{sail}.
- The race: its first start was at {gun_utc} UTC, about {gun_local} local standard time, on {date} (the local
  date; a fleet may start a few minutes later). Results files often hold every race of a series: take only the rows of this race (by date, and race
  number if needed). If there are no results for this date, set resultsFound to false and leave the results empty;
  never use another race's results.
- ourFleet: the fleet or division our boat raced in, by its published name, and its description (rating band,
  class). Count the boats of that fleet in this race.
- ourResult and fleetResults: copy values as published (decode HTML entities such as &lt;). Places are within the
  fleet. Leave a field "" when the documents don't give it.
- otherFleets: the other fleets of this race, their boats and winners.
- Write in notes anything a commentator should not get wrong: provisional results, protests, a shortened course,
  a boat scored differently, or that no results were found.
Use only the documents. Do not guess."""


def norm(name):
    """Boat name for matching: no accents, case, punctuation or spaces."""
    s = unicodedata.normalize('NFKD', html.unescape(name or '')).encode('ascii', 'ignore').decode().lower()
    s = re.sub(r"\s*(&|\band\b|'n'?|\bn\b)\s*", ' n ', s)   # Shake & Bake = SHAKE N BAKE = Shake 'n Bake
    return re.sub(r'[^a-z0-9]', '', s)


def html_text(raw):
    """Text of a saved web page, tables kept one row a line."""
    s = re.sub(r'(?is)<(script|style).*?</\1>', ' ', raw)
    s = re.sub(r'(?i)</(tr|p|div|h\d|li|table)>|<br\s*/?>', '\n', s)
    s = re.sub(r'(?i)</t[dh]>', ' | ', s)
    s = html.unescape(re.sub(r'<[^>]+>', ' ', s))
    return '\n'.join(re.sub(r'[ \t]+', ' ', line).strip() for line in s.splitlines() if line.strip())


def documents(folder):
    """(content blocks, skipped file names) for every document in the race info folder."""
    blocks, skipped = [], []
    if not folder or not Path(folder).is_dir():
        return blocks, skipped
    for f in sorted(Path(folder).iterdir()):
        ext = f.suffix.lower()
        if f.name.startswith('.') or not f.is_file():
            continue
        if ext == '.pdf':
            blocks.append({'type': 'document', 'title': f.name,
                           'source': {'type': 'base64', 'media_type': 'application/pdf',
                                      'data': base64.standard_b64encode(f.read_bytes()).decode()}})
        elif ext in TEXT_TYPES or ext in HTML_TYPES:
            text = f.read_text(errors='replace')
            if ext in HTML_TYPES:
                text = html_text(text)
            blocks.append({'type': 'document', 'title': f.name,
                           'source': {'type': 'text', 'media_type': 'text/plain', 'data': text}})
        else:
            skipped.append(f.name)   # .gpx is the course, already in the facts; .xlsx etc.: save as CSV or PDF
    return blocks, skipped


def our_boat(facts, boat=None):
    """Our boat's name: --boat, else our entry in the facts' fleet, else Sun Dragon."""
    if boat:
        return boat
    own = next((b for b in facts.get('fleet', []) if b.get('own')), None)
    return own['name'] if own and own.get('name') and own['name'] != 'Our boat' else 'Sun Dragon'


def gun_times(facts, tz_hours=None):
    """(gun UTC, gun local, local date). Local time from the course longitude when not given (15 deg an hour,
    rounded), which is right for standard time; results use the local clock."""
    gun = dt.datetime.fromisoformat((facts['ours'].get('gunUtc') or facts['raceStartUtc']).replace('Z', '+00:00'))
    if tz_hours is None:
        pts = facts.get('course', {}).get('points') or []
        lon = pts[0]['lon'] if pts else 0
        tz_hours = round(lon / 15)
    local = gun + dt.timedelta(hours=tz_hours)
    return gun.strftime('%H:%M:%S'), local.strftime('%H:%M:%S'), local.strftime('%Y-%m-%d')


def extract(facts, folder, boat=None, sail=None, tz_hours=None):
    """Ask Claude for the form; returns the dict (validated by the schema)."""
    import anthropic
    blocks, skipped = documents(folder)
    if not blocks:
        return empty('No race documents in ' + str(folder))
    gun_utc, gun_local, date = gun_times(facts, tz_hours)
    text = PROMPT.format(boat=our_boat(facts, boat), sail=f' (sail number {sail})' if sail else '',
                         gun_utc=gun_utc, gun_local=gun_local, date=date)
    client = anthropic.Anthropic()
    with client.beta.messages.stream(
        model=MODEL,
        max_tokens=32000,
        betas=['server-side-fallback-2026-07-01'],
        fallbacks='default',
        thinking={'type': 'adaptive'},
        output_config={'effort': 'medium', 'format': {'type': 'json_schema', 'schema': SCHEMA}},
        messages=[{'role': 'user', 'content': blocks + [{'type': 'text', 'text': text}]}],
    ) as stream:
        response = stream.get_final_message()
    if response.stop_reason == 'refusal':
        raise RuntimeError(f'Claude declined: {response.stop_details}')
    if response.stop_reason == 'max_tokens':
        raise RuntimeError('The race information was cut off at max_tokens')
    info = json.loads(next(b.text for b in response.content if b.type == 'text'))
    if skipped:
        info['notes'] = (info['notes'] + ' ' if info['notes'] else '') + 'Not read: ' + ', '.join(skipped)
    return info


def empty(note):
    blank = {k: '' for k in _RESULT['required']}
    return {'race': {k: '' for k in SCHEMA['properties']['race']['required']},
            'ourFleet': {'name': '', 'description': '', 'startTime': '', 'boatsEntered': 0, 'boatsFinished': 0},
            'ourResult': blank, 'fleetResults': [], 'otherFleets': [], 'resultsFound': False, 'fleetFound': False,
            'notes': note, 'sources': []}


def match_ais(info, facts, tz_hours=None):
    """Tags the AIS boats of the race animation with their fleet. By name first; a boat whose AIS name differs
    from its entry name (C SQUARED is C Cubed) is matched by its finish: the AIS finish within 3 minutes of
    exactly one published finish time. resultsName then gives the name the results use."""
    ours = {norm(r['boat']) for r in info.get('fleetResults', [])}
    others = {norm(b): f['name'] for f in info.get('otherFleets', []) for b in f.get('boats', [])}
    fleet_name = info['ourFleet']['name'] or 'ours'
    _, _, date = gun_times(facts, tz_hours) if facts.get('ours') else (None, None, None)
    if tz_hours is None:
        pts = facts.get('course', {}).get('points') or []
        tz_hours = round(pts[0]['lon'] / 15) if pts else 0
    finishes = []   # (UTC, name) of the published finishes of our fleet
    for r in info.get('fleetResults', []):
        if date and re.fullmatch(r'\d{1,2}:\d{2}:\d{2}', r.get('finishTime', '').strip()):
            local = dt.datetime.fromisoformat(f"{date}T{r['finishTime'].strip():0>8}+00:00")
            finishes.append((local - dt.timedelta(hours=tz_hours), r['boat']))
    out = []
    for b in facts.get('fleet', []):
        n = norm(b.get('name'))
        entry = {'name': b.get('name'), 'own': bool(b.get('own'))}
        if b.get('own') or n in ours:
            entry['fleet'] = fleet_name
        elif n in others:
            entry['fleet'] = others[n]
        elif b.get('finishUtc') and finishes:
            t = dt.datetime.fromisoformat(b['finishUtc'].replace('Z', '+00:00'))
            near = [name for f, name in finishes if abs((f - t).total_seconds()) <= 180 and norm(name) not in
                    {norm(x.get('name')) for x in facts['fleet']}]
            if len(near) == 1:
                entry.update(fleet=fleet_name, resultsName=near[0])
        out.append(entry)
    return out


def problems(info):
    """What the narration will have to go without, for the user to see."""
    p = []
    if not info.get('fleetFound') or not info['ourFleet']['name']:
        p.append('our fleet is not known: add the results or the SI fleet list to 30-RACE-INFO, or fill in '
                 'ourFleet in race-info.json')
    if not info.get('resultsFound') or not info['ourResult']['place']:
        p.append('our result is not known: add the results to 30-RACE-INFO, or fill in ourResult in race-info.json')
    return p


def load_or_extract(facts, folder, out, boat=None, sail=None, refresh=False, tz_hours=None):
    out = Path(out)
    if out.exists() and not refresh:
        return json.loads(out.read_text()), False
    info = extract(facts, folder, boat, sail, tz_hours)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(info, indent=1, ensure_ascii=False))
    return info, True


def cardinal(n):
    return {1: 'one', 2: 'two', 3: 'three', 4: 'four', 5: 'five', 6: 'six', 7: 'seven', 8: 'eight', 9: 'nine',
            10: 'ten'}.get(n, '')


def ordinal(n):
    return {1: 'first', 2: 'second', 3: 'third', 4: 'fourth', 5: 'fifth', 6: 'sixth', 7: 'seventh', 8: 'eighth',
            9: 'ninth', 10: 'tenth'}.get(n, '')


def narration_mentions(info, cues):
    """Missing mentions in the narration: the fleet, and our place when there are results."""
    text = ' '.join(c['text'] for c in cues).lower()
    missing = []
    fleet = info['ourFleet']['name']
    if fleet:
        words = [w for w in re.findall(r'[a-z0-9]+', html.unescape(fleet).lower()) if w not in ('fleet', 'division')]
        def said(w):
            forms = {w}
            if w.isdigit():
                forms |= {cardinal(int(w)), ordinal(int(w))} - {''}
            return any(re.search(rf'\b{f}\b', text) for f in forms)

        if words and not all(said(w) for w in words):
            missing.append(f'the fleet ({fleet})')
    place = info['ourResult']['place']
    if info.get('resultsFound') and place.isdigit():
        n = int(place)
        forms = {f'{n}{s}' for s in ('st', 'nd', 'rd', 'th')} | {ordinal(n)} - {''}
        if not any(re.search(rf'\b{f}\b', text) for f in forms) and not (n == 1 and re.search(r'\bwon\b|\bwin', text)):
            missing.append(f'our place ({place})')
    return missing


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('facts')
    ap.add_argument('--race-info', required=True, help='Folder with NOR, SI and results')
    ap.add_argument('--boat')
    ap.add_argument('--sail')
    ap.add_argument('--tz-hours', type=float, help='Local time offset from UTC on race day (default from longitude)')
    ap.add_argument('--out', default='race-info.json')
    ap.add_argument('--refresh', action='store_true')
    a = ap.parse_args(argv)
    facts = json.loads(Path(a.facts).read_text())
    info, fresh = load_or_extract(facts, a.race_info, a.out, a.boat, a.sail, a.refresh, a.tz_hours)
    print(json.dumps(info, indent=1, ensure_ascii=False))
    for p in problems(info):
        print('Missing:', p, file=sys.stderr)


if __name__ == '__main__':
    main(sys.argv[1:])
