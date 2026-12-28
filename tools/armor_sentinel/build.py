"""Sentinel slot 22. Sweep Bob's die over the fitted suit, keep the shipped
skin, UVs, build space and palette. Layout dimensions below are mm.

In a Project Arena checkout with NumPy, Pillow and Blender on PATH:
    python -I tools/armor_sentinel/build.py --out build/sentinel

Use --bob /absolute/path/to/bob after editing parts.pipe to regenerate
parts.glb. With no --out, only the four slot 22 assets are replaced.
"""
import argparse
from pathlib import Path
import struct
import subprocess
import sys

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "tools"))

import build_sentinel as stock
from build_open_assets import mdl_bytes
from glb import read_glb

MATS = ['edge', 'glow', 'plate', 'plate_dk', 'skin', 'under']
SKIN, UNDER = MATS.index('skin'), MATS.index('under')
UP = np.array([0., 1., 0.])
FWD = np.array([0., 0., -1.])


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def load_base(sex):
    """Rebuilds take their base only from the two unaltered sections.
    Carry the original Far triangles through the same vertex reindexing."""
    name = 'av_top_22_' + sex
    v, idx, secs, mats = stock.reader.load_mdl(name)
    assert [m['flags'] for m in mats] == [stock.MATS[k]['flags'] for k in MATS]
    b = (Path(stock.ASSETS) / (name + '.lod')).read_bytes()
    assert struct.unpack_from('<4sII', b) == (b'SLOD', 2, len(secs))
    far = np.frombuffer(b, '<u2', offset=16+len(secs)*8)
    slices = np.frombuffer(b, '<u4', 2*len(secs), 12).reshape(-1, 2)
    result = {}
    for key in (SKIN, UNDER):
        mi = next(i for i, (_, _, mat) in enumerate(secs) if mat == key)
        st, ct, _ = secs[mi]
        near = idx[st:st+ct]
        fs, fc = slices[mi]
        lo = far[fs:fs+fc]
        vid = np.unique(near)
        assert np.isin(lo, vid).all()
        result[key] = v[vid].copy(), np.searchsorted(vid, near), np.searchsorted(vid, lo)
    return result


def fix_hem(base):
    # Stock Far sometimes connects the lower front of the suit to the
    # underside hem, interpolating downward normals halfway up the abdomen.
    # Move the entire fan (including split corners) onto the corresponding
    # OUTER Near rim, not just one edge. No new positions or T-junctions.
    v, hi, lo = base[UNDER]
    p, n = v['p'], v['n']
    tri = lo.reshape(-1, 3)
    candidates = np.unique(tri[p[tri, 1].max(1) > -.422])
    for j in candidates:
        if p[j, 1] > -.428 or n[j, 1] > -.75 or p[j, 2] > -.075:
            continue
        ds = np.linalg.norm(p-p[j], axis=1)
        outer = np.where((ds < .0033) & (n[:, 1] > -.45) & (n[:, 2] < -.25))[0]
        if len(outer):
            tri[ds[tri] < 1e-6] = outer[np.argmin(ds[outer])]
    a, b, c = p[tri].transpose(1, 0, 2)
    valid = np.linalg.norm(np.cross(b-a, c-a), axis=1) > 1e-12
    base[UNDER] = v, hi, tri[valid].ravel()


class Fit:
    """Cast rays from inside the garment. Interpolate the rig on the first
    layer hit to avoid transferring weights from a nearby arm or armpit."""
    def __init__(self, base):
        v, ix, _ = base[UNDER]
        self.p = v['p'].astype(float) * 1000
        self.w = np.zeros((len(v), 9))
        for k in range(4):
            np.add.at(self.w, (np.arange(len(v)), v['bi'][:, k]), v['bw'][:, k] / 255.)
        self.ix = ix.reshape(-1, 3)
        a, b, c = self.p[self.ix].transpose(1, 0, 2)
        self.a = a
        self.n = np.cross(b-a, c-a)
        n2 = np.maximum(np.sum(self.n**2, 1)[:, None], 1e-15)
        self.u = np.cross(c-a, self.n) / n2
        self.v = np.cross(self.n, b-a) / n2
        self.cache = {}

    def ray(self, p, d):
        key = tuple(p) + tuple(d)
        if key in self.cache:
            return self.cache[key]
        denom = self.n @ d
        ids = np.flatnonzero(denom > 1e-6)
        a = self.a[ids] - p
        t = (a * self.n[ids]).sum(1) / denom[ids]
        delta = t[:, None]*d - a
        u = (delta*self.u[ids]).sum(1)
        v = (delta*self.v[ids]).sum(1)
        valid = (t>0) & (u>=-1e-7) & (v>=-1e-7) & (u+v<=1.0000001)
        if not valid.any():
            raise ValueError('ray missed suit', p, d)
        j = np.argmin(np.where(valid, t, np.inf))
        w = np.array([1-u[j]-v[j], u[j], v[j]]) @ self.w[self.ix[ids[j]]]
        hit = p + t[j]*d, w
        self.cache[key] = hit
        return hit


class Model:
    """Near strips with explicit Far stations. Every Far triangle addresses
    vertices from its own Near section, including split normals at creases."""
    def __init__(self, base):
        fix_hem(base)
        self.base = base
        self.parts = [[] for k in MATS]
        self.bridges = []
        self.dtype = base[SKIN][0].dtype

    def part(self, key, points, tri, low, uv, normals=None, ao=1):
        p, w = points[:, :3], points[:, 3:]
        t = np.asarray(tri, dtype=int).reshape(-1, 3)
        if normals is None:
            normals = np.zeros_like(p)
            a, b, c = p[t].transpose(1, 0, 2)
            n = unit(np.cross(b-a, c-a))
            for i in range(3):
                np.add.at(normals, t[:, i], n)
        v = np.zeros(len(p), dtype=self.dtype)
        v['p'], v['n'], v['u0'] = p*.001, unit(normals), uv
        v['c'] = 255
        v['c'][:, :3] = np.round(np.broadcast_to(ao, len(v))[:, None] * 255)
        ids = np.argsort(-w, axis=1)[:, :4]
        weights = np.take_along_axis(w, ids, axis=1)
        bw = np.clip(np.round(255 * weights / weights.sum(1, keepdims=True)), 0, 255)
        bw[:, 0] += 255 - bw.sum(1)
        v['bi'], v['bw'] = ids, bw
        self.parts[MATS.index(key)].append((v, t.ravel(), np.asarray(low, dtype=int).ravel()))
        return v

    def band(self, key, rows, orient, far=None, ao=1):
        """A two-column strip, split across its edges. Extend UV0 along it."""
        grid = np.asarray(rows)
        n = len(grid)
        u = np.r_[0., np.cumsum(np.linalg.norm(np.diff(grid[:, :, :3].mean(1), axis=0), axis=1))]
        uv = np.column_stack([np.repeat(u/u[-1], 2), np.tile([0., 1.], n)])
        def tris(r):
            r = np.arange(n)[r] if isinstance(r, slice) else np.asarray(r, int) % n
            a, b = 2 * r[:-1], 2 * r[1:]
            return np.stack([a, b, b+1, a, b+1, a+1], 1).reshape(-1, 3)[:, ::orient]
        pts = grid.reshape(-1, 12)
        hi = tris(slice(None))
        return self.part(key, pts, hi, tris(far or []), uv, ao=ao)

    def strip(self, rows, keys, orient, far, coarse=(), ao=None):
        """Far may bridge several adjacent bevels of the same material."""
        g = np.asarray(rows)
        bands = [self.band(k, g[:, i:i+2], orient, ao=1 if ao is None else ao[i])
                 for i, k in enumerate(keys)]
        r = np.asarray(far, int) % len(g)
        for a, b in coarse:
            assert keys[a] == keys[b-1]
            # The vertex records belong to the two outer edges of these bevels.
            self.bridges.append((MATS.index(keys[a]), bands[a], bands[b-1], r, orient))

    def save(self, name, out):
        V, I, L, sections, far, materials = [], [], [], [], [], []
        nv = ni = nl = 0
        for key, label in enumerate(MATS):
            parts = self.parts[key] if key not in self.base else [self.base[key]]
            start, low = ni, nl
            offsets = {}
            for v, high, coarse in parts:
                offsets[id(v)] = nv
                V.append(v)
                I.append(high + nv)
                L.append(coarse + nv)
                ni += len(high)
                nl += len(coarse)
                nv += len(v)
            for material, v1, v2, r, orient in self.bridges:
                if key != material:
                    continue
                a, b = 2*r + offsets[id(v1)], 2*r+1 + offsets[id(v2)]
                inds = np.stack([a[:-1], a[1:], b[1:], a[:-1], b[1:], b[:-1]], 1)
                flat = inds.reshape(-1, 3)[:, ::orient].ravel()
                L.append(flat)
                nl += len(flat)
            sections.append((start, ni-start, key))
            far.append((low, nl-low))
            m = stock.MATS[label].copy()
            gloss = {'plate': .66, 'plate_dk': .44, 'under': .13, 'edge': .09}.get(label, m['em'][3])
            materials.append((m['shader'], m['tint'], (0, 0, 0, gloss), 0, m['flags'], ''))
            print('%-9s %5d / %5d' % (label, (ni-start)//3, (nl-low)//3))
        print(name, nv, 'vertices', ni//3, '/', nl//3, 'triangles')
        limit = (10079, 4576) if name.endswith('_m') else (12067, 5196)
        assert ni//3 < limit[0] and nl//3 < min(limit[1], ni//6)
        assert nv < 65536
        v = np.concatenate(V)
        hi = np.concatenate(I).astype('<u4')
        lo = np.concatenate(L).astype('<u2')
        for (s, c, k), (f, n) in zip(sections, far):
            assert np.isin(lo[f:f+n], hi[s:s+c]).all()
        assert np.all(v['bw'].sum(1) == 255)
        assert np.isfinite(v['p']).all() and np.isfinite(v['u0']).all()
        # Stock has zero-area corners at the hidden garment seam. Test
        # all authored geometry independently of the retained base.
        hardware = hi[:sections[SKIN][0]].reshape(-1, 3)
        a, b, c = v['p'][hardware].transpose(1, 0, 2)
        n = np.cross(b-a, c-a)
        assert (np.linalg.norm(n, axis=1) > 1e-12).all()
        assert ((v['n'][hardware].mean(1) * n).sum(1) > 0).all()
        out.mkdir(parents=True, exist_ok=True)
        (out / (name + '.mdl')).write_bytes(mdl_bytes(3, v, hi, sections, materials))
        (out / (name + '.lod')).write_bytes(struct.pack('<4sII', b'SLOD', 2, len(sections)) +
            np.array(far, '<u4').tobytes() + struct.pack('<I', nl) + lo.tobytes())


def read_parts():
    _, prims = read_glb(HERE / 'parts.glb')
    # Bob maps (x, y, z) to glTF (x, z, -y). Reconstruct the authored die in mm.
    for prim in prims:
        prim['xyz'] = np.round(prim['pos'][:, [0, 2, 1]] * (1000, -1000, 1000), 5)
    parts = {p['node']: p for p in prims}
    rib = parts['ribGauge']['xyz']
    profile = np.unique(rib[:, [0, 2]], axis=0)
    profile[:, 0] -= (profile[:, 0].max()+profile[:, 0].min())/2
    # Start at the buried lower lip and traverse the outer steps.
    ang = np.arctan2(profile[:, 0], profile[:, 1] - 6)
    profile = profile[np.argsort(ang)]
    assert len(profile) == 10 and np.all(profile[[0, -1], 1] < 0)
    return parts, profile


def plane_uv(points, normal):
    uv = np.delete(points, np.argmax(np.abs(normal)), axis=1)
    return (uv-uv.min(0)) / np.maximum(np.ptp(uv, axis=0), 1e-8)


class Frame:
    def __init__(self, sex, m, parts):
        self.sex = sex
        self.mesh = m
        self.fit = Fit(m.base)
        self.parts, self.die = parts
        self.scale = 1 if sex == 'm' else .82
        self.joints = {k: v*1000 for k, v in stock.joints(sex).items()}

    def chest(self, x, y, h, front=True):
        d = FWD if front else -FWD
        p, w = self.fit.ray(np.array([x, y, 0.]), d)
        return np.r_[p+d*h, w]

    def ribs(self):
        # Distinct paths for upper arc, mid ribs and flank. Each root slips
        # under the breastbone, the tip sweeps back round the rib cage.
        m = self.mesh
        # Taper the upper arc where the wrist passes the outer ribs.
        sweep = [53, 48, 59, 75, 82, 54] if self.sex == 'm' else [56, 53, 66, 75, 82, 86]
        pitch = [34, 39, 41, 40, 38, 32]
        path = [0, .12, .24, .38, .52, .64, .76, .88, .965, 1]
        for side in (-1, 1):
            for k in range(6):
                y0 = -29 - k*43
                origin = 14*self.scale
                root = self.chest(origin, y0, 0)
                a0 = np.arctan2(origin, -root[2])
                rows = []
                for t in path:
                    a = a0*(1-t) + np.radians(sweep[k])*t
                    d = np.array([side*np.sin(a), 0, -np.cos(a)])
                    y = y0 - pitch[k] * (.25*t + .75*t**2) + 5 * max(0, 1-abs(t-.24)/.24)
                    p, w = self.fit.ray(UP*y, d)
                    q1, _ = self.fit.ray(UP*(y-10), d)
                    q2, _ = self.fit.ray(UP*(y+10), d)
                    slope = (q2-q1) / 20
                    height = (1.12 - .245*t - .37*max((t-.88)/.12, 0)) * (1.05-k*.038)
                    # Skew the last two stations to clip the ends on a bias.
                    tangent = np.array([side*np.cos(a), 0, np.sin(a)])
                    pts = []
                    for z, h in self.die:
                        if k == 0 and self.sex == "m":
                            h *= .54 + .46 * min(1, t/.24)
                        r = p + slope * z*height + d * h*(1-.29*t**3-.26*max(0, 1-t/.12))
                        r += tangent * z * (.58*max(0, (t-.76)/.24))
                        pts.append(np.r_[r, w])
                    rows.append(pts)
                # profile ordered bottom to top. tangent × up faces the back.
                stations = [0, 2, 4, 6, 7, 9] if self.sex == 'm' else [0, 2, 3, 4, 5, 6, 7, 8, 9]
                m.strip(rows, ['edge', 'plate', 'plate', 'plate', 'plate', 'edge', 'plate', 'plate', 'edge'],
                        -side, stations, [(0, 1), (1, 4), (4, 8), (8, 9)],
                        [.75, .45, .70, .94, 1, .9, .51, .92, .73])
                self.cap(rows[-1], side, 'edge')

    def cap(self, pts, orient, key, far=False):
        p = np.array(pts)
        center = np.mean(p, axis=0)
        if key == 'edge' and len(p) == 7:
            # The inboard ends of the back plates are concave. Pull the
            # fan center toward the hidden base so all faces wind together.
            center = .7*center + .15*(p[0] + p[-1])
        index = np.arange(len(p))
        verts = np.vstack([p, center])
        tris = np.column_stack([index, np.roll(index, -1), np.full(len(index), len(p))])[:, ::orient]
        a, b, c = verts[tris, :3].transpose(1, 0, 2)
        normal = unit(np.cross(b-a, c-a).sum(0))
        uv = plane_uv(verts[:, :3], normal)
        self.mesh.part(key, verts, tris, tris if far else [], uv, np.tile(normal, (len(verts), 1)))

    def lamp(self, rows, orient, stations, depth):
        """Closed lightbox returns, joined at the same vertices in both LODs."""
        self.mesh.band('glow', rows, orient, stations)
        points = np.asarray(rows)
        for j, sign in ((0, -orient), (1, orient)):
            line = points[:, j]
            back = line.copy()
            back[:, 2] += depth
            self.mesh.band('edge', np.stack((line, back), 1), sign, stations, ao=.61)
        for i, sign in ((0, orient), (-1, -orient)):
            line = points[i]
            back = line.copy()
            back[:, 2] += depth
            self.mesh.band('edge', np.stack((line, back), 1), sign, [0, 1], ao=.61)

    def breastbone(self):
        m = self.mesh
        # Three-sided central casting, graphite sleeves where the six ribs
        # terminate. The cross-head at the top tapers down to the abdomen.
        path = [(0, 15), (-12, 27), (-28, 28), (-47, 21), (-74, 19), (-95, 23), (-111, 24),
                (-133, 24), (-155, 23), (-177, 21), (-201, 20), (-221, 20), (-243, 22), (-261, 16), (-275, 6)]
        rows = []
        for y, b in path:
            z = 26 + (6 if self.sex == 'f' and -177<=y<=-95 else 0)
            # Tuck the upper lip under the chin at full downward pitch.
            if self.sex == "m":
                z -= 11 * np.clip((y + 74) / 46, 0, 1)
            center = self.chest(0, y, z)
            sections = [(-1.35, -z-3), (-1.35, -6), (-1, -6), (-.78, -2), (0, 0),
                        (.78, -2), (1, -6), (1.35, -6), (1.35, -z-3)]
            rows.append([center + np.r_[b*x, 0, -h, np.zeros(9)] for x, h in sections])
        m.strip(rows, ['edge', 'plate_dk', 'plate', 'plate', 'plate', 'plate', 'plate_dk', 'edge'], -1,
                [0, 2, 5, 7, 9, 11, 13, 14], [(0, 1), (1, 2), (2, 3), (3, 5), (5, 6), (6, 7), (7, 8)],
                [.52, .78, .62, .86, .92, .55, .78, .52])
        self.cap(rows[0], 1, 'edge')
        self.cap(rows[-1], -1, 'edge')
        # A through-cut Bob bezel above a recessed light.
        p = self.parts['inspection']
        cube = p['xyz']
        for i in p['idx'].reshape(-1, 3):
            shape = cube[i]
            if shape[:, 2].max() < 1:
                continue
            pts = np.array([self.chest(x*1.13, y-129,
                                       (26 if self.sex == 'f' else 20) + h*2.1) for x, y, h in shape])
            normal = np.cross(shape[1]-shape[0], shape[2]-shape[0])
            uv = plane_uv(shape, normal)
            m.part('plate_dk', pts, [0, 2, 1], [0, 2, 1] if abs(shape[:, 0].mean())<10 else [], uv)
        windows = []
        for y, width in [(-109, 5), (-114, 8), (-136, 8), (-146, 2)]:
            windows.append([self.chest(side*width, y, (36 if self.sex == 'f' else 30)) for side in (-1, 1)])
        self.lamp(windows, -1, [0, 1, 2, 3], 14)
        for side in (-1, 1):
            # A bank of four discrete emitters either side of the casting.
            # No all-torso clipping mask or hidden emissive backfaces.
            for k in range(1, 5):
                y = -29-43*k+22
                rows = []
                for x, dy, breadth in ((27, 0, 5), (35, 1, 7), (48, 4, 6), (54, 5, 3)):
                    xx = side*(x if self.sex == 'm' else x*.93)
                    rows.append([self.chest(xx, y+dy+a*breadth, 9) for a in (-1, 1)])
                self.lamp(rows, -side, [0, 2, 3], 11)
            for index, (top, bottom, span) in enumerate([(-277, -393, 8), (-267, -295, 14), (-362, -400, 14)]):
                rows = []
                for y in np.linspace(top, bottom, 4):
                    x = side*(45+(y+290)*.065)*self.scale
                    h = 13 if index == 0 else 18
                    rows.append([self.chest(x+span*b, y, d)
                                 for b, d in [(-1, -2), (-1, h-4), (-.65, h), (.65, h), (1, h-4), (1, -2)]])
                key = 'plate_dk' if index else 'plate'
                m.strip(rows,['edge', key, key, key, 'edge'], -1,[0, 2, 3],[(0, 1), (1, 4), (4, 5)],
                        [.68, .65, 1, .7, .6])
                self.cap(rows[0], 1, 'edge')
                self.cap(rows[-1], -1, 'edge')

    def back(self):
        m = self.mesh
        for k in range(9):
            h = 19-k*.65
            span = 29-k*1.15
            rows = []
            y = -8-k*38
            for dy, width in [(0, .8), (-5, 1), (-18, 1), (-28, .65)]:
                rows.append([self.chest(x*width*span, y+dy-4*(1-abs(x)), z, False)
                             for x, z in [(-1, -3), (-1, h-4), (-.7, h), (0, h+2), (.7, h), (1, h-4), (1, -3)]])
            m.strip(rows,['edge']+['plate']*4+['edge'], 1,[0, 2, 3],[(0, 1), (1, 5), (5, 6)],
                    [1, .52, .92, .95, .6, .8])
            self.cap(rows[0], -1, 'edge')
            self.cap(rows[-1], 1, 'edge')
            if k in (1, 2, 3, 4):
                rows = [[self.chest(x, y-dy, 9, False) for x in (-9, 9)] for dy in (32, 38)]
                self.lamp(rows, 1, [0, 1], -12)
        for side in (-1, 1):
            for j in range(3):
                rows = []
                for x, z, b in [(29, 0, 28), (42, 3, 32), (67, 12, 32), (91, 26, 30), (115, 43, 27), (141, 44, 22), (154, 51, 13)]:
                    y = -91+z - j*62
                    xx = side*(x-6*j)*self.scale
                    rows.append([self.chest(xx, y+a*b, d, False) for a, d in
                                 [(-1, -1), (-.93, 9), (-.65, 13), (.6, 14), (.9, 17), (1, 11), (1, -2)]])
                m.strip(rows, ['edge', 'plate_dk', 'plate_dk', 'plate_dk', 'plate', 'edge'], side,
                        [0, 2, 4, 6],[(0, 1), (1, 4), (4, 5), (5, 6)],
                        [.55, .4, .86, 1, .82, .69])
                self.cap(rows[0], side, 'edge')
                self.cap(rows[-1], -side, 'edge')

    def limbs(self):
        m = self.mesh
        for i, side in enumerate((-1, 1)):
            for upper in (True, False):
                a, b = ('sh', 'el') if upper else ('el', 'wr')
                org, end = self.joints[a][i], self.joints[b][i]
                d = unit(end-org)
                back = side * unit(np.cross(d, UP))
                up = side * unit(np.cross(back, d))
                length = np.linalg.norm(end-org)

                def arm(t, theta, h):
                    phi = np.radians(theta)
                    n = np.sin(phi)*back + np.cos(phi)*up
                    p, w = self.fit.ray(org+t*(end-org), n)
                    return np.r_[p+n*h, w]

                # Two sliding rails. Staggered sockets stay clear of the bend.
                start, stop = (.39 if self.sex == 'm' else .32, .759) if upper else (.345, .73 if self.sex == 'm' else .69)
                for angle in (-13.0 if upper else -42, 46):
                    rows = []
                    for f, w in [(0, 9), (.12, 14), (.36, 13), (.48, 10), (.66, 10), (.87, 10), (1, 14)]:
                        t = start + f*(stop-start)
                        rows.append([arm(t, angle+x*w, z*.78 if upper else z)
                                     for x, z in [(-1, -1), (-1, 9), (-.62, 13), (.62, 13), (1, 9), (1, -1)]])
                    m.strip(rows, ['edge', 'plate', 'plate', 'plate', 'edge'], -side,
                            [0, 2, 4, 6], [(0, 1), (1, 4), (4, 5)],[.55, .64, 1, .71, .55])
                    self.cap(rows[0], side, 'edge')
                    self.cap(rows[-1], -side, 'edge')
                # Light is only the central stripe, set between opaque cheeks.
                t = .805 if upper else (.78 if self.sex == 'm' else .74)
                lift = 2 if upper else 0
                # An open clasp on the upper arm leaves the inside of the
                # elbow free during a reach. Leave the inner wrist open, too.
                angles = np.linspace(-28, 228, 19) if upper else np.linspace(-90, 116, 15)
                profile = [(-13, -2), (-11, 10), (-3.5, 8), (3.5, 8), (10, 10), (12, -2)]
                width = .85 if not upper and self.sex == 'f' else 1
                rise = .8 if not upper and self.sex == 'f' else 1
                rows = [[arm(t+x*width/length, angle, z*rise + (lift if z>0 else 0)) for x, z in profile]
                        for angle in angles]
                m.strip(rows, ['edge', 'plate_dk', 'glow', 'plate_dk', 'edge'], side,
                        list(range(len(angles))), [(i, i+1) for i in range(5)])
                self.cap(rows[0], side, 'edge', True)
                self.cap(rows[-1], -side, 'edge', True)
                if not upper:
                    continue
                # Rotating dark shoulder cup. The seal is the revolved Bob
                # race, bent around the cup, with the hidden underside removed.
                k = 1 if self.sex == 'm' else .76
                def pivot(x, y, z):
                    width, bearing, height, offset = (.80, -34, .55, .295) if self.sex == 'm' else (.82, -34, .50, .235)
                    yaw = .80 if self.sex == 'm' else .88
                    return arm(offset+k*x*width/length, bearing+y*yaw*width, z*height)
                rows = []
                for phi in np.linspace(0, 2*np.pi, 17):
                    rows.append([pivot(r*np.cos(phi), r*np.sin(phi), h) for r, h in
                                 [(54, -2), (52, 6), (43, 11), (32, 14), (20, 14), (10, 17)]])
                m.strip(rows,['edge']+['plate_dk']*4, -side,
                        list(range(17)),[(0, 1), (1, 4), (4, 5)],[.7, .80, 1, .76, .69])
                self.cap(np.array(rows[:-1])[:, -1], -side, 'glow', True)
                ring = self.parts['race']
                raw = ring['xyz'].copy()
                raw[:, 0] -= (raw[:, 0].max()+raw[:, 0].min())/2
                for tri in ring['idx'].reshape(-1, 3):
                    q = raw[tri]
                    if q[:, 2].max()<.1:
                        continue
                    verts = np.array([pivot(x*1.26, y*1.26, 11+z*1.5) for x, y, z in q])
                    n = np.cross(q[1]-q[0], q[2]-q[0])
                    uv = plane_uv(q, n)
                    indices = [0, 2, 1] if side == 1 else [0, 1, 2]
                    # Far keeps the face and outer wall, eliding the inner step.
                    keep = abs(n[2]) > 0 or (q[:, 0]**2+q[:, 1]**2).mean() > 400
                    m.part('plate', verts, indices, indices if keep else [], uv)


def build(sex, parts, out):
    m = Model(load_base(sex))
    frame = Frame(sex, m, parts)
    frame.ribs()
    frame.breastbone()
    frame.back()
    frame.limbs()
    name = 'av_top_22_' + sex
    m.save(name, out)
    return out / (name+'.mdl')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bob', help='Bob executable to regenerate parts.glb from parts.pipe')
    parser.add_argument('--out', type=Path, default=ROOT/'app'/'assets_open')
    parser.add_argument('--blender', default='blender')
    args = parser.parse_args()
    if args.bob:
        bob = str(Path(args.bob).resolve()) if Path(args.bob).is_file() else args.bob
        subprocess.run([bob, 'eval', '--scene', '--out', 'parts.glb', 'parts.pipe'],
                       check=True, cwd=HERE)
    parts = read_parts()
    paths = [build(sex, parts, args.out.resolve()) for sex in 'mf']
    subprocess.run([args.blender, '-b', '--factory-startup', '--python-exit-code', '1',
                    '-P', HERE / 'occlusion.py', '--', Path(stock.ROOT) / 'tools', *paths], check=True)


if __name__ == '__main__':
    main()
