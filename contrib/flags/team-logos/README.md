> **In the game (0.3.28, 2026-12-02), the owner's roster from this patch:** 30 teams. Kept as drawn here: THE
> GUARDIANS, DRAGONS, LIBRARIANS, PHANTOMS, COMETS, ROBOTS, ROCKETS, ECLIPSE and SHARKS. Redrawn by the owner's
> tools: THE TITANS, BANSHEES, FURIES (the scales), OUTLAWS, FIREBIRDS, VIPERS, SURGE (now THE SURGE), HAWKS, KRAKENS,
> WOLVES, VOLCANOES, STINGERS and NINJAS. New: THE VALKYRIES, ALCHEMISTS, MONARCHS, TEAM COFFEE and TEAM TEA (the
> owner's), THE FORGERS and THE SCORPIONS (tools/draw_team_art.py). THE SAVAGES kept, its logo now a sabre-tooth's
> skull. Left out: THE MERMAIDS, WARLOCKS, ARCHIVISTS, YETIS, WITCHES, REBELS, TIGERS and MARAUDERS (tried again, not
> taken), and THE VORTEX. Pictures in tools/team_art; the numbers laid out afresh from 206 (teams hadn't
> shipped). TEAM LOGO is a PRESET of its own beside COUNTRY FLAG, the teams listed apart from the countries.

# Team logos: 30 teams to play as, beside the countries
by: astrobleem
kind: flags (code: the country table). Thirty fictional teams, drawn as flags the way EARTH, THE GALAXY and RAINBOW
are: a field in a flag's patterns (stripes, a hoist triangle, a saltire, a diagonal split) with one bold emblem.

![the thirty](preview_team_logos.png)

THE TITANS, THE BANSHEES, THE FURIES, THE REBELS, THE GUARDIANS, THE OUTLAWS, THE FIREBIRDS (the flamin' chicken),
THE MERMAIDS, THE TIGERS, THE WITCHES, THE WARLOCKS, THE DRAGONS, THE SAVAGES, THE LIBRARIANS, THE ARCHIVISTS, SURGE,
THE HAWKS, THE PHANTOMS, THE MARAUDERS, and eleven more: THE KRAKENS, THE COMETS, THE WOLVES, THE YETIS, THE
VOLCANOES, THE NINJAS, THE ROBOTS, THE ROCKETS, THE STINGERS, THE ECLIPSE, THE SHARKS.

## What it is

- Each team is a row appended to `tools/gen_flags.py` (TEAMS, after RAINBOW): code, name, its logo, the kit (main,
  trim, accent) and two glow colours. So a team is a country in every way the game already handles: the TEAM JERSEY
  and COUNTRY KIT in its colours, its end of the court in its glow, its flag on the jersey, the banners, the stands'
  flags and the Crowd web app.
- Country numbers 206-235. The builder's A-Z leaves out "THE ", as for THE GALAXY, so THE TITANS sit under T.
- Older versions read 206-235 as out of range: no country (as for SIDE COLOR).
- All original drawings, plain shapes; no real team's marks. The SAVAGES are a beast's claw marks: the name has been
  dropped by real teams over its use against Native Americans, so the logo stays well clear of that imagery.

## Code

| File | What changed |
|---|---|
| `tools/gen_flags.py` | TEAMS: the 30 logos and their rows; `main` now refuses more than 240 (241 up is SIDE COLOR) |
| `app/src/nations.inc` | 30 rows appended (generated) |
| `server/crowd_web/nations.js` | 30 rows appended (generated) |
| `app/assets_open/tex/flag_<code>.tex` | 30 new, 192 x 128 |
| `server/crowd_web/flags/<code>.png` | 30 new, 96 x 64 |

Only the new files are in the patch: re-running `gen_flags.py` here (Pillow 12.3) also redraws a few existing flags
by a pixel or two, which I left out.

## Cost

- 30 x 96 KB of textures (2.9 MB uncompressed; each loads only when someone shows that team), and 30 small PNGs for
  the web app.
- **The country numbers: 235 of 240 are now used.** Five are left before SIDE COLOR's range. More teams after that
  need a wider field, a protocol change.

## Checked here

- The desktop tests pass (593 passed, 0 failed): the table's range, the builder order.
- Each logo looked at full size, at 36 x 24 and at 18 x 12 pixels (about a jersey print across the court): every one
  is still told apart by colour and shape.

## Not checked

- No game build, and not seen in the headset on a jersey or a banner.
