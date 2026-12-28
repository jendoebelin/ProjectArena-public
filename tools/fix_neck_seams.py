"""The neck skin of five imported outfits cut along the head's own edge (the owner, 2026-12-24, on MOJO: "some line of
light in the neck").

A head (av_bhead_*) ends on a slanted edge, lower at the front, and every top built by build_body_parts.py has its neck
skin end on exactly that edge. RONIN WRAP, DRAGON SILK QIPAO, CHERRY POODLE SKIRT and the two HOPLITEs were cut straight
across instead: at the front their skin ran 2 cm up inside the jaw on the head's own surface, and showed through its
baked shading as a bright line; the masculine QIPAO's back stopped 1 cm short of the head, an open gap. All are the same
body, so the neck from TANK TOP (suit 6), which meets the head, replaces the wrong edge: their skin's triangles past the
head's edge go, and TANK TOP's from MARGIN under it take their place. Vertices are only added, at the end, so the far
models (.lod) stay good. Running it again changes nothing.

    python -I tools/fix_neck_seams.py [--check]
"""
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
TOPS = ('16', '19', '19c', '20', '20c', '23', '23c', '24', '24c')
MARGIN = 0.016
CH_SKIN = 4


def read(path):
    d = open(path, 'rb').read()
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    st = 52 if ver >= 3 else 44
    V = np.frombuffer(d, np.uint8, nv * st, 24).reshape(nv, st).copy()
    I = np.frombuffer(d, np.uint32, ni, 24 + nv * st).reshape(-1, 3).copy()
    o = 24 + nv * st + ni * 4
    secs = [struct.unpack_from('<3I', d, o + 12 * s) for s in range(ns)]
    o += 12 * ns
    ch = [(struct.unpack_from('<I', d, o + 172 * m + 40)[0] >> 8) & 0xff for m in range(nm)]
    return {'ver': ver, 'V': V, 'P': V[:, :12].copy().view('<f4').reshape(nv, 3).astype(float), 'I': I, 'secs': secs,
            'ch': ch, 'nm': nm, 'tail': d[o:]}


def write(path, m):
    out = b'SMDL' + struct.pack('<5I', m['ver'], len(m['V']), m['I'].size, len(m['secs']), m['nm'])
    out += m['V'].tobytes() + m['I'].astype('<u4').tobytes() + b''.join(struct.pack('<3I', *s) for s in m['secs']) + m['tail']
    open(path, 'wb').write(out)


def skin_section(m):
    s = [k for k, (a, n, c) in enumerate(m['secs']) if m['ch'][c] == CH_SKIN]
    assert len(s) == 1, 'one skin section expected'
    return s[0]


def tris(m, s):
    a, n, _ = m['secs'][s]
    return m['I'][a // 3:(a + n) // 3]


def edge_of(ref):
    """The neck's top edge on TANK TOP: its height at each angle round the neck, and its points."""
    T = tris(ref, skin_section(ref))
    q = np.round(ref['P'] / 2e-5).astype(np.int64)
    _, w = np.unique(q, axis=0, return_inverse=True)
    w = w.ravel()
    E = np.sort(np.concatenate([w[T][:, [0, 1]], w[T][:, [1, 2]], w[T][:, [2, 0]]]), axis=1)
    u, n = np.unique(E, axis=0, return_counts=True)
    ids = np.unique(u[n == 1])
    pts = np.zeros((w.max() + 1, 3))
    pts[w] = ref['P']
    p = pts[ids]
    p = p[(np.abs(p[:, 0]) < 0.09) & (p[:, 1] > 0.052)]
    a = angle(p)
    k = np.argsort(a)
    return a[k], p[k, 1]


def angle(p):
    return np.arctan2(p[:, 0], -p[:, 2])


def height(edge, p):
    return np.interp(angle(p), edge[0], edge[1], period=2 * np.pi)


HOLES = np.array([[0.086, 0.047, 0.045], [0.087, 0.050, 0.030], [0.081, 0.047, 0.0]])


def sides(m, ref, RT):
    """The skin at each side of the masculine neck that m has not got, from an outfit that is whole there (the JUNGLE CROP
    TOP): that neck runs into the shoulders past the 9 cm the edge's own patch reaches, and TANK TOP's skin is cut away
    under its straps: a hole of 2 x 4 mm stayed open there (pictures, 2026-12-24)."""
    key = lambda P, T: np.sort(np.round(P / 2e-5).astype(np.int64)[T].reshape(len(T), 3, 3) @ [1, 1 << 20, 1 << 40], axis=1)
    c = ref['P'][RT].mean(1)
    c[:, 0] = np.abs(c[:, 0])
    near = RT[np.linalg.norm(c[:, None] - HOLES[None], axis=2).min(1) < 0.018]
    have = {tuple(x) for x in key(m['P'], tris(m, skin_section(m)))}
    return near[[tuple(x) not in have for x in key(ref['P'], near)]]


def append(m, ref, come):
    ids, inv = np.unique(come, return_inverse=True)
    new, s = inv.reshape(-1, 3) + len(m['V']), skin_section(m)
    m['V'] = np.concatenate([m['V'], ref['V'][ids]])
    out, secs, at = [], [], 0
    for k, (a, n, c) in enumerate(m['secs']):
        S = m['I'][a // 3:(a + n) // 3]
        if k == s:
            S = np.concatenate([S, new.astype(np.uint32)])
        out.append(S)
        secs.append((at, S.size, c))
        at += S.size
    m['I'], m['secs'] = np.concatenate(out), secs


def main():
    check = '--check' in sys.argv
    changed = 0
    for g in 'mf':
        ref = read(os.path.join(ASSETS, f'av_top_6_{g}.mdl'))
        edge = edge_of(ref)
        RT = tris(ref, skin_section(ref))
        whole = read(os.path.join(ASSETS, f'av_top_26_{g}.mdl'))
        WT = tris(whole, skin_section(whole))
        for t in TOPS:
            path = os.path.join(ASSETS, f'av_top_{t}_{g}.mdl')
            m = read(path)
            s = skin_section(m)
            T = tris(m, s)
            P = m['P']
            neck = (np.abs(P[:, 0]) < 0.09) & (P[:, 1] > 0.0)
            # (done already: every one of TANK TOP's edge points is in it, and nothing past them)
            over = neck & (P[:, 1] > height(edge, P) + 2e-4)
            used = np.zeros(len(P), bool)
            used[T.ravel()] = True
            have = {tuple(x) for x in np.round(P[used] / 2e-5).astype(np.int64)}
            ep = ref['P'][np.unique(RT)]
            ep = ep[(np.abs(ep[:, 0]) < 0.09) & (ep[:, 1] > 0.052)]
            ep = ep[np.abs(ep[:, 1] - height(edge, ep)) < 1e-5]
            missing = sum(tuple(x) not in have for x in np.round(ep / 2e-5).astype(np.int64))
            if not missing:
                more = sides(m, whole, WT) if g == 'm' else ()
                if len(more):
                    changed += 1
                    print(f'{os.path.basename(path)}: {len(more)} triangles missing at the sides of the neck')
                    if not check:
                        append(m, whole, more)
                        write(path, m)
                continue
            changed += 1
            low = P[used & neck][:, 1].min()
            print(f'{os.path.basename(path)}: {int((over & used).sum())} skin points past the head\'s edge, {missing} of its points missing')
            if check:
                continue
            # what goes: triangles reaching the edge's own band; what comes: TANK TOP's there, one row further down
            band = lambda Q, d: (np.abs(Q[:, 0]) < 0.09) & (Q[:, 1] > height(edge, Q) - d)
            gone = neck[T].all(1) & band(P, MARGIN * 0.5)[T].any(1)
            R = ref['P']
            # (as far down at each side of the neck as the triangles that went reached: HOPLITE's are long ones)
            G = P[np.unique(T[gone])]
            dep = height(edge, G) - G[:, 1]
            turn = np.abs((angle(R)[:, None] - angle(G)[None] + np.pi) % (2 * np.pi) - np.pi)
            need = np.where(turn < np.radians(25), dep[None], 0.0).max(1)
            depth = np.clip(np.maximum(need + 0.002, MARGIN), MARGIN, None)
            on = (np.abs(R[:, 0]) < 0.09) & (R[:, 1] > height(edge, R) - depth)
            come = RT[on[RT].any(1) & (np.abs(R[RT][:, :, 0]).max(1) < 0.09)]
            come = come[(R[come][:, :, 1].min(1) > low) | (need[come].max(1) > MARGIN)]
            ids, inv = np.unique(come, return_inverse=True)
            new = inv.reshape(-1, 3) + len(m['V'])
            m['V'] = np.concatenate([m['V'], ref['V'][ids]])
            out, secs = [], []
            at = 0
            for k, (a, n, c) in enumerate(m['secs']):
                S = m['I'][a // 3:(a + n) // 3]
                if k == s:
                    S = np.concatenate([S[~gone], new.astype(np.uint32)])
                out.append(S)
                secs.append((at, S.size, c))
                at += S.size
            m['I'], m['secs'] = np.concatenate(out), secs
            write(path, m)
    print('necks: ' + (f'{changed} to fix' if check else f'{changed} fixed') if changed else 'necks: every one meets the head')
    return 1 if check and changed else 0


if __name__ == "__main__":
    sys.exit(main())
