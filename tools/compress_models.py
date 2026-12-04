"""The game's models, slimmer (0.3.28): each .mdl's vertices at the precision nobody can see, in the copy that ships.
The repository keeps the full-precision files, and every tool that reads them stays as it is; the game expands a slim
file back to the usual layout as it loads it (app/src/model_pack.h), so its readers don't change either.

  python -I tools/compress_models.py check [DIR]          every model's damage after a round trip, the worst ones and a
                                                          summary; writes nothing
  python -I tools/compress_models.py pack FILE.apk OUT.apk  the APK's assets/**/*.mdl slimmed (deflated, as before)
  python -I tools/compress_models.py inplace DIR          the same for a folder of assets (the PC build's copy)

The slim layout ("SMDQ"; little-endian):
  "SMDQ", u32 version, vertices, indices, sections, materials (as SMDL's header)
  f32 ranges: uv0 min[2] max[2], uv1 min[2] max[2]
  each vertex: f32 position[3] as it was, i16 normal[2] (octahedral), u16 uv0[2], u16 uv1[2] over their ranges,
               u8 colour[4], and for skinned models (version >= 3) u8 bones[4], u8 weights[4]: as SMDL's
  u32 index size (2 or 4), the indices at that size
  the rest of the SMDL file after its indices, byte for byte (sections, materials)
A vertex drops from 52 bytes to 36 (44 to 28 unskinned); indices to 2 bytes where a model has under 65536 vertices.
Positions stay exact: rounded to 16 bits, the suits' glowing traces (a hair above the cloth) flickered against it in
the picture diff (CIRCUIT RUNNER, the feminine suit 12), however small the error; exact, nothing moves

The damage, per model (the decoder is the game's arithmetic, float32, as model_pack.h does it):
  pos     the furthest a vertex moved, mm
  nrm     the most a normal turned, degrees
  uv      the most a texture coordinate moved, in texels of a 1024 texture
A model passes with pos <= MAX_POS_MM, nrm <= MAX_NRM_DEG and uv <= MAX_UV_TEXELS; one that fails ships as it was.
"""
import io
import os
import struct
import sys
import zipfile

import numpy as np

MAX_POS_MM, MAX_NRM_DEG, MAX_UV_TEXELS = 0.5, 1.0, 0.5
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
F32 = np.float32


def parse(b):
    """SMDL bytes -> dict (None: not one)"""
    if len(b) < 24 or b[:4] != b'SMDL':
        return None
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', b, 4)
    st = 52 if ver >= 3 else 44
    vend = 24 + nv * st
    iend = vend + ni * 4
    if len(b) < iend:
        return None
    raw = np.frombuffer(b[24:vend], np.uint8).reshape(nv, st)
    f = raw[:, :40].copy().view('<f4').reshape(nv, 10)
    return dict(ver=ver, nv=nv, ni=ni, ns=ns, nm=nm, st=st, pos=f[:, 0:3], nrm=f[:, 3:6], uv0=f[:, 6:8], uv1=f[:, 8:10],
                tail=raw[:, 40:st].copy(), idx=np.frombuffer(b[vend:iend], '<u4'), rest=b[iend:])


def _range(a):
    lo, hi = a.min(0).astype(F32), a.max(0).astype(F32)
    return lo, hi


def _quant(a, lo, hi):
    span = (hi - lo).astype(F32)
    with np.errstate(divide='ignore', invalid='ignore'):
        t = np.where(span > 0, (a - lo) / np.where(span > 0, span, 1), 0)
    return np.clip(np.rint(t * 65535), 0, 65535).astype('<u2')


def _dequant(q, lo, hi):
    scale = ((hi - lo) / F32(65535)).astype(F32)   # (as model_pack.h: lo + q * ((hi - lo) / 65535) in float32)
    return (lo + q.astype(F32) * scale).astype(F32)


def _oct_enc(n):
    n = n.astype(np.float64)
    ln = np.abs(n).sum(1, keepdims=True)
    ln[ln == 0] = 1
    p = n / ln
    x, y, z = p[:, 0], p[:, 1], p[:, 2]
    ox = np.where(z >= 0, x, (1 - np.abs(y)) * np.sign(np.where(x >= 0, 1, -1)))
    oy = np.where(z >= 0, y, (1 - np.abs(x)) * np.sign(np.where(y >= 0, 1, -1)))
    best = np.stack([ox, oy], 1)
    # (each normal's code the nearest of the four around it, measured after decoding)
    base = np.floor(best * 32767)
    out, err = None, None
    for dx in (0, 1):
        for dy in (0, 1):
            c = np.clip(base + np.array([dx, dy]), -32767, 32767)
            d = _oct_dec(c.astype('<i2'))
            e = 1 - (d * (n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12))).sum(1)
            if out is None:
                out, err = c.copy(), e
            else:
                m = e < err
                out[m], err[m] = c[m], e[m]
    return out.astype('<i2')


def _oct_dec(c):
    """as model_pack.h, float32"""
    f = (c.astype(F32) / F32(32767)).astype(F32)
    x, y = f[:, 0], f[:, 1]
    z = (F32(1) - np.abs(x) - np.abs(y)).astype(F32)
    t = np.maximum(-z, F32(0)).astype(F32)
    x = (x + np.where(x >= 0, -t, t)).astype(F32)
    y = (y + np.where(y >= 0, -t, t)).astype(F32)
    v = np.stack([x, y, z], 1).astype(F32)
    ln = np.sqrt((v * v).sum(1, keepdims=True, dtype=F32)).astype(F32)
    return (v / np.where(ln > 0, ln, F32(1))).astype(F32)


def pack(b):
    """SMDL bytes -> (SMDQ bytes, its decoded dict)"""
    m = parse(b)
    u0r, u1r = _range(m['uv0']), _range(m['uv1'])
    qu0, qu1 = _quant(m['uv0'], *u0r), _quant(m['uv1'], *u1r)
    qn = _oct_enc(m['nrm'])
    nv = m['nv']
    rec = [('p', '<f4', 3), ('n', '<i2', 2), ('u0', '<u2', 2), ('u1', '<u2', 2), ('t', 'u1', m['st'] - 40)]
    v = np.zeros(nv, dtype=rec)
    v['p'], v['n'], v['u0'], v['u1'], v['t'] = m['pos'], qn, qu0, qu1, m['tail']
    isz = 2 if nv <= 65535 else 4
    idx = m['idx'].astype('<u2' if isz == 2 else '<u4')
    out = b'SMDQ' + struct.pack('<5I', m['ver'], nv, m['ni'], m['ns'], m['nm']) + \
        np.concatenate([u0r[0], u0r[1], u1r[0], u1r[1]]).astype('<f4').tobytes() + \
        v.tobytes() + struct.pack('<I', isz) + idx.tobytes() + m['rest']
    dec = dict(m, pos=m['pos'].copy(), nrm=_oct_dec(qn), uv0=_dequant(qu0, *u0r), uv1=_dequant(qu1, *u1r))
    return out, dec


def damage(m, d):
    pos = float(np.linalg.norm(d['pos'] - m['pos'], axis=1).max()) * 1000 if m['nv'] else 0
    nn = m['nrm'] / np.maximum(np.linalg.norm(m['nrm'], axis=1, keepdims=True), 1e-12)
    ok = np.linalg.norm(m['nrm'], axis=1) > 1e-6
    cos = np.clip((nn * d['nrm']).sum(1)[ok], -1, 1)
    nrm = float(np.degrees(np.arccos(cos)).max()) if ok.any() else 0
    uv = max(float(np.abs(d['uv0'] - m['uv0']).max()), float(np.abs(d['uv1'] - m['uv1']).max())) * 1024 if m['nv'] else 0
    return pos, nrm, uv


def convert(b):
    """SMDL bytes -> (SMDQ bytes or None to keep it, damage or None)"""
    m = parse(b)
    if m is None or m['nv'] == 0:
        return None, None
    out, d = pack(b)
    dm = damage(m, d)
    ok = dm[0] <= MAX_POS_MM and dm[1] <= MAX_NRM_DEG and dm[2] <= MAX_UV_TEXELS
    return (out if ok else None), dm


def models(d):
    for f in sorted(os.listdir(d)):
        if f.endswith('.mdl'):
            yield os.path.join(d, f)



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
        d = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, 'app', 'assets_open')
        before = after = 0
        rows, kept = [], []
        for p in models(d):
            b = open(p, 'rb').read()
            out, dm = convert(b)
            if dm is None:
                continue
            before += len(b)
            after += len(out) if out else len(b)
            rows.append((dm, os.path.basename(p)))
            if out is None:
                kept.append(os.path.basename(p))
        for key, name in ((0, 'pos mm'), (1, 'nrm deg'), (2, 'uv texels')):
            w = sorted(rows, key=lambda r: -r[0][key])[:3]
            print('worst %-9s ' % name + ', '.join('%s %.3f' % (n, dm[key]) for dm, n in w))
        print('%d models: %.1f MB -> %.1f MB (%.0f%%); kept as they were: %s' % (
            len(rows), before / 1048576, after / 1048576, 100 * after / max(before, 1), ', '.join(kept) or 'none'))
    elif cmd == 'inplace':
        refuse_repo_assets(sys.argv[2])
        for p in models(sys.argv[2]):
            out, _ = convert(open(p, 'rb').read())
            if out:
                open(p, 'wb').write(out)
    elif cmd == 'pack':
        zi, zo = zipfile.ZipFile(sys.argv[2]), zipfile.ZipFile(sys.argv[3], 'w')
        n = 0
        for info in zi.infolist():
            raw = zi.read(info)
            if info.filename.startswith('assets/') and info.filename.endswith('.mdl'):
                out, _ = convert(raw)
                if out:
                    raw, n = out, n + 1
            zo.writestr(info, raw, compress_type=info.compress_type)
        zo.close()
        print('%d models packed slim' % n)
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
