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

## Memory and game state (kind 1)

Halo 1 splits its physical memory into fixed regions. Halo 2 reserves one range instead, 0x61000 to 0x3145000 (Xbox addresses 0x80061000 up), and shares it out in nested stages (`source/cache/physical_memory_map_halo2.c`, from K/src/memory/physical_memory_stages.cpp):
- A stage takes from its bottom (a map's tags) and from its top (fixed allocations).
- Leaving a stage gives both back.
- One title's physical memory is released before the other's is reserved.

The game state (`source/saved games/game_state_halo2.c`) is one 0x3FE000-byte block from the top of the first stage, at 0x82D47000 as on the Xbox. `game_state_malloc` and `game_state_gpu_malloc` in game_state.c take the Halo 2 branch. The sizes of the pieces go into the same CRC-32 the Xbox uses (ours, memory/crc.c). A saved state loads only where its checksum and base address match, because it holds pointers into itself. That's what keeps checkpoints compatible with Kirk's builds.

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

MCC's maps (cache version 13) come next. They'll be read into the same window, with only the three groups MCC lays out differently (phmo, lsnd, char) read field by field into Xbox-shaped copies.
