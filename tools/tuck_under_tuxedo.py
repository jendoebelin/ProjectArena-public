"""THE TUXEDO'S OWN LOWER BODIES (0.3.27; the owner, 2026-11-28, in the asset viewer: "this tuxedo overlaps some lower
body outfits and clips into the jacket, the tennis skirt is very pronounced in the effect").

PELURU TUXEDO (SUIT 17) wears a coat skirt right round the hips: from the waist to just below it at the front and to
mid-thigh at the back, its tails. Every LOWER BODY is wider than it at the hips and came through it, by up to 1.6 cm on
the masculine body and 3.2 cm on the feminine (the TENNIS SKIRT and the KILT the most, flaring out under the tails).

This makes av_sbottom_17_<1-6>_<m|f>, the drawList's LOWER BODY under the TUXEDO (as VECTOR and NIGHTFORGE have their
own shorts): each lower body with what the coat covers kept inside it, GAP inside the coat's inner surface at that
height and way round; below the coat's hem it comes out from under it, flaring out no faster than SLOPE over BAND, then
as it was. The skirts' swing (UV1.x, render.cpp uSwish) none under the coat and back to its own over BAND below the
hem, so a swinging skirt doesn't come through the tails; their .swish copied (the body's shape is the same).
(The TENNIS SKIRT's, from 0.3.29: tools/build_tennis_skirt.py, with tuck() here on the full skirt before it's made
lighter; this leaves it be.)
(Then, from a player in the avatar builder, the feminine TENNIS SKIRT still showing over the hips: through the coat
skirt's vent and the gaps between its panels, not through the cloth. tools/line_tuxedo.py lines the coat; run it first,
then this, which keeps each LOWER BODY inside the lining too, DEEP inside it from DEEP_OVER above the hem.)

And av_top_17s_<m|f>: the TUXEDO without its coat skirt (its tails and their lining: the sections wholly below
SKIRT_TOP), the jacket ending at the waist. The game draws it with the HOPLITE PTERUGES, whose leather strips are a skirt
of their own (the owner, 2026-11-30: "The tuxedo outer part just looks odd when we add other lower bottoms, can we
maybe remove it with the hoplite skirt?").

Writes the models (then their .lod: build/tools/make_lods.exe). Run it again: the same models.

Usage: python -I tools/tuck_under_tuxedo.py
"""
import math
import os
import shutil
import struct

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
DT = [('p', '<f4', 3), ('n', '<f4', 3), ('u0', '<f4', 2), ('u1', '<f4', 2), ('c', 'u1', 4), ('bi', 'u1', 4), ('bw', 'u1', 4)]
SKIN = 4                 # (the skin's MAT channel)
SUIT = 17                # PELURU TUXEDO
TENNIS = 5               # the TENNIS SKIRT: tools/build_tennis_skirt.py makes its own
NA, DY = 72, 0.01        # the coat's table: 5 degrees round, 1 cm high
GAP = 0.004              # inside the coat's inner surface (at its hem)
DEEP, DEEP_OVER = 0.02, 0.03   # further up under the coat: this far inside it, reached this far above the hem
BAND, SLOPE = 0.04, 0.6  # below the hem: out from under it no faster than this, over this far
SKIRT_TOP = -0.30        # the coat skirt's sections lie wholly below this (bind y; the jacket reaches the waist, -0.44)
EDGE_STEP = 0.002        # (coat()'s hem: a point every 2 mm along the coat's faces' edges)


def read(name):
    d = bytearray(open(os.path.join(ASSETS, name + '.mdl'), 'rb').read())
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    V = np.frombuffer(bytes(d), dtype=DT, count=nv, offset=24).copy()
    o = 24 + nv * 52
    I = np.frombuffer(bytes(d), '<u4', count=ni, offset=o)
    o += ni * 4
    S = [struct.unpack_from('<3I', d, o + 12 * k) for k in range(ns)]
    o += ns * 12
    chan = [(struct.unpack_from('<I', d, o + 172 * i + 40)[0] >> 8) & 15 for i in range(nm)]
    return d, V, I, S, chan


def smooth(x):
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3 - 2 * x)


def coat(bk):
    """the coat's inner radius in each (way round, height) cell, its hem each way round, and the middle it's round.

    The hem as low as the coat's faces reach, not only their corners (0.3.29): a long face over a way round with no
    corner of its own low down left the hem there high (the masculine coat's by 3.7 cm at its back, beside the vent,
    and by 19 cm at the front where its two sides meet; the feminine's by up to 8 cm), and a lower body came out from
    under it there while the coat still covered it: tabs of the TENNIS SKIRT through the coat's hem, the KILT at the
    front of the waist. The lowest a face reaches each way round is on its edges (a point every EDGE_STEP along
    them). (The inner radius from the corners still: from points over the faces it found the shirt under the jacket at
    the waist, 4 cm further in, and would pinch every lower body in under the jacket's front)"""
    _, V, I, S, chan = read('av_top_%d_%s' % (SUIT, bk))
    tris = np.concatenate([I[f:f + c] for f, c, m in S if chan[m] != SKIN]).reshape(-1, 3)
    P = V['p'][np.unique(tris)].astype(float)
    W = read('av_wfade_%s' % bk)[1]['p'].astype(float)
    cx, cz = float(W[:, 0].mean()), float(W[:, 2].mean())

    def way_round(X):
        return ((np.arctan2(X[:, 0] - cx, X[:, 2] - cz) / (2 * math.pi) + 0.5) * NA).astype(int) % NA

    a = way_round(P)
    r = np.hypot(P[:, 0] - cx, P[:, 2] - cz)
    y0 = -0.70
    ny = int(round(0.45 / DY))
    inner = np.full((NA, ny), np.nan)
    for k in range(NA):
        sel = a == k
        for j in range(ny):
            s = sel & (P[:, 1] >= y0 + j * DY) & (P[:, 1] < y0 + (j + 1) * DY)
            if s.any():
                inner[k, j] = r[s].min()
    ends = np.concatenate([tris[:, [0, 1]], tris[:, [1, 2]], tris[:, [2, 0]]])
    A, B = V['p'][ends[:, 0]].astype(float), V['p'][ends[:, 1]].astype(float)
    steps = np.maximum(1, np.ceil(np.linalg.norm(B - A, axis=1) / EDGE_STEP).astype(int))
    edge = np.repeat(np.arange(len(ends)), steps + 1)
    t = (np.arange(len(edge)) - np.repeat(np.cumsum(steps + 1) - (steps + 1), steps + 1)) / steps[edge]
    E = A[edge] + (B - A)[edge] * t[:, None]
    hem = np.full(NA, np.nan)
    np.fmin.at(hem, way_round(E), E[:, 1])
    # (empty cells from their neighbours round the way, then up and down)
    for _ in range(NA):
        if not np.isnan(inner).any():
            break
        for k in range(NA):
            for j in range(ny):
                if np.isnan(inner[k, j]):
                    n = [inner[(k + dk) % NA, j] for dk in (-1, 1)] + [inner[k, jj] for jj in (j - 1, j + 1) if 0 <= jj < ny]
                    n = [x for x in n if not np.isnan(x)]
                    if n:
                        inner[k, j] = min(n)
    for k in range(NA):
        if np.isnan(hem[k]):
            hem[k] = np.nanmin(hem)
    return inner, hem, cx, cz, y0


def limit(inner, hem, y0, a, y):
    """how far out a lower body may be here: inside the coat where it covers, out from under its hem below"""
    ny = inner.shape[1]
    h = hem[a]
    yy = np.maximum(y, h)
    j = np.clip((yy - y0) / DY - 0.5, 0, ny - 1.001)
    j0 = j.astype(int)
    f = j - j0
    gap = GAP + (DEEP - GAP) * smooth((y - h) / DEEP_OVER)   # (deeper the further up under the coat)
    r = inner[a, j0] * (1 - f) + inner[a, j0 + 1] * f - gap
    below = h - y
    lim = np.where(below > 0, r + below * SLOPE, r)
    lim = np.where(below > BAND, np.inf, lim)
    return lim


def without_skirt(bk):
    """av_top_17s_<bk>: the coat's model less the sections lying wholly below SKIRT_TOP (its skirt and the skirt's
    lining), the points they alone used taken out too"""
    d, V, I, S, chan = read('av_top_%d_%s' % (SUIT, bk))
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    keep = [(f, c, m) for f, c, m in S if V['p'][I[f:f + c], 1].max() >= SKIRT_TOP]
    tris = np.concatenate([I[f:f + c] for f, c, m in keep])
    used = np.unique(tris)
    remap = np.full(nv, -1, np.int64)
    remap[used] = np.arange(len(used))
    out = bytearray(b'SMDL' + struct.pack('<5I', ver, len(used), len(tris), len(keep), nm))
    out += V[used].tobytes()
    at = 0
    idx, secs = [], []
    for f, c, m in keep:
        idx.append(remap[I[f:f + c]].astype('<u4'))
        secs.append(struct.pack('<3I', at, c, m))
        at += c
    out += np.concatenate(idx).tobytes() + b''.join(secs)
    o = 24 + nv * 52 + ni * 4 + ns * 12
    out += d[o:o + nm * 172]   # (the materials, all of them: the sections keep their indices)
    open(os.path.join(ASSETS, 'av_top_%ds_%s.mdl' % (SUIT, bk)), 'wb').write(bytes(out))
    print('av_top_%ds_%s       %d of %d sections, %d points, %d triangles (no coat skirt)' % (
        SUIT, bk, len(keep), len(S), len(used), len(tris) // 3))


def tuck(V, inner, hem, cx, cz, y0, swung):
    """a lower body's points (V, changed here) kept inside the coat (coat()'s table), out from under its hem below; a
    swinging skirt's swing none under the coat. Which points moved, and by how far"""
    P = V['p'].astype(float)
    a = ((np.arctan2(P[:, 0] - cx, P[:, 2] - cz) / (2 * math.pi) + 0.5) * NA).astype(int) % NA
    r = np.hypot(P[:, 0] - cx, P[:, 2] - cz)
    lim = limit(inner, hem, y0, a, P[:, 1])
    out = r > lim
    k = np.where(out, lim / np.maximum(r, 1e-6), 1.0)
    V['p'][:, 0] = (cx + (P[:, 0] - cx) * k).astype(np.float32)
    V['p'][:, 2] = (cz + (P[:, 2] - cz) * k).astype(np.float32)
    if swung:   # (no swing under the coat; its own again BAND below the hem)
        w = smooth((hem[a] - P[:, 1]) / BAND)
        V['u1'][:, 0] = (V['u1'][:, 0] * w).astype(np.float32)
        V['u1'][out, 1] = 0.0   # (tucked in: no room kept from the body)
    return out, np.where(out, r - lim, 0.0)


def main():
    for bk in 'mf':
        without_skirt(bk)
        inner, hem, cx, cz, y0 = coat(bk)
        for low in range(1, 7):
            if low == TENNIS:
                continue   # (tools/build_tennis_skirt.py: this fit, on the full skirt before it's made lighter)
            src, dst = 'av_bottom_%d_%s' % (low, bk), 'av_sbottom_%d_%d_%s' % (SUIT, low, bk)
            d, V, I, S, chan = read(src)
            swung = os.path.exists(os.path.join(ASSETS, src + '.swish'))
            out, by = tuck(V, inner, hem, cx, cz, y0, swung)
            if swung:
                shutil.copyfile(os.path.join(ASSETS, src + '.swish'), os.path.join(ASSETS, dst + '.swish'))
            d[24:24 + len(V) * 52] = V.tobytes()
            open(os.path.join(ASSETS, dst + '.mdl'), 'wb').write(bytes(d))
            print('%-20s %5d of %5d points kept inside the coat (by up to %.1f cm)%s' % (
                dst, int(out.sum()), len(V), float(by.max()) * 100, ', its swing' if swung else ''))


if __name__ == '__main__':
    main()
