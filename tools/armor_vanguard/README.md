# Project Arena · Vanguard for Quest

For [Project Arena 0.3.32](https://github.com/jendoebelin/ProjectArena-public/tree/65ad0db51595b42b211377e32c0151af09666be4), Android version code 41. The checkout at `65ad0db51595b42b211377e32c0151af09666be4` matches the app, tools and build script at tag `v0.3.32` (`54848311d70a7ad2c36378be147c8a5b3ea5117e`).

## Import

Merge the archive at the repository root. Use the normal open Quest build. The six files under `app/assets_open` replace only the two Vanguard tops in slot 2 and their two design masks. Always keep the matching SMDL v3 model, SLOD v2 index buffer and STEX mask together. Each Far index addresses its own cut's final Near vertex buffer. The Android packer converts the models to SMDQ and normally converts eligible masks to STXA.

The original body cuts, skin, animations, player colors and equipment choices stay in the game. No new slot, runtime patch or changes to the helmet, visor, jaw, gloves, shorts or other suits are needed.

## Changes and measurements

The single curved breastplate returns toward the suit below the chest. A cutout in the dark lens seats the lit chevron. The edge rolls over into a darker mount. Two separate lower plates follow the torso. The shoulder yoke lies on the original weighted sleeve where a rigid front plate would interfere with the gauntlet. The upper and rear shoulder shells, inset arm lights, open bracers and spine panel use the same material palette. A matte liner, satin main finish, reflective trim and baked occlusion separate the layers. Each body uses five draws and one 512 × 512 data texture as before.

| Cut | Stock Near | New Near | Stock Far | New Far | New SMDQ + SLOD bytes |
|---|---:|---:|---:|---:|---:|
| Female | 7,443 | 6,965 | 3,016 | 2,888 | 267,766 |
| Male | 6,666 | 6,533 | 3,263 | 3,169 | 259,264 |

Counts cover all five sections of each top, including exposed skin, mounts, edges and lighting. Far uses coarser plate, shoulder and forearm grids and retains the graphic color breaks. The extra 50 female and 34 male Far triangles at the neck bridge the different head and top boundary chords with existing weighted skin vertices.

At 1 mm spacing over the shared projected plate area in the neutral bind pose, median Near distance along the front axis from the suit to the outside of the main shell fell from 31.25 to 9.55 mm on the female cut and 21.52 to 12.81 mm on the male cut. This measures overall projection, including space under the curved plate. The female center at 230 mm below the local origin fell from 33.71 to 8.97 mm. The single-piece bridge across the chest remains deeper at the upper center.

## Editable source

The local [Bob 0.1.9](https://github.com/Bndrwe/bob/tree/bce683cfc91528655d1176fa2f6d7a046d56c12b) scenes and exported GLBs are in `tools/armor_vanguard`. The generator reads the actual bezel, cut lens and signal from `crest.glb`, and the shoulder and bracer profiles from `arms.glb`. To change the dies, edit the corresponding `.pipe` and re-export from that directory.

```sh
bob eval --scene --out crest.glb crest.pipe
bob eval --scene --out arms.glb arms.pipe
```

With the included GLBs, the repository's original tools and open assets, and Blender on PATH, run from the repository root.

```sh
python -IB tools/armor_vanguard/build.py
```

Run this after any generic regeneration of tops or LODs. The builder uses the original liner and skin, fits and weights the new surfaces, builds both index sets, lays out the masks, and runs the project's Blender occlusion bake. The body profiles and neck indices target this base. Re-export and two consecutive builds produced identical output with Python 3.12, NumPy 2.3.5 and Blender 4.3.2.

## Verification and limits

The open Android asset pack used the repository audio and model packers and the open asset checker with raw textures. The full set contained 1,320 assets. Exactly six files changed. A separate pass decoded the packed models and validated the LOD sections, indices and weight data. The packed models and LODs together fell from 594,632 to 527,030 bytes. The new masks have the same resolution and memory footprint but carry more detail, so the deflated raw-texture archive grew by 53,935 bytes.

An additional local Linux build of Arm astcenc 5.7.1 tested the stock and revised masks using the project's 4 × 4 linear settings and full mip chain. Both revised masks exceeded 55 dB at the top level, above the 40 dB packer threshold. The native OpenGL ES renderer loaded the compressed masks in the comparison frames. The Windows release encoder and its pinned binary were not run.

Headless Arena OpenGL ES on Mesa drew matched full-player poses with the game rig and distance selector. Tests included all six builds, both cuts, lowered and raised arms, reaching, guards, punches, transitions, head motion, the stock Crest Helmet on and off, team colors, country decals, the 3 m switch and 14 m court views. The native run checked the actual draw counts and Far vertex array. Separate geometry checks covered neck seams, wrist and head clearance, attached hardware, upper-body motion and the limits of chest flex.

The matched native run covered 2,082 frames per version, including 1,024 confirmed Far draws. Another 66 per version used ASTC masks. In 72 paired views at the switch, the average change in covered pixels within the torso crop was 1.04% female and 0.59% male, versus 0.69% and 0.40% on stock. Fine edges change slightly at the switch. Silhouettes averaged 98.39% overlap in 2,112 separate geometry projections.

Independent checks found no exposed torso liner through the plate, detached assemblies or buried crest across 11,208 samples and no holes in 27,648 projected Far neck views. The stock rig allows hands, tightly folded sleeves and cuffs to cross the torso in some motions. All 95 folded sleeve contacts in the ordinary sweep were also present in stock. In a finer Broad female guard-to-punch sweep the sleeve touched the rim in nine samples, all with shorter contact lines than stock and none reaching the main plate. Forced controller paths can also pass through the other arm or shorts. The armor changes leave that behavior alone. The tests were performed on the host. No ARM64 executable, store signing, installation, headset capture or headset performance test was performed.

## Credit

Adapted armor, materials and LODs for Project Arena, © 2026 The Project Arena authors. Art is licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). The original MPFB2 / MakeHuman bases are CC0. Code follows the project's [MIT license](https://github.com/jendoebelin/ProjectArena-public/blob/65ad0db51595b42b211377e32c0151af09666be4/LICENSE).
