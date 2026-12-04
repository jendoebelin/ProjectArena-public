"""FACE 5 and 6's necks (0.3.28; the owner, 2026-11-29, in the headset: "the necks are not attached to the head, there
is a small gap"). Those heads (av_bhead_<m|f>4 and 5, and m5s) are FACE 1's head mesh reshaped to their own faces,
and the reshaping moved the head's open bottom edge, where it meets the neck, by up to 3.5 mm (masculine) and 7 mm
(feminine FACE 5), while the neck stays where FACE 1's edge is: a sliver of gap under the jaw. Here each such head's
seam (FACE 1's lowest open edge ring) goes back to exactly FACE 1's place, and the vertices within BLEND metres of it
move part of the way (a smooth falloff), so no ridge forms. Normals are left as they are (the moves are millimetres).

Usage: python -I tools/fix_face_seams.py [--dry]      (then tools/make_lods.bat)
"""
import struct
import sys
from collections import Counter

import numpy as np

A = __import__('os').path.join(__import__('os').path.dirname(__import__('os').path.dirname(__import__('os').path.abspath(__file__))), 'app', 'assets_open')
BLEND = 0.015
FACES = {'av_bhead_m': (['av_bhead_m1', 'av_bhead_m2', 'av_bhead_m3', 'av_bhead_m4', 'av_bhead_m5', 'av_bhead_m5s'], 0.105),
         'av_bhead_f': (['av_bhead_f1', 'av_bhead_f2', 'av_bhead_f3', 'av_bhead_f4', 'av_bhead_f5'], 0.09)}
# (FACE 2-4, av_bhead_<m|f>1-3, 0.3.28: their seams were up to 4.5 mm off FACE 1's too: dark specks along the neck, the
# owner, 2026-11-29. Their vertices are in an order of their own: each seam point goes to its nearest on FACE 1's)


def load(name):
    b = bytearray(open('%s/%s.mdl' % (A, name), 'rb').read())
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    st = 52 if ver >= 3 else 44
    raw = np.frombuffer(bytes(b[24:24 + nv * st]), np.uint8).reshape(nv, st)
    P = raw[:, :12].copy().view('<f4').reshape(nv, 3).astype(np.float64)
    T = np.frombuffer(bytes(b[24 + nv * st:24 + nv * st + ni * 4]), '<u4').reshape(-1, 3)
    return b, st, raw, P, T


def seam_of(P, T, below):
    c = Counter()
    for t in T:
        for a, bb in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])):
            c[tuple(sorted((int(a), int(bb))))] += 1
    B = np.array(sorted({v for e, n in c.items() if n == 1 for v in e}))
    return B[P[B, 1] < below]


def main():
    dry = '--dry' in sys.argv
    for base, (variants, below) in FACES.items():
        _, _, _, P0, T0 = load(base)
        seam = seam_of(P0, T0, below)
        # how far each vertex is from the seam (on FACE 1's head): its share of the move, 1 on the seam to 0 at BLEND
        d = np.min(np.linalg.norm(P0[:, None, :] - P0[None, seam, :], axis=2), axis=1)
        share = np.clip(1 - d / BLEND, 0, 1)
        share = share * share * (3 - 2 * share)
        for v in variants:
            b, st, raw, P, T = load(v)
            own = seam_of(P, T, below)   # (its own seam, matched to FACE 1's by place: the orders may differ)
            tgt = P0[seam][np.argmin(np.linalg.norm(P[own][:, None, :] - P0[None, seam, :], axis=2), axis=1)]
            dv = np.min(np.linalg.norm(P[:, None, :] - P[None, own, :], axis=2), axis=1)
            sh = np.clip(1 - dv / BLEND, 0, 1)
            sh = sh * sh * (3 - 2 * sh)
            near = np.argmin(np.linalg.norm(P[:, None, :] - P[None, own, :], axis=2), axis=1)
            Q = P + (tgt - P[own])[near] * sh[:, None]
            moved = np.linalg.norm(Q - P, axis=1)
            print('%-14s seam back to %s: %d vertices moved, at most %.1f mm' % (v, base, int((moved > 1e-7).sum()), moved.max() * 1000))
            if not dry:
                out = raw.copy()
                out[:, :12] = Q.astype('<f4').view(np.uint8).reshape(len(Q), 12)
                b[24:24 + len(Q) * st] = out.tobytes()
                open('%s/%s.mdl' % (A, v), 'wb').write(bytes(b))


if __name__ == '__main__':
    main()
