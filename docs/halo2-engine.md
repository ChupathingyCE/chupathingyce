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

Grep `halo2_engine_active` to find every Halo 2 branch in shared code.

## Cache and tags (kind 1)

`source/cache/cache_files_halo2.c` reads a Halo 2 Xbox map (cache version 8) the way the Xbox does:
- The tag index goes to the bottom of tag memory and the trailing block to its top, at 0x80061000 in the window.
- One structure BSP at a time goes to its own address, between the two.
- Nothing in the tags is rewritten, because the addresses are already right.
- The file stays held read-only in place (`native_file_map`).
- Every table is bounds-checked before it's used.

While a Halo 2 map is loaded, these functions in `source/cache/cache_files.c` take this branch: `tag_get`, `tag_iterator_next`, `tag_index_is_group`, `tag_get_name`, `tag_get_group_tag` and `tag_loaded`.

The test, `tools/test_halo2_engine_tags.py` (with `HALO_H2_XBOX_MAPS`), loads the twelve shipped multiplayer maps into a stand-in window. It checks every tag against the native tag core (docs/halo2-native.md) byte for byte. It also follows each structure's collision BSP through the window's own pointers.

MCC's maps (cache version 13) come next. They'll be read into the same window, with only the three groups MCC lays out differently (phmo, lsnd, char) read field by field into Xbox-shaped copies.

## Physics (kind 2)

`port/common/halo2/physics/` is the seam between Halo 2's game code and Rukus. It answers what Bungie's code asks of its physics library: a world per structure BSP with the level as one fixed body, the game's collision filter, bodies from a physics model, queries, phantoms and joints. It's written from the game side of Kirk's decomp only (K/src/physics/ and the files that call the `physlib_*` functions). Its README says what it covers and what's still to come.

The test, `tools/test_halo2_physics.py`, builds the seam with Rukus alone. With `HALO_H2_XBOX_MAPS`, it also casts rays against shipped levels' collision BSPs and checks them against a plain polygon test.
