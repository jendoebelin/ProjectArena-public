"""The game's textures as ASTC for the Quest and PICO (0.3.28): the headset's graphics memory and the store's "space
required" count every texture at full size (118 MB raw, 157 MB with mipmaps); ASTC is read by the headset's graphics
chip as it is, at a fifth of that or less. Only the shipped copy is converted; the repository keeps its STEX files, and
the PC build keeps them raw (desktop graphics cards don't read ASTC).

  python -I tools/compress_textures.py check            every texture's damage (PSNR, each mipmap level), the worst,
                                                        and the memory before and after; writes only the cache
  python -I tools/compress_textures.py pack IN.apk OUT.apk   the APK's assets/tex/*.tex as STXA (deflated as before)
  python -I tools/compress_textures.py pcsim DIR        a PC build's textures replaced by what the headset will draw
                                                        (each ASTC decoded back to raw): for the picture diff only

STXA ("STXA"; little-endian): "STXA", u32 width, height, block x, block y, levels, flags (1: encoded as sRGB colour),
then for each level, largest first: u32 bytes, the ASTC blocks (no .astc header). Every mipmap level is made here (the
headset can't make them from compressed data): each half the size of the one before (at least 1), a box average of
the pixels under it, in linear light for colour textures (as the GPU's own sRGB mipmaps), straight for data.

Which textures are colour (sRGB) and which are data: a model material's diffuse is colour and its mask data
(render.cpp loadModel), and main.cpp's own loads say (flags, effects, the emblem, the room pictures: colour; patterns:
data). Block sizes: the court's and stadium's light maps and the sky 8x8 (2 bits a pixel: smooth light), everything
else 4x4 (8 bits a pixel: designs, masks, flags, faces keep their edges). Kept raw: the font (text must stay crisp) and
any texture whose level 0 scores under MIN_PSNR.

The encoder is ARM's astcenc 5.7.1 (Apache 2.0, build/tools/astcenc-5.7.1, not in git: its release zip, checked against
ARM's sha256). Its output is cached under build/tex_astc_cache by the source's bytes and the settings, so a build
encodes only changed textures, and check_open_apk.py checks an APK's STXA against that cache.
"""
import glob
import hashlib
import inspect
import io
import os
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEX = os.path.join(ROOT, 'app', 'assets_open', 'tex')
ENC = os.path.join(ROOT, 'build', 'tools', 'astcenc-5.7.1', 'x64', 'bin', 'astcenc-avx2.exe')
CACHE = os.path.join(ROOT, 'build', 'tex_astc_cache')
MIN_PSNR = 40.0
KEEP_RAW = {'open_font'}
ENC_FLAGS = ('-medium',)          # (the encoder's quality; part of every cache key)
MIPS_VERSION = 'mips-v1'          # (raise it whenever mips() changes: the cache can't see a change of code)
SETTINGS = 'astcenc-5.7.1 %s %s' % (' '.join(ENC_FLAGS), MIPS_VERSION)
# (review 2026-12-03: the cache was keyed by a hand-written SETTINGS, so new flags, another encoder or a changed
# mips() would have shipped the old encodings. The flags now make the key; the encoder and mips() are checked against
# what the cache was made with, and a change stops with what to raise)
ENC_SHA256 = '7fd10738a6ec864b8d5615228c5e918c172f128ceec2ec65288c2dbf6c07ee46'   # astcenc-avx2.exe 5.7.1
MIPS_SHA256_PINNED = '97546fb2393fc6f04b108262d0931ba9d300bffc14dd041e43bbd850430307a0'   # (mips()'s source, with MIPS_VERSION)
COLOUR_CODE = re.compile(r'^(flag_|fx_|open_emblem$|room_pictures$)')


def usage():
    """{texture name: True colour / False data} from the models' materials (and main.cpp's own loads, by name)"""
    use = {}
    for f in glob.glob(os.path.join(ROOT, 'app', 'assets_open', '*.mdl')):
        b = open(f, 'rb').read()
        if b[:4] != b'SMDL':
            continue
        ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
        p = 24 + nv * (52 if ver >= 3 else 44) + ni * 4 + ns * 12
        for _ in range(nm):
            p += 44
            dn = b[p:p + 64].split(b'\0')[0].decode(); p += 64
            mn = b[p:p + 64].split(b'\0')[0].decode(); p += 64
            if dn: use.setdefault(dn.replace('/', '_'), True)
            if mn: use.setdefault(mn.replace('/', '_'), False)
    return use


def read_stex(b):
    w, h = struct.unpack_from('<II', b, 4)
    return np.frombuffer(b[16:16 + w * h * 4], np.uint8).reshape(h, w, 4)


def _to_lin(c):
    c = c / 255.0
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def _to_srgb(l):
    c = np.where(l <= 0.0031308, l * 12.92, 1.055 * np.power(np.maximum(l, 0), 1 / 2.4) - 0.055)
    return np.clip(np.rint(c * 255), 0, 255).astype(np.uint8)


def mips(a, colour):
    """the level chain, largest first (uint8 RGBA arrays)"""
    out = [a]
    f = a.astype(np.float64)
    if colour:
        f = np.concatenate([_to_lin(f[..., :3]), f[..., 3:] / 255.0], -1)
    else:
        f = f / 255.0
    while f.shape[0] > 1 or f.shape[1] > 1:
        h, w = f.shape[:2]
        nh, nw = max(1, h // 2), max(1, w // 2)
        g = f[:nh * (h // nh), :nw * (w // nw)].reshape(nh, h // nh, nw, w // nw, 4).mean((1, 3))
        f = g
        if colour:
            out.append(np.concatenate([_to_srgb(g[..., :3]), np.clip(np.rint(g[..., 3:] * 255), 0, 255).astype(np.uint8)], -1))
        else:
            out.append(np.clip(np.rint(g * 255), 0, 255).astype(np.uint8))
    return out


def block_for(name):
    return (8, 8) if re.match(r'open_(court_lm|env_lm|sky)$', name) else (4, 4)


def _run_enc(args, what):
    """astcenc once more if it fails: on Windows a file it writes can be held for a moment by another program (a virus
    scan); both failures' own messages if the second fails too (the decode's exit code went unchecked, so a failed
    decode showed as PIL's UnidentifiedImageError on d.png: the Commentators session, 2026-12-03)"""
    errs = []
    for _ in range(2):
        r = subprocess.run([ENC] + args + ['-silent'], capture_output=True)
        if not r.returncode:
            return
        errs.append('exit %d: %s' % (r.returncode, (r.stderr or r.stdout).decode(errors='replace').strip()[:200]))
    raise RuntimeError('astcenc %s failed twice (%s)' % (what, ' / '.join(errs)))


def _astc(level, colour, block, tmp):
    src, dst, dec = os.path.join(tmp, 'l.png'), os.path.join(tmp, 'l.astc'), os.path.join(tmp, 'd.png')
    Image.fromarray(level, 'RGBA').save(src)
    _run_enc(['-cs' if colour else '-cl', src, dst, '%dx%d' % block] + list(ENC_FLAGS), 'encode')
    data = open(dst, 'rb').read()[16:]
    _run_enc(['-ds' if colour else '-dl', dst, dec], 'decode')
    back = np.asarray(Image.open(dec).convert('RGBA'))
    return data, back


def psnr(a, b):
    e = np.mean((a.astype(np.float64) - b.astype(np.float64)) ** 2)
    return 99.0 if e == 0 else 10 * np.log10(255.0 ** 2 / e)


_settings_ok = False


def check_settings():
    """the encoder and mips() are the ones the cache's SETTINGS stand for (once per run)"""
    global _settings_ok
    if _settings_ok:
        return
    if os.path.exists(ENC):
        got = hashlib.sha256(open(ENC, 'rb').read()).hexdigest()
        if got != ENC_SHA256:
            raise SystemExit('%s is not astcenc 5.7.1 as the cache knows it (sha256 %s): a new encoder needs its version '
                             'in SETTINGS and ENC_SHA256 raised' % (ENC, got[:16]))
    src = inspect.getsource(mips).replace('\r\n', '\n')
    got = hashlib.sha256(src.encode()).hexdigest()
    if got != MIPS_SHA256_PINNED:
        raise SystemExit('mips() has changed (sha256 %s): raise MIPS_VERSION (the cache keeps the old levels otherwise) '
                         'and set MIPS_SHA256_PINNED to it' % got)
    _settings_ok = True


def encode(name, raw, colour):
    """STEX bytes -> (STXA bytes or None to keep it raw, level-0 PSNR, worst level PSNR, the decoded level 0)"""
    if name in KEEP_RAW:
        return None, None, None, None
    check_settings()
    key = hashlib.sha256(raw + ('%s %d %s' % (SETTINGS, colour, block_for(name))).encode()).hexdigest()[:24]
    os.makedirs(CACHE, exist_ok=True)
    cf, ci = os.path.join(CACHE, key + '.stxa'), os.path.join(CACHE, key + '.txt')
    if os.path.exists(cf) and os.path.exists(ci):
        p0, pw = map(float, open(ci).read().split())
        return (open(cf, 'rb').read() if p0 >= MIN_PSNR else None), p0, pw, None
    a = read_stex(raw)
    block = block_for(name)
    levels = mips(a, colour)
    parts, scores, dec0 = [], [], None
    with tempfile.TemporaryDirectory() as tmp:
        for i, lv in enumerate(levels):
            data, back = _astc(lv, colour, block, tmp)
            parts.append(struct.pack('<I', len(data)) + data)
            scores.append(psnr(lv, back))
            if i == 0:
                dec0 = back
    out = b'STXA' + struct.pack('<6I', a.shape[1], a.shape[0], block[0], block[1], len(levels), 1 if colour else 0) + b''.join(parts)
    p0, pw = scores[0], min(scores[:max(1, len(scores) - 3)])   # (the last few levels are a handful of pixels)
    open(cf, 'wb').write(out)
    open(ci, 'w').write('%.3f %.3f' % (p0, pw))
    return (out if p0 >= MIN_PSNR else None), p0, pw, dec0


def cached(raw, name, colour):
    """the STXA a build would ship for this STEX, from the cache only (None: not cached or kept raw)"""
    key = hashlib.sha256(raw + ('%s %d %s' % (SETTINGS, colour, block_for(name))).encode()).hexdigest()[:24]
    cf = os.path.join(CACHE, key + '.stxa')
    return open(cf, 'rb').read() if os.path.exists(cf) else None


def all_textures():
    use = usage()
    for f in sorted(os.listdir(TEX)):
        if f.endswith('.tex'):
            name = f[:-4]
            colour = use.get(name, bool(COLOUR_CODE.match(name)))
            yield name, os.path.join(TEX, f), colour


def run_all(jobs=8):
    def one(t):
        name, path, colour = t
        raw = open(path, 'rb').read()
        out, p0, pw, _ = encode(name, raw, colour)
        return name, raw, out, p0, pw, colour
    with ThreadPoolExecutor(jobs) as ex:
        return list(ex.map(one, all_textures()))


def gpu_bytes(raw_w, raw_h, levels_bytes=None):
    total, w, h = 0, raw_w, raw_h
    while True:
        total += w * h * 4
        if w == 1 and h == 1:
            return total
        w, h = max(1, w // 2), max(1, h // 2)



def refuse_repo_assets(d):
    """the packers rewrite files in place: never the repository's own (the Spatial edition and every tool read them)"""
    p = os.path.realpath(d).replace(os.sep, '/').lower()
    for own in ('app/assets_open', 'app/assets_music'):
        if '/' + own in p:
            sys.exit('refusing to pack %s in place: the repository keeps its originals (pack a build copy)' % d)

def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd = sys.argv[1]
    if cmd == 'check':
        rows = run_all()
        before = after = 0
        for name, raw, out, p0, pw, colour in rows:
            w, h = struct.unpack_from('<II', raw, 4)
            g = gpu_bytes(w, h)
            before += g
            after += (len(out) - 28 - 4 * struct.unpack_from('<I', out, 20)[0]) if out else g
        worst = sorted((r for r in rows if r[3] is not None), key=lambda r: r[4])[:6]
        print('worst (level 0 / worst level, PSNR dB): ' + ', '.join('%s %.1f/%.1f' % (r[0], r[3], r[4]) for r in worst))
        print('kept raw: ' + ', '.join(r[0] for r in rows if r[2] is None))
        print('%d textures; graphics memory with mipmaps: %.1f MB -> %.1f MB' % (len(rows), before / 1048576, after / 1048576))
    elif cmd == 'pack':
        # (each the repository's texture made ASTC; an APK's texture is swapped for it only when it is that very texture:
        # another asset set's own, of the same name, is kept as it is; review 2026-12-03)
        packed = {('assets/tex/%s.tex' % name): (raw, out) for name, raw, out, p0, pw, colour in run_all() if out}
        zi, zo = zipfile.ZipFile(sys.argv[2]), zipfile.ZipFile(sys.argv[3], 'w')
        n = 0
        for info in zi.infolist():
            raw = zi.read(info)
            if info.filename in packed and packed[info.filename][0] == raw:
                raw, n = packed[info.filename][1], n + 1
            zo.writestr(info, raw, compress_type=info.compress_type)
        zo.close()
        print('%d textures packed as ASTC' % n)
    elif cmd == 'pcsim':
        refuse_repo_assets(sys.argv[2])
        d = sys.argv[2]
        n = 0
        for name, raw, out, p0, pw, colour in run_all():
            if not out:
                continue
            w, h, bx, by, lv, fl = struct.unpack_from('<6I', out, 4)
            ln = struct.unpack_from('<I', out, 28)[0]
            with tempfile.TemporaryDirectory() as tmp:
                astc = os.path.join(tmp, 'x.astc')
                hdr = struct.pack('<I', 0x5CA1AB13) + bytes([bx, by, 1]) + w.to_bytes(3, 'little') + h.to_bytes(3, 'little') + (1).to_bytes(3, 'little')
                open(astc, 'wb').write(hdr + out[32:32 + ln])
                dec = os.path.join(tmp, 'x.png')
                subprocess.run([ENC, '-ds' if fl & 1 else '-dl', astc, dec, '-silent'], check=True)
                px = np.asarray(Image.open(dec).convert('RGBA'))
            open(os.path.join(d, 'tex', name + '.tex'), 'wb').write(raw[:16] + px.tobytes())
            n += 1
        print('%d textures as the headset will draw them' % n)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
