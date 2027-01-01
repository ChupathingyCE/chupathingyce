/*
PAGE_CACHE_HALO2.C

Halo 2's page cache allocator (page_cache_halo2.h). Each function cites
its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later): K/src/memory/physical_memory.cpp.

Ours: the block records are a plain array with salts (K's record pool in
the allocator's own memory), and a handle that names no block is refused.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cache/page_cache_halo2.h"

#include <stdlib.h>
#include <string.h>

/* ---------- constants */

enum
{
	PAGE_CACHE_HALO2_SALT_HIGH_BIT = 0x8000,
	PAGE_CACHE_HALO2_SALT_WRAP = 0xFFFF,
	PAGE_CACHE_HALO2_INDEX_MASK = 0xFFFF,
	PAGE_CACHE_HALO2_SALT_SHIFT = 16,
};

/* ---------- structures */

/* K s_block_candidate: a run of pages from a gap or a block's start */
struct page_cache_halo2_candidate
{
	long previous;
	long offset;
	long time;
	long pages;
};

/* ---------- private code */

static long page_cache_halo2_handle(
	struct page_cache_halo2 const *cache,
	long index)
{
	return ((long)(unsigned short)cache->blocks[index].salt << PAGE_CACHE_HALO2_SALT_SHIFT) | index;
}

/* K record_pool_allocate: the first free slot, with the pool's next salt */
static long page_cache_halo2_block_new(
	struct page_cache_halo2 *cache)
{
	long index;

	for (index = 0; index < cache->maximum_count; index++)
	{
		if (!cache->blocks[index].salt)
		{
			memset(&cache->blocks[index], 0, sizeof(cache->blocks[index]));
			cache->blocks[index].salt = cache->next_salt;
			cache->next_salt++;
			if ((unsigned short)cache->next_salt == PAGE_CACHE_HALO2_SALT_WRAP)
				cache->next_salt = (short)PAGE_CACHE_HALO2_SALT_HIGH_BIT;
			cache->actual_count++;
			return page_cache_halo2_handle(cache, index);
		}
	}
	return NONE;
}

/* K physical_memory_reset_time @retail 0x13d230: the clock back at 257,
the blocks' times moved with it */
static void page_cache_halo2_reset_time(
	struct page_cache_halo2 *cache)
{
	long index;

	cache->time = PAGE_CACHE_HALO2_RESET_TIME;
	for (index = 0; index < cache->maximum_count; index++)
	{
		struct page_cache_halo2_block *block = &cache->blocks[index];
		unsigned long age;

		if (!block->salt)
			continue;
		age = (unsigned long)(PAGE_CACHE_HALO2_MAXIMUM_TIME - block->time);
		block->time = age > PAGE_CACHE_HALO2_RETAINED_AGE ? 0 : (long)(PAGE_CACHE_HALO2_RETAINED_AGE - age);
	}
}

static long page_cache_halo2_pages_for_size(
	struct page_cache_halo2 const *cache,
	long size)
{
	long count = size >> cache->page_shift;

	if (size & ((1L << cache->page_shift) - 1))
		count++;
	return count;
}

/* K earlier_candidate */
static boolean page_cache_halo2_earlier(
	struct page_cache_halo2_candidate const *candidate,
	struct page_cache_halo2_candidate const *best)
{
	return candidate->time < best->time || (candidate->time == best->time && candidate->pages < best->pages);
}

/* ---------- public code */

struct page_cache_halo2 *page_cache_halo2_new(
	char const *name,
	long page_count,
	long page_shift,
	long maximum_count,
	page_cache_halo2_delete_proc delete_proc,
	page_cache_halo2_busy_proc busy_proc)
{
	struct page_cache_halo2 *cache;
	long i;

	if (page_count <= 0 || page_shift < 0 || page_shift > 24 || maximum_count <= 0 ||
		maximum_count > PAGE_CACHE_HALO2_INDEX_MASK)
	{
		return NULL;
	}
	/* (malloc and free, the game's pair: cseries.h names both, not calloc) */
	cache = malloc(sizeof(*cache));
	if (!cache)
		return NULL;
	memset(cache, 0, sizeof(*cache));
	cache->blocks = malloc((size_t)maximum_count * sizeof(*cache->blocks));
	if (!cache->blocks)
	{
		free(cache);
		return NULL;
	}
	memset(cache->blocks, 0, (size_t)maximum_count * sizeof(*cache->blocks));
	strncpy(cache->name, name, sizeof(cache->name));
	cache->name[sizeof(cache->name) - 1] = 0;
	cache->delete_proc = delete_proc;
	cache->busy_proc = busy_proc;
	cache->page_count = page_count;
	cache->page_shift = page_shift;
	cache->first = NONE;
	cache->last = NONE;
	cache->time = PAGE_CACHE_HALO2_INITIAL_TIME;
	cache->choice = _page_cache_halo2_frees_oldest;
	cache->maximum_count = maximum_count;
	/* (K record_pool_release_all: the salts start from the name's first two bytes) */
	memcpy(&cache->next_salt, cache->name, sizeof(cache->next_salt));
	cache->next_salt |= (short)PAGE_CACHE_HALO2_SALT_HIGH_BIT;
	for (i = 0; i < PAGE_CACHE_HALO2_LIMIT_COUNT; i++)
		cache->limits[i] = PAGE_CACHE_HALO2_UNBOUNDED_LIMIT;
	return cache;
}

void page_cache_halo2_dispose(
	struct page_cache_halo2 *cache)
{
	if (!cache)
		return;
	free(cache->blocks);
	free(cache);
}

struct page_cache_halo2_block *page_cache_halo2_block_get(
	struct page_cache_halo2 *cache,
	long handle)
{
	long index = handle & PAGE_CACHE_HALO2_INDEX_MASK;

	if (!cache || handle == NONE || index >= cache->maximum_count || !cache->blocks[index].salt ||
		cache->blocks[index].salt != (short)((unsigned long)handle >> PAGE_CACHE_HALO2_SALT_SHIFT))
	{
		return NULL;
	}
	return &cache->blocks[index];
}

void page_cache_halo2_block_touch(
	struct page_cache_halo2 *cache,
	long handle)
{
	struct page_cache_halo2_block *block = page_cache_halo2_block_get(cache, handle);

	if (block)
		block->time = cache->time;
}

void page_cache_halo2_block_delete(
	struct page_cache_halo2 *cache,
	long handle)
{
	struct page_cache_halo2_block *entry = page_cache_halo2_block_get(cache, handle);

	if (!entry)
		return;
	if (cache->delete_proc)
		cache->delete_proc(handle);
	if (entry->previous != NONE)
		cache->blocks[entry->previous & PAGE_CACHE_HALO2_INDEX_MASK].next = entry->next;
	else
		cache->first = entry->next;
	if (entry->next != NONE)
		cache->blocks[entry->next & PAGE_CACHE_HALO2_INDEX_MASK].previous = entry->previous;
	else
		cache->last = entry->previous;
	entry->salt = 0;
	cache->actual_count--;
}

void page_cache_halo2_flush(
	struct page_cache_halo2 *cache)
{
	long index;

	for (index = 0; cache && index < cache->maximum_count; index++)
	{
		if (cache->blocks[index].salt)
			page_cache_halo2_block_delete(cache, page_cache_halo2_handle(cache, index));
	}
}

void page_cache_halo2_new_frame(
	struct page_cache_halo2 *cache)
{
	long i;

	if (cache->time == PAGE_CACHE_HALO2_MAXIMUM_TIME)
		page_cache_halo2_reset_time(cache);
	else
		cache->time++;
	for (i = 0; i < PAGE_CACHE_HALO2_LIMIT_COUNT; i++)
		cache->limits[i] = PAGE_CACHE_HALO2_UNBOUNDED_LIMIT;
}

long page_cache_halo2_used_pages(
	struct page_cache_halo2 *cache,
	long age)
{
	long used_pages = 0;
	long index;

	for (index = 0; index < cache->maximum_count; index++)
	{
		struct page_cache_halo2_block const *block = &cache->blocks[index];

		if (!block->salt)
			continue;
		if ((unsigned long)(block->time + age) >= (unsigned long)cache->time ||
			(cache->busy_proc && cache->busy_proc(page_cache_halo2_handle(cache, index))))
		{
			used_pages += block->pages;
		}
	}
	return used_pages;
}

/* K physical_memory_allocator_reserve @retail 0x13d370. A span is a run of
pages that starts at a gap or at a block; the scan goes through the cache
once and grows many spans side by side, scoring each as soon as it has
enough pages. Busy blocks and blocks at most minimum_age ticks old end every
span that reaches them. The blocks that overlap the chosen pages are freed;
if the records are still full, the oldest eligible block goes for its
record */
long page_cache_halo2_reserve(
	struct page_cache_halo2 *cache,
	long size,
	long minimum_age)
{
	long pages = page_cache_halo2_pages_for_size(cache, size);
	long result = NONE;
	long limit_index = minimum_age < 0 ? 0 : (minimum_age >= PAGE_CACHE_HALO2_LIMIT_COUNT ?
		PAGE_CACHE_HALO2_LIMIT_COUNT - 1 : minimum_age);

	/* (ours: K clamps to 8, one past the limits, and reads the next field) */
	if (size <= 0 || pages > cache->page_count)
		return NONE;
	if (pages < cache->limits[limit_index] || limit_index <= 0)
	{
		static struct page_cache_halo2_candidate candidates[PAGE_CACHE_HALO2_CANDIDATES];
		struct page_cache_halo2_candidate best = { NONE, 0, 0, 0 };
		boolean have_best = FALSE;
		long oldest = NONE;
		unsigned long oldest_time = 0;
		long head = 0, tail = 0;
		long offset = 0;
		long current = cache->first;
		long previous = NONE;

		while (offset < cache->page_count)
		{
			long next_tail = (tail + 1) % PAGE_CACHE_HALO2_CANDIDATES;
			long segment_pages;
			long segment_time;
			long i;

			if (next_tail != head)
			{
				struct page_cache_halo2_candidate *candidate = &candidates[tail];

				candidate->previous = previous;
				candidate->offset = offset;
				candidate->time = 0;
				candidate->pages = 0;
				tail = next_tail;
			}
			/* a gap gives pages at time zero, a block its last use */
			if (current == NONE)
			{
				segment_time = 0;
				segment_pages = cache->page_count - offset;
				offset = cache->page_count;
			}
			else
			{
				struct page_cache_halo2_block *block = &cache->blocks[current & PAGE_CACHE_HALO2_INDEX_MASK];

				if (offset == block->offset)
				{
					boolean busy = cache->busy_proc && cache->busy_proc(current);

					segment_time = block->time;
					segment_pages = block->pages;
					if ((unsigned long)(block->time + minimum_age) >= (unsigned long)cache->time)
						busy = TRUE;
					else if (!busy && (oldest == NONE || (unsigned long)block->time < oldest_time))
					{
						oldest = current;
						oldest_time = (unsigned long)block->time;
					}
					previous = current;
					current = block->next;
					offset = block->pages + block->offset;
					/* no pending span can cross a protected block */
					if (busy)
					{
						head = tail;
						continue;
					}
				}
				else
				{
					segment_time = 0;
					segment_pages = block->offset - offset;
					offset = block->offset;
				}
			}
			for (i = head; i != tail; i = (i + 1) % PAGE_CACHE_HALO2_CANDIDATES)
			{
				struct page_cache_halo2_candidate *candidate = &candidates[i];

				if (segment_time > candidate->time)
					candidate->time = segment_time;
				candidate->pages += segment_pages;
				if (candidate->pages >= pages)
				{
					boolean better = FALSE;

					if (have_best)
					{
						if (cache->choice == _page_cache_halo2_frees_oldest)
							better = page_cache_halo2_earlier(candidate, &best);
						else
						{
							/* age per page, compared without dividing */
							long long age = cache->time - candidate->time > 0 ? cache->time - candidate->time : 0;
							long long best_age = cache->time - best.time > 0 ? cache->time - best.time : 0;

							better = (long long)best.pages * age > (long long)candidate->pages * best_age;
						}
					}
					if (!have_best || better)
					{
						best = *candidate;
						have_best = TRUE;
					}
					/* earlier starts have at least as many pages: the spans that
					fit come off the head of the ring */
					head = (head + 1) % PAGE_CACHE_HALO2_CANDIDATES;
				}
			}
		}
		if (have_best)
		{
			long index;

			/* only the blocks overlapping the pages asked for go */
			for (index = 0; index < cache->maximum_count; index++)
			{
				struct page_cache_halo2_block *block = &cache->blocks[index];

				if (block->salt && block->offset < best.offset + pages && block->offset + block->pages > best.offset)
				{
					long handle = page_cache_halo2_handle(cache, index);

					if (best.previous == handle)
						best.previous = block->previous;
					page_cache_halo2_block_delete(cache, handle);
				}
			}
			if (cache->actual_count == cache->maximum_count && oldest != NONE && page_cache_halo2_block_get(cache, oldest))
			{
				if (best.previous == oldest)
					best.previous = cache->blocks[oldest & PAGE_CACHE_HALO2_INDEX_MASK].previous;
				page_cache_halo2_block_delete(cache, oldest);
			}
			result = page_cache_halo2_block_new(cache);
			if (result != NONE)
			{
				struct page_cache_halo2_block *entry = &cache->blocks[result & PAGE_CACHE_HALO2_INDEX_MASK];

				/* in page order: after best.previous, or first */
				if (best.previous == NONE)
				{
					entry->previous = NONE;
					entry->next = cache->first;
					if (cache->first != NONE)
						cache->blocks[cache->first & PAGE_CACHE_HALO2_INDEX_MASK].previous = result;
					else
						cache->last = result;
					cache->first = result;
				}
				else
				{
					struct page_cache_halo2_block *before = &cache->blocks[best.previous & PAGE_CACHE_HALO2_INDEX_MASK];

					entry->previous = best.previous;
					entry->next = before->next;
					if (before->next != NONE)
						cache->blocks[before->next & PAGE_CACHE_HALO2_INDEX_MASK].previous = result;
					else
						cache->last = result;
					before->next = result;
				}
				entry->offset = best.offset;
				entry->pages = pages;
				entry->time = cache->time;
			}
		}
		/* the smallest failed request for this age, until the next tick */
		if (result == NONE && minimum_age == limit_index && cache->limits[limit_index] > pages)
			cache->limits[limit_index] = pages;
	}
	return result;
}

#endif
