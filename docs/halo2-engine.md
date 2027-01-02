# Halo 2 in the engine

Halo 2 is coming into Chupathingy's own engine as extensions to it. It's title-gated: with no Halo 2 map loaded, Halo 1 runs byte for byte as before. This is work in progress on a local branch. Nothing here is playable yet.

The source is Kirk's Halo 2 decomp: kirklandsig/halo2-decompiled at commit 3768648 (GPL-3.0-or-later; CC0 before 2026-10-27), by kirklandsig and contributors. We never use its physics library. Rukus replaces it.

## The memory model

Halo 2 is laid out the way Halo 1 is in the 64-bit builds (cseries/xbox_address.h):
- Its data keeps the Xbox's layout: tag data, game state and resources.
- That data lives in the one 4 GB window reserved at start-up, where Xbox address X is the window's base plus X.
- Pointers inside that data are `XPTR` fields (32-bit Xbox addresses), read through `xbox_pointer()`.
- Everything else uses ordinary 64-bit pointers.

## How the code comes in

Halo 2 grew out of Halo 1's code, so each system is one of three kinds:
1. **The same system.** Our code, plus Halo 2 branches under `#ifdef HALO_HALO2` and `if (halo2_engine_active())`. Each branch cites Kirk's file and retail address.
2. **New in Halo 2.** New files in our tree. Each area gets its own folder, README and test.
3. **Too different to branch.** A Halo 2 version of the file beside ours, picked by title.

Grep `halo2_engine_active` to find every Halo 2 branch in shared code. It's true while Halo 2 runs, meaning its physical memory is reserved (source/cache/physical_memory_map_halo2.c).

## The program and the main loop (kind 1)

`source/main/main_halo2.c` is Halo 2's program, from K/src/main and K/src/maps:
- **The title switch.** `main_halo2_title_enter` gives back Halo 1's physical memory (`physical_memory_free`) and reserves Halo 2's. `main_halo2_title_leave` does the reverse.
- **Startup.** The program starts in the Xbox's order (K program_initialize). Then the subsystems start: the game's globals (K s_current_game, 0x1200 bytes) come first in the game state, then each row of the subsystem table.
- **The subsystem table.** It has the Xbox's 68 rows in the Xbox's order, each named after its first function. A row with no system yet is empty. Each Halo 2 system that comes over fills its own row. The row order decides a saved game's layout, so rows never move.
- **A map.** It loads in its own stage (K main_load_from_options, main_start_loaded_map). The options are applied, every row's map_begin runs, and the starting section loads. Unloading reverses this and gives the stage back.
- **A tick** (K game_loop_tick). For now it only counts game time. K game_loop_tick_update's systems join in its order as they come over.

Run it headless with `HALO_H2_ENGINE=lockout` (a map in the data folder's maps_halo2_xbox, or an Xbox path) and `HALO_H2_ENGINE_TICKS=900`. It runs before Halo 1's shell starts and exits when done. `tools/test_halo2_engine_main.py` runs Lockout, the tutorial and the main menu this way.

## Data arrays and the rows' storage (kind 1)

`source/memory/data_halo2.c` holds Halo 2's data arrays (K record pools). Each has a 0x4C-byte header whose pointers are Xbox addresses. Its records and used-bits sit in one block of the game state, and salts start from the first two letters of the array's name. Halo 1's arrays (`source/memory/data.c`) have another header and stay as they are.

`source/main/main_halo2_storage.c` holds the rows whose systems aren't here yet but whose game-state blocks are. Each row takes the Xbox's block, of the Xbox's size, in the Xbox's order, and sets what the Xbox sets when it takes it. That keeps a saved game's layout and checksum converging on Kirk's. A system that comes over moves its row's function into its own file and keeps the block. The headless run logs the bytes taken, and `tools/test_halo2_engine_main.py` checks the sum.

## Objects and the rest of the game state (kind 1)

Every row of the subsystem table now takes its game-state blocks in the Xbox's order and size, so a saved game's layout and checksum follow Kirk's build. The objects' row (27) has its own file, `source/objects/objects_halo2.c`: the widgets and their pools, the device groups, the lights and their partition, the objects' array, their memory (a loop allocator), the object globals and names, and the two object partitions. `source/memory/loop_allocator_halo2.c` and `source/structures/cluster_partitions_halo2.c` sit beside Halo 1's versions, with the Xbox's headers. The other rows (28 to 66) keep their blocks in `source/main/main_halo2_storage.c` until their systems come over.

`tools/test_halo2_engine_main.py` lists the Xbox's blocks in order and checks the bytes taken, the video part and the checksum against that list. Some sizes come from the layout of Kirk's structs because he has no size check for them: the carrier list, kill volumes, bloom settings and overrides, the decal cache's table, looping sound globals, rumble, camera effects, the AI's joint states and joint command scripts.

### Placing the map's objects

When a map starts, the engine makes the scenario's placements into objects the way the Xbox does (`source/objects/object_placement_halo2.c`, from K/src/maps/scenario_object_placement.cpp). The first pass, at the map's start, places the named and persistent placements and those not tied to one section. The second, when a section of the level loads, places the rest of that section's placements. Each object gets its memory in the objects' loop allocator, with its blocks sized as the Xbox sizes them (`object_halo2_new` in objects_halo2.c, from K object_new_from_placement): attachments, damage regions, tints, node matrices, region permutations, orientations and the animation state. The object reads its definitions through S3's definitions (port/common/halo2/definitions, with the model tag in `model_definitions_halo2.h`).

Each type's own creation (its callbacks, variants, tints, bounds, clusters, physics bodies, widgets and effects) comes with its system. Until then an object holds its identity, its transform, its flags and its empty blocks. The physics check during creation only counts objects against the Xbox's 512 components while the level's physics world isn't running (physics_halo2.h, S6's seam). Hiding and restoring objects on a section change comes with object activation.

The headless run logs what it placed, by type, against the scenario's placements. `tools/test_halo2_engine_objects.py` reads the same map file with no engine code and works out which placements the Xbox makes into objects. It checks Lockout (5 scenery, 4 sound scenery, 15 crates: its weapons and vehicles come from the game engine), the tutorial and the menu, with no creation failing.

## Scripts (kind 1)

Halo 2's scripts run in `source/hs/hs_runtime_halo2.c`, beside Halo 1's runtime (the same lineage, with another thread layout). It is the subsystem table's row 53 (K hs_init), and the tick runs the scheduler where the Xbox does, after the game engine and before the objects. The threads (0x418 bytes each), the globals' slots and the object lists are the Xbox's records in the game state, their frame pointers Xbox addresses, so a saved game's scripts read in Kirk's builds and ours. The scenario's scripts, globals and compiled nodes are read in place (`port/common/halo2/definitions/hs_definitions_halo2.h`).

When a map starts, one thread works out the globals' first values in order, and then each startup, dormant and continuous script gets a thread. Command scripts wait for the AI. The special forms (begin, if, set, and, or, the arithmetic and comparisons, sleep, sleep_until, sleep_forever, wake) and the built-ins whose systems are here (not, pin, print, the 297 that do nothing, the object lists, random numbers, the difficulty) run as Kirk has them.

The function table has the Xbox's 911 slots (`source/hs/hs_tables_halo2.c`, written by `tools/halo2_hs_tables.py` from Kirk's table: each slot's result, parameters and the name of his evaluator). A slot whose system isn't here yet (AI, sound, the HUD, cinematics, devices, the player's input) runs a counted "not yet" stub. It evaluates the arguments as the Xbox does, logs the function's name once, and returns its type's empty value (false, 0 or NONE). The scripts keep running: a wait on a stubbed condition keeps polling. As a system comes over, its functions are bound to real evaluators in the runtime's table by the name of Kirk's.

The headless run logs the runtime's state after its ticks: each thread's script and sleep, each global's value, and the stubbed calls by function. `tools/test_halo2_engine_scripts.py` reads the same map with no engine code. On the tutorial it checks the threads, each global's first value (worked out from its initializer), the course of 900 ticks (mission_01a wakes training_fade, which ends; the mission waits on the player), the stub counts and a second run's lines. It also checks that the introduction's cinematic script runs to its end and that Lockout, which has no scripts, runs as before.
### Objects in the world and their physics

While a section of the level is loaded, objects find their cluster through the section's tree (`objects_halo2_enter_structure_bsp`, K object_attachment.cpp). They become active when that cluster is active. Until players and their views come over, the headless run treats every cluster as active. The tick runs the objects' passes before and after physics (K object_lifecycle.cpp).

`source/physics/physlib_halo2.c` is the game's physics layer over S6's seam (K/src/physics, never the library):
- one world for each loaded section, with the level's collision BSP (row 59);
- a component for each crate or machine, with its bodies from the physics model's spheres, pills, boxes, hulls and lists;
- the step, and each object's motion copied back from its bodies.

A crate placed at rest starts asleep, as on the Xbox. That's why the seam gained `halo2_physics_body_sleep`. The inner layout of a box or hull is the library's. The offsets used here were measured from the maps' own data, and the file's header lists them.

`tools/test_halo2_engine_objects.py` runs Lockout's 15 crates (14 solid bodies; one is only phantoms). Left alone, they stay where they were placed. Lifted one world unit and woken (`HALO_H2_ENGINE_WAKE`, `HALO_H2_ENGINE_LIFT`), they fall back and settle, asleep. Both runs hash the same twice. Not yet ported:
- phantoms;
- joints and node groups;
- the nodes' poses;
- contacts and materials;
- the cluster refresh after a move;
- bipeds, vehicles and creatures.

Each type's own creation, placement and update run through `source/objects/object_types_halo2.c` (K object_dispatch.cpp and the types' files):
- scenery (scenery.cpp): the physics scenery map and the pathfinding policy;
- crates (crates.cpp): skipping damage traces, and staying awake while they move;
- sound scenery (sound_emitter.cpp): no shadow, and the placement's sound settings.

The other types come with their systems.

On a multiplayer map, `source/game/game_engine_items_halo2.c` runs the map's items and the player's start (K game_engine_shared_rules.cpp, K/src/players):
- Each netgame equipment placement for the game type is checked once a second, on its own tick.
- An empty placement, or one whose object was taken, moved or destroyed, waits its respawn time. Then its collection draws a new weapon, piece of equipment or vehicle, on the game's shared seed.
- The one player's biped, the globals' multiplayer model, is placed at the best-scoring starting location.

Until the game engines come over, the headless run plays the game type named by `HALO_H2_ENGINE_GAME_TYPE` (Slayer by default), with the map's default options. On Lockout that gives 14 weapons and 16 pieces of equipment. Not yet ported:
- the variants' swaps;
- vehicles' abandonment;
- spawn influences and the spawn point's room test;
- the player's record, team, colors and starting equipment;
- bipeds' bodies.
The functions over the game's systems are in `source/hs/hs_functions_halo2.c`: the players' (their units as a list, whether the first local player looks up or down, the switches over control, look and the forced look), the game's (shared campaign, the script flag) and the cinematics'. A test that needs a player's unit (its facing, its look vector) waits on the units: it's counted and gives false or 0. No player has a unit in a headless run yet.

The cinematic state is `source/hs/cinematics_halo2.c`, in the Xbox's records in the game state: the cutscene (playing, the letterbox and its second-long fade, the revert switches, four title slots, the subtitle), the screen's fade to or from a color, and the scripted camera (who has the local cameras, its mode, its ticks, the field of view's change). The camera, camera effects and cutscene rows now have their map callbacks (K camera_modes_reset, camera_clear_map_state, camera_effects_initialize, cutscene_state_reset and stop), and the tick runs K cutscene_update and the scripted camera's count down. Only the state is here: drawing the bars, titles and fade, and the view from the scripted camera, is the renderer's. What else a cutscene's start switches is done where its record is in the game state (the objects' final pose and sound curves, the players' control, the AI's speech, bloom, the looping sounds' details), and deleting the projectiles waits on them (counted).

The headless run logs the runtime's state after its ticks: each thread's script and sleep, each global's value, and the stubbed calls by function. `tools/test_halo2_engine_scripts.py` reads the same map with no engine code. On the tutorial it checks the threads, each global's first value (worked out from its initializer), the course of 900 ticks (mission_01a wakes training_fade, which ends; the mission waits on the player), the stub counts and a second run's lines. It also checks that the introduction's cinematic script runs to its end and that Lockout, which has no scripts, runs as before. The "halo2 cinematics:" lines give the cinematic state, which the test checks against what the scripts do: the tutorial ends its cutscene, gives the camera back and fades from white, and the introduction's cutscene is still playing on the scripted camera.

## Memory and game state (kind 1)

Halo 1 splits its physical memory into fixed regions. Halo 2 reserves one range instead, 0x61000 to 0x3145000 (Xbox addresses 0x80061000 up), and shares it out in nested stages (`source/cache/physical_memory_map_halo2.c`, from K/src/memory/physical_memory_stages.cpp):
- A stage takes from its bottom (a map's tags) and from its top (fixed allocations).
- Leaving a stage gives both back.
- One title's physical memory is released before the other's is reserved.

The game state (`source/saved games/game_state_halo2.c`) is one 0x3FE000-byte block from the top of the first stage, at 0x82D47000 as on the Xbox. `game_state_malloc` and `game_state_gpu_malloc` in game_state.c take the Halo 2 branch. The allocator's word holds retail's table address, 0x453498, and is written again after every load, as in Kirk's builds. Nothing calls through it. The sizes of the pieces go into the same CRC-32 the Xbox uses (ours, memory/crc.c). A saved state loads only where its checksum and base address match, because it holds pointers into itself. That's what keeps checkpoints compatible with Kirk's builds.

`tools/test_halo2_engine_memory.py` checks the stages, the game state's address and checksum, and a checkpoint round trip (no maps needed).

## Cache and tags (kind 1)

`source/cache/cache_files_halo2.c` reads a Halo 2 Xbox map (cache version 8) the way the Xbox does:
- Tag memory comes from the bottom of the map's stage, at 0x80061000 in the window. The tag index goes to its bottom and the trailing block to its top.
- One structure BSP at a time goes to its own address, between the two.
- Nothing in the tags is rewritten, because the addresses are already right.
- The file stays held read-only in place (`native_file_map`).
- Every table is bounds-checked before it's used.

While a Halo 2 map is loaded, these functions in `source/cache/cache_files.c` take this branch: `tag_get`, `tag_iterator_next`, `tag_index_is_group`, `tag_get_name`, `tag_get_group_tag` and `tag_loaded`.

The test, `tools/test_halo2_engine_tags.py` (with `HALO_H2_XBOX_MAPS`), loads the twelve shipped multiplayer maps into a stand-in window. It checks every tag against the native tag core (docs/halo2-native.md) byte for byte. It also follows each structure's collision BSP through the window's own pointers.

## MCC's maps (kind 2: port/common/halo2/mcc)

MCC's Halo 2 maps (cache version 13) open the way an Xbox map does. They're read as MCC keeps them, never rebuilt into Xbox maps (port/common/halo2/mcc/README.md):
- The image is inflated from its chunks, and each file's tags go in the window at the addresses their own pointers name. A multiplayer map's start at 0x03200000 and shared.map's at 0, so every pointer is right as it is.
- The index the game reads is made in the Xbox's layout in a slice at tag memory (0x80061000), as Halo 1's MCC support does for its maps.
- The groups MCC lays out differently are read field by field into Xbox-shaped copies in the slice: phmo, lsnd, char, matg's sound globals, hudg's hints and sncl's classes. The README lists the others found, and the slice that will read each.
- `cache_files_halo2_load_map` takes either kind of map. `tag_get` and the rest work the same on both.

The test, `tools/test_halo2_engine_mcc.py` (with `HALO_H2_MCC_MAPS`, and `HALO_H2_XBOX_MAPS` for the comparison), loads MCC's 25 multiplayer maps. It checks every tag against the native core and the copies against the Xbox's own tags. Campaign and menu maps come later: their tags' addresses overlap their shared maps'.
MCC's maps (cache version 13) come next. They'll be read into the same window, with only the three groups MCC lays out differently (phmo, lsnd, char) read field by field into Xbox-shaped copies.

## Tag definitions (kind 2)

`port/common/halo2/definitions/` holds the records of Halo 2's tags as the Xbox lays them out: the globals, scenario, object, item, unit, biped, creature and weapon tags, the physics model, and the collision BSP. They keep Kirk's layouts and checks, with `XPTR` pointers, so the engine reads them in place through `tag_get`. Blocks are read with bounds checks against tag memory. The folder's README says where each record comes from and how to test just this piece.

The test, `tools/test_halo2_definitions.py` (with `HALO_H2_XBOX_MAPS`), reads every tag of these groups on the twelve shipped multiplayer maps. It checks their sizes, that every block and pointer stays in tag memory, and fields that have to agree.
## Animations (kind 2)

`source/animations/` holds Kirk's animation code (K/src/animation) beside Halo 1's, which it leaves untouched.
- `animation_graph_halo2.c` finds a clip in a graph ('jmad', whose records are in `animation_definitions_halo2.h`) by mode, weapon class, weapon type and set, using Kirk's "any" fallbacks. It also picks variants, gives a clip's bytes and codec input, and reads the movement each frame stores.
- `animation_cache_halo2.c` reads the Xbox maps' clip data from the graph's resources into 2 KB pages: 4 MB in the shared stage, 3 MB in a campaign's.
- MCC's clips keep their data in their tags. MCC's graphs are read into Xbox-shaped copies (`halo2_mcc_layouts.inc`).
- String ids: Kirk's constants are the Xbox's numbers, and MCC renumbers about half of them. Code that compares a tag's id with one of them uses `string_id_halo2_resolve` (`port/common/halo2/definitions/string_ids_halo2.h`).
- `animation_codecs_halo2.c` decodes a clip's node tracks from Kirk's nine codecs and writes, blends or lays them over a pose (with the parent corrections of the nodes a clip places in object space, and the node maps of inherited graphs). Rotations are normalized exactly, where the Xbox estimates.
- `animation_state_halo2.c` plays the clips on an object (base, slow stride, transition) and samples its pose. A change of set finds the graph's transition clip into it first (Kirk's `transition_find`; a player's unit takes none, as on the Xbox), and moves the root across the gap to the next clip's start.
- The pose blend: a change of mode, set or weapon saves the object's pose and blends from it into the new one over 0.267 s by Kirk's blend counter (`object_halo2_blend_node_orientations` in `object_nodes_halo2.c`, after the type's adjustments); a transition's end does the same. So idle to walking eases in instead of snapping.
- `source/objects/object_nodes_halo2.c` builds each object's node matrices after physics, as Kirk's `object_nodes_build_from_pose`: the default pose, the animation over it, the root below the placement. Other systems read them with `object_halo2_node_matrices_get`; the renderer first calls `object_halo2_nodes_complete_for_rendering` for a model's deferred nodes. Markers (`object_markers_halo2.c`) sit on them.
- `source/units/unit_animation_halo2.c` finds a unit's overlays when its set or weapon changes, as Kirk's `unit_animation_find_overlays`: the raised and lowered aiming grids, the look and the grips. The unit type's pose callback (`unit_animation_halo2_adjust_node_orientations`, dispatched by `object_types_halo2.c`) lays the aiming grid over the pose for the unit's aim, and the look's grid for where it looks relative to that, each faded in by Kirk's blend counters. So a biped's head and weapon hand follow its aim. Weapon fire doesn't read this: it stays on Kirk's own path.
- The tests: `tools/test_halo2_animation.py` reads every graph on Lockout (Xbox and MCC) and MCC's 01b against a Python reader of the map files. It also decodes every clip at five frames against `tools/halo2_animation_reference.py`, a Python decoder written from the formats. `tools/test_halo2_engine_animation.py` rebuilds Lockout's player's node matrices from the map's tags each tick. `tools/test_halo2_string_ids.py` checks the resolver.

## Physics (kind 2)

`port/common/halo2/physics/` is the seam between Halo 2's game code and Rukus. It answers what Bungie's code asks of its physics library: a world per structure BSP with the level as one fixed body, the game's collision filter, bodies from a physics model, queries, phantoms and joints. It's written from the game side of Kirk's decomp only (K/src/physics/ and the files that call the `physlib_*` functions). Its README says what it covers and what's still to come.

The test, `tools/test_halo2_physics.py`, builds the seam with Rukus alone. With `HALO_H2_XBOX_MAPS`, it also casts rays against shipped levels' collision BSPs and checks them against a plain polygon test.

## Network (kind 3: port/common/halo2/net)

Halo 2's System Link network runs beside Halo 1's, never inside it. Halo 1's netcode and its Legacy wire don't change. It has the bit stream and the message codecs, ported from Kirk's decomp with the Xbox's record layouts. The transport endpoints run over the platform's sockets (`port/linux/src/posix.h`), with the packet link and its message gateway on top, and Kirk's connections: one channel to each other machine, whose acknowledgement stream numbers the packets and whose message stream sends lost messages again, in order. A first cut of the session covers host, join and leave, and the synchronous game: the host sends each tick it runs on the channel, and a joined machine runs only the host's ticks. The tick carries every player's action: each machine's players come from the session's roster, a client sends its players' actions, and the host puts them in its ticks with its own. The headless run drives it: `HALO_H2_NET=host` or `join:<address>`. For tests, `HALO_H2_NET_LAB=N` with `HALO_H2_NET_LAB_BASE` makes an instance lab machine 192.0.2.N, on ports of 127.0.0.1 only. A host that leaves hands the session to a peer (Kirk's handoff), and the peers of a host that is lost elect a new one (his election); the new host goes on with the game. The game starts and ends through Kirk's session modes (lobby, start-game, in-game, post-game), with the lobby's countdown and each peer's acknowledgements. The area's README says what is ours until the rest of Kirk's session comes over.

The test, `tools/test_halo2_net.py`, round-trips every message type. It compiles Kirk's own encoders beside ours and compares the bytes, and runs Kirk's streams and ours through the same lossy wire, packet for packet. It also runs two headless instances on Lockout as lab machines. One hosts and the other joins, the two run the same ticks with the same state hash tick for tick, and the joiner leaves, on a clean wire and with 15 percent of the packets lost (`HALO_H2_NET_LAB_LOSS`). A second run gives each machine's player its own scripted input (`HALO_H2_ENGINE_INPUT`): both bipeds walk, and the state, with every object's place, is the same on both machines tick for tick.

### Kirk's PC build (por2)

Kirk's PC port of Halo 2 has no XNet. In its place it puts a protocol of its own, "por2", in front of every datagram: a 60-byte header (the magic `por2`, the kind, the send order, a mark for the machine a datagram is for, the sender's whole title address and the session's key id), the game's ports moved up by a port base (30000 by default, so 31000 to 31006), secure addresses 0.x.y.z for the peers, connections opened by a probe on port 1002, hellos and closes. With `HALO_H2_NET_WIRE=por2` a Halo 2 run speaks it (`port/common/halo2/net/por2/`), so our Halo 2 plays System Link with copies of Kirk's PC build.

- **Credit.** The protocol is Kirk's (kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later), from his `port/online` code and notes. Only the protocol is taken from his `port/` folder, written anew in C. His host-side socket code, voice, accounts and tests, and the rest of his `port/`, are not. Nothing in it comes from the XDK or from how XNet works inside.
- **What interop means.** A Chupathingy machine on por2 finds a session a Kirk copy hosts and joins it, and hosts one that a Kirk copy finds and joins. The session, the messages and the synchronous game are Kirk's game code on both sides, so the game is the same game.
- **What it doesn't do.** Kirk's machines join the way Legacy machines join a Halo 1 game: the game is whole, but Delta's extras are off for the session (no verified names, nameplates or badges; `network_halo2_machine_has_delta_extras` answers no). Delta itself is unchanged. por2 isn't the Xbox's wire, so it doesn't reach a retail console. Like Kirk's, its datagrams aren't signed or encrypted. It's for a home network or this computer, never the internet. It isn't the default: without `HALO_H2_NET_WIRE=por2`, Halo 2 keeps its own transport.
- **Settings.** `HALO_H2_POR2_ADDRESS` (this machine's IPv4 address, 127.0.0.1 by default), `HALO_H2_POR2_PORT_BASE` (30000), `HALO_H2_POR2_BROADCAST` (255.255.255.255), `HALO_H2_POR2_LINK_BASES` (the port bases of other copies on one computer) and `HALO_H2_POR2_TRACE` (every frame, in hex).
- **The test.** `tools/test_halo2_net.py` runs two of our machines on por2 at their own port bases on 127.0.0.1, beside `tools/halo2_por2_peer.py`. That's our own loopback stand-in that speaks por2 from Kirk's notes. It is **not** Kirk's build, which is never built or run here. The stand-in finds the session and opens a connection to the host with por2's probe. The joiner joins and 120 ticks run in lockstep. The stand-in then checks every frame both machines sent and took.

## The AI (kind 3)

Halo 2's AI runs beside Halo 1's, which doesn't change: its own files (`source/ai/ai_*_halo2.c`, `source/game/game_allegiances_halo2.c`), called only from Halo 2's subsystem table and tick. It comes from Kirk's K/src/ai, in pieces:

- `port/common/halo2/definitions/ai_definitions_halo2.h`: the character tag and its blocks, the styles, the globals' AI settings, and the scenario's squads, groups, starting locations, orders and firing positions.
- `source/ai/ai_halo2.c`: the AI's state in the game state at the Xbox's sizes (actors, swarms, squads, groups, props, the globals), the map's reset, the tick, and actors made and freed. The AI is off in multiplayer, as on the Xbox.
- `source/ai/ai_squads_halo2.c`: squads placed from the scenario (K squad_spawn): a starting location for each actor, its unit made as a biped or creature through our objects and units and armed from its character (K actor_initialize_unit_loadout), its team from the squad or the unit, and the squads flagged to spawn at the map's start.
- `source/ai/ai_actors_halo2.c`: each tick, five sight checks through the level's collision (K actor_perception's ranges and notice times), a target, and the behavior root: idle, combat, and the ranged attack (Kirk's start, move, tick and control; ours for the aim and the bursts). Its controls go to the unit as a player's would. An empty vehicle is no one's enemy (K clump_score_prop_candidate).
- `source/ai/ai_firing_positions_halo2.c`: the firing positions (K fighting_places): the owners' table in the game state, the four each actor remembers, the squad's areas from its order or its starting zone, the search's candidates, the combat search's scoring rules, the ranking (K c_array_sorter::sort_4byte), each candidate's view of the target in rank order (K ai_rate_line_of_sight), and the winner claimed and made the movement goal. The squads get their own orders when they spawn (K squad_set_orders).
- `source/ai/ai_path_halo2.c`: the path search over the level's sectors (K path.cpp and path_search_heap.cpp: the open nodes by estimated cost, the link exclusions a retry leaves out, the route rebuilt and smoothed round corners to four steps), the sector under a point (the 2D trees, the owners of objects' and instances' sectors), the traces across sectors, the distance estimates firing positions are ranked by, an actor's and a target's path location, the search's settings from the character and the order, and the node bindings that carry path points on lifts and doors (K path_bind_objects_to_bsp, path_rebuild_node_bindings). Ours for now: no obstacle detours (a route is the smoothed steps, as for an actor that ignores obstacles), no jumps between two bindings (the ballistic test), climbs and vertical moves start without their animations, breakable surfaces count as intact, a biped's ground is probed when its location is refreshed (our bipeds keep no collision surface), and the collision trace has no objects yet.
- `source/ai/ai_movement_halo2.c`: the movement goal, the route, the route followed step by step and a walking biped's steering (facing thresholds, the walking axis from the aim, braking, the throttle, getting stuck), and the path turns shared by the actors (K actor_schedule_periodic_updates).
- `source/ai/ai_scripts_halo2.c`: the scripts' AI functions (ai_place, ai_place counted, the unit lookups, alliances, enable and grenades).

The headless run takes `HALO_H2_ENGINE_AI_PLACE=name[:team],...` to place squads (the team an override, for encounters on maps without them), `HALO_H2_ENGINE_AI_SQUADS=1` to list the scenario's squads, and `HALO_H2_ENGINE_AI_TRACE=<file>` for a line per awake actor per tick (behavior, target, alertness, fire state, position, weapon, rounds, vitality, movement goal, claimed firing position, route and destination), then each projectile in flight and the shot and hit totals, ending with its count and hash. `ally=A-B` in the place list makes the alliance a script's ai_allegiance would. The test, `tools/test_halo2_engine_ai.py`, places squads on 01a_tutorial and, with `HALO_H2_MCC_MAPS`, a fight on 01b_spacestation's atrium through the weapons, the empty turret that no one targets, and the firing positions claimed and walked to, the path searches and their routes, and checks that two runs trace the same.

Not yet: sight through objects and fog (the level's collision only, so actors shoot at crates in the way), the obstacle detours, cover, the clumps and their firing lines, the groups' orders, the idle gaze, vehicles, swarms, flight, dialogue and the rest of the behavior tree. On 01b the balcony grunts' positions aren't ground points (flag 0x40), so a walking grunt can't take them, as in Kirk's code.

## Sound (kind 1)

Halo 2's sound plays through our mixer (`port/linux/src/dsound_sdl.c`), the same one Halo 1 uses, so there's one audio system. The mixer gives the Xbox's DirectSound streams, and a stream takes Xbox ADPCM packets, so a sound's samples go from the map to the mixer as the Xbox sent them.
- `port/common/halo2/definitions/sound_definitions_halo2.h`: the sound tags (snd!, the sound globals ugh!, lsnd, sncl) and a structure's background sounds.
- `source/cache/page_cache_halo2.c`: Kirk's page cache allocator, which the Xbox's caches share.
- `source/sound/sound_cache_halo2.c`: the sound cache, 192 pages of 16 KB (3 MB) from the top of Halo 2's memory, taken in the program's start after the game state. It reads a chunk from the map or from mainmenu.map, shared.map or single_player_shared.map beside it. The top two bits of the chunk's location say which.
- `source/sound/sound_tags_halo2.c`: a sound's pitch ranges, permutations and chunks, with bounds checks, and a permutation decoded through the cache.
- `source/sound/sound_halo2.c`: the system's frame in the Xbox's order. It starts in the program's start and in its row of the subsystem table (44), resets for each map and updates once a frame: the clock, the classes' fades, the listeners, the game's looping sounds, the voices' chunks, the playbacks, the voices' assignment and their output.
- `source/sound/sound_playback_halo2.c`: Kirk's playbacks and voices. A sound starts only if it passes the random skip, a listener can hear it (the loudness at its distance) and its rate limit lets it. It then takes a voice of its kind (36 mono, 36 stereo, 1 WMA): a free one, or one a lower priority sound holds, or it waits or stops by its class. Its gain comes from the class, the playback parameters, the class's fade and the ducking, and its distance falloff and pan are Kirk's. They go into the mixer's gain, position and pitch.
- `source/sound/sound_impulse_halo2.c`: the scripts' sounds played once (16 slots, each keeping its permutation and its start), the permutation history that keeps a class from repeating itself, and its timers, which the campaign counts down every 56.25 seconds. It also has the classes' fades by name. A multiplayer map fades every class in from silence over two seconds, as the Xbox does.
- `source/sound/looping_sounds_halo2.c`: looping sounds. A track plays its start sound, then its loop a permutation after another, then its end sound when the loop is asked to stop. A loop's details play now and then around the listener. The listener's cluster picks its background sounds through the level's portal paths: the two nearest, with Kirk's gains by path length and portal, and their fades. The scripts start and stop loops by tag.
- `source/sound/sound_wma_halo2.c`: WMA on the Xbox's maps (the announcer in each language, the menu's music). Each permutation's chunk is a whole ASF file. It decodes straight to PCM through our decoders and plays on a PCM stream, as MCC's sounds do. Every one of Lockout's 485 gives exactly the frames its ASF header says. The tags' durations are Kirk's formula on the ASF file's size, not the play length, and the scripts' timings keep them, as the Xbox does.

- `source/sound/sound_mcc_halo2.c`: MCC's sounds, read as MCC keeps them. Its snd! (0x1C) names its file's gestalt (ugh!), and the chunks lie in the sounds_*.dat files beside the map (the remastered sounds in sounds_remastered.dat). A permutation decodes straight to 16-bit PCM at its own rate and channels, through our decoders (`port/linux/game/halo2/h2_sound_codec.c`: Opus, Xbox ADPCM, WMA). It plays on a PCM stream of the same mixer. Nothing is converted to another codec, so nothing is lost on the way.

A voice's source is one of two: the Xbox's ADPCM chunks, straight from the cache, or PCM in packets (MCC's sounds and the Xbox's WMA). The mixer and everything after it are the same for both.

The scripts' sound functions are bound: sound_preload, sound_impulse_start and its family, the time left, sound_impulse_stop, looping_sound_start, _stop and _fadeout, and the classes' gains and ducking.

Not here yet, each with its system: the effects (reverb, filters, obstruction through the portals), Doppler, a sound's facing and markers (an object's sound plays at its center, and a loop stays where its object was), the alternate tracks and the controllers of looping sounds, the shared and object loops, the camera as the listener (the player's unit or the start location stands in), and MCC's classes, bounds and rate limits (defaults stand in). MCC's sounds decode as a loop starts, into host memory, not the 3 MB cache. The native path still calls the Ark mode's decoders (`h2_sound_codec.c`).

The headless run plays sound with `HALO_H2_ENGINE_SOUND=1`. `HALO_H2_ENGINE_SOUND_CHECK=1` on an MCC map decodes every permutation of every sound and logs how many give the frames their tags say. On an Xbox map it does the same for the WMA sounds. `HALO_H2_ENGINE_SOUND_IMPULSE=<sound>@<tick>` plays a sound once and `HALO_H2_ENGINE_SOUND_LOOP=<looping sound>@<tick>` starts a loop, as a script would. The ticks then run in real time, at a frame a tick. `HALO_H2_ENGINE_SOUND_WAV=d:\<path>` records the mixer to `<path>-final.wav` (and `-dry`, `-reverb`) in the data folder.

The test, `tools/test_halo2_sound.py` (with `HALO_H2_XBOX_MAPS`), checks the sound records on the twelve multiplayer maps. It reads and decodes every packed sound through the cache and checks a few of Lockout's levels against a decoder written in Python. It also plays Lockout's ambience through the built game and checks the recording: the fade in, then no gap. It plays a sound once over it, checks every WMA sound on Lockout, plays the announcer, and plays the main menu's music. With `HALO_H2_MCC_MAPS`, it does the same on MCC's Lockout after decoding all its sounds.
