"""The licensed music for one build (app/assets_music), into a build folder: the sounds and their event map, and the
menu music once, as Opus or as the WAV (0.3.33; from astrobleem's Arena-Game.zip, 2026-12-24).
Usage: python -I tools/stage_music.py opus|wav <folder>"""
import os
import shutil
import sys

SRC = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'app', 'assets_music', 'assets', 'music')
TRACK = 'sc_LobbyBackground'

kind, out = sys.argv[1:]
if kind not in ('opus', 'wav'):
    sys.exit('stage_music: opus or wav')
want = [f for f in sorted(os.listdir(SRC)) if f.endswith('.wav') and not f.startswith(TRACK)] + ['events.txt', TRACK + '.' + kind]
if kind == 'opus':
    want.append('libopus.txt')   # (its decoder's licence, beside it)
os.makedirs(out, exist_ok=True)
for f in os.listdir(out):   # (what an earlier build left)
    if f not in want:
        os.remove(os.path.join(out, f))
for f in want:
    shutil.copyfile(os.path.join(SRC, f), os.path.join(out, f))
print('music: %s, %d bytes' % (want[-2] if kind == 'opus' else want[-1], os.path.getsize(os.path.join(SRC, TRACK + '.' + kind))))
