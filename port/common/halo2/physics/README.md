# Halo 2's physics seam

What Bungie's Halo 2 game code asks of its physics library, answered over
[Rukus](../../../third_party/rukus), Chupathingy's physics module (MIT).
Halo 2 was written against a licensed library; Rukus takes its place, and
this folder is the game's side of the line: the game's rules (who meets
whom, which layer a body goes in, gravity, how two materials meet, how a
joint's tag values are read) and the calls into Rukus's C interface.

It is a kind-2 area of the Halo 2 engine work (docs/halo2-engine.md): new
to our engine, with nothing of Halo 1 under it.

## Where it comes from

Kirk's decomp of Halo 2 (kirklandsig/halo2-decompiled, commit 3768648),
the game side only:

- `K/src/physics/` (Bungie's physics layer): physlib_world_creation.cpp
  (the filter table), physlib_bsp_lifecycle.cpp and
  physlib_bsp_rigid_body.cpp (one world per structure, the level as one
  fixed body), physlib_bsp_surface_shapes.cpp and
  physlib_bsp_surface_keys.cpp (a surface's polygon, the level keys),
  physlib_world_step.cpp and physlib_components.cpp (the step, gravity and
  the caps), physics_model_body_assembly.cpp,
  physlib_component_body_creation.cpp and physlib_rigid_body_factory.cpp
  (a body's layer, filter group, mass and motion), physlib_material_pair.cpp
  (friction and bounce), physlib_component_constraints.cpp (the joints);
- the 67 game files outside the two physics folders that call the 98
  `physlib_*` functions (objects, characters, vehicles, AI, weapons...),
  read for what they ask.

Each function cites its `@retail` address. **`K/src/physics_library/` and
`K/include/physics_library/` (the library) are never read.** Rukus's own
behavior comes from its docs (BEHAVIOR-H2.md), never from that library.

## The interface

`physics_halo2.h` is the only header the rest of the engine includes from
here. Units are Halo 2's (world units, seconds); the seam converts to
Rukus's metres. It has:

- the world per loaded structure BSP, with the level's collision BSP as
  one fixed mesh body (each triangle keyed as the game keys its surface),
  the game's collision filter over Rukus's 32 layers, the game's gravity
  and caps before each step, and the events after it (contacts with their
  surfaces and speed, sleep and wake, phantoms, removals) plus two
  questions back to the game: is this level surface still there (a broken
  pane), and what material is it;
- bodies from a physics model's parts (spheres, pills, rounded boxes,
  hulls) with the game's layer rule and filter group;
- queries: a segment's first hit, a pill's overlaps ("can I stand here"),
  waking what lies in a box, closest points;
- phantoms (box volumes with enter and leave);
- the six joints from the tag's own values;
- a state hash of every moving body, for replays and tests.

The readers fill its small input structures: the level from the structure
BSP's collision blocks, the parts from a physics model (phmo). The phmo
reader waits on the tag definitions (S3); the level needs only the
element arrays.

## Build and test just this piece

The units are C written as `.cpp`, in the manifest's `halo2-jolt` set:
built with Rukus's callers, with the host's ABI, only in `--halo2` desktop
builds (Rukus is not in the console or server builds).

    python3 -m pytest -q tools/test_halo2_physics.py
    HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox python3 -m pytest -q tools/test_halo2_physics.py

The first compiles the seam and a harness with Rukus alone (Rukus's
objects from a desktop build's tree when there is one, else compiled
there) and checks the filter, the layers, rays on a small level, a crate
drop with a state hash, a phantom's enter and leave, a broken surface and
a hinge. The second also reads shipped levels into the Xbox window with
S1's reader (source/cache/cache_files_halo2.c) and checks rays against a
plain polygon test, and a crate drop's hash there.

## Not yet (what the game still needs)

- The component layer itself (Kirk's `s_physlib_component` per object and
  the 98 calls over these functions) comes with the objects (S5).
- Instances, scenery and objects' collision models in the level's shape
  (level keys of kinds 2 to 5): only structure surfaces so far.
- Vehicles' forces stay in Kirk's vehicles/ code, over these bodies.
- Measured against the original: drag against Rukus's damping, joint
  strengths' units, and the ragdoll joint's axes (Rukus docs, "to
  measure").
