"""Small, tileable tennis-fabric data map for MAT_CLOTH_DETAIL (no colour baked in).

RG: tangent-space normal XY; B: perceptual roughness; A: shallow fibre occlusion.
All channels are linear data. The runtime reconstructs positive normal Z after
filtering XY, so the existing linear-data mip/ASTC path can filter it safely.
One tile covers about 3 cm, repeated 48 x 8 over the skirt's new UV0. The actual
pleats, waistband and hem remain geometry; this supplies only the fine weave.

    python -I tools/gen_tennis_fabric.py [assets_directory]
"""
from pathlib import Path
import struct
import sys

import numpy as np


NAME = 'open_tennis_fabric'


def pixels(size=256):
    """Deterministic periodic fibres; no random noise or painted light direction."""
    y, x = np.meshgrid((np.arange(size) + 0.5) / size,
                       (np.arange(size) + 0.5) / size, indexing='ij')
    # Sixteen interlaced courses per tile. All frequencies are integral, including
    # the slow tension variation, so the repeated edges have matching derivatives.
    tau = 2.0 * np.pi
    warp = np.cos(tau * (16.0 * x + 0.12 * np.sin(tau * 16.0 * y)))
    weft = np.cos(tau * (16.0 * y + 0.12 * np.sin(tau * 16.0 * x)))
    over = 0.5 + 0.20 * np.cos(tau * 8.0 * x) * np.cos(tau * 8.0 * y)
    height = warp * over + weft * (1.0 - over)
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5
    # Restrained slopes (roughly six degrees RMS), not deep corrugations. Texture
    # minification blends them toward the neutral normal instead of sparkling.
    scale = 0.11 / max(float(np.sqrt(np.mean(dx * dx + dy * dy))), 1e-12)
    normal = np.dstack((-dx * scale, -dy * scale, np.ones_like(height)))
    normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    rough = 0.82 + 0.035 * (0.65 * warp + 0.35 * weft)
    ao = 0.98 + 0.02 * height
    data = np.dstack((normal[..., :2] * 0.5 + 0.5, rough, ao))
    return np.clip(np.rint(data * 255.0), 0, 255).astype(np.uint8)


def write_texture(assets):
    p = pixels()
    out = Path(assets) / 'tex' / (NAME + '.tex')
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(b'STEX' + struct.pack('<3I', p.shape[1], p.shape[0], 0) + p.tobytes())
    return out


if __name__ == '__main__':
    assets = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1] / 'app' / 'assets_open'
    print(write_texture(assets))
