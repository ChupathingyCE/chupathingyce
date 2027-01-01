/*
LOOP_ALLOCATOR_HALO2.H

Halo 2's loop allocators: a pool of blocks kept in address order, in the
game state (the objects' memory) or elsewhere. The header is the Xbox's
(0x40 bytes) and its pointers are Xbox addresses, so a saved game keeps it
as the Xbox's does. Halo 1's object memory (source/memory/memory_pool.c)
is the same lineage with another header, and stays as it is.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/memory/loop_allocator.cpp,
K/include/memory/loop_allocator.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __LOOP_ALLOCATOR_HALO2_H
#define __LOOP_ALLOCATOR_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

#define LOOP_ALLOCATOR_HALO2_SIGNATURE 0x706F6F6CUL /* 'pool' */

enum
{
	LOOP_ALLOCATOR_HALO2_HEADER_SIZE = 0x40,
	LOOP_ALLOCATOR_HALO2_NAME_SIZE = 0x20,
	/* the header and room to align the first block to 16 bytes (K
	k_loop_allocator_overhead) */
	LOOP_ALLOCATOR_HALO2_OVERHEAD = 0x50,
	LOOP_ALLOCATOR_HALO2_ALIGNMENT = 16,
};

/* ---------- structures */

/* K s_loop_block: before each block's data */
struct loop_allocator_halo2_block
{
	long size;                      /* with the header and the padding */
	XPTR(XPTR(void)) owner;         /* moved with the block; 0 when compaction is off */
	XPTR(struct loop_allocator_halo2_block) next;
	XPTR(struct loop_allocator_halo2_block) previous;
};

/* K s_loop_allocator */
struct loop_allocator_halo2
{
	unsigned long signature;
	char name[LOOP_ALLOCATOR_HALO2_NAME_SIZE];
	XPTR(void) source;              /* 0 for storage the caller gave */
	XPTR(unsigned char) base;       /* the first usable byte, 16-aligned */
	long size;                      /* for blocks, without the header */
	long free;                      /* unused, gaps included */
	XPTR(struct loop_allocator_halo2_block) first;
	XPTR(struct loop_allocator_halo2_block) last;
	unsigned char disables_compaction;
	unsigned char reuses_gaps;
	unsigned char voice_pool_flag;
	unsigned char debug_headers;    /* (ours: never set; K's debug pools only) */
};

/* ---------- prototypes/LOOP_ALLOCATOR_HALO2.C */

/* an empty pool in the caller's storage of size + the overhead (K
loop_allocator_initialize @retail 0x18e250) */
void loop_allocator_halo2_initialize(struct loop_allocator_halo2 *loop, long size, char const *name);
/* a pool in the game state (K game_state_loop_allocator_new @retail
0x123dd0); NULL if it doesn't fit */
struct loop_allocator_halo2 *loop_allocator_halo2_new_in_game_state(long size, char const *name);


/* a block of size bytes for the caller's slot, an Xbox address in the
window that compaction moves with the block (K loop_allocate @retail
0x18e2b0: at the end, or first in a gap and at the start if the pool
reuses gaps); FALSE and the slot unchanged without room */
boolean loop_allocator_halo2_allocate(struct loop_allocator_halo2 *loop, XPTR(void) *slot, long size);
/* K loop_free (@retail 0x18e430): the block unlinked, the slot kept */
void loop_allocator_halo2_free(struct loop_allocator_halo2 *loop, XPTR(void) *slot);
/* K loop_reallocate (@retail 0x18e340): in place if it fits, else moved */
boolean loop_allocator_halo2_reallocate(struct loop_allocator_halo2 *loop, XPTR(void) *slot, long size);
/* K loop_compact (@retail 0x18e470): the blocks packed at the start, each
owner's slot moved with its block */
void loop_allocator_halo2_compact(struct loop_allocator_halo2 *loop);

#endif

#endif
