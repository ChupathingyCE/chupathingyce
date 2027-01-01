/*
GAME_STATE_HALO2.C

Halo 2's game state (game_state_halo2.h). Each function cites its original
in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later). The checksum is ours (memory/crc.c: the same reflected
CRC-32 from -1, not inverted, as K crc32_add_bytes @retail 0x163ba0).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "memory/crc.h"
#include "cache/physical_memory_map_halo2.h"
#include "saved games/game_state_halo2.h"

#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZE/CHECK_OFFSET, the same in every build) */
typedef char game_state_halo2_header_size_check[sizeof(struct game_state_halo2_header) == GAME_STATE_HALO2_HEADER_SIZE ? 1 : -1];
typedef char game_state_halo2_options_check[
	offsetof(struct game_state_halo2_header, options) == GAME_STATE_HALO2_OPTIONS_OFFSET ? 1 : -1];
typedef char game_state_halo2_loaded_part_check[
	offsetof(struct game_state_halo2_header, loaded_level_part) == GAME_STATE_HALO2_LOADED_PART_OFFSET ? 1 : -1];

enum
{
	/* K k_state_alignment_mask: CPU pieces round up to a dword */
	GAME_STATE_HALO2_ALIGNMENT_MASK = 3,
};

/* the word that holds c_game_state_allocator's table of functions on the
Xbox: retail's table is at 0x453498 (Kirk's docs/PROGRESS.md #1837), and
Kirk's builds write it again after every load (K
game_state_allocator_after_load @retail 0x124750). Ours writes the same
number, so a state saved here reads there, and never calls through it:
it is a number from another program (docs/halo2-engine.md) */
#define GAME_STATE_HALO2_ALLOCATOR_TABLE 0x453498UL

/* ---------- globals */

/* K s_game_state_globals g_game_state_globals (the fields the memory uses;
the checkpoint slots' come with the saves) */
static struct
{
	boolean initialized;
	unsigned char *base_address;
	long cpu_allocation_size;
	long video_bytes_allocated;
	unsigned long allocation_size_checksum;
	struct game_state_halo2_header *header;
	void *allocator;
} game_state_halo2_globals;

/* ---------- public code */

/* K game_state_allocate_storage (@retail 0x123b30) and K
game_state_cache_allocate (@retail 0x214f10): the block from
the top of the current stage, cleared; the header, then the allocator */
boolean game_state_halo2_allocate_storage(
	void)
{
	if (game_state_halo2_globals.initialized)
		return TRUE;
	game_state_halo2_globals.allocation_size_checksum = NONE;
	game_state_halo2_globals.cpu_allocation_size = 0;
	game_state_halo2_globals.video_bytes_allocated = 0;
	game_state_halo2_globals.base_address = physical_memory_halo2_malloc_fixed(GAME_STATE_HALO2_SIZE, PAGE_READWRITE);
	if (!game_state_halo2_globals.base_address)
		return FALSE;
	memset(game_state_halo2_globals.base_address, 0, GAME_STATE_HALO2_SIZE);
	/* (K opens both checkpoint files here: ours come with the saves) */
	game_state_halo2_globals.header = game_state_halo2_reserve_block("game state header", "header",
		sizeof(struct game_state_halo2_header));
	game_state_halo2_globals.initialized = TRUE;
	/* (K: a c_game_state_allocator made in place, its table of functions'
	address the block's only word. Ours is no C++ object: the word holds
	retail's number, and data arrays take their pieces through
	game_state_halo2_reserve_block) */
	game_state_halo2_globals.allocator = game_state_halo2_reserve_block("game state allocator", "allocator",
		GAME_STATE_HALO2_ALLOCATOR_SIZE);
	game_state_halo2_allocator_after_load();
	return TRUE;
}

/* K game_state_release_storage (@retail 0x123bf0): the memory itself stays
the stage's */
/* K game_state_allocator_after_load (@retail 0x124750): the word set again
after a load overwrote it. Nothing here reads it */
void game_state_halo2_allocator_after_load(
	void)
{
	if (game_state_halo2_globals.allocator)
		*(unsigned int *)game_state_halo2_globals.allocator = (unsigned int)GAME_STATE_HALO2_ALLOCATOR_TABLE;
}

void *game_state_halo2_allocator(
	void)
{
	return game_state_halo2_globals.allocator;
}

unsigned long game_state_halo2_allocator_word(
	void)
{
	return game_state_halo2_globals.allocator ? *(unsigned int const *)game_state_halo2_globals.allocator : 0;
}

void game_state_halo2_release_storage(
	void)
{
	memset(&game_state_halo2_globals, 0, sizeof(game_state_halo2_globals));
}

boolean game_state_halo2_initialized(
	void)
{
	return game_state_halo2_globals.initialized;
}

void *game_state_halo2_base(
	void)
{
	return game_state_halo2_globals.base_address;
}

struct game_state_halo2_header *game_state_halo2_header(
	void)
{
	return game_state_halo2_globals.header;
}

unsigned long game_state_halo2_checksum(
	void)
{
	return game_state_halo2_globals.allocation_size_checksum;
}

long game_state_halo2_cpu_used(
	void)
{
	return game_state_halo2_globals.cpu_allocation_size;
}

long game_state_halo2_gpu_used(
	void)
{
	return game_state_halo2_globals.video_bytes_allocated;
}

/* K game_state_reserve_block (@retail 0x123d40). The Xbox never checks the
room; ours gives NULL past the CPU part (as Halo 1's game_state_malloc
asserts) without moving on */
void *game_state_halo2_reserve_block(
	char const *name,
	char const *type,
	long size)
{
	long aligned_size = (size + GAME_STATE_HALO2_ALIGNMENT_MASK) & ~GAME_STATE_HALO2_ALIGNMENT_MASK;
	void *result;

	(void)name; (void)type;
	if (!game_state_halo2_globals.base_address || size < 0 ||
		game_state_halo2_globals.cpu_allocation_size + aligned_size > GAME_STATE_HALO2_CPU_SIZE)
	{
		return NULL;
	}
	result = game_state_halo2_globals.base_address + game_state_halo2_globals.cpu_allocation_size;
	game_state_halo2_globals.cpu_allocation_size += aligned_size;
	crc_checksum_buffer(&game_state_halo2_globals.allocation_size_checksum, &aligned_size, sizeof(aligned_size));
	return result;
}

/* (the video part, from the block's end: K game_state_memory.h "Video
allocations grow from the end"; its size in the checksum as the CPU part's) */
void *game_state_halo2_gpu_reserve_block(
	char const *name,
	char const *type,
	long size)
{
	long aligned_size = (size + GAME_STATE_HALO2_ALIGNMENT_MASK) & ~GAME_STATE_HALO2_ALIGNMENT_MASK;

	(void)name; (void)type;
	if (!game_state_halo2_globals.base_address || size < 0 ||
		game_state_halo2_globals.video_bytes_allocated + aligned_size > GAME_STATE_HALO2_GPU_SIZE)
	{
		return NULL;
	}
	game_state_halo2_globals.video_bytes_allocated += aligned_size;
	crc_checksum_buffer(&game_state_halo2_globals.allocation_size_checksum, &aligned_size, sizeof(aligned_size));
	return game_state_halo2_globals.base_address + GAME_STATE_HALO2_SIZE - game_state_halo2_globals.video_bytes_allocated;
}

/* K game_state_malloc_aligned (@retail 0x123d80) */
void *game_state_halo2_malloc_aligned(
	char const *name,
	char const *type,
	long size,
	long alignment_bits)
{
	long alignment = 1L << alignment_bits;
	unsigned char *result = game_state_halo2_reserve_block(name, type, size + alignment);
	unsigned long mask = (unsigned long)alignment - 1;

	if (!result)
		return NULL;
	return xbox_pointer((xbox_address(result) + mask) & ~mask);
}

void game_state_halo2_header_stamp(
	char const *map_name,
	char const *version,
	unsigned long map_identifier)
{
	struct game_state_halo2_header *header = game_state_halo2_globals.header;

	if (!header)
		return;
	header->checksum = (long)game_state_halo2_globals.allocation_size_checksum;
	header->base_address = (long)xbox_address(game_state_halo2_globals.base_address);
	strncpy(header->map_name, map_name ? map_name : "", sizeof(header->map_name) - 1);
	header->map_name[sizeof(header->map_name) - 1] = 0;
	strncpy(header->version, version ? version : "", sizeof(header->version) - 1);
	header->version[sizeof(header->version) - 1] = 0;
	header->map_identifier = map_identifier;
}

/* K game_state_header_fits_build (@retail 0x124520): the memory tests */
boolean game_state_halo2_header_fits(
	struct game_state_halo2_header const *header)
{
	return header && game_state_halo2_globals.initialized &&
		header->checksum == (long)game_state_halo2_globals.allocation_size_checksum &&
		header->base_address == (long)xbox_address(game_state_halo2_globals.base_address) &&
		header->map_name[0] && strchr(header->map_name, '\\') &&
		memchr(header->map_name, 0, sizeof(header->map_name));
}

void game_state_halo2_copy_out(
	void *buffer)
{
	if (game_state_halo2_globals.initialized)
		memcpy(buffer, game_state_halo2_globals.base_address, GAME_STATE_HALO2_SIZE);
}

boolean game_state_halo2_copy_in(
	void const *buffer)
{
	if (!game_state_halo2_header_fits((struct game_state_halo2_header const *)buffer))
		return FALSE;
	memcpy(game_state_halo2_globals.base_address, buffer, GAME_STATE_HALO2_SIZE);
	game_state_halo2_allocator_after_load();
	return TRUE;
}

#endif
