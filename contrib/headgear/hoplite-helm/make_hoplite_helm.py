"""HOPLITE HELM: a headgear for Project Arena, made to go with the Hoplite Cuirass. Run in Blender (or Python with bpy):

blender -b -P make_hoplite_helm.py -- BODY(m|f) OUT.glb [OUT.blend]   (Blender 4.1+)

Head space (the template pack's head_<body>.glb): metres, +Y up, the face toward -Z, the origin between the eyes. A
closed Corinthian helmet fitted to each head:
  - the shell: blackened bronze (av_armor) drawn round the head from the crown to the jaw, with cheek guards, a
    nasal guard and a brow ridge; one opening for the eyes and the mouth (a T, cut clean), its edge lipped in gilt
  - gilt edging (av_trim) round the opening and along the lower edge, each with an engraved line inside it
  - the crest: a gilt spine of vertebrae from the brow over the crown and down the back, carrying a crest box (with a
    glowing line along each side) and a tall brush of horsehair (av_cloth: the player's main colour); the spine runs
    on past the nape and ends in a tassel
"""
import bpy, bmesh, sys, math, os
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
BODY, OUT = argv[0], argv[1]
BLEND = argv[2] if len(argv) > 2 else None
TPL = os.environ.get('PA_TEMPLATES', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'project-arena-templates')) + '/'

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=TPL + 'head_%s.glb' % ('masculine' if BODY == 'm' else 'feminine'))
heads = [o for o in bpy.data.objects if o.type == 'MESH']
dg = bpy.context.evaluated_depsgraph_get()
HV, HT = [], []
for o in heads:
    me = o.evaluated_get(dg).to_mesh()
    base = len(HV)
    HV += [tuple(o.matrix_world @ v.co) for v in me.vertices]
    me.calc_loop_triangles()
    HT += [tuple(base + i for i in t.vertices) for t in me.loop_triangles]


def G(b):    # Blender -> glTF / game head space
    b = np.asarray(b, float)
    return np.stack([b[..., 0], b[..., 2], -b[..., 1]], -1)


def B(g):    # glTF -> Blender
    g = np.asarray(g, float)
    return np.stack([g[..., 0], -g[..., 2], g[..., 1]], -1)


HP = G(np.array(HV))
# every FACE of this body (FACE 5 and 6 are heads of their own): with PA_ASSETS set to the game's app/assets_open, the
# helmet clears all of them, not only the template's (each moved into head space as the template head is)
ASSETS = os.environ.get('PA_ASSETS')
if ASSETS:
    import struct

    def read_mdl(path):
        b = open(path, 'rb').read()
        ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
        st = 52 if ver >= 3 else 44
        f = np.frombuffer(b, np.uint8, nv * st, 24).reshape(nv, st)[:, :12].copy().view('<f4').reshape(nv, 3)
        idx = np.frombuffer(b, '<u4', ni, 24 + nv * st).astype(np.int64).reshape(-1, 3)
        return f.astype(np.float64), idx
    key = 'av_bhead_' + BODY
    base_p, _ = read_mdl(os.path.join(ASSETS, key + '.mdl'))
    off = HP.min(0) - base_p.min(0)
    faces = sorted(f[:-4] for f in os.listdir(ASSETS) if f.startswith(key) and f.endswith('.mdl'))
    for f in faces:
        P_, T_ = read_mdl(os.path.join(ASSETS, f + '.mdl'))
        base = len(HP)
        HP = np.vstack([HP, P_ + off])
        HT += [tuple(base + int(i) for i in t) for t in T_]
    print('  fitted round %d heads: %s' % (len(faces), ' '.join(faces)))
head_bvh = BVHTree.FromPolygons([tuple(x) for x in HP], HT)   # (in head space)
lo, hi = HP.min(0), HP.max(0)
ZC = (lo[2] + hi[2]) / 2
C = np.array([0.0, 0.0, ZC])
print('head %s: x[%.3f,%.3f] y[%.3f,%.3f] z[%.3f,%.3f]' % (BODY, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2]))


def smooth(a, b, x):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def wrap(a):
    return (np.asarray(a) + math.pi) % (2 * math.pi) - math.pi


def dirs(th, ph):   # azimuth th (0 the front, -Z; +pi/2 toward +X), elevation ph
    th, ph = np.broadcast_arrays(np.asarray(th, float), np.asarray(ph, float))
    return np.stack([np.cos(ph) * np.sin(th), np.sin(ph), -np.cos(ph) * np.cos(th)], -1)


def head_r(d):
    """Distance from C to the head's outer surface along each direction (rays cast inward from outside)."""
    out = np.full(d.shape[:-1], np.nan)
    flat = d.reshape(-1, 3)
    o = out.reshape(-1)
    for i, v in enumerate(flat):
        start = C + v * 0.4
        loc, nrm, idx, dist = head_bvh.ray_cast(Vector(start), Vector(-v), 0.4)
        if loc is not None:
            o[i] = 0.4 - dist
    return out


GOLD = 'av_secondary'   # the gilt: the player's second colour (GOLD in the HOPLITE look)

# ---------------------------------------------------------------- the shell's surface: r(th, ph) round the head
NT_D, NP_D = 361, 241
TH_D = np.linspace(-math.pi, math.pi, NT_D)
PH_D = np.linspace(math.radians(-75), math.radians(89.5), NP_D)
TT, PP = np.meshgrid(TH_D, PH_D, indexing='ij')
D = dirs(TT, PP)
RH = head_r(D)
# below the head (the neck), or where a ray misses: the nearest row above it
for i in range(NT_D):
    col = RH[i]
    ok = np.where(~np.isnan(col))[0]
    for j in range(NP_D):
        if np.isnan(col[j]):
            col[j] = col[ok[np.argmin(np.abs(ok - j))]]
A = np.abs(TT)                                       # 0 the front .. pi the back
front = 1 - smooth(math.radians(40), math.radians(75), A)
CLR = 0.0130 - 0.0020 * front                        # 13 mm round the skull, 11 mm over the face
CMIN = 0.0095
R = RH + CLR
for it in range(240):                                 # smooth it into a shell, never closer than CMIN
    Rp = np.concatenate([R[-2:-1], R, R[1:2]], 0)    # (azimuth wraps round)
    Rs = R.copy()
    Rs = 0.2 * R + 0.2 * (Rp[:-2] + Rp[2:]) + 0.2 * (np.concatenate([R[:, :1], R[:, :-1]], 1) + np.concatenate([R[:, 1:], R[:, -1:]], 1))
    R = np.maximum(Rs, RH + CMIN)
    R = np.maximum(R, RH + CLR * (it < 120))
# the brow ridge: a raised arch over each eye
YB_EYE = 0.0
P_surf = C + D * R[..., None]
bx, by = P_surf[..., 0], P_surf[..., 1]
for s in (1, -1):
    ridge = np.exp(-(((bx * s - 0.035) / 0.030) ** 2) - (((by - 0.026 - 0.004 * (1 - ((bx * s - 0.035) / 0.03) ** 2)) / 0.008) ** 2))
    R += 0.0040 * ridge * front * (bx * s > 0)
# the neck flare at the back: the lowest few centimetres turn out
P_surf = C + D * R[..., None]
back = smooth(math.radians(100), math.radians(150), A)
R += 0.014 * back * smooth(-0.045, -0.105, P_surf[..., 1]) ** 1.5


def surf(th, ph, bump=0.0):
    """The shell's outer surface at (th, ph), interpolated off the table, and its outward normal."""
    th = wrap(th)
    th, ph = np.broadcast_arrays(np.asarray(th, float), np.asarray(ph, float))
    fi = np.clip((th - TH_D[0]) / (TH_D[1] - TH_D[0]), 0, NT_D - 1.0001)
    fj = np.clip((ph - PH_D[0]) / (PH_D[1] - PH_D[0]), 0, NP_D - 1.0001)
    i, j = fi.astype(int), fj.astype(int)
    a, b = fi - i, fj - j
    r = (R[i, j] * (1 - a) * (1 - b) + R[i + 1, j] * a * (1 - b) + R[i, j + 1] * (1 - a) * b + R[i + 1, j + 1] * a * b)
    p = C + dirs(th, ph) * r[..., None]
    e = 1e-3
    pt = C + dirs(th + e, ph) * surf_r(th + e, ph)[..., None]
    pp = C + dirs(th, ph + e) * surf_r(th, ph + e)[..., None]
    n = np.cross(pp - p, pt - p)
    n /= np.linalg.norm(n, axis=-1, keepdims=True) + 1e-12
    flip = (n * (p - C)).sum(-1) < 0
    n[flip] *= -1
    return p + n * np.asarray(bump)[..., None], n


def surf_r(th, ph):
    th = wrap(th)
    th, ph = np.broadcast_arrays(np.asarray(th, float), np.asarray(ph, float))
    fi = np.clip((th - TH_D[0]) / (TH_D[1] - TH_D[0]), 0, NT_D - 1.0001)
    fj = np.clip((ph - PH_D[0]) / (PH_D[1] - PH_D[0]), 0, NP_D - 1.0001)
    i, j = fi.astype(int), fj.astype(int)
    a, b = fi - i, fj - j
    return (R[i, j] * (1 - a) * (1 - b) + R[i + 1, j] * a * (1 - b) + R[i, j + 1] * (1 - a) * b + R[i + 1, j + 1] * a * b)


# ---------------------------------------------------------------- the lower edge: the jaw, a notch under the ear, the nape
def y_low(th):
    a = np.abs(wrap(th))
    k = [(0.0, -0.104), (math.radians(30), -0.103), (math.radians(62), -0.094), (math.radians(84), -0.060),
         (math.radians(98), -0.058), (math.radians(118), -0.080), (math.radians(150), -0.098), (math.pi, -0.100)]
    xs, ys = zip(*k)
    return np.interp(a, xs, ys)


def ph_at_y(th, y):
    """The elevation on the shell at azimuth th where its height is y (searched down the table)."""
    th = np.atleast_1d(np.asarray(th, float))
    y = np.broadcast_to(np.asarray(y, float), th.shape)
    out = np.zeros_like(th)
    phs = np.linspace(PH_D[0], math.radians(60), 400)
    for k, (t, yy) in enumerate(zip(th, y)):
        ys = C[1] + surf_r(np.full_like(phs, t), phs) * np.sin(phs)
        out[k] = np.interp(yy, ys, phs)
    return out


# ---------------------------------------------------------------- geometry accumulation
PARTS = {}


def add_grid(part, mat, P, want='out', two=False, cen=None):
    P = np.asarray(P, float)
    nv, nu = P.shape[:2]
    mats = np.full((nv - 1, nu - 1), mat, dtype=object) if isinstance(mat, str) else np.asarray(mat, dtype=object)
    d = PARTS.setdefault(part, {'V': [], 'F': [], 'M': []})
    base = len(d['V'])
    flat = P.reshape(-1, 3)
    d['V'] += [tuple(x) for x in flat]
    cc = C if cen is None else cen
    for j in range(nv - 1):
        for i in range(nu - 1):
            m = mats[j, i]
            if m is None:
                continue
            a, b, c, e = j * nu + i, j * nu + i + 1, (j + 1) * nu + i + 1, (j + 1) * nu + i
            n = np.cross(flat[c] - flat[a], flat[e] - flat[b])
            if np.linalg.norm(n) < 1e-14:
                continue
            ce = flat[[a, b, c, e]].mean(0)
            w = (ce - cc) if isinstance(want, str) and want == 'out' else (cc - ce) if isinstance(want, str) else (want(ce) if callable(want) else np.asarray(want))
            q = (a, b, c, e) if np.dot(n, w) >= 0 else (a, e, c, b)
            d['F'].append(tuple(base + x for x in q))
            d['M'].append((m, two))


def add_tris(part, mat, V, F, two=False):
    d = PARTS.setdefault(part, {'V': [], 'F': [], 'M': []})
    base = len(d['V'])
    d['V'] += [tuple(x) for x in np.asarray(V, float)]
    for f in F:
        d['F'].append(tuple(base + x for x in f))
        d['M'].append((mat, two))


# ---------------------------------------------------------------- the shell
NTH = 44
u = np.linspace(-1, 1, NTH + 1)
TH = np.sign(u) * np.abs(u) ** 1.25 * math.pi          # (closer together at the front)
PH0 = ph_at_y(TH, y_low(TH))
NV = 15
sv = np.linspace(0, 1, NV + 1) ** 0.85
rows = []
for s in sv:
    ph = PH0 + (math.radians(89.0) - PH0) * s
    rows.append(surf(TH, ph)[0])
SHELL = np.array(rows)                                  # [row up, column round]
# where the rays from the middle graze the face (the sides of the nose), push the shell out until it truly clears it
NEED = CMIN + 0.0022
for it in range(8):
    moved = 0
    for j in range(SHELL.shape[0]):
        for i in range(SHELL.shape[1]):
            p = SHELL[j, i]
            loc, nrm, _, dist = head_bvh.find_nearest(Vector(p))
            if loc is not None and dist < NEED:
                dvec = p - C
                SHELL[j, i] = p + dvec / np.linalg.norm(dvec) * (NEED - dist + 0.0005)
                moved += 1
    if not moved:
        break
add_grid('shell', 'av_armor', SHELL)
top = SHELL[-1].mean(0)
add_tris('shell', 'av_armor', np.vstack([SHELL[-1], top[None]]),
         [((i + 1) % (NTH + 1), i, NTH + 1) if True else None for i in range(NTH)])

# ---------------------------------------------------------------- the opening: eyes and mouth, one T (front view, x y)
EX = 0.049 if BODY == 'm' else 0.051
sc = EX / 0.049
HALF = np.array([   # the right half, from the nasal guard's tip round the eye and down the cheek guard's inner edge
    (0.000, -0.032), (0.0055, -0.031), (0.0085, -0.028), (0.0098, -0.018), (0.0105, -0.006), (0.0125, 0.007),
    (0.019, 0.014), (0.028, 0.018), (0.039, 0.0175), (0.050, 0.013), (0.059, 0.0065), (0.0665, 0.0005),
    (0.059, -0.007), (0.049, -0.0125), (0.038, -0.0160), (0.029, -0.0190), (0.0235, -0.026), (0.0200, -0.040),
    (0.0180, -0.058), (0.0175, -0.076), (0.0190, -0.092), (0.0225, -0.106), (0.030, -0.135)])
HALF[:, 0] *= sc


def resample(P, step):
    seg = np.linalg.norm(np.diff(P, axis=0), axis=1)
    s = np.concatenate([[0], np.cumsum(seg)])
    # Catmull-Rom through the points, then even spacing
    Q = []
    Pp = np.vstack([P[0] * 2 - P[1], P, P[-1] * 2 - P[-2]])
    for i in range(len(P) - 1):
        p0, p1, p2, p3 = Pp[i], Pp[i + 1], Pp[i + 2], Pp[i + 3]
        for t in np.linspace(0, 1, 12, endpoint=False):
            Q.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (-p0 + 3 * p1 - 3 * p2 + p3) * t ** 3))
    Q.append(P[-1])
    Q = np.array(Q)
    seg = np.linalg.norm(np.diff(Q, axis=0), axis=1)
    s = np.concatenate([[0], np.cumsum(seg)])
    n = max(2, int(round(s[-1] / step)) + 1)
    t = np.linspace(0, s[-1], n)
    return np.stack([np.interp(t, s, Q[:, 0]), np.interp(t, s, Q[:, 1])], -1)


HALF_S = resample(HALF, 0.0045)
OPEN = np.vstack([HALF_S[::-1] * np.array([-1, 1]), HALF_S[1:]])   # left bottom .. nasal tip .. right bottom
# the cutter: the opening as a prism along Z through the front of the shell (closed below the helmet)
poly = np.vstack([OPEN, [[OPEN[-1, 0], -0.20], [OPEN[0, 0], -0.20]]])
ZF, ZB = -0.25, ZC - 0.01


def prism(poly, z0, z1):
    n = len(poly)
    V = [(x, y, z0) for x, y in poly] + [(x, y, z1) for x, y in poly]
    F = [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    return V, F


# ---------------------------------------------------------------- projecting front-view curves onto the shell
shell_bvh = None


def build_shell_bvh():
    global shell_bvh
    d = PARTS['shell']
    V = [tuple(v) for v in d['V']]
    F = [f for f in d['F']]
    shell_bvh = BVHTree.FromPolygons(V, F)


def onto(xy, bump=0.0):
    """Front-view points (x, y) onto the shell's front, pushed out along its normal."""
    out = []
    for x, y in xy:
        loc, nrm, idx, dist = shell_bvh.ray_cast(Vector((x, y, -0.4)), Vector((0, 0, 1)), 1.0)
        if loc is None:
            out.append((np.nan,) * 6)
            continue
        n = np.array(nrm)
        if n[2] > 0:
            n = -n
        out.append(tuple(np.array(loc) + n * bump) + tuple(n))
    a = np.array(out)
    return a[:, :3], a[:, 3:]


build_shell_bvh()


def ribbon_xy(curve, width, bump, mat, part, inset=0.0, side=1):
    """A band following a front-view curve on the shell: from `inset` to `inset + width` off it (side +1: to the
    curve's left as it runs)."""
    t = np.gradient(curve, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    nrm2 = np.stack([-t[:, 1], t[:, 0]], -1) * side
    a, _ = onto(curve + nrm2 * inset, bump)
    b, _ = onto(curve + nrm2 * (inset + width), bump)
    ok = ~(np.isnan(a).any(1) | np.isnan(b).any(1))
    a, b = a[ok], b[ok]
    add_grid(part, mat, np.stack([a, b]), want=lambda c: c - C)
    # its outer edge, down to the shell (a little proud)
    b0, _ = onto((curve + nrm2 * (inset + width))[ok], -0.0005)
    a0, _ = onto((curve + nrm2 * inset)[ok], -0.0005)
    add_grid(part, mat, np.stack([b, b0]), want=lambda c: c - C)
    if inset > 0:
        add_grid(part, mat, np.stack([a0, a]), want=lambda c: c - C)


# the gilt round the opening (on the shell, outside it), and an engraved line inside that
OPEN_IN = OPEN[2:-2]
ribbon_xy(OPEN_IN, 0.0032, 0.0009, GOLD, 'trim', inset=-0.0004, side=-1)
RH_S = HALF_S[HALF_S[:, 0] > 0.0135 * sc][:-2]        # (the engraved line: round each eye and down each cheek guard,
ribbon_xy(RH_S, 0.0011, 0.0007, GOLD, 'trim', inset=0.0062, side=1)            #  not round the narrow nasal guard)
ribbon_xy((RH_S * np.array([-1, 1]))[::-1], 0.0011, 0.0007, GOLD, 'trim', inset=0.0062, side=1)

# the gilt along the lower edge, and its engraved line
TB = np.linspace(-math.pi, math.pi, 89)
pb = ph_at_y(TB, y_low(TB))
dph = 0.0035 / surf_r(TB, pb)
e0, _ = surf(TB, pb - 0.0006 / 0.1, 0.0009)
e1, _ = surf(TB, pb + dph, 0.0009)
e1b, _ = surf(TB, pb + dph, -0.0005)
e0i, _ = surf(TB, pb - 0.0006 / 0.1, -0.0026)
mask_band = np.full((1, len(TB) - 1), GOLD, dtype=object)
xs_b = surf(TB, pb)[0]
for k in range(len(TB) - 1):
    if abs(xs_b[k, 0]) < 0.040 * sc and abs(xs_b[k + 1, 0]) < 0.040 * sc and xs_b[k, 2] < 0:
        mask_band[0, k] = None                          # (the mouth's slot: no band across it)
add_grid('trim', mask_band, np.stack([e0, e1]))
add_grid('trim', mask_band, np.stack([e1, e1b]))
l0, _ = surf(TB, pb + dph * 2.6, 0.0007)
l1, _ = surf(TB, pb + dph * 2.95, 0.0007)
add_grid('trim', mask_band, np.stack([l0, l1]))

# the bowl's line: from each eye's outer corner, back and up over the ear, round the back of the head
def y_line(th):
    a = np.abs(wrap(th))
    return np.interp(a, [math.radians(36), math.radians(70), math.radians(100), math.pi],
                     [0.005, 0.030, 0.046, 0.040])


for sd in (1, -1):
    TL = sd * np.linspace(math.radians(37), math.pi, 46)
    pl = ph_at_y(TL, y_line(TL))
    dphl = 0.0030 / surf_r(TL, pl)
    l0, _ = surf(TL, pl, 0.0008)
    l1, _ = surf(TL, pl + dphl, 0.0008)
    l0b, _ = surf(TL, pl, -0.0004)
    l1b, _ = surf(TL, pl + dphl, -0.0004)
    add_grid('trim', GOLD, np.stack([l0b, l0, l1, l1b]))

# ---------------------------------------------------------------- the spine path: brow, crown, back, past the nape
FRONT_PH, BACK_PH = math.radians(34), math.radians(-30)
sp = np.linspace(0, 1, 400)
ang = (math.pi / 2 - FRONT_PH) + (math.pi / 2 - BACK_PH)
# along the sagittal plane: from the front (th 0) at FRONT_PH up over the top and down the back (th pi)
psi = sp * ang                                         # 0 at the front point
th_s = np.where(psi < math.pi / 2 - FRONT_PH, 0.0, math.pi)
ph_s = np.where(psi < math.pi / 2 - FRONT_PH, FRONT_PH + psi, math.pi / 2 - (psi - (math.pi / 2 - FRONT_PH)))
PATH, PN = surf(th_s, np.minimum(ph_s, math.radians(89.0)))
# smooth through the pole
PATH[:, 0] = 0
PN[:, 0] = 0
PN /= np.linalg.norm(PN, axis=1, keepdims=True)
seg = np.linalg.norm(np.diff(PATH, axis=0), axis=1)
SARC = np.concatenate([[0], np.cumsum(seg)])
L_ON = SARC[-1]
print('  spine on the shell: %.3f m' % L_ON)


def path_at(s):
    """Point, normal and tangent at arc length s along the spine (past its end: hanging down and back)."""
    s = np.atleast_1d(np.asarray(s, float))
    p = np.stack([np.interp(s, SARC, PATH[:, k]) for k in range(3)], -1)
    n = np.stack([np.interp(s, SARC, PN[:, k]) for k in range(3)], -1)
    t = np.stack([np.interp(s + 1e-3, SARC, PATH[:, k]) for k in range(3)], -1) - np.stack([np.interp(s - 1e-3, SARC, PATH[:, k]) for k in range(3)], -1)
    over = s > L_ON
    if over.any():   # the hanging part: on from the end, bending down
        pe, ne = PATH[-1], PN[-1]
        te = PATH[-1] - PATH[-2]
        te /= np.linalg.norm(te)
        x = s[over] - L_ON
        down = np.array([0, -1.0, 0])
        bend = np.clip(x / 0.05, 0, 1)
        tt = te[None] * (1 - bend[:, None]) + down[None] * bend[:, None] * 0.9 + ne[None] * 0.25 * bend[:, None]
        tt /= np.linalg.norm(tt, axis=1, keepdims=True)
        # integrate
        pts = [pe]
        xs = np.linspace(0, x.max(), 60)
        bb = np.clip(xs / 0.05, 0, 1)
        T_ = te[None] * (1 - bb[:, None]) + down[None] * bb[:, None] * 0.9 + ne[None] * 0.25 * bb[:, None]
        T_ /= np.linalg.norm(T_, axis=1, keepdims=True)
        P_ = pe + np.concatenate([[np.zeros(3)], np.cumsum(T_[:-1] * np.diff(xs)[:, None], 0)])
        p[over] = np.stack([np.interp(x, xs, P_[:, k]) for k in range(3)], -1)
        t[over] = np.stack([np.interp(x, xs, T_[:, k]) for k in range(3)], -1)
        nn = np.cross(np.array([1.0, 0, 0])[None], t[over])
        nn *= np.sign((nn * ne).sum(1, keepdims=True) + 1e-9)
        n[over] = nn
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    n = n - t * (n * t).sum(1, keepdims=True)
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    return p, n, t


# ---------------------------------------------------------------- the vertebrae (gilt bone)
def vertebra(p, n, t, size, part='spine'):
    """One vertebra at p: its body a short drum along t sitting on the surface, a spinous process up (n, leaning
    back) and two transverse processes out to the sides, each a tapered block."""
    x = np.cross(n, t)
    x /= np.linalg.norm(x)
    V, F = [], []

    def block(c0, c1, w0, w1, h0, h1, ax_w, ax_h):
        """A tapered box from c0 to c1: half-widths w along ax_w, half-heights h along ax_h."""
        base = len(V)
        for c, w, h in ((c0, w0, h0), (c1, w1, h1)):
            for sw, sh in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                V.append(c + ax_w * w * sw + ax_h * h * sh)
        q = [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]
        for f in q:
            F.append(tuple(base + i for i in f))

    def drum(c, r, half, sides=8):
        base = len(V)
        for e in (-1, 1):
            for k in range(sides):
                a = 2 * math.pi * k / sides
                rr = r * (0.82 if e != 0 else 1)
                V.append(c + t * half * e + (x * math.cos(a) + n * math.sin(a)) * r)
        for k in range(sides):
            k2 = (k + 1) % sides
            F.append((base + k, base + k2, base + sides + k2, base + sides + k))
        F.append(tuple(base + k for k in range(sides))[::-1])
        F.append(tuple(base + sides + k for k in range(sides)))
        # a waist round the middle: a second, slimmer ring (the bone's pinched body)
    s = size
    c = p + n * (0.0050 * s)
    drum(c, 0.0050 * s, 0.0047 * s, sides=7)                       # the body: a thick drum, end to end with the next
    block(c + n * 0.0030 * s, c + n * 0.0105 * s - t * 0.0030 * s,   # the spinous process: short, thick, leaning back
          0.0021 * s, 0.0014 * s, 0.0040 * s, 0.0024 * s, x, t)
    for sd in (1, -1):   # the transverse processes: out to the sides and down, knobbed
        a0 = c + n * 0.0016 * s + x * sd * 0.0040 * s
        a1 = c + x * sd * 0.0098 * s - n * 0.0006 * s
        block(a0, a1, 0.0030 * s, 0.0019 * s, 0.0021 * s, 0.0015 * s, t, n)
    tri = []
    for f in F:
        if len(f) == 4:
            tri += [(f[0], f[1], f[2]), (f[0], f[2], f[3])]
        else:
            tri += [(f[0], f[i], f[i + 1]) for i in range(1, len(f) - 1)]
    # wind each triangle away from the vertebra's centre
    Vn = np.array(V)
    out = []
    for a, b, cc in tri:
        nn = np.cross(Vn[b] - Vn[a], Vn[cc] - Vn[a])
        if np.dot(nn, Vn[[a, b, cc]].mean(0) - c) < 0:
            out.append((a, cc, b))
        else:
            out.append((a, b, cc))
    add_tris(part, GOLD, Vn, out)


# the crest box: over the spine from the brow to the back of the crown
S0, S1 = 0.000, 0.215 if BODY == 'm' else 0.212
HANG = 0.050
STEP = 0.0205
svs = np.arange(0.004, L_ON + HANG, STEP)
for s_ in svs:
    p, n, t = path_at(s_)
    size = 1.75 if s_ <= L_ON else 1.75 * (1.0 - 0.40 * (s_ - L_ON) / HANG)
    if s_ <= L_ON:
        size *= 1.0 - 0.22 * smooth(S1, L_ON, s_)        # smaller down the back of the neck
    vertebra(p[0], n[0], t[0], size)
print('  %d vertebrae' % len(svs))

# ---------------------------------------------------------------- the crest box and the brush
cs = np.linspace(S0 + 0.006, S1, 24)
P_, N_, T_ = path_at(cs)
X_ = np.cross(N_, T_)
X_ /= np.linalg.norm(X_, axis=1, keepdims=True)
H0, H1, HW = 0.0265, 0.0435, 0.0090
rise = smooth(0.0, 0.03, cs - S0) * smooth(0.0, 0.03, S1 - cs)
h0 = H0 * (0.85 + 0.15 * rise)
box = {}
for sd in (1, -1):
    box[sd] = [P_ + N_ * h0[:, None] + X_ * sd * HW, P_ + N_ * H1 + X_ * sd * HW]
lo_l, hi_l = box[1]
lo_r, hi_r = box[-1]
# its sides: armour, gilt along the top and bottom, a glowing line along the middle
v_s = np.array([0.0, 0.12, 0.22, 0.47, 0.57, 0.84, 1.0])
mat_s = [GOLD, 'av_armor', 'av_armor', 'av_glow', 'av_armor', GOLD]
for sd in (1, -1):
    lo_, hi_ = box[sd]
    rows = [lo_ + (hi_ - lo_) * v for v in v_s]
    for k, v in enumerate(v_s):
        if mat_s[min(k, len(mat_s) - 1)] in ('av_glow',) or k in (1, 5):
            pass
    rows = np.array(rows)
    bulge = np.zeros(len(v_s))
    bulge[3:5] = 0.0004                                  # (the glowing line a hair proud)
    rows = rows + X_[None] * sd * bulge[:, None, None]
    add_grid('crest', np.array(mat_s, dtype=object)[:, None].repeat(len(cs) - 1, 1), rows, want=X_[0] * sd)
add_grid('crest', GOLD, np.stack([hi_l, hi_r]), want=lambda c: c - C)          # top
add_grid('crest', 'av_armor', np.stack([lo_l, lo_r]), want=lambda c: C - c)         # underside
for e, idx in ((0, 0), (1, -1)):                                                     # its ends
    add_grid('crest', GOLD, np.stack([[lo_l[idx], hi_l[idx]], [lo_r[idx], hi_r[idx]]]), want=-T_[idx] if e == 0 else T_[idx])

# the brush: sheets of horsehair fanned out across the crest, ragged at the tips (each tooth a lock)
rng = np.random.default_rng(7)
NB = 52
bs = np.linspace(S0 + 0.004, S1 + 0.004, NB)
Pb, Nb, Tb = path_at(bs)
Xb = np.cross(Nb, Tb)
Xb /= np.linalg.norm(Xb, axis=1, keepdims=True)
frac = (bs - bs[0]) / (bs[-1] - bs[0])
HB = (0.105 if BODY == 'm' else 0.100) * (0.35 + 0.65 * smooth(0.0, 0.18, frac)) * (0.60 + 0.40 * (1 - smooth(0.50, 1.0, frac)))
SPREADS = np.linspace(-0.30, 0.30, 6)
for k, a in enumerate(SPREADS):
    jag = 1 + 0.22 * np.where((np.arange(NB) + k) % 2 == 0, 1, -1) + rng.uniform(-0.10, 0.10, NB)
    jag *= 1.0 - 0.22 * abs(a) / 0.30                  # the outer sheets shorter: a rounded brush
    lean = (frac - 0.40) * 1.0 + rng.uniform(-0.05, 0.05, NB)   # the front leans forward, the back back
    dirn = Nb + Tb * lean[:, None] + Xb * math.sin(a) * 1.2
    dirn /= np.linalg.norm(dirn, axis=1, keepdims=True)
    root = Pb + Nb * (H1 - 0.004) + Xb * (a / 0.30) * HW * 0.85
    length = HB * jag
    rows_b = []
    for v in (0.0, 0.45, 1.0):
        droop = -np.array([0, 1.0, 0])[None] * (0.016 * v * v) * (abs(a) / 0.30)
        rows_b.append(root + dirn * (length * v)[:, None] + Xb * math.sin(a) * (length * v * v * 0.30)[:, None] + droop)
    add_grid('brush', 'av_cloth', np.array(rows_b), two=True, want=Xb[0] * (1 if a >= 0 else -1))

# the tassel at the spine's end: crossed sheets hanging down
p_end, n_end, t_end = path_at(L_ON + HANG + 0.002)
p_end, n_end, t_end = p_end[0], n_end[0], t_end[0]
x_end = np.cross(n_end, t_end)
NTS = 10
for k in range(4):
    ang_k = math.pi * k / 4
    w_dir = x_end * math.cos(ang_k) + n_end * math.sin(ang_k)
    rows_t = []
    for v in np.linspace(0, 1, 4):
        cen = p_end + t_end * 0.060 * v + n_end * 0.010 * v * v
        width = 0.0045 + 0.010 * math.sin(math.pi * min(v, 0.85) / 1.7)
        ww = np.linspace(-1, 1, NTS)
        jag = 1 + 0.12 * (np.arange(NTS) % 2) if v == 1 else 1
        rows_t.append(cen[None] + w_dir[None] * (ww * width)[:, None] + t_end[None] * (0.008 * v * (np.arange(NTS) % 2))[:, None])
    add_grid('brush', 'av_cloth', np.array(rows_t), two=True, want=np.cross(w_dir, t_end))
# a gilt cap where the tassel is bound
vertebra(p_end - t_end * 0.002, n_end, t_end, 0.75)

# ---------------------------------------------------------------- materials, objects, the cut, the check
PREVIEW = {'av_armor': (0.045, 0.047, 0.052), 'av_trim': (0.85, 0.66, 0.30), 'av_secondary': (0.85, 0.62, 0.20), 'av_cloth': (0.03, 0.03, 0.035),
           'av_glow': (1.0, 0.45, 0.10)}
CHANNEL = {'av_cloth': 'primary', 'av_glow': 'glow', 'av_trim': 'trim', 'av_secondary': 'secondary'}
MATS = {}


def mat(name, two):
    key = (name, two)
    if key not in MATS:
        m = bpy.data.materials.new(name if not two else name + '.2s')
        c = PREVIEW[name]
        m.diffuse_color = c + (1,)
        m.use_backface_culling = not two
        m.use_nodes = True
        bs_ = m.node_tree.nodes['Principled BSDF']
        bs_.inputs['Base Color'].default_value = c + (1,)
        bs_.inputs['Roughness'].default_value = {'av_trim': 0.3, 'av_secondary': 0.3, 'av_armor': 0.4, 'av_cloth': 0.9}.get(name, 0.7)
        bs_.inputs['Metallic'].default_value = 0.85 if name in ('av_trim', 'av_armor', 'av_secondary') else 0.0
        if name == 'av_glow':
            bs_.inputs['Emission Color'].default_value = c + (1,)
            bs_.inputs['Emission Strength'].default_value = 2.0
        m['projectArena'] = {'palette': name, 'channel': CHANNEL.get(name, 'none'), 'twoSided': two, 'cloth': False}
        MATS[key] = m
    return MATS[key]


for o in heads:
    bpy.data.objects.remove(o)
objs = {}
for name, d in PARTS.items():
    me = bpy.data.meshes.new('hoplite_helm_' + name)
    me.from_pydata([tuple(B(np.array(v))) for v in d['V']], [], d['F'])
    keys = sorted(set(d['M']))
    for k in keys:
        me.materials.append(mat(*k))
    for poly, mk in zip(me.polygons, d['M']):
        poly.material_index = keys.index(mk)
        poly.use_smooth = True
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new('hoplite_helm_' + name, me)
    bpy.context.scene.collection.objects.link(ob)
    objs[name] = ob

# the shell: a thickness, then the opening cut through its front (the cut's walls in gilt: the opening's lip)
sh = objs['shell']
mod = sh.modifiers.new('thick', 'SOLIDIFY')
mod.thickness = 0.0022
mod.offset = -1
mod.use_rim = True
mod.use_even_offset = True
sh.vertex_groups.new(name='inner')
mod.shell_vertex_group = 'inner'
bpy.context.view_layer.objects.active = sh
bpy.ops.object.modifier_apply(modifier='thick')
cv, cf = prism(OPEN_IN if False else np.vstack([OPEN, [[OPEN[-1, 0], -0.20], [OPEN[0, 0], -0.20]]]), ZF, ZB)
cme = bpy.data.meshes.new('cutter')
cme.from_pydata([tuple(B(np.array(v))) for v in cv], [], cf)
cme.materials.append(mat(GOLD, False))
cob = bpy.data.objects.new('cutter', cme)
bpy.context.scene.collection.objects.link(cob)
bm = bmesh.new()
bm.from_mesh(cme)
bmesh.ops.triangulate(bm, faces=bm.faces[:])
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
bm.to_mesh(cme)
bm.free()
bo = sh.modifiers.new('cut', 'BOOLEAN')
bo.operation = 'DIFFERENCE'
bo.solver = 'EXACT'
bo.object = cob
bo.material_mode = 'TRANSFER'
bpy.ops.object.modifier_apply(modifier='cut')
bpy.data.objects.remove(cob)
# the inner layer goes (the shell is two-sided): only the opening's lip keeps the thickness
bm = bmesh.new()
bm.from_mesh(sh.data)
dl = bm.verts.layers.deform.active
gi = sh.vertex_groups['inner'].index
inner = [f for f in bm.faces if all(dl is not None and v[dl].get(gi, 0.0) > 0.5 for v in f.verts)]
print('  inner faces removed: %d of %d' % (len(inner), len(bm.faces)))
bmesh.ops.delete(bm, geom=inner, context='FACES')
bm.to_mesh(sh.data)
bm.free()
for k, m in enumerate(sh.data.materials):
    if m.name == 'av_armor':
        sh.data.materials[k] = mat('av_armor', True)
total = 0
for name, ob in objs.items():
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bm.to_mesh(ob.data)
    bm.free()
    ob.data.set_sharp_from_angle(angle=math.radians(40 if name != 'shell' else 55))
    total += len(ob.data.polygons)
    print('  %-6s %5d triangles' % (name, len(ob.data.polygons)))
print('  hoplite helm %s: %d triangles' % (BODY, total))

# fit: nothing in the head, how close it comes
hb_bl = BVHTree.FromPolygons([tuple(B(np.array(v))) for v in HP], HT)
dmin, inside, near = 1.0, 0, 0
for ob in objs.values():
    for v in ob.data.vertices:
        loc, nrm, _, dist = hb_bl.find_nearest(v.co)
        if loc is None:
            continue
        if (v.co - loc).dot(nrm) < 0 and dist < 0.03:
            inside += 1
            if inside < 6: print('    inside:', ob.name, tuple(round(x, 3) for x in G(np.array(v.co))), round(dist * 1000, 1))
        if dist < dmin:
            dmin, where = dist, (ob.name, tuple(round(float(x), 3) for x in G(np.array(v.co))))
        near += dist < 0.004
print('  fit: closest to the skin %.1f mm (%s), %d vertices inside the head, %d within 4 mm' % (dmin * 1000, where, inside, near))

bpy.ops.object.select_all(action='DESELECT')
for ob in objs.values():
    ob.select_set(True)
bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', use_selection=True, export_extras=True,
                          export_animations=False, export_yup=True)
if BLEND:
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
print('wrote', OUT)
