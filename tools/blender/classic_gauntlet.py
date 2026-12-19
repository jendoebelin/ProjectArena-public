"""CLASSIC (GAUNTLET 7): its two models, for tools/blender/make_props.py (grapple(style=7) and live_gauntlet(7)).

A sleek armoured hand that reads as one flowing piece (the owner, 2026-12-16: "do you feel like that is going to look
fluid and smooth? if not get it there"; an independent grade of the first make, C+: no identity at play distance, a
flat card for a back plate, a weak ring mount, an arrow that echoed another game's mark, a nozzle disc bolted on;
the second, B-: one hand from above and behind, not from the side or the palm: a barrel beside the index knuckle, a
bare glove on the palm and the thumb's web, a dark empty cuff seen end-on, soft plate edges; the third, B+: the wrist
"a bulb and a can", the tracked hand's palm and finger undersides still glove, the nozzles' boss proud, the glow
bands waving with the hand; and B+ again: the cuff a wide cup on the forearm with the arm's skin showing inside it,
the hand parting from it at a bent wrist; the fifth, B: the fist "a dumbbell" (a domed cuff, a waist, the fist), the
cuff round the controller three bangles, a hole on top of the fist from the player's eye, a kinked thumb, the cuff's
end "a pipe lid"; the sixth, B-: from the player's own eye the cuff's closed end "a big glossy red ball behind the
hand", bigger than the fist and the brightest thing in view):

  - every finger bone under one smooth shell, a hood at its far joint over the next bone's ball (both round the joint:
    the fingers curl and open with no gap and nothing running into anything)
  - a raised knuckle ridge across the four knuckles with a glow stripe along it, flowing back into the first of three
    overlapping lames over the back of the hand, each lame's wrist edge a gentle arc with a glow band
  - plates all round: the lames on round the thumb's side, a palm plate and a lame on to the fingers' roots, a
    thenar plate on the ball of the thumb (it moves with the thumb), a plate over the thumb's root, a plate under
    every finger bone (_pad): the glove shows only at the joints and in the gaps between plates
  - a short cuff made round the forearm's own line from its end (not the hand's: `the cuff`, below), as wide as the
    arm it is on, closed at both ends: one smooth band with one groove and the glow line in it (where GAUNTLET FX's
    rings start), a full rounded cone ahead of it into the hand (the wrist turns in it like a ball in a socket: the
    waist never bare, whatever the bend). Its end TWO WAYS: with no arm in it (the player's own hands in the headset)
    short and flat, 48 mm behind the wrist, under the hand from the eye: a small rolled rim round a shallow dish in
    the shell's colour darkened; with an arm in it (every body, and your own forearm round the controller) a tail on
    from the band, rounded in onto the sleeve (THE TAIL, below). Nothing to see into and no lining at either end
  - the fist's thumb one smooth shell, three lames lapped at its joints; the fist's fingers the shell's colour under
    their shells, the index finger's shells on round its side by the thumb: from the player's eye no glove and
    nothing to see into between the thumb and the knuckles
  - each lame's glow band along a smooth path of its own (not the plate's every rise and fall)
  - the three ray nozzles sunk in a recess in a plate that flows from the shell: the web lame between the index
    knuckle and the thumb (round the controller), the front plate over the front of the palm, under the curled
    fingers (the fist model); nothing stands proud as a tube
  - every plate's edge a crisp bevel (_rim: each band its own vertices)
No arrows or chevrons anywhere. Materials: gaunt_shell, gaunt_trim, gaunt_dark, gaunt_glow (the glove is the hand
itself round the controller, `glove` in the fist model)."""
import math
import os
import struct

import bmesh
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

import live_hand_spec as S

SHELL, TRIM, DARK, GLOW, GLOVE = 'gaunt_shell', 'gaunt_trim', 'gaunt_dark', 'gaunt_glow', 'glove'
SHADE = (SHELL + '.shade70', SHELL + '.shade40')   # the shell, its colour darkened (tools/build_open_assets.py SHADED FACES): a recess's wall, its floor
DEBUG = bool(os.environ.get('PA_CLASSIC_DEBUG'))


def _unit(v):
    v = np.asarray(v, dtype=np.float64)
    return v / np.linalg.norm(v)


def _sm(t):
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3 - 2 * t)


def _hb(p):
    """The hand's space (x out of the back of the hand, y toward the elbow, z toward the little finger) -> Blender's."""
    return Vector((float(p[0]), -float(p[2]), float(p[1])))


def _unhb(v):
    return np.array((v[0], v[2], -v[1]), dtype=np.float64)


def _same(p):
    return Vector((float(p[0]), float(p[1]), float(p[2])))


def _grid(P, conv, wrap=False):
    """A bmesh of a grid of points (rows x columns x 3), quads; wrap: its columns closed round."""
    bm = bmesh.new()
    n, m = P.shape[:2]
    V = [[bm.verts.new(conv(P[i, j])) for j in range(m)] for i in range(n)]
    for i in range(n - 1):
        for j in range(m if wrap else m - 1):
            k = (j + 1) % m
            bm.faces.new((V[i][j], V[i][k], V[i + 1][k], V[i + 1][j]))
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=2e-5)
    return bm


def _face_out(bm, inside):
    """Its faces turned to face away from `inside`: a point, or a function of a point giving the way out there."""
    bm.normal_update()
    s = 0.0
    for f in bm.faces:
        c = f.calc_center_median()
        o = inside(c) if callable(inside) else c - inside
        s += f.normal.dot(o) * f.calc_area()
    if s < 0:
        bmesh.ops.reverse_faces(bm, faces=bm.faces[:])
    bm.normal_update()


def _rim(bm, e=0.0005, t=0.0016, skip=None, rings=2):
    """Every open edge finished: a crisp bevel (e wide: its own flat band, a hard line either side of it) and a wall
    carried down under the surface (t: a depth, or a function of the edge's point and normal giving it), so a plate
    shows a machined edge and its thickness and nothing shows under it. rings 1: the wall alone, a hard line at the
    edge. skip: a function of an edge's middle, True where the edge is left as it is (tucked under another piece)."""
    bm.normal_update()
    edges = [ed for ed in bm.edges if len(ed.link_faces) == 1 and not (skip and skip((ed.verts[0].co + ed.verts[1].co) / 2))]
    out = {}
    for ed in edges:
        f = ed.link_faces[0]
        a, b = ed.verts
        perp = (b.co - a.co).cross(f.normal)
        if perp.dot((a.co + b.co) / 2 - f.calc_center_median()) < 0:
            perp = -perp
        if perp.length > 1e-12:
            perp.normalize()
        for v in (a, b):
            out[v] = out.get(v, Vector()) + perp
    new = {}
    for v, o in out.items():
        n = v.normal.copy()
        o = o - n * n.dot(o)
        if o.length < 1e-9:
            o = Vector((0, 0, 0))
        else:
            o.normalize()
        tt = max(t(v.co, n) if callable(t) else t, e * 0.9)
        # (each band its own points: the surface, the bevel and the wall each shaded on its own, the lines between hard)
        if rings == 2:
            bev = v.co + o * e - n * e * 0.8
            new[v] = ((bm.verts.new(v.co), bm.verts.new(bev)), (bm.verts.new(bev), bm.verts.new(v.co + o * e - n * tt)))
        else:
            new[v] = ((bm.verts.new(v.co), bm.verts.new(v.co + o * e * 0.5 - n * tt)),)
    for ed in edges:
        f = ed.link_faces[0]
        v1 = v2 = None
        for lp in f.loops:
            if lp.edge == ed:
                v1, v2 = lp.vert, lp.link_loop_next.vert
        for k in range(len(new[v1])):
            (a1, b1), (a2, b2) = new[v1][k], new[v2][k]
            bm.faces.new((a2, a1, b1, b2))
    bm.normal_update()


def _off_skin(skin, tmax, back=_unhb):
    """A rim's depth: tmax, less where the skin is nearer (it stops just short of the skin: the hand's mesh is coarse,
    and a rim run into it shows a ragged line)."""
    def depth(co, n):
        sg = skin.signed(back(co))
        return tmax if sg is None else min(tmax, max(sg - 0.00025, 0.0003))
    return depth


def _add(b, mat, bm, smooth=True):
    b.add_bmesh(bm, mat, smooth=smooth)


def _strip(b, mat, C, N, A, half, conv, lift=0.00035, bev=0.0005, sink=0.0006):
    """A flat-topped band (a glow line) along the points C lying on a surface (its normals N), `half` wide each way
    along A (unit, across the band, in the surface); half may taper to nothing at its ends. Its edges sunk into the
    surface."""
    C, N, A = (np.asarray(x, dtype=np.float64) for x in (C, N, A))
    half = np.broadcast_to(np.asarray(half, dtype=np.float64), (len(C),))
    rows = []
    for c, n, a, h in zip(C, N, A, half):
        bv = min(bev, h)
        rows.append([c - a * (h + bv) - n * sink, c - a * h + n * lift, c + a * h + n * lift, c + a * (h + bv) - n * sink])
    bm = _grid(np.array(rows), conv)
    _face_out(bm, lambda p, c0=conv(C[len(C) // 2]), n0=conv(N[len(C) // 2]): n0)
    _add(b, mat, bm, smooth=True)


# ---------------------------------------------------------------- the hand (live_hand_spec: the owner's, round the controller)
_T = S._T
_TI = np.linalg.inv(S._T)
PALM_JOINTS = (0, 1, 6, 11, 16, 21)


def _skin_idx():
    b = open(os.path.join(S.ASSETS, 'hand_live_right.mdl'), 'rb').read()
    nv, ni = struct.unpack_from('<2I', b, 8)
    return np.frombuffer(b, '<u4', ni, 24 + nv * 44).reshape(-1, 3).astype(np.int64)


def _turn(axis, deg, about):
    axis = _unit(axis)
    t = math.radians(deg)
    K_ = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    R = np.eye(3) + math.sin(t) * K_ + (1 - math.cos(t)) * K_ @ K_
    M = np.eye(4)
    M[:3, :3] = R
    M[:3, 3] = about - R @ about
    return M


def _curl_sign(j):
    """+1 if a positive turn about joint j's X curls the finger there (toward the palm)."""
    d, y = -S.axis(j, 2), S.axis(j, 1)
    return 1.0 if (_turn(S.axis(j, 0), 5, S.at(j))[:3, :3] @ d) @ y < 0 else -1.0


def finger_turns(m, mcp=0.0, pip=0.0, dip=0.0):
    """Finger m (its metacarpal joint) curled further by these degrees at its three joints (negative: opened): each of
    its joints' turn in the hand's space."""
    M1 = _turn(S.axis(m + 1, 0), _curl_sign(m + 1) * mcp, S.at(m + 1))
    M2 = M1 @ _turn(S.axis(m + 2, 0), _curl_sign(m + 2) * pip, S.at(m + 2))
    M3 = M2 @ _turn(S.axis(m + 3, 0), _curl_sign(m + 3) * dip, S.at(m + 3))
    return {m + 1: M1, m + 2: M2, m + 3: M3, m + 4: M3}


def posed_skin(turns):
    J = S._REF.copy()
    for j, M in turns.items():
        J[j] = _TI @ M @ _T @ S._REF[j]
    return S.posed_skin('right', J) @ _T[:3, :3].T + _T[:3, 3]


def opened(o):
    """The hand opened o of the way as the game opens it (app/src/main.cpp openHand: each finger joint's turn from the
    joint before it taken o of the way to none, the thumb half as far): (its skin, each joint's move from where it is
    round the controller: 4 x 4), in the hand's space."""
    from mathutils import Matrix, Quaternion
    src = S._REF
    J = src.copy()

    def chain(first, last, t):
        for j in range(first, last + 1):
            Pm, Cm = src[j - 1], src[j]
            ql = Matrix((Pm[:3, :3].T @ Cm[:3, :3]).tolist()).to_quaternion()
            if ql.w < 0:
                ql = -ql
            q = Quaternion((ql.w * (1 - t) + t, ql.x * (1 - t), ql.y * (1 - t), ql.z * (1 - t)))
            q.normalize()
            r = Pm[:3, :3].T @ (Cm[:3, 3] - Pm[:3, 3])
            J[j] = np.eye(4)
            J[j][:3, :3] = J[j - 1][:3, :3] @ np.array(q.to_matrix())
            J[j][:3, 3] = J[j - 1][:3, 3] + J[j - 1][:3, :3] @ r
    for m in S.FINGERS:
        chain(m + 1, m + 4, o)
    chain(3, 5, 0.5 * o)
    P = S.posed_skin('right', J) @ _T[:3, :3].T + _T[:3, 3]
    return P, {j: _T @ J[j] @ np.linalg.inv(src[j]) @ _TI for j in range(26)}


def mcp_bend(m):
    return math.degrees(math.acos(float(np.clip(S.axis(m + 1, 2) @ S.axis(m, 2), -1.0, 1.0))))


class _Skin:
    """The hand's skin (or some joints' part of it) to measure against, in the hand's space."""

    def __init__(self, P, idx, owners=None):
        if owners is not None:
            idx = idx[np.isin(S._OWNER, owners)[idx].all(1)]
        self.P, self.idx = P, idx
        self.bvh = BVHTree.FromPolygons([tuple(p) for p in P], [tuple(int(i) for i in t) for t in idx])

    def cast(self, o, d, dist=1.0):
        hit = self.bvh.ray_cast(_same(o), _same(d), dist)
        return None if hit[0] is None else hit[3]

    def signed(self, p, owners=None):
        """How far p is outside the skin (negative: inside), None with no skin near (or, with owners, where the skin
        nearest is none of those joints')."""
        co, n, i, d = self.bvh.find_nearest(_same(p), 0.05)
        if co is None or (owners is not None and not np.isin(S._OWNER[self.idx[i]], owners).any()):
            return None
        return d if (_same(p) - co).dot(n) >= 0 else -d

    def settle(self, p, lift):
        """p moved onto the skin nearest it, `lift` off it (p itself with no skin near)."""
        co, n, i, d = self.bvh.find_nearest(_same(p), 0.05)
        if co is None:
            return p
        out = _same(p) - co
        out = n if out.dot(n) < 0 or d < 1e-6 else out / d
        return np.array(co + out * lift)


class _Own:
    """The skin as a piece on joint j meets it, round the controller and as the hand opens (poses: [(skin, None or
    each joint's move)]): the least of them; only where some joints' skin is the nearest (a finger's own: its
    neighbours lie close beside it)."""

    def __init__(self, poses, owners, j):
        self.poses, self.owners, self.j = poses, owners, j

    def signed(self, p):
        best = None
        for skin, moves in self.poses:
            q = np.asarray(p, dtype=np.float64)
            if moves is not None:
                M = moves[self.j]
                q = M[:3, :3] @ q + M[:3, 3]
            sg = skin.signed(q, self.owners)
            if sg is not None and (best is None or sg < best):
                best = sg
        return best


def _side_radius(poses, owners, j, A, B, X, t0=0.0):
    """How far the skin stands off the bone from A to B (on joint j) to either side (along X), the hand opening too."""
    best = 0.0
    for skin, moves in poses:
        M = np.eye(4) if moves is None else moves[j]
        for t in np.linspace(t0, 1.0, 7):
            o = M[:3, :3] @ (A + (B - A) * t) + M[:3, 3]
            for sgn in (-1.0, 1.0):
                d = M[:3, :3] @ X * sgn
                hit = skin.bvh.ray_cast(_same(o + d * 0.03), _same(-d), 0.03)
                if hit[0] is not None and np.isin(S._OWNER[skin.idx[hit[2]]], owners).any():
                    best = max(best, 0.03 - hit[3])
    return best


def _wedge_radius(skin, j, up_prev, owners):
    """How far the skin stands off joint j over its knuckle: from out of the back of the bone before it (up_prev) round
    to out of the back of the bone after, and a little to either side (the skin's mesh is coarse: lines cast in at the
    joint from outside find it; only the finger's own skin counts)."""
    J, X = S.at(j), S.axis(j, 0)
    u0, u1 = _unit(up_prev - X * (X @ up_prev)), _unit(S.axis(j, 1) - X * (X @ S.axis(j, 1)))
    w = math.acos(float(np.clip(u0 @ u1, -1.0, 1.0)))
    best = 0.0
    for t in np.linspace(0.0, 1.0, 9):
        u = _unit(u0 * math.sin((1 - t) * w) + u1 * math.sin(t * w)) if w > 1e-3 else u0
        for tilt in (-24, -12, 0, 12, 24):
            d = _unit(u * math.cos(math.radians(tilt)) + X * math.sin(math.radians(tilt)))
            hit = skin.bvh.ray_cast(_same(J + d * 0.04), _same(-d), 0.04)
            if hit[0] is not None and np.isin(S._OWNER[skin.idx[hit[2]]], owners).any():
                best = max(best, 0.04 - hit[3])
    return best


# ---------------------------------------------------------------- a bone's shell
LIFT = 0.0011    # a shell over the skin
GAP = 0.0012     # a hood over the ball under it


def _capsule(A, B, up, side, rA, rB, rmid, gamma, beta, th_ball, th_tube, th_hood, n_arc=8, n_rear=2, n_tube=4,
             n_hood=2, lip=0.45, skin=None, clear=0.0006, wide=1.0, free_rear=False, cut=None, free_hood=False, full=None,
             ramp=0.35, hood_full=False):
    """One bone's shell as a grid of points: a ball round its near joint A (reaching gamma back round it), a tube to
    its far joint B, a hood round B (reaching beta on round it, less toward its sides: a rounded tongue). up: out of
    the back of the finger; the arcs' half-widths th_*; wide: the tube's width against its height; cut: (which
    side: -1 or 1, an angle, how far along the bone): the shell's arc on that side no wider than the angle from the
    ball to that far along (where something stands beside the finger); full: (which side, an angle): never narrower
    than the angle on that side (the hand's edge: no finger beside it), the hood too if hood_full; ramp: how far along the bone the arc has
    widened from the ball's to the tube's."""
    d = B - A
    L = np.linalg.norm(d)
    d = d / L
    up = _unit(up - d * (d @ up))
    side = _unit(side - d * (d @ side) - up * (up @ side))
    cs = np.linspace(-1.0, 1.0, n_arc + 1)

    def rad(th):
        return up[None] * np.cos(th)[:, None] + side[None] * (np.sin(th) * wide)[:, None]

    def arc(th, t):   # the angles round a ring th wide each way, t along the bone
        lo, hi = -th, th
        if cut is not None and t < cut[2]:
            lim = cut[1] + (th - cut[1]) * float(_sm((t - cut[2] * 0.5) / (cut[2] * 0.5)))
            lo, hi = (-min(th, lim), th) if cut[0] < 0 else (-th, min(th, lim))
        if full is not None and t < 0.9:
            lo, hi = (-max(th, full[1]), hi) if full[0] < 0 else (lo, max(th, full[1]))
        return lo + (hi - lo) * (cs + 1) / 2
    rows, kinds = [], []
    for k in range(n_rear):
        a = gamma * (1 - k / n_rear)
        rows.append(A + rA * (-d[None] * math.sin(a) + rad(arc(th_ball, 0.0)) * math.cos(a)))
        kinds.append(1 if free_rear else 0)
    for i in range(n_tube + 1):
        t = i / n_tube
        th = min(th_ball + (th_tube - th_ball) * float(_sm(t / ramp)), th_tube + (th_hood - th_tube) * float(_sm((t - 0.7) / 0.3)))
        r = rA + (rB - rA) * float(_sm(t)) + (rmid - (rA + rB) / 2) * math.sin(math.pi * t) ** 2
        rows.append(A + d[None] * (L * t) + r * rad(arc(th, t)))
        kinds.append(1 if (0 < i or free_rear) and (i < n_tube or free_hood) else 0)
    for k in range(1, n_hood + 1):
        a = beta * (k / n_hood) * (lip + (1 - lip) * np.cos(cs * math.pi / 2))
        lo, hi = -th_hood, th_hood
        if full is not None and hood_full:
            lo, hi = (-max(th_hood, full[1]), hi) if full[0] < 0 else (lo, max(th_hood, full[1]))
        rows.append(B + rB * (d[None] * np.sin(a)[:, None] + rad(lo + (hi - lo) * (cs + 1) / 2) * np.cos(a)[:, None]))
        kinds.append(2 if free_hood else 0)
    P = np.array(rows)
    if skin is not None:   # (the tube's rings clear of the skin: eased out where the skin stands nearer, smoothly)
        free = np.array(kinds, dtype=bool)
        for _ in range(3):
            push = np.zeros(P.shape[:2])
            out = np.zeros_like(P)
            for i in np.nonzero(free)[0]:
                ax = B if kinds[i] == 2 else A + d * ((P[i, n_arc // 2] - A) @ d)
                for j in range(n_arc + 1):
                    out[i, j] = _unit(P[i, j] - ax)
                    s = skin.signed(P[i, j])
                    if s is not None and s < clear:
                        push[i, j] = clear - s
            if not push.any():
                break
            Pd = np.pad(push, 1, mode='edge')
            mx = np.max([Pd[1 + a:1 + a + push.shape[0], 1 + c:1 + c + push.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)], axis=0)
            Pd = np.pad(mx, 1, mode='edge')
            mx = sum(Pd[1 + a:1 + a + push.shape[0], 1 + c:1 + c + push.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)) / 9.0
            P += out * (mx * free[:, None])[..., None]
    return P


def _bone_shell(b, P, A, B, conv, mat=SHELL, t=LIFT + 0.0005, e=0.0006, skip=None, skin=None, rings=2):
    bm = _grid(P, conv)
    a_, b_ = conv(A), conv(B)

    def out(c):
        ab = b_ - a_
        u = max(0.0, min(1.0, (c - a_).dot(ab) / ab.length_squared))
        return c - (a_ + ab * u)
    _face_out(bm, out)
    _rim(bm, e=e, t=_off_skin(skin, t) if skin is not None else t, skip=skip, rings=rings)
    _add(b, mat, bm)


def _pad(b, A, B, up, own, conv, t0=0.22, t1=0.80, th=math.radians(78), nt=2, na=4):
    """A plate under a finger bone (the glove shows only at the joints): from t0 to t1 along the bone, th each way
    round its underside, made on the finger's own skin (own: _Own, the skin round the controller and as the hand
    opens: outside it in every one), its corners drawn in."""
    d = B - A
    L = float(np.linalg.norm(d))
    d = d / L
    dn = -_unit(up - d * (d @ up))
    sd = np.cross(d, dn)
    rows = []
    for i, t in enumerate(np.linspace(t0, t1, nt + 1)):
        o = A + d * (L * t)
        row = []
        for c in np.linspace(-1.0, 1.0, na + 1):
            a = c * th * (1.0 if 0 < i < nt else 0.90)
            rd = dn * math.cos(a) + sd * math.sin(a)
            r = 0.0020
            while r < 0.0160:
                sg = own.signed(o + rd * (r + 0.0005))
                if sg is None or sg >= 0:
                    r += 0.0005 - (sg or 0.0)
                    break
                r += 0.0005
            row.append(o + rd * (r + LIFT + 0.0002))
        rows.append(row)
    _bone_shell(b, np.array(rows), A, B, conv, rings=1)


def _finger(jp, m, poses, conv, info):
    """Finger m's three shells, each on its joint; info[m]: what the knuckle ridge needs of it (its ball's radius, how
    far the ridge's lip may come forward over it)."""
    ch = [m, m + 1, m + 2, m + 3, m + 4]
    whole = poses[0][0]
    dors = [S.dorsal(ch[i], ch[i + 1]) for i in (1, 2, 3)]
    tube = [dv + LIFT for dv in dors]
    wedge = [_wedge_radius(whole, ch[1], S.axis(m, 1), ch[:4]), _wedge_radius(whole, ch[2], S.axis(ch[1], 1), ch[:4]),
             _wedge_radius(whole, ch[3], S.axis(ch[2], 1), ch[:4])]
    ball = [max(wedge[0] + 0.0009, tube[0]), max(wedge[1] + 0.0009, tube[1] + 0.0002), max(wedge[2] + 0.0009, tube[2] + 0.0002)]
    ball[0] = min(ball[0], tube[0] + 0.0065)
    # the knuckle ridge's lip over this finger: as far forward as clears the finger's shell when the finger is straight
    ridge = ball[0] + GAP + 0.0002
    beta = min(math.acos(min(1.0, (tube[0] + 0.0008) / ridge)), math.radians(48))
    beta = max(beta, math.radians(18))
    info[m] = {'ball': ball[0], 'ridge': ridge, 'beta': beta, 'tube': tube[0], 'bend': mcp_bend(m)}
    # (a finger is wider than it is deep: its shells that much wider, the balls and hoods too: round the line each joint
    # bends about, so they still turn inside one another)
    # (the first bone from 45% along: the fingers' webs lie beside it nearer the knuckle)
    wide = max((_side_radius(poses, ch[1:4], ch[i + 1], S.at(ch[i + 1]), S.at(ch[i + 2]), S.axis(ch[i + 1], 0),
                             0.45 if i == 0 else 0.0) + 0.0005) / tube[i] for i in (0, 1, 2))
    wide = min(max(wide, 1.0), 1.16)
    if DEBUG:
        print('CLASSIC finger %d: tube %s ball %s ridge %.1f lip %.0f deg, bent %.0f, wide %.2f' % (
            m, ' '.join('%.1f' % (x * 1000) for x in tube), ' '.join('%.1f' % (x * 1000) for x in ball), ridge * 1000,
            math.degrees(beta), info[m]['bend'], wide))
    for i in (0, 1, 2):
        j = ch[i + 1]
        A, B = S.at(j), S.at(ch[i + 2])
        up, side = S.axis(j, 1), S.axis(j, 0)
        own = _Own(poses, ch[:4], j)
        if i == 0:
            gamma = math.radians(112) - beta   # (12 degrees more, 2.5 mm: the finger's root lapped with the knuckle bent)
            # (by the knuckle no wider than the knuckle: the fingers' webs lie beside it when the hand is open)
            th_ball = min(math.radians(58), math.asin(min(1.0, 0.0112 / ball[0])))
            rA, rB = ball[0], ball[1] + GAP
        else:
            gamma, th_ball = math.radians(78), math.radians(78)
            rA = ball[i]
            rB = ball[i + 1] + GAP if i == 1 else None
        if i < 2:
            # (the first and the last finger's first shell: on round the hand's edge, no finger beside it there)
            P = _capsule(A, B, up, side, rA, rB, tube[i], gamma, math.radians(30), th_ball, math.radians(98),
                         math.radians(84), n_arc=8 if i == 0 else 6, n_rear=3 if i == 0 else 2, n_tube=4 if i == 0 else 3, skin=own,
                         wide=wide, ramp=0.5 if i == 0 else 0.35,
                         full=(1 if side[2] > 0 else -1, math.radians(88)) if i == 0 and m == S.FINGERS[3] else
                         (-1 if side[2] > 0 else 1, math.radians(84)) if i == 0 and m == S.FINGERS[0] else None)
        else:   # the finger's end: a rounded cap over the nail, the pad left as the glove
            d = _unit(B - A)
            mm = S._OWNER == j
            over = float(((S.POS[mm] - B) @ d).max()) + 0.0010
            rt = dors[2] * 0.84 + LIFT
            Ct = B + d * (over - rt)
            P = _capsule(A, Ct, up, side, rA, rt, tube[2], gamma, math.radians(72), th_ball, math.radians(96),
                         math.radians(88), n_arc=6, n_rear=2, n_tube=3, n_hood=3, lip=0.62, skin=own, wide=wide,
                         free_hood=True)
            B = Ct
        _bone_shell(jp[j], P, A, B, conv, skin=own, rings=1)
        _pad(jp[j], A, B, up, own, conv, t0=(0.16, 0.14, 0.10)[i], t1=(0.90, 0.86, 0.70)[i])


THUMB_ROOT_ARC = (128.0, 108.0)


def _thumb_root(b, A, B, r_hood, skin, conv):
    """The thumb's root: a plate over the back of its first bone, made on the skin itself (the ball of the thumb is no
    tube), its end toward the wrist rounded, a hood over the thumb's knuckle."""
    d = B - A
    L = np.linalg.norm(d)
    d = d / L
    up = _unit(S.axis(2, 1) - d * (d @ S.axis(2, 1)))
    side = np.cross(d, up)
    T0, NT, NA, TH_HOOD = -0.08, 6, 10, math.radians(86)
    TH = (math.radians(THUMB_ROOT_ARC[0]), math.radians(THUMB_ROOT_ARC[1]))   # (toward -side, toward +side)
    ts = np.linspace(T0, 1.0, NT + 1)
    cs = np.linspace(-1.0, 1.0, NA + 1)
    R = np.zeros((NT + 1, NA + 1))
    TH_ = np.zeros((NT + 1, NA + 1))
    for i, t in enumerate(ts):
        x = (t - T0) / (1 - T0)
        for j, c in enumerate(cs):
            th = TH[0 if c < 0 else 1] * math.sqrt(max(1 - (1 - min(x / 0.36, 1.0)) ** 2, 0.0))
            th = max(th + (TH_HOOD - th) * float(_sm((t - 0.62) / 0.38)), math.radians(4))   # (no wider than its hood at the knuckle)
            a = c * th
            rd = up * math.cos(a) + side * math.sin(a)
            o = A + d * (L * t)
            h = skin.cast(o + rd * 0.05, -rd, 0.05)
            R[i, j] = (0.05 - h) if h is not None and 0.05 - h < 0.040 else np.nan
            TH_[i, j] = a
    raw = R.copy()
    R = _Back._smooth(R)
    D = np.maximum(np.nan_to_num(raw) - R, 0.0)
    Pd = np.pad(D, 1, mode='edge')
    D = np.max([Pd[1 + a:1 + a + D.shape[0], 1 + c:1 + c + D.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)], axis=0)
    R = np.where(np.isnan(raw), R + D, np.minimum(R + D, raw + 0.0007)) + LIFT   # (close on the skin: no wings, and under the lames beside it)
    rows = []
    for i, t in enumerate(ts):
        g = float(_sm((t - 0.70) / 0.30))
        r = R[i] * (1 - g) + np.maximum(r_hood, R[i] * 0.0) * g
        rows.append(A + d * (L * t) + r[:, None] * (up[None] * np.cos(TH_[i])[:, None] + side[None] * np.sin(TH_[i])[:, None]))
    th_h = TH_[-1]
    for k in (1, 2):
        a = math.radians(44) * (k / 2) * (0.62 + 0.38 * np.cos(cs * math.pi / 2))
        ring = up[None] * np.cos(th_h)[:, None] + side[None] * np.sin(th_h)[:, None]
        rows.append(B + r_hood * (d[None] * np.sin(a)[:, None] + ring * np.cos(a)[:, None]))
    if DEBUG:
        print('CLASSIC thumb root: radius mm')
        for i in range(len(ts)):
            print('   t %.2f: %s | off the skin %s' % (ts[i], ' '.join('%2.0f' % (v * 1000) for v in R[i]),
                  ' '.join('%2.0f' % ((skin.signed(q) or 0) * 1000) for q in rows[i])))
    _bone_shell(b, np.array(rows), A, B, conv, skin=skin)
    return np.array(rows)


def _thumb(jp, poses, conv):
    A, B, C, T = (S.at(j) for j in S.THUMB)
    whole = poses[0][0]
    dors = [S.dorsal(2, 3), S.dorsal(3, 4), S.dorsal(4, 5)]
    tube = [dv + LIFT for dv in dors]
    ball3 = max(_wedge_radius(whole, 3, S.axis(2, 1), (2, 3, 4)) + 0.0009, tube[1] + 0.0002)
    ball4 = max(_wedge_radius(whole, 4, S.axis(3, 1), (2, 3, 4)) + 0.0009, tube[2] + 0.0002)
    if DEBUG:
        print('CLASSIC thumb: tube %s balls %.1f %.1f' % (' '.join('%.1f' % (x * 1000) for x in tube), ball3 * 1000, ball4 * 1000))
    _thumb_root(jp[2], A, B, ball3 + GAP, whole, conv)
    wide = max((_side_radius(poses, (2, 3, 4), 3, B, C, S.axis(3, 0)) + 0.0006) / tube[1],
               (_side_radius(poses, (2, 3, 4), 4, C, T, S.axis(4, 0)) + 0.0006) / tube[2])
    wide = min(max(wide, 1.0), 1.2)
    own = _Own(poses, (2, 3, 4), 3)
    P = _capsule(B, C, S.axis(3, 1), S.axis(3, 0), ball3, ball4 + GAP, tube[1], math.radians(78), math.radians(30),
                 math.radians(78), math.radians(98), math.radians(84), n_arc=6, n_rear=2, n_tube=3, skin=own, wide=wide)
    _bone_shell(jp[3], P, B, C, conv, skin=own, rings=1)
    _pad(jp[3], B, C, S.axis(3, 1), own, conv, t0=0.22, t1=0.82)
    own = _Own(poses, (2, 3, 4), 4)
    d = _unit(T - C)
    over = float(((S.POS[S._OWNER == 4] - T) @ d).max()) + 0.0010
    rt = dors[2] * 0.86 + LIFT
    Ct = T + d * (over - rt)
    P = _capsule(C, Ct, S.axis(4, 1), S.axis(4, 0), ball4, rt, tube[2], math.radians(78), math.radians(72), math.radians(78),
                 math.radians(96), math.radians(88), n_arc=6, n_rear=2, n_tube=3, n_hood=3, lip=0.62, skin=own, wide=wide,
                 free_hood=True)
    _bone_shell(jp[4], P, C, Ct, conv, skin=own, rings=1)
    _pad(jp[4], C, T, S.axis(4, 1), own, conv, t0=0.14, t1=0.62)


# ---------------------------------------------------------------- the back of the hand
class _Back:
    """The back of the hand as a field round a line through it, from the wrist (s = 0) to the knuckles: at each place
    along the line (s) and angle round it (tau: 0 out of the back of the hand, + toward the little finger's side), how
    far out the skin is (R), the fingers opening included near the knuckles. Plates are made as fields over it."""
    DS, DT = 0.0025, math.radians(5.0)

    def __init__(self, idx):
        Ca, Cb = np.array((0.038, 0.056, 0.009)), np.array((0.025, -0.040, 0.010))
        self.Ca = Ca
        self.c = _unit(Cb - Ca)
        self.L = float(np.linalg.norm(Cb - Ca))
        self.w = _unit(np.array((0.0, 0.0, 1.0)) - self.c * self.c[2])
        self.u = np.cross(self.w, self.c)
        if self.u[0] < 0:
            self.u = -self.u
        self.ss = np.arange(-0.016, self.L + 0.0221, self.DS)
        self.ts = np.arange(math.radians(-150), math.radians(280.1), self.DT)   # (on round the palm to the thumb's side again)
        SS, TT = np.meshgrid(self.ss, self.ts, indexing='ij')
        skins = [_Skin(S.POS, idx, owners=PALM_JOINTS + (2,))]
        for frac in (0.5, 1.0):
            turns = {}
            for m in S.FINGERS:
                turns.update(finger_turns(m, mcp=-frac * (mcp_bend(m) + 5.0)))
            skins.append(_Skin(posed_skin(turns), idx, owners=PALM_JOINTS + (2,)))
        R = np.full(SS.shape, np.nan)
        far = 0.14
        for i in range(SS.shape[0]):
            for j in range(SS.shape[1]):
                d = self.dir(TT[i, j])
                o = self.Ca + self.c * SS[i, j] + d * far
                for k, sk in enumerate(skins):
                    if k and SS[i, j] < self.L - 0.030:
                        break
                    h = sk.cast(o, -d, far)
                    if h is not None and (np.isnan(R[i, j]) or far - h > R[i, j]):
                        R[i, j] = far - h
        self.valid = ~np.isnan(R)
        Rs = self._smooth(R)
        for _ in range(2):   # (smoothing lowers what stands proud, the hand's edges most: brought back over the skin)
            D = np.where(self.valid, np.maximum(np.nan_to_num(R) - Rs, 0.0), 0.0)
            Pd = np.pad(D, 1, mode='edge')
            D = np.max([Pd[1 + a:1 + a + D.shape[0], 1 + c:1 + c + D.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)], axis=0)
            Pd = np.pad(D, 1, mode='edge')
            Rs = Rs + sum(Pd[1 + a:1 + a + D.shape[0], 1 + c:1 + c + D.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)) / 9.0
        self.R = Rs
        P = self.Ca + self.c * SS[..., None] + self.R[..., None] * self.dir(TT)
        N = np.cross(np.gradient(P, axis=0), np.gradient(P, axis=1))
        N /= np.linalg.norm(N, axis=2)[..., None]
        N[(N * self.dir(TT)).sum(2) < 0] *= -1
        self.N = N
        self.cosn = np.clip((N * self.dir(TT)).sum(2), 0.35, 1.0)

    @staticmethod
    def _smooth(G):
        G = G.copy()
        while np.isnan(G).any():
            F = G.copy()
            for i, j in zip(*np.nonzero(np.isnan(G))):
                nb = G[max(i - 1, 0):i + 2, max(j - 1, 0):j + 2]
                if (~np.isnan(nb)).any():
                    F[i, j] = np.nanmean(nb)
            G = F
        for _ in range(2):
            Pd = np.pad(G, 1, mode='edge')
            G = sum(Pd[1 + di:1 + di + G.shape[0], 1 + dj:1 + dj + G.shape[1]] for di in (-1, 0, 1) for dj in (-1, 0, 1)) / 9.0
        return G

    def dir(self, tau):
        tau = np.asarray(tau, dtype=np.float64)
        return np.cos(tau)[..., None] * self.u + np.sin(tau)[..., None] * self.w

    def _bil(self, G, s, tau):
        fi = np.clip((np.asarray(s, dtype=np.float64) - self.ss[0]) / self.DS, 0, len(self.ss) - 1.001)
        fj = np.clip((np.asarray(tau, dtype=np.float64) - self.ts[0]) / self.DT, 0, len(self.ts) - 1.001)
        i0, j0 = fi.astype(int), fj.astype(int)
        a, b = fi - i0, fj - j0
        if G.ndim == 3:
            a, b = a[..., None], b[..., None]
        return G[i0, j0] * (1 - a) * (1 - b) + G[i0 + 1, j0] * a * (1 - b) + G[i0, j0 + 1] * (1 - a) * b + G[i0 + 1, j0 + 1] * a * b

    def skin_r(self, s, tau, lift=0.0):
        """The skin's distance from the line at (s, tau), lifted `lift` off it (square to it)."""
        return self._bil(self.R, s, tau) + np.asarray(lift) / self._bil(self.cosn, s, tau)

    def at(self, s, tau, r):
        s = np.asarray(s, dtype=np.float64)
        return self.Ca + self.c * s[..., None] + np.asarray(r)[..., None] * self.dir(tau)

    def normal(self, s, tau):
        n = self._bil(self.N, s, tau)
        return n / np.linalg.norm(n, axis=-1, keepdims=True)

    def where(self, p):
        """A point's (s, tau, r)."""
        v = np.asarray(p, dtype=np.float64) - self.Ca
        s = v @ self.c
        q = v - np.multiply.outer(s, self.c)
        return s, np.arctan2(q @ self.w, q @ self.u), np.linalg.norm(q, axis=-1)


def _smax(a, b, k):
    """A smooth maximum: a fillet k wide where the two meet."""
    h = np.clip(k - np.abs(a - b), 0.0, None) / k
    return np.maximum(a, b) + h * h * k * 0.25


class _Ridge:
    """The knuckle ridge: a round bar along the four knuckles (a ball swept along the line through them), each
    knuckle's ball of the finger under it."""

    def __init__(self, info):
        K = [S.at(m + 1) for m in S.FINGERS]
        r = [info[m]['ridge'] for m in S.FINGERS]
        be = [info[m]['beta'] for m in S.FINGERS]
        cen, rad, bet = [], [], []
        n, last = 20, len(K) - 2
        for sgm in range(last + 1):
            p0, p1, p2, p3 = K[max(sgm - 1, 0)], K[sgm], K[sgm + 1], K[min(sgm + 2, last + 1)]
            for k in range(n + (1 if sgm == last else 0)):
                t = k / n
                h = (-0.5 * t ** 3 + t ** 2 - 0.5 * t, 1.5 * t ** 3 - 2.5 * t ** 2 + 1, -1.5 * t ** 3 + 2 * t ** 2 + 0.5 * t,
                     0.5 * t ** 3 - 0.5 * t ** 2)
                cen.append(p0 * h[0] + p1 * h[1] + p2 * h[2] + p3 * h[3])
                u = float(_sm(t))
                rad.append(r[sgm] * (1 - u) + r[sgm + 1] * u)
                bet.append(be[sgm] * (1 - u) + be[sgm + 1] * u)
        self.K, self.r, self.beta = np.array(cen), np.array(rad), np.array(bet)

    def hit(self, back, s, tau):
        """Where the line out from the back's line at (s, tau) leaves the bar: (how far out, which of its balls), -inf
        where it misses."""
        s, tau = np.broadcast_arrays(np.asarray(s, dtype=np.float64), np.asarray(tau, dtype=np.float64))
        C = back.Ca + back.c * s[..., None]
        d = back.dir(tau)
        v = self.K[None] - C.reshape(-1, 1, 3)
        b = (v * d.reshape(-1, 1, 3)).sum(2)
        disc = b * b - ((v * v).sum(2) - self.r[None] ** 2)
        R = np.where(disc >= 0, b + np.sqrt(np.maximum(disc, 0.0)), -np.inf)
        k = R.argmax(1)
        return R.max(1).reshape(s.shape), k.reshape(s.shape)


def live(jp, HB=11):
    """CLASSIC round the controller: its pieces into jp (make_props._JointParts), each on the joint it rides."""
    conv = _hb
    idx = _skin_idx()
    info = {}
    skin = _Skin(S.POS, idx)
    poses = [(skin, None)]
    for o in (0.5, 1.0):
        P, moves = opened(o)
        poses.append((_Skin(P, idx), moves))
    for m in S.FINGERS:
        _finger(jp, m, poses, conv, info)
    _thumb(jp, poses, conv)
    back = _Back(idx)
    F = S.FRAME[HB]
    base, axl, upl = (np.array(v) for v in LIVE_EMIT)
    e_base, e_ax, e_up = F[:3, :3] @ base + F[:3, 3], _unit(F[:3, :3] @ axl), F[:3, :3] @ upl
    ridge = _Ridge(info)
    side_a = _back_plates(jp, back, ridge, conv, HB, info, skin)
    _side_plates(jp, back, conv, HB, skin, _Skin(S.POS, idx, owners=PALM_JOINTS + (2,)), e_base, e_ax, e_up, side_a)
    _cuff(jp, conv, HB, skin)
    if DEBUG:
        for key, bld in sorted(jp.parts.items(), key=lambda kv: str(kv[0])):
            print('CLASSIC piece %s: %d faces' % (key, sum(len(bm.faces) for bm in bld.bms.values())))


def _back_plates(jp, back, ridge, conv, HB, info, skin):
    BK = (HB, 'back')
    BASE, STEP = 0.0013, 0.0017
    taus = np.radians(np.arange(-150, 160.1, 2.5))
    # ---- the ridge's lip (its finger edge) and its top line, at each angle round the hand
    s_f = np.arange(back.L - 0.040, back.L + 0.0220, 0.0004)
    Sg, Tg = np.meshgrid(s_f, taus, indexing='ij')
    Rp, kk = ridge.hit(back, Sg, Tg)
    Pp = back.at(Sg, Tg, np.where(np.isfinite(Rp), Rp, 0.0))
    nn = (Pp - ridge.K[kk]) / ridge.r[kk][..., None]
    fwd = np.degrees(np.arctan2(nn @ back.c, (nn * back.dir(Tg)).sum(2)))
    ok = np.isfinite(Rp) & (Rp > back.skin_r(Sg, Tg) - 0.004)
    lip_ok = ok & (fwd <= np.degrees(ridge.beta[kk]))
    s_lip = np.where(lip_ok.any(0), s_f[np.where(lip_ok, np.arange(len(s_f))[:, None], -1).max(0)], np.nan)
    top_ok = ok & (fwd <= 4.0)
    s_top = np.where(top_ok.any(0), s_f[np.where(top_ok, np.arange(len(s_f))[:, None], -1).max(0)], np.nan)
    has = ~np.isnan(s_lip)
    if DEBUG:
        print('CLASSIC ridge: angles %.0f..%.0f deg; lip s %s' % (math.degrees(taus[has][0]), math.degrees(taus[has][-1]),
              ' '.join('%.0f' % (x * 1000) for x in s_lip[has][::6])))
        for i in range(0, len(back.ss), 2):
            print('  s %5.1f %s' % (back.ss[i] * 1000, ''.join('#' if v else '.' for v in back.valid[i])))
    t_lo, t_hi = taus[has][0], taus[has][-1]

    def fill(a):   # (the ends carried on past where the ridge is)
        a = a.copy()
        good = ~np.isnan(a)
        a[~good] = np.interp(taus[~good], taus[good], a[good])
        for _ in range(3):
            a[1:-1] = (a[:-2] + 2 * a[1:-1] + a[2:]) / 4
        return a
    s_lip_f, s_top_f = fill(s_lip), fill(s_top)

    def lip_at(tau):
        return np.interp(tau, taus, s_lip_f)

    def top_at(tau):
        return np.interp(tau, taus, s_top_f)

    # ---- the lames' wrist edges: three arcs between the ridge's foot and the cuff, bowed a little toward the wrist
    S_CUFF = 0.012
    T_MID, T_HALF = math.radians(12.0), math.radians(95.0)

    foot_fit = np.polyfit(taus[has], s_top_f[has], 2)   # (the knuckles' line as one even curve: the edges follow it)

    def edge(i, tau):   # lame i's wrist edge (i 1..3)
        foot = np.polyval(foot_fit, np.clip(tau, t_lo, t_hi)) - 0.016
        x = np.clip((np.asarray(tau) - T_MID) / T_HALF, -1.2, 1.2)
        return foot + (S_CUFF - foot) * (0.31 * i) + 0.0045 * (x * x - 0.35)

    def side_a(s):   # the plates' side toward the thumb, by how far along the hand
        g = _sm((s - (back.L - 0.034)) / 0.022)
        w = 1 - _sm((s - 0.040) / 0.020)   # (further round by the wrist: down to the thumb's root there)
        return math.radians(-86.0 - 16.0 * w) * (1 - g) + (t_lo - math.radians(4)) * g   # (round the hand's side)

    def side_b(s):   # and toward the little finger
        g = _sm((s - (back.L - 0.046)) / 0.030)
        w = _sm((0.030 - s) / 0.030)
        return (math.radians(106.0) * (1 - w) + math.radians(112.0) * w) * (1 - g) + (t_hi + math.radians(4)) * g

    def shell(i, n_u, rows):
        """Plate i (1: the ridge and the first lame in one; 2, 3: lames; 4: the plate that runs on under the cuff):
        its points, and the lift it was made with at each."""
        P = np.zeros((len(rows), n_u + 1, 3))
        DR = np.zeros((len(rows), n_u + 1, 3))
        LF = np.zeros((len(rows), n_u + 1))
        us = np.linspace(0.0, 1.0, n_u + 1)
        def along(tau, row):   # a row's place along the hand at these angles, its front and its wrist edge there
            front = lip_at(tau) if i == 1 else edge(i - 1, tau) + 0.007
            back_e = edge(i, tau) if i < 4 else np.full_like(tau, -0.004)
            # (row: ('lip', how far back from the lip) or ('v', 0..1 from its front to its wrist edge))
            s = np.maximum(front - row[1], back_e) if row[0] == 'lip' else front + (back_e - front) * row[1]
            return s, front, back_e
        for a, row in enumerate(rows):
            ta, tb = math.radians(-52.0), math.radians(106.0)
            for _ in range(3):   # (its sides depend on how far along the hand the row is: settled in a few goes)
                s, front, back_e = along(ta + (tb - ta) * us, row)
                sm_ = float(np.median(s))
                ta, tb = side_a(sm_), side_b(sm_)
            # (rounded corners at its wrist edge: its sides drawn in there)
            v = float(np.median(np.clip((front - s) / np.maximum(front - back_e, 1e-6), 0.0, 1.0)))
            vv = min(max((v - 0.72) / 0.28, 0.0), 1.0)
            pull = 0.16 * (1 - math.sqrt(max(1 - vv * vv, 0.0)))
            tau = ta + (tb - ta) * (0.5 + (us - 0.5) * (1 - pull))
            s, front, back_e = along(tau, row)
            dist_e = s - back_e   # (how far from its wrist edge)
            lf = BASE + (STEP * (1 - _sm(dist_e / 0.014)) if i < 4 else 0.0)
            lf = lf + 0.0016 * _sm((math.radians(-64.0) - tau) / math.radians(16.0))   # (lapped over the thumb's root plate)
            r = back.skin_r(s, tau, lf)
            if i == 1:
                rp, _ = ridge.hit(back, s, tau)
                r = _smax(np.where(np.isfinite(rp), rp, -1.0), r, 0.0045)
            P[a] = back.at(s, tau, r)
            DR[a] = back.dir(tau)
            LF[a] = lf
        for _ in range(3):   # (eased clear of the skin where it stands nearer: the field is smoothed, the skin is not)
            push = np.zeros(P.shape[:2])
            for a in range(P.shape[0]):
                for c in range(P.shape[1]):
                    sg = skin.signed(P[a, c])
                    if sg is not None and sg < 0.0010:
                        push[a, c] = 0.0010 - sg
            if not push.any():
                break
            Pd = np.pad(push, 1, mode='edge')
            mx = np.max([Pd[1 + a:1 + a + push.shape[0], 1 + c:1 + c + push.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)], axis=0)
            Pd = np.pad(mx, 1, mode='edge')
            mx = sum(Pd[1 + a:1 + a + push.shape[0], 1 + c:1 + c + push.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)) / 9.0
            P += DR * mx[..., None]
        return P, LF

    def finish(P, LF, mat=SHELL, front_tucked=True, i=1):
        if DEBUG:
            sg = np.array([[skin.signed(q) or 0.0 for q in row] for row in P])
            print('CLASSIC plate %d: off the skin %.1f..%.1f mm' % (i, sg.min() * 1000, sg.max() * 1000))
            for a_ in range(P.shape[0]):
                print('   row %2d: %s' % (a_, ' '.join('%2.0f' % (v * 1000) for v in sg[a_])))
        bm = _grid(P, conv)
        cen = conv(back.Ca + back.c * back.L * 0.5)
        _face_out(bm, lambda c: c - cen)
        pts = [conv(p) for p in P.reshape(-1, 3)]
        lfs = LF.reshape(-1)
        front = [conv(p) for p in P[0]]

        balls = [(S.at(m + 1), info[m]['ball'] + 0.0004) for m in S.FINGERS]

        def depth(co, n):
            k = min(range(len(pts)), key=lambda q: (pts[q] - co).length_squared)
            if i == 1 and k <= P.shape[1]:   # the ridge's lip: a curtain down between the knuckles, clear of the fingers' balls
                p0, d0 = _unhb(co), _unhb(n)
                for q in range(1, 26):
                    p = p0 - d0 * (q * 0.0003)
                    sg = skin.signed(p)
                    if any(np.linalg.norm(p - c) < r for c, r in balls) or (sg is not None and sg < 0.0004):
                        break
                return max((q - 1) * 0.0003, 0.0012)
            sg = skin.signed(_unhb(co))
            tm = float(lfs[k]) + 0.0005
            return tm if sg is None else min(tm, max(sg - 0.00025, 0.0003))

        def tucked(co):
            return front_tucked and min((q - co).length for q in front) < 0.0012
        _rim(bm, e=0.0007, t=depth, skip=tucked)
        _add(jp[BK if i > 1 else HB], mat, bm)

    rows1 = [('lip', d) for d in (0.0, 0.0018, 0.0038, 0.006, 0.0084, 0.011, 0.014, 0.017, 0.020, 0.0235, 0.027)] + \
            [('v', v) for v in (0.80, 0.90, 1.0)]
    P1, L1 = shell(1, 30, rows1)
    # (rows given as mm back from the lip may have reached the wrist edge: keep them in order)
    finish(P1, L1, front_tucked=False, i=1)
    for i in (2, 3, 4):
        Pi, Li = shell(i, 20, [('v', v) for v in ((0.0, 0.25, 0.5, 0.72, 0.87, 1.0) if i < 4 else (0.0, 0.5, 1.0))])
        finish(Pi, Li, i=i)

    # ---- the glow: a stripe along the top of the ridge, a band along each lame's wrist edge
    def band(i, t0, t1, half, set_back, n=18):
        x = np.sin(np.linspace(-1, 1, n) * math.pi / 2)   # (closer together toward its ends: they are rounded)
        tau = (t0 + t1) / 2 + (t1 - t0) / 2 * x
        hw = half * np.sqrt(np.clip(1 - x ** 12, 0.0, 1.0))
        if i == 0:
            s_c = top_at(tau) + 0.0005
        else:
            s_c = edge(i, tau) + set_back
        C, N, A = [], [], []
        for k in range(n):
            def surf(s_, t_):
                if i == 0:
                    lf = BASE
                    r = back.skin_r(s_, t_, lf)
                    rp, _ = ridge.hit(back, s_, t_)
                    r = float(_smax(np.where(np.isfinite(rp), rp, -1.0), r, 0.0045))
                else:
                    be = float(edge(i, t_))
                    lf = BASE + STEP * (1 - float(_sm((s_ - be) / 0.014)))
                    r = float(back.skin_r(s_, t_, lf))
                    if i == 1:
                        rp, _ = ridge.hit(back, s_, t_)
                        r = float(_smax(np.where(np.isfinite(rp), rp, -1.0), r, 0.0045))
                return back.at(np.float64(s_), np.float64(t_), r)
            c = surf(s_c[k], tau[k])
            a = _unit(surf(s_c[k] + 0.001, tau[k]) - surf(s_c[k] - 0.001, tau[k]))
            tg = _unit(surf(s_c[k], tau[k] + 0.02) - surf(s_c[k], tau[k] - 0.02))
            nrm = np.cross(tg, a)
            if nrm @ back.dir(tau[k]) < 0:
                nrm = -nrm
            C.append(c)
            N.append(nrm)
            A.append(a)
        # (it dips with the plate under it; where the plate falls below the band's even path the band stands up to
        # half a millimetre proud of it: its line a little straighter than the plate's, never a bar)
        C, N, A = np.array(C), np.array(N), np.array(A)
        u = np.linspace(-1.0, 1.0, n)

        def even(V, deg=4):
            return np.stack([np.polyval(np.polyfit(u, V[:, q], deg), u) for q in range(3)], axis=1)
        Cf, N, A = (even(C), even(N), even(A)) if i else (C, N, A)   # (the ridge's stripe: the ridge's own line)
        N /= np.linalg.norm(N, axis=1)[:, None]
        A -= N * (A * N).sum(1)[:, None]
        A /= np.linalg.norm(A, axis=1)[:, None]
        over = ((C - Cf) * N).sum(1)
        if DEBUG:
            print('CLASSIC band %d: the plate under its path %.1f..%.1f mm' % (i, over.min() * 1000, over.max() * 1000))
        proud = np.clip(over.max() - over, 0.0, 0.0005) if i else np.zeros(n)
        _strip(jp[BK if i > 1 else HB], GLOW, C + N * proud[:, None], N, A, hw, conv, sink=0.0011)
    band(0, t_lo + math.radians(14), t_hi - math.radians(14), 0.0024, 0.0, n=22)
    for i in (1, 2, 3):
        band(i, math.radians(-40.0), math.radians(84.0), 0.0018, 0.0034, n=10)
    # ---- THE SHIELD'S MOUNT, on the middle of the back over the lames (where the fist's is)
    s0, t0 = 0.45 * float(np.polyval(foot_fit, T_MID)), T_MID

    def ground(q):
        s_, t_, _ = back.where(q)
        return float((back.at(s_, t_, back.skin_r(s_, t_, BASE + STEP)) - c0) @ n0)
    c0 = back.at(s0, t0, back.skin_r(s0, t0, BASE + STEP))
    n0 = back.normal(np.float64(s0), np.float64(t0))
    top = _mount(jp[BK], c0, n0, back.c, conv, ground)
    if DEBUG:
        print('CLASSIC mount (round the controller): top %s' % np.round(top, 4))
    return side_a



# ---------------------------------------------------------------- the shield's mount (both models)
# THE SHIELD'S MOUNT (the owner, 2026-12-17, her circled reference: the shield's ring "doesn't really make sense" with
# no matching part on the gauntlet; she chose a plate with the ring over it): a small dark plate on the middle of the
# back of the hand, a rounded hexagon like the shield's own pane, a thin glow round its top edge. The game centres the
# shield's ring over it (main.cpp kClassicMountFist). MOUNT_A across the hand, MOUNT_C along it (half-widths), MOUNT_H
# how far its top stands over the highest plate under it
MOUNT_A, MOUNT_C, MOUNT_H = 0.0170, 0.0220, 0.0035


def _hex_r(th):
    """A rounded hexagon's radius at angle th (its points across the hand), 1 at the flats' middle."""
    k = math.pi / 3
    hx = math.cos(k / 2) / math.cos(((th + k / 2) % k) - k / 2)
    return 0.55 * hx + 0.45 * math.cos(k / 2) ** 0.5


def _mount(b, C, N, A, conv, ground, n=18):
    """The mount at C (on the plates), N out of the hand, A along it toward the knuckles; ground(q): how far along N
    from C the plates' surface is under q. Its wall comes down into the plates all round."""
    C, N = np.asarray(C, dtype=np.float64), _unit(np.asarray(N, dtype=np.float64))
    A = _unit(np.asarray(A, dtype=np.float64) - N * (N @ A))
    Bx = np.cross(N, A)
    th = np.linspace(0.0, 2 * math.pi, n, endpoint=False)
    rr = np.array([_hex_r(t) for t in th])
    rr /= rr.max()
    Q = C + (np.cos(th) * MOUNT_A * rr)[:, None] * Bx + (np.sin(th) * MOUNT_C * rr)[:, None] * A
    g = np.array([ground(q) for q in Q])
    T = float(g.max()) + MOUNT_H

    def ring(k, h):
        return C + (Q - C) * k + N * h
    wall = np.array([Q + N * (g - 0.0012)[:, None], ring(1.0, T - 0.0007), ring(0.985, T - 0.0002)])
    bevel = np.array([ring(0.985, T - 0.0002), ring(0.955, T), ring(0.90, T + 0.0002)])
    top = np.array([ring(0.90, T + 0.0002), ring(0.62, T + 0.0006), ring(0.32, T + 0.0008), ring(0.0, T + 0.0009)])
    mid = conv(C + N * (T * 0.5))
    for rows, mat in ((wall, DARK), (bevel, GLOW), (top, DARK)):
        bm = _grid(rows, conv, wrap=True)
        _face_out(bm, lambda c: c - mid)
        _add(b, mat, bm)
    return C + N * (T + 0.0009)

# ---------------------------------------------------------------- the cuff (both models)
# The game's arm, measured in its own pictures (2026-12-16, a banded gauge drawn in the cuff's place, on the forearm's
# line from its end): the forearm comes to its end along the straight wrist's line (avatar.h kStraightWrist), not along
# the hand: round the controller 36 degrees off the wrist joint's own line, toward the little finger. At its end it is
# 28 to 34 mm out from that line by the build (0.92 to 1.10: avatar.cpp buildOf), a man's a tenth more; the suit's
# ring there stands 2 mm more; and the body's own skin goes on 10 to 12 mm past the end, where its hand was cut off
# (it stays on the forearm as the wrist bends), flaring out on the thumb's side. So the cuff is made round that line,
# for the widest arm (CUFF_BUILD; the game draws it narrower across for the others: main.cpp classicCuffFit), and
# closed at both ends. One smooth band, a little narrower toward the hand, from 12 mm ahead of the forearm's end (over
# that skin) to 40 mm up the arm (the last of it inside the arm), with one groove and the glow line in it (where
# GAUNTLET FX's rings start); ahead of the band a full cone into the hand, closed inside it; its end toward the elbow
# two ways (CUFF_BANDS' last rows and CUFF_DISH with no arm in it, CUFF_TAIL over them with one). The fist's wrist
# lame (_skirt) runs from under the hand's plates straight back over the cone to the band's front edge. Round the
# controller there is no lame (the sixth pass: the hand and the cuff turn about the forearm's end and the cone is no
# ball about that point, so a lame fixed on the hand cut into the cone on the side the wrist bent to and stood off it
# on the other: a ragged crack either way); the cone is full enough that the hand's own plates reach into it at every
# bend. Nothing to see into at either end, whatever the bend: no cup, no lining, none of the arm's skin.
ARM_R = 0.0360        # the band out from the forearm's line at the elbow's end (the widest arm 34 mm, its ring 36)
ARM_FRONT = 0.0340    # ... and at its front edge
ARM_HORN = 0.0060     # the front of the band, this much more toward the thumb's side: an oval over the arm's wrist's flare
ARM_HEEL = 0.0020     # ... and this much toward the little finger's (that skin again, the wrist bent that way)
BAND_T0 = -0.0120     # the band's front edge, along the line from the forearm's end (- : toward the hand)
CONE = ((-0.0120, 1.0), (-0.0170, 0.965), (-0.0230, 0.885), (-0.0290, 0.76), (-0.0345, 0.58), (-0.0390, 0.34), (-0.0415, 0.0))   # the cone: (along, of the front's radius)
CUFF_BUILD = 1.10     # the build's arm it is made for (main.cpp classicCuffFit has the same)
SKIRT_BUILD = 0.80    # the hand's wrist lame meets the band inside it even for the narrowest arm (the cuff slimmer, 2026-12-17: at 0.92 it stood over the band)
# the band from its front edge toward the elbow: (material, the way its faces look, [(how far along, out from the band)])
CUFF_BANDS = (
    (SHELL, 'o', ((BAND_T0, 0.0), (-0.0040, 0.0), (0.0030, 0.0))),
    (SHELL, 'o', ((0.0030, 0.0), (0.0036, -0.0006))),                                                      # the groove
    (GLOW, 'o', ((0.0036, -0.0006), (0.0066, -0.0006))),                                                   # its glow line
    (SHELL, 'o', ((0.0066, -0.0006), (0.0072, 0.0))),
    # (its end, 48 mm behind the wrist, past the sleeve's ring: a small rim rolled in, on round to the dish's edge)
    (SHELL, 'o', ((0.0072, 0.0), (0.0140, 0.0), (0.0200, 0.0), (0.0252, 0.0), (0.02675, -0.00034), (0.02767, -0.00125),
                  (0.0280, -0.0025))),
    (SHADE[0], 'i', ((0.0280, -0.0025), (0.0279, -0.0036), (0.0275, -0.0049), (0.0269, -0.0062), (0.0263, -0.0073),
                     (0.0258, -0.0080))),                                                                # (on in, to the dish's edge)
)
# ... and the dish closing it, where no arm is drawn in it (the player's own, in the headset, the cuff's end toward
# the eye): shallow, inward, the shell's colour darkened (SHADE: no lid, no hollow, no dome, nothing to catch the
# light): (how far along, of the rim's radius)
CUFF_DISH = ((0.0258, 1.0), (0.0254, 0.90), (0.0250, 0.70), (0.0247, 0.45), (0.0246, 0.20), (0.02455, 0.0))
# THE TAIL, a piece of its own, drawn where an arm is drawn in the cuff (a body's; your own forearm in your own cuff):
# from in the groove's back wall (its edge out of sight there) over the band's back half, the rim and the dish, then
# rounded in onto the sleeve, into the arm, and closed: no rim standing off the arm, no gap to see into round an arm
# that is not round. The game: main.cpp drawGauntlet (the fist's: gauntlet_7_tail.mdl; round the controller: the
# wrist joint's piece on a bone of its own, LIVE_TAIL, tools/build_open_assets.py LIVE_OWN)
CUFF_TAIL = ((0.0067, -0.0008), (0.0072, 0.0004), (0.0140, 0.0004), (0.0200, 0.0004), (0.0255, 0.0004), (0.0275, 0.0),
             (0.0300, -0.0012), (0.0340, -0.0040), (0.0380, -0.0080), (0.0412, -0.0124), (0.0438, -0.0181), (0.0458, -0.0258),
             (0.0468, -0.0385))
LIVE_TAIL = 31   # (the joint the tail is written as: build_open_assets.py LIVE_OWN)


class _ArmCuff:
    """The cuff's outline round the forearm's line: O the forearm's end, a the line (toward the elbow), horn the
    thumb's side. At t along the line and phi round it (0 the thumb's side): R out from it."""

    def __init__(self, O, a, horn):
        self.O, self.a = np.asarray(O, dtype=np.float64), _unit(np.asarray(a, dtype=np.float64))
        self.h = _unit(horn - self.a * (self.a @ horn))
        self.k = np.cross(self.a, self.h)

    def R(self, t, phi, s=1.0, horn=True):
        r = ARM_FRONT + (ARM_R - ARM_FRONT) * min(max((t - BAND_T0) / (0.019 - BAND_T0), 0.0), 1.0)
        if horn:
            r += ARM_HORN * max(0.0, math.cos(phi)) ** 0.7 * (1.0 - float(_sm((t + 0.004) / 0.038)))   # (eased out along the whole band: no shoulder)
            r += ARM_HEEL * max(0.0, -math.cos(phi)) ** 0.7 * (1.0 - float(_sm((t - 0.004) / 0.024)))
        if t < BAND_T0:
            r *= float(np.interp(t, [c[0] for c in CONE[::-1]], [c[1] for c in CONE[::-1]]))
        return r * s

    def at(self, t, phi, d=0.0):
        return self.O + self.a * t + (math.cos(phi) * self.h + math.sin(phi) * self.k) * (self.R(t, phi) + d)

    def rho(self, d, s=1.0, horn=True):
        """From the forearm's end along the unit way d: how far to the cuff's surface (the cuff drawn s as wide)."""
        c = float(d @ self.a)
        w = d - self.a * c
        sn = float(np.linalg.norm(w))
        if sn < 1e-6:
            return -CONE[-1][0] if c < 0 else 1.0
        phi = math.atan2(float(w @ self.k), float(w @ self.h))
        lo, hi = 0.0, 0.12
        for _ in range(40):
            m = (lo + hi) / 2
            if m * sn < self.R(m * c, phi, s, horn):
                lo = m
            else:
                hi = m
        return lo


def _arm_cuff(b, cuff, conv, n=16):
    """The cuff's own piece (it turns with the forearm about the forearm's end): the cone, then CUFF_BANDS, each
    band's points its own (the lines between them hard)."""
    phis = np.linspace(0.0, 2 * math.pi, n, endpoint=False)
    axv = conv(cuff.a) - conv(np.zeros(3))
    O_ = conv(cuff.O)

    def out(c):
        v = c - O_
        return v - axv * v.dot(axv)
    way = {'o': lambda c: out(c) + axv * 0.02, 'i': lambda c: axv * 0.02 - out(c)}   # (out; in and toward the elbow)
    # the cone, from its nose (inside the hand: closed, nothing behind it) back to the band's front edge
    P = np.array([[cuff.at(t, p) for p in phis] for t, _ in CONE[::-1]])
    bm = _grid(P, conv, wrap=True)
    _face_out(bm, lambda c: c - O_)
    _add(b, SHELL, bm)
    for mat, w, prof in CUFF_BANDS:
        P = np.array([[cuff.at(t, p, d) for p in phis] for t, d in prof])
        bm = _grid(P, conv, wrap=True)
        _face_out(bm, way[w])
        _add(b, mat, bm)
    t0, d0 = CUFF_BANDS[-1][2][-1]
    rim = [cuff.at(t0, p, d0) - (cuff.O + cuff.a * t0) for p in phis]
    P = np.array([[cuff.O + cuff.a * t + r * f for r in rim] for t, f in CUFF_DISH])
    bm = _grid(P, conv, wrap=True)
    _face_out(bm, lambda c: axv)
    _add(b, SHADE[1], bm)


def _arm_tail(b, cuff, conv, n=16):
    """The cuff's tail (CUFF_TAIL), a piece of its own."""
    phis = np.linspace(0.0, 2 * math.pi, n, endpoint=False)
    axv = conv(cuff.a) - conv(np.zeros(3))
    O_ = conv(cuff.O)
    P = np.array([[cuff.at(t, p, d) for p in phis] for t, d in CUFF_TAIL])
    bm = _grid(P, conv, wrap=True)
    _face_out(bm, lambda c: (c - O_) - axv * (c - O_).dot(axv) + axv * 0.02)
    _add(b, SHELL, bm)


def _skirt(b, cuff, ref, hand_rho, conv, root=34.0, rim_t=-0.0080, rows=5, n=16, lift=0.0010, tuck=0.0005, fillet=0.004,
           straight=True, aim=None):
    """The hand's wrist lame (it stays on the hand): from under the hand's own plates (`root` degrees off the cuff's
    nose's line, seen from the forearm's end) straight back to its edge over the band's front (rim_t along the line),
    as the band is for the narrowest arm: so the outline is one taper from the knuckles to the forearm, a wider arm's
    band takes its edge in (the lame tucked under the cuff), the wrist bends under it, and nothing opens: the cone
    is closed under it. ref: a way across the nose's line; hand_rho(d): how far from the forearm's end the hand's
    surface is along d (None: none that way). straight False: lying on the hand and the cone instead, a fillet
    between (round the controller, where the forearm's line is 36 degrees off the hand's and a straight lame would
    cross the hand's plates). aim: a point on the hand's own line its roots are found round, seen from the forearm's
    end (the fist's: the forearm ends off the glove's line, so its roots ring the glove's wrist, not the cuff's nose);
    None: the nose's line."""
    nose = -cuff.a
    e1 = _unit(ref - nose * (nose @ ref))
    e2 = np.cross(nose, e1)
    ra = nose if aim is None else _unit(np.asarray(aim, dtype=np.float64) - cuff.O)
    r1e = _unit(ref - ra * (ra @ ref))
    r2e = np.cross(ra, r1e)
    s = SKIRT_BUILD / CUFF_BUILD

    def hand(d):   # (the hand that way, and a little to each side of it: over its corners)
        w1 = _unit(np.cross(d, nose))
        w2 = np.cross(d, w1)
        rh = [hand_rho(_unit(d + w * 0.07)) for w in ((0 * w1, w1, -w1, w2, -w2) if straight else (0 * w1,))]
        return max((x for x in rh if x is not None), default=None)
    D = np.zeros((rows, n, 3))
    RC, RR = np.zeros((rows, n)), np.zeros((rows, n))
    for j in range(n):
        a = 2 * math.pi * j / n
        side = e1 * math.cos(a) + e2 * math.sin(a)
        p0 = nose * -rim_t + side * (cuff.R(rim_t, 0.0, s, horn=False) + lift)          # its edge, over the band
        d1 = ra * math.cos(math.radians(root)) + (r1e * math.cos(a) + r2e * math.sin(a)) * math.sin(math.radians(root))
        r1 = hand(d1)
        p1 = d1 * ((r1 if r1 is not None else cuff.rho(d1, s, horn=False)) + tuck)       # its root, on the hand
        for i in range(rows):
            q = p0 + (p1 - p0) * (i / (rows - 1))
            r = float(np.linalg.norm(q))
            d = q / r
            rc = cuff.rho(d, s, horn=False) + lift
            rh = hand(d)
            if rh is None:
                lo = rc
            elif straight:
                lo = float(_smax(np.float64(rc), np.float64(min(rh, rc + 0.020) + tuck), fillet))
            else:   # (the cone's own shape, kept on the hand: it meets the hand's plates in one clean line, as the cone does)
                lo = rc
            D[i, j], RC[i, j], RR[i, j] = d, lo, max(r, lo) if straight or i == 0 else lo
    for _ in range(2 if straight else 0):   # (eased: one flowing surface, never under the cone or the hand)
        A = np.concatenate([RR[:1], RR, RR[-1:]])
        A = (A[:-2] + 2 * A[1:-1] + A[2:]) / 4
        A = np.maximum((np.roll(A, 1, axis=1) + 2 * A + np.roll(A, -1, axis=1)) / 4, RC)
        A[0] = RR[0]   # (its edge stays a round ring)
        RR = A
    P = cuff.O + D * RR[:, :, None]
    bm = _grid(P, conv, wrap=True)
    O_ = conv(cuff.O)
    _face_out(bm, lambda c: c - O_)
    edge = [conv(q) for q in P[0]]
    _rim(bm, t=0.0015, skip=lambda c: min((q - c).length for q in edge) > 0.004, rings=1)
    _add(b, SHELL, bm)


# Round the controller: the forearm's end is 2 cm up the arm from the wrist's joint (main.cpp setRoundWrist), and its
# line there, in the wrist joint's own axes (x across, y out of the back of the hand, z toward the elbow), the right
# hand's: the straight wrist's line (avatar.h kStraightWrist) brought from the grip's frame into the hand's as the
# owner's hand holds the controller (live_hand_spec.ref_hand; main.cpp ctlInHand at the standard angle). main.cpp
# kClassicLiveLine has the same numbers
LIVE_WRIST_UP = 0.020
LIVE_LINE = (0.5842, -0.0138, 0.8115)


def _live_cuff_frame():
    W = S.at(1)
    ax = [S.axis(1, k) for k in range(3)]
    line = _unit(sum(ax[k] * LIVE_LINE[k] for k in range(3)))
    up = ax[1] - line * (line @ ax[1])
    return _ArmCuff(W + ax[2] * LIVE_WRIST_UP, line, np.cross(line, up))


def _cuff(jp, conv, HB, skin):
    """Round the controller: the cuff on the wrist's joint (the game sets it on the forearm's end and line there and
    turns it with the forearm, THE WRIST BENDS), its tail a piece of its own (LIVE_TAIL)."""
    cuff = _live_cuff_frame()
    _arm_cuff(jp[1], cuff, conv)
    _arm_tail(jp[(LIVE_TAIL, 'tail')], cuff, conv)


# ---------------------------------------------------------------- the ray nozzles' recess
def _ring_rows(cen, ax, e1, e2, prof, n):
    """Rings round the line through cen along ax: prof [(how far along, radius)], n points a ring."""
    lam = np.linspace(0.0, 2 * math.pi, n, endpoint=False)
    c1, c2 = np.cos(lam)[:, None] * e1, np.sin(lam)[:, None] * e2
    return np.array([cen + ax * a + (c1 + c2) * r for a, r in prof])


# Round the controller: the recess's floor's middle, the way it faces and its up, in the middle metacarpal's frame
# (joint 11; OpenXR's axes, the right hand: the left's x mirrored): in the plate over the hand's side between the index
# knuckle and the thumb, facing within a few degrees of the way the grip's forward is in the hand round the
# controller. make_props.CLASSIC_LIVE_EMIT and app/src/main.cpp classicLiveNozzle have the same numbers; NOZZLE_OUT
# and NOZZLE_RING: the nozzles' glowing faces, how far above the floor and how far from its middle (one up, two below)
LIVE_EMIT = ((-0.0459, 0.0009, -0.0507), (-0.9671, -0.0196, -0.2537), (-0.2517, 0.2204, 0.9424))
LIVE_K = 0.85   # its size round the controller (the fist model's: fist()'s HK)
NOZZLE_OUT, NOZZLE_RING = 0.0009, 0.0042
DISH_FLOOR, DISH_CREST, DISH_DEEP = 0.0078, 0.0090, 0.0018   # the floor's radius, the crest's, the crest above the floor
DISH_FOOT = DISH_CREST + 0.0016                               # where the plate round the crest begins to fall away


def _dish_frame(ax, upv):
    ax = _unit(ax)
    upv = _unit(upv - ax * (ax @ upv))
    return ax, upv, np.cross(ax, upv)


def _dish_crest(c0, ax, upv, n, k=1.0):
    """The plate's own rings round the recess, from its inner lip out over the crest to its foot (the plate goes on
    from there): n points a ring, the first along the frame's side."""
    ax, upv, sdv = _dish_frame(ax, upv)
    prof = [(DISH_DEEP - 0.0002, DISH_CREST - 0.0005), (DISH_DEEP, DISH_CREST + 0.0003), (DISH_DEEP - 0.0006, DISH_FOOT)]
    return _ring_rows(c0, ax, sdv, upv, [(a * k, r * k) for a, r in prof], n)


def _dish(b, c0, ax, upv, conv, k=1.0, n=20):
    """The recess's inside: a trim wall down from the plate's crest to a dark floor, three nozzles standing on the
    floor, each a trim ring round a glowing face. c0: the floor's middle; ax: the way it faces; upv: its up; k: its
    size. The glowing faces' middles are handed back (0 the upper)."""
    ax, upv, sdv = _dish_frame(ax, upv)
    fwd = conv(ax)

    def line_out(pc):
        a_, b_ = conv(pc), conv(pc + ax)
        return lambda c: c - (a_ + (b_ - a_) * (c - a_).dot(b_ - a_))
    wall = [(DISH_DEEP - 0.0002, DISH_CREST - 0.0005), (0.0007, DISH_FLOOR + 0.0002), (0.0, DISH_FLOOR)]
    bm = _grid(_ring_rows(c0, ax, sdv, upv, [(a * k, r * k) for a, r in wall], n), conv, wrap=True)
    _face_out(bm, lambda c, f=line_out(c0): fwd * 0.004 - f(c))
    _add(b, TRIM, bm)
    bm = _grid(_ring_rows(c0, ax, sdv, upv, [(0.0, DISH_FLOOR * k), (0.0, 0.0)], n), conv, wrap=True)
    _face_out(bm, lambda c: fwd)
    _add(b, DARK, bm)
    faces = []
    for i in range(3):
        ang = math.pi / 2 + i * 2 * math.pi / 3
        pc = c0 + (sdv * math.cos(ang) + upv * math.sin(ang)) * (NOZZLE_RING * k)
        ring = [(0.0, 0.0033), (0.0013, 0.0031), (0.0016, 0.0027), (NOZZLE_OUT - 0.0001, 0.0023)]
        bm = _grid(_ring_rows(pc, ax, sdv, upv, [(a * k, r * k) for a, r in ring], 8), conv, wrap=True)
        _face_out(bm, lambda c, f=line_out(pc): f(c) + fwd * 0.002)
        _add(b, TRIM, bm)
        bm = _grid(_ring_rows(pc, ax, sdv, upv, [(NOZZLE_OUT * k, 0.0024 * k), (NOZZLE_OUT * k, 0.0)], 8), conv, wrap=True)
        _face_out(bm, lambda c: fwd)
        _add(b, GLOW, bm)
        faces.append(pc + ax * (NOZZLE_OUT * k))
    return faces


def _ease(P, DR, signed, clear, rows=None):
    """A plate's points eased clear of the skin where it stands nearer than `clear` (along DR, smoothly): the field
    the plates are made on is smoothed, the skin is not. rows: only these rows move."""
    for _ in range(3):
        push = np.zeros(P.shape[:2])
        for a in (range(P.shape[0]) if rows is None else rows):
            for c in range(P.shape[1]):
                sg = signed(P[a, c])
                if sg is not None and sg < clear:
                    push[a, c] = clear - sg
        if not push.any():
            break
        Pd = np.pad(push, 1, mode='edge')
        mx = np.max([Pd[1 + a:1 + a + push.shape[0], 1 + c:1 + c + push.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)], axis=0)
        Pd = np.pad(mx, 1, mode='edge')
        mx = sum(Pd[1 + a:1 + a + push.shape[0], 1 + c:1 + c + push.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1)) / 9.0
        if rows is not None:
            keep = np.zeros(P.shape[0], dtype=bool)
            keep[list(rows)] = True
            mx = mx * keep[:, None]
        P += DR * mx[..., None]
    return P


SIDE_LIFT = 0.0013   # the side plates over the skin
TH_END = 262.0       # the thenar plate's end round the thumb's side (the field's angle)
WEB_LIFT = 0.0030    # the web lame's edge: lapped over the plates beside it


def _side_plates(jp, back, conv, HB, skin, pskin, e_base, e_ax, e_up, side_a):
    """The plates round the hand's sides and palm (nothing of the glove shows but in the gaps between plates): the web
    lame down the thumb's side of the hand, the ray nozzles' recess in it; the palm plate, from the little finger's
    side of the back's lames round the heel of the hand; the thenar plate over the ball of the thumb (on the thumb's
    first joint: it moves with the thumb)."""
    cen = conv(back.Ca + back.c * back.L * 0.5)

    def finish(b, P, skip=None, depth=0.0018, wrap=False, mat=SHELL, rings=2):
        bm = _grid(P, conv, wrap=wrap)
        _face_out(bm, lambda c: c - cen)
        _rim(bm, t=_off_skin(skin, depth), skip=skip, rings=rings)
        _add(b, mat, bm)

    # ---- the web lame: rings round the recess, out to its outline
    ax, upv, sdv = _dish_frame(e_ax, e_up)
    N = 24
    FOOT = DISH_FOOT * LIVE_K
    lam = np.linspace(0.0, 2 * math.pi, N, endpoint=False)
    dirs = np.cos(lam)[:, None] * sdv + np.sin(lam)[:, None] * upv
    s_c, t_c, r_c = (float(v) for v in back.where(e_base))
    px, py = dirs @ back.c, dirs @ back.dir(t_c + math.pi / 2)
    nrm = np.hypot(px, py)
    px, py = px / nrm, py / nrm

    def inside(s_, t_):   # (its outline: lapped over the back's first plate above and the thenar plate below)
        return 0.059 < s_ < 0.110 and math.radians(-121.0) < t_ < side_a(s_) + math.radians(4.0)
    rho = np.zeros(N)
    for j in range(N):
        r_ = FOOT
        while r_ < 0.0280 and inside(s_c + px[j] * (r_ + 0.0005), t_c + py[j] * (r_ + 0.0005) / r_c):
            r_ += 0.0005
        rho[j] = r_
    for _ in range(2):   # (its corners rounded: never out past the outline)
        rho = np.minimum(rho, (np.roll(rho, 1) + 2 * rho + np.roll(rho, -1)) / 4)
    rho = np.maximum(rho, FOOT + 0.0030)
    if DEBUG:
        print('CLASSIC web lame: recess at s %.1f tau %.0f r %.1f; outline %s mm' % (
            s_c * 1000, math.degrees(t_c), r_c * 1000, ' '.join('%.0f' % (v * 1000) for v in rho)))
    # (no recess in it since 2026-12-17: the rays come from the front of the fist on every path, the owner chose the
    # side disc taken off; the lame is whole, from a point at its middle out to its outline)
    rows, drs = [], []
    for t in (0.0, 0.04, 0.14, 0.32, 0.54, 0.77, 1.0):
        r_ = np.maximum(rho * t, 0.0002)
        s_, ta = s_c + px * r_, t_c + py * r_ / r_c
        Pp = back.at(s_, ta, back.skin_r(s_, ta, WEB_LIFT))
        rows.append(Pp)
        drs.append(back.dir(ta))
    P = _ease(np.array(rows), np.array(drs), skin.signed, 0.0009)
    if DEBUG:
        print('CLASSIC web lame: its crest off the skin %s mm' % ' '.join('%.1f' % ((skin.signed(q) or 0) * 1000) for q in P[1]))
    c0v = conv(e_base)
    finish(jp[HB], P, skip=lambda c: (c - c0v).length < 0.001, wrap=True)

    # ---- the palm plate: from the little finger's side of the back's lames round the heel of the hand
    def field_plate(t0, t1, s_lo, s_hi, n_s, n_t, lift=SIDE_LIFT, signed=pskin.signed, pull_lo=1.0):
        us, vs = np.linspace(0.0, 1.0, n_t + 1), np.linspace(0.0, 1.0, n_s + 1)
        P, DR = np.zeros((n_s + 1, n_t + 1, 3)), np.zeros((n_s + 1, n_t + 1, 3))
        for a, v in enumerate(vs):
            e = min(min(v, 1 - v) / 0.25, 1.0)   # (rounded corners: its sides drawn in toward both ends)
            pull = 0.14 * (1 - math.sqrt(max(1 - (1 - e) ** 2, 0.0)))
            tau = t0 + (t1 - t0) * (0.5 + (us - 0.5) * (1 - pull * np.where(us < 0.5, pull_lo, 1.0)))
            s_ = s_lo(tau) + (s_hi(tau) - s_lo(tau)) * v
            P[a], DR[a] = back.at(s_, tau, back.skin_r(s_, tau, lift)), back.dir(tau)
        return _ease(P, DR, signed, 0.0009)
    # (its front: short of the fingers' roots, and of the ball of the thumb, which moves with the thumb: the thenar
    # plate is over that)
    deg = np.radians((114, 132, 150, 170, 190, 204, 222, 240, 275))
    front = (0.068, 0.080, 0.088, 0.089, 0.087, 0.082, 0.060, 0.030, 0.026)
    # (over the open hand's skin too, and the half open: the tracked hand's palm rises a little as it opens)
    palm_skins = (pskin, skin) + tuple(_Skin(opened(o)[0], skin.idx) for o in (0.5, 1.0))
    P = field_plate(math.radians(109.0), math.radians(271.0), lambda t: np.full(np.shape(t), 0.001),
                    lambda t: np.interp(t, deg, front), 7, 12, pull_lo=0.4, lift=SIDE_LIFT + 0.0008,
                    signed=lambda q: min((v for v in (k.signed(q) for k in palm_skins) if v is not None), default=None))
    if DEBUG:
        sg = np.array([[skin.signed(q) or 0.0 for q in row] for row in P])
        print('CLASSIC palm plate: off the whole skin %.1f..%.1f mm' % (sg.min() * 1000, sg.max() * 1000))
    finish(jp[(HB, 'back')], P, rings=1)

    # ---- the fingers' roots' lame (the tracked hand, open: nothing of the glove on the palm up to the fingers): on from
    # the palm plate's front to the fingers' roots, on the open hand's skin; with the fingers closed (round the
    # controller) it is inside their roots
    osk = _Skin(opened(1.0)[0], skin.idx)
    pn = back.dir(math.pi)   # (out of the palm)
    th_deg, th_far = np.radians((204, 222, 240, 264)), (0.0815, 0.0795, 0.0725, 0.0685)   # the thenar plate's far edge (below)
    r_deg = np.radians(np.linspace(112.0, 232.0, 15))
    us = np.linspace(0.0, 1.0, 5)
    P = np.zeros((len(us), len(r_deg), 3))
    for c, tau in enumerate(r_deg):
        e = min(min(c, len(r_deg) - 1 - c) / 2.0, 1.0)
        s0 = float(np.interp(tau, deg, front)) - 0.0035 if tau <= th_deg[0] else float(np.interp(tau, th_deg, th_far)) - 0.0030
        s1 = max(back.L + 0.0055 + 0.0060 * math.sqrt(e), s0 + 0.006)   # (its front: a rounded line, short of the fingers' webs)
        B = back.at(np.float64(s0), tau, back.skin_r(s0, tau))
        off = None
        for a, u in enumerate(us):
            Q = B + back.c * ((s1 - s0) * u)
            h = osk.cast(Q + pn * 0.05, -pn, 0.09)
            off = 0.05 - h if h is not None else off
            P[a, c] = Q + pn * ((off if off is not None else 0.0) + SIDE_LIFT + 0.0005)
    P = _ease(P, np.broadcast_to(pn, P.shape).copy(), osk.signed, 0.0010)
    finish(jp[(HB, 'back')], P, rings=1)

    # ---- the thenar plate: the ball of the thumb, from the palm plate's front round to the thumb's root plate (on the
    # thumb's first joint: it moves with the thumb), lapped over both
    P = field_plate(math.radians(205.0), math.radians(TH_END), lambda t: np.interp(t, deg, front) + 0.0025,
                    lambda t: np.interp(t, th_deg, th_far), 5, 10, lift=0.0024, signed=skin.signed)
    # (the field is smoothed, and the thumb beside the ball of the thumb stands far out of it: the plate is settled on
    # the skin itself, then evened out)
    P = np.array([[skin.settle(q, 0.0024) for q in row] for row in P])
    Pd = np.pad(P, ((1, 1), (1, 1), (0, 0)), mode='edge')
    P[1:-1, 1:-1] = sum(Pd[1 + a:1 + a + P.shape[0], 1 + c:1 + c + P.shape[1]] for a in (-1, 0, 1) for c in (-1, 0, 1))[1:-1, 1:-1] / 9.0
    P = np.array([[skin.settle(q, 0.0024) for q in row] for row in P])
    if DEBUG:
        sg = np.array([[skin.signed(q) or 0.0 for q in row] for row in P])
        print('CLASSIC thenar plate: off the whole skin %.1f..%.1f mm' % (sg.min() * 1000, sg.max() * 1000))
    finish(jp[2], P, rings=1)


# ---------------------------------------------------------------- the fist model (drawn where no hand is)
# The grip's frame (make_props.grapple): the handle along U, the back of the hand toward +R, the knuckles toward +F and
# the wrist toward -F; the four knuckles on one line along U at (r, f) = FIST_MCP, the index finger's the highest.
_FR, _FF, _FU = np.array((1.0, 0.0, 0.0)), np.array((0.0, 0.866, -0.5)), np.array((0.0, 0.5, 0.866))
FIST_MCP = (0.034, 0.030)
FIST_US = (0.031, 0.011, -0.009, -0.027)


def _fp(r, f, u):
    return _FR * r + _FF * f + _FU * u


def _rig_tri(b, a, c, d, idx):
    tmp = bmesh.new()
    lay = tmp.loops.layers.uv.new('UVMap')
    f = tmp.faces.new([tmp.verts.new(_same(v)) for v in (a, c, d)])
    for lp in f.loops:
        lp[lay].uv = (idx, 0.0)
    b.add_bmesh(tmp, DARK)


def _round_path(pts, rad, n=4, f=0.36):
    """A line of points with its corners rounded (each a short curve), its radii carried along."""
    pts = [np.asarray(p, dtype=np.float64) for p in pts]
    P, Rr = [pts[0]], [rad[0]]
    for i in range(1, len(pts) - 1):
        a, b, c = pts[i - 1], pts[i], pts[i + 1]
        p0, p1 = b + (a - b) * f, b + (c - b) * f
        r0, r1 = rad[i] + (rad[i - 1] - rad[i]) * f, rad[i] + (rad[i + 1] - rad[i]) * f
        for k in range(n + 1):
            t = k / n
            P.append((1 - t) ** 2 * p0 + 2 * t * (1 - t) * b + t * t * p1)
            Rr.append((1 - t) ** 2 * r0 + 2 * t * (1 - t) * rad[i] + t * t * r1)
    P.append(pts[-1])
    Rr.append(rad[-1])
    return np.array(P), np.array(Rr)


def _sweep(b, mat, pts, rad, segs=8):
    """A round tube along the points (the glove's fingers), both its ends rounded off."""
    pts = np.asarray(pts, dtype=np.float64)
    rad = np.asarray(rad, dtype=np.float64)
    tan = np.gradient(pts, axis=0)
    tan /= np.linalg.norm(tan, axis=1)[:, None]
    lam = np.linspace(0.0, 2 * math.pi, segs, endpoint=False)
    e1 = _unit(np.cross(tan[0], (0.31, 0.52, 0.79)))

    def ring(c, t, r, e):
        e2 = np.cross(t, e)
        return c + r * (np.cos(lam)[:, None] * e + np.sin(lam)[:, None] * e2)
    rows = []
    for a in (90, 45):
        a = math.radians(a)
        rows.append(ring(pts[0] - tan[0] * rad[0] * math.sin(a), tan[0], rad[0] * max(math.cos(a), 0.0), e1))
    for i in range(len(pts)):
        e1 = _unit(e1 - tan[i] * (tan[i] @ e1))
        rows.append(ring(pts[i], tan[i], rad[i], e1))
    for a in (45, 90):
        a = math.radians(a)
        rows.append(ring(pts[-1] + tan[-1] * rad[-1] * math.sin(a), tan[-1], rad[-1] * max(math.cos(a), 0.0), e1))
    bm = _grid(np.array(rows), _same, wrap=True)
    line = [_same(p) for p in pts]
    _face_out(bm, lambda c: c - min(line, key=lambda q: (q - c).length_squared))
    _add(b, mat, bm)


class _FistBack:
    """The fist's glove as a field round a line along the hand (along F, at r = CR): at f along it and angle phi round
    it (0 out of the back of the hand, + toward the index finger's side), how far out the glove is: wide and flat-
    backed at the knuckles, narrowing into the wrist, a rounded end in front."""
    CR, NP = 0.020, 3.2

    def sec(self, f):   # the section at f: its middle (u), its half-width (along U) and half-height (along R)
        f = np.asarray(f, dtype=np.float64)
        w = _sm((f + 0.050) / 0.055)
        g = np.where(f > 0.022, np.sqrt(np.clip(1 - ((f - 0.022) / 0.017) ** 2, 0.0, 1.0)), 1.0)
        return -0.0085 + 0.0105 * w, (0.0235 + 0.0175 * w) * g, 0.0200 * g

    def rho(self, f, phi):
        uc, a, b = self.sec(f)
        a, b = np.maximum(a, 1e-6), np.maximum(b, 1e-6)
        return (np.abs(np.sin(phi) / a) ** self.NP + np.abs(np.cos(phi) / b) ** self.NP) ** (-1.0 / self.NP)

    def at(self, f, phi, rho):
        uc = self.sec(f)[0]
        f, phi, rho = np.broadcast_arrays(np.asarray(f, dtype=np.float64), phi, rho)
        return (_FR * (self.CR + rho * np.cos(phi))[..., None] + _FF * f[..., None] +
                _FU * (uc + rho * np.sin(phi))[..., None])

    def dir(self, phi):
        phi = np.asarray(phi, dtype=np.float64)
        return _FR * np.cos(phi)[..., None] + _FU * np.sin(phi)[..., None]

    def inside(self, q):
        f = float(q @ _FF)
        if not -0.058 < f < 0.039:
            return False
        uc = float(self.sec(f)[0])
        dr, du = float(q @ _FR) - self.CR, float(q @ _FU) - uc
        return math.hypot(dr, du) < float(self.rho(f, math.atan2(du, dr)))

    def meet(self, p, n, z0=-0.030, z1=0.012):
        """Where the line through p along n leaves the glove (the furthest along n): how far along, None if it misses."""
        zs = np.linspace(z1, z0, 43)
        prev = zs[0]
        for z in zs:
            if self.inside(p + n * z):
                lo, hi = z, prev
                for _ in range(12):
                    mid = (lo + hi) / 2
                    if self.inside(p + n * mid):
                        lo = mid
                    else:
                        hi = mid
                return (lo + hi) / 2
            prev = z
        return None


class _FistRidge:
    """The fist's knuckle ridge: a rounded bar along the knuckles' line, a little slighter toward the little finger."""

    def __init__(self):
        self.u = np.linspace(FIST_US[3], FIST_US[0], 30)
        self.r = 0.0125 + 0.0010 * _sm((self.u - FIST_US[3]) / 0.038)
        self.K = np.array([_fp(FIST_MCP[0], FIST_MCP[1], u) for u in self.u])

    def r_at(self, u):
        return np.interp(u, self.u, self.r)

    def hit(self, back, f, phi, graze=0.0):
        """How far out along the field's rays the ridge is (nan where it is not; graze: nor where a ray only grazes
        it, nearer its edge than that part of its radius from its middle line)."""
        f, phi = np.broadcast_arrays(np.asarray(f, dtype=np.float64), np.asarray(phi, dtype=np.float64))
        c = back.at(f, phi, np.zeros(f.shape))
        d = back.dir(phi)
        oc = c[..., None, :] - self.K
        bq = (oc * d[..., None, :]).sum(-1)
        disc = bq * bq - ((oc * oc).sum(-1) - self.r ** 2)
        ok = disc >= (1 - graze * graze) * self.r ** 2 if graze else disc >= 0
        rho = np.where(ok, -bq + np.sqrt(np.maximum(disc, 0.0)), -np.inf)
        best = rho.max(-1)
        return np.where(np.isfinite(best), best, np.nan)


def fist(b_out, part, shaped, open_deg, splay):
    """CLASSIC's fist (make_props.grapple(style=7)): part 'hand' (the palm, the back's plates, the knuckle ridge, the
    nozzles' front plate, the palm plate), 'f0'..'f3' (the fingers, each opening about its knuckle), 'f4' (the thumb), 'fist' (all of
    them), 'rig' (the hinges' and the nozzles' triangles: gauntlet_7.hinge). shaped: make_props._shaped."""
    import common
    from mathutils import Matrix
    dummy = common.Builder('_classic_unused')
    hand = b_out if part in ('hand', 'fist') else dummy
    fingers = [b_out if part in ('f%d' % k, 'fist') else dummy for k in range(5)]
    rig = b_out if part == 'rig' else dummy
    conv = _same
    open_f, open_t = open_deg
    U = _FU

    def axis_dist(q):
        return np.linalg.norm(q - U * (U @ q))

    def rot(q, piv, ax, ang):
        return piv + np.array(Matrix.Rotation(ang, 3, _same(ax))) @ (q - piv)

    # ---- the grip (the handle) and the glove's palm
    fr = Matrix((_same(_FR), _same(_FF), _same(_FU))).transposed()
    shaped(hand, DARK, _same(_fp(0, 0, 0)), (1, 1, 1), fr, kind='cone', segs=10, depth=0.068, r1=0.0160, r2=0.0160)
    for uu in (-0.034, 0.034):   # (its ends' collars; the top one, seen from the player's eye between the thumb and the knuckles, the shell's)
        shaped(hand, SHELL if uu > 0 else DARK, _same(_fp(0, 0, uu)), (1, 1, 1), fr, kind='cone', segs=10, depth=0.003, r1=0.0168, r2=0.0168)
    back = _FistBack()
    NPH = 12
    ph = np.linspace(-math.pi, math.pi, NPH, endpoint=False)
    fs = np.concatenate([[-0.058], np.linspace(-0.058, 0.022, 9), 0.022 + 0.017 * np.sin(np.radians((25, 48, 68, 82, 90)))])
    Fg, Pg = np.meshgrid(fs, ph, indexing='ij')
    Rg = back.rho(Fg, Pg)
    Rg[0] = 0.0
    Rg[3:10] -= 0.0010   # (under the back's plates, never seen: sunk a millimetre, so none of it shows through their facets)
    mid = conv(_fp(back.CR, -0.010, 0.0))
    Pgl = back.at(Fg, Pg, Rg)
    # (its wrist end, behind the plates, and its front, seen between the thumb and the knuckles: the shell's colour)
    for rows, mat in ((slice(0, 3), SHELL), (slice(2, 10), GLOVE), (slice(9, None), SHELL)):
        bm = _grid(Pgl[rows], conv, wrap=True)
        _face_out(bm, mid)
        _add(hand, mat, bm)

    # ---- the fingers: each its own part, opening about its knuckle; three shells each, as round the controller
    ws = (0.0185, 0.0192, 0.0180, 0.0158)
    ls = (1.0, 1.06, 1.0, 0.86)
    for k in range(4):
        fb = fingers[k]
        sc, rc = ls[k], ws[k] * 0.44
        q = [np.array(FIST_MCP)]
        for dq in ((-0.036, 0.024), (-0.028, -0.016), (-0.004, -0.020)):
            q.append(q[-1] + np.array(dq) * sc)
        pts = [_fp(q[i][0], q[i][1], FIST_US[k] - 0.0015 * i) for i in range(4)]
        rcs = (rc, rc * 0.95, rc * 0.88, rc * 0.80)
        path, rr = _round_path(pts, rcs, n=2)
        _sweep(fb, SHELL, path, rr, segs=6)   # (under its shells the shell's colour too: none of the glove between them, or from the player's eye)
        ball = [rc + 0.0026, rcs[1] + LIFT + 0.0004, rcs[2] + LIFT + 0.0004]
        # (the index finger's side by the thumb, seen from the player's eye as the fist: its shells on round it)
        free = (1, math.radians(158)) if k == 0 else None
        for i in range(3):
            A, B = pts[i], pts[i + 1]
            d = _unit(B - A)
            m = (A + B) / 2
            up = m - U * (U @ m)
            up = _unit(up - d * (d @ up))
            tube = (rcs[i] + rcs[i + 1]) / 2 + LIFT
            if i == 0:
                P = _capsule(A, B, up, U, ball[0], ball[1] + GAP, tube, math.radians(50), math.radians(46),
                             math.radians(54), math.radians(86), math.radians(84), n_arc=6, n_rear=2, n_tube=3, ramp=0.5,
                             full=(1, math.radians(128)) if k == 0 else (-1, math.radians(100)) if k == 3 else None)
            elif i == 1:
                P = _capsule(A, B, up, U, ball[1], ball[2] + GAP, tube, math.radians(42), math.radians(38),
                             math.radians(80), math.radians(92), math.radians(86), n_arc=4, n_rear=2, n_tube=2, full=free,
                             hood_full=True)
            else:
                rt = rcs[3] + LIFT
                P = _capsule(A, B, up, U, ball[2], rt, tube, math.radians(34), math.radians(74), math.radians(80),
                             math.radians(96), math.radians(88), n_arc=4, n_rear=2, n_tube=2, n_hood=2, lip=0.62,
                             free_hood=True, full=free, hood_full=True)
            _bone_shell(fb, P, A, B, conv, rings=1)
        # the hinge: about the handle's direction through the knuckle, the way that lifts the tip off the handle
        piv = pts[0]
        best = None
        for sgn in (1, -1):
            ang = sgn * math.radians(open_f)
            dd = axis_dist(rot(pts[3], piv, U, ang))
            if best is None or dd > best[0]:
                best = (dd, ang)
        u_rest = pts[3] - piv
        u_rest = _unit(u_rest - U * (U @ u_rest))
        u_open = np.array(Matrix.Rotation(best[1], 3, _same(U))) @ u_rest
        u_open = _unit(u_open + U * math.tan(math.radians(splay[k])))   # fanning apart along the handle
        _rig_tri(rig, piv, piv + u_rest * 0.02, piv + u_open * 0.02, (k + 0.5) / 10)

    # ---- the back of the hand: the knuckle ridge and the first lame in one, three more lames under it toward the wrist
    ridge = _FistRidge()
    BASE, STEP, BETA = 0.0013, 0.0016, math.radians(24)
    EDGE = (-0.0004, -0.0146, -0.0290, -0.0530)   # (spread as round the controller's: the same shares of the back)
    PH = math.radians(100)
    pp = np.radians(np.arange(-130, 130.1, 1.0))
    seen = np.isfinite(ridge.hit(back, np.full(pp.shape, FIST_MCP[1]), pp, graze=0.8))
    ra, rb = pp[seen][0], pp[seen][-1]

    def lo(f):
        return -PH + (ra + PH) * _sm((np.asarray(f) - 0.010) / 0.012)

    def hi(f):
        f = np.asarray(f, dtype=np.float64)
        return PH + (rb - PH) * _sm((f - 0.010) / 0.012)   # (under the thumb's root: its first shell's ball stands over it)

    def edge(i, phi):   # plate i's wrist edge (i 1..4): a gentle arc, bowed toward the wrist in the middle
        if i == 4:
            return np.full(np.shape(phi), EDGE[3])
        return EDGE[i - 1] + 0.0040 * ((np.asarray(phi) / 1.75) ** 2 - 0.35)

    def lip(phi):       # the ridge's finger edge: BETA on round the knuckles
        uu = back.sec(FIST_MCP[1])[0] + (FIST_MCP[0] - back.CR) * np.tan(np.clip(phi, -1.3, 1.3))
        return FIST_MCP[1] + ridge.r_at(np.clip(uu, FIST_US[3], FIST_US[0])) * math.sin(BETA)

    def surf(i, f, phi):
        """Plate i's surface at f, phi: how far out. Each a shingle: highest at its own wrist edge, down under the
        plate before it at its other end; the first with the ridge (a smooth join)."""
        e = edge(i, phi)
        r = back.rho(f, phi) + BASE + STEP * (1 - _sm((f - e) / 0.011))
        if i == 1:
            h = ridge.hit(back, f, phi)
            r = np.where(np.isfinite(h), _smax(r, np.where(np.isfinite(h), h, 0.0), 0.0030), r)
        return r

    def plate_grid(i, t, v):
        """Plate i's points at t (0 its wrist edge .. 1 its knuckle end) and v (0..1 across it)."""
        f = np.full(np.shape(v), -0.01)
        for _ in range(3):
            phi = lo(f) + (hi(f) - lo(f)) * v
            f0 = edge(i, phi)
            f1 = lip(phi) if i == 1 else edge(i - 1, phi) + 0.0050
            f = f0 + (f1 - f0) * t
        phi = lo(f) + (hi(f) - lo(f)) * v
        return f, phi

    def pt(i, f, phi):
        return back.at(f, phi, surf(i, f, phi))

    NV = 10
    vs = np.linspace(0.0, 1.0, NV + 1)
    for i in (4, 3, 2, 1):
        ts = np.linspace(0.0, 1.0, 10) if i == 1 else np.linspace(0.0, 1.0, 3 if i < 4 else 4)
        Tg, Vg = np.meshgrid(ts, vs, indexing='ij')
        f, phi = plate_grid(i, Tg, Vg)
        P = pt(i, f, phi)
        bm = _grid(P, conv)
        _face_out(bm, mid)
        def along(row):   # (a row's points and the middles between them: its edges' middles)
            return [conv(p) for p in row] + [conv((a + c) / 2) for a, c in zip(row[:-1], row[1:])]
        tuck = along(P[-1]) if i > 1 else []
        wrist = along(P[0]) if i == 4 else []
        lipv = [conv(p) for p in P[-1]] if i == 1 else []

        def depth(co, n, lipv=lipv):   # (the ridge's lip a deeper curtain: the knuckles' balls turn under it)
            return 0.0022 if lipv and min((q - co).length for q in lipv) < 1e-5 else 0.0015
        _rim(bm, e=0.0007, t=depth,
             skip=lambda c, tuck=tuck, wrist=wrist: bool(tuck or wrist) and min((q - c).length for q in tuck + wrist) < 0.0012)
        _add(hand, SHELL, bm)

    def band(i, f_of, p0, p1, half, n=14):
        """A glow band on plate i along f_of(phi), from angle p0 to p1, its ends rounded."""
        x = np.sin(np.linspace(-1, 1, n) * math.pi / 2)
        phi = (p0 + p1) / 2 + (p1 - p0) / 2 * x
        f = f_of(phi)
        C = pt(i, f, phi)
        dF = pt(i, f + 0.0004, phi) - pt(i, f - 0.0004, phi)
        dP = pt(i, f, phi + 0.004) - pt(i, f, phi - 0.004)
        N = np.cross(dP, dF)
        N /= np.linalg.norm(N, axis=1)[:, None]
        N *= np.sign((N * back.dir(phi)).sum(1))[:, None]
        A = dF - N * (dF * N).sum(1)[:, None]
        A /= np.linalg.norm(A, axis=1)[:, None]
        _strip(hand, GLOW, C, N, A, half * np.sqrt(np.clip(1 - x ** 6, 0.0, 1.0)), conv)
    # (the ridge's stripe: along its top as far as it stands proud of the back: its ends sink into the hand's sides)
    proud = ridge.hit(back, np.full(pp.shape, FIST_MCP[1]), pp) - back.rho(np.full(pp.shape, FIST_MCP[1]), pp) - BASE
    up_ = pp[np.nan_to_num(proud, nan=-1.0) > 0.0030]
    band(1, lambda p: np.full(p.shape, FIST_MCP[1] - 0.0006), up_[0] + math.radians(3), up_[-1] - math.radians(3), 0.0022, n=22)
    for i in (1, 2, 3):
        f_mid = EDGE[i - 1] + 0.0032
        band(i, lambda p, i=i: edge(i, p) + 0.0032, max(float(lo(f_mid)) + math.radians(10), math.radians(-84)),
             min(float(hi(f_mid)) - math.radians(10), math.radians(84)), 0.0014)   # (as round the controller's: long, the mount over their middles)

    # ---- the palm plate: the glove's underside and sides, from the back's plates' one side round to the other
    pf = np.concatenate([np.linspace(-0.052, 0.018, 6), [0.026]])
    pv = np.linspace(0.0, 1.0, 6)
    Fg, Vg = np.meshgrid(pf, pv, indexing='ij')
    Pg = (PH + math.radians(3.5)) + (2 * math.pi - 2 * PH - math.radians(7.0)) * Vg
    P = back.at(Fg, Pg, back.rho(Fg, Pg) + BASE)
    bm = _grid(P, conv)
    _face_out(bm, mid)
    _rim(bm, t=0.0015)
    _add(hand, SHELL, bm)

    # ---- the wrist lame: from under those plates straight back over the cuff's cone to its band
    cuff = _fist_cuff_frame()

    def glove_rho(d):   # (how far from the forearm's end the glove's surface is that way)
        r = 0.120
        while r > 0.0 and not back.inside(cuff.O + d * r):
            r -= 0.001
        if r <= 0.0:
            return None
        lo, hi = r, r + 0.001
        for _ in range(8):
            m = (lo + hi) / 2
            lo, hi = (m, hi) if back.inside(cuff.O + d * m) else (lo, m)
        return lo
    _skirt(hand, cuff, _FR, glove_rho, conv, root=FIST_ROOT, aim=_fp(*FIST_AIM))

    # ---- THE SHIELD'S MOUNT, on the middle of the back, on the plates
    def outer(f, phi):   # (the plates' surface: the highest of those over this point)
        r = float(back.rho(f, phi)) + BASE
        for i in (1, 2, 3, 4):
            e0 = float(edge(i, phi))
            e1 = float(lip(phi)) if i == 1 else float(edge(i - 1, phi)) + 0.0050
            if e0 <= f <= e1:
                r = max(r, float(surf(i, np.float64(f), np.float64(phi))))
        return r
    F0 = -0.018
    m0 = back.at(np.float64(F0), np.float64(0.0), np.float64(outer(F0, 0.0)))

    def ground(q):
        f = float(q @ _FF)
        uc = float(back.sec(f)[0])
        phi = math.atan2(float(q @ _FU) - uc, float(q @ _FR) - back.CR)
        return float((back.at(np.float64(f), np.float64(phi), np.float64(outer(f, phi))) - m0) @ _FR)
    top = _mount(hand, m0, _FR, _FF, conv, ground)
    if DEBUG:
        print('CLASSIC mount (fist): top %s (game: %.4f %.4f %.4f)' % (np.round(top, 4), top[0], top[2], -top[1]))

    # ---- the three ray nozzles: a recess in the front plate, over the front of the palm (the fingers close over it and
    # frame it as they open): rings round the recess out to the plate's outline, lapped over the palm plate
    fwd = np.array((0.0, 1.0, 0.0))      # toward the ball (the grip frame's -Z): the way the rays go
    HK = 0.92
    n0 = _unit(_FF * math.cos(math.radians(12)) - _FR * math.sin(math.radians(12)))
    e_u = _unit(U - n0 * (n0 @ U))
    e_r = np.cross(e_u, n0)
    if e_r @ _FR < 0:
        e_r = -e_r
    p0 = _fp(0.0165, 0.030, 0.003)
    c0 = p0 + n0 * (back.meet(p0, n0, z0=-0.02, z1=0.02) + 0.0012)
    ax, upv, sdv = _dish_frame(n0, e_u)
    N = 24
    lam = np.linspace(0.0, 2 * math.pi, N, endpoint=False)
    dirs = np.cos(lam)[:, None] * sdv + np.sin(lam)[:, None] * upv
    foot = DISH_FOOT * HK
    rho = np.zeros(N)
    for j in range(N):   # (its outline: a rounded bar across the front of the palm)
        a_, b_ = dirs[j] @ e_r, dirs[j] @ e_u
        r_ = foot
        while r_ < 0.05 and abs((a_ * r_ - 0.0005) / 0.0105) ** 3 + abs(b_ * r_ / 0.033) ** 3 < 1.0:
            r_ += 0.0005
        rho[j] = max(r_, foot + 0.0015)
    rows = list(_dish_crest(c0, ax, upv, N, HK))
    for t in (0.2, 0.45, 0.72, 1.0):
        r_ = foot + (rho - foot) * t
        row = []
        for j in range(N):
            q = c0 + dirs[j] * r_[j]
            z = back.meet(q, n0)
            cone = (DISH_DEEP - 0.0006) * HK - 0.55 * (r_[j] - foot)
            w = 1 - float(_sm((r_[j] - foot) / 0.008))
            zp = cone if z is None else z + 0.0028
            row.append(q + n0 * (zp * (1 - w) + cone * w))
        rows.append(np.array(row))
    bm = _grid(np.array(rows), conv, wrap=True)
    _face_out(bm, mid)
    c0v = conv(c0)
    _rim(bm, t=0.0024, skip=lambda c: (c - c0v).length < DISH_CREST * HK)
    _add(hand, SHELL, bm)
    faces = _dish(hand, c0, ax, upv, conv, k=HK)
    E = c0 + ax * (NOZZLE_OUT * HK)
    _rig_tri(rig, E, E + fwd * 0.02, E + U * 0.02, 0.95)
    for n, fc in enumerate(faces):   # (each nozzle's glowing face, where GAUNTLET FX's rays start: .hinge's nozzle lines)
        _rig_tri(rig, fc, fc + fwd * 0.02, fc + U * 0.02, 0.96 + 0.01 * n)

    # ---- the thumb: its own part, opening about its root
    th = [_fp(0.014, -0.034, 0.024), _fp(-0.008, -0.016, 0.040), _fp(-0.027, 0.006, 0.047), _fp(-0.041, 0.028, 0.034),
          _fp(-0.041, 0.043, 0.016)]
    trs = (0.0125, 0.0108, 0.0100, 0.0092, 0.0084)
    tb = fingers[4]
    # (it turns as one about its root: one smooth shell along it, its corners rounded, three lames lapped at its joints,
    # each a little proud at its far end over the next; its root's end a ball about the hinge)
    path, rr = _round_path(th, trs, n=4, f=0.46)
    tan = np.gradient(path, axis=0)
    tan /= np.linalg.norm(tan, axis=1)[:, None]
    joints = (3, 8, 13)
    pp, pr = [], []
    for k in range(len(path)):
        prev = max([-2] + [q for q in joints if q < k])
        nxt = min([q for q in joints if q >= k], default=None)
        lap = 0.0 if nxt is None else 0.0009 * (k - prev) / (nxt - prev)
        pp.append(path[k])
        pr.append(rr[k] + LIFT + 0.0004 + lap)
        if k in joints:
            pp.append(path[k] + tan[k] * 0.0007)
            pr.append(rr[k] + LIFT + 0.0004)
    _sweep(tb, SHELL, np.array(pp), np.array(pr), segs=8)
    # its hinge: about the axis across the thumb's root and the handle, the way that lifts the tip off the handle
    t_axis = _unit(np.cross(th[1] - th[0], U))
    piv = th[0]
    best = None
    for sgn in (1, -1):
        ang = sgn * math.radians(open_t)
        dd = axis_dist(rot(th[4], piv, t_axis, ang))
        if best is None or dd > best[0]:
            best = (dd, ang)
    u_rest = th[4] - piv
    u_rest = _unit(u_rest - t_axis * (t_axis @ u_rest))
    _rig_tri(rig, piv, piv + u_rest * 0.02, piv + (np.array(Matrix.Rotation(best[1], 3, _same(t_axis))) @ u_rest) * 0.02, 4.5 / 10)


# The fist: the forearm's end, where the game's rig ends every plate gauntlet's forearm (avatar.cpp frameOf: RigTuning
# forearmEnd as cuffPose carries it, (0.0398, 0.0022, 0.1255) in the grip's frame; main.cpp plateCuffAt sets the cuff
# there), as avatar::fistPose places this point: 36 mm behind the glove's wrist end, 20 mm toward the back of the hand
# and 23 mm toward the thumb off the glove's own line (the arm moves as GRAPPLER's, 2026-12-16; it had been
# (0.020, -0.070, -0.0085), on the glove's line, with an arm of its own); and the forearm's line there (avatar.h
# kStraightWrist in the fist's frame): (r, f, u), and along F and U
FIST_WRIST = (0.0398, -0.0951, 0.0142)
FIST_LINE = (-0.9989, -0.0469)
# the wrist lame's roots on the glove (_skirt): round the line from the forearm's end to FIST_AIM, on the glove's own
# line 12 mm behind its wrist end, FIST_ROOT degrees off it
FIST_AIM = (0.020, -0.070, -0.0085)
FIST_ROOT = 18.0


def _fist_cuff_frame():
    return _ArmCuff(_fp(*FIST_WRIST), _FF * FIST_LINE[0] + _FU * FIST_LINE[1], _FU)


def fist_cuff(b):
    """The fist's cuff (make_props.grapple(7, 'cuff')): _arm_cuff in the grip's own axes about the forearm's end (the
    game sets it there: main.cpp drawGauntlet), which are the fist's: +R the grip's x, +U its y, +F its -z."""
    _arm_cuff(b, _ArmCuff(np.zeros(3), np.array((0.0, FIST_LINE[0], FIST_LINE[1])), np.array((0.0, 0.0, 1.0))), _same)


def fist_tail(b):
    """The fist's cuff's tail (make_props.grapple(7, 'tail'): gauntlet_7_tail.mdl), as fist_cuff."""
    _arm_tail(b, _ArmCuff(np.zeros(3), np.array((0.0, FIST_LINE[0], FIST_LINE[1])), np.array((0.0, 0.0, 1.0))), _same)


# ---------------------------------------------------------------- the gripper prongs (the owner, 2026-12-16)
# "yes i wanted classic to have those, we are trying to make it our own version of the ... hand and grip look"; then,
# the same night, on a reference picture (its layout only, never its look): the prongs come from the FRONT of the
# glove, spread round the knuckle guard, and the shield lies flat on the back of the glove. Three hinged prongs (the
# shape after astrobleem's Aster cradle: a broad root on a yoke and pin, tapering to a hooked tip; CLASSIC's own shell,
# glow line and dark pad, tinted per player as the rest of it): one from the middle of the knuckle ridge's front, down
# over the curled fingers' front, and one from each end of the ridge (the index finger's side, the little finger's),
# down the fist's sides. At rest they hug the fist; the trigger opens them forward and out a little, like a flower
# (main.cpp grappleOpen: the fingers' curve); a held ball is clamped by all three, each turned until its inner face
# meets the ball's surface (its glow, as big as it is drawn: the hand sits inside it; main.cpp classicJawTurn), never
# through it. The ball stays where the game holds it (game.h Tunables::holdOffset: in the palm, the owner's tuning of
# 10-19); drawing only. The game draws them as their own parts, gauntlet_7_j0 / _j1 / _j2 (the index finger's side,
# the little finger's, the middle) turned about their hinges, on gauntlet_7_jm (the collar along the ridge's front
# and the three yokes, fixed on the hand), on the fist and round the controller (the fist's back of the hand set on
# the hand's) alike.
# The held ball (game.h Tunables::holdOffset, the grip's frame) in the fist's frame (avatar.cpp fistPose: 30 degrees
# about x round the knuckle bumper, then 2 cm and 2.5 cm), Blender's axes
def _ball_in_fist():
    hold = np.array((-0.079, 0.011, -0.010))
    kn = np.array((0.0, -0.026, -0.057))
    c, s = math.cos(math.radians(30)), math.sin(math.radians(30))
    Rx = np.array(((1, 0, 0), (0, c, -s), (0, s, c)))
    p = kn + np.array((0.0, 0.020, 0.025)) - Rx @ kn
    q = Rx.T @ (hold - p)
    return np.array((q[0], -q[2], q[1]))   # (the game's x, y, z -> Blender's x, -z, y)


BALL_C = _ball_in_fist()   # (where the game holds it: not where CLASSIC draws it, below)
# THE CRADLE (the owner, 2026-12-16: "In front, between prongs"): CLASSIC draws a held ball out in front of the
# knuckles, between the prongs' tips, as in her reference's layout; drawing only (the game still holds it in the palm,
# and a throw eases from here onto its way: main.cpp CLASSIC'S CRADLE). The ball's back (the point of its surface
# nearest the hand, whatever its size: the game sets its middle CRADLE_BALL_R further along CRADLE_AX for a ball that
# size) just clear of the curled fingers' front, a little above the knuckles' way, as a player points
CRADLE_AT = (0.038, 0.076, 0.002)
CRADLE_AX = _unit(_FF + 0.25 * _FR)
CRADLE_BALL_R = 0.080    # a standard ball's glow as drawn (GLOW TRUE SIZE): the prongs are made clamping it
BALL_F = _fp(*CRADLE_AT) + CRADLE_AX * CRADLE_BALL_R
JAW_OPEN = 10.0          # how far the trigger turns each out from its clamp (degrees: forward and out, never out wide)
JAW_REST = -35.0         # at rest (no ball), each turned in from its clamp: the three close over the empty cradle
JAW_CLOSE = 40.0         # the most a prong turns in past its make (main.cpp kJawTightest)


def _cradle_dir(v):
    """v square to the cradle's axis."""
    return _unit(v - CRADLE_AX * (v @ CRADLE_AX))


_UP = _cradle_dir(_FR)
_SIDE = _cradle_dir(_FU)
# THE HUB (the owner, 2026-12-17: "all three prongs should be equally extended, they should move together outward
# unfolding from the center or unfurling from the glove"): the three prongs alike, their hinges evenly round a ring on the
# cradle's axis just in front of the knuckle ridge (one toward the back of the hand, one down each side, 120 degrees
# apart), each reaching round the ball's back its own third of the way round; at rest closed in over the empty cradle, a
# bud; the trigger opens all three out together
HUB_BACK = 0.020         # the ring's middle: this far back along the cradle's axis from the ball's back
HUB_R = 0.017            # the ring's radius (the hinges on it)
HUB_C = _fp(*CRADLE_AT) - CRADLE_AX * HUB_BACK


def _hub_way(deg):
    """The way round the cradle's axis deg degrees from the back of the hand's way (+: toward the index finger)."""
    t = math.radians(deg)
    return _unit(_UP * math.cos(t) + _SIDE * math.sin(t))


_PRONG_TH = (0.0060, 0.0056, 0.0048, 0.0038, 0.0024)
_PRONG_WD = (0.0090, 0.0160, 0.0154, 0.0124, 0.0074)
# each prong: its hinge (on the ring), the way round the ball it reaches (square to the cradle's axis), and how far round
# the ball's back its line runs (degrees from the back's middle); its half-thickness and half-width from root to tip
# (broad at the root, as astrobleem's Aster wings). The order is the game's: 0 the index finger's side, 1 the little
# finger's, 2 the back of the hand's
PRONGS = tuple(
    dict(name=nm, root=None, at=HUB_C + _hub_way(d) * HUB_R, way=_hub_way(d), deg=(16, 25, 33, 40), th=_PRONG_TH, wd=_PRONG_WD)
    for nm, d in (('index side', 120.0), ('little finger side', -120.0), ('back of the hand', 0.0)))
JAW_BOSS = 0.0052        # each hinge's pin barrel
PRONG_FREE = 0.010       # each prong's root this far out along it from its hinge on the ring (the ring's tube 4.6 mm):
                         # the owner, 2026-12-17: the prongs independent, no ring ("this otherworldly future tech look");
                         # the game no longer draws the collar (jm): each prong stows on a finger (main.cpp classicStowed)
JAW_SAMPLES = 8          # points along each prong's inner face the game keeps off the ball


def _prong_line(pr, n=10):
    """A prong's line at rest (the fist's frame, Blender's axes), smoothed; its thickness and width carried; the way out
    of its outer face (away from the held ball's middle, square to the line) and across it."""
    pts = [np.array(pr['at'])]
    for i, d in enumerate(pr['deg']):   # (round the ball's back, its inner face on the ball's surface)
        t = math.radians(d)
        rr = CRADLE_BALL_R + pr['th'][i + 1] + 0.0008
        pts.append(BALL_F + rr * (-math.cos(t) * CRADLE_AX + math.sin(t) * pr['way']))
    pts = np.array(pts, dtype=np.float64)
    t0 = np.linspace(0.0, 1.0, len(pts))
    t = np.linspace(0.0, 1.0, n)
    P = []
    for x in t:   # (a Catmull-Rom through the points)
        k = min(int(x * (len(pts) - 1)), len(pts) - 2)
        s = x * (len(pts) - 1) - k
        p0, p1, p2, p3 = pts[max(k - 1, 0)], pts[k], pts[k + 1], pts[min(k + 2, len(pts) - 1)]
        P.append(0.5 * ((2 * p1) + (-p0 + p2) * s + (2 * p0 - 5 * p1 + 4 * p2 - p3) * s * s + (-p0 + 3 * p1 - 3 * p2 + p3) * s ** 3))
    P = np.array(P)
    th = np.interp(t, t0, pr['th'])
    wd = np.interp(t, t0, pr['wd'])
    tan = np.gradient(P, axis=0)
    tan /= np.linalg.norm(tan, axis=1)[:, None]
    # (one plane for the whole prong: through its root, its tip and the ball's middle; out: away from the ball)
    side = _unit(np.cross(P[-1] - P[0], BALL_F - P[0]))
    nrm = np.cross(side, tan)
    nrm /= np.linalg.norm(nrm, axis=1)[:, None]
    if (nrm[n // 2] @ (P[n // 2] - BALL_F)) < 0:
        nrm = -nrm
    acr = np.cross(tan, nrm)
    return P, th, wd, nrm, acr, side


def jaws(b_out, part, shaped):
    """CLASSIC's gripper prongs (make_props.grapple(7, ...)): part 'j0' / 'j1' / 'j2' (each prong, at rest, turned by
    the game about its hinge), 'jm' (the collar and the three yokes and pins, fixed on the hand), 'rig' (their hinges
    and inner faces' points: gauntlet_7.hinge's jaw and jawpt lines)."""
    from mathutils import Matrix
    conv = _same
    lines = [_prong_line(pr) for pr in PRONGS]
    for k, pr in enumerate(PRONGS):
        P, th, wd, nrm, acr, side = lines[k]
        n = len(P)
        if part == 'j%d' % k:
            # (FREE OF THE RING: the prong's mesh begins PRONG_FREE out along its line, a gap between it and the ring; it
            # still turns about its hinge on the ring, the rig's, so the gap holds as it opens)
            sl = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))])
            ss = np.linspace(PRONG_FREE, sl[-1], n)
            P = np.array([np.interp(ss, sl, P[:, c]) for c in range(3)]).T
            th, wd = np.interp(ss, sl, th), np.interp(ss, sl, wd)
            nrm = np.array([np.interp(ss, sl, nrm[:, c]) for c in range(3)]).T
            nrm /= np.linalg.norm(nrm, axis=1)[:, None]
            acr = np.array([np.interp(ss, sl, acr[:, c]) for c in range(3)]).T
            acr /= np.linalg.norm(acr, axis=1)[:, None]
            # its section round the line: the outer face crowned (shell), the inner a flat pad (dark), the edges rounded
            NS = 5

            def ring(i, outer):
                rows = []
                for j in range(NS):
                    a = -1.0 + 2.0 * j / (NS - 1)   # (across, -1 .. 1)
                    crown = (th[i] * (1.0 - 0.35 * a * a) + 0.0011 * math.exp(-(a / 0.30) ** 2) if outer
                             else -th[i] * (1.0 - 0.08 * a * a))
                    if abs(a) == 1.0:
                        crown *= 0.25   # (its edges drawn in: rounded)
                    rows.append(P[i] + nrm[i] * crown + acr[i] * wd[i] * a)
                return rows
            outer = np.array([ring(i, True) for i in range(n)])
            inner = np.array([ring(i, False) for i in range(n)])
            for G in (outer, inner):   # (the tip: both faces drawn to one rounded point)
                tipc = G[-1].mean(axis=0)
                G[-1] = tipc + (G[-1] - tipc) * 0.25
            # (the root's end closed: a cap across both faces)
            mid = P.mean(axis=0)
            bm = _grid(outer, conv)
            _face_out(bm, lambda c: c - conv(BALL_F))
            _rim(bm, e=0.0004, t=0.0012, rings=1)
            _add(b_out, SHELL, bm)
            bm = _grid(inner, conv)
            _face_out(bm, lambda c: conv(BALL_F) - c)
            _add(b_out, SHADE[0], bm)   # (the inner face: the shell's, darkened; from the front it reads as one piece)
            for j in (0, NS - 1):   # (the sides between them, the shell's darkened: the edge reads from 10 m)
                W = np.array([[outer[i, j], inner[i, j]] for i in range(n)])
                bm = _grid(W, conv)
                _face_out(bm, lambda c, j=j: conv(acr[n // 2] * (1 if j else -1)))
                _add(b_out, SHADE[0], bm)
            cap = bmesh.new()
            vs = [cap.verts.new(conv(q)) for q in list(outer[0]) + list(inner[0][::-1])]
            cap.faces.new(vs)
            _face_out(cap, conv(P[3]))
            _add(b_out, GLOW, cap)   # (its root's end aglow: held there by nothing you can see)
            # its tip: a short claw, hooked in a little toward the ball (it meets the ball first)
            tdir = _unit(P[-1] - P[-3])
            hook = _unit(tdir - nrm[-1] * 0.55)
            g = np.array([P[-1] + hook * 0.0060 * s for s in np.linspace(0.0, 1.0, 5)])
            _sweep(b_out, SHELL, g, np.linspace(0.0036, 0.0014, 5), segs=6)
            # the glow line along the outer face's crown, from near the root to near the tip
            sel = slice(3, n - 3)
            C = (P + nrm * (th[:, None] + 0.0011))[sel]
            m = len(C)
            half = 0.0011 * np.sqrt(np.clip(1 - np.linspace(-1, 1, m) ** 6, 0.0, 1.0))
            _strip(b_out, GLOW, C, nrm[sel], acr[sel], half, conv, lift=0.0003)
            # three grip ribs across the inner pad, toward the tip
            for i in (n - 7, n - 5, n - 3):
                q = P[i] - nrm[i] * th[i] * 0.92
                a_, b_ = q - acr[i] * wd[i] * 0.7, q + acr[i] * wd[i] * 0.7
                _sweep(b_out, TRIM, np.array([a_ + (b_ - a_) * s for s in np.linspace(0, 1, 4)]), np.full(4, 0.0007), segs=4)
        if part == 'jm':
            # its yoke: two cheeks either side of the root on the collar, a pin through them and the root (glow caps)
            piv, ax = P[0], side
            half = wd[0] + 0.0012
            fr = _basis_on(ax)
            shaped(b_out, SHELL, _same(piv), (1, 1, 1), fr, kind='cone', segs=12, depth=2 * half + 0.0016,
                   r1=JAW_BOSS, r2=JAW_BOSS)
            for sgn in (-1, 1):
                e = piv + ax * sgn * (half + 0.0010)
                shaped(b_out, GLOW, _same(e), (1, 1, 1), fr, kind='cone', segs=12, depth=0.0010,
                       r1=JAW_BOSS * 0.55, r2=JAW_BOSS * 0.55)
        if part == 'rig':
            # its hinge: the point, the way out to the tip at rest and turned open (away from the ball)
            piv = P[0]
            rest = _unit(P[-1] - piv)
            best = None
            for sgn in (1, -1):
                o = np.array(Matrix.Rotation(sgn * math.radians(JAW_OPEN), 3, _same(side))) @ rest
                d = np.linalg.norm(piv + o * np.linalg.norm(P[-1] - piv) - BALL_F)
                if best is None or d > best[0]:
                    best = (d, o)
            _rig_tri(b_out, piv, piv + rest * 0.02, piv + best[1] * 0.02, 0.525 + 0.05 * k)
            # the inner face's points (at its middle and both edges), from a third of the way out to the tip
            idx = np.linspace(n // 3, n - 1, JAW_SAMPLES).round().astype(int)
            for i, ii in enumerate(idx):
                e = P[ii] - nrm[ii] * th[ii]
                _rig_tri(b_out, e, e + acr[ii] * wd[ii], e - acr[ii] * wd[ii], 0.7 + 0.06 * k + 0.005 * i + 0.001)
            if DEBUG:
                print('CLASSIC prong %d (%s): hinge %s, tip %s, tip off the ball %.1f mm' % (
                    k, pr['name'], piv.round(4), P[-1].round(4), (np.linalg.norm(P[-1] - BALL_F) - CRADLE_BALL_R) * 1000))
    if part == 'rig':   # (the cradle: its ball's back and its axis, gauntlet_7.hinge's cradle line)
        c0 = _fp(*CRADLE_AT)
        _rig_tri(b_out, c0, c0 + CRADLE_AX * 0.02, c0 + _UP * 0.02, 0.875)
    if part == 'jm':
        # the hub: a rounded ring through the three hinges, square to the cradle's axis (its glow on the pins' caps)
        lam = np.linspace(0.0, 2 * math.pi, 17)
        pts = np.array([HUB_C + (_UP * math.cos(t) + _SIDE * math.sin(t)) * HUB_R for t in lam])
        _sweep(b_out, SHELL, pts, np.full(len(pts), 0.0046), segs=8)


def _basis_on(ax):
    """A rotation whose z (a cone's axis in make_props._shaped) lies along ax."""
    from mathutils import Matrix
    z = _unit(ax)
    x = _unit(np.cross(z, (0.31, 0.52, 0.79)))
    y = np.cross(z, x)
    return Matrix((_same(x), _same(y), _same(z))).transposed()
