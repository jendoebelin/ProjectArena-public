"""Test files for app/tests/test_packed.cpp: what the packing tools make, and what their own decoders say the game reads.

    python -I tools/make_pack_fixtures.py OUTDIR

The damage checks in compress_models.py, compress_audio.py and compress_textures.py measure Python copies of the
game's decoders; this ties those copies to the game's own code (model_pack.h, ima_adpcm.h, tex_pack.h), so a change
to either side shows in run_tests.bat instead of on a headset (review 2026-12-03). For a few real assets:
  NAME.smdl / NAME.smdq / NAME.mref   a model, slimmed by compress_models.pack, and the decoded vertices pack returned
                                      (positions, normals, uv0, uv1: float32 each, vertex by vertex)
  NAME.wav / NAME.pcm                 a sound encoded by compress_audio.encode (IMA ADPCM) and compress_audio.decode's
                                      samples (int16, interleaved)
  NAME.stxa                           a texture as compress_textures made it (from its cache: skipped where the cache or
                                      the encoder isn't there)
"""
import glob
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import compress_audio  # noqa: E402
import compress_models  # noqa: E402


def models(out):
    picked = {}
    for f in sorted(glob.glob(os.path.join(ROOT, 'app', 'assets_open', '*.mdl'))):
        b = open(f, 'rb').read()
        m = compress_models.parse(b)
        if m is None or m['nv'] == 0:
            continue
        kind = 'big' if m['nv'] > 65535 else 'skinned' if m['ver'] >= 3 else 'static'
        if kind not in picked or len(b) < picked[kind][1]:
            picked[kind] = (f, len(b))
    for kind, (f, _) in sorted(picked.items()):
        b = open(f, 'rb').read()
        q, dec = compress_models.pack(b)
        name = 'model_%s_%s' % (kind, os.path.basename(f)[:-4])
        open(os.path.join(out, name + '.smdl'), 'wb').write(b)
        open(os.path.join(out, name + '.smdq'), 'wb').write(q)
        ref = np.concatenate([dec['pos'], dec['nrm'], dec['uv0'], dec['uv1']], 1).astype('<f4')
        open(os.path.join(out, name + '.mref'), 'wb').write(ref.tobytes())
        print('  %s: %d vertices, %d indices' % (name, dec['nv'], dec['ni']))


def sounds(out):
    picked = {}
    for f in sorted(glob.glob(os.path.join(ROOT, 'app', 'assets_open', '**', '*.wav'), recursive=True)):
        raw = open(f, 'rb').read()
        pcm = compress_audio.read_pcm(raw)
        if pcm is None:
            continue
        a, rate = pcm
        kind = '%dch_%dk' % (a.shape[1], rate // 1000)
        if kind not in picked or a.shape[0] < picked[kind][1]:
            picked[kind] = (f, a.shape[0])
    for kind, (f, _) in sorted(picked.items()):
        a, rate = compress_audio.read_pcm(open(f, 'rb').read())
        enc = compress_audio.encode(a, rate)
        dec = compress_audio.decode(enc)
        name = 'sound_%s_%s' % (kind, os.path.basename(f)[:-4])
        open(os.path.join(out, name + '.wav'), 'wb').write(enc)
        open(os.path.join(out, name + '.pcm'), 'wb').write(dec.astype('<i2').tobytes())
        print('  %s: %d frames' % (name, dec.shape[0]))


def textures(out):
    try:
        import compress_textures
    except ImportError as e:   # (PIL missing)
        print('  textures skipped: %s' % e)
        return
    n = 0
    seen = set()
    for name, path, colour in compress_textures.all_textures():
        raw = open(path, 'rb').read()
        block = compress_textures.block_for(name)
        if block in seen:
            continue
        stxa = compress_textures.cached(raw, name, colour)
        if stxa is None:
            continue
        seen.add(block)
        open(os.path.join(out, 'texture_%dx%d_%s.stxa' % (block[0], block[1], name)), 'wb').write(stxa)
        w, h = struct.unpack_from('<II', stxa, 4)
        print('  texture_%dx%d_%s: %d x %d' % (block[0], block[1], name, w, h))
        n += 1
        if len(seen) == 2:
            break
    if not n:
        print('  textures skipped: none in the cache (build/tex_astc_cache; a Quest build makes it)')


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for f in glob.glob(os.path.join(out, '*')):
        os.remove(f)
    models(out)
    sounds(out)
    textures(out)
    return 0


if __name__ == '__main__':
    sys.exit(main())
