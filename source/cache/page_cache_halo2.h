/*
PAGE_CACHE_HALO2.H

Halo 2's page cache allocator (docs/halo2-engine.md): the allocator behind
the game's caches of sound, textures, geometry and animations. A cache owns
a run of pages in memory of its own; the allocator finds consecutive pages
for a new block, frees old blocks to make room, and keeps the blocks in a
list in the order of their pages. Each block's handle (a datum index: the
slot in the low 16 bits, the salt in the high 16) is shared with the
cache's own entry for it.

The records are host memory, as the Xbox's are virtual memory: nothing of
them is in the game state or a saved game.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/memory/physical_memory.h and K/src/memory/physical_memory.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __PAGE_CACHE_HALO2_H
#define __PAGE_CACHE_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	PAGE_CACHE_HALO2_NAME_SIZE = 32,
	/* K k_page_cache_limit_count: the smallest failed request per minimum age */
	PAGE_CACHE_HALO2_LIMIT_COUNT = 8,
	PAGE_CACHE_HALO2_MAXIMUM_TIME = 0x7FFFFFFF,
	PAGE_CACHE_HALO2_UNBOUNDED_LIMIT = 0x7FFFFFFF,
	PAGE_CACHE_HALO2_INITIAL_TIME = 1,
	PAGE_CACHE_HALO2_RESET_TIME = 0x101,
	PAGE_CACHE_HALO2_RETAINED_AGE = 0x100,
	/* K k_candidate_ring_size */
	PAGE_CACHE_HALO2_CANDIDATES = 256,
};

/* K e_page_cache_choice: which span of pages a reservation frees */
enum
{
	_page_cache_halo2_weighs_age_and_size = 0, /* (the animation cache's: not here yet, taken as the default) */
	_page_cache_halo2_frees_oldest, /* the smaller run wins ties */
	_page_cache_halo2_frees_greatest_age_per_page, /* an older run can win with more pages */
};

/* ---------- structures */

/* the cache's calls, each given a block's handle: the owner forgets the
block before it goes, and can call it busy to keep it */
typedef void (*page_cache_halo2_delete_proc)(long handle);
typedef boolean (*page_cache_halo2_busy_proc)(long handle);

/* K s_physical_block */
struct page_cache_halo2_block
{
	short salt; /* 0: the slot is free */
	short unknown02;
	long pages;
	long offset; /* first page, counted from the start of the cache */
	long next;
	long previous;
	long time; /* last use in cache ticks */
};

/* K s_page_cache_allocator */
struct page_cache_halo2
{
	char name[PAGE_CACHE_HALO2_NAME_SIZE];
	page_cache_halo2_delete_proc delete_proc;
	page_cache_halo2_busy_proc busy_proc;
	long choice;
	long page_count;
	long page_shift;
	long time;
	long first; /* both handles NONE when the cache is empty */
	long last;
	long limits[PAGE_CACHE_HALO2_LIMIT_COUNT];
	/* (K's record pool of blocks: ours, a plain array with salts) */
	long maximum_count;
	long actual_count;
	short next_salt;
	struct page_cache_halo2_block *blocks;
};

/* ---------- prototypes/PAGE_CACHE_HALO2.C */

/* an empty cache of page_count pages of 1 << page_shift bytes with room
for maximum_count blocks (K physical_memory_new @ physical_memory.h,
physical_memory_allocator_setup @retail 0x13d170); NULL out of memory */
struct page_cache_halo2 *page_cache_halo2_new(char const *name, long page_count, long page_shift, long maximum_count,
	page_cache_halo2_delete_proc delete_proc, page_cache_halo2_busy_proc busy_proc);
void page_cache_halo2_dispose(struct page_cache_halo2 *cache);

/* enough consecutive pages for size bytes: a block's handle, or NONE (K
physical_memory_allocator_reserve @retail 0x13d370). Busy blocks and
blocks at most minimum_age ticks old are kept */
long page_cache_halo2_reserve(struct page_cache_halo2 *cache, long size, long minimum_age);
/* K s_page_cache_allocator::block_delete @retail 0x13d830 */
void page_cache_halo2_block_delete(struct page_cache_halo2 *cache, long handle);
/* K physical_memory_flush @retail 0x13d2b0: every block, busy ones too */
void page_cache_halo2_flush(struct page_cache_halo2 *cache);
/* K physical_memory_new_frame (physical_memory.h): the clock a tick on, the
failed sizes forgotten */
void page_cache_halo2_new_frame(struct page_cache_halo2 *cache);
/* K physical_memory_used_pages @retail 0x13d950 */
long page_cache_halo2_used_pages(struct page_cache_halo2 *cache, long age);

/* the block of a handle (its slot), NULL if the handle names none */
struct page_cache_halo2_block *page_cache_halo2_block_get(struct page_cache_halo2 *cache, long handle);
/* a block dated now (the caches' "touch") */
void page_cache_halo2_block_touch(struct page_cache_halo2 *cache, long handle);

#endif

#endif
