/*
GEOMETRY_CACHE_HALO2.C

Halo 2's geometry cache (halo2_render.h): a level's and a model's sections
read from the map when first drawn and linked in place, in memory inside
the Xbox window, so the section's pointers are Xbox addresses as the
renderer reads them.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/geometry_fixups.cpp (fixup_group_apply @retail 0x223c70),
K/src/rendering/geometry_cache_memory.cpp (geometry_cache_memory_initialize
@retail 0x12d9f0), K/src/rendering/geometry_cache_blocks.cpp
(geometry_cache_block_acquire, geometry_cache_dispose_from_old_map).

Ours: the read is synchronous (the Xbox queues it and links it on a later
frame); the memory is handed out in order and given back all at once when
it runs out or the map ends (the Xbox's page cache evicts the oldest
blocks); every pointer a fixup writes is checked to lie in the block.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "cache/cache_files_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "halo2_render.h"

#include <string.h>

/* ---------- constants */

enum
{
	/* K geometry_cache_memory.cpp: k_geometry_cache_size (a solo campaign's
	is 0x680000) */
	GEOMETRY_CACHE_HALO2_SIZE = 0x700000,
	GEOMETRY_CACHE_HALO2_PAGE_SIZE = 0x1000,
	/* K geometry_cache_initialize: 512 entries */
	GEOMETRY_CACHE_HALO2_MAXIMUM_BLOCKS = 512,
};

/* ---------- globals */

static struct
{
	unsigned char *memory;
	long size;
	long used;
	long block_count;
	struct geometry_block_info_halo2 *blocks[GEOMETRY_CACHE_HALO2_MAXIMUM_BLOCKS];
	long reads;
	long resets;
} geometry_cache_halo2_globals;

/* ---------- private code */

static boolean geometry_cache_halo2_in_block(
	unsigned char const *base,
	long size,
	unsigned long long offset,
	unsigned long long bytes)
{
	(void)base;
	return offset <= (unsigned long long)size && bytes <= (unsigned long long)size - offset;
}

/* every block unlinked and the memory given back (ours: the Xbox's page
cache frees the oldest pages a block at a time) */
static void geometry_cache_halo2_flush(
	void)
{
	long index;

	for (index = 0; index < geometry_cache_halo2_globals.block_count; index++)
	{
		struct geometry_block_info_halo2 *block = geometry_cache_halo2_globals.blocks[index];
		struct fixup_pointer_halo2 *root =
			(struct fixup_pointer_halo2 *)((unsigned char *)block + block->owner_tag_section_offset);

		block->runtime_linked = FALSE;
		block->cache_block_index = NONE;
		root->count = 0;
		root->pointer = XBOX_NULL;
	}
	geometry_cache_halo2_globals.block_count = 0;
	geometry_cache_halo2_globals.used = 0;
}

/* K fixup_group_apply (@retail 0x223c70): the section's root in the tag,
then each array, data pointer and vertex stream in the resource data. base
is the eight-byte header before the section. (ours) an entry whose target or
data lies outside the block is skipped, and FALSE said */
static boolean geometry_cache_halo2_fixup_apply(
	struct geometry_block_info_halo2 *group,
	unsigned char *base)
{
	unsigned char *section_data = base + FIXUP_HALO2_BLOCK_HEADER_SIZE;
	struct fixup_pointer_halo2 *root = (struct fixup_pointer_halo2 *)((unsigned char *)group + group->owner_tag_section_offset);
	struct fixup_entry_halo2 const *entries = xbox_pointer(group->resources);
	boolean clean = TRUE;
	long entry_index;

	root->count = 1;
	root->pointer = xbox_address(section_data);
	for (entry_index = 0; entry_index < group->resource_count; entry_index++)
	{
		struct fixup_entry_halo2 const *entry = &entries[entry_index];
		unsigned long long resource;
		unsigned char *address;

		if (entry->offset == NONE)
			continue;
		resource = (unsigned long long)FIXUP_HALO2_BLOCK_HEADER_SIZE + (unsigned long)group->section_data_size +
			(unsigned long)entry->offset;
		if (entry->offset < 0 || entry->resource_size < 0 ||
			!geometry_cache_halo2_in_block(base, group->block_size, resource, (unsigned long)entry->resource_size))
		{
			clean = FALSE;
			continue;
		}
		address = base + resource;
		switch (entry->type)
		{
		case _fixup_entry_halo2_array:
		case _fixup_entry_halo2_data:
		{
			struct fixup_pointer_halo2 *target = (struct fixup_pointer_halo2 *)(section_data + entry->target_offset);

			if (!geometry_cache_halo2_in_block(base, group->block_size,
				FIXUP_HALO2_BLOCK_HEADER_SIZE + (unsigned long long)entry->target_offset, sizeof(*target)) ||
				(entry->type == _fixup_entry_halo2_array && !entry->element_size_or_target_index))
			{
				clean = FALSE;
				break;
			}
			target->count = entry->type == _fixup_entry_halo2_array ?
				entry->resource_size / entry->element_size_or_target_index : entry->resource_size;
			target->pointer = xbox_address(address);
			break;
		}
		default:
		{
			/* K: the stream in the section itself, or in an array an earlier
			entry linked; its data the buffer's start (the first vertex less
			data_offset), its header the trailer after it */
			struct geometry_stream_halo2 *stream;

			if (entry->element_size_or_target_index == FIXUP_HALO2_INLINE_TARGET_INDEX)
			{
				stream = (struct geometry_stream_halo2 *)(section_data + entry->target_offset);
			}
			else
			{
				struct fixup_pointer_halo2 const *array = (struct fixup_pointer_halo2 const *)(section_data + entry->target_offset);

				stream = array->pointer ? (struct geometry_stream_halo2 *)xbox_pointer(array->pointer) +
					entry->element_size_or_target_index : NULL;
			}
			if (!stream || (unsigned char *)stream < base ||
				!geometry_cache_halo2_in_block(base, group->block_size, (unsigned long long)((unsigned char *)stream - base),
					sizeof(*stream)) || !stream->stride)
			{
				clean = FALSE;
				break;
			}
			stream->vertex_count = (unsigned short)(short)((entry->resource_size - stream->offset) / stream->stride);
			stream->data = xbox_address(address) - (unsigned long)stream->data_offset;
			stream->buffer = xbox_address(&stream->inline_trailer);
			stream->inline_trailer.common = VERTEX_BUFFER_HALO2_ONE_REFERENCE;
			stream->inline_trailer.physical_address = (xbox_address(address) - (unsigned long)stream->data_offset) &
				VERTEX_BUFFER_HALO2_PHYSICAL_ADDRESS_MASK;
			stream->inline_trailer.resource_lock = 0;
			break;
		}
		}
	}
	return clean;
}

/* ---------- public code */

/* K geometry_cache_memory_initialize (@retail 0x12d9f0) for the map's
stage: the cache's pages from the stage's top (K physical_memory_malloc_fixed) */
boolean geometry_cache_halo2_initialize_for_new_map(
	void)
{
	long bytes = (GEOMETRY_CACHE_HALO2_SIZE / GEOMETRY_CACHE_HALO2_PAGE_SIZE) * GEOMETRY_CACHE_HALO2_PAGE_SIZE;

	geometry_cache_halo2_dispose_from_old_map();
	geometry_cache_halo2_globals.memory = physical_memory_halo2_malloc_fixed(bytes, PAGE_READWRITE);
	if (!geometry_cache_halo2_globals.memory)
		return FALSE;
	geometry_cache_halo2_globals.size = bytes;
	return TRUE;
}

/* K geometry_cache_dispose_from_old_map: every block freed (the stage gives
the memory back when it ends) */
void geometry_cache_halo2_dispose_from_old_map(
	void)
{
	geometry_cache_halo2_flush();
	memset(&geometry_cache_halo2_globals, 0, sizeof(geometry_cache_halo2_globals));
}

/* K geometry_cache_block_acquire: TRUE once the block is linked. Ours: read
at once (cache_files_halo2_location_read) into the next free bytes, then
linked (K fixup_group_apply) */
boolean geometry_cache_halo2_block_acquire(
	struct geometry_block_info_halo2 *block)
{
	unsigned char *base;
	long size;

	if (!block || block->section_data_size <= 0 || block->resource_data_size < 0 || block->block_size <= 0)
		return FALSE;
	if (block->runtime_linked)
		return TRUE;
	if (!geometry_cache_halo2_globals.memory)
		return FALSE;
	size = (block->block_size + 15) & ~15;
	if (size > geometry_cache_halo2_globals.size)
		return FALSE;
	if (geometry_cache_halo2_globals.used + size > geometry_cache_halo2_globals.size ||
		geometry_cache_halo2_globals.block_count >= GEOMETRY_CACHE_HALO2_MAXIMUM_BLOCKS)
	{
		geometry_cache_halo2_flush();
		geometry_cache_halo2_globals.resets++;
	}
	base = geometry_cache_halo2_globals.memory + geometry_cache_halo2_globals.used;
	if (!cache_files_halo2_location_read(block->block_offset, block->block_size, base))
		return FALSE;
	geometry_cache_halo2_globals.reads++;
	if (!geometry_cache_halo2_fixup_apply(block, base))
		return FALSE;
	geometry_cache_halo2_globals.used += size;
	block->cache_block_index = geometry_cache_halo2_globals.block_count;
	geometry_cache_halo2_globals.blocks[geometry_cache_halo2_globals.block_count++] = block;
	block->runtime_linked = TRUE;
	return TRUE;
}

/* (ours) what the cache holds, for the logs and tests */
void geometry_cache_halo2_statistics(
	long *reads,
	long *bytes_used,
	long *resets)
{
	*reads = geometry_cache_halo2_globals.reads;
	*bytes_used = geometry_cache_halo2_globals.used;
	*resets = geometry_cache_halo2_globals.resets;
}

#endif
