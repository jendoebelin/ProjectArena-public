"""THE MASCULINE SEAT'S SHAPE (0.3.27): our feminine body's seat, measured, for tools/body_shape.py.

The owner, 2026-11-28: the masculine characters' glutes "are not very nice"; of a version reshaped to a measured
statue's seat: "the butt looks lumpy in game, i like that it's bigger than the original but maybe we should have just
made our original have larger lumps", and "The fem booty looks more natural than these pointy butts". So the
masculine seat takes its shape from our own feminine body's, in each body's own hip frame so two bodies of different
size and proportion compare: a = outward from the hip joint over half the hip joints' spacing (a = -1 the midline),
v = up from the hip joint over the thigh's length (hip to knee), d = how far the back surface lies behind the hip
joint over the thigh's length; the first hit of a ray from behind.

What is kept is FEM_SHARE of the feminine seat's difference from ours (a masculine seat: fuller and rounder than it
was, not as full as hers; her thighs' backs, slimmer, at most MOST_IN), smoothed to what the game's body can hold, limited, and faded out toward the midline's
cleft, the outer hip, the waist and down the thigh to where shorts end. Written: tools/body_seat_shape.npz (ours, the
feminine body's, the difference used).

Usage: python -I tools/measure_seat.py     (needs build/open_src/body_q from tools/repose_bodies.py: run it first)
"""
import json
import os

import numpy as np
from scipy.ndimage import gaussian_filter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'tools', 'body_seat_shape.npz')
AS = np.round(np.arange(-1.0, 1.45, 0.05), 3)    # across (half hip spacings from the joint; -1 the midline)
VS = np.round(np.arange(-0.50, 0.42, 0.025), 3)  # up (thigh lengths from the joint)
FEM_SHARE = 0.7   # (how much of her seat's difference the masculine one takes)
MOST_IN = 0.023   # (the thighs' backs in at most this, in thigh lengths: 1 cm on ours; hers are 2.5 cm slimmer)


def raycast_first(Ptri, O, Dn, chunk=48):
    """the distance along each ray (O + t Dn) to its first triangle (inf: none)"""
    A, B, C = Ptri[:, 0], Ptri[:, 1], Ptri[:, 2]
    e1, e2 = B - A, C - A
    out = np.full(len(O), np.inf)
    for k in range(0, len(O), chunk):
        o, d = O[k:k + chunk, None, :], Dn[k:k + chunk, None, :]
        pv = np.cross(d, e2[None])
        det = (e1[None] * pv).sum(-1)
        ok = np.abs(det) > 1e-14
        inv = np.where(ok, 1 / np.where(ok, det, 1), 0)
        tv = o - A[None]
        u = (tv * pv).sum(-1) * inv
        qv = np.cross(tv, e1[None])
        v = (d * qv).sum(-1) * inv
        t = (e2[None] * qv).sum(-1) * inv
        hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0)
        out[k:k + chunk] = np.where(hit, t, np.inf).min(1)
    return out


def seat_map(name):
    """a body's seat as a depth map (len(VS) x len(AS), thigh lengths; -inf where a ray missed), and its frame"""
    b = np.load(os.path.join(ROOT, 'build', 'open_src', 'body_q', name))
    J = json.loads(str(b['joints']))
    hip, knee, hip_l = np.array(J['hip_r']), np.array(J['knee_r']), np.array(J['hip_l'])
    L, half_w = np.linalg.norm(knee - hip), np.linalg.norm(hip - hip_l) / 2
    Ptri = b['pos'].astype(float)[b['tris']]
    out_x, up, back = np.array([1.0, 0, 0]), np.array([0, 1.0, 0]), np.array([0, 0, 1.0])
    G = np.array([[a, v] for v in VS for a in AS])
    starts = hip[None] + G[:, :1] * half_w * out_x[None] + G[:, 1:] * L * up[None] + back[None] * 3 * L
    c = Ptri.mean(1) - hip
    keep = (np.abs(c @ up) < 0.7 * L) & (np.abs(c @ out_x) < 3.5 * half_w)
    t = raycast_first(Ptri[keep], starts, np.tile(-back, (len(starts), 1)))
    return ((3 * L - t) / L).reshape(len(VS), len(AS)), hip, knee, half_w, L


def ss(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def make_delta(O, F, share=None, most_in=None, most_out=0.07):
    """the masculine seat's change (thigh lengths): share of the feminine seat's difference from ours, smoothed,
    limited (in at most most_in, out most_out) and faded out at the region's edges"""
    share = FEM_SHARE if share is None else share
    most_in = MOST_IN if most_in is None else most_in
    both = np.isfinite(O) & np.isfinite(F)
    # hers smoothed to what the game's body can hold (its vertices ~3 cm apart)
    sig = (2.3, 4.4)   # (cells: v 0.025 of a thigh ~1.1 cm, a 0.05 of a half hip spacing ~0.6 cm)
    Fn = np.where(np.isfinite(F), F, 0.0)
    wF = gaussian_filter(np.isfinite(F).astype(float), sig)
    Fs = gaussian_filter(Fn, sig) / np.maximum(wF, 1e-6)
    with np.errstate(invalid='ignore'):
        delta = np.where(both, share * (Fs - O), 0.0)
    delta = np.clip(delta, -most_in, most_out)
    A, V = np.meshgrid(AS, VS)
    W = ss((V + 0.70) / 0.25) * ss((0.30 - V) / 0.15) * ss((A + 1.0) / 0.15) * ss((0.75 - A) / 0.30)
    return gaussian_filter(delta * W, (0.8, 0.8))


def main():
    O, hip, knee, half_w, L = seat_map('body_masc.npz')
    F, fhip, _, fhalf_w, fL = seat_map('body_fem.npz')
    delta = make_delta(O, F)
    np.savez_compressed(OUT, a=AS, v=VS, delta=delta.astype(np.float32), ours=O.astype(np.float32),
                        fem=F.astype(np.float32), hip=hip, knee=knee, half_w=half_w, thigh=L)
    print('masculine: thigh %.3f m, half hip spacing %.3f m; feminine %.3f m, %.3f m' % (L, half_w, fL, fhalf_w))
    print('the seat: out up to %.1f mm, in up to %.1f mm' % (delta.max() * L * 1000, delta.min() * L * 1000))
    print('->', os.path.relpath(OUT, ROOT))


if __name__ == '__main__':
    main()
