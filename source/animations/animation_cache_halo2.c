/*
ANIMATION_CACHE_HALO2.C

Halo 2's animation cache (animation_graph_halo2.h): the Xbox maps' clip
data kept in a graph's resources, read into 2 KB pages when a clip is
wanted. MCC's clips keep their data in their tags and never come here.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/animation/animation_cache.cpp. The pages are the page cache
allocator's (source/cache/page_cache_halo2.c), which frees the oldest
blocks to make room, as the Xbox's does. Ours: the read is synchronous
(the Xbox's is a file queue task the game waits for), and the advance
requests (urgent and predicted reads, K animation_cache_request_resource)
are left out: each resource is read when a clip first needs it.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "cseries_windows.h"
#include "math/real_math.h"
#include "cache/cache_files_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "cache/page_cache_halo2.h"
#include "animations/animation_graph_halo2.h"

#include <string.h>

/* ---------- globals */

static struct
{
	byte *memory;
	struct page_cache_halo2 *pages;
	/* K g_animation_cache_loads: each block's resource, by its slot */
	struct animation_resource_halo2 *resources[ANIMATION_CACHE_HALO2_BLOCK_CAPACITY];
	long reads;
	long evictions;
} animation_cache_halo2_globals;

/* ---------- private code */

/* K animation_cache_block_delete (@retail 0x1238f0): the resource forgets
its block */
static void animation_cache_halo2_block_delete(
	long handle)
{
	struct animation_resource_halo2 **resource = &animation_cache_halo2_globals.resources[(handle & 0xFFFF) %
		ANIMATION_CACHE_HALO2_BLOCK_CAPACITY];

	if (*resource)
		(*resource)->block_index = NONE;
	*resource = NULL;
	animation_cache_halo2_globals.evictions++;
}

/* ---------- public code */

/* K animation_cache_memory_initialize (@retail 0x123230): 3 MB for a
campaign's stage, 4 MB for the shared stage, from the stage's top (K
physical_memory_malloc_fixed) */
boolean animation_cache_halo2_initialize_for_new_map(
	boolean campaign)
{
	long size = campaign ? ANIMATION_CACHE_HALO2_CAMPAIGN_SIZE : ANIMATION_CACHE_HALO2_SHARED_SIZE;
	long tag_index, count = cache_files_halo2_tag_count();

	animation_cache_halo2_dispose_from_old_map();
	/* (ours) no block is held by a map's graph yet (the Xbox's files keep
	NONE there; ours says so for every graph) */
	for (tag_index = 0; tag_index < count; tag_index++)
	{
		struct animation_graph_halo2 *graph;
		long i;

		if (cache_files_halo2_tag_group(tag_index) != ANIMATION_GRAPH_HALO2_GROUP_TAG)
			continue;
		graph = animation_graph_halo2_get(tag_index);
		for (i = 0; graph && i < graph->resources.count; i++)
		{
			struct animation_resource_halo2 *resource =
				TAG_BLOCK_HALO2_GET(&graph->resources, i, struct animation_resource_halo2);

			if (resource)
				resource->block_index = NONE;
		}
	}
	animation_cache_halo2_globals.memory = (byte *)physical_memory_halo2_malloc_fixed(size, PAGE_READWRITE);
	if (!animation_cache_halo2_globals.memory)
		return FALSE;
	/* K animation_cache_initialize (@retail 0x123180) */
	animation_cache_halo2_globals.pages = page_cache_halo2_new("animation cache", size >> ANIMATION_CACHE_HALO2_PAGE_SHIFT,
		ANIMATION_CACHE_HALO2_PAGE_SHIFT, ANIMATION_CACHE_HALO2_BLOCK_CAPACITY, animation_cache_halo2_block_delete, NULL);
	if (!animation_cache_halo2_globals.pages)
	{
		animation_cache_halo2_globals.memory = NULL;
		return FALSE;
	}
	return TRUE;
}

/* K animation_cache_memory_dispose (@retail 0x1232e0): every block freed
(the stage gives the memory back when it ends) */
void animation_cache_halo2_dispose_from_old_map(
	void)
{
	if (animation_cache_halo2_globals.pages)
	{
		page_cache_halo2_flush(animation_cache_halo2_globals.pages);
		page_cache_halo2_dispose(animation_cache_halo2_globals.pages);
	}
	memset(&animation_cache_halo2_globals, 0, sizeof(animation_cache_halo2_globals));
}

/* K animation_cache_update: the clock a tick on (the queued requests it
retries aren't ours) */
void animation_cache_halo2_update(
	void)
{
	if (animation_cache_halo2_globals.pages)
		page_cache_halo2_new_frame(animation_cache_halo2_globals.pages);
}

/* K animation_cache_get_resource (@retail 0x1237e0) */
void *animation_cache_halo2_get_resource(
	struct animation_resource_halo2 *resource)
{
	struct page_cache_halo2_block *block;
	long handle;

	if (!animation_cache_halo2_globals.pages || resource->size <= 0)
		return NULL;
	if (resource->block_index != NONE &&
		(block = page_cache_halo2_block_get(animation_cache_halo2_globals.pages, resource->block_index)) != NULL &&
		animation_cache_halo2_globals.resources[(resource->block_index & 0xFFFF) % ANIMATION_CACHE_HALO2_BLOCK_CAPACITY] == resource)
	{
		page_cache_halo2_block_touch(animation_cache_halo2_globals.pages, resource->block_index);
		return animation_cache_halo2_globals.memory + ((unsigned long)block->offset << ANIMATION_CACHE_HALO2_PAGE_SHIFT);
	}
	/* K animation_cache_allocate_block at the current tick's protection (0:
	the blocks of this tick kept) */
	handle = page_cache_halo2_reserve(animation_cache_halo2_globals.pages, resource->size, 0);
	if (handle == NONE || !(block = page_cache_halo2_block_get(animation_cache_halo2_globals.pages, handle)))
		return NULL;
	if (!cache_files_halo2_location_read(resource->location, resource->size,
		animation_cache_halo2_globals.memory + ((unsigned long)block->offset << ANIMATION_CACHE_HALO2_PAGE_SHIFT)))
	{
		page_cache_halo2_block_delete(animation_cache_halo2_globals.pages, handle);
		return NULL;
	}
	animation_cache_halo2_globals.reads++;
	animation_cache_halo2_globals.resources[(handle & 0xFFFF) % ANIMATION_CACHE_HALO2_BLOCK_CAPACITY] = resource;
	resource->block_index = handle;
	return animation_cache_halo2_globals.memory + ((unsigned long)block->offset << ANIMATION_CACHE_HALO2_PAGE_SHIFT);
}

void animation_cache_halo2_statistics(
	long *reads,
	long *evictions)
{
	*reads = animation_cache_halo2_globals.reads;
	*evictions = animation_cache_halo2_globals.evictions;
}

#endif
