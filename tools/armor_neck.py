"""Close the Far head joint of tops 21/22 against the stock Arena 0.3.32 faces.

Each head and top uses a different subset of the *same* Near ring. Bridge
each coarse chord to the union of those subsets. This preserves the exact
shared deformation and leaves Near, other skin triangles and all bind positions alone.
Also stop the Sentinel lining from shading the back of its Far collar
with the inside lip normals.
Run after both armor generators. Only the two pairs of .lod files change.
"""
from pathlib import Path
import argparse
import struct
import sys
import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import preview_render as reader


def read(name):
    v, idx, sections, _ = reader.load_mdl(name)
    near = [idx[a:a+n].reshape(-1, 3) for a, n, _ in sections]
    data = (Path(reader.ASSETS) / (name + '.lod')).read_bytes()
    sig, version, count = struct.unpack_from('<4sII', data)
    assert sig == b'SLOD' and version in (1, 2) and count == len(near)
    slices = np.frombuffer(data, '<u4', 2*count, 12).reshape(-1, 2)
    arr = np.frombuffer(data, '<u2' if version == 2 else '<u4', offset=16+8*count)
    far = [arr[a:a+n].reshape(-1, 3) for a, n in slices]
    return v['p'], near, far


def ring(p, tris):
    # Weld UV and normal splits only for finding the loop. Retain a real
    # vertex ID per position in the original section for the final indices.
    used = np.unique(tris)
    _, keep, ids = np.unique(np.rint(p[used]*1e6), axis=0, return_inverse=True, return_index=True)
    weld = np.zeros(len(p), int)
    weld[used] = used[keep][ids.ravel()]
    f = weld[tris]
    f = f[(f != np.roll(f, 1, axis=1)).all(axis=1)]
    pairs = np.sort(f[:, [0, 1, 1, 2, 2, 0]].reshape(-1, 2), axis=1)
    edges, multiplicity = np.unique(pairs, axis=0, return_counts=True)
    y = p[edges, 1]
    boundary = edges[(multiplicity == 1) & (y.min(1) > .05) & (y.max(1) < .11)]
    v, count = np.unique(boundary, return_counts=True)
    assert len(v) and (count == 2).all()
    return v, boundary


def liner(p, normal, near, far):
    # The stock reduction fans the inward-facing lip normals across the
    # shoulders. Use the existing *outer* crease at the top of these fans.
    # Join the fan edges back to the untouched inner lip, retaining the
    # original skin/lining seam exactly.
    vid = np.unique(near)
    ff = far.astype(int)
    changed = (p[ff, 1].min(1) < .040) & (p[ff, 1].max(1) > .043)
    idx = np.unique(ff[changed])
    idx = idx[p[idx, 1] > .043]
    table = np.arange(len(p))
    for i in idx:
        direction = p[i].copy()
        direction[1] = 0
        direction /= np.linalg.norm(direction)
        if normal[i] @ direction > .35:
            continue
        dist = np.linalg.norm(p[vid] - p[i], axis=1)
        sel = (dist < .0033) & (normal[vid] @ direction > .35)
        if sel.any():
            table[i] = vid[sel][np.argmin(dist[sel])]
    sides = {}
    for face in ff[changed]:
        for a, b in zip(face, np.roll(face, -1)):
            if a == table[a] and b == table[b]:
                continue
            key = tuple(sorted((tuple(p[a]), tuple(p[b]))))
            if key in sides:
                sides.pop(key)
            else:
                sides[key] = (a, b)
    ff[changed] = table[ff[changed]]
    border = []
    for a, b in sides.values():
        u, v = table[a], table[b]
        border.extend([[a, b, v], [a, v, u]])
    border = np.asarray(border, dtype=int).reshape(-1, 3)
    a, b, c = p[border].transpose(1, 0, 2)
    valid = np.linalg.norm(np.cross(b-a, c-a), axis=1) > 1.e-12
    return np.vstack([ff, border[valid]])


def seal(name, heads):
    p, near, far = read(name)
    skin = 4
    vertices, edges = ring(p, near[skin])
    assert len(vertices) == (80 if name.endswith('m') else 72)
    path = [min(vertices)]
    links = {k: sorted(set(edges[(edges == k).any(1)].ravel()) - {k}) for k in vertices}
    while len(path) < len(vertices):
        path.append(next(v for v in links[path[-1]] if v not in path))
    assert path[0] in links[path[-1]]
    path = np.asarray(path)

    def match(points):
        d = np.linalg.norm(points[..., None, :] - p[path], axis=-1)
        return d.argmin(-1), d.min(-1) < 1e-6

    # The unpatched Far skin has no triangles entirely on this loop.
    # Remove a previous run's bridges before recovering the original chords.
    original = far[skin]
    base = far[skin][~match(p[far[skin]])[1].all(axis=1)]
    loops = [(p, ring(p, base)[1])] + heads
    chords = set()
    size = len(path)
    for q, e in loops:
        mapped, ok = match(q[e])
        assert ok.all()
        for a, b in mapped:
            if (b-a) % size > size//2:
                a, b = b, a
            assert 0 < (b-a) % size < size//3
            chords.add((a, b))

    union = sorted({v for edge in chords for v in edge})
    patches = set()
    for a, b in sorted(chords):
        arc = sorted((i-a) % size for i in union if (i-a) % size <= (b-a) % size)
        for u, v in zip(arc[1:], arc[2:]):
            tri = (a, (a+u) % size, (a+v) % size)
            patches.add(tuple(sorted(path[list(tri)])))
    # These narrow strips can face either way under neck bend. Far skin is
    # culled. Emit the reverse winding of the strips only, no extra draw.
    patch = np.asarray(sorted(patches), dtype=int)
    assert np.isin(patch, near[skin]).all()
    far[skin] = np.vstack([base, patch, patch[:, ::-1]])
    if name.startswith("av_top_22_") and len(base) == len(original):
        normal = reader.load_mdl(name)[0]['n']
        for layer in range(5, len(near)):
            far[layer] = liner(p, normal, near[layer], far[layer])
    indices = np.concatenate(far).ravel()
    assert indices.max() < len(p) <= 65535
    counts = np.array([s.size for s in far])
    offsets = np.cumsum(counts)-counts
    result = (struct.pack('<4sII', b'SLOD', 2, len(far)) +
              np.column_stack([offsets, counts]).astype('<u4').tobytes() +
              struct.pack('<I', len(indices)) + indices.astype('<u2').tobytes())
    (Path(reader.ASSETS) / (name + '.lod')).write_bytes(result)
    print(name, 'Near', sum(map(len, near)), 'Far', len(indices)//3,
          'including', len(patch)*2, 'seam triangles')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assets', type=Path, default=HERE.parent/'app/assets_open')
    args = parser.parse_args()
    reader.ASSETS = str(args.assets)
    for cut in ('m', 'f'):
        loops = []
        for suffix in ('', '1', '2', '3', '4', '5') + (('5s',) if cut == 'm' else ()):
            pos, _, far = read('av_bhead_' + cut + suffix)
            loops.append((pos, ring(pos, far[-1])[1]))
        for slot in (21, 22):
            seal(f'av_top_{slot}_{cut}', loops)
