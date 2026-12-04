"""The machines (0.3.28; the owner, 2026-11-29: "Can we use his design as an idea and create our own original version to
go in?"): the studio's own designs. astrobleem's androids gave the idea (an intimidating machine opponent, chrome over
dark steel); the shapes here are new, made for the game's own bodies and heads.

  av_top_21_m/f     SUIT 21 SCARAB: the base suit's surface as graphite under-armour (the MAIN COLOR, dark), with plates
                    standing off it (the TRIM metal, its edges dark), GLOW seams and rings. Every plate is the body's own
                    surface pushed out and cut along clean lines, so it bends with the arms as any suit does.
  av_top_22_m/f     SUIT 22 SENTINEL: a machine's frame over dark under-armour: chrome ribs from a breastbone, a GLOW
                    core, vertebrae down the back, ball joints, rods down the arms, GLOW rings at the elbows and wrists.
                    Worn with any face or headgear.
  av_gear_11_m/f    HEADGEAR 11 SCARAB: a whole faceted gunmetal head, shaped round every face of its body (Head: the
                    largest of the faces in each direction, smoothed, a margin out). Its .tuck keeps any hair inside (the
                    game draws no hair, face shield, mask or beard under it).
  av_gear_11a_m/f   SCARAB's antennae, which swing as hair does (their .swing).

(HEADGEAR 12, SENTINEL's machine skull, was taken out on 2026-11-30, the owner: "Keep the sentinel suit but 86 the
helmet for it"; its builder is in this file's history.)

Colours: everything follows the player's colours (MAIN, TRIM, GLOW).

    py -3.10 -I tools/build_sentinel.py        (writes into app/assets_open; then tools/make_lods.bat)
"""
import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_body_parts as BP  # noqa: E402  (Soup, clip, add_shell, Mesh)
import preview_render as reader  # noqa: E402
from build_open_assets import write_model, write_tuck, write_rig_text  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
reader.ASSETS = ASSETS
BP.OUT = ASSETS
SUIT_SCARAB, GEAR_SCARAB, SUIT_SENTINEL = 21, 11, 22   # (HEADGEAR 12, SENTINEL's skull, taken out: the owner, 2026-11-30)
EYE = {'m': np.array((0.0, .17797, -.11099)), 'f': np.array((0.0, .17103, -.10375))}
HEADS = {'m': ['av_bhead_m', 'av_bhead_m1', 'av_bhead_m2', 'av_bhead_m3', 'av_bhead_m4', 'av_bhead_m5', 'av_bhead_m5s'],
         'f': ['av_bhead_f', 'av_bhead_f1', 'av_bhead_f2', 'av_bhead_f3', 'av_bhead_f4', 'av_bhead_f5']}
SH_LIT, SH_UNLIT = 0, 3
TWOSIDED = 1
CH_NONE, CH_PRIMARY, CH_SECONDARY, CH_GLOW, CH_SKIN, CH_TRIM = 0, 1, 2, 3, 4, 7
TORSO, NECK, HEAD, UPL, UPR, FOL, FOR, CLL, CLR = range(9)


def material(ch, tint=1.0, gloss=0.1, flags=0, shader=SH_LIT):
    t = (tint, tint, tint) if np.isscalar(tint) else tuple(tint)
    return dict(shader=shader, tint=t + (1.0,), em=(0.0, 0.0, 0.0, gloss), flags=(ch << 8) | flags, diffuse='', mask='')


MATS = {
    'skin': material(CH_SKIN, 1.0, 0.05),
    'under': material(CH_PRIMARY, 0.30, 0.35),        # the under-armour: the MAIN COLOR, dark, a satin sheen
    'under2': material(CH_SECONDARY, 0.30, 0.35),
    'plate': material(CH_TRIM, 1.0, 0.75),            # the plates: the TRIM metal
    'plate_dk': material(CH_PRIMARY, 0.48, 0.60),     # graphite plates: the MAIN COLOR, darker, glossy
    'edge': material(CH_PRIMARY, 0.16, 0.30, TWOSIDED),   # a plate's edge, dark
    'glow': material(CH_GLOW, 1.0, 0.0, 0, SH_UNLIT),
    'dark': material(CH_NONE, (0.03, 0.032, 0.038), 0.4),
}


# ---------------------------------------------------------------- the rig's joints (bind space, avatar_bodies.inc)
def joints(sex):
    import re
    src = open(os.path.join(ROOT, 'app', 'src', 'avatar_bodies.inc')).read()
    rows = [l for l in src.splitlines() if l.strip().startswith('{{')]
    nums = [float(x) for x in re.findall(r'-?\d+\.\d+', rows[0 if sex == 'm' else 1])]
    P = np.array(nums).reshape(-1, 3)   # eye, neck top, shoulder L/R, elbow L/R, wrist L/R, thumb L/R
    return dict(eye=P[0], neck=P[1], sh=P[2:4], el=P[4:6], wr=P[6:8])


def along(P, a, b):
    """each point's place along the segment a -> b (0 at a, 1 at b) and its distance from the line"""
    d = b - a
    L2 = d @ d
    t = ((P - a) @ d) / L2
    foot = a + np.clip(t, 0, 1)[:, None] * d
    return t, np.linalg.norm(P - foot, axis=1)


# ---------------------------------------------------------------- SUIT 21
def base_soups(sex):
    v, idx, secs, mats = reader.load_mdl('av_top_0_' + sex)
    W = np.zeros((len(v), 9))
    for k in range(4):
        np.add.at(W, (np.arange(len(v)), v['bi'][:, k]), v['bw'][:, k] / 255.0)
    out = {}
    for start, count, mi in secs:
        ch = (mats[mi]['flags'] >> 8) & 15
        i = np.asarray(idx[start:start + count], np.int64)
        S = BP.Soup(v['p'][i].astype(float), v['n'][i].astype(float), v['u0'][i].astype(float),
                    v['c'][i, 0].astype(float) / 255.0, W[i])
        key = 'skin' if ch == CH_SKIN else 'under' if ch == CH_PRIMARY else 'under2'
        out.setdefault(key, []).append(S)
    return {k: BP.Soup.cat(s) for k, s in out.items()}


def region(S, *fields):
    """the part of S where every field is >= 0, cut exactly along each"""
    for f in fields:
        S = BP.clip(S, f)[0]
        if not len(S):
            break
    return S


def build_suit(sex):
    J = joints(sex)
    base = base_soups(sex)
    mesh = BP.Mesh()
    for k, S in base.items():
        mesh.add(k, S)
    G = BP.Soup.cat([base['under'], base['under2']])   # the garment's surface: the plates are made from it
    wide = 1.0 if sex == 'm' else 0.86
    torsoW = lambda S: S.Wd[:, TORSO] + S.Wd[:, CLL] + S.Wd[:, CLR] - 0.55
    front = lambda S: -0.02 - S.P[:, 2]
    back = lambda S: S.P[:, 2] - 0.025
    ax = lambda S: np.abs(S.P[:, 0])

    def plate(S, thick, key='plate', edge='edge'):
        BP.add_shell(mesh, S, thick, key, edge)

    # the chest: two plates, their top edge sloping down to the shoulders, their bottom a shallow V; a GLOW seam between
    top = lambda S: (0.012 - 0.20 * ax(S)) - S.P[:, 1]
    bottom = lambda S: S.P[:, 1] - (-0.245 + 0.42 * np.maximum(0, ax(S) - 0.01))   # (a chevron, its point down the middle)
    chest = region(G, front, torsoW, top, bottom, lambda S: ax(S) - 0.011, lambda S: 0.165 * wide - ax(S))
    plate(chest, 0.008, 'plate_dk')
    plate(region(chest, lambda S: S.P[:, 1] - ((0.012 - 0.20 * ax(S)) - 0.014)), 0.011)   # (its top edge in chrome)
    BP.add_shell(mesh, region(G, front, torsoW, top, lambda S: S.P[:, 1] + 0.24, lambda S: 0.0045 - ax(S)), 0.0035, 'glow', 'glow')
    # the stomach: three bands, a GLOW line in each gap
    for k in range(3):
        y0 = -0.240 - k * 0.053
        y1 = y0 - 0.040
        w = (0.128 - 0.012 * k) * wide
        plate(region(G, front, lambda S, y0=y0: y0 - S.P[:, 1], lambda S, y1=y1: S.P[:, 1] - y1,
                     lambda S, w=w: w - ax(S)), 0.006, 'plate_dk')
        yg = y1 - 0.0065
        BP.add_shell(mesh, region(G, front, lambda S, yg=yg: S.P[:, 1] - (yg - 0.002), lambda S, yg=yg: (yg + 0.002) - S.P[:, 1],
                                  lambda S, w=w: (w - 0.01) - ax(S)), 0.0025, 'glow', 'glow')
    # the back: a plate either side of a GLOW spine
    btop = lambda S: (0.005 - 0.15 * ax(S)) - S.P[:, 1]
    plate(region(G, back, torsoW, btop, lambda S: S.P[:, 1] - (-0.27 + 0.30 * ax(S)), lambda S: ax(S) - 0.010,
                 lambda S: 0.15 * wide - ax(S)), 0.007, 'plate_dk')
    BP.add_shell(mesh, region(G, back, torsoW, btop, lambda S: S.P[:, 1] + 0.30, lambda S: 0.004 - ax(S)), 0.003, 'glow', 'glow')
    # the collar: graphite, round the base of the neck
    plate(region(G, lambda S: S.P[:, 1] - 0.0, lambda S: 0.095 * wide - ax(S)), 0.006, 'plate_dk')
    for side in (0, 1):
        sh, el, wr = J['sh'][side], J['el'][side], J['wr'][side]
        sgn = lambda S, side=side: (S.P[:, 0] * (1 if sh[0] > 0 else -1))
        arm = [UPL, UPR][side]
        fore = [FOL, FOR][side]
        mine = lambda S, sh=sh: S.P[:, 0] * np.sign(sh[0]) - 0.05
        # the shoulder: a dome over the joint, and a smaller one on it
        for r, thick, key in ((0.110 * wide, 0.013, 'plate_dk'), (0.075 * wide, 0.021, 'plate')):
            plate(region(G, mine, lambda S, sh=sh, r=r: r - np.linalg.norm(S.P - sh, axis=1),
                         lambda S, sh=sh: S.P[:, 1] - (sh[1] - 0.075)), thick, key)
        # the blade: a ridge along the top of the shoulder, out along the arm
        adir = (el - sh) / np.linalg.norm(el - sh)
        bn = np.cross(adir, (0.0, 1.0, 0.0)); bn /= np.linalg.norm(bn)
        plate(region(G, mine, lambda S, sh=sh, bn=bn: 0.009 - np.abs((S.P - sh) @ bn),
                     lambda S, sh=sh: (0.125 * wide) - np.linalg.norm(S.P - sh, axis=1),
                     lambda S, sh=sh: S.P[:, 1] - (sh[1] - 0.02)), 0.036)
        # the upper arm: a band below the shoulder's dome; a GLOW ring above the elbow
        t_up = lambda S, sh=sh, el=el: along(S.P, sh, el)[0]
        up_dom = lambda S, arm=arm: S.Wd[:, arm] - 0.5
        plate(region(G, mine, up_dom, lambda S: t_up(S) - 0.50, lambda S: 0.82 - t_up(S)), 0.007)
        BP.add_shell(mesh, region(G, mine, up_dom, lambda S: t_up(S) - 0.880, lambda S: 0.905 - t_up(S)), 0.003, 'glow', 'glow')
        # the forearm: a bracer, a GLOW ring at its wrist end
        t_fo = lambda S, el=el, wr=wr: along(S.P, el, wr)[0]
        fo_dom = lambda S, fore=fore: S.Wd[:, fore] - 0.5
        plate(region(G, mine, fo_dom, lambda S: t_fo(S) - 0.16, lambda S: 0.78 - t_fo(S)), 0.008, 'plate_dk')
        fdir = (wr - el) / np.linalg.norm(wr - el)
        fn_ = np.cross(fdir, (0.0, 1.0, 0.0)); fn_ /= np.linalg.norm(fn_)
        plate(region(G, mine, fo_dom, lambda S: t_fo(S) - 0.20, lambda S: 0.74 - t_fo(S),
                     lambda S, el=el, fn_=fn_: 0.007 - np.abs((S.P - el) @ fn_),
                     lambda S, el=el, wr=wr: S.P[:, 1] - (el[1] + (wr[1] - el[1]) * np.clip(t_fo(S), 0, 1))), 0.016)   # (its ridge, on top)
        BP.add_shell(mesh, region(G, mine, fo_dom, lambda S: t_fo(S) - 0.815, lambda S: 0.835 - t_fo(S)), 0.003, 'glow', 'glow')
    mesh.write('av_top_%d_%s' % (SUIT_SCARAB, sex), MATS)


def build_sentinel_suit(sex):
    """SUIT 22 SENTINEL: a machine's frame over dark under-armour. A ribcage of six chrome ribs curving down round the
    chest from a breastbone, a GLOW core behind the breastbone, vertebrae down the back, ball joints at the shoulders,
    twin rods down the upper arms and the forearms, GLOW rings at the elbows and wrists"""
    J = joints(sex)
    base = base_soups(sex)
    mesh = BP.Mesh()
    mesh.add('skin', base['skin'])
    G = BP.Soup.cat([base['under'], base['under2']])
    mesh.add('under', G)
    wide = 1.0 if sex == 'm' else 0.86
    torsoW = lambda S: S.Wd[:, TORSO] + S.Wd[:, CLL] + S.Wd[:, CLR] - 0.55
    front = lambda S: -0.01 - S.P[:, 2]
    back = lambda S: S.P[:, 2] - 0.02
    ax = lambda S: np.abs(S.P[:, 0])

    def bone(S, thick, key='plate'):
        BP.add_shell(mesh, S, thick, key, 'edge')

    # the ribs: from the breastbone out and down round the chest, each a band 13 mm high
    for k in range(6):
        yk = -0.030 - 0.042 * k
        mid = lambda S, yk=yk: yk - 0.20 * np.maximum(0, ax(S) - 0.02) ** 1.2 * 2.2
        bone(region(G, front, torsoW, lambda S, mid=mid: 0.0065 - np.abs(S.P[:, 1] - mid(S)),
                    lambda S: ax(S) - 0.026, lambda S, k=k: (0.165 - 0.006 * k) * wide - ax(S)), 0.011)
    # the breastbone, and the core glowing behind it (seen between the ribs)
    bone(region(G, front, torsoW, lambda S: 0.0 - S.P[:, 1], lambda S: S.P[:, 1] + 0.255, lambda S: 0.016 - ax(S)), 0.014)
    BP.add_shell(mesh, region(G, front, lambda S: -0.07 - S.P[:, 1], lambda S: S.P[:, 1] + 0.20,
                              lambda S: 0.05 - ax(S)), 0.0025, 'glow', 'glow')
    # the stomach: dark plates, a piston either side
    for side in (-1, 1):
        bone(region(G, front, lambda S: -0.28 - S.P[:, 1], lambda S: S.P[:, 1] + 0.40,
                    lambda S, side=side: 0.009 - np.abs(S.P[:, 0] - side * 0.045 * wide)), 0.012)
    # the back: vertebrae down the middle (a block every 34 mm), the shoulder blades in dark plate
    for k in range(10):
        y0 = 0.02 - 0.034 * k
        bone(region(G, back, lambda S, y0=y0: y0 - S.P[:, 1], lambda S, y0=y0: S.P[:, 1] - (y0 - 0.024),
                    lambda S: 0.014 - ax(S)), 0.014)
    for side in (-1, 1):
        bone(region(G, back, torsoW, lambda S: -0.01 - S.P[:, 1], lambda S: S.P[:, 1] + 0.15,
                    lambda S, side=side: S.P[:, 0] * side - 0.035, lambda S, side=side: 0.13 * wide - S.P[:, 0] * side), 0.008, 'plate_dk')
    # the collar: a ring of plate round the base of the neck
    bone(region(G, lambda S: S.P[:, 1] - 0.012, lambda S: 0.095 * wide - ax(S)), 0.007, 'plate_dk')
    for side in (0, 1):
        sh, el, wr = J['sh'][side], J['el'][side], J['wr'][side]
        arm, fore = [UPL, UPR][side], [FOL, FOR][side]
        mine = lambda S, sh=sh: S.P[:, 0] * np.sign(sh[0]) - 0.05
        # the shoulder: a ball joint (chrome) in a dark socket plate
        bone(region(G, mine, lambda S, sh=sh: 0.10 * wide - np.linalg.norm(S.P - sh, axis=1),
                    lambda S, sh=sh: S.P[:, 1] - (sh[1] - 0.07)), 0.010, 'plate_dk')
        bone(region(G, mine, lambda S, sh=sh: 0.058 * wide - np.linalg.norm(S.P - sh, axis=1)), 0.022)
        # twin rods down the upper arm and the forearm (in front and behind), GLOW rings at the elbow and the wrist
        for (a_, b_, dom, t0, t1) in ((sh, el, arm, 0.30, 0.86), (el, wr, fore, 0.10, 0.80)):
            d = (b_ - a_) / np.linalg.norm(b_ - a_)
            n1 = np.cross(d, (0.0, 1.0, 0.0)); n1 /= np.linalg.norm(n1)
            tt = lambda S, a_=a_, b_=b_: along(S.P, a_, b_)[0]
            for s in (-1, 1):
                bone(region(G, mine, lambda S, dom=dom: S.Wd[:, dom] - 0.5, lambda S, tt=tt, t0=t0: tt(S) - t0,
                            lambda S, tt=tt, t1=t1: t1 - tt(S),
                            lambda S, a_=a_, n1=n1, s=s: 0.0065 - np.abs((S.P - a_) @ n1 - s * 0.022)), 0.011)
        t_up = lambda S, sh=sh, el=el: along(S.P, sh, el)[0]
        t_fo = lambda S, el=el, wr=wr: along(S.P, el, wr)[0]
        BP.add_shell(mesh, region(G, mine, lambda S, arm=arm: S.Wd[:, arm] - 0.5, lambda S: t_up(S) - 0.88,
                                  lambda S: 0.91 - t_up(S)), 0.004, 'glow', 'glow')
        BP.add_shell(mesh, region(G, mine, lambda S, fore=fore: S.Wd[:, fore] - 0.5, lambda S: t_fo(S) - 0.82,
                                  lambda S: 0.845 - t_fo(S)), 0.004, 'glow', 'glow')
    mesh.write('av_top_%d_%s' % (SUIT_SENTINEL, sex), MATS)


# ---------------------------------------------------------------- the heads
AZ, EL = 160, 48


def head_points(sex):
    pts = []
    for h in HEADS[sex]:
        v, idx, secs, mats = reader.load_mdl(h)
        pts.append(v['p'].astype(float) - EYE[sex])
    return np.concatenate(pts)


def blur_wrap(a, k, axis):
    out = np.zeros_like(a)
    w = np.exp(-0.5 * (np.arange(-3 * k, 3 * k + 1) / k) ** 2)
    w /= w.sum()
    for o, wt in zip(range(-3 * k, 3 * k + 1), w):
        if axis == 1:
            out += wt * np.roll(a, o, axis=1)
        else:
            idx = np.clip(np.arange(a.shape[0]) + o, 0, a.shape[0] - 1)
            out += wt * a[idx]
    return out


def shell_grid(sex):
    """the radius round every face of the body, by direction from the helmets' centre: (C, S, lo)"""
    P = head_points(sex)
    # the centre the game's helmets keep hair round (av_gear_1's .tuck)
    with open(os.path.join(ASSETS, 'av_gear_1_%s.tuck' % sex), 'rb') as f:
        C = np.array(struct.unpack('<3f', f.read(24)[12:24]), dtype=np.float64)
    d = P - C
    r = np.linalg.norm(d, axis=1)
    az = np.arctan2(d[:, 0], -d[:, 2])            # 0 straight ahead (-z), + to the head's left (+x)
    el = np.arcsin(np.clip(d[:, 1] / r, -1, 1))
    lo = math.radians(-70)
    i = np.floor((az + math.pi) / (2 * math.pi) * AZ).astype(int) % AZ
    j = np.clip(np.floor((el - lo) / (math.pi / 2 - lo) * EL).astype(int), 0, EL - 1)
    R = np.zeros((EL, AZ))
    np.maximum.at(R, (j, i), r)
    for _ in range(40):   # (directions no point fell in: their neighbours')
        empty = R == 0
        if not empty.any():
            break
        up = np.vstack([R[1:], R[-1:] * 0])     # (rows: no wrapping, the top isn't next to the bottom)
        dn = np.vstack([R[:1] * 0, R[:-1]])
        nb = np.maximum.reduce([np.roll(R, 1, 1), np.roll(R, -1, 1), up, dn])
        R[empty] = nb[empty]
    D = R.copy()
    for di in (-2, -1, 0, 1, 2):   # the largest nearby (so smoothing never cuts in), then smooth
        for dj in (-2, -1, 0, 1, 2):
            D = np.maximum(D, np.roll(R, di, 1)[np.clip(np.arange(EL) + dj, 0, EL - 1)])
    S = blur_wrap(blur_wrap(D, 2, 1), 2, 0)
    S = np.maximum(S, R + 0.003)
    S = blur_wrap(blur_wrap(S, 1, 1), 1, 0) + 0.0035
    return C, S, lo


class Head:
    """a whole head over every face of a body: the shell (its radius held at a coarse lattice of FA x FE nodes, each the
    largest round it, straight between: near-flat facets, drawn with flat normals), and pieces laid over it"""

    def __init__(self, sex, fa, fe):
        self.sex = sex
        C, S, lo = shell_grid(sex)
        self.C, self.lo, self.hi = C, lo, math.radians(89)
        self.fa, self.fe = fa, fe
        lat_a = -math.pi + 2 * math.pi * np.arange(fa) / fa
        lat_e = lo + (self.hi - lo) * np.arange(fe + 1) / fe
        ga = (np.arange(AZ) + 0.5) / AZ * 2 * math.pi - math.pi
        ge = lo + (np.arange(EL) + 0.5) / EL * (math.pi / 2 - lo)
        self.L = np.zeros((fe + 1, fa))
        for jj in range(fe + 1):
            for ii in range(fa):
                da = np.abs((ga - lat_a[ii] + math.pi) % (2 * math.pi) - math.pi) < 1.6 * 2 * math.pi / fa
                de = np.abs(ge - lat_e[jj]) < 1.6 * (self.hi - lo) / fe
                self.L[jj, ii] = S[np.ix_(de, da)].max()
        self.e_eye = math.asin(max(-1.0, min(1.0, (-C[1]) / np.linalg.norm(C))))   # (the eyes, from the centre)
        self.tris = {}

    def radius(self, a, e):
        x = (a + math.pi) / (2 * math.pi) * self.fa
        y = min(max((e - self.lo) / (self.hi - self.lo) * self.fe, 0), self.fe - 1e-6)
        x0, y0 = int(math.floor(x)), int(math.floor(y))
        fx, fy = x - x0, y - y0
        g = lambda yy, xx: self.L[yy, xx % self.fa]
        return (g(y0, x0) * (1 - fx) + g(y0, x0 + 1) * fx) * (1 - fy) + (g(y0 + 1, x0) * (1 - fx) + g(y0 + 1, x0 + 1) * fx) * fy

    def at(self, a, e, lift=0.0):
        rr = self.radius(a, e) + lift
        return self.C + rr * np.array((math.cos(e) * math.sin(a), math.sin(e), -math.cos(e) * math.cos(a)))

    def bottom_y(self, a):
        f = 0.5 + 0.5 * math.cos(a)   # 1 in front, 0 behind
        return (-0.118 if self.sex == 'm' else -0.112) * f + (-0.095) * (1 - f)

    def e_bottom(self, a):
        e = -0.6
        for _ in range(8):
            e = math.asin(max(-0.99, min(0.99, (self.bottom_y(a) - self.C[1]) / self.radius(a, e))))
        return e

    def tri(self, k, p0, p1, p2):
        self.tris.setdefault(k, []).append((p0, p1, p2))

    def patch(self, k, a0, a1, e_lo, e_hi, lift=0.0, na=24, ne=6, walls=None):
        """a piece between azimuths a0..a1 and elevations e_lo(a)..e_hi(a), `lift` out from the shell (a number or a
        function of (a, v)); walls: a material for its edges down to the shell"""
        lf = lift if callable(lift) else (lambda a, v: lift)
        el = lambda f: f if callable(f) else (lambda a: f)
        e_lo, e_hi = el(e_lo), el(e_hi)
        A = [a0 + (a1 - a0) * i / na for i in range(na + 1)]
        G = [[self.at(a, e_lo(a) + (e_hi(a) - e_lo(a)) * j / ne, lf(a, j / ne)) for j in range(ne + 1)] for a in A]
        for i in range(na):
            for j in range(ne):
                q = (G[i][j], G[i + 1][j], G[i + 1][j + 1], G[i][j + 1])
                self.tri(k, q[0], q[2], q[1])
                self.tri(k, q[0], q[3], q[2])
        if walls:
            B = [[self.at(a, e_lo(a) + (e_hi(a) - e_lo(a)) * j / ne, 0.0) for j in range(ne + 1)] for a in A]
            for i in range(na):
                for j in (0, ne):
                    self.tri(walls, G[i][j], G[i + 1][j], B[i + 1][j])
                    self.tri(walls, G[i][j], B[i + 1][j], B[i][j])
            for i in (0, na):
                for j in range(ne):
                    self.tri(walls, G[i][j], G[i][j + 1], B[i][j + 1])
                    self.tri(walls, G[i][j], B[i][j + 1], B[i][j])

    def shell(self, key):
        self.patch(key, -math.pi, math.pi, self.e_bottom, self.hi, 0.0, na=88, ne=40)
        for i in range(96):   # the bottom rim turned in, dark
            a0, a1 = -math.pi + 2 * math.pi * i / 96, -math.pi + 2 * math.pi * (i + 1) / 96
            p0, p1 = self.at(a0, self.e_bottom(a0)), self.at(a1, self.e_bottom(a1))
            q0, q1 = self.C + (p0 - self.C) * 0.93, self.C + (p1 - self.C) * 0.93
            self.tri('dark', p0, p1, q1)
            self.tri('dark', p0, q1, q0)

    def write(self, name):
        """rigid (head space), flat normals (each triangle its own corners), faces turned outward; and its .tuck"""
        C = self.C
        dt = np.dtype([('p', '<f4', 3), ('n', '<f4', 3), ('u0', '<f4', 2), ('u1', '<f4', 2), ('c', 'u1', 4)])
        piece_v, piece_i, secs, mats, tuck = [], [], [], [], []
        nv = ni = 0
        for mi, k in enumerate(sorted(self.tris)):
            T = np.array(self.tris[k], float)
            fn = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])
            ok = np.linalg.norm(fn, axis=1) > 1e-12
            T, fn = T[ok], fn[ok]
            if k != 'edge':
                out = ((T.mean(axis=1) - C) * fn).sum(1) < 0
                T[out] = T[out][:, [0, 2, 1]]
                fn[out] = -fn[out]
            fn /= np.linalg.norm(fn, axis=1, keepdims=True)
            V = np.zeros(len(T) * 3, dt)
            V['p'] = T.reshape(-1, 3)
            V['n'] = np.repeat(fn, 3, axis=0)
            V['c'] = 255
            piece_v.append(V)
            piece_i.append(np.arange(len(V), dtype='<u4') + nv)
            secs.append((ni, len(V), mi))
            nv += len(V)
            ni += len(V)
            m = dict(MATS[k])
            if k == 'edge':
                m['flags'] |= TWOSIDED
            mats.append(m)
            if k in ('plate_dk', 'plate'):
                tuck.append(T.reshape(-1, 3))
        V = np.concatenate(piece_v)
        I = np.concatenate(piece_i)
        out = [b'SMDL' + struct.pack('<5I', 2, len(V), len(I), len(secs), len(mats)), V.tobytes(), I.tobytes()]
        out += [struct.pack('<3I', *s) for s in secs]
        for m in mats:
            out.append(struct.pack('<I4f4f2I', m['shader'], *m['tint'], *m['em'], 0, m['flags'])
                       + b''.ljust(64, b'\0') + b''.ljust(64, b'\0'))
        how = write_model(os.path.join(ASSETS, name + '.mdl'), b''.join(out))
        print('  %-16s %6d tris  %s' % (name, len(I) // 3, how))
        write_tuck(os.path.join(ASSETS, name + '.tuck'), {'all': {'pos': np.concatenate(tuck).astype(np.float32)}}, {'C': C})


def build_scarab_head(sex):
    """HEADGEAR 11 SCARAB: faceted gunmetal, two slits in a scowling V under a chrome brow, a chrome blade down the face
    to a jutting chin, chrome cheek plates, crown plates swept back, a fin at the nape, cheek vents; and its antennae"""
    H = Head(sex, 14, 8)
    hi, e_eye = H.hi, H.e_eye
    H.shell('plate_dk')
    e_bar = lambda a: e_eye - 0.050 + 0.20 * min(abs(a), 0.75)
    H.patch('dark', -1.0, 1.0, lambda a: e_bar(a) - 0.060, lambda a: e_bar(a) + 0.045, 0.0015, na=40, ne=4)
    for lo_a, hi_a in ((-0.80, -0.10), (0.10, 0.80)):
        H.patch('glow', lo_a, hi_a, lambda a: e_bar(a) - 0.026, lambda a: e_bar(a) + 0.018, 0.0028, na=20, ne=2)
    H.patch('plate', -1.10, 1.10, lambda a: e_bar(a) + 0.045, lambda a: e_bar(a) + 0.13,
            lambda a, v: 0.004 + 0.012 * (1 - v) * max(0.0, 1 - abs(a) / 1.1) ** 0.6, na=40, ne=5, walls='edge')
    for k in range(3):
        e0 = e_bar(0) + 0.20 + 0.28 * k
        H.patch('plate_dk', -0.55 + 0.08 * k, 0.55 - 0.08 * k, e0, e0 + 0.24,
                lambda a, v, k=k: 0.003 + (0.006 + 0.003 * k) * v, na=18, ne=5, walls='edge')
    H.patch('plate', math.pi - 0.035, math.pi + 0.035, e_eye - 0.25, hi - 0.02,
            lambda a, v: 0.010 * math.sin(math.pi * v) + 0.004, na=2, ne=14, walls='edge')
    chin = H.e_bottom(0.0) + 0.01
    H.patch('plate', -0.06, 0.06, chin, e_bar(0) - 0.07,
            lambda a, v: 0.004 + 0.022 * (1 - v) ** 2 * (1 - abs(a) / 0.07), na=4, ne=12, walls='edge')
    for side in (-1, 1):
        lo_a, hi_a = sorted((side * 0.22, side * 1.05))
        H.patch('plate', lo_a, hi_a, lambda a: H.e_bottom(a) + 0.03 + 0.10 * max(0.0, abs(a) - 0.22),
                lambda a: e_bar(a) - 0.085, lambda a, v: 0.003 + 0.008 * v, na=16, ne=5, walls='edge')
        for k in range(3):
            e0 = e_bar(0.9) - 0.13 - 0.045 * k
            a0 = side * (1.0 + 0.04 * k)
            la, ha = sorted((a0, a0 + side * 0.24))
            H.patch('glow' if k == 1 else 'dark', la, ha, e0 - 0.010, e0 + 0.010, 0.002, na=6, ne=1)
    name = 'av_gear_%d_%s' % (GEAR_SCARAB, sex)
    H.write(name)
    # the antennae: from the crown above each end of the brow, up and forward
    roots = [H.at(side * 0.30, e_bar(0) + 0.42, 0.004) for side in (-1, 1)]
    write_antennae(sex, H.C, roots)


ANTENNA_SPRING = (85, 2.2, 1.0, 40)   # (soft and lightly damped: they wobble, and keep wobbling a while)


def write_antennae(sex, C, roots):
    """av_gear_11a_<sex>: SCARAB's two antennae, a part of their own drawn and swung as hair is (.swing: two chains of
    two segments each, so each bends in the middle and its tip lags)"""
    dt = reader.load_mdl('av_top_0_' + sex)[0].dtype
    verts, idx, mats_of = [], [], []
    chains = []
    nv = 0
    for ci, (root, side) in enumerate(zip(roots, (-1, 1))):
        up, fwd, out = np.array((0, 1.0, 0)), np.array((0, 0, -1.0)), np.array((side * 1.0, 0, 0))
        mid = root + up * 0.052 + out * 0.018 + fwd * 0.006
        tip = mid + up * 0.040 + out * 0.012 + fwd * 0.030
        b0 = 1 + 2 * ci
        chains.append((ANTENNA_SPRING, [root, mid, tip]))
        # the stalk: a tube through root, mid, tip (rings along it; the mid ring shared by both segments' bones)
        path = [root + (mid - root) * t for t in np.linspace(0, 1, 7)] + [mid + (tip - mid) * t for t in np.linspace(0, 1, 7)[1:]]
        sides = 8
        ring_start = nv
        for k, p in enumerate(path):
            t = k / (len(path) - 1)
            d = (path[min(k + 1, len(path) - 1)] - path[max(k - 1, 0)])
            d /= np.linalg.norm(d)
            u = np.cross(d, (0, 0, 1.0)); u /= np.linalg.norm(u)
            w = np.cross(d, u)
            r = 0.0030 - 0.0016 * t
            for s in range(sides):
                ang = 2 * math.pi * s / sides
                n = u * math.cos(ang) + w * math.sin(ang)
                v = np.zeros(1, dt)
                v['p'], v['n'], v['c'] = p + n * r, n, 255
                share = np.clip((t - 0.40) / 0.20, 0, 1)   # (round the bend, both segments' bones)
                v['bi'][0, :2] = (b0, b0 + 1)
                bw1 = int(round(255 * share))
                v['bw'][0, :2] = (255 - bw1, bw1)
                verts.append(v)
                nv += 1
        rings = len(path)
        for k in range(rings - 1):
            for s in range(sides):
                a = ring_start + k * sides + s
                b = ring_start + k * sides + (s + 1) % sides
                c, d_ = a + sides, b + sides
                idx.append(('stalk', (a, c, b)))
                idx.append(('stalk', (b, c, d_)))
        # the bulb at the tip, glowing
        bulb_start = nv
        nu, nvv = 12, 8
        for j in range(nvv + 1):
            ph = math.pi * j / nvv
            for i in range(nu):
                th = 2 * math.pi * i / nu
                n = np.array((math.sin(ph) * math.cos(th), math.cos(ph), math.sin(ph) * math.sin(th)))
                v = np.zeros(1, dt)
                v['p'], v['n'], v['c'] = tip + n * 0.0068, n, 255
                v['bi'][0, 0], v['bw'][0, 0] = b0 + 1, 255
                verts.append(v)
                nv += 1
        for j in range(nvv):
            for i in range(nu):
                a = bulb_start + j * nu + i
                b = bulb_start + j * nu + (i + 1) % nu
                idx.append(('bulb', (a, a + nu, b)))
                idx.append(('bulb', (b, a + nu, b + nu)))
    V = np.concatenate(verts)
    order = sorted({k for k, _ in idx})
    I, secs = [], []
    n = 0
    for mi, k in enumerate(order):
        tri = np.array([t for kk, t in idx if kk == k], dtype='<u4').reshape(-1)
        secs.append((n, len(tri), mi))
        I.append(tri)
        n += len(tri)
    I = np.concatenate(I)
    mats = {'stalk': MATS['plate'], 'bulb': MATS['glow']}
    out = [b'SMDL' + struct.pack('<5I', 3, len(V), len(I), len(secs), len(order)), V.tobytes(), I.tobytes()]
    out += [struct.pack('<3I', *s) for s in secs]
    for k in order:
        m = mats[k]
        out.append(struct.pack('<I4f4f2I', m['shader'], *m['tint'], *m['em'], 0, m['flags'])
                   + b''.ljust(64, b'\0') + b''.ljust(64, b'\0'))
    name = 'av_gear_%da_%s' % (GEAR_SCARAB, sex)
    how = write_model(os.path.join(ASSETS, name + '.mdl'), b''.join(out))
    write_rig_text(os.path.join(ASSETS, name), C, chains)
    print('  %-16s %6d tris  %s  (and its .swing)' % (name, len(I) // 3, how))


def main():
    for sex in 'mf':
        build_suit(sex)
        build_sentinel_suit(sex)
        build_scarab_head(sex)


if __name__ == '__main__':
    main()
