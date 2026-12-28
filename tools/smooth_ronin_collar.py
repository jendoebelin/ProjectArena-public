"""RONIN WRAP's collar edge even (the owner's MOJO picture, 2026-12-24 02:51: the white line up the collar in steps).

The lapel and the standing collar are two pieces that overlap from the chest to the neck, each cut along its triangles.
Their front edges (the inner one on both sides, and where the white line meets the cloth) are brought onto one curve up
the neck, the cloth within 2 cm going with them. The neck's skin does not move. Heights and depths stay, so only the
line seen from the front changes. The far models use the same points. Running it again moves nothing (0.15 mm).

    py -3.10 tools/smooth_ronin_collar.py [--check]
"""
import os
import sys

import numpy as np

from fix_neck_seams import ASSETS, CH_SKIN, read, write

LINE, CLOTH, UNDER = 2, 4, 1   # the sections: the white line, the wrap's cloth, the shirt under it
REACH = 0.020


def open_edge(T):
    E = np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), axis=1)
    u, n = np.unique(E, axis=0, return_counts=True)
    return np.unique(u[n == 1])


def main():
    check, bad = '--check' in sys.argv, 0
    for g in 'fm':
        path = os.path.join(ASSETS, 'av_top_16_%s.mdl' % g)
        m = read(path)
        _, first, w = np.unique(np.round(m['P'] / 5e-5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
        w = w.ravel()
        Q = m['P'][first]
        S = [w[m['I'][a // 3:(a + n) // 3]] for a, n, _ in m['secs']]
        skin = np.zeros(len(Q), bool)
        for T, (_, _, c) in zip(S, m['secs']):
            if m['ch'][c] == CH_SKIN:
                skin[T.ravel()] = True
        has = lambda s: np.isin(np.arange(len(Q)), S[s])
        line, cloth = open_edge(S[LINE]), open_edge(S[CLOTH])
        lo, hi = (-0.026, 0.034) if g == 'f' else (-0.030, 0.034)
        near = (Q[:, 1] > lo) & (Q[:, 1] < hi) & (np.abs(Q[:, 0]) < (0.058 if g == 'f' else 0.076)) & (Q[:, 2] < 0.0)
        under = has(UNDER)
        outer = np.array([v for v in line if near[v] and has(CLOTH)[v]])
        right = np.array([v for v in line if near[v] and not has(CLOTH)[v] and under[v]])
        left = np.array([v for v in cloth if near[v] and Q[v, 0] < 0 and under[v]])
        move = np.zeros(len(Q))
        fixed = []
        for e in (right, left, outer):
            y = (Q[e, 1] - lo) / (hi - lo)
            free = ~skin[e]
            A = np.stack([np.ones_like(y), y, y ** 2], 1)
            # (its lowest and highest points hold: the curve runs into the lapel and the collar's top as they are)
            k = np.where((y < y[free].min() + 0.08) | (y > y[free].max() - 0.06), 6.0, 1.0) * free
            f = A @ np.linalg.lstsq(A * k[:, None], Q[e, 0] * k, rcond=None)[0]
            move[e] = np.where(free, f - Q[e, 0], 0.0)
            fixed.append(e)
        e = np.unique(np.concatenate(fixed))
        print('av_top_16_%s: %d edge points, off their curve by up to %.1f mm' % (g, len(e), 1000 * np.abs(move[e]).max()))
        if np.abs(move[e]).max() < 1.5e-4:
            continue
        bad += 1
        if check:
            continue
        rest = np.setdiff1d(np.flatnonzero(~skin), e)
        d = np.linalg.norm(Q[rest][:, None] - Q[e][None], axis=2)
        c = rest[d.min(1) < REACH]
        d = d[d.min(1) < REACH]
        k = 1.0 / (d ** 2 + 1e-7)
        fade = np.clip(1 - d.min(1) / REACH, 0, 1)
        move[c] = (k * move[e]).sum(1) / k.sum(1) * fade * fade * (3 - 2 * fade)
        P = m['P'].copy()
        P[:, 0] += move[w]
        m['V'][:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
        write(path, m)
    print('RONIN collar: ' + (('%d uneven' if check else '%d evened') % bad if bad else 'even'))
    return 1 if check and bad else 0


if __name__ == '__main__':
    sys.exit(main())
