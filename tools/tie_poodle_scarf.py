"""CHERRY POODLE SKIRT's neck scarf tied (the owner's MOJO picture, 2026-12-24 02:51: two flat pieces on the chest).

The imported scarf is 112 triangles, its band lost inside the blouse and its two ends flat. Here it is laid again: a rolled
band round the blouse's neckline, a knot, and two ends that fall over the chest in folds. Its material (its colour, or
TRIM under a COUNTRY KIT), and the bones of the blouse under it, are kept. Then the far models:
    build/tools/make_lods.exe av_top_20_m.mdl av_top_20_f.mdl av_top_20c_m.mdl av_top_20c_f.mdl   (in app/assets_open)
Running it again changes nothing.

    py -3.10 tools/tie_poodle_scarf.py [--check]
"""
import os
import sys

import numpy as np

from fix_neck_seams import ASSETS, read, tris, write

SCARF, BLOUSE = 3, 4
AROUND, ROLL = 56, 10


def neckline(P, T):
    q, w = np.unique(np.round(P / 5e-5).astype(np.int64), axis=0, return_inverse=True)
    w = w.ravel()
    Q = np.zeros((len(q), 3))
    Q[w] = P
    E = np.sort(np.concatenate([w[T][:, [0, 1]], w[T][:, [1, 2]], w[T][:, [2, 0]]]), axis=1)
    u, n = np.unique(E, axis=0, return_counts=True)
    r = Q[np.unique(u[n == 1])]
    return r[(np.abs(r[:, 0]) < 0.12) & (r[:, 1] > -0.12)]


def front(P, T, x, y):
    """The blouse's foremost depth at points x, y (seen from the front)."""
    A, B, C = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    d = (B[:, 0] - A[:, 0]) * (C[:, 1] - A[:, 1]) - (C[:, 0] - A[:, 0]) * (B[:, 1] - A[:, 1])
    ok = np.abs(d) > 1e-12
    A, B, C, d = A[ok], B[ok], C[ok], d[ok]
    px, py = x.ravel()[:, None], y.ravel()[:, None]
    v = ((px - A[:, 0]) * (C[:, 1] - A[:, 1]) - (C[:, 0] - A[:, 0]) * (py - A[:, 1])) / d
    w = ((B[:, 0] - A[:, 0]) * (py - A[:, 1]) - (px - A[:, 0]) * (B[:, 1] - A[:, 1])) / d
    z = A[:, 2] + v * (B[:, 2] - A[:, 2]) + w * (C[:, 2] - A[:, 2])
    z = np.where((v >= -1e-6) & (w >= -1e-6) & (v + w <= 1 + 1e-6), z, 9.0)
    return z.min(1).reshape(x.shape)


def grid(n, m, at, wrap):
    F = []
    for i in range(n if wrap[0] else n - 1):
        for j in range(m if wrap[1] else m - 1):
            a, b = at + i * m + j, at + i * m + (j + 1) % m
            c, d = at + ((i + 1) % n) * m + j, at + ((i + 1) % n) * m + (j + 1) % m
            F += [(a, b, d), (a, d, c)]
    return F


def scarf(P, T):
    r = neckline(P, T)
    mid = np.array([0.0, 0.0, 0.5 * (r[:, 2].min() + r[:, 2].max())])
    a = np.arctan2(r[:, 0], -(r[:, 2] - mid[2]))
    k = np.argsort(a)
    a, r = a[k], r[k]
    t = np.linspace(-np.pi, np.pi, AROUND, endpoint=False)
    c = np.stack([np.interp(t, a, r[:, i], period=2 * np.pi) for i in range(3)], 1)
    for _ in range(3):   # (the cut edge's small steps)
        c = 0.5 * c + 0.25 * (np.roll(c, 1, 0) + np.roll(c, -1, 0))
    V, F = [], []
    # the band: rolled cloth, a little twisted, thinner toward the knot
    along = np.roll(c, -1, 0) - np.roll(c, 1, 0)
    along /= np.linalg.norm(along, axis=1, keepdims=True)
    out = c - mid
    out[:, 1] = 0
    out -= along * (out * along).sum(1, keepdims=True)
    out /= np.linalg.norm(out, axis=1, keepdims=True)
    up = np.cross(out, along)
    up *= np.sign(up[:, 1:2])
    c = c + out * 0.0020 + up * 0.0015
    q = 2 * np.pi * np.arange(ROLL) / ROLL
    slim = 1 - 0.30 * np.exp(-(t / 0.35) ** 2)
    for i in range(AROUND):
        fold = 1 + 0.10 * np.cos(3 * (q + 1.2 * t[i])) + 0.05 * np.sin(5 * t[i])
        V.append(c[i] + (out[i] * (np.cos(q) * 0.0050)[:, None] + up[i] * (np.sin(q) * 0.0095)[:, None]) * (fold * slim[i])[:, None])
    F += grid(AROUND, ROLL, 0, (True, True))
    # the knot, on the band at the front
    at = sum(len(v) for v in V)
    f = np.argmin(np.abs(t))
    kc = c[f] + np.array([0.0, -0.005, -0.004])
    n, s = 9, 14
    for i in range(n):
        e = np.pi * (i + 0.02) / (n - 1 + 0.04) - np.pi / 2
        b = 2 * np.pi * np.arange(s) / s
        w = 1 + 0.07 * np.cos(3 * b + 2.5 * e)
        V.append(kc + np.stack([np.cos(e) * np.cos(b) * 0.0135 * w, np.full(s, np.sin(e) * 0.0125), np.cos(e) * np.sin(b) * 0.0105 * w], 1))
    F += grid(n, s, at, (False, True))
    # the two ends: from under the knot, spreading, in folds, each to a point
    for side, reach, drop, wide, ph in ((-1, 0.050, 0.118, 0.023, 0.4), (1, 0.026, 0.132, 0.021, 1.7)):
        at = sum(len(v) for v in V)
        n, s = 17, 13
        u = np.linspace(0, 1, n)[:, None]
        g = np.linspace(-1, 1, s)[None]
        half = 0.0055 + (wide - 0.0055) * np.clip(u / 0.66, 0, 1) ** 0.9
        half = np.where(u > 0.66, wide * np.clip(1 - (u - 0.66) / 0.34, 0.02, 1), half)
        d = np.array([side * reach, -drop]) / np.hypot(reach, drop)
        L = np.hypot(reach, drop)
        x = kc[0] + side * 0.004 + d[0] * L * u - d[1] * g * half
        y = kc[1] - 0.006 + d[1] * L * u + d[0] * g * half
        # (the cloth hangs from one height to the next: the chest's foremost within 14 mm, not every dent of it)
        z = np.min([front(P, T, x + ox, y + oy) for ox in (-0.014, 0, 0.014) for oy in (-0.010, 0, 0.010)], axis=0)
        z = np.where(z > 1, kc[2], z)
        for _ in range(4):
            p = np.pad(z, 1, mode='edge')
            z = 0.5 * z + 0.125 * (p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:])
        z = np.minimum(z, front(P, T, x, y))
        wave = 0.5 + 0.5 * np.cos(np.pi * (1.9 * g + 0.5 * u) + ph)
        z = z - 0.0040 - 0.0060 * wave * np.clip(1.25 * u + 0.25, 0, 1)
        z = z * np.clip(u / 0.12, 0, 1) + np.minimum(z, kc[2] + 0.002) * (1 - np.clip(u / 0.12, 0, 1))
        V.append(np.stack([x + 0 * z, y + 0 * z, z], 2).reshape(-1, 3))
        F += grid(n, s, at, (False, False))
    V, F = np.concatenate(V), np.array(F)
    N = np.zeros_like(V)
    fn = np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])
    # (every piece's faces outward: from the band's and the knot's middle, and forward for the ends)
    nb = AROUND * ROLL
    piece = np.where(F[:, 0] < nb, 0, np.where(F[:, 0] < nb + 9 * 14, 1, 2))
    m = V[F].mean(1)
    away = np.where((piece == 0)[:, None], m - c[np.minimum(F[:, 0] // ROLL, AROUND - 1)],
                    np.where((piece == 1)[:, None], m - kc, np.array([[0, 0, -1.0]])))
    flip = (fn * away).sum(1) < 0
    F[flip] = F[flip][:, ::-1]
    fn[flip] *= -1
    for i in range(3):
        np.add.at(N, F[:, i], fn)
    return V, N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12), F


def follow(raw, V, P, B, W, held):
    """The blouse's bones, evened over 3 cm so no fold tears; the knot, and the ends where they leave it, as one piece."""
    at = np.where(held[:, None], V[held].mean(0), V)
    full = np.zeros((len(P), 256))
    for i in range(4):
        np.add.at(full, (np.arange(len(P)), B[:, i]), W[:, i] / 255.0)
    d = np.linalg.norm(at[:, None] - P[None], axis=2)
    k = np.exp(-0.5 * (d - d.min(1, keepdims=True)) * (d + d.min(1, keepdims=True)) / 0.030 ** 2)
    mix = k @ full / k.sum(1, keepdims=True)
    b = np.argsort(-mix, axis=1)[:, :4]
    w = np.take_along_axis(mix, b, 1)
    w = np.round(255 * w / w.sum(1, keepdims=True)).astype(int)
    w[:, 0] += 255 - w.sum(1)
    raw[:, 44:48], raw[:, 48:52] = b.astype(np.uint8), w.astype(np.uint8)


def main():
    check, old = '--check' in sys.argv, 0
    for t in ('20', '20c'):
        for g in 'mf':
            path = os.path.join(ASSETS, 'av_top_%s_%s.mdl' % (t, g))
            m = read(path)
            if m['secs'][SCARF][1] != 112 * 3:
                continue
            old += 1
            if check:
                continue
            T = tris(m, BLOUSE)
            V, N, F = scarf(m['P'], T)
            ids = np.unique(T)
            near = ids[np.linalg.norm(V[:, None] - m['P'][ids][None], axis=2).argmin(1)]
            raw = m['V'][near].copy()
            raw[:, 0:12] = V.astype('<f4').view(np.uint8).reshape(len(V), 12)
            raw[:, 12:24] = N.astype('<f4').view(np.uint8).reshape(len(V), 12)
            nb, nk = AROUND * ROLL, 9 * 14
            held = np.zeros(len(V), bool)
            held[nb:nb + nk] = True
            for e in range(2):
                held[nb + nk + e * 17 * 13:][:3 * 13] = True
            held[:nb] = np.linalg.norm(V[:nb] - V[nb:nb + nk].mean(0), axis=1) < 0.018
            follow(raw, V, m['P'][ids], m['V'][ids, 44:48].astype(int), m['V'][ids, 48:52].astype(float), held)
            F = F.astype(np.uint32) + len(m['V'])
            m['V'] = np.concatenate([m['V'], raw])
            out, secs, pos = [], [], 0
            for k, (a, n, c) in enumerate(m['secs']):
                S = F if k == SCARF else m['I'][a // 3:(a + n) // 3]
                out.append(S)
                secs.append((pos, S.size, c))
                pos += S.size
            m['I'], m['secs'] = np.concatenate(out), secs
            write(path, m)
            print('%s: a scarf of %d triangles' % (os.path.basename(path), len(F)))
    print('scarves: %d %s' % (old, 'to tie' if check else 'tied (now the far models: make_lods)') if old else 'scarves: tied')
    return 1 if check and old else 0


if __name__ == '__main__':
    sys.exit(main())
