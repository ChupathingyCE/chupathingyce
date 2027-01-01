/*
BITMAPS_HALO2.C

Halo 2's bitmaps as textures (halo2_render.h): a bitmap's full-size pixels
read from the map into the map's memory, and the device's texture header
built over them. The device (port/linux/src/d3d8_gl.c) reads the Xbox's
formats and swizzled layout from the header, as it does for Halo 1.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/texture_cache_bitmaps.cpp (texture_cache_level_begin_load
@retail 0x12d5a0, texture_cache_level_build_texture @retail 0x12d6d0,
texture_cache_initialize_for_new_map @retail 0x12c1e0),
K/src/rendering/texture_creation.cpp (g_texture_hardware_format_table),
K/src/rendering/bitmap_layout.cpp (bitmap_get_mipmap_count @retail 0x359e0),
K/include/rendering/bitmap_layout.h (the header's packing).

The pages are the page cache allocator's (source/cache/page_cache_halo2.c),
which frees the oldest bitmaps, a page the measure, to make room, as K's
texture cache does (_page_cache_frees_greatest_age_per_page). Ours, for
now: the full size only, read at once (K queues the read and picks a
level by the view's scale).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "tag_files/tag_groups.h"
#include "cache/cache_files_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "cache/page_cache_halo2.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include <xdk_d3d8.h>

#include <stdlib.h>
#include <string.h>

/* ---------- constants */

#define BITMAP_TAG_HALO2 0x6269746DUL /* 'bitm' */

enum
{
	/* (ours) the pixels' memory, from the map's stage */
	BITMAPS_HALO2_MEMORY_SIZE = 20 * 1024 * 1024,
	/* K k_texture_cache_entry_limit */
	BITMAPS_HALO2_TEXTURE_LIMIT = 0x200,
	/* K k_texture_cache_page_bits, k_cache_file_sector_size */
	BITMAPS_HALO2_PAGE_SHIFT = 12,
	BITMAPS_HALO2_PAGE_SIZE = 1 << BITMAPS_HALO2_PAGE_SHIFT,
	/* (ours) in a bitmap's cache index: its read failed, not tried again */
	BITMAPS_HALO2_FAILED = -2,
	BITMAPS_HALO2_SECTOR_SIZE = 0x200,
	/* K bitmap_layout.h, texture_cache_bitmaps.cpp: the header's Format */
	TEXTURE_HALO2_FORMAT_BASE = 9,
	TEXTURE_HALO2_FORMAT_CUBE = 4,
	TEXTURE_HALO2_SURFACE_DIMENSIONS = 2,
	TEXTURE_HALO2_VOLUME_DIMENSIONS = 3,
	TEXTURE_HALO2_DIMENSION_BITS = 4,
	TEXTURE_HALO2_LEVEL_SHIFT = 16,
	TEXTURE_HALO2_FORMAT_AND_LEVEL_BITS = 12,
	TEXTURE_HALO2_FORMAT_SHIFT = 8,
	TEXTURE_HALO2_FORMAT_LINEAR_BASE = 0x10029,
	TEXTURE_HALO2_LINEAR_DIMENSION_BITS = 12,
	TEXTURE_HALO2_PITCH_UNIT = 64,
	/* K render_targets.h k_texture_header_common */
	TEXTURE_HALO2_HEADER_COMMON = 0x40001,
	/* K bitmap_layout.h */
	DEVICE_FORMAT_HALO2_OWN_COLOR = 0x33,
	DEVICE_FORMAT_HALO2_OWN_COLOR_LINEAR = 0x36,
	DEVICE_FORMAT_HALO2_PALETTE = 0xB,
};

/* K g_texture_hardware_format_table (texture_creation.cpp): the device's
format of each bitmap format, swizzled then linear (the values from K
bitmap_layout.h) */
static long const bitmaps_halo2_device_formats[2][NUMBER_OF_BITMAP_FORMATS_HALO2] =
{
	{
		0x19, 0x00, 0x01, 0x1A, NONE, NONE, 0x05, NONE, 0x02, 0x04, 0x07, 0x06,
		NONE, NONE, 0x0C, 0x0E, 0x0F, 0x0B, 0x0B, NONE, NONE, NONE, 0x28, 0x28
	},
	{
		0x1F, 0x13, 0x1B, 0x20, NONE, NONE, 0x11, NONE, 0x10, 0x1D, 0x1E, 0x12,
		NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, NONE, 0x17, 0x17
	}
};

/* ---------- globals */

static struct
{
	unsigned char *memory;
	struct page_cache_halo2 *pages;
	/* each page cache block's texture and bitmap, by the block's slot */
	D3DTexture textures[BITMAPS_HALO2_TEXTURE_LIMIT];
	struct bitmap_element_halo2 *owners[BITMAPS_HALO2_TEXTURE_LIMIT];
	long reads;
	long failures;
	long evictions;
} bitmaps_halo2_globals;

/* ---------- private code */

/* K texture_cache_block_delete: the bitmap forgets its texture when the page
cache frees its block */
static void bitmaps_halo2_block_delete(
	long handle)
{
	long slot = handle & 0xFFFF;

	if (handle == NONE || slot >= BITMAPS_HALO2_TEXTURE_LIMIT || !bitmaps_halo2_globals.owners[slot])
		return;
	bitmaps_halo2_globals.owners[slot]->block_indices[0] = NONE;
	bitmaps_halo2_globals.owners[slot] = NULL;
	bitmaps_halo2_globals.evictions++;
}

static long bitmaps_halo2_log2_floor(
	long value)
{
	long result = 0;

	while (value > 1)
	{
		value >>= 1;
		result++;
	}
	return result;
}

static boolean bitmaps_halo2_power_of_two(
	long value)
{
	return value > 0 && !(value & (value - 1));
}

/* K bitmap_get_mipmap_count (@retail 0x359e0) */
static short bitmaps_halo2_mipmap_count(
	short width,
	short height,
	short depth,
	short format,
	boolean linear,
	short maximum_levels)
{
	short result = 0;

	if (bitmaps_halo2_power_of_two(width) && bitmaps_halo2_power_of_two(height) && bitmaps_halo2_power_of_two(depth) && !linear)
	{
		long largest;

		if (format >= _bitmap_format_halo2_dxt1 && format <= _bitmap_format_halo2_dxt5)
		{
			largest = width / 4 > height / 4 ? width / 4 : height / 4;
			largest = largest > depth ? largest : depth;
		}
		else
		{
			largest = width > height ? width : height;
			largest = largest > depth ? largest : depth;
		}
		result = (short)bitmaps_halo2_log2_floor(largest);
	}
	return maximum_levels > result ? result : maximum_levels;
}

/* K bitmap_get_row_size for level 0 of a linear bitmap: its bytes a row */
static long bitmaps_halo2_linear_pitch(
	struct bitmap_element_halo2 const *bitmap)
{
	static unsigned char const bits[NUMBER_OF_BITMAP_FORMATS_HALO2] =
	{
		8, 8, 8, 16, 0, 0, 16, 0, 16, 16, 32, 32, 0, 0, 4, 8, 8, 8, 8, 0, 0, 0, 16, 16
	};

	return ((long)bitmap->width * bits[bitmap->format] + 7) / 8;
}

/* K texture_cache_level_build_texture (@retail 0x12d6d0), the full size */
static boolean bitmaps_halo2_build_texture(
	struct bitmap_element_halo2 const *bitmap,
	void *pixels,
	D3DTexture *texture)
{
	boolean own_color = (bitmap->flags & BITMAP_HALO2_HAS_OWN_COLOR_FORMAT_FLAG) &&
		(bitmap->format == _bitmap_format_halo2_color_8 || bitmap->format == _bitmap_format_halo2_alpha_8_color_8);
	long format;

	if (bitmap->format < 0 || bitmap->format >= NUMBER_OF_BITMAP_FORMATS_HALO2)
		return FALSE;
	texture->Data = 0;
	texture->Lock = 0;
	texture->Common = TEXTURE_HALO2_HEADER_COMMON;
	if (bitmap->flags & BITMAP_HALO2_LINEAR_FLAG)
	{
		long pitch = bitmaps_halo2_linear_pitch(bitmap);

		format = own_color ? DEVICE_FORMAT_HALO2_OWN_COLOR_LINEAR : bitmaps_halo2_device_formats[1][bitmap->format];
		if (format == NONE)
			return FALSE;
		texture->Format = ((unsigned long)format << TEXTURE_HALO2_FORMAT_SHIFT) | TEXTURE_HALO2_FORMAT_LINEAR_BASE;
		texture->Size = (((((unsigned long)(pitch - 1) / TEXTURE_HALO2_PITCH_UNIT) << TEXTURE_HALO2_LINEAR_DIMENSION_BITS) |
			(unsigned long)(bitmap->height - 1)) << TEXTURE_HALO2_LINEAR_DIMENSION_BITS) | (unsigned long)(bitmap->width - 1);
	}
	else
	{
		long levels = bitmaps_halo2_mipmap_count(bitmap->width, bitmap->height, bitmap->depth, bitmap->format, FALSE,
			bitmap->mipmap_count);

		format = own_color ? DEVICE_FORMAT_HALO2_OWN_COLOR : bitmaps_halo2_device_formats[0][bitmap->format];
		if (format == NONE)
			return FALSE;
		texture->Format = (((((((unsigned long)bitmaps_halo2_log2_floor(bitmap->depth) << TEXTURE_HALO2_DIMENSION_BITS) |
			(unsigned long)bitmaps_halo2_log2_floor(bitmap->height)) << TEXTURE_HALO2_DIMENSION_BITS) |
			(unsigned long)bitmaps_halo2_log2_floor(bitmap->width)) << TEXTURE_HALO2_FORMAT_AND_LEVEL_BITS | (unsigned long)format)
			<< TEXTURE_HALO2_DIMENSION_BITS | (bitmap->type == _bitmap_type_halo2_volume ?
				TEXTURE_HALO2_VOLUME_DIMENSIONS : TEXTURE_HALO2_SURFACE_DIMENSIONS)) << TEXTURE_HALO2_DIMENSION_BITS;
		texture->Format |= (bitmap->type == _bitmap_type_halo2_cube_map ? TEXTURE_HALO2_FORMAT_CUBE : 0) |
			((unsigned long)(levels + 1) << TEXTURE_HALO2_LEVEL_SHIFT) | TEXTURE_HALO2_FORMAT_BASE;
		texture->Size = 0;
	}
	D3DResource_Register((D3DResource *)texture, pixels);
	return TRUE;
}

/* ---------- public code */

/* K texture_cache_initialize_for_new_map (@retail 0x12c1e0): memory for
pixels from the map's stage, and the page allocator over it (K
texture_cache_initialize @retail 0x12c0d0) */
boolean bitmaps_halo2_initialize_for_new_map(
	void)
{
	long available = physical_memory_halo2_available();
	char const *small = getenv("HALO_H2_ENGINE_CACHE_SMALL");
	/* (debug) HALO_H2_ENGINE_CACHE_SMALL=1: 2 MB, so the page cache frees
	bitmaps every frame */
	long bytes = small && *small == '1' ? 2 * 1024 * 1024 : BITMAPS_HALO2_MEMORY_SIZE;

	bitmaps_halo2_dispose_from_old_map();
	if (bytes > available)
		bytes = available;
	bytes &= ~(long)(BITMAPS_HALO2_PAGE_SIZE - 1);
	if (bytes <= 0 || !(bitmaps_halo2_globals.memory = physical_memory_halo2_malloc_fixed(bytes, PAGE_READWRITE)))
		return FALSE;
	bitmaps_halo2_globals.pages = page_cache_halo2_new("xbox texture cache", bytes >> BITMAPS_HALO2_PAGE_SHIFT,
		BITMAPS_HALO2_PAGE_SHIFT, BITMAPS_HALO2_TEXTURE_LIMIT, bitmaps_halo2_block_delete, NULL);
	if (!bitmaps_halo2_globals.pages)
	{
		bitmaps_halo2_globals.memory = NULL;
		return FALSE;
	}
	bitmaps_halo2_globals.pages->choice = _page_cache_halo2_frees_greatest_age_per_page;
	return TRUE;
}

/* K texture_cache_dispose_from_old_map: the bitmaps forget their textures
(the stage gives the memory back) */
void bitmaps_halo2_dispose_from_old_map(
	void)
{
	if (bitmaps_halo2_globals.pages)
	{
		page_cache_halo2_flush(bitmaps_halo2_globals.pages);
		page_cache_halo2_dispose(bitmaps_halo2_globals.pages);
	}
	memset(&bitmaps_halo2_globals, 0, sizeof(bitmaps_halo2_globals));
}

/* K physical_memory_new_frame: the cache's clock a frame on */
void bitmaps_halo2_new_frame(
	void)
{
	if (bitmaps_halo2_globals.pages)
		page_cache_halo2_new_frame(bitmaps_halo2_globals.pages);
}

/* K texture_stage_try_tag_bitmap's lookup with K
texture_cache_bitmap_fetch_texture at full size: the index wraps at the
tag's count; NULL if the bitmap can't be drawn yet */
struct D3DBaseTexture *bitmaps_halo2_texture(
	long bitmap_tag_index,
	long bitmap_index)
{
	struct bitmap_tag_halo2 const *definition;
	struct bitmap_element_halo2 *bitmap;
	D3DTexture *texture;
	struct page_cache_halo2_block *block;
	unsigned char *pixels;
	long read_size;
	long handle;

	if (bitmap_tag_index == NONE || !bitmaps_halo2_globals.pages ||
		!(definition = tag_get(BITMAP_TAG_HALO2, bitmap_tag_index)) || definition->bitmaps.count <= 0)
	{
		return NULL;
	}
	bitmap_index %= definition->bitmaps.count;
	if (bitmap_index < 0 ||
		!(bitmap = TAG_BLOCK_HALO2_GET(&definition->bitmaps, bitmap_index, struct bitmap_element_halo2)))
	{
		return NULL;
	}
	/* K: the level's cache index (block_indices) names its page cache block */
	handle = bitmap->block_indices[0];
	if (handle == BITMAPS_HALO2_FAILED)
		return NULL;
	if (handle != NONE && page_cache_halo2_block_get(bitmaps_halo2_globals.pages, handle) &&
		bitmaps_halo2_globals.owners[handle & 0xFFFF] == bitmap)
	{
		page_cache_halo2_block_touch(bitmaps_halo2_globals.pages, handle);
		return (struct D3DBaseTexture *)&bitmaps_halo2_globals.textures[handle & 0xFFFF];
	}
	bitmap->block_indices[0] = NONE;
	if (!(bitmap->flags & BITMAP_HALO2_IS_CACHED_FLAG) || bitmap->data_locations[0] == NONE || bitmap->level_sizes[0] <= 0)
	{
		bitmap->block_indices[0] = BITMAPS_HALO2_FAILED;
		return NULL;
	}
	/* K texture_cache_level_begin_load: the read covers whole sectors */
	read_size = (bitmap->level_sizes[0] + BITMAPS_HALO2_SECTOR_SIZE - 1) & ~(long)(BITMAPS_HALO2_SECTOR_SIZE - 1);
	/* (the frame's bitmaps are kept: 0 ticks old) */
	handle = page_cache_halo2_reserve(bitmaps_halo2_globals.pages, read_size, 0);
	if (handle == NONE || !(block = page_cache_halo2_block_get(bitmaps_halo2_globals.pages, handle)))
	{
		/* (no room this frame: tried again on the next) */
		bitmaps_halo2_globals.failures++;
		return NULL;
	}
	pixels = bitmaps_halo2_globals.memory + ((unsigned long)block->offset << BITMAPS_HALO2_PAGE_SHIFT);
	texture = &bitmaps_halo2_globals.textures[handle & 0xFFFF];
	if (!cache_files_halo2_location_read((unsigned long)bitmap->data_locations[0], read_size, pixels) ||
		!bitmaps_halo2_build_texture(bitmap, pixels, texture))
	{
		page_cache_halo2_block_delete(bitmaps_halo2_globals.pages, handle);
		bitmap->block_indices[0] = BITMAPS_HALO2_FAILED;
		bitmaps_halo2_globals.failures++;
		return NULL;
	}
	bitmaps_halo2_globals.reads++;
	bitmaps_halo2_globals.owners[handle & 0xFFFF] = bitmap;
	bitmap->block_indices[0] = handle;
	return (struct D3DBaseTexture *)texture;
}

void bitmaps_halo2_statistics(
	long *reads,
	long *bytes_used,
	long *failures)
{
	*reads = bitmaps_halo2_globals.reads;
	*bytes_used = bitmaps_halo2_globals.pages ?
		page_cache_halo2_used_pages(bitmaps_halo2_globals.pages, PAGE_CACHE_HALO2_MAXIMUM_TIME) << BITMAPS_HALO2_PAGE_SHIFT : 0;
	*failures = bitmaps_halo2_globals.failures;
	if (shaders_halo2_debug() & 256)
		shaders_halo2_refused("bitmaps: %ld freed by the page cache", bitmaps_halo2_globals.evictions);
}

#endif
