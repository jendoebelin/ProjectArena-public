# Tennis skirt: cloth material and reduced geometry

This change updates the tennis skirt on both bodies and its two tucked tuxedo variants, starting from
`0121b618612fee81a706c8cb6d14e830294342dd` (0.3.28). It adds a small fabric material while reducing redundant
geometry in the lining and waistband. The main pleated exterior retains its original triangles and deformation
data in the near model.

## Measured asset changes

Counts include the complete lower-body model, including its unchanged shorts and skin.

| Variant | Near triangles: before → after | Reduction | Vertices: before → after | Far triangles: before → after |
| --- | ---: | ---: | ---: | ---: |
| Masculine | 27,184 → 16,576 | 39.0% | 52,037 → 9,930 | 7,390 → 4,814 |
| Feminine | 27,182 → 16,574 | 39.0% | 52,004 → 9,770 | 7,398 → 4,794 |
| Masculine, under tuxedo | 27,184 → 17,702 | 34.9% | 52,037 → 10,491 | 7,360 → 5,058 |
| Feminine, under tuxedo | 27,182 → 17,264 | 36.5% | 52,004 → 10,115 | 7,443 → 5,008 |

All four models still have eight draw sections. The regular skirts use about 81% fewer vertices. These are
geometry and buffer counts, not measured frame-rate improvements.

## Cloth material

The skirt previously had degenerate cloth UVs and no fabric material flag. Its new UV0 wraps around the skirt and
runs from waist to hem, with separate vertices at the texture seam. UV1 remains the original sway weight and
body-clearance data.

One shared 256 × 256 procedural texture, `open_tennis_fabric`, supplies the fine weave. It contains linear data:

| Channel | Meaning |
| --- | --- |
| R, G | Tangent-space normal X and Y; Z is reconstructed after filtering |
| B | Perceptual roughness, averaging approximately 0.82 |
| A | Shallow fibre occlusion, averaging approximately 0.98 |

`MAT_CLOTH_DETAIL` uses bit 128 and the existing material mask slot. It does not change the vertex or model file
format. The outer fabric and lining receive the new material; the shared undershorts material is split so the
shorts keep their existing appearance. Palette colors and glowing trim remain available.

The native and viewer shaders use the same mapped cloth response: dielectric reflectance of 0.04, a restrained
normal perturbation, separate roughness, and occlusion applied to indirect light. The texture has no painted
lighting or color. Existing linear mipmaps filter away subpixel weave. Near cloth uses one packed detail sample;
the native distant mode uses the average roughness and occlusion without that sample or its normal calculation.
The new material bypasses the older grayscale fabric sample.

## Geometry choice

`tools/build_tennis_skirt.py` reconstructs the approved clothing archive with the existing body fit, waistband
tuck, leg portals and tuxedo fit. It authors the UVs, welds identical complete vertex attributes, reduces selected
lining/band/cap sections with the existing QEM tool, and compacts the actual near vertex buffer. It then generates
fresh far indices against that buffer.

An earlier candidate removed about 53% of triangles, but simplifying the outer panel introduced small new body
clearance errors in exaggerated swings. The selected version keeps that panel's oriented triangles, positions,
normals, colors, weights and UV1 exactly. This preserves its original interpolated motion, including where the
body-clearance correction is nonlinear. Shorts, skin, glow piping and portal triangles also remain intact in the
near model. The reductions are concentrated in the densely tessellated lining and waistband.

The optional `make_lods --preserve-uv` guard prevents texture-coordinate flips/collapses and holds open borders
fixed. This prevents float-inexact copies of the wrap seam from drifting apart. The skirt uses it for both the
near reduction and the far LOD. Default tool behavior for other assets is unchanged. The near pass's 0.3 mm QEM
threshold is a collapse-cost setting; it is not a maximum surface-distance guarantee.

## Validation and comparisons

![Feminine skirt before and after, actual game shaders](images/tennis_skirt_before_after.png)

![Masculine skirt in the native reach pose, before and after](images/tennis_skirt_pose_before_after.png)

The comparisons use the actual native vertex and fragment shaders, original/generated game models and sway
files, a fixed palette and camera, and a reach rig produced by the game's avatar code. They were rendered
offscreen with Mesa OpenGL ES 3.2 and 4× MSAA. The regular near skirts have exactly matching silhouette masks in
all five tested views: front, oblique, swung, back and posed. Both tuxedo near variants exceed 99.98% coverage
overlap in those views, with no new missing pixels more than two pixels inside the original silhouette.

Additional checks cover exact exterior triangle/attribute preservation, unchanged sway sidecars, closed wrap
seams, valid cloth UVs, material boundaries, and every far index's membership in the compacted buffer and material
section. Independent regeneration matched the generated files byte-for-byte. The common LOD tool's default
output was also byte-identical to the original tool on a skirt and an unrelated head model. Native and viewer
GLSL compile and link successfully; viewer skin-normal math was checked separately.

The measured counts, image coverage results, shader hashes and asset hashes are in
[tennis_skirt_validation.json](tennis_skirt_validation.json). See [BUILD.md](BUILD.md#tennis-skirt) for the narrow
rebuild commands. Generation validates all models and LODs in a temporary directory before publishing any assets.

### Remaining hardware check

A Quest/PC VR build and headset frame timing have not been run here. Before merging, compare avatar and total GPU
time in the same scene, and look at the weave and LOD transition while moving. The added detail work is selected
per skirt draw; the world-position and UV precision increase is in the shared shader, so profile the complete
frame as well. The offscreen images validate appearance and coverage, not headset performance.
