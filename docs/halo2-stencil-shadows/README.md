# Stencil shadows for Halo 2: reference code and findings

This is a hand-over, not a finished feature. The code here is from [Halo 2 Enhanced](https://github.com/Scarlet-Noble/halo2-enhanced),
a fork of [kirklandsig/halo2-decompiled](https://github.com/kirklandsig/halo2-decompiled) (GPL-3.0). It runs there, on that
port's renderer and game code. **It is not built here, not wired into Chupathingy, and has never run in it.**

Where it comes from:

- The code is ours. Much of it was written with an AI assistant and tried in the game by eye, so read it before trusting it.
- Method and several ideas: id Software's released Doom 3 source (GPL-3.0), with thanks.
- We also studied how the pre-release Halo 2 builds do their stencil shadows, and early on we aimed for the same
  behaviour. No code, assets or names from them, or from any other project's reading of them, are here, and the values
  were set by eye in our game. If that history still rules it out for you, close this; no hard feelings.
- It hooks into Kirk's desktop port. Treat it as desktop-only: do not build it into anything that needs his permission
  without asking him.

## What is in the folder

| File | What it does |
|---|---|
| `graphics_stencil_shadows.c` | The renderer side: makes the volumes on worker threads, counts them, darkens, level casters, lamps |
| `graphics_stencil_shadows.h` | What a draw asks of it |
| `stencil_shadow_objects.cpp` | The game side: what casts, from which light, how dark, per-scene rules |
| `stencil_shadows.cpp`, `stencil_shadows.h` | Takes over the console's object shadow passes |

## Kirk's functions in here

`stencil_shadows.cpp` and `stencil_shadow_objects.cpp` contain replacements of these functions from Kirk's decompilation,
started from his code and changed: `first_person_geometry_draw`, `light_allowed_in_view_mode`, `light_gather_visible`, `light_mark_shadow_casters`, `light_render`, `lights_advance_tick`, `object_get_distance_fades`, `object_lighting_for_drawing`, `object_shadow_render`, `object_shadows_are_enabled`, `object_shadows_render`, `shadow_compare_states_end`, `shadow_map_blur`, `visibility_submit_objects`, `visible_part_apply_shader`.
Those parts are his work (GPL-3.0); the rest of the five files is ours, also GPL-3.0-or-later.

## How it works

1. A caster's triangles are kept after the vertex program has posed them, so skinned characters need nothing special.
2. The volume is made on the CPU: the lit triangles, the same moved away from the light, and walls on the open edges. An
   edge gets as many walls as it is left over after its two directions cancel, so the volume is closed even on models with
   holes or loose sheets.
3. It is counted where the depth test **fails**, after our own clip against the near plane (leaving that to the hardware
   gave streaks of light).
4. All volumes stay in the stencil until the pass is over; then what is marked is darkened once. Strongest shadows are drawn
   first and one bit remembers what is already dark, so overlapping shadows do not stack.
5. The level casts too: from the sun, and from lamps, out of its collision mesh.

Settings in the fork: `HALO2_PORT_STENCIL_SHADOWS`, `HALO2_PORT_STENCIL_LEVEL` (the walls), `HALO2_PORT_STENCIL_SUN`
(the sun's shadows from the level, off unless asked: the level keeps its painted light), `HALO2_PORT_SHADOW_THREADS`. All
shadows off is the game as retail.

## Findings that should save you time

About the technique:

- **Jagged edges on a character's own body** are the hardest part. A stencil decides per triangle, the shading per vertex.
  What helped: grow dark ahead of the edge by the angle of the light, and bend the outline that the model shows the light
  into a curve. Casting from the faces turned away looked worse on these low-polygon models. Cass Everitt's "shadowed only
  when two or more volumes deep" rule for faces turned away is a good next thing to try.
- **Volumes that end on the ground** break into fragments on uneven floors when each corner picks its own depth. Doom 3
  runs to infinity or to one flat plane. A flat cap that is surely deep enough is the better rule.
- **Ending volumes is still needed indoors**, or shadows show up on the floor below.
- **Do not let a room-sized object cast**: doors, lifts and large machines lay a solid over their own sides.
- **A character sitting inside scenery** (a drop pod) puts the whole pod in its own shadow unless that case is caught.
- **Infection forms are "creatures"**, which the game gives a round blob and no light of their own. Inside another's shadow
  they went black until they were treated as characters.
- **The cost** is CPU work on silhouettes plus stencil fill. Threads help the first. Lamps that each shadow their own light
  were far more expensive than one darkening pass.

About retail Halo 2's lights:

- One light flag, `0x400000`, makes a light skip characters, vehicles, crates and weapons (all but its carrier). Most gun
  flashes have it. The plasma pistol's does not, which is why only it visibly lights an elite's armour.
- Only three lights per view are at full strength; a new weapon light starts at nothing and climbs, so a short flash can be
  over before it is seen.
- Cairo's rotating alarm lamps are drawn cones with no light at all.
- The elite's shield has no light, hit or broken. The Chief's breaking shield does.
- Maps hold many lamps that exist only to bake the lightmaps. Making them real doubles their light.

## If you port it

The level and object data come through Kirk's lifted structures, so the game side has to be rewritten against your Halo 2
code; the renderer side needs a depth-stencil target and the posed triangles of a draw. A sensible first slice is
characters only, one light, off by default.
