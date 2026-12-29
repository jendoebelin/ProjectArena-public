"""Build the Project Arena "open" asset set (original art, no CCP content) into app/assets_open.

Pipeline
  1. tools/gen_open_textures.py      procedural textures (PNG for Blender, .tex for the app)
  2. tools/blender/make_arena.py     court + stadium in one Cycles scene, lightmaps baked   -> build/open_src/*.npz
     tools/blender/make_props.py     ball, spawner, gauntlet, knuckle guard, shield, strike ring, avatar
  3. tools/gen_open_audio.py         the synthesized sound set
  4. this script                     npz -> .mdl (welded, per-material shaders from tools/blender/palette.py),
                                     lightmaps -> .tex, floor + mirrored-light reflection layer, collision and the roughness-prefiltered arena_reflection.cube

Usage: python -I tools/build_open_assets.py [--preview] [--skip-blender | --skip-arena] [--arena-only] [--audio]
  --skip-blender  no Blender runs: the models are rebuilt from the exports already in build/open_src
  --skip-arena    keep the baked court / stadium exports, re-export the props, heads and bodies
  --arena-only    the textures and the court / stadium only (no props, heads, bodies or sounds: those stay as they are);
                  with --skip-blender, from the court / stadium exports already there (e.g. after a palette change)
  --audio         also rebuild the sound set (tools/gen_open_audio.py; it changes three committed sounds, see there)
  --preview       a quick, low-quality arena bake

A rebuild changes only what changed: a model is written only when it is a different model (write_model; Blender
exports the same triangles in another order on every run, which is not a change), and the sounds stay as they are
unless --audio is given. The run ends with the list of the models it wrote; commit those only if they were meant to
change. The textures (tools/gen_open_textures.py, every run) and the skinned bodies (tools/build_body_parts.py, every
run but --arena-only) come out byte for byte the same from the same sources.

Who writes what in app/assets_open (today no file has two writers):
  this script                arena, court_*, floor*, environment, stadium_fx, env_fx, arena.col, arena_reflection.cube, tex/open_*_lm;
                             the props (props.npz: ball, spawner, gauntlets and their hand / cuff parts, knuckle
                             guard, shield, strike ring, head, torso); the head parts (avatar_head_*.npz: hair with
                             its .swing, gear and visors with their .tuck, masks); an assets_clean model that is
                             missing here (none is today: this script builds all their names)
  tools/build_body_parts.py  av_bhead_*, av_top_*, av_tpulse_*, av_bottom_*, av_wfade_*, tex/open_design_*,
                             tex/open_pat_*, app/src/avatar_bodies.inc
  tools/gen_open_textures.py the other tex/open_* textures
  tools/gen_open_audio.py    audio/ (only with --audio)
  not run from here          tex/room_pictures (make_room_pictures.py: needs the PC app built),
                             tex/flag_* (gen_flags.py), tex/fx_* (gen_crowd_fx.py), vr_splash.png (gen_splash.py),
                             contributed models (import_glb.py), tutorials/ (make_tutorial.py), the four characters
                             (contrib/character, 0.3.27: av_bhead_m4/m5/f4/f5, av_hair_11-14_*, tex/sable_*, rowan_*,
                             tessa_*; copied in), BUILD 4 and 5's av_build_*.grd (tools/bake_build_shapes.py)
"""
import math
import os
import re
import shutil
import struct
import subprocess
import zipfile
import sys

import numpy as np
from PIL import Image, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'blender'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import palette  # noqa: E402
import frames  # noqa: E402
import ctlhand_spec  # noqa: E402
import live_hand_spec  # noqa: E402

SRC = os.path.join(ROOT, 'build', 'open_src')
OUT = os.path.join(ROOT, 'app', 'assets_open')
CLEAN = os.path.join(ROOT, 'app', 'assets_clean')
BLENDER = r'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe'

SH_LIT, SH_COURT, SH_ADD, SH_UNLIT, SH_TRANS, SH_LM = 0, 1, 2, 3, 4, 5
TWOSIDED = 1
SOFTLINE = 128   # (render.h MAT_SOFTLINE: a soft line, turned about its line to face the eye: soft_lines below)


# ---------------------------------------------------------------- npz -> primitive groups
def load_npz(path):
    d = np.load(path)
    names = [str(n).split('.')[0] for n in d['names']]
    groups = {}
    for mi, name in enumerate(names):
        sel = np.nonzero(d['mat'] == mi)[0]
        if len(sel) == 0:
            continue
        g = groups.setdefault(name, {k: [] for k in ('pos', 'nrm', 'uv0', 'uv1')})
        for k in g:
            g[k].append(d[k][sel])
    for g in groups.values():
        for k in g:
            g[k] = np.concatenate(g[k])
    lm = d['lightmap'].astype(np.float32) if 'lightmap' in d.files else None
    return groups, lm


def weld(g):
    """Unindexed corners -> unique vertices + indices (rounded to sub-mm / 1e-4 uv)."""
    key = np.c_[np.round(g['pos'] * 2e4), np.round(g['nrm'] * 1e3), np.round(g['uv0'] * 1e4), np.round(g['uv1'] * 2e4)]
    if 'col' in g:   # (a model with shaded faces, build_props: a vertex of each shade its own)
        key = np.c_[key, g['col']]
    _, first, inv = np.unique(key.astype(np.int64), axis=0, return_index=True, return_inverse=True)
    return {k: v[first] for k, v in g.items()}, inv.reshape(-1).astype(np.uint32)


def team_flag(name, kind):
    """NATIONS: a team end's light, glow or glass (name ..._t0 / _t1) is marked with channel 8 / 9 (material flags bits
    8-11), so the game can give that end a country's colour (render.cpp setSideColors). Lit surfaces keep their baked
    colour."""
    if kind in ('emit', 'fx', 'glass') and re.search(r'_t[01]$', name):
        return (8 + int(name[-1])) << 8
    return 0


def material(name, lm_tex=None, lm_scale=1.0):
    """(shader, tint, emissive, uv channel, flags, diffuse texture) for a palette material."""
    sh, tint, em, uv, flags, tex = material_base(name, lm_tex, lm_scale)
    d = palette.P.get(name)
    return sh, tint, em, uv, flags | (team_flag(name, d['kind']) if d else 0), tex


def material_base(name, lm_tex=None, lm_scale=1.0):
    d = palette.P.get(name)
    if d is None:
        print('  WARN unknown material', name)
        return SH_LIT, (0.5, 0.5, 0.5, 1), (0, 0, 0, 0), 0, 0, ''
    k = d['kind']
    if k == 'lit':
        return SH_LM, (lm_scale, lm_scale, lm_scale, 1), tuple(d['f0']) + (d['gloss'],), 1, 0, lm_tex or ''
    if k == 'emit':
        return SH_UNLIT, tuple(d['show']) + (1,), (0, 0, 0, 0), 0, 0, ('open_' + d['tex']) if d.get('tex') else ''
    if k == 'glass':
        return SH_TRANS, tuple(d['rgb']) + (d['alpha'],), (0, 0, 0, 0), 0, TWOSIDED, ''
    if k == 'fx':
        return SH_ADD, tuple(d['show']) + (1,), (0, 0, 0, 0), 0, TWOSIDED | (SOFTLINE if d.get('softline') else 0), \
            ('open_' + d['tex']) if d.get('tex') else ''
    sh = {'unlit': SH_UNLIT, 'add': SH_ADD, 'lit': SH_LIT, 'trans': SH_TRANS}[d.get('shader', 'lit')]
    tint = tuple(d.get('rgb', (1, 1, 1))) + (d.get('alpha', 1.0),)
    return sh, tint, tuple(d.get('em', (0, 0, 0))) + (d.get('gloss', d.get('metal', 0.0)),), 0, d.get('flags', 0), \
        ('open_' + d['tex']) if d.get('tex') else ''


# ---------------------------------------------------------------- a model is written only when it changed
# Blender's exports are not stable: two runs of the same script give the same triangles in another order, with normals
# that differ in the last bit (make_props.py run twice in Blender 5.2, 2026-11-09), so the welded models come out in
# other bytes that draw the same. Every rebuild would rewrite every model, the ones nobody changed among them. A
# model's file is kept when the new one is the same model: the same header, sections and materials, positions, uvs,
# colours and skin weights bit for bit, normals within NORMAL_TOL, each section the same triangles (in any order, each
# with its winding). Anything else, a material flag too, is a change and is written.
NORMAL_TOL = 1e-5
WRITTEN, KEPT = [], []


def _tri_set(idx):
    t = idx.reshape(-1, 3)
    k = np.argmin(t, axis=1)
    t = np.stack([t[np.arange(len(t)), (k + j) % 3] for j in range(3)], 1)   # smallest corner first, winding kept
    return t[np.lexsort(t.T[::-1])]


def same_model(old, new):
    """True when two .mdl files (bytes; layout: app/src/render.cpp loadModel) are the same model (see above)."""
    if old[:24] != new[:24] or len(old) != len(new) or old[:4] != b'SMDL':
        return False
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', old, 4)
    vsz = 52 if ver >= 3 else 44
    vo = np.frombuffer(old, np.uint8, nv * vsz, 24).reshape(nv, vsz)
    vn = np.frombuffer(new, np.uint8, nv * vsz, 24).reshape(nv, vsz)
    p = 24 + nv * vsz + ni * 4
    if old[p:] != new[p:]:   # sections and materials
        return False
    rest = np.r_[0:12, 24:vsz]   # all of a vertex but its normal (bytes 12-23)
    if not np.array_equal(vo[:, rest], vn[:, rest]):
        return False
    no = vo[:, 12:24].copy().view('<f4')
    nn = vn[:, 12:24].copy().view('<f4')
    if nv and np.abs(no.astype(np.float64) - nn).max() > NORMAL_TOL:
        return False
    io = np.frombuffer(old, '<u4', ni, 24 + nv * vsz)
    inew = np.frombuffer(new, '<u4', ni, 24 + nv * vsz)
    for st, cnt, _ in np.frombuffer(old, '<u4', ns * 3, p).reshape(-1, 3):
        if not np.array_equal(_tri_set(io[st:st + cnt]), _tri_set(inew[st:st + cnt])):
            return False
    return True


def write_model(path, data):
    """Write a model's bytes unless the file there is already the same model. Returns 'kept' or 'written'."""
    name = os.path.basename(path)
    if os.path.exists(path):
        with open(path, 'rb') as f:
            old = f.read()
        if old == data or same_model(old, data):
            KEPT.append(name)
            return 'kept'
    with open(path, 'wb') as f:
        f.write(data)
    WRITTEN.append(name)
    return 'written'


def mdl_bytes(ver, V, I, secs, mats):
    out = [b'SMDL' + struct.pack('<5I', ver, len(V), len(I), len(secs), len(mats)), V.tobytes(), I.tobytes()]
    out += [struct.pack('<3I', *s) for s in secs]
    for sh, tint, em, uv, flags, tex in mats:
        out.append(struct.pack('<I4f4f2I', sh, *tint, *em, uv, flags) + tex.encode().ljust(64, b'\0') + b''.ljust(64, b'\0'))
    return b''.join(out)


def write_mdl(path, groups, lm_tex=None, lm_scale=1.0, mats_override=None):
    verts, idxs, secs, mats = [], [], [], []
    nv = ni = 0
    for mi, name in enumerate(sorted(groups)):
        g, idx = weld(groups[name])
        n = len(g['pos'])
        v = np.zeros(n, dtype=[('p', '<f4', 3), ('n', '<f4', 3), ('u0', '<f4', 2), ('u1', '<f4', 2), ('c', 'u1', 4)])
        v['p'], v['n'], v['u0'], v['u1'] = g['pos'], g['nrm'], g['uv0'], g['uv1']
        v['c'] = 255
        if 'col' in g:   # (shaded faces, build_props: the occlusion the game's light takes from the vertex colour)
            v['c'][:, :3] = g['col'][:, None]
        verts.append(v)
        idxs.append(idx + nv)
        secs.append((ni, len(idx), mi))
        nv += n
        ni += len(idx)
        m = (mats_override or {}).get(name) or material(name, lm_tex, lm_scale)
        mats.append(m)
    V = np.concatenate(verts)
    I = np.concatenate(idxs).astype(np.uint32)
    how = write_model(path, mdl_bytes(2, V, I, secs, mats))
    print('  %-18s %7d verts %7d tris %3d mats  %s' % (os.path.basename(path), len(V), len(I) // 3, len(mats), how))


# ---------------------------------------------------------------- lightmaps
def write_tex(name, rgba_u8):
    os.makedirs(os.path.join(OUT, 'tex'), exist_ok=True)
    h, w = rgba_u8.shape[:2]
    with open(os.path.join(OUT, 'tex', name + '.tex'), 'wb') as f:
        f.write(b'STEX' + struct.pack('<3I', w, h, 0))
        f.write(np.ascontiguousarray(rgba_u8).tobytes())


def process_lightmap(name, lm, exposure, scale=2.0, out_size=None):
    """Denoise lightly, expose, store sRGB(lm * exposure / scale); the material tint multiplies `scale` back."""
    img = np.clip(lm * exposure / scale, 0, 1)
    pil = Image.fromarray((np.power(img, 1 / 2.2) * 255 + 0.5).astype(np.uint8), 'RGB')
    pil = pil.filter(ImageFilter.GaussianBlur(0.9))
    if out_size and out_size != pil.size[0]:
        pil = pil.resize((out_size, out_size), Image.LANCZOS)
    rgb = np.asarray(pil)
    rgba = np.dstack([rgb, np.full(rgb.shape[:2], 255, np.uint8)])
    write_tex(name, rgba)
    pil.save(os.path.join(SRC, name + '.png'))
    clipped = (lm * exposure / scale > 1).mean()
    print('  %-18s %dx%d  exposure %.3f  clipped %.2f%%' % (name, rgb.shape[1], rgb.shape[0], exposure, clipped * 100))


# ---------------------------------------------------------------- glow off the floor
def _flush_pairs(groups, tol=0.0012):
    """Every pair of triangles of two different groups that lie in one plane (within tol), face the same way and
    overlap (by more than 2 mm across): what fights for the same pixels on the headset. Faces turned away from each other
    in one plane (a box's bottom on a floor, two tube ends meeting) are left out: one of them is never seen."""
    tris, owner, local = [], [], []
    names = list(groups)
    for gi, name in enumerate(names):
        p = groups[name]['pos'].reshape(-1, 3, 3).astype(np.float64)
        tris.append(p)
        owner.append(np.full(len(p), gi))
        local.append(np.arange(len(p)))
    p = np.concatenate(tris)
    owner, local = np.concatenate(owner), np.concatenate(local)
    n = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    area = np.linalg.norm(n, axis=1)
    ok = area > 1e-10
    idx = np.nonzero(ok)[0]
    n = n[ok] / area[ok, None]
    d = np.einsum('ij,ij->i', n, p[ok][:, 0])
    lo, hi = p[ok].min(1), p[ok].max(1)
    # the plane without its side (|normal|, one sign), so both faces of a plane meet in one group
    big = np.argmax(np.abs(n), axis=1)
    sgn = np.sign(n[np.arange(len(n)), big])
    key = np.round(n * sgn[:, None], 3)
    ds = d * sgn
    order = np.lexsort((ds, key[:, 2], key[:, 1], key[:, 0]))
    out = []
    i, N = 0, len(order)
    while i < N:
        j = i
        while j + 1 < N and (key[order[j + 1]] == key[order[i]]).all():
            j += 1
        g = order[i:j + 1]
        g = g[np.argsort(ds[g])]
        for a in range(len(g)):
            b = a + 1
            while b < len(g) and ds[g[b]] - ds[g[a]] <= tol:
                A, B = g[a], g[b]
                if owner[idx[A]] != owner[idx[B]] and sgn[A] == sgn[B]:
                    ov = np.minimum(hi[A], hi[B]) - np.maximum(lo[A], lo[B])
                    if (ov > -1e-9).all():
                        # how far they overlap within the plane, along two lines in it (a tube's slanted facet: its
                        # length and its width, not the box round it)
                        ax0 = np.eye(3)[int(np.argmin(np.abs(n[A])))]
                        u = np.cross(n[A], ax0)
                        u /= np.linalg.norm(u)
                        v = np.cross(n[A], u)
                        pa, pb = p[idx[A]], p[idx[B]]
                        both = all(min((pa @ w).max(), (pb @ w).max()) - max((pa @ w).min(), (pb @ w).min()) > 0.002
                                   for w in (u, v))
                        if both:
                            out.append((names[owner[idx[A]]], int(local[idx[A]]), names[owner[idx[B]]],
                                        int(local[idx[B]]), n[A]))
                b += 1
        i = j + 1
    return out


def _parts(g):
    """A group's triangles in their connected pieces (a box, a tube, a card): a piece number per triangle."""
    p = np.round(g['pos'] * 1e5).astype(np.int64)
    _, inv = np.unique(p, axis=0, return_inverse=True)
    inv = inv.reshape(-1, 3)
    parent = np.arange(inv.max() + 1)

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    for a, b, c in inv:
        ra, rb, rc = find(a), find(b), find(c)
        parent[rb] = ra
        parent[find(rc)] = ra
    return np.array([find(t[0]) for t in inv])


def seat_light_line(groups):
    """The stadium's floor-edge light line on top of the dais, just inside its edge (astrobleem's Quest 3, 2026-12-03:
    "a couple blinking dots in the outside edges of his rooms"). Exports before then hang it on the dais's outer face,
    2 cm under its top and behind its rounded edge, where only a sliver under a pixel shows from the court: dots that
    come and go as you move, on any headset that looks closely enough. Here each bar is moved 6 cm in and up onto the
    top (1 mm clear of it), the side bars stopping where the end bars start; make_arena.py builds it there from then
    on, and a new export is left as it is."""
    g = groups.get('light_line')
    if g is None:
        return
    P = g['pos']   # (x along the court, y up, z across)
    side = np.abs(P[:, 2]) > 5.505
    end = np.abs(P[:, 0]) > 12.505
    if not (side.any() or end.any()):
        return   # (already on top)
    P = P.copy()
    P[side, 2] -= 0.06 * np.sign(P[side, 2])
    P[side, 0] *= 12.45 / 12.5
    P[end, 0] -= 0.06 * np.sign(P[end, 0])
    P[end, 2] *= 5.47 / 5.5
    P[:, 1] += 0.031
    g['pos'] = P
    print('  stadium: the light line moved onto the dais (%d corners)' % len(P))


def drop_ceiling_wires(groups):
    """No wires or pole up into the dark (the owner, 2026-12-17 on MOJO: "the guidewires are still coming from the lights
    and the jumbotron"; 12-15: "those wouldn't be necessary"): the light ring's four corner wires and the screen pod's
    pole, halo_trim pieces reaching up to make_arena.py's old WIRE_TOP (15.2 m), are left out. make_arena.py builds
    none from then on; an older export is cut here."""
    g = groups.get('halo_trim')
    if g is None:
        return
    pid = _parts(g)
    top = g['pos'][:, 1].reshape(-1, 3).max(1)
    tall = {p for p in np.unique(pid) if top[pid == p].max() > 14.0}
    if not tall:
        return
    keep = np.repeat(~np.isin(pid, list(tall)), 3)
    for k in g:
        g[k] = g[k][keep]
    print('  stadium: the ceiling\'s wires and pole left out (%d pieces)' % len(tall))


def soft_lines(groups):
    """SOFT LINES (palette softline=w; render.cpp kVS uSoftLine): make_arena.py soft_line builds each as an upright strip
    w tall along its line (uv u 0 at its foot, 1 at its top). Here every corner goes back onto the line (down by
    (u - 1/2) w), its normal becomes the way the line runs and its uv1 (w, 0): the game turns the strip about the line to
    face the eye, so it is as wide and as bright seen from anywhere."""
    up = np.array([0.0, 1.0, 0.0], np.float32)
    for name, g in groups.items():
        w = palette.P.get(name, {}).get('softline')
        if not w:
            continue
        u = g['uv0'][:, :1]
        g['pos'] = (g['pos'] - (u - 0.5) * w * up).astype(np.float32)
        t = np.cross(up, g['nrm'])
        g['nrm'] = (t / np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-6)).astype(np.float32)
        g['uv1'] = np.c_[np.full(len(u), w), np.zeros(len(u))].astype(np.float32)
        print('  %s: a soft line %.3f m wide, %d triangles' % (name, w, len(u) // 3))


# the court's neon as soft lines (the owner, 2026-12-05, on MOJO: "there is flickering on many of the lines in the
# arena"): every neon tube (make_arena.py neon: a core 0.8 to 3.2 cm across, two crossed halo cards round it) is a line
# a pixel or less wide from the court's ends, and its crossed cards, seen edge on, are slivers: both pop on and off as
# the head moves. Here each tube's core becomes a soft line (NEON_CORE_W of its radius across, its colour) and its two
# halo cards one soft halo line (NEON_HALO_W of its radius, the halo's colour), turned to face the eye and never under
# 1.5 pixels (render.cpp uSoftMin). The cores still light the bake (they're in the scene Blender bakes); only what the
# game draws changes.
NEON_CORE_W = 4.0    # (x the tube's radius: twice its width, the light spread across it)
NEON_HALO_W = 12.0   # (make_arena.py neon: glow 0.05 to 0.2 for radii 0.004 to 0.016, about 12 radii)
NEON_TONES = ('white', 't0', 't1')


def _components(pos):
    """The connected pieces of an unindexed triangle list (corners sharing a place, to 0.1 mm): a list of triangle
    index arrays."""
    key = np.round(pos * 1e4).astype(np.int64)
    _, vid = np.unique(key, axis=0, return_inverse=True)
    vid = vid.reshape(-1, 3)
    parent = np.arange(vid.max() + 1)

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for a, b, c in vid:
        ra, rb, rc = find(a), find(b), find(c)
        parent[rb] = ra
        parent[find(rc)] = ra
    root = np.array([find(v) for v in vid[:, 0]])
    return [np.nonzero(root == r)[0] for r in np.unique(root)]


def _strip(a, c, w):
    """A soft line from a to c, w across: two triangles whose corners lie on the line (build_open_assets soft_lines'
    form: normal the way it runs, uv0.x 0 or 1 across it, uv0.y along it in metres, uv1.x its width)."""
    d = c - a
    ln = float(np.linalg.norm(d))
    t = d / ln
    corners = [(a, 0.0, 0.0), (c, 0.0, ln), (c, 1.0, ln), (a, 0.0, 0.0), (c, 1.0, ln), (a, 1.0, 0.0)]
    pos = np.array([p for p, _, _ in corners], np.float32)
    uv0 = np.array([(u, v) for _, u, v in corners], np.float32)
    return {'pos': pos, 'nrm': np.tile(t, (6, 1)).astype(np.float32), 'uv0': uv0,
            'uv1': np.tile((w, 0.0), (6, 1)).astype(np.float32)}


def _cat(parts):
    return {k: np.concatenate([p[k] for p in parts]).astype(np.float32) for k in parts[0]}


def neon_soft_lines(court):
    """Replace the neon cores (neon_white / _t0 / _t1) and their halo cards with soft lines nline_* and nhalo_*."""
    axes = []   # (a, c, r) of every tube
    for tone in NEON_TONES:
        name = 'neon_' + tone
        g = court.get(name)
        if g is None:
            continue
        P = g['pos'].reshape(-1, 3, 3)
        lines, halos = [], []
        for tris in _components(g['pos']):
            pts = np.unique(np.round(P[tris].reshape(-1, 3).astype(np.float64), 5), axis=0)
            m = pts.mean(0)
            _, _, vt = np.linalg.svd(pts - m, full_matrices=False)
            ax = vt[0]
            s = (pts - m) @ ax
            perp = (pts - m) - np.outer(s, ax)
            r = float(np.median(np.linalg.norm(perp, axis=1)))
            lo, hi = s.min() + r / 2, s.max() - r / 2   # (make_arena.py: the core is r longer than its line)
            if hi - lo < 1e-3 or r < 1e-4:
                continue
            a, c = m + ax * lo, m + ax * hi
            axes.append((a, c, r))
            lines.append(_strip(a, c, NEON_CORE_W * r))
            halos.append(_strip(a, c, NEON_HALO_W * r))
        del court[name]
        if lines:
            court['nline_' + tone] = _cat(lines)
            court['nhalo_' + tone] = _cat(halos)
            print('  %s: %d tubes as soft lines' % (name, len(lines)))
    # the halo cards round the tubes (two crossed, each along its tube): any halo triangle that lies along a tube, in a
    # plane through it, within its glow; the other halos (the foul lines', the players' rings') stay
    for hname in ('halo', 'halo_t0', 'halo_t1'):
        g = court.get(hname)
        if g is None or not axes:
            continue
        P = g['pos'].reshape(-1, 3, 3).astype(np.float64)
        cen = P.mean(1)
        nrm = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
        nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-12)
        drop = np.zeros(len(P), bool)
        for a, c, r in axes:
            d = c - a
            ln = np.linalg.norm(d)
            t = d / ln
            s = (cen - a) @ t
            off = (cen - a) - np.outer(s, t)
            near = (s > -NEON_HALO_W * r) & (s < ln + NEON_HALO_W * r) & (np.linalg.norm(off, axis=1) < 0.6 * NEON_HALO_W * r)
            drop |= near & (np.abs(nrm @ t) < 0.05)
        keep = ~drop
        n = int(drop.sum())
        if n:
            k3 = np.repeat(keep, 3)
            for key in list(g):
                g[key] = g[key][k3]
            if not keep.any():
                del court[hname]
            print('  %s: %d of its triangles were the tubes\' halo cards (now soft lines)' % (hname, n))


# the floor's thin light marks as soft lines too (the owner, 2026-12-05, on MOJO: "the line outside the arena"): the
# centre marks (2.5 cm wide, 2 mm high) and the stadium's light line on the dais (2 cm square) are slivers under a
# pixel from the far end of the court, edge on, that come and go as the head moves. Each box becomes a soft line along
# its length, BOX_SOFT_W of its width across (the bake keeps the boxes: only what the game draws changes)
BOX_SOFT = (('center_mark', 'cline'), ('light_line', 'lline'))   # (the group, the soft line's palette entry)
BOX_SOFT_W = 2.0


def box_soft_lines(groups):
    for name, soft in BOX_SOFT:
        g = groups.get(name)
        if g is None:
            continue
        P = g['pos'].reshape(-1, 3, 3)
        lines = []
        # (box by box: make_arena.py box, 12 triangles each; the light line's four meet at the corners, one piece)
        assert len(P) % 12 == 0, name
        for k in range(0, len(P), 12):
            pts = np.unique(np.round(P[k:k + 12].reshape(-1, 3).astype(np.float64), 5), axis=0)
            m = pts.mean(0)
            _, _, vt = np.linalg.svd(pts - m, full_matrices=False)
            s = (pts - m) @ vt[0]
            w = float(max(np.ptp((pts - m) @ vt[1]), np.ptp((pts - m) @ vt[2])))   # (its width: the wider of the two)
            if np.ptp(s) < 1e-3 or w < 1e-4:
                continue
            lines.append(_strip(m + vt[0] * s.min(), m + vt[0] * s.max(), BOX_SOFT_W * w))
        del groups[name]
        if lines:
            groups[soft] = _cat(lines)
            print('  %s: %d boxes as soft lines' % (name, len(lines)))


def fix_flush(groups, label, gap=0.005):
    """Two surfaces in one plane z-fight on the headset: each pixel goes to one or the other as the depth rounds, the
    farther the more, and it flickers as you move (the owner, 2026-12-03, on MOJO: "z fighting ... the far side of the
    court's arena lines"; then "the ceiling and staircases and the white line around the floor area"). Every such pair
    in an export is parted by 5 mm here, every build (make_arena.py builds the floor glow parted, GLOW_LIFT; anything
    else, in an old export or a new one, is put right here without a new bake), 15 times what the depth can tell apart
    at the court's far end and too little to see:
      - a glow card (palette kind fx: additive, writes no depth) on a solid face: the whole card 5 mm out in front of it
        (the floor-level neon's flat halo and pulse on the floor, its upright halo on the floor slab's edge, the strike
        zones' halo on their ring);
      - a light tube on the next tube along (the court's outline: white mid court, team colour beyond the foul lines,
        each tube's end reaching into the next): both ends cut back to where they meet;
      - a solid face on a solid face (a stair's light nose on its step, a stand's edge trim on its tier): the smaller
        piece's face 5 mm out, its box stretched to it.
    Glow on glow or glass writes no depth and fights nothing. The scan runs again after: none should be left."""
    kind = lambda nm: palette.P.get(nm, {}).get('kind')
    see_through = ('fx', 'glass')
    parts = {}

    def part_of(nm):
        if nm not in parts:
            parts[nm] = _parts(groups[nm])
        return parts[nm]

    def own(nm):
        if not groups[nm]['pos'].flags.writeable or groups[nm]['pos'].base is not None:
            groups[nm]['pos'] = groups[nm]['pos'].copy()
        return groups[nm]['pos'].reshape(-1, 3, 3)

    moved = {}
    done = set()
    drop = {}
    for na, ta, nb, tb, nrm in _flush_pairs(groups):
        ka, kb = kind(na), kind(nb)
        if ka in see_through and kb in see_through:
            continue
        if ka in see_through or kb in see_through:   # a glow card on a solid face: the card out in front
            nm, t = (na, ta) if ka in see_through else (nb, tb)
            pc = part_of(nm)
            key = ('card', nm, pc[t])
            if key in done:
                continue
            done.add(key)
            tri = own(nm)
            sel = pc == pc[t]
            tri[sel] += gap * nrm
            moved[nm] = moved.get(nm, 0) + int(sel.sum())
            continue
        if na.startswith('neon_') and nb.startswith('neon_'):   # two tubes along one line: one cut back to the other
            if nb == 'neon_white':   # (the white one cut: the team colour still reaches the foul line)
                na, ta, nb, tb = nb, tb, na, ta
            pa, pb = part_of(na), part_of(nb)
            key = ('tube', na, pa[ta], nb, pb[tb])
            if key in done:
                continue
            done.add(key)
            A, B = own(na), own(nb)
            sa = pa == pa[ta]
            va, vb = A[sa].reshape(-1, 3), B[pb == pb[tb]].reshape(-1, 3)
            ax = int(np.argmax(va.max(0) - va.min(0)))
            lo_ov, hi_ov = max(va[:, ax].min(), vb[:, ax].min()), min(va[:, ax].max(), vb[:, ax].max())
            if hi_ov - lo_ov > 0.05:   # (not ends reaching into each other: leave it, the scan after says so)
                continue
            # its end (inside the other) back to where the other one's end is: their ends meet, turned away from each
            # other, and nothing else lies in that plane (the joint's own plane holds the rib's glow card)
            to = lo_ov if va[:, ax].mean() < 0.5 * (lo_ov + hi_ov) else hi_ov
            v = A[sa]
            inside = (v[..., ax] >= lo_ov - 1e-6) & (v[..., ax] <= hi_ov + 1e-6)
            v[..., ax] = np.where(inside, to, v[..., ax])
            A[sa] = v
            # its end cap is then against the other tube's, inside it, never seen: dropped (in the floor's seam it lay
            # in the plane of a tile's side)
            cap = np.nonzero(sa)[0][np.abs(v[..., ax] - to).max(1) < 1e-6]
            drop.setdefault(na, set()).update(cap.tolist())
            moved[na + ' ends'] = moved.get(na + ' ends', 0) + 1
            continue
        # a solid face on a solid face: the smaller piece's face out
        pa, pb = part_of(na), part_of(nb)
        A, B = own(na), own(nb)
        va, vb = A[pa == pa[ta]].reshape(-1, 3), B[pb == pb[tb]].reshape(-1, 3)
        vol = lambda v: float(np.prod(np.maximum(v.max(0) - v.min(0), 0.001)))
        nm, T, sel = (na, A, pa == pa[ta]) if vol(va) <= vol(vb) else (nb, B, pb == pb[tb])
        if nm.startswith('neon_'):
            continue   # (never a tube's facet: the scan after says what is left)
        # (once for each piece and way it faces: a box has one face each way, and the pairs after this one still name
        # it, its face now moved)
        key = ('face', nm, (pa if nm == na else pb)[ta if nm == na else tb], tuple(np.round(nrm, 3)))
        if key in done:
            continue
        done.add(key)
        plane = float(np.dot(nrm, (A[ta] if nm == na else B[tb])[0]))
        v = T[sel]
        on = np.abs(np.einsum('...j,j->...', v, nrm) - plane) < 1e-4
        v[on] += gap * nrm
        T[sel] = v
        moved[nm] = moved.get(nm, 0) + int(on.sum())
    for nm, g in groups.items():
        g['pos'] = g['pos'].reshape(-1, 3).astype(np.float32)
        if drop.get(nm):
            keep = np.ones(len(g['pos']) // 3, bool)
            keep[sorted(drop[nm])] = False
            for k in g:
                g[k] = g[k].reshape(len(keep), 3, -1)[keep].reshape(-1, g[k].shape[-1])
            moved[nm + ' caps dropped'] = int((~keep).sum())
    left = [(a, b) for a, _, b, _, _ in _flush_pairs(groups)
            if not (kind(a) in see_through and kind(b) in see_through)]
    print('  %s: flush surfaces parted (%s)%s' % (
        label, ', '.join('%s %d' % kv for kv in sorted(moved.items())) or 'none',
        '; LEFT FLUSH: ' + ', '.join(sorted({'%s/%s' % ab for ab in left})) if left else '; none left'))


# ---------------------------------------------------------------- reflection layer
def mirrored(groups, dim):
    """Mirror emissive / glow groups below the floor (y -> -y) as additive geometry for the glossy floor."""
    out, mats = {}, {}
    for name, g in groups.items():
        d = palette.P.get(name, {})
        if d.get('kind') not in ('emit', 'fx'):
            continue
        if name.startswith(('twinkle', 'grid')) or name in ('beam', 'emblem_fx'):
            continue
        if g['pos'][:, 1].max() < 0.02:          # lies on the floor itself
            continue
        m = {k: v.copy() for k, v in g.items()}
        m['pos'][:, 1] *= -1
        m['nrm'][:, 1] *= -1
        key = 'refl_' + name
        out[key] = m
        sh, tint, em, uv, flags, tex = material(name)
        col = tuple(c * dim for c in tint[:3]) + (1,)
        mats[key] = (SH_ADD, col, (0, 0, 0, 0), 0, TWOSIDED | (flags & (0xF00 | SOFTLINE)), tex)
    return out, mats


# ---------------------------------------------------------------- collision (same layout as the original court)
TAG_ARENA, TAG_RETURN, TAG_FOUL, TAG_TEAM0, TAG_TEAM1 = 1, 2, 4, 8, 16


def write_collision(path):
    HX, HY, HZ = 9.5, 4.0, 2.5
    tris = []

    def quad(a, b, c, d, tag, n=4):
        a, b, c, d = (np.array(p, np.float32) for p in (a, b, c, d))
        for i in range(n):
            for j in range(n):
                u0, u1, v0, v1 = i / n, (i + 1) / n, j / n, (j + 1) / n

                def P(u, v):
                    return a + (b - a) * u + (d - a) * v + (a - b + c - d) * u * v
                p00, p10, p11, p01 = P(u0, v0), P(u1, v0), P(u1, v1), P(u0, v1)
                tris.append((p00, p10, p11, tag))
                tris.append((p00, p11, p01, tag))

    quad((-HX, 0, -HZ), (-HX, 0, HZ), (HX, 0, HZ), (HX, 0, -HZ), TAG_ARENA)
    quad((-HX, HY, -HZ), (HX, HY, -HZ), (HX, HY, HZ), (-HX, HY, HZ), TAG_ARENA)
    quad((-HX, 0, -HZ), (HX, 0, -HZ), (HX, HY, -HZ), (-HX, HY, -HZ), TAG_ARENA)
    quad((-HX, 0, HZ), (-HX, HY, HZ), (HX, HY, HZ), (HX, 0, HZ), TAG_ARENA)
    quad((-HX, 0, -HZ), (-HX, HY, -HZ), (-HX, HY, HZ), (-HX, 0, HZ), TAG_ARENA | TAG_RETURN | TAG_TEAM0, 3)
    quad((HX, 0, -HZ), (HX, 0, HZ), (HX, HY, HZ), (HX, HY, -HZ), TAG_ARENA | TAG_RETURN | TAG_TEAM1, 3)
    for sgn, tm in ((-1, TAG_TEAM0), (1, TAG_TEAM1)):
        x0, x1 = sorted((sgn * 4.75, sgn * HX))
        tag = TAG_ARENA | TAG_FOUL | tm
        y0, y1, z = 0.05, 3.97, HZ - 0.05
        quad((x0, y0, -z), (x0, y0, z), (x1, y0, z), (x1, y0, -z), tag)
        quad((x0, y1, -z), (x1, y1, -z), (x1, y1, z), (x0, y1, z), tag)
        quad((x0, y0, -z), (x1, y0, -z), (x1, y1, -z), (x0, y1, -z), tag)
        quad((x0, y0, z), (x0, y1, z), (x1, y1, z), (x1, y0, z), tag)
    with open(path, 'wb') as f:
        f.write(b'SCOL' + struct.pack('<I', len(tris)))
        for a, b, c, tag in tris:
            f.write(np.concatenate([a, b, c]).astype('<f4').tobytes())
            f.write(struct.pack('<I', tag))
    print('  %-18s %7d tris' % (os.path.basename(path), len(tris)))


# ---------------------------------------------------------------- props (authored in attachment frames)
PROP_FRAMES = {
    'lancer': lambda p, n: frames.to_model(frames.LANCER, p, n),
    'ctlhand': lambda p, n: frames.to_model(frames.LANCER, p, n),   # (THE CONTROLLER IN YOUR HAND's glove)
    **{'ctlhand_f%d' % f: (lambda p, n: frames.to_model(frames.LANCER, p, n)) for f in range(5)},   # (its fingers)
    'gauntlet_0': lambda p, n: frames.to_model(frames.LANCER, p, n),
    'gauntlet_1': lambda p, n: frames.to_model(frames.LANCER, p, n),
    'gauntlet_2': lambda p, n: frames.to_model(frames.LANCER, p, n),
    **{'gauntlet_%d_%s' % (k, part): (lambda p, n: frames.to_model(frames.LANCER, p, n)) for k in range(3) for part in ('hand', 'cuff')},
    **{'gauntlet_%d_%s' % (k, part): (lambda p, n: frames.to_model(frames.LANCER, p, n))   # the grapple gauntlets
       for k in (4, 5, 6, 7) for part in ('hand', 'cuff', 'f0', 'f1', 'f2', 'f3', 'f4', 'fist')},
    'gauntlet_7_tail': lambda p, n: frames.to_model(frames.LANCER, p, n),   # (CLASSIC's cuff's tail: as its cuff)
    **{'gauntlet_7_%s' % part: (lambda p, n: frames.to_model(frames.LANCER, p, n)) for part in ('j0', 'j1', 'j2', 'jm')},   # (CLASSIC's prongs)
    'knuckleguard': lambda p, n: frames.to_model(frames.KNUCKLE, p, n),
    'shield': lambda p, n: frames.to_model(frames.PLATE, p, n),
    'head': frames.head_to_model,
    'torso': frames.body_to_model,
}


def build_props(name='props.npz'):
    path = os.path.join(SRC, name)
    if not os.path.exists(path):
        return set()
    d = np.load(path)
    names = [str(n) for n in d['names']]
    obj_of = [str(n) for n in d['objects']]
    built = set()
    head = head_frame(d, names, obj_of)   # a head-parts file: the scalp and the centre the hair rigs and gear maps use
    mask_head = head
    fm = re.match(r'avatar_head_([mf])\d+\.npz$', os.path.basename(name))
    if mask_head is None and fm and os.path.exists(os.path.join(SRC, 'avatar_head_%s.npz' % fm.group(1))):
        # FACE 2-4 (masks and face shields only): the swinging masks use their body's head frame
        d2 = np.load(os.path.join(SRC, 'avatar_head_%s.npz' % fm.group(1)))
        mask_head = head_frame(d2, [str(n) for n in d2['names']], [str(n) for n in d2['objects']])
    for model in sorted(set(obj_of)):
        groups = {}
        shade, shaded = {}, False
        for mi, full in enumerate(names):
            if obj_of[mi] != model:
                continue
            sel = np.nonzero(d['mat'] == mi)[0]
            if len(sel) == 0:
                continue
            mname = full.split('.')[0]
            g = groups.setdefault(mname, {k: [] for k in ('pos', 'nrm', 'uv0', 'uv1')})
            pos, nrm = d['pos'][sel], d['nrm'][sel]
            if model in PROP_FRAMES:
                pos, nrm = PROP_FRAMES[model](pos.astype(np.float64), nrm.astype(np.float64))
            g['pos'].append(pos)
            g['nrm'].append(nrm)
            g['uv0'].append(d['uv0'][sel])
            g['uv1'].append(d['uv1'][sel])
            # SHADED FACES (CLASSIC's cuff, its dished end): a material named <palette name>.shadeNN is that palette
            # material, its faces' vertex colour NN hundredths (the baked occlusion the game's light takes from it:
            # the colour and its reflections that much darker; 255 on every other face, as on every other model)
            sm = re.search(r'\.shade(\d+)', full)
            shade.setdefault(mname, []).append(np.full(len(sel), round(int(sm.group(1)) * 2.55) if sm else 255, np.uint8))
            shaded = shaded or bool(sm)
        for g in groups.values():
            for k in g:
                g[k] = np.concatenate(g[k]).astype(np.float32)
        if shaded:
            for mname, g in groups.items():
                g['col'] = np.concatenate(shade[mname])
        if re.match(r'gauntlet_\d+_rig$', model):   # the grapple gauntlets' hinges and emitter (not a model)
            write_hinge(os.path.join(OUT, model[:-4] + '.hinge'), groups)
            built.add(model)
            continue
        if re.match(r'gauntlet_\d_live$', model):   # EVERY GAUNTLET ROUND THE CONTROLLER: the armour by the joint
            write_live_armour(os.path.join(OUT, model), groups)
            built.add(model)
            continue
        cf = re.match(r'ctlhand_f(\d)$', model)
        if cf:   # THE CONTROLLER IN YOUR HAND: a finger that bends (three bones), and the glove's rig
            write_v3(os.path.join(OUT, model), groups, ctlhand_weights(int(cf.group(1))), 'a finger, 3 bones')
            write_ctlhand_rig(os.path.join(OUT, 'ctlhand.rig'))
            built.add(model)
            continue
        hk = re.match(r'av_hair_(\d+)_[mf]$', model)
        mk = re.match(r'av_mask_(\d+)_[mf]\d?$', model)
        if re.match(r'av_(hair|mask)_\d+t_[mf]$', model):   # swinging ends (the ponytail's tail, the top knot's ends, the bandana's tails)
            write_tail(os.path.join(OUT, model), groups, head)
        elif hk and head and int(hk.group(1)) in HAIR_RIGS:   # a style whose free hair moves
            write_hair_rig(os.path.join(OUT, model), groups, head, HAIR_RIGS[int(hk.group(1))])
        elif mk and mask_head and int(mk.group(1)) in MASK_RIGS:   # a mask whose cloth hangs free (every face's)
            write_hair_rig(os.path.join(OUT, model), groups, mask_head, MASK_RIGS[int(mk.group(1))])
        else:
            write_mdl(os.path.join(OUT, model + '.mdl'), groups)
        if head and re.match(r'av_(gear|visor)_\d+_[mf]$', model):   # what hair under it has to stay inside
            write_tuck(os.path.join(OUT, model + '.tuck'), groups, head)
        built.add(model)
    return built


# ---------------------------------------------------------------- THE CONTROLLER IN YOUR HAND: the glove's fingers
# ctlhand_f0..f4 (tools/blender/make_props.py ctlhand_finger; 0 index .. 3 little, 4 the thumb), each a v3 skinned model:
# bone 1 the bone from the knuckle, 2 the middle one, 3 the one with the tip (0, the palm, unused); each vertex on the
# bone it lies along, blended over a little more than a finger's half-width either side of each joint (by the plane
# halfway between the two bones). ctlhand.rig (the game: app/src/main.cpp loadCtlRig), in the glove's model space:
#   finger f  knuckle, joint, joint, tip (x y z each)  the bend axis (x y z: a right-handed turn about it closes the finger)
def ctlhand_joints(f):
    """A finger's four joints and bend axis in the glove's model space (frames.LANCER), and its half-widths."""
    pts, rs = ctlhand_spec.FINGERS[f]
    G = np.array([ctlhand_spec.grip(ctlhand_spec.P(*q)) for q in pts])
    n = np.array(ctlhand_spec.grip(ctlhand_spec.bend_axis([ctlhand_spec.P(*q) for q in pts])))
    Mi = np.linalg.inv(frames.LANCER)
    J = (np.c_[G, np.ones(4)] @ Mi.T)[:, :3]
    nm = Mi[:3, :3] @ n
    return J, nm / np.linalg.norm(nm), rs


def ctlhand_weights(f):
    J, _, rs = ctlhand_joints(f)
    d = [(J[i + 1] - J[i]) / np.linalg.norm(J[i + 1] - J[i]) for i in range(3)]

    def weights(pos, uv1):
        dist = []
        for i in range(3):   # each vertex's distance from each bone (a segment)
            u = np.clip((pos - J[i]) @ d[i], 0, np.linalg.norm(J[i + 1] - J[i]))
            dist.append(np.linalg.norm(pos - (J[i] + u[:, None] * d[i]), axis=1))
        near = np.argmin(np.array(dist), axis=0)
        a = []
        for k in (1, 2):     # past joint k: the plane halfway between its two bones, blended over 0.55 of its half-width
            e = d[k - 1] + d[k]
            e /= np.linalg.norm(e)
            b = 0.55 * rs[k]
            a.append(ramp(-b, b, (pos - J[k]) @ e))
        a1 = np.where(near == 0, a[0], np.where(near == 1, a[0], 1.0))
        a2 = np.where(near == 2, a[1], np.where(near == 1, a[1], 0.0))
        w = np.stack([1 - a1, a1 * (1 - a2), a1 * a2, np.zeros(len(pos))], 1)
        bi = np.tile(np.array([1, 2, 3, 0]), (len(pos), 1))
        return bi, w
    return weights


# ---------------------------------------------------------------- EVERY GAUNTLET ROUND THE CONTROLLER: the armour
# gauntlet_K_live (tools/blender/make_props.py live_gauntlet): every piece rides one joint of the generic hand (its
# joint in uv1.x), made on the right hand round the controller (live_hand_spec.py) and carried into the model's rest
# space joint by joint (TO_BIND). Written as gauntlet_K_live_<side>_a and _b, v3 skinned models in two
# parts (the game skins nine bones a draw: app/src/main.cpp kArmourBones), each vertex wholly its joint's: bone k of part
# a is LIVE_BONES[0][k]. The left's pieces sit on the left hand's own rest joints as the right's on the right's, mirrored
# (each piece in its joint's frame, mirrored across that frame's x: the headset's left joints are its right's mirrored
# so), their triangles turned to face out.
LIVE_BONES = ((1, 2, 3, 4, 7, 8, 9, 11), (12, 13, 14, 17, 18, 19, 22, 23, 24))
# A piece on a bone of its own: {the joint it is written as: (the joint it is made on, its part, its bone there)}.
# CLASSIC's cuff's tail (classic_gauntlet.py LIVE_TAIL): on the wrist's joint, part a's ninth bone, which the game
# sets as the cuff's or draws to nothing (main.cpp drawRoundGauntlet)
LIVE_OWN = {31: (1, 0, 8)}


def write_live_armour(base, groups):
    # (made on the hand round the controller: each piece into the model's rest frames first, live_hand_spec.TO_BIND)
    bind_l = np.linalg.inv(live_hand_spec.read_skw('left')[1])
    mirror = np.diag([-1.0, 1.0, 1.0, 1.0])
    to_bind = {'right': live_hand_spec.TO_BIND,
               'left': [bind_l[j] @ mirror @ np.linalg.inv(live_hand_spec.BIND[j]) @ live_hand_spec.TO_BIND[j] for j in range(26)]}
    for side in ('right', 'left'):
        for part, bones in zip('ab', LIVE_BONES):
            sub = {}
            for name, g in groups.items():
                joint = np.round(g['uv1'][:, 0]).astype(int)
                tri = joint.reshape(-1, 3)[:, 0]
                keep = np.repeat(np.isin(tri, bones + tuple(t for t, o in LIVE_OWN.items() if LIVE_BONES[o[1]] is bones)), 3)
                if not keep.any():
                    continue
                pos, nrm = g['pos'][keep].astype(np.float64), g['nrm'][keep].astype(np.float64)
                jk = joint[keep]
                for j in np.unique(jk):
                    m = jk == j
                    M = to_bind[side][LIVE_OWN[j][0] if j in LIVE_OWN else j]
                    pos[m] = pos[m] @ M[:3, :3].T + M[:3, 3]
                    n = nrm[m] @ M[:3, :3].T
                    nrm[m] = n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
                if side == 'left':
                    order = np.arange(len(pos)).reshape(-1, 3)[:, [0, 2, 1]].reshape(-1)   # (mirrored: turned to face out)
                    pos, nrm, jk = pos[order], nrm[order], jk[order]
                    uv0 = g['uv0'][keep][order]
                else:
                    uv0 = g['uv0'][keep]
                sub[name] = {'pos': pos.astype(np.float32), 'nrm': nrm.astype(np.float32), 'uv0': uv0,
                             'uv1': np.c_[jk.astype(np.float32), np.zeros(len(jk), np.float32)]}
                if 'col' in g:   # (shaded faces, build_props)
                    sub[name]['col'] = g['col'][keep][order] if side == 'left' else g['col'][keep]

            def weights(pos, uv1, bones=bones):
                bi = np.zeros((len(pos), 4), np.int64)
                bi[:, 0] = [LIVE_OWN[int(round(j))][2] if int(round(j)) in LIVE_OWN else bones.index(int(round(j))) for j in uv1[:, 0]]
                w = np.zeros((len(pos), 4))
                w[:, 0] = 1.0
                return bi, w
            write_v3('%s_%s_%s' % (base, side, part), sub, weights, 'armour, joints %s' % ' '.join(map(str, bones)))


def write_ctlhand_rig(path):
    with open(path, 'w', newline='\n') as f:
        f.write("# ctlhand.rig: THE CONTROLLER IN YOUR HAND, the glove's fingers (tools/build_open_assets.py; the game: "
                'app/src/main.cpp loadCtlRig)\n')
        for k in range(5):
            J, n, _ = ctlhand_joints(k)
            f.write('finger %d %s %s\n' % (k, ' '.join('%.5f' % x for x in J.reshape(-1)), ' '.join('%.5f' % x for x in n)))
    print('  %-18s 5 fingers' % os.path.basename(path))


# ---------------------------------------------------------------- the grapple gauntlets' hinges
# <gauntlet_K>.hinge (tools/blender/make_props.py grapple(); the game: app/src/main.cpp loadHinge), in the grip frame
# the fist is drawn in (before avatar::fistPose): per finger (0-3, then the thumb) its hinge point, a direction off
# it at rest and the same direction opened all the way; then the plasma emitter's point and forward direction.
#   finger k  px py pz  rx ry rz  ox oy oz
#   emit  ex ey ez  dx dy dz
#   nozzle k  x y z   (CLASSIC: its three ray nozzles' glowing faces, 0 the upper; GAUNTLET FX's rays start there)
#   jaw k  px py pz  rx ry rz  ox oy oz / jawpt k x y z   (CLASSIC's gripper prongs: as a finger's; their inner faces' points)
#   cradle  x y z  dx dy dz   (CLASSIC's cradle: a held ball's back as drawn, and the way to its middle)
def write_hinge(path, groups):
    P = np.concatenate([g['pos'] for g in groups.values()]).astype(np.float64).reshape(-1, 3, 3)
    tag = np.concatenate([g['uv0'][:, 0] for g in groups.values()]).reshape(-1, 3)[:, 0]
    fingers, emit, nozzles, jaws, jawpts, cradle = {}, None, {}, {}, {}, None
    for tri, t in zip(P, tag):
        if t > 0.955:   # (CLASSIC's ray nozzles: 0.96, 0.97, 0.98)
            nozzles[int(round((t - 0.96) * 100))] = tri[0]
        elif t > 0.9:
            emit = (tri[0], (tri[1] - tri[0]) / np.linalg.norm(tri[1] - tri[0]))
        elif 0.86 < t < 0.89:   # (CLASSIC's cradle: 0.875, its held ball's back and its axis)
            cradle = (tri[0], (tri[1] - tri[0]) / np.linalg.norm(tri[1] - tri[0]))
        elif t > 0.695:   # (CLASSIC's prongs' inner faces' points: 0.7 + 0.06 prong + 0.005 point + 0.001)
            k = int((t - 0.7) / 0.06 + 1e-4)
            jawpts.setdefault(k, {})[int(round((t - 0.7 - 0.06 * k - 0.001) / 0.005))] = tri[0]
        elif t > 0.5:     # (CLASSIC's prongs' hinges: 0.525, 0.575, 0.625; as a finger's)
            jaws[int(round((t - 0.525) / 0.05))] = tri
        else:
            fingers[int(round(t * 10 - 0.5))] = tri
    with open(path, 'w', newline='\n') as f:
        f.write('# %s: grapple gauntlet hinges, grip frame (tools/build_open_assets.py; the game: app/src/main.cpp loadHinge)\n'
                % os.path.basename(path))
        for k in sorted(fingers):
            a, b, c = fingers[k]
            r, o = (b - a) / np.linalg.norm(b - a), (c - a) / np.linalg.norm(c - a)
            f.write('finger %d %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f\n' % ((k,) + tuple(a) + tuple(r) + tuple(o)))
        if emit is not None:
            f.write('emit %.5f %.5f %.5f %.5f %.5f %.5f\n' % (tuple(emit[0]) + tuple(emit[1])))
        for k in sorted(nozzles):
            f.write('nozzle %d %.5f %.5f %.5f\n' % ((k,) + tuple(nozzles[k])))
        for k in sorted(jaws):   # (CLASSIC's gripper prongs: the hinge, the way to the tip at rest and swung open)
            a, b, c = jaws[k]
            r, o = (b - a) / np.linalg.norm(b - a), (c - a) / np.linalg.norm(c - a)
            f.write('jaw %d %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f %.5f\n' % ((k,) + tuple(a) + tuple(r) + tuple(o)))
            for i in sorted(jawpts.get(k, {})):   # (... and its inner face's points, kept off a held ball)
                f.write('jawpt %d %.5f %.5f %.5f\n' % ((k,) + tuple(jawpts[k][i])))
        if cradle is not None:   # (CLASSIC's cradle: where a held ball's back is drawn, and the way its middle lies)
            f.write('cradle %.5f %.5f %.5f %.5f %.5f %.5f\n' % (tuple(cradle[0]) + tuple(cradle[1])))
    print('  %-18s %d fingers, emitter %s%s%s' % (os.path.basename(path), len(fingers), 'yes' if emit is not None else 'no',
                                                 ', %d nozzles' % len(nozzles) if nozzles else '',
                                                 ', %d jaws' % len(jaws) if jaws else ''))


# ---------------------------------------------------------------- hair that moves, hair under headgear
# Hair parts are drawn in head space. A style whose hair moves is a v3 skinned model: bone 0 = the head (rigid),
# then the bones of its spring chains, which the game swings (app/src/main.cpp swingBones). <model>.swing lists them:
#   centre x y z                   the rig's centre (no chain point swings into a sphere round it: the head)
#   chain k c follow limit         spring (per unit mass), damping, how much of the head's tilt the rest shape
#                                  follows (1 = gelled, lower = it hangs), the most it swings from rest (degrees)
#   x y z ...                      the chain's rest points: where it leaves the scalp, its joints, its tip
#   exit                           under a helmet that covers its root, it comes out under the helmet's rim (a ponytail)
SWING_BONES = 3   # the ponytail's tail (several ends: 2 each)


def head_frame(d, names, obj_of):
    """A head-parts file (it has the BUZZ CUT): its body key, the scalp (the buzz shell's points) and the centre the
    hair rigs and the gear maps use (head space, metres). None for other files."""
    buzz = [o for o in set(obj_of) if re.match(r'av_hair_1_[mf]$', o)]
    if not buzz:
        return None
    mats = [i for i, o in enumerate(obj_of) if o == buzz[0]]
    scalp = np.unique(np.round(d['pos'][np.isin(d['mat'], mats)].astype(np.float64), 4), axis=0)
    lo, hi = scalp.min(0), scalp.max(0)
    return dict(b=buzz[0][-1], scalp=scalp[::2], C=np.array([0.0, hi[1] - 0.09, (lo[2] + hi[2]) / 2]))


def scalp_distance(p, scalp):
    out = np.empty(len(p))
    for i in range(0, len(p), 1500):
        q = p[i:i + 1500]
        out[i:i + 1500] = np.sqrt(((q[:, None, :] - scalp[None, :, :]) ** 2).sum(-1)).min(1)
    return out


def ramp(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def write_v3(base, groups, weights, note):
    """<base>.mdl as a v3 skinned model; weights(pos, uv1) -> (bone indices n x 4, weights n x 4 summing to 1)."""
    verts, idxs, secs, mats = [], [], [], []
    nv = ni = 0
    for mi, name in enumerate(sorted(groups)):
        g, idx = weld(groups[name])
        n = len(g['pos'])
        v = np.zeros(n, dtype=[('p', '<f4', 3), ('n', '<f4', 3), ('u0', '<f4', 2), ('u1', '<f4', 2), ('c', 'u1', 4),
                               ('bi', 'u1', 4), ('bw', 'u1', 4)])
        v['p'], v['n'], v['u0'], v['u1'] = g['pos'], g['nrm'], g['uv0'], g['uv1']
        v['c'] = 255
        if 'col' in g:
            v['c'][:, :3] = g['col'][:, None]
        bi, w = weights(g['pos'].astype(np.float64), g['uv1'])
        w8 = np.clip(np.round(w * 255), 0, 255)
        w8[:, 0] += 255 - w8.sum(1)
        v['bi'], v['bw'] = bi.astype(np.uint8), w8.astype(np.uint8)
        verts.append(v)
        idxs.append(idx + nv)
        secs.append((ni, len(idx), mi))
        nv += n
        ni += len(idx)
        mats.append(material(name, None, 1.0))
    V = np.concatenate(verts)
    I = np.concatenate(idxs).astype(np.uint32)
    how = write_model(base + '.mdl', mdl_bytes(3, V, I, secs, mats))
    print('  %-18s %7d verts %7d tris %3d mats (%s)  %s' % (os.path.basename(base) + '.mdl', len(V), len(I) // 3, len(mats),
                                                             note, how))


def write_rig_text(base, C, chains, exits=False):
    with open(base + '.swing', 'w', newline='\n') as f:
        f.write('# %s: hair swing rig (tools/build_open_assets.py; the game: app/src/main.cpp swingBones)\n' % os.path.basename(base))
        f.write('centre %.5f %.5f %.5f\n' % tuple(C))
        if exits:
            f.write('exit\n')
        for spring, pts in chains:
            f.write('chain %g %g %g %g\n' % tuple(spring))
            for q in pts:
                f.write('%.5f %.5f %.5f\n' % tuple(q))


TAIL_SPRING = {'av_hair_3t': (110, 7, 0.35, 75), 'av_hair_7t': (150, 6, 0.35, 70),   # the ponytail, the top knot's ends
               'av_hair_9t': (140, 6, 0.35, 55),   # the pigtails: bouncy, never over the head
               'av_mask_4t': (125, 5.5, 0.30, 60)}   # the bandana's tails: cloth, a little looser than the top knot's ends


def write_tail(base, groups, head):
    """Swinging ends (uv1.x = 0 at the root .. 1 at the tip, uv1.y = 1 + which end): a chain per end (one end:
    SWING_BONES segments, several: 2 each), blended across each joint; rest points measured along the middle of
    the geometry."""
    allp = np.concatenate([g['pos'] for g in groups.values()])
    allt = np.concatenate([g['uv1'][:, 0] for g in groups.values()])
    alle = np.concatenate([np.round(g['uv1'][:, 1]) for g in groups.values()]).astype(int) - 1
    ends = int(alle.max()) + 1
    nseg = SWING_BONES if ends == 1 else 2
    style = re.match(r'(av_(?:hair|mask)_\d+t)_', os.path.basename(base)).group(1)
    spring = TAIL_SPRING.get(style, TAIL_SPRING['av_hair_3t'])
    chains = []
    for e in range(ends):
        pts = []
        for j in range(nseg + 1):
            tj = j / nseg
            sel = (np.abs(allt - tj) < 0.04) & (alle == e)
            if not sel.any():
                sel = np.argsort(np.abs(allt - tj) + 10 * (alle != e))[:20]
            pts.append(allp[sel].mean(0))
        chains.append((spring, pts))
    C = head['C'] if head else np.zeros(3)
    write_rig_text(base, C, chains, exits=style in ('av_hair_3t', 'av_hair_9t'))   # (under a helmet: out under its rim)

    def weights(pos, uv1):
        e = np.clip(np.round(uv1[:, 1]).astype(int) - 1, 0, ends - 1)
        s = np.clip(uv1[:, 0], 0, 1) * nseg
        j = np.clip(np.floor(s), 0, nseg - 1).astype(int)
        f = s - j
        w_next = np.where(j < nseg - 1, np.clip((f - 0.75) * 2, 0, 0.5), 0.0)
        w_prev = np.where(j > 0, np.clip((0.25 - f) * 2, 0, 0.5), 0.0)
        b0 = 1 + e * nseg   # the end's first bone
        bi = np.zeros((len(pos), 4), int)
        bi[:, 0], bi[:, 1], bi[:, 2] = b0 + j, b0 + np.minimum(j + 1, nseg - 1), b0 + np.maximum(j - 1, 0)
        w = np.zeros((len(pos), 4))
        w[:, 1], w[:, 2] = w_next, w_prev
        w[:, 0] = 1 - w_next - w_prev
        return bi, w
    write_v3(base, groups, weights, 'swing, the head + %d end(s) of %d bones' % (ends, nseg))


# Directions from the rig's centre (head space: x right, y up, -z forward) that name a style's regions.
_FRONT, _BACK, _LEFT, _RIGHT, _TOP = (0, 0.35, -1), (0, 0.1, 1), (-1, 0.1, 0), (1, 0.1, 0), (0, 1, 0.1)
_CREST = tuple((0, math.sin(math.radians(t)), -math.cos(math.radians(t))) for t in (55, 100, 145))   # the mohawk, front to back
# Per style (av_hair_<k>): which hair is free (and how free, 0..1), its regions (one spring chain each, to where the
# region's free hair is) and the springs (k, c, follow, limit).
#   ('scalp', a, b): free from a to b metres off the scalp    ('hang', y0, y1): free from height y0 down to y1
#   ('front', a, b): over the forehead, free from a to b off the scalp (a fringe)
# Where each chain swings from (pivot, one per region or one for all):
#   'base'   on the scalp under the region's free hair: crests, spikes, a bun tilt from their roots
#   'centre' the rig's centre: layers of hair slide over the head (they never sink into it)
#   'hang'   above the ear (no lower than hang_y): hanging hair swings from higher up
HAIR_RIGS = {
    2: dict(free=[('scalp', 0.004, 0.016)], regions=(_FRONT, _TOP), width=0.8, pivot='centre',
            spring=(170, 7, 1.0, 10)),   # SWEPT (0.3.28: waves, was 260, 10, 1.0, 6: the owner, 2026-11-29, "vibrating when i walk")
    4: dict(free=[('scalp', 0.006, 0.050)], regions=_CREST, width=0.45, pivot='base', spring=(170, 4.5, 1.0, 25)),  # MOHAWK
    5: dict(free=[('scalp', 0.010, 0.060)], regions=(_FRONT, _LEFT, _RIGHT, _BACK, _TOP), width=0.6, pivot='base',
            spring=(420, 9, 1.0, 10)),                                                                            # SPIKES
    6: dict(free=[('hang', 0.02, -0.09), ('front', 0.020, 0.045)], regions=(_LEFT, _RIGHT, _BACK, _FRONT), width=0.7,
            pivot=('hang', 'hang', 'hang', 'centre'), hang_y=0.02, spring=(95, 7.5, 0.55, 25)),                   # BOB
    7: dict(free=[('scalp', 0.008, 0.035)], regions=(_TOP,), width=1.0, pivot='base', spring=(200, 5, 1.0, 18)),  # TOP KNOT
    8: dict(free=[('scalp', 0.006, 0.020)], regions=(_FRONT, _LEFT, _RIGHT, _BACK), width=0.7, pivot='centre',
            spring=(170, 8, 0.9, 8)),                                                                             # TOUSLED
    10: dict(free=[('hang', 0.01, -0.13)], regions=(_LEFT, _RIGHT, _BACK, (-0.8, 0.1, 0.8), (0.8, 0.1, 0.8)),
             width=0.55, pivot='hang', hang_y=0.01,   # DREADLOCKS: a spring for each lock, softer the longer it is, a little apart
             # from its neighbours' so they don't swing in step (0.3.33.1; was (95, 6.5, 0.5, 28) for all: "lost their flowiness")
             spring=[(64.2, 4, 0.4, 45), (52.3, 3.62, 0.4, 45), (42.1, 3.24, 0.4, 45), (33.6, 2.9, 0.4, 45), (46.2, 3.4, 0.4, 45)]),
}


# Masks with cloth that hangs free: the BANDANA's point below the chin (the game swings it like hair: app/src/avatar.cpp)
MASK_RIGS = {
    4: dict(free=[('hang', -0.080, -0.165)], regions=(_FRONT,), width=1.0, pivot='hang', hang_y=-0.080,
            spring=(110, 5.5, 0.55, 30)),                                                                         # BANDANA
}


def write_hair_rig(base, groups, head, spec):
    C, scalp = head['C'], head['scalp']

    def freedom(pos):
        ds = scalp_distance(pos, scalp)
        u = pos - C
        u /= np.maximum(np.linalg.norm(u, axis=1, keepdims=True), 1e-9)
        f = np.zeros(len(pos))
        for kind, a, b in spec['free']:
            if kind == 'scalp':
                f = np.maximum(f, ramp(a, b, ds))
            elif kind == 'hang':
                f = np.maximum(f, ramp(a, b, pos[:, 1]))
            elif kind == 'front':
                f = np.maximum(f, ramp(a, b, ds) * np.clip((-u[:, 2] - 0.55) / 0.25, 0, 1))
        return f, u

    def membership(u, dirs):
        D = np.array(dirs, float)
        D /= np.linalg.norm(D, axis=1, keepdims=True)
        ang = np.arccos(np.clip(u @ D.T, -1, 1))
        m = np.exp(-(ang / spec['width']) ** 2) + 1e-6
        return m / m.sum(1, keepdims=True)

    # the chains from all of the style's geometry
    allp = np.concatenate([g['pos'] for g in groups.values()]).astype(np.float64)
    allp = np.unique(np.round(allp, 5), axis=0)
    f, u = freedom(allp)
    dirs = list(spec['regions'])
    while True:   # drop regions with (almost) no free hair
        m = membership(u, dirs)
        mass = (m * f[:, None]).sum(0)
        keep = mass > 0.04 * mass.sum()
        if keep.all():
            break
        dirs = [d_ for d_, k_ in zip(dirs, keep) if k_]
    modes = spec['pivot'] if isinstance(spec['pivot'], tuple) else (spec['pivot'],) * len(spec['regions'])
    modes = [mo for d_, mo in zip(spec['regions'], modes) if d_ in dirs]
    chains = []
    for i in range(len(dirs)):
        wp = m[:, i] * f * (1 - f)
        wt = m[:, i] * f * f
        pivot = (allp * wp[:, None]).sum(0) / wp.sum()   # where the region's hair comes free
        tip = (allp * wt[:, None]).sum(0) / wt.sum()
        if modes[i] == 'centre':
            pivot = C.copy()
        elif modes[i] == 'base':   # down onto the scalp along the ray from the centre
            ray = (pivot - C) / np.linalg.norm(pivot - C)
            on = scalp[np.argsort(np.linalg.norm(np.cross(scalp - C, ray), axis=1) + 10 * (np.dot(scalp - C, ray) < 0))[:8]]
            pivot = C + ray * np.linalg.norm(on - C, axis=1).mean()
        elif modes[i] == 'hang':
            pivot[1] = max(pivot[1], spec['hang_y'])
        chains.append((spec['spring'][len(chains)] if isinstance(spec['spring'], list) else spec['spring'], [pivot, tip]))
        print('    chain %d: pivot %s tip %s (%.1f cm), free hair %.0f verts' % (
            i + 1, np.round(pivot, 3), np.round(tip, 3), np.linalg.norm(tip - pivot) * 100, (m[:, i] * f).sum()))
    write_rig_text(base, C, chains)

    def weights(pos, uv1):
        fv, uv = freedom(pos)
        mv = membership(uv, dirs)
        if mv.shape[1] == 1:   # (one chain: a second column of nothing. Without it the one chain's weight went into both
            mv = np.concatenate([mv, np.zeros_like(mv)], 1)   # slots, 1 + fv in all, the BANDANA's point and TOP KNOT's
            #                                                   knot drawn up to twice their size; fixed 2026-11-27)
        top = np.argsort(-mv, axis=1)[:, :2]
        m2 = np.take_along_axis(mv, top, 1)
        m2 /= m2.sum(1, keepdims=True)
        bi = np.zeros((len(pos), 4), int)
        w = np.zeros((len(pos), 4))
        bi[:, 1:3] = top + 1
        w[:, 0] = 1 - fv
        w[:, 1:3] = fv[:, None] * m2
        return bi, w
    write_v3(base, groups, weights, 'swing, the head + %d chains' % len(chains))


# Hair under headgear: for each direction from the head's centre (TUCK_W x TUCK_H cells, longitude x latitude),
# the radius hair has to stay inside (the gear's nearest surface, less a margin; one cell past the gear's edges too, so
# hair tucks under a rim). The game combines a helmet's and a face shield's maps and the hair's vertex shader pulls
# hair inside (app/src/render.cpp uTuck). <model>.tuck: 'TUCK', u32 W, u32 H, f32 centre xyz, W*H bytes (rows from
# straight down to straight up; 255 = nothing there), radius = TUCK_R0 + byte / 255 * (TUCK_R1 - TUCK_R0).
TUCK_W, TUCK_H, TUCK_R0, TUCK_R1 = 64, 32, 0.05, 0.55


def write_tuck(path, groups, head):
    C = head['C']
    tri = np.concatenate([g['pos'] for g in groups.values()]).astype(np.float64).reshape(-1, 3, 3)
    n = 6
    bary = np.array([(a / n, b / n, 1 - (a + b) / n) for a in range(n + 1) for b in range(n + 1 - a)])
    pts = np.einsum('sk,tkd->tsd', bary, tri).reshape(-1, 3) - C
    r = np.linalg.norm(pts, axis=1)
    az = np.arctan2(pts[:, 0], pts[:, 2])
    el = np.arcsin(np.clip(pts[:, 1] / np.maximum(r, 1e-9), -1, 1))
    i = np.floor((az + math.pi) / (2 * math.pi) * TUCK_W).astype(int) % TUCK_W
    j = np.clip(np.floor((el + math.pi / 2) / math.pi * TUCK_H).astype(int), 0, TUCK_H - 1)
    lim = np.full(TUCK_H * TUCK_W, np.inf)
    np.minimum.at(lim, j * TUCK_W + i, r - 0.003)
    lim = lim.reshape(TUCK_H, TUCK_W)
    covered = np.isfinite(lim)
    near = np.full_like(lim, np.inf)
    for dj in (-1, 0, 1):
        for di in (-1, 0, 1):
            sh = np.roll(lim, di, axis=1)
            if dj:
                sh = np.roll(sh, dj, axis=0)
                if dj > 0:
                    sh[0] = np.inf
                else:
                    sh[-1] = np.inf
            near = np.minimum(near, sh)
    lim = np.where(covered, lim, near)
    v = np.where(np.isfinite(lim), np.round(np.clip((lim - TUCK_R0) / (TUCK_R1 - TUCK_R0), 0, 1) * 255), 255).astype(np.uint8)
    with open(path, 'wb') as f:
        f.write(b'TUCK' + struct.pack('<2I3f', TUCK_W, TUCK_H, *C))
        f.write(v.tobytes())
    print('  %-18s covers %3.0f%% of directions, radius %.3f .. %.3f m' % (
        os.path.basename(path), covered.mean() * 100, lim[covered].min(), lim[covered].max()))


FACE_KEYS = ('m1', 'm2', 'm3', 'f1', 'f2', 'f3')   # tools/blender/make_body.py FACES (FACE 1 is the base head)


# ---------------------------------------------------------------- main
def run_blender(script, args, factory=True):
    """factory=False keeps the user's Blender extensions (make_body.py needs the MPFB2 add-on)."""
    r = subprocess.run([BLENDER, '-b'] + (['--factory-startup'] if factory else []) +
                       ['-P', os.path.join(ROOT, 'tools', 'blender', script), '--'] + args, capture_output=True, text=True)
    if r.returncode != 0 or 'Traceback' in r.stdout + r.stderr:
        print(r.stdout[-3000:], r.stderr[-3000:])
        raise SystemExit('blender failed: ' + script)
    for line in r.stdout.splitlines():
        if line.startswith('exported'):
            print('  ' + line)


def main():
    preview = '--preview' in sys.argv
    os.makedirs(SRC, exist_ok=True)
    os.makedirs(OUT, exist_ok=True)
    print('textures')
    subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'gen_open_textures.py')], check=True,
                   stdout=subprocess.DEVNULL)
    if '--skip-blender' not in sys.argv:
        if '--skip-arena' not in sys.argv:   # --skip-arena: keep the baked court/stadium, rebuild only the props
            print('blender: arena' + (' (preview quality)' if preview else ''))
            run_blender('make_arena.py', [SRC] + (['preview'] if preview else []))
        if '--arena-only' in sys.argv:
            pass
        elif os.path.exists(os.path.join(ROOT, 'tools', 'blender', 'make_props.py')):
            print('blender: props')
            run_blender('make_props.py', [os.path.join(SRC, 'props.npz')])
        if '--arena-only' not in sys.argv:
            # the bodies: PR #25's (Quaternius, CC0: experiments/avatar_anatomy/base), posed as the game binds them (the
            # MPFB2 bodies before 2026-11-17: tools/blender/make_body.py, the MPFB extension in Blender, PA_BODIES=mpfb)
            print('bodies: PR #25 (tools/repose_bodies.py)')
            subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'repose_bodies.py')], check=True)
            for key in ('m', 'f'):
                print('blender: head parts on the %s head' % key)
                run_blender('make_avatar.py', [os.path.join(SRC, 'avatar_head_%s.npz' % key), '--head', key])
            for key in FACE_KEYS:   # FACE 2..4: face shields and masks fitted to each face (hair and helmets fit them all)
                if not os.path.exists(os.path.join(SRC, 'body_q', 'body_%s_face%s.npz' % ({'m': 'masc', 'f': 'fem'}[key[0]], key[1:]))):
                    continue   # (the PR #25 bodies: one face each)
                print('blender: face shields and masks on face', key)
                run_blender('make_avatar.py', [os.path.join(SRC, 'avatar_head_%s.npz' % key), '--head', key, 'av_visor', 'av_mask'])
    print('models')
    court, lm_c = load_npz(os.path.join(SRC, 'court.npz'))
    fix_flush(court, 'court')
    env, lm_e = load_npz(os.path.join(SRC, 'environment.npz'))
    seat_light_line(env)
    drop_ceiling_wires(env)
    fix_flush(env, 'stadium')
    # the thin lights that only light the bake (palette drawn=False): the game draws a soft line in their place
    # (make_arena.py soft_line: a tube a pixel or two wide dances as the head moves; the owner, 2026-12-05)
    for groups in (court, env):
        for name in [k for k in groups if palette.P.get(k, {}).get('drawn') is False]:
            del groups[name]
        soft_lines(groups)
    neon_soft_lines(court)   # (the court's neon tubes and their halo cards: soft lines, below)
    box_soft_lines(court)   # (the centre marks, and the stadium's light line: soft lines, above)
    for name in [k for k in court if k.startswith('pulse_')]:   # (the energy pulses along the neon: removed, the
        del court[name]                                         # owner, 2026-12-05; exports made before hold their cards)
    box_soft_lines(env)
    # one exposure for both lightmaps so the court and stadium match
    lit = np.concatenate([lm_c[lm_c.sum(2) > 1e-4].reshape(-1, 3), lm_e[lm_e.sum(2) > 1e-4].reshape(-1, 3)])
    exposure = 0.42   # absolute: lit surfaces vs. light sources (emitters keep their own display colour)
    print('  lightmap radiance p50 %.3f p90 %.3f p99 %.3f' % tuple(np.percentile(lit.max(1), [50, 90, 99])))
    process_lightmap('open_court_lm', lm_c, exposure)
    process_lightmap('open_env_lm', lm_e, exposure, out_size=1024)
    # Older --skip-blender caches predate the reflection bake. Keep a shipped
    # cube in that case; the next full arena bake produces its matched cube.
    cube = os.path.join(SRC, 'arena_reflection.cube')
    if os.path.isfile(cube):
        shutil.copyfile(cube, os.path.join(OUT, 'arena_reflection.cube'))
    floor = {k: v for k, v in court.items() if k.startswith('floor_')}
    fx_court = {k: v for k, v in court.items() if palette.P.get(k, {}).get('kind') == 'fx'}
    arena = {k: v for k, v in court.items() if k not in floor and k not in fx_court}
    fx_env = {k: v for k, v in env.items() if palette.P.get(k, {}).get('kind') == 'fx'}
    twinkle = {k: v for k, v in fx_env.items() if k.startswith('twinkle')}
    static_env_fx = {k: v for k, v in fx_env.items() if k not in twinkle}
    environment = {k: v for k, v in env.items() if k not in fx_env}
    write_mdl(os.path.join(OUT, 'arena.mdl'), arena, 'open_court_lm', 2.0)
    # PASSTHROUGH > OUTLINE: only the court's neon edges and its floor lines, over your room
    outline = {k: v for k, v in court.items() if k in ('nline_white', 'nline_t0', 'nline_t1', 'foul_t0', 'foul_t1', 'cline')}
    write_mdl(os.path.join(OUT, 'court_outline.mdl'), outline, 'open_court_lm', 2.0)
    write_mdl(os.path.join(OUT, 'floor.mdl'), floor, 'open_court_lm', 2.0)
    write_mdl(os.path.join(OUT, 'environment.mdl'), environment, 'open_env_lm', 2.0)
    # the court's own glow layers and the stadium's (light beams, halos) apart: PASSTHROUGH hides the stadium
    write_mdl(os.path.join(OUT, 'court_fx.mdl'), fx_court, mats_override={k: material(k) for k in fx_court})
    write_mdl(os.path.join(OUT, 'stadium_fx.mdl'), static_env_fx, mats_override={k: material(k) for k in static_env_fx})
    write_mdl(os.path.join(OUT, 'env_fx.mdl'), twinkle)
    refl, rmats = mirrored(court, 0.30)
    refl_e, rmats_e = mirrored(env, 0.22)
    write_mdl(os.path.join(OUT, 'floor_reflect.mdl'), refl, mats_override=rmats)          # the court in the floor
    write_mdl(os.path.join(OUT, 'floor_reflect_env.mdl'), refl_e, mats_override=rmats_e)  # the stadium in the floor
    write_collision(os.path.join(OUT, 'arena.col'))
    if '--arena-only' in sys.argv:
        report()
        print('done (arena only) ->', OUT)
        return
    built = {'arena', 'environment'} | build_props() | build_props('avatar_head_m.npz') | build_props('avatar_head_f.npz')
    for key in FACE_KEYS:
        built |= build_props('avatar_head_%s.npz' % key)
    print('skinned bodies')
    subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'build_body_parts.py')], check=True)
    # PR #25's fits and outfits (its clothing/assets.zip, as reviewed: the helmets over ours, the new shorts, skirts and
    # helmets, VECTOR and NIGHTFORGE; its generators, clothing/generators/build_all.py, rebuild them with Python 3.10+)
    print('PR #25 clothing')
    pr25 = os.path.join(SRC, 'pr25_clothing')
    with zipfile.ZipFile(os.path.join(ROOT, 'experiments', 'avatar_anatomy', 'clothing', 'assets.zip')) as z:
        z.extractall(pr25)
    subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'import_pr25.py'), pr25], check=True, stdout=subprocess.DEVNULL)
    print('PR #30 PELURU')   # (built on the base suit, the heads and the GRID HELMET's tuck map, all made by now)
    subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'build_peluru.py')], check=True, stdout=subprocess.DEVNULL)
    # parts of the old formula-built avatars (before the MPFB bodies)
    old = ('av_head.', 'av_neck.', 'av_torso_', 'av_upper_', 'av_fore_', 'av_waist', 'av_lower_')
    for f in os.listdir(OUT):
        unsuffixed = f.startswith(('av_hair_', 'av_gear_', 'av_visor_', 'av_mask_')) and f[:-4].count('_') == 2
        if f.endswith('.mdl') and (f.startswith(old) or unsuffixed):
            os.remove(os.path.join(OUT, f))
            print('  removed old part', f)
    for f in sorted(os.listdir(CLEAN)):   # only a model the open set lacks: never over one already here (a contributed one)
        src = os.path.join(CLEAN, f)
        if os.path.isfile(src) and f.endswith('.mdl') and f[:-4] not in built and not os.path.exists(os.path.join(OUT, f)):
            shutil.copy2(src, os.path.join(OUT, f))
            print('  %-18s (from assets_clean)' % f)
    if '--audio' in sys.argv:
        print('audio')
        subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'gen_open_audio.py')], check=True,
                       stdout=subprocess.DEVNULL)
    else:
        print('audio: kept as it is (--audio rebuilds it)')
    report()
    print('done ->', OUT)


def report():
    print('models from this script: %d written, %d kept (unchanged)' % (len(WRITTEN), len(KEPT)))
    for name in WRITTEN:
        print('  written', name)


if __name__ == '__main__':
    main()
