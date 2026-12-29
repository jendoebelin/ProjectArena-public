"""PELURU's dress, three mistakes in its shape (the owner's picture, 2026-12-28), put right in the model files as they are
(the armpits, the designs and the fabrics were worked on after tools/build_peluru.py made them, so it isn't run again):

  the arms  the bodice went on a few cm down the upper arms as a plain black sleeve, cut along the triangles, meant to
            stay under the flounces: with an arm raised its torn edge showed. Those triangles are the bare arm's now, and
            so are the ones whose spikes stood up over the neckline
  the back  the masculine body's back and shoulders were made fuller (2026-11-28) and the flounces stayed where they were,
            inside it: every flounce a little off the body again, on both bodies
  the bow   its tails hung through the outer skirt, a corner coming out again lower down: every point of them a little
            off the skirt now, moved straight back

  python -B tools/fix_peluru_dress.py [OUT_DIR]    (writes app/assets_open/av_top_18_{m,f}.mdl; run once; then make_lods)
"""
import os
import struct
import sys

import numpy as np

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'app', 'assets_open')
OUT = sys.argv[1] if len(sys.argv) > 1 else ROOT
BODICE, SKIN = 6, 13          # (sections; each its own material)
GAP = .006                    # (m: a flounce off the body)
OFF = .007                    # (m: the bow's tails off the skirt)


def groups(P, T):
    """connected pieces of triangles T (points at one place joined)"""
    ids = np.unique(T)
    par = {int(v): int(v) for v in ids}

    def find(x):
        while par[x] != x:
            par[x] = par[par[x]]
            x = par[x]
        return x
    seen = {}
    for v in ids:
        k = tuple(np.round(P[v] * 20000).astype(int))
        if k in seen:
            par[find(int(v))] = find(seen[k])
        else:
            seen[k] = int(v)
    for t in T:
        r = find(int(t[0]))
        par[find(int(t[1]))] = r
        par[find(int(t[2]))] = r
    out = {}
    for i, t in enumerate(T):
        out.setdefault(find(int(t[0])), []).append(i)
    return [T[g] for g in out.values()]


for bk in 'mf':
    name = 'av_top_18_%s.mdl' % bk
    b = open(os.path.join(ROOT, name), 'rb').read()
    mg, ver, nv, ni, ns, nm = struct.unpack_from('<4s5I', b, 0)
    V = np.frombuffer(b, np.uint8, nv * 52, 24).reshape(nv, 52).copy()
    I = np.frombuffer(b, '<u4', ni, 24 + nv * 52).reshape(-1, 3)
    off = 24 + nv * 52 + ni * 4
    S = [list(struct.unpack_from('<3I', b, off + 12 * i)) for i in range(ns)]
    P = V[:, :12].copy().view('<f4').reshape(nv, 3).copy()
    parts = [I[s // 3:(s + c) // 3].copy() for s, c, _ in S]
    # the arms
    T = parts[BODICE]
    bones, w = V[:, 44:48], V[:, 48:52].astype(float) / 255
    onarm = (w * np.isin(bones, (3, 4, 5, 6))).sum(1)   # (3, 4 the upper arms, 5, 6 the forearms)
    arm = onarm[T].mean(1) > .30
    # and what stood up over the neckline flounce's top edge in spikes (that edge: build_peluru.py's neckline, v = 0)
    t = np.arctan2(P[:, 0] / .194, -(P[:, 2] + .033) / .143)
    edge = -.047 - .049 * np.cos(t) ** 2
    arm |= (P[:, 1] > edge - .012)[T].any(1)
    assert 20 < arm.sum() < .4 * len(T), arm.sum()   # (a strip of it: the bodice stays)
    parts[SKIN] = np.concatenate([parts[SKIN], T[arm]])
    parts[BODICE] = T[~arm]
    # the flounces, off the body: each point out from its own middle (the neckline round the spine, the arms' round the arm)
    body = np.concatenate([parts[k] for k in (3, 6, 13, 14)])
    trunk = body[onarm[body].mean(1) < .5]   # (the arms move on their own: the neckline goes round the trunk)

    def reach(mesh, mid, d, y):
        """how far out along d (level) from mid the mesh goes at height y"""
        A, B, C = (P[mesh[:, k]] for k in range(3))
        ya, yb, yc = A[:, 1] - y, B[:, 1] - y, C[:, 1] - y
        far = 0.
        for p, q, yp, yq in ((A, B, ya, yb), (B, C, yb, yc), (C, A, yc, ya)):   # where the edges cross that height
            k = yp * yq < 0
            t = (yp[k] / (yp[k] - yq[k]))[:, None]
            x = (p[k] + (q[k] - p[k]) * t)[:, [0, 2]] - mid
            along = x @ d
            near = np.abs(x[:, 0] * d[1] - x[:, 1] * d[0]) < .008
            if near.any():
                far = max(far, along[near].max())
        return far
    fitted = 0.
    where = {}   # the ivory flounce (section 4) and the flowered one over it (7), together: neither may pass the other
    for sec in (4, 7):
        for p in groups(P, parts[sec]):
            ids = np.unique(p)
            if P[ids][:, 1].min() < -.25:   # (the skirt's own trims)
                continue
            x = P[ids][:, 0].mean()
            where.setdefault(0 if abs(x) < .05 else int(np.sign(x)), []).append(ids)
    assert sorted(where) == [-1, 0, 1] and all(len(k) == 2 for k in where.values())
    for side, two in where.items():
        ids = np.concatenate(two)
        mid = np.array([0., -.033]) if side == 0 else np.array([side * (.205 if bk == 'm' else .169), .008])
        v = P[ids][:, [0, 2]] - mid
        rad = np.maximum(1e-6, np.hypot(v[:, 0], v[:, 1]))
        d = v / rad[:, None]
        over = np.concatenate([np.zeros(len(two[0])), np.full(len(two[1]), .004)])
        mesh = trunk if side == 0 else body
        need = np.array([max(0., reach(mesh, mid, d[i], P[ids[i], 1]) + GAP + over[i] - rad[i]) for i in range(len(ids))])
        if side:   # (an arm's flounce, toward the chest: there is no outside there)
            need[d[:, 0] * side < -.2] = 0
        need = np.minimum(need, .05)
        # smoothly: each point at least what its neighbours need, less a little for each cm away
        gapto = np.linalg.norm(P[ids][:, None] - P[ids][None], axis=2)
        need = np.maximum(need, (need[None] - .35 * gapto).max(1))
        P[ids, 0] += d[:, 0] * need
        P[ids, 2] += d[:, 1] * need
        fitted = max(fitted, need.max())
        print('   ', bk, {-1: 'one arm', 0: 'neckline', 1: 'other arm'}[side], 'out by %.1f mm at most, %.1f on average' % (1000 * need.max(), 1000 * need.mean()))
    # the bow's tails, off the outer skirt
    pieces = groups(P, parts[0])
    skirt = max(pieces, key=len)
    bow = [p for p in pieces if p is not skirt and P[np.unique(p)][:, 2].min() > .08]
    moved = 0
    A, B, C = (P[skirt[:, k]] for k in range(3))
    for p in bow:
        ids = np.unique(p)
        need = np.zeros(len(ids))
        for n, v in enumerate(ids):   # the skirt straight behind or before this point, within 1 cm
            best = -9.
            for dx, dy in ((0, 0), (.01, 0), (-.01, 0), (0, .01), (0, -.01)):
                x, y = P[v, 0] + dx, P[v, 1] + dy
                d = (B[:, 1] - C[:, 1]) * (A[:, 0] - C[:, 0]) + (C[:, 0] - B[:, 0]) * (A[:, 1] - C[:, 1])
                d = np.where(np.abs(d) < 1e-12, 1e-12, d)
                l1 = ((B[:, 1] - C[:, 1]) * (x - C[:, 0]) + (C[:, 0] - B[:, 0]) * (y - C[:, 1])) / d
                l2 = ((C[:, 1] - A[:, 1]) * (x - C[:, 0]) + (A[:, 0] - C[:, 0]) * (y - C[:, 1])) / d
                l3 = 1 - l1 - l2
                hit = (l1 >= 0) & (l2 >= 0) & (l3 >= 0)
                z = (l1 * A[:, 2] + l2 * B[:, 2] + l3 * C[:, 2])[hit]
                z = z[z > 0]   # (the back of the skirt)
                if len(z):
                    best = max(best, z.max())
            need[n] = max(0., best + OFF - P[v, 2])
        P[ids, 2] += need
        moved = max(moved, need.max())
    V[:, :12] = P.astype('<f4').view(np.uint8).reshape(nv, 12)
    idx, secs, at = [], [], 0
    for (s, c, m), T in zip(S, parts):
        secs.append(struct.pack('<3I', at, T.size, m))
        at += T.size
        idx.append(T)
    assert at == ni
    data = b[:24] + V.tobytes() + np.concatenate(idx).astype('<u4').tobytes() + b''.join(secs) + b[off + 12 * ns:]
    assert len(data) == len(b)
    open(os.path.join(OUT, name), 'wb').write(data)
    print(name, '%d triangles of sleeve made bare arm; the flounces out by %.1f mm at most, the bow by %.1f mm'
          % (arm.sum(), 1000 * fitted, 1000 * moved))
