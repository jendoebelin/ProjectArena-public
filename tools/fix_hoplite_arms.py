"""The HOPLITEs' forearms closed (the owner's MOJO pictures, 2026-12-24: the arm's skin ends at a hard edge).

Between the bracer and the elbow a ring of the arm was missing, 1.2 cm wide: one saw into the arm. The ARENA JERSEY's
(suit 1) bare forearm is the same body's, so its skin from just over the elbow's side of the gap to well under the
bracer is added, to the far models too. Running it again changes nothing.

And under them (her pictures of the same day, 12:53: slits down the bracer's and the sleeve's seams, the arena through
them with the arm raised): the same arm on to the wrist in the bracer's cloth, and GRID RUNNER's sleeve (suit 0, the same body) from the
shoulder down inside HOPLITE's, in its cloth, both a little smaller than what lies over them.

    py -3.10 tools/fix_hoplite_arms.py [--check]
"""
import os
import struct
import sys

import numpy as np

import build_body_parts as B
from fix_neck_seams import ASSETS, read, skin_section, tris, write

TOPS = ('23', '23c', '24', '24c')
BRACER = {'m': 335, 'f': 352}   # (the bracer's own triangles: more = the layer under it is in)
FROM, TO = 0.068, 0.125   # (m from the elbow toward the wrist)


def along(b, P):
    best = np.full(len(P), -1.0)
    for k, s in (('l', -1), ('r', 1)):
        E, W = b.J['elbow_' + k], b.J['wrist_' + k]
        u = (W - E) / np.linalg.norm(W - E)
        side = P[:, 0] * s > 0.2
        best[side] = ((P - E) @ u)[side]
    return best


def lod(path, s, tri):
    d = open(path, 'rb').read()
    ver, ns = struct.unpack_from('<2I', d, 4)
    secs = np.frombuffer(d, '<u4', ns * 2, 12).reshape(ns, 2)
    n = struct.unpack_from('<I', d, 12 + ns * 8)[0]
    I = np.frombuffer(d, '<u2' if ver == 2 else '<u4', n, 16 + ns * 8).astype(np.uint32)
    parts = [I[a:a + c] for a, c in secs]
    parts[s] = np.concatenate([parts[s], tri.ravel().astype(np.uint32)])
    at = np.cumsum([0] + [len(p) for p in parts])
    I = np.concatenate(parts)
    small = I.max() < 65536
    with open(path, 'wb') as f:
        f.write(b'SLOD' + struct.pack('<2I', 2 if small else 1, ns))
        for k in range(ns):
            f.write(struct.pack('<2I', at[k], len(parts[k])))
        f.write(struct.pack('<I', len(I)) + I.astype('<u2' if small else '<u4').tobytes())


def under(b, g):
    """The layers: (what, vertices, triangles): the arm's skin to under the bracer, on to the wrist, the sleeve's cloth."""
    out = []
    for suit, sec, inset, what in (('1', None, 0.0004, 'skin'), ('1', None, 0.0008, 'bracer'), ('0', 0, 0.0022, 'sleeve')):
        m = read(os.path.join(ASSETS, 'av_top_%s_%s.mdl' % (suit, g)))
        P = m['P']
        T = tris(m, skin_section(m) if sec is None else sec)
        if what == 'skin':
            at = along(b, P)
            T = T[(at[T] > 0.035).all(1) & (at[T] < 0.118).all(1)]
        elif what == 'bracer':
            at = along(b, P)
            T = T[(at[T] > 0.098).any(1)]
        else:
            up = np.full(len(P), -1.0)
            for k, s in (('l', -1), ('r', 1)):
                S, E = b.J['shoulder_' + k], b.J['elbow_' + k]
                u = (E - S) / np.linalg.norm(E - S)
                side = P[:, 0] * s > 0.10
                up[side] = ((P - S) @ u)[side]
            T = T[((up[T] > -0.06) & (up[T] < (0.118 if g == 'm' else 0.098))).all(1)]
        ids, inv = np.unique(T, return_inverse=True)
        V = m['V'][ids].copy()
        N = V[:, 12:24].copy().view('<f4').reshape(-1, 3)
        V[:, :12] = (P[ids] - N * inset).astype('<f4').view(np.uint8).reshape(len(ids), 12)
        out.append((what, V, inv.reshape(-1, 3)))
    return out


def seam(b, m):
    """A strip behind the bracer's open seam, from one side of it to the other, in its own cloth: (vertices, triangles).
    (Without it the arm's skin showed down the seam.)"""
    B = tris(m, 0)
    vs, ts = [], []
    for k in ('l', 'r'):
        E, Wr = b.J['elbow_' + k], b.J['wrist_' + k]
        u = (Wr - E) / np.linalg.norm(Wr - E)
        e = np.cross(u, [0, 0, 1.0])
        e /= np.linalg.norm(e)
        g = np.cross(u, e)
        T = B[(m['P'][B][:, :, 0] * (1 if k == 'r' else -1) > 0).all(1)]
        A, e1, e2 = m['P'][T[:, 0]], m['P'][T[:, 1]] - m['P'][T[:, 0]], m['P'][T[:, 2]] - m['P'][T[:, 0]]
        rows, last = [], None
        for x in np.arange(0.088, 0.222, 0.004):
            hit = np.full(360, -1.0)
            for az in range(360):
                d = e * np.cos(np.radians(az)) + g * np.sin(np.radians(az))
                h = np.cross(d, e2)
                a = (e1 * h).sum(1)
                f = 1 / np.where(abs(a) > 1e-14, a, 1)
                q0 = E + u * x - A
                U = f * (q0 * h).sum(1)
                q = np.cross(q0, e1)
                V = f * (q @ d)
                t = f * (e2 * q).sum(1)
                ok = (abs(a) > 1e-14) & (U >= 0) & (V >= 0) & (U + V <= 1) & (t > 0.02) & (t < 0.09)
                if ok.any():
                    hit[az] = t[ok].max()
            best = None
            for az in range(360):   # the gap: a run with no cloth, cloth on both sides of it, at most 40 degrees
                if hit[az] > 0 and hit[(az + 1) % 360] < 0:
                    n = 1
                    while n < 41 and hit[(az + 1 + n) % 360] < 0:
                        n += 1
                    if n < 41 and (last is None or abs((az + n / 2 - last + 180) % 360 - 180) < 25) and (best is None or n > best[1]):
                        best = (az, n)
            if best is None:
                if rows:
                    break
                continue
            az, n = best
            last = az + n / 2
            r0, r1 = hit[az - 3] if hit[az - 3] > 0 else hit[az], hit[(az + n + 4) % 360]
            r1 = r1 if r1 > 0 else hit[(az + n + 1) % 360]
            row = []
            for j in range(4):
                th = np.radians(az - 3 + (n + 7) * j / 3)
                d = e * np.cos(th) + g * np.sin(th)
                row.append((E + u * x + d * (r0 + (r1 - r0) * j / 3 - 0.0006), d))
            rows.append(row)
        base = len(vs)
        for row in rows:
            vs += row
        for i in range(len(rows) - 1):
            for j in range(3):
                c = [base + i * 4 + j, base + i * 4 + j + 1, base + i * 4 + 4 + j, base + i * 4 + 5 + j]
                for t in ((c[0], c[1], c[2]), (c[1], c[3], c[2])):
                    p = [vs[q][0] for q in t]
                    out = np.dot(np.cross(p[1] - p[0], p[2] - p[0]), vs[t[0]][1]) > 0
                    ts.append(t if out else (t[0], t[2], t[1]))
        print('  seam %s: %d rows' % (k, len(rows)))
    old = np.unique(B)
    P = np.array([v[0] for v in vs])
    near = old[np.linalg.norm(P[:, None] - m['P'][old][None], axis=2).argmin(1)]
    V = m['V'][near].copy()
    V[:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
    V[:, 12:24] = np.array([v[1] for v in vs]).astype('<f4').view(np.uint8).reshape(len(P), 12)
    return V, np.array(ts)


def sleeve_section(b, m):
    """The section the sleeve's lower end is in: the cloth nearest round the upper arm above the skin."""
    S, E = b.J['shoulder_r'], b.J['elbow_r']
    u = (E - S) / np.linalg.norm(E - S)
    best = None
    for s in range(len(m['secs'])):
        T = tris(m, s)
        if s == skin_section(m) or not len(T):
            continue
        d = m['P'][T].mean(1) - S
        x = d @ u
        near = (x > 0.06) & (x < 0.11) & (np.linalg.norm(d - np.outer(x, u), axis=1) < 0.09)
        if best is None or near.sum() > best[0]:
            best = (near.sum(), s)
    return best[1]


def add(m, path, s, V, T):
    new = T + len(m['V'])
    m['V'] = np.concatenate([m['V'], V])
    out, secs, pos = [], [], 0
    for k, (a, n, c) in enumerate(m['secs']):
        S = m['I'][a // 3:(a + n) // 3]
        if k == s:
            S = np.concatenate([S, new.astype(np.uint32)])
        out.append(S)
        secs.append((pos, S.size, c))
        pos += S.size
    m['I'], m['secs'] = np.concatenate(out), secs
    write(path, m)
    lod(path[:-4] + '.lod', s, new)


def main():
    check, open_ = '--check' in sys.argv, 0
    for g in 'mf':
        b = B.Body(g)
        ref = read(os.path.join(ASSETS, 'av_top_1_%s.mdl' % g))
        RT, at = tris(ref, skin_section(ref)), along(b, ref['P'])
        come = RT[(at[RT] > FROM - 0.02).all(1) & (at[RT] > FROM).any(1) & (at[RT] < TO).all(1)]
        for t in TOPS:
            path = os.path.join(ASSETS, 'av_top_%s_%s.mdl' % (t, g))
            m = read(path)
            s = skin_section(m)
            if along(b, m['P'][np.unique(tris(m, s))]).max() > 0.10:
                continue
            open_ += 1
            if check:
                continue
            ids, inv = np.unique(come, return_inverse=True)
            new = inv.reshape(-1, 3) + len(m['V'])
            m['V'] = np.concatenate([m['V'], ref['V'][ids]])
            out, secs, pos = [], [], 0
            for k, (a, n, c) in enumerate(m['secs']):
                S = m['I'][a // 3:(a + n) // 3]
                if k == s:
                    S = np.concatenate([S, new.astype(np.uint32)])
                out.append(S)
                secs.append((pos, S.size, c))
                pos += S.size
            m['I'], m['secs'] = np.concatenate(out), secs
            write(path, m)
            lod(path[:-4] + '.lod', s, new)
            print('%s: %d triangles of forearm added' % (os.path.basename(path), len(new)))
        for t in TOPS:
            path = os.path.join(ASSETS, 'av_top_%s_%s.mdl' % (t, g))
            m = read(path)
            s = skin_section(m)
            if along(b, m['P'][np.unique(tris(m, s))]).max() > 0.20 or m['secs'][0][1] // 3 > BRACER[g]:
                continue
            open_ += 1
            if check:
                continue
            cloth = sleeve_section(b, m)
            strip = seam(b, m)
            old = np.unique(tris(m, 0))
            add(m, path, 0, *strip)
            m = read(path)
            for what, V, T in under(b, g):
                if what == 'bracer':   # (coloured as the bracer beside it)
                    d = np.linalg.norm(V[:, :12].copy().view('<f4').reshape(-1, 1, 3) - m['P'][old][None], axis=2).argmin(1)
                    V[:, 24:44] = m['V'][old[d], 24:44]
                add(m, path, {'skin': s, 'bracer': 0}.get(what, cloth), V, T)
                m = read(path)
                print('%s: %s, %d triangles' % (os.path.basename(path), what, len(T)))
    print('HOPLITE arms: %d %s' % (open_, 'open' if check else 'closed') if open_ else 'HOPLITE arms: closed')
    return 1 if check and open_ else 0


if __name__ == '__main__':
    sys.exit(main())
