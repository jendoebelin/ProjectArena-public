"""VECTOR's and NIGHTFORGE's own shorts kept inside their tops' hems (0.3.33; the owner on MOJO, 2026-12-20: a see-through
line at the waist of the feminine NIGHTFORGE, her screenshot 225842).

Usage: python -I tools/fix_pr25_waist.py      (rewrites app/assets_open/av_sbottom_14_*/15_* .mdl in place)

The shorts (av_sbottom_<suit>_<lower>_<m|f>, PR #25) rise 4 mm above their top's hem and stand 1-6 mm OUTSIDE it, so from
above (the mirror, a player looking down) the slit between the two shows the arena through it. Each shorts vertex above
the hem's lowest point is drawn in to GAP inside the top's own hem at its angle (eased in over MARGIN below it); nothing moves up or down,
weights kept, and the .lod indices address the same vertices. Run it once (again, the eased band would go in further).
"""
import glob
import os
import struct

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
MARGIN, GAP, BINS = 0.008, 0.003, 72


def positions(b):
    nv = struct.unpack_from('<I', b, 8)[0]
    return np.frombuffer(np.frombuffer(bytes(b[24:24 + nv * 52]), np.uint8).reshape(nv, 52)[:, :12].tobytes(), np.float32).reshape(nv, 3)


def hem(suit, body):
    T = positions(open(os.path.join(ASSETS, 'av_top_%d_%s.mdl' % (suit, body)), 'rb').read())
    y = float(T[(np.abs(T[:, 0]) < 0.2) & (T[:, 2] < 0), 1].min())
    ring = T[(T[:, 1] < y + 0.006) & (T[:, 1] > y - 0.002)]
    cz = float(ring[:, 2].mean())
    a = np.arctan2(ring[:, 0], -(ring[:, 2] - cz)) % (2 * np.pi)
    r = np.hypot(ring[:, 0], ring[:, 2] - cz)
    prof = np.full(BINS, np.nan)
    k = (a / (2 * np.pi) * BINS).astype(int) % BINS
    for i in range(BINS):
        if (k == i).any():
            prof[i] = r[k == i].min()   # (the hem's inside at this angle)
    ok = ~np.isnan(prof)
    prof[~ok] = np.interp(np.flatnonzero(~ok), np.flatnonzero(ok), prof[ok], period=BINS)
    return y, cz, prof


def fix(path, y, cz, prof):
    b = bytearray(open(path, 'rb').read())
    assert b[:4] == b'SMDL', path
    P = positions(b)
    n = 0
    for k in np.flatnonzero(P[:, 1] > y - MARGIN):
        x, yy, z = (float(v) for v in P[k])
        r = np.hypot(x, z - cz)
        a = np.arctan2(x, -(z - cz)) % (2 * np.pi)
        want = float(np.interp(a / (2 * np.pi) * BINS, np.arange(BINS + 1), np.append(prof, prof[0]))) - GAP
        if r > want > 0:
            t = min(1.0, (yy - (y - MARGIN)) / MARGIN)   # (fully in from the hem up; eased in just below it)
            s = (r + (want - r) * t) / r
            struct.pack_into('<3f', b, 24 + k * 52, x * s, yy, cz + (z - cz) * s)
            n += 1
    open(path, 'wb').write(bytes(b))
    return n


if __name__ == '__main__':
    for suit in (14, 15):
        for body in 'mf':
            y, cz, prof = hem(suit, body)
            for path in sorted(glob.glob(os.path.join(ASSETS, 'av_sbottom_%d_*_%s.mdl' % (suit, body)))):
                print('%s: %d waist vertices drawn in' % (os.path.basename(path), fix(path, y, cz, prof)))
