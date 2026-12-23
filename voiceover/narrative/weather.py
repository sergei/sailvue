"""HRRR wind forecast for a race, from NOAA's public archive (s3://noaa-hrrr-bdp-pds), compared with what the
boat's instruments measured.

Only the 10 m U/V wind and the surface gust are fetched (HTTP range reads guided by the .idx files, ~6 MB a
forecast hour). wgrib2 (`--wgrib2`, default ~/bin/wgrib/wgrib2) reads the nearest grid point; the grid-relative
winds are rotated to earth-relative here (that wgrib2 build has no regridding).

    python3 weather.py FACTS.json [--run 2026-12-13T12] [--cache DIR] [--out weather.json]

The run defaults to the last one issued at least 6 h before the gun (what the crew would have looked at in the
morning); forecast hours cover 1 h before the gun to 1 h after the finish.
"""
import argparse
import datetime as dt
import json
import math
import os
import shutil
import subprocess
import sys
import urllib.request

BUCKET = 'https://noaa-hrrr-bdp-pds.s3.amazonaws.com'
FIELDS = ('UGRD:10 m above ground', 'VGRD:10 m above ground', 'GUST:surface')
KN = 1.943844


def utc(s):
    return dt.datetime.fromisoformat(s.replace('Z', '+00:00')).astimezone(dt.timezone.utc)


def _get(url, byte_range=None):
    req = urllib.request.Request(url, headers={'User-Agent': 'grib-client'})
    if byte_range:
        req.add_header('Range', f'bytes={byte_range[0]}-{byte_range[1]}')
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read()


def fetch(run, fhour, cache):
    """Path of a small GRIB2 with the wind fields of one HRRR forecast hour (downloaded once)."""
    name = f'hrrr.{run:%Y%m%d}.t{run:%H}z.wrfsfcf{fhour:02d}.wind.grib2'
    path = os.path.join(cache, name)
    if os.path.exists(path):
        return path
    key = f'{BUCKET}/hrrr.{run:%Y%m%d}/conus/hrrr.t{run:%H}z.wrfsfcf{fhour:02d}.grib2'
    lines = _get(key + '.idx').decode().splitlines()
    starts = [int(l.split(':')[1]) for l in lines]
    parts = []
    for i, line in enumerate(lines):
        f = line.split(':')
        if f'{f[3]}:{f[4]}' in FIELDS:
            end = starts[i + 1] - 1 if i + 1 < len(lines) else ''
            parts.append(_get(key, (starts[i], end)))
    if len(parts) != len(FIELDS):
        raise RuntimeError(f'{key}: found {len(parts)} of {len(FIELDS)} wind fields')
    os.makedirs(cache, exist_ok=True)
    with open(path + '.part', 'wb') as out:
        for p in parts:
            out.write(p)
    os.replace(path + '.part', path)
    return path


# HRRR's Lambert conformal grid: u/v are relative to the grid, which turns by sin(Latin) per degree of
# longitude away from LoV
HRRR_LOV, HRRR_LATIN = 262.5, 38.5


def to_earth(u, v, lon):
    """Grid-relative u/v at a longitude (degrees east, 0..360) to earth-relative (NCEP rotation)."""
    a = math.radians(math.sin(math.radians(HRRR_LATIN)) * (lon - HRRR_LOV))
    return math.cos(a) * u + math.sin(a) * v, -math.sin(a) * u + math.cos(a) * v


def sample(wgrib2, grib, points):
    """{point name: (tws kn, twd deg true, gust kn)} at the nearest grid point (3 km) to each point."""
    args = [wgrib2, grib, '-s']
    for p in points:
        args += ['-lon', str(p['lon'] % 360), str(p['lat'])]
    out = subprocess.run(args, check=True, capture_output=True, text=True).stdout
    vals = {}
    for line in out.splitlines():
        field = 'U' if ':UGRD:' in line else 'V' if ':VGRD:' in line else 'G' if ':GUST:' in line else None
        if not field:
            continue
        for k, chunk in enumerate(line.split(':lon=')[1:]):
            lon = float(chunk.split(',')[0])
            val = float(chunk.split('val=')[1].split(':')[0])
            vals.setdefault(k, {})[field] = val
            vals[k]['lon'] = lon
    res = {}
    for k, p in enumerate(points):
        u, v = to_earth(vals[k]['U'], vals[k]['V'], vals[k]['lon'])
        res[p['name']] = (math.hypot(u, v) * KN, math.degrees(math.atan2(-u, -v)) % 360, vals[k]['G'] * KN)
    return res


def default_run(gun):
    """The last run issued at least 6 h before the gun (HRRR runs every hour, 18 h ahead)."""
    return (gun - dt.timedelta(hours=6)).replace(minute=0, second=0, microsecond=0)


def angle_diff(a, b):
    return (a - b + 180) % 360 - 180


def find_wgrib2():
    default = os.path.expanduser('~/bin/wgrib/wgrib2')
    return default if os.path.exists(default) else shutil.which('wgrib2') or default


def forecast_vs_actual(facts, run=None, cache='hrrr-cache', wgrib2=None):
    wgrib2 = wgrib2 or find_wgrib2()
    ours = facts['ours']
    gun = utc(ours.get('gunUtc') or facts['raceStartUtc'])
    finish = utc(ours.get('finishUtc') or facts['raceEndUtc'])
    run = run or default_run(gun)
    pts = facts.get('course', {}).get('points') or []
    # Unique course points, plus a "boat" point where the wind log was each hour
    points, seen = [], set()
    for p in pts:
        if p['name'] not in seen:
            seen.add(p['name'])
            points.append({'name': p['name'], 'lat': p['lat'], 'lon': p['lon']})
    log = [w for w in facts.get('windLog', []) if 'lat' in w]
    if not points and not log:
        raise RuntimeError('No course points or positions in the facts')

    first = int(((gun - dt.timedelta(hours=1)) - run).total_seconds() // 3600)
    last = int(math.ceil(((finish + dt.timedelta(hours=1)) - run).total_seconds() / 3600))
    hours = []
    for fh in range(max(0, first), min(18, last) + 1):
        valid = run + dt.timedelta(hours=fh)
        # Our position at that time, if we have one near it
        near = min(log, key=lambda w: abs((utc(w['utc']) - valid).total_seconds()), default=None)
        here = list(points)
        if near and abs((utc(near['utc']) - valid).total_seconds()) <= 1800:
            here.append({'name': 'boat', 'lat': near['lat'], 'lon': near['lon']})
        grib = fetch(run, fh, cache)
        s = sample(wgrib2, grib, here)
        entry = {'validUtc': valid.isoformat().replace('+00:00', 'Z'), 'forecastHour': fh, 'points': {}}
        for name, (tws, twd, gust) in s.items():
            entry['points'][name] = {'twsKn': round(tws, 1), 'twdDeg': round(twd), 'gustKn': round(gust, 1)}
        # The instruments over the hour around it
        meas = [w for w in log if abs((utc(w['utc']) - valid).total_seconds()) <= 1800]
        tws = [w['twsKn'] for w in meas if 'twsKn' in w]
        twd = [w['twdDeg'] for w in meas if 'twdDeg' in w]
        if tws and 'boat' in s:
            mean_twd = math.degrees(math.atan2(sum(math.sin(math.radians(d)) for d in twd),
                                               sum(math.cos(math.radians(d)) for d in twd))) % 360 if twd else None
            act = {'twsKn': round(sum(tws) / len(tws), 1), 'twsMaxKn': round(max(tws), 1)}
            if mean_twd is not None:
                act['twdDeg'] = round(mean_twd)
            f = entry['points']['boat']
            act['twsDiffKn'] = round(act['twsKn'] - f['twsKn'], 1)        # + = more wind than forecast
            if mean_twd is not None:
                act['twdDiffDeg'] = round(angle_diff(mean_twd, f['twdDeg']))   # + = veered (clockwise)
            entry['actual'] = act
        hours.append(entry)
    return {'source': 'NOAA HRRR', 'runUtc': run.isoformat().replace('+00:00', 'Z'), 'hours': hours}


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('facts')
    ap.add_argument('--run', help='HRRR run, e.g. 2026-12-13T12 (UTC)')
    ap.add_argument('--cache', default=None, help='Folder for the downloaded fields (default: beside the facts)')
    ap.add_argument('--wgrib2')
    ap.add_argument('--out')
    a = ap.parse_args(argv)
    with open(a.facts) as f:
        facts = json.load(f)
    run = dt.datetime.fromisoformat(a.run).replace(tzinfo=dt.timezone.utc) if a.run else None
    cache = a.cache or os.path.join(os.path.dirname(os.path.abspath(a.facts)), 'hrrr-cache')
    res = forecast_vs_actual(facts, run, cache, a.wgrib2)
    text = json.dumps(res, indent=1)
    if a.out:
        with open(a.out, 'w') as f:
            f.write(text)
    else:
        print(text)


if __name__ == '__main__':
    main(sys.argv[1:])
