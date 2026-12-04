# Hoplite Cuirass and Hoplite Cloak
by: astrobleem
kind: outfit, two new SUITs (21 HOPLITE CUIRASS, 22 HOPLITE CLOAK); they replace no existing ID. Made to go with the
Hoplite Helm (`contrib/headgear/hoplite-helm/`).
fits: masculine and feminine bodies on the game's nine-bone rig (four files: `hoplite_cuirass_m/f.glb`,
`hoplite_cloak_m/f.glb`, each with its `.swish`)
notes: a bronze muscle cuirass with a gilt skeleton on its back, over a tunic, with shoulder guards, bracers and a
skirt of long leather strips that sway. The cloak version adds a ragged cloak from the shoulders, which swings.

- **Cuirass:** blackened bronze over the torso. It follows the body's own chest and stomach, worked up a little, with
  the line down the middle pressed in. The neck, the armholes and the hem are cut clean and rolled in gilt.
- **Gilt lines on the front:** the chest's lower edge (masculine), the ribcage's arch, the line down the middle and two
  rows across the stomach.
- **The bone on the back** (HOPLITE CUIRASS only; the cloak covers it): a gilt spine of vertebrae down the middle
  (11 masculine, 10 feminine), with four pairs of ribs curving round from it.
- **Glow:** a glowing line round the hem.
- **Shoulder guards:** two bronze plates over each shoulder, one on the other, gilt-edged.
- **Tunic:** in the main colour, out to short sleeves with a dark hem. The upper arms are bare. It carries the body's
  own UVs, so it takes the PATTERN.
- **Bracers:** bronze on the forearms, with gilt bands at both ends and a glowing ring round the middle.
- **Pteruges:** two layers of wide strips to mid-thigh, about 25 cm (masculine) and 24 cm (feminine) from the waist.
  The outer 12 are dark brown leather with pointed ends, a gilt stud at the top and one near the point. The inner 12
  are black, set between them and a little longer. They hang straight from the hips and cover the shorts.
- **Cloak** (HOPLITE CLOAK): heavy cloth in the main colour from the back of the shoulders to the knees, hanging in
  folds, its hem torn to tatters of different lengths. It is pinned at the two top corners with gilt disc clasps. It
  goes over the cuirass and the strips and stays behind the arms (they hang free beside it).

Inspired by two reference pictures the requester supplied: a black and gold Corinthian helmet with a crest carried on
vertebrae, and a Spartan with long leather pteruges and a torn black cloak. It is built from scratch by the script
below. Nothing from those pictures is used in it.

## Materials

| Material | Where | Colour in the game |
|---|---|---|
| `av_armor` | the cuirass and the shoulder guards (two-sided), the bracers | fixed: dark, glossy |
| `av_secondary` | every gilt roll, line, band and vertebra, the studs, the clasps | TRIM COLOR (GOLD in the previews) |
| `av_primary` | the tunic (takes patterns: the body's own UVs) | MAIN COLOR |
| `av_primary_dk` | the sleeves' hems | MAIN COLOR, darker |
| `av_leather` (new, see below) | the outer strips (two-sided) | fixed: dark brown leather |
| `av_dark` | the inner strips (two-sided) | fixed: near black |
| `av_cloth` | the cloak (two-sided, cloth) | MAIN COLOR, matte |
| `av_glow` | the hem's line, the bracers' rings | GLOW COLOR / team |
| `av_skin` | the neck, the bare upper arms | SKIN |

`av_leather` is a new palette entry, in this pull request: `tools/blender/palette.py`, rgb (0.11, 0.065, 0.035), gloss 0.12,
on no colour channel. The strips stay leather whatever colours are picked, like the picture. Without the entry,
`import_glb.py` would draw them grey. No textures.

## The sway

The strips and the cloak swing with the game's skirt sway (the TENNIS SKIRT's, PR #25), so no new shader code:
- each swaying vertex carries its weight and the room it keeps from the body in UV 1
- each `.swish` file holds the body's radius table round the hips, made convex row by row, so nothing swings into
  the legs or between them. Built with `PA_ASSETS` set, it also takes in LOWER BODY 1-3.

This pull request adds two sway styles to `kSwish` (`avatar.cpp`), and `swishKind` picks them by suit:

| | style 3, the strips (HOPLITE CUIRASS) | style 4, the cloak (HOPLITE CLOAK) |
|---|---|---|
| swing | stiff leather: 4.5 cm at the points at most, quick to settle | heavy cloth: trails up to 14 cm behind a run, slow to swing back, twists behind a turn |
| weights | 0.85 at the points, from 0 at the waist | 1 at the hem, from 0 at the clasps |
| hem lift | the TENNIS SKIRT's | the POODLE SKIRT's |

On the cloak suit the strips swing as the cloak does, so their weights are scaled down to the leather's swing. The
strips and the cloak take no weight from the arms (145 masculine and 157 feminine cloak vertices lay near them), so an
arm never drags the cloak with it.

One style per avatar: a TENNIS SKIRT or KILT worn under these suits keeps still.

## Fit and size

- **Triangles:**

  | | masculine | feminine |
  |---|---|---|
  | HOPLITE CUIRASS | 8,062 | 7,957 |
  | HOPLITE CLOAK | 7,974 | 7,925 |

  The cloak is 704 triangles. To pay for it and the longer strips, the gilt rims are a little coarser and the cuirass
  and shoulder guards were cut from 1,000 / 170 / 110 to 900 / 160 / 90.
- **Skinning:** skinned to the template rig, every vertex weighted from the body's nearest surface (less the arms, as
  above).
- **Offsets from the body:**
  - tunic 3.5 mm
  - bracers 7.5 mm, their bands 9.5 mm
  - cuirass 13.5 mm on the outside and 8.5 mm on the inside (5 mm of bronze)
  - shoulder guards 20 and 27 mm
  - strips 16 mm (inner) and 24 mm (outer) outside the sway table
  - cloak 5 cm outside the sway table and at least 12 mm off the armour
- **The shorts:** the strips cover ATHLETIC, CIRCUIT and BIKE SHORTS (LOWER BODY 1-3).
- **Ends:** at the waist (Y = -0.439 m / -0.431 m) and the neck (Y = 0.099 m / 0.079 m), like the existing suits. The
  strips and the cloak hang below; the cloak's hem is at about Y = -0.86 m / -0.83 m.
- **What it hides goes:** tunic faces wholly under the bronze are left out.
- **Chest motion:** rigid cuirasses, so the feminine body's chest motion stays off for both. It does as the code
  stands: `flexibleChest` covers suits up to 20.

## Previews

These were drawn by the game's own renderer: render.cpp's shaders and draw code, built on Linux and run offscreen
through Mesa. The scene is mine: the camera, one light and a plain background. They are not from `--scene meet`.
Every one is MAIN COLOR CRIMSON, TRIM COLOR GOLD, the Hoplite Helm, the Athletic Shorts, team glow red.

- `preview_m.png` and `preview_f.png`: HOPLITE CUIRASS front, three-quarter, side and back.
- `preview_cloak_m.png` and `preview_cloak_f.png`: HOPLITE CLOAK front, three-quarter, back three-quarter and back.
- `preview_sway.png`: the sway through the renderer's own shader, set by hand. Three poses side by side:
  - at rest
  - trailing a run (straight back, the most)
  - swung aside and twisted

  The top two rows are the cloak (masculine, feminine), the bottom two the strips.
- `preview_posed.png`: HOPLITE CLOAK posed on its own rig: arms down 35°, forearms bent 55°, torso turned 12°, neck
  15°. The plates ride the bones. The cloak follows the back, and the hands hang free of it.

## Source

`make_hoplite_cuirass.py` builds every file from the template pack's bodies (Blender 4.1+, or Python with the `bpy`
module; 5.3 was used):

```
PA_TEMPLATES=project-arena-templates PA_ASSETS=app/assets_open blender -b -P make_hoplite_cuirass.py -- m hoplite_cuirass_m.glb
PA_TEMPLATES=project-arena-templates PA_ASSETS=app/assets_open blender -b -P make_hoplite_cuirass.py -- m hoplite_cloak_m.glb --cloak
```

It writes the `.swish` next to the `.glb` and prints the triangles per part.

## Checked

- **Import:** with the new palette entry, `python -I tools/import_glb.py hoplite_cuirass_m.glb av_top_21_m` (and
  `_f`, and `hoplite_cloak_*` as `av_top_22_*`) converts with no material or bone warnings.
- **Code:** based on 0.3.27 (`8b924e8`). `avatar.cpp` builds with it, in the preview harness.
- **Not checked:**
  - the whole game: I can't build it here, because `main.cpp` needs Windows headers and its change is two lines
  - the sway in motion: only fixed swings were drawn
  - the headset

## To make them SUIT choices

This pull request's code changes do it:
- `kSuit` 21 `"HOPLITE CUIRASS"` and 22 `"HOPLITE CLOAK"`
- `kSuitHoplite` and `kSuitHopliteCloak` in `avatar.h`
- sway styles 3 and 4, and `swishKind` for the two suits
- the cloak's hem lift (`main.cpp`)
- a HOPLITE preset: HOPLITE CLOAK, STRONG build, CRIMSON, GOLD trim, HOPLITE HELM, ATHLETIC SHORTS
- `av_leather` in the palette
- the helm's `kHeadgear` 11 and `kGearMaps` 12

`loadSwish` already reads `av_top_<k>_<b>.swish` for every suit, so copying the `.swish` files next to the models is
enough. Still needed: LODs like the other tops (a LOD's strips and cloak need the same UV 1).
