# MCC's Halo 2 maps in the engine

This area reads MCC's Halo 2 maps (cache version 13) into the Halo 2 engine the way an Xbox map is read. We add support for MCC's files; we don't convert them to Xbox maps. It's work in progress on a local branch (docs/halo2-engine.md).

## What it does

An Xbox map's tags sit at their own addresses in the Xbox window, so every pointer in them is right as it is (`source/cache/cache_files_halo2.c`). An MCC map gets the same treatment:

- **The image.** MCC's file is a 0x380-byte header, then an image that's stored whole or deflated in 256 KB chunks. `native_pages` inflates it (port/common/native).
- **The tags, at their own addresses.** Every pointer in MCC's tags is an address in its file's own space, where the tag index sits at the header's word at +0x2D0. The multiplayer maps' tags start at 0x03200000, and shared.map's start at 0. Each file's tags are copied into the window at those addresses, so tag data and block pointers read as they are.
- **shared.map beside the map.** Every MCC map lists every tag of the game (23,131). A tag the map lists without data is shared.map's, with the same index and datum.
- **The index the game reads, in the Xbox's layout.** The tags header, the group table and one 16-byte instance per tag go in a slice at the Xbox's tag memory (0x80061000, the bottom of the map's memory stage). Each instance's address is the tag's own in the window. Halo 1's MCC support (`port/common/mcc/game/mcc_cache.c`, `mcc_runtime`) does the same for its maps.
- **Groups MCC lays out differently.** These are read field by field into Xbox-shaped copies in the slice, and their instances point at the copies (`halo2_mcc_layouts.c`). A block whose elements are laid out alike keeps pointing into MCC's own data.
- **Structures.** MCC keeps every structure BSP as a tag with data. Until its structure is loaded, a structure's and its lightmap's tags have no data, as on the Xbox. Loading one writes the header the Xbox reads at the block's start into the slice.

The files:

| File | What |
|---|---|
| `halo2_mcc.h` | the interface: the only header the rest of the engine includes |
| `halo2_mcc_map.c` | the files, the window placement, the slice's index, names, string ids, raw resource reads |
| `halo2_mcc_layouts.c` | the copies for the groups laid out differently |
| `halo2_mcc_layouts.inc` | the tables this area found (our native core's are in `port/linux/game/halo2/h2_xbox_tags.inc`) |

The platform gives the window's pages: `halo2_mcc_memory_reserve` in `port/common/mcc/host/mcc_memory.c`, below Custom Edition's tag cache (0x40440000) and the heap (0x42000000). It's 64-bit builds only.

## Where it comes from

- Our own readers: the native tag core (`port/linux/game/halo2/h2_tags.c`) and its storage rules (`h2_map_storage.h`), and its Xbox-to-MCC tables (`h2_xbox_tags.inc`), read the other way. Halo 1's `mcc_runtime` is the pattern.
- Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later) for the Xbox-side records and the definitions' sizes and offsets: K/include/maps/map_tags_and_load_progress.h, K/include/main/globals.h, K/include/sound/sound_class_definitions.h, K/include/objects/object_tag_definitions.h, K/include/physics/physics_model_blocks.h.
- The layouts were found by comparing the same tags of the twelve Xbox multiplayer maps and MCC's, word by word. A word counts as the same when both are equal, both are pointers inside their tag, both are datums naming the same tag, or both are string ids with the same text. Nothing of MCC's programs, the XDK, OpenCE, OpenH2 or Project Reclaimer is in it.

## The groups

Read into Xbox-shaped copies:

| Group | What differs (the Xbox's size, MCC's) |
|---|---|
| phmo | rigid bodies, spheres, pills, boxes, polyhedra, lists, list shapes, MOPP trees: MCC's havok headers are 32 bytes where the Xbox's are 16 |
| lsnd | the root, 0x2C and 0x34: MCC puts a tag reference in front |
| char | the root, 0xEC and 0x104: MCC's goes on past the Xbox's |
| matg | the sound globals (0xC0), 0x24 and 0x2C: a tag reference in front |
| hudg | the player hints (0x420), 0x14 and 0x1C: two more string ids after the first |
| sncl | the classes' settings (0x0), 0x5C and 0x78: MCC's goes on past the Xbox's |

Found, not read into copies yet. Their tags read as MCC has them until the slice named does it (`halo2_mcc_layout_pending`):

| Group | Slice | What differs |
|---|---|---|
| bipd | S6 physics | its physics shapes: dead spheres (0x284) 0x80 and 0xC0, pills (0x28C) 0x50 and 0x70, spheres (0x294) |
| vehi | S6 physics | its physics geometry (0x2F8), 0x2A0 and 0x310 |
| coll | S6 physics | its regions' permutations' BSP physics, 0x70 and 0xA0 |
| phmo | S6 physics | its phantom shapes (0x108), 0x20 and 0x40 |
| bitm | S7 render | its bitmaps' data (0x44), 0x74 and 0xA8: the pixels are in textures.dat |
| spas | S7 render | its passes' implementations, 0x134 and 0x184 |
| vrtx | S7 render | the root, 0xC and 0x24: MCC's vertex shaders, not the Xbox's |
| jmad | S7 render | the root, 0xBC and 0xAC (its animation resources' words at 0xAC..0xBC), and its animations (0x2C) |
| snd! | S8 sound: read as it is (source/sound/sound_mcc_halo2.c), no copy | the root, 0x14 and 0x1C: alike to 0x14, but its indices name MCC's sound gestalt |
| ugh! | S8 sound: read as it is (source/sound/sound_mcc_halo2.c), no copy | the root, 0x58 and 0x78: MCC's sound gestalt |

Some roots are the Xbox's with more on the end, with the Xbox's fields at the same offsets: DECR, PRTM, wgit, shad, bitm, snd! and char. Where a value differs there, it's MCC's content (the title update's values, MCC's own resources), not its layout.

## Resources

MCC keeps resources where the Xbox doesn't, so each one is read where it is:

| Resource | Xbox | MCC | Status |
|---|---|---|---|
| Raw pages (geometry, animations, the structure BSP's render data) | the encoded reference (map in the top two bits: this map, mainmenu, shared, single_player_shared) to a place in that file | the same reference, to a place in that file's inflated image | `halo2_mcc_resource_read`: done (mainmenu.map and single_player_shared.map open when first read) |
| Bitmaps' pixels | raw pages, as above | textures.dat entries (chunk count, chunk sizes, zlib chunks), named by the MCC bitmap data's fields | for S7: the reader exists in our H2 mode (`h2_cache.c` texture_read); it needs the bitm data table first |
| Sounds | raw pages of Xbox ADPCM, through the Xbox's gestalt | MCC's ugh! and sounds_*.dat (Opus, Xbox ADPCM, WMA; the remastered sounds in sounds_remastered.dat) | `source/sound/sound_mcc_halo2.c`: done; decoded to PCM by `h2_sound_codec.c` for the mixer |
| String ids and tag names | the file | the image | `halo2_mcc_string`, `halo2_mcc_tag_name`: done |

## Not yet

- Campaign and main menu maps: their tags start at address 0, the same as shared.map's and single_player_shared.map's. Two files' tags can't sit at one place, so the load refuses them for now. Placing them needs one file's tags moved and its pointers rewritten, which needs the definitions (S3).
- Workshop maps: they use the same format, but they're untested.
- The header's map identifier (saved games' header) stays 0 for MCC maps.

## Building and testing just this piece

`tools/test_halo2_engine_mcc.py` compiles this area and `cache_files_halo2.c` with the native core alone, the way the 64-bit builds compile them, with stand-ins for the window. It reads only map files you have:

    HALO_H2_MCC_MAPS=~/halo-maps/maps_halo2_mcc HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox \
        python3 -m pytest tools/test_halo2_engine_mcc.py

For every MCC multiplayer map (25), it checks:
- every tag against the native core, byte for byte, through `tag_get`, inside its file's tags in the window;
- every copy field for field;
- the iterator, `tag_loaded`, and each structure's collision BSP through the window's own pointers.

With the Xbox maps too, it checks every Xbox tag is found by name, and compares the copies with the Xbox's own tags.
