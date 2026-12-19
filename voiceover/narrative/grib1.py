"""Small GRIB edition 1 reader: regular lat/lon grids, simple packing, bitmap (land mask).

Enough for Tidetech current models (and most simple GRIB1 files); no eccodes needed.
Headers need only the stdlib; values need numpy.

    python3 grib1.py FILE                      list messages (param, valid UTC, grid)
    python3 grib1.py FILE --at LAT LON         u, v, speed (kn) and set (deg true) at a point, every step
    python3 grib1.py FILE --split-days DIR     write one DIR/YYYY-MM-DD.grb per UTC valid day

Library:
    msgs = list(iter_messages(buf))            # headers; a cut-off last message is dropped
    grid = values(buf, m)                      # float64[nj, ni], NaN where the bitmap has no value
    lats, lons = axes(m)                       # row latitudes, column longitudes of `grid`
    f = Field(buf, area=(latS, latN, lonW, lonE), t_from=..., t_to=...)   # u/v pairs over time
    f.at(lat, lon, t)                          # (u, v) m/s, bilinear in space, linear in time
"""
import datetime as _dt
import math
import sys

PARAM_U, PARAM_V = 49, 50   # Table 2: u (eastward) and v (northward) current, m/s

# Unit of time range (PDS octet 18) in seconds
_UNIT_S = {0: 60, 1: 3600, 2: 86400, 10: 3 * 3600, 11: 6 * 3600, 12: 12 * 3600, 13: 900, 14: 1800, 254: 1}


def _u2(b, i): return (b[i] << 8) | b[i + 1]
def _u3(b, i): return (b[i] << 16) | (b[i + 1] << 8) | b[i + 2]
# GRIB1 signed integers are sign and magnitude, not two's complement
def _s2(b, i): v = _u2(b, i); return -(v & 0x7FFF) if v & 0x8000 else v
def _s3(b, i): v = _u3(b, i); return -(v & 0x7FFFFF) if v & 0x800000 else v


def _ibm(b, i):
    """IBM System/360 single precision float (the GRIB1 reference value)."""
    sign = -1.0 if b[i] & 0x80 else 1.0
    return sign * (_u3(b, i + 1) / float(1 << 24)) * 16.0 ** ((b[i] & 0x7F) - 64)


class Message:
    __slots__ = ('offset', 'length', 'param', 'table', 'centre', 'level_type', 'ref', 'unit_s', 'p1', 'p2',
                 'tri', 'valid', 'ni', 'nj', 'lat1', 'lon1', 'lat2', 'lon2', 'di', 'dj', 'scan', 'res_flags',
                 'decimal_scale', 'bitmap', 'bds')

    def __repr__(self):
        return (f'<GRIB1 param {self.param} valid {self.valid:%Y-%m-%d %H:%M}Z {self.ni}x{self.nj} '
                f'{self.lat1:.3f},{self.lon1:.3f} .. {self.lat2:.3f},{self.lon2:.3f}>')


def _time_offset(tri, p1, p2):
    if tri == 10:                     # P1 takes octets 19-20: a step over 255 units
        return (p1 << 8) | p2
    if tri in (2, 3, 4, 5):           # A period: valid at its end
        return p2
    if tri == 1:                      # Initialised analysis
        return 0
    return p1                          # 0: forecast valid at reference + P1


def iter_messages(buf, strict=False):
    """Yield a Message (headers only) per GRIB1 message in buf (bytes or mmap).

    Skips padding between messages. A message cut off by the end of buf (interrupted download) ends the
    iteration silently unless strict. Raises ValueError for GRIB2 or unsupported grids/packing.
    """
    pos, n = 0, len(buf)
    while pos + 8 <= n:
        if buf[pos:pos + 4] != b'GRIB':
            nxt = buf.find(b'GRIB', pos + 1)
            if nxt < 0:
                return
            pos = nxt
            continue
        total = _u3(buf, pos + 4)
        if buf[pos + 7] != 1:
            raise ValueError(f'GRIB edition {buf[pos + 7]} at {pos}, only edition 1 is read here')
        if pos + total > n:
            if strict:
                raise ValueError(f'GRIB message at {pos} cut off ({n - pos} of {total} bytes)')
            return
        m = Message()
        m.offset, m.length = pos, total
        p = pos + 8                                   # PDS
        pds_len = _u3(buf, p)
        flags = buf[p + 7]
        m.table, m.centre, m.param, m.level_type = buf[p + 3], buf[p + 4], buf[p + 8], buf[p + 9]
        year = (buf[p + 24] - 1) * 100 + buf[p + 12]
        m.ref = _dt.datetime(year, buf[p + 13], buf[p + 14], buf[p + 15], buf[p + 16], tzinfo=_dt.timezone.utc)
        unit = buf[p + 17]
        if unit not in _UNIT_S:
            raise ValueError(f'unit of time range {unit} not supported')
        m.unit_s, m.p1, m.p2, m.tri = _UNIT_S[unit], buf[p + 18], buf[p + 19], buf[p + 20]
        m.valid = m.ref + _dt.timedelta(seconds=_time_offset(m.tri, m.p1, m.p2) * m.unit_s)
        m.decimal_scale = _s2(buf, p + 26)
        p += pds_len
        if not flags & 0x80:
            raise ValueError('message without a grid description section')
        g = p                                         # GDS
        if buf[g + 5] != 0:
            raise ValueError(f'grid type {buf[g + 5]} not supported (only regular lat/lon, 0)')
        m.ni, m.nj = _u2(buf, g + 6), _u2(buf, g + 8)
        m.lat1, m.lon1 = _s3(buf, g + 10) / 1000.0, _s3(buf, g + 13) / 1000.0
        m.res_flags = buf[g + 16]
        m.lat2, m.lon2 = _s3(buf, g + 17) / 1000.0, _s3(buf, g + 20) / 1000.0
        m.scan = buf[g + 27]
        if m.scan & 0xA0:
            raise ValueError(f'scanning mode {m.scan:#x} not supported (need +i west to east, i fastest)')
        # The steps are stored in 1/1000 degree, rounded: the corners are exact, so derive them
        m.di = abs(m.lon2 - m.lon1) / (m.ni - 1) if m.ni > 1 else _u2(buf, g + 23) / 1000.0
        m.dj = abs(m.lat2 - m.lat1) / (m.nj - 1) if m.nj > 1 else _u2(buf, g + 25) / 1000.0
        p += _u3(buf, g)
        m.bitmap = None
        if flags & 0x40:                              # BMS
            if _u2(buf, p + 4) != 0:
                raise ValueError('predefined bitmaps not supported')
            m.bitmap = (p + 6, _u3(buf, p) - 6)
            p += _u3(buf, p)
        if buf[p + 3] & 0xC0:
            raise ValueError('only simple packing of grid point values is supported')
        m.bds = p
        yield m
        pos += total


def values(buf, m):
    """float64[nj, ni] of message m, rows in file order (north to south unless scan & 0x40); NaN = no value."""
    import numpy as np
    p = m.bds
    bds_len = _u3(buf, p)
    bscale, ref, nbits = _s2(buf, p + 4), _ibm(buf, p + 6), buf[p + 10]
    npts = m.ni * m.nj
    if m.bitmap:
        bits = np.unpackbits(np.frombuffer(buf, np.uint8, m.bitmap[1], m.bitmap[0]))[:npts].astype(bool)
    else:
        bits = np.ones(npts, bool)
    nvals = int(bits.sum())
    if nbits == 0:
        packed = np.zeros(nvals)
    else:
        raw = np.frombuffer(buf, np.uint8, bds_len - 11, p + 11)
        if nbits in (8, 16, 32):
            dt = {8: '>u1', 16: '>u2', 32: '>u4'}[nbits]
            packed = np.frombuffer(raw.tobytes()[:nvals * nbits // 8], dt).astype(np.float64)
        else:
            b = np.unpackbits(raw)[:nvals * nbits].reshape(nvals, nbits).astype(np.uint64)
            packed = (b << np.arange(nbits - 1, -1, -1, dtype=np.uint64)).sum(axis=1).astype(np.float64)
    out = np.full(npts, np.nan)
    out[bits] = (ref + packed * 2.0 ** bscale) * 10.0 ** (-m.decimal_scale)
    return out.reshape(m.nj, m.ni)


def axes(m):
    """(row latitudes, column longitudes) of values(buf, m)."""
    import numpy as np
    lons = m.lon1 + np.arange(m.ni) * m.di
    step = m.dj if m.scan & 0x40 else -m.dj        # 0x40: rows go south to north
    lats = m.lat1 + np.arange(m.nj) * step
    return lats, lons


class Field:
    """u/v current pairs over time, cut to an area; NaN on land.

    at() is bilinear in space (NaN if any corner is land) and linear in time; NaN more than
    `tolerance_s` outside the steps or across a gap longer than that.
    """

    def __init__(self, buf, area=None, t_from=None, t_to=None, tolerance_s=3600):
        import numpy as np
        pairs = {}
        for m in iter_messages(buf):
            if m.param in (PARAM_U, PARAM_V):
                pairs.setdefault(m.valid, {})[m.param] = m
        times = sorted(t for t, uv in pairs.items() if len(uv) == 2)
        if t_from is not None:   # Keep one step either side of the window
            i0 = max([i for i, t in enumerate(times) if t <= t_from] or [0])
            i1 = min([i for i, t in enumerate(times) if t >= t_to] or [len(times) - 1])
            times = times[i0:i1 + 1]
        if not times:
            raise ValueError('no u/v pairs in the window')
        g = pairs[times[0]][PARAM_U]
        lats, lons = axes(g)
        r = slice(None)
        c = slice(None)
        if area:
            lat_s, lat_n, lon_w, lon_e = area
            rows = np.where((lats >= lat_s - g.dj) & (lats <= lat_n + g.dj))[0]
            cols = np.where((lons >= lon_w - g.di) & (lons <= lon_e + g.di))[0]
            r, c = slice(rows.min(), rows.max() + 1), slice(cols.min(), cols.max() + 1)
        lats, lons = lats[r], lons[c]
        flip = lats[0] > lats[-1]                      # Store south to north
        self.lats = lats[::-1] if flip else lats
        self.lons = lons
        self.times = np.array([t.timestamp() for t in times])
        self.u = np.stack([values(buf, pairs[t][PARAM_U])[r, c] for t in times])
        self.v = np.stack([values(buf, pairs[t][PARAM_V])[r, c] for t in times])
        if flip:
            self.u, self.v = self.u[:, ::-1], self.v[:, ::-1]
        self.tolerance_s = tolerance_s

    def _sample(self, k, lat, lon):
        y = (lat - self.lats[0]) / (self.lats[1] - self.lats[0])
        x = (lon - self.lons[0]) / (self.lons[1] - self.lons[0])
        if not (0 <= x <= len(self.lons) - 1 and 0 <= y <= len(self.lats) - 1):
            return math.nan, math.nan
        c, r = min(int(x), len(self.lons) - 2), min(int(y), len(self.lats) - 2)
        fx, fy = x - c, y - r
        out = []
        for a in (self.u[k], self.v[k]):
            out.append((a[r, c] * (1 - fx) + a[r, c + 1] * fx) * (1 - fy)
                       + (a[r + 1, c] * (1 - fx) + a[r + 1, c + 1] * fx) * fy)
        return tuple(out)

    def at(self, lat, lon, t):
        """(u, v) in m/s at a point and time (datetime or epoch seconds)."""
        import numpy as np
        ts = t.timestamp() if isinstance(t, _dt.datetime) else float(t)
        tt = self.times
        if ts <= tt[0] or ts >= tt[-1]:
            k = 0 if ts <= tt[0] else len(tt) - 1
            return self._sample(k, lat, lon) if abs(ts - tt[k]) <= self.tolerance_s else (math.nan, math.nan)
        k = int(np.searchsorted(tt, ts, side='right'))
        if tt[k] - tt[k - 1] > self.tolerance_s:
            return math.nan, math.nan
        a, b = self._sample(k - 1, lat, lon), self._sample(k, lat, lon)
        f = (ts - tt[k - 1]) / (tt[k] - tt[k - 1])
        return a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f


def speed_set(u, v):
    """Speed in knots and set (direction the current flows TO, degrees true) from u/v m/s."""
    return math.hypot(u, v) * 1.943844, math.degrees(math.atan2(u, v)) % 360.0


def split_days(buf, out_dir):
    """Write the messages of buf into out_dir/YYYY-MM-DD.grb by UTC valid day (byte copies, no re-encoding)."""
    import os
    days = {}
    for m in iter_messages(buf):
        days.setdefault(m.valid.strftime('%Y-%m-%d'), []).append(buf[m.offset:m.offset + m.length])
    os.makedirs(out_dir, exist_ok=True)
    for day, parts in sorted(days.items()):
        path = os.path.join(out_dir, day + '.grb')
        with open(path + '.part', 'wb') as f:
            for part in parts:
                f.write(part)
        os.replace(path + '.part', path)
    return sorted(days)


def _main(argv):
    import argparse
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('file')
    ap.add_argument('--at', nargs=2, type=float, metavar=('LAT', 'LON'))
    ap.add_argument('--split-days', metavar='DIR')
    a = ap.parse_args(argv)
    with open(a.file, 'rb') as f:
        buf = f.read()
    if a.split_days:
        print('\n'.join(split_days(buf, a.split_days)))
        return
    if a.at:
        f = Field(buf, area=(a.at[0], a.at[0], a.at[1], a.at[1]))
        for k, t in enumerate(f.times):
            u, v = f.at(a.at[0], a.at[1], t)
            when = _dt.datetime.fromtimestamp(t, _dt.timezone.utc)
            if math.isnan(u):
                print(f'{when:%Y-%m-%d %H:%M}Z  land / no value')
            else:
                kn, deg = speed_set(u, v)
                print(f'{when:%Y-%m-%d %H:%M}Z  u {u:+.3f} v {v:+.3f} m/s  {kn:.2f} kn to {deg:03.0f}')
        return
    msgs = list(iter_messages(buf))
    for i, m in enumerate(msgs):
        print(f'{i + 1:4d} @{m.offset:<10d} param {m.param:3d} ref {m.ref:%Y-%m-%d %H:%M} tri {m.tri:2d} '
              f'P1 {m.p1:3d} P2 {m.p2:3d} unit {m.unit_s}s valid {m.valid:%Y-%m-%d %H:%M}Z '
              f'{m.ni}x{m.nj} bitmap {"yes" if m.bitmap else "no"}')
    end = msgs[-1].offset + msgs[-1].length if msgs else 0
    if end < len(buf):
        print(f'{len(buf) - end} bytes after the last complete message (cut-off download?)')


if __name__ == '__main__':
    _main(sys.argv[1:])
