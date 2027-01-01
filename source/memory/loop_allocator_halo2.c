/*
LOOP_ALLOCATOR_HALO2.C

Halo 2's loop allocators (loop_allocator_halo2.h). Each function cites its
original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/loop_allocator_halo2.h"
#include "saved games/game_state_halo2.h"

#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZE in object_lifecycle.cpp) */
typedef char loop_allocator_halo2_size_check[sizeof(struct loop_allocator_halo2) == LOOP_ALLOCATOR_HALO2_HEADER_SIZE ? 1 : -1];
typedef char loop_allocator_halo2_block_size_check[sizeof(struct loop_allocator_halo2_block) == 0x10 ? 1 : -1];
typedef char loop_allocator_halo2_flags_check[offsetof(struct loop_allocator_halo2, disables_compaction) == 0x3C ? 1 : -1];

/* ---------- public code */

/* K loop_allocator_initialize (@retail 0x18e250) */
void loop_allocator_halo2_initialize(
	struct loop_allocator_halo2 *loop,
	long size,
	char const *name)
{
	unsigned int mask = LOOP_ALLOCATOR_HALO2_ALIGNMENT - 1;

	memset(loop, 0, sizeof(*loop));
	loop->signature = LOOP_ALLOCATOR_HALO2_SIGNATURE;
	strncpy(loop->name, name, sizeof(loop->name));
	loop->name[sizeof(loop->name) - 1] = 0;
	loop->base = (xbox_address(loop) + (unsigned int)sizeof(*loop) + mask) & ~mask;
	loop->size = size;
	loop->free = size;
}

/* K game_state_loop_allocator_new (@retail 0x123dd0) */
struct loop_allocator_halo2 *loop_allocator_halo2_new_in_game_state(
	long size,
	char const *name)
{
	struct loop_allocator_halo2 *loop = game_state_halo2_reserve_block(name, "loop allocator",
		size + LOOP_ALLOCATOR_HALO2_OVERHEAD);

	if (loop)
		loop_allocator_halo2_initialize(loop, size, name);
	return loop;
}

#endif
