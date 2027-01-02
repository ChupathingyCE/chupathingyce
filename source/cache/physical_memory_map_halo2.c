/*
PHYSICAL_MEMORY_MAP_HALO2.C

Halo 2's physical memory in nested stages (physical_memory_map_halo2.h).
Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later).

The Xbox's stages trust their callers (five stages, never checked; an
allocation that doesn't fit gives NULL but a zero address still moves the
front). Here a sixth stage is refused and a stage can't be left below the
first (ours); the arithmetic is the original's.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "cache/physical_memory_map_halo2.h"

#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_OFFSET/CHECK_SIZE: the same in every build) */
typedef char physical_memory_halo2_globals_size_check[sizeof(struct physical_memory_halo2_globals) == 0x34 ? 1 : -1];
typedef char physical_memory_halo2_tops_check[offsetof(struct physical_memory_halo2_globals, stage_tops) == 0x20 ? 1 : -1];

/* ---------- globals */

/* K g_physical_memory_stages */
static struct physical_memory_halo2_globals physical_memory_halo2_stages;
static void *physical_memory_halo2_block;
/* (ours) the desktop extension's front (bytes handed out above the Xbox's
limit) and the stage that took them */
static struct
{
	long used;
	long stage;
} physical_memory_halo2_extension;

/* ---------- public code */

/* K physical_memory_reserve_game_range (@retail 0x12b400), then the nested
stage K program_run (@retail 0x12190) begins before the game initializes */
boolean physical_memory_halo2_reserve(
	void)
{
	if (physical_memory_halo2_block)
		return TRUE;
	memset(&physical_memory_halo2_stages, 0, sizeof(physical_memory_halo2_stages));
	memset(&physical_memory_halo2_extension, 0, sizeof(physical_memory_halo2_extension));
	/* (K: the reservation's result is not checked; ours is, and it must
	be at the range's own address. Ours also takes the desktop's extension
	above the Xbox's limit, physical_memory_map_halo2.h) */
	physical_memory_halo2_block = XPhysicalAlloc(PHYSICAL_MEMORY_HALO2_LIMIT - PHYSICAL_MEMORY_HALO2_BASE +
		PHYSICAL_MEMORY_HALO2_EXTENSION_SIZE, PHYSICAL_MEMORY_HALO2_BASE, 0, PAGE_READWRITE);
	if (!physical_memory_halo2_block ||
		xbox_address(physical_memory_halo2_block) != (PHYSICAL_MEMORY_HALO2_BASE | PHYSICAL_MEMORY_HALO2_ADDRESS_FLAG))
	{
		if (physical_memory_halo2_block)
			XPhysicalFree(physical_memory_halo2_block);
		physical_memory_halo2_block = NULL;
		return FALSE;
	}
	physical_memory_halo2_stages.heap_depth = 0;
	physical_memory_halo2_stages.base_address = PHYSICAL_MEMORY_HALO2_BASE;
	physical_memory_halo2_stages.memory_limit = PHYSICAL_MEMORY_HALO2_LIMIT;
	physical_memory_halo2_stages.stage_bottoms[0] = PHYSICAL_MEMORY_HALO2_BASE;
	physical_memory_halo2_stages.stage_tops[0] = PHYSICAL_MEMORY_HALO2_LIMIT;
	physical_memory_halo2_begin_nested_heap();
	return TRUE;
}

/* K program_run's end (@retail 0x12190): the stages cleared and the range freed */
void physical_memory_halo2_release(
	void)
{
	memset(&physical_memory_halo2_stages, 0, sizeof(physical_memory_halo2_stages));
	memset(&physical_memory_halo2_extension, 0, sizeof(physical_memory_halo2_extension));
	if (physical_memory_halo2_block)
		XPhysicalFree(physical_memory_halo2_block);
	physical_memory_halo2_block = NULL;
}

boolean halo2_engine_active(
	void)
{
	return physical_memory_halo2_block != NULL;
}

boolean physical_memory_halo2_reserved(
	void)
{
	return physical_memory_halo2_block != NULL;
}

struct physical_memory_halo2_globals const *physical_memory_halo2_globals(
	void)
{
	return &physical_memory_halo2_stages;
}

/* K physical_memory_available (physical_memory_stages.h) */
long physical_memory_halo2_available(
	void)
{
	long stage = physical_memory_halo2_stages.heap_depth;

	return physical_memory_halo2_stages.stage_tops[stage] - physical_memory_halo2_stages.stage_bottoms[stage];
}

/* K physical_memory_malloc_low (map_tags_and_load_progress.cpp, inlined in
cache_files_load_map @retail 0x1228f0) */
void *physical_memory_halo2_malloc_low(
	long size,
	unsigned long protect)
{
	long stage = physical_memory_halo2_stages.heap_depth;
	long aligned_size = (long)(((unsigned long)size + PHYSICAL_MEMORY_HALO2_PAGE_SIZE - 1) & ~(unsigned long)(PHYSICAL_MEMORY_HALO2_PAGE_SIZE - 1));
	long address = physical_memory_halo2_stages.stage_bottoms[stage];
	long top = address + aligned_size;
	void *result;

	if (!physical_memory_halo2_block || size < 0 || top > physical_memory_halo2_stages.stage_tops[stage])
		return NULL;
	physical_memory_halo2_stages.stage_bottoms[stage] = top;
	if (!address)
		return NULL;
	result = xbox_pointer((unsigned long)address | PHYSICAL_MEMORY_HALO2_ADDRESS_FLAG);
	XPhysicalProtect(result, (unsigned long)aligned_size, protect);
	return result;
}

/* K physical_memory_malloc_fixed (physical_memory_stages.h) */
void *physical_memory_halo2_malloc_fixed(
	long size,
	unsigned long protect)
{
	long stage = physical_memory_halo2_stages.heap_depth;
	long aligned_size = (long)(((unsigned long)size + PHYSICAL_MEMORY_HALO2_PAGE_SIZE - 1) & ~(unsigned long)(PHYSICAL_MEMORY_HALO2_PAGE_SIZE - 1));
	long address = physical_memory_halo2_stages.stage_tops[stage] - aligned_size;
	void *result;

	if (!physical_memory_halo2_block || size < 0 || address < physical_memory_halo2_stages.stage_bottoms[stage])
		return NULL;
	physical_memory_halo2_stages.stage_tops[stage] = address;
	if (!address)
		return NULL;
	result = xbox_pointer((unsigned long)address | PHYSICAL_MEMORY_HALO2_ADDRESS_FLAG);
	XPhysicalProtect(result, (unsigned long)aligned_size, protect);
	return result;
}

/* K physical_memory_begin_nested_heap (physical_memory_stages.h): the new
stage starts with the current one's bounds */
boolean physical_memory_halo2_begin_nested_heap(
	void)
{
	long stage = physical_memory_halo2_stages.heap_depth;

	if (stage + 1 >= PHYSICAL_MEMORY_HALO2_STAGE_COUNT)
		return FALSE;
	physical_memory_halo2_stages.stage_bottoms[stage + 1] = physical_memory_halo2_stages.stage_bottoms[stage];
	physical_memory_halo2_stages.stage_tops[stage + 1] = physical_memory_halo2_stages.stage_tops[stage];
	physical_memory_halo2_stages.heap_depth = stage + 1;
	return TRUE;
}

/* (K main_map_resources.cpp: lowering heap_depth gives the stage back with
everything in it) */
void physical_memory_halo2_end_nested_heap(
	void)
{
	if (physical_memory_halo2_stages.heap_depth > 0)
		physical_memory_halo2_stages.heap_depth--;
	/* (ours) the extension goes back with the stage that took it */
	if (physical_memory_halo2_extension.used && physical_memory_halo2_stages.heap_depth < physical_memory_halo2_extension.stage)
		memset(&physical_memory_halo2_extension, 0, sizeof(physical_memory_halo2_extension));
}

/* (ours) the desktop's extension, a front from the Xbox's limit up */
void *physical_memory_halo2_malloc_extension(
	long size,
	unsigned long protect)
{
	long aligned_size = (long)(((unsigned long)size + PHYSICAL_MEMORY_HALO2_PAGE_SIZE - 1) & ~(unsigned long)(PHYSICAL_MEMORY_HALO2_PAGE_SIZE - 1));
	long address = PHYSICAL_MEMORY_HALO2_LIMIT + physical_memory_halo2_extension.used;
	void *result;

	if (!physical_memory_halo2_block || size <= 0 ||
		aligned_size > PHYSICAL_MEMORY_HALO2_EXTENSION_SIZE - physical_memory_halo2_extension.used)
	{
		return NULL;
	}
	if (!physical_memory_halo2_extension.used)
		physical_memory_halo2_extension.stage = physical_memory_halo2_stages.heap_depth;
	physical_memory_halo2_extension.used += aligned_size;
	result = xbox_pointer((unsigned long)address | PHYSICAL_MEMORY_HALO2_ADDRESS_FLAG);
	XPhysicalProtect(result, (unsigned long)aligned_size, protect);
	return result;
}

#endif
