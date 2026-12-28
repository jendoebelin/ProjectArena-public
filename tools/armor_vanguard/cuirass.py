"""Form the front and rear shells over the weighted Vanguard liner."""
from pathlib import Path
import numpy as np
from glb import read_glb

HERE = Path(__file__).resolve().parent

class Surface:
    def __init__(self,v,section=0,far=False):
        self.v = v
        self.f = (v.far if far else v.near)[section]
        p = v.p[self.f]
        self.a = p[:,0]
        self.b = p[:,1]-p[:,0]
        self.c = p[:,2]-p[:,0]
        self.d = self.b[:,0]*self.c[:,1]-self.b[:,1]*self.c[:,0]

    def at(self, x, y, side=-1, soft=False):
        dx,dy=x-self.a[:,0],y-self.a[:,1]
        den = np.where(abs(self.d)>.000001,self.d,1)
        u = (dx*self.c[:,1]-dy*self.c[:,0])/den
        w = (dy*self.b[:,0]-dx*self.b[:,1])/den
        z = self.a[:,2] + self.b[:,2]*u + self.c[:,2]*w
        ok = (side*self.d>.000001) & (u>=-1e-6) & (w>=-1e-6) & (u+w<=1.000001) & (side*z>0)
        if not ok.any():
            if soft: return np.nan, None
            raise ValueError('point outside suit', x,y,side)
        i = np.argmax(np.where(ok,side*z,-np.inf))
        return side*z[i],np.array([1-u[i]-w[i],u[i],w[i]]) @ self.v.w[self.f[i]]


def quads(ids, rev=False):
    a,b,c,d = ids[:-1,:-1],ids[:-1,1:],ids[1:,1:],ids[1:,:-1]
    f = np.stack((a,b,c,a,c,d), axis=-1).reshape(-1,3)
    return f[:,::-1] if rev else f


def contour(ids):
    return np.r_[ids[0,:-1],ids[:-1,-1],ids[-1,:0:-1],ids[:0:-1,0]]


def join(i,j,rev=False):
    return quads(np.array([np.r_[i,i[0]],np.r_[j,j[0]]]),rev)


class Forge:
    def __init__(self, v):
        self.v = v
        self.body = Surface(v)
        self.far = Surface(v,far=True)
        self.fem = v.sex=='f'
        self.dies = read_glb(HERE/'crest.glb')[1]

    def under(self,x,y,side):
        z,w = self.body.at(x,y,side)
        zf,_ = self.far.at(x,y,side,True)
        return max(z,zf),w

    def canopy(self,x,y,side,section):
        z,w = self.under(x,y,side)
        dx = abs(x)
        if section=='front' and self.fem:
            # A single moulded bridge. The bottom turns back underneath
            # the chest instead of extending a convex hull down to the belt.
            t = [35,55,77,94,109,123,138,151,165,178,191,204,218,236,260]
            center = [80,95,115,133,154,171,183,187,189,187,183,174,167,164,162]
            ease = np.interp(-y,t,center)
            corner = np.interp(-y,[40,110,156,194,232,264],[.0016,.0009,.0004,.0006,.0018,.0023])
            shell = ease - corner*dx**2 - .009*max(dx-75,0)**2
            ramp = np.clip((dx-53)/27,0,1) * np.clip((144+y)/24,0,1)
            out = max(z+6.3,shell) + 6*ramp
        elif section=='front':
            out = z + 11 + 4*np.exp(-(dx/60)**2)
        elif section=='back':
            out = z + 10 + 5*np.exp(-(dx/48)**2)
        else:
            out = z + (12.8 if self.fem else 10)
        if section=='front':
            out += np.interp(-y,[55,85,115],[11,6,0])
        return np.r_[x,y,side*out,w]

    def panel(self, name, centers, widths, slopes, keep, nh, cols, side, bevel, edge='trim'):
        self.v.group = name
        rows=[]
        for i,(y,wide,dy) in enumerate(zip(centers,widths,slopes)):
            row=[]
            for u in np.linspace(-1,1,nh):
                row.append(self.canopy(u*wide, -y-dy*abs(u)**1.46, side,name))
            rows.append(row)
        rows = np.array(rows)
        grid = rows.reshape(-1,12)
        ids = np.arange(len(grid)).reshape(len(rows),nh)
        cut = ids[np.ix_(keep,cols)]
        hi = quads(ids,side>0)
        lo = quads(cut,side>0)
        uv = np.c_[.5+grid[:,0]/(2*max(widths)),(-grid[:,1]-25)/(310 if name=='back' else 245)]
        key = name
        if key=='fauld':
            uv = np.stack(np.meshgrid(np.linspace(0,1,nh),np.linspace(0,1,len(rows))),-1).reshape(-1,2)
        self.v.add(key,grid[:,:3],grid[:,3:],hi,lo,uv=uv)
        outline = contour(ids)
        rim = grid[outline]
        limit = {k:j for j,k in enumerate(outline)}
        farloop = np.array([limit[k] for k in contour(cut)])
        n = len(outline)
        first,second = [],[]
        for j,s in enumerate(rim):
            def outside(a,b):
                d = b[:2]-a[:2]
                return np.array([-d[1],d[0]])/np.linalg.norm(d)
            a = outside(rim[j-1],s)
            b = outside(s,rim[(j+1)%n])
            vec = (a+b)/max(1+a@b,.8)
            x,y = s[:2]+bevel*vec
            z,w = self.under(x,y,side)
            lip = self.canopy(x,y,side,name)
            lip[2] = side*max(z+(8 if name=='front' else 7.4),side*lip[2]-2.0)
            first.append(lip)
            raw,_ = self.body.at(x,y,side)
            second.append(np.r_[x,y,side*(raw-1.4),w])
        def band(key,a,b,val):
            p = np.vstack((a,b))
            r = np.arange(n)
            # A separate normal crease keeps the edge clean at both LODs.
            uv = np.c_[np.tile(r/n,2),np.repeat([0.,1.],n)]
            self.v.add(key,p[:,:3],p[:,3:],join(r,r+n,side<0),
                       join(farloop,farloop+n,side<0),uv=uv,ao=val)
        band(edge,rim,first,.88)
        band('dark',first,second,.78)
        return grid,hi,lo

    def badge(self, grid, hi, lo):
        # Seat Bob's bezel, lens and signal on the same triangulated surface.
        p = grid[:,:3]
        def project(x,y,tri):
            a,b,c = p[tri].transpose(1,0,2)
            q,r = b-a,c-a
            d = q[:,0]*r[:,1]-q[:,1]*r[:,0]
            u = ((x-a[:,0])*r[:,1]-(y-a[:,1])*r[:,0])/d
            t = ((y-a[:,1])*q[:,0]-(x-a[:,0])*q[:,1])/d
            w = np.stack([1-u-t,u,t],1)
            j = np.argmax(w.min(1))
            assert w[j].min()>-1.e-4
            return w[j] @ grid[tri[j]]
        self.v.group = 'crest'
        # A flat tangent seat keeps the signal readable through chest flex
        # and through the shoulder twist of an overhand throw.
        cy = -104 if self.fem else -102
        sample = np.array([project(x,y,level) for level in (hi,lo)
                           for x in (-24,0,24) for y in cy+np.arange(-17,18,4)])
        slope,intercept = np.polyfit(sample[:,1],sample[:,2],1)
        intercept += min(sample[:,2]-slope*sample[:,1]-intercept)-(1 if self.fem else 2.6)
        mount = project(0,cy,hi)[3:]
        for prim in self.dies:
            name = prim['node']
            ox,mat = {'escutcheon':(0,'trim'),'lens':(70,'dark'),'signal':(130,'light')}[name]
            raw = prim['pos'][:,[0,2,1]]*(1000,-1000,1000) - [ox,0,0]
            raw = np.round(raw,4)
            tri = prim['idx'].reshape(-1,3)
            a,b,c = raw[tri].transpose(1,0,2)
            fn = np.cross(b-a,c-a)
            front = fn[:,2]>1.e-5
            top = fn[:,2]>=-1.e-5
            pts = []
            for x,y,z in raw:
                y = y*.83 + cy
                u,v = project(x,y,hi),project(x,y,lo)
                if z<0:
                    u[2] = max(u[2],v[2])+3
                else:
                    u[2] = slope*y + intercept - z*1.8
                    u[3:] = mount
                pts.append(u)
            pts = np.array(pts)
            # Reflect the local relief into Arena's forward (-Z) direction.
            keep = front if name=='lens' else top
            uv = (raw[:,:2]-raw[:,:2].min(0))/np.ptp(raw[:,:2],axis=0)
            for j in np.flatnonzero(keep & ~front):
                uv[tri[j]] = [[0,0],[0,1],[1,0]]
            index = np.unique(tri[keep])
            self.v.add(mat,pts[index,:3],pts[index,3:],np.searchsorted(index,tri[keep,::-1]),
                       np.searchsorted(index,tri[keep,::-1]),uv=uv[index],ao=.95)

    def shape(self):
        if self.fem:
            y=[74,87,100,112,125,138,151,165,179,192,205,220,237,256]
            width=[62,77,85,93,97,101,103,106,108,109,107,104,100,94]
            shift=[22,19,16,13,10,6,4,2,0,-3,-5,-9,-14,-21]
            keep=[0,1,3,4,5,7,9,10,11,13]
        else:
            y=[70,85,100,116,132,148,168,191,213,236,256]
            width=[78,101,117,129,136,140,142,141,141,138,131]
            shift=[23,19,15,13,10,5,0,-3,-8,-14,-21]
            keep=[0,1,2,4,5,6,7,8,9,10]
        plate = self.panel('front',y,width,shift,keep,13,[0,1,3,5,6,7,9,11,12],-1,4.8)
        self.badge(*plate)
        for row in (0,1):
            width = ([88,91,86] if row==0 else [84,85,77]) if self.fem else ([119,123,116] if row==0 else [113,115,107])
            self.panel('fauld',[267+row*36,280+row*36,294+row*36],width,
                       [-21,-20,-22],[0,2],9,[0,1,2,4,6,7,8],-1,3.2,edge='trim')
        width=([60,82,92,97,102,102,99,92,85,78] if self.fem else
               [82,108,124,139,146,145,140,133,124,112])
        self.panel('back',[40,60,81,108,139,171,203,235,270,305],width,
                   [21,15,12,9,4,0,-4,-14,-22,-32],[0,2,4,6,8,9],11,[0,1,3,5,7,9,10],1,5)


def build(v):
    Forge(v).shape()
