# BLINKING (render.cpp kLids): measures each FACE's eyes and lids off its head model (app/assets_open/av_bhead_*.mdl)
# and prints the table's rows. For the right eye (the left mirrors it):
#   centre and radius: the eyeball section's (Material::eye) bounds
#   up / turn (degrees, 12 points across the eye from x -r to +r): looking at the eye from the front, the eyeball
#     shows between two elevations about its centre (rays toward -z that clear the skin); up is the upper one, turn how
#     far the upper lid turns to reach the lower one (the middle 85 % of the eye's width trusted; past it, the last)
#   top / bottom (eyeball radii): the same opening as heights, each the most of it within a point's reach, so the lid's
#     colour drawn on the eyeball between them (lidCover) covers all of it as it shuts
#   uv: where the upper lid is on the skin's texture (FACE 5 and 6 paint theirs)
# The brow line (the plane past which the brows' section is the brows, not the lashes) is kept from the table as it is
# in render.cpp: it was fitted once per face so that every brow vertex and every lash vertex lie on their own side.
# python -I tools/measure_lids.py [assets folder]  (numpy)
import os, re, struct, sys
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'app', 'assets_open')
FACES = ['f', 'f1', 'f2', 'f3', 'f4', 'f5', 'm', 'm1', 'm2', 'm3', 'm4', 'm5', 'm5s']


def read_mdl(path):
    b = open(path, 'rb').read()
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    st = 52 if ver >= 3 else 44
    f = np.frombuffer(b, np.uint8, nv * st, 24).reshape(nv, st)[:, :40].copy().view('<f4').reshape(nv, 10)
    o = 24 + nv * st
    idx = np.frombuffer(b, '<u4', ni, o).astype(np.int64)
    o += ni * 4
    secs = [struct.unpack_from('<3I', b, o + 12 * s) for s in range(ns)]
    o += 12 * ns
    mats = []
    for _ in range(nm):
        flags = struct.unpack_from('<I', b, o + 40)[0]
        mats.append(dict(ch=(flags >> 8) & 0xff, diffuse=b[o + 44:o + 108].split(b'\0')[0].decode()))
        o += 172
    return dict(pos=f[:, 0:3].astype(np.float64), uv0=f[:, 6:8].astype(np.float64), idx=idx, secs=secs, mats=mats)


def section(M, keep):
    T = [M['idx'][f:f + c].reshape(-1, 3) for f, c, mi in M['secs'] if keep(M['mats'][mi])]
    return np.concatenate(T)


def blocked(O, D, V0, V1, V2):   # each ray O + t D (t > 0): does it hit any triangle?
    e1, e2 = V1 - V0, V2 - V0
    pv = np.cross(D, e2)
    det = np.einsum('ij,ij->i', e1, pv)
    ok = np.abs(det) > 1e-12
    inv = np.where(ok, 1.0 / np.where(ok, det, 1), 0)
    out = np.zeros(len(O), bool)
    for i in range(0, len(O), 256):
        tv = O[i:i + 256, None, :] - V0[None]
        u = np.einsum('nmj,mj->nm', tv, pv) * inv
        qv = np.cross(tv, e1[None])
        v = np.einsum('nmj,j->nm', qv, D) * inv
        t = np.einsum('nmj,mj->nm', qv, e2) * inv
        out[i:i + 256] = (ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 1e-5)).any(1)
    return out


def fill(a):
    a = np.array(a, float)
    ok = np.where(~np.isnan(a))[0]
    for i in np.where(np.isnan(a))[0]:
        a[i] = a[ok[np.argmin(np.abs(ok - i))]]
    return a


def measure(name, brow):
    M = read_mdl(os.path.join(ASSETS, name + '.mdl'))
    P = M['pos']
    eye = P[np.unique(section(M, lambda m: 'eye' in m['diffuse'] or 'iris' in m['diffuse']))]
    e = eye[eye[:, 0] > 0]
    c = (e.min(0) + e.max(0)) / 2
    r = float((e.max(0) - e.min(0))[1] / 2)
    T = section(M, lambda m: m['ch'] == 4)
    V0, V1, V2 = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    cen = (V0 + V1 + V2) / 3
    near = (np.abs(cen[:, 0] - c[0]) < r * 2.5) & (np.abs(cen[:, 1] - c[1]) < r * 2.5) & (cen[:, 2] < c[2] + r)
    V0, V1, V2 = V0[near], V1[near], V2[near]
    us = np.linspace(-1.0, 1.0, 201)
    els = np.radians(np.linspace(-85, 85, 341))
    U, EL = np.meshgrid(us, els, indexing='ij')
    x = U * r
    rr = np.sqrt(np.maximum(r * r - x * x, 0))
    O = np.stack([c[0] + x, c[1] + rr * np.sin(EL), c[2] - rr * np.cos(EL)], -1).reshape(-1, 3)
    valid = (np.abs(U) < 1).reshape(-1)
    vis = np.zeros(len(O), bool)
    vis[valid] = ~blocked(O[valid], np.array([0, 0, -1.0]), V0, V1, V2)
    vis = vis.reshape(U.shape)
    has = vis.any(1)
    deg = np.degrees(els)
    Y = np.sqrt(np.maximum(1 - us ** 2, 0))[:, None] * np.sin(els)[None, :]
    pick = lambda A, f: np.array([f(A[i][v]) if v.any() else np.nan for i, v in enumerate(vis)])
    yup, ylo = pick(Y, np.max), pick(Y, np.min)
    eup, elo = pick(np.broadcast_to(deg, Y.shape), np.max), pick(np.broadcast_to(deg, Y.shape), np.min)
    nodes = np.linspace(-1, 1, 12)
    h = nodes[1] - nodes[0]
    top, bottom, up, gap = [], [], [], []
    for k in nodes:
        m = (np.abs(us - k) <= h) & has
        top.append(np.nanmax(yup[m]) if m.any() else np.nan)
        bottom.append(np.nanmin(ylo[m]) if m.any() else np.nan)
        m = (np.abs(us - np.clip(k, -0.85, 0.85)) <= 0.04) & has
        up.append(np.nanmedian(eup[m]) if m.any() else np.nan)
        gap.append(np.nanmedian(eup[m]) - np.nanmedian(elo[m]) if m.any() else np.nan)
    top, bottom, up, gap = fill(top), fill(bottom), fill(up), fill(gap)
    # the upper lid on the skin's texture: its skin above the rim, across the eye's middle
    S = np.unique(T)
    d = P[S] - c
    ue = np.degrees(np.arctan2(d[:, 1], -d[:, 2]))
    m = (np.abs(d[:, 0] / r) < 0.6) & (ue > up[5] + 3) & (ue < up[5] + 25) & (np.linalg.norm(d, axis=1) < 1.5 * r) & (d[:, 2] < 0)
    uv = M['uv0'][S][m].mean(0)
    f = lambda a, p: ', '.join(f'{v:.{p}f}f' for v in a)
    return (f'    {{"{name}", {{{f(c, 4)}}}, {r:.4f}f, {brow},\n     {{{f(up, 1)}}},\n     {{{f(gap, 1)}}},\n'
            f'     {{{f(top, 2)}}},\n     {{{f(bottom, 2)}}},\n     {{{f(uv, 4)}}}}},')


if __name__ == '__main__':
    src = open(os.path.join(ROOT, 'app', 'src', 'render.cpp')).read()
    for k in FACES:
        name = 'av_bhead_' + k
        m = re.search(r'\{"%s", \{[^}]*\}, [\d.]+f, ([\d.]+f, \{[^}]*\})' % name, src)
        print(measure(name, m.group(1)))
