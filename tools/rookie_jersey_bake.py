"""astrobleem's ARENA JERSEY (Arena-Rookie-Jersey-Hem-Repaired-Quest-Art.zip, 2026-12-21) made to take the patterns.

His jersey's cloth (material 1) reads its design through the second UV set (material uv 1), laid out his own way. The
suit patterns are drawn through the same coordinates, so with them his PATTERN flag had to be off: on, STRIPES and
HEX fell in patches. Here his design is baked into the first UV set's layout (the one every jersey pattern is made
for): each cloth triangle drawn in first-UV space, sampling his design at the matching point of his second UV. The
material then reads the first UV, with PATTERN on as ours had; his hem repair (the fewer hem triangles) is kept.

  py -3.10 -I tools/rookie_jersey_bake.py ZIP_ASSETS_OPEN OUT_ASSETS_OPEN

writes av_top_1_{m,f}.mdl/.lod and tex/open_design_jersey_{m,f}.tex into OUT (the jersey's own names).
"""
import struct
import sys

import numpy as np

MAT = 1          # the cloth
PATTERN = 16
GROW = 4         # texels the baked islands are grown by, against seams in the mips


def read_tex(p):
    d = open(p, 'rb').read()
    w, h = struct.unpack_from('<2I', d, 4)
    return d[:16], np.frombuffer(d, np.uint8, w * h * 4, 16).reshape(h, w, 4).copy()


def sample(img, u, v):
    h, w = img.shape[:2]
    x = np.clip(u * w - 0.5, 0, w - 1.001)
    y = np.clip(v * h - 0.5, 0, h - 1.001)
    x0 = x.astype(int); y0 = y.astype(int); fx = (x - x0)[:, None]; fy = (y - y0)[:, None]
    a = img[y0, x0].astype(float); b = img[y0, x0 + 1].astype(float)
    c = img[y0 + 1, x0].astype(float); d = img[y0 + 1, x0 + 1].astype(float)
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def bake(src, out, b):
    d = bytearray(open(f'{src}/av_rookie_tailored_{b}.mdl', 'rb').read())
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    V = np.frombuffer(bytes(d), np.uint8, nv * 52, 24).reshape(nv, 52)
    uv0 = V[:, 24:32].copy().view('<f4').reshape(nv, 2)
    uv1 = V[:, 32:40].copy().view('<f4').reshape(nv, 2)
    I = np.frombuffer(bytes(d), '<u4', ni, 24 + nv * 52)
    S = np.frombuffer(bytes(d), '<u4', ns * 3, 24 + nv * 52 + ni * 4).reshape(ns, 3)
    head, his = read_tex(f'{src}/tex/open_design_rookie_tailored_{b}.tex')
    h, w = his.shape[:2]
    outimg = np.zeros_like(his)
    filled = np.zeros((h, w), bool)
    for first, count, mat in S:
        if mat != MAT:
            continue
        for t in range(first, first + count, 3):
            tri = I[t:t + 3]
            A = uv0[tri] * [w, h]
            B = uv1[tri]
            x0, y0 = np.floor(A.min(0)).astype(int); x1, y1 = np.ceil(A.max(0)).astype(int)
            x0 = max(x0, 0); y0 = max(y0, 0); x1 = min(x1, w - 1); y1 = min(y1, h - 1)
            if x1 < x0 or y1 < y0:
                continue
            ys, xs = np.mgrid[y0:y1 + 1, x0:x1 + 1]
            P = np.stack([xs.ravel() + 0.5, ys.ravel() + 0.5], 1)
            (ax, ay), (bx, by), (cx, cy) = A
            den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
            if abs(den) < 1e-9:
                continue
            l0 = ((by - cy) * (P[:, 0] - cx) + (cx - bx) * (P[:, 1] - cy)) / den
            l1 = ((cy - ay) * (P[:, 0] - cx) + (ax - cx) * (P[:, 1] - cy)) / den
            l2 = 1 - l0 - l1
            ok = (l0 >= -1e-3) & (l1 >= -1e-3) & (l2 >= -1e-3)
            if not ok.any():
                continue
            L = np.stack([l0, l1, l2], 1)[ok]
            q = L @ B
            px = P[ok].astype(int)
            outimg[px[:, 1], px[:, 0]] = np.clip(sample(his, q[:, 0], q[:, 1]) + 0.5, 0, 255).astype(np.uint8)
            filled[px[:, 1], px[:, 0]] = True
    for _ in range(GROW):   # grow the islands a texel at a time
        add = np.zeros_like(filled)
        acc = np.zeros(outimg.shape, float); n = np.zeros((h, w))
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            sf = np.roll(filled, (dy, dx), (0, 1)); si = np.roll(outimg, (dy, dx), (0, 1))
            m = sf & ~filled
            acc[m] += si[m]; n[m] += 1; add |= m
        outimg[add] = (acc[add] / n[add][:, None]).astype(np.uint8)
        filled |= add
    open(f'{out}/tex/open_design_jersey_{b}.tex', 'wb').write(head + outimg.tobytes())
    # the material: the first UV, PATTERN on, the jersey's own design name
    o = 24 + nv * 52 + ni * 4 + ns * 12 + MAT * 172
    struct.pack_into('<I', d, o + 36, 0)
    struct.pack_into('<I', d, o + 40, struct.unpack_from('<I', d, o + 40)[0] | PATTERN)
    d[o + 108:o + 172] = b'open_design_jersey_' + b.encode() + b'\0' * (64 - len('open_design_jersey_') - 1)
    open(f'{out}/av_top_1_{b}.mdl', 'wb').write(d)
    open(f'{out}/av_top_1_{b}.lod', 'wb').write(open(f'{src}/av_rookie_tailored_{b}.lod', 'rb').read())
    print(b, 'baked', int(filled.sum()), 'texels')


if __name__ == '__main__':
    for b in 'mf':
        bake(sys.argv[1], sys.argv[2], b)
