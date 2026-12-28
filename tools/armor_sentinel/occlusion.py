"""Run inside Blender from build.py. Use the repository's deterministic
hemisphere tracer on the finished armor. A short radius picks up the
cast shadows at the rib roots, inset windows and sliding rails.
"""
from pathlib import Path
import sys
import numpy as np

args = sys.argv[sys.argv.index('--')+1:]
sys.dont_write_bytecode = True
sys.path.insert(0, args[0])
from bake_avatar_ao import bake, read, section_vertices


def apply(path):
    model = read(path)
    vertices = np.frombuffer(model['d'], np.uint8, model['nv']*52, 24).reshape(-1, 52)
    keep = section_vertices(model, lambda m: m['ch'] in (3, 4))
    # Start each time from the fitted undersuit's original shading, avoiding
    # cumulative darkening when rebuilding an already baked slot 22.
    under = model['secs'][-1]
    start, count, _ = under
    idx = np.unique(model['I'][start:start+count])
    vertices[idx, 40] = vertices[idx, 41]
    authored = vertices[:, 40].astype(float)
    # Degenerate trim corners inherited from the base have zero area.
    model['N'][np.linalg.norm(model['N'], axis=1) < .01] = (0, -1, 0)
    values = bake(model, [], dist=.032, rays=48, floor=.43, keep=keep)
    vertices[:, 40] = np.round(authored*values)
    path.write_bytes(model['d'])
    print(path.name, 'AO range', round(values.min(), 2), '..', round(values.max(), 2))


if __name__ == '__main__':
    for file in args[1:]:
        apply(Path(file))
