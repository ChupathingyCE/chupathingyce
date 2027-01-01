/*
SOUND_CACHE_HALO2.C

Halo 2's sound cache (sound_cache_halo2.h). Each function cites its
original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later): K/src/sound/sound_cache.cpp and
K/src/maps/cache_file_reads.cpp.

Ours: the reads finish at once (each file held open beside the map), a
chunk that lies outside its file or the cache is refused, and the entries
are a plain array with the page blocks' handles (K: a record pool whose
slots are the blocks' slots, datum_new_at_index_with_salt).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include "cache/page_cache_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "sound/sound_cache_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	SOUND_CACHE_HALO2_PATH_SIZE = 260,
	SOUND_CACHE_HALO2_INDEX_MASK = 0xFFFF,
	SOUND_CACHE_HALO2_SALT_SHIFT = 16,
};

/* the dependencies' file names, by a location's top two bits less one (K
e_map_dependency, cache_file_reads.cpp's slots) */
static char const *const sound_cache_halo2_dependency_names[SOUND_HALO2_LOCATION_FILE_COUNT] =
{
	NULL, "mainmenu.map", "shared.map", "single_player_shared.map"
};

/* ---------- globals */

static struct
{
	boolean initialized;
	struct page_cache_halo2 *pages;
	struct sound_cache_halo2_entry entries[SOUND_CACHE_HALO2_MAXIMUM_ENTRIES];
	/* K g_sound_cache_memory */
	unsigned char *memory;
	/* (ours) the files, opened when first read; a failed open is not tried
	again until the map changes */
	char map_path[SOUND_CACHE_HALO2_PATH_SIZE];
	FILE *files[SOUND_HALO2_LOCATION_FILE_COUNT];
	boolean open_failed[SOUND_HALO2_LOCATION_FILE_COUNT];
	long reads;
	long misses;
} sound_cache_halo2_globals;

/* ---------- private code */

static struct sound_cache_halo2_entry *sound_cache_halo2_entry_at(
	long cache_index)
{
	long index = cache_index & SOUND_CACHE_HALO2_INDEX_MASK;

	if (cache_index == NONE || index >= SOUND_CACHE_HALO2_MAXIMUM_ENTRIES)
		return NULL;
	return &sound_cache_halo2_globals.entries[index];
}

static unsigned char *sound_cache_halo2_block_memory(
	long cache_index)
{
	struct page_cache_halo2_block *block = page_cache_halo2_block_get(sound_cache_halo2_globals.pages, cache_index);

	if (!block)
		return NULL;
	return sound_cache_halo2_globals.memory + ((unsigned long)block->offset << SOUND_CACHE_HALO2_PAGE_SHIFT);
}

/* K sound_cache_entry_busy @retail 0x2189a0: a lock, a reference or an
unfinished read keeps the chunk */
static boolean sound_cache_halo2_entry_busy(
	long entry_index)
{
	struct sound_cache_halo2_entry *entry = sound_cache_halo2_entry_at(entry_index);

	if (!entry || !entry->salt)
		return FALSE;
	return entry->lock_count || entry->reference_count || !entry->read_finished;
}

/* K sound_cache_entry_delete @retail 0x2189e0: the chunk marked uncached
when its block goes, and its entry given back */
static void sound_cache_halo2_entry_delete(
	long entry_index)
{
	struct sound_cache_halo2_entry *entry = sound_cache_halo2_entry_at(entry_index);

	if (!entry || !entry->salt)
		return;
	if (entry->chunk)
		entry->chunk->cache_index = NONE;
	memset(entry, 0, sizeof(*entry));
}

/* the file of a location's top two bits (K cache_location_file_type) */
static FILE *sound_cache_halo2_file(
	long file_type)
{
	char path[SOUND_CACHE_HALO2_PATH_SIZE];
	char const *slash;

	if (file_type < 0 || file_type >= SOUND_HALO2_LOCATION_FILE_COUNT || !sound_cache_halo2_globals.map_path[0])
		return NULL;
	if (sound_cache_halo2_globals.files[file_type] || sound_cache_halo2_globals.open_failed[file_type])
		return sound_cache_halo2_globals.files[file_type];
	if (file_type == _sound_location_halo2_map)
		snprintf(path, sizeof(path), "%s", sound_cache_halo2_globals.map_path);
	else
	{
		/* (beside the map, in its folder: the map folder layout) */
		slash = strrchr(sound_cache_halo2_globals.map_path, '\\');
		if (!slash)
			slash = strrchr(sound_cache_halo2_globals.map_path, '/');
		if (slash)
			snprintf(path, sizeof(path), "%.*s%s", (int)(slash + 1 - sound_cache_halo2_globals.map_path),
				sound_cache_halo2_globals.map_path, sound_cache_halo2_dependency_names[file_type]);
		else
			snprintf(path, sizeof(path), "%s", sound_cache_halo2_dependency_names[file_type]);
	}
	sound_cache_halo2_globals.files[file_type] = fopen(path, "rb");
	if (!sound_cache_halo2_globals.files[file_type])
		sound_cache_halo2_globals.open_failed[file_type] = TRUE;
	return sound_cache_halo2_globals.files[file_type];
}

static void sound_cache_halo2_close_files(
	void)
{
	long i;

	for (i = 0; i < SOUND_HALO2_LOCATION_FILE_COUNT; i++)
	{
		if (sound_cache_halo2_globals.files[i])
			fclose(sound_cache_halo2_globals.files[i]);
		sound_cache_halo2_globals.files[i] = NULL;
		sound_cache_halo2_globals.open_failed[i] = FALSE;
	}
}

/* K sound_cache_load_chunk @retail 0x218a10: room found for the chunk and
its read made, in whole sectors. Without room the chunk stays unloaded */
static void sound_cache_halo2_load_chunk(
	struct sound_chunk_halo2 *chunk,
	long owner)
{
	unsigned long size = SOUND_CHUNK_HALO2_SIZE(chunk);
	long index;
	struct sound_cache_halo2_entry *entry;
	unsigned char *buffer;

	if (!size)
		return;
	index = page_cache_halo2_reserve(sound_cache_halo2_globals.pages, (long)size, 0);
	if (index == NONE)
	{
		sound_cache_halo2_globals.misses++;
		return;
	}
	buffer = sound_cache_halo2_block_memory(index);
	entry = sound_cache_halo2_entry_at(index);
	memset(entry, 0, sizeof(*entry));
	entry->salt = (short)((unsigned long)index >> SOUND_CACHE_HALO2_SALT_SHIFT);
	chunk->cache_index = index;
	entry->owner = owner;
	entry->chunk = chunk;
	/* (K reads whole sectors of 512 bytes past the chunk's end, from the
	disc; ours reads the chunk's bytes only) */
	/* (ours: a read that fails leaves silence, not old samples) */
	if (!sound_cache_halo2_read_location(chunk->file_offset, buffer, size))
		memset(buffer, 0, size);
	sound_cache_halo2_globals.reads++;
	entry->read_finished = TRUE;
}

/* ---------- public code */

boolean sound_cache_halo2_initialize(
	void)
{
	if (sound_cache_halo2_globals.initialized)
		return TRUE;
	memset(sound_cache_halo2_globals.entries, 0, sizeof(sound_cache_halo2_globals.entries));
	sound_cache_halo2_globals.pages = page_cache_halo2_new("xbox sound cache", SOUND_CACHE_HALO2_PAGE_COUNT,
		SOUND_CACHE_HALO2_PAGE_SHIFT, SOUND_CACHE_HALO2_MAXIMUM_ENTRIES, sound_cache_halo2_entry_delete,
		sound_cache_halo2_entry_busy);
	if (!sound_cache_halo2_globals.pages)
		return FALSE;
	sound_cache_halo2_globals.pages->choice = _page_cache_halo2_frees_greatest_age_per_page;
	sound_cache_halo2_globals.memory = physical_memory_halo2_malloc_fixed(SOUND_CACHE_HALO2_MEMORY_SIZE, PAGE_READWRITE);
	if (!sound_cache_halo2_globals.memory)
	{
		page_cache_halo2_dispose(sound_cache_halo2_globals.pages);
		sound_cache_halo2_globals.pages = NULL;
		return FALSE;
	}
	sound_cache_halo2_globals.reads = 0;
	sound_cache_halo2_globals.misses = 0;
	sound_cache_halo2_globals.initialized = TRUE;
	return TRUE;
}

void sound_cache_halo2_dispose(
	void)
{
	if (!sound_cache_halo2_globals.initialized)
		return;
	sound_cache_halo2_unload_map();
	sound_cache_halo2_set_map(NULL);
	page_cache_halo2_dispose(sound_cache_halo2_globals.pages);
	sound_cache_halo2_globals.pages = NULL;
	sound_cache_halo2_globals.memory = NULL;
	sound_cache_halo2_globals.initialized = FALSE;
}

boolean sound_cache_halo2_initialized(
	void)
{
	return sound_cache_halo2_globals.initialized;
}

void sound_cache_halo2_set_map(
	char const *map_path)
{
	sound_cache_halo2_close_files();
	sound_cache_halo2_globals.map_path[0] = 0;
	if (map_path)
		snprintf(sound_cache_halo2_globals.map_path, sizeof(sound_cache_halo2_globals.map_path), "%s", map_path);
}

boolean sound_cache_halo2_read_location(
	unsigned long location,
	void *buffer,
	unsigned long size)
{
	FILE *file = sound_cache_halo2_file((long)(location >> SOUND_HALO2_LOCATION_FILE_SHIFT));

	if (!file || !buffer)
		return FALSE;
	if (fseek(file, (long)(location & SOUND_HALO2_LOCATION_OFFSET_MASK), SEEK_SET))
		return FALSE;
	return fread(buffer, 1, size, file) == size;
}

/* Each acquisition dates the entry; a chunk can be locked while it
loads */
unsigned long sound_cache_halo2_chunk_acquire_page(
	long owner,
	struct sound_chunk_halo2 *chunk,
	unsigned long flags)
{
	unsigned long result = 0;
	struct sound_cache_halo2_entry *entry;

	if (!sound_cache_halo2_globals.initialized || !chunk)
		return 0;
	/* only a sound with a tag can start a read */
	if (chunk->cache_index == NONE && owner != NONE && (flags & _sound_cache_halo2_load_flag))
		sound_cache_halo2_load_chunk(chunk, owner);
	entry = sound_cache_halo2_entry(chunk);
	if (entry)
	{
		page_cache_halo2_block_touch(sound_cache_halo2_globals.pages, chunk->cache_index);
		/* (ours: every read has finished by now; K yields until it does) */
		if (entry->read_finished)
		{
			entry->used = TRUE;
			result = _sound_cache_halo2_read_finished_flag;
		}
		if (flags & _sound_cache_halo2_lock_flag)
		{
			entry->lock_count++;
			result |= _sound_cache_halo2_locked_flag;
		}
	}
	/* a chunk without a cache entry never counts as loading */
	if (!(result & _sound_cache_halo2_read_finished_flag) && entry)
		result |= _sound_cache_halo2_loading_flag;
	else
		result &= ~(unsigned long)_sound_cache_halo2_loading_flag;
	return result;
}

struct sound_cache_halo2_entry *sound_cache_halo2_entry(
	struct sound_chunk_halo2 const *chunk)
{
	struct sound_cache_halo2_entry *entry;

	if (!chunk || chunk->cache_index == NONE)
		return NULL;
	entry = sound_cache_halo2_entry_at(chunk->cache_index);
	if (!entry || !entry->salt || entry->salt != (short)((unsigned long)chunk->cache_index >> SOUND_CACHE_HALO2_SALT_SHIFT))
		return NULL;
	return entry;
}

unsigned char *sound_cache_halo2_chunk_get_data(
	struct sound_chunk_halo2 *chunk)
{
	struct sound_cache_halo2_entry *entry = sound_cache_halo2_entry(chunk);

	if (!entry)
		return NULL;
	if (entry->reference_count < SOUND_CACHE_HALO2_MAXIMUM_REFERENCES)
		entry->reference_count++;
	return sound_cache_halo2_block_memory(chunk->cache_index);
}

void sound_cache_halo2_chunk_unlock(
	struct sound_chunk_halo2 *chunk)
{
	struct sound_cache_halo2_entry *entry = sound_cache_halo2_entry(chunk);

	if (entry && entry->lock_count)
		entry->lock_count--;
}

void sound_cache_halo2_chunk_dereference(
	struct sound_chunk_halo2 *chunk)
{
	struct sound_cache_halo2_entry *entry = sound_cache_halo2_entry(chunk);

	if (entry && entry->reference_count)
		entry->reference_count--;
}

/* K waits up to five seconds, shared by every busy chunk, then frees even
chunks in use. (Ours: every read has finished at once, and the sound system
lets go of its locks before the map goes, so nothing is left to wait for) */
void sound_cache_halo2_unload_map(
	void)
{
	long index;

	if (!sound_cache_halo2_globals.initialized)
		return;
	for (index = 0; index < SOUND_CACHE_HALO2_MAXIMUM_ENTRIES; index++)
	{
		struct sound_cache_halo2_entry *entry = &sound_cache_halo2_globals.entries[index];

		if (entry->salt)
			page_cache_halo2_block_delete(sound_cache_halo2_globals.pages,
				((long)(unsigned short)entry->salt << SOUND_CACHE_HALO2_SALT_SHIFT) | index);
	}
}

void sound_cache_halo2_new_frame(
	void)
{
	if (sound_cache_halo2_globals.initialized)
		page_cache_halo2_new_frame(sound_cache_halo2_globals.pages);
}

long sound_cache_halo2_entry_count(
	void)
{
	return sound_cache_halo2_globals.pages ? sound_cache_halo2_globals.pages->actual_count : 0;
}

long sound_cache_halo2_used_pages(
	void)
{
	return sound_cache_halo2_globals.pages ? page_cache_halo2_used_pages(sound_cache_halo2_globals.pages, 0) : 0;
}

long sound_cache_halo2_reads(
	void)
{
	return sound_cache_halo2_globals.reads;
}

long sound_cache_halo2_misses(
	void)
{
	return sound_cache_halo2_globals.misses;
}

unsigned long sound_cache_halo2_memory_address(
	void)
{
	return sound_cache_halo2_globals.memory ? xbox_address(sound_cache_halo2_globals.memory) : 0;
}

#endif
