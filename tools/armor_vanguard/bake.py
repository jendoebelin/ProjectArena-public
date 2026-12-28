"""Blender subprocess, called by build.py. Preserve the original skin,
then bake occlusion under the plates and around the hard edges."""
from pathlib import Path
import sys
import numpy as np

tools,out = sys.argv[sys.argv.index('--')+1:]
sys.dont_write_bytecode = True
sys.path.insert(0,tools)
import bake_avatar_ao as ao

for sex in 'mf':
    path = Path(out, 'av_top_2_'+sex+'.mdl')
    model = ao.read(path)
    color = np.frombuffer(model['d'],np.uint8,model['nv']*52,24).reshape(-1,52)
    keep = ao.section_vertices(model,lambda m: m['ch']==4)
    model['N'][np.linalg.norm(model['N'],axis=1)<.01] = (0,-1,0)
    # G stores the same unoccluded value even on a previous build.
    value = color[:,41].copy()
    skin = color[:,40].copy()
    shade = ao.bake(model,[],dist=.027,rays=48,floor=.48,keep=keep)
    color[:,40] = np.where(keep,skin,np.rint(value*shade))
    path.write_bytes(model['d'])
