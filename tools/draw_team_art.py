"""TEAM LOGO art drawn here (0.3.28), 1600 x 1050 like the other pictures in tools/team_art; tools/gen_flags.py scales
each to the flag texture. Flat shapes, a field split on a diagonal, one bold emblem filling it, so it still reads on a
jersey across the court.

- scp: THE SCORPIONS, the whole animal from above (the owner, 2026-12-02: the first, a tail over sand, wasn't "enough of
  the scorpion showing to really understand what it is")
- frg: THE FORGERS, a big anvil and a raised hammer (the first's anvil went to a grey smudge at play distance)
- svg: THE SAVAGES, a sabre-tooth's skull with burning eyes (the owner: "i like the name savages ... The slashes seem
  not the right level of cool"; a beast, nowhere near the imagery the name was once used against)

Usage: python -I tools/draw_team_art.py [code ...]   (all three if none)
"""
import math
import os
import sys

from PIL import Image, ImageDraw

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'team_art')
W, H, S = 1600, 1050, 4


class Art:
    def __init__(self, bg, band=None, band_pts=None):
        self.im = Image.new('RGB', (W * S, H * S), bg)
        self.d = ImageDraw.Draw(self.im)
        self.k, self.ox, self.oy = 1.0, 0.0, 0.0
        if band:
            self.poly(band_pts or [(0, 1050), (0, 760), (1600, 140), (1600, 430), (760, 1050)], band)

    def at(self, k, ox, oy):   # later shapes drawn round (0, 0), scaled k, placed at (ox, oy)
        self.k, self.ox, self.oy = k, ox, oy

    def P(self, x, y):
        return ((self.ox + x * self.k) * S, (self.oy + y * self.k) * S)

    def poly(self, pts, c):
        self.d.polygon([self.P(x, y) for x, y in pts], fill=c)

    def dot(self, x, y, r, c):
        (a, b), rr = self.P(x, y), r * self.k * S
        self.d.ellipse([a - rr, b - rr, a + rr, b + rr], fill=c)

    def ell(self, x, y, rx, ry, c):
        a, b = self.P(x, y)
        self.d.ellipse([a - rx * self.k * S, b - ry * self.k * S, a + rx * self.k * S, b + ry * self.k * S], fill=c)

    def rrect(self, x0, y0, x1, y1, r, c):
        self.d.rounded_rectangle([self.P(x0, y0), self.P(x1, y1)], radius=int(r * self.k * S), fill=c)

    def line(self, pts, w, c):   # a thick polyline, joints rounded
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            self.d.line([self.P(x0, y0), self.P(x1, y1)], fill=c, width=int(w * self.k * S))
        for x, y in pts:
            self.dot(x, y, w / 2, c)

    def save(self, code):
        os.makedirs(OUT, exist_ok=True)
        self.im.resize((W, H), Image.LANCZOS).save(os.path.join(OUT, code + '.png'), optimize=True)


def bez(p0, p1, p2, p3, t):
    m = 1 - t
    return (m ** 3 * p0[0] + 3 * m * m * t * p1[0] + 3 * m * t * t * p2[0] + t ** 3 * p3[0],
            m ** 3 * p0[1] + 3 * m * m * t * p1[1] + 3 * m * t * t * p2[1] + t ** 3 * p3[1])


def arc(cx, cy, rx, ry, a0, a1, n=30):   # degrees, 0 = right, 90 = down
    return [(cx + rx * math.cos(math.radians(a0 + (a1 - a0) * i / n)), cy + ry * math.sin(math.radians(a0 + (a1 - a0) * i / n)))
            for i in range(n + 1)]


def scorpions():
    SAND, BAND, BODY, HI, STING = '#E3A646', '#C98A33', '#1C1820', '#3D3546', '#E5233A'
    a = Art(SAND, BAND)
    a.at(1.12, 760, 583)
    for side in (-1, 1):   # legs: four a side, bent at the knee
        for k in range(4):
            y0 = -95 + 44 * k
            a.line([(side * 55, y0), (side * (150 + 14 * k), y0 - 38 + 6 * k), (side * (205 + 18 * k), y0 + 42 + 20 * k)], 28, BODY)
    for side in (-1, 1):   # arms and claws, forward and out
        a.line([(side * 45, -165), (side * 130, -215), (side * 150, -290)], 42, BODY)
        hx, hy = side * 165, -360
        a.ell(hx, hy, 70, 88, BODY)
        a.poly([(hx - 20, hy - 100), (hx + 20, hy - 100), (hx + side * 6, hy - 18)], SAND)   # between its fingers
        a.ell(hx - side * 22, hy + 12, 15, 22, HI)
    a.ell(0, -150, 86, 66, BODY)   # the head plate, then plates narrowing to the tail
    for k in range(7):
        y, w = -90 + 37 * k, 92 - 6 * k
        a.rrect(-w, y - 21, w, y + 21, 19, BODY)
        a.line([(-w + 16, y - 20), (w - 16, y - 20)], 5, HI)
    a.dot(-26, -160, 10, HI); a.dot(26, -160, 10, HI)
    path = (0, 160), (10, 330), (300, 350), (300, -120)   # the tail, round to the right and up; the stinger hooked back
    n = 60
    pts = [bez(*path, t / n) for t in range(n + 1)]
    for i, (x, y) in enumerate(pts):
        a.dot(x, y, 44 - 20 * i / n, BODY)
    for i, (x, y) in enumerate(pts):
        if i % 8 == 4:
            r = 44 - 20 * i / n
            a.dot(x - r * 0.35, y - r * 0.2, r * 0.22, HI)
    tx, ty = pts[-1]
    a.ell(tx - 4, ty - 52, 34, 44, STING)
    for i, (x, y) in enumerate([bez((tx - 8, ty - 90), (tx - 20, ty - 150), (tx - 95, ty - 150), (tx - 105, ty - 100), t / 12)
                                for t in range(13)]):
        a.dot(x, y, 17 - 1.1 * i, STING)
    a.save('scp')


def forgers():
    BG, BAND = '#1C1B1F', '#5A1A12'
    STEEL, STEEL_D, STEEL_L, WOOD, SPARK, SPARK2 = '#B7C2CF', '#7D8A99', '#E4EAF1', '#9A5A22', '#FF8A00', '#FFD23F'
    a = Art(BG, BAND, [(560, 1050), (1600, 0), (1600, 1050)])
    a.at(1.0, 800, 560)
    # the anvil: horn to the left, a broad face, the waist and the foot (wide, filling the lower half)
    a.poly([(-470, 40), (-250, 0), (330, 0), (360, 40), (360, 120), (-150, 120), (-260, 95)], STEEL)   # horn and face
    a.poly([(-470, 40), (-250, 0), (330, 0), (345, 18), (-260, 18)], STEEL_L)                          # its lit top
    a.poly([(-120, 120), (230, 120), (180, 260), (-70, 260)], STEEL_D)                                 # the waist
    a.poly([(-230, 260), (340, 260), (390, 380), (-280, 380)], STEEL)                                  # the foot
    a.poly([(60, 120), (230, 120), (180, 260), (60, 260)], '#6B7787')                                  # its shade
    # the hammer, raised over it: a thick handle up to the right, a big head
    a.line([(250, -150), (560, -430)], 46, WOOD)
    a.poly([(110, -330), (230, -440), (420, -230), (300, -120)], STEEL)
    a.poly([(110, -330), (230, -440), (260, -405), (140, -298)], STEEL_L)
    # the spark burst where it strikes: three big rays and a star
    for ang, ln in ((200, 260), (235, 200), (300, 230), (330, 190), (165, 170)):
        r = math.radians(ang)
        x1, y1 = 60 + ln * math.cos(r), -40 + ln * math.sin(r)
        nx, ny = -math.sin(r) * 22, math.cos(r) * 22
        a.poly([(60 + nx, -40 + ny), (60 - nx, -40 - ny), (x1, y1)], SPARK)
    a.poly([(60, -120), (82, -62), (140, -40), (82, -18), (60, 40), (38, -18), (-20, -40), (38, -62)], SPARK2)
    a.save('frg')


def savages():
    BLACK, RED, BONE, BONE_D, EYE, EYE2 = '#141414', '#9E1B12', '#ECE3CF', '#B9AD92', '#FF3B1F', '#FFC21A'
    a = Art(BLACK, RED, [(0, 0), (520, 0), (1080, 1050), (560, 1050)])
    a.poly([(1180, 0), (1600, 0), (1600, 300)], RED)
    a.at(0.95, 800, 470)
    # a sabre-tooth's skull, face on: a low cranium with a crest along its top, cheekbones swept wide, a short muzzle
    a.ell(0, -175, 205, 150, BONE)
    a.poly([(-30, -230), (0, -365), (30, -230)], BONE)                                    # the crest
    for side in (-1, 1):
        a.poly([(side * 170, -150), (side * 420, -60), (side * 390, 60), (side * 220, 90)], BONE)   # the cheekbones
    a.poly([(-215, -120), (215, -120), (175, 150), (115, 255), (-115, 255), (-175, 150)], BONE)
    a.rrect(-150, 225, 150, 300, 28, BONE)                                                # the upper jaw
    for side in (-1, 1):   # the sabres: long, curving in, past the jaw nearly to the field's foot
        x0 = side * 100
        fang = [bez((x0 - 38 * side, 270), (x0 - 52 * side, 440), (x0 - 8 * side, 560), (x0 + 22 * side, 610), t / 12) for t in range(13)] + \
               [bez((x0 + 22 * side, 610), (x0 + 42 * side, 520), (x0 + 48 * side, 400), (x0 + 44 * side, 270), t / 12) for t in range(1, 13)]
        a.poly(fang, BONE)
        a.poly([(x0 + 18 * side, 290), (x0 + 44 * side, 280), (x0 + 30 * side, 500)], BONE_D)   # its shaded side
    for k in (-1, 0, 1):   # the small teeth between them
        a.poly([(k * 32 - 13, 295), (k * 32 + 13, 295), (k * 32, 340)], BONE)
    for side in (-1, 1):   # the eye sockets, big, slanted and burning
        a.poly([(side * 55, -95), (side * 240, -150), (side * 270, -25), (side * 105, 25)], BLACK)
        a.ell(side * 165, -55, 52, 36, EYE)
        a.ell(side * 165, -55, 24, 16, EYE2)
    a.poly([(0, 45), (-62, 115), (-26, 165), (0, 140), (26, 165), (62, 115)], BLACK)        # the nose
    a.line([(-60, -300), (-30, -235), (-70, -180)], 11, BONE_D)                             # a crack
    for side in (-1, 1):
        a.line([(side * 230, -140), (side * 70, -170)], 14, BONE_D)                         # the brow
        a.line([(side * 250, 70), (side * 150, 160)], 10, BONE_D)                           # the cheek's edge
    a.save('svg')


DRAW = {'scp': scorpions, 'frg': forgers, 'svg': savages}

if __name__ == '__main__':
    for code in sys.argv[1:] or list(DRAW):
        DRAW[code]()
        print('team_art/%s.png' % code)
