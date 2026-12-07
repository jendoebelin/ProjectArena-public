"""The game's sound effects as IMA ADPCM (0.3.28): a quarter the size of 16-bit PCM, the format the music already uses
(app/src/ima_adpcm.h: the Microsoft WAV kind, format 0x11). Only the copy that ships is converted: the repository keeps
its PCM files, and every tool that reads them stays as it is.

  python -I tools/compress_audio.py check [DIR...]      every PCM .wav's damage after a round trip, a line each, and
                                                        a summary; sends nothing, writes nothing
  python -I tools/compress_audio.py pack FILE.apk OUT.apk   the APK's assets/**/*.wav that are 16-bit PCM, re-encoded
                                                        (stored, not deflated: the game reads them with AAsset_read)
  python -I tools/compress_audio.py inplace DIR          the same for a folder of assets (the PC build's copy)
  python -I tools/compress_audio.py ab DIR OUTDIR        each clip before and after, for listening

The damage, per clip (the decoder is the game's, ported line by line):
  snr     signal over the error, dB (higher is better; under ~20 dB the hiss is easy to hear)
  peak    the largest single sample's error, as a share of full scale
  loud    the change in loudness (RMS), dB
  highs   the change in energy above 8 kHz, dB (ADPCM's error is noise, which adds highs)
A clip passes with snr >= MIN_SNR and |loud| <= MAX_LOUD; one that fails ships as PCM (`pack` keeps it as it was).
"""
import io
import math
import os
import struct
import sys
import wave
import zipfile

import numpy as np

STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
        107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
        876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
        5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
        27086, 29794, 32767]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8]
BLOCK = 1024          # bytes a block for each channel (the music's: 2048 for its stereo)
# (24 dB, 0.3.29's release check, 2026-12-05: at 18 TargetHit went as ADPCM at 21.1, its attack's first 10 ms off by
# 17 dB under the sound itself; every other clip is at 25 or more, its worst 10 ms 24 dB or more under. 62 KB as PCM)
MIN_SNR, MAX_LOUD = 24.0, 0.5
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read_pcm(raw):
    """16-bit PCM WAV bytes -> (int16 array [frames, ch], rate) or None (another format)"""
    try:
        w = wave.open(io.BytesIO(raw))
    except (wave.Error, EOFError):
        return None
    if w.getsampwidth() != 2 or w.getnchannels() not in (1, 2):
        return None
    ch, rate, n = w.getnchannels(), w.getframerate(), w.getnframes()
    a = np.frombuffer(w.readframes(n), '<i2').reshape(-1, ch)
    return a, rate


def _step(code, pred, idx):
    """one code decoded, as the game does it (ima_adpcm.h: the step's share as a multiply, ffmpeg's way; the textbook
    sum of shifts rounds differently, and a file encoded one way drifts when decoded the other)"""
    st = STEP[idx]
    d = ((2 * (code & 7) + 1) * st) >> 3
    pred = pred - d if code & 8 else pred + d
    pred = -32768 if pred < -32768 else 32767 if pred > 32767 else pred
    idx += INDEX[code]
    idx = 0 if idx < 0 else 88 if idx > 88 else idx
    return pred, idx


def encode(a, rate):
    """int16 [frames, ch] -> IMA ADPCM WAV bytes (Microsoft's layout, as ima_adpcm.h reads it). Each block starts from
    the true sample, and each code is the nearest of the 16 (the decoder's own arithmetic, so no drift)"""
    frames, ch = a.shape
    align = BLOCK * ch
    spb = (BLOCK - 4) * 2 + 1          # samples a channel a block: the header's one, then 8 per 4 bytes
    blocks = []
    pred, idx = [0] * ch, [0] * ch
    for start in range(0, frames, spb):
        seg = a[start:start + spb]
        out = bytearray()
        for c in range(ch):
            pred[c] = int(seg[0, c])   # (each block starts from the true sample; the step size runs on from the last)
            out += struct.pack('<hBB', pred[c], idx[c], 0)
        codes = [[] for _ in range(ch)]
        for i in range(1, spb):
            for c in range(ch):
                s = int(seg[i, c]) if i < len(seg) else pred[c]
                sign = 8 if s < pred[c] else 0
                best = None
                for mag in range(8):   # (the nearest of the eight, in the decoder's own arithmetic)
                    p, _ = _step(sign | mag, pred[c], idx[c])
                    e = abs(s - p)
                    if best is None or e < best[0]:
                        best = (e, sign | mag)
                code = best[1]
                pred[c], idx[c] = _step(code, pred[c], idx[c])
                codes[c].append(code)
        for g in range(0, spb - 1, 8):   # 4 bytes a channel in turn, 8 samples each, the low nibble first
            for c in range(ch):
                k = codes[c][g:g + 8]
                for j in range(0, 8, 2):
                    out.append(k[j] | (k[j + 1] << 4))
        blocks.append(bytes(out))
    data = b''.join(blocks)
    fmt = struct.pack('<HHIIHHHH', 0x11, ch, rate, rate * align // spb, align, 4, 2, spb)
    fact = struct.pack('<I', frames)
    body = b'WAVE' + b'fmt ' + struct.pack('<I', len(fmt)) + fmt + b'fact' + struct.pack('<I', 4) + fact + \
        b'data' + struct.pack('<I', len(data)) + data
    return b'RIFF' + struct.pack('<I', len(body)) + body


def decode(raw):
    """IMA ADPCM WAV bytes -> int16 [frames, ch] (ima_adpcm.h decodeBlock, line by line)"""
    assert raw[:4] == b'RIFF' and raw[8:12] == b'WAVE'
    pos, ch, align, spb, frames, data = 12, 1, 0, 0, None, b''
    while pos + 8 <= len(raw):
        tag, size = raw[pos:pos + 4], struct.unpack_from('<I', raw, pos + 4)[0]
        body = raw[pos + 8:pos + 8 + size]
        if tag == b'fmt ':
            fmt_tag, ch, rate, _, align, bits, _, spb = struct.unpack_from('<HHIIHHHH', body)
            assert fmt_tag == 0x11 and bits == 4
        elif tag == b'fact':
            frames = struct.unpack_from('<I', body)[0]
        elif tag == b'data':
            data = body
        pos += 8 + size + (size & 1)
    out = []
    for b0 in range(0, len(data), align):
        blk = data[b0:b0 + align]
        pred, idx = [], []
        for c in range(ch):
            p, i, _ = struct.unpack_from('<hBB', blk, 4 * c)
            pred.append(p); idx.append(min(i, 88))
        samples = [[pred[c]] for c in range(ch)]
        pos = 4 * ch
        while pos + 4 * ch <= len(blk):
            for c in range(ch):
                for byte in blk[pos:pos + 4]:
                    for code in (byte & 15, byte >> 4):
                        pred[c], idx[c] = _step(code, pred[c], idx[c])
                        samples[c].append(pred[c])
                pos += 4
        n = min(len(s) for s in samples)
        out.append(np.array([s[:n] for s in samples], np.int16).T)
    a = np.concatenate(out) if out else np.zeros((0, ch), np.int16)
    return a[:frames] if frames is not None else a


def damage(a, b, rate):
    x, y = a.astype(np.float64) / 32768, b.astype(np.float64) / 32768
    n = min(len(x), len(y)); x, y = x[:n], y[:n]
    err = y - x
    sig = np.sqrt(np.mean(x * x)) + 1e-12
    snr = 20 * math.log10(sig / (np.sqrt(np.mean(err * err)) + 1e-12))
    loud = 20 * math.log10((np.sqrt(np.mean(y * y)) + 1e-12) / sig)

    def high(z):
        f = np.abs(np.fft.rfft(z.mean(1))) ** 2
        fr = np.fft.rfftfreq(len(z), 1 / rate)
        return f[fr > 8000].sum() + 1e-12
    highs = 10 * math.log10(high(y) / high(x))
    return snr, float(np.abs(err).max()), loud, highs


def wavs(dirs):
    for d in dirs:
        for r, _, fs in os.walk(d):
            for f in sorted(fs):
                if f.lower().endswith('.wav'):
                    yield os.path.join(r, f)


def convert(raw):
    """PCM WAV bytes -> (ADPCM bytes or None to keep it, its damage or None)"""
    pcm = read_pcm(raw)
    if pcm is None:
        return None, None
    a, rate = pcm
    enc = encode(a, rate)
    dm = damage(a, decode(enc), rate)
    ok = dm[0] >= MIN_SNR and abs(dm[2]) <= MAX_LOUD
    return (enc if ok else None), dm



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
        dirs = sys.argv[2:] or [os.path.join(ROOT, 'app', 'assets_open', 'audio')]
        before = after = 0
        worst = []
        for p in wavs(dirs):
            raw = open(p, 'rb').read()
            enc, dm = convert(raw)
            if dm is None:
                print('%-34s not 16-bit PCM: kept' % os.path.basename(p)); continue
            before += len(raw); after += len(enc) if enc else len(raw)
            worst.append((dm[0], os.path.basename(p)))
            print('%-34s %7.0f KB -> %5.0f KB  snr %5.1f dB  peak %.3f  loud %+5.2f dB  highs %+5.1f dB%s' % (
                os.path.basename(p), len(raw) / 1024, (len(enc) if enc else len(raw)) / 1024, dm[0], dm[1], dm[2], dm[3],
                '' if enc else '  KEPT AS PCM'))
        print('\n%.2f MB -> %.2f MB (%.0f%%); lowest snr: %s' % (before / 1048576, after / 1048576, 100 * after / max(before, 1),
              ', '.join('%s %.1f' % (n, s) for s, n in sorted(worst)[:3])))
    elif cmd == 'inplace':
        refuse_repo_assets(sys.argv[2])
        for p in wavs(sys.argv[2:3]):
            enc, _ = convert(open(p, 'rb').read())
            if enc:
                open(p, 'wb').write(enc)
    elif cmd == 'pack':
        src, dst = sys.argv[2], sys.argv[3]
        zi, zo = zipfile.ZipFile(src), zipfile.ZipFile(dst, 'w')
        n = 0
        for info in zi.infolist():
            raw = zi.read(info)
            if info.filename.startswith('assets/') and info.filename.lower().endswith('.wav'):
                enc, _ = convert(raw)
                if enc:
                    raw, n = enc, n + 1
            zo.writestr(info, raw, compress_type=info.compress_type)
        zo.close()
        print('%d sounds packed as IMA ADPCM' % n)
    elif cmd == 'ab':
        src, out = sys.argv[2], sys.argv[3]
        os.makedirs(out, exist_ok=True)
        for p in wavs([src]):
            raw = open(p, 'rb').read()
            pcm = read_pcm(raw)
            if pcm is None:
                continue
            a, rate = pcm
            b = decode(encode(a, rate))
            base = os.path.splitext(os.path.basename(p))[0]
            for tag, z in (('A_original', a), ('B_compressed', b)):
                w = wave.open(os.path.join(out, '%s_%s.wav' % (base, tag)), 'wb')
                w.setnchannels(z.shape[1]); w.setsampwidth(2); w.setframerate(rate); w.writeframes(z.astype('<i2').tobytes())
                w.close()
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
