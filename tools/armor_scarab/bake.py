"""Blender subprocess. Bake local shell occlusion with the existing avatar BVH baker."""
from pathlib import Path
import sys
sys.dont_write_bytecode = True

import numpy as np

tools, out = sys.argv[sys.argv.index('--')+1:]
sys.path.insert(0, tools)
import bake_avatar_ao as ao

for sex in 'mf':
    path = Path(out, f'av_top_21_{sex}.mdl')
    model = ao.read(path)
    color = np.frombuffer(model['d'], np.uint8, model['nv']*model['st'], 24).reshape(-1, model['st'])[:, 40]
    old = color.copy()
    # The stock liner, exposed skin and unlit traces keep their vertex colors.
    keep = np.ones(len(color), dtype=bool)
    for section in (0, 2, 3):
        first, count, _ = model['secs'][section]
        keep[model['I'][first:first+count]] = False
    values = ao.bake(model, [], dist=.024, rays=48, floor=.55, keep=keep)
    color[:] = np.rint(old * values).astype(np.uint8)
    path.write_bytes(model['d'])
    print(f'{path.name} shell AO baked on {(~keep).sum()} vertices')
