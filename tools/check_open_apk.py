"""Release safety check: every asset inside the APK must be byte-identical to a file in the open asset set
(app/assets_open), or to the licensed music (app/assets_music/assets: Suno, used under its terms), or be exactly
what tools/compress_audio.py makes from one of their sounds (0.3.28), so nothing
extracted from the original game can slip into a shared build.
Usage: python -I tools/check_open_apk.py <apk> <asset_dir> [<music_dir>]"""
import hashlib
import os
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compress_audio  # noqa: E402  (0.3.28: the shipped sounds are IMA ADPCM)
import compress_models  # noqa: E402  (0.3.28: and the models slim)
import compress_textures  # noqa: E402  (0.3.28: and the textures ASTC)

TEX_USE = compress_textures.usage()


def compressed_as(raw):
    """the bytes tools/compress_audio.py ships for this open-set sound (None: it keeps it as it is)"""
    return compress_audio.convert(raw)[0]


apk, roots = sys.argv[1], sys.argv[2:]
bad, n = [], 0
with zipfile.ZipFile(apk) as z:
    for info in z.infolist():
        if not info.filename.startswith('assets/') or info.is_dir():
            continue
        n += 1
        rel = info.filename[len('assets/'):]
        srcs = [os.path.join(r, rel.replace('/', os.sep)) for r in roots]
        src = next((s for s in srcs if os.path.isfile(s)), srcs[0])
        if not os.path.isfile(src):
            bad.append(rel + ' (not in the open set)')
        else:
            got, want = z.read(info), open(src, 'rb').read()
            sound = rel.lower().endswith('.wav') and compressed_as(want) == got
            model = rel.endswith('.mdl') and compress_models.convert(want)[0] == got
            tname = rel[4:-4] if rel.startswith('tex/') and rel.endswith('.tex') else None
            texture = tname is not None and compress_textures.cached(
                want, tname, TEX_USE.get(tname, bool(compress_textures.COLOUR_CODE.match(tname)))) == got
            if got != want and not sound and not model and not texture:
                bad.append(rel + ' (differs from the open set)')
if bad:
    print('APK asset check FAILED:\n  ' + '\n  '.join(bad[:20]))
    sys.exit(1)
print('APK asset check: %d assets, all from the open set or the licensed music' % n)
