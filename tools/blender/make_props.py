"""Project Arena props, each authored in the frame the app attaches it to (Blender: X right, Y forward, Z up).

  projectile / projectile_shell  ball space, metres; the plasma sphere is 8 cm (the app scales it to the 10 cm ball)
  spawner                        floor space, pad top at 3 cm
  strikezone                     ring in the court's cross-section plane (app YZ = Blender YZ? -> axis X), r 0.75
  lancer / ctlhand / knuckleguard grip frame (+X right, +Z thumb up, +Y forward); the knuckle guard matches the
                                 bumper box (centre (-0.022, 0.137, 0.010), half (0.064, 0.029, 0.048) here)
  shield                         shield frame: plate in X (+-0.20) by Y (+-0.32), thin along Z
  gauntlet_4..7_*                the grapple gauntlets, in the grip frame (see grapple())
  grapple_beam / grapple_flare   the grapple's plasma, in their own unit frames
  guitar                         AIR GUITAR's hologram, in its own frame (see guitar())
  head                           head frame: eyes at the origin, looking +Y
  torso                          body frame: origin on the floor under the head, facing +Y

tools/build_open_assets.py converts each to the app's model space (tools/frames.py).
Run: blender -b --factory-startup -P tools/blender/make_props.py -- build/open_src/props.npz
"""
import math
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bmesh  # noqa: E402
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Euler, Matrix, Vector  # noqa: E402

import common  # noqa: E402
import ctlhand_spec  # noqa: E402
import live_hand_spec  # noqa: E402
import classic_gauntlet  # noqa: E402


def ball(b):
    b.sphere('ball_plasma', (0, 0, 0), 0.08, segs=40, rings=20, uv_scale=(2, 1))   # veins tile twice around


def shell(b):
    """Three hair-thin glowing filament orbits (one solid, two dashed) with tiny sparks: they spin with the ball."""
    for k, (tilt, yaw) in enumerate(((0, 0), (62, 0), (62, 120))):
        R = Matrix.Rotation(math.radians(yaw), 4, 'Z') @ Matrix.Rotation(math.radians(tilt), 4, 'X')
        tmp = bmesh.new()
        segs, tsegs, rr, r = 96, 4, 0.097, 0.0011
        rings = []
        for i in range(segs):
            a = 2 * math.pi * i / segs
            row = []
            for j in range(tsegs):
                bb = 2 * math.pi * j / tsegs
                q = rr + r * math.cos(bb)
                row.append(tmp.verts.new(R @ Vector((q * math.cos(a), q * math.sin(a), r * math.sin(bb)))))
            rings.append(row)
        for i in range(segs):
            if k > 0 and (i // 6) % 3 == 2:
                continue
            for j in range(tsegs):
                tmp.faces.new((rings[i][j], rings[(i + 1) % segs][j], rings[(i + 1) % segs][(j + 1) % tsegs],
                               rings[i][(j + 1) % tsegs]))
        b.add_bmesh(tmp, 'ball_filament', smooth=True)
        for n in range(2):
            a = 2 * math.pi * (n + 0.3 * k) / 2
            q = R @ Vector((rr * math.cos(a), rr * math.sin(a), 0))
            b.sphere('ball_spark', tuple(q), 0.0035, segs=8, rings=5)


def spawner(b):
    b.cylinder('pad_metal', (0, 0, 0.012), 0.24, 0.024, segs=64, smooth=False)
    b.cylinder('pad_rim', (0, 0, 0.026), 0.245, 0.006, segs=64, radius2=0.235, smooth=False)
    for r_in, r_out in ((0.205, 0.215), (0.15, 0.158), (0.095, 0.101)):
        b.ring('pad_glow', (0, 0, 0.0305), r_in, r_out, 0.003, segs=96)
    for k in range(12):   # radial tick marks
        a = 2 * math.pi * k / 12
        c = Vector((math.cos(a), math.sin(a), 0)) * 0.18
        b.box('pad_glow', (c.x, c.y, 0.0302), (0.024, 0.006, 0.003), rot=Matrix.Rotation(a, 3, 'Z'))
    b.sphere('pad_lens', (0, 0, 0.026), 0.05, segs=24, rings=8, scale=(1, 1, 0.25))


def strikezone(b):
    b.disc('zone_holo', (0, 0, 0), 0.75, segs=96, axis='X')
    b.disc('zone_holo', (0, 0, 0), 0.75, segs=96, axis='X', flip=True)
    b.torus('zone_edge', (0, 0, 0), 0.735, 0.006, segs=128, tsegs=6, axis='X')


def _frame_box(b, mat, center, size, frame, bevel=0.0, segments=2):
    b.box(mat, tuple(center), size, bevel=bevel, segments=segments, rot=frame)


def _capsule(b, mat, a, c, r, segs=12):
    a, c = Vector(a), Vector(c)
    d = c - a
    rot = d.to_track_quat('Z', 'Y').to_matrix().to_4x4()
    tmp = bmesh.new()
    bmesh.ops.create_cone(tmp, cap_ends=False, segments=segs, radius1=r, radius2=r, depth=d.length)
    bmesh.ops.transform(tmp, matrix=Matrix.Translation((a + c) / 2) @ rot, verts=tmp.verts)
    b.add_bmesh(tmp, mat, smooth=True)
    b.sphere(mat, tuple(a), r, segs=segs, rings=6)
    b.sphere(mat, tuple(c), r, segs=segs, rings=6)


def _shaped(b, mat, center, scale, frame, kind='sphere', segs=28, rings=14, depth=1.0, r1=1.0, r2=1.0, smooth=True):
    tmp = bmesh.new()
    if kind == 'sphere':
        bmesh.ops.create_uvsphere(tmp, u_segments=segs, v_segments=rings, radius=1.0)
    else:
        bmesh.ops.create_cone(tmp, cap_ends=True, segments=segs, radius1=r1, radius2=r2, depth=depth)
    bmesh.ops.scale(tmp, vec=scale, verts=tmp.verts)
    bmesh.ops.transform(tmp, matrix=Matrix.Translation(center) @ frame.to_4x4(), verts=tmp.verts)
    b.add_bmesh(tmp, mat, smooth=smooth)


def lancer(b):
    """The player's hand: a modern VR controller held in an armoured knuckle-guard gauntlet glove.
    Grip frame (Blender: X right, Y = aim forward, Z up), origin = handle centroid. The handle axis is tilted 60 deg
    from the aim ray (OpenXR aim vs grip), so it points up-forward: U = (0, 0.5, 0.866)."""
    U = Vector((0, 0.5, 0.866))
    F = Vector((0, 0.866, -0.5))
    R = Vector((1, 0, 0))
    fr = Matrix((R, F, U)).transposed()          # local (x=R, y=F, z=U) -> grip

    def P(r, f, u):
        return R * r + F * f + U * u

    # ---- controller: tapered handle, rounded head with face plate, thumbstick, two buttons, trigger
    _shaped(b, 'ctrl_body', P(0, 0, -0.008), (1, 1, 1), fr, kind='cone', segs=24, depth=0.10, r1=0.0175, r2=0.0205)
    b.sphere('ctrl_body', tuple(P(0, 0, -0.058)), 0.0175, segs=20, rings=8)
    head = P(0.0, 0.008, 0.058)
    _shaped(b, 'ctrl_body', head, (0.031, 0.037, 0.021), fr)
    face = head + U * 0.0185
    _shaped(b, 'ctrl_face', face, (1.0, 1.15, 1.0), fr, kind='cone', depth=0.003, r1=0.026, r2=0.024, smooth=False)
    _shaped(b, 'ctrl_button', face + F * -0.008 + R * -0.006 + U * 0.004, (1, 1, 1), fr, kind='cone', segs=18,
            depth=0.008, r1=0.009, r2=0.0085)
    for off in (P(0.010, 0.012, 0.0025), P(0.003, 0.022, 0.0025)):
        _shaped(b, 'ctrl_button', face + off, (1, 1, 1), fr, kind='cone', segs=14, depth=0.003, r1=0.0045, r2=0.0045)
    trig = Matrix.Rotation(math.radians(-25), 3, 'X')
    _frame_box(b, 'ctrl_button', P(0, 0.034, 0.040), (0.014, 0.012, 0.026), fr @ trig, bevel=0.004)

    # ---- glove: fist mass, four curled fingers across the front, thumb on the face
    _shaped(b, 'glove', P(0.006, 0.010, -0.006), (0.044, 0.036, 0.050), fr)
    for k, u in enumerate((0.026, 0.006, -0.014, -0.032)):
        _capsule(b, 'glove', P(0.034, 0.030, u), P(-0.030 + 0.004 * k, 0.040, u - 0.004), 0.0118 - 0.0006 * k)
        _capsule(b, 'glove', P(-0.030 + 0.004 * k, 0.040, u - 0.004), P(-0.036, 0.010, u - 0.006), 0.0105 - 0.0005 * k)
    _capsule(b, 'glove', P(-0.034, -0.004, 0.022), P(-0.012, 0.004, 0.064), 0.0115)
    _capsule(b, 'glove', P(-0.012, 0.004, 0.064), P(-0.004, 0.0, 0.080), 0.0105)

    # ---- gauntlet armour: back-of-hand plate with a neon strip, knuckle bar, wrist cuff, short bracer
    _frame_box(b, 'gaunt_shell', P(0.047, 0.004, -0.004), (0.012, 0.058, 0.078), fr, bevel=0.005)
    _frame_box(b, 'gaunt_glow', P(0.0535, 0.004, -0.004), (0.0015, 0.008, 0.06), fr)
    _frame_box(b, 'gaunt_shell', P(0.003, 0.054, -0.004), (0.078, 0.010, 0.072), fr, bevel=0.004)
    _frame_box(b, 'gaunt_glow', P(0.003, 0.0595, -0.004), (0.06, 0.0015, 0.004), fr)
    wrist = Vector((0.004, -0.050, -0.040))
    b.torus('gaunt_shell', tuple(wrist), 0.040, 0.0075, segs=32, tsegs=8, axis='Y')
    b.torus('gaunt_glow', tuple(wrist + Vector((0, -0.006, 0))), 0.0415, 0.0022, segs=40, tsegs=4, axis='Y')
    _shaped(b, 'gaunt_dark', wrist + Vector((0, -0.045, -0.004)), (1, 1, 1), Matrix.Rotation(math.pi / 2, 3, 'X'),
            kind='cone', segs=24, depth=0.08, r1=0.037, r2=0.033)


def ctlhand(b):
    """THE CONTROLLER IN YOUR HAND (0.3.28): the glove round a real controller's model, in the lancer's frame, for the
    CONTROLLER gauntlet when the game draws the headset's own controller in it (app/src/main.cpp drawGauntlet: the
    controller's grip frame 60 degrees up from the aim, 4 cm up its handle and 0.8 cm toward the fingers). The lancer's
    armour (back plate, knuckle plate, wrist ring, bracer) is drawn with it; its controller and its fist are not (the
    owner, 2026-12-02: "fix the big sausage fingers and hands on there, those models are wrong for the application now").
    A hand's proportions: a slim palm along the handle's side under the back plate; the fingers are their own models
    (ctlhand_f0..f4, ctlhand_finger: bent by the game with the trigger and the grip), the index finger curled on the
    trigger, the other three round the handle with the middle finger's tip on the grip button, the thumb along the face
    onto the stick. Fitted round the Quest Touch Plus (its handle in this frame: r -0.005..0.026, f -0.014..0.027,
    u -0.033..0.04; the trigger in front under the head, u 0.05..0.08; the stick's top at u 0.081), each bone clear of
    it by 0.5-7 mm."""
    U = Vector((0, 0.5, 0.866))
    F = Vector((0, 0.866, -0.5))
    R = Vector((1, 0, 0))
    fr = Matrix((R, F, U)).transposed()

    def P(r, f, u):
        return R * r + F * f + U * u

    m = 'glove'
    # the palm along the handle's side (the back of the hand under the back plate), its heel under the handle's end; the
    # wrist from the heel through the lancer's wrist ring into its bracer
    _shaped(b, m, P(0.036, 0.004, 0.012), (0.0105, 0.027, 0.043), fr, segs=24, rings=14)
    _shaped(b, m, P(0.020, -0.013, -0.034), (0.019, 0.017, 0.020), fr, segs=20, rings=12)
    # the web between the thumb and the index finger, over the back of the handle under the head
    _shaped(b, m, P(0.026, -0.010, 0.036), (0.012, 0.018, 0.016), fr, segs=20, rings=12)
    # the ball of the thumb behind the handle, from the heel to the web: the palm's, so the thumb reads from its knuckle
    _shaped(b, m, P(0.027, -0.024, 0.014), (0.015, 0.014, 0.032), fr, segs=20, rings=12)
    _tube(b, m, [P(0.016, -0.012, -0.040), P(0.004, -0.023, -0.060), P(0.004, -0.049, -0.075)], (0.020, 0.025, 0.027),
          segs=20)
    # the fingers: ctlhand_f0..f4 (ctlhand_finger), their joints in ctlhand_spec.py


# ---------------------------------------------------------------- armoured fists (GAUNTLET builder option)
def _orient(a, c, wdir, outward):
    """Axes for a box from a to c: y along c - a, x across (toward wdir), z = thickness, turned to `outward`."""
    a, c = Vector(a), Vector(c)
    y = (c - a)
    ln = y.length
    y.normalize()
    w = Vector(wdir)
    x = w - y * w.dot(y)
    x.normalize()
    z = x.cross(y)
    if z.dot(Vector(outward)) < 0:
        x, z = -x, -z
    return Matrix((x, y, z)).transposed(), ln, x, y, z


def _seg(b, mat, a, c, width, thick, wdir, outward, lift=0.0, grow=0.0, bevel=0.003, segments=2):
    rot, ln, x, y, z = _orient(a, c, wdir, outward)
    center = (Vector(a) + Vector(c)) / 2 + z * lift
    b.box(mat, tuple(center), (width, max(0.004, ln + grow), thick), bevel=bevel, segments=segments, rot=rot)
    return center, x, y, z


def _tube(b, mat, pts, r, segs=6, closed=False, up=None, smooth=True):
    """A round tube along a polyline; r: one radius or one per point. up: a fixed reference for the ring frames
    (closed loops round an axis), else parallel transport."""
    pts = [Vector(q) for q in pts]
    n = len(pts)
    rs = list(r) if hasattr(r, '__len__') else [r] * n
    tmp = bmesh.new()
    rings, prev = [], None
    for i, q in enumerate(pts):
        t = (pts[(i + 1) % n] - pts[i - 1]) if closed else (pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)])
        t.normalize()
        ref = Vector(up) if up is not None else (prev if prev is not None else
                                                (Vector((0, 0, 1)) if abs(t.z) < 0.9 else Vector((1, 0, 0))))
        nn = (ref - t * ref.dot(t)).normalized()
        prev = nn
        bb = t.cross(nn)
        rings.append([tmp.verts.new(q + (nn * math.cos(2 * math.pi * k / segs) + bb * math.sin(2 * math.pi * k / segs)) * rs[i])
                      for k in range(segs)])
    for i in range(n if closed else n - 1):
        r0, r1 = rings[i], rings[(i + 1) % n]
        for k in range(segs):
            tmp.faces.new((r0[k], r0[(k + 1) % segs], r1[(k + 1) % segs], r1[k]))
    b.add_bmesh(tmp, mat, smooth=smooth)


# STRIKER's flutes (0.3.29): broad, low ridges, 4.5 mm wide and 1.3 mm high, fading into the back plate at both ends.
# They were thin round tubes 1.2 mm across whose highlights, a pixel wide, popped as the head moved: from a before/after
# of the tubes, 0.9 mm and 1.3 mm ridges, the owner, 2026-12-05: "stronger" (the popping on them 333 -> 89 pixels)
FLUTE_W, FLUTE_H = 0.0045, 0.0013


def _ridge(b, mat, pts, nrms, w, h, segs=10, sink=0.00005, fade=0.18):
    """A low ridge along a polyline on a surface (its normal at each point in nrms): across it half a cosine, w wide
    and h high, its edges a hair under the surface so it rises from it without a seam; along it, it fades into the
    surface over its first and last 'fade' of its length (no open ends). Broad and low, its shine moves smoothly
    across it: a thin round tube's narrow highlight pops from pixel to pixel as the head moves."""
    pts = [Vector(q) for q in pts]
    n = len(pts)
    tmp = bmesh.new()
    rows = []
    for i, q in enumerate(pts):
        t = (pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]).normalized()
        nn = Vector(nrms[i])
        nn = (nn - t * nn.dot(t)).normalized()
        a = t.cross(nn)   # (across: a x t = nn, so the faces below face out)
        s_ = i / (n - 1)
        e = min(1.0, s_ / fade, (1.0 - s_) / fade)
        e = e * e * (3 - 2 * e)
        row = []
        for k in range(segs + 1):
            s = -1 + 2 * k / segs
            row.append(tmp.verts.new(q + a * (w * 0.5 * s) + nn * (h * e * 0.5 * (1 + math.cos(math.pi * s)) - sink)))
        rows.append(row)
    for i in range(n - 1):
        for k in range(segs):
            tmp.faces.new((rows[i][k], rows[i][k + 1], rows[i + 1][k + 1], rows[i + 1][k]))
    b.add_bmesh(tmp, mat, smooth=True)


def ctlhand_finger(f):
    """THE CONTROLLER IN YOUR HAND: one of the glove's fingers (0 index .. 3 little, 4 the thumb; ctlhand_spec.py), its own
    model so the game can bend it at its joints (tools/build_open_assets.py: three bones, ctlhand.rig). One closed
    surface through its joints, eased round each bend (a cardinal spline, tension 0.5), with a finger's shape rather than
    a tube's (the owner, 2026-12-02: "the fingers were pretty sausage-y and fake feeling"): a little flatter on the pad
    side than across (ctlhand_spec.FLAT), tapering to the tip, a little narrower halfway along each bone than at its
    joints (4%), and the tip a rounded pad a little longer than it is wide; its knuckle end rounded into the palm."""
    def make(b):
        pts, rs = ctlhand_spec.FINGERS[f]
        J = [Vector(ctlhand_spec.P(*q)) for q in pts]
        n = len(J)
        lat0 = Vector(ctlhand_spec.bend_axis([tuple(q) for q in J]))
        m = [(J[min(i + 1, n - 1)] - J[max(i - 1, 0)]) * (0.5 / (1 if i in (0, n - 1) else 2)) for i in range(n)]
        sub, segs = 6, 18
        cen, rad = [], []
        for i in range(n - 1):
            for k in range(sub + (1 if i == n - 2 else 0)):
                t = k / sub
                h = (2 * t ** 3 - 3 * t ** 2 + 1, t ** 3 - 2 * t ** 2 + t, -2 * t ** 3 + 3 * t ** 2, t ** 3 - t ** 2)
                cen.append(J[i] * h[0] + m[i] * h[1] + J[i + 1] * h[2] + m[i + 1] * h[3])
                rad.append((rs[i] + (rs[i + 1] - rs[i]) * t) * (1 - 0.04 * math.sin(math.pi * t)))
        tmp = bmesh.new()

        def frame(i):
            t = (cen[min(i + 1, len(cen) - 1)] - cen[max(i - 1, 0)]).normalized()
            lat = (lat0 - t * lat0.dot(t)).normalized()
            return t, lat, t.cross(lat)

        def ring(c, t, lat, dep, r, scale=1.0):
            return [tmp.verts.new(c + (lat * math.cos(2 * math.pi * k / segs) +
                                       dep * (ctlhand_spec.FLAT * math.sin(2 * math.pi * k / segs))) * (r * scale))
                    for k in range(segs)]
        rings = []
        t0, lat, dep = frame(0)
        for a in range(4, 0, -1):   # the knuckle's end, rounded back into the palm
            al = math.pi / 2 * a / 5
            rings.append(ring(cen[0] - t0 * (rad[0] * 0.9 * math.sin(al)), t0, lat, dep, rad[0], math.cos(al)))
        first = tmp.verts.new(cen[0] - t0 * (rad[0] * 0.9))
        for i in range(len(cen)):
            t, lat, dep = frame(i)
            rings.append(ring(cen[i], t, lat, dep, rad[i]))
        t1, lat, dep = frame(len(cen) - 1)
        for a in range(1, 6):        # the tip: a pad a little longer than it is wide
            al = math.pi / 2 * a / 6
            rings.append(ring(cen[-1] + t1 * (rad[-1] * 1.12 * math.sin(al)), t1, lat, dep, rad[-1], math.cos(al)))
        last = tmp.verts.new(cen[-1] + t1 * (rad[-1] * 1.12))
        for r0, r1 in zip(rings, rings[1:]):
            for k in range(segs):
                tmp.faces.new((r0[k], r0[(k + 1) % segs], r1[(k + 1) % segs], r1[k]))
        for k in range(segs):
            tmp.faces.new((first, rings[0][(k + 1) % segs], rings[0][k]))
            tmp.faces.new((last, rings[-1][k], rings[-1][(k + 1) % segs]))
        bmesh.ops.recalc_face_normals(tmp, faces=tmp.faces)
        b.add_bmesh(tmp, 'glove', smooth=True)
    return make


def _slab(b, mat, outer, inner, closed=False):
    """A plate between two point grids [i][j] (i along, j across): smooth faces outside and inside, flat rims on
    the open edges (separate vertices, so the faces keep crisp edges)."""
    ni, nj = len(outer), len(outer[0])
    jj = nj if closed else nj - 1
    o00, o01, o10 = Vector(outer[0][0]), Vector(outer[0][1]), Vector(outer[1][0])
    flip = (o01 - o00).cross(o10 - o00).dot(Vector(outer[0][0]) - Vector(inner[0][0])) < 0

    def grid(G, fl):
        tmp = bmesh.new()
        V = [[tmp.verts.new(Vector(G[i][j])) for j in range(nj)] for i in range(ni)]
        for i in range(ni - 1):
            for j in range(jj):
                q = (V[i][j], V[i][(j + 1) % nj], V[i + 1][(j + 1) % nj], V[i + 1][j])
                tmp.faces.new(q[::-1] if fl else q)
        return tmp
    b.add_bmesh(grid(outer, flip), mat, smooth=True)
    b.add_bmesh(grid(inner, not flip), mat, smooth=True)
    if closed:
        loops = [[(0, j) for j in range(nj)] + [(0, 0)], [(ni - 1, j) for j in range(nj)] + [(ni - 1, 0)]]
    else:
        loops = [[(0, j) for j in range(nj)] + [(i, nj - 1) for i in range(1, ni)] +
                 [(ni - 1, j) for j in range(nj - 2, -1, -1)] + [(i, 0) for i in range(ni - 2, -1, -1)]]
    cen = Vector()
    for row in outer:
        for q in row:
            cen += Vector(q)
    cen /= ni * nj
    tmp = bmesh.new()
    for lp in loops:
        for (i0, j0), (i1, j1) in zip(lp[:-1], lp[1:]):
            A, B = Vector(outer[i0][j0]), Vector(outer[i1][j1])
            C, D = Vector(inner[i1][j1]), Vector(inner[i0][j0])
            if (A - B).length < 1e-7:
                continue
            q = [A, B, C, D]
            if (B - A).cross(D - A).dot((A + B + C + D) / 4 - cen) < 0:
                q = q[::-1]
            tmp.faces.new([tmp.verts.new(v) for v in q])
    b.add_bmesh(tmp, mat, smooth=False)


def _lame(b, mat, a, c, rad, arc, thick, outward, n_arc=8, n_len=2, r_end=None, ease=1.0, point=0.0, closed=False,
          bulge=0.0):
    """A curved armour plate wrapped round the axis a -> c: radius rad (r_end at c, eased), covering `arc` radians
    centred on the `outward` side (closed: all round), `thick` thick inward. point: the far edge drawn out to a point
    on the outward side (gothic). bulge: radius added mid-length (domed). Returns the outer grid [i][j]."""
    a, c = Vector(a), Vector(c)
    y = c - a
    L = y.length
    y.normalize()
    z = Vector(outward) - y * Vector(outward).dot(y)
    z.normalize()
    x = y.cross(z)
    r1 = rad if r_end is None else r_end
    nj = n_arc if closed else n_arc + 1
    outer, inner = [], []
    for i in range(n_len + 1):
        t = i / n_len
        r = rad + (r1 - rad) * t ** ease + bulge * math.sin(math.pi * t)
        ro, ri = [], []
        for j in range(nj):
            th = (2 * math.pi * j / n_arc) if closed else (-0.5 + j / n_arc) * arc
            ext = point * max(0.0, math.cos(th)) ** 3 * t ** 2 if point else 0.0
            d = z * math.cos(th) + x * math.sin(th)
            base = a + y * (L * t + ext)
            ro.append(base + d * r)
            ri.append(base + d * (r - thick))
        outer.append(ro)
        inner.append(ri)
    _slab(b, mat, outer, inner, closed=closed)
    return outer


def _spike(b, mat, base, direction, r, h, segs=4):
    """A gadling: a small pyramid standing on `base`, pointing along `direction`."""
    d = Vector(direction).normalized()
    tmp = bmesh.new()
    bmesh.ops.create_cone(tmp, cap_ends=True, segments=segs, radius1=r, radius2=0.0002, depth=h)
    q = d.to_track_quat('Z', 'Y').to_matrix().to_4x4()
    bmesh.ops.transform(tmp, matrix=Matrix.Translation(Vector(base) + d * (h / 2)) @ q, verts=tmp.verts)
    b.add_bmesh(tmp, mat, smooth=False)


WRIST_TILT = math.radians(30.0)   # plate gauntlets: the cuff turned up from straight back (see gauntlet())
# and swung 32 deg about the catalog camera's line of sight (owner's edit of P10 / P11, 2026-10-17: the bell higher)
WRIST_SWING = math.radians(32.0)
WRIST_SWING_AXIS = (-0.502, 0.772, 0.390)
# the wrist joint sat 4 cm under the middle of the fist, so the forearm's line passed below it (a cocked look): the
# wrist pieces are raised this much (owner's cut-and-moved hands, 2026-10-17)
WRIST_RAISE = 0.045


def gauntlet(b_out, style, part='all', plate_mat=None, trim_mat=None):
    """A medieval plate gauntlet closed round the (hidden) controller, in the lancer's grip frame: overlapping lames
    on every finger with domed joint plates, a knuckle plate, a plate over the back of the hand and a flared bell cuff
    with rolled edges, over a leather glove. style: 0 STRIKER (gothic: fluted back plate, pointed finger tips and cuff,
    small gadlings), 1 TITAN (heavy: thick plates, a raised ridge, spiked knuckles, wide cuff), 2 PHANTOM (sleek:
    thin plates, glowing inlays).
    part: 'all', 'hand' (without the wrist pieces) or 'cuff' (the wrist pieces alone): the app draws the cuff on its
    own so the developer tuning tool can move it against the hand (app/src/main.cpp, TUNING > WRIST CUFF)."""
    b = b_out if part != 'cuff' else common.Builder('_hand_unused')
    U = Vector((0, 0.5, 0.866))
    F = Vector((0, 0.866, -0.5))
    R = Vector((1, 0, 0))

    def P(r, f, u):
        return R * r + F * f + U * u

    def radial(q):   # away from the handle axis
        return (q - U * U.dot(q)).normalized()
    plate, trim = plate_mat or 'gaunt_shell', trim_mat or 'gaunt_trim'
    core = 'gaunt_dark' if style == 2 else 'glove'
    heavy = style == 1
    t_pl = (0.0016, 0.0024, 0.0012)[style]
    edge = (0.0013, 0.0019, 0.0010)[style]
    fr = Matrix((R, F, U)).transposed()
    # the leather glove: a rounded palm from the wrist to the knuckles (the handle passes through it), the thumb's root
    _shaped(b, core, P(0.016, -0.014, -0.003), (0.020, 0.032, 0.027), fr, segs=20, rings=12)
    # a dark grip closed in the fist (where the controller's handle is), capped flush with the fist
    _shaped(b, 'gaunt_dark', P(0, 0, 0.000), (1, 1, 1), fr, kind='cone', segs=20, depth=0.068, r1=0.0160, r2=0.0160)
    for uu in (-0.034, 0.034):
        _shaped(b, 'gaunt_dark', P(0, 0, uu), (1, 1, 1), fr, kind='cone', segs=20, depth=0.003, r1=0.0168, r2=0.0168)

    # ---- fingers: a leather core, two overlapping lames on the first two phalanges, one on the tip, domed joints
    us = (0.031, 0.011, -0.009, -0.027)
    ws = (0.0185, 0.0192, 0.0180, 0.0158)
    ls = (1.0, 1.06, 1.0, 0.86)
    knuckles = []
    for k in range(4):
        u, w, sc = us[k], ws[k], ls[k]
        mcp = Vector((0.034, 0.030))
        pip = mcp + Vector((-0.036, 0.024)) * sc
        dip = pip + Vector((-0.028, -0.016)) * sc
        tip = dip + Vector((-0.004, -0.020)) * sc
        pts = [P(q.x, q.y, u - 0.0015 * i) for i, q in enumerate((mcp, pip, dip, tip))]
        knuckles.append(pts[0])
        rc = w * 0.44
        rcs = (rc, rc * 0.95, rc * 0.88, rc * 0.80)
        _tube(b, core, pts, rcs, segs=8)
        for i in range(3):
            a_, c_ = pts[i], pts[i + 1]
            out = radial((a_ + c_) / 2)
            rr = rcs[i] + 0.0009 + (0.0006 if heavy else 0.0)
            spans = (((0.06, 0.40), (0.34, 0.68), (0.62, 1.02)), ((0.02, 0.54), (0.47, 1.02)), ((0.02, 1.0),))[i]
            for t0, t1 in spans:   # narrow scales over the back of the finger, each a step proud of the next
                tip_pt = 0.0065 if (i == 2 and style == 0) else 0.0
                _lame(b, plate, a_ + (c_ - a_) * t0, a_ + (c_ - a_) * t1, rr + 0.0017, math.radians(150), t_pl, out,
                      n_arc=6, n_len=2, r_end=rr, point=tip_pt)
        if style != 0:
            b.sphere(plate, tuple(pts[3]), rcs[3] + 0.0011, segs=10, rings=6)
        else:
            b.sphere(core, tuple(pts[3]), rcs[3], segs=8, rings=5)

    # ---- knuckle plate across the four knuckles (round an axis through the hand, parallel to the handle)
    kc = P(0.008, 0.004, 0.0)
    kdir = (R * 0.70 + F * 0.71).normalized()
    krad = (0.0475, 0.0505, 0.0465)[style]
    ko = _lame(b, plate, kc + U * -0.035, kc + U * 0.041, krad, math.radians((34, 40, 30)[style]), t_pl * 1.4, kdir,
               n_arc=5, n_len=10, bulge=0.0025)
    for col in (0, -1):   # rolled edges
        _tube(b, trim, [row[col] for row in ko], edge, segs=6)
    for q in knuckles:
        on = kc + U * U.dot(q - kc)
        d = (q - on).normalized()
        base = on + d * (krad + 0.0025 * math.sin(math.pi * (U.dot(q - kc) + 0.035) / 0.076) - 0.0005)
        if style == 0:
            _spike(b, trim, base, d, 0.0042, 0.0075)
        elif style == 1:
            _spike(b, trim, base, d, 0.0060, 0.0130)
    if style == 2:
        _tube(b, 'gaunt_glow', [row[2] + (row[2] - kc - U * U.dot(row[2] - kc)).normalized() * 0.0006 for row in ko],
              0.0008, segs=4)

    # ---- plate over the back of the hand, curving up into the knuckle plate
    nf, nu_ = 7, 8
    f0, f1, ua, ub = -0.046, 0.022, -0.036, 0.040
    def r_back(fn, un):
        return 0.0372 + (0.0078 if heavy else 0.0064) * (1 - un * un) - 0.0012 * fn * fn + 0.0080 * max(0.0, fn) ** 2.2
    outer, inner = [], []
    for i in range(nf + 1):
        fn = 2 * i / nf - 1
        f = f0 + (f1 - f0) * i / nf
        ro, ri = [], []
        for j in range(nu_ + 1):
            un = 2 * j / nu_ - 1
            uu = ua + (ub - ua) * j / nu_
            r = r_back(fn, un)
            ro.append(P(r, f, uu))
            ri.append(P(r - t_pl * 1.3, f, uu))
        outer.append(ro)
        inner.append(ri)
    _slab(b, plate, outer, inner)
    _tube(b, trim, outer[0], edge * 1.2, segs=6)                      # rolled wrist edge
    um, uh = (ua + ub) / 2, (ub - ua) / 2
    if style == 0:   # gothic fluting fanning out from the wrist: broad, low ridges (_ridge)
        def on_plate(fn, uu):
            return P(r_back(fn, (uu - um) / uh), f0 + (f1 - f0) * (fn + 1) / 2, uu)
        for un in (-0.55, 0.0, 0.55):
            line, nrm = [], []
            for i in range(17):
                fn = -0.9 + 1.6 * i / 16
                uu = um + uh * un * (0.55 + 0.45 * (fn + 1) / 2)
                nv = (on_plate(fn + 0.01, uu) - on_plate(fn - 0.01, uu)).cross(on_plate(fn, uu + 0.0005) -
                                                                              on_plate(fn, uu - 0.0005))
                line.append(on_plate(fn, uu))
                nrm.append(nv if nv.dot(R) > 0 else -nv)
            _ridge(b, plate, line, nrm, FLUTE_W, FLUTE_H)
    elif style == 1:   # a raised central ridge and rivets
        _tube(b, plate, [P(r_back(fn, 0) + 0.0006, f0 + (f1 - f0) * (fn + 1) / 2, um) for fn in np.linspace(-0.92, 0.7, 9)],
              0.0022, segs=6)
        for fn in (-0.75, 0.35):
            for un in (-0.78, 0.78):
                b.sphere(trim, tuple(P(r_back(fn, un), f0 + (f1 - f0) * (fn + 1) / 2, um + uh * un)), 0.0024, segs=8, rings=4)
    else:            # glowing inlays
        for un in (-0.5, 0.5):
            _tube(b, 'gaunt_glow', [P(r_back(fn, un) + 0.0003, f0 + (f1 - f0) * (fn + 1) / 2, um + uh * un)
                                    for fn in np.linspace(-0.85, 0.6, 8)], 0.0007, segs=4)

    # ---- thumb: core, lames, domed joints
    th_root = P(0.014, -0.034, 0.024)
    th_pts = [P(-0.008, -0.016, 0.040), P(-0.027, 0.006, 0.047), P(-0.041, 0.028, 0.034), P(-0.041, 0.043, 0.016)]
    trs = (0.0108, 0.0100, 0.0092, 0.0084)
    _tube(b, core, [th_root] + th_pts, (0.0125,) + trs, segs=8)
    # the thumb wing: a plate over the root of the thumb, from the back plate to the first joint
    wo = (U * 0.8 - R * 0.35 - F * 0.2).normalized()
    _lame(b, plate, th_root + (th_root - th_pts[0]) * 0.15, th_pts[0] + (th_pts[1] - th_pts[0]) * 0.15, 0.0150, math.radians(170),
          t_pl * 1.2, wo, n_arc=8, n_len=3, r_end=0.0128, bulge=0.0015)
    for i in range(3):
        a_, c_ = th_pts[i], th_pts[i + 1]
        mid = (a_ + c_) / 2
        out = (mid - U * U.dot(mid) + U * 0.02).normalized()
        rr = trs[i] + 0.0009 + (0.0006 if heavy else 0.0)
        spans = (((0.05, 0.40), (0.34, 0.68), (0.62, 1.02)), ((0.02, 0.55), (0.48, 1.02)), ((0.02, 1.0),))[i]
        for t0, t1 in spans:
            _lame(b, plate, a_ + (c_ - a_) * t0, a_ + (c_ - a_) * t1, rr + 0.0017, math.radians(165), t_pl, out,
                  n_arc=7, n_len=2, r_end=rr, point=0.006 if (i == 2 and style == 0) else 0.0)
    b.sphere(plate if style != 0 else core, tuple(th_pts[3]), trs[3] + (0.0011 if style != 0 else 0.0), segs=10, rings=6)

    # ---- wrist: leather sleeve, two lames over the wrist, a flared bell cuff with rolled rims
    if part == 'hand':
        return
    b = b_out
    # The cuff pointed further down than the forearm that enters it (a wrist cocked ~30 deg against the forearm and the
    # suit's bracer: owner, P10-P12, 2026-10-17): the wrist pieces turn up WRIST_TILT about the wrist joint, nearer
    # a straight wrist round the handle. app/src/avatar.cpp attaches the forearm along the same direction.
    wrist = Vector((0.004, -0.050, -0.040))
    Rw = Matrix.Rotation(WRIST_SWING, 3, Vector(WRIST_SWING_AXIS)) @ Matrix.Rotation(-WRIST_TILT, 3, 'X')

    lift = Vector((0.0, 0.0, WRIST_RAISE))

    def wp(v):   # a wrist piece's point, turned with the wrist and raised in line with the fist
        return wrist + Rw @ (v - wrist) + lift
    fwd = Rw @ Matrix.Rotation(math.pi / 2, 3, 'X')
    rb = (0.038, 0.042, 0.035)[style]
    _shaped(b, core, wp(wrist + Vector((0, -0.045, -0.004))), (1, 1, 1), fwd, kind='cone', segs=24, depth=0.085,
            r1=rb - 0.003, r2=rb - 0.005)
    up_out = Rw @ Vector((1.0, 0.0, 0.35)).normalized()
    for k, (y0, y1) in enumerate(((0.018, 0.005), (0.009, -0.004))):
        _lame(b, plate, wp(wrist + Vector((0, y0, 0.004))), wp(wrist + Vector((0, y1, 0.002))), rb + 0.0015 + 0.0016 * k,
              math.radians(190), t_pl, up_out, n_arc=10, n_len=1)
    a_c = wp(wrist + Vector((0, -0.003, -0.001)))
    c_c = wp(wrist + Vector((0, -0.086, -0.008)))
    flare = (0.017, 0.024, 0.011)[style]
    co = _lame(b, plate, a_c, c_c, rb + 0.002, 0.0, t_pl * 1.3, up_out, n_arc=28, n_len=5, r_end=rb + 0.002 + flare, ease=2.0,
               point=(0.022, 0.0, 0.012)[style], closed=True)
    ax = (c_c - a_c).normalized()
    _tube(b, trim, co[-1], edge * 1.8, segs=6, closed=True, up=ax)                        # rolled rim at the elbow end
    _tube(b, trim, co[0], edge * 1.3, segs=6, closed=True, up=ax)                         # and at the wrist
    mid = [q + (q - a_c - ax * ax.dot(q - a_c)).normalized() * 0.0006 for q in co[2]]
    _tube(b, 'gaunt_glow', mid, 0.0008, segs=4, closed=True, up=ax)                       # a thin glowing line


def gauntlet_0(b):
    gauntlet(b, 0)


def gauntlet_1(b):
    gauntlet(b, 1)


def gauntlet_2(b):
    gauntlet(b, 2)


def _gauntlet_part(style, part):
    return lambda b: gauntlet(b, style, part)


# ---------------------------------------------------------------- the grapple gauntlets (GAUNTLET 4-7)
# Plate gauntlets whose fingers open when the trigger is pulled, and a plasma tether from an emitter in the front of
# the fist to the ball (app/src/main.cpp drawGauntlet). Built in the lancer's grip frame like gauntlet(), in parts:
#   gauntlet_K_hand   what stays put: the glove, the grip, the knuckle and back plates, the thumb wing, the emitter
#   gauntlet_K_f0..f4 the four fingers and the thumb, each turned open about its hinge by the game
#   gauntlet_K_cuff   the wrist pieces (an existing style's cuff, dressed)
#   gauntlet_K_fist   the hand and the fingers closed, in one: the game's HANDS APART shape
#   gauntlet_K_rig    not drawn: per finger a triangle (hinge, hinge + rest direction, hinge + open direction), then
#                     the emitter's (point, point + forward, point + up); uv0.x = (index + 0.5) / 10, 0.95 the emitter;
#                     CLASSIC's three ray nozzles' faces the same way, 0.96, 0.97, 0.98 (up, then the two below)
#                     tools/build_open_assets.py writes it as gauntlet_K.hinge
# style 4 GRAPPLER: heavy plates, hooked talons, hydraulic pistons along the back of the hand
#       5 ARC CLAW: slim plates, pointed tips, glowing joint nodes and lines
#       6 REGALIA: gilt-edged ornate plates with filigree, a faceted jewel on the back of the hand, smaller jewels
#       7 CLASSIC (0.3.32; the owner, 2026-12-16: "can you make the hand version?", brief v3 for Chad, CLASSIC_GAUNTLET_BRIEF.md;
#         made again the same day as one flowing piece: classic_gauntlet.py): smooth shells over every finger bone, a
#         raised knuckle ridge with a glow stripe, three overlapping lames with glow bands over the back of the hand, a
#         close cuff with a raised collar and a glow channel, a palm plate, three ray nozzles sunk in a recess in the
#         plate over the front of the palm (where GAUNTLET FX: CLASSIC's rays start)
GRAPPLE_OPEN = {4: (64, 20), 5: (72, 22), 6: (58, 18), 7: (62, 20)}   # how far the fingers and the thumb open (degrees)
GRAPPLE_SPLAY = (10, 3.5, -3.5, -10)                      # and how far the fingers fan apart as they open


def _rot_about(q, pivot, axis, ang):
    return pivot + Matrix.Rotation(ang, 3, axis) @ (q - pivot)


def grapple(b_out, style, part):
    if style == 7:   # CLASSIC: its own make (classic_gauntlet.py), in this grip frame
        if part == 'cuff':   # (about the forearm's end, in the grip's own axes: the game sets it there)
            classic_gauntlet.fist_cuff(b_out)
        elif part == 'tail':   # (the cuff's tail, drawn where an arm is drawn in the cuff: classic_gauntlet.py CUFF_TAIL)
            classic_gauntlet.fist_tail(b_out)
        elif part in ('j0', 'j1', 'j2', 'jm'):   # (the gripper prongs and their collar and yokes: classic_gauntlet.py jaws)
            classic_gauntlet.jaws(b_out, part, _shaped)
        else:
            classic_gauntlet.fist(b_out, part, _shaped, GRAPPLE_OPEN[7], GRAPPLE_SPLAY)
            if part == 'rig':   # (... and the prongs' hinges: gauntlet_7.hinge's jaw and jawpt lines)
                classic_gauntlet.jaws(b_out, part, _shaped)
        return
    dummy = common.Builder('_grapple_unused')
    U = Vector((0, 0.5, 0.866))
    F = Vector((0, 0.866, -0.5))
    R = Vector((1, 0, 0))

    def P(r, f, u):
        return R * r + F * f + U * u

    def radial(q):
        return (q - U * U.dot(q)).normalized()

    def axis_dist(q):   # distance from the handle's axis
        return (q - U * U.dot(q)).length
    want = part
    hand = b_out if want in ('hand', 'fist') else dummy
    fingers = [b_out if want in ('f%d' % k, 'fist') else dummy for k in range(5)]
    rig = b_out if want == 'rig' else dummy
    plate, trim = ('gaunt_trim', 'gaunt_dark') if style == 6 else ('gaunt_shell', 'gaunt_trim')   # REGALIA: gold, black enamel
    core = 'gaunt_dark' if style == 5 else 'glove'
    heavy = style == 4
    t_pl = {4: 0.0026, 5: 0.0012, 6: 0.0018}[style]
    edge = {4: 0.0020, 5: 0.0010, 6: 0.0015}[style]
    fr = Matrix((R, F, U)).transposed()
    open_f, open_t = GRAPPLE_OPEN[style]

    def rig_tri(b, a_, c_, d_, idx):
        tmp = bmesh.new()
        lay = tmp.loops.layers.uv.new('UVMap')
        vs = [tmp.verts.new(tuple(v)) for v in (a_, c_, d_)]
        f = tmp.faces.new(vs)
        for lp in f.loops:
            lp[lay].uv = (idx, 0.0)
        b.add_bmesh(tmp, 'gaunt_dark')

    # ---- the palm and the grip (as gauntlet())
    _shaped(hand, core, P(0.016, -0.014, -0.003), (0.020, 0.032, 0.027), fr, segs=20, rings=12)
    _shaped(hand, 'gaunt_dark', P(0, 0, 0.000), (1, 1, 1), fr, kind='cone', segs=20, depth=0.068, r1=0.0160, r2=0.0160)
    for uu in (-0.034, 0.034):
        _shaped(hand, 'gaunt_dark', P(0, 0, uu), (1, 1, 1), fr, kind='cone', segs=20, depth=0.003, r1=0.0168, r2=0.0168)

    # ---- the emitter: a lens in the front of the fist, inside the curled fingers (seen once they open)
    E = P(-0.008, 0.044, 0.0)
    fwd = Vector((0, 1, 0))      # toward the ball (the grip frame's -Z)
    fq = fwd.to_track_quat('Z', 'X').to_matrix()
    lens_r = {4: 0.0125, 5: 0.0105, 6: 0.0110}[style]
    _shaped(hand, 'gaunt_dark', E - fwd * 0.004, (1, 1, 1), fq, kind='cone', segs=20, depth=0.008, r1=lens_r + 0.002,
            r2=lens_r + 0.001)
    _shaped(hand, 'gaunt_glow', E + fwd * 0.0004, (1, 1, 1), fq, kind='cone', segs=20, depth=0.0012, r1=lens_r * 0.62,
            r2=lens_r * 0.55)
    rim = [E + fq @ Vector((math.cos(a) * lens_r, math.sin(a) * lens_r, 0.0)) for a in np.linspace(0, 2 * math.pi, 21)]
    _tube(hand, 'gaunt_glow' if style == 5 else trim, rim, edge * 1.1, segs=5, closed=True, up=fwd)
    rig_tri(rig, E, E + fwd * 0.02, E + U * 0.02, 0.95)

    # ---- the fingers: each its own part, opening about its knuckle (an axis along the handle)
    us = (0.031, 0.011, -0.009, -0.027)
    ws = (0.0185, 0.0192, 0.0180, 0.0158)
    ls = (1.0, 1.06, 1.0, 0.86)
    knuckles = []
    for k in range(4):
        fb = fingers[k]
        u, w, sc = us[k], ws[k], ls[k]
        mcp = Vector((0.034, 0.030))
        pip = mcp + Vector((-0.036, 0.024)) * sc
        dip = pip + Vector((-0.028, -0.016)) * sc
        tip = dip + Vector((-0.004, -0.020)) * sc
        pts = [P(q.x, q.y, u - 0.0015 * i) for i, q in enumerate((mcp, pip, dip, tip))]
        knuckles.append(pts[0])
        rc = w * (0.40 if style == 5 else 0.44)
        rcs = (rc, rc * 0.95, rc * 0.88, rc * 0.80)
        _tube(fb, core, pts, rcs, segs=8)
        for i in range(3):
            a_, c_ = pts[i], pts[i + 1]
            out = radial((a_ + c_) / 2)
            rr = rcs[i] + 0.0009 + (0.0007 if heavy else 0.0)
            spans = (((0.06, 0.40), (0.34, 0.68), (0.62, 1.02)), ((0.02, 0.54), (0.47, 1.02)), ((0.02, 1.0),))[i]
            for t0, t1 in spans:
                tip_pt = 0.0075 if (i == 2 and style == 5) else 0.0
                _lame(fb, plate, a_ + (c_ - a_) * t0, a_ + (c_ - a_) * t1, rr + 0.0017, math.radians(150), t_pl, out,
                      n_arc=6, n_len=2, r_end=rr, point=tip_pt)
            if style == 6:   # gilt edges on every lame's far end
                ring = [a_ + (c_ - a_) * 0.98 + (Matrix.Rotation(ang, 3, (c_ - a_).normalized()) @ out) * (rr + 0.0019)
                        for ang in np.linspace(-1.2, 1.2, 7)]
                _tube(fb, trim, ring, 0.0007, segs=4)
        if style == 4:   # a hooked talon over the finger tip
            d0 = (pts[3] - pts[2]).normalized()
            hook = [pts[2] + (pts[3] - pts[2]) * 0.4 + radial(pts[3]) * (rcs[3] + 0.002),
                    pts[3] + radial(pts[3]) * (rcs[3] + 0.0015),
                    pts[3] + d0 * 0.010 + radial(pts[3]) * 0.0005,
                    pts[3] + d0 * 0.016 - radial(pts[3]) * 0.004]
            _tube(fb, trim, hook, (0.0042, 0.0036, 0.0022, 0.0004), segs=6)
        else:
            fb.sphere(plate, tuple(pts[3]), rcs[3] + 0.0011, segs=10, rings=6)
        if style == 5:   # glowing joint nodes
            for q in pts[1:3]:
                fb.sphere('gaunt_glow', tuple(q + radial(q) * (rcs[1] + 0.0028)), 0.0024, segs=8, rings=5)
        # the hinge: about the handle's direction through the knuckle, the way that lifts the tip off the handle
        piv = pts[0]
        best = None
        for sgn in (1, -1):
            ang = sgn * math.radians(open_f)
            d = axis_dist(_rot_about(pts[3], piv, U, ang))
            if best is None or d > best[0]:
                best = (d, ang)
        u_rest = (pts[3] - piv)
        u_rest = (u_rest - U * U.dot(u_rest)).normalized()
        u_open = Matrix.Rotation(best[1], 3, U) @ u_rest
        u_open = (u_open + U * math.tan(math.radians(GRAPPLE_SPLAY[k]))).normalized()   # fanning apart along the handle
        rig_tri(rig, piv, piv + u_rest * 0.02, piv + u_open * 0.02, (k + 0.5) / 10)

    # ---- the knuckle plate across the knuckles (stays put: the fingers turn under its edge)
    kc = P(0.008, 0.004, 0.0)
    kdir = (R * 0.70 + F * 0.71).normalized()
    krad = {4: 0.0510, 5: 0.0465, 6: 0.0480}[style]
    ko = _lame(hand, plate, kc + U * -0.035, kc + U * 0.041, krad, math.radians({4: 40, 5: 30, 6: 36}[style]), t_pl * 1.4, kdir,
               n_arc=5, n_len=10, bulge=0.0025)
    for col in (0, -1):
        _tube(hand, trim, [row[col] for row in ko], edge, segs=6)
    if style == 5:
        _tube(hand, 'gaunt_glow', [row[2] + (row[2] - kc - U * U.dot(row[2] - kc)).normalized() * 0.0006 for row in ko],
              0.0008, segs=4)
    if style == 4:   # studs along the knuckle plate
        for q in knuckles:
            on = kc + U * U.dot(q - kc)
            d = (q - on).normalized()
            hand.sphere(trim, tuple(on + d * (krad + 0.002)), 0.0032, segs=8, rings=5)

    # ---- the plate over the back of the hand
    nf, nu_ = 7, 8
    f0, f1, ua, ub = -0.046, 0.022, -0.036, 0.040

    def r_back(fn, un):
        return 0.0372 + (0.0082 if heavy else 0.0060) * (1 - un * un) - 0.0012 * fn * fn + 0.0080 * max(0.0, fn) ** 2.2
    outer, inner = [], []
    for i in range(nf + 1):
        fn = 2 * i / nf - 1
        f = f0 + (f1 - f0) * i / nf
        ro, ri = [], []
        for j in range(nu_ + 1):
            un = 2 * j / nu_ - 1
            uu = ua + (ub - ua) * j / nu_
            r = r_back(fn, un)
            ro.append(P(r, f, uu))
            ri.append(P(r - t_pl * 1.3, f, uu))
        outer.append(ro)
        inner.append(ri)
    _slab(hand, plate, outer, inner)
    _tube(hand, trim, outer[0], edge * 1.2, segs=6)
    um, uh = (ua + ub) / 2, (ub - ua) / 2

    def on_back(fn, un, lift=0.0):
        return P(r_back(fn, un) + lift, f0 + (f1 - f0) * (fn + 1) / 2, um + uh * un)
    if style == 4:   # two hydraulic pistons along the back, from the wrist to the knuckle plate
        for un in (-0.62, 0.62):
            a_, c_ = on_back(-0.95, un, 0.0045), on_back(0.55, un, 0.0045)
            _tube(hand, 'gaunt_dark', [a_, a_ + (c_ - a_) * 0.55], 0.0036, segs=10)
            _tube(hand, trim, [a_ + (c_ - a_) * 0.5, c_], 0.0022, segs=8)
            for t_ in (0.0, 0.5, 1.0):
                hand.sphere(trim, tuple(a_ + (c_ - a_) * t_), 0.0042 if t_ != 0.5 else 0.0038, segs=10, rings=6)
        _tube(hand, plate, [on_back(fn, 0, 0.0008) for fn in np.linspace(-0.92, 0.7, 9)], 0.0024, segs=6)
    elif style == 5:   # glowing lines
        for un in (-0.45, 0.0, 0.45):
            _tube(hand, 'gaunt_glow', [on_back(fn, un, 0.0003) for fn in np.linspace(-0.85, 0.6, 8)], 0.0007, segs=4)
    else:            # REGALIA: filigree scrolls and a faceted jewel in a gilt setting
        for s_ in (-1, 1):
            curl = []
            for i in range(26):
                t_ = i / 25
                ang = 4.2 * t_
                rr = 0.42 * (1 - 0.75 * t_)
                curl.append(on_back(-0.15 + 0.55 * math.sin(ang) * rr, s_ * (0.18 + 0.55 * math.cos(ang) * rr * 0.9), 0.0005))
            _tube(hand, trim, curl, 0.0007, segs=4)
            _tube(hand, trim, [on_back(fn, s_ * 0.88, 0.0005) for fn in np.linspace(-0.9, 0.65, 9)], 0.0008, segs=4)
        gc = on_back(0.05, 0.0, 0.0)
        gn = radial(gc)
        gq = gn.to_track_quat('Z', 'Y').to_matrix()
        tmp = bmesh.new()
        bmesh.ops.create_uvsphere(tmp, u_segments=8, v_segments=4, radius=1.0)
        bmesh.ops.scale(tmp, vec=(0.0105, 0.0135, 0.0060), verts=tmp.verts)
        bmesh.ops.rotate(tmp, verts=tmp.verts, cent=(0, 0, 0), matrix=gq)
        bmesh.ops.translate(tmp, vec=gc + gn * 0.0030, verts=tmp.verts)
        hand.add_bmesh(tmp, 'gaunt_glow', smooth=False)   # faceted
        bezel = [gc + gn * 0.0028 + gq @ Vector((math.cos(a) * 0.0118, math.sin(a) * 0.0150, 0)) for a in np.linspace(0, 2 * math.pi, 25)]
        _tube(hand, trim, bezel, 0.0014, segs=6, closed=True, up=gn)
        for un in (-0.62, 0.62):   # two small jewels near the wrist
            q = on_back(-0.72, un, 0.0)
            n_ = radial(q)
            hand.sphere('gaunt_glow', tuple(q + n_ * 0.0022), 0.0034, segs=6, rings=4, smooth=False)
            ring = [q + n_ * 0.0016 + (n_.to_track_quat('Z', 'Y').to_matrix() @ Vector((math.cos(a) * 0.0042, math.sin(a) * 0.0042, 0)))
                    for a in np.linspace(0, 2 * math.pi, 13)]
            _tube(hand, trim, ring, 0.0008, segs=4, closed=True, up=n_)

    # ---- the thumb: a wing plate over its root (stays put), the thumb itself opening about its root
    th_root = P(0.014, -0.034, 0.024)
    th_pts = [P(-0.008, -0.016, 0.040), P(-0.027, 0.006, 0.047), P(-0.041, 0.028, 0.034), P(-0.041, 0.043, 0.016)]
    trs = (0.0108, 0.0100, 0.0092, 0.0084)
    tb = fingers[4]
    _tube(tb, core, [th_root] + th_pts, (0.0125,) + trs, segs=8)
    wo = (U * 0.8 - R * 0.35 - F * 0.2).normalized()
    _lame(hand, plate, th_root + (th_root - th_pts[0]) * 0.15, th_pts[0] + (th_pts[1] - th_pts[0]) * 0.15, 0.0150,
          math.radians(170), t_pl * 1.2, wo, n_arc=8, n_len=3, r_end=0.0128, bulge=0.0015)
    for i in range(3):
        a_, c_ = th_pts[i], th_pts[i + 1]
        mid = (a_ + c_) / 2
        out = (mid - U * U.dot(mid) + U * 0.02).normalized()
        rr = trs[i] + 0.0009 + (0.0007 if heavy else 0.0)
        spans = (((0.05, 0.40), (0.34, 0.68), (0.62, 1.02)), ((0.02, 0.55), (0.48, 1.02)), ((0.02, 1.0),))[i]
        for t0, t1 in spans:
            _lame(tb, plate, a_ + (c_ - a_) * t0, a_ + (c_ - a_) * t1, rr + 0.0017, math.radians(165), t_pl, out,
                  n_arc=7, n_len=2, r_end=rr, point=0.007 if (i == 2 and style == 5) else 0.0)
    if style == 4:
        d0 = (th_pts[3] - th_pts[2]).normalized()
        _tube(tb, trim, [th_pts[3], th_pts[3] + d0 * 0.010, th_pts[3] + d0 * 0.015 - radial(th_pts[3]) * 0.004],
              (0.0040, 0.0024, 0.0004), segs=6)
    else:
        tb.sphere(plate, tuple(th_pts[3]), trs[3] + 0.0011, segs=10, rings=6)
    if style == 6:
        hand.sphere('gaunt_glow', tuple(th_root + wo * 0.0165), 0.0030, segs=6, rings=4, smooth=False)
    # its hinge: about the axis across the thumb's root and the handle, the way that lifts the tip off the handle
    t_axis = (th_pts[0] - th_root).cross(U).normalized()
    piv = th_root
    best = None
    for sgn in (1, -1):
        ang = sgn * math.radians(open_t)
        d = axis_dist(_rot_about(th_pts[3], piv, t_axis, ang))
        if best is None or d > best[0]:
            best = (d, ang)
    u_rest = th_pts[3] - piv
    u_rest = (u_rest - t_axis * t_axis.dot(u_rest)).normalized()
    rig_tri(rig, piv, piv + u_rest * 0.02, piv + (Matrix.Rotation(best[1], 3, t_axis) @ u_rest) * 0.02, 4.5 / 10)

    # ---- the cuff: an existing style's, dressed
    if want == 'cuff':
        if style == 6:
            gauntlet(b_out, 0, 'cuff', plate_mat='gaunt_trim', trim_mat='gaunt_dark')
        else:
            gauntlet(b_out, {4: 1, 5: 2}[style], 'cuff')


# ---------------------------------------------------------------- EVERY GAUNTLET ROUND THE CONTROLLER
# (docs/PLAN_AFTER_LAUNCH.md 0.3.28 item 21; the owner, 2026-12-02: "the rest of our gauntlets should get the same kind
# of treatment to allow some movement and no more gripping a bar in the middle of the hand"). Each plate and grapple
# gauntlet's armour as pieces that each ride one joint of the hand round the controller: WebXR's generic-hand
# (live_hand_spec.py), the hand THE LIVE HAND draws, posed by the headset's own joints or by the trigger and grip
# (app/src/main.cpp). Built on its rest pose (an open hand), in the hand's own space: every piece written with the joint
# it rides in uv1.x (main()); tools/build_open_assets.py makes gauntlet_K_live_<side>_a / _b of them, skinned models whose
# bones are those joints (two parts: the game skins nine bones a draw). The glove under the armour is the hand itself.
# The same lames, knuckle and back plates, thumb and cuff as gauntlet() and grapple(), each style's own details.
LIVE_STYLES = (0, 1, 2, 4, 5, 6, 7)
# CLASSIC's ray nozzles round the controller: the middle of their recess's floor on the hand, the way they face and
# their up, in the middle metacarpal's frame (HB, joint 11; OpenXR's axes, the right hand: the left's x mirrored): in
# the plate over the hand's side between the index knuckle and the thumb, facing out of the plate there (close to the
# way the grip's forward is in the owner's hand round the controller: live_hand_spec.ref_hand), LIVE_K its size.
# The numbers are classic_gauntlet.py's (LIVE_EMIT, with NOZZLE_OUT and
# NOZZLE_RING); app/src/main.cpp classicLiveNozzle has the same
CLASSIC_LIVE_EMIT = classic_gauntlet.LIVE_EMIT


def _hb(v):
    """A point or direction in the hand's space (the app's axes) -> Blender's (main() writes x, z, -y back)."""
    return Vector((float(v[0]), -float(v[2]), float(v[1])))


class _JointParts:
    """One Builder per joint: what rides it; or per (joint, piece): a piece of its own on that joint."""

    def __init__(self, name):
        self.name, self.parts = name, {}

    def __getitem__(self, key):
        if key not in self.parts:
            j, piece = key if isinstance(key, tuple) else (key, '')
            self.parts[key] = common.Builder('%s_j%02d%s' % (self.name, j, '_' + piece if piece else ''))
        return self.parts[key]


def _joint_key(key):   # (a joint's pieces in order: its own first, then its pieces apart by name)
    return key if isinstance(key, tuple) else (key, '')


def _frame_of(x, y, z):
    return Matrix((x, y, z)).transposed()


def _skin_idx():
    """THE LIVE HAND's skin triangles (live_hand_spec.POS's vertices), n x 3."""
    b = open(os.path.join(live_hand_spec.ASSETS, 'hand_live_right.mdl'), 'rb').read()
    nv, ni = struct.unpack_from('<2I', b, 8)
    return np.frombuffer(b, '<u4', ni, 24 + nv * 44).reshape(-1, 3).astype(np.int64)


def _skin_top(P, idx, Y, Z, r=0.006):
    """The skin's height (x: the back of the hand) over each point (Y, Z), as live_hand_spec.back_x has it: the highest
    of its triangles there, at the point and four round it r / 2 off; NaN where there are none. P: the skin's vertices
    in the hand's space, idx its triangles."""
    A = P[idx[:, 0]]
    B, C = P[idx[:, 1]] - A, P[idx[:, 2]] - A
    det = B[:, 1] * C[:, 2] - B[:, 2] * C[:, 1]
    keep = np.abs(det) > 1e-12   # (edge-on in y-z: never the top)
    A, B, C, det = A[keep], B[keep], C[keep], det[keep]
    Q = np.stack([np.ravel(Y), np.ravel(Z)], 1)
    out = np.full(len(Q), -np.inf)
    for dy, dz in ((0, 0), (r / 2, 0), (-r / 2, 0), (0, r / 2), (0, -r / 2)):
        for s in range(0, len(Q), 256):
            p = (Q[s:s + 256] + (dy, dz))[:, None, :] - A[None, :, 1:]
            u = (p[..., 0] * C[:, 2] - p[..., 1] * C[:, 1]) / det
            v = (B[:, 1] * p[..., 1] - B[:, 2] * p[..., 0]) / det
            x = np.where((u >= 0) & (v >= 0) & (u + v <= 1), A[:, 0] + u * B[:, 0] + v * C[:, 0], -np.inf)
            out[s:s + 256] = np.maximum(out[s:s + 256], x.max(1))
    out[~np.isfinite(out)] = np.nan
    return out.reshape(np.shape(Y))


def _box3(G):
    P = np.pad(G, 1, mode='edge')
    return sum(P[1 + di:1 + di + G.shape[0], 1 + dj:1 + dj + G.shape[1]] for di in (-1, 0, 1) for dj in (-1, 0, 1)) / 9.0


def _grid_smooth(G):
    """live_hand_spec.back_grid's finish: holes filled from their neighbours, then smoothed (3 x 3, twice)."""
    G = G.copy()
    while np.isnan(G).any():
        F = G.copy()
        for i, j in zip(*np.nonzero(np.isnan(G))):
            nb = G[max(i - 1, 0):i + 2, max(j - 1, 0):j + 2]
            if (~np.isnan(nb)).any():
                F[i, j] = np.nanmax(nb)
        G = F
    for _ in range(2):
        G = _box3(G)
    return G


def _turn(axis, deg, about):
    """A turn of deg degrees about the line through `about` along `axis` (4 x 4, the hand's space)."""
    axis = np.asarray(axis, dtype=np.float64) / np.linalg.norm(axis)
    t = math.radians(deg)
    K_ = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    R = np.eye(3) + math.sin(t) * K_ + (1 - math.cos(t)) * K_ @ K_
    M = np.eye(4)
    M[:3, :3] = R
    M[:3, 3] = about - R @ about
    return M


def _finger_bend(f):
    """How far finger f (its metacarpal joint) is bent at its knuckle round the controller, degrees."""
    S = live_hand_spec
    return math.degrees(math.acos(float(np.clip(S.axis(f + 1, 2) @ S.axis(f, 2), -1.0, 1.0))))


def _finger_open(f, deg):
    """Finger f opened deg degrees about its knuckle (its proximal joint's X), the way that straightens it: the turn
    of its proximal joint and every joint past it, in the hand's space."""
    S = live_hand_spec
    ax, kn = S.axis(f + 1, 0), S.at(f + 1)
    pd, md = -S.axis(f + 1, 2), -S.axis(f, 2)
    sg = 1 if (_turn(ax, 5, kn)[:3, :3] @ pd) @ md > pd @ md else -1
    return _turn(ax, sg * deg, kn)


def _opened_skin(turns):
    """The skin (the hand's space) with fingers opened: turns {a finger's metacarpal joint: its turn, _finger_open}."""
    S = live_hand_spec
    J = S._REF.copy()
    Ti = np.linalg.inv(S._T)
    for f, M in turns.items():
        for j in range(f + 1, f + 5):
            J[j] = Ti @ M @ S._T @ S._REF[j]
    return S.posed_skin('right', J) @ S._T[:3, :3].T + S._T[:3, 3]


def _hand_pts(builders, sub=3):
    """The builders' surfaces as points in the hand's space: every face sampled (fanned from its middle, each
    triangle at sub steps a side)."""
    out = []
    for bld in builders:
        for bm in bld.bms.values():
            for fc in bm.faces:
                c = fc.calc_center_median()
                vs = [v.co for v in fc.verts]
                for k in range(len(vs)):
                    a_, b_ = vs[k], vs[(k + 1) % len(vs)]
                    for i in range(sub + 1):
                        for j in range(sub + 1 - i):
                            out.append(tuple(c + (a_ - c) * (i / sub) + (b_ - c) * (j / sub)))
    if not out:
        return np.zeros((0, 3))
    P = np.array(out)
    return np.stack([P[:, 0], P[:, 2], -P[:, 1]], 1)


def live_gauntlet(style):
    def make(b):
        S = live_hand_spec
        jp = _JointParts(b.name)
        if style == 7:   # CLASSIC: its own make (classic_gauntlet.py)
            classic_gauntlet.live(jp)
            return jp.parts
        JP = [_hb(S.at(j)) for j in range(26)]
        JX = [_hb(S.axis(j, 0)) for j in range(26)]
        JY = [_hb(S.axis(j, 1)) for j in range(26)]
        JZ = [_hb(S.axis(j, 2)) for j in range(26)]
        plate, trim = ('gaunt_trim', 'gaunt_dark') if style == 6 else ('gaunt_shell', 'gaunt_trim')
        heavy = style in (1, 4)
        t_pl = {0: 0.0016, 1: 0.0024, 2: 0.0012, 4: 0.0026, 5: 0.0012, 6: 0.0018}[style]
        edge = {0: 0.0013, 1: 0.0019, 2: 0.0010, 4: 0.0020, 5: 0.0010, 6: 0.0015}[style]
        glow = 'gaunt_glow'
        # (the back of the hand's pieces ride the middle finger's metacarpal: the hand's skin follows the wrist and the
        # metacarpals there, and its palm joint has no rest frame of its own, the identity at the origin)
        HB = 11
        lift = 0.0010 + (0.0006 if heavy else 0.0)   # the lames' clearance over the glove

        # ---- the fingers: narrow scales over the back of each bone, each a step proud of the next, on its joint
        for m in S.FINGERS:
            ch = [m + 1, m + 2, m + 3, m + 4]   # proximal, intermediate, distal, tip
            rds = [S.dorsal(ch[i], ch[i + 1]) for i in range(3)]
            for i in range(3):
                j = ch[i]
                a_, c_ = JP[j], JP[ch[i + 1]]
                rr = rds[i] + lift
                # (the first scale begins clear of the knuckle band: from 6% of the bone it rose into the band's edge as
                # the finger straightened; the owner, 2026-12-04: "overlapping the finger red piece when it's moving upwards")
                spans = (((0.16, 0.44), (0.38, 0.70), (0.64, 1.02)), ((0.02, 0.54), (0.47, 1.02)), ((0.02, 1.0),))[i]
                for t0, t1 in spans:
                    pt = ({0: 0.0065, 5: 0.0075}.get(style, 0.0)) if i == 2 else 0.0
                    _lame(jp[j], plate, a_ + (c_ - a_) * t0, a_ + (c_ - a_) * t1, rr + 0.0017, math.radians(150), t_pl,
                          JY[j], n_arc=6, n_len=2, r_end=rr, point=pt)
                if style == 6:   # gilt edges on every lame's far end
                    ax = (c_ - a_).normalized()
                    ring = [a_ + (c_ - a_) * 0.98 + (Matrix.Rotation(ang, 3, ax) @ JY[j]) * (rr + 0.0019)
                            for ang in np.linspace(-1.2, 1.2, 7)]
                    _tube(jp[j], trim, ring, 0.0007, segs=4)
            tip, dj = JP[ch[3]], ch[2]
            d0 = (JP[ch[3]] - JP[ch[2]]).normalized()
            if style == 4:   # a hooked talon over the finger tip
                up = JY[dj]
                hook = [JP[ch[2]] + (tip - JP[ch[2]]) * 0.4 + up * (rds[2] + 0.002), tip + up * (rds[2] + 0.0015),
                        tip + d0 * 0.010 + up * 0.0005, tip + d0 * 0.016 - up * 0.004]
                _tube(jp[dj], trim, hook, (0.0042, 0.0036, 0.0022, 0.0004), segs=6)
            elif style != 0:   # (STRIKER: the pointed lame, the glove's tip)
                jp[dj].sphere(plate, tuple(tip - d0 * 0.002), rds[2] + lift + 0.0004, segs=10, rings=6)
            if style == 5:   # glowing joint nodes
                for c in ch[1:3]:
                    jp[c].sphere(glow, tuple(JP[c] + JY[c] * (S.dorsal(c, c + 1) + 0.0042)), 0.0024, segs=8, rings=5)

        # ---- the back of the hand's height (the knuckle plate and the back plate both sit on it)
        ys = np.arange(-0.050, 0.0701, 0.0025)
        zs = np.arange(-0.045, 0.0651, 0.0025)   # (from 4.5 cm toward the thumb: the plates moved over that way)
        G = S.back_grid(ys, zs)

        def bx(y, z):   # the back of the hand's height, bilinear
            fi = min(max((y - ys[0]) / 0.0025, 0), len(ys) - 1.001)
            fj = min(max((z - zs[0]) / 0.0025, 0), len(zs) - 1.001)
            i0, j0 = int(fi), int(fj)
            u, v = fi - i0, fj - j0
            return (G[i0, j0] * (1 - u) * (1 - v) + G[i0 + 1, j0] * u * (1 - v) + G[i0, j0 + 1] * (1 - u) * v +
                    G[i0 + 1, j0 + 1] * u * v)

        # ---- the knuckles as the two plates have them: slid a little toward the wrist along the back of the hand, the
        # middle metacarpal (HB) (the owner, 2026-12-04: "if i had to make one critique it would be to shift it down
        # toward the wrist slightly but it's centered correctly")
        TO_WRIST = 0.004
        slide_h = S.axis(HB, 2) * TO_WRIST
        KN = [S.at(m + 1) + slide_h for m in S.FINGERS]   # (the hand's space: the index's, middle's, ring's, little's)

        # ---- the knuckle plate's line across the hand as seen from above, the band's: through the knuckles (slid), on
        # past the index knuckle by 80% of a knuckle's spacing and a little past the ring knuckle: centred on the top
        # of the hand, not on the knuckles (round the controller the knuckles lie a centimetre toward the little finger
        # from the middle of the back of the hand, and from knuckle to knuckle the band had left the back of the hand
        # bare by the thumb and hung over the side past the little finger; the owner, 2026-12-04: "see how much room
        # the hand is bare compared to this piece hanging over the other side", "align them on top of the hand, the
        # whole plate with the rectangle plate with the spikes"; past the ring knuckle the little finger curls down
        # away under it)
        PAST_INDEX, TO_LITTLE = 0.80, 0.20
        kyz = [np.array(k[1:]) for k in KN]
        # (on past the ring knuckle the way the line runs there, as far over toward the little's knuckle as the band
        # went: run on toward the little's knuckle itself, the line had turned the plate's end toward the wrist, a hook
        # in its edges)
        knots = ([kyz[0] + (kyz[0] - kyz[1]) * PAST_INDEX] + kyz[:3] +
                 [kyz[2] + (kyz[2] - kyz[1]) * (TO_LITTLE * (kyz[3][1] - kyz[2][1]) / (kyz[2][1] - kyz[1][1]))])
        dense = []
        for s in range(len(knots) - 1):
            p0, p1 = knots[max(s - 1, 0)], knots[s]
            p2, p3 = knots[s + 1], knots[min(s + 2, len(knots) - 1)]
            for k in range(24):
                t = k / 24
                h = (-0.5 * t ** 3 + t ** 2 - 0.5 * t, 1.5 * t ** 3 - 2.5 * t ** 2 + 1, -1.5 * t ** 3 + 2 * t ** 2 + 0.5 * t,
                     0.5 * t ** 3 - 0.5 * t ** 2)
                dense.append(p0 * h[0] + p1 * h[1] + p2 * h[2] + p3 * h[3])
        dense = np.array(dense + [knots[-1]])   # (y, z)
        # (along the line s, from its index end; across it v, toward the wrist, square to it: the plate's ends square
        # to the line as the band's were, its corner past the ring knuckle as far over. Square to the hand's length
        # instead, its end there had stopped 7 mm short of the band's)
        tg = np.gradient(dense, axis=0)
        tg /= np.linalg.norm(tg, axis=1)[:, None]
        ext = np.concatenate([dense[:1] - tg[:1] * 0.010, dense, dense[-1:] + tg[-1:] * 0.010])   # (run on straight
        # past its ends: points past them still find their place along it)
        tge = np.concatenate([tg[:1], tg, tg[-1:]])
        sl = np.r_[0.0, np.cumsum(np.linalg.norm(np.diff(ext, axis=0), axis=1))] - 0.010
        L = float(sl[-2])

        def on_line(s):   # the line's point (y, z) at s, and its normal toward the wrist
            s = np.asarray(s, dtype=np.float64)
            p = np.stack([np.interp(s, sl, ext[:, 0]), np.interp(s, sl, ext[:, 1])], -1)
            t = np.stack([np.interp(s, sl, tge[:, 0]), np.interp(s, sl, tge[:, 1])], -1)
            t = t / np.linalg.norm(t, axis=-1, keepdims=True)
            return p, np.stack([t[..., 1], -t[..., 0]], -1)
        sA, sD = ext[:-1], np.diff(ext, axis=0)
        sLL = (sD * sD).sum(1)
        sN = np.stack([sD[:, 1], -sD[:, 0]], 1) / np.sqrt(sLL)[:, None]

        def to_sv(y, z):   # points (y, z) to their (s, v)
            Q = np.stack([np.ravel(y), np.ravel(z)], 1)
            s_out, v_out = np.zeros(len(Q)), np.zeros(len(Q))
            for c in range(0, len(Q), 1024):
                q = Q[c:c + 1024, None, :] - sA[None]
                t = np.clip((q * sD[None]).sum(2) / sLL[None], 0.0, 1.0)
                r = q - t[..., None] * sD[None]
                k = (r * r).sum(2).argmin(1)
                ix = np.arange(len(k))
                s_out[c:c + 1024] = sl[k] + t[ix, k] * np.sqrt(sLL[k])
                v_out[c:c + 1024] = (r[ix, k] * sN[k]).sum(1)
            return s_out, v_out
        # ---- the back of the hand's height as the fingers open (GK), from round the controller to straight and a
        # little past: the skin over the knuckles rises as they open, and the two plates on the middle metacarpal stay
        # where they are
        EXTRA = 5.0
        bend = {f: _finger_bend(f) for f in S.FINGERS}
        sk_idx = _skin_idx()
        YY, ZZ = np.meshgrid(ys, zs, indexing='ij')
        raw = _skin_top(S.POS, sk_idx, YY, ZZ)
        near = ((YY > float(dense[:, 0].min()) - 0.016) & (YY < float(dense[:, 0].max()) + 0.016) &
                (ZZ > float(dense[:, 1].min()) - 0.012) & (ZZ < float(dense[:, 1].max()) + 0.012))
        for a_ in np.linspace(0.1, 1.0, 10):
            P_ = _opened_skin({f: _finger_open(f, a_ * (bend[f] + EXTRA)) for f in S.FINGERS})
            raw[near] = np.fmax(raw[near], _skin_top(P_, sk_idx, YY[near], ZZ[near]))
        GK = _grid_smooth(raw)

        def bil(G, y, z):   # a grid over (ys, zs) at (y, z), bilinear
            fi = np.clip((np.asarray(y, dtype=np.float64) - ys[0]) / 0.0025, 0, len(ys) - 1.001)
            fj = np.clip((np.asarray(z, dtype=np.float64) - zs[0]) / 0.0025, 0, len(zs) - 1.001)
            i0, j0 = fi.astype(int), fj.astype(int)
            u, v = fi - i0, fj - j0
            return (G[i0, j0] * (1 - u) * (1 - v) + G[i0 + 1, j0] * u * (1 - v) + G[i0, j0 + 1] * (1 - u) * v +
                    G[i0 + 1, j0 + 1] * u * v)

        # ---- the plate over the back of the hand, from the wrist to under the knuckle plate, on HB too: a piece of
        # its own, apart from the knuckle plate, it and all on it (the owner, 2026-12-04, in Blender: "the knuckle plate
        # and back plate are one object not two, please separate")
        BACK = (HB, 'back')
        mz = [k[2] for k in KN]   # (the knuckles as the knuckle plate has them: slid)
        my = [k[1] for k in KN]

        def knuckle_y(z):   # where the knuckle plate begins over z (its wrist edge), the back plate tucked under it
            return float(np.interp(z, mz, my)) + 0.006
        y_w = S.at(1)[1] - 0.010
        KNUCKLE_EASE, KNUCKLE_SINK = 0.55, 0.75   # (at its knuckle end, under the knuckle plate, a quarter as thick as
        # elsewhere: at 40% the knuckle plate over it stood higher)
        nf, nu_ = 8, 9
        dome = 0.0016 if heavy else 0.0010

        def back_pt(fn, un, lift_=0.0):   # fn -1 the wrist .. 1 the knuckles; un -1 the thumb's side .. 1 the little's
            s = (fn + 1) / 2
            # (its sides centred on the top of the hand with the knuckle plate: it had been 1.5 cm from the edge of the
            # back of the hand on the thumb's side and over the edge on the little's; the owner, 2026-12-04, "align them
            # on top of the hand, the whole plate with the rectangle plate with the spikes")
            zl = -0.014 + (-0.030 + 0.014) * s
            zh = 0.037 + (0.034 - 0.037) * s
            z = zl + (zh - zl) * (un + 1) / 2
            y = y_w + (knuckle_y(z) - y_w) * s
            # (toward the knuckles it eases down under the knuckle plate, its dome gone: seen from the wrist, as you see
            # your own hand, it stood over the knuckle plate's lower rim and hid it in the middle, the two shines run
            # together; "the gauntlets look like they are melted", the owner, 2026-12-03, her headset screenshot)
            e = min(max((s - KNUCKLE_EASE) / (1 - KNUCKLE_EASE), 0.0), 1.0)
            e = e * e * (3 - 2 * e)
            x = bx(y, z) + 0.0025 + dome * (1 - un * un) * (1 - e)
            # (toward its knuckle end it comes down near the hand, from 28 mm before its end to 6 mm before it, to 1 mm
            # over the back of the hand as the fingers open (GK) and 1.2 mm over it as it is, and on so under the
            # knuckle plate: the knuckle plate over it lies near the hand, not stacked on it. Its last 6 mm had dived
            # 2 mm, and the knuckle plate over it stood 4 to 7 mm off the hand; the owner, 2026-12-04: "it looks like
            # it's on a padded surface, it shouldn't be that far upraised". Its fluting, ridges and lines along it in 16
            # pieces, not 8: in 8 the ridge bent where it comes down)
            g = min(max((0.028 - (y - knuckle_y(z))) / 0.022, 0.0), 1.0)
            if g > 0.0:
                g = g * g * (3 - 2 * g)
                lo = float(bil(GK, y, z)) + 0.0010
                sk_ = S.back_x(y, z, r=0.002)
                lo = max(lo, (bx(y, z) if sk_ is None else sk_) + 0.0012)
                x += (min(lo, x) - x) * g
            return _hb((x + lift_ * (1 - e * KNUCKLE_SINK), y, z))
        outer, inner = [], []
        for i in range(nf + 1):
            fn = 2 * i / nf - 1
            ro, ri = [], []
            for jj in range(nu_ + 1):
                un = 2 * jj / nu_ - 1
                ro.append(back_pt(fn, un, t_pl * 1.3))
                ri.append(back_pt(fn, un))
            outer.append(ro)
            inner.append(ri)
        _slab(jp[BACK], plate, outer, inner)
        back_top = outer   # (the knuckle plate lies over its knuckle end)
        _tube(jp[BACK], trim, outer[0], edge * 1.2, segs=6)   # rolled wrist edge

        def on_back(fn, un, lift_=0.0):
            return back_pt(fn, un, t_pl * 1.3 + lift_)
        if style == 0:   # gothic fluting fanning out from the wrist: broad, low ridges (_ridge)
            for un in (-0.55, 0.0, 0.55):
                line, nrm = [], []
                for fn in np.linspace(-0.9, 0.7, 17):
                    u = un * (0.55 + 0.45 * (fn + 1) / 2)
                    q = Vector(on_back(fn, u))
                    nv = (Vector(on_back(fn + 0.01, u)) - Vector(on_back(fn - 0.01, u))).cross(
                        Vector(on_back(fn, u + 0.01)) - Vector(on_back(fn, u - 0.01)))
                    out = Vector(on_back(fn, u, 0.001)) - q
                    line.append(q)
                    nrm.append(nv if nv.dot(out) > 0 else -nv)
                _ridge(jp[BACK], plate, line, nrm, FLUTE_W, FLUTE_H)
        elif style == 1:   # a raised central ridge and rivets
            _tube(jp[BACK], plate, [on_back(fn, 0, 0.0006) for fn in np.linspace(-0.92, 0.7, 17)], 0.0022, segs=6)
            for fn in (-0.75, 0.35):
                for un in (-0.78, 0.78):
                    jp[BACK].sphere(trim, tuple(on_back(fn, un)), 0.0024, segs=8, rings=4)
        elif style == 2:   # glowing inlays
            for un in (-0.5, 0.5):
                _tube(jp[BACK], glow, [on_back(fn, un, 0.0003) for fn in np.linspace(-0.85, 0.6, 15)], 0.0007, segs=4)
        elif style == 4:   # two hydraulic pistons along the back, and a ridge
            for un in (-0.62, 0.62):
                # (their knuckle ends stop short of the knuckle band: at 0.55 the end knob sat against the band's wrist edge,
                # half under it; the owner, 2026-12-04: "what is this". 0.38 until the band slid 4 mm toward the wrist:
                # the back plate under it shortened, a knob there moved only 2.8 mm and stood against the band's corner)
                a_, c_ = on_back(-0.95, un, 0.0045), on_back(0.345, un, 0.0045)
                _tube(jp[BACK], 'gaunt_dark', [a_, a_ + (c_ - a_) * 0.55], 0.0036, segs=10)
                _tube(jp[BACK], trim, [a_ + (c_ - a_) * 0.5, c_], 0.0022, segs=8)
                for t_ in (0.0, 0.5, 1.0):
                    jp[BACK].sphere(trim, tuple(a_ + (c_ - a_) * t_), 0.0042 if t_ != 0.5 else 0.0038, segs=10, rings=6)
            _tube(jp[BACK], plate, [on_back(fn, 0, 0.0008) for fn in np.linspace(-0.92, 0.7, 17)], 0.0024, segs=6)
        elif style == 5:   # glowing lines
            for un in (-0.45, 0.0, 0.45):
                _tube(jp[BACK], glow, [on_back(fn, un, 0.0003) for fn in np.linspace(-0.85, 0.6, 15)], 0.0007, segs=4)
        else:              # REGALIA: filigree scrolls and a faceted jewel in a gilt setting
            for s_ in (-1, 1):
                curl = []
                for i in range(26):
                    t_ = i / 25
                    ang = 4.2 * t_
                    rr = 0.42 * (1 - 0.75 * t_)
                    curl.append(on_back(-0.15 + 0.55 * math.sin(ang) * rr, s_ * (0.18 + 0.55 * math.cos(ang) * rr * 0.9), 0.0005))
                _tube(jp[BACK], trim, curl, 0.0007, segs=4)
                _tube(jp[BACK], trim, [on_back(fn, s_ * 0.88, 0.0005) for fn in np.linspace(-0.9, 0.65, 17)], 0.0008, segs=4)
            gc = on_back(0.05, 0.0)
            gn = JY[HB]
            gq = gn.to_track_quat('Z', 'Y').to_matrix()
            tmp = bmesh.new()
            bmesh.ops.create_uvsphere(tmp, u_segments=8, v_segments=4, radius=1.0)
            bmesh.ops.scale(tmp, vec=(0.0105, 0.0135, 0.0060), verts=tmp.verts)
            bmesh.ops.rotate(tmp, verts=tmp.verts, cent=(0, 0, 0), matrix=gq)
            bmesh.ops.translate(tmp, vec=gc + gn * 0.0030, verts=tmp.verts)
            jp[BACK].add_bmesh(tmp, glow, smooth=False)   # faceted
            bezel = [gc + gn * 0.0028 + gq @ Vector((math.cos(a) * 0.0118, math.sin(a) * 0.0150, 0))
                     for a in np.linspace(0, 2 * math.pi, 25)]
            _tube(jp[BACK], trim, bezel, 0.0014, segs=6, closed=True, up=gn)
            for un in (-0.62, 0.62):   # two small jewels near the wrist
                q = on_back(-0.72, un)
                jp[BACK].sphere(glow, tuple(q + gn * 0.0022), 0.0034, segs=6, rings=4, smooth=False)
                ring = [q + gn * 0.0016 + (gq @ Vector((math.cos(a) * 0.0042, math.sin(a) * 0.0042, 0)))
                        for a in np.linspace(0, 2 * math.pi, 13)]
                _tube(jp[BACK], trim, ring, 0.0008, segs=4, closed=True, up=gn)

        # ---- the knuckle plate across the knuckles, on HB: made from the hand as the back plate is, from the back of
        # the hand's own surface lifted clear of it, a plate over that, a rolled edge all round it, the spikes or studs
        # along its top. (It had been a round band about the knuckles' line: the knuckles lie at different depths
        # under the skin, 3 mm at the middle finger, 12 at the ring, and a band round them stood off the hand over one
        # and sank toward it over the next, and no lifting or easing of the band made it lie on the hand. The owner,
        # 2026-12-04, in Blender, the back plate beside it: "See how the backplate's waves form to the hand, that's
        # what our is missing ... we want the arch of the knuckle plate to be naturally fit without melting look and
        # with this more centered layout")
        # Its underside 1 mm over the back of the hand as the fingers open (GK), and 0.6 mm over the back plate where
        # it lies over the back plate's knuckle end (the back plate tucked under it, near the hand there)
        GAP, CLR_BACK = 0.0010, 0.0006
        from mathutils.bvhtree import BVHTree
        nj_ = len(back_top[0])
        bvh = BVHTree.FromPolygons([q for row in back_top for q in row],
                                   [(i * nj_ + j, i * nj_ + j + 1, (i + 1) * nj_ + j + 1, (i + 1) * nj_ + j)
                                    for i in range(len(back_top) - 1) for j in range(nj_ - 1)])
        BT = np.full(GK.shape, -np.inf)
        for i, j in zip(*np.nonzero(near)):
            hit = bvh.ray_cast(_hb((0.12, ys[i], zs[j])), Vector((-1.0, 0.0, 0.0)))[0]
            if hit is not None:
                BT[i, j] = hit.x
        Pd = np.pad(BT, 1, mode='constant', constant_values=-np.inf)   # (a cell's neighbours too, toward the fingers
        # and to either side: the plate is straight between its points, and the back plate's end falls between them)
        BT = np.max([Pd[1 + di:1 + di + BT.shape[0], 1 + dj:1 + dj + BT.shape[1]] for di in (0, 1) for dj in (-1, 0, 1)],
                    axis=0)
        REQ = np.maximum(GK + GAP, BT + CLR_BACK)

        # Its width: from 10 mm toward the wrist from the knuckles' line (over the back plate's end by 4 mm) to 8 mm
        # toward the fingers, less where the fingers come (below). Across it a plate's crown, 0.8 mm, resting on what
        # is under it (the back plate's end toward the wrist, the knuckles toward the fingers), never under it: the
        # lowest crowned line over it (lifted off the hand as the hand is, a skin of it, it had read as draped over the
        # hand). Along it eased a little, never under that either (eased more, it bridged the knuckles' rise and
        # stood 5 to 8 mm off the hand)
        V_W, V_F, NV = 0.010, -0.008, 9
        T = t_pl * 1.1   # (1.4 times the scales' had stood it up off the hand: "on a padded surface")
        CROWN, CLR_F = 0.0008, 0.0010
        # (its ends rounded, its corners quarter circles R_END across; its ends in by its rolled edge's round, the edge
        # all round it: with it the plate reaches as far as the band did)
        R_END = 0.004
        th_ = np.linspace(0, math.pi / 2, 6)
        s_a, s_b = edge, L - edge
        n_mid = max(2, int(round((s_b - s_a - 2 * R_END) / 0.0025)))
        sc = np.concatenate([s_a + R_END * (1 - np.cos(th_)), np.linspace(s_a + R_END, s_b - R_END, n_mid + 1)[1:-1],
                             (s_b - R_END * (1 - np.cos(th_)))[::-1]])
        cut = np.concatenate([R_END * (1 - np.sin(th_)), np.zeros(n_mid - 1), (R_END * (1 - np.sin(th_)))[::-1]])
        NU = len(sc)
        lp, ln = on_line(sc)   # (the line's points and normals at its stations)
        vd = np.linspace(V_F, V_W, 37)
        sag = CROWN / ((V_W - V_F) / 2) ** 2 * (vd - (V_W + V_F) / 2) ** 2
        FD = np.zeros((NU, len(vd)))
        for i in range(NU):
            hull = []
            for p_ in zip(vd, bil(REQ, lp[i, 0] + vd * ln[i, 0], lp[i, 1] + vd * ln[i, 1]) + sag):
                while len(hull) >= 2 and ((hull[-1][0] - hull[-2][0]) * (p_[1] - hull[-2][1]) -
                                          (hull[-1][1] - hull[-2][1]) * (p_[0] - hull[-2][0])) >= 0:
                    hull.pop()
                hull.append(p_)
            FD[i] = np.interp(vd, [q[0] for q in hull], [q[1] for q in hull]) - sag
        F0 = FD.copy()
        for _ in range(2):
            FD[1:-1] = np.maximum(F0[1:-1], (FD[:-2] + 2 * FD[1:-1] + FD[2:]) / 4)

        def hx(s, v):   # the plate's underside at (s, v) (as at its widest)
            fi = np.clip(np.interp(s, sc, np.arange(NU)), 0, NU - 1.001)
            fv = np.clip((np.asarray(v, dtype=np.float64) - V_F) / (vd[1] - vd[0]), 0, len(vd) - 1.001)
            i0, j0 = fi.astype(int), fv.astype(int)
            u, v = fi - i0, fv - j0
            return (FD[i0, j0] * (1 - u) * (1 - v) + FD[i0 + 1, j0] * u * (1 - v) + FD[i0, j0 + 1] * (1 - u) * v +
                    FD[i0 + 1, j0 + 1] * u * v)
        # Where a finger's armour comes as the finger opens, to straight and a little past, its finger edge stops short,
        # 1 mm clear of it (its first scales had run into the band's finger edge as the fingers opened; the owner,
        # 2026-12-04: "it is overlapping the finger red piece when it's moving upwards"), and the same all along it:
        # an even plate (stepped in and out finger by finger, its edge had wobbled)
        y_lo, y_hi = float(ext[:, 0].min()) - 0.012, float(ext[:, 0].max()) + 0.012
        z_lo, z_hi = float(ext[:, 1].min()) - 0.012, float(ext[:, 1].max()) + 0.012
        vlim = V_F
        for f in S.FINGERS:
            P0 = _hand_pts([bld for key, bld in jp.parts.items() if f + 1 <= _joint_key(key)[0] <= f + 3])
            P0 = P0[np.linalg.norm(P0 - S.at(f + 1), axis=1) < 0.030]
            for deg in np.arange(0.0, bend[f] + EXTRA + 0.01, 2.5):
                M = _finger_open(f, deg)
                P_ = P0 @ M[:3, :3].T + M[:3, 3]
                P_ = P_[(P_[:, 1] > y_lo) & (P_[:, 1] < y_hi) & (P_[:, 2] > z_lo) & (P_[:, 2] < z_hi)]
                if not len(P_):
                    continue
                s_, v_ = to_sv(P_[:, 1], P_[:, 2])
                m = (s_ > sc[0] - 0.004) & (s_ < sc[-1] + 0.004) & (v_ > V_F - 0.004) & (v_ < V_W)
                if not m.any():
                    continue
                xi = hx(s_[m], v_[m])
                hit = (P_[m, 0] > xi - CLR_F) & (P_[m, 0] < xi + T + edge + CLR_F)
                if hit.any():
                    vlim = max(vlim, float(v_[m][hit].max()) + edge + CLR_F)
        vf = vlim
        IN = np.zeros((NU, NV, 3))
        for i in range(NU):
            v0, v1 = vf + cut[i], V_W - cut[i]
            for j in range(NV):   # (j 0 its finger edge .. NV - 1 its wrist edge)
                v = v0 + (v1 - v0) * j / (NV - 1)
                IN[i, j] = (float(np.interp(v, vd, FD[i])), lp[i, 0] + v * ln[i, 0], lp[i, 1] + v * ln[i, 1])
        N = np.cross(np.gradient(IN, axis=1), np.gradient(IN, axis=0))
        N /= np.linalg.norm(N, axis=2)[..., None]
        N[N[..., 0] < 0] *= -1
        OUT = IN + N * T   # (its thickness along its face: even all over)
        outer = [[_hb(p) for p in row] for row in OUT]
        _slab(jp[HB], plate, outer, [[_hb(p) for p in row] for row in IN])
        _tube(jp[HB], trim, [row[0] for row in outer] + outer[-1][1:-1] + [row[-1] for row in outer[::-1]] +
              outer[0][-2:0:-1], edge, segs=6, closed=True)   # its rolled edge, all round
        mid = NV // 2
        if style in (2, 5):
            _tube(jp[HB], glow, [_hb(OUT[i, mid] + N[i, mid] * 0.0006) for i in range(NU)], 0.0008, segs=4)
        # the four spikes or studs evenly along the middle of its top (a spike on each knuckle had put the last one
        # down the side of the hand), leaning a little toward the fingers
        for k in range(4):
            fi = float(np.interp(sc[0] + (sc[-1] - sc[0]) * (k + 0.5) / 4, sc, np.arange(NU)))
            i0 = min(int(fi), NU - 2)
            a_ = fi - i0
            q = OUT[i0, mid] * (1 - a_) + OUT[i0 + 1, mid] * a_
            n = N[i0, mid] * (1 - a_) + N[i0 + 1, mid] * a_
            n /= np.linalg.norm(n)
            tf = np.array((0.0, -ln[i0, 0], -ln[i0, 1]))
            tf -= n * (n @ tf)
            tf /= np.linalg.norm(tf)
            d = _hb(n * math.cos(math.radians(14)) + tf * math.sin(math.radians(14)))
            q = _hb(q)
            if style == 0:
                _spike(jp[HB], trim, q - d * 0.0005, d, 0.0042, 0.0075)
            elif style == 1:
                _spike(jp[HB], trim, q - d * 0.0005, d, 0.0060, 0.0130)
            elif style == 4:
                jp[HB].sphere(trim, tuple(q + d * 0.0005), 0.0032, segs=8, rings=5)

        # ---- the thumb: a wing plate over its root, scales on its two bones, its tip
        A, B_, C, T = (JP[j] for j in S.THUMB)
        rw = S.dorsal(2, 3) + 0.0030
        wing = _lame(jp[2], plate, A + (A - B_) * 0.10, A + (B_ - A) * 0.80, rw, math.radians(170), t_pl * 1.2, JY[2],
                     n_arc=8, n_len=3, r_end=rw * 0.88, bulge=0.0015)
        for i, (j, a_, c_) in enumerate(((3, B_, C), (4, C, T))):
            rr = S.dorsal(j, j + 1) + lift
            spans = (((0.02, 0.55), (0.48, 1.02)), ((0.02, 1.0),))[i]
            for t0, t1 in spans:
                _lame(jp[j], plate, a_ + (c_ - a_) * t0, a_ + (c_ - a_) * t1, rr + 0.0017, math.radians(165), t_pl, JY[j],
                      n_arc=7, n_len=2, r_end=rr, point=({0: 0.006, 5: 0.007}.get(style, 0.0)) if i == 1 else 0.0)
        d0 = (T - C).normalized()
        if style == 4:
            _tube(jp[4], trim, [T, T + d0 * 0.010, T + d0 * 0.015 - JY[4] * 0.004], (0.0040, 0.0024, 0.0004), segs=6)
        elif style != 0:
            jp[4].sphere(plate, tuple(T - d0 * 0.002), S.dorsal(4, 5) + lift + 0.0004, segs=10, rings=6)
        if style == 6:
            jp[2].sphere(glow, tuple(wing[1][len(wing[1]) // 2] + JY[2] * 0.0015), 0.0030, segs=6, rings=4, smooth=False)

        # ---- the cuff, on the wrist: a leather sleeve, two lames over the wrist, a flared bell with rolled rims (an
        # existing style's: GRAPPLER TITAN's, ARC CLAW PHANTOM's, REGALIA STRIKER's in gold and black)
        cs = {0: 0, 1: 1, 2: 2, 4: 1, 5: 2, 6: 0}[style]
        W, el, up, side = JP[1], JZ[1], JY[1], JX[1]   # the wrist; toward the elbow; the back of the hand; the little's side

        def wq(x, y, z):   # gauntlet()'s cuff coordinates about its wrist: x out of the back, -y toward the elbow, z the thumb's side
            return W + up * x - el * y - side * z
        core = 'gaunt_dark' if style in (2, 5) else 'glove'
        rb = (0.038, 0.042, 0.035)[cs]
        _shaped(jp[1], core, wq(0, -0.045, -0.004), (1, 1, 1), _frame_of(up, -side, el), kind='cone', segs=24, depth=0.085,
                r1=rb - 0.003, r2=rb - 0.005)
        up_out = (up - side * 0.35).normalized()
        for k, (y0, y1) in enumerate(((0.018, 0.005), (0.009, -0.004))):
            _lame(jp[1], plate, wq(0, y0, 0.004), wq(0, y1, 0.002), rb + 0.0015 + 0.0016 * k, math.radians(190), t_pl, up_out,
                  n_arc=10, n_len=1)
        a_c, c_c = wq(0, -0.003, -0.001), wq(0, -0.086, -0.008)
        flare = (0.017, 0.024, 0.011)[cs]
        co = _lame(jp[1], plate, a_c, c_c, rb + 0.002, 0.0, t_pl * 1.3, up_out, n_arc=28, n_len=5, r_end=rb + 0.002 + flare,
                   ease=2.0, point=(0.022, 0.0, 0.012)[cs], closed=True)
        ax = (c_c - a_c).normalized()
        _tube(jp[1], trim, co[-1], edge * 1.8, segs=6, closed=True, up=ax)   # rolled rim at the elbow end
        _tube(jp[1], trim, co[0], edge * 1.3, segs=6, closed=True, up=ax)    # and at the wrist
        _tube(jp[1], glow, [q + (q - a_c - ax * ax.dot(q - a_c)).normalized() * 0.0006 for q in co[2]], 0.0008, segs=4,
              closed=True, up=ax)                                             # a thin glowing line
        return jp.parts
    return make


def grapple_beam(b):
    """The plasma tether, in its own frame: from the origin along +Y to 1 (the app stretches it to the ball), about
    1 across (scaled down to its width): three crossed ribbons of veined plasma round a bright core."""
    for k in range(3):
        a = math.pi * k / 3
        side = Vector((math.cos(a), 0, math.sin(a)))
        tmp = bmesh.new()
        lay = tmp.loops.layers.uv.new('UVMap')
        n = 8
        rows = []
        for i in range(n + 1):
            t = i / n
            w = 0.5 + 0.5 * math.sin(math.pi * t) * 0.6   # fuller in the middle
            rows.append([tmp.verts.new(tuple(Vector((0, t, 0)) + side * s * w)) for s in (-1, 1)])
        for i in range(n):
            f = tmp.faces.new((rows[i][0], rows[i][1], rows[i + 1][1], rows[i + 1][0]))
            for lp, uv in zip(f.loops, ((0, i * 0.5), (1, i * 0.5), (1, (i + 1) * 0.5), (0, (i + 1) * 0.5))):
                lp[lay].uv = uv
        b.add_bmesh(tmp, 'ball_plasma', smooth=False)
    b.cylinder('ball_filament', (0, 0.5, 0), 0.16, 1.0, segs=8, axis='Y', cap=False)


def grapple_flare(b):
    """A ball of plasma, radius 1 (the app sizes it): at the emitter and round the ball held."""
    b.sphere('ball_plasma', (0, 0, 0), 1.0, segs=16, rings=8, uv_scale=(2, 1))
    b.sphere('ball_spark', (0, 0, 0), 0.45, segs=10, rings=6)


def guitar(b):
    """AIR GUITAR's guitar (0.3.26; the owner, 2026-11-24: "manifest an actual guitar"): a hologram of plasma in the
    player's glow colour, in its own frame: the middle of its body at the origin, the neck along +X (the nut at 0.65,
    the head to 0.77), its face toward +Y, 1 m long. The game holds it by the hand on its neck (Game::botGuitar)."""
    # the body: two bouts of veined plasma, a bright rim round each
    for cx, r, sz in ((-0.075, 0.165, 0.96), (0.105, 0.120, 0.98)):
        b.sphere('ball_plasma', (cx, 0, 0), r, segs=28, rings=14, scale=(1.0, 0.13, sz), uv_scale=(2, 1))
        b.torus('ball_filament', (cx, 0, 0), r * 0.98, 0.006, segs=40, tsegs=6, axis='Y')
    b.torus('ball_spark', (-0.075, 0.020, 0), 0.045, 0.004, segs=24, tsegs=5, axis='Y')   # the sound hole's ring
    b.box('ball_spark', (-0.150, 0.022, 0), (0.014, 0.010, 0.075))                        # the bridge
    for x in (-0.02, 0.05):
        b.box('ball_filament', (x, 0.021, 0), (0.022, 0.008, 0.062))                      # the pickups
    # the neck, its frets closer toward the body, the head and its pegs
    b.box('ball_filament', (0.435, 0.006, 0), (0.43, 0.018, 0.044))
    x = 0.65
    for k in range(12):
        x -= 0.0365 * 0.9439 ** k
        b.box('ball_spark', (x, 0.016, 0), (0.003, 0.004, 0.046))
    b.box('ball_plasma', (0.71, 0.004, 0.0), (0.12, 0.014, 0.068))
    b.box('ball_spark', (0.651, 0.014, 0), (0.005, 0.008, 0.048))                         # the nut
    for k in range(3):
        for sd in (-1, 1):
            b.sphere('ball_spark', (0.675 + 0.034 * k, 0.0, sd * 0.043), 0.008, segs=8, rings=5)
    # six strings, from the bridge to the head
    for k in range(6):
        b.box('ball_spark', (0.270, 0.0235, -0.0175 + 0.007 * k), (0.84, 0.0014, 0.0014))


def _grapple_part(style, part):
    return lambda b: grapple(b, style, part)


def knuckleguard(b):
    """Rounded glass shell over the bumper box: centre (-0.022, 0.137, 0.010), half (0.064, 0.029, 0.048)."""
    tmp = bmesh.new()
    bmesh.ops.create_cube(tmp, size=1.0)
    bmesh.ops.scale(tmp, vec=(0.128, 0.058, 0.096), verts=tmp.verts)
    bmesh.ops.bevel(tmp, geom=tmp.edges[:] + tmp.verts[:], offset=0.022, segments=4, profile=0.5, affect='EDGES',
                    clamp_overlap=True)
    bmesh.ops.translate(tmp, vec=(-0.022, 0.137, 0.010), verts=tmp.verts)
    b.add_bmesh(tmp, 'knuckle_glass', smooth=True)


def shield(b):
    """Hexagonal energy shield, 0.40 x 0.64 m, hex texture + bright rim."""
    w, h = 0.20, 0.32
    hexpts = [Vector((w * math.cos(a), h * math.sin(a) * 1.0, 0)) for a in [math.radians(30 + 60 * k) for k in range(6)]]
    tmp = bmesh.new()
    lay = tmp.loops.layers.uv.new('UVMap')
    cv = tmp.verts.new((0, 0, 0.012))
    rim = [tmp.verts.new((p.x, p.y, 0.0)) for p in hexpts]
    for k in range(6):
        f = tmp.faces.new((cv, rim[k], rim[(k + 1) % 6]))
        for loop in f.loops:
            co = loop.vert.co
            loop[lay].uv = (0.5 + co.x / 0.40 * 1.6, 0.5 + co.y / 0.64 * 1.6 / 1.73)
    b.add_bmesh(tmp, 'shield_hex', smooth=False)
    for k in range(6):
        a, c = hexpts[k], hexpts[(k + 1) % 6]
        d = c - a
        rot = d.to_track_quat('Y', 'Z').to_matrix()
        b.box('shield_rim', tuple((a + c) / 2), (0.008, d.length + 0.008, 0.008), rot=rot)


def head(b):
    """Android head: smooth helmet, wraparound visor, ear pods, a crest fin."""
    b.sphere('avatar_shell', (0, -0.035, 0.03), 0.125, segs=32, rings=18, scale=(0.92, 1.12, 1.08))
    b.sphere('avatar_visor', (0, -0.005, 0.0), 0.121, segs=32, rings=12, scale=(0.95, 1.06, 0.42))
    for s in (-1, 1):
        b.cylinder('avatar_dark', (s * 0.112, -0.035, 0.0), 0.04, 0.03, segs=20, axis='X')
        b.torus('avatar_glow', (s * 0.128, -0.035, 0.0), 0.028, 0.003, segs=24, tsegs=5, axis='X')
    b.box('avatar_dark', (0, -0.06, 0.155), (0.012, 0.16, 0.03), bevel=0.005)
    b.cylinder('avatar_dark', (0, -0.05, -0.14), 0.045, 0.08, segs=16)


def torso(b):
    """Floating android torso (the head sits at 1.66 m): chest, shoulder pads, waist, chest light."""
    tmp = bmesh.new()
    bmesh.ops.create_cube(tmp, size=1.0)
    bmesh.ops.scale(tmp, vec=(0.34, 0.20, 0.36), verts=tmp.verts)
    bmesh.ops.bevel(tmp, geom=tmp.edges[:] + tmp.verts[:], offset=0.06, segments=4, profile=0.6, affect='EDGES',
                    clamp_overlap=True)
    bmesh.ops.translate(tmp, vec=(0, -0.04, 1.26), verts=tmp.verts)
    b.add_bmesh(tmp, 'avatar_shell', smooth=True)
    b.sphere('avatar_dark', (0, -0.04, 1.02), 0.13, segs=24, rings=12, scale=(1.05, 0.75, 0.9))
    for s in (-1, 1):
        b.sphere('avatar_shell', (s * 0.2, -0.04, 1.40), 0.075, segs=20, rings=10, scale=(1.0, 1.0, 0.8))
        b.torus('avatar_dark', (s * 0.2, -0.04, 1.40), 0.07, 0.008, segs=24, tsegs=5, axis='X')
    b.box('avatar_glow', (0, 0.063, 1.30), (0.12, 0.004, 0.012))
    b.box('avatar_glow', (0, 0.063, 1.255), (0.07, 0.004, 0.008))
    b.cylinder('avatar_dark', (0, -0.04, 1.49), 0.045, 0.09, segs=16)


PROPS = [('projectile', ball), ('projectile_shell', shell), ('spawner', spawner), ('strikezone', strikezone),
         ('lancer', lancer), ('ctlhand', ctlhand), *[('ctlhand_f%d' % f, ctlhand_finger(f)) for f in range(5)],
         ('gauntlet_0', gauntlet_0), ('gauntlet_1', gauntlet_1), ('gauntlet_2', gauntlet_2),
         ('gauntlet_0_hand', _gauntlet_part(0, 'hand')), ('gauntlet_0_cuff', _gauntlet_part(0, 'cuff')),
         ('gauntlet_1_hand', _gauntlet_part(1, 'hand')), ('gauntlet_1_cuff', _gauntlet_part(1, 'cuff')),
         ('gauntlet_2_hand', _gauntlet_part(2, 'hand')), ('gauntlet_2_cuff', _gauntlet_part(2, 'cuff')),
         ('knuckleguard', knuckleguard), ('shield', shield), ('head', head), ('torso', torso)]
PROPS += [('gauntlet_%d_%s' % (k, part), _grapple_part(k, part))
          for k in (4, 5, 6, 7) for part in ('hand', 'cuff', 'f0', 'f1', 'f2', 'f3', 'f4', 'fist', 'rig')]
PROPS += [('gauntlet_7_tail', _grapple_part(7, 'tail'))]   # (CLASSIC's cuff's tail)
PROPS += [('gauntlet_7_%s' % part, _grapple_part(7, part)) for part in ('j0', 'j1', 'j2', 'jm')]   # (CLASSIC's gripper prongs)
PROPS += [('grapple_beam', grapple_beam), ('grapple_flare', grapple_flare)]
PROPS += [('guitar', guitar)]
PROPS += [('gauntlet_%d_live' % k, live_gauntlet(k)) for k in LIVE_STYLES]   # (every gauntlet round the controller)


# ---- worked on by hand in Blender (the owner, 2026-12-04: "open it in blender for me so i can sculpt it myself from
# it's current form"). PA_PROPS_BLEND=<file.blend> saves the props as built to work on: a collection each, a piece
# per joint it rides (the knuckle plate and the back plate: j11, the middle metacarpal), and the hand round the
# controller they are built on to see them against (not exported). PA_PROPS_SCULPT=<such a file> builds the props
# found in it from it, as they stand there (moved, sculpted, their modifiers applied), the rest as ever.
_LIVE_NAMES = {0: 'STRIKER', 1: 'TITAN', 2: 'PHANTOM', 4: 'GRAPPLER', 5: 'ARC CLAW', 6: 'REGALIA', 7: 'CLASSIC'}
_JOINT_NAMES = ['palm', 'wrist: the cuff', 'thumb root: the wing', 'thumb 1', 'thumb 2', 'thumb tip',
                'index metacarpal', 'index 1', 'index 2', 'index 3', 'index tip',
                'knuckle plate', 'middle 1', 'middle 2', 'middle 3', 'middle tip',
                'ring metacarpal', 'ring 1', 'ring 2', 'ring 3', 'ring tip',
                'little metacarpal', 'little 1', 'little 2', 'little 3', 'little tip']
_PIECE_NAMES = {'back': 'back plate'}   # (pieces apart on a joint: the back plate, on the knuckle plate's)
_SHOW ={'gaunt_shell': (0.78, 0.24, 0.24), 'gaunt_trim': (0.88, 0.86, 0.80), 'gaunt_dark': (0.20, 0.20, 0.24),
         'gaunt_glow': (0.30, 0.70, 0.90), 'glove': (0.12, 0.12, 0.14)}   # (as the in-game pictures show them)


def _sculpted(path):
    """The pieces in a file saved with PA_PROPS_BLEND, by prop: [(object, joint)] in the order they were built."""
    if not path:
        return {}
    with bpy.data.libraries.load(path, link=False) as (src, dst):
        dst.objects = list(src.objects)
    found = {}
    for o in dst.objects:
        if o is not None and 'pa_prop' in o.keys():
            bpy.context.scene.collection.objects.link(o)
            found.setdefault(str(o['pa_prop']), []).append(o)
    print('worked on by hand, from %s: %s' % (path, ', '.join(sorted(found)) or 'nothing'))
    return {n: [(o, float(o['pa_joint'])) for o in sorted(v, key=lambda o: int(o['pa_order']))] for n, v in found.items()}


def _save_for_sculpting(path, kept):
    scene = bpy.context.scene
    scene.unit_settings.length_unit = 'MILLIMETERS'
    show = os.environ.get('PA_PROPS_SHOW', '')
    active = None
    for name, pieces in kept:
        live = name.startswith('gauntlet_') and name.endswith('_live')
        k = int(name.split('_')[1]) if live else -1
        coll = bpy.data.collections.new('%s (%s)' % (_LIVE_NAMES.get(k, name), name) if live else name)
        scene.collection.children.link(coll)
        for order, (obj, tag) in enumerate(pieces):
            for c in list(obj.users_collection):
                c.objects.unlink(obj)
            coll.objects.link(obj)
            obj['pa_prop'], obj['pa_joint'], obj['pa_order'] = name, int(tag), order
            j = int(tag)
            # (its builder's name: <prop>_jNN, or <prop>_jNN_<piece> for a piece apart on that joint; then _<kind>)
            rest = obj.name[len('%s_j%02d_' % (name, j)):] if obj.name.startswith('%s_j%02d_' % (name, j)) else ''
            piece = rest.rsplit('_', 1)[0] if '_' in rest else ''
            label = _PIECE_NAMES.get(piece, piece) if piece else (_JOINT_NAMES[j] if live else 'piece')
            obj.name = '%s %s (j%02d)' % (_LIVE_NAMES.get(k, name), label, j)
            if name == show and j == 11 and not piece:
                active = obj
        scene.view_layers[0].layer_collection.children[coll.name].hide_viewport = bool(show) and name != show
    for m in bpy.data.materials:   # (a plain look to sculpt against: the props' own materials are made for the bake)
        col = _SHOW.get(m.name.split('.')[0])
        if col:
            m.diffuse_color = col + (1.0,)
            nt = m.node_tree
            nt.nodes.clear()
            bsdf = nt.nodes.new('ShaderNodeBsdfPrincipled')
            bsdf.inputs['Base Color'].default_value = col + (1.0,)
            bsdf.inputs['Roughness'].default_value = 0.45
            nt.links.new(bsdf.outputs[0], nt.nodes.new('ShaderNodeOutputMaterial').inputs['Surface'])
    # the hand round the controller, as the armour is built on it: to see the pieces against, not exported
    S = live_hand_spec
    b = open(os.path.join(S.ASSETS, 'hand_live_right.mdl'), 'rb').read()
    nv, ni = struct.unpack_from('<2I', b, 8)
    idx = np.frombuffer(b, '<u4', ni, 24 + nv * 44).reshape(-1, 3)
    me = bpy.data.meshes.new('hand round the controller')
    me.from_pydata([tuple(_hb(p)) for p in S.POS], [], [tuple(int(i) for i in t) for t in idx])
    for p in me.polygons:
        p.use_smooth = True
    skin = bpy.data.materials.new('hand (reference)')
    skin.diffuse_color = (0.77, 0.63, 0.43, 1.0)
    me.materials.append(skin)
    hand = bpy.data.objects.new('hand round the controller (reference: not exported, not selectable)', me)
    hc = bpy.data.collections.new('hand (reference)')
    scene.collection.children.link(hc)
    hc.objects.link(hand)
    hand.hide_select = True
    if active is not None:
        scene.view_layers[0].objects.active = active
        active.select_set(True)
    # every 3D view on the back of the hand (Blender's right view: the back of the hand faces +X, the fingers -Z),
    # close up, in solid shading with the pieces' colours
    centre = sum((Vector(_hb(p)) for p in S.POS[::25]), Vector()) / len(S.POS[::25])
    for scr in bpy.data.screens:
        for area in scr.areas:
            if area.type != 'VIEW_3D':
                continue
            sp = area.spaces.active
            sp.clip_start, sp.clip_end = 0.001, 100.0
            sp.shading.type = 'SOLID'
            sp.shading.color_type = 'MATERIAL'
            sp.overlay.grid_scale = 0.01
            r3 = sp.region_3d
            r3.view_perspective = 'PERSP'
            r3.view_location = centre
            r3.view_distance = 0.30
            r3.view_rotation = Euler((math.pi / 2, 0.0, math.pi / 2)).to_quaternion()
    bpy.ops.wm.save_as_mainfile(filepath=path)
    print('saved for working on by hand:', path)


def main():
    out = common.out_path() or os.path.join(os.getcwd(), 'props.npz')
    common.reset_scene()
    pos, nrm, uv0, uv1, mat, names, objects = [], [], [], [], [], [], []
    only = [x for x in os.environ.get('PA_PROPS', '').split(',') if x]   # (a quicker run: these names' prefixes)
    sculpted = _sculpted(os.environ.get('PA_PROPS_SCULPT', ''))
    kept = []
    for name, fn in PROPS:
        if only and not any(name.startswith(o) for o in only):
            continue
        if name in sculpted:
            pieces = sculpted[name]
        else:
            bld = common.Builder(name)
            joints = fn(bld)
            # (a gauntlet round the controller hands back its pieces by the joint each rides: that joint in uv1.x)
            parts = [(bld, 0.0)] + ([(jb, float(_joint_key(j)[0])) for j, jb in sorted(joints.items(),
                                     key=lambda kv: _joint_key(kv[0]))] if isinstance(joints, dict) else [])
            pieces = [(o, t) for pb, t in parts for o in pb.to_objects().values()]
        kept.append((name, pieces))
        for obj, tag in pieces:
            ev = obj.evaluated_get(bpy.context.evaluated_depsgraph_get()) if name in sculpted else None
            me = ev.to_mesh() if ev else obj.data   # (a piece from the file as it stands there: moved, its modifiers on)
            M = obj.matrix_world.copy() if ev else None
            R = M.to_3x3().inverted().transposed() if ev else None
            me.calc_loop_triangles()
            uvs = np.zeros(len(me.loops) * 2, np.float32)
            if 'UVMap' in me.uv_layers:
                me.uv_layers['UVMap'].data.foreach_get('uv', uvs)
            uvs = uvs.reshape(-1, 2)
            base = len(names)
            for m in me.materials:
                names.append(re.sub(r'\.\d{3}$', '', m.name) if ev else m.name)   # (gaunt_shell.001 read in: gaunt_shell)
                objects.append(name)
            for tri in me.loop_triangles:
                poly = me.polygons[tri.polygon_index]
                for k in range(3):
                    li = tri.loops[k]
                    vi = me.loops[li].vertex_index
                    p = me.vertices[vi].co
                    n = me.vertices[vi].normal if poly.use_smooth else poly.normal
                    if ev:
                        p, n = M @ p, (R @ n).normalized()
                    pos.append((p.x, p.z, -p.y))       # app / frame space: x right, y up, -z forward
                    nrm.append((n.x, n.z, -n.y))
                    uv0.append((uvs[li][0], 1.0 - uvs[li][1]))
                    uv1.append((tag, 0.0))
                    mat.append(base + poly.material_index)
            if ev:
                ev.to_mesh_clear()
    np.savez_compressed(out, pos=np.array(pos, np.float32), nrm=np.array(nrm, np.float32), uv0=np.array(uv0, np.float32),
                        uv1=np.array(uv1, np.float32), mat=np.array(mat, np.int32), names=np.array(names),
                        objects=np.array(objects))
    print('exported', out, len(pos) // 3, 'tris')
    if os.environ.get('PA_PROPS_BLEND'):
        _save_for_sculpting(os.environ['PA_PROPS_BLEND'], kept)


main()
