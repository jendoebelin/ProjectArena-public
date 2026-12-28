"""The garments' design masks with clean edges (the owner's MOJO pictures, 2026-12-24: ragged panels, a rough dragon).

They were drawn at 512 texels with hard on/off edges, a texel 2-3 mm on the body: every slanted edge a staircase.
  OURS   drawn again from build_body_parts.design() at 2048 and averaged down to 1024
  HIS    (astrobleem's TRAINING TEE and ARENA JERSEY, finished pictures): each edge's steps smoothed out along it, inside
         the garment's own pieces only, then drawn anew at 1024
  DRAGON the dragon's pictures: the steps softened away, enlarged to 1024
py -3.10 tools/sharpen_designs.py [names...]   (reads the 512 ones from git, so it can be run again)
"""
import os
import re
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
ASSETS = os.path.join(HERE, '..', 'app', 'assets_open')
BASE = 'a8ed81bc'   # the commit that has the pictures as they were
OURS = ['bracer_circuit', 'bracer_gray', 'bracer_silver', 'circuit_shorts', 'echo', 'echo_live', 'grid', 'pilot', 'vest',
        'vest_live']
HIS = {'tee': 9, 'jersey': 1}
DRAGON = ['qipao_dragon_kit', 'design_qipao_kit', 'qipao_dragon']
SIZE = 1024


def old(name):
    d = subprocess.check_output(['git', 'show', '%s:app/assets_open/tex/%s.tex' % (BASE, name)], cwd=os.path.join(HERE, '..'))
    w, h = struct.unpack_from('<2I', d, 4)
    return np.frombuffer(d, np.uint8, w * h * 4, 16).reshape(h, w, 4)


def save(name, a):
    a = np.clip(a + 0.5, 0, 255).astype(np.uint8)
    with open(os.path.join(ASSETS, 'tex', name + '.tex'), 'wb') as f:
        f.write(b'STEX' + struct.pack('<3I', a.shape[1], a.shape[0], 0) + a.tobytes())


def halve(a):
    a = a.astype(np.float32)
    return (a[::2, ::2] + a[1::2, ::2] + a[::2, 1::2] + a[1::2, 1::2]) / 4


def ours(k):
    import build_body_parts as B
    b = B.Body(k)
    r = B.UVRaster(b, SIZE * 2)
    for n in OURS:
        save('open_design_%s_%s' % (n, k), halve(r.image(B.design(n, b, r.X, r.dom, r.at, r.phi))))


def pieces(model, tex, size):
    """where the model's triangles that wear `tex` lie in its picture"""
    d = open(model, 'rb').read()
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', d, 4)
    st = 52 if ver >= 3 else 44
    V = np.frombuffer(d, np.uint8, nv * st, 24).reshape(nv, st)
    T = np.frombuffer(d, np.uint32, ni, 24 + nv * st)
    secs = [struct.unpack_from('<3I', d, 24 + nv * st + ni * 4 + 12 * s) for s in range(ns)]
    mats = 24 + nv * st + ni * 4 + 12 * ns
    step = (len(d) - mats) // nm if (len(d) - mats) % nm == 0 else 172
    uv = V[:, 24:32].copy().view('<f4').reshape(nv, 2) * size
    im = Image.new('1', (size, size))
    draw = ImageDraw.Draw(im)
    for s in secs:
        first, count, m = s
        if m < nm and tex.encode() in d[mats + m * step:mats + (m + 1) * step]:
            for t in T[first:first + count].reshape(-1, 3):
                draw.polygon([tuple(p) for p in uv[t]], fill=1)
    return np.array(im)


def blur(a, s):
    r = int(s * 3 + 1)
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / s) ** 2)
    k /= k.sum()
    for ax in (0, 1):
        p = np.pad(a, [(r, r) if i == ax else (0, 0) for i in range(2)], 'edge')
        a = sum(w * p.take(range(i, i + a.shape[ax]), ax) for i, w in enumerate(k))
    return a


def his(job):
    n, suit, k = job
    name = 'open_design_%s_%s' % (n, k)
    o = old(name)
    big = SIZE * 2
    f = big // o.shape[0]
    on = pieces(os.path.join(ASSETS, 'av_top_%d_%s.mdl' % (suit, k)), name, big).astype(np.float32)
    assert on.mean() > 0.05, (name, 'no pieces found', on.mean())
    out = np.zeros((SIZE, SIZE, 4), np.float32)
    s = 6.0   # (3 texels of the 1024 picture, 3-4 mm)
    under = blur(on, s)
    for c in range(3):
        a = np.kron(o[..., c].astype(np.float32) / 255, np.ones((f, f), np.float32))
        if a.max() <= 0:
            continue
        soft = blur(a * on, s) / np.maximum(under, 1e-3)
        new = np.clip((soft - 0.5) * 14 + 0.5, 0, 1)
        kept = under > 0.02
        # (what is thinner than the smoothing, a stitch line, stays as it was)
        thin = (a > 0.5) & (blur((new > 0.5).astype(np.float32), s) < 0.02)
        new = np.where(kept, np.maximum(new, thin * a), a)
        out[..., c] = halve(new) * 255
    out[..., 3] = 255
    save(name, out)
    return name


def dragon(name):
    """its lines are 1-2 texels wide, hard steps: blurred by most of a texel, enlarged, the edge steepened again"""
    o = old(name).astype(np.float32)
    out = np.empty((SIZE, SIZE, 4), np.float32)
    for c in range(3):
        a = blur(o[..., c], 0.85)
        a = np.asarray(Image.fromarray(a, 'F').resize((SIZE, SIZE), Image.BICUBIC))
        out[..., c] = (a - 105) * 1.9 + 105 if name.startswith('design') else a
    out[..., 3] = 255
    save(name, out)


if __name__ == '__main__':
    want = sys.argv[1:]
    with ProcessPoolExecutor(6) as p:
        w = [p.submit(ours, k) for k in 'mf'] if not want or 'ours' in want else []
        w += [p.submit(his, (n, s, k)) for n, s in HIS.items() for k in 'mf' if not want or n in want]
        w += [p.submit(dragon, n) for n in DRAGON if not want or 'dragon' in want]
        for x in w:
            x.result()
    print('designs: drawn at %d' % SIZE)
