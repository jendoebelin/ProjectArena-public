"""Hair that covers its head (0.3.28; the owner, 2026-11-29, in the headset: "the side hair has a bald spot in the
back"). 0.3.27's four hairstyles (av_hair_11-14) came as one mesh for both bodies; the masculine head is a little
larger, and on SIDE PART its scalp came through the hair at the back of the crown on every masculine FACE. Here each
hair vertex over the skull is kept at least CLEAR metres outside every head of its body (FACE 1-6, measured along the
line from the skull's centre), and the vertices around a moved one move part of the way (a smooth falloff over
BLEND metres), so no ridge forms. Normals are left as they are (the moves are millimetres).

Usage: python -I tools/fit_hair.py [--dry] [hair ...]     (default: av_hair_11-14 on both bodies; then tools/make_lods.bat)
"""
import os
import struct
import sys

import numpy as np

A = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'app', 'assets_open')
CLEAR = 0.003
BLEND = 0.012
HEADS = {'m': ['av_bhead_m', 'av_bhead_m1', 'av_bhead_m2', 'av_bhead_m3', 'av_bhead_m4', 'av_bhead_m5', 'av_bhead_m5s'],
         'f': ['av_bhead_f', 'av_bhead_f1', 'av_bhead_f2', 'av_bhead_f3', 'av_bhead_f4', 'av_bhead_f5']}
SKIN = 4   # avatar.h CH_SKIN
# hair is drawn in the head's pose (avatar.cpp: Mat4::fromPose(in.head)), the head skinned about the rig's eyes
# (skin[BONE_HEAD] = pose * translate(-K.eye)): a head point p is hair point p - eye (avatar_bodies.inc kBodyBind)
EYE = {'m': np.array([0.0, 0.17797, -0.11099]), 'f': np.array([0.0, 0.17103, -0.10375])}


def load(name):
    b = bytearray(open(os.path.join(A, name + '.mdl'), 'rb').read())
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    st = 52 if ver >= 3 else 44
    raw = np.frombuffer(bytes(b[24:24 + nv * st]), np.uint8).reshape(nv, st)
    P = raw[:, :12].copy().view('<f4').reshape(nv, 3).astype(np.float64)
    o = 24 + nv * st
    idx = np.frombuffer(bytes(b[o:o + ni * 4]), '<u4').astype(np.int64)
    o += ni * 4
    secs = [struct.unpack_from('<3I', b, o + 12 * s) for s in range(ns)]
    o += 12 * ns
    chans = []
    for _ in range(nm):
        chans.append((struct.unpack_from('<I', b, o + 40)[0] >> 8) & 0xff)
        o += 172
    return b, st, raw, P, idx, secs, chans


def skin_tris(name):
    _, _, _, P, idx, secs, chans = load(name)
    T = [idx[f:f + c].reshape(-1, 3) for f, c, mi in secs if chans[mi] == SKIN]
    T = np.concatenate(T)
    return P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]   # (head space)


def far_hit(O, D, V0, V1, V2):
    """each ray O + t D (t > 0): the farthest hit on the triangles (0 if none) and that triangle (-1)"""
    e1, e2 = V1 - V0, V2 - V0
    out, tri = np.zeros(len(D)), np.full(len(D), -1)
    tv = O - V0
    qv = np.cross(tv, e1)
    tq = np.einsum('mj,mj->m', qv, e2)
    for i in range(0, len(D), 64):
        d = D[i:i + 64]
        pv = np.cross(d[:, None, :], e2[None])
        det = np.einsum('mj,nmj->nm', e1, pv)
        ok = np.abs(det) > 1e-14
        inv = np.where(ok, 1.0 / np.where(ok, det, 1), 0)
        u = np.einsum('mj,nmj->nm', tv, pv) * inv
        v = np.einsum('nj,mj->nm', d, qv) * inv
        t = tq[None] * inv
        hit = np.where(ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0), t, 0)
        out[i:i + 64] = hit.max(1)
        tri[i:i + 64] = np.where(out[i:i + 64] > 0, hit.argmax(1), -1)
    return out, tri


def main():
    # A hairstyle may have an inner layer inside the scalp (unseen): what matters is its outermost layer. Rays from the
    # skull's centre through every skull point of every head of its body: where the hair's outermost hit is below the
    # skull (scalp showing through), that hit triangle's corners go out to CLEAR over the skull
    dry = '--dry' in sys.argv
    names = [a for a in sys.argv[1:] if not a.startswith('--')] or         ['av_hair_%d_%s' % (h, k) for h in (11, 12, 13, 14) for k in ('m', 'f')]
    skulls = {}
    for name in names:
        body = name[-1]
        if body not in skulls:
            tris = [tuple(v - EYE[body] for v in skin_tris(h)) for h in HEADS[body]]   # (in the hair's space)
            V = np.unique(np.concatenate([np.concatenate(t) for t in tris]).round(6), axis=0)
            top = V[V[:, 1] > np.percentile(V[:, 1], 60)]           # the skull: the head's top 40 %
            c = np.array([0.0, top[:, 1].min(), top[:, 2].mean()])   # its centre, under the crown
            S = V[V[:, 1] > c[1] - 0.03]                               # skull points (and a little below)
            skulls[body] = (c, S)
        c, S = skulls[body]
        b, st, raw, P, idx, secs, chans = load(name)
        T = idx.reshape(-1, 3)
        rs = np.linalg.norm(S - c, axis=1)
        DS = (S - c) / rs[:, None]
        th, ti = far_hit(c, DS, P[T[:, 0]], P[T[:, 1]], P[T[:, 2]])
        show = (th > 0) & (th < rs + 0.0015)   # (no hit: no hair that way, by design)
        d = P - c
        r = np.linalg.norm(d, axis=1)
        D = d / np.maximum(r, 1e-9)[:, None]
        need = np.zeros(len(P))
        for k in np.nonzero(show)[0]:
            for j in T[ti[k]]:
                need[j] = max(need[j], rs[k] + CLEAR - r[j])
        moved = np.nonzero(need > 1e-5)[0]
        if not len(moved):
            print('%-14s covers its heads (%d skull points under it)' % (name, int((th > 0).sum())))
            continue
        # each vertex's lift: the most of its neighbours' (within BLEND, smoothly less with distance), along its own ray
        lift = need.copy()
        for j in moved:
            dist = np.linalg.norm(P - P[j], axis=1)
            sm = np.clip(1 - dist / BLEND, 0, 1)
            lift = np.maximum(lift, need[j] * sm * sm * (3 - 2 * sm))
        Q = P + D * lift[:, None]
        print('%-14s %d skull points show through (of %d under it); %d vertices moved, at most %.1f mm' % (
            name, int(show.sum()), int((th > 0).sum()), int((lift > 1e-6).sum()), lift.max() * 1000))
        if not dry:
            out = raw.copy()
            out[:, :12] = Q.astype('<f4').view(np.uint8).reshape(len(Q), 12)
            b[24:24 + len(Q) * st] = out.tobytes()
            open(os.path.join(A, name + '.mdl'), 'wb').write(bytes(b))


if __name__ == '__main__':
    main()
