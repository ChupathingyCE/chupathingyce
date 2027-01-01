/*
CACHE_FILES_HALO2.H

Halo 2's maps in the Xbox window (docs/halo2-engine.md): the cache files'
Halo 2 branch. A Halo 2 Xbox map (cache version 8) is read the way Halo 2
reads it: its tag index and tag data go into tag memory at the Xbox's own
addresses (from 0x80061000, in the window of cseries/xbox_address.h), where
every pointer in them is already right. Nothing in the tags is rewritten.
tag_get and the tag iterator (cache_files.c) take this branch while Halo 2
runs (halo2_engine_active, physical_memory_map_halo2.h). Tag memory comes
from the bottom of the current Halo 2 stage (physical_memory_map_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/maps/map_tags_and_load_progress.h (s_cache_header,
s_cache_tags_header, s_structure_bsp_header, s_structure_bsp_reference),
K/include/maps/cache_tag_instances.h (s_cache_tag_instance) and
K/src/maps/map_tags_and_load_progress.cpp. Each function cites its own.
The records keep the Xbox's layout; their pointers are XPTR (32-bit Xbox
addresses), as Halo 1's are.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __CACHE_FILES_HALO2_H
#define __CACHE_FILES_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	CACHE_FILE_HALO2_VERSION = 8,
	CACHE_FILE_HALO2_HEADER_SIZE = 0x800,
	/* the Xbox's tag memory begins here on every retail map
	(K/include/maps/map_tags_and_load_progress.h k_cache_tag_memory_base_address) */
	CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS = 0x80061000UL,
	/* (a structure's block in the scenario: K s_structure_bsp_reference) */
	CACHE_FILE_HALO2_STRUCTURE_REFERENCE_SIZE = 0x44,
	/* (K cache_file_reads.cpp) a location in a map file: the map in the top
	two bits, the offset below; K e_map_dependency's three maps */
	CACHE_FILE_HALO2_LOCATION_MAP_SHIFT = 30,
	CACHE_FILE_HALO2_LOCATION_OFFSET_MASK = 0x3FFFFFFF,
	CACHE_FILE_HALO2_DEPENDENCY_COUNT = 3,
	/* (ours) a map's path, as the loader was given it */
	CACHE_FILE_HALO2_PATH_SIZE = 0x104,
	/* the scenario's structure block (its tag_block at +0x210) */
	CACHE_FILE_HALO2_SCENARIO_STRUCTURES_OFFSET = 0x210,
};

#define CACHE_FILE_HALO2_HEADER_SIGNATURE 0x68656164UL /* 'head' */
#define CACHE_FILE_HALO2_FOOTER_SIGNATURE 0x666F6F74UL /* 'foot' */
#define CACHE_FILE_HALO2_TAGS_SIGNATURE 0x74616773UL   /* 'tags' */
#define CACHE_FILE_HALO2_BSP_SIGNATURE 0x73627370UL    /* 'sbsp' */

/* ---------- structures */

/* the map file's 0x800-byte header (K s_cache_header): the fields the
loader reads. The name tables' places (0x164.., 0x2C0..) are as our native
tag core reads them (port/linux/game/halo2/h2_tags.c) */
struct cache_file_halo2_header
{
	unsigned long header_signature;
	long version;
	long size;
	unsigned long unknown0c;
	unsigned long tag_data_offset;     /* the tag index, first in the tag data */
	unsigned long tag_data_size;       /* read into the bottom of tag memory */
	unsigned long trailing_tag_size;   /* read into its top */
	long tag_memory_size;              /* both blocks and the room between them */
	char map_file_path[0x100];
	char build_version[0x20];
	short type;
	unsigned char unknown142[2];
	/* (K s_current_map: the identifier and the full name go into a saved
	game's header) */
	unsigned long map_identifier;
	unsigned char unknown148[0x164 - 0x148];
	long string_id_count;
	long string_id_data_size;
	unsigned long string_id_offsets_offset;
	unsigned long string_id_data_offset;
	unsigned char unknown174[0x198 - 0x174];
	char name[0x20];
	unsigned char unknown1b8[4];
	char scenario_name[0x100];         /* the scenario's full tag path */
	unsigned char unknown2bc[0x2C0 - 0x2BC];
	long tag_name_count;
	unsigned long tag_name_data_offset;
	long tag_name_data_size;
	unsigned long tag_name_offsets_offset;
	unsigned long checksum;
	unsigned char unknown2d4[0x7FC - 0x2D4];
	unsigned long footer_signature;
};

/* one group with the groups it belongs to (K s_cache_tag_group) */
struct cache_file_halo2_tag_group
{
	unsigned long group_tag;
	unsigned long parent_group_tags[2];
};

/* one tag (K s_cache_tag_instance) */
struct cache_file_halo2_tag_instance
{
	unsigned long group_tag;
	long tag_index;
	XPTR(void) address;
	long size;
};

/* the tag index, at the bottom of tag memory (K s_cache_tags_header) */
struct cache_file_halo2_tags_header
{
	XPTR(struct cache_file_halo2_tag_group) groups;
	long group_count;
	XPTR(struct cache_file_halo2_tag_instance) instances;
	long scenario_index;
	long globals_index;
	unsigned long unknown14;
	long instance_count;
	unsigned long signature;
};

/* the start of a loaded structure's block (K s_structure_bsp_header) */
struct cache_file_halo2_bsp_header
{
	unsigned long unknown00;
	XPTR(void) bsp_address;
	XPTR(void) lightmap_address;
	unsigned long signature;
};

/* one structure in the scenario (K s_structure_bsp_reference) */
struct cache_file_halo2_structure_reference
{
	unsigned long offset;
	long size;
	XPTR(struct cache_file_halo2_bsp_header) address;
	unsigned char unknown0c[8];
	long bsp_tag_index;
	unsigned char unknown18[4];
	long lightmap_tag_index;
	unsigned char unknown20[0x3C - 0x20];
	unsigned char flags;
	unsigned char unknown3d[3];
	short sky_index;
	unsigned char unknown42[2];
};

/* ---------- prototypes/CACHE_FILES_HALO2.C */

/* whether a Halo 2 map is loaded */
boolean cache_files_halo2_loaded(void);

/* why the last load or structure load failed ("" if none did) */
char const *cache_files_halo2_error(void);

/* the map at path read into tag memory; FALSE (and why) if it is no Halo 2
Xbox map, or its tags don't fit or don't check out */
boolean cache_files_halo2_load_map(char const *path);
void cache_files_halo2_dispose_map(void);

/* the loaded map's header, scenario and globals tags (NONE: none) */
struct cache_file_halo2_header const *cache_files_halo2_header(void);
long cache_files_halo2_scenario_index(void);
long cache_files_halo2_globals_index(void);
long cache_files_halo2_tag_count(void);

/* the scenario's structures, and one loaded (at its own address) or unloaded */
long cache_files_halo2_structure_count(void);
boolean cache_files_halo2_load_structure_bsp(short structure_index);
void cache_files_halo2_unload_structure_bsp(void);
short cache_files_halo2_loaded_structure_index(void);
/* the loaded structure's sbsp and ltmp data in the window (NULL: none) */
void *cache_files_halo2_structure_bsp_data(void);
void *cache_files_halo2_structure_lightmap_data(void);

/* tag_get's branch: the tag's data if tag_index names a loaded tag of
group_tag (or one under it), else NULL */
void *cache_files_halo2_tag_get(unsigned long group_tag, long tag_index);
/* the tag at an absolute index (NULL: no tag there) */
struct cache_file_halo2_tag_instance const *cache_files_halo2_tag_instance(long absolute_index);
/* whether the tag's group is group_tag or under it */
boolean cache_files_halo2_tag_is_group(long tag_index, unsigned long group_tag);
/* the tag iterator's branch: the next tag of group_tag (NONE: any) from
*absolute_index on, or NONE */
long cache_files_halo2_tag_iterator_next(long *absolute_index, unsigned long group_tag);
/* a tag's name and group ("" and NONE if tag_index names none) */
char const *cache_files_halo2_tag_name(long tag_index);
unsigned long cache_files_halo2_tag_group(long tag_index);
/* the tag of group_tag named name, or NONE */
long cache_files_halo2_tag_loaded(unsigned long group_tag, char const *name);
/* size bytes at a location of the map or the map it names, into out */
boolean cache_files_halo2_location_read(unsigned long location, long size, void *out);

#endif

#endif
