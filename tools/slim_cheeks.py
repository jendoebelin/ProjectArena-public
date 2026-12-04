"""Feminine FACE 6's cheeks, slimmer (0.3.28; the owner, 2026-11-29: "face six female is bloated ... Slim the cheeks
please"). av_bhead_f5's lower face was 3-4 mm wider each side than FACE 1's at the cheeks and jaw, and fuller in front
of them. Here the cheeks and the jaw's sides are drawn in toward the middle (up to SLIM of their distance from it) and
a little back, smoothly: nothing moves at the eyes (the blink's lid table is measured off them), the nose, the lips or
the neck's seam, and the change fades out over a few centimetres round the cheeks, so no edge or dent forms. The
normals there are worked out again from the new surface. Then tools/make_lods.bat.

Usage: python -I tools/slim_cheeks.py [--dry]
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import smooth_jaw as J  # noqa: E402  (load)

HEAD = 'av_bhead_f5'
SLIM, BACK = 0.10, 0.003
EYE = np.array((0.0345, 0.1711, -0.0997))   # (the right eye's centre, render.cpp kLids)


def ss(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def main():
    dry = '--dry' in sys.argv
    b, st, raw, P, N, T = J.load(HEAD)
    used = np.zeros(len(P), bool)
    used[np.unique(T)] = True
    x, y, z = P[:, 0], P[:, 1], P[:, 2]
    ax = np.abs(x)
    # the cheeks: below the eyes, above the jaw's underside, out from the nose and lips, in front of the ears
    w = ss(0.022, 0.040, ax)                                   # (not the nose, the lips, the chin's middle)
    w *= 1 - ss(0.150, 0.162, y)                               # (below the eyes: under the lower lids)
    w *= ss(0.080, 0.098, y)                                   # (above the jaw's underside and the neck)
    w *= 1 - ss(-0.040, -0.015, z)                             # (in front of the ears)
    d_eye = np.linalg.norm(np.stack([ax - EYE[0], y - EYE[1], z - EYE[2]], 1), axis=1)
    w *= ss(0.022, 0.034, d_eye)                               # (nothing near the eyes)
    w *= np.exp(-((y - 0.125) / 0.030) ** 2) * 0.5 + 0.5       # (most at the cheekbones' fullness)
    Q = P.copy()
    Q[:, 0] = x * (1 - SLIM * w)
    Q[:, 2] = z + BACK * w * ss(0.03, 0.06, ax)
    moved = np.linalg.norm(Q - P, axis=1)
    print('%s: %d vertices moved, at most %.1f mm, on average %.2f mm' % (
        HEAD, int((moved > 1e-6).sum()), moved.max() * 1000, moved[moved > 1e-6].mean() * 1000))
    # the normals there, from the new surface (one per place; blended by the share moved)
    key = np.unique(np.round(Q, 6), axis=0, return_inverse=True)[1].ravel()
    fn = np.cross(Q[T[:, 1]] - Q[T[:, 0]], Q[T[:, 2]] - Q[T[:, 0]])
    acc = np.zeros((key.max() + 1, 3))
    for k in range(3):
        np.add.at(acc, key[T[:, k]], fn)
    S = acc[key] / np.maximum(np.linalg.norm(acc[key], axis=1), 1e-12)[:, None]
    k = np.clip(w * 3, 0, 1)[:, None]
    Nn = N * (1 - k) + S * k
    Nn = Nn / np.maximum(np.linalg.norm(Nn, axis=1), 1e-12)[:, None]
    Nn[~used] = N[~used]
    if not dry:
        out = raw.copy()
        out[:, :24] = np.hstack([Q, Nn]).astype('<f4').view(np.uint8).reshape(len(P), 24)
        b[24:24 + len(P) * st] = out.tobytes()
        open(os.path.join(J.A, HEAD + '.mdl'), 'wb').write(bytes(b))


if __name__ == '__main__':
    main()
