"""FABRICS (0.3.33, the owner, 2026-12-20): each garment's cloth, in its model file.

  py -3.10 tools/fabrics.py textures <astrobleem's tex folder>   the weaves -> app/assets_open/tex/open_fabric_*.tex
  py -3.10 tools/fabrics.py models                               FABRIC's into every av_top / av_bottom / av_sbottom
  py -3.10 tools/fabrics.py check                                 1 if a model isn't as FABRIC says (a rebuilt one: run models)

A material's fabric is bits 12-14 of its flags (render.h matFabric; render.cpp kFabric has each one's weave, size,
sheen and roughness), read only with MAT_CLOTH (64). 0 is the knit every garment had, so older games read these models
as they were. STRETCH and PLAIN WEAVE are astrobleem's (ProjectArena-Quest-Assets-0.3.32, 2026-12-20); the rest are drawn here.
"""
import glob, os, re, struct, sys
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, 'app', 'assets_open')
KNIT, STRETCH, PLAIN, FLEECE, TWILL, MESH = range(6)
CLOTH, SHIFT, MASK = 64, 12, 7 << 12
# a garment (its model's name without the body) -> its cloth; {material: cloth} for a part of its own (ribs, a collar)
FABRIC = {
    'top_0': STRETCH, 'top_10': STRETCH, 'top_11': STRETCH, 'top_5': STRETCH, 'top_12': STRETCH, 'top_2': STRETCH,
    'top_1': MESH,                      # ARENA JERSEY
    'top_3': (TWILL, {0: KNIT}),        # STREET JACKET, its ribs
    'top_4': (FLEECE, {0: KNIT, 1: KNIT}),   # HOODIE, its ribs
    'top_6': KNIT, 'top_9': KNIT,       # TANK TOP, TRAINING TEE
    'top_7': (PLAIN, {0: FLEECE}),      # PILOT, its collar
    'top_8': PLAIN, 'top_13': PLAIN,    # CIRCUIT VEST, LIVE
    'top_16': PLAIN,                    # RONIN WRAP
    'top_17': TWILL, 'top_17s': TWILL,  # PELURU TUXEDO
    'top_18': PLAIN,                    # PELURU LAYERED DRESS
    'top_24': PLAIN, 'top_24c': PLAIN,  # HOPLITE CLOAK
    'top_25': TWILL, 'top_25c': TWILL,  # JUNGLE FIELD SHIRT
    'top_26': KNIT, 'top_26c': KNIT,    # JUNGLE CROP TOP
    'bottom_1': MESH, 'bottom_2': PLAIN, 'bottom_3': STRETCH, 'bottom_5': STRETCH,   # ATHLETIC, CIRCUIT, BIKE, TENNIS
    'bottom_jungle': TWILL, 'bottom_junglec': TWILL,
}


def fabric_of(garment, material):
    f = FABRIC.get(garment)
    if f is None:
        return None
    return f[1].get(material, f[0]) if isinstance(f, tuple) else f


def materials(b):
    """(offset of the flags, flags) of each material in an SMDL file"""
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    off = 24 + nv * (52 if ver >= 3 else 44) + ni * 4 + ns * 12
    return [(off + i * 172 + 40, struct.unpack_from('<I', b, off + i * 172 + 40)[0]) for i in range(nm)]


def models(write):
    wrong = []
    for p in sorted(glob.glob(os.path.join(ASSETS, 'av_*.mdl'))):   # (a .lod is only triangles of its .mdl)
        m = re.match(r'av_(top|bottom|sbottom_17)_(\w+)_[mf]\.mdl$', os.path.basename(p))
        if not m:
            continue
        garment = ('top_' if m[1] == 'top' else 'bottom_') + m[2]
        b = bytearray(open(p, 'rb').read())
        if b[:4] != b'SMDL':
            sys.exit('%s: not an SMDL file' % p)
        changed = False
        for i, (at, flags) in enumerate(materials(b)):
            if not flags & CLOTH:
                continue
            f = fabric_of(garment, i)
            if f is None:
                sys.exit('%s: a garment with cloth and no FABRIC' % p)
            want = flags & ~MASK | f << SHIFT
            if want != flags:
                struct.pack_into('<I', b, at, want)
                changed = True
        if changed:
            wrong.append(os.path.basename(p))
            if write:
                open(p, 'wb').write(b)
    print('%d models %s' % (len(wrong), 'written' if write else 'not as FABRIC says'))
    if not write:
        print('\n'.join(wrong[:20]))
    return 0 if write or not wrong else 1


def blur(a, s):
    f = np.fft.fft2(a)
    x = np.fft.fftfreq(a.shape[0])
    return np.fft.ifft2(f * np.exp(-2 * (np.pi * s) ** 2 * (x[:, None] ** 2 + x[None] ** 2))).real


def save(name, a, std):
    """at the knit's mean (127.5), so a garment is as bright in any cloth"""
    a = (a - a.mean()) / a.std() * std + 127.5
    a = np.clip(a, 40, 215)
    a = np.clip(np.rint(a + 127.5 - a.mean()), 0, 255).astype(np.uint8)
    px = np.dstack([a, a, a, np.full_like(a, 255)])
    open(os.path.join(ASSETS, 'tex', 'open_fabric_%s.tex' % name), 'wb').write(b'STEX' + struct.pack('<3I', 256, 256, 0) + px.tobytes())
    print(name, a.mean(), a.std())


def textures(his):
    for name, src in (('plain', 'circuit_plainweave'), ('stretch', 'echo_stretch')):
        b = open(os.path.join(his, 'open_fabric_%s.tex' % src), 'rb').read()
        save(name, np.frombuffer(b[16:], np.uint8).reshape(256, 256, 4)[..., 0].astype(float), 22 if name == 'plain' else 20)
    y, x = np.mgrid[0:256, 0:256].astype(float)
    r = np.random.default_rng(33)
    noise = r.standard_normal((256, 256))
    # fleece: soft clumps of fibre, no threads
    save('fleece', blur(noise, 2.6) * 2.4 + blur(r.standard_normal((256, 256)), 1.2) * 1.2, 20)
    # twill: diagonal ribs 16 px apart, each stepped by the threads across it
    d = (x + y) / 16 * 2 * np.pi
    save('twill', np.sin(d + 0.5 * np.sin(y / 8 * 2 * np.pi)) + 0.25 * np.sin((x - y) / 8 * 2 * np.pi) + blur(noise, 1.5) * 0.9, 21)
    # mesh: rows of small holes, every other row between the last one's
    c = 32
    row = np.floor(y / (c / 2))
    u = ((x + (row % 2) * c / 2) % c) / c - 0.5
    v = (y % (c / 2)) / c - 0.25
    hole = 1 / (1 + np.exp((np.sqrt((u * 1.2) ** 2 + v ** 2) - 0.13) * 60))
    save('mesh', -hole * 3 + 0.25 * np.sin(x / 8 * 2 * np.pi) * (1 - hole) + blur(noise, 1.5) * 0.4, 24)


if __name__ == '__main__':
    what = sys.argv[1] if len(sys.argv) > 1 else ''
    if what == 'textures' and len(sys.argv) > 2:
        textures(sys.argv[2])
    elif what in ('models', 'check'):
        sys.exit(models(what == 'models'))
    else:
        sys.exit(__doc__)
