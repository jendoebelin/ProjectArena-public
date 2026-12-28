"""GRAPPLER's claws whole and smooth (the owner's MOJO picture, 2026-12-24 03:01).

make_props.py lays each claw as a six-sided tube along three or four points, open at its base and bent sharply at each
point: with the palm toward you they looked like broken stubs. Here each is laid again on the same path, a curve through
the same points, ten-sided, closed at the base and ending in a point. Bones, colour and place are the old claw's.
Running it again changes nothing (a claw already done has more triangles than the old ones').

    py -3.10 tools/smooth_talons.py [--check]
"""
import os
import sys

import numpy as np

from fix_neck_seams import ASSETS, read, write

SIDES, ROWS = 10, 13


def parts(P, T):
    """T's triangles by connected piece (points at one place are one)."""
    _, w = np.unique(np.round(P / 5e-5).astype(np.int64), axis=0, return_inverse=True)
    w = w.ravel()[T]
    lab = w.min(1)
    while True:
        low = np.full(w.max() + 1, w.max() + 1)
        np.minimum.at(low, w.ravel(), np.repeat(lab, 3))
        new = low[w].min(1)
        if (new == lab).all():
            return [np.flatnonzero(lab == x) for x in np.unique(lab)]
        lab = new


def rings(P, T):
    """An old claw's rings from base to tip: centres and radii, or None if this is no claw."""
    if len(T) not in (24, 36):
        return None
    q = np.unique(np.round(P[np.unique(T)] / 1e-6).astype(np.int64), axis=0) * 1e-6
    n = len(T) // 12 + 1
    if len(q) != 6 * n:
        return None
    tip = q[np.argsort(np.linalg.norm(q[:, None] - q[None], axis=2), axis=1)[:, :6]]
    size = np.linalg.norm(tip - tip.mean(1, keepdims=True), axis=2).mean(1)
    out, left = [], q
    at = q[np.argmin(size)]
    # (from the point back: each ring is the six nearest to where the last one was, and leaves the pool)
    while len(left):
        k = np.argsort(np.linalg.norm(left - at, axis=1))[:6]
        c = left[k].mean(0)
        r = np.linalg.norm(left[k] - c, axis=1)
        if np.ptp(r) > 1.5e-4:
            return None
        out.append((c, r.mean()))
        left, at = np.delete(left, k, axis=0), c
    out.reverse()
    return (np.array([c for c, _ in out]), np.array([r for _, r in out])) if out[-1][1] < 0.0006 else None


def curve(c, t):
    """Catmull-Rom through the points c (chord-length knots) at t, 0..1."""
    k = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))])
    m = np.gradient(c, k, axis=0)
    x = t * k[-1]
    i = np.clip(np.searchsorted(k, x, side='right') - 1, 0, len(k) - 2)
    h = (k[i + 1] - k[i])[:, None]
    u = ((x - k[i]) / h[:, 0])[:, None]
    return ((2 * u**3 - 3 * u**2 + 1) * c[i] + (u**3 - 2 * u**2 + u) * h * m[i] + (3 * u**2 - 2 * u**3) * c[i + 1] +
            (u**3 - u**2) * h * m[i + 1])


def talon(c, r):
    t = np.linspace(0, 1, ROWS)
    p = curve(c, t)
    d = np.gradient(p, axis=0)
    d /= np.linalg.norm(d, axis=1, keepdims=True)
    rad = r[0] * np.clip(1 - t ** 1.8, 0, 1)
    x = np.cross(d[0], [0.0, 0, 1] if abs(d[0][2]) < 0.9 else [1.0, 0, 0])
    P, N, F = [], [], []
    a = 2 * np.pi * np.arange(SIDES) / SIDES
    for j in range(ROWS):
        x = x - d[j] * (x @ d[j])
        x /= np.linalg.norm(x)
        y = np.cross(d[j], x)
        o = np.cos(a)[:, None] * x + np.sin(a)[:, None] * y
        slope = -(rad[min(j + 1, ROWS - 1)] - rad[max(j - 1, 0)]) / np.linalg.norm(p[min(j + 1, ROWS - 1)] - p[max(j - 1, 0)])
        n = o + d[j] * slope
        P.append(p[j] + o * rad[j])
        N.append(n / np.linalg.norm(n, axis=1, keepdims=True))
    for j in range(ROWS - 1):
        for k in range(SIDES):
            q, s = j * SIDES + k, j * SIDES + (k + 1) % SIDES
            F.append((q, s, s + SIDES))
            if j < ROWS - 2:
                F.append((q, s + SIDES, q + SIDES))
    base = ROWS * SIDES
    P.append(P[0].copy())
    N.append(np.repeat(-d[:1], SIDES, axis=0))
    F += [(base, base + k + 1, base + k) for k in range(1, SIDES - 1)]
    return np.concatenate(P), np.concatenate(N), np.array(F)


def main():
    check, old = '--check' in sys.argv, 0
    for side in ('left', 'right'):
        for part in 'ab':
            path = os.path.join(ASSETS, 'gauntlet_4_live_%s_%s.mdl' % (side, part))
            m = read(path)
            out, secs, pos, claws = [], [], 0, 0
            for a, n, mat in m['secs']:
                S = m['I'][a // 3:(a + n) // 3]
                gone, new = np.zeros(len(S), bool), []
                for k in parts(m['P'], S):
                    g = rings(m['P'], S[k])
                    if g is None:
                        continue
                    claws += 1
                    P, N, F = talon(*g)
                    o = m['P'][S[k]]
                    # (the old one's way round)
                    turn = np.cross(o[:, 1] - o[:, 0], o[:, 2] - o[:, 0])
                    wound = np.sign((turn * m['V'][S[k][:, 0]].view(np.uint8).reshape(len(k), -1)[:, 12:24].copy().view('<f4')).sum())
                    q = P[F]
                    mine = np.sign((np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]) * N[F[:, 0]]).sum())
                    if wound != mine:
                        F = F[:, ::-1]
                    V = np.repeat(m['V'][S[k][0, :1]], len(P), axis=0)
                    raw = V.view(np.uint8).reshape(len(P), -1)
                    raw[:, 0:12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
                    raw[:, 12:24] = N.astype('<f4').view(np.uint8).reshape(len(P), 12)
                    new.append(F.astype(np.uint32) + len(m['V']))
                    m['V'] = np.concatenate([m['V'], V])
                    gone[k] = True
                S = np.concatenate([S[~gone]] + new)
                out.append(S)
                secs.append((pos, S.size, mat))
                pos += S.size
            old += claws
            if claws and not check:
                m['I'], m['secs'] = np.concatenate(out), secs
                write(path, m)
                print('%s: %d claws' % (os.path.basename(path), claws))
    print('claws: %d %s' % (old, 'to smooth' if check else 'smoothed') if old else 'claws: every one smooth')
    return 1 if check and old else 0


if __name__ == '__main__':
    sys.exit(main())
