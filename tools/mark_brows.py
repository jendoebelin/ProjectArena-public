"""The brows marked in every head (0.3.28; the owner, 2026-11-30: the feminine eyes' outer corners, shut, showed the
eyeliner torn in two). A head's brows' section holds two pieces each side: the eyeliner with the lashes round the eye,
and the brow above it. The blink (render.cpp lidClose) closed the liner and kept the brows still by a plane between them
(kLids' brow line), but on the feminine faces the liner's wing reaches past that plane at the outer corner: its lower
part stayed up while the liner below it closed, and the lid showed between them. Here each brow piece (an island of
the section's triangles lying wholly above the eye) is marked, UV1.y = 1 on its vertices (the heads use no UV1), so
the blink keeps exactly the brows still and lets the whole liner bend.

Usage: python -I tools/mark_brows.py [--dry]      (then tools/make_lods.bat)
"""
import os
import struct
import sys

import numpy as np

A = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'app', 'assets_open')
HEADS = ['av_bhead_m', 'av_bhead_m1', 'av_bhead_m2', 'av_bhead_m3', 'av_bhead_m4', 'av_bhead_m5', 'av_bhead_m5s',
         'av_bhead_f', 'av_bhead_f1', 'av_bhead_f2', 'av_bhead_f3', 'av_bhead_f4', 'av_bhead_f5']
EYE_Y = {'m': 0.1781, 'f': 0.1711}
BROWS = 6   # (avatar.h CH_HAIR: the brows' section)


def islands(P, T):
    key = np.unique(np.round(P, 5), axis=0, return_inverse=True)[1].ravel()
    par = list(range(key.max() + 1))

    def find(x):
        while par[x] != x:
            par[x] = par[par[x]]
            x = par[x]
        return x
    for t in key[T]:
        for p, q in ((t[0], t[1]), (t[1], t[2])):
            a, b = find(p), find(q)
            if a != b:
                par[a] = b
    return np.array([find(k) for k in key])


def main():
    dry = '--dry' in sys.argv
    for h in HEADS:
        b = bytearray(open(os.path.join(A, h + '.mdl'), 'rb').read())
        ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
        assert ver >= 3
        st = 52
        raw = np.frombuffer(bytes(b[24:24 + nv * st]), np.uint8).reshape(nv, st).copy()
        P = raw[:, :12].copy().view('<f4').reshape(nv, 3).astype(float)
        idx = np.frombuffer(bytes(b[24 + nv * st:24 + nv * st + ni * 4]), '<u4').astype(np.int64)
        o = 24 + nv * st + ni * 4
        secs = [struct.unpack_from('<3I', b, o + 12 * s) for s in range(ns)]
        o += 12 * ns
        chans = []
        for _ in range(nm):
            chans.append((struct.unpack_from('<I', b, o + 40)[0] >> 8) & 0xff)
            o += 172
        T = np.concatenate([idx[s0:s0 + c].reshape(-1, 3) for s0, c, mi in secs if chans[mi] == BROWS])
        used = np.unique(T)
        lab = islands(P, T)
        eye = EYE_Y[h[len('av_bhead_')]]
        brow = np.zeros(nv, bool)
        n_islands = 0
        for g in np.unique(lab[used]):
            vs = used[lab[used] == g]
            n_islands += 1
            if P[vs, 1].min() > eye + 0.004:   # (wholly above the eye: a brow; the liner and lashes reach below it)
                brow[vs] = True
        u1 = raw[:, 32:40].copy().view('<f4').reshape(nv, 2)
        assert np.all(u1[used] == 0), h + ': its brows section already uses UV1'
        u1[brow, 1] = 1.0
        raw[:, 32:40] = u1.astype('<f4').view(np.uint8).reshape(nv, 8)
        print('%-14s %d islands, %d brow vertices marked of %d' % (h, n_islands, int(brow.sum()), len(used)))
        if not dry:
            b[24:24 + nv * st] = raw.tobytes()
            open(os.path.join(A, h + '.mdl'), 'wb').write(bytes(b))


if __name__ == '__main__':
    main()
