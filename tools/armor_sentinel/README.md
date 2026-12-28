# Project Arena · Sentinel and Scarab for Quest

Built against [Project Arena](https://github.com/jendoebelin/ProjectArena-public/tree/65ad0db51595b42b211377e32c0151af09666be4), commit `65ad0db51595b42b211377e32c0151af09666be4`. Android v0.3.32, version code 41. The app, tools and build script match tag `v0.3.32` (`54848311d70a7ad2c36378be147c8a5b3ea5117e`).

## Import

Merge the archive into the checkout root. The eight files under `app/assets_open/` are ready for the normal open Quest build. Always take each SMDL v3 `.mdl` and its SLOD v2 `.lod` together. Far indices address that exact Near vertex buffer. The Android build packs the models to SMDQ. No runtime patch, new slot, texture or change to the build command is needed.

Slot 22 has stepped ribs, a recessed breastbone lamp, a segmented spine and open arm clasps. Slot 21 has layered shell plates, a chrome keel, a V brow and recessed accents. Slot 11 remains optional. All headgear, antenna weights, swing data, face assets and visibility rules come from the checkout.

## Measured triangles

Counts include every material section, including lining, exposed skin, trim and glow. The last column gives the new packed model plus its LOD before ZIP compression.

| Top | Stock Near / Far | New Near / Far | Sections | Packed bytes |
|---|---:|---:|---:|---:|
| 22 M | 10,079 / 4,576 | 9,586 / 3,749 | 6 | 443,182 |
| 22 F | 12,067 / 5,196 | 10,038 / 3,882 | 6 | 457,204 |
| 21 M | 11,928 / 5,817 | 10,750 / 5,302 | 7 | 529,516 |
| 21 F | 13,677 / 5,980 | 11,202 / 5,102 | 7 | 542,080 |

| Optional Scarab kit | M Near / Far | F Near / Far |
|---|---:|---:|
| Stock helmet 11 | 9,948 / 2,778 | 9,948 / 2,763 |
| Stock antennae 11a | 768 / 252 | 768 / 260 |
| Stock 21 + 11 + 11a | 22,644 / 8,847 | 24,393 / 9,003 |
| Revised 21 + 11 + 11a | 21,466 / 8,332 | 21,918 / 8,125 |

## Editing and regeneration

The two subdirectories under `tools/` are independent. Each contains a local Bob scene, its exported modeling input, the procedural geometry generator and a Blender vertex-occlusion bake. Bob supplies Sentinel's rib gauge, inspection bezel and shoulder race, and Scarab's keel, clip and louver. The generators control the fit, UVs, normal splits, skinning, plate layout, colors and separate Far topology.

To change the castings, edit the corresponding `parts.pipe`. Run this command from that scene's directory with a local [Bob](https://github.com/Bndrwe/bob/tree/bce683cfc91528655d1176fa2f6d7a046d56c12b) 0.1.9 executable on PATH. The included GLBs allow a rebuild without re-exporting.

```sh
bob eval --scene --out parts.glb parts.pipe
```

From the repository root, with Blender on PATH and the stock tools and open assets present, run the following commands. Tested with Python 3.12.16, NumPy 2.3.5, Pillow 13.0.0 and Blender 4.3.2.

```sh
python -IB tools/armor_sentinel/build.py
python -IB tools/armor_scarab/build.py
python -IB tools/armor_neck.py
```

Run these after any stock asset or generic LOD regeneration, which can overwrite this pass. The last command uses the stock head boundaries to close the Far neck at the existing weighted skin vertices. It also corrects the Far Sentinel collar shading. All changes stay in the four top pairs.

## Checks and limits

The open Android asset packing steps ran on an assets-only archive with raw stock textures. The project model loader decoded the packed meshes. All Far indices were checked against their corresponding Near sections. The four tops use no texture references. The normal open asset checker accepted 1,320 assets, with only the eight top files changed from stock.

The native Arena OpenGL ES renderer ran headlessly on Mesa with full players, the game rig, team colors and normal distance selection. Checks included the 3 m boundary, court views at 14 m, both cuts, all six builds, arm raises, reaches, punches, transitions, head turns and nods. Scarab was checked with and without slot 11. The neck join was also checked against the six face choices, including views from below and behind.

The matched renderer runs produced 3,912 frames each for stock and revised assets, including 1,746 full-player Far frames per run. No gaps were detected in 27,648 projected Far neck checks. Across the two tops, the independent fit pass found no new armor contacts in 11,040 sampled motion states or detached components in 3,168 attachment checks at 1 mm tolerance. Additional forced hand sweeps were tested with cold, settled and interpolated rig states. All new hardware cleared the wrist, head and optional helmet in those tests.

These are host-side packing, geometry and rendering checks. No ARM64 executable, store signing, installation, headset capture or on-device performance test was performed. Forced hand paths can still pass through the underlying stock avatar. Its rig and collision behavior are unchanged.

## Credit

Modified armor and LODs based on Project Arena, © 2026 The Project Arena authors. Art is licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The original MPFB2 / MakeHuman base meshes are CC0. Code follows the project's [MIT license](https://github.com/jendoebelin/ProjectArena-public/blob/65ad0db51595b42b211377e32c0151af09666be4/LICENSE).
