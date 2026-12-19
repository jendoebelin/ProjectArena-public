"""The HOPLITE set (ProjectArena-public pull request #32, astrobleem; contrib/outfit/hoplite-cuirass and
contrib/headgear/hoplite-helm) as game models, under the numbers free after 0.3.28 (the pull request asked for SUIT 21,
22 and HEADGEAR 11, which 0.3.28's SCARAB and SENTINEL took first). The owner's notes (2026-11-30, in the headset):
"the cape doesn't sway enough, really make it flowy. The skirt of the outfit should go in the lower body items separate
of the suit. The tail on the helmet clips into the body and the items on the Mohawk of the helmet don't move."

  av_top_23_m/f     SUIT 23 HOPLITE CUIRASS: hoplite_cuirass_<b>.glb without its strips (they're LOWER BODY 7), its
                    lower edge flared out over the strips' top (refit_hem: no slit at the waist), its shell rigid on
                    the torso over a lining under the armholes (armour_weights: no stretch under the arms)
  av_top_24_m/f     SUIT 24 HOPLITE CLOAK: hoplite_cloak_<b>.glb without its strips; its cloak sways (.swish, kind 4,
                    the most a point moves raised from 14 to CAPE_REACH cm: the game's sway style 4 is loose and slow)
  av_bottom_7_m/f   LOWER BODY 7 HOPLITE PTERUGES: the cuirass's two layers of leather strips and their gilt studs (they
                    sway: .swish, kind 3), over the KILT's own hips, thighs and hem ring (av_bottom_6: what any skirt
                    has under it); snug at the belt, out over the hips (refit_strips: tapered, not a barrel), its top
                    edge in to the waist round the back (hug_belt)
  av_gear_12_m/f    HEADGEAR 12 HOPLITE HELM: hoplite_helm_<b>.glb without its horsehair, and its .tuck (the hair kept
                    inside it, round the head centre of the game's own helmets, av_gear_1)
  av_gear_12a_m/f   the helm's horsehair, a part of its own drawn and swung as hair is (.swing): the brush on the crest
                    in three sections (front, top, back), each bending from its root; the tassel at the nape shortened
                    to TASSEL_KEEP of its length and hanging (it follows the head's turn but not its tilt, so it no
                    longer swings into the back when you look up), two segments

  the plate front (astrobleem's "Hoplite-Quest-031", 2026-12-14; 0.3.32): on both suits a steel bell over the chest
                    and stomach with two lames, leather shoulder straps with gilt disc clasps and keepers
                    (tools/hoplite_plates.cpp), the muscled front it covers left out; the shell antique steel, the
                    leather saddle brown, the gilt a little warmer; the upper arm's skin pulled back where it ends under
                    the sleeve. The strips: lit across their width, their leather and studs his colours, clear of the
                    lining at full swing, and far away both rings in step (plate_front, strips_finish, strips_far). Their
                    .lod files are made here, the plates' far rows with them (make_lods.bat keeps them)

    python -I tools/import_hoplite.py        (tools/make_lods.bat once before: it builds the two tools used here)
"""
import math
import os
import shutil
import struct
import subprocess
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import import_glb as IG  # noqa: E402
from glb import read_glb  # noqa: E402
from build_open_assets import write_tuck, write_rig_text  # noqa: E402

ASSETS = os.path.join(ROOT, 'app', 'assets_open')
TMP = os.path.join(ROOT, 'build', 'import_hoplite')
OUTFIT = os.path.join(ROOT, 'contrib', 'outfit', 'hoplite-cuirass')
HELM = os.path.join(ROOT, 'contrib', 'headgear', 'hoplite-helm')
SUIT_CUIRASS, SUIT_CLOAK, LOWER_SKIRT, GEAR_HELM = 23, 24, 7, 12
STRIPS = ('av_dark', 'av_leather')   # (the strips' two layers; their studs are the small gilt pieces below the waist)
CAPE_REACH = 0.30
KILT_UNDER = (0, 1, 19)   # av_bottom_6's sections: the hips under the skirt, the thighs, the hem ring
TASSEL_KEEP = 0.62
PLUME_SPRING = (95, 3.5, 1.0, 30)    # the brush: springy, upright on the head, a bounce behind a move
TASSEL_SPRING = (110, 6, 0.30, 70)   # the tassel: hangs (a ponytail's)


# ---------------------------------------------------------------- models as arrays
def read_mdl(path):
    b = open(path, 'rb').read()
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    st = 52 if ver >= 3 else 44
    V = np.frombuffer(b[24:24 + nv * st], np.uint8).reshape(nv, st).copy()
    I = np.frombuffer(b[24 + nv * st:24 + nv * st + ni * 4], '<u4').copy()
    o = 24 + nv * st + ni * 4
    secs = [struct.unpack_from('<3I', b, o + 12 * s) for s in range(ns)]
    o += 12 * ns
    mats = [b[o + 172 * k:o + 172 * (k + 1)] for k in range(nm)]
    return {'ver': ver, 'V': V, 'I': I, 'secs': secs, 'mats': mats}


def channel(mat):
    return (struct.unpack_from('<I', mat, 40)[0] >> 8) & 0xff


def pick(m, keep):
    """The sections keep(k, sec, mat) says, with only the vertices they use: (V, [(tris, mat)])"""
    parts = [(m['I'][s0:s0 + c], m['mats'][mi]) for k, (s0, c, mi) in enumerate(m['secs']) if keep(k, m['mats'][mi])]
    used = np.unique(np.concatenate([t for t, _ in parts]))
    remap = np.full(len(m['V']), -1, np.int64)
    remap[used] = np.arange(len(used))
    return m['V'][used], [(remap[t].astype('<u4'), mat) for t, mat in parts]


def write(path, ver, pieces):
    """pieces: [(V, [(tris, mat)])], every V the same layout"""
    Vs, I, secs, mats, nv, ni = [], [], [], [], 0, 0
    for V, parts in pieces:
        for tris, mat in parts:
            I.append(tris + nv)
            secs.append((ni, len(tris), len(mats)))
            mats.append(mat)
            ni += len(tris)
        Vs.append(V)
        nv += len(V)
    V = np.concatenate(Vs)
    with open(path, 'wb') as f:
        f.write(b'SMDL' + struct.pack('<5I', ver, len(V), ni, len(secs), len(mats)))
        f.write(V.tobytes())
        f.write(np.concatenate(I).astype('<u4').tobytes())
        for s in secs:
            f.write(struct.pack('<3I', *s))
        for mat in mats:
            f.write(mat)
    print('  %-18s %6d vertices %6d triangles' % (os.path.basename(path)[:-4], len(V), ni // 3))


# ---------------------------------------------------------------- the .glb's pieces
def islands(P, T):
    key = np.unique(np.round(P, 5), axis=0, return_inverse=True)[1].ravel()
    par = list(range(key.max() + 1))

    def find(x):
        while par[x] != x:
            par[x] = par[par[x]]
            x = par[x]
        return x
    for t in key[T]:
        for a, b in ((t[0], t[1]), (t[1], t[2])):
            ra, rb = find(a), find(b)
            if ra != rb:
                par[ra] = rb
    return np.array([find(k) for k in key])


def sub_prim(p, tri_keep):
    T = p['idx'].reshape(-1, 3)[tri_keep]
    used = np.unique(T)
    remap = np.full(len(p['pos']), -1, np.int64)
    remap[used] = np.arange(len(used))
    q = dict(p)
    for k in ('pos', 'nrm', 'uv0', 'uv1', 'joints', 'weights'):
        if q.get(k) is not None:
            q[k] = p[k][used]
    q['idx'] = remap[T].reshape(-1).astype(np.uint32)
    return q


def split_strips(prims):
    """(the suit's pieces, the strips' pieces): the strips' layers whole, and each stud (a five-point gilt piece
    below the waist) off the gilt"""
    suit, strips = [], []
    for p in prims:
        m = p['material'].split('.')[0]
        if m in STRIPS:
            strips.append(p)
        elif m == 'av_secondary':
            T = p['idx'].reshape(-1, 3)
            lab = islands(p['pos'], T)
            stud = np.zeros(len(p['pos']), bool)
            for g in np.unique(lab):
                vs = np.where(lab == g)[0]
                if len(vs) <= 6 and p['pos'][vs, 1].mean() < -0.428:   # (the feminine's top row sits higher)
                    stud[vs] = True
            ts = stud[T].all(1)
            strips.append(sub_prim(p, ts))
            suit.append(sub_prim(p, ~ts))
        else:
            suit.append(p)
    return suit, strips


def convert(j, prims, model, out_dir=ASSETS):
    IG.read_glb = lambda path: (j, prims)
    if not IG.convert(model + '.glb', model, out_dir):
        raise SystemExit('import_glb: ' + model)


# ---------------------------------------------------------------- the horsehair
def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def build_horsehair(sex, C):
    """av_gear_12_<sex> without the horsehair, and the horsehair as av_gear_12a_<sex> with its .swing"""
    path = os.path.join(ASSETS, 'av_gear_%d_%s.mdl' % (GEAR_HELM, sex))
    m = read_mdl(path)
    assert m['ver'] == 2
    hair = lambda k, mat: channel(mat) == 1   # (av_cloth: the helm's only piece in the MAIN COLOR)
    Vh, parts_h = pick(m, hair)
    Vr, parts_r = pick(m, lambda k, mat: not hair(k, mat))
    assert len(parts_h) == 1, 'the horsehair is one section'
    write(path, 2, [(Vr, parts_r)])
    tris, mat = parts_h[0]
    P = Vh[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N = Vh[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    lab = islands(P, tris.reshape(-1, 3).astype(np.int64))
    tassel = np.zeros(len(P), bool)
    for g in np.unique(lab):
        vs = np.where(lab == g)[0]
        if P[vs, 1].mean() < C[1] - 0.06:   # (the brush is on top; the tassel hangs at the nape)
            tassel[vs] = True
    assert tassel.any() and (~tassel).any()
    bi = np.zeros((len(P), 4), np.uint8)
    bw = np.zeros((len(P), 4), np.float64)
    # the brush: its angle round the head over the crest (front -, back +) and how far up its strands each point is
    d = P - C
    th = np.arctan2(d[:, 2], d[:, 1])
    r = np.hypot(d[:, 1], d[:, 2])
    B = ~tassel
    lo, hi = np.quantile(th[B], 0.02), np.quantile(th[B], 0.98)
    bins = np.linspace(lo - 1e-6, hi + 1e-6, 25)
    rmin, rmax = np.zeros(24), np.zeros(24)
    k = np.clip(np.digitize(th, bins) - 1, 0, 23)
    for b in range(24):
        s = B & (k == b)
        rmin[b], rmax[b] = (r[s].min(), r[s].max()) if s.any() else (np.nan, np.nan)
    ok = np.isfinite(rmin)
    mids = 0.5 * (bins[:-1] + bins[1:])
    rmin = np.interp(mids, mids[ok], rmin[ok])
    rmax = np.interp(mids, mids[ok], rmax[ok])
    r0 = np.interp(th, mids, rmin)
    r1 = np.interp(th, mids, rmax)
    v = np.clip((r - r0) / np.maximum(r1 - r0, 1e-4), 0, 1) ** 1.2
    secs_th = [lo + (hi - lo) * f for f in (1 / 6, 1 / 2, 5 / 6)]
    chains = []
    for c, a in enumerate(secs_th):
        dirn = np.array((0.0, math.cos(a), math.sin(a)))
        chains.append((PLUME_SPRING, [C + dirn * np.interp(a, mids, rmin), C + dirn * np.interp(a, mids, rmax)]))
    t = np.interp(th, secs_th, [0, 1, 2])   # (between which two sections, and how far)
    a_i = np.clip(np.floor(t), 0, 1).astype(int)
    f = t - a_i
    bi[B, 0], bw[B, 0] = 0, 1 - v[B]
    bi[B, 1], bw[B, 1] = 1 + a_i[B], v[B] * (1 - f[B])
    bi[B, 2], bw[B, 2] = 2 + a_i[B], v[B] * f[B]
    # the tassel: shortened along its length from its root, then two segments
    T_ = np.where(tassel)[0]
    cen = P[T_].mean(0)
    ax = np.linalg.svd(P[T_] - cen)[2][0]
    if ax[1] > 0:
        ax = -ax   # (root to tip: down)
    s = (P[T_] - cen) @ ax
    root = cen + ax * s.min()
    along = s - s.min()
    L = along.max()
    P[T_] -= np.outer(along * (1 - TASSEL_KEEP), ax)
    L *= TASSEL_KEEP
    u = along * TASSEL_KEEP / L
    chains.append((TASSEL_SPRING, [root, root + ax * L * 0.5, root + ax * L]))
    share = smooth(0.40, 0.60, u)
    bi[T_, 0], bw[T_, 0] = 4, 1 - share
    bi[T_, 1], bw[T_, 1] = 5, share
    q = np.round(bw * 255).astype(np.int64)
    q[:, 0] += 255 - q.sum(1)
    dt = np.dtype([('p', '<f4', 3), ('n', '<f4', 3), ('u0', '<f4', 2), ('u1', '<f4', 2), ('c', 'u1', 4),
                   ('bi', 'u1', 4), ('bw', 'u1', 4)])
    V = np.zeros(len(P), dt)
    V['p'], V['n'] = P, N
    raw2 = Vh.view(np.uint8).reshape(len(P), 44)
    V['u0'] = raw2[:, 24:32].copy().view('<f4').reshape(-1, 2)
    V['u1'] = raw2[:, 32:40].copy().view('<f4').reshape(-1, 2)
    V['c'] = raw2[:, 40:44]
    V['bi'], V['bw'] = bi, q.astype(np.uint8)
    name = 'av_gear_%da_%s' % (GEAR_HELM, sex)
    write(os.path.join(ASSETS, name + '.mdl'), 3, [(V.view(np.uint8).reshape(len(P), 52), [(tris, mat)])])
    write_rig_text(os.path.join(ASSETS, name), C, chains)
    print('  %s: the brush %d points in 3 sections, the tassel %d points (%.1f cm, was %.1f)' % (
        name, int(B.sum()), len(T_), L * 100, L / TASSEL_KEEP * 100))


def swish_with_reach(src, dst, reach=None):
    b = bytearray(open(src, 'rb').read())
    if reach is not None:
        struct.pack_into('<f', b, 24, reach)   # (header: SWSH, kind, waist y, hem y, centre x z, the most a point moves)
    open(dst, 'wb').write(bytes(b))


# ---------------------------------------------------------------- the armour on the torso (the owner, 2026-11-30)
# "The hoplite costumes cause the avatars arms to do a weird stretch under their underarms". The pull request's weights
# had the cuirass's bronze shell round its armholes (up to all of a point's weight), the gilt rim along them and the
# tunic's bits under the arms on the arm bones: an arm raised lifted the shell's armhole with it, 1 to 3 cm off the
# body, and its triangles stretched up into the armpit in long spikes. Two fixes that bent the armour and its sleeves
# with the body's own weights left spikes, a hole into the armour, then a stiff flap under the raised arm (the owner's
# screenshots, 2026-11-30, in a country's colours: "the messed up parts of the arms, especially from the back view or
# with the country flags on"). So the armour is armour:
#   the shell and everything on it (its rims, the glow line, the studs, the straps over the shoulders) and the tunic's
#     own bits under it: rigid on the torso and the collarbones, as made, none of the arms (their share to the torso).
#     A piece belongs to the shell or to a flap by which of them it lies nearest
#   the arms' covering (cut from the tunic's cloth; pieces ARM_PIECE or more on the arm bones), the shoulder flaps
#     (FOLLOW_ARM or more) and their trims: wholly on the arm, its upper arm and forearm as made, the torso's, neck's and
#     collarbones' share to the upper arm (the sleeve's top end in the armhole, partly on the torso, stretched into
#     spikes; a flap partly on the collarbone lagged behind its sleeve, whose ragged top then showed above it). The
#     sleeves less what lies inside the armour at rest (a ray out along its normal meets the shell within
#     SLEEVE_HIDDEN): on the arm it swung into the chest and out through the shell
#   under them a lining (lining()): GRID RUNNER's top round each shoulder joint (within LINER_R: the shoulder, the
#     armpit, the side under it, the top of the arm; not within LINER_NECK of the middle, where it showed in the
#     neckline), its own triangles and weights in the tunic's cloth, LINER_IN
#     under its surface so everything the suit draws covers it (its edges never show); where the rigid shell and the
#     sleeve part as an arm rises, the lining shows between them, stretching as a plain suit's armpit does. And
#     then at least LINER_UNDER under the suit's own surfaces near it (settle_lining): at LINER_IN alone it came out
#     through the arms' skin and the sleeves' hems in orange steps, and through the shell's armhole as a torn flap
#     under a raised arm (the owner's screenshot in the builder, 2026-12-03: "one outfit's mesh under the arms").
#     Left off the arm instead, the sleeve opened a hole with the arm across the head; without it at all the armpit
#     opened into a hole with the arm overhead. Where the rigid armour covers it, rigid as that is (lining_follows):
#     on GRID RUNNER's blend round the shoulder it rose out through the shell's armhole with the arm
#   the cloak: its own (it sways)
FOLLOW_ARM, ARM_PIECE = 0.55, 0.9
ARM_BONES = [3, 4, 5, 6]   # (avatar.h BONE_UPPER_L .. BONE_FORE_R; 0 the torso)
NOT_ARM = [0, 1, 2, 7, 8]  # (the torso, neck, head and collarbones)
UPPER = (3, 4)             # (the upper arms: BONE_UPPER_L at -x, BONE_UPPER_R at +x)
SHOULDER = {'m': (0.21201, -0.065, 0.024), 'f': (0.1516, -0.0668, 0.0137)}   # (app/src/avatar_bodies.inc kBodyBind)
LINER_R, LINER_IN, LINER_NECK = 0.24, 0.003, 0.09
LINER_UNDER, LINER_NEAR, LINER_DEEP, LINER_EASE = 0.006, 0.03, 0.015, 2   # (settle_lining)
LINER_COVER, LINER_FIRM, LINER_SMOOTH = 0.04, 0.9, 40   # (lining_follows)
LINER_GLOSS = -4 / 3   # (the lining's material: matte, and past -1 no team rim light either: render.cpp)
# The sleeves and the cloth under the arms from the body's own surface (the owner, 2026-12-03, in the builder: the
# lining between the rigid shell and the sleeve stretched into a long sheet under a raised arm, "why are other outfits
# not experiencing this?"): the other outfits are one surface that bends as the body does there. So the cuirass's own
# sleeves (the tunic's cloth on its arms) go, and in their place GRID RUNNER's top round each shoulder, out to
# SLEEVE_PAD past where they reached, cut exactly there (a smooth hem), SLEEVE_OUT out from its own surface, on its own
# weights, in the sleeves' colour; under the rigid armour pushed under it (settle_lining). One piece from the arm into
# the side: under a raised arm it stretches as the other outfits' cloth does
SLEEVE_ON, SLEEVE_PAD, SLEEVE_OUT = True, 0.01, 0.003
# The shoulder guards (the flaps) then on the body's own weights too, each point the BODY_NEAR nearest of GRID RUNNER's
# top's by distance: wholly on the arm, their lower corners swung into the side as it rose and stood out of the cloth
# under it in jagged bronze points (her screenshot in the builder from behind, 19:50); now they move as the sleeve
# under them does
FLAPS_FOLLOW, BODY_NEAR = True, 4
# And the shell's own points round the bottom of each armhole, pressed against the arm at rest (within TIP_NEAR of
# GRID RUNNER's arm, more than TIP_BELOW under the shoulder joint): hidden by the arm there, they stood out of the cloth
# as jagged bronze points once it rose (her screenshot, 19:50: "the back jagged pieces that need to be smoothed in").
# Their triangles go; the cloth under them shows there, as a tunic does at an armhole
TIP_NEAR, TIP_BELOW = 0.025, 0.03
# And the shell's orange edging round each armhole, rigid on the torso: under a raised arm the sleeve's cloth rose over
# the shell's edge and the edging stood on it in loose orange lines (the owner's screenshots, 2026-12-03 20:31, front
# and back). Its triangles within TRIM_ARM of GRID RUNNER's arm (up to 5 cm over the shoulder joint) go; the shoulder
# guards keep theirs
TRIM_ARM = 0.04


def body_weights(sex, Q):
    """the body's own weights at points Q: GRID RUNNER's top's BODY_NEAR nearest points', by inverse distance"""
    from scipy.spatial import cKDTree
    g = read_mdl(os.path.join(ASSETS, 'av_top_0_%s.mdl' % sex))
    Pg = g['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    d, k = cKDTree(Pg).query(Q, BODY_NEAR)
    iw = 1.0 / np.maximum(d, 1e-4)
    return (dense_weights(g['V'])[k] * iw[:, :, None]).sum(1) / iw.sum(1, keepdims=True)
SLEEVE_HIDDEN = 0.06   # (a sleeve's point is inside the armour when a ray out along its normal meets the shell this near)


def rays_hit(O, D, P, T, reach):
    """for each ray (origin O, unit direction D): does it cross a triangle of T (over P) within reach ahead?"""
    A, B, C = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    e1, e2 = (B - A)[None], (C - A)[None]
    out = np.zeros(len(O), bool)
    for s in range(0, len(O), 128):
        o, d = O[s:s + 128][:, None], D[s:s + 128][:, None]
        pv = np.cross(d, e2)
        det = (e1 * pv).sum(2)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        tv = o - A[None]
        u = (tv * pv).sum(2) * inv
        qv = np.cross(tv, e1)
        v = (d * qv).sum(2) * inv
        t = (e2 * qv).sum(2) * inv
        out[s:s + 128] = (ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 1e-4) & (t < reach)).any(1)
    return out


def rays_first(O, D, P, T, reach):
    """for each ray (origin O, unit direction D): the first triangle of T (over P) it crosses within reach (-1: none),
    and where"""
    A, B, C = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    e1, e2 = (B - A)[None], (C - A)[None]
    first, at = np.full(len(O), -1, np.int64), np.zeros((len(O), 3))
    for s in range(0, len(O), 64):
        o, d = O[s:s + 64][:, None], D[s:s + 64][:, None]
        pv = np.cross(d, e2)
        det = (e1 * pv).sum(2)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        tv = o - A[None]
        u = (tv * pv).sum(2) * inv
        qv = np.cross(tv, e1)
        v = (d * qv).sum(2) * inv
        t = (e2 * qv).sum(2) * inv
        t = np.where(ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 1e-4) & (t < reach), t, np.inf)
        k = t.argmin(1)
        tk = t[np.arange(len(k)), k]
        first[s:s + 64] = np.where(np.isfinite(tk), k, -1)
        at[s:s + 64] = O[s:s + 64] + D[s:s + 64] * np.where(np.isfinite(tk), tk, 0)[:, None]
    return first, at


def clip_by_field(Vg, T, f):
    """the triangles T over the vertices Vg where f < 0, those crossing f = 0 cut along it: new vertices on the cut
    edges (position, normal, texture coordinates and weights in proportion), so the edge follows the line itself"""
    F = Vg[:, :40].copy().view('<f4').reshape(len(Vg), 10).astype(np.float64)
    W = dense_weights(Vg)
    newF, newW, new40, cache = [], [], [], {}
    def cut(a, b):
        key = (min(a, b), max(a, b))
        if key not in cache:
            t = f[a] / (f[a] - f[b])
            newF.append(F[a] + (F[b] - F[a]) * t)
            newW.append(W[a] + (W[b] - W[a]) * t)
            new40.append(Vg[a if f[a] < 0 else b, 40:44])
            cache[key] = len(Vg) + len(newF) - 1
        return cache[key]
    out = []
    for tri in T:
        ins = f[tri] < 0
        k = int(ins.sum())
        if k == 3: out.append(tri); continue
        if k == 0: continue
        r = int(np.nonzero(ins if k == 1 else ~ins)[0][0])
        a, b, c = tri[r], tri[(r + 1) % 3], tri[(r + 2) % 3]   # (a the odd one, the winding kept)
        ab, ac = cut(a, b), cut(a, c)
        if k == 1: out.append([a, ab, ac])
        else: out += [[ab, b, c], [ab, c, ac]]
    if newF:
        V2 = np.zeros((len(newF), Vg.shape[1]), np.uint8)
        V2[:, :40] = np.array(newF).astype('<f4').view(np.uint8).reshape(-1, 40)
        V2[:, 40:44] = np.array(new40)
        pack_weights(V2, np.array(newW))
        Vg = np.vstack([Vg, V2])
    return Vg, np.array(out, np.int64).reshape(-1, 3)


def lining(sex, reach=None, inset=None):
    """the lining's vertices and triangles: GRID RUNNER's top round the shoulders and under the arms, LINER_IN under
    its own surface (so under everything the suit draws: the shell, the sleeves, the skin)"""
    g = read_mdl(os.path.join(ASSETS, 'av_top_0_%s.mdl' % sex))
    Vg = g['V']
    Pg = Vg[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    Ng = Vg[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    Ng /= np.maximum(np.linalg.norm(Ng, axis=1, keepdims=True), 1e-9)
    bi, bw = Vg[:, 44:48].astype(np.int64), Vg[:, 48:52].astype(np.float64) / 255.0
    arm = (bw * np.isin(bi, ARM_BONES)).sum(1)
    T = g['I'].reshape(-1, 3).astype(np.int64)
    cen = Pg[T].mean(1)
    sh = np.array(SHOULDER[sex])
    dsh = np.minimum(np.linalg.norm(cen - sh, axis=1), np.linalg.norm(cen - sh * (-1, 1, 1), axis=1))
    keep = (dsh < (reach or LINER_R)) & (np.abs(cen[:, 0]) > LINER_NECK)   # (not across the neckline: it showed in the V)
    if reach:   # (the sleeve: cut exactly where it ends, through the triangles, so its hem is a smooth line)
        dv = np.minimum(np.linalg.norm(Pg - sh, axis=1), np.linalg.norm(Pg - sh * (-1, 1, 1), axis=1))
        Vg, T = clip_by_field(Vg, T[np.abs(cen[:, 0]) > LINER_NECK], dv - reach)
        Pg = Vg[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
        Ng = Vg[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
        Ng /= np.maximum(np.linalg.norm(Ng, axis=1, keepdims=True), 1e-9)
        keep = np.ones(len(T), bool)
    used = np.unique(T[keep])
    remap = np.full(len(Pg), -1, np.int64)
    remap[used] = np.arange(len(used))
    V = Vg[used].copy()
    V[:, :12] = (Pg[used] - Ng[used] * (LINER_IN if inset is None else inset)).astype('<f4').view(np.uint8).reshape(-1, 12)
    V[:, 32:40] = 0   # (UV1: no sway)
    return V, remap[T[keep]].reshape(-1).astype('<u4')


def closest_on_tris(Q, A, B, C):
    """the closest point to each Q on its triangle A B C (rows; Ericson's regions)"""
    ab, ac, aq = B - A, C - A, Q - A
    d1, d2 = (ab * aq).sum(1), (ac * aq).sum(1)
    bq = Q - B
    d3, d4 = (ab * bq).sum(1), (ac * bq).sum(1)
    cq = Q - C
    d5, d6 = (ab * cq).sum(1), (ac * cq).sum(1)
    va, vb, vc = d3 * d6 - d5 * d4, d5 * d2 - d1 * d6, d1 * d4 - d3 * d2
    den = va + vb + vc
    den = np.where(np.abs(den) < 1e-30, 1e-30, den)
    R = A + ab * (vb / den)[:, None] + ac * (vc / den)[:, None]
    safe = lambda x: np.where(np.abs(x) < 1e-30, 1e-30, x)
    m = (vc <= 0) & (d1 >= 0) & (d3 <= 0)
    R[m] = (A + ab * (d1 / safe(d1 - d3))[:, None])[m]
    m = (vb <= 0) & (d2 >= 0) & (d6 <= 0)
    R[m] = (A + ac * (d2 / safe(d2 - d6))[:, None])[m]
    m = (va <= 0) & (d4 - d3 >= 0) & (d5 - d6 >= 0)
    R[m] = (B + (C - B) * ((d4 - d3) / safe(d4 - d3 + d5 - d6))[:, None])[m]
    R[(d1 <= 0) & (d2 <= 0)] = A[(d1 <= 0) & (d2 <= 0)]
    R[(d3 >= 0) & (d4 <= d3)] = B[(d3 >= 0) & (d4 <= d3)]
    R[(d6 >= 0) & (d5 <= d6)] = C[(d6 >= 0) & (d5 <= d6)]
    return R


def signed_depth(Q, P, T, k=24):
    """each Q's distance to the surface T (over P), + outside it (along the nearest triangle's normal), - under it"""
    from scipy.spatial import cKDTree
    A, B, C = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    fn = np.cross(B - A, C - A)
    fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-30)
    _, near = cKDTree((A + B + C) / 3).query(Q, k=min(k, len(T)))
    best, sign = np.full(len(Q), np.inf), np.ones(len(Q))
    for j in range(near.shape[1]):
        t = near[:, j]
        dv = Q - closest_on_tris(Q, A[t], B[t], C[t])
        d = np.linalg.norm(dv, axis=1)
        b = d < best
        best[b] = d[b]
        sign[b] = np.where((dv * fn[t]).sum(1) < 0, -1.0, 1.0)[b]
    return best * sign


def settle_lining(Vl, Il, P, T):
    """the lining's points at least LINER_UNDER under the top's own surfaces (T over P) near them, at rest: GRID
    RUNNER's arm is thicker than the cuirass's bare arm, and its shoulders sit where the shell's armholes and the sleeves
    do, so LINER_IN under its own surface was at the skin (the arm's points half a millimetre under it, some 2 mm out)
    and a few millimetres out of the shell and the sleeves' hems: orange steps on the arms and a torn flap under a raised
    arm (the owner's screenshots, 2026-12-03). Each point pushed in along its normal by what it needs (at most
    LINER_DEEP), the push eased across the lining's edges so it stays one smooth surface"""
    Q = Vl[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N = Vl[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    sd = signed_depth(Q, P, T)
    push = np.where((sd > -LINER_UNDER) & (sd < LINER_NEAR), np.minimum(sd + LINER_UNDER, LINER_DEEP), 0.0)
    E = Il.reshape(-1, 3).astype(np.int64)
    E = np.vstack([E[:, [0, 1]], E[:, [1, 2]], E[:, [2, 0]]])
    E = np.vstack([E, E[:, ::-1]])
    deg = np.maximum(np.bincount(E[:, 0], minlength=len(Q)), 1)
    for _ in range(LINER_EASE):
        push = np.maximum(push, np.bincount(E[:, 0], push[E[:, 1]], minlength=len(Q)) / deg)
    Q -= N * push[:, None]
    Vl = Vl.copy()
    Vl[:, :12] = Q.astype('<f4').view(np.uint8).reshape(-1, 12)
    return Vl, int((push > 0).sum()), float(push.max())


def dense_weights(V):
    """each vertex's weight on each of the 9 bones"""
    W = np.zeros((len(V), 9))
    for k in range(4):
        np.add.at(W, (np.arange(len(V)), V[:, 44 + k].astype(np.int64)), V[:, 48 + k] / 255.0)
    return W


def pack_weights(V, W):
    """W (per vertex, 9 bones) into V's four bones and weights"""
    order = np.argsort(-W, axis=1)[:, :4]
    w = np.take_along_axis(W, order, 1)
    w /= np.maximum(w.sum(1, keepdims=True), 1e-9)
    w8 = np.clip(np.round(w * 255), 0, 255)
    w8[:, 0] += 255 - w8.sum(1)
    V[:, 44:48] = order.astype(np.uint8)
    V[:, 48:52] = w8.astype(np.uint8)


def lining_follows(Vl, Il, V, P, T, rigid):
    """the lining's points under the rigid armour at rest (the first of the top's triangles T over P out along a
    point's normal within LINER_COVER, its corner nearest one of the rigid points) rigid on the torso as it is. GRID
    RUNNER's blend of torso and arm round the shoulder carried the lining out through the shell's armhole as an arm
    rose: the shell's edge through it in spikes (the owner's screenshot in the builder, 2026-12-03). The points on the
    arm (LINER_FIRM or more of GRID RUNNER's weight on it) keep GRID RUNNER's own; those between, under the sleeve and
    in the armpit, are eased from one to the other across the lining (LINER_SMOOTH rounds, each point its neighbours'
    mean): taken straight from the cover or kept as GRID RUNNER's, the step between moved and still was one row of
    triangles, stretched in streaks under a raised arm (her screenshots, 16:27: "it was awful")"""
    Q = Vl[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N = Vl[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    k, at = rays_first(Q, N, P, T, LINER_COVER)
    hit = np.nonzero(k >= 0)[0]
    corners = T[k[hit]]
    src = corners[np.arange(len(hit)), np.linalg.norm(P[corners] - at[hit][:, None], axis=2).argmin(1)]
    under = np.zeros(len(Q), bool)
    under[hit[rigid[src]]] = True
    W = dense_weights(Vl)
    W[hit[rigid[src]]] = dense_weights(V[src[rigid[src]]])
    firm = ~under & (W[:, ARM_BONES].sum(1) >= LINER_FIRM)
    free = ~under & ~firm
    E = Il.reshape(-1, 3).astype(np.int64)
    E = np.vstack([E[:, [0, 1]], E[:, [1, 2]], E[:, [2, 0]]])
    E = np.vstack([E, E[:, ::-1]])
    deg = np.maximum(np.bincount(E[:, 0], minlength=len(Q)), 1)[:, None]
    for _ in range(LINER_SMOOTH):
        mean = np.zeros_like(W)
        np.add.at(mean, E[:, 0], W[E[:, 1]])
        W[free] = (mean / deg)[free]
    Vl = Vl.copy()
    pack_weights(Vl, W)
    return Vl, int(under.sum()), int(free.sum())


def armour_weights(sex, suit):
    from scipy.spatial import cKDTree
    path = os.path.join(ASSETS, 'av_top_%d_%s.mdl' % (suit, sex))
    m = read_mdl(path)
    V = m['V']
    P = V[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    bi = V[:, 44:48].astype(np.int64)
    bw = V[:, 48:52].astype(np.float64) / 255.0
    n = len(P)
    W = np.zeros((n, 9))
    for k in range(4):
        np.add.at(W, (np.arange(n), bi[:, k]), bw[:, k])
    flags = np.zeros(n, np.int64)
    for s0, cnt, mi in m['secs']:
        flags[np.unique(m['I'][s0:s0 + cnt])] = struct.unpack_from('<I', m['mats'][mi], 40)[0]
    cloth = (flags & 64) != 0
    tunic = ((flags & 16) != 0) & (((flags >> 8) & 0xff) == 1)   # (PATTERN, the main colour: the tunic)
    T = m['I'].reshape(-1, 3).astype(np.int64)
    comp = islands(P, T)
    _, inv = np.unique(comp, return_inverse=True)
    count = np.bincount(inv)
    mean_arm = (np.bincount(inv, W[:, ARM_BONES].sum(1)) / count)[inv]
    mean_x = (np.bincount(inv, P[:, 0]) / count)[inv]
    arms = ~cloth & (mean_arm >= ARM_PIECE)        # (the arms' covering: cut from the tunic's cloth, on the arm bones)
    tunic &= ~arms
    flap = ~cloth & ~tunic & (mean_arm >= FOLLOW_ARM) & ~arms
    middle = ~cloth & ((flags & 1) != 0) & (np.abs(mean_x) < 0.05)   # (two-sided bronze across the chest's middle)
    shell = middle & (inv == np.bincount(inv[middle]).argmax())
    rest = ~cloth & ~arms & ~flap & ~shell & ~tunic
    anchor = np.nonzero(shell | flap)[0]
    near_flap = np.zeros(n, bool)
    for piece in np.unique(inv[rest]):   # (each piece by its point nearest either)
        s = inv[rest] == piece
        d, kk = cKDTree(P[anchor]).query(P[rest][s])
        near_flap[np.nonzero(rest)[0][s]] = flap[anchor[kk[np.argmin(d)]]]
    rigid = shell | tunic | (rest & ~near_flap)
    off = W[:, ARM_BONES] * rigid[:, None]
    W[:, ARM_BONES] -= off
    W[:, 0] += off.sum(1)
    # the sleeves, the flaps and the flaps' trims wholly on their arm (the torso's, the neck's and the collarbones'
    # share to the upper arm)
    upper = np.where((np.bincount(inv, P[:, 0]) / count)[inv] < 0, UPPER[0], UPPER[1])
    on_arm = arms | flap | (rest & near_flap)
    body = W[:, NOT_ARM].sum(1) * on_arm
    W[:, NOT_ARM] *= ~on_arm[:, None]
    W[np.arange(n), upper] += body
    if SLEEVE_ON and FLAPS_FOLLOW:   # (the shoulder guards and their trims bend as the cloth under them does)
        guard = flap | (rest & near_flap)
        W[guard] = body_weights(sex, P[guard])
    order = np.argsort(-W, axis=1)[:, :4]
    w = np.take_along_axis(W, order, 1)
    w /= np.maximum(w.sum(1, keepdims=True), 1e-9)
    w8 = np.clip(np.round(w * 255), 0, 255)
    w8[:, 0] += 255 - w8.sum(1)
    V[:, 44:48] = order.astype(np.uint8)
    V[:, 48:52] = w8.astype(np.uint8)
    flag_of = lambda mat: struct.unpack_from('<I', mat, 40)[0]
    # the lining in the tunic's colour as its sleeves have it (no pattern: the tunic's plain inside, at the sleeve's
    # brightness), matte with no rim light (gloss -4/3: no highlight, the arena's reflection as rough cloth's, the team's
    # rim light off): stretched edge-on to the eye under a raised arm, the rim light and the arena's reflection made it
    # a pale sheet in the team's colour (the owner's screenshots, 2026-12-03: "it was awful"); in the inside's darker
    # colour (tried) it was a dark patch with the sleeve's and the shell's ragged edges round it. Now the sleeve's cloth
    # goes on under the arm
    tint_of = lambda mat: struct.unpack_from('<f', mat, 4)[0]
    tunic_mat = bytearray(next(mat for mat in m['mats']
                               if channel(mat) == 1 and not flag_of(mat) & (16 | 64) and tint_of(mat) < 0.6))
    sleeve_mat = next(mat for mat in m['mats'] if channel(mat) == 1 and flag_of(mat) & 16)
    tunic_mat[4:16] = sleeve_mat[4:16]
    struct.pack_into('<f', tunic_mat, 32, LINER_GLOSS)
    tunic_mat = bytes(tunic_mat)
    if SLEEVE_ON:
        sh = np.array(SHOULDER[sex])
        dsh = np.minimum(np.linalg.norm(P - sh, axis=1), np.linalg.norm(P - sh * (-1, 1, 1), axis=1))
        sleeves = arms & (((flags >> 8) & 0xff) == 1)   # (the arms' cloth: the sleeves, welded to the skin and guards)
        from scipy.spatial import cKDTree
        g = read_mdl(os.path.join(ASSETS, 'av_top_0_%s.mdl' % sex))
        Pg = g['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
        on_arm_g = Pg[dense_weights(g['V'])[:, ARM_BONES].sum(1) > 0.8]
        dd, _ = cKDTree(on_arm_g).query(P)
        tips = shell & (dd < TIP_NEAR) & (P[:, 1] < SHOULDER[sex][1] - TIP_BELOW)
        # (the cloth out past the trimmed points too: short of them, the body's skin showed through where they were,
        # in ragged holes under a raised arm; the owner's screenshots, 20:16)
        reach = max(dsh[sleeves].max(), dsh[tips].max() if tips.any() else 0) + SLEEVE_PAD
        print('  the sleeves reach %.3f m from the shoulder (the sleeves %.3f, the trimmed points %.3f)' % (
            reach, dsh[sleeves].max(), dsh[tips].max() if tips.any() else 0))
        Vl, Il = lining(sex, reach, -SLEEVE_OUT)
        tm = bytearray(tunic_mat); tm[32:36] = sleeve_mat[32:36]; tunic_mat = bytes(tm)
    else:
        Vl, Il = lining(sex)
    # the sleeves' parts inside the armour at rest (up in the armhole, under the shell) taken out: on the arm, they
    # swung into the chest and out through the shell as it rose; the lining is there instead
    N = V[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
    vs = np.nonzero(arms)[0]
    hidden = np.zeros(n, bool)
    if SLEEVE_ON: hidden[sleeves] = True   # (the sleeves made from the body's own surface instead)
    if SLEEVE_ON:   # (and the tunic's cloth at the sides within the new sleeves' reach: rigid on the torso, the sleeve
        # over it on the body's weights, the two crossed through each other in orange strings and dark holes under a
        # raised arm; the owner's screenshots, 20:16)
        side = ~arms & np.isin(flags, np.unique(flags[sleeves])) & (dsh < reach)
        hidden[side] = True
        print('  %d points of the tunic at the sides under the sleeves' % side.sum())
    else: hidden[vs[rays_hit(P[vs], N[vs], P, T[shell[T].all(1)], SLEEVE_HIDDEN)]] = True
    cut = 0
    edging = max((c, i) for _, c, i in m['secs'] if flag_of(m['mats'][i]) == 0x200)[1]   # (the trim colour's edging)
    for k, (s0, cnt, mi) in enumerate(m['secs']):
        t = m['I'][s0:s0 + cnt].reshape(-1, 3)
        drop = hidden[t].all(1)
        if SLEEVE_ON and mi == edging:   # (the armholes' edging; not the shoulder guards')
            drop |= ((dd[t] < TRIM_ARM) & (P[t][:, :, 1] < SHOULDER[sex][1] + 0.05)
                     & ~(flap | (rest & near_flap))[t]).all(1)
        cut += int(drop.sum())
        m['I'][s0:s0 + cnt] = np.where(drop[:, None], t[:, :1], t).reshape(-1)   # (dropped: made empty, a point thrice)
    if SLEEVE_ON:   # (the trimmed points cut away along a smooth line, not whole triangles: a sawtooth edge was left,
        # orange strings of the cloth between its teeth; the owner's screenshots, 20:16)
        f = np.where(shell, np.minimum(TIP_NEAR - dd, SHOULDER[sex][1] - TIP_BELOW - P[:, 1]), -1.0)
        Vc, I2, secs2 = m['V'], [], []
        for s0, cnt, mi in m['secs']:
            t = m['I'][s0:s0 + cnt].reshape(-1, 3).astype(np.int64)
            t = t[~(t[:, :1] == t).all(1)]
            nv0 = len(Vc)
            Vc, t = clip_by_field(Vc, t, f)
            f = np.concatenate([f, np.full(len(Vc) - nv0, -1e-9)])
            secs2.append((sum(len(x) for x in I2) * 3, len(t) * 3, mi)); I2.append(t)
        added = len(Vc) - len(m['V'])
        rigid = np.concatenate([rigid, np.ones(added, bool)])
        m['V'] = Vc
        m['I'] = np.concatenate(I2).reshape(-1).astype(m['I'].dtype)
        m['secs'] = secs2
        P = Vc[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
        print('  the shell cut smoothly round the trimmed points (%d new points)' % added)
    Tk = m['I'].reshape(-1, 3).astype(np.int64)
    Tk = Tk[~(Tk[:, :1] == Tk).all(1)]
    if SLEEVE_ON:   # (pushed under the rigid armour only; GRID RUNNER's own weights throughout, as its suit bends)
        Vl, settled, deepest = settle_lining(Vl, Il, P, Tk[rigid[Tk].all(1)])
        covered = eased = 0
    else:
        Vl, settled, deepest = settle_lining(Vl, Il, P, Tk)
        Vl, covered, eased = lining_follows(Vl, Il, V, P, Tk, rigid)
    V2, parts = pick(m, lambda k, mat: True)
    parts = [(t.reshape(-1, 3)[~((t.reshape(-1, 3)[:, :1] == t.reshape(-1, 3)).all(1))].reshape(-1), mat) for t, mat in parts]
    write(path, 3, [(V2, parts), (Vl, [(Il, tunic_mat)])])
    print('  %s: the shell, what lies on it and the tunic rigid on the torso (%d points, %d of them off the arms); the '
          'sleeves and flaps wholly on the arms, the sleeves less %d triangles inside the armour; a lining under the '
          'armholes (%d triangles, %d of its points pushed further under, up to %.1f mm; of its %d points %d under the '
          'rigid armour rigid as it is, %d eased between it and the arm)' % (
              os.path.basename(path)[:-4], rigid.sum(), (off.sum(1) > 0.01).sum(), cut, len(Il) // 3, settled,
              deepest * 1000, len(Vl), covered, eased))


# ---------------------------------------------------------------- the fit (the owner, 2026-11-30, in the headset)
# "still need to adjust the fit on the skirt on the female. Its hooped a bit. And the cape sits on her butt weird".
# Both hang now as cloth and leather do: straight down from the widest point above them, never flaring out past it or
# curling in under it. Each point moves only outward from or inward to the hips' vertical axis (the .swish's centre),
# by an amount smooth over height and angle, so the layers, studs and folds keep their order and shape; the sway's room
# from the body (UV1.y) moves with it.
STRIP_GAP, STRIP_KEEP = 0.010, 0.10   # the strips' inner face 1 cm off the body's hang line; a tenth of the flare kept
STRIP_HANG = 0.15   # below the hips, the strips fall in toward the thighs (straps, not a hoop): 0.15 of the way to straight
# The belt (the owner, 2026-11-30, in the builder's mirror: "the hoplite skirt looks like you are wearing a barrel instead
# of tapered skirt"): the strips' top stood where it hung from the cuirass, 3 cm off the waist all round, and fell from
# there nearly straight. Now their top is snug at the waist, BELT_GAP off the body (outside the close suits' waists,
# under the loose tops' hems), and over the top BELT_DROP of their length they open out to the hang line above:
# narrow at the belt, out over the hips, then hanging
BELT_GAP, BELT_DROP = 0.008, 0.30
# The belt's own edge (the owner, 2026-11-30, the skirt's back at the waist from the side: "this area needs a little
# snugging up"): the strips' top row sits at the waist's narrowest, 1.2 cm higher than the hips' top row that set it
# (1.4 cm out from the waist there at the back, a shelf). hug_belt() brings that row in round the back, every layer at
# a place alike, to HUG_GAP outside the body at its own height (GRID RUNNER's top, a skin-tight suit), never out; the
# strips below it as they were (round the front and sides the row sat as it should)
HUG_GAP, HUG_ROW = 0.004, 0.006
CAPE_FROM = -0.10                     # the cloak hangs straight from its shoulder blades down (bind y, m)
CAPE_EDGE_FROM = -0.24                # its edges straight from below the armpits (above, round the shoulders as made)
NT, NY = 48, 28


def swish_centre(path):
    d = open(path, 'rb').read()
    return np.array(struct.unpack_from('<2f', d, 16), dtype=np.float64)


def cylinder(P, c):
    e = P[:, [0, 2]] - c
    return np.hypot(e[:, 0], e[:, 1]), np.arctan2(e[:, 0], -e[:, 1]) % (2 * math.pi), e


def bins(y, th, y0, y1):
    j = np.clip(((y0 - y) / (y0 - y1) * NY).astype(int), 0, NY - 1)   # (0 at the top)
    i = (th / (2 * math.pi) * NT).astype(int) % NT
    return j, i


def blur(D, ky=1, kt=2):
    out = D.copy()
    for _ in range(2):
        acc = np.zeros_like(out)
        n = 0
        for dy in range(-ky, ky + 1):
            for dt in range(-kt, kt + 1):
                sh = np.roll(out, dt, axis=1)
                sh = np.concatenate([sh[:1].repeat(max(0, -dy), 0), sh, sh[-1:].repeat(max(0, dy), 0)])[max(0, dy):max(0, dy) + NY] \
                    if dy else sh
                acc += sh
                n += 1
        out = acc / n
    return out


def sample(D, y, th, y0, y1):
    fy = np.clip((y0 - y) / (y0 - y1) * NY - 0.5, 0, NY - 1)
    ft = th / (2 * math.pi) * NT - 0.5
    j0 = np.floor(fy).astype(int)
    j1 = np.minimum(j0 + 1, NY - 1)
    i0 = np.floor(ft).astype(int) % NT
    i1 = (i0 + 1) % NT
    a, b = fy - j0, ft - np.floor(ft)
    return (D[j0, i0] * (1 - a) * (1 - b) + D[j0, i1] * (1 - a) * b + D[j1, i0] * a * (1 - b) + D[j1, i1] * a * b)


def hull_radius(pts2, th):
    """the radius of the 2D convex hull of pts2 (round the origin) along each angle th (0 = -z, toward +x)"""
    from scipy.spatial import ConvexHull
    h = pts2[ConvexHull(pts2).vertices]
    out = np.zeros(len(th))
    for k, t in enumerate(th):
        d = np.array((math.sin(t), -math.cos(t)))
        best = 0.0
        for a, b in zip(h, np.roll(h, -1, axis=0)):
            m = np.array(((d[0], a[0] - b[0]), (d[1], a[1] - b[1])))
            if abs(np.linalg.det(m)) < 1e-12:
                continue
            s, u = np.linalg.solve(m, a)
            if s > 0 and -1e-9 <= u <= 1 + 1e-9:
                best = max(best, s)
        out[k] = best
    return out


def moved(m, sel, c, D, y0, y1):
    """move the points sel radially by D (sampled at each), and their room from the body (UV1.y) with them"""
    V = m['V']
    P = V[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    u1 = V[:, 32:40].copy().view('<f4').reshape(-1, 2)
    r, th, e = cylinder(P, c)
    d = np.zeros(len(P))
    d[sel] = sample(D, P[sel, 1], th[sel], y0, y1)
    k = sel & (r > 1e-6)
    P[k, 0] += e[k, 0] / r[k] * d[k]
    P[k, 2] += e[k, 1] / r[k] * d[k]
    u1[sel, 1] = np.maximum(0.004, u1[sel, 1] + d[sel]).astype(np.float32)
    V[:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
    V[:, 32:40] = u1.astype('<f4').view(np.uint8).reshape(len(P), 8)
    return float(np.abs(d[sel]).max()) if sel.any() else 0.0


def surface_points(P, T, n=12):
    """points spread over the triangles T (n steps along each edge), as well as their corners"""
    bary = np.array([(a / n, b / n, 1 - (a + b) / n) for a in range(n + 1) for b in range(n + 1 - a)])
    return np.einsum('sk,tkd->tsd', bary, P[T]).reshape(-1, 3)


def refit_strips(sex):
    path = os.path.join(ASSETS, 'av_bottom_%d_%s.mdl' % (LOWER_SKIRT, sex))
    m = read_mdl(path)
    c = swish_centre(os.path.join(ASSETS, 'av_bottom_%d_%s.swish' % (LOWER_SKIRT, sex)))
    P = m['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    strip, body = np.zeros(len(P), bool), np.zeros(len(P), bool)
    for k, (s0, cnt, mi) in enumerate(m['secs']):
        (body if k < len(KILT_UNDER) else strip)[np.unique(m['I'][s0:s0 + cnt])] = True
    y0, y1 = P[strip, 1].max(), P[strip, 1].min()
    r, th, e = cylinder(P, c)
    j, i = bins(P[:, 1], th, y0, y1)
    tc = (np.arange(NT) + 0.5) / NT * 2 * math.pi
    # (the body under the skirt from points all over its surface: its own points are few, rows of them 5 cm apart on
    # the thighs, and a row's hull from those alone missed the thighs' outer sides now and then, 7 or 11 cm round
    # instead of 19: the strips were pulled in there and out again, a step across them)
    Tb = np.concatenate([m['I'][s0:s0 + cnt] for k, (s0, cnt, mi) in enumerate(m['secs'])
                         if k < len(KILT_UNDER)]).reshape(-1, 3).astype(np.int64)
    Q = surface_points(P, Tb)
    _, _, eq = cylinder(Q, c)
    B = np.zeros((NY, NT))
    for row in range(NY):
        yc = y0 - (row + 0.5) / NY * (y0 - y1)
        s = np.abs(Q[:, 1] - yc) < 0.008
        if s.sum() >= 3:
            B[row] = hull_radius(eq[s], tc)
    Bb = B.copy()                            # (the body itself, for clear_body)
    Bh = np.maximum.accumulate(B, axis=0)   # (hanging straight: never in past the widest point above)
    B = B + (Bh - B) * STRIP_HANG            # (each strap falls toward the leg under it)
    Rin = np.full((NY, NT), np.nan)
    np.fmin.at(Rin, (j[strip], i[strip]), r[strip])
    for row in range(NY):   # (bins without a strip point: from their neighbours round)
        ok = np.isfinite(Rin[row])
        if ok.any() and not ok.all():
            Rin[row] = np.interp(tc, tc[ok], Rin[row, ok], period=2 * math.pi)
    t = (np.arange(NY) + 0.5) / NY
    w = smooth(0.0, BELT_DROP, t)[:, None]   # (0 at the belt .. 1 from BELT_DROP of the way down)
    T = B + BELT_GAP + (STRIP_GAP - BELT_GAP) * w
    new = np.where(Rin > T, T + (Rin - T) * (STRIP_KEEP * w), T)   # (none of the old flare kept at the belt)
    # (the strips' points lie in a few rows only, their long quads between: the move of a row without any taken from
    # the rows above and below it. As nothing, the blur averaged each row's move with the empty rows' none, and the
    # strips came in a third of the way: 2.1 cm meant, 0.7 cm moved, a barrel)
    D = new - Rin
    rows = np.arange(NY)
    for col in range(NT):
        ok = np.isfinite(D[:, col])
        D[:, col] = np.interp(rows, rows[ok], D[ok, col]) if ok.any() else 0.0
    D = blur(D)
    most = moved(m, strip, c, D, y0, y1)
    out, left = clear_body(m, strip, c, Bb, y0, y1)
    hugged = hug_belt(m, strip, c, sex, y0)
    V, parts = pick(m, lambda k, mat: True)
    write(path, 3, [(V, parts)])
    print('  %s: the strips snug at the belt, out over the hips, falling toward the thighs (moved up to %.1f cm; out '
          'again up to %.1f cm where a strip ran into the body, %.1f mm left; its top edge in up to %.1f cm)' % (
              os.path.basename(path)[:-4], most * 100, out * 100, left * 1000, hugged * 100))


STRIP_CLEAR = 0.004   # the strips at least this far off the body along their whole length, not just at their points


def hug_belt(m, sel, c, sex, y0):
    """the strips' top row (within HUG_ROW of y0) radially in to HUG_GAP outside GRID RUNNER's top at that height (its
    hull round the hips' axis, per angle), each angle's move the inner layer's there, smoothed round; returns the most"""
    g = read_mdl(os.path.join(ASSETS, 'av_top_0_%s.mdl' % sex))
    Pg = g['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    Qg = surface_points(Pg, g['I'].reshape(-1, 3).astype(np.int64))
    _, _, eg = cylinder(Qg, c)
    tc = (np.arange(NT) + 0.5) / NT * 2 * math.pi
    band = np.abs(Qg[:, 1] - y0) < 0.003
    if band.sum() < 3:
        return 0.0
    body = hull_radius(eg[band], tc)
    V = m['V']
    P = V[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    r, th, e = cylinder(P, c)
    top = sel & (P[:, 1] > y0 - HUG_ROW)
    i = (th / (2 * math.pi) * NT).astype(int) % NT
    Rin = np.full(NT, np.nan)
    np.fmin.at(Rin, i[top], r[top])
    Rin = periodic(Rin, tc)
    back = 1.0 - smooth(1.2, 1.8, np.abs(tc - math.pi))   # (the back only: round the front and sides it sat as it should)
    d = ring_blur(np.minimum(0.0, body + HUG_GAP - Rin) * back, k=1, n=2)
    dp = np.interp(th[top], tc, d, period=2 * math.pi)
    k = np.nonzero(top)[0]
    P[k, 0] += e[k, 0] / r[k] * dp
    P[k, 2] += e[k, 1] / r[k] * dp
    u1 = V[:, 32:40].copy().view('<f4').reshape(-1, 2)
    u1[k, 1] = np.maximum(0.004, u1[k, 1] + dp).astype(np.float32)
    V[:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
    V[:, 32:40] = u1.astype('<f4').view(np.uint8).reshape(len(P), 8)
    return float(-dp.min()) if len(dp) else 0.0


def clear_body(m, sel, c, Bb, y0, y1, passes=30):
    """The strips are long quads, their points a few rows apart: straight between, they cut through what bulges between
    those rows (the feminine body's seat, under a snug belt). Along every edge of theirs, where it comes within
    STRIP_CLEAR of the body (the hull of its rows, Bb), the edge's two ends go out by that much, the move smoothed over
    height and angle as refit_strips' is (every layer and stud with it, in order), until none does."""
    T = m['I'].reshape(-1, 3).astype(np.int64)
    T = T[sel[T].all(1)]
    E = np.unique(np.sort(np.concatenate([T[:, [0, 1]], T[:, [1, 2]], T[:, [2, 0]]]), axis=1), axis=0)
    s = np.linspace(0.0, 1.0, 9)
    rows = np.arange(NY)
    total = left = 0.0
    for _ in range(passes):
        P = m['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
        X = (P[E[:, 0], None] + (P[E[:, 1]] - P[E[:, 0]])[:, None] * s[None, :, None]).reshape(-1, 3)
        r, th, _ = cylinder(X, c)
        need = (sample(Bb, X[:, 1], th, y0, y1) + STRIP_CLEAR - r).reshape(len(E), -1).max(1)
        left = max(0.0, float(need.max()))
        if left < 0.0005:
            break
        _, thp, _ = cylinder(P, c)
        j, i = bins(P[:, 1], thp, y0, y1)
        G = np.zeros((NY, NT))
        has = np.zeros(NY, bool)
        has[j[sel]] = True
        for k in (0, 1):
            np.maximum.at(G, (j[E[:, k]], i[E[:, k]]), np.maximum(need, 0.0))
        for col in range(NT):   # (rows without a strip point: from the rows above and below, as refit_strips)
            G[:, col] = np.interp(rows, rows[has], G[has, col])
        total += moved(m, sel, c, blur(G) + 0.0005 * (G > 0), y0, y1)
    return total, left


def refit_cape(sex):
    path = os.path.join(ASSETS, 'av_top_%d_%s.mdl' % (SUIT_CLOAK, sex))
    m = read_mdl(path)
    c = swish_centre(os.path.join(ASSETS, 'av_top_%d_%s.swish' % (SUIT_CLOAK, sex)))
    P = m['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    cape = np.zeros(len(P), bool)
    for k, (s0, cnt, mi) in enumerate(m['secs']):
        if struct.unpack_from('<I', m['mats'][mi], 40)[0] & 64:   # (CLOTH: the cloak)
            cape[np.unique(m['I'][s0:s0 + cnt])] = True
    assert cape.any()
    y0, y1 = min(CAPE_FROM, P[cape, 1].max()), P[cape, 1].min()
    r, th, e = cylinder(P, c)
    j, i = bins(P[:, 1], th, y0, y1)
    below = cape & (P[:, 1] <= y0)
    R = np.full((NY, NT), np.nan)
    np.fmax.at(R, (j[below], i[below]), r[below])
    D = np.zeros((NY, NT))
    for col in range(NT):
        col_r = R[:, col]
        ok = np.isfinite(col_r)
        if ok.sum() < 2:
            continue
        rows = np.arange(NY)
        filled = np.interp(rows, rows[ok], col_r[ok])
        D[:, col] = np.maximum.accumulate(filled) - filled   # (never in under what's above it)
    tc = (np.arange(NT) + 0.5) / NT * 2 * math.pi
    back = 1 - smooth(1.55, 2.05, np.abs(tc - math.pi))   # (all of it, round to the sides: it hangs, not wrapped round the hips)
    D = blur(D * back[None, :])
    most = moved(m, below, c, D, y0, y1)
    # and no hourglass: each side's edge runs straight from below the armpits to the widest point of the hips, then
    # straight down, instead of in round the waist and out over the hips ("sits on her butt weird")
    P = m['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    j = np.clip(((y0 - P[:, 1]) / (y0 - y1) * NY).astype(int), 0, NY - 1)
    widen = 0.0
    for side in (-1, 1):
        sel = below & (P[:, 0] * side > 0)
        w = np.full(NY, np.nan)
        np.fmax.at(w, j[sel], P[sel, 0] * side)
        ok = np.isfinite(w)
        rows = np.arange(NY)
        w = np.interp(rows, rows[ok], w[ok])
        a = int(np.clip((y0 - CAPE_EDGE_FROM) / (y0 - y1) * NY, 0, NY - 1))   # (below the armpits: the shoulders as made)
        hip = a + int(np.argmax(w[a:]))   # (the widest row below: the hips; a straight line down to it, then straight down)
        line = w[a] + (w[hip] - w[a]) * (rows - a) / max(hip - a, 1)
        target = np.where(rows < a, w, np.where(rows <= hip, np.maximum(w, line), np.maximum.accumulate(np.where(rows >= hip, w, 0))))
        k = target / np.maximum(w, 1e-4)
        k = np.convolve(np.pad(k, 2, mode='edge'), np.ones(5) / 5, mode='valid')
        fy = np.clip((y0 - P[sel, 1]) / (y0 - y1) * NY - 0.5, 0, NY - 1)
        ks = np.interp(fy, rows, k)
        widen = max(widen, float(((ks - 1) * np.abs(P[sel, 0])).max()))
        P[sel, 0] *= ks
    m['V'][:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
    V, parts = pick(m, lambda k, mat: True)
    write(path, 3, [(V, parts)])
    print('  %s: the cloak hangs straight from its shoulder blades (out up to %.1f cm, its edges up to %.1f cm)' % (
        os.path.basename(path)[:-4], most * 100, widen * 100))


# The owner, 2026-11-30 (the builder's mirror, from above): "there's an airgap in the waist in the hoplite". The
# cuirass's shell ended 1-4 cm inside the skirt strips' top, all round, with nothing over the slit between them (and
# over the slit straight down to the legs with any other LOWER BODY). Its lower edge flares out now, a bell cuirass's,
# from the narrow of the waist down: at the bottom edge just outside the strips' top, which tuck up inside it.
HEM_FROM, HEM_FULL = -0.35, -0.42   # the flare from nothing (bind y, m) to all of it at the bottom edge
HEM_OVER = 0.004                    # the edge this far outside the strips' top
HEM_TOP = 0.012                     # (the strips' top: their points this far under their highest)


def periodic(vals, tc):
    ok = np.isfinite(vals)
    return np.interp(tc, tc[ok], vals[ok], period=2 * math.pi)


def ring_blur(x, k=2, n=2):
    for _ in range(n):
        x = sum(np.roll(x, d) for d in range(-k, k + 1)) / (2 * k + 1)
    return x


def refit_hem(sex, suit):
    path = os.path.join(ASSETS, 'av_top_%d_%s.mdl' % (suit, sex))
    m = read_mdl(path)
    c = swish_centre(os.path.join(ASSETS, 'av_bottom_%d_%s.swish' % (LOWER_SKIRT, sex)))
    V = m['V']
    P = V[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    N = V[:, 12:24].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    r, th, e = cylinder(P, c)
    tc = (np.arange(NT) + 0.5) / NT * 2 * math.pi
    ib = (th / (2 * math.pi) * NT).astype(int) % NT
    shell, cloth = np.zeros(len(P), bool), np.zeros(len(P), bool)
    for s0, cnt, mi in m['secs']:
        flags = struct.unpack_from('<I', m['mats'][mi], 40)[0]
        used = np.unique(m['I'][s0:s0 + cnt])
        if flags & 64:
            cloth[used] = True   # (the cloak: its own refit)
        elif flags & 1:
            shell[used] = True   # (the bronze, two-sided)
    body = ~cloth & (r < 0.30)   # (not the hands, out at the sides in the bind pose)
    # the shell's bottom edge round the body, and the strips' top
    rbot, ybot = np.full(NT, np.nan), np.full(NT, np.nan)
    for b in range(NT):
        s = shell & body & (ib == b)
        if s.any():
            ybot[b] = P[s, 1].min()
            rbot[b] = r[s & (P[:, 1] < ybot[b] + 0.006)].max()
    rbot, ybot = periodic(rbot, tc), periodic(ybot, tc)
    sk = read_mdl(os.path.join(ASSETS, 'av_bottom_%d_%s.mdl' % (LOWER_SKIRT, sex)))
    Q = sk['V'][:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    strip = np.zeros(len(Q), bool)
    for k, (s0, cnt, mi) in enumerate(sk['secs']):
        if k >= len(KILT_UNDER):
            strip[np.unique(sk['I'][s0:s0 + cnt])] = True
    rq, thq, _ = cylinder(Q, c)
    top = strip & (Q[:, 1] > Q[strip, 1].max() - HEM_TOP)
    rtop = np.full(NT, np.nan)
    np.fmax.at(rtop, (thq[top] / (2 * math.pi) * NT).astype(int) % NT, rq[top])
    rtop = periodic(rtop, tc)
    D = ring_blur(np.maximum(0.0, rtop + HEM_OVER - rbot))
    # every piece of the suit below the waist's narrow moves out with the shell (the glow line and the gilt edging on
    # it, the tunic inside it); what hangs below the edge (the tunic's hem) no further out than the edge
    Dp = np.interp(th, tc, D, period=2 * math.pi)
    edge = np.interp(th, tc, rbot + D, period=2 * math.pi)
    below = P[:, 1] < np.interp(th, tc, ybot, period=2 * math.pi) - 0.001
    mv = body & (P[:, 1] < HEM_FROM)
    w = smooth(HEM_FROM, HEM_FULL, P[:, 1])
    h = 1e-4
    dw = (smooth(HEM_FROM, HEM_FULL, P[:, 1] + h) - smooth(HEM_FROM, HEM_FULL, P[:, 1] - h)) / (2 * h)
    P0 = P.copy()
    ks = shell & mv & (r > 1e-6)
    u = e[ks] / r[ks][:, None]
    rn = r[ks] + Dp[ks] * w[ks]
    P[ks, 0] = c[0] + u[:, 0] * rn
    P[ks, 2] = c[1] + u[:, 1] * rn
    # the rest moves as the shell's surface nearest it does (the shell's few rows flare in straight steps between them:
    # a line or the tunic between two rows moved by the smooth curve would stand off it or sink in)
    ko = mv & ~shell & (r > 1e-6)
    if ko.any():
        tris = np.concatenate([m['I'][s0:s0 + cnt] for s0, cnt, mi in m['secs']
                               if struct.unpack_from('<I', m['mats'][mi], 40)[0] & 1 and
                               not struct.unpack_from('<I', m['mats'][mi], 40)[0] & 64]).reshape(-1, 3).astype(np.int64)
        tris = tris[(P0[tris, 1].min(1) < HEM_FROM + 0.02) & (P0[tris, 1].max(1) > HEM_FULL - 0.03)]
        dS = P - P0
        idx = np.where(ko)[0]
        j, bary, rs = shell_rays(P0, tris, P0[idx], c)   # (a ray out from the axis through each point: the shell there)
        got = j >= 0
        moveo = (bary[:, :, None] * dS[tris[np.maximum(j, 0)]]).sum(1)
        if (~got).any():   # (no shell straight out or in, under its edge: as the nearest shell point moves)
            from scipy.spatial import cKDTree
            sv = np.where(ks)[0]
            _, nn = cKDTree(P0[sv]).query(P0[idx[~got]], k=1)
            moveo[~got] = dS[sv[nn]]
        P[idx] = P0[idx] + moveo
        # the glow line round the waist: its triangles dipped under the shell's facets here and there (as made, a
        # millimetre or two: the line broken there; more on the flare's facets): lifted until they clear it everywhere
        gt = np.concatenate([m['I'][s0:s0 + cnt] for s0, cnt, mi in m['secs']
                             if channel(m['mats'][mi]) == 3]).reshape(-1, 3).astype(np.int64)
        gt = gt[(P0[gt, 1].max(1) < HEM_FROM) & ko[gt].all(1)]
        W = np.array([(1, 0, 0), (0, 1, 0), (0, 0, 1), (1 / 3, 1 / 3, 1 / 3), (.5, .5, 0), (0, .5, .5), (.5, 0, .5)])
        for _ in range(6):
            S = (W[None, :, :, None] * P[gt][:, None, :, :]).sum(2).reshape(-1, 3)
            js, _, rss = shell_rays(P, tris, S, c)
            rS = np.hypot(S[:, 0] - c[0], S[:, 2] - c[1])
            need = np.where(js >= 0, np.maximum(0.0, GLOW_CLEAR - (rS - rss)), 0.0).reshape(len(gt), len(W))
            if need.max() < 1e-5:
                break
            lift = np.zeros(len(P))
            for k in range(3):
                np.maximum.at(lift, gt[:, k], (need * (W[None, :, k] > 0)).max(1))
            P[:, 0] += np.sin(th) * lift
            P[:, 2] -= np.cos(th) * lift
        # (what hangs below the edge, the tunic's hem: no further out than the edge)
        tunic = np.zeros(len(P), bool)
        for s0, cnt, mi in m['secs']:
            if struct.unpack_from('<I', m['mats'][mi], 40)[0] & 16:
                tunic[np.unique(m['I'][s0:s0 + cnt])] = True
        hem = np.where(ko & tunic & below)[0]
        eh = P[hem][:, [0, 2]] - c
        r2 = np.hypot(eh[:, 0], eh[:, 1])
        rt = np.maximum(r[hem], np.minimum(r2, edge[hem] - 0.002))
        P[hem, 0] = c[0] + eh[:, 0] / np.maximum(r2, 1e-9) * rt
        P[hem, 2] = c[1] + eh[:, 1] / np.maximum(r2, 1e-9) * rt
    k = mv & (r > 1e-6)
    u = e[k] / r[k][:, None]
    # (the normals tilt with the flare: a surface of revolution r(y) + g(y) faces (1, -(r' + g')))
    nr = N[k, 0] * u[:, 0] + N[k, 2] * u[:, 1]
    N[k, 1] -= (Dp[k] * dw[k]) * nr
    N[k] /= np.maximum(np.linalg.norm(N[k], axis=1, keepdims=True), 1e-9)
    V[:, :12] = P.astype('<f4').view(np.uint8).reshape(len(P), 12)
    V[:, 12:24] = N.astype('<f4').view(np.uint8).reshape(len(P), 12)
    print('  %s: its lower edge flared out to the skirt strips (%.1f to %.1f cm)' % (
        os.path.basename(path)[:-4], D.min() * 100, D.max() * 100))
    sw = os.path.join(ASSETS, 'av_top_%d_%s.swish' % (suit, sex))
    if os.path.exists(sw):   # (the cloak keeps out of the body's radii: the flared edge's now, where wider)
        d = bytearray(open(sw, 'rb').read())
        f = struct.unpack_from('<7f', d, 8)
        rows, cols = struct.unpack_from('<2I', d, 36)
        R = np.frombuffer(bytes(d), '<f4', rows * cols, 44).reshape(rows, cols).astype(np.float64)
        R0 = R.copy()
        ca = np.arange(cols) / cols * 2 * math.pi
        sh = shell & body
        raised = 0.0
        for j in range(rows):
            y = f[5] + j * f[6]
            if y > HEM_FROM + f[6] or y < HEM_FULL - 2 * f[6]:
                continue
            s = sh & (np.abs(P[:, 1] - y) < f[6] * 0.5)
            if s.sum() < 3:
                continue
            rr = np.full(NT, np.nan)
            np.fmax.at(rr, ib[s], np.hypot(P[s, 0] - c[0], P[s, 2] - c[1]))
            want = np.interp(ca, tc, periodic(rr, tc), period=2 * math.pi) + 0.004
            raised = max(raised, float((want - R[j]).max()))
            R[j] = np.maximum(R[j], want)
        d[44:44 + rows * cols * 4] = R.astype('<f4').tobytes()
        open(sw, 'wb').write(bytes(d))
        # the cloak's room from the body (UV1.y) less where the radii grew: each point swings in as far as before (the
        # old radius plus its room) unless that's now inside the flare, and at rest nothing is pushed (it hangs as it did)
        u1 = V[:, 32:40].copy().view('<f4').reshape(-1, 2).astype(np.float64)
        k = cloth & (u1[:, 0] > 0)
        g0, g1 = swish_radius(f, R0, P[k, 1], th[k]), swish_radius(f, R, P[k, 1], th[k])
        rest = np.maximum(0.002, r_now(P, c)[k] - g1)
        room = np.where(g1 > g0 + 1e-6, np.clip(g0 + u1[k, 1] - g1, 0.002, rest), u1[k, 1])
        less = float((u1[k, 1] - room).max()) if k.any() else 0.0
        u1[k, 1] = room
        V[:, 32:40] = u1.astype('<f4').view(np.uint8).reshape(len(P), 8)
        print('  %s: its body radii at the waist raised up to %.1f cm (the cloak\'s room less by up to %.1f cm)' % (
            os.path.basename(sw), max(0.0, raised) * 100, less * 100))
    Vp, parts = pick(m, lambda k, mat: True)
    write(path, 3, [(Vp, parts)])


GLOW_CLEAR = 0.0008   # (the glow line at least this far out of the shell, inside its triangles too)


def shell_rays(Pm, tris, X, c, reach=0.03):
    """level rays out from the axis (c: x, z) through the points X: per point the triangle of tris (over Pm) the ray
    crosses nearest the point's own radius, within reach (-1: none), the crossing's barycentrics and its radius"""
    A, B, C = Pm[tris[:, 0]], Pm[tris[:, 1]], Pm[tris[:, 2]]
    e1, e2 = (B - A)[None], (C - A)[None]
    th = np.arctan2(X[:, 0] - c[0], -(X[:, 2] - c[1]))
    rx = np.hypot(X[:, 0] - c[0], X[:, 2] - c[1])
    J = np.full(len(X), -1, np.int64)
    bary = np.zeros((len(X), 3))
    rs = np.zeros(len(X))
    for s in range(0, len(X), 256):
        sl = slice(s, s + 256)
        n = len(X[sl])
        dirs = np.stack([np.sin(th[sl]), np.zeros(n), -np.cos(th[sl])], 1)
        O = np.stack([np.full(n, c[0]), X[sl, 1], np.full(n, c[1])], 1)
        pv = np.cross(dirs[:, None], e2)
        det = (e1 * pv).sum(2)
        ok = np.abs(det) > 1e-12
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        tv = O[:, None] - A[None]
        bu = (tv * pv).sum(2) * inv
        qv = np.cross(tv, e1)
        bv = (dirs[:, None] * qv).sum(2) * inv
        t = (e2 * qv).sum(2) * inv
        hit = ok & (bu >= -1e-6) & (bv >= -1e-6) & (bu + bv <= 1 + 1e-6) & (t > 0)
        gap = np.where(hit, np.abs(t - rx[sl][:, None]), np.inf)
        j = gap.argmin(1)
        row = np.arange(n)
        g = np.isfinite(gap[row, j]) & (gap[row, j] < reach)
        J[sl] = np.where(g, j, -1)
        bary[sl] = np.stack([1 - bu[row, j] - bv[row, j], bu[row, j], bv[row, j]], 1)
        rs[sl] = t[row, j]
    return J, bary, rs


def r_now(P, c):
    return np.hypot(P[:, 0] - c[0], P[:, 2] - c[1])


def swish_radius(f, R, y, th):
    """render.cpp swishRadius: the body's radius in a .swish grid at these heights and angles (0 = -z, toward +x)"""
    rows, cols = R.shape
    fy = np.clip((y - f[5]) / f[6], 0, rows - 1)
    lo = np.floor(fy).astype(int)
    hi = np.minimum(lo + 1, rows - 1)
    u = (th / (2 * math.pi)) % 1.0 * cols
    i = np.floor(u).astype(int) % cols
    j = (i + 1) % cols
    g = u - np.floor(u)
    ra = R[lo, i] * (1 - g) + R[lo, j] * g
    rb = R[hi, i] * (1 - g) + R[hi, j] * g
    return ra * (1 - (fy - lo)) + rb * (fy - lo)


def main():
    os.makedirs(TMP, exist_ok=True)
    for sex in 'mf':
        j, prims = read_glb(os.path.join(OUTFIT, 'hoplite_cuirass_%s.glb' % sex))
        suit, strips = split_strips(prims)
        convert(j, suit, 'av_top_%d_%s' % (SUIT_CUIRASS, sex))
        convert(j, strips, 'strips_' + sex, TMP)
        j2, prims2 = read_glb(os.path.join(OUTFIT, 'hoplite_cloak_%s.glb' % sex))
        convert(j2, split_strips(prims2)[0], 'av_top_%d_%s' % (SUIT_CLOAK, sex))
        for s in (SUIT_CUIRASS, SUIT_CLOAK):
            armour_weights(sex, s)
        swish_with_reach(os.path.join(OUTFIT, 'hoplite_cloak_%s.swish' % sex),
                         os.path.join(ASSETS, 'av_top_%d_%s.swish' % (SUIT_CLOAK, sex)), CAPE_REACH)
        old = os.path.join(ASSETS, 'av_top_%d_%s.swish' % (SUIT_CUIRASS, sex))
        if os.path.exists(old):
            os.remove(old)   # (nothing on the cuirass sways now)
        # LOWER BODY 7: the strips over the kilt's own hips, thighs and hem ring
        kilt = read_mdl(os.path.join(ASSETS, 'av_bottom_6_%s.mdl' % sex))
        assert [channel(kilt['mats'][kilt['secs'][k][2]]) for k in KILT_UNDER] == [1, 4, 3]
        st = read_mdl(os.path.join(TMP, 'strips_%s.mdl' % sex))
        write(os.path.join(ASSETS, 'av_bottom_%d_%s.mdl' % (LOWER_SKIRT, sex)), 3,
              [pick(kilt, lambda k, mat: k in KILT_UNDER), pick(st, lambda k, mat: True)])
        swish_with_reach(os.path.join(OUTFIT, 'hoplite_cuirass_%s.swish' % sex),
                         os.path.join(ASSETS, 'av_bottom_%d_%s.swish' % (LOWER_SKIRT, sex)))
        refit_strips(sex)
        refit_cape(sex)
        for s in (SUIT_CUIRASS, SUIT_CLOAK):
            refit_hem(sex, s)
        # the helm, its horsehair apart
        j3, prims3 = read_glb(os.path.join(HELM, 'hoplite_helm_%s.glb' % sex))
        convert(j3, prims3, 'av_gear_%d_%s' % (GEAR_HELM, sex))
        with open(os.path.join(ASSETS, 'av_gear_1_%s.tuck' % sex), 'rb') as f:
            C = np.array(struct.unpack('<3f', f.read(24)[12:24]), dtype=np.float64)
        build_horsehair(sex, C)
        m = read_mdl(os.path.join(ASSETS, 'av_gear_%d_%s.mdl' % (GEAR_HELM, sex)))
        P = m['V'][:, :12].copy().view('<f4').reshape(-1, 3)
        write_tuck(os.path.join(ASSETS, 'av_gear_%d_%s.tuck' % (GEAR_HELM, sex)),
                   {'all': {'pos': P[m['I']].astype(np.float32)}}, {'C': C})
        # the far lists as make_lods.bat makes them, then the plates and the strips' finish over them
        tops = ['av_top_%d_%s' % (k, sex) for k in (SUIT_CUIRASS, SUIT_CLOAK)]
        lower = 'av_bottom_%d_%s' % (LOWER_SKIRT, sex)
        make_lods(tops + [lower])
        for k in (SUIT_CUIRASS, SUIT_CLOAK):
            plate_front(sex, k)
        strips_finish(sex)
        strips_far(sex)
        country_versions(sex)


# ---------------------------------------------------------------- the plate front (astrobleem, 0.3.32)
# His "Hoplite-Quest-031" (D:\Chad_Work\share, 2026-12-14: forge.py and plate.cpp, run over 0.3.31's models), merged by
# hand: the plates, the colours, the arm's skin and the strips' finish as he made them. Left out: his lighter lists for
# the near models (the gilt ribs on the back and the sleeves' hems drawn from the far rows, the tunic thinned: up close
# the ribs broke into dashes and the crimson tunic showed through the steel at the shoulder blades) and the same
# thinning of the far rows (the tunic showed through there too, at 4 m). The review: D:\ProjectArena\scratch\hoplite_chad_review.
TOOLS = os.path.join(ROOT, 'build', 'tools')
STEEL = ((0.051, 0.096, 0.151), 0.49)          # the shell (two-sided bronze before): antique steel
STRAP = ((0.21, 0.112, 0.062), 0.065)          # the sleeves' dark hems and the straps (MAIN COLOR): saddle leather
GILT = ((0.8, 0.68, 0.6), 0.31)                # TRIM COLOR's gilt, warmer and more polished
STRIP_DARK = ((0.025, 0.018, 0.015), 0.042)    # the strips' inner ring
STRIP_LEATHER = ((0.157, 0.075, 0.039), 0.035) # their outer ring (matte: 0.125 read as a plastic skirt, 2026-12-14)
STUD = ((0.86, 0.82, 0.72), 0.35)              # their gilt studs
# the plates' finishes (hoplite_plates.cpp's Finish) -> the suit's part (as forge.py numbers them: 1 the shell, 5 the
# straps, 6 the gilt) and its shade (the vertex colour's first byte)
FINISH_PART = np.array([-1, 1, 6, 1, 5, 6, 1, 1, 6])
# the triangles the plates add paid for. Far: his folds (forge.py's reduce_faces: so many triangles by part), but not
# the tunic's (under the shell, thinned, it came through). Near: not his (the far rows drawn up close); instead the
# bracers and guards, the gilt, the skin and the sleeves as make_lods.exe folds them at a 1 mm limit (NEAR_FINE: --ratio, --error):
# the same shapes up close, each part at least a fifth lighter
REDUCE_FAR = {1: 206, 6: 48, 8: 108, 2: 28}
NEAR_FINE = ((0, 6, 7, 8), '0.5', '0.001')


def reduce_faces(V, p, limit):
    """astrobleem's: the shortest inner edges (under 4.7 cm) folded onto an end, shortest first, until limit triangles
    are gone; open edges (a part's rim) never move, and no fold may turn a neighbouring triangle more than about 37
    degrees"""
    from collections import Counter
    p = p.copy()
    pos = V.view('<f4')[:, 0:3].astype(np.float64)
    edges = Counter(tuple(sorted((int(a), int(b)))) for face in p for a, b in zip(face, np.roll(face, 1)))
    boundary = set(x for ab, n in edges.items() if n != 2 for x in ab)
    def normals(ix):
        a, b, c = pos[ix].transpose(1, 0, 2)
        return np.cross(b - a, c - a)
    start = len(p)
    for u, v in sorted(edges, key=lambda e: np.linalg.norm(pos[e[0]] - pos[e[1]])):
        if start - len(p) >= limit:
            break
        if u in boundary and v in boundary:
            continue
        if u in boundary:
            u, v = v, u
        if np.linalg.norm(pos[u] - pos[v]) > .047:
            continue
        a, b = (p == u).any(1), (p == v).any(1)
        if (a & b).sum() != 2 or len(set(p[a].ravel()) & set(p[b].ravel())) != 4:
            continue
        ring = p[a & ~b]
        new = np.where(ring == u, v, ring)
        x, y = normals(ring), normals(new)
        if ((x * y).sum(1) <= .8 * np.linalg.norm(x, axis=1) * np.linalg.norm(y, axis=1)).any():
            continue
        p[a & ~b] = new
        p = p[~(a & b)]
    return p


def make_lods(names, folder=ASSETS, opts=()):
    exe = os.path.join(TOOLS, 'make_lods.exe')
    if not os.path.exists(exe):
        sys.exit('%s: run tools\\make_lods.bat once (it builds it)' % exe)
    subprocess.run([exe] + list(opts) + [os.path.join(folder, n + '.mdl') for n in names], check=True,
                   stdout=subprocess.DEVNULL)


def read_lod(path):
    b = open(path, 'rb').read()
    magic, ver, ns = struct.unpack_from('<4sII', b)
    assert magic == b'SLOD' and ver in (1, 2)
    runs = [struct.unpack_from('<II', b, 12 + 8 * s) for s in range(ns)]
    n = struct.unpack_from('<I', b, 12 + 8 * ns)[0]
    I = np.frombuffer(b, '<u2' if ver == 2 else '<u4', n, 16 + 8 * ns).astype(np.int64)
    return [I[a:a + c] for a, c in runs]


def write_lod(path, parts, nv):
    small = nv <= 65535
    first, runs = 0, b''
    for p in parts:
        runs += struct.pack('<II', first, p.size)
        first += p.size
    I = np.concatenate([p.ravel() for p in parts])
    with open(path, 'wb') as f:
        f.write(b'SLOD' + struct.pack('<II', 2 if small else 1, len(parts)) + runs + struct.pack('<I', I.size))
        f.write(I.astype('<u2' if small else '<u4').tobytes())


def write_model(path, m):
    I = m['I'].astype('<u4')
    with open(path, 'wb') as f:
        f.write(b'SMDL' + struct.pack('<5I', m['ver'], len(m['V']), I.size, len(m['secs']), len(m['mats'])))
        f.write(m['V'].tobytes())
        f.write(I.tobytes())
        for sec in m['secs']:
            f.write(struct.pack('<3I', *sec))
        for mat in m['mats']:
            f.write(mat)


def finish(mat, look):
    b = bytearray(mat)
    struct.pack_into('<3f', b, 4, *look[0])
    struct.pack_into('<f', b, 32, look[1])
    return bytes(b)


def plate_front(sex, suit):
    cloak = suit == SUIT_CLOAK
    def slot(j):   # (forge.py's part j: the cuirass has no cloak, part 2)
        return j - int(not cloak and j > 2)
    name = 'av_top_%d_%s' % (suit, sex)
    m = read_mdl(os.path.join(ASSETS, name + '.mdl'))
    far = read_lod(os.path.join(ASSETS, name + '.lod'))
    assert len(m['secs']) == len(m['mats']) == 8 + cloak and all(k == mi for k, (_, _, mi) in enumerate(m['secs']))
    for j, look in ((1, STEEL), (5, STRAP), (6, GILT)):
        m['mats'][slot(j)] = finish(m['mats'][slot(j)], look)
    V = m['V'].copy()
    near = [m['I'][a:a + c] for a, c, _ in m['secs']]
    shutil.copyfile(os.path.join(ASSETS, name + '.mdl'), os.path.join(TMP, name + '.mdl'))
    make_lods([name], TMP, ('--ratio', NEAR_FINE[1], '--error', NEAR_FINE[2]))
    fine = read_lod(os.path.join(TMP, name + '.lod'))
    for j in NEAR_FINE[0]:
        near[slot(j)] = fine[slot(j)]
    # the upper arm's skin pulled back (9 mm at most) where it ends under the sleeve, so it can't show through
    skin = np.unique(near[slot(7)])
    pos = V.view('<f4')[:, 0:3]   # (views: the changes land in V)
    nrm = V.view('<f4')[:, 3:6]
    x, y = pos[skin, 0], pos[skin, 1]
    reach = 0.6 * np.abs(x) - 0.8 * y
    end, soft = (0.337, 0.027) if sex == 'm' else (0.274, 0.015)
    inset = np.clip((end - reach) / soft, 0, 1) * (np.abs(x) > 0.162) * (y < -0.107)
    pos[skin] -= nrm[skin] * (inset * 0.009)[:, None]
    # the tunic where it came through the shell down the flanks (a crimson line at the side seam, 2026-12-14): drawn in
    # under it, 3 mm
    tunic = np.unique(near[slot(4)])
    shell = near[slot(1)].reshape(-1, 3)
    q = pos[tunic].astype(np.float64)
    flank = (np.abs(q[:, 0]) > 0.10) & (q[:, 1] < -0.15)
    at, d = nearest_on(q[flank], pos.astype(np.float64), shell)
    sd = signed_depth(q[flank], pos.astype(np.float64), shell)
    out = (sd > -0.003) & (d < 0.012)
    idx = tunic[flank][out]
    toward = at[out] - q[flank][out]
    toward /= np.maximum(np.linalg.norm(toward, axis=1, keepdims=True), 1e-9)
    toward *= np.sign(sd[out])[:, None]   # (from outside the shell: in through it; from just under it: further in)
    pos[idx] = (q[flank][out] + toward * (np.abs(sd[out]) + 0.003)[:, None]).astype(np.float32)
    # ... and in the shell's open side seam it still showed between the front and back halves: shaded dark there (the
    # vertex colour's first byte), a shadow in the seam, not crimson
    from scipy.spatial import cKDTree
    from collections import Counter
    sp = pos.astype(np.float64)
    weld = {}
    wid = np.array([weld.setdefault(tuple(np.round(sp[v], 5)), v) for v in shell.ravel()]).reshape(-1, 3)
    edges = Counter(tuple(sorted(e)) for t in wid for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])))
    rim = np.array(sorted({v for e, c in edges.items() if c == 1 for v in e}))
    rp = sp[rim]
    seam = rp[(np.abs(rp[:, 0]) > 0.11) & (rp[:, 1] < -0.13) & (np.abs(rp[:, 2]) < 0.07)]
    if len(seam):
        q = pos[tunic].astype(np.float64)
        d, _ = cKDTree(seam).query(q)
        dark = (np.abs(q[:, 0]) > 0.10) & (q[:, 1] < -0.12) & (d < 0.02)
        V[tunic[dark], 40] = np.rint(V[tunic[dark], 40] * (0.18 + 0.82 * np.clip(d[dark] / 0.02, 0, 1) ** 2))
        # (still crimson through the gap: the tunic's triangles in it drawn in the shell's steel, near and far)
        inseam = np.zeros(len(V), bool)
        q = pos[tunic].astype(np.float64)
        _, ds = nearest_on(q, sp, shell)
        inseam[tunic[(np.abs(q[:, 0]) > 0.11) & (q[:, 1] < -0.10) & (q[:, 1] > -0.42) & (np.abs(q[:, 2]) < 0.08) &
                     (ds < 0.02)]] = True
        for lst in (near, far):
            t3 = lst[slot(4)].reshape(-1, 3)
            mv = inseam[t3].any(1)
            lst[slot(1)] = np.concatenate([lst[slot(1)].ravel(), t3[mv].ravel()])
            lst[slot(4)] = t3[~mv].ravel()
    out = [[], []]
    exe = os.path.join(TOOLS, 'hoplite_plates.exe')
    if not os.path.exists(exe):
        sys.exit('%s: run tools\\make_lods.bat once (it builds it)' % exe)
    made = []
    for level in (0, 1):
        tmp = os.path.join(TMP, 'plates_%s%d.bin' % (sex, level))
        subprocess.run([exe, sex, str(level), tmp], check=True)
        b = open(tmp, 'rb').read()
        count = struct.unpack_from('<I', b)[0]
        made.append((np.frombuffer(b, np.uint8, count * 52, 4).reshape(-1, 52).copy(),
                     np.frombuffer(b, '<u4', offset=4 + 52 * count).reshape(-1, 3).astype(np.int64)))
    # the fit (the owner, 2026-12-14: "the straps didn't reach over the shoulders and needs to be fit, the plating is too
    # thick"): the plates drawn in to lie over the suit, then the straps laid over the shoulders and down the back
    under = np.concatenate([near[slot(j)].reshape(-1, 3) for j in (0, 1, 3, 4, 5, 6, 8)])
    Pu = V[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    fit_plates(made, Pu, under)
    cloak_tris = near[slot(2)].reshape(-1, 3) if cloak else None
    for level in (0, 1):
        made[level] = shoulder_straps(sex, level, made, Pu, np.vstack([under, near[slot(7)].reshape(-1, 3)]), cloak_tris,
                                      dense_weights(V))
    for level in (0, 1):
        pts, tt = made[level]
        px, _, _, _, _, _, u, t, tag, _ = pts[:, :40].copy().view('<f4').T
        tag = -tag.astype(int)
        pts[:, 32:40] = 0   # (UV 1: no sway)
        shade = np.select([tag == 3, tag == 8, tag == 4, tag == 1, tag >= 6],
                          [.20, .38, .72 + .27 * np.sin(u * np.pi), .8 + .2 * np.sin(t * np.pi), .53 + .47 * t], 1.)
        shade = np.where(tag == 5, .46 + .54 * np.cos(9 * (np.abs(px) + pts[:, :12].copy().view('<f4')[:, 1])) ** 2, shade)
        pts[:, 40] = np.rint(255 * shade)
        part = FINISH_PART[tag[tt[:, 0]]]
        for j in range(9):
            if j == 2 and not cloak:
                continue
            p = (far if level else near)[slot(j)].reshape(-1, 3)
            if j in (1, 4, 6):   # (the muscled front under the bell: its shell, its tunic and its gilt)
                q = V[p, :12].copy().view('<f4').reshape(p.shape + (3,))
                covered = ((np.abs(q[..., 0]) < (0.121 if sex == 'm' else 0.105)) & (q[..., 1] < -0.095) &
                           (q[..., 1] > -0.354) & (q[..., 2] < -0.058))
                p = p[~covered.all(axis=1)]
            if level and j == 8:   # (far away the sleeves' lighter rows came through the shell by the armpit, crimson:
                # the triangles under it left out)
                q = V[p, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
                sd = signed_depth(q, Pu, near[slot(1)].reshape(-1, 3)).reshape(-1, 3)
                p = p[~((sd < 0.0005).all(1) & (np.abs(q.reshape(-1, 3, 3)[..., 0]) < 0.19).all(1))]
            if level and j in REDUCE_FAR:
                p = reduce_faces(V, p, REDUCE_FAR[j])
            out[level].append(np.vstack([p, tt[part == j] + len(V)]))
        V = np.vstack([V, pts])
    used, remap = np.unique(np.concatenate([np.concatenate([p.ravel() for p in o]) for o in out]), return_inverse=True)
    V = V[used]
    assert np.isfinite(V[:, :40].copy().view('<f4')).all() and len(V) < 65535
    k = 0
    for o in out:
        for i, p in enumerate(o):
            o[i] = remap[k:k + p.size]
            k += p.size
    first, secs = 0, []
    for j, p in enumerate(out[0]):
        secs.append((first, p.size, j))
        first += p.size
    m.update(V=V, I=np.concatenate(out[0]), secs=secs)
    write_model(os.path.join(ASSETS, name + '.mdl'), m)
    write_lod(os.path.join(ASSETS, name + '.lod'), out[1], len(V))
    print('  %-18s %6d vertices %6d triangles, far %d (the plate front)' % (
        name, len(V), first // 3, sum(p.size for p in out[1]) // 3))


FIT_GAP = 0.006   # the plates' shell over the suit it covers (his stood 1 to 9 cm off it)


def nearest_on(Q, P, T, k=16):
    """each Q's nearest point on the surface T (over P), and its distance"""
    from scipy.spatial import cKDTree
    A, B, C = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    _, near = cKDTree((A + B + C) / 3).query(Q, k=min(k, len(T)))
    best, at = np.full(len(Q), np.inf), np.zeros_like(Q)
    for j in range(near.shape[1]):
        t = near[:, j]
        c = closest_on_tris(Q, A[t], B[t], C[t])
        d = np.linalg.norm(Q - c, axis=1)
        b = d < best
        best[b], at[b] = d[b], c[b]
    return at, best


def surface_weights(Q, P, T, W, k=16):
    """the weights (W: per point of P, 9 bones) of the surface T (over P) at its nearest point to each Q, blended
    across that triangle's corners"""
    from scipy.spatial import cKDTree
    A, B, C = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    _, near = cKDTree((A + B + C) / 3).query(Q, k=min(k, len(T)))
    best, tri, at = np.full(len(Q), np.inf), np.zeros(len(Q), np.int64), np.zeros_like(Q)
    for j in range(near.shape[1]):
        t = near[:, j]
        c = closest_on_tris(Q, A[t], B[t], C[t])
        d = np.linalg.norm(Q - c, axis=1)
        b = d < best
        best[b], tri[b], at[b] = d[b], t[b], c[b]
    a, b, c = A[tri], B[tri], C[tri]
    v0, v1, v2 = b - a, c - a, at - a
    d00, d01, d11 = (v0 * v0).sum(1), (v0 * v1).sum(1), (v1 * v1).sum(1)
    d20, d21 = (v2 * v0).sum(1), (v2 * v1).sum(1)
    den = np.maximum(d00 * d11 - d01 * d01, 1e-30)
    bv, bw = (d11 * d20 - d01 * d21) / den, (d00 * d21 - d01 * d20) / den
    bar = np.clip(np.stack([1 - bv - bw, bv, bw], 1), 0, 1)
    bar /= np.maximum(bar.sum(1, keepdims=True), 1e-9)
    return (W[T[tri]] * bar[:, :, None]).sum(1)


def plate_normals(P, tt):
    N = np.zeros_like(P)
    f = np.cross(P[tt[:, 1]] - P[tt[:, 0]], P[tt[:, 2]] - P[tt[:, 0]])
    for k in range(3):
        np.add.at(N, tt[:, k], f)
    return N


def fit_plates(made, Pu, under):
    """The plates drawn in over the suit (the muscled front, the tunic and the shoulders they cover, Pu/under): each
    point of the shells (the bell and both lames) moved along the way to its nearest point of the suit until FIT_GAP
    off it (more where his plate bridged a hollow: a quarter of the rest over 3 cm, so the bell still spans between
    the breasts instead of dipping in), and every other point (the rims, the folds, the clasps, the keepers) by the
    same move smoothed (15 mm), so each keeps its place on its plate. The near shells set the move for both levels;
    the normals turned with the surface."""
    from scipy.spatial import cKDTree
    pts0, tt0 = made[0]
    g0 = pts0[:, :40].copy().view('<f4')
    tag0 = -g0[:, 8].astype(int)
    shell = np.isin(tag0, (1, 6, 7))
    Q = g0[shell, 0:3].astype(np.float64)
    at, d = nearest_on(Q, Pu, under)
    away = (Q - at) / np.maximum(d, 1e-9)[:, None]
    gap = FIT_GAP + 0.25 * np.maximum(0.0, d - 0.03)
    move = -away * (d - gap)[:, None]
    tree = cKDTree(Q)
    sigma = 0.015
    for pts, tt in made:
        g = pts[:, :40].copy().view('<f4')
        P = g[:, 0:3].astype(np.float64)
        dist, idx = tree.query(P, k=24)
        w = np.exp(-0.5 * (dist / sigma) ** 2) + 1e-12
        shift = (w[..., None] * move[idx]).sum(1) / w.sum(1)[:, None]
        before = plate_normals(P, tt)
        P2 = P + shift
        after = plate_normals(P2, tt)
        n = g[:, 3:6].astype(np.float64)
        scale = np.linalg.norm(before, axis=1, keepdims=True)
        turn = after / np.maximum(np.linalg.norm(after, axis=1, keepdims=True), 1e-12) - \
            before / np.maximum(scale, 1e-12)
        n = n + np.where(scale > 0, turn, 0)
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)
        g[:, 0:3], g[:, 3:6] = P2, n
        pts[:, :40] = g.view(np.uint8).reshape(len(pts), 40)


STRAP_HALF = 0.018      # the strap's half width
STRAP_LIFT = 0.0045     # over what it lies on (the plate, the shoulder, the back)
STRAP_BLEND = 0.012     # its weights (those of the surface under it) smoothed over this (m)
STRAP_OUT = {'m': 0.035, 'f': 0.028}   # how far out it leans by the shoulder's top (m): over the shoulder, not the neck
STRAP_THICK = 0.003     # the leather's thickness (m): its edges drawn, near only
STRAP_TAUT = 0.010      # most a taut strap stands off what it spans (m)


def plate_point(x, y, z, nx, ny, nz, u, v, tag):
    p = np.zeros(52, np.uint8)
    p[:40] = np.array([x, y, z, nx, ny, nz, u, v, -float(tag), 1.0], '<f4').view(np.uint8)
    p[40:44] = 255
    p[48] = 255
    return p


def taut(r, th, lo):
    """the radius (about the strap's centre line) of a string pulled tight over the profile r(th), for th >= lo: the
    profile's convex hull, read along each ray; never under r"""
    sel = th >= lo
    P = np.stack([r[sel] * np.sin(th[sel]), -r[sel] * np.cos(th[sel])], 1)
    P = np.vstack([P, [[0.0, 0.0]]])
    from scipy.spatial import ConvexHull
    h = ConvexHull(P)
    out = r.copy()
    A = P[h.simplices[:, 0]]
    B = P[h.simplices[:, 1]]
    E = B - A
    for k in np.nonzero(sel)[0]:
        d = np.array([np.sin(th[k]), -np.cos(th[k])])
        den = d[0] * E[:, 1] - d[1] * E[:, 0]
        ok = np.abs(den) > 1e-12
        t = np.where(ok, (A[:, 0] * E[:, 1] - A[:, 1] * E[:, 0]) / np.where(ok, den, 1), -1)
        u = np.where(ok, (A[:, 0] * d[1] - A[:, 1] * d[0]) / np.where(ok, den, 1), -1)
        t = t[(u >= -1e-9) & (u <= 1 + 1e-9) & (t > 0)]
        if len(t):
            out[k] = max(r[k], t.max())
    return out


def shoulder_straps(sex, level, made, Pu, under, cloak_tris, Wu):
    """astrobleem's leather straps, now from under the front clasps up over the shoulders and down the back to a gilt
    disc at the shoulder blade, on whatever is outermost there (the fitted bell, the shoulder's skin by the neck, the back),
    STRAP_LIFT over it, the run smoothed over the steps (a rim, a pauldron's edge) so it never sinks into one. Each edge
    of the strap and its middle cast on its own: the strap lies across the shoulder's slope too. Under the HOPLITE
    CLOAK it ends under the cloak, as low as the cloak clears it."""
    pts, tt = made[level]
    g0 = made[0][0][:, :40].copy().view('<f4')
    tag0 = -g0[:, 8].astype(int)
    P0 = g0[:, 0:3].astype(np.float64)
    keep = np.isin(tag0[made[0][1][:, 0]], (1, 2, 3, 6, 7))
    S = np.vstack([Pu, P0])
    ST = np.vstack([under, made[0][1][keep] + len(Pu)])
    cols = (-1.0, 0.0, 1.0) if level == 0 else (-1.0, 1.0)
    rows = 18 if level == 0 else 8
    new_p, new_t = [], []
    base = len(pts)
    for side in (-1.0, 1.0):
        # the clasp's middle: the top of its last ring (the near clasp's dome, the far's flat top)
        clasp = np.isin(tag0, (5, 8)) & (np.sign(P0[:, 0]) == side) & (P0[:, 1] > -0.2)
        centre = P0[clasp].mean(0)
        x0 = centre[0]
        th = np.radians(np.arange(-60.0, 300.0, 0.75))
        # each angle from the front clasp's (a little under its middle: the clasp covers the strap's end)
        o_mid = np.array([x0, -0.10, 0.012])
        rel = centre - o_mid
        t0 = math.atan2(rel[1], -rel[2]) - 0.04

        def cast(x):
            o = np.array([x, -0.10, 0.012])
            D = np.stack([np.zeros_like(th), np.sin(th), -np.cos(th)], 1)
            k, hit = rays_first(o + D * 0.45, -D, S, ST, 0.45)
            r = np.where(k >= 0, np.linalg.norm(hit - o, axis=1), np.nan)
            ok = np.isfinite(r)   # (a gap, as between the collar and the skin: bridged)
            r[~ok] = np.interp(th[~ok], th[ok], r[ok])
            return r
        # out over the shoulder (the owner on MOJO, 2026-12-15: "the straps painted to their neck"): straight up from the
        # clasp the strap climbed the neck's slope; now it leans out as it rises, STRAP_OUT[sex] by the shoulder's top,
        # over the shoulder's middle, and keeps that line down the back
        r0 = cast(x0)
        y0 = -0.10 + r0 * np.sin(th)
        top0 = th[np.nanargmax(y0)]
        u = np.clip((th - t0) / max(top0 - t0, 1e-3), 0.0, 1.0)
        lean = side * STRAP_OUT[sex] * (u * u * (3 - 2 * u))   # (each angle's sideways step)
        steps = np.linspace(0.0, 1.0, 5)
        f = np.abs(lean) / STRAP_OUT[sex] * (len(steps) - 1)
        i0 = np.clip(np.floor(f).astype(int), 0, len(steps) - 2)
        fr = f - i0
        ar = np.arange(len(th))
        prof = []
        for c in cols:
            rs = np.array([cast(x0 + side * STRAP_OUT[sex] * s + c * STRAP_HALF) for s in steps])
            prof.append(rs[i0, ar] * (1 - fr) + rs[i0 + 1, ar] * fr)
        prof = np.array(prof)
        # the run's envelope: never under any surface within 3 degrees, then eased
        if 1:
            R = np.max(np.stack([np.roll(prof, s, 1) for s in range(-4, 5)]), 0)
        ker = np.exp(-0.5 * (np.arange(-6, 7) / 2.5) ** 2)
        ker /= ker.sum()
        R = np.array([np.convolve(np.pad(r, 6, mode='edge'), ker, 'valid') for r in R])
        R = np.maximum(R, prof)   # (never under)
        # taut (the owner on MOJO, 2026-12-15: "the hoplite shoulder straps are still sitting on the skin"): a strap
        # pulled over the shoulder spans the hollows (above the collarbone, under the shoulder blade) instead of
        # following the skin into them; each edge's run lifted to its convex hull, at most STRAP_TAUT off the surface
        R = np.array([np.minimum(taut(r, th, t0 - 0.05), r + STRAP_TAUT) for r in R])
        R = R + STRAP_LIFT
        # where it ends: on the back at the shoulder blade (12 cm under the shoulder's top), or under the cloak
        ymid = -0.10 + R[len(cols) // 2] * np.sin(th)
        zmid = 0.012 - R[len(cols) // 2] * np.cos(th)
        top = th[np.nanargmax(ymid)]
        t1 = th[(th > top) & (ymid < np.nanmax(ymid) - 0.12) & (zmid > 0)][0]
        if cloak_tris is not None:   # (under the cloak: it stops where the cloak comes within 2 mm of it)
            o = np.array([x0, -0.10, 0.012])
            D = np.stack([np.zeros_like(th), np.sin(th), -np.cos(th)], 1)
            k, hit = rays_first(o + D * 0.45, -D, Pu, cloak_tris, 0.45)
            rc = np.where(k >= 0, np.linalg.norm(hit - o, axis=1), np.inf)
            clash = (th > top) & (rc < R.max(0) + 0.002)
            if clash.any():
                t1 = min(t1, th[clash][0] - 0.03)
        ang = np.linspace(t0, t1, 400)
        Rr = np.array([np.interp(ang, th, r) for r in R])
        la = np.interp(ang, th, lean)
        xyz = np.stack([np.stack([x0 + la + c * STRAP_HALF, -0.10 + r * np.sin(ang),
                                  0.012 - r * np.cos(ang)], 1) for c, r in zip(cols, Rr)])
        # rows evenly along the middle's length
        mid = xyz[len(cols) // 2]
        s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(mid, axis=0), axis=1))])
        want = np.linspace(0, s[-1], rows + 1)
        G = np.stack([np.stack([np.interp(want, s, xyz[i][:, a]) for a in range(3)], 1) for i in range(len(cols))])
        # normals: across x down the run, outward
        acr = np.gradient(G, axis=0)
        dn = np.gradient(G, axis=1)
        n = np.cross(dn, acr)
        out = G - np.array([x0, -0.10, 0.012])
        n *= np.sign((n * out).sum(2, keepdims=True))
        n /= np.linalg.norm(n, axis=2, keepdims=True)
        first = base + sum(len(a) for a in new_p)
        for j in range(rows + 1):
            for i in range(len(cols)):
                new_p.append(plate_point(*G[i, j], *n[i, j], i / (len(cols) - 1), j / rows, 4)[None])
        nc = len(cols)
        tris = []
        for j in range(rows):
            for i in range(nc - 1):
                a = first + j * nc + i
                b, c, d = a + 1, a + nc, a + nc + 1
                tris += [(a, c, b), (b, c, d)]
        tris = np.array(tris)
        e = G[0, 1] - G[0, 0]
        f = G[1, 0] - G[0, 0]
        if np.dot(np.cross(e, f), n[0, 0]) < 0:   # (wound to face out)
            tris = tris[:, [0, 2, 1]]
        new_t.append(tris)
        if level == 0:   # its two edges: STRAP_THICK of leather down from the face, facing out sideways
            first = base + sum(len(a) for a in new_p)
            for e, i in enumerate((0, nc - 1)):
                sd = acr[i] * (1.0 if i else -1.0)
                sd /= np.linalg.norm(sd, axis=1, keepdims=True)
                for j in range(rows + 1):
                    for k, dz in enumerate((0.0, STRAP_THICK)):
                        new_p.append(plate_point(*(G[i, j] - n[i, j] * dz), *sd[j], float(i > 0), j / rows, 4)[None])
            wt = []
            for e in range(2):
                o0 = first + e * (rows + 1) * 2
                for j in range(rows):
                    a = o0 + j * 2
                    b, c, d = a + 1, a + 2, a + 3
                    q = [(a, c, b), (b, c, d)]
                    sd = acr[0 if e == 0 else nc - 1, j] * (1.0 if e else -1.0)
                    if np.dot(np.cross(G[0, j + 1] - G[0, j], -n[0, j]), sd) < 0:
                        q = [(x, z, y) for x, y, z in q]
                    wt += q
            new_t.append(np.array(wt))
        if level or cloak_tris is not None:
            continue
        # the disc at the back end: a gilt dome, near only (under the cloak: none)
        endp, endn = G[len(cols) // 2, -1] - (G[len(cols) // 2, -1] - G[len(cols) // 2, -2]) * 0.6, n[len(cols) // 2, -1]
        seg = 8
        a1 = np.cross(endn, [1.0, 0, 0])
        a1 /= np.linalg.norm(a1)
        a2 = np.cross(endn, a1)
        first = base + sum(len(a) for a in new_p)
        ring = []
        for t, (rad, up) in enumerate(((0.016, -0.0012), (0.0005, 0.0055))):
            for i in range(seg + 1):
                q = 2 * math.pi * i / seg
                dvec = a1 * math.cos(q) + a2 * math.sin(q)
                p = endp + dvec * rad + endn * up
                nn = endn * 0.016 + dvec * 0.0067
                nn /= np.linalg.norm(nn)
                new_p.append(plate_point(*p, *nn, i / seg, t, 5)[None])
        tris = []
        for i in range(seg):
            a, b = first + i, first + i + 1
            c, d = a + seg + 1, b + seg + 1
            tris += [(a, b, c), (c, b, d)]
        tris = np.array(tris)
        P3 = np.concatenate(new_p)[:, :12].copy().view('<f4').reshape(-1, 3)
        t0i = tris[0] - base
        if np.dot(np.cross(P3[t0i[1]] - P3[t0i[0]], P3[t0i[2]] - P3[t0i[0]]), endn) < 0:
            tris = tris[:, [0, 2, 1]]
        new_t.append(tris)
    # their weights (the owner on MOJO, 2026-12-14: "the shoulder straps are not connected correctly"): wholly on the
    # torso, as the plates are, while the shoulder they lie over moves with the collarbone and the arm (THE rig's
    # collarbone glide), a raised arm swallowed the strap's top under the shoulder and an arm across the chest left it
    # standing off the neck in a diagonal. Now each point takes the weights of what lies under it (the fitted bell
    # and the plates: the torso; the shoulder: the suit's own blend there, its collarbone's), smoothed along the strap (STRAP_BLEND), so
    # it runs from the clasp on the torso over the shoulder as the suit beneath it moves, and down the back
    NP = np.concatenate(new_p)
    Q = NP[:, :12].copy().view('<f4').reshape(-1, 3).astype(np.float64)
    WS = np.vstack([Wu, np.eye(9)[np.zeros(len(P0), np.int64)]])
    W = surface_weights(Q, S, ST, WS)
    from scipy.spatial import cKDTree
    d, k = cKDTree(Q).query(Q, min(len(Q), 32))
    g = np.exp(-0.5 * (d / STRAP_BLEND) ** 2)
    W = (W[k] * g[..., None]).sum(1) / g.sum(1, keepdims=True)
    W[:, 0] += W[:, 1] + W[:, 2]   # (the neck's and the head's shares by the collar to the torso: a strap on the shoulder
    W[:, 1:3] = 0                  # doesn't turn with the head)
    pack_weights(NP, W)
    pts = np.vstack([pts, NP])
    tt = np.vstack([tt] + new_t)
    return pts, tt


# the strips apart (the owner, 2026-12-14: "the pteruges leather strips really look like a plastic skirt not separate
# strips"): each leather strip a fifth narrower (a dark gap, the inner ring's black strip, between each two), its own
# length and lean at the hem (mm, outward only: the clearance at full swing kept), and its own tone; its edges darker
STRIP_NARROW = 0.80
STRIP_DROP = np.array([0, -6, 4, -3, 7, -2, 5, -7, 2, -4, 6, -1]) * 0.001
STRIP_LEAN = np.array([2, 5, 1, 4, 6, 0, 3, 5, 1, 6, 2, 4]) * 0.001
STRIP_TONE = np.array([1., .88, .95, .84, .97, .9, .86, 1., .92, .87, .96, .89])


def apart(geom, ids):
    layer = ids.reshape(12, 6, 3)
    P = geom[layer][..., 0:3].astype(np.float64)
    mid = P[:, :, 1:2]
    P[:, :, (0, 2)] = mid + (P[:, :, (0, 2)] - mid) * STRIP_NARROW
    P[..., 1] += STRIP_DROP[:, None, None] * np.clip(np.arange(6) / 3.0, 0, 1)[None, :, None]
    xz = P[..., [0, 2]]
    out = xz / np.linalg.norm(xz, axis=-1, keepdims=True)
    lean = STRIP_LEAN[:, None, None] * (np.arange(6) / 5.0)[None, :, None]
    P[..., 0] += out[..., 0] * lean
    P[..., 2] += out[..., 1] * lean
    for k in range(3):
        geom[layer, k] = P[..., k]
    geom[layer, 9] += lean


def strips_finish(sex):
    """The strips (sections 3, the dark inner ring, and 4, the leather; 5 their studs): his colours; the leather's
    middle and the studs out by up to 6 mm with their swing (at full swing a strip's middle fell behind the lining);
    each strip lit across its width and shaded down its length (the vertex colour's first byte)"""
    name = 'av_bottom_%d_%s' % (LOWER_SKIRT, sex)
    m = read_mdl(os.path.join(ASSETS, name + '.mdl'))
    assert len(m['secs']) == len(m['mats']) == 6
    V = m['V']
    geom = V.view('<f4')[:, :10]   # (a view: the changes land in V)
    for j, look in ((3, STRIP_DARK), (4, STRIP_LEATHER), (5, STUD)):
        m['mats'][j] = finish(m['mats'][j], look)
        a, c, k = m['secs'][j]
        assert k == j
        ids = np.unique(m['I'][a:a + c])
        if j == 4:
            apart(geom, ids)
        if j in (4, 5):
            xz = geom[ids][:, [0, 2]]
            amount = 0.006 * np.clip((geom[ids, 8] - 0.035) / 0.23, 0, 1)
            if j == 4:
                amount *= np.where(np.arange(len(ids)) % 3 == 1, 1., .37)
            xz += xz * (amount / np.linalg.norm(xz, axis=1))[:, None]
            geom[ids, 0], geom[ids, 2] = xz.T
            geom[ids, 9] += amount
        if j == 5:
            continue
        assert len(ids) == 216 and np.all(np.diff(ids) == 1)
        layer = ids.reshape(12, 6, 3)
        xyz = V.view('<f4')[:, 0:3][layer]
        normals = V.view('<f4')[:, 3:6]
        nl = normals[layer]
        lat = xyz[:, :, 2] - xyz[:, :, 0]
        lat /= np.maximum(1e-7, np.linalg.norm(lat, axis=2, keepdims=True))
        nl += lat[:, :, None, :] * np.array([-.18, 0, .18])[None, None, :, None]
        normals[layer] = nl / np.linalg.norm(nl, axis=3, keepdims=True)
        V[layer, 40] = np.rint(np.array([.69, .96, 1., 1., .97, .89])[None, :, None] *
                               np.array([118, 255, 124] if j == 4 else [175, 211, 175])[None, None, :] *
                               (STRIP_TONE[:, None, None] if j == 4 else 1.))
    write_model(os.path.join(ASSETS, name + '.mdl'), m)


def strips_far(sex):
    """Far away, both rings of strips in step: each strip (18 points, 6 rows of 3) as the same few triangles, so no
    diagonal of the back ring spans two folds and shows through the front"""
    name = 'av_bottom_%d_%s' % (LOWER_SKIRT, sex)
    m = read_mdl(os.path.join(ASSETS, name + '.mdl'))
    far = read_lod(os.path.join(ASSETS, name + '.lod'))
    before = sum(p.size for p in far) // 3
    for j in (3, 4):
        a, c, _ = m['secs'][j]
        base = int(m['I'][a:a + c].min())
        strip = [(2, 3, 0), (2, 5, 3)] + ([(5, 9, 3), (5, 11, 9), (11, 15, 9), (11, 17, 15), (15, 17, 16)] if j == 3 else
                                         [(3, 10, 9), (3, 5, 10), (5, 11, 10), (9, 10, 15), (15, 10, 16), (10, 11, 17),
                                          (10, 17, 16)])
        far[j] = np.concatenate([base + k * 18 + np.array(strip).ravel() for k in range(12)])
    # the hips under the strips (crimson, MAIN COLOR) came through them far away (red flecks at 4 m, more so with the
    # gaps between the strips, 2026-12-14): far away, where the two rings of strips wrap them all round, not drawn
    y = m['V'][:, :12].copy().view('<f4').reshape(-1, 3)[:, 1]
    hips = far[0].reshape(-1, 3)
    far[0] = hips[~(y[hips] > -0.64).all(1)].ravel()
    write_lod(os.path.join(ASSETS, name + '.lod'), far, len(m['V']))
    print('  %-18s far %d -> %d triangles (the strips in step)' % (name, before, sum(p.size for p in far) // 3))


# ---------------------------------------------------------------- under a country's colours
# The owner, 2026-11-30: "The hoplite doesn't do really follow country flag colors": its bronze, its leather and the
# helm's shell are colours of their own (av_armor, av_leather), so only the tunic, the gilt and the cloak took a flag's.
# With a country (avatar.cpp drawList: the suits under COUNTRY KIT: MY OUTFIT, the skirt and the helm under any), the game
# draws these copies instead, the same shapes with: the bronze in MAIN (the flag's main colour, as metal), the tunic and
# the cloak in TRIM (its second colour), the gilt TRIM as before; the skirt's leather a dark MAIN (its inner strips stay
# black); the helm's shell MAIN and its horsehair TRIM.
CH_NONE, CH_PRIMARY, CH_SECONDARY = 0, 1, 2


def is_bronze(mat):   # (the bronze, or the plated suits' steel shell)
    tint = struct.unpack_from('<4f', mat, 4)
    return channel(mat) == CH_NONE and any(abs(tint[0] - r) < 0.004 and abs(tint[2] - b) < 0.004
                                           for r, b in ((0.045, 0.052), (STEEL[0][0], STEEL[0][2])))


def is_leather(mat):   # (the strips' leather, as imported or in astrobleem's colour)
    tint = struct.unpack_from('<4f', mat, 4)
    return channel(mat) == CH_NONE and any(abs(tint[0] - r) < 0.01 and abs(tint[1] - g) < 0.01
                                           for r, g in ((0.11, 0.065), (STRIP_LEATHER[0][0], STRIP_LEATHER[0][1])))


def recoloured(mat, ch, k):
    b = bytearray(mat)
    struct.pack_into('<4f', b, 4, k, k, k, 1.0)
    flags = struct.unpack_from('<I', b, 40)[0]
    struct.pack_into('<I', b, 40, (flags & ~0xF00) | (ch << 8))
    return bytes(b)


def kit_copy(src, dst, rule, extra=('.swish', '.swing', '.lod')):
    m = read_mdl(os.path.join(ASSETS, src + '.mdl'))
    m['mats'] = [rule(mat) for mat in m['mats']]
    write_model(os.path.join(ASSETS, dst + '.mdl'), m)   # (every vertex kept: a .lod's far rows may use ones the near list doesn't)
    for e in extra:
        if os.path.exists(os.path.join(ASSETS, src + e)):
            shutil.copyfile(os.path.join(ASSETS, src + e), os.path.join(ASSETS, dst + e))


def country_versions(sex):
    def suit(mat):
        if is_bronze(mat):
            return recoloured(mat, CH_PRIMARY, 0.85)
        if channel(mat) == CH_PRIMARY:   # (the tunic, its darker hems, the cloak)
            return recoloured(mat, CH_SECONDARY, struct.unpack_from('<f', mat, 4)[0])
        return mat
    for s in (SUIT_CUIRASS, SUIT_CLOAK):
        kit_copy('av_top_%d_%s' % (s, sex), 'av_top_%dc_%s' % (s, sex), suit)
    kit_copy('av_bottom_%d_%s' % (LOWER_SKIRT, sex), 'av_bottom_%dc_%s' % (LOWER_SKIRT, sex),
             lambda mat: recoloured(mat, CH_PRIMARY, 0.6) if is_leather(mat) else mat)
    kit_copy('av_gear_%d_%s' % (GEAR_HELM, sex), 'av_gear_%dc_%s' % (GEAR_HELM, sex),
             lambda mat: recoloured(mat, CH_PRIMARY, 0.85) if is_bronze(mat) else mat, extra=())
    kit_copy('av_gear_%da_%s' % (GEAR_HELM, sex), 'av_gear_%dac_%s' % (GEAR_HELM, sex),
             lambda mat: recoloured(mat, CH_SECONDARY, 1.0) if channel(mat) == CH_PRIMARY else mat)


if __name__ == '__main__':
    main()
