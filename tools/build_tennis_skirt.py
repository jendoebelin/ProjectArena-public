"""Rebuild the tennis skirts with a compact near mesh and authored cloth UVs.

Reconstruct the approved PR #25 archive with the original body fit, waistband tuck,
leg portals and tuxedo fit. Author UV0 and weld identical vertex attributes, then
use the existing QEM tool to reduce only lining/band/hem sections. Surviving
vertices retain their exact position, normal, color, bone weights and UV1 swing
weight/body clearance. The outer pleat triangles stay intact so their interpolated
swish/body clearance is unchanged in every pose. Shorts, skin, glow piping and
portal triangles also stay intact.
The optional guard keeps open borders and prevents UV flips/collapses in both LODs.
The 0.3 mm QEM threshold is a collapse cost, not a maximum surface-error guarantee.

UV0 is angle / 2 pi and fraction from waist to hem, with a split wrap seam. The
outer cloth and a separate lining/band material use open_tennis_fabric. Regenerate
far LOD indices after compacting the near mesh, validate all outputs in a temporary
directory, then publish the four models, sidecars and shared packed fabric texture.

  python -I tools/build_tennis_skirt.py --lod-tool build/tools/make_lods
  python -I tools/build_tennis_skirt.py --out build/tennis_preview --lod-tool build/tools/make_lods

Compile the tool first (see docs/BUILD.md for Windows instructions):
  c++ -std=c++17 -O2 tools/make_lods.cpp -o build/tools/make_lods
"""
import argparse
from dataclasses import dataclass
import json
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / 'app/assets_open'
ARCHIVE = ROOT / 'experiments/avatar_anatomy/clothing/assets.zip'
sys.path.insert(0, str(ROOT / 'tools'))
import add_leg_portals
import import_pr25
import tuck_under_tuxedo
import gen_tennis_fabric

DT = np.dtype([('p', '<f4', 3), ('n', '<f4', 3), ('u0', '<f4', 2), ('u1', '<f4', 2),
               ('c', 'u1', 4), ('bi', 'u1', 4), ('bw', 'u1', 4)])
SIDES, CAPS = (2, 3, 4), (5, 6)
DETAIL_SECTIONS = (2, 4, 5, 6)
REDUCED_SECTIONS = (2, 5, 6)
COLS = 120
CLOTH, CLOTH_DETAIL = 64, 128
DETAIL_MAP = 'open_tennis_fabric'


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
    vertices = np.frombuffer(data, DT, nv, p).copy(); p += nv * DT.itemsize
    indices = np.frombuffer(data, '<u4', ni, p).copy(); p += ni * 4
    sections = [tuple(struct.unpack_from('<3I', data, p + 12 * k)) for k in range(ns)]; p += ns * 12
    materials = [data[p + k * 172:p + (k + 1) * 172] for k in range(nm)]
    assert p + nm * 172 == len(data), path
    model = Model(vertices, indices, sections, materials)
    validate_model(model)
    return model


def validate_model(model):
    """Reject invalid buffers before writing a model or using its LOD indices."""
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


def validate_detail_uv(model):
    """Mapped near triangles must retain a usable chart and split wrap seam."""
    for si, (first, count, mi) in enumerate(model.sections):
        if not struct.unpack_from('<I', model.materials[mi], 40)[0] & CLOTH_DETAIL:
            continue
        uv = model.vertices['u0'][model.indices[first:first + count].reshape(-1, 3)].astype(float)
        d1, d2 = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
        det = d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]
        assert np.all(np.abs(det) > 1e-10), ('collapsed detail UV', si)
        assert np.all(np.ptp(uv[:, :, 0], axis=1) < 0.5), ('unsplit wrap seam', si)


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
    assert np.all(indices < len(model.vertices)), ('LOD index outside compacted mesh', path)
    at = 0
    for (first, count), (source_first, source_count, _) in zip(ranges, model.sections):
        assert first == at and count % 3 == 0 and 0 < count <= source_count, path
        allowed = model.indices[source_first:source_first + source_count]
        assert np.isin(indices[first:first + count], allowed).all(), ('LOD section mismatch', path)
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
    """The original asset, including later fitting and portal fixes; no lossy roundtrip."""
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
    fade = next(m for m in read_model(ASSETS / 'av_bottom_1_m.mdl').materials
                if b'soft_strip' in m[44:108])
    previous = add_leg_portals.ASSETS
    try:
        add_leg_portals.ASSETS = str(directory)
        result = add_leg_portals.portal(name, fade)
        assert result.startswith('2 discs'), result
    finally:
        add_leg_portals.ASSETS = previous
    return read_model(str(dst) + '.mdl'), json.loads((directory / (stem + '.motion.json')).read_text()), dst


def tuxedo_model(source, sex):
    """Apply the existing tuxedo fit to the original high-detail skirt before reducing it."""
    v = source.vertices.copy()
    inner, hem, cx, cz, y0 = tuck_under_tuxedo.coat(sex)
    p = v['p'].astype(float)
    a = ((np.arctan2(p[:, 0] - cx, p[:, 2] - cz) / (2 * math.pi) + 0.5) * tuck_under_tuxedo.NA).astype(int) % tuck_under_tuxedo.NA
    radius = np.hypot(p[:, 0] - cx, p[:, 2] - cz)
    limit = tuck_under_tuxedo.limit(inner, hem, y0, a, p[:, 1])
    moved = radius > limit
    scale = np.where(moved, limit / np.maximum(radius, 1e-6), 1.0)
    v['p'][:, 0] = (cx + (p[:, 0] - cx) * scale).astype(np.float32)
    v['p'][:, 2] = (cz + (p[:, 2] - cz) * scale).astype(np.float32)
    w = tuck_under_tuxedo.smooth((hem[a] - p[:, 1]) / tuck_under_tuxedo.BAND)
    v['u1'][:, 0] = (v['u1'][:, 0] * w).astype(np.float32)
    v['u1'][moved, 1] = 0.0
    return Model(v, source.indices, source.sections, source.materials)


def surface_grid(model, meta, original):
    """Each original cell's exact corners and section, retaining split fitted corners.

    Classify orientation using the untucked model: the tuxedo can squash cells flat.
    The masculine fit moved some per-quad copies of a point differently. Keep those
    distinct: welding by grid coordinate would change fitted geometry and normals.
    """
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
    flags = struct.unpack_from('<I', out, 40)[0]
    assert not flags & 32, 'a design mask must not be replaced by the detail map'
    struct.pack_into('<I', out, 40, flags | CLOTH | CLOTH_DETAIL)
    out[108:172] = DETAIL_MAP.encode().ljust(64, b'\0')
    return bytes(out)


def map_model(model, meta, original):
    rows, cells, section_of = surface_grid(model, meta, original)
    stats = {}
    t = np.asarray(meta['clothT'])
    angle = np.asarray(meta['clothAngle'])
    out_vertices, out_indices, out_sections, lookup = [], [], [], {}

    def vertex(old, uv=None):
        value = model.vertices[old].copy()
        if uv is not None:
            value['u0'] = uv
        key = (value.tobytes(), si in DETAIL_SECTIONS)
        if key not in lookup:
            lookup[key] = len(out_vertices)
            out_vertices.append(value)
        return lookup[key]

    mats = list(model.materials)
    mats[0] = cloth_material(mats[0])
    lining = len(mats)
    mats.append(cloth_material(mats[1]))   # material 1 is also the unchanged undershorts
    for si, (first, count, mi) in enumerate(model.sections):
        start = len(out_indices)
        if si in SIDES:
            for layer in range(2):
                for a in range(len(rows) - 1):
                    b = a + 1
                    for col in range(COLS):
                        if section_of[layer, a, col] != si:
                            continue
                        assert np.all(section_of[layer, a:b, col] == si)
                        old = [cells[layer, a, col, 0], cells[layer, a, col, 1],
                               cells[layer, b - 1, col, 2], cells[layer, b - 1, col, 3]]
                        uvs = [(col / COLS, rows[a]), ((col + 1) / COLS, rows[a]),
                               (col / COLS, rows[b]), ((col + 1) / COLS, rows[b])]
                        ids = [vertex(vi, uv) for vi, uv in zip(old, uvs)]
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
                        out_indices.append(vertex(old, (u, t[old] + (0.01 if inside else 0.0))))
                else:
                    out_indices.extend(vertex(int(old)) for old in triangle)
        out_sections.append((start, len(out_indices) - start, lining if si in (2, 5, 6) else mi))
    result = Model(np.array(out_vertices, dtype=DT), np.array(out_indices, dtype='<u4'), out_sections, mats)
    assert len(result.indices) == len(model.indices)
    validate_model(result)
    validate_detail_uv(result)
    stats.update(source_vertices=len(model.vertices), vertices=len(result.vertices),
                 source_triangles=len(model.indices) // 3, triangles=len(result.indices) // 3,
                 original_sections=len(model.sections), sections=len(result.sections), detail_materials=[0, lining])
    return result, stats


def compact_near(model, lod_path):
    indices, ranges = read_lod(lod_path, model)
    out, sections, at = [], [], 0
    for si, (first, count, mi) in enumerate(model.sections):
        if si in REDUCED_SECTIONS:
            f, n = ranges[si]
            use = indices[f:f + n]
        else:
            use = model.indices[first:first + count]
        out.append(use)
        sections.append((at, len(use), mi))
        at += len(use)
    joined = np.concatenate(out)
    used, remap = np.unique(joined, return_inverse=True)
    result = Model(model.vertices[used].copy(), remap.astype('<u4'), sections, model.materials)
    validate_model(result)
    validate_detail_uv(result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--out', type=Path, default=ASSETS)
    parser.add_argument('--lod-tool', type=Path, required=True, help='the compiled tools/make_lods.cpp executable')
    args = parser.parse_args()
    output = args.out.resolve()
    lod_tool = args.lod_tool.resolve()
    if not lod_tool.is_file():
        parser.error('compile the existing LOD tool first: ' + str(lod_tool))
    output.mkdir(parents=True, exist_ok=True)
    generated, report = [], {}
    with tempfile.TemporaryDirectory(prefix='arena-tennis-') as tmp:
        work = Path(tmp)
        for sex in 'mf':
            base, meta, stem = reconstruct(work, sex)
            for name, source in [('av_bottom_5_' + sex, base), ('av_sbottom_17_5_' + sex, tuxedo_model(base, sex))]:
                mapped, stats = map_model(source, meta, base)
                model_path = work / (name + '_mapped.mdl')
                write_model(model_path, mapped)
                subprocess.run([str(lod_tool), '--ratio', '0.35', '--error', '0.0003', '--preserve-uv', str(model_path)], check=True)
                result = compact_near(mapped, model_path.with_suffix('.lod'))
                model_path = work / (name + '.mdl')
                write_model(model_path, result)
                shutil.copyfile(str(stem) + '.swish', work / (name + '_final.swish'))
                generated.append(str(model_path))
                stats['mapped_vertices'] = stats['vertices']
                stats['vertices'] = len(result.vertices)
                stats['triangles'] = len(result.indices) // 3
                stats['qem_error_threshold_mm'] = 0.3
                report[name] = stats
        # Keep the authored seam and waistband closed in the distant mesh as well.
        subprocess.run([str(lod_tool), '--preserve-uv'] + generated, check=True)
        for name in report:
            final = read_model(work / (name + '.mdl'))
            validate_detail_uv(final)
            indices, _ = read_lod(work / (name + '.lod'), final)
            report[name]['lod_triangles'] = len(indices) // 3
        gen_tennis_fabric.write_texture(work)
        for name in report:
            for ext in ('.mdl', '.lod'):
                shutil.copyfile(work / (name + ext), output / (name + ext))
            shutil.copyfile(work / (name + '_final.swish'), output / (name + '.swish'))
        (output / 'tex').mkdir(exist_ok=True)
        shutil.copyfile(work / 'tex' / (DETAIL_MAP + '.tex'), output / 'tex' / (DETAIL_MAP + '.tex'))
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
