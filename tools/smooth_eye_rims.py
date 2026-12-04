"""Masculine FACE 3's lower eyelids (av_bhead_m2; the owner, 2026-11-29, in the headset: "some eye flaps at the bottom
left"; in 0.3.27 too). Its lower lids' skin sank up to 2.7 mm into the eyeball (FACE 1's 1.5), so the line where the two
cross ran in a zigzag: little teeth of skin over the eye. Here every skin point of the lid in front of the eyeball and
inside it (less than DEEP in: not the socket behind) goes out onto its surface (CLEAR outside), and the skin next to it
part of the way, so the lid rests on the eye in a clean line. The lid table (render.cpp kLids) is measured again after.

Usage: python -I tools/smooth_eye_rims.py [--dry] [head ...]      (then tools/make_lods.bat)
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import smooth_jaw as J  # noqa: E402  (load)

HEADS = ['av_bhead_m2']
EYE = {'m': (np.array((0.0338, 0.1781, -0.1097)), 0.0146)}   # (the eyeball: its centre, the right one, and radius)
CLEAR, DEEP, BLEND = 0.0005, 0.004, 0.003


def main():
    dry = '--dry' in sys.argv
    heads = [a for a in sys.argv[1:] if not a.startswith('--')] or HEADS
    for head in heads:
        b, st, raw, P, N, T = J.load(head)
        c0, r = EYE[head[len('av_bhead_')]]
        used = np.zeros(len(P), bool); used[np.unique(T)] = True
        Q = P.copy()
        moved_any = np.zeros(len(P), bool)
        for side in (-1, 1):
            c = c0 * np.array((side, 1, 1))
            d = P - c
            dl = np.linalg.norm(d, axis=1)
            sink = used & (dl < r + CLEAR) & (dl > r - DEEP) & (P[:, 2] < c[2] - 0.003) & (P[:, 1] < c[1] + 0.004)
            Q[sink] = c + d[sink] / dl[sink, None] * (r + CLEAR)
            moved_any |= sink
        lift = Q - P
        src = np.nonzero(moved_any)[0]
        if len(src):
            dist = np.linalg.norm(P[:, None] - P[None, src], axis=2)
            k = np.argmin(dist, axis=1)
            w = np.clip(1 - dist[np.arange(len(P)), k] / BLEND, 0, 1)
            w = w * w * (3 - 2 * w)
            follow = used & ~moved_any
            Q[follow] = P[follow] + lift[src][k][follow] * w[follow, None]
        mv = np.linalg.norm(Q - P, axis=1)
        print('%s: %d lid points lifted out of the eyes, %d moved in all, at most %.2f mm' % (
            head, int(moved_any.sum()), int((mv > 1e-6).sum()), mv.max() * 1000))
        if not dry:
            out = raw.copy()
            out[:, :12] = Q.astype('<f4').view(np.uint8).reshape(len(P), 12)
            b[24:24 + len(P) * st] = out.tobytes()
            open(os.path.join(J.A, head + '.mdl'), 'wb').write(bytes(b))


if __name__ == '__main__':
    main()
