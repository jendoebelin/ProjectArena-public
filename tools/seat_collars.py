"""The TRAINING TEE's collar band seated (pictures, 2026-12-24: skin between the band and the shirt at the masculine collar's
corners, the shirt over the band at the feminine's).

The shirt's collar edge is drawn to the band's middle where the band, smoothed, left it; the band is lifted 1.5 mm clear of
the skin and the shirt. Points only move: the far models keep. Running it again changes nothing.

    py -3.10 tools/seat_collars.py [--check]
"""
import os
import sys

import numpy as np

from bind_tank_top import loops
from fix_neck_seams import ASSETS, read, skin_section, tris, write

CLOTH, RIM, BAND = {'9': 2}, {'9': 4}, 0   # (the rim: the cloth's thickness, under the band)
CLEAR = 0.0015


def onto(p, A, B, C):
    """The nearest point to p on each triangle's plane, kept in the triangle by its corners' weights."""
    n = np.cross(B - A, C - A)
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
    h = ((p - A) * n).sum(1)
    q = p - n * h[:, None]
    v0, v1, v2 = B - A, C - A, q - A
    a, b, c = (v0 * v0).sum(1), (v0 * v1).sum(1), (v1 * v1).sum(1)
    d, e = (v2 * v0).sum(1), (v2 * v1).sum(1)
    k = np.maximum(a * c - b * b, 1e-18)
    v, w = (c * d - b * e) / k, (a * e - b * d) / k
    ok = (v > -0.05) & (w > -0.05) & (v + w < 1.05) & (np.abs(h) < 0.007)
    return h, n, ok


def main():
    check, bad = '--check' in sys.argv, 0
    for t in CLOTH:
        for g in 'mf':
            path = os.path.join(ASSETS, 'av_top_%s_%s.mdl' % (t, g))
            m = read(path)
            P = m['P'].copy()
            _, first, w = np.unique(np.round(P / 5e-5).astype(np.int64), axis=0, return_index=True, return_inverse=True)
            w = w.ravel()
            Q = P[first].copy()
            near = lambda x: (np.abs(x[:, 0]) < 0.13) & (x[:, 1] > -0.09)
            band = w[tris(m, BAND)]
            band = band[near(Q[band].mean(1))]
            top = np.unique(band)
            S = m['P'][tris(m, skin_section(m))]
            S = S[near(S.mean(1))]
            # the cloth's edge to the band
            ring = [c for c in loops(w[tris(m, CLOTH[t])]) if len(c) > 40 and Q[c].mean(0)[1] > -0.05]
            assert len(ring) == 1
            mid = Q[band].mean(1)
            pull = np.zeros_like(Q)
            for v in ring[0]:
                j = np.linalg.norm(mid - Q[v], axis=1).argmin()
                d = mid[j] - Q[v]
                if np.linalg.norm(d) > 0.0035:
                    pull[v] = d * (1 - 0.0015 / np.linalg.norm(d))
            lift = np.zeros_like(Q)
            C = w[tris(m, CLOTH[t])]
            C = (Q + pull)[C[near(Q[C].mean(1))]]
            K = S
            sk = tris(m, skin_section(m))
            NS = m['V'][:, 12:24].copy().view('<f4').reshape(-1, 3)
            way = np.sign((np.cross(m['P'][sk[:, 1]] - m['P'][sk[:, 0]], m['P'][sk[:, 2]] - m['P'][sk[:, 0]]) * NS[sk[:, 0]]).sum())
            S = np.concatenate([S, C])
            under = np.zeros(len(Q), bool)   # (the band's underside, laid 4 mm into the cloth, stays there)
            raw = tris(m, BAND)
            raw = raw[near(m['P'][raw].mean(1))]
            N = m['V'][:, 12:24].copy().view('<f4').reshape(-1, 3)
            face = np.zeros(len(Q))   # (how much a face at this point looks out of the body: the underside's never do)
            for a, b in zip(raw, N[raw].mean(1)):
                mid3 = m['P'][a].mean(0)
                near1 = np.linalg.norm(K.mean(1) - mid3, axis=1).argmin()
                n = np.cross(K[near1, 1] - K[near1, 0], K[near1, 2] - K[near1, 0])
                n *= way / np.linalg.norm(n)
                face[w[a]] = np.maximum(face[w[a]], b @ n / max(np.linalg.norm(b), 1e-9))
            under[top] = face[top] < 0.6
            for v in top[~under[top]]:
                for _ in range(6):
                    h, n, ok = onto(Q[v] + lift[v], S[:, 0], S[:, 1], S[:, 2])
                    if not ok.any():
                        break
                    k = np.flatnonzero(ok)[h[ok].argmin()]   # (the one it is deepest under)
                    if h[k] >= CLEAR - 1e-4:
                        break
                    lift[v] += n[k] * (CLEAR + 1e-4 - h[k])
            moved = np.linalg.norm(lift, axis=1)
            far = np.linalg.norm(pull, axis=1)
            print('av_top_%s_%s: the band lifted at %d points (up to %.1f mm), the edge drawn in at %d (up to %.1f mm)' %
                  (t, g, (moved > 0).sum(), 1000 * moved.max(), (far > 0).sum(), 1000 * far.max()))
            if (moved > 0).sum() + (far > 0).sum() == 0:
                continue
            bad += 1
            if check:
                continue
            for s, move in ((BAND, lift), (CLOTH[t], pull), (RIM[t], pull)):
                v = np.unique(tris(m, s))
                P[v] += move[w[v]]
            m['V'][:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
            write(path, m)
    print('collars: ' + (('%d to seat' if check else '%d seated') % bad if bad else 'seated'))
    return 1 if check and bad else 0


if __name__ == '__main__':
    sys.exit(main())
