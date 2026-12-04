"""Feminine FACE 5's jaw (av_bhead_f4, 0.3.27's character; the owner, 2026-11-29, in the headset: "something coming
from her chin going down her neck crinkled"). The head is FACE 1's mesh reshaped, and under the jaw the reshaping
left lumps: ridges the shape has, not the lighting. Here the reshaping itself (each vertex's offset from FACE 1's
place) is smoothed under the jaw: each pass moves a vertex's offset toward its neighbours' average, by its share of
the region (1 under the jaw, fading over FADE metres to 0 at the chin, the cheeks and the neck's seam), so the face's
own shape stays and only the ripples go. The normals there are then worked out again from the new surface (blended
the same way). Then tools/make_lods.bat.

Usage: python -I tools/smooth_jaw.py [--dry] [--passes N]
"""
import os
import struct
import sys
from collections import Counter

import numpy as np

A = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'app', 'assets_open')
SKIN = 4
HEADS = [('av_bhead_f4', 'av_bhead_f', 0.09), ('av_bhead_m4', 'av_bhead_m', 0.105)]   # feminine and masculine FACE 5
# (masculine FACE 5 too, 0.3.28: the owner, 2026-11-29, the same crinkle; then tools/fix_face_seams.py pins the seams)


def load(name):
    b = bytearray(open(os.path.join(A, name + '.mdl'), 'rb').read())
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    st = 52 if ver >= 3 else 44
    raw = np.frombuffer(bytes(b[24:24 + nv * st]), np.uint8).reshape(nv, st)
    f = raw[:, :24].copy().view('<f4').reshape(nv, 6).astype(np.float64)
    o = 24 + nv * st
    idx = np.frombuffer(bytes(b[o:o + ni * 4]), '<u4').astype(np.int64)
    o += ni * 4
    secs = [struct.unpack_from('<3I', b, o + 12 * s) for s in range(ns)]
    o += 12 * ns
    chans = []
    for _ in range(nm):
        chans.append((struct.unpack_from('<I', b, o + 40)[0] >> 8) & 0xff)
        o += 172
    T = np.concatenate([idx[s0:s0 + c].reshape(-1, 3) for s0, c, mi in secs if chans[mi] == SKIN])
    return b, st, raw, f[:, :3], f[:, 3:6], T


def ss(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def main():
    for HEAD, BASE, BELOW in HEADS:
        smooth(HEAD, BASE, BELOW)


def smooth(HEAD, BASE, BELOW):
    dry = '--dry' in sys.argv
    passes = int(sys.argv[sys.argv.index('--passes') + 1]) if '--passes' in sys.argv else 40
    b, st, raw, P, N, T = load(HEAD)
    _, _, _, P0, _, T0 = load(BASE)
    assert np.array_equal(T, T0)
    # points that share a place (the texture's seams) move as one
    key = np.unique(np.round(P, 6), axis=0, return_inverse=True)[1].ravel()
    K = key.max() + 1
    Q = np.zeros((K, 3)); np.add.at(Q, key, P); cnt = np.bincount(key, minlength=K)[:, None]; Q /= cnt
    Q0 = np.zeros((K, 3)); np.add.at(Q0, key, P0); Q0 /= cnt
    nb = [set() for _ in range(K)]
    for t in key[T]:
        for i in range(3):
            nb[t[i]].update((t[(i + 1) % 3], t[(i + 2) % 3]))
    nb = [np.array(sorted(s - {i})) for i, s in enumerate(nb)]
    # the open edge at the neck stays where it is
    c = Counter()
    for t in key[T]:
        for x, y in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            c[tuple(sorted((int(x), int(y))))] += 1
    edge = np.array(sorted({v for e, n in c.items() if n == 1 for v in e}))
    edge = edge[Q[edge, 1] < BELOW]
    # the region: under the jaw (below the mouth, behind the chin), fading toward the chin, the cheeks and the seam
    y, z = Q[:, 1], Q[:, 2]
    w = (1 - ss(0.105, 0.125, y)) * (1 - ss(-0.115, -0.095, -z) * 0) * ss(-0.135, -0.11, z)
    w *= ss(0.0, 0.006, np.min(np.linalg.norm(Q[:, None] - Q[None, edge], axis=2), axis=1))
    D = Q - Q0
    for _ in range(passes):
        avg = np.array([D[n].mean(0) if len(n) else D[i] for i, n in enumerate(nb)])
        D = D + 0.5 * w[:, None] * (avg - D)
    Qn = Q0 + D
    moved = np.linalg.norm(Qn - Q, axis=1)
    print('%s: %d points in the region, %d moved, at most %.1f mm, on average %.2f mm' % (
        HEAD, int((w > 0.01).sum()), int((moved > 1e-5).sum()), moved.max() * 1000, moved[moved > 1e-5].mean() * 1000))
    Pn = Qn[key]
    # the normals there from the new surface (area-weighted, one per place), blended by the region's share
    fn = np.cross(Pn[T[:, 1]] - Pn[T[:, 0]], Pn[T[:, 2]] - Pn[T[:, 0]])
    acc = np.zeros((K, 3))
    for k in range(3):
        np.add.at(acc, key[T[:, k]], fn)
    S = acc[key] / np.maximum(np.linalg.norm(acc[key], axis=1), 1e-12)[:, None]
    ww = np.clip(w[key] * 1.5, 0, 1)[:, None]
    used = np.zeros(len(P), bool); used[np.unique(T)] = True
    Nn = N.copy()
    m = N * (1 - ww) + S * ww
    Nn[used] = (m / np.maximum(np.linalg.norm(m, axis=1), 1e-12)[:, None])[used]
    Pn[~used] = P[~used]
    if not dry:
        out = raw.copy()
        out[:, :24] = np.hstack([Pn, Nn]).astype('<f4').view(np.uint8).reshape(len(P), 24)
        b[24:24 + len(P) * st] = out.tobytes()
        open(os.path.join(A, HEAD + '.mdl'), 'wb').write(bytes(b))


if __name__ == '__main__':
    main()
