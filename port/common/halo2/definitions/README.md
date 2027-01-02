# Halo 2 tag definitions

The records of Halo 2's tags, as the Xbox lays them out in a map. A Halo 2 map sits in the Xbox window at its own addresses (`source/cache/cache_files_halo2.c`), so the engine reads these records in place through `tag_get`, the same way Halo 1's are read. Nothing is copied or converted.

This is a kind-2 area (docs/halo2-engine.md): new in Halo 2, in its own folder. It's title-gated: everything compiles only with `--halo2` (`HALO_HALO2`).

## What's here

| Header | Tags | Kirk files (kirklandsig/halo2-decompiled 3768648) |
|---|---|---|
| `tag_links_halo2.h` | references, blocks, layout checks | K/include/maps/tag_links.h, K/include/base/layout_checks.h |
| `object_definitions_halo2.h` | obje, item, unit, bipd, crea | K/include/objects/object_tag_definitions.h, object_kinds.h, object_attachment.h, K/include/characters/units.h |
| `weapon_definitions_halo2.h` | weap | K/include/weapons/weapon_definition.h |
| `vehicle_definitions_halo2.h` | vehi (controls, gears, hover and friction points, contact geometry) | K/include/vehicles/vehicle_tag_definition.h, vehicle_ground_forces.h, K/src/vehicles/vehicles.cpp (the gear) |
| `scenario_definitions_halo2.h` | scnr | K/include/main/globals.h, K/include/maps/scenario_object_placement.h, K/include/characters/unit_object_type.h, K/src/objects/scenery.cpp, K/src/weapons/weapons.cpp, K/src/game_rules/game_engine_shared_rules.cpp |
| `globals_definitions_halo2.h` | matg | K/include/main/globals.h |
| `physics_model_definitions_halo2.h` | phmo | K/include/physics/physics_model_blocks.h, physics_model_body_assembly.h, physlib_components.h, physics_part_tables.h, shape_child_list.h, tag_shape_tree.h, shape_contact_listener.h, physlib_component_constraints.h, K/src/physics/physics_model_shapes.cpp, physics_model_blocks.cpp |
| `collision_bsp_definitions_halo2.h` | sbsp's collision BSP | K/include/maps/structure_geometry.h, K/include/physics/collision_shape_construction.h, collision_bsp_queries.h, collision_bsp2d.h |
| `sound_definitions_halo2.h` | snd!, ugh! (the sound globals: pitch ranges, permutations, chunks), lsnd, sncl, sbsp's background sounds and sound environments | K/include/sound/sound_definition_records.h, sound_cache.h, sound_class_definitions.h, looping_sounds.h, sound_playback_lookup.h, sound_animation_data.h, sound_portal_paths.h, K/include/main/globals.h |
| `hs_definitions_halo2.h` | scnr's scripts, globals and expression nodes; the script types | K/include/scripts/hs.h, K/include/scripts/hs_scheduler.h |
| `ai_definitions_halo2.h` | char (general, vitality, perception, movement, weapon and grenade settings, variants), styl, matg's AI settings, scnr's squads, starting locations, squad groups, orders and firing zones | K/include/ai/character_tag_accessors.h, K/include/ai/squads/scenario_squads.h, actor_styles.h, K/include/ai/ai_globals_definition.h, K/include/ai/fighting_places/firing_position_ownership.h |
| `ui_definitions_halo2.h` | wgit (screens, panes, lists, texts, buttons, bitmaps, models, emblems, grids), skin, wigl (the interface globals: animations, widget sets, dialogs, title sets), wgtz (the shared globals), matg's interface tags | K/include/menus_and_screens/screen_widgets.h, ui_widget_base.h, window_channels.h, ui_definition.h, ui_drawing_and_resources.h, screen_ids.h |
| `hud_definitions_halo2.h` | nhdt (the new HUD's layouts: bitmap, text and overlay widgets, their conditions and transforms), hudg (the HUD globals, warning icons, hint panels) | K/include/menus_and_screens/hud/hud_widgets.h, K/src/menus_and_screens/hud/new_hud_widget_layout.cpp, K/include/main/globals.h |
| `text_definitions_halo2.h` | unic (string lists), matg's string tables (one a language), and the font files' header and characters (fonts are files beside the maps, not tags) | K/include/menus_and_screens/text/localized_string_tables.h, localized_string_table_records.h, languages.h, font_loading.h, font_cache_characters.h |
| `effect_definitions_halo2.h` | effe (events, parts, accelerations, particle systems and their emitters), prt3 and PRTM (the parts the game reads), pmov (the motion rules), weat (particle volumes, fog banks, the wind), sbsp's weather palette and exclusions | K/include/effects/effects.h, particle_records.h, particle_properties.h, particle_tag_views.h, K/src/effects/particle_motion_rules.cpp, K/include/rendering/weather_particles.h, K/include/main/globals.h |
| `pathfinding_definitions_halo2.h` | sbsp +0xC4, the pathfinding data: sectors, edges, the 2D trees that find a sector on a surface, vertices, the owners of sectors (placed objects and instances, their node bindings) and links (jumps, climbs, vertical moves) | K/include/ai/movement/pathfinding_surfaces.h, path_transitions.h, pathfinding_object_owners.h, K/src/ai/movement/pathfinding_surfaces.cpp, K/include/main/globals.h |

Each file cites its Kirk sources and keeps his comments and his size and offset checks. Kirk's game code is the only source. His physics library (`src/physics_library`, `include/physics_library`) is never read: where a shape's inner bytes are only that library's layout, they stay unnamed.

## How the records read

- Pointers inside a record are `XPTR` fields: 32-bit Xbox addresses, as in Halo 1's records (`cseries/xbox_address.h`).
- A block is `struct tag_block_halo2` (count, address). Read an element with `TAG_BLOCK_HALO2_GET(&block, index, type)`. It gives NULL if the index is out of range or the element isn't inside the map's tag memory.
- Kirk's bit fields are bit numbers here (`_..._bit`), as Halo 1's flags are.

```c
#include "definitions_halo2.h"

struct weapon_definition_halo2 *weapon = tag_get('weap', weapon_index);
struct weapon_barrel_definition_halo2 *barrel =
	TAG_BLOCK_HALO2_GET(&weapon->barrels, 0, struct weapon_barrel_definition_halo2);
```

## Interface

`definitions_halo2.h` is the one header other code includes. It includes the rest and declares:
- `tag_block_halo2_element` and `tag_block_halo2_valid`: blocks, bounds-checked against tag memory;
- `globals_halo2_get` and `scenario_halo2_get`: the loaded map's globals and scenario.

`definitions_halo2.c` is the only unit (`tools/modules.txt`, set `game`). It also makes every build check the records' layouts.

## Build and test just this piece

```sh
python3 -m pytest tools/test_halo2_definitions.py
HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox python3 -m pytest tools/test_halo2_definitions.py
# the menus', HUD's and text's records, on the multiplayer maps and mainmenu.map:
HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox python3 -m pytest tools/test_halo2_ui.py
# the effect, particle, motion and weather records, in the engine on the Xbox and MCC maps:
HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox HALO_H2_MCC_MAPS=~/halo-maps/maps_halo2_mcc python3 -m pytest tools/test_halo2_effects.py
# the sound records, with the sound cache reading and decoding every sound:
HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox python3 -m pytest tools/test_halo2_sound.py
```

The test compiles this folder, the window reader and the native file layer alone, with small stand-ins for the engine's headers (as `tools/test_halo2_engine_tags.py` does). Compiling it checks every layout. With the maps folder, it loads each of the twelve shipped multiplayer maps. It reads every tag of these groups through `tag_get`, and checks:
- each tag's size;
- that every block and pointer stays inside the map's tag memory;
- that fields agree with each other: object types, palettes, a biped's stored cosines and sines, a weapon's barrels and magazines, a physics model's shapes, nodes and joints, and the collision BSP's surfaces, edges and vertices.

## Adding a record

1. Find the record in Kirk's tree at the pinned commit, in game code, and cite its K/ path.
2. Write it in our style: C, a `_halo2` suffix, `XPTR` for pointers, blocks for count and pointer pairs. Keep his comments and his checks (`HALO2_CHECK_SIZE`, `HALO2_CHECK_OFFSET`).
3. Add it to the header for its system, and to the test: its blocks, plus a field or two that has to hold on every map.
