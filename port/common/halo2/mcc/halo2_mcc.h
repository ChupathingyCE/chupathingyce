/*
HALO2_MCC.H

MCC's Halo 2 maps (cache version 13) in the Xbox window: the one header the
rest of the engine includes from this area (README.md beside it).

An MCC map is read as MCC keeps it, never rebuilt into an Xbox map file:
- its image (the file after its 0x380-byte header, deflated in 256 KB
  chunks or stored whole) is inflated by native_pages, and the part from its
  tag index on (the tags) is placed in the window at the addresses its own
  pointers name: the index's address is the header's word at +0x2D0, so a
  tag's data and every block pointer in it are right as they are;
- shared.map's tags go in the same way at their own addresses, beside the
  map's (a tag the map lists without data is shared.map's, same index);
- the metadata the game reads in the Xbox's layout is normalized into an
  MCC-owned slice at the Xbox's tag memory (0x80061000), as Halo 1's
  mcc_runtime does for its maps: the tags header, the group table, one
  16-byte instance per tag whose address is the tag's own in the window;
- the groups MCC lays out differently (phmo, lsnd, char, matg, hudg, sncl;
  README.md lists the rest found) are read field
  by field into Xbox-shaped copies in the slice (halo2_mcc_layouts.c), and
  their instances point at the copies. Blocks whose elements are laid out
  alike keep pointing into MCC's own data.

Resources (raw geometry and animation pages, bitmaps' pixels, sounds) stay
where MCC keeps them and are read on demand (halo2_mcc_resource_read; the
rest is listed in README.md for the render and sound slices).

From our own readers (port/linux/game/halo2/h2_tags.c, h2_map_storage.h,
h2_xbox_tags.inc) and Kirk's Halo 2 decomp for the Xbox-side records
(kirklandsig/halo2-decompiled 3768648, K/include/maps/
map_tags_and_load_progress.h, cache_tag_instances.h). Nothing of MCC's
programs is in it: the layouts were read off the map files.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __HALO2_MCC_H
#define __HALO2_MCC_H
#pragma once

/* ---------- constants */

enum
{
	HALO2_MCC_VERSION = 13,
	HALO2_MCC_HEADER_SIZE = 0x380,
	/* the file a resource reference's top two bits name (K's and MCC's the
	same): this map, mainmenu.map, shared.map, single_player_shared.map */
	_halo2_mcc_source_map = 0,
	_halo2_mcc_source_mainmenu,
	_halo2_mcc_source_shared,
	_halo2_mcc_source_single_player_shared,
	NUMBER_OF_HALO2_MCC_SOURCES,
};

/* ---------- structures */

/* what a load placed in the window (the tests and the log) */
struct halo2_mcc_placement
{
	/* the tag part of each file (the map's, shared.map's): its window
	addresses [first, end) (0, 0: none) */
	unsigned long first[2], end[2];
	/* the slice at the Xbox's tag memory: its address and size */
	unsigned long slice_address, slice_size;
	long tags_with_data, tags_in_shared;
	/* the tags read into Xbox-shaped copies, and their bytes */
	long tags_normalized;
	unsigned long normalized_bytes;
};

/* ---------- prototypes/HALO2_MCC_MAP.C */

/* whether the file at path begins as an MCC Halo 2 map (version 13) */
boolean halo2_mcc_file_is_mcc(char const *path);

/* the slice's layout: the Xbox's tags header (K s_cache_tags_header), then
room for a loaded structure's header (K s_structure_bsp_header: MCC's
structures are tags as any, so the loader writes one here), then the group
table, the instances and the copies */
enum
{
	HALO2_MCC_SLICE_TAGS_HEADER = 0x00,
	HALO2_MCC_SLICE_BSP_HEADER = 0x20,
	HALO2_MCC_SLICE_TABLES = 0x30,
};

/* the map at path read into the window (its shared.map from the same
folder): tags at their own addresses, the slice taken from slice_alloc (a
block of the window's, size bytes; the caller's to free after
halo2_mcc_dispose). header_out (the Xbox header's 0x800 bytes) gets the
map's header in the Xbox's layout. *slice and *slice_size: the slice. FALSE
and why if not (nothing is left placed then) */
boolean halo2_mcc_load(
	char const *path,
	void *(*slice_alloc)(unsigned long size),
	void *header_out,
	void **slice,
	unsigned long *slice_size,
	char *why,
	long why_size);
void halo2_mcc_dispose(void);
boolean halo2_mcc_loaded(void);

void halo2_mcc_placement(struct halo2_mcc_placement *placement);

/* whether [address, address + size) is in a file's tags in the window */
boolean halo2_mcc_contains(unsigned long address, unsigned long long size);

/* a tag's name ("" none), by its absolute index */
char const *halo2_mcc_tag_name(long absolute_index);
/* a string id's text ("" none) */
char const *halo2_mcc_string(unsigned long string_id);
/* the number of strings in the map's string table (0 none) */
unsigned long halo2_mcc_string_count(void);
/* a number that changes each time a map loads (a cache of the map's string
ids, string_ids_halo2.c, is rebuilt when it changes) */
unsigned long halo2_mcc_load_number(void);

/* size bytes of a raw resource (the encoded reference: source in the top two
bits, the offset in its image below) copied to out; FALSE: not there (a file
not open, past its image, or a page that won't inflate) */
boolean halo2_mcc_resource_read(unsigned long reference, void *out, unsigned long size);

/* a bitmap's pixels from textures.dat beside the map: the entry at offset
(stored_size bytes) inflated into out, at most capacity bytes; *out_size
what was written. FALSE: no textures.dat, not an entry, or it didn't fit */
boolean halo2_mcc_texture_read(unsigned long offset, unsigned long stored_size, void *out, unsigned long capacity,
	unsigned long *out_size);

/* zlib's CRC-32 of size bytes (the checks' sums) */
unsigned long halo2_mcc_crc32(void const *bytes, unsigned long size);

/* ---------- prototypes/HALO2_MCC_LAYOUTS.C */

/* whether a group is one MCC lays out differently (read into copies) */
boolean halo2_mcc_layout_differs(unsigned long group_tag);

/* a group found laid out differently whose copy isn't made yet: what
differs, and the slice that will read it (*slice); NULL: none. Until then
its tags read as MCC has them */
char const *halo2_mcc_layout_pending(unsigned long group_tag, char const **slice);

/* the bytes the Xbox-shaped copy of a tag of group_tag at mcc_address
needs (0: it can't be read: a block outside the window, too deep) */
unsigned long halo2_mcc_layout_size(unsigned long group_tag, unsigned long mcc_address);

/* the copy made at xbox_address (halo2_mcc_layout_size bytes, zeroed), its
blocks' elements after the root; FALSE: as above */
boolean halo2_mcc_layout_copy(unsigned long group_tag, unsigned long mcc_address, unsigned long xbox_address);

/* ---------- prototypes: the platform's (port/common/mcc/host/mcc_memory.c) */

/* the window's [address, address + size) given host pages, read-write and
zero (address and size whole 64 KB); NULL if that range can't be had */
void *halo2_mcc_memory_reserve(unsigned int address, unsigned int size);
void halo2_mcc_memory_release(void *allocation, unsigned int size);

#endif
