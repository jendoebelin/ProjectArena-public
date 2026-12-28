"""The HOODIE's drawstrings swing a little (0.3.33; the owner, 2026-12-19: "the tassles on the hoodie need to have
slight swing to them").

Usage: python -I tools/hoodie_strings_swish.py      (writes av_top_4_m/f.mdl's second UVs and av_top_4_m/f.swish)

The strings use the skirts' sway (render.cpp uSwish; tools/import_pr25.py has the format): each of their vertices
carries its weight and the room it keeps from the hoodie in its second UV (u1: weight, extra), 0 where they leave the
neckline, 1 at the metal tips, so they hang from the top and the tips move most; <model>.swish holds the hoodie's own
radii about the torso's centre at the strings' heights, so a swing never pushes them into the hoodie. Its kind, 5, is
the drawstrings' style (avatar.cpp kSwish[5]: small and quick to settle), driven by the torso as the HOPLITE CLOAK's
cloak is (capeKind), so a skirt under the hoodie keeps its own swing.
The strings: the hoodie's thin quads of material 1 within 4 cm of the middle above the hem, and material 2 (the tips).
"""
import os
import struct

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
KIND = 5
MAX_MOVE = 0.03      # the most a tip moves (m)
ROWS, COLS = 14, 64


def strings(model):
    path = os.path.join(ASSETS, model + '.mdl')
    b = bytearray(open(path, 'rb').read())
    assert b[:4] == b'SMDL', model
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    P = np.frombuffer(np.frombuffer(bytes(b[24:24 + nv * 52]), np.uint8).reshape(nv, 52)[:, :12].tobytes(), np.float32).reshape(nv, 3)
    I = np.frombuffer(bytes(b[24 + nv * 52:24 + nv * 52 + ni * 4]), np.uint32)
    so = 24 + nv * 52 + ni * 4
    mat = np.full(nv, -1)
    for i in range(ns):
        first, count, m = struct.unpack_from('<3I', b, so + 12 * i)
        mat[I[first:first + count]] = m
    cord = ((mat == 1) & (np.abs(P[:, 0]) < 0.04) & (P[:, 1] > -0.25)) | (mat == 2)
    body = ~cord & (mat >= 0) & (mat != 5)   # (the hoodie itself; not the skin)
    top, tip = P[cord, 1].max(), P[cord, 1].min()
    t = np.clip((top - P[:, 1]) / (top - tip), 0, 1)
    w = np.where(cord, t ** 1.3, 0.0)
    w[mat == 2] = 1.0
    cx = 0.0
    cz = float((P[body, 2].min() + P[body, 2].max()) / 2)
    y0, y1 = tip - 0.04, top + 0.02
    step = (y1 - y0) / (ROWS - 1)
    th = np.arctan2(P[:, 0] - cx, -(P[:, 2] - cz))
    r = np.hypot(P[:, 0] - cx, P[:, 2] - cz)
    radii = np.zeros((ROWS, COLS), np.float32)
    col = ((th / (2 * np.pi) + 1) % 1 * COLS).astype(int) % COLS
    for i in range(ROWS):
        y = y0 + step * i
        sl = body & (np.abs(P[:, 1] - y) < step)
        for j in range(COLS):
            s = sl & (np.abs(((col - j + COLS // 2) % COLS) - COLS // 2) <= 1)
            radii[i, j] = r[s].max() if s.any() else 0.0
        if (radii[i] == 0).any():   # (a gap: its neighbours')
            k = radii[i] > 0
            radii[i, ~k] = np.interp(np.flatnonzero(~k), np.flatnonzero(k), radii[i, k], period=COLS)
    # each string vertex's room from the hoodie at rest (it sits on it), kept as it swings
    fy = np.clip((P[:, 1] - y0) / step, 0, ROWS - 1)
    lo = np.floor(fy).astype(int); hi = np.minimum(lo + 1, ROWS - 1); f = fy - lo
    u = (th / (2 * np.pi) + 1) % 1 * COLS
    a = np.floor(u).astype(int) % COLS; c = (a + 1) % COLS; g = u - np.floor(u)
    rad = (radii[lo, a] * (1 - g) + radii[lo, c] * g) * (1 - f) + (radii[hi, a] * (1 - g) + radii[hi, c] * g) * f
    extra = np.where(cord, np.maximum(0.0, r - rad) + 0.001, 0.0)
    for k in np.flatnonzero(cord):
        struct.pack_into('<2f', b, 24 + k * 52 + 32, float(w[k]), float(extra[k]))
    open(path, 'wb').write(bytes(b))
    with open(os.path.join(ASSETS, model + '.swish'), 'wb') as fh:
        fh.write(b'SWSH')
        fh.write(struct.pack('<I7f2I', KIND, float(top), float(tip), cx, cz, MAX_MOVE, float(y0), float(step), ROWS, COLS))
        fh.write(radii.astype('<f4').tobytes())
    return int(cord.sum()), float(top), float(tip)


if __name__ == '__main__':
    for m in ('av_top_4_m', 'av_top_4_f'):
        n, top, tip = strings(m)
        print('%s: %d string vertices, %.3f to %.3f m' % (m, n, top, tip))
