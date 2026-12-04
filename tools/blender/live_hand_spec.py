"""EVERY GAUNTLET ROUND THE CONTROLLER (docs/PLAN_AFTER_LAUNCH.md 0.3.28 item 21): the hand the gauntlets' armour is
built on. WebXR's generic-hand (app/assets_open/hand_live_right.mdl and .skw, MIT licence: THE LIVE HAND), its bones the
OpenXR hand joints. Its rest pose is an open hand, the fingers along -y, the back of the hand toward +x, the thumb
toward -z (the right hand; the left is built from it, tools/build_open_assets.py). Each joint's frame as OpenXR has it:
-Z along its bone toward the finger tip, +Y out of the back of the hand, and a finger closes by turning about -X.
numpy only: Blender's make_props.py and build_open_assets.py both read it.

Joints (XrHandJointEXT): 0 palm, 1 wrist, 2-5 the thumb's metacarpal, proximal, distal, tip; 6-10 the index's
metacarpal, proximal, intermediate, distal, tip; 11-15 middle, 16-20 ring, 21-25 little.

The armour is built on that hand as the headset holds it round the controller, not open: the owner's own right hand
(her LIVEHAND line, the game's kRefHand in app/src/main.cpp, which draws every hand from it), its skin posed from those
joints as the game poses it, then moved so its wrist is where the open hand's is (FRAME, POS: the back of the hand
toward +x as before). The headset holds the metacarpals another way than the model's open hand has them (7-16 degrees
turned, up to 2 cm apart: the skin over the back of the hand moves with them), so a plate made on the open hand sank
up to 9 mm into the posed glove. TO_BIND[j]: a piece on joint j from this hand into the model's own rest frames,
where the game's skinning (its joints times the inverse bind matrices) puts it back."""
import os
import re
import struct

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
FINGERS = (6, 11, 16, 21)   # each finger's metacarpal; its proximal, intermediate, distal and tip follow
THUMB = (2, 3, 4, 5)


def read_skw(side='right'):
    """(joint indices and weights per vertex: n x 8 bytes, the inverse bind matrices: 26 x 4 x 4, row-major)."""
    b = open(os.path.join(ASSETS, 'hand_live_%s.skw' % side), 'rb').read()
    nv = struct.unpack_from('<I', b, 8)[0]
    jw = np.frombuffer(b, np.uint8, nv * 8, 12).reshape(nv, 8).copy()
    ibm = np.frombuffer(b, '<f4', 26 * 16, 12 + nv * 8).reshape(26, 4, 4).transpose(0, 2, 1).astype(np.float64)
    return jw, ibm


def read_positions(side='right'):
    b = open(os.path.join(ASSETS, 'hand_live_%s.mdl' % side), 'rb').read()
    nv = struct.unpack_from('<I', b, 8)[0]
    return np.frombuffer(b, np.uint8, nv * 44, 24).reshape(nv, 44)[:, :12].copy().view('<f4').reshape(nv, 3).astype(np.float64)


def ref_hand(side='right'):
    """The owner's hand round the controller (kRefHand, app/src/main.cpp): 26 joint frames (4 x 4) in its grip frame."""
    src = open(os.path.join(ROOT, 'app', 'src', 'main.cpp'), encoding='utf-8').read()
    i = src.index('static const float kRefHand[2][livehand::kJoints][7] = {')
    body = src[src.index('\n', i):src.index('\n};', i)]
    v = np.array([float(x) for x in re.findall(r'(-?\d+\.\d+)f', body)]).reshape(2, 26, 7)[1 if side == 'right' else 0]
    out = np.zeros((26, 4, 4))
    for j, (x, y, z, w, px, py, pz) in enumerate(v):
        n = (x * x + y * y + z * z + w * w) ** 0.5
        x, y, z, w = x / n, y / n, z / n, w / n
        out[j] = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), px],
                  [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), py],
                  [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), pz], [0, 0, 0, 1]]
    return out


def posed_skin(side, joints):
    """The model's skin posed from 26 joint frames, as the game's livehand::pose does (positions only)."""
    jw, ibm = read_skw(side)
    P = read_positions(side)
    out = np.zeros_like(P)
    for k in range(4):
        w = jw[:, 4 + k] / 255.0
        for j in np.unique(jw[:, k]):
            m = (jw[:, k] == j) & (w > 0)
            K = joints[j] @ ibm[j]
            out[m] += w[m, None] * (P[m] @ K[:3, :3].T + K[:3, 3])
    return out


_JW, _IBM = read_skw('right')
BIND = np.linalg.inv(_IBM)          # the model's own rest frames (4 x 4: axes in the columns, its place in the last)
_REF = ref_hand('right')
_T = BIND[1] @ np.linalg.inv(_REF[1])   # (the posed hand moved so its wrist is the open hand's)
FRAME = np.array([_T @ f for f in _REF])   # each joint's frame in the hand the armour is built on
POS = posed_skin('right', _REF) @ _T[:3, :3].T + _T[:3, 3]
TO_BIND = np.array([BIND[j] @ np.linalg.inv(FRAME[j]) for j in range(26)])
_OWNER = _JW[np.arange(len(_JW)), np.argmax(_JW[:, 4:], axis=1)]   # (each skin vertex's joint: its heaviest)


def at(j):
    return FRAME[j][:3, 3].copy()


def axis(j, k):
    """Joint j's axis k (0 X, 1 Y: the back of the hand, 2 Z: back toward the wrist)."""
    return FRAME[j][:3, k].copy()


def dorsal(a, b):
    """How far the hand's skin is above (+Y of a) the bone from joint a to joint b, along its middle 70 %."""
    A, B = at(a), at(b)
    L = np.linalg.norm(B - A)
    d = (B - A) / L
    t = (POS - A) @ d
    off = (POS - A) - np.outer(t, d)
    m = (t > 0.15 * L) & (t < 0.85 * L) & (np.linalg.norm(off, axis=1) < 0.02) & (_OWNER == a)   # (its own skin:
    # the curled fingers lie close together, and a finger's neighbours had raised its scales up to 9 mm off it)
    return float((off[m] @ axis(a, 1)).max())


def _skin_tris():
    b = open(os.path.join(ASSETS, 'hand_live_right.mdl'), 'rb').read()
    nv, ni = struct.unpack_from('<2I', b, 8)
    idx = np.frombuffer(b, '<u4', ni, 24 + nv * 44).reshape(-1, 3).astype(np.int64)
    A, B, C = POS[idx[:, 0]], POS[idx[:, 1]], POS[idx[:, 2]]
    e1, e2 = (B - A)[:, 1:], (C - A)[:, 1:]
    det = e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]
    keep = np.abs(det) > 1e-12   # (edge-on in y-z: never the top)
    return A[keep], B[keep] - A[keep], C[keep] - A[keep], det[keep]


_TA, _TB, _TC, _TDET = _skin_tris()


def back_x(y, z, r=0.006):
    """The back of the hand's height (x) over the point (y, z): the highest of the skin's triangles there (each sample
    point and four round it, r / 2 off), or None. (The highest vertex within r had been taken: where the mesh is
    sparse, toward the wrist, that was a palm vertex now and then, and the plate dipped into the back of the hand.)"""
    best = None
    for dy, dz in ((0, 0), (r / 2, 0), (-r / 2, 0), (0, r / 2), (0, -r / 2)):
        p = np.array([y + dy, z + dz]) - _TA[:, 1:]
        u = (p[:, 0] * _TC[:, 2] - p[:, 1] * _TC[:, 1]) / _TDET
        v = (_TB[:, 1] * p[:, 1] - _TB[:, 2] * p[:, 0]) / _TDET
        m = (u >= 0) & (v >= 0) & (u + v <= 1)
        if m.any():
            x = float((_TA[m, 0] + u[m] * _TB[m, 0] + v[m] * _TC[m, 0]).max())
            best = x if best is None else max(best, x)
    return best


def back_grid(ys, zs, r=0.006):
    """back_x over a grid (rows ys, columns zs), holes filled from their neighbours, then smoothed (3 x 3, twice)."""
    G = np.array([[np.nan if h is None else h for h in (back_x(y, z, r) for z in zs)] for y in ys])
    while np.isnan(G).any():
        F = G.copy()
        for i, j in zip(*np.nonzero(np.isnan(G))):
            nb = G[max(i - 1, 0):i + 2, max(j - 1, 0):j + 2]
            if (~np.isnan(nb)).any():
                F[i, j] = np.nanmax(nb)
        G = F
    for _ in range(2):
        P = np.pad(G, 1, mode='edge')
        G = sum(P[1 + di:1 + di + G.shape[0], 1 + dj:1 + dj + G.shape[1]] for di in (-1, 0, 1) for dj in (-1, 0, 1)) / 9.0
    return G
