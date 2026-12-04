# Option A — Recessed Cove Halo & Harmonized Stadium Ambience

by: jendoebelin
kind: arena
replaces: A06 (`environment`), A08 (`stadium_fx`), A09 (`floor_reflect_env`)
preserves: A01–A05 (`arena`, `floor`, `court_fx`, `court_pulse`, `floor_reflect`), A07 (`env_fx`), A10 (`court_outline`)

## What it changes
- Keeps the original sculpted seating bowl, crowd silhouettes, `A07` crowd lights, and baked `open_env_lm` lightmap intact while keeping the gameplay court (`A01`–`A05`, `A10`) untouched.
- Removes the old boxy square ceiling rig, 20 spotlight housings/bulbs, central pole, cube jumbotron, and rigid diagonal light sticks (`sec[3]`, `sec[4]`, and the overhead rig triangles in `sec[14]`).
- Adds a slim, 32-segment smooth rounded-rectangle Option A ceiling halo (`Y = 8.98–9.36 m`) with analytical vertex normals, continuous soft-diffused `open_soft_strip` cove lighting + centered neon tube core, 16 rhythmic matte-obsidian bay dividers, soft downward light curtains, and 4 corner-aligned suspension wires.
- Replaces the cube jumbotron with a tapered, chamfered display pod (`Y = 7.18–8.72 m`) tucked cleanly below the halo rim, with `open_screen` panels and an illuminated octagonal detail ring underneath.
- Harmonizes the pit wall light galleries (`open_slats`), stair-aisle strips, pit header hairline (`Y = 3.88 m`), mid-bowl ribbon hairline (`Y = 6.66 m`), and `A09` floor reflections into a unified cyan (`-X`) ↔ amber-orange (`+X`) palette.

## Files
- `environment.glb`, `stadium_fx.glb`, `floor_reflect_env.glb` — Blender / glTF 2.0 assets with `extras.projectArena` material metadata
- `build_arena.py` — reproducible generator script modifying `app/assets_open/environment.mdl` and `floor_reflect_env.mdl`
- `preview_overview.png`, `preview_vr_pov.png` — WebGL renders in Project Arena's shader

Licensed under CC BY 4.0.
