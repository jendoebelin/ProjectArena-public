"""An armpit that opens smoothly (the owner's MOJO pictures, 2026-12-24: the vest tears into spikes with the arm up).

Around the armpit the body's skin weights jumped from the ribs to the upper arm within a centimetre, so an armhole cut
through there followed the arm at one point and the ribs at the next: teeth, with the arm up. The body's weights are
evened out along its surface within REACH of each armpit, and every top's skin, cloth and glow lines get the same change
at the same place, so they stay on each other. Triangles, and so the far models, stay.
The sleeveless tops (TANK TOP, CIRCUIT VEST, its LIVE): the armhole was cut in a zigzag through the body's triangles and
its points followed the arm by unlike amounts. The cut, and how its points move, are evened out along the hole; the arm's
own skin is left alone (keeping the cloth to the ribs hung a flap of it under the raised arm: the owner, 2026-12-24).

    py -3.10 tools/smooth_armpits.py          (from the models as they were in BASE: it can be run again)
"""
import glob
import os
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
ROOT = os.path.dirname(HERE)
BASE = 'dd562d16'   # the commit with the models as they were
REACH = float(os.environ.get('PIT_REACH', 0.13))
SLEEVELESS = ('6', '8', '13')
ROUNDS = int(os.environ.get('PIT_ROUNDS', 14))


def body(k):
    import build_body_parts as B
    b = B.Body(k)
    P, cid, T = b._welded()
    n = len(P)
    W = np.zeros((n, 9))
    W[cid] = b.Wd
    W = B.clavicle_weights(P, W)
    W = W / np.maximum(W.sum(1, keepdims=True), 1e-9)
    E = np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]])
    E = np.unique(np.sort(E[E[:, 0] != E[:, 1]], 1), axis=0)
    pit = [np.array([s * abs(b.sx) * 0.96, b.armpit_y + 0.02, b.J['shoulder_r'][2]]) for s in (-1, 1)]
    r = np.min([np.linalg.norm(P - p, axis=1) for p in pit], 0)
    t = np.clip((REACH - r) / (REACH * 0.55), 0, 1)
    f = (t * t * (3 - 2 * t))[:, None]
    deg = np.bincount(E.reshape(-1), minlength=n).astype(float)[:, None]
    S = W.copy()
    for _ in range(ROUNDS):
        acc = np.zeros_like(S)
        np.add.at(acc, E[:, 0], S[E[:, 1]])
        np.add.at(acc, E[:, 1], S[E[:, 0]])
        S = S + f * 0.6 * (acc / np.maximum(deg, 1) - S)
    near = (f[T, 0] > 0).any(1)
    return P, T[near], W, S - W, pit, b.sy


def closest(p, A, B, C):
    """barycentrics of the nearest point of each triangle to p"""
    ab, ac, ap = B - A, C - A, p - A
    d1, d2 = (ab * ap).sum(1), (ac * ap).sum(1)
    aa, bb, cc = (ab * ab).sum(1), (ab * ac).sum(1), (ac * ac).sum(1)
    den = np.maximum(aa * cc - bb * bb, 1e-18)
    v, w = (cc * d1 - bb * d2) / den, (aa * d2 - bb * d1) / den
    u = np.stack([1 - v - w, v, w], 1).clip(0)
    return u / u.sum(1, keepdims=True)


def border(I, Q):
    """the open edges of these triangles, as loops of places"""
    _, first, inv = np.unique(np.round(Q * 1e5).astype(int), axis=0, return_index=True, return_inverse=True)
    t = inv.reshape(-1)[I]
    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
    e, n = np.unique(np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), 1), axis=0, return_counts=True)
    e = e[n == 1]
    at = Q[first]
    return at, e


def armhole(d, V, Q, nv, ni, ns, nm, st, sy, path):
    I = np.frombuffer(bytes(d), np.uint32, ni, 24 + nv * st)
    o = 24 + nv * st + ni * 4
    secs = [struct.unpack_from('<3I', d, o + 12 * s) for s in range(ns)]
    o += 12 * ns
    ch = [(struct.unpack_from('<I', d, o + 172 * m + 40)[0] >> 8) & 0xff for m in range(nm)]
    pulse = 'tpulse' in path
    src, sQ, sI, ssecs, sch = V, Q, I, secs, ch
    if pulse:   # (the glow's pulses lie on the vest: its cloth and its cut)
        b = subprocess.check_output(['git', 'show', BASE + ':app/assets_open/' + os.path.basename(path).replace('tpulse', 'top')], cwd=ROOT)
        ver, n2, i2, s2, m2 = struct.unpack_from('<5I', b, 4)
        src = np.frombuffer(b, np.uint8, n2 * st, 24).reshape(n2, st)
        sQ = src[:, :12].copy().view('<f4').reshape(n2, 3).astype(float)
        sI = np.frombuffer(b, np.uint32, i2, 24 + n2 * st)
        o = 24 + n2 * st + i2 * 4
        ssecs = [struct.unpack_from('<3I', b, o + 12 * s) for s in range(s2)]
        o += 12 * s2
        sch = [(struct.unpack_from('<I', b, o + 172 * m + 40)[0] >> 8) & 0xff for m in range(m2)]
    skin = np.concatenate([sI[a:a + n] for a, n, m in ssecs if sch[m] == 4])
    at, e = border(skin.reshape(-1, 3), sQ)
    hole = (np.abs(at[e][:, :, 0]) > 0.075).all(1) & (at[e][:, :, 1] > sy - 0.24).all(1) & (np.abs(at[e][:, :, 0]) < 0.24).all(1)
    e = e[hole]
    ids = np.unique(e)
    deg = np.bincount(e.reshape(-1), minlength=len(at)).astype(float)
    S = at.copy()
    for _ in range(14):
        acc = np.zeros_like(S)
        np.add.at(acc, e[:, 0], S[e[:, 1]])
        np.add.at(acc, e[:, 1], S[e[:, 0]])
        S[ids] += 0.5 * (acc[ids] / deg[ids, None] - S[ids])
    move = S - at
    long = np.linalg.norm(move, axis=1)
    move *= np.minimum(1, 0.008 / np.maximum(long, 1e-9))[:, None]
    # how the edge's points move, the same way: its weights evened out along the hole
    _, first = np.unique(np.round(sQ * 1e5).astype(int), axis=0, return_index=True)
    wide = np.zeros((len(at), 9))
    if not pulse:
        for c in range(4):
            np.add.at(wide, (np.arange(len(at)), V[first, 44 + c].astype(int)), V[first, 48 + c] / 255.0)
    even = wide.copy()
    for _ in range(40):
        acc = np.zeros_like(even)
        np.add.at(acc, e[:, 0], even[e[:, 1]])
        np.add.at(acc, e[:, 1], even[e[:, 0]])
        even[ids] += 0.5 * (acc[ids] / deg[ids, None] - even[ids])
    turn = even - wide
    zone = np.nonzero((Q[:, 1] > sy - 0.26) & (Q[:, 1] < sy + 0.06) & (np.abs(Q[:, 0]) > 0.05) & (np.abs(Q[:, 0]) < 0.34))[0]
    count = 0
    ss = lambda x: np.clip(x, 0, 1) ** 2 * (3 - 2 * np.clip(x, 0, 1))
    for i in zone:
        q = Q[i]
        r = np.linalg.norm(at[ids] - q, axis=1)
        j = int(np.argmin(r))
        if r[j] < 0.024:
            g = np.exp(-(r / 0.006) ** 2) + 1e-12
            m = (move[ids] * g[:, None]).sum(0) / g.sum()
            V[i, :12] = (q + m * ss(1 - r[j] / 0.024)).astype('<f4').view(np.uint8)
        if pulse or r[j] >= 0.03:   # (the pulses' lines end well under the hole)
            continue
        g = np.exp(-(r / 0.006) ** 2) + 1e-12
        full = np.zeros(9)
        np.add.at(full, V[i, 44:48].astype(int), V[i, 48:52] / 255.0)
        full = (full + (turn[ids] * g[:, None]).sum(0) / g.sum() * ss(1 - r[j] / 0.03)).clip(0)
        o4 = np.argsort(-full)[:4]
        w = np.round(full[o4] / full[o4].sum() * 255)
        w[0] += 255 - w.sum()
        V[i, 44:52] = np.concatenate([o4, w]).astype(np.uint8)
        count += 1
    return count


def one(job):
    path, (P, T, W, D, pit, sy) = job
    rel = os.path.relpath(path, ROOT).replace(os.sep, '/')
    d = bytearray(subprocess.check_output(['git', 'show', BASE + ':' + rel], cwd=ROOT))
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    st = 52 if ver >= 3 else 44
    if st != 52:
        return rel, 0
    V = np.frombuffer(d, np.uint8, nv * st, 24).reshape(nv, st).copy()
    Q = V[:, :12].copy().view('<f4').reshape(nv, 3).astype(float)
    bi, bw = V[:, 44:48].astype(int), V[:, 48:52] / 255.0
    sel = np.nonzero(np.min([np.linalg.norm(Q - p, axis=1) for p in pit], 0) < REACH + 0.03)[0]
    A, B, C = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    done = {}
    changed = 0
    for i in sel:
        key = (tuple(np.round(Q[i] * 1e5).astype(int)), bytes(V[i, 44:52]))
        if key not in done:
            own = np.zeros(max(9, W.shape[1], bi[i].max() + 1))
            np.add.at(own, bi[i], bw[i])
            m = W.shape[1]
            bc = closest(Q[i], A, B, C)
            at = (P[T] * bc[..., None]).sum(1)
            wt = (W[T] * bc[..., None]).sum(1)
            off = np.abs(wt - own[:m]).sum(1) / 2
            cost = ((at - Q[i]) ** 2).sum(1) + (0.03 * off) ** 2
            j = int(np.argmin(cost))
            new = own.copy()
            new[:m] += (D[T[j]] * bc[j][:, None]).sum(0) * np.exp(-(off[j] / 0.5) ** 2)
            new = new.clip(0)
            o = np.argsort(-new)[:4]
            w = new[o] / new[o].sum()
            w = np.round(w * 255)
            w[0] += 255 - w.sum()
            done[key] = np.concatenate([o, w]).astype(np.uint8)
        if not np.array_equal(V[i, 44:52], done[key]):
            V[i, 44:52] = done[key]
            changed += 1
    suit = os.path.basename(path).split('_')[2]
    if suit in SLEEVELESS:
        changed += armhole(d, V, Q, nv, ni, ns, nm, st, sy, path)
    d[24:24 + nv * st] = V.tobytes()
    open(path, 'wb').write(d)
    return rel, changed


if __name__ == '__main__':
    with ProcessPoolExecutor(7) as pool:
        ks = 'mf'
        for k, b in zip(ks, list(pool.map(body, ks))):
            fs = [f for f in sorted(glob.glob(os.path.join(ROOT, 'app', 'assets_open', 'av_t*_%s.mdl' % k)))
                  if os.path.basename(f).startswith(('av_top_', 'av_tpulse_'))]
            got = list(pool.map(one, [(f, b) for f in fs]))
            print(k, len(got), 'tops, vertices changed', sum(c for _, c in got), '; none in', [r[20:] for r, c in got if not c])
