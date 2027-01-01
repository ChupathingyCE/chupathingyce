/*
SOUND_CACHE_HALO2.H

Halo 2's sound cache (docs/halo2-engine.md, kind 1 beside Halo 1's
cache/sound_cache.c): it reads the chunks of a sound from the map's cache
file or its dependencies (mainmenu.map, shared.map,
single_player_shared.map) into 3 MB of memory as playback needs them. It
tells which chunks are present and keeps those in use from being replaced.
A chunk's cache index names both its entry and the block of pages holding
its samples (page_cache_halo2.h).

The sample memory is the Xbox's: 192 pages of 16 KB from the top of Halo
2's memory (physical_memory_halo2_malloc_fixed), after the game state, as
K sound_system_initialize takes it in K program_initialize. The entries are
host memory, as the Xbox's are virtual memory.

Reads are ours: each file is opened when first read and read with the C
library, so a read finishes as it's asked for (K queues it on the async thread). The
location's top two bits name the file (sound_definitions_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/sound/sound_cache.h, K/src/sound/sound_cache.cpp and
K/src/maps/cache_file_reads.cpp (cache_file_queue_location_read).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_CACHE_HALO2_H
#define __SOUND_CACHE_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	/* K sound_cache.cpp */
	SOUND_CACHE_HALO2_PAGE_COUNT = 192,
	SOUND_CACHE_HALO2_PAGE_SHIFT = 14, /* 16 kilobytes */
	SOUND_CACHE_HALO2_MAXIMUM_ENTRIES = 512,
	SOUND_CACHE_HALO2_UNLOAD_WAIT_MILLISECONDS = 5000,
	SOUND_CACHE_HALO2_MAXIMUM_REFERENCES = 0xFF,
	SOUND_CACHE_HALO2_MEMORY_SIZE = SOUND_CACHE_HALO2_PAGE_COUNT << SOUND_CACHE_HALO2_PAGE_SHIFT,
	/* K k_cache_file_sector_size: a read ends on a sector boundary */
	SOUND_CACHE_HALO2_SECTOR_SIZE = 512,

	/* K e_sound_chunk_access_flag */
	_sound_cache_halo2_wait_flag = 0x1, /* for the read of the chunk */
	_sound_cache_halo2_load_flag = 0x2, /* load a missing chunk for its owner */
	_sound_cache_halo2_lock_flag = 0x4, /* take a lock even if the read is pending */

	/* K e_sound_cache_result */
	_sound_cache_halo2_loading_flag = 0x1,
	_sound_cache_halo2_read_finished_flag = 0x2,
	_sound_cache_halo2_locked_flag = 0x4,
};

/* ---------- structures */

struct sound_chunk_halo2;

/* One chunk in the cache (K s_sound_cache_entry). A pending read or either
nonzero count keeps the entry until the map's unload. (Host memory: the
chunk is a host pointer into tag memory) */
struct sound_cache_halo2_entry
{
	short salt; /* 0: free */
	unsigned char read_finished;
	unsigned char used; /* set on the first acquisition after loading */
	unsigned char lock_count;
	unsigned char reference_count;
	unsigned short unknown06;
	long owner; /* the tag index of the sound that asked for the read */
	struct sound_chunk_halo2 *chunk;
};

/* ---------- prototypes/SOUND_CACHE_HALO2.C */

/* K sound_cache_initialize @retail 0x2185d0: the entries, the page
allocator and the 3 MB of samples, from Halo 2's memory; FALSE if any of
them can't be had */
boolean sound_cache_halo2_initialize(void);
/* (ours) everything given back; the sample memory stays with its stage */
void sound_cache_halo2_dispose(void);
boolean sound_cache_halo2_initialized(void);

/* (ours) the files a map's chunks read from: the map's own path (as the
game options name it, d:\...), the dependencies beside it opened when first
read. NULL closes them */
void sound_cache_halo2_set_map(char const *map_path);

/* K sound_cache_chunk_acquire_page @retail 0x218850: the chunk's result
flags, or zero if it has no entry; flags can ask to load it (with an owner),
lock it or wait for its read */
unsigned long sound_cache_halo2_chunk_acquire_page(long owner, struct sound_chunk_halo2 *chunk, unsigned long flags);
/* K sound_cache_chunk_get_data @retail 0x218950: the chunk's samples, a
reference counted (up to 255). The chunk must be in the cache */
unsigned char *sound_cache_halo2_chunk_get_data(struct sound_chunk_halo2 *chunk);
/* the entry of a cached chunk (NULL: none) */
struct sound_cache_halo2_entry *sound_cache_halo2_entry(struct sound_chunk_halo2 const *chunk);
/* K sound_reference_release @retail 0x125ef0: one lock given back */
void sound_cache_halo2_chunk_unlock(struct sound_chunk_halo2 *chunk);
/* one reference given back (the stream codecs' packet_failed and
chunk_finished) */
void sound_cache_halo2_chunk_dereference(struct sound_chunk_halo2 *chunk);

/* K sound_cache_unload_map @retail 0x2186f0: every chunk freed, busy ones
after a shared five seconds */
void sound_cache_halo2_unload_map(void);
/* K sound_cache_new_frame @retail 0x218810 */
void sound_cache_halo2_new_frame(void);

/* (ours: K cache_file_queue_location_read @retail 0x213760, at once) size
bytes at a location into buffer; FALSE if the file isn't there or is
shorter */
boolean sound_cache_halo2_read_location(unsigned long location, void *buffer, unsigned long size);

/* (for the tests and the log) the entries in use, the pages taken, the
chunks read and the reads that found no room */
long sound_cache_halo2_entry_count(void);
long sound_cache_halo2_used_pages(void);
long sound_cache_halo2_reads(void);
long sound_cache_halo2_misses(void);
/* the sample memory's Xbox address */
unsigned long sound_cache_halo2_memory_address(void);

#endif

#endif
