"""Rebuild just Vanguard, slot 2. All construction units are millimetres."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys
import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(HERE), str(ROOT / 'tools')]
import preview_render as reader
from build_open_assets import mdl_bytes


def unit(a):
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1.e-12)


def lod(file):
    b = file.read_bytes()
    magic, ver, n = struct.unpack_from('<4sII', b)
    assert (magic, ver, n) == (b'SLOD', 2, 5)
    pairs = np.frombuffer(b, '<u4', 2*n, 12).reshape(-1, 2)
    idx = np.frombuffer(b, '<u2', offset=16+8*n).astype(int)
    return [idx[i:i+j].reshape(-1, 3) for i,j in pairs]


class Top:
    def __init__(self, sex, assets=ROOT/'app/assets_open'):
        self.sex = sex
        self.assets = Path(assets).resolve()
        self.name = 'av_top_2_' + sex
        reader.ASSETS = str(self.assets)
        verts, idx, seq, _ = reader.load_mdl(self.name)
        self.stock = verts
        self.p, self.n = verts['p'].astype(float)*1000, verts['n'].astype(float)
        self.w = np.zeros((len(verts), 9))
        for k in range(4):
            np.add.at(self.w, (np.arange(len(verts)), verts['bi'][:, k]), verts['bw'][:, k]/255.)
        self.near = [idx[i:i+j].astype(int).reshape(-1, 3) for i,j,m in seq]
        self.far = lod(self.assets/(self.name+'.lod'))
        # Rebuild from stock or from an installed copy. The stock cloth,
        # collar rim and exposed skin always precede any added hardware.
        for k,h,l in ([(0,2931,1129),(2,434,391),(4,561,200)] if sex=='m' else
                      [(0,3471,927),(2,444,404),(4,463,188)]):
            self.near[k] = self.near[k][:h]
            self.far[k] = self.far[k][:l]
            assert len(self.near[k]) == h and len(self.far[k]) == l
        self.parts = [[] for _ in seq]
        self.group = 'torso'

    def add(self, material, xyz, weights, faces, far, *, uv=None, normals=None, ao=1):
        section = {'plate':1, 'fauld':1, 'front':1, 'back':1, 'light':1, 'dark':2, 'trim':3}[material]
        p = np.asarray(xyz, float).reshape(-1,3)
        w = np.asarray(weights, float).reshape(-1,9)
        tri = np.asarray(faces, int).reshape(-1,3)
        low = np.asarray(far, int).reshape(-1,3)
        assert len(p) == len(w) and np.isin(low, tri).all()
        if normals is None:
            a,b,c = p[tri].transpose(1,0,2)
            normals = np.zeros_like(p)
            for i in range(3):
                np.add.at(normals, tri[:,i], unit(np.cross(b-a,c-a)))
        if uv is None:
            uv = (p - p.mean(0)) @ np.linalg.svd(p-p.mean(0), full_matrices=False)[2][:2].T
            uv = (uv-uv.min(0))/np.maximum(np.ptp(uv,axis=0),1.e-12)
        uv = np.asarray(uv).reshape(-1,2)
        if section == 1:
            # Island gutters and large constant regions stop a glowing lens
            # turning into a glowing breastplate at the distance mip levels.
            x,y,dx,dy = {'plate':(58,382,30,30), 'fauld':(121,446,156,48), 'front':(12,12,232,266),
                         'back':(268,12,232,266), 'light':(42,461,28,28)}[material]
            uv = (np.array([x,y])+uv*np.array([dx,dy]))/512.
        v = np.zeros(len(p),dtype=self.stock.dtype)
        v['p'],v['n'],v['u0'] = p*.001, unit(np.asarray(normals)), uv
        v['c'] = 255
        v['c'][:,:3] = np.clip(np.rint(np.broadcast_to(ao, (len(v),))[:,None]*255),0,255)
        ids = np.argsort(-w, axis=1)[:,:4]
        bw = np.maximum(np.take_along_axis(w, ids, axis=1),0)
        bw = np.rint(bw / bw.sum(1,keepdims=True)*255)
        bw[:,0] += 255-bw.sum(1)
        v['bi'],v['bw'] = ids,bw
        self.parts[section].append((v,tri,low,self.group,material))
        return v

    def write(self, dest, report=None):
        from surfaces import design
        import arms
        out = Path(dest)
        (out/'tex').mkdir(exist_ok=True,parents=True)
        verts, ind, low, spans, lods, log = [], [], [], [], [], []
        nv = nh = nl = 0
        for k in range(5):
            a,b = nh,nl
            blocks = self.parts[k].copy()
            if k in (0,2,4):
                h,l = self.near[k],self.far[k]
                vi = np.unique(h)
                assert np.isin(l,vi).all()
                raw = self.stock[vi].copy()
                if k==0:
                    arms.yoke(raw,self.sex)
                blocks.insert(0,(raw,np.searchsorted(vi,h),np.searchsorted(vi,l),'base','original'))
            for v,h,l,label,mat in blocks:
                log.append((k,(nh-a)//3,len(h),(nl-b)//3,len(l),label,mat))
                if label!='base':
                    assert (v['bw'].sum(1)==255).all()
                    for f in (h,l):
                        r,s,t = v['p'][f].transpose(1,0,2)
                        assert (np.linalg.norm(np.cross(s-r,t-r),axis=1)>1e-12).all(),(label,mat)
                verts.append(v)
                ind.append(h+nv)
                low.append(l+nv)
                nv += len(v)
                nh += h.size
                nl += l.size
            spans.append((a,nh-a,k))
            lods.append((b,nl-b))
        data = np.concatenate(verts)
        hi = np.concatenate(ind).astype('<u4').ravel()
        lo = np.concatenate(low).astype('<u2').ravel()
        assert nv<65536 and max(hi)<nv and max(lo)<nv
        assert np.isfinite(data['p']).all() and np.isfinite(data['n']).all()
        print(self.name,'vertices',nv,'Near',nh//3,'Far',nl//3,
              [(h//3,l//3) for (_,h,_),(_,l) in zip(spans,lods)])
        mask = 'open_design_vanguard_'+self.sex
        mats = [(0,(.035,.037,.042,1),(0,0,0,.25),0,64+32,''),
                (0,(1,1,1,1),(0,0,0,.47),0,256+32,''),
                (0,(.026,.031,.041,1),(0,0,0,.08),0,1,''),
                (0,(1,1,1,1),(0,0,0,.68),0,513,''),
                (0,(1,1,1,1),(0,0,0,.05),0,1024,'')]
        blob = bytearray(mdl_bytes(3,data,hi,spans,mats))
        for key in (0,1):
            offset = 24+nv*52+nh*4+12*len(spans)+172*key+108
            blob[offset:offset+64] = mask.encode().ljust(64,b'\0')
        (out/(self.name+'.mdl')).write_bytes(blob)
        (out/(self.name+'.lod')).write_bytes(struct.pack('<4sII', b'SLOD', 2, len(spans))+
            np.asarray(lods,'<u4').tobytes()+struct.pack('<I',nl)+lo.tobytes())
        design(out/'tex'/(mask+'.tex'), self.sex)
        if report:
            (report/('ranges_'+self.sex+'.json')).write_text(json.dumps(log))


def main():
    from neck import seal
    import arms, cuirass
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assets', type=Path, default=ROOT/'app/assets_open')
    parser.add_argument('--out', type=Path)
    parser.add_argument('--no-bake', action='store_true')
    parser.add_argument('--report', type=Path)
    parser.add_argument('--blender', default='blender')
    args = parser.parse_args()
    out = (args.out or args.assets).resolve()
    if args.report:
        args.report.mkdir(parents=True,exist_ok=True)
    for sex in 'mf':
        model = Top(sex,args.assets)
        seal(model)
        cuirass.build(model)
        arms.build(model)
        model.write(out,args.report)
    if not args.no_bake:
        subprocess.run([args.blender,'-b','--factory-startup','--python-exit-code','1','-P',
                        HERE/'bake.py','--',ROOT/'tools',out],check=True)


if __name__ == '__main__':
    main()
