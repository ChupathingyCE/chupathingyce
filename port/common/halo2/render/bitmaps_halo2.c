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

Ours, for now: the full size only, read at once (K queues the read and
picks a level by the view's scale), into memory that is not given back
until the map ends (K's page cache frees the oldest pages: S8's
page_cache_halo2.c, next). Palette bitmaps are not drawn yet.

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
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include <xdk_d3d8.h>

#include <string.h>

/* ---------- constants */

#define BITMAP_TAG_HALO2 0x6269746DUL /* 'bitm' */

enum
{
	/* (ours) the pixels' memory, from the map's stage */
	BITMAPS_HALO2_MEMORY_SIZE = 20 * 1024 * 1024,
	BITMAPS_HALO2_TEXTURE_LIMIT = 1024,
	/* K k_texture_cache_page_size, k_cache_file_sector_size */
	BITMAPS_HALO2_PAGE_SIZE = 0x1000,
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
	long size;
	long used;
	D3DTexture textures[BITMAPS_HALO2_TEXTURE_LIMIT];
	long texture_count;
	long reads;
	long failures;
} bitmaps_halo2_globals;

/* ---------- private code */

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
pixels from the map's stage */
boolean bitmaps_halo2_initialize_for_new_map(
	void)
{
	long available = physical_memory_halo2_available();
	long bytes = BITMAPS_HALO2_MEMORY_SIZE;

	bitmaps_halo2_dispose_from_old_map();
	if (bytes > available)
		bytes = available & ~(long)(BITMAPS_HALO2_PAGE_SIZE - 1);
	if (bytes <= 0 || !(bitmaps_halo2_globals.memory = physical_memory_halo2_malloc_fixed(bytes, PAGE_READWRITE)))
		return FALSE;
	bitmaps_halo2_globals.size = bytes;
	return TRUE;
}

/* K texture_cache_dispose_from_old_map: the bitmaps forget their textures
(the stage gives the memory back) */
void bitmaps_halo2_dispose_from_old_map(
	void)
{
	memset(&bitmaps_halo2_globals, 0, sizeof(bitmaps_halo2_globals));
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
	long read_size;
	long slot;

	if (bitmap_tag_index == NONE || !bitmaps_halo2_globals.memory ||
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
	/* (ours) the texture's slot kept in the level's cache index, which is
	the cache's to use (K block_indices) */
	slot = bitmap->block_indices[0];
	if (slot >= 1 && slot <= bitmaps_halo2_globals.texture_count)
		return (struct D3DBaseTexture *)&bitmaps_halo2_globals.textures[slot - 1];
	if (slot == -2)
		return NULL;
	bitmap->block_indices[0] = -2;
	if (!(bitmap->flags & BITMAP_HALO2_IS_CACHED_FLAG) || bitmap->data_locations[0] == NONE || bitmap->level_sizes[0] <= 0 ||
		bitmaps_halo2_globals.texture_count >= BITMAPS_HALO2_TEXTURE_LIMIT)
	{
		return NULL;
	}
	/* K texture_cache_level_begin_load: the read covers whole sectors */
	read_size = (bitmap->level_sizes[0] + BITMAPS_HALO2_SECTOR_SIZE - 1) & ~(long)(BITMAPS_HALO2_SECTOR_SIZE - 1);
	if (bitmaps_halo2_globals.used + read_size > bitmaps_halo2_globals.size)
	{
		bitmaps_halo2_globals.failures++;
		return NULL;
	}
	texture = &bitmaps_halo2_globals.textures[bitmaps_halo2_globals.texture_count];
	if (!cache_files_halo2_location_read((unsigned long)bitmap->data_locations[0], read_size,
		bitmaps_halo2_globals.memory + bitmaps_halo2_globals.used) ||
		!bitmaps_halo2_build_texture(bitmap, bitmaps_halo2_globals.memory + bitmaps_halo2_globals.used, texture))
	{
		bitmaps_halo2_globals.failures++;
		return NULL;
	}
	bitmaps_halo2_globals.reads++;
	bitmaps_halo2_globals.used += (read_size + BITMAPS_HALO2_PAGE_SIZE - 1) & ~(long)(BITMAPS_HALO2_PAGE_SIZE - 1);
	bitmap->block_indices[0] = ++bitmaps_halo2_globals.texture_count;
	return (struct D3DBaseTexture *)texture;
}

void bitmaps_halo2_statistics(
	long *reads,
	long *bytes_used,
	long *failures)
{
	*reads = bitmaps_halo2_globals.reads;
	*bytes_used = bitmaps_halo2_globals.used;
	*failures = bitmaps_halo2_globals.failures;
}

#endif
