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

/* ---------- private code */

static struct loop_allocator_halo2_block *loop_allocator_halo2_block_of(
	XPTR(void) const *slot)
{
	return (struct loop_allocator_halo2_block *)xbox_pointer(*slot) - 1;
}

static struct loop_allocator_halo2_block *loop_allocator_halo2_block_at(
	unsigned int address)
{
	return xbox_pointer(address);
}

/* K loop_block_insert (@retail 0x18e4f0): a block of size bytes at the
address, between its neighbors */
static struct loop_allocator_halo2_block *loop_allocator_halo2_insert(
	struct loop_allocator_halo2 *loop,
	unsigned int address,
	long size,
	unsigned int previous,
	unsigned int next)
{
	struct loop_allocator_halo2_block *block = loop_allocator_halo2_block_at(address);

	block->size = size;
	block->next = next;
	block->previous = previous;
	if (!previous)
		loop->first = address;
	else
		loop_allocator_halo2_block_at(previous)->next = address;
	if (!next)
		loop->last = address;
	else
		loop_allocator_halo2_block_at(next)->previous = address;
	return block;
}

/* K loop_allocate_at_end (@retail 0x18e560) */
static struct loop_allocator_halo2_block *loop_allocator_halo2_at_end(
	struct loop_allocator_halo2 *loop,
	long size)
{
	unsigned int address = loop->last ? loop->last + (unsigned int)loop_allocator_halo2_block_at(loop->last)->size : loop->base;

	if (address + (unsigned int)size > loop->base + (unsigned int)loop->size)
		return NULL;
	return loop_allocator_halo2_insert(loop, address, size, loop->last, 0);
}

/* K loop_allocate_at_start (@retail 0x18e600) */
static struct loop_allocator_halo2_block *loop_allocator_halo2_at_start(
	struct loop_allocator_halo2 *loop,
	long size)
{
	unsigned int end = loop->first ? loop->first : loop->base + (unsigned int)loop->size;

	if (loop->base + (unsigned int)size > end)
		return NULL;
	return loop_allocator_halo2_insert(loop, loop->base, size, 0, loop->first);
}

/* K loop_allocate_in_gap (@retail 0x18e690): the first gap between two
blocks that fits */
static struct loop_allocator_halo2_block *loop_allocator_halo2_in_gap(
	struct loop_allocator_halo2 *loop,
	long size)
{
	unsigned int address = loop->first;

	while (address)
	{
		struct loop_allocator_halo2_block *block = loop_allocator_halo2_block_at(address);
		unsigned int next = block->next;

		if (next && address + (unsigned int)block->size + (unsigned int)size <= next)
			return loop_allocator_halo2_insert(loop, address + (unsigned int)block->size, size, address, next);
		address = next;
	}
	return NULL;
}

static long loop_allocator_halo2_block_size(
	long size)
{
	long block_size = (long)sizeof(struct loop_allocator_halo2_block) + size;

	if (block_size & (LOOP_ALLOCATOR_HALO2_ALIGNMENT - 1))
		block_size = (block_size | (LOOP_ALLOCATOR_HALO2_ALIGNMENT - 1)) + 1;
	return block_size;
}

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

/* K loop_allocate (@retail 0x18e2b0) */
boolean loop_allocator_halo2_allocate(
	struct loop_allocator_halo2 *loop,
	XPTR(void) *slot,
	long size)
{
	long block_size = loop_allocator_halo2_block_size(size);
	struct loop_allocator_halo2_block *block = NULL;

	if (size < 0)
		return FALSE;
	if (loop->reuses_gaps)
	{
		block = loop_allocator_halo2_in_gap(loop, block_size);
		if (!block)
			block = loop_allocator_halo2_at_start(loop, block_size);
	}
	if (!block)
		block = loop_allocator_halo2_at_end(loop, block_size);
	if (!block)
		return FALSE;
	block->owner = loop->disables_compaction ? 0 : xbox_address(slot);
	loop->free -= block->size;
	*slot = xbox_address(block + 1);
	return TRUE;
}

/* K loop_free (@retail 0x18e430) */
void loop_allocator_halo2_free(
	struct loop_allocator_halo2 *loop,
	XPTR(void) *slot)
{
	struct loop_allocator_halo2_block *block = loop_allocator_halo2_block_of(slot);

	loop->free += block->size;
	if (block->previous)
		loop_allocator_halo2_block_at(block->previous)->next = block->next;
	else
		loop->first = block->next;
	if (block->next)
		loop_allocator_halo2_block_at(block->next)->previous = block->previous;
	else
		loop->last = block->previous;
}

/* K loop_reallocate (@retail 0x18e340) */
boolean loop_allocator_halo2_reallocate(
	struct loop_allocator_halo2 *loop,
	XPTR(void) *slot,
	long size)
{
	struct loop_allocator_halo2_block *block = loop_allocator_halo2_block_of(slot);
	long block_size = loop_allocator_halo2_block_size(size);
	unsigned int end = block->next ? block->next : loop->base + (unsigned int)loop->size;
	XPTR(void) moved;

	if (xbox_address(block) + (unsigned int)block_size <= end)
	{
		loop->free += block->size - block_size;
		block->size = block_size;
		return TRUE;
	}
	if (!loop_allocator_halo2_allocate(loop, &moved, size))
		return FALSE;
	memcpy(xbox_pointer(moved), xbox_pointer(*slot), block->size - sizeof(*block));
	loop_allocator_halo2_free(loop, slot);
	loop_allocator_halo2_block_of(&moved)->owner = loop->disables_compaction ? 0 : xbox_address(slot);
	*slot = moved;
	return TRUE;
}

/* K loop_compact (@retail 0x18e470) */
void loop_allocator_halo2_compact(
	struct loop_allocator_halo2 *loop)
{
	unsigned int address = loop->base;
	unsigned int previous = 0;
	unsigned int current = loop->first;

	if (loop->disables_compaction || !current)
		return;
	while (current)
	{
		struct loop_allocator_halo2_block *block = loop_allocator_halo2_block_at(current);

		if (current > address)
		{
			memmove(xbox_pointer(address), block, block->size);
			current = address;
			block = loop_allocator_halo2_block_at(current);
			*(XPTR(void) *)xbox_pointer(block->owner) = current + (unsigned int)sizeof(*block);
		}
		block->previous = previous;
		if (previous)
			loop_allocator_halo2_block_at(previous)->next = current;
		else
			loop->first = current;
		address = current + (unsigned int)block->size;
		previous = current;
		current = block->next;
	}
	loop->last = previous;
}

#endif
