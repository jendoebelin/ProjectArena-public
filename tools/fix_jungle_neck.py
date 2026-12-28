"""JUNGLE FIELD SHIRT on a feminine body (av_top_25_f, astrobleem's tucked V-neck): its own skin at the neck was
modelled apart from the body, so it met the head's neck with a dark line and a lighter patch below it (the owner on MOJO,
2026-12-19: "the neckline looks weird"). This swaps the skin of the torso's middle strip (|x| < 0.12 m, the neck and the
V's opening; the joins under the shirt) for the JUNGLE CROP TOP's (av_top_26_f), which meets the head cleanly; the arms keep
its own. Run once on his file:  python -I tools/fix_jungle_neck.py -1 0.12  (in app/assets_open: writes av_top_25_f.mdl
there), then build/tools/make_lods.exe av_top_25_f.mdl and tools/build_jungle_kits.py.
"""
import struct, sys, numpy as np
import os
A=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'app', 'assets_open') + os.sep
T=float(sys.argv[1]); XW=float(sys.argv[2])
def rd(n):
    b=open(A+n+'.mdl','rb').read()
    ver,nv,ni,ns,nm=struct.unpack_from('<5I',b,4)
    V=b[24:24+nv*52]; I=np.frombuffer(b[24+nv*52:24+nv*52+ni*4],np.uint32).copy()
    so=24+nv*52+ni*4; S=[list(struct.unpack_from('<3I',b,so+12*i)) for i in range(ns)]
    M=b[so+12*ns:]; fl=[struct.unpack_from('<I',M,172*i+40)[0] for i in range(nm)]
    P=np.frombuffer(np.frombuffer(V,np.uint8).reshape(nv,52)[:,:12].tobytes(),np.float32).reshape(nv,3)
    return ver,V,I,S,M,fl,P
ver,V,I,S,M,fl,P=rd('av_top_25_f'); _,V2,I2,S2,M2,fl2,P2=rd('av_top_26_f')
def neck(tri,P):
    t=tri.reshape(-1,3); c=P[t].mean(1); return (c[:,1]>T)&(np.abs(c[:,0])<XW)
sk2=[s for s in S2 if fl2[s[2]]&0xF00==0x400][0]; t2=I2[sk2[0]:sk2[0]+sk2[1]].reshape(-1,3); t2=t2[neck(t2.ravel(),P2)]
u=np.unique(t2); remap=np.zeros(len(P2),np.int64); remap[u]=np.arange(len(u))
nv=len(V)//52; newV=V+b''.join(V2[o*52:o*52+52] for o in u); add=(remap[t2]+nv).astype(np.uint32).ravel()
idx=[]; secs=[]
for first,count,m in S:
    t=I[first:first+count]
    if fl[m]&0xF00==0x400:
        tt=t.reshape(-1,3); t=np.concatenate([tt[~neck(t,P)].ravel(),add])
    secs.append((sum(len(x) for x in idx),len(t),m)); idx.append(t)
I3=np.concatenate(idx)
open(A+'av_top_25_f.mdl','wb').write(b'SMDL'+struct.pack('<5I',ver,len(newV)//52,len(I3),len(secs),len(M)//172)+newV+I3.tobytes()+b''.join(struct.pack('<3I',*s) for s in secs)+M)
print('neck tris swapped in:',len(t2))

# Then its two-sided shirt (materials 0 and 1) one-sided: their inside, seen past the neck at the collar's corners, drew a
# dark speck there (the owner on MOJO, 2026-12-19, "a little bit more on the neck"); the shirt has no gap to see through
b=bytearray(open(A+'av_top_25_f.mdl','rb').read()); _,_,_,_,nm=struct.unpack_from('<5I',b,4); mo=len(b)-nm*172
for i in (0, 1):
    fl=struct.unpack_from('<I',b,mo+172*i+40)[0]; struct.pack_into('<I',b,mo+172*i+40,fl&~1)
open(A+'av_top_25_f.mdl','wb').write(bytes(b))
