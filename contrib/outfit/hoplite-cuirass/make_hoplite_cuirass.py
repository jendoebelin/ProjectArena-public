"""HOPLITE CUIRASS: a suit for Project Arena, made to go with the Hoplite Helm. Run in Blender (or Python with bpy):

blender -b -P make_hoplite_cuirass.py -- BODY(m|f) OUT.glb [OUT.blend]   (Blender 4.1+)

Built on the template pack's body_<body>.glb, in its bind pose, skinned to its 9 bones (every vertex weighted from the
body). From the waist up:
  - a muscle cuirass of blackened bronze (av_armor) over the torso, following the body's own chest and stomach, its
    edges (neck, armholes, hem) rolled in gilt (av_secondary: the player's second colour, GOLD in the HOPLITE look)
  - the bone: a gilt spine of vertebrae down the back, with ribs curving round from it; a glowing line inside the hem
  - shoulder guards over each shoulder, gilt-edged
  - a tunic (av_primary: the main colour, takes patterns) under it, out to short sleeves with a dark hem
  - bare upper arms (av_skin), and bronze bracers on the forearms with gilt bands and a glowing line
  - pteruges: a skirt of leather strips (av_primary_dk) hanging from the hem over the shorts, tipped in gilt
"""
import bpy, bmesh, sys, math, os
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
BODY, OUT = argv[0], argv[1]
CLOAK = '--cloak' in argv
argv = [x for x in argv if x != '--cloak']
BLEND = argv[2] if len(argv) > 2 else None
TPL = os.environ.get('PA_TEMPLATES', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'project-arena-templates')) + '/'
FEM = BODY == 'f'
WAIST = -0.431 if FEM else -0.439      # where a top ends (the template pack's README)
NECK_TOP = 0.079 if FEM else 0.099     # ... and where its neck ends (as the shipped suits)

bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=TPL + 'body_%s.glb' % ('feminine' if FEM else 'masculine'))
ARM = [o for o in bpy.data.objects if o.type == 'ARMATURE'][0]
BODYOB = [o for o in bpy.data.objects if o.type == 'MESH' and o.vertex_groups][0]
for o in list(bpy.data.objects):
    if o.type == 'MESH' and o is not BODYOB:
        bpy.data.objects.remove(o)
for m in list(bpy.data.materials):
    m.name = 'template_' + m.name


def G(b):    # Blender -> glTF / game space (+Y up, the front -Z)
    b = np.asarray(b, float)
    return np.stack([b[..., 0], b[..., 2], -b[..., 1]], -1)


def B(g):    # glTF -> Blender
    g = np.asarray(g, float)
    return np.stack([g[..., 0], -g[..., 2], g[..., 1]], -1)


def smooth(a, b, x):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


bones = {b.name: (G(np.array(ARM.matrix_world @ b.head_local)), G(np.array(ARM.matrix_world @ b.tail_local))) for b in ARM.data.bones}
SHO = bones['upper_arm.R'][0]          # the right shoulder joint
ELB = bones['forearm.R'][0]            # the right elbow
bme = BODYOB.data
BV = G(np.array([tuple(BODYOB.matrix_world @ v.co) for v in bme.vertices]))
_gi = BODYOB.vertex_groups['forearm.R'].index
_fw = np.array([next((g.weight for g in v.groups if g.group == _gi), 0.0) for v in bme.vertices])
_fa = BV[(_fw > 0.8) & (BV[:, 0] > 0)]
_far = np.linalg.norm(_fa - ELB, axis=1)
WRIST = _fa[_far > np.percentile(_far, 96)].mean(0)    # the forearm's far end
print('body %s: shoulder %s elbow %s wrist %s' % (BODY, SHO.round(3), ELB.round(3), WRIST.round(3)))


def arm_param(p):
    """For points (glTF space): which arm (+1 right, -1 left, 0 neither), and how far along it: 0 the shoulder joint,
    1 the elbow, 2 the wrist (negative: in toward the body)."""
    p = np.atleast_2d(p)
    sx = np.where(p[:, 0] >= 0, 1.0, -1.0)
    q = p * np.stack([sx, np.ones_like(sx), np.ones_like(sx)], -1)
    u1 = ELB - SHO
    t1 = ((q - SHO) @ u1) / (u1 @ u1)
    u2 = WRIST - ELB
    t2 = ((q - ELB) @ u2) / (u2 @ u2)
    t = np.where(t1 < 1, t1, 1 + t2)
    return sx, t


# ---------------------------------------------------------------- the base: the body from the waist to the neck
base = bpy.data.objects.new('base', bme.copy())
bpy.context.scene.collection.objects.link(base)
base.matrix_world = BODYOB.matrix_world.copy()
for vg in BODYOB.vertex_groups:
    base.vertex_groups.new(name=vg.name)
bm = bmesh.new()
bm.from_mesh(base.data)


def cut(bm, co_gl, no_gl, keep_side=None):
    """Bisect along a plane (glTF space); keep_side +1/-1 deletes what is on the other side."""
    co, no = B(co_gl), B(no_gl)
    geom = bm.verts[:] + bm.edges[:] + bm.faces[:]
    bmesh.ops.bisect_plane(bm, geom=geom, dist=1e-6, plane_co=Vector(co), plane_no=Vector(no), clear_outer=keep_side == -1,
                           clear_inner=keep_side == 1)


cut(bm, (0, WAIST, 0), (0, 1, 0), keep_side=1)
cut(bm, (0, NECK_TOP, 0), (0, 1, 0), keep_side=-1)
AX1 = (ELB - SHO) / np.linalg.norm(ELB - SHO)
AX2 = (WRIST - ELB) / np.linalg.norm(WRIST - ELB)
SLEEVE_T, BRACER_T0, BRACER_T1 = 0.46, 1.30, 1.97
for sx in (1, -1):
    m = np.array([sx, 1, 1])
    cut(bm, SHO * m + (ELB - SHO) * m * SLEEVE_T, AX1 * m)
    for t in (BRACER_T0, BRACER_T0 + 0.07, 1.585, 1.615, 1.86, BRACER_T1):
        cut(bm, (ELB + (WRIST - ELB) * (t - 1)) * m, AX2 * m)
bm.to_mesh(base.data)
bm.free()

me = base.data
V = G(np.array([tuple(base.matrix_world @ v.co) for v in me.vertices]))
F = [tuple(p.vertices) for p in me.polygons]
# the body's own UVs (the tunic takes the MAIN COLOR's patterns through them): per face corner, and per vertex
_uvl = me.uv_layers.active.data if me.uv_layers.active else None
FUV = [[tuple(_uvl[li].uv) if _uvl else (0.0, 0.0) for li in p.loop_indices] for p in me.polygons]
VUV = np.zeros((len(me.vertices), 2))
_cnt = np.zeros(len(me.vertices))
for p_, uvs in zip(me.polygons, FUV):
    for vi, uv in zip(p_.vertices, uvs):
        VUV[vi] += uv
        _cnt[vi] += 1
VUV /= np.maximum(_cnt, 1)[:, None]
print('  base: %d vertices, %d faces' % (len(V), len(F)))
# smoothed vertex normals (glTF space)
VN = np.zeros_like(V)
for f in F:
    pts = V[list(f)]
    n = np.cross(pts[1] - pts[0], pts[2] - pts[0])
    for i in f:
        VN[i] += n
VN /= np.linalg.norm(VN, axis=1, keepdims=True) + 1e-12
adj = [set() for _ in range(len(V))]
for f in F:
    for k in range(len(f)):
        adj[f[k]].add(f[(k + 1) % len(f)])
        adj[f[k]].add(f[k - 1])
for it in range(3):
    VN = np.array([VN[i] + sum(VN[j] for j in adj[i]) * 0.5 for i in range(len(V))])
    VN /= np.linalg.norm(VN, axis=1, keepdims=True) + 1e-12

# the cuirass's neck: an ellipse round it (centre z 0.004), lower in front
NRX, NRZ = (0.083, 0.072) if not FEM else (0.074, 0.064)


def neck_lo(th):   # th 0 the front
    return (-0.034 + 0.034 * (1 - np.cos(th)) / 2) if not FEM else (-0.040 + 0.036 * (1 - np.cos(th)) / 2)


# ---------------------------------------------------------------- regions: skin, tunic, bracer
FC = np.array([V[list(f)].mean(0) for f in F])
sxf, tf = arm_param(FC)
def arm_dist(p):   # distance from the arm's bones (shoulder-elbow-wrist), either side
    p = np.atleast_2d(p) * np.array([1, 1, 1])
    q = p.copy()
    q[:, 0] = np.abs(q[:, 0])
    best = np.full(len(q), 1e9)
    for a, b in ((SHO, ELB), (ELB, WRIST)):
        ab = b - a
        t = np.clip(((q - a) @ ab) / (ab @ ab), 0, 1)
        best = np.minimum(best, np.linalg.norm(q - (a + t[:, None] * ab), axis=1))
    return best


onarm = (tf > 0.05) & (np.abs(FC[:, 0]) > np.abs(SHO[0]) - 0.02) & (arm_dist(FC) < 0.105)
REG = np.full(len(F), 'tunic', dtype=object)
th_f = np.arctan2(FC[:, 0], -(FC[:, 2] - 0.004))
CONE_R, CONE_H = 2.6, 0.10   # the collar's cut: a cone round the neck, from its ellipse up and out over the shoulders


def above_collar(p, th, margin):
    rho = np.sqrt((p[:, 0] / NRX) ** 2 + ((p[:, 2] - 0.004) / NRZ) ** 2)
    return p[:, 1] > neck_lo(th) + CONE_H * (rho - 1) / (CONE_R - 1) + margin


REG[above_collar(FC, th_f, -0.014) & ~onarm] = 'skin'   # the neck and what the collar leaves bare (its edge under it)
REG[onarm & (tf > SLEEVE_T)] = 'skin'
REG[onarm & (tf > BRACER_T0)] = 'bracer_band'
REG[onarm & (tf > BRACER_T0 + 0.07)] = 'bracer'
REG[onarm & (tf > 1.585) & (tf < 1.615)] = 'bracer_glow'
REG[onarm & (tf > 1.86)] = 'bracer_band'
REG[onarm & (tf > BRACER_T1)] = 'cuff'                       # (under the gauntlet)
OFFSET = {'skin': 0.0, 'tunic': 0.0035, 'bracer': 0.0075, 'bracer_band': 0.0095, 'cuff': 0.0075, 'bracer_glow': 0.0085}
MATR = {'skin': 'av_skin', 'tunic': 'av_primary', 'bracer': 'av_armor', 'bracer_band': 'av_secondary', 'cuff': 'av_armor', 'bracer_glow': 'av_glow'}
WALL = {('skin', 'tunic'): 'av_primary_dk', ('skin', 'bracer_band'): 'av_secondary', ('bracer', 'bracer_band'): 'av_secondary',
        ('bracer_band', 'cuff'): 'av_secondary', ('bracer', 'bracer_glow'): 'av_glow'}
# the glowing line round the middle of each bracer: one ring of its faces
PARTS = {}


def part(name):
    return PARTS.setdefault(name, {'V': [], 'F': [], 'M': []})


def add_face(name, pts, mat, two=False):
    d = part(name)
    base_i = len(d['V'])
    d['V'] += [tuple(p) for p in pts]
    d['F'].append(tuple(range(base_i, base_i + len(pts))))
    d['M'].append((mat, two))


copies = {}
d = part('base')


def vcopy(i, r):
    key = (i, r)
    if key not in copies:
        copies[key] = len(d['V'])
        d['V'].append(tuple(V[i] + VN[i] * OFFSET[r]))
    return copies[key]


d['UV'] = []
for fi, f in enumerate(F):
    r = REG[fi]
    d['F'].append(tuple(vcopy(i, r) for i in f))
    d['M'].append((MATR[r], False))
    d['UV'].append(FUV[fi])
# walls where two regions meet at different heights
edge_faces = {}
for fi, f in enumerate(F):
    for k in range(len(f)):
        e = tuple(sorted((f[k], f[(k + 1) % len(f)])))
        edge_faces.setdefault(e, []).append(fi)
for e, fs in edge_faces.items():
    if len(fs) != 2:
        continue
    r1, r2 = REG[fs[0]], REG[fs[1]]
    if r1 == r2 or OFFSET[r1] == OFFSET[r2]:
        continue
    lo_r, hi_r = (r1, r2) if OFFSET[r1] < OFFSET[r2] else (r2, r1)
    mat_w = WALL.get(tuple(sorted((lo_r, hi_r))), MATR[hi_r])
    a, b = e
    quad = [vcopy(a, lo_r), vcopy(b, lo_r), vcopy(b, hi_r), vcopy(a, hi_r)]
    P4 = np.array([d['V'][q] for q in quad])
    n = np.cross(P4[2] - P4[0], P4[3] - P4[1])
    out = (VN[a] + VN[b])
    mid_lo = (V[a] + V[b]) / 2
    # face it toward the lower region (away from the higher one's interior)
    fc_hi = FC[fs[0] if REG[fs[0]] == hi_r else fs[1]]
    want = mid_lo - fc_hi
    uvq = [VUV[a], VUV[b], VUV[b], VUV[a]]
    if np.dot(n, want) < 0:
        quad = quad[::-1]
        uvq = uvq[::-1]
    d['F'].append(tuple(quad))
    d['M'].append((mat_w, False))
    d['UV'].append([tuple(u) for u in uvq])
print('  base parts: %d faces' % len(d['F']))

# ---------------------------------------------------------------- the cuirass: the torso's surface lifted, cut clean
CUI_OFF = 0.0135
neck_up = above_collar(FC, th_f, 0.035)
tor = [fi for fi in range(len(F)) if (not onarm[fi] or tf[fi] < 0.25) and not neck_up[fi]]   # (not the neck itself)
used = sorted(set(i for fi in tor for i in F[fi]))
remap = {i: k for k, i in enumerate(used)}
CV = V[used] + VN[used] * CUI_OFF
# a muscle cuirass: the chest and stomach worked up in the bronze (the body's own shapes, a little stronger), the
# line down the middle pressed in
Q = V[used]
qx, qy, front_w = np.abs(Q[:, 0]), Q[:, 1], smooth(0.0, -0.06, Q[:, 2]) * (1 - smooth(0.15, 0.19, np.abs(Q[:, 0])))
Y_PEC, Y_ABS = (-0.135, (-0.225, -0.285, -0.345)) if not FEM else (-0.150, (-0.255, -0.305, -0.355))
pec = np.exp(-((qx - 0.075) / 0.058) ** 2 - ((qy - Y_PEC) / 0.048) ** 2) if not FEM else 0 * qx
abs_ = sum(np.exp(-((qx - 0.033) / 0.022) ** 2 - ((qy - y) / 0.021) ** 2) for y in Y_ABS)
groove = np.exp(-(Q[:, 0] / 0.009) ** 2) * smooth(-0.40, -0.37, qy) * (1 - smooth(-0.17, -0.12, qy))
CV += VN[used] * ((0.0055 * pec + 0.0035 * abs_ - 0.0030 * groove) * front_w)[:, None]
# smooth the lifted surface a little (bronze over the body: the muscles, not every dip)
cadj = [[remap[j] for j in adj[i] if j in remap] for i in used]
for it in range(0):   # (Taubin: smooth without shrinking)
    for lam in (0.5, -0.53):
        CV = np.array([CV[k] + lam * (np.mean(CV[cadj[k]], 0) - CV[k]) if cadj[k] else CV[k] for k in range(len(CV))])
part('cuirass')['V'] = [tuple(p) for p in CV]
part('cuirass')['F'] = [tuple(remap[i] for i in F[fi]) for fi in tor]
part('cuirass')['M'] = [('av_armor', True)] * len(tor)

# ---------------------------------------------------------------- the shoulder guards: two plates over each shoulder
PS = SHO + np.array([0.018, 0.040 if not FEM else 0.034, 0.0])     # the top of the shoulder
for sx in (1, -1):
    m3 = np.array([sx, 1, 1])
    for k, (off, rad) in enumerate(((0.020, 0.088 if not FEM else 0.076), (0.027, 0.064 if not FEM else 0.055))):
        near = [fi for fi in range(len(F)) if np.linalg.norm(FC[fi] - PS * m3) < rad + 0.03]
        used_s = sorted(set(i for fi in near for i in F[fi]))
        rm = {i: j for j, i in enumerate(used_s)}
        SV = V[used_s] + VN[used_s] * off
        sadj = [[rm[j] for j in adj[i] if j in rm] for i in used_s]
        for it in range(6):
            for lam in (0.6, -0.63):
                SV = np.array([SV[j] + lam * (np.mean(SV[sadj[j]], 0) - SV[j]) if sadj[j] else SV[j] for j in range(len(SV))])
        nm = 'pauldron_%d_%d' % (sx, k)
        part(nm)['V'] = [tuple(p) for p in SV]
        part(nm)['F'] = [tuple(rm[i] for i in F[fi]) for fi in near]
        part(nm)['M'] = [('av_armor', True)] * len(near)

# ---------------------------------------------------------------- materials, objects, weights, export
PREVIEW = {'av_armor': (0.045, 0.047, 0.052), 'av_secondary': (0.85, 0.62, 0.20), 'av_secondary_dk': (0.36, 0.26, 0.08), 'av_leather': (0.11, 0.065, 0.035),
           'av_dark': (0.035, 0.037, 0.042), 'av_cloth': (0.55, 0.06, 0.06), 'av_primary': (0.55, 0.06, 0.06),
           'av_primary_dk': (0.25, 0.03, 0.03), 'av_skin': (0.80, 0.58, 0.45), 'av_glow': (1.0, 0.45, 0.10)}
CHANNEL = {'av_primary': 'primary', 'av_primary_dk': 'primary', 'av_secondary': 'secondary', 'av_secondary_dk': 'secondary',
           'av_cloth': 'primary', 'av_glow': 'glow', 'av_skin': 'skin'}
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
        bs_.inputs['Roughness'].default_value = {'av_secondary': 0.3, 'av_armor': 0.4}.get(name, 0.7)
        bs_.inputs['Metallic'].default_value = 0.85 if name in ('av_armor', 'av_secondary') else 0.0
        if name == 'av_glow':
            bs_.inputs['Emission Color'].default_value = c + (1,)
            bs_.inputs['Emission Strength'].default_value = 2.0
        m['projectArena'] = {'palette': name, 'channel': CHANNEL.get(name, 'none'), 'twoSided': two, 'cloth': name == 'av_cloth'}
        MATS[key] = m
    return MATS[key]


objs = {}


def make_object(name, d):
    me = bpy.data.meshes.new('hoplite_cuirass_' + name)
    me.from_pydata([tuple(B(np.array(v))) for v in d['V']], [], d['F'])
    keys = sorted(set(d['M']))
    for k in keys:
        me.materials.append(mat(*k))
    for poly, mk in zip(me.polygons, d['M']):
        poly.material_index = keys.index(mk)
        poly.use_smooth = True
    # UV 0: the body's (the tunic's pattern); UV 1: the sway's weight and the room it keeps (render.cpp uSwish: u the
    # weight, v the room; glTF counts v down, so Blender's is 1 - v)
    uv0 = me.uv_layers.new(name='UVMap')
    uv1 = me.uv_layers.new(name='swish')
    SW = d.get('SW')
    for poly in me.polygons:
        uvs = d['UV'][poly.index] if 'UV' in d else None
        for k, li in enumerate(poly.loop_indices):
            uv0.data[li].uv = uvs[k] if uvs is not None else (0.0, 0.0)
            w, room = SW[poly.vertices[k]] if SW is not None else (0.0, 0.0)
            uv1.data[li].uv = (w, 1.0 - room)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-7)
    bmesh.ops.dissolve_degenerate(bm, dist=1e-7, edges=bm.edges[:])
    bm.to_mesh(me)
    bm.free()
    me.validate(clean_customdata=False)
    ob = bpy.data.objects.new('hoplite_cuirass_' + name, me)
    bpy.context.scene.collection.objects.link(ob)
    objs[name] = ob
    return ob


for name, d in list(PARTS.items()):
    if name not in objs:
        make_object(name, d)


def apply_mods(ob):
    bpy.context.view_layer.objects.active = ob
    for md in list(ob.modifiers):
        bpy.ops.object.modifier_apply(modifier=md.name)


def cutter_mesh(name, verts_gl, faces, mat_name='av_secondary'):
    cm = bpy.data.meshes.new(name)
    cm.from_pydata([tuple(B(np.array(v))) for v in verts_gl], [], faces)
    cm.materials.append(mat(mat_name, False))
    co = bpy.data.objects.new(name, cm)
    bpy.context.scene.collection.objects.link(co)
    bm = bmesh.new()
    bm.from_mesh(cm)
    bmesh.ops.triangulate(bm, faces=bm.faces[:])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    bm.to_mesh(cm)
    bm.free()
    return co


def ring_prism(ring_lo, ring_hi):
    n = len(ring_lo)
    Vv = list(ring_lo) + list(ring_hi)
    Ff = [tuple(range(n))[::-1], tuple(range(n, 2 * n))] + [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]
    return Vv, Ff


def ellipsoid(c, r, nu=24, nv=12):
    Vv, Ff = [], []
    for j in range(1, nv):
        ph = math.pi * j / nv - math.pi / 2
        for i in range(nu):
            th = 2 * math.pi * i / nu
            Vv.append(tuple(np.asarray(c) + np.array([math.cos(ph) * math.cos(th), math.sin(ph), math.cos(ph) * math.sin(th)]) * r))
    Vv.append(tuple(np.asarray(c) - np.array([0, r[1], 0])))
    Vv.append(tuple(np.asarray(c) + np.array([0, r[1], 0])))
    bot, top = len(Vv) - 2, len(Vv) - 1
    for j in range(nv - 2):
        for i in range(nu):
            a, b = j * nu + i, j * nu + (i + 1) % nu
            Ff.append((a, b, b + nu, a + nu))
    for i in range(nu):
        Ff.append((bot, (i + 1) % nu, i))
        Ff.append((top, (nv - 2) * nu + i, (nv - 2) * nu + (i + 1) % nu))
    return Vv, Ff


def thicken(ob, t):
    ob.vertex_groups.new(name='inner')
    md = ob.modifiers.new('thick', 'SOLIDIFY')
    md.thickness = t
    md.offset = -1
    md.use_rim = True
    md.use_even_offset = True
    md.shell_vertex_group = 'inner'
    apply_mods(ob)


def boolean(ob, cutter, op):
    n0 = len(ob.data.polygons)
    md = ob.modifiers.new('cut', 'BOOLEAN')
    md.operation = op
    md.solver = 'EXACT'
    md.object = cutter
    md.material_mode = 'TRANSFER'
    md.use_self = True
    md.use_hole_tolerant = True
    apply_mods(ob)
    print('    %s %s %s: %d -> %d faces' % (ob.name, op.lower(), cutter.name, n0, len(ob.data.polygons)))
    bpy.data.objects.remove(cutter)


_dg = bpy.context.evaluated_depsgraph_get()
_bmesh_body = BODYOB.evaluated_get(_dg).to_mesh()
BODY_BVH = BVHTree.FromPolygons([tuple(BODYOB.matrix_world @ v.co) for v in _bmesh_body.vertices], [tuple(p.vertices) for p in _bmesh_body.polygons])


def faces_in(f):
    """A face of a thickened shell is its inner layer if it faces the body."""
    c = f.calc_center_median()
    loc, nrm, _, dist = BODY_BVH.find_nearest(c)
    if loc is None:
        return False
    return f.normal.dot(c - loc) < 0


def rim_contours(ob):
    """The lines where a cut's gilt wall meets the outer face (Blender space): polylines with the outer normal."""
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    dl = bm.verts.layers.deform.active
    gi = ob.vertex_groups['inner'].index
    names = [m.name for m in ob.data.materials]

    def is_inner(f):
        return faces_in(f)
    edges = []
    for e in bm.edges:
        fs = e.link_faces
        if len(fs) != 2:
            continue
        g = [names[f.material_index].startswith('av_secondary') for f in fs]
        if g[0] != g[1]:
            outer = fs[0] if not g[0] else fs[1]
            if not is_inner(outer):
                edges.append((e.verts[0].index, e.verts[1].index, tuple(outer.normal)))
    co = {v.index: np.array(v.co) for v in bm.verts}
    bm.free()
    nb = {}
    for a, b, n in edges:
        nb.setdefault(a, []).append((b, n))
        nb.setdefault(b, []).append((a, n))
    seen = set()
    loops = []
    for a, b, n in edges:
        if (a, b) in seen or (b, a) in seen:
            continue
        chain, nrm = [a, b], [n, n]
        seen.add((a, b))
        for direction in (0, 1):
            while True:
                cur, prev = chain[-1], chain[-2]
                nxt = [(x, nn) for x, nn in nb.get(cur, []) if x != prev and (cur, x) not in seen and (x, cur) not in seen]
                if not nxt:
                    break
                x, nn = nxt[0]
                seen.add((cur, x))
                chain.append(x)
                nrm.append(nn)
                if x == chain[0]:
                    break
            chain.reverse()
            nrm.reverse()
        loops.append((np.array([co[i] for i in chain]), np.array(nrm)))
    return loops


def tube(name, pts, nrms, r=0.0034, step=0.013, mat_name='av_secondary'):
    """A half-round gilt roll along a polyline on a surface (Blender space)."""
    seg = np.linalg.norm(np.diff(pts, axis=0), axis=1)
    s_ = np.concatenate([[0], np.cumsum(seg)])
    if s_[-1] < 0.02:
        return
    closed = np.linalg.norm(pts[0] - pts[-1]) < 1e-6
    n_ = max(3, int(round(s_[-1] / step)) + 1)
    t_ = np.linspace(0, s_[-1], n_)
    P = np.stack([np.interp(t_, s_, pts[:, k]) for k in range(3)], -1)
    N = np.stack([np.interp(t_, s_, nrms[:, k]) for k in range(3)], -1)
    N /= np.linalg.norm(N, axis=1, keepdims=True) + 1e-12
    T = np.gradient(P, axis=0)
    if closed:
        T[0] = T[-1] = P[1] - P[-2]
    T /= np.linalg.norm(T, axis=1, keepdims=True) + 1e-12
    Bn = np.cross(T, N)
    Bn /= np.linalg.norm(Bn, axis=1, keepdims=True) + 1e-12
    rows = []
    for a in np.radians([0, 60, 120, 180]):
        rows.append(P + N * 0.0008 + (Bn * math.cos(a) + N * math.sin(a)) * r)
    d = part(name)
    base_i = len(d['V'])
    R_ = np.array(rows)          # [ring, along]
    d['V'] += [tuple(G(v)) for v in R_.reshape(-1, 3)]
    nr, na = R_.shape[:2]
    for j in range(nr - 1):
        for i in range(na - 1):
            a_, b_, c_, e_ = j * na + i, j * na + i + 1, (j + 1) * na + i + 1, (j + 1) * na + i
            q = (a_, b_, c_, e_)
            nn = np.cross(R_.reshape(-1, 3)[c_] - R_.reshape(-1, 3)[a_], R_.reshape(-1, 3)[e_] - R_.reshape(-1, 3)[b_])
            if np.dot(nn, R_.reshape(-1, 3)[[a_, b_, c_, e_]].mean(0) - P[i]) < 0:
                q = q[::-1]
            d['F'].append(tuple(base_i + x for x in q))
            d['M'].append((mat_name, False))


def drop_inner(ob):
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    dl = bm.verts.layers.deform.active
    gi = ob.vertex_groups['inner'].index
    names = [m.name for m in ob.data.materials]
    inner = [f for f in bm.faces if not names[f.material_index].startswith('av_secondary') and faces_in(f)]
    print('    %s: inner faces dropped %d of %d' % (ob.name, len(inner), len(bm.faces)))
    bmesh.ops.delete(bm, geom=inner, context='FACES')
    bm.to_mesh(ob.data)
    bm.free()
    ob.vertex_groups.remove(ob.vertex_groups['inner'])


# the cuirass: a thickness, then the neck, the armholes and the hem cut clean (their walls: the gilt roll)
cu = objs['cuirass']
thicken(cu, 0.0050)
_bm = bmesh.new(); _bm.from_mesh(cu.data)
print('    cuirass solid: %d faces, %d non-manifold edges, %d boundary' % (len(_bm.faces), sum(not e.is_manifold for e in _bm.edges), sum(e.is_boundary for e in _bm.edges)))
_bm.free()
NR = 40
th_ = np.linspace(0, 2 * math.pi, NR, endpoint=False)
ring_x, ring_z = NRX * np.sin(th_), 0.004 - NRZ * np.cos(th_)       # (round the neck; th 0 the front)
ylo = neck_lo(th_)   # (a scoop in front)
lo = np.stack([ring_x, ylo, ring_z], -1)
hi = np.stack([ring_x * CONE_R, ylo + CONE_H, (ring_z - 0.004) * CONE_R + 0.004], -1)   # (a cone: up and out over the shoulders' slope)
boolean(cu, cutter_mesh('neck', *ring_prism(lo, hi)), 'DIFFERENCE')
for sx in (1, -1):
    c = (SHO + np.array([0.030 if not FEM else 0.026, -0.010, 0.0])) * np.array([sx, 1, 1])
    r = (0.088, 0.098, 0.088) if not FEM else (0.076, 0.088, 0.078)
    boolean(cu, cutter_mesh('arm', *ellipsoid(c, np.array(r))), 'DIFFERENCE')
box = [(-1, -2, -1), (1, -2, -1), (1, -2, 1), (-1, -2, 1), (-1, WAIST + 0.006, -1), (1, WAIST + 0.006, -1), (1, WAIST + 0.006, 1), (-1, WAIST + 0.006, 1)]
boolean(cu, cutter_mesh('hem', box, [(0, 1, 2, 3)[::-1], (4, 5, 6, 7), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]), 'DIFFERENCE')
RIMS = [('rims', l) for l in rim_contours(cu)]
drop_inner(cu)


def keep_big(ob, frac=0.05):
    """Only the large connected pieces (a self-crossing pocket in the armpit makes small ones)."""
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    seen, comps = set(), []
    for f in bm.faces:
        if f.index in seen:
            continue
        stack, comp = [f], []
        seen.add(f.index)
        while stack:
            g = stack.pop()
            comp.append(g)
            for e in g.edges:
                for h in e.link_faces:
                    if h.index not in seen:
                        seen.add(h.index)
                        stack.append(h)
        comps.append(comp)
    big = max(len(c) for c in comps)
    gone = [f for c in comps if len(c) < frac * big for f in c]
    bmesh.ops.delete(bm, geom=gone, context='FACES')
    bm.to_mesh(ob.data)
    bm.free()
    print('    %s: %d pieces, %d faces in small ones dropped' % (ob.name, len(comps), len(gone)))


def decimate(ob, target):
    ob.data.calc_loop_triangles()
    n = len(ob.data.loop_triangles)
    if n > target:
        md = ob.modifiers.new('dec', 'DECIMATE')
        md.ratio = target / n
        md.use_collapse_triangulate = True
        apply_mods(ob)
    ob.data.calc_loop_triangles()
    print('    %s: %d -> %d triangles' % (ob.name, n, len(ob.data.loop_triangles)))


keep_big(cu)
decimate(cu, 900)
# the shoulder guards: each a dome of the lifted shoulder, cut round by a sphere (its wall the gilt edge)
for sx in (1, -1):
    for k, rad in enumerate(((0.088 if not FEM else 0.076), (0.064 if not FEM else 0.055))):
        ob = objs['pauldron_%d_%d' % (sx, k)]
        thicken(ob, 0.0035)
        c = (PS + np.array([0.020, 0.012 - 0.018 * k, 0.0])) * np.array([sx, 1, 1])
        boolean(ob, cutter_mesh('cap', *ellipsoid(c, np.array([rad, rad * 0.95, rad]), 28, 14)), 'INTERSECT')
        RIMS += [('rims', l) for l in rim_contours(ob)]
        drop_inner(ob)
        decimate(ob, 160 if k == 0 else 90)
# ---------------------------------------------------------------- on the cuirass: gilt lines, the spine, the ribs
_m = cu.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
CU_BVH = BVHTree.FromPolygons([tuple(cu.matrix_world @ v.co) for v in _m.vertices], [tuple(p.vertices) for p in _m.polygons])


def hit_gl(o_gl, d_gl, far=1.0):
    loc, nrm, _, dist = CU_BVH.ray_cast(Vector(B(np.array(o_gl))), Vector(B(np.array(d_gl))), far)
    if loc is None:
        return None, None
    n = G(np.array(nrm))
    if np.dot(n, np.array(d_gl)) > 0:
        n = -n
    return G(np.array(loc)), n


def onto_xy(xy, side):
    """Front (side -1: rays toward +Z) or back (side +1) view points (x, y) onto the cuirass."""
    P, N = [], []
    for x, y in xy:
        p_, n_ = hit_gl((x, y, 0.5 * side), (0, 0, -side))
        P.append(p_ if p_ is not None else (np.nan,) * 3)
        N.append(n_ if n_ is not None else (np.nan,) * 3)
    return np.array(P, float), np.array(N, float)


def line_on(name, xy, side, width=0.0026, lift=0.0009, mat_name='av_secondary'):
    xy = np.asarray(xy, float)
    t = np.gradient(xy, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    nn = np.stack([-t[:, 1], t[:, 0]], -1)
    a, na = onto_xy(xy + nn * width / 2, side)
    b, nb = onto_xy(xy - nn * width / 2, side)
    ok = ~(np.isnan(a).any(1) | np.isnan(b).any(1))
    d = part(name)
    a, b, na, nb = a[ok] + na[ok] * lift, b[ok] + nb[ok] * lift, na[ok], nb[ok]
    a0, b0 = a - na * lift * 1.6, b - nb * lift * 1.6
    for row0, row1 in ((a, b),):
        for i in range(len(row0) - 1):
            q = [row0[i], row0[i + 1], row1[i + 1], row1[i]]
            nrm_ = np.cross(q[2] - q[0], q[3] - q[1])
            if np.dot(nrm_, (na[i] + nb[i])) < 0:
                q = q[::-1]
            base_i = len(d['V'])
            d['V'] += [tuple(v) for v in q]
            d['F'].append(tuple(range(base_i, base_i + 4)))
            d['M'].append((mat_name, False))


def arc(p0, p1, p2, n=16):   # a quadratic curve through three points
    t = np.linspace(0, 1, n)[:, None]
    p0, p1, p2 = map(np.asarray, (p0, p1, p2))
    c = 2 * p1 - 0.5 * (p0 + p2)
    return (1 - t) ** 2 * p0 + 2 * (1 - t) * t * c + t ** 2 * p2


# the front: the chest's lower line, the line down the middle, the stomach's rows, the ribcage's arch
for sx in (1, -1):
    m2 = np.array([sx, 1])
    if not FEM:
        line_on('lines', arc((0.010, Y_PEC - 0.018), (0.068, Y_PEC - 0.036), (0.128, Y_PEC + 0.002)) * m2, -1)
    line_on('lines', arc((0.008, Y_ABS[0] + 0.052), (0.075, Y_ABS[0] + 0.012), (0.128, Y_ABS[0] - 0.035)) * m2, -1)
    for y in Y_ABS[:2]:
        line_on('lines', arc((0.006, y - 0.030), (0.034, y - 0.027), (0.060, y - 0.022), 8) * m2, -1, width=0.0018)
line_on('lines', [(0.0, -0.085 if not FEM else -0.10), (0.0, -0.20), (0.0, -0.31), (0.0, WAIST + 0.035)], -1, width=0.0022)

# the back: a gilt spine down the middle, and ribs curving round from it


def vertebra(p, n, t, s):
    x = np.cross(n, t)
    x /= np.linalg.norm(x)
    Vv, Ff = [], []

    def block(c0, c1, w0, w1, h0, h1, ax_w, ax_h):
        b0 = len(Vv)
        for c, w, h in ((c0, w0, h0), (c1, w1, h1)):
            for sw, sh in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                Vv.append(c + ax_w * w * sw + ax_h * h * sh)
        for f in [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]:
            Ff.append(tuple(b0 + i for i in f))
    c = p + n * 0.0040 * s
    b0 = len(Vv)
    sides = 6
    for e in (-1, 1):
        for k in range(sides):
            a = 2 * math.pi * k / sides
            Vv.append(c + t * 0.0040 * s * e + (x * math.cos(a) + n * math.sin(a)) * 0.0045 * s)
    for k in range(sides):
        k2 = (k + 1) % sides
        Ff.append((b0 + k, b0 + k2, b0 + sides + k2, b0 + sides + k))
    Ff.append(tuple(b0 + k for k in range(sides))[::-1])
    Ff.append(tuple(b0 + sides + k for k in range(sides)))
    block(c + n * 0.0025 * s, c + n * 0.0085 * s - t * 0.0028 * s, 0.0019 * s, 0.0012 * s, 0.0034 * s, 0.0020 * s, x, t)
    for sd in (1, -1):
        block(c + n * 0.0012 * s + x * sd * 0.0035 * s, c + x * sd * 0.0090 * s - n * 0.0006 * s,
              0.0027 * s, 0.0017 * s, 0.0018 * s, 0.0013 * s, t, n)
    Vn = np.array(Vv)
    d = part('spine')
    base_i = len(d['V'])
    d['V'] += [tuple(v) for v in Vn]
    for f in Ff:
        nrm_ = np.cross(Vn[f[1]] - Vn[f[0]], Vn[f[2]] - Vn[f[0]])
        if np.dot(nrm_, Vn[list(f)].mean(0) - c) < 0:
            f = f[::-1]
        d['F'].append(tuple(base_i + i for i in f))
        d['M'].append(('av_secondary', False))


ys = np.arange(-0.040, WAIST + 0.030, -0.0365)
SP = []
for y in ys:
    p_, n_ = hit_gl((0, y, 0.5), (0, 0, -1))
    if p_ is not None:
        SP.append((p_, n_))
for k, (p_, n_) in enumerate(SP if not CLOAK else []):   # (under a cloak: none, it would hide them)
    nxt = SP[min(k + 1, len(SP) - 1)][0] - SP[max(k - 1, 0)][0]
    t_ = nxt / (np.linalg.norm(nxt) + 1e-9)
    n2 = n_ - t_ * np.dot(n_, t_)
    n2 /= np.linalg.norm(n2)
    vertebra(p_, n2, t_, 1.95 - 0.30 * k / max(1, len(SP) - 1))
print('  %d vertebrae down the back: %s' % (len(SP), ' '.join('%.3f/%.3f' % (p_[1], p_[2]) for p_, n_ in SP)))
RIB_Y = (-0.120, -0.165, -0.210, -0.255) if not FEM else (-0.125, -0.170, -0.215, -0.260)
for sx in ((1, -1) if not CLOAK else ()):
    for k, y in enumerate(RIB_Y):
        line_on('lines', arc((0.016, y), (0.075, y - 0.010 - 0.004 * k), (0.135 - 0.006 * k, y - 0.045 - 0.006 * k), 12) * np.array([sx, 1]),
                1, width=0.0055, lift=0.0016)

# a glowing line round the hem, just above its gilt roll
GL_Y = WAIST + 0.020
ang = np.linspace(0, 2 * math.pi, 65)
rows_g = []
for dy in (-0.0022, 0.0022):
    pts = []
    for a in ang:
        dirn = np.array([math.sin(a), 0, -math.cos(a)])
        p_, n_ = hit_gl(np.array([0, GL_Y + dy, 0.0]) + dirn * 0.4, -dirn)
        pts.append(p_ + n_ * 0.0010 if p_ is not None else (np.nan,) * 3)
    rows_g.append(np.array(pts, float))
d = part('lines')
for i in range(len(ang) - 1):
    q = [rows_g[0][i], rows_g[0][i + 1], rows_g[1][i + 1], rows_g[1][i]]
    if any(np.isnan(v).any() for v in q):
        continue
    out_ = np.array([math.sin(ang[i]), 0, -math.cos(ang[i])])
    if np.dot(np.cross(q[2] - q[0], q[3] - q[1]), out_) < 0:
        q = q[::-1]
    base_i = len(d['V'])
    d['V'] += [tuple(v) for v in q]
    d['F'].append(tuple(range(base_i, base_i + 4)))
    d['M'].append(('av_glow', False))

# ---------------------------------------------------------------- pteruges: leather strips round the hips, gilt tips
BODY_BVH2 = BODY_BVH


def body_hit(o_gl, d_gl):
    loc, nrm, _, dist = BODY_BVH2.ray_cast(Vector(B(np.array(o_gl))), Vector(B(np.array(d_gl))), 1.0)
    return None if loc is None else G(np.array(loc))


# ---------------------------------------------------------------- the sway's table: the body's radius round the hips
# (render.cpp swishRadius, <model>.swish): at each height and angle round the hips' middle, how far out the body (no
# arms) and, with PA_ASSETS, the game's shorts come; each row made convex, so nothing swings into a fold or between the
# legs. The strips and the cloak keep their own room from it (UV 1's v), so at rest the table never moves them
_dg2 = bpy.context.evaluated_depsgraph_get()
_bm2 = BODYOB.evaluated_get(_dg2).to_mesh()
_armg = [BODYOB.vertex_groups[n].index for n in ('upper_arm.L', 'upper_arm.R', 'forearm.L', 'forearm.R', 'clavicle.L', 'clavicle.R')]
_armw = np.array([sum(g.weight for g in v.groups if g.group in _armg) for v in _bm2.vertices])
_tv = [tuple(BODYOB.matrix_world @ v.co) for v in _bm2.vertices]
_tf = [tuple(p.vertices) for p in _bm2.polygons if max(_armw[i] for i in p.vertices) < 0.25]
TRUNK_BVH = BVHTree.FromPolygons(_tv, _tf)
_hips = BV[(np.abs(BV[:, 1] - (WAIST - 0.08)) < 0.02)]
SW_C = np.array([float(np.mean([_hips[:, 0].min(), _hips[:, 0].max()])), float(np.mean([_hips[:, 2].min(), _hips[:, 2].max()]))])
SW_COLS = 32
SW_Y0, SW_DY, SW_ROWS = -0.95, 0.04, 27              # (from below the legs' end to the top of the shoulders)
SW_TH = 2 * math.pi * np.arange(SW_COLS) / SW_COLS
SW_R = np.zeros((SW_ROWS, SW_COLS))
_shorts = []
ASSETS = os.environ.get('PA_ASSETS')
if ASSETS:
    import struct
    for k_ in (1, 2, 3):
        path = os.path.join(ASSETS, 'av_bottom_%d_%s.mdl' % (k_, BODY))
        if os.path.exists(path):
            b_ = open(path, 'rb').read()
            ver, nv = struct.unpack_from('<2I', b_, 4)
            st = 52 if ver >= 3 else 44
            _shorts.append(np.frombuffer(b_, np.uint8, nv * st, 24).reshape(nv, st)[:, :12].copy().view('<f4').reshape(nv, 3).astype(float))
    _shorts = np.vstack(_shorts) if _shorts else np.zeros((0, 3))
    print('  the sway keeps clear of the shorts too (LOWER BODY 1-3)')
for j in range(SW_ROWS):
    y = SW_Y0 + SW_DY * j
    pts = []
    for th in SW_TH:
        dirn = np.array([math.sin(th), 0, -math.cos(th)])
        o = np.array([SW_C[0], y, SW_C[1]]) + dirn * 0.6
        loc, nrm, _, dist = TRUNK_BVH.ray_cast(Vector(B(o)), Vector(B(-dirn)), 0.6)
        r = 0.6 - dist if loc is not None else 0.0
        pts.append((th, r))
    if len(_shorts):
        band = _shorts[np.abs(_shorts[:, 1] - y) < SW_DY * 0.6]
        for p_ in band:
            th = math.atan2(p_[0] - SW_C[0], -(p_[2] - SW_C[1])) % (2 * math.pi)
            pts.append((th, math.hypot(p_[0] - SW_C[0], p_[2] - SW_C[1])))
    # convex: the outline round all of it, read back at each column's angle
    xy = np.array([(r * math.sin(t), -r * math.cos(t)) for t, r in pts if r > 0] + [(0.0, 0.0)])
    from scipy.spatial import ConvexHull
    try:
        hull = xy[ConvexHull(xy).vertices]
    except Exception:
        hull = xy
    hull = np.vstack([hull, hull[:1]])
    for i, th in enumerate(SW_TH):
        dvec = np.array([math.sin(th), -math.cos(th)])
        best = 0.0
        for k in range(len(hull) - 1):   # the ray from the middle out at th, against each edge of the outline
            p0, p1 = hull[k], hull[k + 1]
            e = p1 - p0
            den = dvec[0] * (-e[1]) - dvec[1] * (-e[0])
            if abs(den) < 1e-12:
                continue
            t_ = (p0[0] * (-e[1]) - p0[1] * (-e[0])) / den
            u_ = (dvec[0] * p0[1] - dvec[1] * p0[0]) / den
            if t_ > 0 and -1e-9 <= u_ <= 1 + 1e-9:
                best = max(best, t_)
        SW_R[j, i] = best


def sw_radius(y, th):
    fy = np.clip((np.asarray(y) - SW_Y0) / SW_DY, 0, SW_ROWS - 1.0001)
    lo = fy.astype(int)
    u = ((np.asarray(th) / (2 * math.pi)) % 1.0) * SW_COLS
    i = np.floor(u).astype(int) % SW_COLS
    j = (i + 1) % SW_COLS
    f = u - np.floor(u)
    ra = SW_R[lo, i] * (1 - f) + SW_R[lo, j] * f
    rb = SW_R[lo + 1, i] * (1 - f) + SW_R[lo + 1, j] * f
    return ra + (rb - ra) * (fy - lo)


def sway_room(P, w):
    """Each swaying vertex's room from the table: as far out as it is now (less 3 mm), so at rest nothing moves"""
    P = np.asarray(P, float)
    th = np.arctan2(P[:, 0] - SW_C[0], -(P[:, 2] - SW_C[1])) % (2 * math.pi)
    r = np.hypot(P[:, 0] - SW_C[0], P[:, 2] - SW_C[1])
    room = np.maximum(0.0, r - sw_radius(P[:, 1], th) - 0.003)
    return [(float(a), float(b) if a > 0 else 0.0) for a, b in zip(w, room)]


def at_angle(th, y, r):
    return np.array([SW_C[0] + r * math.sin(th), y, SW_C[1] - r * math.cos(th)])


# ---------------------------------------------------------------- pteruges: two layers of long leather strips
# Wide strips to mid-thigh, their ends cut to a point: an outer layer (leather: the TRIM COLOR, dark; a gilt stud at
# the top and two near the point) over an inner one, set between them (black). They hang from under the hem, flared
# out over the hips, and swing a little (stiff leather: a third of the cloak's weight at the point)
NP_ = 12
# their weight at the point: all of the leather's swing (avatar.cpp kSwish[3], 4.5 cm at most); under the cloak, whose
# swing is the cloak's (kSwish[4], 14 cm), a third of it, so they still move as leather
W_STRIP = 0.85 if not CLOAK else 0.85 * 0.045 / 0.14
TOP_Y = WAIST + 0.012
LEN_P = 0.255 if not FEM else 0.240
d = part('pteruges')
d['SW'] = []


def strip(th0, th1, length, out, mat_name, studs, wmax):
    us = np.linspace(0, 1, 3)
    vs = np.array([0.0, 0.25, 0.5, 0.75, 0.90, 1.0])
    grid = []
    r_up = np.zeros(len(us))   # (hanging straight: never further in than higher up, so the tips don't tuck under)
    for v in vs:
        row = []
        y = TOP_Y - length * v
        for u in us:
            th = th0 + (th1 - th0) * u
            tip = 0.028 * (1 - abs(u - 0.5) * 2) if v >= 0.90 else 0.0   # (the point: the middle runs on)
            yy = y - tip * (v - 0.90) / 0.10 if v > 0.90 else y
            r = max(sw_radius(yy, th) + out, r_up[len(row)]) + 0.012 * v
            r_up[len(row)] = r - 0.012 * v
            row.append(at_angle(th, yy, r))
        grid.append(row)
    G_ = np.array(grid)
    base_i = len(d['V'])
    flat = G_.reshape(-1, 3)
    d['V'] += [tuple(p) for p in flat]
    vv = np.repeat(vs, len(us))
    d['SW'] += [(wmax * float(v) ** 1.5, 0.0) for v in vv]
    nu = len(us)
    for j in range(len(vs) - 1):
        for i in range(nu - 1):
            q = [j * nu + i, j * nu + i + 1, (j + 1) * nu + i + 1, (j + 1) * nu + i]
            P4 = flat[q]
            mid = P4.mean(0)
            outv = np.array([mid[0] - SW_C[0], 0, mid[2] - SW_C[1]])
            if np.dot(np.cross(P4[2] - P4[0], P4[3] - P4[1]), outv) < 0:
                q = q[::-1]
            d['F'].append(tuple(base_i + x for x in q))
            d['M'].append((mat_name, True))
    for (u_s, v_s) in studs:   # a gilt stud: a little raised diamond
        th = th0 + (th1 - th0) * u_s
        y = TOP_Y - length * v_s
        c = _stud_at(G_, vs, th0, th1, u_s, v_s)
        nrm = np.array([math.sin(th), 0, -math.cos(th)])
        tng = np.array([math.cos(th), 0, math.sin(th)])
        up = np.array([0, 1.0, 0])
        rr = 0.0045
        pts = [c + nrm * 0.0015, c + tng * rr, c + up * rr, c - tng * rr, c - up * rr]
        bi = len(d['V'])
        d['V'] += [tuple(p) for p in pts]
        d['SW'] += [(wmax * v_s ** 1.5, 0.0)] * 5
        for k in range(4):
            tri = (bi, bi + 1 + k, bi + 1 + (k + 1) % 4)
            P3 = np.array(pts)[[0, 1 + k, 1 + (k + 1) % 4]]
            if np.dot(np.cross(P3[1] - P3[0], P3[2] - P3[0]), nrm) < 0:
                tri = (tri[0], tri[2], tri[1])
            d['F'].append(tri)
            d['M'].append(('av_secondary', False))


def _stud_at(G_, vs, th0, th1, u_s, v_s):
    """the point on the strip at (u_s, v_s), lifted 2.5 mm off it"""
    j = np.searchsorted(vs, v_s)
    j = min(max(j, 1), len(vs) - 1)
    f = (v_s - vs[j - 1]) / (vs[j] - vs[j - 1])
    c = G_[j - 1, 1] * (1 - f) + G_[j, 1] * f
    th = th0 + (th1 - th0) * u_s
    return c + np.array([math.sin(th), 0, -math.cos(th)]) * 0.0025


for k in range(NP_):
    w2 = 2 * math.pi / NP_
    th_c = w2 * k
    # the inner layer, between the outer strips (black), a little longer
    strip(th_c + w2 * 0.5 - w2 * 0.52, th_c + w2 * 0.5 + w2 * 0.52, LEN_P + 0.012, 0.016, 'av_dark', [], W_STRIP)
    # the outer layer: leather, gilt studs
    strip(th_c - w2 * 0.47, th_c + w2 * 0.47, LEN_P, 0.024, 'av_leather', [(0.5, 0.06), (0.5, 0.78)], W_STRIP)
d['SW'] = sway_room(d['V'], [w for w, _ in d['SW']])

# ---------------------------------------------------------------- the cloak (HOPLITE CLOAK)
# From the back of the shoulders down past the knees, over the cuirass, the strips and the shoulder guards' backs:
# heavy cloth in the MAIN COLOR, hanging in folds, its hem ragged. Gilt clasps at its two top corners. It swings with
# the avatar (all its weight at the hem)
if CLOAK:
    # what it hangs over: the armour as built so far, in game space
    _V, _F = [], []
    for nm_, ob_ in objs.items():
        if nm_ == 'base':
            continue   # (not the arms: the cloak hangs behind them)
        mm_ = ob_.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
        b0 = len(_V)
        _V += [tuple(G(np.array(ob_.matrix_world @ v.co))) for v in mm_.vertices]
        _F += [tuple(b0 + i for i in p.vertices) for p in mm_.polygons]
    for nm_ in ('lines', 'pteruges', 'rims'):
        if nm_ in PARTS:
            b0 = len(_V)
            _V += [tuple(v) for v in PARTS[nm_]['V']]
            _F += [tuple(b0 + i for i in f) for f in PARTS[nm_]['F']]
    SUIT_BVH = BVHTree.FromPolygons(_V, _F)

    def suit_r(th, y):   # how far out the armour comes at this angle and height (round the hips' middle)
        dirn = np.array([math.sin(th), 0, -math.cos(th)])
        o = np.array([SW_C[0], y, SW_C[1]]) + dirn * 0.6
        loc, nrm, _, dist = SUIT_BVH.ray_cast(Vector(o), Vector(-dirn), 0.6)
        return 0.6 - dist if loc is not None else 0.0
    HEM = (-0.86 if not FEM else -0.83)
    NU, NV_ = 29, 11
    us = np.linspace(0, 1, NU)
    vs = np.linspace(0, 1, NV_) ** 1.15
    rng_c = np.random.default_rng(11)
    tear = rng_c.uniform(0.0, 1.0, NU)
    hem_y = HEM + 0.05 * tear ** 2 + 0.045 * (np.arange(NU) % 2)         # (ragged: tatters of every length)
    hem_y[0] = hem_y[-1] = HEM + 0.10                                     # (its edges a little shorter)
    top_y = np.where(np.abs(us - 0.5) < 0.5, -0.006 - 0.034 * (2 * (us - 0.5)) ** 2, 0.0) if not FEM else -0.012 - 0.030 * (2 * (us - 0.5)) ** 2
    span_top, span_hem = math.radians(50), math.radians(68)            # half its width round the back, top and hem
    folds = 7.0
    grid = np.zeros((NV_, NU, 3))
    ww = np.zeros((NV_, NU))
    r_prev = None
    for j, v in enumerate(vs):
        half = span_top + (span_hem - span_top) * smooth(0.0, 0.6, v)
        for i, u in enumerate(us):
            th = math.pi + (2 * u - 1) * half
            y = top_y[i] + (hem_y[i] - top_y[i]) * v
            fold = (0.004 + 0.016 * smooth(0.05, 0.6, v)) * (0.5 + 0.5 * math.cos(2 * math.pi * folds * u + 0.6))
            need = max(sw_radius(y, th) + 0.050, suit_r(th, y) + 0.012)
            # the cloak hangs straight down from the shoulders: never further in than it is higher up
            if r_prev is not None:
                need = max(need, r_prev[i] - 0.004)
            grid[j, i] = at_angle(th, y, need + fold)
            ww[j, i] = float(v) ** 1.2
        r_prev = [np.hypot(grid[j, i][0] - SW_C[0], grid[j, i][2] - SW_C[1]) - (0.004 + 0.016 * smooth(0.05, 0.6, v)) * (0.5 + 0.5 * math.cos(2 * math.pi * folds * us[i] + 0.6)) for i in range(NU)]
    d = part('cloak')
    flat = grid.reshape(-1, 3)
    d['V'] = [tuple(p) for p in flat]
    for j in range(NV_ - 1):
        for i in range(NU - 1):
            q = [j * NU + i, j * NU + i + 1, (j + 1) * NU + i + 1, (j + 1) * NU + i]
            P4 = flat[q]
            mid = P4.mean(0)
            outv = np.array([mid[0] - SW_C[0], 0, mid[2] - SW_C[1]])
            if np.dot(np.cross(P4[2] - P4[0], P4[3] - P4[1]), outv) < 0:
                q = q[::-1]
            d['F'].append(tuple(q))
            d['M'].append(('av_cloth', True))
    # the gilt clasps at its top corners: a disc and a boss
    for i in (0, NU - 1):
        c = flat[i] + np.array([0, -0.010, 0])
        th = math.atan2(c[0] - SW_C[0], -(c[2] - SW_C[1]))
        nrm = np.array([math.sin(th), 0.25, -math.cos(th)])
        nrm /= np.linalg.norm(nrm)
        t1 = np.cross(nrm, np.array([0, 1.0, 0]))
        t1 /= np.linalg.norm(t1)
        t2 = np.cross(nrm, t1)
        for rad, lift in ((0.019, 0.004), (0.009, 0.008)):
            ring = [c + nrm * lift + (t1 * math.cos(a) + t2 * math.sin(a)) * rad for a in np.linspace(0, 2 * math.pi, 13)[:-1]]
            ring0 = [c + (t1 * math.cos(a) + t2 * math.sin(a)) * rad for a in np.linspace(0, 2 * math.pi, 13)[:-1]]
            bi = len(d['V'])
            d['V'] += [tuple(p) for p in ring] + [tuple(c + nrm * (lift + 0.002))] + [tuple(p) for p in ring0]
            for k in range(12):
                d['F'].append((bi + 12, bi + k, bi + (k + 1) % 12))
                d['M'].append(('av_secondary', False))
                d['F'].append((bi + k, bi + 13 + k, bi + 13 + (k + 1) % 12, bi + (k + 1) % 12))
                d['M'].append(('av_secondary', False))
    nw = ww.reshape(-1).tolist() + [0.0] * (len(d['V']) - NU * NV_)
    d['SW'] = sway_room(d['V'], nw)
    print('  the cloak: %d x %d, hem at %.2f m' % (NU, NV_, HEM))

# the sway's table, for the game: <model>.swish next to the .glb (render.cpp, main.cpp loadSwish):
# kind 3 the strips' (avatar.cpp kSwish), 4 the cloak's; the most a vertex moves 6 cm, the cloak's 14 cm
import struct as _st
_sw = OUT[:-4] + '.swish'
with open(_sw, 'wb') as f_:
    f_.write(b'SWSH')
    f_.write(_st.pack('<I7f2I', 4 if CLOAK else 3, WAIST, (HEM if CLOAK else TOP_Y - LEN_P), float(SW_C[0]), float(SW_C[1]), 0.14 if CLOAK else 0.06,
                      SW_Y0, SW_DY, SW_ROWS, SW_COLS))
    f_.write(SW_R.astype('<f4').tobytes())
print('  wrote', _sw)
for nm_ in ('lines', 'spine', 'pteruges', 'cloak'):
    if nm_ in PARTS:
        make_object(nm_, PARTS[nm_])

RIMS = [(n_, l) for n_, l in RIMS if np.sum(np.linalg.norm(np.diff(l[0], axis=0), axis=1)) > 0.12]
for n_, l in RIMS:
    pass  # print('    rim: %.3f m, %d points, from %s to %s' % (np.sum(np.linalg.norm(np.diff(l[0], axis=0), axis=1)), len(l[0]), G(l[0][0]).round(3), G(l[0][-1]).round(3)))
for nm_, (pts, nrms) in RIMS:
    tube(nm_, pts, nrms, r=0.0034, step=0.040)
print('  %d gilt rims' % len(RIMS))
make_object('rims', PARTS['rims'])

# what the armour hides of the tunic goes (every corner of the face under it)
arm_bvh = []
for k, ob in objs.items():
    if k.startswith('cuirass') or k.startswith('pauldron'):
        dgo = ob.evaluated_get(bpy.context.evaluated_depsgraph_get())
        mm = dgo.to_mesh()
        arm_bvh.append(BVHTree.FromPolygons([tuple(ob.matrix_world @ v.co) for v in mm.vertices], [tuple(p.vertices) for p in mm.polygons]))
bo_ = objs['base']
bm = bmesh.new()
bm.from_mesh(bo_.data)
bm.normal_update()
hidden_v = {}
for v in bm.verts:
    hid = False
    for bv in arm_bvh:
        hit = bv.ray_cast(v.co + v.normal * 0.0005, v.normal, 0.04)
        if hit[0] is not None:
            hid = True
            break
    hidden_v[v.index] = hid
def by_neck(f):   # (round the neck, nothing goes: the collar's opening shows the skin, not the inside of the bronze)
    c = G(np.array(bo_.matrix_world @ f.calc_center_median()))
    th = math.atan2(c[0], -(c[2] - 0.004))
    return bool(above_collar(c[None], np.array([th]), -0.03)[0])


gone = [f for f in bm.faces if all(hidden_v[v.index] for v in f.verts) and not by_neck(f)]
bmesh.ops.delete(bm, geom=gone, context='FACES')
bm.to_mesh(bo_.data)
bm.free()
print('  tunic under the armour: %d faces dropped' % len(gone))

for k_, ob_ in objs.items():
    ob_.data.calc_loop_triangles()
    print('    %-16s %5d triangles' % (k_, len(ob_.data.loop_triangles)))
# what hangs and sways (the strips, the cloak): marked, so the arms never take it with them (below)
for k_, ob_ in objs.items():
    if k_ in ('pteruges', 'cloak'):
        g_ = ob_.vertex_groups.new(name='SWAYPART')
        g_.add(list(range(len(ob_.data.vertices))), 1.0, 'REPLACE')
# one mesh, weighted from the body (every vertex: the body's nearest surface's weights), on the rig
bpy.ops.object.select_all(action='DESELECT')
for ob in objs.values():
    ob.select_set(True)
bpy.context.view_layer.objects.active = objs['base']
bpy.ops.object.join()
suit = bpy.context.view_layer.objects.active
suit.name = 'av_top_hoplite_' + BODY
bm = bmesh.new()
bm.from_mesh(suit.data)
bmesh.ops.triangulate(bm, faces=bm.faces[:])
bm.to_mesh(suit.data)
bm.free()
suit.data.set_sharp_from_angle(angle=math.radians(50))
for vg in BODYOB.vertex_groups:
    if vg.name not in suit.vertex_groups:
        suit.vertex_groups.new(name=vg.name)
dt = suit.modifiers.new('weights', 'DATA_TRANSFER')
dt.object = BODYOB
dt.use_vert_data = True
dt.data_types_verts = {'VGROUP_WEIGHTS'}
dt.vert_mapping = 'POLYINTERP_NEAREST'
dt.layers_vgroup_select_src = 'ALL'
dt.layers_vgroup_select_dst = 'NAME'
bpy.context.view_layer.objects.active = suit
bpy.ops.object.modifier_apply(modifier='weights')
# the strips and the cloak: none of the arms' weight (the cloak's sides lie near them), the rest scaled back to 1
_sg = suit.vertex_groups.get('SWAYPART')
if _sg is not None:
    _armi = {g.index for g in suit.vertex_groups if g.name.split('.')[0] in ('upper_arm', 'forearm', 'hand')}
    _fixed = 0
    for v in suit.data.vertices:
        if not any(g.group == _sg.index for g in v.groups):
            continue
        ws = {g.group: g.weight for g in v.groups if g.group != _sg.index}
        if not any(gi in _armi and w > 0 for gi, w in ws.items()):
            continue
        keep = {gi: w for gi, w in ws.items() if gi not in _armi}
        tot = sum(keep.values())
        for gi in _armi:
            if gi in ws:
                suit.vertex_groups[gi].remove([v.index])
        if tot <= 1e-6:
            suit.vertex_groups['torso'].add([v.index], 1.0, 'REPLACE')
        else:
            for gi, w in keep.items():
                suit.vertex_groups[gi].add([v.index], w / tot, 'REPLACE')
        _fixed += 1
    suit.vertex_groups.remove(_sg)
    print('  %d swaying vertices freed of the arms' % _fixed)
suit.parent = ARM
suit.matrix_parent_inverse = ARM.matrix_world.inverted()
am = suit.modifiers.new('rig', 'ARMATURE')
am.object = ARM
bpy.data.objects.remove(BODYOB)
print('  hoplite cuirass %s: %d triangles' % (BODY, len(suit.data.polygons)))
bpy.ops.object.select_all(action='DESELECT')
suit.select_set(True)
ARM.select_set(True)
bpy.ops.export_scene.gltf(filepath=OUT, export_format='GLB', use_selection=True, export_extras=True,
                          export_animations=False, export_yup=True, export_skins=True)
if BLEND:
    bpy.ops.wm.save_as_mainfile(filepath=BLEND)
print('wrote', OUT)
