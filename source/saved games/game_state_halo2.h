/*
GAME_STATE_HALO2.H

Halo 2's game state (docs/halo2-engine.md): the game state's Halo 2 branch.
One block of 0x3FE000 bytes (the CPU part from the bottom, 0x3BE000; the
video part from the top, 0x40000) taken from the top of Halo 2's physical
memory (physical_memory_map_halo2.h), so at the Xbox's own address. The
parts of the game take their pieces in a fixed order; the sizes go into a
checksum, and a saved state is loaded only where its checksum and base
address are this one's, because it holds pointers into itself. That is what
lets a checkpoint pass between Kirk's builds and ours.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/saves/game_state_memory.h (s_saved_state_header, the sizes),
K/src/saves/game_state_memory.cpp and K/src/saves/game_state_cache.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_STATE_HALO2_H
#define __GAME_STATE_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	GAME_STATE_HALO2_CPU_SIZE = 0x3BE000,
	GAME_STATE_HALO2_GPU_SIZE = 0x40000,
	GAME_STATE_HALO2_SIZE = GAME_STATE_HALO2_CPU_SIZE + GAME_STATE_HALO2_GPU_SIZE,
	GAME_STATE_HALO2_HEADER_SIZE = 0x1288,
	/* (the Xbox's: c_game_state_allocator, its vtable's address alone) */
	GAME_STATE_HALO2_ALLOCATOR_SIZE = 4,
	/* the map's full name and the build's (K k_cache_map_path_capacity,
	k_game_state_version_capacity) */
	GAME_STATE_HALO2_MAP_NAME_SIZE = 0x100,
	GAME_STATE_HALO2_VERSION_SIZE = 0x20,
	GAME_STATE_HALO2_OPTIONS_OFFSET = 0x130,
	GAME_STATE_HALO2_LOADED_PART_OFFSET = 0x1248,
};

/* ---------- structures */

/* the header at the block's start, saved with it (K s_saved_state_header):
the session options (K s_game_options) are kept as the Xbox's words until
the game options come over */
struct game_state_halo2_header
{
	long checksum;
	long base_address;
	char map_name[GAME_STATE_HALO2_MAP_NAME_SIZE];
	char version[GAME_STATE_HALO2_VERSION_SIZE];
	unsigned long map_identifier;
	unsigned long unknown12c;
	unsigned char options[GAME_STATE_HALO2_LOADED_PART_OFFSET - GAME_STATE_HALO2_OPTIONS_OFFSET];
	short loaded_level_part;
	unsigned char unknown124a[GAME_STATE_HALO2_HEADER_SIZE - GAME_STATE_HALO2_LOADED_PART_OFFSET - 2];
};

/* ---------- prototypes/GAME_STATE_HALO2.C */

/* the block taken (from Halo 2's physical memory, which must be reserved),
cleared, and its header and allocator reserved; FALSE if there is no room */
boolean game_state_halo2_allocate_storage(void);
void game_state_halo2_release_storage(void);
/* the allocator's word (retail's table of functions, 0x453498) written
again, as after every load; and read, for the tests. Never called through */
void game_state_halo2_allocator_after_load(void);
unsigned long game_state_halo2_allocator_word(void);
/* the allocator's block (K g_game_state_allocator): a data array keeps its
address, as the Xbox's does */
void *game_state_halo2_allocator(void);
boolean game_state_halo2_initialized(void);

/* the block, its header, and what is taken of it */
void *game_state_halo2_base(void);
struct game_state_halo2_header *game_state_halo2_header(void);
unsigned long game_state_halo2_checksum(void);
long game_state_halo2_cpu_used(void);
long game_state_halo2_gpu_used(void);

/* a piece from the bottom (the CPU part) or the top (the video part),
rounded up to 4 bytes, its size added to the checksum; NULL if it doesn't fit */
void *game_state_halo2_reserve_block(char const *name, char const *type, long size);
void *game_state_halo2_gpu_reserve_block(char const *name, char const *type, long size);
/* a piece whose address is a multiple of 1 << alignment_bits */
void *game_state_halo2_malloc_aligned(char const *name, char const *type, long size, long alignment_bits);

/* the header written as the Xbox writes it at a map's start (K: the map's
full name, the build's version, the map's identifier; the options later) */
void game_state_halo2_header_stamp(char const *map_name, char const *version, unsigned long map_identifier);
/* whether a saved header fits this block: its checksum and base address
(K game_state_header_fits_build's memory tests; its version and options
tests come with the game options) */
boolean game_state_halo2_header_fits(struct game_state_halo2_header const *header);

/* a checkpoint: the whole block copied out, and one copied back in if its
header fits (K game_state_cache_write and the restore) */
void game_state_halo2_copy_out(void *buffer);
boolean game_state_halo2_copy_in(void const *buffer);

#endif

#endif
