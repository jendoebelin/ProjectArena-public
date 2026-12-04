"""HAIR's strand clumps end in points instead of square slabs (0.3.28; astrobleem's idea and method, the hair review of
2026-11-30, project-arena-hair-review_tips.zip; written here for the game's models. The owner: "check out what chad
sent ... pointy tips instead of slabs").

The hair models are strand clumps: each one a grid of vertices, u across it and v along it (a flat strip or a tube),
welded into its own piece. Each piece's tip is whichever end of v lies farther from the crown. From START of the way
along to the tip, each row of the clump is drawn in toward its own middle, smoothly, until at the tip it is TIP of its
width. Where each clump starts varies by JITTER, so the tips don't end in one line. Pieces that aren't a regular strip
(a style's cap, SPIKES' cones) are left alone.

Positions only: the same vertices, triangles, UVs and weights, so the .swing rigs still fit and nothing costs more to
draw; the far LODs (.lod: triangle lists over the same vertices) taper with them. The models are read from git's last
commit (HEAD), not the working file, so running it again doesn't taper twice.

    python -I tools/taper_hair_tips.py [--styles 1,2,...] [--dry]      (then tools/make_lods.bat)
"""
import os
import struct
import subprocess
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
CROWN = np.array([0.0, 0.07, 0.095])   # (head space: behind and above the head's middle)
START, TIP, JITTER = 0.45, 0.06, 0.25
STYLES = ['1', '2', '3', '3t', '4', '5', '6', '7', '7t', '8', '9', '9t', '11', '12', '13', '14']   # (not 10: DREADLOCKS' locs end blunt)


def islands(P, I):
    key = np.unique(np.round(P / 1e-5).astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1)
    par = np.arange(key.max() + 1)

    def find(x):
        r = x
        while par[r] != r:
            r = par[r]
        while par[x] != r:
            par[x], x = r, par[x]
        return r
    for t in I:
        ra = find(key[t[0]])
        for b in t[1:]:
            rb = find(key[b])
            if rb != ra:
                par[rb] = ra
    return np.array([find(x) for x in key])


def taper(data, seed=3):
    d = bytearray(data)
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    st = 52 if ver >= 3 else 44
    a = np.frombuffer(d, np.uint8, nv * st, 24).reshape(nv, st)
    P = a[:, :12].copy().view('<f4').reshape(nv, 3).astype(float)
    UV = a[:, 24:32].copy().view('<f4').reshape(nv, 2).astype(float)
    I = np.frombuffer(bytes(d), np.uint32, ni, 24 + nv * st).reshape(-1, 3)
    comp = islands(P, I)
    rng = np.random.default_rng(seed)
    out = P.copy()
    done = skipped = 0
    for c in np.unique(comp):
        idx = np.nonzero(comp == c)[0]
        vs = np.round(UV[idx, 1], 4)
        rows = np.unique(vs)
        counts = np.array([np.sum(vs == r) for r in rows])
        common = np.bincount(counts).argmax()
        if len(rows) < 4 or len(idx) > 400 or common < 2 or np.sum(counts != common) > 1:
            skipped += 1   # (a cone already ends in a point: one vertex a row; a cap is no strip)
            continue
        lo, hi = rows[0], rows[-1]
        c0 = P[idx[vs == lo]].mean(0)
        c1 = P[idx[vs == hi]].mean(0)
        tip_at_hi = np.linalg.norm(c1 - CROWN) > np.linalg.norm(c0 - CROWN)
        s0 = float(np.clip(START + JITTER * (rng.random() - 0.5), 0.05, 0.9))
        for r in rows:
            t = (r - lo) / (hi - lo)
            t = t if tip_at_hi else 1.0 - t   # (0 at the root, 1 at the tip)
            if t <= s0:
                continue
            x = (t - s0) / (1.0 - s0)
            x = x * x * (3 - 2 * x)
            ri = idx[vs == r]
            mid = P[ri].mean(0)
            out[ri] = mid + (P[ri] - mid) * (1.0 - (1.0 - TIP) * x)
        done += 1
    a[:, :12] = out.astype('<f4').view(np.uint8).reshape(nv, 12)
    return bytes(d), done, skipped


def main():
    styles = STYLES
    if '--styles' in sys.argv:
        styles = sys.argv[sys.argv.index('--styles') + 1].split(',')
    dry = '--dry' in sys.argv
    for s in styles:
        for b in 'mf':
            name = 'av_hair_%s_%s.mdl' % (s, b)
            rel = 'app/assets_open/' + name
            data = subprocess.run(['git', '-C', ROOT, 'show', 'HEAD:' + rel], capture_output=True, check=True).stdout
            out, done, skipped = taper(data)
            print('  %-18s %3d clumps tapered, %2d pieces left alone' % (name, done, skipped))
            if not dry:
                open(os.path.join(ASSETS, name), 'wb').write(out)


if __name__ == '__main__':
    main()
