"""REGALIA's back plate cleared for the Shieldcaster (the owner on MOJO, 2026-12-24: REGALIA's "looks to be the only one
that had issues"). The gauntlet has a glowing jewel in a raised frame just where the caster's foot stands: the foot stood in
it, the jewel and the frame out at both sides. The caster takes the jewel's place; the small jewels stay.

Only the caster's own asset set (app/assets_aster_quest, laid over the open one in a build that has it) gets the cleared
plate; a build without the caster keeps app/assets_open's, jewel and all. Made from that one each time.

    python -I tools/seat_regalia_aster.py [--check]
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fix_neck_seams import ASSETS, read, write   # noqa: E402

OUT = os.path.join(os.path.dirname(ASSETS), 'assets_aster_quest')
N = np.array([1, -.261, -.147]) / np.linalg.norm([1, -.261, -.147])   # (off the plate, right hand: aster_quest.h seated)
FOOT = np.array([.0673, .018, .010]) + N * .006 + np.array([0, .005, 0])
SIZES = {48, 300}   # (the jewel's triangles, its frame's)


def cleared(m, left):
    P, I = m['P'] * ([-1, 1, 1] if left else [1, 1, 1]), m['I']
    _, inv = np.unique(np.round(P * 1e5).astype(int), axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    par = np.arange(inv.max() + 1)

    def root(x):
        while par[x] != x:
            par[x] = par[par[x]]
            x = par[x]
        return x
    for t in inv[I]:
        a, b, c = map(root, t)
        par[b] = a
        par[root(c)] = root(a)
    lab = np.array([root(x) for x in inv[I[:, 0]]])
    gone = np.zeros(len(I), bool)
    found = set()
    for k in np.unique(lab):
        t = lab == k
        q = P[np.unique(I[t])] - FOOT
        mid = (q.min(0) + q.max(0)) / 2
        if int(t.sum()) in SIZES and np.linalg.norm(mid) < .016 and (q @ N).max() > -.002:
            gone |= t
            found.add(int(t.sum()))
    assert found == SIZES, found
    secs, at = [], 0
    for a, n, mat in m['secs']:
        keep = int((~gone[a // 3:(a + n) // 3]).sum()) * 3
        secs.append((at, keep, mat))
        at += keep
    return dict(m, I=I[~gone], secs=secs)


def main():
    bad = 0
    for side in ('left', 'right'):
        name = 'gauntlet_6_live_%s_a.mdl' % side
        m = cleared(read(os.path.join(ASSETS, name)), side == 'left')
        dst = os.path.join(OUT, name)
        if '--check' in sys.argv:
            same = os.path.exists(dst) and np.array_equal(read(dst)['I'], m['I']) and np.array_equal(read(dst)['V'], m['V'])
            bad += not same
        else:
            write(dst, m)
            print(name, len(m['I']), 'triangles')
    if '--check' in sys.argv:
        print('REGALIA under the caster:', 'out of date' if bad else 'cleared')
    return bad


if __name__ == '__main__':
    sys.exit(1 if main() else 0)
