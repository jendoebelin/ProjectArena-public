"""
Project Arena — Option A (Recessed Architectural Cove Halo) Stadium Upgrade
Surgically updates Project Arena's A06 (environment), A08 (stadium_fx), and
A09 (floor_reflect_env) meshes in place:
  - Preserves 100% of the sculpted seating bowl, crowd silhouettes, and baked
    open_env_lm lightmap (uv=1)
  - Removes the old boxy ceiling rig, 20 spotlight housings/bulbs, central pole,
    cube jumbotron, and rigid diagonal light sticks
  - Grafts a slim, 32-segment smooth rounded-rectangle Option A cove halo with
    analytical vertex normals, continuous soft-diffused open_soft_strip cove
    lighting, 16 rhythmic matte-obsidian bay dividers, tapered jumbotron pod,
    and harmonized cyan/amber gallery, stair, and bowl hairlines
  - Keeps A01–A05, A07, and A10 untouched
"""

import argparse
import gzip
import json
import math
import os
import struct

SH_LIT = 0
SH_COURT = 1
SH_ADD = 2
SH_UNLIT = 3
SH_TRANS = 4
SH_GLASS = 5

MAT_TWOSIDED = 1
FLAG_TEAM0 = 2048  # Left (-X) cyan team channel
FLAG_TEAM1 = 2304  # Right (+X) amber-orange team channel

COL_CYAN = (0.08, 0.72, 1.0)
COL_AMBER = (1.0, 0.44, 0.08)
COL_ICE = (0.45, 0.86, 1.0)


def v_sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def v_cross(a, b):
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def v_norm(v):
    l = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if l < 1e-8:
        return (0.0, 1.0, 0.0)
    return (v[0] / l, v[1] / l, v[2] / l)


def load_mdl_any(path):
    """Parse SMDL v2/v3 from either uncompressed .mdl or gzipped .mdl.gz."""
    with open(path, "rb") as f:
        raw = f.read()
    buf = gzip.decompress(raw) if raw[:2] == b"\x1f\x8b" else raw
    magic = buf[:4]
    if magic != b"SMDL":
        raise ValueError(f"Unexpected magic {magic!r} in {path}")
    ver, nv, ni, ns, nm = struct.unpack_from("<5I", buf, 4)
    stride = 52 if ver >= 3 else 44
    o = 24
    verts = []
    for _ in range(nv):
        px, py, pz, nx, ny, nz, u0, v0, u1, v1 = struct.unpack_from("<10f", buf, o)
        col = struct.unpack_from("<4B", buf, o + 40)
        verts.append(((px, py, pz), (nx, ny, nz), (u0, v0), (u1, v1), col))
        o += stride
    idx = list(struct.unpack_from(f"<{ni}I", buf, o))
    o += ni * 4
    secs = [struct.unpack_from("<3I", buf, o + s * 12) for s in range(ns)]
    o += ns * 12
    mats = []
    for _ in range(nm):
        shader = struct.unpack_from("<I", buf, o)[0]
        tint = list(struct.unpack_from("<4f", buf, o + 4))
        em = list(struct.unpack_from("<4f", buf, o + 20))
        uv, flags = struct.unpack_from("<2I", buf, o + 36)
        diffuse = buf[o + 44 : o + 108].split(b"\x00", 1)[0].decode("ascii", "replace")
        mask = buf[o + 108 : o + 172].split(b"\x00", 1)[0].decode("ascii", "replace")
        mats.append(
            {
                "name": "",
                "shader": shader,
                "tint": tint,
                "em": em,
                "uv": uv,
                "flags": flags,
                "diffuse": diffuse,
                "mask": mask,
                "palette": None,
            }
        )
        o += 172
    return verts, idx, secs, mats


class MeshBuilder:
    """Collects per-material geometry and exports SMDL v2 (.mdl) and glTF 2.0 (.glb)."""

    def __init__(self, name):
        self.name = name
        self.materials = []
        self.mat_map = {}
        self.buckets = []

    def mat(
        self,
        key,
        shader=SH_LIT,
        tint=(0.15, 0.17, 0.21, 1.0),
        em=(0.0, 0.0, 0.0, 0.0),
        uv=0,
        flags=0,
        diffuse="",
        mask="",
        palette=None,
    ):
        if key in self.mat_map:
            return self.mat_map[key]
        mi = len(self.materials)
        self.mat_map[key] = mi
        self.materials.append(
            {
                "name": key,
                "shader": shader,
                "tint": list(tint),
                "em": list(em),
                "uv": uv,
                "flags": flags,
                "diffuse": diffuse,
                "mask": mask,
                "palette": palette,
            }
        )
        self.buckets.append({"verts": [], "idx": []})
        return mi

    def import_section(self, key, verts, idx, sec, mat_dict, tri_filter=None, tint_override=None, flags_override=None, palette=None):
        mi = self.mat(
            key,
            shader=mat_dict["shader"],
            tint=tint_override if tint_override is not None else mat_dict["tint"],
            em=mat_dict["em"],
            uv=mat_dict["uv"],
            flags=flags_override if flags_override is not None else mat_dict["flags"],
            diffuse=mat_dict["diffuse"],
            mask=mat_dict["mask"],
            palette=palette,
        )
        first, count, _ = sec
        b = self.buckets[mi]
        remap = {}
        kept = 0
        dropped = 0
        for t in range(first, first + count, 3):
            i0, i1, i2 = idx[t], idx[t + 1], idx[t + 2]
            if tri_filter is not None and not tri_filter(verts[i0], verts[i1], verts[i2]):
                dropped += 1
                continue
            for gi in (i0, i1, i2):
                li = remap.get(gi)
                if li is None:
                    li = len(b["verts"])
                    remap[gi] = li
                    b["verts"].append(verts[gi])
                b["idx"].append(li)
            kept += 1
        return kept, dropped

    def add_quad(self, mi, p0, p1, p2, p3, n=None, uvs=((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)), cols=None):
        if n is None:
            n = v_norm(v_cross(v_sub(p1, p0), v_sub(p2, p0)))
        if cols is None:
            cols = ((255, 255, 255, 255),) * 4
        b = self.buckets[mi]
        base = len(b["verts"])
        for p, uv, c in zip((p0, p1, p2, p3), uvs, cols):
            b["verts"].append((p, n, uv, uv, c))
        b["idx"].extend((base, base + 1, base + 2, base, base + 2, base + 3))

    def add_oriented_beam(self, mi, a, b, rx, ry, col=(255, 255, 255, 255)):
        d = v_sub(b, a)
        dl = math.sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2])
        if dl < 1e-5:
            return
        fwd = (d[0] / dl, d[1] / dl, d[2] / dl)
        up = (0.0, 1.0, 0.0) if abs(fwd[1]) < 0.92 else (1.0, 0.0, 0.0)
        right = v_norm(v_cross(fwd, up))
        up2 = v_norm(v_cross(right, fwd))

        def pt(base, sx, sy):
            return (
                base[0] + right[0] * sx * rx + up2[0] * sy * ry,
                base[1] + right[1] * sx * rx + up2[1] * sy * ry,
                base[2] + right[2] * sx * rx + up2[2] * sy * ry,
            )

        a0, a1, a2, a3 = pt(a, -1, -1), pt(a, 1, -1), pt(a, 1, 1), pt(a, -1, 1)
        b0, b1, b2, b3 = pt(b, -1, -1), pt(b, 1, -1), pt(b, 1, 1), pt(b, -1, 1)
        cols = (col,) * 4
        self.add_quad(mi, a0, a1, b1, b0, cols=cols)
        self.add_quad(mi, a1, a2, b2, b1, cols=cols)
        self.add_quad(mi, a2, a3, b3, b2, cols=cols)
        self.add_quad(mi, a3, a0, b0, b3, cols=cols)
        self.add_quad(mi, a3, a2, a1, a0, cols=cols)
        self.add_quad(mi, b0, b1, b2, b3, cols=cols)

    def add_loft_loop(self, mi, loop_a, y_a, loop_b, y_b, ao_a=210, ao_b=255, inward=False):
        n = len(loop_a)
        ca = (ao_a, ao_a, ao_a, 255)
        cb = (ao_b, ao_b, ao_b, 255)
        for i in range(n):
            j = (i + 1) % n
            ax0, az0 = loop_a[i]
            ax1, az1 = loop_a[j]
            bx0, bz0 = loop_b[i]
            bx1, bz1 = loop_b[j]
            if not inward:
                self.add_quad(mi, (ax0, y_a, az0), (ax1, y_a, az1), (bx1, y_b, bz1), (bx0, y_b, bz0), cols=(ca, ca, cb, cb))
            else:
                self.add_quad(mi, (ax1, y_a, az1), (ax0, y_a, az0), (bx0, y_b, bz0), (bx1, y_b, bz1), cols=(ca, ca, cb, cb))

    def add_loft_loop_smooth(self, mi, loop_a, y_a, loop_b, y_b, ao_a=210, ao_b=255, inward=False):
        """Connects two matching CCW XZ loops with smooth analytical vertex normals."""
        n = len(loop_a)
        ca = (ao_a, ao_a, ao_a, 255)
        cb = (ao_b, ao_b, ao_b, 255)
        dy = y_b - y_a

        edge_n = []
        for i in range(n):
            j = (i + 1) % n
            tx = loop_a[j][0] - loop_a[i][0]
            tz = loop_a[j][1] - loop_a[i][1]
            el = math.hypot(tx, tz)
            edge_n.append((-tz / el, tx / el) if el > 1e-6 else (0.0, 0.0))

        hn_a = []
        for i in range(n):
            e_prev = edge_n[(i - 1) % n]
            e_curr = edge_n[i]
            hx, hz = e_prev[0] + e_curr[0], e_prev[1] + e_curr[1]
            hl = math.hypot(hx, hz)
            hn_a.append((hx / hl, hz / hl) if hl > 1e-6 else (1.0, 0.0))

        b = self.buckets[mi]
        base = len(b["verts"])
        for i in range(n):
            nx_h, nz_h = hn_a[i]
            d_rad = (loop_b[i][0] - loop_a[i][0]) * nx_h + (loop_b[i][1] - loop_a[i][1]) * nz_h
            nrm = v_norm((dy * nx_h, -d_rad, dy * nz_h)) if not inward else v_norm((-dy * nx_h, d_rad, -dy * nz_h))
            b["verts"].append(((loop_a[i][0], y_a, loop_a[i][1]), nrm, (i / n, 0.0), (i / n, 0.0), ca))
            b["verts"].append(((loop_b[i][0], y_b, loop_b[i][1]), nrm, (i / n, 1.0), (i / n, 1.0), cb))

        for i in range(n):
            j = (i + 1) % n
            a0, b0 = base + 2 * i, base + 2 * i + 1
            a1, b1 = base + 2 * j, base + 2 * j + 1
            if not inward:
                b["idx"].extend((a0, a1, b1, a0, b1, b0))
            else:
                b["idx"].extend((a1, a0, b0, a1, b0, b1))

    def build_flat(self):
        all_verts, all_idx, secs, used_mats = [], [], [], []
        for mi, b in enumerate(self.buckets):
            if not b["idx"]:
                continue
            new_mi = len(used_mats)
            used_mats.append(self.materials[mi])
            v_off = len(all_verts)
            i_off = len(all_idx)
            all_verts.extend(b["verts"])
            all_idx.extend(vi + v_off for vi in b["idx"])
            secs.append((i_off, len(b["idx"]), new_mi))
        return all_verts, all_idx, secs, used_mats

    def build_smdl_bytes(self):
        verts, idx, secs, mats = self.build_flat()
        chunks = [struct.pack("<4s5I", b"SMDL", 2, len(verts), len(idx), len(secs), len(mats))]
        for p, n, uv0, uv1, col in verts:
            chunks.append(
                struct.pack(
                    "<10f4B",
                    p[0], p[1], p[2],
                    n[0], n[1], n[2],
                    uv0[0], uv0[1],
                    uv1[0], uv1[1],
                    col[0], col[1], col[2], col[3],
                )
            )
        chunks.append(struct.pack(f"<{len(idx)}I", *idx))
        for first, count, mi in secs:
            chunks.append(struct.pack("<3I", first, count, mi))
        for m in mats:
            diff_b = m["diffuse"].encode("ascii")[:63].ljust(64, b"\x00")
            mask_b = m["mask"].encode("ascii")[:63].ljust(64, b"\x00")
            chunks.append(
                struct.pack(
                    "<I8f2I",
                    m["shader"],
                    m["tint"][0], m["tint"][1], m["tint"][2], m["tint"][3],
                    m["em"][0], m["em"][1], m["em"][2], m["em"][3],
                    m["uv"],
                    m["flags"],
                )
                + diff_b
                + mask_b
            )
        return b"".join(chunks), len(verts), len(idx) // 3

    def write_mdl(self, out_path):
        raw, nv, nt = self.build_smdl_bytes()
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        with open(out_path, "wb") as f:
            f.write(raw)
        return nv, nt, len(raw)

    def write_glb(self, out_path, tex_dir=None):
        verts, idx, secs, mats = self.build_flat()
        os.makedirs(os.path.dirname(out_path), exist_ok=True)
        bin_chunks, buffer_views, accessors = [], [], []

        def pad4(b):
            r = len(b) % 4
            return b + (b"\x00" * (4 - r) if r else b"")

        def add_bv(data, target=None):
            off = sum(len(c) for c in bin_chunks)
            bin_chunks.append(pad4(data))
            bv = {"buffer": 0, "byteOffset": off, "byteLength": len(data)}
            if target is not None:
                bv["target"] = target
            idx_bv = len(buffer_views)
            buffer_views.append(bv)
            return idx_bv

        images, textures, tex_map = [], [], {}
        if tex_dir:
            for m in mats:
                dn = m["diffuse"]
                if dn and dn not in tex_map:
                    tp = os.path.join(tex_dir, f"{dn}.png")
                    if os.path.exists(tp):
                        bv_img = add_bv(open(tp, "rb").read())
                        img_idx = len(images)
                        images.append({"bufferView": bv_img, "mimeType": "image/png", "name": dn})
                        tex_idx = len(textures)
                        textures.append({"source": img_idx, "name": dn})
                        tex_map[dn] = tex_idx

        primitives = []
        for first, count, mi in secs:
            local_map, l_pos, l_nrm, l_uv0, l_uv1, l_col, l_idx = {}, [], [], [], [], [], []
            pmin, pmax = [1e9, 1e9, 1e9], [-1e9, -1e9, -1e9]
            for k in range(first, first + count):
                gvi = idx[k]
                lvi = local_map.get(gvi)
                if lvi is None:
                    lvi = len(l_pos) // 3
                    local_map[gvi] = lvi
                    p, n, uv0, uv1, col = verts[gvi]
                    l_pos.extend(p)
                    l_nrm.extend(n)
                    l_uv0.extend(uv0)
                    l_uv1.extend(uv1)
                    l_col.extend(col)
                    for c in range(3):
                        pmin[c] = min(pmin[c], p[c])
                        pmax[c] = max(pmax[c], p[c])
                l_idx.append(lvi)
            nv = len(l_pos) // 3
            bv_pos = add_bv(struct.pack(f"<{len(l_pos)}f", *l_pos), 34962)
            bv_nrm = add_bv(struct.pack(f"<{len(l_nrm)}f", *l_nrm), 34962)
            bv_uv0 = add_bv(struct.pack(f"<{len(l_uv0)}f", *l_uv0), 34962)
            bv_uv1 = add_bv(struct.pack(f"<{len(l_uv1)}f", *l_uv1), 34962)
            bv_col = add_bv(struct.pack(f"<{len(l_col)}B", *l_col), 34962)
            bv_idx = add_bv(struct.pack(f"<{len(l_idx)}I", *l_idx), 34963)

            acc_pos = len(accessors)
            accessors.append({"bufferView": bv_pos, "componentType": 5126, "count": nv, "type": "VEC3", "min": pmin, "max": pmax})
            acc_nrm = len(accessors)
            accessors.append({"bufferView": bv_nrm, "componentType": 5126, "count": nv, "type": "VEC3"})
            acc_uv0 = len(accessors)
            accessors.append({"bufferView": bv_uv0, "componentType": 5126, "count": nv, "type": "VEC2"})
            acc_uv1 = len(accessors)
            accessors.append({"bufferView": bv_uv1, "componentType": 5126, "count": nv, "type": "VEC2"})
            acc_col = len(accessors)
            accessors.append({"bufferView": bv_col, "componentType": 5121, "normalized": True, "count": nv, "type": "VEC4"})
            acc_idx = len(accessors)
            accessors.append({"bufferView": bv_idx, "componentType": 5125, "count": len(l_idx), "type": "SCALAR"})

            primitives.append(
                {
                    "attributes": {
                        "POSITION": acc_pos,
                        "NORMAL": acc_nrm,
                        "TEXCOORD_0": acc_uv0,
                        "TEXCOORD_1": acc_uv1,
                        "COLOR_0": acc_col,
                    },
                    "indices": acc_idx,
                    "material": mi,
                }
            )

        shader_names = {0: "lit", 1: "court", 2: "additive", 3: "unlit", 4: "transparent", 5: "lightmapped"}
        gltf_mats = []
        for m in mats:
            sh, t, em = m["shader"], m["tint"], m["em"]
            pbr = {
                "baseColorFactor": list(t),
                "metallicFactor": 0.0,
                "roughnessFactor": max(0.12, min(0.95, 0.84 - em[3])) if sh == SH_GLASS else 0.9,
            }
            if m["diffuse"] in tex_map:
                pbr["baseColorTexture"] = {"index": tex_map[m["diffuse"]], "texCoord": 1 if m["uv"] == 1 else 0}
            gm = {
                "name": m["name"],
                "pbrMetallicRoughness": pbr,
                "extras": {
                    "projectArena": {
                        "palette": m["palette"],
                        "channel": "none",
                        "shader": shader_names.get(sh, "lit"),
                        "twoSided": bool(m["flags"] & MAT_TWOSIDED),
                        "cloth": False,
                        "design": None,
                        "exact": {
                            "shader": sh,
                            "tint": t,
                            "em": em,
                            "flags": m["flags"],
                            "diffuse": m["diffuse"],
                            "mask": m["mask"],
                        },
                    }
                },
            }
            if sh in (SH_UNLIT, SH_ADD):
                gm["emissiveFactor"] = [min(1.0, max(0.0, c)) for c in t[:3]]
            if sh in (SH_ADD, SH_TRANS):
                gm["alphaMode"] = "BLEND"
                gm["doubleSided"] = True
            elif m["flags"] & MAT_TWOSIDED:
                gm["doubleSided"] = True
            gltf_mats.append(gm)

        bin_blob = b"".join(bin_chunks)
        gltf = {
            "asset": {"version": "2.0", "generator": "ProjectArena Option A Surgical Upgrade"},
            "scene": 0,
            "scenes": [{"nodes": [0]}],
            "nodes": [{"mesh": 0, "name": self.name}],
            "meshes": [{"name": self.name, "primitives": primitives}],
            "materials": gltf_mats,
            "accessors": accessors,
            "bufferViews": buffer_views,
            "buffers": [{"byteLength": len(bin_blob)}],
        }
        if images:
            gltf["images"] = images
            gltf["textures"] = textures

        json_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
        json_bytes += b" " * ((4 - (len(json_bytes) % 4)) % 4)
        total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_blob)
        glb = (
            struct.pack("<3I", 0x46546C67, 2, total_len)
            + struct.pack("<2I", len(json_bytes), 0x4E4F534A)
            + json_bytes
            + struct.pack("<2I", len(bin_blob), 0x004E4942)
            + bin_blob
        )
        with open(out_path, "wb") as f:
            f.write(glb)
        return os.path.getsize(out_path)


def rounded_rect_ccw(hx, hz, radius, arc_steps=7):
    r = min(radius, hx * 0.85, hz * 0.85)
    ix, iz = hx - r, hz - r
    corners = [
        (ix, iz, math.pi / 2.0, 0.0),
        (ix, -iz, 0.0, -math.pi / 2.0),
        (-ix, -iz, -math.pi / 2.0, -math.pi),
        (-ix, iz, math.pi, math.pi / 2.0),
    ]
    pts = []
    for cx, cz, a0, a1 in corners:
        for k in range(arc_steps + 1):
            a = a0 + (a1 - a0) * (k / arc_steps)
            pts.append((cx + r * math.cos(a), cz + r * math.sin(a)))
    return pts


def chamfer_rect_ccw(hx, hz, ch):
    ch = min(ch, hx * 0.45, hz * 0.45)
    return [
        (hx - ch, hz),
        (hx, hz - ch),
        (hx, -hz + ch),
        (hx - ch, -hz),
        (-hx + ch, -hz),
        (-hx, -hz + ch),
        (-hx, hz - ch),
        (-hx + ch, hz),
    ]


def resolve_model(ref_dir, stem):
    for ext in (".mdl", ".mdl.gz"):
        p = os.path.join(ref_dir, stem + ext)
        if os.path.exists(p):
            return p
    raise FileNotFoundError(f"Could not find {stem}.mdl or {stem}.mdl.gz in {ref_dir}")


def build_all(ref_dir, tex_dir, out_mdl_dir, out_glb_dir):
    # Read all inputs into memory first so in-place updates are safe
    orig_verts, orig_idx, orig_secs, orig_mats = load_mdl_any(resolve_model(ref_dir, "environment"))
    ref_verts, ref_idx, ref_secs, ref_mats = load_mdl_any(resolve_model(ref_dir, "floor_reflect_env"))

    env = MeshBuilder("environment")

    for si in [0, 1, 2, 5, 8, 11, 12, 13]:
        mat_d = orig_mats[orig_secs[si][2]]
        pal = "avatar_visor" if si == 2 else ("sky" if si == 5 else None)
        env.import_section(f"orig_sec_{si}", orig_verts, orig_idx, orig_secs[si], mat_d, palette=pal)

    slat_mat = orig_mats[orig_secs[6][2]]
    for si in (6, 7):
        sec = orig_secs[si]
        env.import_section(
            "slat_cyan", orig_verts, orig_idx, sec, slat_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 < -2.0,
            tint_override=[0.07, 0.34, 0.54, 1.0],
            flags_override=FLAG_TEAM0,
        )
        env.import_section(
            "slat_mid", orig_verts, orig_idx, sec, slat_mat,
            tri_filter=lambda a, b, c: -2.0 <= (a[0][0] + b[0][0] + c[0][0]) / 3.0 <= 2.0,
            tint_override=[0.13, 0.21, 0.32, 1.0],
            flags_override=0,
        )
        env.import_section(
            "slat_amber", orig_verts, orig_idx, sec, slat_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 > 2.0,
            tint_override=[0.52, 0.23, 0.07, 1.0],
            flags_override=FLAG_TEAM1,
        )

    stair_mat = orig_mats[orig_secs[9][2]]
    for si in (9, 10):
        sec = orig_secs[si]
        env.import_section(
            "stair_cyan", orig_verts, orig_idx, sec, stair_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 < 0.0,
            tint_override=[0.08, 0.44, 0.68, 1.0],
            flags_override=FLAG_TEAM0,
        )
        env.import_section(
            "stair_amber", orig_verts, orig_idx, sec, stair_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 >= 0.0,
            tint_override=[0.68, 0.30, 0.08, 1.0],
            flags_override=FLAG_TEAM1,
        )

    def keep_sec14(v0, v1, v2):
        min_y = min(v0[0][1], v1[0][1], v2[0][1])
        max_az = max(abs(v0[0][2]), abs(v1[0][2]), abs(v2[0][2]))
        return not (min_y > 6.5 and max_az < 10.0)

    kept14, dropped14 = env.import_section(
        "orig_sec_14_clean", orig_verts, orig_idx, orig_secs[14], orig_mats[orig_secs[14][2]], tri_filter=keep_sec14
    )
    print(f"sec[14] surgical filter: kept={kept14} tris, removed={dropped14} tris")

    m_halo_body = env.mat("optA_halo_body", SH_LIT, (0.016, 0.020, 0.030, 1.0), (0.001, 0.002, 0.004, 0.44))
    m_halo_trim = env.mat("optA_halo_trim", SH_LIT, (0.022, 0.027, 0.038, 1.0), (0.001, 0.002, 0.003, 0.35))
    m_louver = env.mat("optA_louver", SH_LIT, (0.010, 0.012, 0.018, 1.0), (0.001, 0.001, 0.002, 0.28))

    m_cove_soft = env.mat("optA_cove_soft", SH_ADD, (0.58, 0.76, 0.94, 1.0), flags=MAT_TWOSIDED, diffuse="open_soft_strip")
    m_cove_core = env.mat("optA_cove_core", SH_ADD, (0.65, 0.85, 1.0, 1.0), flags=MAT_TWOSIDED, diffuse="open_soft_strip")
    m_led_ice = env.mat("optA_led_ice", SH_UNLIT, (*COL_ICE, 1.0))
    m_glow_cyan = env.mat("optA_glow_cyan", SH_UNLIT, (*COL_CYAN, 1.0), flags=FLAG_TEAM0)
    m_glow_amber = env.mat("optA_glow_amber", SH_UNLIT, (*COL_AMBER, 1.0), flags=FLAG_TEAM1)
    m_screen = env.mat("sky", SH_UNLIT, (1.0, 1.0, 1.0, 1.0), diffuse="open_screen", palette="sky")

    stad_fx = MeshBuilder("stadium_fx")
    m_wash_halo = stad_fx.mat("optA_halo_wash", SH_ADD, (0.015, 0.028, 0.045, 1.0), flags=MAT_TWOSIDED, diffuse="open_soft_strip")
    m_wash_cove = stad_fx.mat("optA_cove_bloom", SH_ADD, (0.08, 0.14, 0.22, 1.0), flags=MAT_TWOSIDED, diffuse="open_soft_strip")
    m_wash_cyan = stad_fx.mat("optA_wash_cyan", SH_ADD, (0.008, 0.046, 0.072, 1.0), flags=FLAG_TEAM0 | MAT_TWOSIDED, diffuse="open_soft_strip")
    m_wash_amber = stad_fx.mat("optA_wash_amber", SH_ADD, (0.072, 0.030, 0.008, 1.0), flags=FLAG_TEAM1 | MAT_TWOSIDED, diffuse="open_soft_strip")

    refl = MeshBuilder("floor_reflect_env")
    r_slat_mat = ref_mats[ref_secs[2][2]]
    for si in (2, 3):
        sec = ref_secs[si]
        refl.import_section(
            "r_slat_cyan", ref_verts, ref_idx, sec, r_slat_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 < -2.0,
            tint_override=[0.016, 0.076, 0.120, 1.0],
            flags_override=FLAG_TEAM0 | MAT_TWOSIDED,
        )
        refl.import_section(
            "r_slat_mid", ref_verts, ref_idx, sec, r_slat_mat,
            tri_filter=lambda a, b, c: -2.0 <= (a[0][0] + b[0][0] + c[0][0]) / 3.0 <= 2.0,
            tint_override=[0.030, 0.048, 0.072, 1.0],
            flags_override=MAT_TWOSIDED,
        )
        refl.import_section(
            "r_slat_amber", ref_verts, ref_idx, sec, r_slat_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 > 2.0,
            tint_override=[0.115, 0.052, 0.016, 1.0],
            flags_override=FLAG_TEAM1 | MAT_TWOSIDED,
        )

    r_stair_mat = ref_mats[ref_secs[4][2]]
    for si in (4, 5):
        sec = ref_secs[si]
        refl.import_section(
            "r_stair_cyan", ref_verts, ref_idx, sec, r_stair_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 < 0.0,
            tint_override=[0.018, 0.098, 0.150, 1.0],
            flags_override=FLAG_TEAM0 | MAT_TWOSIDED,
        )
        refl.import_section(
            "r_stair_amber", ref_verts, ref_idx, sec, r_stair_mat,
            tri_filter=lambda a, b, c: (a[0][0] + b[0][0] + c[0][0]) / 3.0 >= 0.0,
            tint_override=[0.150, 0.066, 0.018, 1.0],
            flags_override=FLAG_TEAM1 | MAT_TWOSIDED,
        )

    m_r_led = refl.mat("optA_r_led", SH_ADD, (0.14, 0.19, 0.24, 1.0), flags=MAT_TWOSIDED, diffuse="open_soft_strip")
    m_r_ice = refl.mat("optA_r_ice", SH_ADD, (0.10, 0.19, 0.24, 1.0), flags=MAT_TWOSIDED)
    m_r_cyan = refl.mat("optA_r_cyan", SH_ADD, (0.018, 0.14, 0.20, 1.0), flags=FLAG_TEAM0 | MAT_TWOSIDED)
    m_r_amber = refl.mat("optA_r_amber", SH_ADD, (0.20, 0.088, 0.018, 1.0), flags=FLAG_TEAM1 | MAT_TWOSIDED)
    m_r_screen = refl.mat("optA_r_screen", SH_ADD, (0.24, 0.24, 0.24, 1.0), flags=MAT_TWOSIDED, diffuse="open_screen")

    def add_glow_and_refl_quad(me, mr, p0, p1, p2, p3, uvs=((0, 0), (1, 0), (1, 1), (0, 1))):
        env.add_quad(me, p0, p1, p2, p3, uvs=uvs)
        mp0, mp1, mp2, mp3 = (p0[0], -p0[1], p0[2]), (p1[0], -p1[1], p1[2]), (p2[0], -p2[1], p2[2]), (p3[0], -p3[1], p3[2])
        refl.add_quad(mr, mp0, mp3, mp2, mp1, uvs=(uvs[0], uvs[3], uvs[2], uvs[1]))

    def team_pair(x_mid):
        return (m_glow_cyan, m_r_cyan, m_wash_cyan) if x_mid < 0.0 else (m_glow_amber, m_r_amber, m_wash_amber)

    # Slim 32-segment Option A Halo Ring (Y = 8.98 .. 9.36 m)
    Y_HB, Y_HM, Y_HT = 8.98, 9.17, 9.36
    OHX, OHZ, ORAD = 11.15, 5.75, 1.65
    IHX, IHZ, IRAD = 10.25, 4.85, 1.15

    h_out_mid = rounded_rect_ccw(OHX, OHZ, ORAD, arc_steps=7)
    h_out_bot = rounded_rect_ccw(OHX - 0.11, OHZ - 0.11, ORAD - 0.05, arc_steps=7)
    h_out_top = rounded_rect_ccw(OHX - 0.09, OHZ - 0.09, ORAD - 0.04, arc_steps=7)
    h_in_mid = rounded_rect_ccw(IHX, IHZ, IRAD, arc_steps=7)
    h_in_bot = rounded_rect_ccw(IHX + 0.10, IHZ + 0.10, IRAD + 0.04, arc_steps=7)
    h_in_top = rounded_rect_ccw(IHX + 0.08, IHZ + 0.08, IRAD + 0.03, arc_steps=7)

    env.add_loft_loop_smooth(m_halo_body, h_out_bot, Y_HB, h_out_mid, Y_HM, ao_a=195, ao_b=255, inward=False)
    env.add_loft_loop_smooth(m_halo_body, h_out_mid, Y_HM, h_out_top, Y_HT, ao_a=255, ao_b=220, inward=False)
    env.add_loft_loop_smooth(m_halo_body, h_in_bot, Y_HB, h_in_mid, Y_HM, ao_a=195, ao_b=255, inward=True)
    env.add_loft_loop_smooth(m_halo_body, h_in_mid, Y_HM, h_in_top, Y_HT, ao_a=255, ao_b=220, inward=True)

    N_HALO = len(h_out_top)
    for i in range(N_HALO):
        j = (i + 1) % N_HALO
        env.add_quad(
            m_halo_body,
            (h_out_top[i][0], Y_HT, h_out_top[i][1]),
            (h_out_top[j][0], Y_HT, h_out_top[j][1]),
            (h_in_top[j][0], Y_HT, h_in_top[j][1]),
            (h_in_top[i][0], Y_HT, h_in_top[i][1]),
            (0.0, 1.0, 0.0),
        )

    h_tro_out = rounded_rect_ccw(OHX - 0.18, OHZ - 0.18, ORAD - 0.08, arc_steps=7)
    h_tro_in = rounded_rect_ccw(IHX + 0.17, IHZ + 0.17, IRAD + 0.07, arc_steps=7)
    Y_TRO = Y_HB + 0.12

    for i in range(N_HALO):
        j = (i + 1) % N_HALO
        env.add_quad(
            m_halo_trim,
            (h_tro_out[i][0], Y_HB, h_tro_out[i][1]),
            (h_tro_out[j][0], Y_HB, h_tro_out[j][1]),
            (h_out_bot[j][0], Y_HB, h_out_bot[j][1]),
            (h_out_bot[i][0], Y_HB, h_out_bot[i][1]),
            (0.0, -1.0, 0.0),
        )
        env.add_quad(
            m_halo_trim,
            (h_in_bot[i][0], Y_HB, h_in_bot[i][1]),
            (h_in_bot[j][0], Y_HB, h_in_bot[j][1]),
            (h_tro_in[j][0], Y_HB, h_tro_in[j][1]),
            (h_tro_in[i][0], Y_HB, h_tro_in[i][1]),
            (0.0, -1.0, 0.0),
        )
        env.add_quad(
            m_louver,
            (h_tro_in[i][0], Y_TRO, h_tro_in[i][1]),
            (h_tro_in[j][0], Y_TRO, h_tro_in[j][1]),
            (h_tro_out[j][0], Y_TRO, h_tro_out[j][1]),
            (h_tro_out[i][0], Y_TRO, h_tro_out[i][1]),
            (0.0, -1.0, 0.0),
        )
    env.add_loft_loop(m_louver, h_tro_out, Y_HB, h_tro_out, Y_TRO, ao_a=150, ao_b=130, inward=True)
    env.add_loft_loop(m_louver, h_tro_in, Y_HB, h_tro_in, Y_TRO, ao_a=150, ao_b=130, inward=False)

    for i in range(N_HALO):
        j = (i + 1) % N_HALO
        a, b = h_out_mid[i], h_out_mid[j]
        if (a[0] < -1e-3 and b[0] > 1e-3) or (a[0] > 1e-3 and b[0] < -1e-3):
            mid = (0.0, a[1] + (b[1] - a[1]) * (-a[0] / (b[0] - a[0])))
            segs = [(a, mid), (mid, b)]
        else:
            segs = [(a, b)]
        for sa, sb in segs:
            me, mr, _ = team_pair(0.5 * (sa[0] + sb[0]))
            k = 1.003
            add_glow_and_refl_quad(
                me, mr,
                (sa[0] * k, Y_HM - 0.016, sa[1] * k),
                (sb[0] * k, Y_HM - 0.016, sb[1] * k),
                (sb[0] * k, Y_HM + 0.016, sb[1] * k),
                (sa[0] * k, Y_HM + 0.016, sa[1] * k),
            )
        ia, ib = h_in_bot[i], h_in_bot[j]
        k_in = 0.996
        add_glow_and_refl_quad(
            m_led_ice, m_r_ice,
            (ib[0] * k_in, Y_HB + 0.004, ib[1] * k_in),
            (ia[0] * k_in, Y_HB + 0.004, ia[1] * k_in),
            (ia[0] * k_in, Y_HB + 0.036, ia[1] * k_in),
            (ib[0] * k_in, Y_HB + 0.036, ib[1] * k_in),
        )

    h_core_in = rounded_rect_ccw(IHX + 0.35, IHZ + 0.35, IRAD + 0.14, arc_steps=7)
    h_core_out = rounded_rect_ccw(OHX - 0.37, OHZ - 0.37, ORAD - 0.15, arc_steps=7)
    y_cove, y_core, y_bloom = Y_TRO - 0.015, Y_TRO - 0.022, Y_HB - 0.010

    for i in range(N_HALO):
        j = (i + 1) % N_HALO
        add_glow_and_refl_quad(
            m_cove_soft, m_r_led,
            (h_tro_in[i][0], y_cove, h_tro_in[i][1]),
            (h_tro_in[j][0], y_cove, h_tro_in[j][1]),
            (h_tro_out[j][0], y_cove, h_tro_out[j][1]),
            (h_tro_out[i][0], y_cove, h_tro_out[i][1]),
            uvs=((0.0, 0.0), (0.0, 1.0), (1.0, 1.0), (1.0, 0.0)),
        )
        env.add_quad(
            m_cove_core,
            (h_core_in[i][0], y_core, h_core_in[i][1]),
            (h_core_in[j][0], y_core, h_core_in[j][1]),
            (h_core_out[j][0], y_core, h_core_out[j][1]),
            (h_core_out[i][0], y_core, h_core_out[i][1]),
            (0.0, -1.0, 0.0),
            uvs=((0.0, 0.0), (0.0, 1.0), (1.0, 1.0), (1.0, 0.0)),
        )
        stad_fx.add_quad(
            m_wash_cove,
            (h_tro_in[i][0], y_bloom, h_tro_in[i][1]),
            (h_tro_in[j][0], y_bloom, h_tro_in[j][1]),
            (h_tro_out[j][0], y_bloom, h_tro_out[j][1]),
            (h_tro_out[i][0], y_bloom, h_tro_out[i][1]),
            (0.0, -1.0, 0.0),
            uvs=((0.0, 0.0), (0.0, 1.0), (1.0, 1.0), (1.0, 0.0)),
        )
        ma = (0.5 * (h_tro_in[i][0] + h_tro_out[i][0]), 0.5 * (h_tro_in[i][1] + h_tro_out[i][1]))
        mb = (0.5 * (h_tro_in[j][0] + h_tro_out[j][0]), 0.5 * (h_tro_in[j][1] + h_tro_out[j][1]))
        stad_fx.add_quad(
            m_wash_halo,
            (ma[0], Y_HB - 0.02, ma[1]),
            (mb[0], Y_HB - 0.02, mb[1]),
            (mb[0] * 0.90, Y_HB - 2.65, mb[1] * 0.88),
            (ma[0] * 0.90, Y_HB - 2.65, ma[1] * 0.88),
            uvs=((0.5, 0.0), (0.5, 1.0), (0.0, 1.0), (0.0, 0.0)),
        )

    y_rib = Y_HB + 0.048
    for sz in (-1.0, 1.0):
        for dx in (-6.0, -3.0, 0.0, 3.0, 6.0):
            env.add_oriented_beam(m_louver, (dx, y_rib, sz * (IHZ + 0.17)), (dx, y_rib, sz * (OHZ - 0.18)), 0.036, 0.055)
    for sx in (-1.0, 1.0):
        env.add_oriented_beam(m_louver, (sx * (IHX + 0.17), y_rib, 0.0), (sx * (OHX - 0.18), y_rib, 0.0), 0.036, 0.055)
    for c_idx in (3, 11, 19, 27):
        pi = (0.5 * (h_tro_in[c_idx][0] + h_tro_in[c_idx + 1][0]), 0.5 * (h_tro_in[c_idx][1] + h_tro_in[c_idx + 1][1]))
        po = (0.5 * (h_tro_out[c_idx][0] + h_tro_out[c_idx + 1][0]), 0.5 * (h_tro_out[c_idx][1] + h_tro_out[c_idx + 1][1]))
        env.add_oriented_beam(m_louver, (pi[0], y_rib, pi[1]), (po[0], y_rib, po[1]), 0.036, 0.055)

    for c_idx in (3, 11, 19, 27):
        po0, po1 = h_out_top[c_idx], h_out_top[c_idx + 1]
        pi0, pi1 = h_in_top[c_idx], h_in_top[c_idx + 1]
        wx = 0.25 * (po0[0] + po1[0] + pi0[0] + pi1[0])
        wz = 0.25 * (po0[1] + po1[1] + pi0[1] + pi1[1])
        env.add_oriented_beam(m_halo_trim, (wx, Y_HT - 0.04, wz), (wx, 15.2, wz), 0.022, 0.022)

    # Tapered Chamfered Jumbotron Pod (Y = 7.18 .. 8.72 m)
    JY0, JY1, JY2 = 7.18, 7.36, 8.72
    j_bot = chamfer_rect_ccw(1.42, 1.42, 0.32)
    j_low = chamfer_rect_ccw(1.66, 1.66, 0.36)
    j_top = chamfer_rect_ccw(1.90, 1.90, 0.40)

    env.add_loft_loop(m_halo_body, j_bot, JY0, j_low, JY1, ao_a=180, ao_b=240, inward=False)
    env.add_loft_loop(m_halo_body, j_low, JY1, j_top, JY2, ao_a=240, ao_b=255, inward=False)
    env.add_quad(m_halo_trim, (-1.15, JY0, -1.15), (1.15, JY0, -1.15), (1.15, JY0, 1.15), (-1.15, JY0, 1.15), (0, -1, 0))
    env.add_quad(m_halo_body, (-1.65, JY2, 1.65), (1.65, JY2, 1.65), (1.65, JY2, -1.65), (-1.65, JY2, -1.65), (0, 1, 0))

    j_und_out = chamfer_rect_ccw(0.96, 0.96, 0.24)
    j_und_in = chamfer_rect_ccw(0.90, 0.90, 0.22)
    for i in range(8):
        j = (i + 1) % 8
        me, mr, _ = team_pair(0.5 * (j_und_out[i][0] + j_und_out[j][0]))
        add_glow_and_refl_quad(
            me, mr,
            (j_und_in[i][0], JY0 - 0.012, j_und_in[i][1]),
            (j_und_in[j][0], JY0 - 0.012, j_und_in[j][1]),
            (j_und_out[j][0], JY0 - 0.012, j_und_out[j][1]),
            (j_und_out[i][0], JY0 - 0.012, j_und_out[i][1]),
        )

    for i in range(8):
        j = (i + 1) % 8
        a, b = j_low[i], j_low[j]
        me, mr, _ = team_pair(0.5 * (a[0] + b[0]))
        add_glow_and_refl_quad(
            me, mr,
            (a[0] * 1.008, JY1 - 0.018, a[1] * 1.008),
            (b[0] * 1.008, JY1 - 0.018, b[1] * 1.008),
            (b[0] * 1.008, JY1 + 0.018, b[1] * 1.008),
            (a[0] * 1.008, JY1 + 0.018, a[1] * 1.008),
        )

    sw_b, sw_t, sy0, sy1, zb, zt = 1.24, 1.40, JY1 + 0.12, JY2 - 0.12, 1.70, 1.92
    for p0, p1, p2, p3 in [
        ((-sw_b, sy0, zb), (sw_b, sy0, zb), (sw_t, sy1, zt), (-sw_t, sy1, zt)),
        ((sw_b, sy0, -zb), (-sw_b, sy0, -zb), (-sw_t, sy1, -zt), (sw_t, sy1, -zt)),
        ((zb, sy0, sw_b), (zb, sy0, -sw_b), (zt, sy1, -sw_t), (zt, sy1, sw_t)),
        ((-zb, sy0, -sw_b), (-zb, sy0, sw_b), (-zt, sy1, sw_t), (-zt, sy1, -sw_t)),
    ]:
        add_glow_and_refl_quad(m_screen, m_r_screen, p0, p1, p2, p3, uvs=((0.0, 1.0), (1.0, 1.0), (1.0, 0.0), (0.0, 0.0)))

    env.add_oriented_beam(m_halo_trim, (0.0, JY2 - 0.05, 0.0), (0.0, 15.2, 0.0), 0.035, 0.035)

    def add_split_ribbon_rect(hx, hz, y_bot, y_top, add_wash=False):
        for sz in (-1.0, 1.0):
            z = sz * hz
            for xa, xb, me, mr, mw in [
                (-hx, 0.0, m_glow_cyan, m_r_cyan, m_wash_cyan),
                (0.0, hx, m_glow_amber, m_r_amber, m_wash_amber),
            ]:
                if sz > 0:
                    add_glow_and_refl_quad(me, mr, (xb, y_bot, z), (xa, y_bot, z), (xa, y_top, z), (xb, y_top, z))
                    if add_wash:
                        stad_fx.add_quad(mw, (xb, y_bot - 0.12, z - 0.03), (xa, y_bot - 0.12, z - 0.03), (xa, y_top + 0.12, z - 0.03), (xb, y_top + 0.12, z - 0.03))
                else:
                    add_glow_and_refl_quad(me, mr, (xa, y_bot, z), (xb, y_bot, z), (xb, y_top, z), (xa, y_top, z))
                    if add_wash:
                        stad_fx.add_quad(mw, (xa, y_bot - 0.12, z + 0.03), (xb, y_bot - 0.12, z + 0.03), (xb, y_top + 0.12, z + 0.03), (xa, y_top + 0.12, z + 0.03))
        for sx, me, mr, mw in [(-1.0, m_glow_cyan, m_r_cyan, m_wash_cyan), (1.0, m_glow_amber, m_r_amber, m_wash_amber)]:
            x = sx * hx
            if sx > 0:
                add_glow_and_refl_quad(me, mr, (x, y_bot, -hz), (x, y_bot, hz), (x, y_top, hz), (x, y_top, -hz))
                if add_wash:
                    stad_fx.add_quad(mw, (x - 0.03, y_bot - 0.12, -hz), (x - 0.03, y_bot - 0.12, hz), (x - 0.03, y_top + 0.12, hz), (x - 0.03, y_top + 0.12, -hz))
            else:
                add_glow_and_refl_quad(me, mr, (x, y_bot, hz), (x, y_bot, -hz), (x, y_top, -hz), (x, y_top, hz))
                if add_wash:
                    stad_fx.add_quad(mw, (x + 0.03, y_bot - 0.12, hz), (x + 0.03, y_bot - 0.12, -hz), (x + 0.03, y_top + 0.12, -hz), (x + 0.03, y_top + 0.12, hz))

    add_split_ribbon_rect(13.80, 7.46, 3.85, 3.905, add_wash=False)
    add_split_ribbon_rect(17.70, 11.70, 6.63, 6.695, add_wash=True)

    for aid, name, builder in [("A06", "environment", env), ("A08", "stadium_fx", stad_fx), ("A09", "floor_reflect_env", refl)]:
        if out_mdl_dir:
            nv, nt, mdl_sz = builder.write_mdl(os.path.join(out_mdl_dir, f"{name}.mdl"))
            print(f"WROTE {aid} ({name}.mdl): {nv:,} verts, {nt:,} tris, {mdl_sz/1024:.1f} KB")
        if out_glb_dir:
            glb_sz = builder.write_glb(os.path.join(out_glb_dir, f"{name}.glb"), tex_dir=tex_dir)
            print(f"WROTE {aid} ({name}.glb): {glb_sz/1024:.1f} KB")


def main():
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
    ap = argparse.ArgumentParser(description="Build Project Arena Option A stadium upgrade (A06, A08, A09)")
    ap.add_argument("--ref-dir", default=os.path.join(repo_root, "app", "assets_open"))
    ap.add_argument("--tex-dir", default=None)
    ap.add_argument("--out-mdl", default=os.path.join(repo_root, "app", "assets_open"))
    ap.add_argument("--out-glb", default=os.path.dirname(os.path.abspath(__file__)))
    args = ap.parse_args()
    build_all(args.ref_dir, args.tex_dir, args.out_mdl, args.out_glb)


if __name__ == "__main__":
    main()
