"""BOB (HAIR 6) on the masculine body ends where the feminine one does (0.3.28; the owner, 2026-11-30, in the builder's
mirror: "how the hair is clipping into the back").

The masculine bob's strands at the back and behind the ears hung 15 cm below the eyes (the feminine bob's 11.5), down
the neck to the shoulders: with the head turned they lay in the shoulders, and kept out of them (main.cpp outOfBody) a
whole side of the bob, which swings as one piece, stood out sideways. Here everything of it below FROM (head space, m)
is drawn up toward FROM, so its lowest point is at TO: the same strands, tips and weights, shorter. The swing rig
(av_hair_6_m.swing) is unchanged: its chains end above FROM.

Run once (it finds the bob already at TO and stops if run again):

    python -I tools/bob_length.py      (then tools/hair_reach.py, the shading bake for av_hair_6_m, tools/make_lods.bat)
"""
import os
import struct

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATH = os.path.join(ROOT, 'app', 'assets_open', 'av_hair_6_m.mdl')
FROM, TO = -0.085, -0.115   # (the feminine bob's lowest point is -0.115)


def main():
    d = bytearray(open(PATH, 'rb').read())
    assert d[:4] == b'SMDL'
    ver, nv = struct.unpack_from('<2I', d, 4)
    assert ver >= 3
    a = np.frombuffer(d, np.uint8, nv * 52, 24).reshape(nv, 52)
    P = a[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    low = P[:, 1].min()
    if low >= TO - 0.002:
        print('  av_hair_6_m: already ends at %.3f: nothing to do' % low)
        return
    k = (TO - FROM) / (low - FROM)
    sel = P[:, 1] < FROM
    P[sel, 1] = FROM + (P[sel, 1] - FROM) * k
    # (normals: the drawn-up part's slope steeper by 1/k along y; the shader renormalises)
    N = a[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N[sel, 1] /= k
    N[sel] /= np.linalg.norm(N[sel], axis=1, keepdims=True)
    out = np.frombuffer(d, np.uint8, nv * 52, 24).reshape(nv, 52)
    out[:, :12] = P.astype('<f4').view(np.uint8).reshape(-1, 12)
    out[:, 12:24] = N.astype('<f4').view(np.uint8).reshape(-1, 12)
    open(PATH, 'wb').write(bytes(d))
    print('  av_hair_6_m: %d points below %.3f drawn up by %.2f: it ends at %.3f, was %.3f' % (sel.sum(), FROM, k, TO, low))


if __name__ == '__main__':
    main()
