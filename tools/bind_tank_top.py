"""TANK TOP's edging as one even cord (the owner's MOJO pictures, 2026-12-24: frayed at the armholes).

The edging was a flat band 2.8 mm over the cloth, a stretch per edge triangle: round the armhole it sank into the cloth and
came out again, and behind the masculine neck it stood off the cloth with skin between. Here a rounded cord is laid along
each of the shirt's edges, 11 mm wide; the cloth's own edge is drawn to its middle, so nothing shows between them.
Afterwards the far models:
    build/tools/make_lods.exe av_top_6_m.mdl av_top_6_f.mdl      (in app/assets_open)
Running it again changes nothing.

    py -3.10 tools/bind_tank_top.py [--check]
"""
import os
import sys

import numpy as np

from fix_neck_seams import ASSETS, read, write

CLOTH, EDGING = 2, 4
WIDE, HIGH, ROUND, STEP = 0.0058, 0.0036, 6, 0.0095


def loops(T):
    """The open edges of welded triangles, each chained round."""
    T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])]
    E = np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), axis=1)
    u, n = np.unique(E, axis=0, return_counts=True)
    by = {}
    for a, b in u[n == 1]:
        by.setdefault(a, []).append(b)
        by.setdefault(b, []).append(a)
    out = []
    while by:
        c = [next(iter(by))]
        while True:
            on = [x for x in by.pop(c[-1]) if x in by]
            if not on:
                break
            c.append(on[0])
        out.append(c)
    return out


def main():
    check, old = '--check' in sys.argv, 0
    for g in 'mf':
        path = os.path.join(ASSETS, 'av_top_6_%s.mdl' % g)
        m = read(path)
        P = m['P']
        a, n, _ = m['secs'][EDGING]
        ed = m['I'][a // 3:(a + n) // 3]
        N = m['V'][:, 12:24].copy().view('<f4').reshape(-1, 3).astype(float)
        f = np.cross(P[ed[:, 1]] - P[ed[:, 0]], P[ed[:, 2]] - P[ed[:, 0]])
        if ((f * N[ed[:, 0]]).sum(1) > 0).mean() > 0.9:   # (the old edging's normals run against its triangles)
            continue
        old += 1
        a, n, _ = m['secs'][CLOTH]
        T = m['I'][a // 3:(a + n) // 3]
        way = np.sign((np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]) * N[T[:, 0]]).sum())
        _, first, w = np.unique(np.round(P / 5e-5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
        w = w.ravel()
        Q = P[first]
        W = np.zeros((len(Q), 256))
        nn = np.zeros((len(Q), 3))
        cnt = np.zeros(len(Q))
        v = np.unique(T)
        for i in range(4):
            np.add.at(W, (w[v], m['V'][v, 44 + i].astype(int)), m['V'][v, 48 + i] / 255.0)
        np.add.at(nn, w[v], N[v])
        np.add.at(cnt, w[v], 1)
        W /= np.maximum(cnt, 1)[:, None]
        nn /= np.maximum(np.linalg.norm(nn, axis=1, keepdims=True), 1e-9)
        V2, N2, W2, F2, like = [], [], [], [], []
        move, mids, outs = {}, [], []
        rings = loops(w[T])
        assert len(rings) == 4   # (the neckline, the hem, the two armholes)
        for c in rings:
            p, k = Q[c], nn[c]
            seg = np.linalg.norm(np.roll(p, -1, 0) - p, axis=1)
            s = np.concatenate([[0], np.cumsum(seg)])
            M = int(round(s[-1] / STEP))
            u = np.arange(M) * s[-1] / M
            lay = lambda x: np.stack([np.interp(u, s, np.append(x[:, j], x[0, j])) for j in range(x.shape[1])], 1)
            r, d, wt = lay(p), lay(k), lay(W[c])
            for i in range(8):   # (evened over about 2 cm, without drawing the ring in)
                for x, amt in ((0.5, 1), (-0.53, 1)):
                    r = r + x * (0.5 * (np.roll(r, 1, 0) + np.roll(r, -1, 0)) - r)
            for i in range(10):
                d = 0.5 * d + 0.25 * (np.roll(d, 1, 0) + np.roll(d, -1, 0))
                wt = 0.5 * wt + 0.25 * (np.roll(wt, 1, 0) + np.roll(wt, -1, 0))
            t = np.roll(r, -1, 0) - np.roll(r, 1, 0)
            t /= np.linalg.norm(t, axis=1, keepdims=True)
            d -= t * (d * t).sum(1, keepdims=True)
            d /= np.linalg.norm(d, axis=1, keepdims=True)
            b = np.cross(d, t)
            q = 2 * np.pi * np.arange(ROUND) / ROUND
            at = sum(len(x) for x in V2)
            ring = (r[:, None] + d[:, None] * (0.0008 + HIGH * np.cos(q))[None, :, None] + b[:, None] * (WIDE * np.sin(q))[None, :, None])
            nor = d[:, None] * (np.cos(q) / HIGH)[None, :, None] + b[:, None] * (np.sin(q) / WIDE)[None, :, None]
            V2.append(ring.reshape(-1, 3))
            N2.append((nor / np.linalg.norm(nor, axis=2, keepdims=True)).reshape(-1, 3))
            W2.append(np.repeat(wt, ROUND, axis=0))
            for i in range(M):
                for j in range(ROUND):
                    A, B = at + i * ROUND + j, at + i * ROUND + (j + 1) % ROUND
                    C, D = at + (i + 1) % M * ROUND + j, at + (i + 1) % M * ROUND + (j + 1) % ROUND
                    F2 += [(A, B, D), (A, D, C)]
            mids.append(r)
            outs.append(d)
            for x in c:   # (the cloth's edge to the cord's middle)
                move[x] = r[np.linalg.norm(r - Q[x], axis=1).argmin()] - Q[x]
        V2, N2, W2, F2 = np.concatenate(V2), np.concatenate(N2), np.concatenate(W2), np.array(F2)
        fn = np.cross(V2[F2[:, 1]] - V2[F2[:, 0]], V2[F2[:, 2]] - V2[F2[:, 0]])
        if (fn * N2[F2[:, 0]]).sum() < 0:
            F2 = F2[:, ::-1]
        print('av_top_6_%s: %d triangles of edging (%d before), the cloth\'s edge moved up to %.1f mm' %
              (g, len(F2), len(ed), 1000 * max(np.linalg.norm(x) for x in move.values())))
        if check:
            continue
        # (the shirt's other layer goes with the edge it lies under)
        keys = np.array(list(move))
        gap = np.linalg.norm(P[:, None] - Q[keys][None], axis=2)
        near = gap.min(1) < 0.0065
        rows = np.where(near[:, None], np.array(list(move.values()))[gap.argmin(1)], 0.0)
        clothes = np.zeros(len(P), bool)
        for s, (a, n, c) in enumerate(m['secs']):
            if s in (0, CLOTH):
                clothes[m['I'][a // 3:(a + n) // 3].ravel()] = True
        P = P + rows * clothes[:, None]
        # (the lining under the cord: at the masculine back it stood over it)
        lining = np.unique(m['I'][m['secs'][0][0] // 3:sum(m['secs'][0][:2]) // 3])
        cc = np.concatenate(mids)
        dd = np.concatenate(outs)
        far = np.linalg.norm(P[lining][:, None] - cc[None], axis=2)
        k = far.argmin(1)
        over = ((P[lining] - cc[k]) * dd[k]).sum(1)
        deep = np.where(far.min(1) < 0.016, np.maximum(0.0, over - np.where(far.min(1) < 0.010, -0.0025, 0.0008)), 0.0)
        P[lining] -= dd[k] * deep[:, None]
        # (and it moves with the cord beside it: with an arm raised it stood out at the armpit)
        WL = np.zeros((len(lining), 256))
        for i in range(4):
            np.add.at(WL, (np.arange(len(lining)), m['V'][lining, 44 + i].astype(int)), m['V'][lining, 48 + i] / 255.0)
        like = np.clip((0.032 - far.min(1)) / 0.020, 0, 1)[:, None]
        WL = WL * (1 - like) + W2[::ROUND][k] * like
        b = np.argsort(-WL, axis=1)[:, :4]
        x = np.take_along_axis(WL, b, 1)
        x = np.round(255 * x / x.sum(1, keepdims=True)).astype(int)
        x[:, 0] += 255 - x.sum(1)
        some = like[:, 0] > 0
        m['V'][lining[some], 44:48], m['V'][lining[some], 48:52] = b[some].astype(np.uint8), x[some].astype(np.uint8)
        m['V'][:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
        raw = np.repeat(m['V'][ed[:1, 0]], len(V2), axis=0)
        raw[:, 0:12] = V2.astype('<f4').view(np.uint8).reshape(len(V2), 12)
        raw[:, 12:24] = N2.astype('<f4').view(np.uint8).reshape(len(V2), 12)
        b = np.argsort(-W2, axis=1)[:, :4]
        x = np.take_along_axis(W2, b, 1)
        x = np.round(255 * x / x.sum(1, keepdims=True)).astype(int)
        x[:, 0] += 255 - x.sum(1)
        raw[:, 44:48], raw[:, 48:52] = b.astype(np.uint8), x.astype(np.uint8)
        F2 = F2.astype(np.uint32) + len(m['V'])
        m['V'] = np.concatenate([m['V'], raw])
        out, secs, pos = [], [], 0
        for s, (a, n, c) in enumerate(m['secs']):
            S = F2 if s == EDGING else m['I'][a // 3:(a + n) // 3]
            out.append(S)
            secs.append((pos, S.size, c))
            pos += S.size
        m['I'], m['secs'] = np.concatenate(out), secs
        write(path, m)
    print('TANK TOP: %d %s' % (old, 'to bind' if check else 'bound (now the far models: make_lods)') if old else 'TANK TOP: bound')
    return 1 if check and old else 0


if __name__ == '__main__':
    sys.exit(main())
