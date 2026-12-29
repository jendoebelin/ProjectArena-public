"""DREADLOCKS: every lock swings as one (0.3.33.1; the owner in the headset, 2026-12-28: "the dreadlocks lost their
flowiness"). The hair's weights were laid by region (tools/build_open_assets.py write_hair_rig), so one side of a lock could
follow one chain and the other side its neighbour's: a wide swing pulled such a lock out into a flat sheet. Here, per
lock (a piece of its own in the mesh): how free it is depends only on how far along the lock a point is, its share of the
chains is one for the whole lock (the two it had most of), a cuff takes its lock's at the place it sits, and the cap
under the locks stays on the head. Only the weights change; the far lists (.lod) stay as they are.

  python -B tools/fix_dreadlocks.py [OUT_DIR]    (writes app/assets_open/av_hair_10_{m,f}.mdl; run once, after
  write_hair_rig has laid the weights anew)
"""
import os
import struct
import sys

import numpy as np

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'app', 'assets_open')
OUT = sys.argv[1] if len(sys.argv) > 1 else ROOT


def pieces(P, I):
    par = np.arange(len(P))

    def find(x):
        while par[x] != x:
            par[x] = par[par[x]]
            x = par[x]
        return x
    seen = {}
    for v in np.unique(I):
        k = tuple(np.round(P[v] * 50000).astype(int))
        if k in seen:
            par[find(v)] = find(seen[k])
        else:
            seen[k] = v
    for t in I:
        r = find(t[0])
        par[find(t[1])] = r
        par[find(t[2])] = r
    out = {}
    for v in np.unique(I):
        out.setdefault(find(v), []).append(v)
    return [np.array(v) for v in out.values()]


def along(P, I, ids):
    """0 (its root) to 1 (its end) along a lock: rings of its mesh counted from the highest point"""
    where = {}
    for v in ids:   # (points at one place are one)
        where.setdefault(tuple(np.round(P[v] * 50000).astype(int)), len(where))
    at = {v: where[tuple(np.round(P[v] * 50000).astype(int))] for v in ids}
    Q = np.zeros((len(where), 3))
    for v in ids:
        Q[at[v]] = P[v]
    near = [set() for _ in where]
    mine = np.isin(I[:, 0], ids)
    for t in I[mine]:
        a, b, c = (at[x] for x in t)
        near[a] |= {b, c}
        near[b] |= {a, c}
        near[c] |= {a, b}
    # the way along the surface from the root (Dijkstra; the lock is thin: the way is the length)
    far = np.full(len(Q), np.inf)
    far[Q[:, 1].argmax()] = 0
    todo = set(range(len(Q)))
    while todo:
        k = min(todo, key=lambda x: far[x])
        todo.discard(k)
        for j in near[k]:
            far[j] = min(far[j], far[k] + np.linalg.norm(Q[j] - Q[k]))
    far /= far.max()
    # a ring's points all at the ring's own place: the mean of those about as far
    even = np.array([far[np.abs(far - f) < .03].mean() for f in far])
    return np.array([even[at[v]] for v in ids])


for bk in 'mf':
    name = 'av_hair_10_%s.mdl' % bk
    b = open(os.path.join(ROOT, name), 'rb').read()
    _, _, nv, ni, ns, nm = struct.unpack_from('<4s5I', b, 0)
    V = np.frombuffer(b, np.uint8, nv * 52, 24).reshape(nv, 52).copy()
    I = np.frombuffer(b, '<u4', ni, 24 + nv * 52).reshape(-1, 3)
    P = V[:, :12].copy().view('<f4').reshape(nv, 3)
    old = np.zeros((nv, 7))
    for k in range(4):
        np.add.at(old, (np.arange(nv), V[:, 44 + k]), V[:, 48 + k] / 255.)
    got = pieces(P, I)
    locks = [p for p in got if len(p) == 102]
    cuffs = [p for p in got if len(p) == 44]
    cap = [p for p in got if len(p) > 1000]
    assert (len(locks), len(cuffs), len(cap)) == (38, 10, 1), (len(locks), len(cuffs), len(cap))
    new = old.copy()
    new[cap[0]] = 0
    new[cap[0], 0] = 1
    laid = []
    for p in locks:
        s = along(P, I, p)
        loose = 1 - old[p, 0]
        # how free by the way along, never less free further down, smooth
        at = np.linspace(0, 1, 21)
        mean = np.array([np.average(loose, weights=np.exp(-((s - x) / .05) ** 2) + 1e-9) for x in at])
        mean = np.maximum.accumulate(mean)
        share = (old[p, 1:] * (s > .5)[:, None]).sum(0)
        share[np.argsort(share)[:-2]] = 0
        share[share < .12 * share.sum()] = 0
        share /= share.sum()
        f = np.interp(s, at, mean)
        new[p] = np.concatenate([(1 - f)[:, None], f[:, None] * share[None]], axis=1)
        laid.append((p, s))
    for c in cuffs:
        mid = P[c].mean(0)
        p, s = min(laid, key=lambda q: np.sort(np.linalg.norm(P[q[0]] - mid, axis=1))[:6].mean())
        n = np.argsort(np.linalg.norm(P[p] - mid, axis=1))[:12]
        new[c] = new[p[n]].mean(0)
    # four at most each, in 255ths that sum to 255
    order = np.argsort(-new, axis=1, kind='stable')[:, :4]
    w = np.take_along_axis(new, order, 1)
    w = w / w.sum(1, keepdims=True) * 255
    q = np.floor(w).astype(int)
    for i in np.where(q.sum(1) < 255)[0]:
        for k in np.argsort(-(w[i] - q[i]), kind='stable')[:255 - q[i].sum()]:
            q[i, k] += 1
    order[q == 0] = 0
    V[:, 44:48] = order
    V[:, 48:52] = q
    data = b[:24] + V.tobytes() + b[24 + nv * 52:]
    assert len(data) == len(b)
    open(os.path.join(OUT, name), 'wb').write(data)
    spread = max((lambda f, s: max(np.ptp(f[np.abs(s - x) < .015]) for x in np.linspace(0, 1, 40) if (np.abs(s - x) < .015).sum() > 2))(new[p, 1:].max(1), s) for p, s in laid)
    print(name, '%d locks, %d cuffs; the most a lock differs across itself: %.2f' % (len(locks), len(cuffs), spread))
