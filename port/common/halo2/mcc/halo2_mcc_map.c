/*
HALO2_MCC_MAP.C

MCC's Halo 2 maps in the Xbox window (halo2_mcc.h, README.md).

The files (as our native tag core reads them, port/linux/game/halo2/
h2_tags.c, and h2_map_storage.h's rules): the header's 0x380 bytes as they
are, then the image, stored whole or in chunks of 0x40000 inflated bytes.
In the header: the image's size at +8, the tag index's offset in the image
at +0x10 and the tags' bytes from it at +0x14, the map type at +0x18, the
tag names' count, data, bytes and offsets at +0x20, the string ids' count,
data, bytes and offsets at +0x30 (all offsets in the image), the name at
+0xB0, the scenario's path at +0xD0, the index's address at +0x2D0, the
chunk table's offset and count at +0x310, 'foot' at +0x37C.

The index (the image at +0x10's offset): the groups, their count, the
instances (the two tables' places as offsets from the index), the scenario
and globals datums, a word, the instances' count, 'tags'. Every MCC map
lists every tag of the game (23,131): its own with data, shared.map's
without (shared.map's index is the same list, with theirs). An instance's
address is an address in its file's own space, where the index is at the
+0x2D0 word: the multiplayer maps' from 0x03200000, shared.map's from 0.
So the tags go in the window at those addresses and read as they are.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "halo2_mcc.h"
#include "../../native/game/native_pages.h"
#include "../../../third_party/zlib/zlib_prefixed.h"
#include "../../../linux/game/halo2/h2_map_storage.h"

#include <stdio.h>
#include <string.h>

/* (host memory: the C library's) */
#undef malloc
#undef calloc
#undef realloc
#undef free
#include <stdlib.h>

/* ---------- constants */

enum
{
	HALO2_MCC_CHUNK_SIZE = 0x40000,
	HALO2_MCC_INDEX_HEADER_SIZE = 0x20,
	HALO2_MCC_INSTANCE_SIZE = 0x10,
	HALO2_MCC_GROUP_SIZE = 0xC,
	HALO2_MCC_MAXIMUM_TAGS = 0x10000,
	HALO2_MCC_MAXIMUM_GROUPS = 0x1000,
	/* the window's pages are given in 64 KB (the largest host page, and
	Windows' granularity) */
	HALO2_MCC_WINDOW_GRAIN = 0x10000,
	/* the tags' places in the window: below Custom Edition's tag cache
	(0x40440000) and the heap (0x42000000), above the first 64 KB (NULL's) */
	HALO2_MCC_WINDOW_LOW = 0x00010000,
	HALO2_MCC_WINDOW_HIGH = 0x40000000,
	/* the Xbox header's */
	HALO2_XBOX_HEADER_SIZE = 0x800,
};

#define HALO2_MCC_HEAD 0x68656164UL /* 'head' */
#define HALO2_MCC_FOOT 0x666F6F74UL /* 'foot' */
#define HALO2_MCC_TAGS 0x74616773UL /* 'tags' */

/* ---------- structures */

/* one file: its compressed bytes in place, its image inflated as read, its
tags placed in the window */
struct halo2_mcc_file
{
	boolean open;
	struct native_file_map file;
	struct native_pages pages;
	boolean pages_begun;
	int storage;
	unsigned long whole;
	unsigned long index_offset;
	unsigned long tag_size;
	unsigned long index_address;
	unsigned long count;
	unsigned long group_count;
	unsigned char const *entries;
	unsigned char const *groups;
	/* its tags in the window: [first, end), and the reservation under them */
	unsigned long first, end;
	void *window;
	unsigned long window_size;
};

static struct
{
	boolean loaded;
	char directory[1024];
	struct halo2_mcc_file files[NUMBER_OF_HALO2_MCC_SOURCES];
	/* the map's names and string ids (in its image) */
	unsigned long name_count, name_bytes, string_count, string_bytes;
	unsigned char const *name_offsets, *names, *string_offsets, *strings;
	struct halo2_mcc_placement placement;
	/* textures.dat beside the map (the bitmaps' pixels), opened when first
	read */
	FILE *textures;
	boolean textures_tried;
	unsigned long textures_size;
} halo2_mcc_globals;

/* (kept through dispose) one more each time a map loads */
static unsigned long halo2_mcc_load_count;

/* ---------- private code */

static unsigned long le32(
	void const *p)
{
	unsigned char const *b = (unsigned char const *)p;

	return (unsigned long)b[0] | ((unsigned long)b[1] << 8) | ((unsigned long)b[2] << 16) | ((unsigned long)b[3] << 24);
}

static void le32_set(
	void *p,
	unsigned long value)
{
	unsigned char *b = (unsigned char *)p;

	b[0] = (unsigned char)value;
	b[1] = (unsigned char)(value >> 8);
	b[2] = (unsigned char)(value >> 16);
	b[3] = (unsigned char)(value >> 24);
}

static boolean halo2_mcc_fail(
	char *why,
	long why_size,
	char const *text)
{
	if (why && why_size > 0)
		snprintf(why, (size_t)why_size, "%s", text);
	return FALSE;
}

static unsigned char const *file_image(
	struct halo2_mcc_file *file,
	unsigned long long offset,
	unsigned long long size)
{
	return file->pages_begun ? native_pages_read(&file->pages, offset, size) : NULL;
}

static void file_close(
	struct halo2_mcc_file *file)
{
	if (file->window)
		halo2_mcc_memory_release(file->window, file->window_size);
	if (file->pages_begun)
		native_pages_end(&file->pages);
	if (file->file.data)
		native_file_map_close(&file->file);
	memset(file, 0, sizeof(*file));
}

/* a file opened: its header checked, its pages set over its image (as
h2_tags.c's mcc_file_open and mcc_file_pages), its index read */
static boolean file_open(
	struct halo2_mcc_file *file,
	char const *path)
{
	FILE *stream = fopen(path, "rb");
	unsigned long long size = 0;
	unsigned char const *h, *index;
	unsigned long table, chunks, k;
	unsigned long long at = HALO2_MCC_HEADER_SIZE;

	memset(file, 0, sizeof(*file));
	if (!stream)
		return FALSE;
	if (fseek(stream, 0, SEEK_END) == 0)
	{
		long end = ftell(stream);

		size = end > 0 ? (unsigned long long)end : 0;
	}
	fclose(stream);
	if (size < HALO2_MCC_HEADER_SIZE || !native_file_map_open(&file->file, path, 0, size, TRUE))
		return FALSE;
	h = file->file.data;
	file->storage = h2_map_storage(h, (unsigned long)size, size);
	if (file->storage == _h2_map_stored_none)
		return FALSE;
	file->whole = le32(h + 8);
	file->index_offset = le32(h + 0x10);
	file->tag_size = le32(h + 0x14);
	file->index_address = le32(h + 0x2D0);
	if (file->index_offset < HALO2_MCC_HEADER_SIZE || file->index_offset >= file->whole ||
		file->tag_size < HALO2_MCC_INDEX_HEADER_SIZE || file->tag_size > file->whole - file->index_offset)
	{
		return FALSE;
	}
	if (file->storage == _h2_map_stored_whole)
	{
		if (!native_pages_begin(&file->pages, &file->file, NULL, file->whole, 1))
			return FALSE;
		file->pages_begun = TRUE;
		if (!native_pages_set(&file->pages, 0, NATIVE_PAGE_STORED, 0, file->whole, 0, file->whole))
			return FALSE;
	}
	else
	{
		table = le32(h + 0x310);
		chunks = le32(h + 0x314);
		if (!native_pages_begin(&file->pages, &file->file, NULL, file->whole, (long)chunks + 1))
			return FALSE;
		file->pages_begun = TRUE;
		if (!native_pages_set(&file->pages, 0, NATIVE_PAGE_STORED, 0, HALO2_MCC_HEADER_SIZE, 0, HALO2_MCC_HEADER_SIZE))
			return FALSE;
		for (k = 0; k < chunks; k++)
		{
			unsigned long stored = le32(h + table + 8 * k), offset = le32(h + table + 8 * k + 4);
			unsigned long long bytes = file->whole - at < HALO2_MCC_CHUNK_SIZE ? file->whole - at : HALO2_MCC_CHUNK_SIZE;
			boolean ok;

			if (at >= file->whole)
				return FALSE;
			/* (a chunk stored as it is: its size negative; else a 2-byte
			zlib header, then raw deflate) */
			if (stored & 0x80000000UL)
				ok = native_pages_set(&file->pages, (long)k + 1, NATIVE_PAGE_STORED, offset, (unsigned long)-(long)stored, at, bytes);
			else
				ok = stored > 2 && native_pages_set(&file->pages, (long)k + 1, NATIVE_PAGE_DEFLATE, offset + 2ULL, stored - 2ULL, at, bytes);
			if (!ok)
				return FALSE;
			at += bytes;
		}
		if (at != file->whole)
			return FALSE;
	}
	index = file_image(file, file->index_offset, HALO2_MCC_INDEX_HEADER_SIZE);
	if (!index || le32(index + 0x1C) != HALO2_MCC_TAGS)
		return FALSE;
	file->group_count = le32(index + 4);
	file->count = le32(index + 0x18);
	if (file->count == 0 || file->count > HALO2_MCC_MAXIMUM_TAGS || file->group_count > HALO2_MCC_MAXIMUM_GROUPS)
		return FALSE;
	/* (the tables' places are offsets from the index, inside the tags) */
	if (le32(index + 8) > file->tag_size || (unsigned long long)file->count * HALO2_MCC_INSTANCE_SIZE > file->tag_size - le32(index + 8) ||
		le32(index) > file->tag_size || (unsigned long long)file->group_count * HALO2_MCC_GROUP_SIZE > file->tag_size - le32(index))
	{
		return FALSE;
	}
	file->entries = file_image(file, (unsigned long long)file->index_offset + le32(index + 8),
		(unsigned long long)file->count * HALO2_MCC_INSTANCE_SIZE);
	file->groups = file->group_count ? file_image(file, (unsigned long long)file->index_offset + le32(index),
		(unsigned long long)file->group_count * HALO2_MCC_GROUP_SIZE) : NULL;
	file->open = file->entries != NULL && (file->groups != NULL || !file->group_count);
	return file->open;
}

/* whether [address, address + size) is in a file's tags (as its pointers
name them) */
static boolean file_tags_contain(
	struct halo2_mcc_file const *file,
	unsigned long address,
	unsigned long long size)
{
	unsigned long at = (address - file->index_address) & 0xFFFFFFFFUL;

	return file->open && at < file->tag_size && size <= file->tag_size - at;
}

/* a file's tags placed in the window at their addresses: from its lowest
tag's data (the index before it stays in the image: the slice has the
game's) to the tags' end */
static boolean file_place(
	struct halo2_mcc_file *file,
	unsigned long first)
{
	unsigned long end = file->index_address + file->tag_size;
	unsigned long low = first & ~(unsigned long)(HALO2_MCC_WINDOW_GRAIN - 1);
	unsigned long high = (end + HALO2_MCC_WINDOW_GRAIN - 1) & ~(unsigned long)(HALO2_MCC_WINDOW_GRAIN - 1);
	unsigned char const *bytes;

	if (first < file->index_address || first >= end || low < HALO2_MCC_WINDOW_LOW || high > HALO2_MCC_WINDOW_HIGH ||
		end < file->index_address)
	{
		return FALSE;
	}
	bytes = file_image(file, (unsigned long long)file->index_offset + (first - file->index_address), end - first);
	if (!bytes)
		return FALSE;
	file->window = halo2_mcc_memory_reserve(low, high - low);
	if (!file->window)
		return FALSE;
	file->window_size = high - low;
	memcpy(xbox_pointer(first), bytes, end - first);
	file->first = first;
	file->end = end;
	return TRUE;
}

/* the folder of path (with its separator) into directory */
static void directory_of(
	char const *path,
	char *directory,
	size_t size)
{
	char const *slash = strrchr(path, '/');
	char const *backslash = strrchr(path, '\\');
	size_t length;

	if (backslash && (!slash || backslash > slash))
		slash = backslash;
	length = slash ? (size_t)(slash - path) + 1 : 0;
	if (length >= size)
		length = 0;
	memcpy(directory, path, length);
	directory[length] = 0;
}

static boolean name_is_shared(
	char const *path)
{
	char const *slash = strrchr(path, '/');
	char const *backslash = strrchr(path, '\\');
	char const *name = path;

	if (slash)
		name = slash + 1;
	if (backslash && backslash + 1 > name)
		name = backslash + 1;
	return strcmp(name, "shared.map") == 0;
}

/* the Xbox header's layout (cache_files_halo2.h's struct, K s_cache_header)
filled from MCC's: the offsets of names and string ids are the image's */
static void header_normalize(
	unsigned char *xbox_bytes,
	unsigned char const *mcc,
	unsigned long long file_size)
{
	memset(xbox_bytes, 0, HALO2_XBOX_HEADER_SIZE);
	le32_set(xbox_bytes + 0x000, HALO2_MCC_HEAD);
	le32_set(xbox_bytes + 0x004, HALO2_MCC_VERSION);
	le32_set(xbox_bytes + 0x008, (unsigned long)file_size);
	le32_set(xbox_bytes + 0x010, le32(mcc + 0x10));
	le32_set(xbox_bytes + 0x014, le32(mcc + 0x14));
	/* (map_file_path: MCC's header has none; the scenario's path at 0x1BC) */
	memcpy(xbox_bytes + 0x140, mcc + 0x18, 2);
	le32_set(xbox_bytes + 0x164, le32(mcc + 0x30));
	le32_set(xbox_bytes + 0x168, le32(mcc + 0x38));
	le32_set(xbox_bytes + 0x16C, le32(mcc + 0x3C));
	le32_set(xbox_bytes + 0x170, le32(mcc + 0x34));
	memcpy(xbox_bytes + 0x198, mcc + 0xB0, 0x1F);
	memcpy(xbox_bytes + 0x1BC, mcc + 0xD0, 0xFF);
	le32_set(xbox_bytes + 0x2C0, le32(mcc + 0x20));
	le32_set(xbox_bytes + 0x2C4, le32(mcc + 0x24));
	le32_set(xbox_bytes + 0x2C8, le32(mcc + 0x28));
	le32_set(xbox_bytes + 0x2CC, le32(mcc + 0x2C));
	le32_set(xbox_bytes + 0x7FC, HALO2_MCC_FOOT);
}

/* ---------- public code */

boolean halo2_mcc_file_is_mcc(
	char const *path)
{
	unsigned char header[8];
	FILE *stream = fopen(path, "rb");
	boolean is = FALSE;

	if (stream)
	{
		is = fread(header, 1, sizeof(header), stream) == sizeof(header) && le32(header) == HALO2_MCC_HEAD &&
			le32(header + 4) == HALO2_MCC_VERSION;
		fclose(stream);
	}
	return is;
}

boolean halo2_mcc_loaded(
	void)
{
	return halo2_mcc_globals.loaded;
}

boolean halo2_mcc_load(
	char const *path,
	void *(*slice_alloc)(unsigned long size),
	void *header_out,
	void **slice_out,
	unsigned long *slice_size_out,
	char *why,
	long why_size)
{
	struct halo2_mcc_file *map = &halo2_mcc_globals.files[_halo2_mcc_source_map];
	struct halo2_mcc_file *shared = &halo2_mcc_globals.files[_halo2_mcc_source_shared];
	unsigned char const *h, *index;
	unsigned long first[2] = { 0xFFFFFFFFUL, 0xFFFFFFFFUL };
	unsigned long long slice_size;
	unsigned char *slice;
	unsigned long i, at, normalized_bytes = 0;
	char shared_path[1100];

	halo2_mcc_dispose();
	if (!file_open(map, path))
	{
		file_close(map);
		return halo2_mcc_fail(why, why_size, "not an MCC Halo 2 map (version 13), or its header or index is damaged");
	}
	directory_of(path, halo2_mcc_globals.directory, sizeof(halo2_mcc_globals.directory));
	/* (shared.map, for the tags this one lists without data) */
	if (!name_is_shared(path))
	{
		snprintf(shared_path, sizeof(shared_path), "%sshared.map", halo2_mcc_globals.directory);
		if (!file_open(shared, shared_path) || shared->count != map->count)
			file_close(shared);
	}

	/* each file's lowest tag, and every tag's data inside its file's tags */
	for (i = 0; i < map->count; i++)
	{
		unsigned char const *entry = map->entries + HALO2_MCC_INSTANCE_SIZE * i;
		unsigned long address = le32(entry + 8), size = le32(entry + 12);

		if (le32(entry) == 0xFFFFFFFFUL || (le32(entry + 4) & 0xFFFF) != i)
			continue;
		if (address)
		{
			if (file_tags_contain(map, address, size) && address < first[0])
				first[0] = address;
		}
		else if (shared->open)
		{
			unsigned char const *other = shared->entries + HALO2_MCC_INSTANCE_SIZE * i;

			address = le32(other + 8);
			size = le32(other + 12);
			if (le32(other + 4) == le32(entry + 4) && address && file_tags_contain(shared, address, size) && address < first[1])
				first[1] = address;
		}
	}
	if (first[0] == 0xFFFFFFFFUL)
	{
		halo2_mcc_dispose();
		return halo2_mcc_fail(why, why_size, "its index names none of its own tags");
	}
	/* (the two files' tags must not share an address: the multiplayer maps'
	are from 0x03200000, shared.map's from 0; the campaign's and the main
	menu's are from 0 as well, README.md) */
	if (shared->open && first[1] != 0xFFFFFFFFUL &&
		!(shared->index_address + shared->tag_size <= first[0] || map->index_address + map->tag_size <= first[1]))
	{
		halo2_mcc_dispose();
		return halo2_mcc_fail(why, why_size, "its tags' addresses overlap shared.map's (a campaign or menu map: not yet)");
	}
	if (!file_place(map, first[0]) || (shared->open && first[1] != 0xFFFFFFFFUL && !file_place(shared, first[1])))
	{
		halo2_mcc_dispose();
		return halo2_mcc_fail(why, why_size, "its tags can't be placed at their addresses in the window");
	}

	/* the names and string ids (the map's header's, in its image) */
	h = map->file.data;
	halo2_mcc_globals.name_count = le32(h + 0x20);
	halo2_mcc_globals.name_bytes = le32(h + 0x28);
	halo2_mcc_globals.string_count = le32(h + 0x30);
	halo2_mcc_globals.string_bytes = le32(h + 0x38);
	halo2_mcc_globals.names = file_image(map, le32(h + 0x24), halo2_mcc_globals.name_bytes);
	halo2_mcc_globals.name_offsets = file_image(map, le32(h + 0x2C), 4ULL * halo2_mcc_globals.name_count);
	halo2_mcc_globals.strings = file_image(map, le32(h + 0x34), halo2_mcc_globals.string_bytes);
	halo2_mcc_globals.string_offsets = file_image(map, le32(h + 0x3C), 4ULL * halo2_mcc_globals.string_count);
	if (!halo2_mcc_globals.names || !halo2_mcc_globals.name_offsets || halo2_mcc_globals.name_count != map->count)
	{
		halo2_mcc_dispose();
		return halo2_mcc_fail(why, why_size, "its tag names can't be read");
	}

	/* the slice: the tags header, the structure header's room, the groups,
	the instances, then the copies (their sizes first) */
	slice_size = HALO2_MCC_SLICE_TABLES + (unsigned long long)map->group_count * HALO2_MCC_GROUP_SIZE +
		(unsigned long long)map->count * HALO2_MCC_INSTANCE_SIZE;
	slice_size = (slice_size + 15) & ~15ULL;
	for (i = 0; i < map->count; i++)
	{
		unsigned char const *entry = map->entries + HALO2_MCC_INSTANCE_SIZE * i;
		unsigned long group = le32(entry), address = le32(entry + 8), bytes;

		if (group == 0xFFFFFFFFUL || !halo2_mcc_layout_differs(group))
			continue;
		if (!address && shared->open && le32(shared->entries + HALO2_MCC_INSTANCE_SIZE * i + 4) == le32(entry + 4))
			address = le32(shared->entries + HALO2_MCC_INSTANCE_SIZE * i + 8);
		if (!address || !halo2_mcc_contains(address, 4))
			continue;
		bytes = halo2_mcc_layout_size(group, address);
		slice_size += (bytes + 15) & ~15UL;
	}
	if (slice_size > 0x10000000ULL || !(slice = slice_alloc((unsigned long)slice_size)))
	{
		halo2_mcc_dispose();
		return halo2_mcc_fail(why, why_size, "its tag index's slice can't be had at the Xbox's tag memory");
	}
	memset(slice, 0, (size_t)slice_size);
	index = file_image(map, map->index_offset, HALO2_MCC_INDEX_HEADER_SIZE);

	/* the tags header (K s_cache_tags_header): the tables' addresses now
	the window's */
	{
		unsigned long groups_at = HALO2_MCC_SLICE_TABLES;
		unsigned long instances_at = groups_at + map->group_count * HALO2_MCC_GROUP_SIZE;
		unsigned char *instances = slice + instances_at;

		le32_set(slice + 0x00, map->group_count ? xbox_address(slice + groups_at) : 0);
		le32_set(slice + 0x04, map->group_count);
		le32_set(slice + 0x08, xbox_address(instances));
		le32_set(slice + 0x0C, le32(index + 0x0C));
		le32_set(slice + 0x10, le32(index + 0x10));
		le32_set(slice + 0x14, le32(index + 0x14));
		le32_set(slice + 0x18, map->count);
		le32_set(slice + 0x1C, HALO2_MCC_TAGS);
		if (map->group_count)
			memcpy(slice + groups_at, map->groups, (size_t)map->group_count * HALO2_MCC_GROUP_SIZE);
		at = (unsigned long)((instances_at + map->count * HALO2_MCC_INSTANCE_SIZE + 15) & ~15UL);

		/* the instances: the map's own tag where it has data, shared.map's
		where it lists one without; a tag of a group laid out differently
		its copy's */
		for (i = 0; i < map->count; i++)
		{
			unsigned char const *entry = map->entries + HALO2_MCC_INSTANCE_SIZE * i;
			unsigned char *instance = instances + HALO2_MCC_INSTANCE_SIZE * i;
			unsigned long group = le32(entry), datum = le32(entry + 4);
			unsigned long address = le32(entry + 8), size = le32(entry + 12);
			boolean from_shared = FALSE;

			memcpy(instance, entry, 8);
			if (group == 0xFFFFFFFFUL || (datum & 0xFFFF) != i)
				continue;
			if (address && !file_tags_contain(map, address, size))
				address = 0;
			if (!address && shared->open)
			{
				unsigned char const *other = shared->entries + HALO2_MCC_INSTANCE_SIZE * i;

				if (le32(other + 4) == datum && le32(other + 8) && file_tags_contain(shared, le32(other + 8), le32(other + 12)))
				{
					address = le32(other + 8);
					size = le32(other + 12);
					from_shared = TRUE;
				}
			}
			if (!address)
				continue;
			halo2_mcc_globals.placement.tags_with_data++;
			halo2_mcc_globals.placement.tags_in_shared += from_shared;
			if (halo2_mcc_layout_differs(group))
			{
				unsigned long bytes = halo2_mcc_layout_size(group, address);
				unsigned long copy = xbox_address(slice + at);

				if (!bytes || at + bytes > slice_size || !halo2_mcc_layout_copy(group, address, copy))
					continue;
				address = copy;
				size = bytes;
				at += (bytes + 15) & ~15UL;
				normalized_bytes += bytes;
				halo2_mcc_globals.placement.tags_normalized++;
			}
			le32_set(instance + 8, address);
			le32_set(instance + 12, size);
		}
	}

	header_normalize(header_out, h, map->file.size);
	halo2_mcc_globals.placement.first[0] = map->first;
	halo2_mcc_globals.placement.end[0] = map->end;
	halo2_mcc_globals.placement.first[1] = shared->first;
	halo2_mcc_globals.placement.end[1] = shared->end;
	halo2_mcc_globals.placement.slice_address = xbox_address(slice);
	halo2_mcc_globals.placement.slice_size = (unsigned long)slice_size;
	halo2_mcc_globals.placement.normalized_bytes = normalized_bytes;
	halo2_mcc_globals.loaded = TRUE;
	halo2_mcc_load_count++;
	*slice_out = slice;
	*slice_size_out = (unsigned long)slice_size;
	return TRUE;
}

void halo2_mcc_dispose(
	void)
{
	long k;

	for (k = 0; k < NUMBER_OF_HALO2_MCC_SOURCES; k++)
		file_close(&halo2_mcc_globals.files[k]);
	if (halo2_mcc_globals.textures)
		fclose(halo2_mcc_globals.textures);
	memset(&halo2_mcc_globals, 0, sizeof(halo2_mcc_globals));
}

void halo2_mcc_placement(
	struct halo2_mcc_placement *placement)
{
	*placement = halo2_mcc_globals.placement;
}

boolean halo2_mcc_contains(
	unsigned long address,
	unsigned long long size)
{
	long k;

	for (k = 0; k < NUMBER_OF_HALO2_MCC_SOURCES; k++)
	{
		struct halo2_mcc_file const *file = &halo2_mcc_globals.files[k];

		if (file->window && address >= file->first && address <= file->end && size <= file->end - address)
			return TRUE;
	}
	return FALSE;
}

char const *halo2_mcc_tag_name(
	long absolute_index)
{
	unsigned long offset;
	char const *name;

	if (!halo2_mcc_globals.loaded || absolute_index < 0 || (unsigned long)absolute_index >= halo2_mcc_globals.name_count)
		return "";
	offset = le32(halo2_mcc_globals.name_offsets + 4 * absolute_index);
	if (offset >= halo2_mcc_globals.name_bytes)
		return "";
	name = (char const *)halo2_mcc_globals.names + offset;
	return memchr(name, 0, halo2_mcc_globals.name_bytes - offset) ? name : "";
}

char const *halo2_mcc_string(
	unsigned long string_id)
{
	unsigned long index = string_id & 0xFFFFFFUL, offset;
	char const *text;

	if (!halo2_mcc_globals.loaded || !string_id || string_id == 0xFFFFFFFFUL || index >= halo2_mcc_globals.string_count ||
		!halo2_mcc_globals.strings || !halo2_mcc_globals.string_offsets)
	{
		return "";
	}
	offset = le32(halo2_mcc_globals.string_offsets + 4 * index);
	if (offset >= halo2_mcc_globals.string_bytes)
		return "";
	text = (char const *)halo2_mcc_globals.strings + offset;
	return memchr(text, 0, halo2_mcc_globals.string_bytes - offset) ? text : "";
}

unsigned long halo2_mcc_load_number(
	void)
{
	return halo2_mcc_load_count;
}

unsigned long halo2_mcc_string_count(
	void)
{
	return halo2_mcc_globals.loaded && halo2_mcc_globals.strings && halo2_mcc_globals.string_offsets ?
		halo2_mcc_globals.string_count : 0;
}

boolean halo2_mcc_resource_read(
	unsigned long reference,
	void *out,
	unsigned long size)
{
	static char const *const names[NUMBER_OF_HALO2_MCC_SOURCES] = { NULL, "mainmenu", "shared", "single_player_shared" };
	unsigned long source = (reference >> 30) & 3, offset = reference & 0x3FFFFFFFUL;
	struct halo2_mcc_file *file = &halo2_mcc_globals.files[source];
	unsigned char const *bytes;

	if (!halo2_mcc_globals.loaded || reference == 0xFFFFFFFFUL)
		return FALSE;
	/* (mainmenu.map's and single_player_shared.map's opened when first
	read: their images only, their tags never placed) */
	if (!file->open && source != _halo2_mcc_source_map)
	{
		char path[1100];

		snprintf(path, sizeof(path), "%s%s.map", halo2_mcc_globals.directory, names[source]);
		if (!file_open(file, path))
		{
			file_close(file);
			return FALSE;
		}
	}
	if (!file->open || offset > file->whole || size > file->whole - offset)
		return FALSE;
	bytes = file_image(file, offset, size);
	if (!bytes)
		return FALSE;
	memcpy(out, bytes, size);
	return TRUE;
}

/* a textures.dat entry (a bitmap's data_locations[0] and level_sizes[0]
on MCC): its chunk count, each chunk's stored size (negative: stored as it
is), then the chunks, each a zlib stream of HALO2_MCC_CHUNK_SIZE bytes but
the last. The same format the Ark's reader takes (port/linux/game/halo2/
h2_cache.c texture_read); this one reads into the caller's memory */
boolean halo2_mcc_texture_read(
	unsigned long offset,
	unsigned long stored_size,
	void *out,
	unsigned long capacity,
	unsigned long *out_size)
{
	unsigned char *stored;
	unsigned long count, k, at, written = 0;
	boolean ok = TRUE;

	*out_size = 0;
	if (!halo2_mcc_globals.loaded || offset == 0xFFFFFFFFUL || stored_size < 8)
		return FALSE;
	if (!halo2_mcc_globals.textures && !halo2_mcc_globals.textures_tried)
	{
		char path[1100];

		halo2_mcc_globals.textures_tried = TRUE;
		snprintf(path, sizeof(path), "%stextures.dat", halo2_mcc_globals.directory);
		halo2_mcc_globals.textures = fopen(path, "rb");
		if (halo2_mcc_globals.textures && !fseek(halo2_mcc_globals.textures, 0, SEEK_END))
		{
			long size = ftell(halo2_mcc_globals.textures);

			halo2_mcc_globals.textures_size = size > 0 ? (unsigned long)size : 0;
		}
	}
	if (!halo2_mcc_globals.textures || offset > halo2_mcc_globals.textures_size ||
		stored_size > halo2_mcc_globals.textures_size - offset || !(stored = malloc(stored_size)))
	{
		return FALSE;
	}
	if (fseek(halo2_mcc_globals.textures, (long)offset, SEEK_SET) ||
		fread(stored, 1, stored_size, halo2_mcc_globals.textures) != stored_size)
	{
		free(stored);
		return FALSE;
	}
	count = le32(stored);
	if (!count || count >= 4096 || 4 + 4 * count > stored_size)
	{
		free(stored);
		return FALSE;
	}
	at = 4 + 4 * count;
	for (k = 0; k < count && ok; k++)
	{
		long chunk = (long)le32(stored + 4 + 4 * k);
		unsigned long bytes = chunk < 0 ? (unsigned long)-chunk : (unsigned long)chunk;

		if (bytes > stored_size - at || written >= capacity)
		{
			ok = FALSE;
			break;
		}
		if (chunk < 0)
		{
			unsigned long take = bytes < capacity - written ? bytes : capacity - written;

			memcpy((unsigned char *)out + written, stored + at, take);
			ok = take == bytes;
			written += take;
		}
		else
		{
			uLongf length = (uLongf)(capacity - written < HALO2_MCC_CHUNK_SIZE ? capacity - written : HALO2_MCC_CHUNK_SIZE);

			ok = uncompress((Bytef *)out + written, &length, stored + at, (uLong)bytes) == Z_OK;
			written += (unsigned long)length;
		}
		at += bytes;
	}
	free(stored);
	*out_size = written;
	return ok;
}

unsigned long halo2_mcc_crc32(
	void const *bytes,
	unsigned long size)
{
	return (unsigned long)crc32(0, (Bytef const *)bytes, (uInt)size);
}

#endif
