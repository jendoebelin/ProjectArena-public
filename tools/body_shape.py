"""THE MASCULINE SEAT, FULLER (0.3.27). The owner, 2026-11-28: the masculine characters' glutes "are not very nice";
then, of a first version reshaped to a measured statue's seat (astrobleem's patch): "the butt looks lumpy in game, i
like that it's bigger than the original but maybe we should have just made our original have larger lumps", and "The
fem booty looks more natural than these pointy butts". So our own seat, shaped after our own feminine body's: in each
body's hip frame, 0.7 of her seat's difference from ours (rounder and fuller low and outside, rolling under into the
thigh with no crease, the thighs' backs a little in: tools/measure_seat.py -> tools/body_seat_shape.npz), and a little
fuller over all (SEAT: a smooth dome over each glute, 1.2 cm). In the game's pictures against the measured statue's,
a dome alone and fuller shares of hers (2026-11-28), the one that read most natural and still bigger than ours.

One smooth displacement field over the masculine bind space (x across, +y up with the neck at 0, +z the back; the
hips' joints at y -0.549, x +-0.114), applied the same to the body and to everything worn over it, so every pair of
shorts, skirt, dress and hem moves with the skin and keeps its clearance (no clipping, no seams: the field is zero
above y -0.40, and in front). Each normal turns as the triangles round it turned (shape_mesh). Cloth hanging off the
body (a skirt, a dress, a kilt) moves out only as far as the fuller seat would reach it (tools/body_seat_shape.npz: our
body's own back surface, to tell the two apart), and inside a skirt every layer moves with its outer surface
(keep_layers). The field's machinery after astrobleem's patch; the shape our own.

  tools/build_body_parts.py  shapes the masculine body as it loads it (so every part it cuts comes out shaped)
  tools/import_pr25.py       shapes the masculine models it imports (LONG SHORTS, TENNIS SKIRT, KILT, VECTOR's and
                             NIGHTFORGE's shorts) and their skirts' radius tables
  PELURU's, the country kits  built from the shaped models (av_top_0_m, the qipao's and poodle skirt's), so shaped
  this script, once          0.3.27's committed masculine models: python -I tools/body_shape.py --apply. It keeps a
                             record (tools/body_shape_applied.json) and never shapes a file it has shaped before (a
                             generator that writes one again shapes it itself); a masculine model added later and
                             fitted to the old body is shaped by running it again. Then tools/line_tuxedo.py,
                             tools/tuck_under_tuxedo.py, tools/build_tennis_skirt.py and tools/make_lods.bat (the
                             TUXEDO's lining and own lower bodies made again over the shaped ones; the TENNIS SKIRT
                             made lighter, from 0.3.29)

Usage: python -I tools/body_shape.py --apply [--dry]   |   --profile (the body's seat before and after, as numbers)
"""
import glob
import hashlib
import json
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
RECORD = os.path.join(ROOT, 'tools', 'body_shape_applied.json')


def _g(t):
    return np.exp(-t * t)


def _ss(t):
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _back(z):
    """1 on the body's back (z >= +3 cm), fading to 0 by its sides (z -1 cm): nothing in front moves"""
    t = np.clip((z + 0.01) / 0.04, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


# a little fuller over all, on top of her shape: per side a round dome, its centre (x, y), its radii across, up
# (toward the waist) and down (toward the fold), and how far it pushes the back out at its middle (metres). Our seat
# is fullest 11 cm behind the hip joints at x 0.05, y -0.51..-0.54, and folds under at y -0.64; the two sides' domes
# are added, so the midline (x 0) is smooth: a rounded hollow between them, never a crease (2.5 cm of it alone, no
# share of hers, stood out high: a point of its own)
SEAT = dict(x=0.065, y=-0.550, rx=0.050, ry_up=0.060, ry_down=0.055, depth=0.012)

# our body's own back surface, measured (0.3.27): over each side's hip frame (a across in half hip-joint spacings, -1
# the midline; v up in thigh lengths from the hip joint), how far behind the hip joint it lies, in thigh lengths
_GRID = None


def _grid():
    global _GRID
    if _GRID is None:
        from scipy.interpolate import RectBivariateSpline
        from scipy.ndimage import distance_transform_edt
        from scipy.interpolate import RectBivariateSpline as _S
        g = np.load(os.path.join(ROOT, 'tools', 'body_seat_shape.npz'))
        shape_spline = _S(g['v'], g['a'], g['delta'].astype(float), kx=3, ky=3)
        # (where a ray missed it, beyond its sides: the nearest measured value)
        O = g['ours'].astype(float)
        bad = ~np.isfinite(O)
        idx = distance_transform_edt(bad, return_distances=False, return_indices=True)
        body = RectBivariateSpline(g['v'], g['a'], O[tuple(idx)], kx=1, ky=1)
        _GRID = (shape_spline, body, float(g['hip'][0]), float(g['hip'][1]), float(g['hip'][2]), float(g['half_w']),
                 float(g['thigh']), float(g['a'][0]), float(g['a'][-1]), float(g['v'][0]), float(g['v'][-1]))
    return _GRID


def seat(x, y):
    """the fuller seat's push out (metres) at bind-space x, y"""
    S = SEAT
    across = _g((x - S['x']) / S['rx']) + _g((x + S['x']) / S['rx'])
    dy = y - S['y']
    return S['depth'] * across * _g(dy / np.where(dy > 0, S['ry_up'], S['ry_down']))


def field(P):
    """D(P): the displacement (N x 3) at bind-space points P (N x 3)"""
    P = np.asarray(P, float)
    x, y, z = P[:, 0], P[:, 1], P[:, 2]
    s = np.abs(x)
    D = np.zeros_like(P)
    spline, body, hx, hy, hz, half_w, L, a0, a1, v0, v1 = _grid()
    a = (s - hx) / half_w
    v = (y - hy) / L
    inside = (a > a0) & (a < a1) & (v > v0) & (v < v1)
    d = seat(x, y) if SEAT['depth'] else np.zeros(len(P))
    gap = np.zeros(len(P))
    if inside.any():
        d[inside] += spline.ev(v[inside], a[inside]) * L   # (the feminine seat's shape: tools/measure_seat.py)
        gap[inside] = (z[inside] - hz) - body.ev(v[inside], a[inside]) * L   # (metres behind the old skin)
    # cloth on the skin (within 8 mm: the skin itself, shorts, a waistband) takes the shape; cloth hanging off it (a
    # skirt, a dress, a kilt: 2.5 cm and more) drapes over it, moving out only as far as the new seat would otherwise
    # come within 8 mm of it, and never in (its fold pressed into a hanging skirt was its first version's fault)
    tight = 1.0 - _ss((gap - 0.008) / 0.017)
    hang = np.maximum(0.0, d - (gap - 0.008))
    dz = tight * d + (1.0 - tight) * np.where(d > 0, hang, 0.0)
    D[:, 2] += dz * _back(z)
    # (nothing above y -0.40 or below -0.88, the legs' ends: the tops' collars and the arms are as they were)
    D *= (np.clip((-0.40 - y) / 0.02, 0, 1) * np.clip((y + 0.88) / 0.02, 0, 1))[:, None]
    return D


def shape(P):
    """the points moved"""
    P = np.asarray(P, float)
    return P + field(P)


def vertex_normals(P, tris):
    """geometric normals (area-weighted, over the vertices at one place: a seam's two sides one surface)"""
    fn = np.cross(P[tris[:, 1]] - P[tris[:, 0]], P[tris[:, 2]] - P[tris[:, 0]])
    _, grp = np.unique(np.round(P * 2e4).astype(np.int64), axis=0, return_inverse=True)
    grp = grp.ravel()
    acc = np.zeros((grp.max() + 1, 3))
    for k in range(3):
        np.add.at(acc, grp[tris[:, k]], fn)
    G = acc[grp]
    return G / np.maximum(np.linalg.norm(G, axis=1, keepdims=True), 1e-12)


LAYER_NA, LAYER_DY, LAYER_IN, LAYER_TOL = 144, 0.005, 0.003, 0.001   # (keep_layers' cells: 2.5 degrees round, 5 mm high)
LAYER_SKIN = 0.0003   # (keep_layers: a point this far under the outer surface is under it, not on it)


def tightness(P):
    """field()'s own measure: 1 for cloth on the skin (within 8 mm of the old skin), 0 for cloth hanging off it"""
    _, body, hx, hy, hz, half_w, L, a0, a1, v0, v1 = _grid()
    a = (np.abs(P[:, 0]) - hx) / half_w
    v = (P[:, 1] - hy) / L
    inside = (a > a0) & (a < a1) & (v > v0) & (v < v1)
    gap = np.zeros(len(P))
    if inside.any():
        gap[inside] = (P[inside, 2] - hz) - body.ev(v[inside], a[inside]) * L
    return 1.0 - _ss((gap - 0.008) / 0.017)


def keep_layers(P, Q):
    """inside a skirt, everything under its outer surface moves as that surface does (0.3.27; in the game's pictures
    the TENNIS SKIRT's own shorts, on the skin, moved out with the seat by the whole of the field and came up through
    the skirt hanging over them, which moved out only where the seat would reach it: a patch of the shorts' colour on
    the skirt's back; the KILT the same; and loose shorts under a skirt, hanging cloth themselves, moved out more than
    the skirt further off). For a skirt or a swinging dress (shape_mesh's skirt: a model with a .swish): round the
    hips' axis in slices LAYER_NA round and LAYER_DY high, from the hanging cloth's (field()'s not tight) hem to its
    top, the outer surface is its outermost hanging point there; a point more than LAYER_IN under it (the shorts, the
    legs' skin, a pleat's inner fold) takes that point's move, so every layer keeps its distance under the skirt and
    the pleats their depth. The outer surface, below the hem and every other model as the field put them (keeping
    such points still, or pulling them in to the clearance they had, left specks and dented curved surfaces:
    NIGHTFORGE's shorts, a streak on VECTOR's). P before, Q after -> Q"""
    from scipy.ndimage import maximum_filter, minimum_filter
    _, body, hx, hy, hz, half_w, L, a0, a1, v0, v1 = _grid()
    Q = Q.copy()
    region = (P[:, 1] < -0.38) & (P[:, 1] > -0.90) & (P[:, 2] > hz - 0.03)
    t = tightness(P)
    hang = np.flatnonzero(region & (t < 0.5))
    if not len(hang):
        return Q
    ny = int(round(0.52 / LAYER_DY)) + 1

    def cells(A):
        a = ((np.arctan2(A[:, 0], A[:, 2] - hz) / (2 * np.pi) + 0.5) * LAYER_NA).astype(int) % LAYER_NA
        j = np.clip(((A[:, 1] + 0.90) / LAYER_DY).astype(int), 0, ny - 1)
        return a, j, np.hypot(A[:, 0], A[:, 2] - hz)

    # the outer surface: each cell's outermost hanging point, its radius and its move (cells without one: from the
    # nearest above or below in the slice, then the slices either side)
    ha, hj, hr = cells(P[hang])
    order = np.lexsort((hr, hj, ha))   # (the last of each cell: its outermost)
    ka, kj = ha[order], hj[order]
    last = np.r_[(ka[1:] != ka[:-1]) | (kj[1:] != kj[:-1]), True]
    top = hang[order[last]]
    rmax = np.full((LAYER_NA, ny), np.nan)
    move = np.full((LAYER_NA, ny, 3), np.nan)
    rmax[ka[last], kj[last]] = hr[order[last]]
    move[ka[last], kj[last]] = Q[top] - P[top]
    lo, hi = np.full(LAYER_NA, np.inf), np.full(LAYER_NA, -np.inf)
    np.minimum.at(lo, ha, P[hang, 1])
    np.maximum.at(hi, ha, P[hang, 1])
    lo, hi = minimum_filter(lo, size=5, mode='wrap'), maximum_filter(hi, size=5, mode='wrap')
    jj = np.arange(ny)
    for a in range(LAYER_NA):
        ok = np.isfinite(rmax[a])
        if ok.sum() >= 1:
            rmax[a] = np.interp(jj, jj[ok], rmax[a, ok])
            for k in range(3):
                move[a, :, k] = np.interp(jj, jj[ok], move[a, ok, k])
    for a in range(LAYER_NA):   # (a slice with no hanging cloth: its neighbours')
        if not np.isfinite(rmax[a]).any():
            for d in range(1, LAYER_NA // 2):
                for b in ((a - d) % LAYER_NA, (a + d) % LAYER_NA):
                    if np.isfinite(rmax[b]).any():
                        rmax[a], move[a] = rmax[b], move[b]
                        break
                if np.isfinite(rmax[a]).any():
                    break
    idx = np.flatnonzero(region)
    a, j, r = cells(P[idx])
    y = P[idx, 1]
    inside = (y > lo[a] + LAYER_TOL) & (y < hi[a]) & np.isfinite(rmax[a, j]) & (r < rmax[a, j] - LAYER_IN)
    k = idx[inside]
    Q[k] = P[k] + move[a[inside], j[inside]]
    # and a point just under it (within LAYER_IN) moves out no further than it does there: the shorts under the TENNIS
    # SKIRT and the KILT, 1-2 mm under the cloth where it lies over the seat, came through it in the game's pictures
    # (the fuller seat, 2026-11-28: the skin's shorts moved out by the field, the cloth over them less)
    near = (y > lo[a] + LAYER_TOL) & (y < hi[a]) & np.isfinite(rmax[a, j]) & ~inside & (r < rmax[a, j] - LAYER_SKIN)
    if near.any():
        kn, an, jn = idx[near], a[near], j[near]
        u = np.stack([P[kn, 0], np.zeros(len(kn)), P[kn, 2] - hz], 1)
        u /= np.maximum(np.linalg.norm(u, axis=1, keepdims=True), 1e-9)
        out_own = ((Q[kn] - P[kn]) * u).sum(1)
        out_top = (move[an, jn] * u).sum(1)
        over = out_own > out_top
        Q[kn[over]] = P[kn[over]] + move[an[over], jn[over]]
    return Q


def _raycast_out(Ptri, O, hz, bins=(0.02, 0.005), own=None, tri_v=None):
    """rays out from the hips' axis (x 0, z hz), level, from each point O: each one's first triangle (t, its index;
    inf and -1 where none). The triangles binned by angle round the axis and height (bins: radians, metres), so each
    ray is tried only against those over its own bin; own (a vertex per ray) with tri_v (each triangle's vertices):
    the triangles round that vertex skipped"""
    def ang(X):
        return np.arctan2(X[..., 0], X[..., 2] - hz)
    ba, by = bins
    ta, ty = ang(Ptri), Ptri[..., 1]
    ok = (ta.max(1) - ta.min(1)) < np.pi   # (none across the front's wrap: the field moves nothing there)
    T, I = np.full(len(O), np.inf), np.full(len(O), -1)
    if not ok.any():
        return T, I
    a0, a1 = np.floor(ta.min(1) / ba).astype(int), np.floor(ta.max(1) / ba).astype(int)
    y0, y1 = np.floor(ty.min(1) / by).astype(int), np.floor(ty.max(1) / by).astype(int)
    na, ny = int((a1 - a0)[ok].max()) + 1, int((y1 - y0)[ok].max()) + 1
    keys, owner = [], []
    for da in range(na):
        for dy in range(ny):
            m = ok & (a0 + da <= a1) & (y0 + dy <= y1)
            keys.append((a0[m] + da) * 100003 + (y0[m] + dy))
            owner.append(np.flatnonzero(m))
    keys, owner = np.concatenate(keys), np.concatenate(owner)
    order = np.argsort(keys, kind='stable')
    keys, owner = keys[order], owner[order]
    rk = np.floor(ang(O) / ba).astype(int) * 100003 + np.floor(O[:, 1] / by).astype(int)
    D = np.stack([O[:, 0], np.zeros(len(O)), O[:, 2] - hz], 1)
    D /= np.maximum(np.linalg.norm(D, axis=1, keepdims=True), 1e-9)
    ro = np.argsort(rk, kind='stable')
    uk, start = np.unique(rk[ro], return_index=True)
    ends = np.r_[start[1:], len(ro)]
    lo, hi = np.searchsorted(keys, uk, 'left'), np.searchsorted(keys, uk, 'right')
    for k in range(len(uk)):
        if lo[k] == hi[k]:
            continue
        rays, cand = ro[start[k]:ends[k]], owner[lo[k]:hi[k]]
        A, B, C = Ptri[cand, 0], Ptri[cand, 1], Ptri[cand, 2]
        e1, e2 = B - A, C - A
        o, d = O[rays][:, None], D[rays][:, None]
        pv = np.cross(d, e2[None])
        det = (e1[None] * pv).sum(-1)
        good = np.abs(det) > 1e-14
        inv = np.where(good, 1 / np.where(good, det, 1), 0)
        tv = o - A[None]
        u = (tv * pv).sum(-1) * inv
        qv = np.cross(tv, e1[None])
        v = (d * qv).sum(-1) * inv
        t = np.where(good & (u >= 0) & (v >= 0) & (u + v <= 1), (e2[None] * qv).sum(-1) * inv, np.inf)
        t = np.where(t > 0, t, np.inf)
        if own is not None:
            t = np.where((tri_v[cand][None] == own[rays][:, None, None]).any(-1), np.inf, t)
        j = t.argmin(1)
        tt = t[np.arange(len(rays)), j]
        T[rays] = tt
        I[rays] = np.where(np.isfinite(tt), cand[j], -1)
    return T, I


COVER_REACH = 0.04   # (keep_covered: cloth over a point within 4 cm; the point's own triangles skipped)


def keep_covered(P, Q, tris):
    """in a skirt, a point under the model's own cloth before stays under it: looking out from the hips' axis, a
    point with cloth over it (within COVER_REACH) that has none after takes that cloth's move (the TENNIS SKIRT's and
    the KILT's built-in shorts came through in a J under the waistband, where the skirt lies close over the seat and
    its large triangles hold no vertex over every shorts vertex, so keep_layers' cells missed them). P, Q -> Q"""
    _, _, hx, hy, hz, half_w, L, a0, a1, v0, v1 = _grid()
    Q = Q.copy()
    idx = np.flatnonzero((np.linalg.norm(Q - P, axis=1) > 1e-7) & (P[:, 1] < -0.36) & (P[:, 1] > -0.95)
                         & (P[:, 2] > hz - 0.03))
    if not len(idx):
        return Q
    c = P[tris].mean(1)
    near = np.flatnonzero((c[:, 1] < -0.33) & (c[:, 1] > -0.98) & (c[:, 2] > hz - 0.07))

    tv = tris[near]
    t0, i0 = _raycast_out(P[tv], P[idx], hz, own=idx, tri_v=tv)
    covered = t0 < COVER_REACH
    for _ in range(2):   # (a cloth point moved back may have been another's cover)
        t1, _ = _raycast_out(Q[tv], Q[idx], hz, own=idx, tri_v=tv)
        lost = covered & ~(t1 < COVER_REACH)
        if not lost.any():
            break
        k = idx[lost]
        cover = tris[near[i0[lost]]]   # (the cloth's triangle over it: its three points' move)
        Q[k] = P[k] + (Q[cover] - P[cover]).mean(1)
    return Q


def shape_mesh(P, N, tris, skirt=False):
    """a mesh's points moved, and each normal turned as the surface round it turned (its geometric normal before
    and after: the triangles' own slope, not the field's at the vertex, which has detail finer than they are; the
    authored normal's own shading kept); skirt: everything under its outer surface moved as that is (keep_layers), and nothing under its cloth
    coming out through it (keep_covered).

    A skirt's points are shaped one per place (0.3.29): PR #25's TENNIS SKIRT and KILT give each quad its own copy of
    every corner, and keep_covered, skipping only the triangles of a point's own copy, found its twins' quads round it
    as cloth over it, so the copies of one point took different moves and the masculine skirts opened cracks up to
    1.4 cm wide over the seat, their inside showing through the pleats (the owner, 2026-12-04, in the avatar builder:
    "some spots from possible clipping under it in the masculine body build"). Every copy now takes its place's move"""
    P = np.asarray(P, float)
    if skirt:
        _, first, place = np.unique(P, axis=0, return_index=True, return_inverse=True)
        place = place.ravel()
        W = P[first]
        Q = keep_covered(W, keep_layers(W, shape(W)), place[np.asarray(tris)])[place]
    else:
        Q = shape(P)
    moved = np.linalg.norm(Q - P, axis=1) > 1e-7
    N = np.asarray(N, float).copy()
    if moved.any():
        g0, g1 = vertex_normals(P, tris), vertex_normals(Q, tris)
        v = np.cross(g0, g1)
        c = (g0 * g1).sum(1)
        ok = moved & (c > -0.9) & (np.linalg.norm(g0, axis=1) > 0.5) & (np.linalg.norm(g1, axis=1) > 0.5)
        n = N[ok]
        vv, cc = v[ok], c[ok][:, None]
        n = n + np.cross(vv, n) + np.cross(vv, np.cross(vv, n)) / (1 + cc)   # (Rodrigues: g0 onto g1)
        N[ok] = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    return Q, N, moved


def shape_mdl_bytes(b, skirt=False):
    """a model file (bytes): its vertices' positions and normals shaped (skirt: a skirt or a swinging dress, shape_mesh).
    -> (bytes, vertices moved)"""
    b = bytearray(b)
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    stride = 52 if ver >= 3 else 44
    raw = np.frombuffer(bytes(b[24:24 + nv * stride]), np.uint8).reshape(nv, stride)
    f = raw[:, :24].copy().view('<f4').reshape(nv, 6).astype(float)
    tris = np.frombuffer(bytes(b[24 + nv * stride:24 + nv * stride + ni * 4]), '<u4').reshape(-1, 3).astype(np.int64)
    Q, Nn, moved = shape_mesh(f[:, :3], f[:, 3:6], tris, skirt)
    out = raw.copy()
    out[:, :24] = np.concatenate([Q, Nn], 1).astype('<f4').view(np.uint8).reshape(nv, 24)
    out[~moved] = raw[~moved]   # (an unmoved vertex keeps its exact bytes)
    b[24:24 + nv * stride] = out.tobytes()
    return bytes(b), int(moved.sum())


def shape_swish_bytes(b):
    """a skirt's .swish: the body's radius at each height and angle (render.cpp swishRadius) out as far as the shaped
    body now comes, so the swinging cloth keeps clear of it"""
    b = bytearray(b)
    assert b[:4] == b'SWSH'
    kind, waist, hem, cx, cz, maxd, y0, dy, rows, cols = struct.unpack_from('<I7f2I', b, 4)
    off = 4 + struct.calcsize('<I7f2I')
    R = np.frombuffer(bytes(b[off:off + rows * cols * 4]), '<f4').reshape(rows, cols).astype(float)
    ys = y0 + dy * np.arange(rows)
    th = 2 * np.pi * np.arange(cols) / cols
    Y, TH = np.meshgrid(ys, th, indexing='ij')
    # the point the table names: (atan(e.x, -e.z) = theta: e = r (sin, -cos))
    P = np.stack([cx + R * np.sin(TH), Y, cz - R * np.cos(TH)], -1).reshape(-1, 3)
    Q = shape(P)
    R2 = np.hypot(Q[:, 0] - cx, Q[:, 2] - cz).reshape(rows, cols)
    R2 = np.maximum(R, R2)   # (only ever out: a skirt never sinks into what was body)
    b[off:off + rows * cols * 4] = R2.astype('<f4').tobytes()
    return bytes(b), float((R2 - R).max())


def masculine_files():
    """every masculine model (and skirt table) with geometry where the field moves things"""
    out = []
    for f in sorted(glob.glob(os.path.join(ASSETS, 'av_*.mdl'))):
        n = os.path.basename(f)[:-4]
        if not n.endswith('_m'):
            continue
        out.append(f)
        sw = f[:-4] + '.swish'
        if os.path.exists(sw):
            out.append(sw)
    return out


def sha(b):
    return hashlib.sha1(b).hexdigest()


def apply(dry=False):
    rec = json.load(open(RECORD)) if os.path.exists(RECORD) else {}
    changed = 0
    for f in masculine_files():
        rel = os.path.relpath(f, ROOT).replace(os.sep, '/')
        b = open(f, 'rb').read()
        if rel in rec:
            continue   # (shaped once already: never twice; a generator that writes it again shapes it itself)
        if f.endswith('.swish'):
            nb, most = shape_swish_bytes(b)
            what = 'radius up to +%.1f mm' % (most * 1000)
            if most < 1e-6:
                continue
        else:
            nb, moved = shape_mdl_bytes(b, os.path.exists(f[:-4] + '.swish'))
            what = '%d vertices moved' % moved
            if not moved:
                continue
        print('  %-24s %s' % (os.path.basename(f), what))
        changed += 1
        if not dry:
            open(f, 'wb').write(nb)
            rec[rel] = sha(nb)
    if not dry:
        json.dump(dict(sorted(rec.items())), open(RECORD, 'w'), indent=1)
    print('%d files %s' % (changed, 'would change' if dry else 'shaped'))


def profile():
    """the masculine body's seat along each glute's centre line, before and after (build/open_src/body_q)"""
    d = np.load(os.path.join(ROOT, 'build', 'open_src', 'body_q', 'body_masc.npz'))
    P = d['pos'].astype(float)
    Q = shape(P)
    for name, A in (('before', P), ('after', Q)):
        sel = (np.abs(np.abs(A[:, 0]) - 0.075) < 0.02) & (A[:, 2] > 0) & (A[:, 1] < -0.40) & (A[:, 1] > -0.80)
        rows = sorted(zip(A[sel, 1], A[sel, 2]), reverse=True)
        print(name + ': ' + '  '.join('y%+.3f z%+.3f' % r for r in rows[::2]))


if __name__ == '__main__':
    if '--profile' in sys.argv:
        profile()
    elif '--apply' in sys.argv:
        apply(dry='--dry' in sys.argv)
    else:
        print(__doc__)
