"""Ambient occlusion baked into the heads' and hair's vertex colour (0.3.28; astrobleem's hair review, 2026-11-30,
project-arena-hair-review.zip, its tools/ao: his method, written here for the game's models. The owner: "go ahead").

The shader darkens a character's colour by its vertex colour's red (render.cpp: alb *= vCol.r, and charLight's ambient
occlusion term), which was 255 everywhere on the heads and the hair: no folds, no layers. Here each vertex casts RAYS
rays over its hemisphere (cosine-weighted) against the model itself, and the hair against the head under it too; a ray
that hits within DIST metres counts as blocked, weighted by how close the hit is. The result, from FLOOR (closed in) to 1
(open), is written in the red channel. One value per position (a hard edge's copies agree, so no seams). Free per
frame; the far LODs (.lod: triangle lists over the same vertices) carry it too.

  heads (av_bhead_*): their own folds (eye corners, nostrils, ears, under the jaw); the eyeballs and the brows' and
                      lashes' cards stay 255 (the eyes have their own lid shade; a card on the skin would bake black)
  hair (av_hair_*):   its own under-layers and the head under it (FACE 1's, moved from bind space to head space);
                      cards whose normal faces the head are turned out first (two-sided cards)

Run in Blender (its BVH tree):
    "C:\\Program Files\\Blender Foundation\\Blender 5.2\\blender.exe" -b --factory-startup -P tools/bake_avatar_ao.py -- [names...]
"""
import os
import struct
import sys
import time

import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
EYE = {'m': np.array((0.0, 0.17797, -0.11099)), 'f': np.array((0.0, 0.17103, -0.10375))}   # (avatar.cpp K.eye)
HEAD = dict(dist=0.03, rays=48, floor=0.40)
HAIR = dict(dist=0.04, rays=48, floor=0.30)
CH_HAIR = 6


def read(path):
    d = bytearray(open(path, 'rb').read())
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    st = 52 if ver >= 3 else 44
    a = np.frombuffer(d, np.uint8, nv * st, 24).reshape(nv, st)
    P = a[:, :12].copy().view('<f4').reshape(nv, 3).astype(float)
    N = a[:, 12:24].copy().view('<f4').reshape(nv, 3).astype(float)
    I = np.frombuffer(bytes(d), np.uint32, ni, 24 + nv * st).reshape(-1)
    o = 24 + nv * st + ni * 4
    secs = [struct.unpack_from('<3I', d, o + 12 * s) for s in range(ns)]
    o += 12 * ns
    mats = []
    for _ in range(nm):
        mats.append({'ch': (struct.unpack_from('<I', d, o + 40)[0] >> 8) & 0xff,
                     'tex': bytes(d[o + 44:o + 108]).split(b'\0')[0].decode()})
        o += 172
    return {'d': d, 'st': st, 'nv': nv, 'P': P, 'N': N, 'I': I, 'secs': secs, 'mats': mats}


def bake(m, occluders, dist, rays, floor, keep=None, out_from=None):
    P, N, I = m['P'], m['N'], m['I']
    allP, allI, base = [P], [I.reshape(-1, 3)], len(P)
    for Q, J in occluders:
        allP.append(Q)
        allI.append(J.reshape(-1, 3) + base)
        base += len(Q)
    VP = np.vstack(allP)
    bvh = BVHTree.FromPolygons([tuple(v) for v in VP], [tuple(int(x) for x in t) for t in np.vstack(allI)], epsilon=0.0)
    rng = np.random.default_rng(7)
    u1, u2 = (np.arange(rays) + rng.random(rays)) / rays, rng.random(rays)
    rr, ph = np.sqrt(u1), 2 * np.pi * u2
    local = np.stack([rr * np.cos(ph), rr * np.sin(ph), np.sqrt(1 - u1)], 1)
    key = np.round(P / 1e-5).astype(np.int64)
    _, inv = np.unique(key, axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    nsum = np.zeros((inv.max() + 1, 3))
    np.add.at(nsum, inv, N)
    psum = np.zeros((inv.max() + 1, 3))
    np.add.at(psum, inv, P)
    UP = psum / np.bincount(inv).astype(float)[:, None]
    UN = nsum / np.maximum(np.linalg.norm(nsum, axis=1, keepdims=True), 1e-9)
    if out_from is not None:   # (two-sided cards: the side facing away from the head)
        flip = np.einsum('ij,ij->i', UN, UP - out_from) < 0
        UN[flip] *= -1
    ao = np.ones(len(UP))
    for i, (p, n) in enumerate(zip(UP, UN)):
        t = np.cross(n, (0, 1, 0) if abs(n[1]) < 0.9 else (1, 0, 0))
        t /= np.linalg.norm(t)
        b = np.cross(n, t)
        o = Vector(p + n * 0.0006)
        blocked = 0.0
        for lx, ly, lz in local:
            hit = bvh.ray_cast(o, Vector(t * lx + b * ly + n * lz), dist)
            if hit[0] is not None:
                blocked += 1.0 - (hit[3] / dist) ** 2
        ao[i] = 1.0 - blocked / rays
    val = floor + (1 - floor) * ao[inv]
    if keep is not None:
        val[keep] = 1.0
    a = np.frombuffer(m['d'], np.uint8, m['nv'] * m['st'], 24).reshape(m['nv'], m['st'])
    a[:, 40] = np.clip(np.round(val * 255), 0, 255).astype(np.uint8)
    return val


def section_vertices(m, want):
    sel = np.zeros(m['nv'], bool)
    for s0, c, mi in m['secs']:
        if want(m['mats'][mi]):
            sel[np.unique(m['I'][s0:s0 + c])] = True
    return sel


def main():
    argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    names = argv or sorted(f[:-4] for f in os.listdir(ASSETS)
                           if f.endswith('.mdl') and (f.startswith('av_bhead_') or f.startswith('av_hair_')))
    heads = {b: read(os.path.join(ASSETS, 'av_bhead_%s.mdl' % b)) for b in 'mf'}
    for name in names:
        t0 = time.time()
        path = os.path.join(ASSETS, name + '.mdl')
        m = read(path)
        if name.startswith('av_bhead_'):
            keep = section_vertices(m, lambda mat: mat['ch'] == CH_HAIR or 'eye' in mat['tex'] or 'iris' in mat['tex'])
            val = bake(m, [], keep=keep, **HEAD)
        else:
            b = name[-1]
            h = heads[b]
            C = np.array((0.0, 0.02, 0.085))   # (the head's middle in head space, roughly: the cards turned away from it)
            val = bake(m, [(h['P'] - EYE[b], h['I'])], out_from=C, **HAIR)
        open(path, 'wb').write(bytes(m['d']))
        print('  %-16s %5d vertices  AO %.2f .. %.2f, mean %.2f  (%.0f s)' % (name, m['nv'], val.min(), val.max(), val.mean(),
                                                                         time.time() - t0), flush=True)


if __name__ == '__main__':
    main()
