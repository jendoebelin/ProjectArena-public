# Hoplite Helm
by: astrobleem
kind: headgear (a new HEADGEAR; it replaces no existing ID). Made to go with the Hoplite Cuirass suit
(`contrib/outfit/hoplite-cuirass/`).
fits: masculine and feminine heads (two files: hoplite_helm_m.glb, hoplite_helm_f.glb), in head space. Each one is
fitted round every FACE of its body, FACE 5 and 6's own heads included.
notes: a closed Corinthian helmet in blackened bronze, with a spine of gilt vertebrae carrying its crest.

- **Shell:** blackened bronze. It is drawn round the head from the crown to the jaw, with cheek guards, a nasal guard
  and a raised brow ridge over each eye. The back turns out a little at the nape. The lower edge dips under each ear.
- **Opening:** one T-shaped opening for the eyes and the mouth, cut clean through the shell. Its lip, the cut's wall,
  is gilt.
- **Gilt:** a gilt band runs round the opening and along the lower edge, each with an engraved gilt line inside it.
  The line of the bowl runs from each eye's outer corner back over the ear and round the back of the head.
- **Spine:** 21 gilt vertebrae run from the brow over the crown and down the back. Each vertebra has a drum body, a
  spinous process leaning back, and two transverse processes. The spine runs on about 5 cm past the nape and ends in a
  bound tassel.
- **Crest box:** sits on the vertebrae from the brow to the back of the crown. It is armour with gilt edges, and a
  glowing line runs along each side.
- **Brush:** a tall horsehair brush made of six fanned sheets, ragged at the tips. The front leans forward and the
  back leans back.

Inspired by a reference picture (a black Corinthian helmet with gold vertebrae under its crest) that the requester
supplied. The models are built from scratch by the script below. Nothing from that picture is used in them.

## Materials

| Material | Where | Colour in the game |
|---|---|---|
| `av_armor` | the shell (two-sided), the crest box | fixed: dark, glossy |
| `av_secondary` | the vertebrae, every gilt band, line and lip | TRIM COLOR (GOLD in the previews) |
| `av_cloth` | the brush and the tassel (two-sided, matte) | MAIN COLOR (BLACK above, CRIMSON in the suit's previews) |
| `av_glow` | the crest box's side lines | GLOW COLOR / team |

The gilt is `av_secondary` rather than `av_trim`. Your `av_trim` is mostly brushed metal: 70 % grey and 30 % the
second colour. On these parts it came out pale steel, not gold. With `av_secondary`, TRIM COLOR GOLD is gold. No
textures.

## Fit and size

- **Triangles:** 7,918 (masculine) and 7,984 (feminine).
- **Clearance:** checked against every head of its body, one at a time (closest point of the helmet to the skin):

  | Body | FACE 1 | FACE 2 | FACE 3 | FACE 4 | FACE 5 | FACE 6 | FACE 6 shaven |
  |---|---|---|---|---|---|---|---|
  | masculine | 9.0 mm | 7.5 mm | 9.4 mm | 8.6 mm | 7.9 mm | 8.3 mm | 8.3 mm |
  | feminine | 9.3 mm | 4.6 mm | 11.1 mm | 7.7 mm | 8.1 mm | 8.9 mm | — |

- **Shell size:** the shell clears the skull by about 13 mm and the face by about 11 mm. Where rays from the head's
  middle graze the face (the sides of the nose), the shell was pushed out until it really clears it.
- **Crest:** stands about 10 cm above the crest box.
- **Bind pose:** the helmet comes within 0.1 mm of the suit's skin under the chin. That skin is inside the head there.

## With the other head parts

![Every visor and mask with the helm](preview_masks_visors.png)

- **They show as they are:** SHADES and GOGGLES (through the eye slots), HALO (its ring passes through the crest box),
  SUGAR SKULL (painted on the face).
- **They sit over the outside of the helmet:** BAND VISOR, FULL SHIELD, HEADSET, SLIT VISOR, MOUTH GUARD, CYBER JAW,
  BREATHER, BANDANA, FACEPLATE. They don't poke through, but they cover it. Pick NONE for the closed-helmet look.
- **Hair:** goes under the helmet, the way the game tucks hair into every helmet. The game needs a `.tuck` map made
  for it (`tools/build_open_assets.py write_tuck`).
- **Rigid in head space:** the tail of the spine and the tassel hang about 11 cm below the helmet's back edge. Looking
  far up, the tassel can touch the top of the suit's back.

## Previews

These were drawn by the game's own renderer: render.cpp's shaders and draw code, built on Linux and run offscreen
through Mesa. The scene is mine: the camera, one light and a plain background. They are not from `--scene meet`.

- `preview_m.png` and `preview_f.png`: the template head, front, three-quarter, side and back. MAIN COLOR BLACK, TRIM
  COLOR GOLD, the team glow red.
- `preview_faces.png`: every FACE of both bodies wearing it.
- `preview_masks_visors.png`: every visor and mask with it.

## Source

`make_hoplite_helm.py` builds both files from the template pack's heads (Blender 4.1+, or Python with the `bpy`
module; 5.3 was used):

```
PA_TEMPLATES=project-arena-templates PA_ASSETS=app/assets_open blender -b -P make_hoplite_helm.py -- m hoplite_helm_m.glb
```

`PA_ASSETS` is optional. With it set, the helmet is fitted round every FACE head of that body, not only the
template's. The script prints the triangle count and the fit.

## Checked

- **Import:** `python -I tools/import_glb.py hoplite_helm_m.glb av_gear_11_m` (and `_f`) gives a rigid model with no
  material warnings.
- **Headset:** not tried.

## To make it a HEADGEAR choice

This pull request's code changes do the code part:
- its name in the headgear list: `kHeadgear` 11, `"HOPLITE HELM"`
- `App::kGearMaps` raised from 11 to 12 (`main.cpp`)

Still needed, which this pull request leaves to you: a `.tuck` map, and LODs like the other gear.
