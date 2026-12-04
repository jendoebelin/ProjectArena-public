"""MOHAWK's crest down to the hairline (0.3.28; the owner, 2026-11-30, in the builder's mirror: "i didn't realize the
front of the mohawk wasn't connected").

The crest (tools/blender/make_avatar.py: flat tapered tufts along the middle of the head, raked back) was made to start
at the old heads' hairline. On the bodies and heads of 0.3.22 (PR #25) the buzzed shell under it was fitted down to the
new hairline but the crest wasn't: its first tuft stood 4-5 cm up and back from the forehead, and the shell's front
edge rose to it in a V, bare scalp in both. Here, on the game's own model:

  the shell: the V closed. Its front edge across the middle (|x| < EDGE_X) goes down to the hairline beside it, the
             shell over the first SPREAD degrees behind the edge stretched to follow, everything kept its height off
             the scalp (the outermost of every face's head, av_bhead_<body>*)
  the crest: tufts on down to the hairline, copies of its first one (with its tip), one every STEP degrees round the
             head's centre as the crest's own spacing, each a little smaller toward the forehead (SHRINK a tuft, no
             less than SMALLEST), rooted as deep in the scalp as the first. Their weights, UVs and baked shading are
             the first tuft's, so they swing with the crest's front (av_hair_4_*.swing, unchanged)

Run once (it finds the crest already down to the hairline and stops if run again):

    python -I tools/fill_mohawk_front.py      (then tools/make_lods.bat)
"""
import math
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
sys.path.insert(0, os.path.join(ROOT, 'tools'))
from taper_hair_tips import islands  # noqa: E402

EYE = {'m': np.array([0.0, 0.17797, -0.11099]), 'f': np.array([0.0, 0.17103, -0.10375])}   # avatar_bodies.inc kBodyBind
EDGE_X = 0.030        # the shell's edge brought down across the middle this far each side (m)
SPREAD = 30.0         # over this much of the shell behind its edge (degrees round the centre)
STEP = 5.0            # the crest's spacing (degrees)
SHRINK, SMALLEST = 0.08, 0.6
HAIRLINE_MARGIN = 2.0  # the last tuft this far behind the hairline (degrees)
ST = 52


def read(path):
    b = open(path, 'rb').read()
    assert b[:4] == b'SMDL', path
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    assert ver >= 3
    V = np.frombuffer(b, np.uint8, nv * ST, 24).reshape(nv, ST).copy()
    I = np.frombuffer(b, '<u4', ni, 24 + nv * ST).copy()
    rest = b[24 + nv * ST + ni * 4:]
    return dict(ver=ver, ns=ns, nm=nm, V=V, I=I, rest=rest)


def pos(V):
    return V[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)


def nrm(V):
    return V[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)


def yz_angle(P, C):   # (round the head's centre in the y-z plane: 0 straight ahead, 90 straight up, 180 behind,
    d = P - C        #  on to 270 under: the crest's nape end isn't taken for its front)
    a = np.degrees(np.arctan2(d[..., 1], -d[..., 2]))
    return np.where(a < -90, a + 360, a), np.hypot(d[..., 1], d[..., 2])


def scalp(sex, C):
    """the outermost of every face's head round the centre: rho(x, angle) in the y-z plane"""
    pts = []
    n = 8   # (points over each triangle: the top of a head is a few big triangles, its own points 20 degrees apart)
    bary = np.array([(a / n, b / n, 1 - (a + b) / n) for a in range(n + 1) for b in range(n + 1 - a)])
    for fn in sorted(os.listdir(ASSETS)):
        if fn.startswith('av_bhead_' + sex) and fn.endswith('.mdl'):
            b = open(os.path.join(ASSETS, fn), 'rb').read()
            if b[:4] != b'SMDL':
                continue
            ver, nv, ni = struct.unpack_from('<3I', b, 4)
            st = 52 if ver >= 3 else 44
            P = np.frombuffer(b, np.uint8, nv * st, 24).reshape(nv, st)[:, :12].copy().view('<f4').reshape(-1, 3)
            T = np.frombuffer(b, '<u4', ni, 24 + nv * st).reshape(-1, 3).astype(np.int64)
            S = np.einsum('sk,tkd->tsd', bary, P.astype(np.float64)[T]).reshape(-1, 3) - EYE[sex]
            pts.append(S[(np.abs(S[:, 0]) < 0.07) & (S[:, 1] > C[1] - 0.02)])   # (the top front: all that's asked)
    assert pts, 'no heads'
    H = np.concatenate(pts)
    ang, rho = yz_angle(H, C)

    def at(x, a):
        x, a = np.broadcast_arrays(np.asarray(x, float), np.asarray(a, float))
        out = np.zeros(x.shape)
        for k in np.ndindex(x.shape):
            for wx, wa in ((0.006, 2.5), (0.012, 5.0), (0.03, 10.0)):   # (wider where a head is sparse)
                s = (np.abs(H[:, 0] - x[k]) < wx) & (np.abs(ang - a[k]) < wa)
                if s.any():
                    out[k] = rho[s].max()
                    break
            else:
                raise ValueError('no head round x %.3f, %.1f degrees' % (x[k], a[k]))
        return out
    return at


def fill(sex):
    path = os.path.join(ASSETS, 'av_hair_4_%s.mdl' % sex)
    m = read(path)
    V, I = m['V'], m['I']
    swing = open(os.path.join(ASSETS, 'av_hair_4_%s.swing' % sex)).read().split('\n')
    C = np.array([float(v) for v in next(ln for ln in swing if ln.startswith('centre')).split()[1:4]])
    P = pos(V)
    comp = islands(P, I.reshape(-1, 3))
    ids, cnt = np.unique(comp, return_counts=True)
    cap = ids[cnt.argmax()]
    UV = V[:, 24:32].copy().view('<f4').reshape(-1, 2)
    tufts, tips = [], []
    for c in ids:
        if c == cap:
            continue
        idx = np.nonzero(comp == c)[0]
        (tufts if np.ptp(UV[idx, 1]) > 0.5 else tips).append(idx)
    ang, rho = yz_angle(P, C)
    base_of = {}
    for idx in tufts:
        k = idx[np.argmin(np.linalg.norm(P[idx] - C, axis=1))]
        base_of[idx[0]] = (ang[k], P[k])
    tufts.sort(key=lambda idx: base_of[idx[0]][0])
    a0, b0 = base_of[tufts[0][0]]
    step = float(np.median(np.diff([base_of[t[0]][0] for t in tufts[:8]])))
    at = scalp(sex, C)
    # the shell's front edge: its boundary across the front of the head
    T = I.reshape(-1, 3)
    Tc = T[(comp[T] == cap).all(1)]
    E = np.sort(np.concatenate([Tc[:, [0, 1]], Tc[:, [1, 2]], Tc[:, [2, 0]]]), axis=1)
    e, n = np.unique(E, axis=0, return_counts=True)
    bv = np.unique(e[n == 1])
    front = bv[(ang[bv] > 5) & (ang[bv] < 70) & (np.abs(P[bv, 0]) < 0.06)]
    o = np.argsort(P[front, 0])
    ex, ea = P[front[o], 0], ang[front[o]]
    side = (np.abs(ex) >= EDGE_X) & (np.abs(ex) <= EDGE_X + 0.012)
    hairline = float(ea[side].mean())
    print('  av_hair_4_%s: the crest from %.1f degrees (its spacing %.1f), the hairline beside it at %.1f, the shell\'s '
          'edge up to %.1f in the middle' % (sex, a0, step, hairline, ea[np.abs(ex) < 0.004].max()))
    if a0 < hairline + HAIRLINE_MARGIN + 1.5 * step:
        print('    already down to the hairline: nothing to do')
        return False
    # 1. the shell: its edge across the middle down to the hairline
    sel = (comp == cap) & (np.abs(P[:, 0]) < EDGE_X + 0.012) & (ang > 0) & (ang < 90)
    k = np.nonzero(sel)[0]
    edge = np.interp(P[k, 0], ex, ea)
    fade = np.clip((EDGE_X + 0.012 - np.abs(P[k, 0])) / 0.012, 0, 1)   # (out to the sides: as it was)
    drop = np.maximum(0.0, edge - hairline) * fade
    t = np.clip((ang[k] - edge) / SPREAD, 0, 1)
    a_new = ang[k] - drop * (1 - t) * (ang[k] >= edge - 0.5)
    lift = rho[k] - at(P[k, 0], ang[k])   # (its height off the scalp, kept)
    r_new = at(P[k, 0], a_new) + lift
    moved = np.abs(a_new - ang[k]) > 1e-6
    rad = np.radians(a_new)
    Pn = P.copy()
    Pn[k[moved], 1] = C[1] + r_new[moved] * np.sin(rad[moved])
    Pn[k[moved], 2] = C[2] - r_new[moved] * np.cos(rad[moved])
    N = nrm(V)
    dA = np.radians(a_new - ang[k])   # (normals turned with the shell round x)
    cs, sn = np.cos(dA), np.sin(dA)
    ny, nz = N[k, 1].copy(), N[k, 2].copy()
    N[k, 1] = ny * cs - nz * sn
    N[k, 2] = ny * sn + nz * cs
    V[:, :12] = Pn.astype('<f4').view(np.uint8).reshape(-1, 12)
    V[:, 12:24] = N.astype('<f4').view(np.uint8).reshape(-1, 12)
    print('    the shell\'s V closed: %d points moved, up to %.1f degrees' % (moved.sum(), drop.max()))
    # 2. the crest: tufts on down to the hairline, copies of the first with its tip
    src = tufts[0]
    tipd = [np.linalg.norm(P[t].mean(0) - P[src][np.argmax(np.linalg.norm(P[src] - C, axis=1))]) for t in tips]
    tip = tips[int(np.argmin(tipd))]
    piece = np.concatenate([src, tip])
    remap = {int(v): i for i, v in enumerate(piece)}
    tri = T[np.isin(T, piece).all(1)]
    tri_local = np.vectorize(remap.get)(tri)
    depth = float(np.hypot(*(b0 - C)[1:]) - at(b0[0], a0))   # (how deep in the scalp the first is rooted)
    newV, newI = [V], [I]
    nv = len(V)
    added = 0
    a = a0 - step
    while a >= hairline + HAIRLINE_MARGIN:
        added += 1
        s = max(SMALLEST, 1.0 - SHRINK * added)
        th = math.radians(a - a0)   # (round x through the centre: +th from -z toward +y, so this, below 0, goes forward)
        R = np.array([[1, 0, 0], [0, math.cos(th), -math.sin(th)], [0, math.sin(th), math.cos(th)]])
        Q = (P[piece] - C) @ R.T + C
        b = (b0 - C) @ R.T + C
        Q = b + (Q - b) * s
        rb = np.hypot(*(b - C)[1:])
        want = at(b[0], a) + depth
        u = (b - C) * np.array([0, 1, 1]) / rb
        Q = Q + u * (want - rb)
        Nq = nrm(V[piece]) @ R.T
        W = V[piece].copy()
        W[:, :12] = Q.astype('<f4').view(np.uint8).reshape(-1, 12)
        W[:, 12:24] = Nq.astype('<f4').view(np.uint8).reshape(-1, 12)
        newV.append(W)
        newI.append((tri_local + nv).astype(np.uint32).reshape(-1))
        nv += len(W)
        a -= step
    V2 = np.concatenate(newV)
    I2 = np.concatenate(newI)
    print('    %d tufts added down the front, %.0f%% to %.0f%% of the first\'s size (%d points, %d triangles more)' % (
        added, 100 * (1 - SHRINK), 100 * max(SMALLEST, 1 - SHRINK * added), len(V2) - len(V), (len(I2) - len(I)) // 3))
    # one section, the whole model: its index count grows
    assert m['ns'] == 1, 'expected one section'
    rest = bytearray(m['rest'])
    s0, c0, mi = struct.unpack_from('<3I', rest, 0)
    assert s0 == 0 and c0 == len(I)
    struct.pack_into('<3I', rest, 0, 0, len(I2), mi)
    out = b'SMDL' + struct.pack('<5I', m['ver'], len(V2), len(I2), m['ns'], m['nm']) + V2.tobytes() + I2.tobytes() + bytes(rest)
    with open(path, 'wb') as f:
        f.write(out)
    return True


if __name__ == '__main__':
    for sex in 'mf':
        fill(sex)
