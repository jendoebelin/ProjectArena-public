"""THE TUXEDO'S LINING (0.3.27; the owner, 2026-11-28, from a player in the avatar builder: "pelaru tuxedo on the
feminine build is still clipping through her butt").

PELURU TUXEDO's coat skirt (av_top_17_*, section 4: from the waist to its hem, 165 degrees round each side from the back,
open at the front) is made of panels with a vent up the back and gaps between them, and a LOWER BODY under it showed
through them: the TENNIS SKIRT in strips over the hips, whatever it was tucked to (tools/tuck_under_tuxedo.py keeps it
inside the coat, not out of sight). With no LOWER BODY the coat's inside showed there, in its own colour.

This adds a lining to each coat: a surface LGAP inside the coat skirt (found by casting out from the coat's middle at
each way round and height), from just under its top to just above its hem, 160 degrees round each side (the front stays
open), in the coat skirt's own material, each point coloured, mapped and moved (its bones) as the nearest point of the
coat skirt. Through a vent or a gap the lining shows, as with no LOWER BODY. Then tools/tuck_under_tuxedo.py (the
LOWER BODIES inside the lining) and tools/build_tennis_skirt.py (the TENNIS SKIRT's), then their .lod
(tools/make_lods.bat, the coat's too).

Run it again: the lining made again (the one there taken off first). After tools/build_peluru.py, which makes the coat.

Usage: python -I tools/line_tuxedo.py
"""
import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))   # (python -I leaves the script's folder out)
import tuck_under_tuxedo as T  # noqa: E402

COAT_SECTION = 4      # the coat skirt
SECTIONS = 8          # the coat's own sections (a ninth: the lining)
LGAP = 0.0025         # inside the coat skirt
SIDE = 160.0          # degrees round each side from the back (the coat skirt reaches 165)
STEP = 5.0            # degrees between the lining's columns (the coat skirt's own are 5 to 10 apart)
ROWS = 10             # from just under the coat skirt's top to just above its hem
TOP_IN, HEM_IN = 0.006, 0.0015
CLOTH_ABOVE = 0.06    # its colour and mapping from the coat skirt's plain cloth: this far above the hem band at least


def ray_hits(o, d, A, e1, e2):
    """distance along d (unit, from o) to the first of the triangles A, A+e1, A+e2 it meets (inf: none)"""
    h = np.cross(d, e2)
    det = np.einsum('ij,ij->i', e1, h)
    ok = np.abs(det) > 1e-12
    inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
    s = o - A
    u = np.einsum('ij,ij->i', s, h) * inv
    q = np.cross(s, e1)
    v = (q @ d) * inv
    t = np.einsum('ij,ij->i', e2, q) * inv
    hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0.01)
    return t[hit].min() if hit.any() else np.inf


def line(bk):
    name = 'av_top_%d_%s' % (T.SUIT, bk)
    d, V, I, S, chan = T.read(name)
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    mats = bytes(d[24 + nv * 52 + ni * 4 + ns * 12:24 + nv * 52 + ni * 4 + ns * 12 + nm * 172])
    if ns > SECTIONS:   # (a lining there already: taken off, its points too)
        f, c, m = S[SECTIONS]
        first = int(I[f:f + c].min())
        V, I, S = V[:first], I[:f], S[:SECTIONS]
    f, c, mat = S[COAT_SECTION]
    tri = I[f:f + c].reshape(-1, 3)
    P = V['p'].astype(float)
    A, B, C = P[tri[:, 0]], P[tri[:, 1]], P[tri[:, 2]]
    e1, e2 = B - A, C - A
    cidx = np.unique(tri)
    Pc = P[cidx]
    W = T.read('av_wfade_%s' % bk)[1]['p'].astype(float)
    cx, cz = float(W[:, 0].mean()), float(W[:, 2].mean())
    top = float(Pc[:, 1].max()) - TOP_IN
    angles = np.arange(-SIDE, SIDE + 1e-6, STEP)
    # each column: the coat skirt's hem there (the lowest height a ray still meets it) and its radius at each row
    cols = []
    for deg in angles:
        t = math.radians(deg)
        dirn = np.array([math.sin(t), 0.0, math.cos(t)])
        ys = np.arange(top, -0.70, -0.005)
        rs = np.array([ray_hits(np.array([cx, y, cz]), dirn, A, e1, e2) for y in ys])
        met = np.isfinite(rs)
        hem = float(ys[met].min()) if met.any() else np.nan
        cols.append((dirn, ys, rs, hem))
    hems = np.array([cl[3] for cl in cols])
    ok = np.isfinite(hems)   # (in a vent or a gap: from the columns either side)
    hems = np.interp(angles, angles[ok], hems[ok])
    pts = np.zeros((len(angles), ROWS, 3))
    for k, (dirn, ys, rs, _) in enumerate(cols):
        rows = np.linspace(top, hems[k] + HEM_IN, ROWS)
        met = np.isfinite(rs)
        for j, y in enumerate(rows):
            r = np.interp(y, ys[met][::-1], rs[met][::-1]) if met.any() else np.nan   # (ys run down: up for interp)
            pts[k, j] = [r, y, 0]
    rad = pts[:, :, 0]
    for j in range(ROWS):   # (gaps and the vent: the radius from the columns either side at that row)
        good = np.isfinite(rad[:, j])
        rad[:, j] = np.interp(angles, angles[good], rad[good, j])
    rad -= LGAP
    new = np.zeros(len(angles) * ROWS, dtype=V.dtype)
    near = np.zeros(len(new), dtype=int)
    plain = Pc[:, 1] > float(np.nanmax(hems)) + CLOTH_ABOVE   # (the coat skirt's plain cloth, above every hem band)
    for k, deg in enumerate(angles):
        t = math.radians(deg)
        for j in range(ROWS):
            i = k * ROWS + j
            p = np.array([cx + rad[k, j] * math.sin(t), pts[k, j, 1], cz + rad[k, j] * math.cos(t)])
            n = int(cidx[np.argmin(((Pc - p) ** 2).sum(axis=1))])   # (its bones: the nearest)
            cl = int(cidx[plain][np.argmin(((Pc[plain] - p) ** 2).sum(axis=1))])   # (its look: the nearest plain cloth)
            near[i] = n
            new[i] = V[n]
            new[i]['u0'] = V[cl]['u0']
            new[i]['c'] = V[cl]['c']
            new[i]['p'] = p.astype(np.float32)
            new[i]['n'] = np.array([math.sin(t), 0.0, math.cos(t)], np.float32)
            new[i]['u1'] = np.zeros(2, np.float32)
    base = len(V)
    idx = []
    for k in range(len(angles) - 1):
        for j in range(ROWS - 1):
            a, b, c2, e = base + k * ROWS + j, base + (k + 1) * ROWS + j, base + k * ROWS + j + 1, base + (k + 1) * ROWS + j + 1
            idx += [a, c2, b, b, c2, e]
    idx = np.array(idx, dtype='<u4').reshape(-1, 3)
    # (facing out, as the coat's outside does: wound so their normal points away from the middle)
    Q = np.concatenate([V['p'], new['p']]).astype(float)
    fn = np.cross(Q[idx[:, 1]] - Q[idx[:, 0]], Q[idx[:, 2]] - Q[idx[:, 0]])
    out = (Q[idx[:, 0]] + Q[idx[:, 1]] + Q[idx[:, 2]]) / 3 - np.array([cx, 0, cz])
    out[:, 1] = 0
    flip = np.einsum('ij,ij->i', fn, out) < 0
    idx[flip] = idx[flip][:, [0, 2, 1]]
    V2 = np.concatenate([V, new])
    I2 = np.concatenate([I, idx.ravel()]).astype('<u4')
    S2 = list(S) + [(len(I), idx.size, mat)]
    out_b = [b'SMDL' + struct.pack('<5I', ver, len(V2), len(I2), len(S2), nm), V2.tobytes(), I2.tobytes()]
    out_b += [struct.pack('<3I', *s) for s in S2]
    out_b.append(mats)
    open(os.path.join(T.ASSETS, name + '.mdl'), 'wb').write(b''.join(out_b))
    print('%s: a lining of %d points, %d triangles, %.0f..%.0f degrees, %.3f..%.3f m high, %.1f mm inside the coat skirt' % (
        name, len(new), len(idx), angles[0], angles[-1], float(hems.min()) + HEM_IN, top, LGAP * 1000))


if __name__ == '__main__':
    for b in 'mf':
        line(b)
