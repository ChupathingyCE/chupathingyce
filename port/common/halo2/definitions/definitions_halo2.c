/*
DEFINITIONS_HALO2.C

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
blocks read through the window, and the loaded map's globals and scenario.
Including the headers here also makes every build check the records' Xbox
sizes and offsets.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): the blocks as
K/include/maps/tag_links.h has them. The bounds checks are ours.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "cache/cache_files_halo2.h"
#include "definitions_halo2.h"
#include "../mcc/halo2_mcc.h"

/* ---------- private code */

/* whether [address, address + size) lies in the loaded map's tag memory */
static boolean tag_memory_halo2_holds(
	unsigned long address,
	unsigned long long size)
{
	struct cache_file_halo2_header const *header = cache_files_halo2_header();
	unsigned long long first = CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS;
	unsigned long long end;

	/* (an MCC map's tags read as MCC keeps them lie at their own addresses,
	outside the slice: port/common/halo2/mcc) */
	if (halo2_mcc_loaded() && size <= 0xFFFFFFFFULL && halo2_mcc_contains(address, (unsigned long long)size))
		return TRUE;
	if (!header || header->tag_memory_size <= 0)
		return FALSE;
	end = first + (unsigned long)header->tag_memory_size;
	return address >= first && address <= end && size <= end - address;
}

/* ---------- public code */

boolean tag_block_halo2_valid(
	struct tag_block_halo2 const *block,
	long element_size)
{
	if (!block || block->count < 0 || element_size <= 0)
		return FALSE;
	if (!block->count)
		return TRUE;
	return block->address != 0 &&
		tag_memory_halo2_holds((unsigned long)block->address,
			(unsigned long long)block->count * (unsigned long long)element_size);
}

void *tag_block_halo2_element(
	struct tag_block_halo2 const *block,
	long index,
	long element_size)
{
	unsigned long address;

	if (!block || index < 0 || index >= block->count || element_size <= 0 || !block->address)
		return NULL;
	address = (unsigned long)block->address + (unsigned long)index * (unsigned long)element_size;
	if (!tag_memory_halo2_holds(address, (unsigned long long)element_size))
		return NULL;
	return xbox_pointer(address);
}

struct globals_halo2 *globals_halo2_get(void)
{
	if (!cache_files_halo2_loaded() || cache_files_halo2_globals_index() == NONE)
		return NULL;
	return (struct globals_halo2 *)tag_get(GLOBALS_HALO2_GROUP_TAG, cache_files_halo2_globals_index());
}

struct scenario_halo2 *scenario_halo2_get(void)
{
	if (!cache_files_halo2_loaded() || cache_files_halo2_scenario_index() == NONE)
		return NULL;
	return (struct scenario_halo2 *)tag_get(SCENARIO_HALO2_GROUP_TAG, cache_files_halo2_scenario_index());
}

#endif
