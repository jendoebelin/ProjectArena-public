"""How far each swinging chain's hair hangs past the chain's last point, into its .swing (0.3.28; the owner, 2026-11-30,
in the builder's mirror: "how the hair is clipping into the back").

A style's chains (tools/build_open_assets.py write_hair_rig) run from where its hair comes free to the middle of that
hair's free part, not to its ends: BOB's strands hang 8 cm past its chains' ends, down the nape and over the shoulders.
The game keeps the chains' points out of the shoulders and back (main.cpp outOfBody), so those ends swung into them.
Here, for each chain, the hair on its last bone (half its weight or more) is measured along the chain's last segment:
how far its far end reaches, as a multiple of the segment (REACH_Q of its points no farther). Written as the chain line's
fifth number ('chain k c follow limit reach'); the game keeps that point out of the body too. Under 1.05: left out.

    python -I tools/hair_reach.py [--dry]
"""
import os
import re
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
REACH_Q = 98


def chains(text):
    out, cur = [], None
    for ln in text.split('\n'):
        f = ln.split()
        if f and f[0] == 'chain':
            cur = dict(line=ln, pts=[])
            out.append(cur)
        elif cur is not None and len(f) == 3:
            try:
                cur['pts'].append(np.array([float(v) for v in f]))
            except ValueError:
                pass
    return out


def reach_of(model, text):
    b = open(os.path.join(ASSETS, model + '.mdl'), 'rb').read()
    ver, nv = struct.unpack_from('<2I', b, 4)
    if b[:4] != b'SMDL' or ver < 3:
        return None
    a = np.frombuffer(b, np.uint8, nv * 52, 24).reshape(nv, 52)
    P = a[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    bi, bw = a[:, 44:48].astype(int), a[:, 48:52].astype(float) / 255.0
    res, bone = [], 1
    for ch in chains(text):
        n = len(ch['pts'])
        last = bone + n - 2
        w = (bw * (bi == last)).sum(1)
        R0, R1 = ch['pts'][-2], ch['pts'][-1]
        L = float(np.linalg.norm(R1 - R0))
        sel = w >= 0.5
        r = 1.0
        if sel.any() and L > 1e-5:
            t = (P[sel] - R0) @ ((R1 - R0) / L) / L
            r = max(1.0, float(np.percentile(t, REACH_Q)))
        res.append(r)
        bone += n - 1
    return res


def main():
    dry = '--dry' in sys.argv
    for fn in sorted(os.listdir(ASSETS)):
        if not fn.endswith('.swing') or not fn.startswith('av_hair_'):   # (hair only: the BANDANA, the antennae, the
            continue                                                        #  horsehair and the earrings as they were)
        model = fn[:-6]
        if not os.path.exists(os.path.join(ASSETS, model + '.mdl')):
            continue
        path = os.path.join(ASSETS, fn)
        text = open(path, newline='').read()
        rs = reach_of(model, text)
        if rs is None:
            continue
        k = iter(rs)
        lines = []
        for ln in text.split('\n'):
            f = ln.split()
            if f and f[0] == 'chain':
                r = next(k)
                f = f[:5] + (['%.2f' % r] if r >= 1.05 else [])
                ln = ' '.join(f)
            lines.append(ln)
        new = '\n'.join(lines)
        print('  %-18s chains reach %s' % (model, ' '.join('%.2f' % r for r in rs)))
        if not dry and new != text:
            open(path, 'w', newline='').write(new)


if __name__ == '__main__':
    main()
