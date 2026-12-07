"""Static arena reflection for the floor and polished metal.

One scene-linear Cycles capture in app space, centred at (0, 1.6, 0) m. ARC1 is
little-endian: magic, width, mip count, reserved, then tightly packed RGB9_E5
words in OpenGL face order at each successive mip. LOD = roughness * (mips-1).
"""
import math
import os
import struct
import tempfile

import numpy as np


FACE_SIZE = 64


# OpenGL's face forward, increasing s and increasing t directions, in app axes.
FORWARD = np.array(((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)))
RIGHT = np.array(((0, 0, -1), (0, 0, 1), (1, 0, 0), (1, 0, 0), (1, 0, 0), (-1, 0, 0)))
UP = np.array(((0, -1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1), (0, -1, 0), (0, -1, 0)))


def capture(size, samples):
    import bpy
    from mathutils import Matrix
    import common

    scene = bpy.context.scene
    common.cycles_lighting(samples)
    scene.cycles.use_adaptive_sampling = False
    scene.cycles.use_denoising = False
    scene.cycles.seed = 29
    scene.render.use_persistent_data = True
    scene.render.resolution_x = scene.render.resolution_y = size
    scene.render.resolution_percentage = 100
    scene.render.pixel_aspect_x = scene.render.pixel_aspect_y = 1
    scene.render.image_settings.file_format = 'OPEN_EXR'
    scene.render.image_settings.color_depth = '32'
    scene.render.image_settings.color_mode = 'RGB'

    camera = bpy.data.cameras.new('Arena reflection')
    camera.sensor_fit = 'HORIZONTAL'
    camera.angle = math.pi / 2
    camera.clip_start = 0.01
    camera.clip_end = 250.
    obj = bpy.data.objects.new(camera.name, camera)
    scene.collection.objects.link(obj)
    obj.location = (0., 0., 1.6)
    scene.camera = obj
    faces = np.empty((6, size, size, 3), np.float32)
    with tempfile.TemporaryDirectory() as tmp:
        scene.render.filepath = os.path.join(tmp, 'face.exr')
        pixels = np.empty(size * size * 4, np.float32)
        for face in range(6):
            # Camera local (+X,+Y,-Z) = increasing (s,t), forward. Convert game
            # axes to Blender using X=x, Y=-z, Z=y. EXR row zero is GL t=0.
            basis = np.stack((RIGHT[face], UP[face], -FORWARD[face]), axis=1)
            basis = basis[[0, 2, 1], :]
            basis[1] *= -1
            obj.rotation_euler = Matrix(basis.tolist()).to_euler()
            bpy.ops.render.render(write_still=True)
            image = bpy.data.images.load(scene.render.filepath, check_existing=False)
            image.pixels.foreach_get(pixels)
            bpy.data.images.remove(image)
            faces[face] = pixels.reshape(size, size, 4)[:, :, :3]
    if not np.isfinite(faces).all() or np.any(faces < 0):
        raise ValueError('Invalid radiance in arena reflection capture')
    return faces


def face_uv(directions):
    axis = np.argmax(np.abs(directions), axis=-1)
    major = np.take_along_axis(directions, axis[..., None], axis=-1)[..., 0]
    face = axis * 2 + (major < 0)
    s = np.sum(directions * RIGHT[face], axis=-1) / np.abs(major)
    t = np.sum(directions * UP[face], axis=-1) / np.abs(major)
    return face, s, t


def face_vectors(face, width, border=0):
    v = (np.arange(-border, width + border, dtype=np.float32) + 0.5) * (2.0 / width) - 1.0
    s, t = np.meshgrid(v, v)
    return (FORWARD[face] + s[..., None] * RIGHT[face] + t[..., None] * UP[face]).astype(np.float32)


def padded(cube):
    """One texel of the adjacent face on each edge for seamless offline bilinear reads."""
    width = cube.shape[1]
    faces = []
    for i in range(6):
        face, s, t = face_uv(face_vectors(i, width, border=1))
        x = np.clip(((s + 1) * (width / 2)).astype(int), 0, width - 1)
        y = np.clip(((t + 1) * (width / 2)).astype(int), 0, width - 1)
        faces.append(cube[face, y, x])
    return np.stack(faces)


def sample_level(padded_cube, face, s, t):
    width = padded_cube.shape[1] - 2
    x = (s + 1) * (width / 2) + 0.5
    y = (t + 1) * (width / 2) + 0.5
    x0, y0 = x.astype(int), y.astype(int)
    wx, wy = (x - x0)[..., None], (y - y0)[..., None]
    bottom = padded_cube[face, y0, x0] * (1 - wx) + padded_cube[face, y0, x0 + 1] * wx
    top = padded_cube[face, y0 + 1, x0] * (1 - wx) + padded_cube[face, y0 + 1, x0 + 1] * wx
    return bottom * (1 - wy) + top * wy


def box_filter(cube):
    # Solid-angle weighting preserves average radiance toward the edges.
    w = cube.shape[1]
    edges = np.linspace(-1, 1, w + 1)
    x, y = np.meshgrid(edges, edges)
    f = np.arctan2(x * y, np.sqrt(1 + x*x + y*y))
    weights = np.diff(np.diff(f, axis=0), axis=1).reshape(w//2, 2, w//2, 2)
    image = cube.reshape(6, w//2, 2, w//2, 2, 3)
    return ((image * weights[None, ..., None]).sum(axis=(2, 4)) /
            weights.sum(axis=(1, 3))[None, ..., None]).astype(np.float32)


def samples_ggx(roughness, count, source_width):
    """Importance-sample GGX half vectors about N=V, then reflect to incident rays."""
    bits = np.arange(count, dtype=np.uint32)
    u = np.zeros(count, np.float64)
    for k in range(count.bit_length()):
        u += ((bits >> k) & 1) * (0.5 ** (k + 1))
    phi = np.arange(count) * (2.0 * np.pi / count)
    a2 = roughness ** 4
    cos_h = np.sqrt((1 - u) / (1 + (a2 - 1) * u))
    sin_h = np.sqrt(np.maximum(0, 1 - cos_h*cos_h))
    nl = 2 * cos_h*cos_h - 1
    keep = nl > 0
    xy = 2 * cos_h * sin_h
    rays = np.stack((xy * np.cos(phi), xy * np.sin(phi), nl), axis=1)
    # For V=N, D(H)*N.H/(4*V.H) reduces to D(H)/4. Filter the source over
    # each sample's solid angle so distant thin emitters do not turn into noise.
    pdf = a2 / (4 * np.pi * (1 + (a2 - 1) * cos_h*cos_h)**2)
    texel_sa = 4 * np.pi / (6 * source_width**2)
    lod = 0.5 * np.log2(1 / (count * pdf * texel_sa))
    return rays[keep].astype(np.float32), nl[keep].astype(np.float32), lod[keep]


def prefilter(source, width):
    mip_count = width.bit_length()
    source_levels = [source]
    while source_levels[-1].shape[1] > 1:
        source_levels.append(box_filter(source_levels[-1]))
    pyramid = [padded(level) for level in source_levels]
    yield next(level for level in source_levels if level.shape[1] == width)
    for mip in range(1, mip_count):
        w = width >> mip
        # Broad lobes use more samples to retain the energy of narrow emitters.
        count = 256 if mip < 3 else 1024
        rays, weights, lod = samples_ggx(mip / (mip_count - 1), count, source.shape[1])
        lod = np.clip(lod, 0, len(pyramid)-1)
        low = np.floor(lod).astype(int)
        high = np.minimum(low + 1, len(pyramid)-1)
        frac = (lod - low).astype(np.float32)
        result = np.empty((6, w, w, 3), np.float32)
        for face in range(6):
            normals = face_vectors(face, w).reshape(-1, 3)
            normals /= np.linalg.norm(normals, axis=1, keepdims=True)
            for start in range(0, len(normals), 128):
                n = normals[start:start+128]
                # Build a stable tangent basis, including at the poles.
                ref = np.zeros_like(n)
                ref[np.arange(len(n)), np.argmin(np.abs(n), axis=1)] = 1
                tangent = np.cross(ref, n)
                tangent /= np.linalg.norm(tangent, axis=1, keepdims=True)
                bitangent = np.cross(n, tangent)
                directions = (tangent[:, None] * rays[:, 0, None] +
                              bitangent[:, None] * rays[:, 1, None] + n[:, None] * rays[:, 2, None])
                f, s, t = face_uv(directions)
                light = np.zeros_like(n, dtype=np.float64)
                for level in np.unique(np.concatenate((low, high))):
                    coeff = weights * ((low == level) * (1 - frac) + (high == level) * frac)
                    take = coeff > 0
                    c = sample_level(pyramid[level], f[:, take], s[:, take], t[:, take])
                    light += (c * coeff[None, take, None]).sum(axis=1)
                result[face].reshape(-1, 3)[start:start+len(n)] = light / weights.sum(dtype=np.float64)
        yield result


def rgb9e5(linear):
    """GL_UNSIGNED_INT_5_9_9_9_REV; round-to-nearest shared exponent."""
    if not np.isfinite(linear).all():
        raise ValueError('Non-finite reflection texel')
    c = np.clip(linear, 0, 65408).astype(np.float64)
    maximum = c.max(axis=-1)
    exp = np.clip(np.frexp(maximum)[1] + 15, 0, 31)
    exp = np.where(maximum == 0, 0, exp)
    exp += np.floor(np.ldexp(maximum, 24 - exp) + 0.5).astype(int) == 512
    step = np.ldexp(np.ones_like(maximum), exp - 24)
    rgb = np.floor(c / step[..., None] + 0.5).astype(np.uint32)
    # Four significant fraction bits kept in each nine-bit field. The GPU
    # still decodes RGB9_E5 directly; the repeated zero bits compress in the APK.
    buckets = np.rint(rgb / 32)
    carry = (buckets.max(axis=-1) == 16) & (exp < 31)
    buckets[carry] = np.rint(rgb[carry] / 64)
    exp += carry
    rgb = (np.minimum(buckets, 15) * 32).astype(np.uint32)
    return (rgb[..., 0] | (rgb[..., 1] << 9) | (rgb[..., 2] << 18) | (exp.astype(np.uint32) << 27)).astype('<u4')


def save_cube(path, source, width):
    # One file for six faces and all convolution levels. Publish atomically so
    # an interrupted build will not replace a usable bake with a partial cube.
    descriptor, tmp = tempfile.mkstemp(dir=os.path.dirname(os.path.abspath(path)))
    try:
        with os.fdopen(descriptor, 'wb') as file:
            file.write(struct.pack('<4sIII', b'ARC1', width, width.bit_length(), 0))
            for level in prefilter(source, width):
                file.write(rgb9e5(level).tobytes())
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)


def bake(path, preview=False):
    # Supersample the face capture to retain the actual energy of thin neon.
    source = capture(128 if preview else 256, 16 if preview else 64)
    save_cube(path, source, FACE_SIZE)
    print('exported', path)
