"""THE TENNIS SKIRT, LIGHTER (0.3.29): astrobleem's pull request #33, built in our source (the owner, 2026-12-04, of
the review's three ways: "go with C, build it for 0.3.29").

LOWER BODY 5 came in with PR #25 (its clothing/assets.zip) as rows of quads, each quad with its own four points: about
52,000 points and 27,000 triangles on each body, more than the body under it. This makes it again from the same
source, the way the game's own is made (tools/import_pr25.py's swing, waistband tuck and masculine shape, then
tools/add_leg_portals.py's leg discs), and then:
- one point where there were copies (the same place, normal, colour, bones and swing): about 10,000 points;
- the cloth mapped (UV0): across, the way round the skirt (its seam split, the two sides apart); down, from the waist
  to the hem; the rims where the layers meet (at the waist and the hem) a narrow strip at that height;
- the inner layer (section 2, seen only from under the skirt) to about a third, by the LOD tool (tools/make_lods.cpp
  --ratio 0.35 --error 0.0003 --preserve-uv), every point one of the model's own; its rims (sections 5 and 6) through
  the same, which leaves them whole (they are all open edge);
- the outer pleats, the undershorts, the skin, the glowing piping and the leg discs triangle for triangle as they were,
  so from outside it looks and swings the same, in every pose.
The TUXEDO's own (av_sbottom_17_5_*): the full skirt fitted inside the coat first (tools/tuck_under_tuxedo.py's tuck(),
which leaves LOWER 5 to this), then the same.

The pleats and the inner layer are cloth (MAT_CLOTH, as every other garment: matte, the knit, the sheen at the edges);
the PR's woven-cloth shader and its texture are not taken (the review's way C). The knit follows UV0 (render.cpp: vUV
* 28), so UV0 is sized for it as on the other clothes: KU round the skirt (15 repeats of the knit, a whole number so the
seam doesn't show) and KV from the waist to the hem make a repeat about 6.5 cm across and 6 cm down, as on the shorts
and tops (6 to 7.5 cm each way). The PR's 0 to 1 each way made it 3.5 cm across and 0.9 cm down.

Writes av_bottom_5_<m|f> and av_sbottom_17_5_<m|f> (.mdl, .lod, .swish) into app/assets_open; the .lod with the LOD
tool's own numbers and --preserve-uv, as tools/make_lods.bat makes them again after its pass over every part. Run it
again: the same models.

In the avatars' chain (tools/body_shape.py): after tools/line_tuxedo.py (the coat's lining: the tuxedo's fit keeps the
skirt inside it), then tools/make_lods.bat. tools/import_pr25.py writes the full skirt again: this after it.

Usage: python -I tools/build_tennis_skirt.py [--out DIR] [--lod-tool build/tools/make_lods.exe]
       (tools/make_lods.bat builds the LOD tool)
"""
import argparse
from dataclasses import dataclass
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / 'app' / 'assets_open'
ARCHIVE = ROOT / 'experiments' / 'avatar_anatomy' / 'clothing' / 'assets.zip'
LOD_TOOL = ROOT / 'build' / 'tools' / ('make_lods.exe' if os.name == 'nt' else 'make_lods')
sys.path.insert(0, str(ROOT / 'tools'))   # (python -I leaves the script's folder out)
import add_leg_portals  # noqa: E402
import import_pr25  # noqa: E402
import tuck_under_tuxedo  # noqa: E402

DT = np.dtype([('p', '<f4', 3), ('n', '<f4', 3), ('u0', '<f4', 2), ('u1', '<f4', 2),
               ('c', 'u1', 4), ('bi', 'u1', 4), ('bw', 'u1', 4)])
SIDES, CAPS = (2, 3, 4), (5, 6)   # the layers' sections (inner, the glowing piping, outer pleats); the rims between them
MAPPED = (2, 4, 5, 6)             # the cloth: the inner layer, the pleats, the rims
REDUCED = (2, 5, 6)               # made lighter: the inner layer and the rims
COLS = 120                        # the quads round the skirt
CLOTH = 64                        # MAT_CLOTH (render.h)
KU, KV = 15 / 28, 0.15            # UV0: round the skirt, waist to hem (the knit: vUV * 28)
INNER_RATIO, INNER_ERROR = 0.35, 0.0003   # the inner layer made lighter: to 35% at most, folds costing up to 0.3 mm


@dataclass
class Model:
    vertices: np.ndarray
    indices: np.ndarray
    sections: list
    materials: list


def read_model(path):
    data = Path(path).read_bytes()
    assert data[:4] == b'SMDL', path
    ver, nv, ni, ns, nm = struct.unpack_from('<5I', data, 4)
    assert ver == 3, path
    p = 24
    vertices = np.frombuffer(data, DT, nv, p).copy()
    p += nv * DT.itemsize
    indices = np.frombuffer(data, '<u4', ni, p).copy()
    p += ni * 4
    sections = [tuple(struct.unpack_from('<3I', data, p + 12 * k)) for k in range(ns)]
    p += ns * 12
    materials = [data[p + k * 172:p + (k + 1) * 172] for k in range(nm)]
    assert p + nm * 172 == len(data), path
    model = Model(vertices, indices, sections, materials)
    validate_model(model)
    return model


def validate_model(model):
    """a model the game can load: every index a point, every number finite, the sections end to end"""
    v, indices = model.vertices, model.indices
    assert len(v) > 0 and len(indices) % 3 == 0
    assert np.all(indices < len(v))
    for field in ('p', 'n', 'u0', 'u1'):
        assert np.isfinite(v[field]).all(), field
    at = 0
    for first, count, material in model.sections:
        assert first == at and count % 3 == 0
        assert 0 <= material < len(model.materials)
        at += count
    assert at == len(indices)
    assert all(len(material) == 172 for material in model.materials)


def validate_uv(model):
    """every cloth triangle mapped (no texture triangle flat), none across the seam"""
    for si, (first, count, mi) in enumerate(model.sections):
        if not struct.unpack_from('<I', model.materials[mi], 40)[0] & CLOTH:
            continue
        uv = model.vertices['u0'][model.indices[first:first + count].reshape(-1, 3)].astype(float)
        d1, d2 = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
        det = d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]
        assert np.all(np.abs(det) > 1e-10), ('a flat texture triangle', si)
        assert np.all(np.ptp(uv[:, :, 0], axis=1) < 0.5 * KU), ('a triangle across the seam', si)


def read_lod(path, model):
    data = Path(path).read_bytes()
    assert data[:4] == b'SLOD', path
    version, ns = struct.unpack_from('<2I', data, 4)
    assert version in (1, 2) and ns == len(model.sections), path
    ranges = [struct.unpack_from('<2I', data, 12 + k * 8) for k in range(ns)]
    ni = struct.unpack_from('<I', data, 12 + ns * 8)[0]
    width = 2 if version == 2 else 4
    assert 16 + ns * 8 + ni * width == len(data), path
    indices = np.frombuffer(data, '<u2' if version == 2 else '<u4', ni, 16 + ns * 8).astype('<u4')
    assert np.all(indices < len(model.vertices)), ('a far index past the points', path)
    at = 0
    for (first, count), (source_first, source_count, _) in zip(ranges, model.sections):
        assert first == at and count % 3 == 0 and 0 < count <= source_count, path
        allowed = model.indices[source_first:source_first + source_count]
        assert np.isin(indices[first:first + count], allowed).all(), ('a far section using another section\'s points', path)
        at += count
    assert at == ni, path
    return indices, ranges


def write_model(path, model):
    validate_model(model)
    v, i, s, m = model.vertices, model.indices, model.sections, model.materials
    data = b'SMDL' + struct.pack('<5I', 3, len(v), len(i), len(s), len(m))
    data += v.tobytes() + i.astype('<u4').tobytes()
    data += b''.join(struct.pack('<3I', *section) for section in s) + b''.join(m)
    Path(path).write_bytes(data)


def reconstruct(directory, sex):
    """the full skirt as the game's own is made (tools/import_pr25.py, tools/add_leg_portals.py)"""
    stem = 'av_tennis_lower_' + sex
    with zipfile.ZipFile(ARCHIVE) as archive:
        for ext in ('.mdl', '.motion.json'):
            (directory / (stem + ext)).write_bytes(archive.read('lowers/' + stem + ext))
    name = 'av_bottom_5_' + sex
    dst = directory / name
    import_pr25.sway(str(directory / (stem + '.mdl')), str(directory / (stem + '.motion.json')),
                     str(dst) + '.mdl', str(dst) + '.swish')
    if sex == 'm':
        import_pr25.shape_masculine(str(dst) + '.mdl')
        import_pr25.shape_masculine(str(dst) + '.swish')
    fade = next(m for m in read_model(ASSETS / 'av_bottom_1_m.mdl').materials if b'soft_strip' in m[44:108])
    previous = add_leg_portals.ASSETS
    try:
        add_leg_portals.ASSETS = str(directory)
        result = add_leg_portals.portal(name, fade)
        assert result.startswith('2 discs'), result
    finally:
        add_leg_portals.ASSETS = previous
    return read_model(str(dst) + '.mdl'), json.loads((directory / (stem + '.motion.json')).read_text()), dst


def tuxedo_model(source, sex):
    """the full skirt kept inside the TUXEDO's coat (tools/tuck_under_tuxedo.py's fit), before it's made lighter"""
    v = source.vertices.copy()
    tuck_under_tuxedo.tuck(v, *tuck_under_tuxedo.coat(sex), swung=True)
    return Model(v, source.indices, source.sections, source.materials)


def surface_grid(model, meta, original):
    """each quad's four points and section, on each layer (0 outside, 1 inside).

    Which layer from the skirt before the tuxedo's fit (it can squash a quad flat). (Copies of a point that differ in
    anything stay apart; the masculine shape moves every copy alike from 0.3.29, tools/body_shape.py's shape_mesh.)"""
    t = np.asarray(meta['clothT'])
    angle = np.asarray(meta['clothAngle'])
    kind = np.asarray(meta['clothKind'])
    rows = np.unique(t[kind == 1])
    row_of = np.searchsorted(rows, t)
    col_of = np.rint(angle / (2 * math.pi) * COLS).astype(int)
    cells = np.full((2, len(rows) - 1, COLS, 4), -1, np.int64)
    section_of = np.full((2, len(rows) - 1, COLS), -1, np.int64)
    center = np.asarray(meta.get('radialCenterXZ') or meta['centerXZ'])
    for si in SIDES:
        first, count, _ = model.sections[si]
        for tri in model.indices[first:first + count].reshape(-1, 3):
            assert np.all(kind[tri] == 1)
            rr, cc = row_of[tri], col_of[tri]
            r, c = rr.min(), cc.min()
            assert rr.max() == r + 1 and cc.max() == c + 1
            p = original.vertices['p'][tri].astype(float)
            normal = np.cross(p[1] - p[0], p[2] - p[0])
            radial = p.mean(0)[[0, 2]] - center
            layer = int(np.dot(normal[[0, 2]], radial) < 0)
            existing = section_of[layer, r, c]
            assert existing in (-1, si), (layer, r, c, si, existing)
            section_of[layer, r, c] = si
            for vi, ri, ci in zip(tri, rr, cc):
                corner = (ri - r) * 2 + ci - c
                old = cells[layer, r, c, corner]
                if old >= 0:
                    assert old == vi, (old, vi)
                else:
                    cells[layer, r, c, corner] = vi
    assert np.all(cells >= 0) and np.all(section_of >= 0)
    return rows, cells, section_of


def cloth_material(raw):
    out = bytearray(raw)
    struct.pack_into('<I', out, 40, struct.unpack_from('<I', out, 40)[0] | CLOTH)
    return bytes(out)


def map_model(model, meta, original):
    """the skirt with one point where there were copies, its cloth mapped and made cloth"""
    rows, cells, section_of = surface_grid(model, meta, original)
    t = np.asarray(meta['clothT'])
    angle = np.asarray(meta['clothAngle'])
    out_vertices, out_indices, out_sections, lookup = [], [], [], {}

    def vertex(old, mapped, uv=None):
        value = model.vertices[old].copy()
        if uv is not None:
            value['u0'] = (uv[0] * KU, uv[1] * KV)
        key = (value.tobytes(), mapped)
        if key not in lookup:
            lookup[key] = len(out_vertices)
            out_vertices.append(value)
        return lookup[key]

    mats = list(model.materials)
    mats[0] = cloth_material(mats[0])
    lining = len(mats)
    mats.append(cloth_material(mats[1]))   # (material 1 is the undershorts' too, which stay as they are)
    for si, (first, count, mi) in enumerate(model.sections):
        start = len(out_indices)
        mapped = si in MAPPED
        if si in SIDES:
            for layer in range(2):
                for a in range(len(rows) - 1):
                    b = a + 1
                    for col in range(COLS):
                        if section_of[layer, a, col] != si:
                            continue
                        old = [cells[layer, a, col, 0], cells[layer, a, col, 1],
                               cells[layer, b - 1, col, 2], cells[layer, b - 1, col, 3]]
                        uvs = [(col / COLS, rows[a]), ((col + 1) / COLS, rows[a]),
                               (col / COLS, rows[b]), ((col + 1) / COLS, rows[b])]
                        ids = [vertex(vi, mapped, uv) for vi, uv in zip(old, uvs)]
                        triangles = [(0, 1, 2), (1, 3, 2)] if layer == 0 else [(2, 1, 0), (2, 3, 1)]
                        for triangle in triangles:
                            out_indices.extend(ids[j] for j in triangle)
        else:
            for triangle in model.indices[first:first + count].reshape(-1, 3):
                if si in CAPS:
                    us = angle[triangle] / (2 * math.pi)
                    if us.max() - us.min() > 0.5:
                        us = np.where(us < 0.5, us + 1.0, us)
                    for old, u in zip(triangle, us):
                        r = int(np.searchsorted(rows, t[old]))
                        c = int(round(angle[old] / (2 * math.pi) * COLS))
                        cell_row, corner = (0, 0) if r == 0 else (len(rows) - 2, 2)
                        if c == COLS:
                            c, corner = COLS - 1, corner + 1
                        assert 0 <= c < COLS
                        outer, inner = cells[0, cell_row, c, corner], cells[1, cell_row, c, corner]
                        p = model.vertices['p'][old]
                        inside = np.linalg.norm(p - model.vertices['p'][inner]) < np.linalg.norm(p - model.vertices['p'][outer])
                        out_indices.append(vertex(old, mapped, (u, t[old] + (0.01 if inside else 0.0))))
                else:
                    out_indices.extend(vertex(int(old), mapped) for old in triangle)
        out_sections.append((start, len(out_indices) - start, lining if si in REDUCED else mi))
    result = Model(np.array(out_vertices, dtype=DT), np.array(out_indices, dtype='<u4'), out_sections, mats)
    assert len(result.indices) == len(model.indices)
    validate_model(result)
    validate_uv(result)
    return result


def compact_near(model, lod_path):
    """the inner layer and the rims as the LOD tool made them lighter, the rest as it is; only the points used"""
    indices, ranges = read_lod(lod_path, model)
    out, sections, at = [], [], 0
    for si, (first, count, mi) in enumerate(model.sections):
        if si in REDUCED:
            f, n = ranges[si]
            use = indices[f:f + n]
        else:
            use = model.indices[first:first + count]
        out.append(use)
        sections.append((at, len(use), mi))
        at += len(use)
    used, remap = np.unique(np.concatenate(out), return_inverse=True)
    result = Model(model.vertices[used].copy(), remap.astype('<u4'), sections, model.materials)
    validate_model(result)
    validate_uv(result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--out', type=Path, default=ASSETS)
    parser.add_argument('--lod-tool', type=Path, default=LOD_TOOL, help='tools/make_lods.cpp built (tools/make_lods.bat)')
    args = parser.parse_args()
    output = args.out.resolve()
    lod_tool = args.lod_tool.resolve()
    if not lod_tool.is_file():
        parser.error('no LOD tool (tools/make_lods.bat builds it): ' + str(lod_tool))
    output.mkdir(parents=True, exist_ok=True)
    made, report = [], {}
    with tempfile.TemporaryDirectory(prefix='arena-tennis-') as tmp:
        work = Path(tmp)
        for sex in 'mf':
            base, meta, stem = reconstruct(work, sex)
            for name, source in (('av_bottom_5_' + sex, base), ('av_sbottom_17_5_' + sex, tuxedo_model(base, sex))):
                mapped = map_model(source, meta, base)
                path = work / (name + '_mapped.mdl')
                write_model(path, mapped)
                subprocess.run([str(lod_tool), '--ratio', str(INNER_RATIO), '--error', str(INNER_ERROR), '--preserve-uv',
                                str(path)], check=True, stdout=subprocess.DEVNULL)
                result = compact_near(mapped, path.with_suffix('.lod'))
                path = work / (name + '.mdl')
                write_model(path, result)
                shutil.copyfile(str(stem) + '.swish', work / (name + '_final.swish'))
                made.append(str(path))
                report[name] = (len(source.vertices), len(source.indices) // 3, len(result.vertices), len(result.indices) // 3)
        # the far meshes: the LOD tool's own numbers (as tools/make_lods.bat), the seam and the edges kept closed
        subprocess.run([str(lod_tool), '--preserve-uv'] + made, check=True, stdout=subprocess.DEVNULL)
        for name, (nv0, nt0, nv1, nt1) in report.items():
            final = read_model(work / (name + '.mdl'))
            validate_uv(final)
            far, _ = read_lod(work / (name + '.lod'), final)
            for ext in ('.mdl', '.lod'):
                shutil.copyfile(work / (name + ext), output / (name + ext))
            shutil.copyfile(work / (name + '_final.swish'), output / (name + '.swish'))
            print('%-18s %6d -> %5d points, %6d -> %5d triangles (far away: %d)' % (name, nv0, nv1, nt0, nt1, len(far) // 3))


if __name__ == '__main__':
    main()
