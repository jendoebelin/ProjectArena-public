# Contributors

Project Arena is made by CrossGenGaming. Credit is for work contributed through GitHub: a pull request to this
repository (see CONTRIBUTING.md). Ideas and messages sent to the studio are read and welcome, but credit comes through
GitHub. These community members' work is in the game. Where a pull request's ideas
were rebuilt by hand rather than merged as they were, the game's version is the studio's own and the idea is theirs;
each is credited here, and as the author of a credit commit, so GitHub lists them as contributors.

## astrobleem

- **Shield-break sound S2** (pull request #23, merged as it was).
- **The avatar bodies, clothing and headwear** (pull request #25, 0.3.22): the game's two bodies (from Quaternius's CC0
  pack), the VECTOR and NIGHTFORGE suits with their own lower bodies, the HORNED and VECTOR helmets, and the review
  of the avatars' anatomy and clothing (brought in by tools/import_pr25.py).
- **PELURU** (pull request #30, 0.3.22): the PELURU TUXEDO, the PELURU LAYERED DRESS, the SOMBRERO and the SUGAR SKULL
  mask, fitted to every body and face by tools/build_peluru.py.
- **HOPLITE** (pull request #32, 0.3.28): the HOPLITE CUIRASS and HOPLITE CLOAK suits, the HOPLITE HELM and the leather
  strips, which the game wears as the HOPLITE PTERUGES, a lower body of its own; brought in by tools/import_hoplite.py, with
  the cloak's and the helm's horsehair's movement and the set's country colours added in the game.
- **The lighter TENNIS SKIRT** (pull request #33, 0.3.29): the skirt made again from its source with one point where
  there were copies, its cloth mapped and its inner layer, seen only from under it, made lighter (about a fifth of the
  points and three fifths of the triangles, the same from outside), and the LOD tool's guard that keeps a mapped
  model's far meshes whole; built by tools/build_tennis_skirt.py as plain cloth, as the game's other clothes are. And
  the finding that the end zones' hex lines need their texture coordinates at full precision.
- **The HOPLITE plate front** (0.3.32, sent through the studio's shared folder): a steel bell with lames, leather
  shoulder straps and gilt clasps over the HOPLITE suits, their steel, leather and gilt colours, the upper arm's skin
  kept under the sleeve, and the PTERUGES lit across each strip and kept in step far away; built into
  tools/import_hoplite.py and tools/hoplite_plates.cpp.
- **Three outfits redone** (0.3.32, sent through the studio's shared folder): the STREET JACKET (a clean collar and a
  zip to the top), the ARENA JERSEY (a clean hem) and the TRAINING TEE (its shoulder panels redrawn as clean yokes),
  both cuts of each, with their far models and designs.
- **The shape of CLASSIC's gripper prongs** (0.3.32, from his Aster cradle, sent through the studio's shared folder):
  the hinged prongs that spread round the knuckle guard and close on the held ball, drawn after his cradle's wings in
  tools/blender/classic_gauntlet.py.

## grantponting

- **BOUNCES** (pull request #26, 0.3.22): the room option's LIVELY walls (his shared side-wall rebound), WALL GRIP
  (his spin exchange on the walls, floor, ceiling and knuckle guards) and BANK ASSIST (his last-leg correction of a
  near-miss bank shot), built into app/src/game.cpp as host options; and his finding that the strike zone's scoring
  should match the ring players see.
