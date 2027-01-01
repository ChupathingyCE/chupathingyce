/*
CACHE_FILES_HALO2.C

Halo 2's maps in the Xbox window: the cache files' Halo 2 branch
(cache_files_halo2.h, docs/halo2-engine.md).

The file is held read-only in place (native_file_map, shared with the
native tag cores); its tag index and tag data are copied into tag memory
at the Xbox's addresses (XPhysicalAlloc, the window's placed blocks), as
Halo 2 reads them into its own. A map is untrusted data: every block, the
index, the groups and each instance are checked to lie in tag memory before
anything reads through them (our checks, beside Kirk's; his build has its
own, PORT_AND in K cache_files_load_map).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors). Each function cites its
original in K/src/maps/map_tags_and_load_progress.cpp with its retail
address.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "cache/cache_files_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "../../port/common/native/game/native_tags.h"
#include "../../port/common/halo2/mcc/halo2_mcc.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

/* (the records' sizes: K's CHECK_SIZE/CHECK_OFFSET, the same in every build) */
typedef char cache_file_halo2_header_size_check[sizeof(struct cache_file_halo2_header) == CACHE_FILE_HALO2_HEADER_SIZE ? 1 : -1];
typedef char cache_file_halo2_checksum_check[offsetof(struct cache_file_halo2_header, checksum) == 0x2D0 ? 1 : -1];
typedef char cache_file_halo2_name_check[offsetof(struct cache_file_halo2_header, name) == 0x198 ? 1 : -1];
typedef char cache_file_halo2_identifier_check[offsetof(struct cache_file_halo2_header, map_identifier) == 0x144 ? 1 : -1];
typedef char cache_file_halo2_scenario_name_check[offsetof(struct cache_file_halo2_header, scenario_name) == 0x1BC ? 1 : -1];
typedef char cache_file_halo2_instance_size_check[sizeof(struct cache_file_halo2_tag_instance) == 0x10 ? 1 : -1];
typedef char cache_file_halo2_group_size_check[sizeof(struct cache_file_halo2_tag_group) == 0xC ? 1 : -1];
typedef char cache_file_halo2_tags_header_size_check[sizeof(struct cache_file_halo2_tags_header) == 0x20 ? 1 : -1];
typedef char cache_file_halo2_bsp_header_size_check[sizeof(struct cache_file_halo2_bsp_header) == 0x10 ? 1 : -1];
typedef char cache_file_halo2_structure_size_check[
	sizeof(struct cache_file_halo2_structure_reference) == CACHE_FILE_HALO2_STRUCTURE_REFERENCE_SIZE ? 1 : -1];
typedef char cache_file_halo2_structure_sky_check[
	offsetof(struct cache_file_halo2_structure_reference, sky_index) == 0x40 ? 1 : -1];

enum
{
	/* the most tag memory a map may ask for: the window's contiguous memory
	above the tag memory's base, less room for the rest of the game's
	(ours: Kirk's port checks it against its own window, port_level_blocks_fit) */
	CACHE_FILE_HALO2_TAG_MEMORY_MAXIMUM = 0x10000000,
	CACHE_FILE_HALO2_MAXIMUM_TAGS = 0x10000,
	CACHE_FILE_HALO2_MAXIMUM_GROUPS = 0x1000,
	/* the Xbox reads in whole sectors (K cache_file_sector_align) */
	CACHE_FILE_HALO2_SECTOR_SIZE = 0x800,
	/* (MCC) the scenario's structures whose tags are held back until loaded */
	CACHE_FILE_HALO2_MAXIMUM_STRUCTURES = 0x40,
};

/* ---------- globals */

/* the loaded map (K s_cache_file_globals cache_file_globals; the tags
header and instances are window addresses, the file our map of it) */
static struct
{
	boolean loaded;
	/* (MCC's map: its tags where MCC's pointers put them, the index and the
	copies in the slice at tag memory; port/common/halo2/mcc) */
	boolean mcc;
	struct
	{
		long tag_index;
		XPTR(void) address;
	} mcc_held[2 * CACHE_FILE_HALO2_MAXIMUM_STRUCTURES];
	long mcc_held_count;
	struct native_file_map file;
	/* (ours) the maps the top two bits of a location name (K e_map_dependency:
	the main menu, shared, single_player_shared), opened when first read, and
	the map's own path, whose folder they are in */
	struct native_file_map dependencies[CACHE_FILE_HALO2_DEPENDENCY_COUNT];
	boolean dependency_tried[CACHE_FILE_HALO2_DEPENDENCY_COUNT];
	char path[CACHE_FILE_HALO2_PATH_SIZE];
	struct cache_file_halo2_header header;
	void *tag_memory;
	struct cache_file_halo2_tags_header *tags;
	struct cache_file_halo2_tag_instance *instances;
	struct cache_file_halo2_tag_group *groups;
	short structure_index;
	struct cache_file_halo2_bsp_header *bsp;
	char error[160];
} cache_file_halo2_globals = { FALSE };

/* ---------- private code */

static boolean cache_file_halo2_fail(
	char const *why)
{
	snprintf(cache_file_halo2_globals.error, sizeof(cache_file_halo2_globals.error), "%s", why);
	return FALSE;
}

/* whether [address, address + size) lies inside tag memory */
static boolean cache_file_halo2_in_tag_memory(
	unsigned long address,
	unsigned long long size)
{
	unsigned long long first = CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS;
	unsigned long long end = first + (unsigned long)cache_file_halo2_globals.header.tag_memory_size;

	return address >= first && address <= end && size <= end - address;
}

/* whether [address, address + size) is tag data: in tag memory or (MCC) in
a file's tags in the window */
static boolean cache_file_halo2_in_tags(
	unsigned long address,
	unsigned long long size)
{
	return cache_file_halo2_in_tag_memory(address, size) ||
		(cache_file_halo2_globals.mcc && halo2_mcc_contains(address, size));
}

/* whether [offset, offset + size) lies inside the file */
static boolean cache_file_halo2_in_file(
	unsigned long long offset,
	unsigned long long size)
{
	return offset <= cache_file_halo2_globals.file.size && size <= cache_file_halo2_globals.file.size - offset;
}

/* K cache_header_verify (@retail 0x122870): both signatures, the version,
the size, the name's length (the type against the map types and the size
against the type's limit are the map list's; the clock read it makes and
never uses is left out) */
static boolean cache_file_halo2_header_verify(
	struct cache_file_halo2_header const *header)
{
	return header->header_signature == CACHE_FILE_HALO2_HEADER_SIGNATURE &&
		header->footer_signature == CACHE_FILE_HALO2_FOOTER_SIGNATURE &&
		header->size >= 0 &&
		header->version == CACHE_FILE_HALO2_VERSION &&
		strnlen(header->name, sizeof(header->name)) < sizeof(header->name);
}

/* K cache_tag_group_get (@retail 0x122d00): the groups are in order of
their tags, searched by halves (K cache_tag_group_compare @retail 0x122cf0
takes the difference of the two as longs: the same order) */
static struct cache_file_halo2_tag_group const *cache_file_halo2_group_get(
	unsigned long group_tag)
{
	long low = 0;
	long high = cache_file_halo2_globals.tags ? cache_file_halo2_globals.tags->group_count : 0;

	while (low < high)
	{
		long middle = low + (high - low) / 2;
		long difference = (long)group_tag - (long)cache_file_halo2_globals.groups[middle].group_tag;

		if (!difference)
			return &cache_file_halo2_globals.groups[middle];
		if (difference < 0)
			high = middle;
		else
			low = middle + 1;
	}
	return NULL;
}

/* K cache_tag_group_is: a group is the one asked for or under it */
static boolean cache_file_halo2_group_is(
	struct cache_file_halo2_tag_group const *group,
	unsigned long group_tag)
{
	return group && (group->group_tag == group_tag || group->parent_group_tags[0] == group_tag ||
		group->parent_group_tags[1] == group_tag);
}

/* K cache_tag_instance_get (cache_tag_instances.cpp): the slot the low
word names, if the whole index is its tag's */
static struct cache_file_halo2_tag_instance *cache_file_halo2_instance_get(
	long tag_index)
{
	long index = (short)tag_index;

	if (!cache_file_halo2_globals.loaded || index < 0 || index >= cache_file_halo2_globals.tags->instance_count)
		return NULL;
	if (cache_file_halo2_globals.instances[index].tag_index != tag_index)
		return NULL;
	return &cache_file_halo2_globals.instances[index];
}

static char const *cache_file_halo2_name_at(
	long absolute_index)
{
	struct cache_file_halo2_header const *header = &cache_file_halo2_globals.header;
	unsigned long long offsets = header->tag_name_offsets_offset;
	unsigned long long data = header->tag_name_data_offset;
	long offset;

	if (cache_file_halo2_globals.mcc)
		return halo2_mcc_tag_name(absolute_index);
	if (absolute_index < 0 || absolute_index >= header->tag_name_count ||
		!cache_file_halo2_in_file(offsets + (unsigned long long)absolute_index * 4, 4) ||
		!cache_file_halo2_in_file(data, (unsigned long)header->tag_name_data_size))
	{
		return "";
	}
	memcpy(&offset, cache_file_halo2_globals.file.data + offsets + (unsigned long long)absolute_index * 4, 4);
	if (offset < 0 || offset >= header->tag_name_data_size)
		return "";
	{
		char const *name = (char const *)cache_file_halo2_globals.file.data + data + (unsigned long)offset;
		unsigned long room = (unsigned long)header->tag_name_data_size - (unsigned long)offset;

		return memchr(name, 0, room) ? name : "";
	}
}

/* ---------- public code */

boolean cache_files_halo2_loaded(
	void)
{
	return cache_file_halo2_globals.loaded;
}

char const *cache_files_halo2_error(
	void)
{
	return cache_file_halo2_globals.error;
}

/* K cache_files_load_map (@retail 0x1228f0): the header checked, tag
memory taken, the tag index read to its bottom and the trailing block to
its top, and the index checked before it is published. Here the file is
held in place and the blocks copied from it, and tag memory is the window's
at the Xbox's own address, so the tags' pointers are right as they are */
static boolean cache_file_halo2_xbox_load(
	char const *path)
{
	struct native_file_map header_map;
	struct cache_file_halo2_header const *header = &cache_file_halo2_globals.header;
	struct cache_file_halo2_tags_header *tags;
	unsigned long long tag_data_end;

	if (!native_file_map_open(&header_map, path, 0, CACHE_FILE_HALO2_HEADER_SIZE, FALSE))
		return cache_file_halo2_fail("the file can't be read");
	memcpy(&cache_file_halo2_globals.header, header_map.data, CACHE_FILE_HALO2_HEADER_SIZE);
	native_file_map_close(&header_map);
	if (!cache_file_halo2_header_verify(header))
		return cache_file_halo2_fail("not a Halo 2 Xbox map (version 8)");
	if (header->tag_memory_size <= 0 || header->tag_memory_size > CACHE_FILE_HALO2_TAG_MEMORY_MAXIMUM ||
		(unsigned long long)header->tag_data_size + header->trailing_tag_size > (unsigned long)header->tag_memory_size ||
		header->tag_data_size < sizeof(struct cache_file_halo2_tags_header))
	{
		return cache_file_halo2_fail("its tag memory is out of bounds");
	}
	if (!native_file_map_open(&cache_file_halo2_globals.file, path, 0, (unsigned long)header->size, TRUE))
		return cache_file_halo2_fail("the file is shorter than its header says");
	tag_data_end = (unsigned long long)header->tag_data_offset + header->tag_data_size;
	if (!cache_file_halo2_in_file(header->tag_data_offset, (unsigned long long)header->tag_data_size + header->trailing_tag_size))
	{
		native_file_map_close(&cache_file_halo2_globals.file);
		return cache_file_halo2_fail("its tag data lies past the end of the file");
	}

	/* K: physical_memory_malloc_low from the map's stage, whose bottom is
	the range's first page: the tags' own address. The caller begins the
	stage before and leaves it after (K main_map_resources.cpp); a stage that
	has given its bottom away can't hold the tags where they point */
	cache_file_halo2_globals.tag_memory = physical_memory_halo2_malloc_low(header->tag_memory_size, PAGE_READWRITE);
	if (!cache_file_halo2_globals.tag_memory ||
		xbox_address(cache_file_halo2_globals.tag_memory) != CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS)
	{
		cache_file_halo2_globals.tag_memory = NULL;
		native_file_map_close(&cache_file_halo2_globals.file);
		return cache_file_halo2_fail(physical_memory_halo2_reserved() ?
			"the stage's bottom isn't at 0x80061000, or it has no room" : "Halo 2's memory isn't reserved");
	}
	/* adjacent in the file, opposite ends of tag memory */
	memcpy(cache_file_halo2_globals.tag_memory, cache_file_halo2_globals.file.data + header->tag_data_offset,
		header->tag_data_size);
	memcpy((unsigned char *)cache_file_halo2_globals.tag_memory + header->tag_memory_size - header->trailing_tag_size,
		cache_file_halo2_globals.file.data + tag_data_end, header->trailing_tag_size);

	/* the index, checked before it is published (K: instances, their count
	and the signature; ours: every table inside tag memory) */
	tags = (struct cache_file_halo2_tags_header *)cache_file_halo2_globals.tag_memory;
	cache_file_halo2_globals.tags = tags;
	if (tags->signature != CACHE_FILE_HALO2_TAGS_SIGNATURE || !tags->instances || tags->instance_count <= 0 ||
		tags->instance_count > CACHE_FILE_HALO2_MAXIMUM_TAGS ||
		tags->group_count < 0 || tags->group_count > CACHE_FILE_HALO2_MAXIMUM_GROUPS ||
		!cache_file_halo2_in_tag_memory(tags->instances,
			(unsigned long long)tags->instance_count * sizeof(struct cache_file_halo2_tag_instance)) ||
		(tags->group_count && !cache_file_halo2_in_tag_memory(tags->groups,
			(unsigned long long)tags->group_count * sizeof(struct cache_file_halo2_tag_group))))
	{
		cache_files_halo2_dispose_map();
		return cache_file_halo2_fail("its tag index doesn't check out");
	}
	cache_file_halo2_globals.instances = xbox_pointer(tags->instances);
	cache_file_halo2_globals.groups = tags->group_count ? xbox_pointer(tags->groups) : NULL;
	return TRUE;
}

static struct cache_file_halo2_structure_reference *cache_file_halo2_structures(long *count);

/* (MCC) the slice taken at tag memory, the Xbox's place for the index:
the bottom of the map's stage, as an Xbox map's tags (K
physical_memory_malloc_low); leaving the stage gives it back */
static void *cache_file_halo2_slice_alloc(
	unsigned long size)
{
	void *slice = physical_memory_halo2_malloc_low((long)size, PAGE_READWRITE);

	if (slice && xbox_address(slice) != CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS)
		slice = NULL;
	cache_file_halo2_globals.tag_memory = slice;
	return slice;
}

/* (ours) an MCC map (version 13) read as MCC keeps it
(port/common/halo2/mcc/halo2_mcc.h): its tags at their own addresses in the
window, shared.map's beside them, and the index the game reads (the Xbox's
layout, each tag's address its own or its Xbox-shaped copy's) in the slice
at tag memory, where the Xbox's index is */
static boolean cache_file_halo2_mcc_load(
	char const *path)
{
	struct cache_file_halo2_header *header = &cache_file_halo2_globals.header;
	struct cache_file_halo2_tags_header *tags;
	void *slice;
	unsigned long slice_size;
	char why[160];

	if (!halo2_mcc_load(path, cache_file_halo2_slice_alloc, header, &slice, &slice_size, why, sizeof(why)))
	{
		cache_file_halo2_globals.tag_memory = NULL;
		return cache_file_halo2_fail(why);
	}
	cache_file_halo2_globals.mcc = TRUE;
	/* (tag memory is the slice: nothing of MCC's is read into it but the
	index and the copies; no structure is read into it) */
	header->tag_memory_size = (long)slice_size;
	header->tag_data_size = slice_size;
	header->trailing_tag_size = 0;
	tags = (struct cache_file_halo2_tags_header *)slice;
	cache_file_halo2_globals.tags = tags;
	if (tags->signature != CACHE_FILE_HALO2_TAGS_SIGNATURE || tags->instance_count <= 0 ||
		tags->instance_count > CACHE_FILE_HALO2_MAXIMUM_TAGS || tags->group_count < 0 ||
		tags->group_count > CACHE_FILE_HALO2_MAXIMUM_GROUPS)
	{
		return cache_file_halo2_fail("its tag index doesn't check out");
	}
	cache_file_halo2_globals.instances = xbox_pointer(tags->instances);
	cache_file_halo2_globals.groups = tags->group_count ? xbox_pointer(tags->groups) : NULL;
	return TRUE;
}

/* (MCC) the scenario's structures' and lightmaps' tags held back, so they
have no data until their structure is loaded, as on the Xbox (MCC keeps
every structure as a tag with data) */
static void cache_file_halo2_mcc_hold_structures(
	void)
{
	long count, k;
	struct cache_file_halo2_structure_reference *structures = cache_file_halo2_structures(&count);

	cache_file_halo2_globals.mcc_held_count = 0;
	for (k = 0; structures && k < count && k < CACHE_FILE_HALO2_MAXIMUM_STRUCTURES; k++)
	{
		long tags[2];
		long t;

		tags[0] = structures[k].bsp_tag_index;
		tags[1] = structures[k].lightmap_tag_index;
		for (t = 0; t < 2; t++)
		{
			struct cache_file_halo2_tag_instance *instance = tags[t] != NONE ? cache_file_halo2_instance_get(tags[t]) : NULL;
			long held = cache_file_halo2_globals.mcc_held_count;

			if (!instance || !instance->address)
				continue;
			cache_file_halo2_globals.mcc_held[held].tag_index = tags[t];
			cache_file_halo2_globals.mcc_held[held].address = instance->address;
			cache_file_halo2_globals.mcc_held_count = held + 1;
			instance->address = XBOX_NULL;
		}
	}
}

/* (MCC) a held structure's or lightmap's address (XBOX_NULL: none) */
static unsigned long cache_file_halo2_mcc_held(
	long tag_index)
{
	long k;

	for (k = 0; tag_index != NONE && k < cache_file_halo2_globals.mcc_held_count; k++)
	{
		if (cache_file_halo2_globals.mcc_held[k].tag_index == tag_index)
			return cache_file_halo2_globals.mcc_held[k].address;
	}
	return XBOX_NULL;
}

boolean cache_files_halo2_load_map(
	char const *path)
{
	struct cache_file_halo2_tags_header *tags;
	long index;

	cache_files_halo2_dispose_map();
	cache_file_halo2_globals.error[0] = 0;
	snprintf(cache_file_halo2_globals.path, sizeof(cache_file_halo2_globals.path), "%s", path);
	if (!(halo2_mcc_file_is_mcc(path) ? cache_file_halo2_mcc_load(path) : cache_file_halo2_xbox_load(path)))
	{
		char why[sizeof(cache_file_halo2_globals.error)];

		memcpy(why, cache_file_halo2_globals.error, sizeof(why));
		cache_files_halo2_dispose_map();
		memcpy(cache_file_halo2_globals.error, why, sizeof(why));
		return FALSE;
	}
	tags = cache_file_halo2_globals.tags;
	/* (ours) a tag whose data isn't all in tag memory (or, MCC's, in its
	file's tags in the window) is no tag's: its address is cleared, so
	tag_get gives it as empty. The structures' are their blocks', given when
	one is loaded */
	for (index = 0; index < tags->instance_count; index++)
	{
		struct cache_file_halo2_tag_instance *instance = &cache_file_halo2_globals.instances[index];

		if (instance->address && (instance->size < 0 || !cache_file_halo2_in_tags(instance->address,
			(unsigned long)instance->size)))
		{
			instance->address = XBOX_NULL;
		}
	}
	cache_file_halo2_globals.structure_index = NONE;
	cache_file_halo2_globals.loaded = TRUE;
	if (tags->scenario_index != NONE && !cache_file_halo2_instance_get(tags->scenario_index))
	{
		cache_files_halo2_dispose_map();
		return cache_file_halo2_fail("its scenario isn't one of its tags");
	}
	if (cache_file_halo2_globals.mcc)
		cache_file_halo2_mcc_hold_structures();
	return TRUE;
}

/* K cache_files_dispose_map (@retail 0x122af0) */
void cache_files_halo2_dispose_map(
	void)
{
	if (cache_file_halo2_globals.mcc || halo2_mcc_loaded())
		halo2_mcc_dispose();
	/* (the tag memory is the stage's: leaving the stage gives it back) */
	if (cache_file_halo2_globals.file.data)
		native_file_map_close(&cache_file_halo2_globals.file);
	{
		long dependency;

		for (dependency = 0; dependency < CACHE_FILE_HALO2_DEPENDENCY_COUNT; dependency++)
		{
			if (cache_file_halo2_globals.dependencies[dependency].data)
				native_file_map_close(&cache_file_halo2_globals.dependencies[dependency]);
		}
	}
	memset(&cache_file_halo2_globals, 0, offsetof(__typeof__(cache_file_halo2_globals), error));
	cache_file_halo2_globals.structure_index = NONE;
}

/* (ours) a dependency's file, opened beside the map when first read */
static struct native_file_map const *cache_file_halo2_dependency(
	long dependency)
{
	static char const *const names[CACHE_FILE_HALO2_DEPENDENCY_COUNT] =
	{
		"mainmenu.map", "shared.map", "single_player_shared.map"
	};
	struct native_file_map *map = &cache_file_halo2_globals.dependencies[dependency];

	if (!map->data && !cache_file_halo2_globals.dependency_tried[dependency])
	{
		char path[CACHE_FILE_HALO2_PATH_SIZE];
		char const *slash = strrchr(cache_file_halo2_globals.path, '\\');
		char const *host_slash = strrchr(cache_file_halo2_globals.path, '/');
		struct native_file_map header_map;
		struct cache_file_halo2_header header;
		int folder;

		/* (ours) the map's folder ends at its last separator, the Xbox's or a
		host path's */
		if (host_slash && (!slash || host_slash > slash))
			slash = host_slash;
		folder = slash ? (int)(slash - cache_file_halo2_globals.path) + 1 : 0;

		cache_file_halo2_globals.dependency_tried[dependency] = TRUE;
		snprintf(path, sizeof(path), "%.*s%s", folder, cache_file_halo2_globals.path, names[dependency]);
		if (native_file_map_open(&header_map, path, 0, CACHE_FILE_HALO2_HEADER_SIZE, FALSE))
		{
			memcpy(&header, header_map.data, sizeof(header));
			native_file_map_close(&header_map);
			if (!cache_file_halo2_header_verify(&header) ||
				!native_file_map_open(map, path, 0, (unsigned long)header.size, TRUE))
			{
				memset(map, 0, sizeof(*map));
			}
		}
	}
	return map->data ? map : NULL;
}

/* K cache_file_queue_location_read (@retail 0x213760), read at once: size
bytes at a location (the map in its top two bits: 0 this one, then K
e_map_dependency + 1; the offset below) copied to out. An MCC map's raw
pages are in its inflated images (halo2_mcc_resource_read). (ours) FALSE
when the file isn't there or the bytes lie past its end */
boolean cache_files_halo2_location_read(
	unsigned long location,
	long size,
	void *out)
{
	struct native_file_map const *map;
	unsigned long offset = location & CACHE_FILE_HALO2_LOCATION_OFFSET_MASK;
	unsigned long source = location >> CACHE_FILE_HALO2_LOCATION_MAP_SHIFT;

	if (!cache_file_halo2_globals.loaded || size < 0)
		return FALSE;
	if (cache_file_halo2_globals.mcc)
		return halo2_mcc_resource_read(location, out, (unsigned long)size);
	map = source ? cache_file_halo2_dependency((long)source - 1) : &cache_file_halo2_globals.file;
	if (!map || offset > map->size || (unsigned long long)size > map->size - offset)
		return FALSE;
	memcpy(out, map->data + offset, (size_t)size);
	return TRUE;
}

/* the loaded structure's tag data and its lightmap's (K s_structure_bsp_header,
the Xbox's g_loaded_level_section and its lightmap); NULL with none loaded */
void *cache_files_halo2_structure_bsp_data(
	void)
{
	return cache_file_halo2_globals.bsp && cache_file_halo2_globals.bsp->bsp_address ?
		xbox_pointer(cache_file_halo2_globals.bsp->bsp_address) : NULL;
}

void *cache_files_halo2_structure_lightmap_data(
	void)
{
	return cache_file_halo2_globals.bsp && cache_file_halo2_globals.bsp->lightmap_address ?
		xbox_pointer(cache_file_halo2_globals.bsp->lightmap_address) : NULL;
}

struct cache_file_halo2_header const *cache_files_halo2_header(
	void)
{
	return cache_file_halo2_globals.loaded ? &cache_file_halo2_globals.header : NULL;
}

long cache_files_halo2_scenario_index(
	void)
{
	return cache_file_halo2_globals.loaded ? cache_file_halo2_globals.tags->scenario_index : NONE;
}

long cache_files_halo2_globals_index(
	void)
{
	return cache_file_halo2_globals.loaded ? cache_file_halo2_globals.tags->globals_index : NONE;
}

long cache_files_halo2_tag_count(
	void)
{
	return cache_file_halo2_globals.loaded ? cache_file_halo2_globals.tags->instance_count : 0;
}

/* the scenario's structure block (its count and first reference), checked */
static struct cache_file_halo2_structure_reference *cache_file_halo2_structures(
	long *count)
{
	unsigned char *scenario = cache_files_halo2_tag_get(0x73636E72UL /* 'scnr' */, cache_files_halo2_scenario_index());
	long structure_count;
	XPTR(struct cache_file_halo2_structure_reference) first;

	*count = 0;
	if (!scenario)
		return NULL;
	memcpy(&structure_count, scenario + CACHE_FILE_HALO2_SCENARIO_STRUCTURES_OFFSET, 4);
	memcpy(&first, scenario + CACHE_FILE_HALO2_SCENARIO_STRUCTURES_OFFSET + 4, 4);
	if (structure_count <= 0 || structure_count > 0x40 ||
		!cache_file_halo2_in_tags(first, (unsigned long long)structure_count * CACHE_FILE_HALO2_STRUCTURE_REFERENCE_SIZE))
	{
		return NULL;
	}
	*count = structure_count;
	return xbox_pointer(first);
}

long cache_files_halo2_structure_count(
	void)
{
	long count;

	cache_file_halo2_structures(&count);
	return count;
}

/* K cache_files_load_structure_bsp (@retail 0x122b40): the structure's
block read to its own address (in whole sectors, between the tag index and
the trailing block), its 'sbsp' checked, then the structure's and its
lightmap's tags point into it. One is loaded at a time, as on the Xbox */
boolean cache_files_halo2_load_structure_bsp(
	short structure_index)
{
	long count;
	struct cache_file_halo2_structure_reference *structures = cache_file_halo2_structures(&count);
	struct cache_file_halo2_structure_reference *reference;
	struct cache_file_halo2_bsp_header *bsp;
	struct cache_file_halo2_tag_instance *instance;
	unsigned long long size;

	cache_file_halo2_globals.error[0] = 0;
	if (!structures || structure_index < 0 || structure_index >= count)
		return cache_file_halo2_fail("no such structure");
	reference = &structures[structure_index];
	/* (ours) MCC's structures are tags with data, in its file's tags: the
	structure's and its lightmap's given back, and the header the Xbox reads
	at the block's start written in the slice */
	if (cache_file_halo2_globals.mcc)
	{
		unsigned long structure_address = cache_file_halo2_mcc_held(reference->bsp_tag_index);

		if (!structure_address)
			return cache_file_halo2_fail("the structure has no data");
		cache_files_halo2_unload_structure_bsp();
		bsp = (struct cache_file_halo2_bsp_header *)((unsigned char *)cache_file_halo2_globals.tag_memory + HALO2_MCC_SLICE_BSP_HEADER);
		memset(bsp, 0, sizeof(*bsp));
		bsp->bsp_address = structure_address;
		bsp->lightmap_address = cache_file_halo2_mcc_held(reference->lightmap_tag_index);
		bsp->signature = CACHE_FILE_HALO2_BSP_SIGNATURE;
		cache_file_halo2_globals.bsp = bsp;
		cache_file_halo2_globals.structure_index = structure_index;
		if ((instance = cache_file_halo2_instance_get(reference->bsp_tag_index)) != NULL)
			instance->address = bsp->bsp_address;
		if (reference->lightmap_tag_index != NONE && bsp->lightmap_address &&
			(instance = cache_file_halo2_instance_get(reference->lightmap_tag_index)) != NULL)
		{
			instance->address = bsp->lightmap_address;
		}
		return TRUE;
	}
	if (reference->size <= 0)
		return cache_file_halo2_fail("the structure is empty");
	size = ((unsigned long long)reference->size + CACHE_FILE_HALO2_SECTOR_SIZE - 1) & ~(unsigned long long)(CACHE_FILE_HALO2_SECTOR_SIZE - 1);
	/* (ours, as Kirk's port_level_part_fits: it lies in tag memory, clear of
	the index's block and the trailing block, and in the file; the file may
	end before the last sector, which reads as zeros) */
	if (!cache_file_halo2_in_tag_memory(reference->address, size) ||
		reference->address < CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS + cache_file_halo2_globals.header.tag_data_size ||
		(unsigned long long)reference->address + size > (unsigned long long)CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS +
			(unsigned long)cache_file_halo2_globals.header.tag_memory_size - cache_file_halo2_globals.header.trailing_tag_size ||
		!cache_file_halo2_in_file(reference->offset, (unsigned long)reference->size))
	{
		return cache_file_halo2_fail("the structure lies outside its room");
	}
	cache_files_halo2_unload_structure_bsp();
	bsp = xbox_pointer(reference->address);
	memset(bsp, 0, (size_t)size);
	memcpy(bsp, cache_file_halo2_globals.file.data + reference->offset, (size_t)reference->size);
	if (bsp->signature != CACHE_FILE_HALO2_BSP_SIGNATURE)
		return cache_file_halo2_fail("the structure's block has no 'sbsp'");
	cache_file_halo2_globals.bsp = bsp;
	cache_file_halo2_globals.structure_index = structure_index;
	if ((instance = cache_file_halo2_instance_get(reference->bsp_tag_index)) != NULL)
		instance->address = bsp->bsp_address;
	if (reference->lightmap_tag_index != NONE &&
		(instance = cache_file_halo2_instance_get(reference->lightmap_tag_index)) != NULL)
	{
		instance->address = bsp->lightmap_address;
	}
	return TRUE;
}

/* K cache_files_unload_structure_bsp (@retail 0x122bc0): the structure's
and its lightmap's tags have no data again (the geometry cache's streamed
blocks are the renderer's, later) */
void cache_files_halo2_unload_structure_bsp(
	void)
{
	long count;
	struct cache_file_halo2_structure_reference *structures;
	struct cache_file_halo2_tag_instance *instance;

	if (cache_file_halo2_globals.structure_index == NONE)
		return;
	structures = cache_file_halo2_structures(&count);
	if (structures && cache_file_halo2_globals.structure_index < count)
	{
		struct cache_file_halo2_structure_reference *reference = &structures[cache_file_halo2_globals.structure_index];

		if ((instance = cache_file_halo2_instance_get(reference->bsp_tag_index)) != NULL)
			instance->address = XBOX_NULL;
		if (reference->lightmap_tag_index != NONE &&
			(instance = cache_file_halo2_instance_get(reference->lightmap_tag_index)) != NULL)
		{
			instance->address = XBOX_NULL;
		}
	}
	cache_file_halo2_globals.bsp = NULL;
	cache_file_halo2_globals.structure_index = NONE;
}

short cache_files_halo2_loaded_structure_index(
	void)
{
	return cache_file_halo2_globals.structure_index;
}

/* K cache_tag_get_in_group (@retail 0x122c10) */
void *cache_files_halo2_tag_get(
	unsigned long group_tag,
	long tag_index)
{
	struct cache_file_halo2_tag_instance *instance = cache_file_halo2_instance_get(tag_index);

	if (!instance || !instance->address || !cache_file_halo2_group_is(cache_file_halo2_group_get(instance->group_tag), group_tag))
		return NULL;
	return xbox_pointer(instance->address);
}

struct cache_file_halo2_tag_instance const *cache_files_halo2_tag_instance(
	long absolute_index)
{
	if (!cache_file_halo2_globals.loaded || absolute_index < 0 || absolute_index >= cache_file_halo2_globals.tags->instance_count)
		return NULL;
	return &cache_file_halo2_globals.instances[absolute_index];
}

boolean cache_files_halo2_tag_is_group(
	long tag_index,
	unsigned long group_tag)
{
	struct cache_file_halo2_tag_instance *instance = cache_file_halo2_instance_get(tag_index);

	return instance && instance->address && cache_file_halo2_group_is(cache_file_halo2_group_get(instance->group_tag), group_tag);
}

/* K cache_list_find_next (@retail 0x122c70): a slot with a group and an
index, of the group asked for or one under it (NONE: any) */
long cache_files_halo2_tag_iterator_next(
	long *absolute_index,
	unsigned long group_tag)
{
	while (cache_file_halo2_globals.loaded && *absolute_index >= 0 &&
		*absolute_index < cache_file_halo2_globals.tags->instance_count)
	{
		struct cache_file_halo2_tag_instance const *instance = &cache_file_halo2_globals.instances[(*absolute_index)++];

		if ((long)instance->group_tag != NONE && instance->tag_index != NONE)
		{
			if (group_tag != (unsigned long)NONE &&
				!cache_file_halo2_group_is(cache_file_halo2_group_get(instance->group_tag), group_tag))
			{
				continue;
			}
			return instance->tag_index;
		}
	}
	return NONE;
}

/* (ours: the Xbox never reads the names; they are the file's, for logs,
tag_loaded and the tools) */
char const *cache_files_halo2_tag_name(
	long tag_index)
{
	return cache_file_halo2_instance_get(tag_index) ? cache_file_halo2_name_at((short)tag_index) : "";
}

unsigned long cache_files_halo2_tag_group(
	long tag_index)
{
	struct cache_file_halo2_tag_instance *instance = cache_file_halo2_instance_get(tag_index);

	return instance ? instance->group_tag : (unsigned long)NONE;
}

long cache_files_halo2_tag_loaded(
	unsigned long group_tag,
	char const *name)
{
	long index;

	if (!name || !cache_file_halo2_globals.loaded)
		return NONE;
	for (index = 0; index < cache_file_halo2_globals.tags->instance_count; index++)
	{
		struct cache_file_halo2_tag_instance const *instance = &cache_file_halo2_globals.instances[index];

		if (instance->group_tag == group_tag && instance->tag_index != NONE && !_stricmp(name, cache_file_halo2_name_at(index)))
			return instance->tag_index;
	}
	return NONE;
}

#endif
