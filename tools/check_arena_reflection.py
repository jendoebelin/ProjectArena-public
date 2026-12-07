"""The floor's baked reflection (render.cpp, SH_ARENA_REFLECTION) draws the court's thin uprights, its waist line, the
end portals and the end zones' hex from numbers of its own, the court's as tools/blender/make_arena.py builds it, and its
box (drawArenaFloorReflection) is the court's inside. Change the court there and this says which of them to change
here too. And arena_reflection.cube is whole: ARC1, a power-of-two face, every level down to 1 x 1.

python -I tools/check_arena_reflection.py   (tools/run_tests.bat runs it)"""
import math
import os
import re
import struct
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
arena = open(os.path.join(ROOT, 'tools', 'blender', 'make_arena.py'), encoding='utf-8').read()
render = open(os.path.join(ROOT, 'app', 'src', 'render.cpp'), encoding='utf-8').read()
bad = []


def num(pattern, n, text=arena):
    m = re.search(pattern, text)
    if not m:
        bad.append('make_arena.py: not found: ' + pattern)
        return [0.0] * n
    return [float(v) for v in m.groups()]


def stop_if_bad():
    if bad:
        print('check_arena_reflection: ' + '\n  '.join(['the floor\'s reflection and the court disagree:'] + bad))
        sys.exit(1)


HX, HY, H = num(r'\nHX, HY, H = ([\d.]+), ([\d.]+), ([\d.]+)\n', 3)
FOUL, = num(r'\nFOUL = ([\d.]+)\n', 1)
m = re.search(r'\nRIBS = \[([^\]]+)\]', arena)
ribs = [float(v) for v in m.group(1).split(',')] if m else []
if len(ribs) < 2:
    bad.append('make_arena.py: not found: RIBS = [...] (two ribs or more)')
cell, = num(r'def hex_card\([^)]*cell=([\d.]+)\)', 1)
z0, z1d, y0d = num(r'z0, z1, y0 = ([\d.]+), H - ([\d.]+), HY - ([\d.]+)', 3)
waist, = num(r"neon\(b, \(-FOUL, y, ([\d.]+)\), \(FOUL, y, [\d.]+\), 'white'", 1)
big, small = num(r'r, gl = \(([\d.]+), [\d.]+\) if big else \(([\d.]+), [\d.]+\)', 2)
stop_if_bad()   # (a court these no longer find: said so, rather than a traceback; the code review, 2026-12-05)

shader_start = render.find('if (uShader == 6) {')
shader = render[shader_start:render.find('oColor = vec4(light * uTint.rgb, 0.0);', shader_start)]
draw = render[render.find('void Renderer::drawArenaFloorReflection'):]
draw = draw[:draw.find('\n}\n')]


def has(text, where, value, what):
    s = ('%.6f' % value).rstrip('0').rstrip('.')
    if not re.search(r'(?<![\d.])' + re.escape(s) + r'(?![\d])', text):
        bad.append('%s: %s should be %s (make_arena.py)' % (where, what, s))


steps = {round(b - a, 6) for a, b in zip(ribs, ribs[1:])}
if len(steps) != 1:
    bad.append('make_arena.py: the ribs are no longer evenly spaced; the shader takes them so')
has(shader, 'render.cpp shader', ribs[1] - ribs[0], 'the ribs\' spacing')
has(shader, 'render.cpp shader', FOUL, 'the foul line (the big ribs, the waist line\'s end)')
has(shader, 'render.cpp shader', big, 'the big ribs\' radius')
has(shader, 'render.cpp shader', small, 'the other ribs\' radius')
has(shader, 'render.cpp shader', waist, 'the waist line\'s height')
has(shader, 'render.cpp shader', HY - y0d, 'the end portal\'s half width')
has(shader, 'render.cpp shader', z0, 'the end portal\'s bottom')
has(shader, 'render.cpp shader', H - z1d, 'the end portal\'s top')
has(shader, 'render.cpp shader', HY - 0.02, 'the back wall hex\'s half width')
has(shader, 'render.cpp shader', 2 * (HY - 0.02), 'the back wall hex\'s width')
has(shader, 'render.cpp shader', (HX - FOUL - 0.04) / 2, 'the side walls\' hex half length')
has(shader, 'render.cpp shader', HX - FOUL - 0.04, 'the side walls\' hex length')
has(shader, 'render.cpp shader', (HX + FOUL) / 2, 'the side walls\' hex middle')
has(shader, 'render.cpp shader', 4 * cell, 'the hex tile\'s width')
has(shader, 'render.cpp shader', round(4 * cell * math.sqrt(3), 6), 'the hex tile\'s height')
has(shader, 'render.cpp shader', H - 0.02, 'the hex\'s top')
has(shader, 'render.cpp shader', HX, 'the court\'s half length (where the floor ends)')
has(shader, 'render.cpp shader', HY, 'the court\'s half width (where the floor ends)')
for v, what in ((HX, 'half length'), (H / 2, 'half height'), (HY, 'half width')):
    has(draw, 'render.cpp drawArenaFloorReflection', v, 'the box\'s ' + what)

cube = os.path.join(ROOT, 'app', 'assets_open', 'arena_reflection.cube')
data = open(cube, 'rb').read()
if data[:4] != b'ARC1':
    bad.append('arena_reflection.cube: not ARC1')
else:
    size, levels, zero = struct.unpack('<3I', data[4:16])
    want = 16 + sum(6 * (size >> k) ** 2 * 4 for k in range(levels))
    if size < 2 or size & (size - 1) or levels != size.bit_length() or zero or len(data) != want:
        bad.append('arena_reflection.cube: face %d, %d levels, %d bytes (want %d)' % (size, levels, len(data), want))
stop_if_bad()
print('check_arena_reflection: the floor\'s reflection matches the court; arena_reflection.cube %d x %d, %d levels'
      % (size, size, levels))
