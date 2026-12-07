"""Project Arena arena: the court and the stadium around it, built and lit together in one Cycles scene.

Court (gameplay dimensions from the recovered collision): interior 19 x 5 x 4 m, foul zones |x| 4.75..9.5 m,
team 0 (blue) at -X, team 1 (orange) at +X. The design is original: polished dark floor with a pale runway, steel
ribs with light inlays, glass bays to a luminous light-slat gallery, hex-energy end zones, holographic targets.

Outputs (npz, app space): <out>/court.npz (lit + emit + glass + fx, court lightmap) and <out>/environment.npz.
Also writes arena_reflection.cube from the same court and ceiling.
Run: blender -b --factory-startup -P tools/blender/make_arena.py -- <out_dir> [preview] [--reflection-only]
"""
import math
import os
import random
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

import common  # noqa: E402
import palette  # noqa: E402

HX, HY, H = 9.5, 2.5, 4.0
FOUL = 4.75
RIBS = [-9.5, -7.125, -4.75, -2.375, 0.0, 2.375, 4.75, 7.125, 9.5]
SQ3 = math.sqrt(3.0)
# a glow card (additive: it writes no depth, only tested against what is under it) is never flush with an opaque top
# under it: flush, it flickers in and out on the headset, the farther the more (the owner, 2026-12-03: "z fighting ...
# the far side of the court's arena lines"). 5 mm up: too little to see, 15 times what the depth can tell apart at the
# court's far end (tools/build_open_assets.py fix_flush parts every other flush pair in the exports)
GLOW_LIFT = 0.005
rnd = random.Random(7)


def tm(x):
    return 't0' if x < 0 else 't1'


def halo_line(b, mat, a, c, normal, width, glow):
    """Additive soft halo card along segment a->c (in the plane facing `normal`), `glow` metres wide."""
    a, c, n = Vector(a), Vector(c), Vector(normal).normalized()
    d = (c - a)
    side = d.cross(n).normalized() * glow / 2
    off = n * 0.004
    b.quad(mat, (a - side + off, a + side + off, c + side + off, c - side + off),
           uv=((0, 0), (1, 0), (1, 1), (0, 1)))


def hex_card(b, mat, center, u_axis, v_axis, su, sv, cell=0.30):
    """Hex overlay card; the texture covers 4 x 4*sqrt3 cells, so tile it at the right aspect."""
    tu = su / (4 * cell)
    tv = sv / (4 * cell * SQ3)
    b.card(mat, center, u_axis, v_axis, su, sv, uv=((0, 0), (tu, 0), (tu, tv), (0, tv)))


# =============================================================================== court
def neon(b, a, c, tone, r=0.011, glow=0.13):
    """A glowing neon tube from a to c: emissive core and two crossed soft halo cards. tone: 'white' or 't0' / 't1'.
    (Its energy pulse card is gone: the owner, 2026-12-05, had the pulses removed.)"""
    a, c = Vector(a), Vector(c)
    d = c - a
    ln = d.length
    if ln < 1e-4:
        return
    ax = d.normalized()
    mid = (a + c) / 2
    rot = ax.to_track_quat('Z', 'Y').to_matrix().to_4x4()
    core = 'neon_' + tone
    import bmesh
    tmp = bmesh.new()
    bmesh.ops.create_cone(tmp, cap_ends=True, segments=10, radius1=r, radius2=r, depth=ln + r)
    bmesh.ops.transform(tmp, matrix=Matrix.Translation(mid) @ rot, verts=tmp.verts)
    b.add_bmesh(tmp, core, smooth=True)
    side1 = ax.cross(Vector((0, 0, 1)) if abs(ax.z) < 0.9 else Vector((1, 0, 0))).normalized()
    side2 = ax.cross(side1).normalized()
    halo = 'halo' if tone == 'white' else 'halo_' + tone
    # (a tube along the floor: its flat halo lies in the floor's plane, so it sits GLOW_LIFT above it)
    on_floor = abs(a.z) < 1e-6 and abs(c.z) < 1e-6
    lift = Vector((0, 0, GLOW_LIFT if on_floor else 0.0))
    for sd in (side1, side2):
        b.card(halo, mid + (lift if abs(sd.z) < 1e-6 else Vector((0, 0, 0))), sd, ax, glow, ln + glow * 0.5, double=True)


def build_court(b):
    """A glass arena drawn in neon: transparent walls and roof (spectators see straight in), neon tubes on every
    edge and rib (white-cyan mid court, team colour in the end zones), a polished floor with a faint neon grid."""
    # ---- floor: polished dark tiles; seams are a faint neon grid (lit floor seams + additive glow)
    nx, ny, gap = 16, 4, 0.014
    tx, ty = 2 * HX / nx, 2 * HY / ny
    b.box('floor_seam', (0, 0, -0.02), (2 * HX, 2 * HY, 0.02))
    for i in range(nx):
        for j in range(ny):
            cx, cy = -HX + tx * (i + 0.5), -HY + ty * (j + 0.5)
            if abs(cx) > FOUL:
                name = 'floor_end_' + tm(cx)
            else:
                name = 'floor_runway' if j in (1, 2) else 'floor_tile'
            b.box(name, (cx, cy, -0.006), (tx - gap, ty - gap, 0.012), bevel=0.003, segments=1)
    for i in range(1, nx):
        x = -HX + tx * i
        b.card('grid_' + ('white' if abs(x) < FOUL - 0.01 else tm(x)), (x, 0, 0.001), (1, 0, 0), (0, 1, 0), 0.06, 2 * HY)
    for j in range(1, ny):
        y = -HY + ty * j
        for x0, x1, tone in ((-HX, -FOUL, 't0'), (-FOUL, FOUL, 'white'), (FOUL, HX, 't1')):
            b.card('grid_' + tone, ((x0 + x1) / 2, y, 0.001), (0, 1, 0), (1, 0, 0), 0.06, x1 - x0)
    # floor markings: foul lines, centre line, player areas, centre emblem
    for x in (-FOUL, FOUL):
        b.box('foul_' + tm(x), (x, 0, 0.0015), (0.05, 2 * HY - 0.01, 0.003))
        halo_line(b, 'halo_' + tm(x), (x, -HY + 0.02, 0.002), (x, HY - 0.02, 0.002), (0, 0, 1), 0.05, 0.5)
    for k in range(-5, 6):
        b.box('center_mark', (0, k * 0.42, 0.001), (0.025, 0.24, 0.002))
    for x in (-7.0, 7.0):
        b.ring('area_' + tm(x), (x, 0, 0.0015), 0.86, 0.90, 0.003, segs=96)
        b.ring('halo_' + tm(x), (x, 0, 0.003 + GLOW_LIFT), 0.78, 0.98, 0.0, segs=96)   # (over the ring's top, 0.003)
    b.disc('emblem_fx', (0, 0, 0.003 + GLOW_LIFT), 1.05, segs=64)   # (over the centre marks' and rings' tops)

    # ---- glass: side walls, roof, back walls (team-tinted in the end zones), hex energy on the end-zone glass
    for side in (-1, 1):
        y = side * HY
        for x0, x1 in ((-HX, -FOUL), (-FOUL, FOUL), (FOUL, HX)):
            xc = 0.5 * (x0 + x1)
            g = 'glass' if abs(xc) < FOUL else 'glass_' + tm(xc)
            b.quad(g, ((x0, y, 0.0), (x1, y, 0.0), (x1, y, H), (x0, y, H)))
            if abs(xc) > FOUL:
                hex_card(b, 'hex_' + tm(xc), (xc, y - side * 0.004, H / 2), (side, 0, 0), (0, 0, 1), x1 - x0 - 0.04, H - 0.04)
    for x0, x1 in ((-HX, -FOUL), (-FOUL, FOUL), (FOUL, HX)):
        xc = 0.5 * (x0 + x1)
        g = 'glass' if abs(xc) < FOUL else 'glass_' + tm(xc)
        b.quad(g, ((x0, -HY, H), (x1, -HY, H), (x1, HY, H), (x0, HY, H)))
        if abs(xc) > FOUL:
            hex_card(b, 'hex_' + tm(xc), (xc, 0, H - 0.004), (1, 0, 0), (0, -1, 0), x1 - x0 - 0.04, 2 * HY - 0.04)
    for side in (-1, 1):
        x = side * HX
        t = tm(x)
        b.quad('glass_back_' + t, ((x, -HY, 0), (x, HY, 0), (x, HY, H), (x, -HY, H)))
        # (no ring on the back wall: the owner, 2026-11-26: rings "should only represent where the strike zones are";
        # the game draws each player's strike zone where it is)
        hex_card(b, 'hex_back_' + t, (x - side * 0.006, 0, H / 2), (0, side, 0), (0, 0, 1), 2 * HY - 0.04, H - 0.04)

    # ---- neon: the arena's outline
    def zone(x0, x1):
        return 'white' if abs((x0 + x1) / 2) < FOUL else tm((x0 + x1) / 2)
    for y in (-HY, HY):
        for z in (0.0, H):
            for x0, x1 in ((-HX, -FOUL), (-FOUL, FOUL), (FOUL, HX)):
                neon(b, (x0, y, z), (x1, y, z), zone(x0, x1), r=0.014, glow=0.16)
    for x in RIBS:
        tone = 'white' if abs(x) < FOUL - 0.01 else tm(x)
        big = abs(abs(x) - FOUL) < 0.01 or abs(abs(x) - HX) < 0.01
        r, gl = (0.016, 0.2) if big else (0.008, 0.10)
        for y in (-HY, HY):
            neon(b, (x, y, 0), (x, y, H), tone, r=r, glow=gl)
        neon(b, (x, -HY, H), (x, HY, H), tone, r=r, glow=gl)
        if abs(abs(x) - HX) < 0.01:
            neon(b, (x, -HY, 0), (x, HY, 0), tone, r=r, glow=gl)
    # inner portal outline on the back walls
    for side in (-1, 1):
        x = side * (HX - 0.01)
        t = tm(x)
        z0, z1, y0 = 0.45, H - 0.3, HY - 0.3
        for a, c in (((x, -y0, z0), (x, y0, z0)), ((x, -y0, z1), (x, y0, z1)), ((x, -y0, z0), (x, -y0, z1)), ((x, y0, z0), (x, y0, z1))):
            neon(b, a, c, t, r=0.006, glow=0.08)
    # a subtle waist-height line along the mid-court glass
    for y in (-HY, HY):
        neon(b, (-FOUL, y, 1.1), (FOUL, y, 1.1), 'white', r=0.004, glow=0.05)


# =============================================================================== stadium
def build_environment(b):
    # dais: a rim around the court footprint (open underneath, so the floor reflection shows through)
    for y0, y1 in ((-5.5, -2.6), (2.6, 5.5)):
        b.box('dais', (0, (y0 + y1) / 2, -0.30), (25.0, y1 - y0, 0.56), bevel=0.03)
    for x0, x1 in ((-12.5, -9.6), (9.6, 12.5)):
        b.box('dais', ((x0 + x1) / 2, 0, -0.30), (x1 - x0, 5.2, 0.56), bevel=0.03)
    # the light line on top of the dais, just inside its edge (until 2026-12-03 on its outer face, behind the rounded
    # edge: a sliver blinking as dots from the court; build_open_assets.py seat_light_line moves an older export's)
    for y in (-5.46, 5.46):
        b.box('light_line', (0, y, -0.009), (24.9, 0.02, 0.02))
    for x in (-12.46, 12.46):
        b.box('light_line', (x, 0, -0.009), (0.02, 10.94, 0.02))

    # luminous light-slat galleries around the court (what you see through the glass): each end's in its colour, the
    # middle panel of each side as it was (PR #34; until 2026-12-04 blue and violet in turn)
    for side in (-1, 1):
        y = side * 7.6
        b.box('structure', (0, y + side * 0.15, 1.7), (28.0, 0.2, 4.8))
        for k in range(7):
            xc = -12.0 + k * 4.0
            b.card('slats' if xc == 0 else 'slats_' + tm(xc), (xc, y, 1.9), (side, 0, 0), (0, 0, 1), 3.7, 3.4,   # faces the court
                   uv=((0, 0), (2.3, 0), (2.3, 1), (0, 1)))
            b.box('structure', (xc + 2.0, y - side * 0.05, 1.7), (0.3, 0.3, 4.8), bevel=0.02)
        b.box('structure', (0, y - side * 0.05, 3.75), (28.0, 0.3, 0.3), bevel=0.02)
        b.box('structure', (0, y - side * 0.05, 0.05), (28.0, 0.3, 0.3), bevel=0.02)
        # the pit's header: a hairline in each end's colour along the top beam's face (its back on the face)
        for x0, x1 in ((-13.64, 0.0), (0.0, 13.64)):
            b.box('band_' + tm(x0 + x1), ((x0 + x1) / 2, side * 7.394, 3.825), (x1 - x0, 0.012, 0.05))
            # (drawn as a soft line 5 mm in front of it: glow_card)
            glow_card(b, 'glow_' + tm(x0 + x1), ((x0 + x1) / 2, side * 7.383, 3.825), (1, 0, 0), x1 - x0,
                      (0, -side, 0), 0.17)
    for side in (-1, 1):
        x = side * 13.6
        b.box('structure', (x + side * 0.15, 0, 1.7), (0.2, 15.2, 4.8))
        for k in range(4):
            yc = -5.7 + k * 3.8
            b.card('slats_' + tm(x), (x, yc, 1.9), (0, -side, 0), (0, 0, 1), 3.5, 3.4, uv=((0, 0), (2.2, 0), (2.2, 1), (0, 1)))
        b.box('band_' + tm(x), (side * 13.644, 0, 3.825), (0.012, 14.78, 0.05))
        glow_card(b, 'glow_' + tm(x), (side * 13.633, 0, 3.825), (0, 1, 0), 14.78, (-side, 0, 0), 0.17)

    # stands rising behind and above the galleries, with a crowd and their lights.
    # Aisles (owner, 2026-10-21: "stairs through the stands showing how the fans got to their seats"): along each side
    # stand at SIDE_AISLES (x), across each end stand at END_AISLES (y); nobody sits in them (the random draws are made
    # as before, so everyone else keeps their seat, height and light)
    SIDE_AISLES, END_AISLES, AISLE_W = (-10.0, -3.5, 3.5, 10.0), (-4.0, 4.0), 1.2

    def in_aisle(p):
        if abs(p.y) > 8.0 and abs(p.x) < 14.0:   # a side stand: aisles along x
            return any(abs(p.x - a) < AISLE_W * 0.5 + 0.12 for a in SIDE_AISLES)
        return any(abs(p.y - a) < AISLE_W * 0.5 + 0.12 for a in END_AISLES)

    def seat_row(p0, p1, z, facing, twinkle_team):
        n = max(2, int((Vector(p1) - Vector(p0)).length / 0.62))
        for i in range(n):
            if rnd.random() < 0.28:
                continue
            p = Vector(p0).lerp(Vector(p1), (i + 0.5) / n)
            hgt = 0.48 + rnd.random() * 0.12
            light = rnd.random() < 0.33
            lift = rnd.random() if light else 0.0
            u = rnd.random() if light else 0.0
            tw = rnd.random() if light else 0.0
            if in_aisle(p):
                continue
            f = Vector(facing)
            body_c = p + Vector((0, 0, z + hgt / 2 + 0.05))
            b.box('crowd', body_c, (0.36 if abs(f.y) > 0.5 else 0.30, 0.30 if abs(f.y) > 0.5 else 0.36, hgt))
            b.sphere('crowd', body_c + Vector((0, 0, hgt / 2 + 0.11)), 0.095, segs=6, rings=4, smooth=True)
            if light:
                lc = body_c + f * 0.2 + Vector((0, 0, hgt / 2 + lift * 0.35))
                mat = 'twinkle_' + (twinkle_team if tw < 0.7 else 'w')
                up = Vector((0, 0, 1))
                side_ax = f.cross(up)
                b.card(mat, lc, side_ax, up, 0.06, 0.06, uv=((u, 0), (u, 0), (u, 1), (u, 1)), double=True)

    def stairs(along_x, a, c, k, side, tone):
        """one tier's stairs in an aisle: a tinted tread over the tier and a half step at its back (0.31 m up, half
        of the next tier's 0.62), so the aisle climbs in even steps; a light edge on each step's nose (in the bake;
        the game draws a soft line along it: soft_line)"""
        top = 4.2 + k * 0.62
        d = 0.95
        h = AISLE_W / 2
        if along_x:   # a side stand: the aisle runs outward along y at x = a; c = the tier's centre (y)
            b.box('stairs_' + tone, (a, c, top + 0.012), (AISLE_W, d, 0.024))
            b.box('stairs_' + tone, (a, c + side * d / 4, top + 0.155), (AISLE_W, d / 2, 0.31))
            for y, z in ((c - side * (d / 2 - 0.015), top + 0.026), (c + side * 0.015, top + 0.312)):
                b.box('stairs_edge_' + tone, (a, y, z), (AISLE_W, 0.03, 0.012))
                soft_line(b, 'line_stair_' + tone, ((a - h, y), (a + h, y)), z, closed=False)
        else:         # an end stand: the aisle runs outward along x at y = a; c = the tier's centre (x)
            b.box('stairs_' + tone, (c, a, top + 0.012), (d, AISLE_W, 0.024))
            b.box('stairs_' + tone, (c + side * d / 4, a, top + 0.155), (d / 2, AISLE_W, 0.31))
            for x, z in ((c - side * (d / 2 - 0.015), top + 0.026), (c + side * 0.015, top + 0.312)):
                b.box('stairs_edge_' + tone, (x, a, z), (0.03, AISLE_W, 0.012))
                soft_line(b, 'line_stair_' + tone, ((x, a - h), (x, a + h)), z, closed=False)

    # the bowl's ribbon (PR #34): this tier's edge a light in each end's colour, a soft glow over its riser
    RIBBON_TIER = 4

    def ribbon(c, along, length, out, t):
        """the edge trim of the ribbon's tier (centre c, running along `along`, `out` toward the court) and its glow
        3 cm in front of it (soft_strip up the riser: brightest level with the trim)"""
        c, along, out = Vector(c), Vector(along), Vector(out)
        b.box('band_' + t, c, tuple(abs(v) for v in (along * length + out * 0.04 + Vector((0, 0, 0.04)))))
        glow_card(b, 'glow_' + t, c + out * 0.03, along, length, out, 0.14)   # (the trim drawn as a soft line)
        b.card('wash_' + t, c + out * 0.05, out.cross(Vector((0, 0, 1))) * -1, (0, 0, 1), length, 0.32,
               uv=((0, 0), (0, 1), (1, 1), (1, 0)))

    tiers = 9
    for side in (-1, 1):
        for k in range(tiers):
            y = side * (8.4 + k * 0.95)
            z = 4.2 + k * 0.62
            length = 30.0 + k * 1.6
            b.box('stand', (0, y, z - 0.25), (length, 0.95, 0.5), bevel=0.02)
            if k == RIBBON_TIER:
                for x0, x1 in ((-length / 2, 0.0), (0.0, length / 2)):
                    ribbon(((x0 + x1) / 2, y - side * 0.47, z - 0.02), (1, 0, 0), x1 - x0, (0, -side, 0), tm(x0 + x1))
            else:
                b.box('stand_edge', (0, y - side * 0.47, z - 0.02), (length, 0.04, 0.04))
            seat_row((-length / 2 + 0.6, y + side * 0.1, 0), (length / 2 - 0.6, y + side * 0.1, 0), z,
                     (0, -side, 0), 't0' if rnd.random() < 0.5 else 't1')
            for a in SIDE_AISLES:   # (each in its end's colour: until 2026-12-04 blue and pink in turn)
                stairs(True, a, y, k, side, tm(a))
        b.box('structure', (0, side * (8.4 + tiers * 0.95 + 0.3), 4.2 + tiers * 0.62 / 2), (36.0, 0.4, tiers * 0.62 + 1.0))
    for side in (-1, 1):
        team = 't0' if side < 0 else 't1'
        for k in range(tiers):
            x = side * (14.4 + k * 0.95)
            z = 4.2 + k * 0.62
            width = 15.0 + k * 1.9
            b.box('stand', (x, 0, z - 0.25), (0.95, width, 0.5), bevel=0.02)
            if k == RIBBON_TIER:
                ribbon((x - side * 0.47, 0, z - 0.02), (0, 1, 0), width, (-side, 0, 0), team)
            else:
                b.box('stand_edge', (x - side * 0.47, 0, z - 0.02), (0.04, width, 0.04))
            seat_row((x + side * 0.1, -width / 2 + 0.6, 0), (x + side * 0.1, width / 2 - 0.6, 0), z, (-side, 0, 0), team)
            for a in END_AISLES:
                stairs(False, a, x, k, side, team)

    build_ceiling(b)

    # sky
    b.sphere('sky', (0, 0, 0), 300.0, segs=48, rings=24, smooth=True)


# =============================================================================== the ceiling (PR #34)
# The owner's Option A (her PR #34, 2026-12-04: "yes rebuild the lights properly for 0.3.29"), built here so the bake
# lights it and every arena build keeps it: in place of the steel truss, its 20 spotlights and the cube screen, a slim
# dark halo ring of soft light over the court, and a closed screen pod under its middle with the game's live board on
# its four faces. Each end's lights in its colour (cyan -X, amber +X: palette T0 / T1), marked as the court's end lights
# are (names _t0 / _t1), so a country's colour and The Crowd's cheers reach them too.
HALO_Z = (8.98, 9.17, 9.36)       # its underside, its waist (the widest), its top
# (its long sides 45 cm further out than the PR's, where the truss's were: the PC spectator's TOP camera, 11 m up over
# the near side (main.cpp courtCamera 5), sees past its inside to 30 cm beyond the court's near edge, as it saw past
# the truss; at the PR's 4.85 m it hid the near 30% of the court's floor)
HALO_OUT = (11.15, 6.20, 1.65)    # its outside at the waist: half length, half width, corner radius
HALO_IN = (10.25, 5.30, 1.15)     # its inside at the waist
HALO_COVE = 0.12                  # the cove's depth up into its underside
WIRE_TOP = 15.2                   # where the ring's wires and the pod's pole end, up in the dark
# the screen pod: the game draws the live board (main.cpp drawJumbotron) on four faces 1.712 m out round (0, 0, 8),
# 3.15 x 1.55 m; the pod's faces stand just behind it, square across the board's width (corners cut 8 cm), with the
# screen 5 mm in front of them as before, so nothing of the pod comes between the board and anyone looking at it.
# Above and below the board it narrows, its corners cut wider, and it is closed top and bottom.
POD_FACE, POD_CUT = 1.70, 0.08
POD_Z = (6.97, 7.14, 8.86, 9.04)  # its bottom, the board band's bottom and top, its top
POD_END = ((1.42, 0.32), (1.48, 0.30))   # its bottom's and top's half size and corner cut


def rrect(hx, hy, r, steps=8):
    """A rounded rectangle (half length hx, half width hy, corner radius r) seen from above, counter-clockwise from
    the middle of its +X end, with a point in the middle of each side: every outline made here has its points in the
    same places round it, so a loft joins two of them point to point, and the ends' colours part at x = 0."""
    pts = []
    for q in range(4):
        a0 = q * math.pi / 2
        pts.append((math.cos(a0) * hx, math.sin(a0) * hy))
        cx, cy = (hx - r) * (1 if q in (0, 3) else -1), (hy - r) * (1 if q in (0, 1) else -1)
        for k in range(steps + 1):
            a = a0 + (math.pi / 2) * k / steps
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def chamfered(h, cut):
    """A square (half size h) with its corners cut `cut` across, counter-clockwise from the middle of its +X side, with
    a point in the middle of each side (as rrect)."""
    c = h - cut
    return [(h, 0), (h, c), (c, h), (0, h), (-c, h), (-h, c), (-h, 0), (-h, -c), (-c, -h), (0, -h), (c, -h), (h, -c)]


def halves(pts):
    """A closed outline from rrect / chamfered cut in two at x = 0: (its -X half, its +X half), each from end to end."""
    n = len(pts)
    mids = [i for i, (x, y) in enumerate(pts) if abs(x) < 1e-9]
    top, bot = (mids[0], mids[1]) if pts[mids[0]][1] > 0 else (mids[1], mids[0])
    walk = lambda i0, i1: [pts[(i0 + k) % n] for k in range((i1 - i0) % n + 1)]
    return walk(top, bot), walk(bot, top)


def loft(b, mat, lo, z_lo, hi, z_hi, outward=True, smooth=False):
    """Quads joining two closed outlines point to point (lo at z_lo, hi at z_hi), facing out from the middle or in."""
    import bmesh
    tmp = bmesh.new()
    A = [tmp.verts.new((x, y, z_lo)) for x, y in lo]
    B = [tmp.verts.new((x, y, z_hi)) for x, y in hi]
    n = len(lo)
    for i in range(n):
        j = (i + 1) % n
        tmp.faces.new((A[i], A[j], B[j], B[i]) if outward else (A[j], A[i], B[i], B[j]))
    b.add_bmesh(tmp, mat, smooth=smooth)


def flat_band(b, mat, outer, inner, z, up):
    """The flat band between two closed outlines at height z, facing up or down."""
    import bmesh
    tmp = bmesh.new()
    O = [tmp.verts.new((x, y, z)) for x, y in outer]
    I = [tmp.verts.new((x, y, z)) for x, y in inner]
    n = len(outer)
    for i in range(n):
        j = (i + 1) % n
        tmp.faces.new((O[i], O[j], I[j], I[i]) if up else (I[i], I[j], O[j], O[i]))
    b.add_bmesh(tmp, mat)


def cap(b, mat, pts, z, up):
    """A closed outline's flat cap at height z (a fan from its middle), facing up or down."""
    import bmesh
    tmp = bmesh.new()
    c = tmp.verts.new((0, 0, z))
    P = [tmp.verts.new((x, y, z)) for x, y in pts]
    for i in range(len(P)):
        j = (i + 1) % len(P)
        tmp.faces.new((c, P[i], P[j]) if up else (c, P[j], P[i]))
    b.add_bmesh(tmp, mat)


def tube(b, mat, pts, z, r, closed=True, sides=8):
    """A light tube of radius r along a level outline at height z, its section mitred at each bend so it keeps its
    width; an open one (closed=False) ends square, to meet the next one there."""
    import bmesh
    tmp = bmesh.new()
    P = [Vector((x, y, z)) for x, y in pts]
    n = len(P)
    up = Vector((0, 0, 1))
    rings = []
    for i in range(n):
        if closed or 0 < i < n - 1:
            d0, d1 = (P[i] - P[i - 1]).normalized(), (P[(i + 1) % n] - P[i]).normalized()
            t = (d0 + d1).normalized()
            m = 1.0 / max(0.5, d0.dot(t))
        else:
            t, m = ((P[1] - P[0]) if i == 0 else (P[-1] - P[-2])).normalized(), 1.0
        side = t.cross(up).normalized()
        rings.append([tmp.verts.new(P[i] + side * (r * m * math.cos(2 * math.pi * k / sides))
                                    + up * (r * math.sin(2 * math.pi * k / sides))) for k in range(sides)])
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        for k in range(sides):
            l = (k + 1) % sides
            tmp.faces.new((rings[i][k], rings[j][k], rings[j][l], rings[i][l]))
    b.add_bmesh(tmp, mat, smooth=True)


def tube_ends(b, pts, z, r, mat='band'):
    """A tube round a closed outline in the ends' colours: cyan round its -X half, amber round its +X half."""
    for t, half in zip(('t0', 't1'), halves(pts)):
        tube(b, mat + '_' + t, half, z, r, closed=False)


# SOFT LINES (the owner, 2026-12-05, on MOJO: "I feel like i saw the lines dancing flickering again"): from the court a
# light tube 2-3 cm across is a line a pixel or two wide, and as the head moves the samples along its edges come and go,
# so it dances, SMOOTH EDGES 4X or not. The game draws each of the ceiling's tubes as a soft line instead (palette
# softline, render.cpp MAT_SOFTLINE): a ribbon turned about the tube's line to face the eye, its light fading to nothing
# at both edges, with as much light across it as the tube, seen from anywhere. The tubes (palette drawn=False) still
# light the bake. The stairs' light noses (as bright as the ceiling's lines since then) the same. The flat bands (the
# pit's header, the end walls', the bowl's) face the court: a soft card for each (glow_card), a little in front of it.
def soft_line(b, mat, pts, z, closed=True):
    """A soft line along a level outline at height z, where its tube runs. Built as an upright strip as tall as the line
    is wide (palette softline), uv u 0 at its foot and 1 at its top; its vertices shared along it and smooth, so at a
    bend the way it runs is the two sides' mean. tools/build_open_assets.py soft_lines puts it back on its line."""
    import bmesh
    w = palette.P[mat]['softline']
    tmp = bmesh.new()
    lay = tmp.loops.layers.uv.new('UVMap')
    P = [Vector((x, y, z)) for x, y in pts]
    n = len(P)
    half = Vector((0, 0, w / 2))
    lo = [tmp.verts.new(p - half) for p in P]
    hi = [tmp.verts.new(p + half) for p in P]
    along = 0.0
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        seg = (P[j] - P[i]).length
        f = tmp.faces.new((lo[i], lo[j], hi[j], hi[i]))
        for loop, uv in zip(f.loops, ((0, along), (0, along + seg), (1, along + seg), (1, along))):
            loop[lay].uv = uv
        along += seg
    b.add_bmesh(tmp, mat, smooth=True)


def soft_line_ends(b, pts, z):
    """soft_line round a closed outline in the ends' colours, as tube_ends."""
    for t, half in zip(('t0', 't1'), halves(pts)):
        soft_line(b, 'line_' + t, half, z, closed=False)


def glow_card(b, mat, centre, along, length, facing, width):
    """A straight soft line, `length` along `along` and `width` across (its light across it: soft_strip), facing."""
    along, facing = Vector(along).normalized(), Vector(facing).normalized()
    b.card(mat, centre, along.cross(facing), along, width, length)


def build_ceiling(b):
    zb, zm, zt = HALO_Z
    (ox, oy, orad), (ix, iy, irad) = HALO_OUT, HALO_IN
    # the ring: its outside and inside each swell to the waist (a crease there, under the colour line), a flat top,
    # and an underside with a cove of soft light running all the way round
    out_bot, out_mid, out_top = rrect(ox - 0.11, oy - 0.11, orad - 0.05), rrect(ox, oy, orad), rrect(ox - 0.09, oy - 0.09, orad - 0.04)
    in_bot, in_mid, in_top = rrect(ix + 0.10, iy + 0.10, irad + 0.04), rrect(ix, iy, irad), rrect(ix + 0.08, iy + 0.08, irad + 0.03)
    loft(b, 'halo_body', out_bot, zb, out_mid, zm, smooth=True)
    loft(b, 'halo_body', out_mid, zm, out_top, zt, smooth=True)
    loft(b, 'halo_body', in_bot, zb, in_mid, zm, outward=False, smooth=True)
    loft(b, 'halo_body', in_mid, zm, in_top, zt, outward=False, smooth=True)
    flat_band(b, 'halo_body', out_top, in_top, zt, up=True)
    cove_out, cove_in = rrect(ox - 0.18, oy - 0.18, orad - 0.08), rrect(ix + 0.17, iy + 0.17, irad + 0.07)
    zc = zb + HALO_COVE
    flat_band(b, 'halo_trim', out_bot, cove_out, zb, up=False)
    flat_band(b, 'halo_trim', cove_in, in_bot, zb, up=False)
    loft(b, 'louver', cove_out, zb, cove_out, zc, outward=False)   # (the cove's sides, facing into it)
    loft(b, 'louver', cove_in, zb, cove_in, zc)
    flat_band(b, 'louver', cove_out, cove_in, zc, up=False)
    # the cove's light: a soft strip across it 1 cm under its top (brightest in the middle: soft_strip across), a
    # light tube along its middle under that, and its bloom just under the ring
    strip_out, strip_in = rrect(ox - 0.19, oy - 0.19, orad - 0.085), rrect(ix + 0.18, iy + 0.18, irad + 0.075)
    bloom_out, bloom_in = cove_out, cove_in
    mid = rrect((ox + ix) / 2 - 0.005, (oy + iy) / 2 - 0.005, (orad + irad) / 2)
    n = len(mid)
    for i in range(n):
        j = (i + 1) % n
        for mat, (O, I), z in (('cove', (strip_out, strip_in), zc - 0.01), ('cove_bloom', (bloom_out, bloom_in), zb - 0.01)):
            b.quad(mat, ((I[i][0], I[i][1], z), (I[j][0], I[j][1], z), (O[j][0], O[j][1], z), (O[i][0], O[i][1], z)),
                   uv=((0, 0), (0, 1), (1, 1), (1, 0)))
        # (and its light falling softly from it, a faint curtain fading as it goes down; additive, not in the floor)
        lo = lambda p: (p[0] * 0.90, p[1] * 0.88, zb - 2.65)
        b.quad('beam', ((mid[i][0], mid[i][1], zb - 0.02), (mid[j][0], mid[j][1], zb - 0.02), lo(mid[j]), lo(mid[i])),
               uv=((0.5, 0), (0.5, 1), (0, 1), (0, 0)))
    tube(b, 'cove_core', mid, zc - 0.032, 0.012)
    soft_line(b, 'line_cove', mid, zc - 0.032)   # (what the game draws for it)
    # 16 dark bays across the cove: five along each side, one at each end, one at each corner's middle
    zd, hd = zc - 0.075, 0.055
    for x in (-6.0, -3.0, 0.0, 3.0, 6.0):
        for s in (-1, 1):
            b.box('louver', (x, s * ((oy + iy) / 2 - 0.005), zd), (0.07, (oy - 0.18) - (iy + 0.17) + 0.02, hd))
    for s in (-1, 1):
        b.box('louver', (s * ((ox + ix) / 2 - 0.005), 0.0, zd), ((ox - 0.18) - (ix + 0.17) + 0.02, 0.07, hd))
    for qx, qy in ((1, 1), (-1, 1), (-1, -1), (1, -1)):
        ca = math.atan2(qy, qx)
        c_out = Vector((qx * (ox - 0.18 - (orad - 0.08)), qy * (oy - 0.18 - (orad - 0.08)), 0)) + Vector((math.cos(ca), math.sin(ca), 0)) * (orad - 0.08)
        c_in = Vector((qx * (ix + 0.17 - (irad + 0.07)), qy * (iy + 0.17 - (irad + 0.07)), 0)) + Vector((math.cos(ca), math.sin(ca), 0)) * (irad + 0.07)
        d = c_out - c_in
        rot = Matrix.Rotation(math.atan2(d.y, d.x), 3, 'Z')
        b.box('louver', ((c_out + c_in) / 2).to_tuple()[:2] + (zd,), (d.length + 0.02, 0.07, hd), rot=rot)
    # its edges in light: a white-ice tube round its inside's lower edge (what you see from the court), the ends'
    # colours round its waist outside (what the stands see)
    tube(b, 'led_ice', rrect(ix + 0.088, iy + 0.088, irad + 0.028), zb + 0.014, 0.012)
    tube_ends(b, rrect(ox + 0.004, oy + 0.004, orad + 0.004), zm, 0.016)
    soft_line(b, 'line_ice', rrect(ix + 0.088, iy + 0.088, irad + 0.028), zb + 0.014)   # (what the game draws)
    soft_line_ends(b, rrect(ox + 0.004, oy + 0.004, orad + 0.004), zm)
    # four wires from its corners up into the dark
    for qx, qy in ((1, 1), (-1, 1), (-1, -1), (1, -1)):
        ca = math.atan2(qy, qx)
        rr = ((orad - 0.04) + (irad + 0.03)) / 2
        cc = Vector((qx * ((ox + ix) / 2 - 0.005 - rr), qy * ((oy + iy) / 2 - 0.005 - rr), 0)) + Vector((math.cos(ca), math.sin(ca), 0)) * rr
        b.cylinder('halo_trim', (cc.x, cc.y, (zt + WIRE_TOP) / 2), 0.02, WIRE_TOP - zt, segs=8)

    # ---- the screen pod over centre court
    z0, z1, z2, z3 = POD_Z
    (hb, cb), (ht, ct) = POD_END
    bot, band, top = chamfered(hb, cb), chamfered(POD_FACE, POD_CUT), chamfered(ht, ct)
    loft(b, 'halo_body', bot, z0, band, z1)
    loft(b, 'halo_body', band, z1, band, z2)
    loft(b, 'halo_body', band, z2, top, z3)
    cap(b, 'halo_body', bot, z0, up=False)
    cap(b, 'halo_body', top, z3, up=True)
    zs = 8.0
    for ang in range(4):
        a = ang * math.pi / 2
        nrm = Vector((math.cos(a), math.sin(a), 0))
        u = Vector((-math.sin(a), math.cos(a), 0))
        b.card('screen', Vector((0, 0, zs)) + nrm * (POD_FACE + 0.005), u, (0, 0, 1), 3.2, 1.6)
    # the ends' colours round its waist under the board, and an eight-sided ring under it
    tube_ends(b, chamfered(POD_FACE + 0.004, POD_CUT), z1, 0.015)
    tube_ends(b, chamfered(0.96, 0.24), z0 - 0.02, 0.015)
    soft_line_ends(b, chamfered(POD_FACE + 0.004, POD_CUT), z1)   # (what the game draws)
    soft_line_ends(b, chamfered(0.96, 0.24), z0 - 0.02)
    b.cylinder('halo_trim', (0, 0, (z3 + WIRE_TOP) / 2), 0.035, WIRE_TOP - z3, segs=8)


def flip_sky_normals(objs):
    o = objs.get('prop')
    if o is None:
        return
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(o.data)
    bmesh.ops.reverse_faces(bm, faces=bm.faces[:])
    bm.to_mesh(o.data)
    bm.free()


def build_scene():
    common.reset_scene()
    court = common.Builder('Court')
    build_court(court)
    court_objs = court.to_objects()
    env = common.Builder('Env')
    build_environment(env)
    env_objs = env.to_objects()
    flip_sky_normals(env_objs)
    return court_objs, env_objs


def main():
    import arena_reflection

    out_dir = common.out_path() or os.getcwd()
    os.makedirs(out_dir, exist_ok=True)
    preview = 'preview' in sys.argv
    court_objs, env_objs = build_scene()
    cube = os.path.join(out_dir, 'arena_reflection.cube')
    if '--reflection-only' in sys.argv:
        arena_reflection.bake(cube, preview)
        return
    size, samples = (1024, 48) if preview else (2048, 384)
    lm_court = common.lightmap_bake(court_objs['lit'], size=size, samples=samples)
    lm_env = common.lightmap_bake(env_objs['lit'], size=size, samples=max(32, samples // 2))
    common.export_mesh(os.path.join(out_dir, 'court.npz'), list(court_objs.values()), lightmap=lm_court)
    common.export_mesh(os.path.join(out_dir, 'environment.npz'), list(env_objs.values()), lightmap=lm_env)

    arena_reflection.bake(cube, preview)


if __name__ == '__main__':
    main()
