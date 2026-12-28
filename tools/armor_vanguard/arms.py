"""Vanguard shoulder plates, flexible yokes and vambraces.

Both folded sections come from arms.glb compiled with
    bob eval --scene --out arms.glb arms.pipe
Distances are millimetres. The axial coordinate t is a fraction of the bone
length, with angle in degrees going from the top of a sleeve to its front.
"""
from pathlib import Path

import numpy as np
from build_sentinel import joints
from glb import read_glb


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-10)


class Arm:
    """Sweep a folded profile along cross sections of the skinned sleeve."""
    def __init__(self, v, side, fore):
        self.v = v
        self.side = side
        self.sign = s = 2*side-1
        self.female = v.sex == 'f'
        self.fore = fore
        rig = joints(v.sex)
        names = ('el', 'wr') if fore else ('sh', 'el')
        a, b = (rig[name][side]*1000 for name in names)
        self.origin, self.axis = a, b-a
        self.front = unit(np.cross([0, 1, 0], self.axis))*s
        self.up = unit(np.cross(self.axis, self.front))*s
        fc = v.near[0]
        keep = (v.p[fc, 0]*s).max(1)>90
        if fore:
            keep &= v.w[fc, 5+side].max(1)>.25
        self.tri = tri = fc[keep]
        self.a, b, c = v.p[tri].transpose(1, 0, 2)
        self.e, self.f = b-self.a, c-self.a
        self.n = np.cross(self.e, self.f)

    def hit(self, t, angle):
        t, angle = np.broadcast_arrays(t, angle)
        start = self.origin + self.axis * t.ravel()[:, None]
        theta = np.radians(angle.ravel()[:, None])
        d = self.front * np.sin(theta) + self.up * np.cos(theta)
        # Positive, outward crossings only. Barycentric coordinates supply all
        # nine stock joint weights on the same triangle as the contact point.
        diff = start[:, None]-self.a
        den = (self.n*d[:, None]).sum(2)
        inv = 1/np.maximum(den, 1e-10)
        cross = np.cross(diff, d[:, None])
        u = -(cross*self.f).sum(2)*inv
        w = (cross*self.e).sum(2)*inv
        radius = -(diff*self.n).sum(2)*inv
        valid = (den>1e-9)&(u>=-1e-6)&(w>=-1e-6)&(w+u<=1.000001)&(radius>1)
        r = np.where(valid, radius, np.inf)
        k = np.arange(len(start)), r.argmin(1)
        mix = np.stack([1-u[k]-w[k], u[k], w[k]], 1)
        weights = (self.v.w[self.tri[k[1]]]*mix[..., None]).sum(1)
        return start, d, r[k], weights

    def sweep(self, t, angle, h, rows, cols, panels):
        t, angle, h = np.broadcast_arrays(t, angle, h)
        start, d, r, w = self.hit(t, angle)
        assert np.all((r > 1) & (r < 125))
        if not self.fore:
            # Balance deltoid and clavicle rotation at the crown on each cut.
            share = w[:, 3+self.side]*(.045 if self.female else -.009)
            w[:, 3+self.side] -= share
            w[:, 7+self.side] += share
        base = start + d*r[:, None]
        xyz = base + d*h.reshape(-1, 1)
        idx = np.arange(t.size).reshape(t.shape)
        uv = np.stack(np.indices(t.shape), -1).reshape(-1, 2)/(np.array(t.shape)-1)

        def cells(ii, jj):
            q = idx[np.ix_(ii, jj)]
            a, b, c, e = q[:-1, :-1], q[1:, :-1], q[1:, 1:], q[:-1, 1:]
            return np.stack([a, b, c, a, c, e], -1).reshape(-1,3)[:, ::self.sign]

        for i, j, a, b, material in panels:
            rlo = [k for k in rows if i <= k <= j]
            clo = [k for k in cols if a <= k <= b]
            assert rlo[0]==i and rlo[-1]==j and clo[0]==a and clo[-1]==b
            near = cells(range(i,j+1),range(a,b+1))
            far = cells(rlo,clo)
            ids = np.unique(near)
            verts = self.v.add(material, xyz[ids], w[ids], np.searchsorted(ids,near),
                               np.searchsorted(ids,far), uv=uv[ids])
            # A small enamel badge sits between the folded edges on the crown.
            if material == 'plate' and i == 2 and j == 6 and not self.fore:
                u, v = uv[ids].T
                verts['u0'] = np.column_stack((117+164*v, 316+44*(u*(len(t)-1)-2)/4))/512

        # Turn both open edges into the sleeve. Each LOD connects the same
        # three tabs. The small front clip closes directly between its roots.
        for col, orient in ((0, -self.sign), (-1, self.sign)):
            edge = idx[:, col]
            if len(edge) == 6:
                faces = np.array([[0,1,2], [0,2,5], [5,2,3], [5,3,4]])[:, ::orient]
                self.v.add('dark', xyz[edge], w[edge], faces, faces)
                continue

            assert len(edge) == 14
            tabs = edge[[4,8,11] if self.fore else [3,6,10]]
            breaks = (0,5,10,13) if self.fore else (0,4,8,13)
            q = np.vstack((xyz[edge], base[tabs]-d[tabs]*5))
            skin = np.vstack((w[edge], w[tabs]))

            def cap(path):
                tri = []
                for foot, (a, b) in enumerate(zip(breaks, breaks[1:]), len(edge)):
                    section = [j for j in path if a <= j <= b]
                    tri.extend((u,v,foot) for u,v in zip(section, section[1:]))
                    if foot > len(edge):
                        tri.append((foot-1,a,foot))
                return np.asarray(tri)[:, ::orient]

            self.v.add('dark', q, skin, cap(range(len(edge))), cap(rows))

    def shoulder(self, profile):
        x, h = profile.T[:, :, None]
        u = (x-x.min())/np.ptp(x)
        # Sweep back from the path of a raised fist. The trailing course
        # broadens over the outside of the upper arm.
        if self.female:
            outer = 7+70*np.clip((u-.53)/.31, 0, 1)
        else:
            outer = -31+31*np.clip((u-.58)/.40, 0, 1)
        angle = -95+(95+outer)*np.linspace(0,1,12)[None,:]
        sweep = abs(angle)/100
        if self.female:
            start = -.184+.14*sweep**2
            end = .405-.098*sweep**2
            lift = .832+.15*sweep
        else:
            start = -.252+.17*sweep**2
            end = .173+.13*np.clip((-angle-15)/47,0,1)-.045*sweep**2
            lift = (1.12-.49*np.clip((angle+52)/47,0,1)
                    +.19*np.clip((.25-u)/.21,0,1)+.05*np.clip((u-.82)/.12,0,1))
        t = start+(end-start)*u+.045*np.sin(np.pi*u)*(.5-sweep)
        self.sweep(t, angle, h*lift, [0,1,2,4,6,7,8,9,11,12,13], [0,2,4,6,7,9,11], [
            (0,1,0,11,'dark'), (1,2,0,11,'trim'), (2,6,0,11,'plate'),
            (6,7,0,11,'trim'), (7,8,0,11,'dark'), (8,9,0,7,'dark'),
            (8,9,7,9,'light'), (8,9,9,11,'dark'), (9,11,0,11,'plate'),
            (11,12,0,11,'trim'), (12,13,0,11,'dark')])

        if not self.female:
            # An independent cheek clip clears the larger deltoid at full draw.
            a = np.array([[7,15,24,32,39,45]])
            t0 = np.array([[.141,.145,.15,.16,.167,.176]])
            t1 = np.array([[.188,.215,.236,.255,.257,.241]])
            u = np.array([[0,.03,.19,.82,.97,1]]).T
            t = t0+u*(t1-t0)
            h = np.array([[-3,8,12,12,8,-3]]).T
            self.sweep(t,a,h,[0,1,2,3,4,5],[0,1,2,4,5],[
                (0,1,0,5,'dark'),(1,2,0,5,'trim'),(2,3,0,5,'plate'),
                (3,4,0,5,'trim'),(4,5,0,5,'dark')])

    def vambrace(self, profile):
        x, h = profile.T[:, :, None]
        angle = np.array([[-100,-89,-78,-67,-56,-42,-32,-16,0,16,27,36,44,51,57]])
        arc = np.sin(np.radians(angle))
        # Shorten the inner end towards the bend of the elbow and stop the
        # cuff below the sport gauntlet. Keep the palm side open.
        start = (.255+(.16 if self.female else .23)*np.maximum(arc,0)
                 +.066*np.maximum(-np.cos(np.radians(angle)),0))
        u = np.broadcast_to(x/x.max(), (len(x), angle.size))
        # Fold a level luminous chevron into each ridge between the two rails.
        inset = np.clip(np.abs(angle)/32,0,1)
        marks = np.array([[.306,.356,.409,.485,.529]]).T-.081*inset
        u = np.vstack((u[:3], marks, u[4:]))
        t = start+(.813-start)*u
        ridge = np.array([[0,0,0,0,0,1,4,6,7,6,4,1,0,0,0]])
        h = np.interp(u,x.ravel()/x.max(),h.ravel())
        h = h*(.9 if self.female else 1)+np.sin(np.pi*u)*ridge
        h = h+np.where(h>0,2+np.abs(np.cos(np.radians(angle)))+2*np.maximum(-arc,0),0)
        h[4:6,6:11]-=1.6
        self.sweep(t, angle, h, [0,1,2,3,4,5,6,7,8,10,13], [0,1,3,5,6,8,10,11,14], [
            (0,1,0,14,'dark'), (1,2,0,14,'trim'), (2,10,0,5,'plate'),
            (2,10,5,6,'trim'), (2,3,6,10,'plate'), (3,4,6,10,'trim'),
            (4,5,6,10,'light'), (5,6,6,10,'trim'), (6,7,6,10,'plate'),
            (7,8,6,10,'trim'), (8,10,6,10,'plate'), (2,10,10,11,'trim'),
            (2,10,11,14,'plate'), (10,13,0,14,'dark')])


def build(v):
    # Bob exports Y-up. Read both folded profiles along X in the die plane.
    _, parts = read_glb(Path(__file__).with_name('arms.glb'))
    profiles = {p['node']:np.unique(np.round(p['pos'][:, [0,2]]*(1000,-1000), 4), axis=0)
                for p in parts}
    profiles['vambrace'][:, 1] += 55
    for side in (0,1):
        v.group = 'shoulder'
        Arm(v, side, False).shoulder(profiles['shoulder'])
        v.group = 'vambrace'
        Arm(v, side, True).vambrace(profiles['vambrace'])


def decorate(atlas):
    """Pair the breastplate chevron with smaller enamel rank marks on the arm."""
    y,x = np.mgrid[:56,:180].astype(float)+.5
    ink = np.zeros((*x.shape,3))

    def fill(mask, accent=0, light=0, enamel=0):
        a = np.clip(mask+.5, 0, 1)[:,:,None]
        ink[:] = ink*(1-a) + np.array([accent,light,enamel])*a

    u = abs(x-100)
    sweep = y+.32*u
    fill(np.minimum(50-u,4-abs(sweep-30)),.96)
    fill(np.minimum(37-u,2-abs(sweep-38)),.85)
    fill(np.minimum(21-u,1.9-abs(sweep-30)),.12,.9)
    fill(np.minimum(43-u,1.1-abs(sweep-24)),.14,0,.8)
    atlas[310:366,109:289,:3] = np.rint(ink*255).astype(np.uint8)

    y,x = np.mgrid[:194,:192].astype(float)+.5
    ink = np.zeros((*x.shape,3))
    # A flexible front yoke follows the deltoid through the throw.
    inset = x-36-.14*y-.42*np.maximum(y-78,0)
    base = 135-y-.30*abs(x-115)
    shell = np.minimum.reduce([inset,base,179-x, y-12])
    fill(shell,.57,0,.12)
    fill(shell-4,.12,0,.065)
    fill(shell-8,.74,0,.38)
    fill(shell-14,.85,0,.35)
    line = 95-y-.31*abs(x-110)
    fill(np.minimum(shell-6,8-abs(line)),.11)
    fill(np.minimum(shell-14,3-abs(line)),.95)
    fill(np.minimum(25-abs(x-112),2-abs(line)),.11,.67)
    fill(np.minimum(shell-5,1.3-abs(line+13)),.14)
    atlas[310:504,314:506,:3] = np.rint(ink*255).astype(np.uint8)


def yoke(raw, sex):
    """Mirror the shoulder cloth around the spine using the undeformed bind pose."""
    x,y,z = raw['p'].astype(float).T*1000
    u = (abs(x)-(78 if sex=='f' else 118))*(1.09 if sex=='f' else .92)
    v = 36-y-.19*np.minimum(z,0)+.34*np.maximum(z,0)
    if sex=='f':
        v *= .87
    # Compress the rest of the cloth into the unpainted border. UV0 is
    # generated from positions so a rebuild from installed files is identical.
    u = np.interp(u,[-145,28,179,445],[4,28,179,189])
    v = np.interp(v,[-64,15,143,550],[3,15,143,191])
    raw['u0'] = np.column_stack((314+u,310+v))/512
