"""The jungle outfits' country versions (0.3.33): SUIT 25 JUNGLE FIELD SHIRT, 26 JUNGLE CROP TOP and their UTILITY SHORTS.

Usage: python -I tools/build_jungle_kits.py [--preview DIR]

astrobleem's jungle outfits come in their own olive and khaki, painted into their textures, so MAIN COLOR, TRIM COLOR
and a country's colours don't reach them. Under a COUNTRY KIT (or a TEAM's) of MY OUTFIT the game draws these
instead (avatar.cpp drawList: av_top_25c_* / av_top_26c_*, av_bottom_junglec_*), as the QIPAO's and the HOPLITE's
country versions (tools/build_country_kits.py; the owner, 2026-11-27: "the new outfits not changing to the country
colors"), the same shapes with:
  - the shirt in MAIN (the flag's main colour): its texture made neutral, its shading kept as grey; its olive seams
    and plain olive parts a MAIN as dark against the shirt as they were;
  - the shorts in TRIM (the flag's second colour), the same way;
  - the bra top under the crop top, the belt, the buckle and the near-black parts as they are.
Their own look, the textures as made, is unchanged. --preview writes the new textures as PNGs for a look.
The far LODs are the originals' (the same triangles; only the materials differ).
"""
import os
import shutil
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_country_kits import ASSETS, TEX, CH_PRIMARY, CH_SECONDARY, lum, materials, neutral, set_mat, write_tex  # noqa: E402


def read_tex(name):
    b = open(os.path.join(TEX, name + '.tex'), 'rb').read()
    assert b[:4] == b'STEX', name
    w, h, _ = struct.unpack_from('<3I', b, 4)
    return np.frombuffer(b[16:16 + w * h * 4], np.uint8).reshape(h, w, 4)[..., :3]


def kit_texture(name, preview):
    """the texture as grey, the cloth's brightest (95%) at white; returns its new name and that 95% (linear)"""
    px = read_tex(name)
    tex, ref = neutral(px, np.ones(px.shape[:2], bool))
    write_tex(name + '_kit', tex)
    if preview:
        Image.fromarray(tex).save(os.path.join(preview, name + '_kit.png'))
    return name + '_kit', ref


CLOTH = ('open_jungle_shirt_', 'open_jungle_vneck_', 'open_jungle_shorts_')


def recolour(src, dst, channel, preview, made):
    b, mats = materials(os.path.join(ASSETS, src + '.mdl'))
    ref = None
    for m in mats:
        d = m['diffuse']
        if d.startswith(CLOTH):
            if d not in made:
                made[d] = kit_texture(d, preview)
            name, ref = made[d]
            k = min(1.0, lum(m['tint'][:3]))   # (a tinted copy of the cloth, the field shirt's on a feminine body: as light)
            set_mat(b, m, tint=[k, k, k, 1], channel=channel, diffuse=name)
    for m in mats:   # the plain olive parts (seams, a collar): as dark against the cloth, in the cloth's channel
        t = m['tint']
        if m['shader'] == 0 and (m['flags'] >> 8) & 15 == 0 and not m['diffuse'] and t[1] > t[2] * 1.3 and lum(t[:3]) > 0.02:
            k = min(1.0, lum(t[:3]) / (ref or 1.0))
            set_mat(b, m, tint=[k, k, k, 1], channel=channel)
    open(os.path.join(ASSETS, dst + '.mdl'), 'wb').write(bytes(b))
    shutil.copyfile(os.path.join(ASSETS, src + '.lod'), os.path.join(ASSETS, dst + '.lod'))


def main():
    preview = sys.argv[sys.argv.index('--preview') + 1] if '--preview' in sys.argv else None
    if preview:
        os.makedirs(preview, exist_ok=True)
    made = {}
    for sex in 'mf':
        for suit in (25, 26):
            recolour('av_top_%d_%s' % (suit, sex), 'av_top_%dc_%s' % (suit, sex), CH_PRIMARY, preview, made)
        recolour('av_bottom_jungle_%s' % sex, 'av_bottom_junglec_%s' % sex, CH_SECONDARY, preview, made)
    print('written: av_top_25c/26c_m/f, av_bottom_junglec_m/f (+ .lod) and %d textures: %s'
          % (len(made), ', '.join('%s 95%% %.3f' % (v[0], v[1]) for v in made.values())))


if __name__ == '__main__':
    main()
