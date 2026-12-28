"""Rebuild SCARAB (suit 21) on both Arena bind meshes.

From the Project Arena checkout, regenerate the shared castings after edits to parts.pipe.
Bob 0.1.9 exports a Y-up scene. The checked-in GLB also works without Bob.

    cd tools/armor_scarab
    bob eval --scene --out parts.glb parts.pipe
    cd ../..
    python -I tools/armor_scarab/build.py

The last command needs NumPy, Pillow and Blender (tested with 4.3.2). Use --out DIR
to stage the four suit files separately. The --root path supplies tools, base suit
0, its Far indices and avatar_bodies.inc. No other suit or headgear is regenerated.

Dimensions in this file are millimetres until conversion to Arena metres. The
unchanged stock palette supplies all seven sections, including the single unlit
GLOW section. AO is baked into the red vertex channel of the hardware.
"""
from pathlib import Path
import argparse
import struct
import subprocess
import sys
sys.dont_write_bytecode = True

import numpy as np

HERE = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--root', type=Path, default=HERE.parents[1], help='checkout with tools and app/assets_open')
parser.add_argument('--out', type=Path, help='destination, defaults to <root>/app/assets_open')
parser.add_argument('--blender', default='blender', help='Blender executable for vertex AO')
parser.add_argument('--skip-ao', action='store_true', help='unbaked preview only')
args = parser.parse_args()
sys.path.insert(0, str(args.root.resolve() / 'tools'))

import build_sentinel as stock
import glb
from build_body_parts import Mesh, Soup

OUT = args.out or args.root / 'app' / 'assets_open'
OUT.mkdir(parents=True, exist_ok=True)
stock.BP.OUT = str(OUT)


def unit(x):
    return x / np.maximum(np.linalg.norm(x, axis=-1, keepdims=True), 1e-12)


class Surface:
    """Project into the base garment. Interpolate all nine weight fields on the triangle hit."""
    def __init__(self, sex):
        self.sex = sex
        self.joints = stock.joints(sex)
        self.base = stock.base_soups(sex)
        garment = Soup.cat([self.base[k] for k in ('under', 'under2')])
        self.tris = garment.P.reshape(-1, 3, 3) * 1000
        self.weights = garment.Wd.reshape(-1, 3, 9)
        self.size = 1. if sex == 'm' else .815

    def sample(self, start, direction, mask=None):
        tri = self.tris if mask is None else self.tris[mask]
        weights = self.weights if mask is None else self.weights[mask]
        a, b, c = tri.transpose(1, 0, 2)
        e1, e2 = b-a, c-a
        normal = np.cross(e1, e2)
        radius, skin = [], []
        for i in range(0, len(start), 64):
            diff = start[i:i+64, None, :] - a
            d = direction[i:i+64, None, :]
            den = (normal * d).sum(2)
            inv = 1. / np.where(abs(den) > 1e-10, den, 1)
            t = -(diff * normal).sum(2)*inv
            cross = np.cross(diff, d)
            u = -(cross * e2).sum(2)*inv
            v = (cross * e1).sum(2)*inv
            valid = (den > 1e-10) & (u >= -1e-6) & (v >= -1e-6) & (u+v <= 1.000001)
            depth = np.where(valid, t, -999.)
            hit = depth.max(axis=1)
            j = depth.argmax(axis=1)
            k = np.arange(len(diff))
            l1, l2 = u[k, j], v[k, j]
            mix = np.array([1-l1-l2, l1, l2]).T
            skin.append((weights[j] * mix[:, :, None]).sum(1))
            radius.append(hit)
        return np.concatenate(radius), np.concatenate(skin)


def arm_frame(surface, side, fore):
    a, b = (surface.joints[k][side]*1000 for k in (('el', 'wr') if fore else ('sh', 'el')))
    axis = unit(b-a)
    front = unit(np.cross([0, 1, 0], axis)) * np.sign(a[0])
    up = np.cross(axis, front) * np.sign(a[0])
    return a, b, front, up


def arm_rays(frame, t, phi):
    a, b, front, up = frame
    start = a + (b-a)*t[:, None]
    ang = np.radians(phi)[:, None]
    return start, front * np.sin(ang) + up * np.cos(ang)


def quads(a, b, c, d):
    """Cycle order. Return two triangles per cell, with the same diagonal throughout."""
    return np.stack([a, b, c, a, c, d], -1).reshape(-1, 3)


def grid_faces(ids):
    return quads(ids[:-1, :-1], ids[:-1, 1:], ids[1:, 1:], ids[1:, :-1])


def load_lod(path):
    blob = path.read_bytes()
    magic, ver, n = struct.unpack_from('<4sII', blob)
    assert magic == b'SLOD' and ver in (1, 2)
    sections = np.frombuffer(blob, '<u4', 2*n, 12).reshape(-1, 2)
    indices = np.frombuffer(blob, '<u2' if ver == 2 else '<u4', offset=16+8*n)
    return [indices[k:k+count].astype(int) for k, count in sections]


class Shell:
    """New plates plus the exact skin and liner. Every Far corner is a Near corner."""
    def __init__(self, sex):
        self.surface = Surface(sex)
        self.mesh = Mesh()
        self.far = {}
        self.offset = {}
        name = 'av_top_0_' + sex
        v, idx, secs, mats = stock.reader.load_mdl(name)
        lod = load_lod(Path(stock.ASSETS, name+'.lod'))
        for (start, count, mi), indices in zip(secs, lod):
            key = {1:'under', 2:'under2', 4:'skin'}[mats[mi]['flags'] >> 8]
            corners = idx[start:start+count]
            ids = np.full(len(v), -1)
            ids[corners] = np.arange(count)
            assert (ids[indices] >= 0).all()
            self.add(key, self.surface.base[key], ids[indices])
        _, parts = glb.read_glb(HERE/'parts.glb')
        self.parts = {p['node']:p for p in parts}

    def add(self, key, soup, far):
        self.mesh.add(key, soup)
        self.far.setdefault(key, []).append(far.ravel()+self.offset.get(key, 0))
        self.offset[key] = self.offset.get(key, 0)+len(soup.P)

    def patch(self, key, points, weights, tex, faces, far, *, facets=.2, ao=1.):
        a, b, c = points[faces].transpose(1, 0, 2)
        n = unit(np.cross(b-a, c-a))
        assert np.min(np.linalg.norm(n, axis=1)) > .99
        idx = faces.ravel()
        fn = np.repeat(n, 3, axis=0)
        sn = np.zeros_like(points)
        np.add.at(sn, idx, fn)
        normals = unit(facets*fn + (1-facets)*unit(sn[idx]))
        soup = Soup(points[idx]/1000., normals, tex[idx], np.ones(len(idx))*ao, weights[idx])
        corner = np.full(len(points), -1)
        corner[idx] = np.arange(len(idx))
        assert (corner[far] >= 0).all()
        self.add(key, soup, corner[far])

    def panel(self, key, positions, direction, weights, height, *, bevel=3.,
              bottom=-1., wrapped=False, cols=None, rows=None, facets=.25):
        """Build a continuous panel and its turned-down rim with an optional chamfer.
        Parameters are a rectangular surface grid in mm and a lift on each ray.
        Far uses fewer rows and columns. The rim uses exactly the same subset.
        """
        n, m = positions.shape[:2]
        base, d, w = (x.reshape(n*m, -1) for x in (positions, direction, weights))
        ids = np.arange(n*m).reshape(n, m)
        height = np.broadcast_to(height, (n, m)).reshape(-1, 1)
        p = base + d*height
        u, v = np.meshgrid(np.linspace(0, 1, m), np.linspace(0, 1, n))
        tex = np.c_[u.ravel(), v.ravel()]
        cross = np.cross(np.diff(p[ids], axis=1)[:-1], np.diff(p[ids], axis=0)[:, :-1])
        if (cross*d[ids[:-1, :-1]]).sum() < 0:
            ids = ids[:, ::-1]
            if cols is not None:
                cols = m-1-np.asarray(cols)[::-1]
        if cols is None:
            cols = np.unique(np.r_[0:m:2, m-1])
        if rows is None:
            rows = np.unique(np.r_[0:n:2, n-1])
        small = ids[np.ix_(rows, cols)]
        self.patch(key, p, w, tex, grid_faces(ids), grid_faces(small), facets=facets)
        # Separate strips at hard corners. Share normals along each bevel, with UV
        # measured by arc length so neither the sidewall nor the lip collapses in UV.
        stretch = np.zeros_like(p)
        flanks = (ids, ids[::-1, ::-1]) if wrapped else (ids, ids.T[::-1], ids[::-1, ::-1], ids.T[:, ::-1])
        for flank in flanks:
            stretch[flank[0]] += unit(p[flank[0]]-p[flank[1]])*bevel
        rim = p + stretch - d*bevel
        foot = base + d*bottom + stretch
        for flank in flanks:
            order = flank[0]
            length = np.r_[0., np.cumsum(np.linalg.norm(np.diff(p[order], axis=0), axis=1))]
            xy = np.c_[np.tile(length/length[-1], 2), np.repeat([0., 1.], len(order))]
            stripe = np.arange(2*len(order)).reshape(2, -1)
            keep = np.isin(order, small)
            near = grid_faces(stripe)[:, ::-1]
            far = grid_faces(stripe[:, keep])[:, ::-1]
            ww = np.tile(w[order], (2, 1))
            if bevel:
                self.patch(key, np.vstack((p[order], rim[order])), ww, xy, near, far,
                           facets=0., ao=.96)
            self.patch('edge', np.vstack((rim[order], foot[order])), ww, xy, near, far,
                       facets=0., ao=.75)

    def torso(self, key, side, x, y, height, **kw):
        x, y = np.broadcast_arrays(x, y)
        p = np.c_[x.ravel()*self.surface.size, y.ravel(), np.zeros(x.size)]
        d = np.zeros_like(p)
        d[:, 2] = side
        r, w = self.surface.sample(p, d)
        if r.min() <= 0:
            raise ValueError(('panel leaves garment', key, side, p[r <= 0]))
        self.panel(key, (p+d*r[:, None]).reshape(*x.shape, 3), d.reshape(*x.shape, 3),
                   w.reshape(*x.shape, 9), height, **kw)

    def casting(self, name, side, key, x, y, stand, sx=1., sy=1., slope=0., keep=False):
        """Conform Bob's machined solids to the shell. Remove buried caps, recut hard normals."""
        part = self.parts[name]
        coords = part['pos'][part['idx']].reshape(-1, 3, 3) * 1000
        coords = coords[coords[:, :, 1].max(1) > .01]
        local = coords.reshape(-1, 3)
        u, lift, v = local.T
        u = u-{'keel':0, 'clip':70, 'louver':130}[name]
        p = np.c_[(x+sx*u)*self.surface.size, y-sy*v+slope*u, np.zeros(len(u))]
        d = np.zeros_like(p)
        d[:, 2] = side
        radius, w = self.surface.sample(p, d)
        assert radius.min() > 0
        r = radius + stand + lift
        r[lift < .01] = radius[lift < .01] - .5
        P = p+d*r[:, None]
        uv = np.c_[(u-u.min())/np.ptp(u), (v-v.min())/np.ptp(v)]
        tri = np.arange(len(P)).reshape(-1, 3)
        if side*sx*sy < 0:
            tri = tri[:, ::-1]
        wall = coords[:, :, 1].min(1) < .01
        # Separate side UVs along the perimeter of the stamped part.
        for row in tri[wall]:
            edge = np.c_[u[row], v[row]]
            tangent = edge[np.argmax(np.linalg.norm(edge-edge[0], axis=1))] - edge[0]
            arc = edge @ unit(tangent)
            uv[row, 0] = (arc-arc.min())/np.ptp(arc)
            uv[row, 1] = lift[row]/lift.max()
        for material, subset in [('edge', tri[wall]), (key, tri[~wall])]:
            far = subset if keep else subset[:0]
            self.patch(material, P, w, uv, subset, far, facets=1.)

    def write(self):
        name = 'av_top_21_'+self.surface.sex
        nv = self.mesh.write(name, stock.MATS)
        assert nv < 65536
        raw = (OUT/(name+'.mdl')).read_bytes()
        near = np.frombuffer(raw, '<u4', struct.unpack_from('<I', raw, 12)[0], 24+nv*52)
        first = 0
        offset, sections, far = 0, [], []
        for key in sorted(self.mesh.groups):
            s = Soup.cat(self.mesh.groups[key])
            # Match the weld in build_body_parts.Mesh.write, including UV and split normals.
            rec = np.c_[np.round(s.P, 6), np.round(s.N, 4), np.round(s.UV, 6)]
            _, inv = np.unique(rec, axis=0, return_inverse=True)
            group = offset + inv.ravel()
            assert np.array_equal(near[first:first+len(group)], group), key
            first += len(group)
            indices = group[np.concatenate(self.far[key])]
            offset += inv.max()+1
            sections.append((len(far), len(indices)))
            far.extend(indices)
            print('    %-10s %5d / %5d' % (key, len(s), len(indices)//3))
        assert offset == nv and max(far) < nv and min(far) >= 0
        assert first == len(near) and len(sections) == 7
        limits = {'m':(11928, 5817), 'f':(13677, 5980)}
        near_limit, far_limit = limits[self.surface.sex]
        assert len(near) < 3*near_limit and len(far) < 3*far_limit
        blob = struct.pack('<4sII', b'SLOD', 2, len(sections)) + np.asarray(sections, '<u4').tobytes()
        blob += struct.pack('<I', len(far)) + np.asarray(far, '<u2').tobytes()
        (OUT/(name+'.lod')).write_bytes(blob)
        print('    total Far', len(far)//3)


def lin(a, b, n):
    return np.linspace(a, b, n)[None, :]


def breast(shell):
    # All profiles in millimetres on the horizontal and vertical axes of the bind garment.
    # Swept yoke, chrome leading edge, then the two deep-set eye slits.
    for sign in (-1, 1):
        x = np.array([[12, 37, 64, 92, 120, 144, 160.]])
        sweep = np.array([[-92., -85, -74, -61, -51, -48, -51]])
        top = np.array([[-18, -14, -13, -11, -16, -24, -34.]])
        if shell.surface.sex == 'f':
            top -= 9
            sweep -= 6
        v = lin(0, 1, 4).T
        h = 12+v*9+np.array([[0, 2, 6, 6, 4, 2, 0]])
        shell.torso('plate_dk', -1, sign*x, top*(1-v)+sweep*v, h,
                    bevel=3.5, cols=[0, 2, 4, 6], rows=[0, 2, 3], facets=0)
        v = lin(0, 1, 3).T
        shell.torso('plate', -1, sign*x, sweep-12+v*18,
                    24+v*6+np.array([[0, 2, 6, 6, 4, 2, 0]]),
                    bevel=2.6, bottom=11, cols=[0, 2, 4, 6], rows=[0, 2], facets=.6)
        x = np.array([[16, 37, 64, 92, 115, 131, 141.]])
        light = sweep - np.array([[20, 21, 21, 21, 20, 20, 18]])
        shell.torso('edge', -1, sign*x, light+lin(7, -10, 2).T, 15, bevel=0.)
        shell.torso('glow', -1, sign*x, light+lin(1, -1, 2).T*np.array([[3, 4, 4, 4, 4, 3, 1]]), 20,
                    bevel=0., bottom=11., cols=np.arange(7))
        # Low, angular cheeks. The outside falls back towards the armpit.
        x = np.array([[11, 32, 58, 85, 109, 125, 139.]])
        v = lin(0, 1, 8).T
        start = sweep-34
        end = np.array([[-242, -240, -230, -217, -201, -183, -156.]])
        inset = np.array([[1, -2, -3, -2, 0, 3, 7.]])
        y = start*(1-v)+end*v
        crest = np.array([[1, 3, 6, 8, 5, 2, 0.]])
        shell.torso('plate_dk', -1, sign*(x-v*inset), y, 17+crest+3*(1-v),
                    bevel=4, cols=[0, 2, 3, 5, 6], rows=[0, 2, 4, 6, 7], facets=0)
        # The folded chrome rails meet the outer edges of the cheeks.
        x = np.array([[16, 34, 62, 88, 110, 128, 140.]])
        y = end + np.array([[2, 3, 3, 2, 1, 0, -2.]])
        v = lin(0, 1, 2).T
        shell.torso('plate', -1, sign*x, y+v*np.array([[5, 9, 12, 15, 14, 11, 4.]]),
                    24+crest, bevel=2.2, bottom=9, facets=.55)
        for k in range(2):
            shell.casting('louver', -1, 'plate', sign*(98-k*5), -117-k*17, 21,
                          sx=sign*.91, sy=.84, slope=.36)
    y = lin(-36, -241, 11).T
    shell.torso('glow', -1, np.array([[-4., 4.]]), y, 8, bevel=0.)
    shell.casting('keel', -1, 'plate', 0, -149, 21, sx=.90, sy=1.04, keep=True)


def elytra(shell):
    # Paired wing cases. The ridge splays out from the nape before sweeping back to the waist.
    for sign in (-1, 1):
        v = lin(0, 1, 9).T
        x = np.array([[11., 34, 58, 84, 108, 132, 155]])
        y0 = np.array([[-23., -14, -11, -15, -22, -31, -48]])
        if shell.surface.sex == 'f':
            y0 -= 6.
        y1 = np.array([[-292., -278, -262, -239, -215, -193, -157]])
        y = y0*(1-v)+y1*v
        x = x * (1-.08*v)
        height = 13+np.sin(np.pi*v)*6 + np.array([[0, 5, 8, 8, 6, 3, 0]])
        shell.torso('plate_dk', 1, sign*x, y, height, bevel=4, facets=0, cols=[0, 2, 4, 6])
        # Arcing outer shell breaks and tapered joint insets.
        y = np.array([[-39., -54, -82, -114, -151, -181, -207, -227]])
        wide = np.array([[4., 16, 23, 24, 21, 15, 9, 3]])
        centre = np.array([[55., 87, 113, 124, 122, 110, 91, 68]])
        x = centre + wide*lin(-.5, .5, 3).T
        shell.torso('plate', 1, sign*x, y, 29+lin(0, 1, 3).T*4,
                    bevel=2.5, bottom=10, cols=[0, 1, 2, 4, 5, 7], rows=[0, 2], facets=.5)
        x = np.array([[21., 44, 66, 82, 96]])
        y = np.array([[-258., -237, -213, -187, -159]])
        shell.torso('glow', 1, sign*x, y+lin(-1, 1, 2).T*np.array([[3., 5, 5, 5, 2]]),
                    30, bevel=0., bottom=8.)
        for k in range(3):
            shell.casting('louver', 1, 'plate', sign*54, -93-k*20, 23, sx=1.20*sign, slope=.55)
    shell.torso('glow', 1, np.array([[-4., 4.]]), lin(-24, -287, 13).T, 8, bevel=0.)
    shell.casting('keel', 1, 'plate', 0, -110, 20, sx=.94, sy=1.22, keep=True)


def abdomen(shell):
    for side in (-1, 1):
        count = 3 if side < 0 else 2
        for j in range(count):
            u = lin(-1, 1, 11)
            v = lin(0, 1, 3).T
            x = (119-j*7 if side < 0 else 110-j*4)*u*(1-v*.045)
            y0 = (-238 if side < 0 else -287)-j*52 + np.abs(u)*34
            y = y0 - 47*v + 10*np.maximum(abs(u)-.7, 0)/.3
            shell.torso('plate_dk', side, x, y, 10+v*5+4*(1-abs(u)),
                        bevel=3., cols=[0, 2, 4, 5, 6, 8, 10], rows=[0, 2], facets=.4)
            shell.casting('clip', side, 'plate', 0, y0[0, 5]-24, 14,
                          sx=1.04-.08*j, sy=1., keep=True)
            if side < 0:
                for sign in (-1, 1):
                    x = np.array([[27, 46, 65, 83, 97.]])*(1-.06*j)
                    y = -238-j*52 + x*.29 - 37
                    shell.torso('glow', side, sign*x, y+lin(-3., 3., 2).T, 22,
                                bevel=0., bottom=8., cols=np.arange(5))


def arms(shell):
    for side in (0, 1):
        fore = False
        pauldron = True

        def cuff(key, angle, t, h, **kw):
            # t is the fractional distance along the bone. Angles run from
            # the top of the arm towards the front of the bind pose.
            frame = arm_frame(shell.surface, side, fore)
            angle, t = np.broadcast_arrays(angle, t)
            start, d = arm_rays(frame, t.ravel(), angle.ravel())
            allowed = (shell.surface.tris[:, :, 0]*np.sign(frame[0][0])).max(1) > 50
            if not pauldron:
                channels = [3+side, 5+side]
                allowed &= shell.surface.weights[:, :, channels].sum(2).max(1) > .25
            r, w = shell.surface.sample(start, d, allowed)
            bad = (r < 1)|(r > 120)
            if bad.any():
                raise ValueError(('arm sampling', side, fore, np.c_[angle.ravel(), t.ravel(), r][bad]))
            if pauldron:
                # Share the pauldron with the clavicle. Full upper-arm rotation
                # swings the outside of this rigid ridge into the helmet at full reach.
                female = shell.surface.sex == 'f'
                amount = w[:, 3+side]*(.095 if female else .04)
                w[:, 3+side] -= amount
                w[:, 7+side] += amount
                if female:
                    scale = .64-.32*np.clip((angle+8)/25, 0, 1)*np.clip((.185-t)/.07, 0, 1)
                else:
                    scale = .45 + .35*np.minimum(abs(angle)/55, 1)
                h = h*scale
                if 'bottom' in kw:
                    kw['bottom'] *= .55
            p = start + d*r[:, None]
            shape = t.shape
            shell.panel(key, p.reshape(*shape, 3), d.reshape(*shape, 3), w.reshape(*shape, 9),
                        h, **kw)

        # The outer cheeks on the pauldrons wrap only to the sides of the deltoid.
        # Keep the axilla open so the inside edge never bridges the torso.
        v = lin(0, 1, 7).T
        # Leave the shoulder open where the wrist passes on a descending throw.
        outer = 92 if shell.surface.sex == 'f' else 100
        a = -89+lin(0, 1, 13)*(outer+(169-outer)*np.clip((v-.62)/.38, 0, 1))
        sweep = abs(a)/90
        t = -.177+.496*v+sweep*(.096-.155*v)
        h = 14+10*(1-sweep)+9*np.sin(v*np.pi)
        cuff('plate_dk', a, t, h, bevel=4, facets=0)
        # Overlapping second course fans out to a centred peak.
        a = lin(-88, 79, 13)
        sweep = abs(a)/90
        v = lin(0, 1, 4).T
        t = .276+.16*v-.053*sweep
        cuff('plate_dk', a, t, 15+4*v+7*(1-sweep), bevel=3, facets=0)
        v = lin(0, 1, 3).T
        cuff('plate', a, .113+.113*v + (.135-.102*v)*sweep,
             27+14*(1-sweep)+4*v, bevel=3, bottom=8, facets=0)
        cuff('glow', a, .262+lin(-.012, .012, 2).T+.040*sweep, 32+9*(1-sweep),
             bevel=0., bottom=12, facets=0)
        # Pronounced chrome fold along the crest.
        v = lin(0, 1, 7).T
        a = lin(-1, 1, 3)
        cuff('plate', a*(7+4*v), -.12+.41*v,
             28+12*np.sin(np.pi*v)+11*(1-abs(a)), bevel=2.5,
             bottom=12, facets=.6, cols=[0, 1, 2])
        # Articulated upper arm and tracer above the elbow.
        # The front of the elbow bends up alongside the cheek in a high
        # guard. Pull the cuff back over the bicep on this arc only.
        pauldron = False
        a = lin(-180, 180, 25)
        v = lin(0, 1, 4).T
        slope = np.cos(np.radians(a))*.033
        cut = np.clip((np.sin(np.radians(a))-.07)/.58, 0, 1)
        female = shell.surface.sex == 'f'
        sweep = .49 if female else .314
        if not female:
            cut = np.clip((np.sin(np.radians(a))-.18)/.72, 0, 1)
        cuff('plate', a, .515+.218*v+slope-cut*(sweep-.135+.098*v), (9+3*v)*(1-.57*cut),
             bevel=2.6, facets=0, rows=[0, 2, 3], wrapped=True)
        cuff('glow', a, .793+lin(-.016, .016, 2).T+slope-sweep*cut, 9-4*cut,
             bevel=0, facets=0, cols=np.arange(25), wrapped=True)
        fore = True
        # Chamfered vambrace, terminating clear of the wrist and glove.
        v = lin(0, 1, 7).T
        a = lin(-118, 94, 13)
        slope = np.cos(np.radians(a))*.034
        t = .205+v*.478+slope + np.clip(a/70, 0, 1)*(.185-.208*v)
        cuff('plate_dk', a, t, 10-4*v+2*np.sin(v*np.pi), facets=0)
        a = lin(-1, 1, 5)
        t = .25+.43*v+abs(a)*(.084-.13*v)
        cuff('plate', a*(32-19*v)-11, t, 17-6*v+7*(1-abs(a)), bevel=2.5,
             bottom=4, facets=.5, cols=[0, 2, 4])
        for direction in (-1, 1):
            v = lin(0, 1, 5).T
            a = direction*(49+v*21+lin(-6, 6, 2))
            cuff('glow', a, (.452+.168*v if direction == 1 else .31+.31*v), 12., bevel=0, bottom=3, facets=0)
        a = lin(-118, 94, 13)
        cuff('glow', a, .750+lin(-.016, .016, 2).T+slope-np.clip(a/70, 0, 1)*.024, 6,
             bevel=0, facets=0, cols=np.arange(13))


def build(sex):
    shell = Shell(sex)
    breast(shell)
    elytra(shell)
    abdomen(shell)
    arms(shell)
    shell.write()


if __name__ == '__main__':
    for sex in 'mf':
        build(sex)
    if not args.skip_ao:
        subprocess.run([args.blender, '-b', '--factory-startup', '--python-exit-code', '1',
                        '-P', str(HERE/'bake.py'), '--', str(args.root.resolve()/'tools'),
                        str(OUT.resolve())], check=True)
