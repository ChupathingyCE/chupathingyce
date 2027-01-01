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
K/include/rendering/bitmap_layout.h (the header's packing),
K/src/rendering/bitmap_pixels.cpp (bitmap_sample_color @retail 0x1362b0,
bitmap_read_pixel @retail 0x136140, bitmap_decode_pixel @retail 0x135ca0),
K/src/rendering/bitmap_layout.cpp (bitmap_get_swizzled_offsets @retail
0x358d0), K/src/rendering/s3tc.cpp (s3tc_decode_dxt1_pixel @retail
0x223ed0, s3tc_decode_dxt3_pixel @retail 0x224040, s3tc_decode_dxt5_pixel
@retail 0x224080), K/src/rendering/compressed_block_color.cpp
(s3tc_expand_rgb565): a pixel read on the processor, for surface lighting.

An MCC map's bitmaps (render/README.md) are read as MCC keeps them: the
0xA8 element (struct bitmap_element_mcc_halo2) in place, the pixels a
textures.dat entry (halo2_mcc_texture_read) holding every level, in the
formats the tag names (DXT1/3/5 blocks, a8r8g8b8, x8r8g8b8, y8, a8, v8u8),
unswizzled: the header says so to the device (D3DCOMMON_PORT_PC_LAYOUT, as
for Custom Edition's bitmaps: rows, a cube map's levels each the six faces'),
which samples them as they are. Nothing is transcoded.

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
#include "../mcc/halo2_mcc.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

#define BITMAP_TAG_HALO2 0x6269746DUL /* 'bitm' */

enum
{
	/* (ours) the pixels' memory, from the map's stage */
	BITMAPS_HALO2_MEMORY_SIZE = 20 * 1024 * 1024,
	/* (ours, a desktop limit for MCC's maps only; the Xbox's stays Kirk's
	20 MB) MCC stores its bitmaps larger (a8r8g8b8 where the Xbox has P8
	or DXT, and higher resolutions), so one frame's working set passes
	20 MB: Lockout's cam1 with its sky reads 26.6 MB, and Kirk's cache
	then fails the rest of the frame's bitmaps (it frees only bitmaps
	older than the frame). 01b's first hall reads about 80 MB; 128 MB, from
	the desktop's extension above the Xbox's range (physical_memory_map_halo2.h),
	holds every camera checked with room. Where there is no extension (the
	consoles) the stage's room, as before */
	BITMAPS_HALO2_MCC_MEMORY_SIZE = 128 * 1024 * 1024,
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
	unsigned char *pixels[BITMAPS_HALO2_TEXTURE_LIMIT];
	struct bitmap_element_halo2 *owners[BITMAPS_HALO2_TEXTURE_LIMIT];
	/* (MCC) the bytes each block's pixels hold */
	unsigned long sizes[BITMAPS_HALO2_TEXTURE_LIMIT];
	long reads;
	long failures;
	long evictions;
} bitmaps_halo2_globals;

/* ---------- private code */

/* an element's cache index: the Xbox's block_indices[0], MCC's at its own
place */
static long *bitmaps_halo2_block_index(
	struct bitmap_element_halo2 *bitmap)
{
	return halo2_mcc_loaded() ? &((struct bitmap_element_mcc_halo2 *)bitmap)->block_indices[0] : &bitmap->block_indices[0];
}

/* K texture_cache_block_delete: the bitmap forgets its texture when the page
cache frees its block */
static void bitmaps_halo2_block_delete(
	long handle)
{
	long slot = handle & 0xFFFF;

	if (handle == NONE || slot >= BITMAPS_HALO2_TEXTURE_LIMIT || !bitmaps_halo2_globals.owners[slot])
		return;
	*bitmaps_halo2_block_index(bitmaps_halo2_globals.owners[slot]) = NONE;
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

/* (ours) an MCC bitmap's pixels: every level the tag names, a DXT level at
least one 4x4 block, a cube's six faces, a volume's slices (textures.dat's
entries hold exactly these, render/README.md); 0: a format without a size */
static unsigned long bitmaps_halo2_mcc_bytes(
	struct bitmap_element_halo2 const *bitmap)
{
	static unsigned char const bits[NUMBER_OF_BITMAP_FORMATS_HALO2] =
	{
		8, 8, 8, 16, 0, 0, 16, 0, 16, 16, 32, 32, 0, 0, 4, 8, 8, 8, 8, 0, 0, 0, 16, 16
	};
	boolean dxt = bitmap->format >= _bitmap_format_halo2_dxt1 && bitmap->format <= _bitmap_format_halo2_dxt5;
	unsigned long total = 0;
	long level;

	if (bitmap->format < 0 || bitmap->format >= NUMBER_OF_BITMAP_FORMATS_HALO2 || !bits[bitmap->format] ||
		bitmap->width <= 0 || bitmap->height <= 0)
	{
		return 0;
	}
	for (level = 0; level <= bitmap->mipmap_count && level < 16; level++)
	{
		unsigned long width = (unsigned long)bitmap->width >> level, height = (unsigned long)bitmap->height >> level;
		unsigned long depth = (unsigned long)(bitmap->depth > 1 ? bitmap->depth : 1) >> level;

		width = width ? width : 1;
		height = height ? height : 1;
		depth = depth ? depth : 1;
		if (dxt)
		{
			width = (width + 3) & ~3UL;
			height = (height + 3) & ~3UL;
		}
		total += width * height * depth * bits[bitmap->format] / 8;
	}
	return total * (bitmap->type == _bitmap_type_halo2_cube_map ? 6 : 1);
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
	/* (MCC's pixels in rows, not swizzled, and a linear one's rows its
	width apart: the device reads them so) */
	if (halo2_mcc_loaded())
		texture->Common |= bitmap->flags & BITMAP_HALO2_LINEAR_FLAG ? D3DCOMMON_PORT_TIGHT_ROWS : D3DCOMMON_PORT_PC_LAYOUT;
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
	/* (ours) MCC's maps: BITMAPS_HALO2_MCC_MEMORY_SIZE from the desktop's
	extension above the Xbox's range (physical_memory_map_halo2.h); where
	there is none (the consoles), as the stage allows */
	if (halo2_mcc_loaded() && bytes == BITMAPS_HALO2_MEMORY_SIZE)
	{
		bytes = BITMAPS_HALO2_MCC_MEMORY_SIZE;
		bitmaps_halo2_globals.memory = physical_memory_halo2_malloc_extension(bytes, PAGE_READWRITE);
	}
	if (!bitmaps_halo2_globals.memory)
	{
		if (bytes > available)
			bytes = available;
		bytes &= ~(long)(BITMAPS_HALO2_PAGE_SIZE - 1);
		if (bytes <= 0 || !(bitmaps_halo2_globals.memory = physical_memory_halo2_malloc_fixed(bytes, PAGE_READWRITE)))
			return FALSE;
	}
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

boolean bitmaps_halo2_is_cube_map(
	long bitmap_tag_index,
	long bitmap_index)
{
	struct bitmap_tag_halo2 const *definition;
	struct bitmap_element_halo2 const *bitmap;

	if (bitmap_tag_index == NONE || !(definition = tag_get(BITMAP_TAG_HALO2, bitmap_tag_index)) ||
		definition->bitmaps.count <= 0)
	{
		return FALSE;
	}
	bitmap = bitmaps_halo2_element(definition, bitmap_index % definition->bitmaps.count);
	return bitmap && bitmap->type == _bitmap_type_halo2_cube_map;
}

/* a bitmap tag's element at index: the Xbox's 0x74-byte one, or MCC's
0xA8-byte one (its fields to 0x1C the same; the rest by
bitmaps_halo2_block_index and the MCC struct); NULL outside the block */
struct bitmap_element_halo2 *bitmaps_halo2_element(
	struct bitmap_tag_halo2 const *definition,
	long index)
{
	return tag_block_halo2_element(&definition->bitmaps, index, halo2_mcc_loaded() ?
		(long)sizeof(struct bitmap_element_mcc_halo2) : (long)sizeof(struct bitmap_element_halo2));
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
	long location;
	long stored;
	long pixel_bytes;
	boolean read;

	if (bitmap_tag_index == NONE || !bitmaps_halo2_globals.pages ||
		!(definition = tag_get(BITMAP_TAG_HALO2, bitmap_tag_index)) || definition->bitmaps.count <= 0)
	{
		return NULL;
	}
	bitmap_index %= definition->bitmaps.count;
	if (bitmap_index < 0 || !(bitmap = bitmaps_halo2_element(definition, bitmap_index)))
		return NULL;
	/* K: the level's cache index (block_indices) names its page cache block */
	handle = *bitmaps_halo2_block_index(bitmap);
	if (handle == BITMAPS_HALO2_FAILED)
		return NULL;
	if (handle != NONE && page_cache_halo2_block_get(bitmaps_halo2_globals.pages, handle) &&
		bitmaps_halo2_globals.owners[handle & 0xFFFF] == bitmap)
	{
		page_cache_halo2_block_touch(bitmaps_halo2_globals.pages, handle);
		return (struct D3DBaseTexture *)&bitmaps_halo2_globals.textures[handle & 0xFFFF];
	}
	*bitmaps_halo2_block_index(bitmap) = NONE;
	if (halo2_mcc_loaded())
	{
		struct bitmap_element_mcc_halo2 const *mcc = (struct bitmap_element_mcc_halo2 const *)bitmap;

		location = mcc->data_locations[0];
		stored = mcc->level_sizes[0];
		pixel_bytes = (long)bitmaps_halo2_mcc_bytes(bitmap);
	}
	else
	{
		location = bitmap->data_locations[0];
		stored = pixel_bytes = bitmap->level_sizes[0];
	}
	if (!(bitmap->flags & BITMAP_HALO2_IS_CACHED_FLAG) || location == NONE || stored <= 0 || pixel_bytes <= 0)
	{
		*bitmaps_halo2_block_index(bitmap) = BITMAPS_HALO2_FAILED;
		return NULL;
	}
	/* K texture_cache_level_begin_load: the read covers whole sectors */
	read_size = (pixel_bytes + BITMAPS_HALO2_SECTOR_SIZE - 1) & ~(long)(BITMAPS_HALO2_SECTOR_SIZE - 1);
	/* (the frame's bitmaps are kept: 0 ticks old) */
	handle = page_cache_halo2_reserve(bitmaps_halo2_globals.pages, read_size, 0);
	if (handle == NONE || !(block = page_cache_halo2_block_get(bitmaps_halo2_globals.pages, handle)))
	{
		/* (no room this frame: tried again on the next) */
		bitmaps_halo2_globals.failures++;
		if (shaders_halo2_debug() & 256)
			shaders_halo2_refused("bitmaps: no room for %ld bytes (%ldx%ld)", read_size, (long)bitmap->width, (long)bitmap->height);
		return NULL;
	}
	pixels = bitmaps_halo2_globals.memory + ((unsigned long)block->offset << BITMAPS_HALO2_PAGE_SHIFT);
	texture = &bitmaps_halo2_globals.textures[handle & 0xFFFF];
	if (halo2_mcc_loaded())
	{
		/* (MCC: the textures.dat entry, every level, exactly the tag's) */
		unsigned long got = 0;

		read = halo2_mcc_texture_read((unsigned long)location, (unsigned long)stored, pixels, (unsigned long)read_size, &got) &&
			got == (unsigned long)pixel_bytes;
	}
	else
	{
		read = cache_files_halo2_location_read((unsigned long)location, read_size, pixels);
	}
	if (!read || !bitmaps_halo2_build_texture(bitmap, pixels, texture))
	{
		page_cache_halo2_block_delete(bitmaps_halo2_globals.pages, handle);
		*bitmaps_halo2_block_index(bitmap) = BITMAPS_HALO2_FAILED;
		bitmaps_halo2_globals.failures++;
		return NULL;
	}
	bitmaps_halo2_globals.reads++;
	bitmaps_halo2_globals.owners[handle & 0xFFFF] = bitmap;
	bitmaps_halo2_globals.pixels[handle & 0xFFFF] = pixels;
	bitmaps_halo2_globals.sizes[handle & 0xFFFF] = (unsigned long)pixel_bytes;
	*bitmaps_halo2_block_index(bitmap) = handle;
	return (struct D3DBaseTexture *)texture;
}

/* ---------- private code: a pixel on the processor */

/* K s3tc_expand_rgb565, into a b g r a byte order (K S3TC_COLOR) */
static void bitmaps_halo2_expand_rgb565(
	unsigned short packed,
	unsigned char *out)
{
	unsigned char b = (unsigned char)(packed << 3);
	unsigned char g = (unsigned char)((packed >> 5) << 2);
	unsigned char r = (unsigned char)((packed >> 11) << 3);

	out[0] = (unsigned char)(b | (b >> 5));
	out[1] = (unsigned char)(g | (g >> 6));
	out[2] = (unsigned char)(r | (r >> 5));
}

/* K s3tc_decode_dxt1_pixel (@retail 0x223ed0): the pixel as a r g b */
static unsigned long bitmaps_halo2_dxt1_pixel(
	unsigned char const *block,
	short column,
	short row)
{
	unsigned char colors[4][4];
	unsigned short first = (unsigned short)(block[0] | (block[1] << 8));
	unsigned short second = (unsigned short)(block[2] | (block[3] << 8));
	unsigned long indices = (unsigned long)block[4] | ((unsigned long)block[5] << 8) |
		((unsigned long)block[6] << 16) | ((unsigned long)block[7] << 24);
	long channel;
	unsigned char const *color;

	bitmaps_halo2_expand_rgb565(first, colors[0]);
	bitmaps_halo2_expand_rgb565(second, colors[1]);
	colors[0][3] = colors[1][3] = colors[2][3] = 0xFF;
	if (first > second)
	{
		for (channel = 0; channel < 3; channel++)
		{
			unsigned short a = colors[0][channel];
			unsigned short b = colors[1][channel];

			colors[2][channel] = (unsigned char)((2 * a + b + 1) / 3);
			colors[3][channel] = (unsigned char)((a + 2 * b + 1) / 3);
		}
		colors[3][3] = 0xFF;
	}
	else
	{
		for (channel = 0; channel < 3; channel++)
		{
			colors[2][channel] = (unsigned char)((colors[0][channel] + colors[1][channel]) / 2);
			colors[3][channel] = 0;
		}
		colors[3][3] = 0;
	}
	color = colors[(indices >> (2 * (column + 4 * row))) & 3];
	return (unsigned long)color[0] | ((unsigned long)color[1] << 8) | ((unsigned long)color[2] << 16) |
		((unsigned long)color[3] << 24);
}

/* K s3tc_decode_dxt3_pixel (@retail 0x224040) */
static unsigned long bitmaps_halo2_dxt3_pixel(
	unsigned char const *block,
	short column,
	short row)
{
	unsigned long pixel = bitmaps_halo2_dxt1_pixel(block + 8, column, row);
	unsigned short alpha = (unsigned short)(block[row * 2] | (block[row * 2 + 1] << 8));

	alpha = (unsigned short)((alpha >> (column * 4)) & 0xF);
	return (pixel & 0x00FFFFFFUL) | ((unsigned long)((alpha << 4) | alpha) << 24);
}

/* K s3tc_decode_dxt5_pixel (@retail 0x224080) */
static unsigned long bitmaps_halo2_dxt5_pixel(
	unsigned char const *block,
	short column,
	short row)
{
	unsigned long pixel = bitmaps_halo2_dxt1_pixel(block + 8, column, row);
	unsigned short alphas[8];
	unsigned long packed;
	long shift;

	alphas[0] = block[0];
	alphas[1] = block[1];
	if (alphas[0] > alphas[1])
	{
		alphas[2] = (unsigned short)((6 * alphas[0] + 1 * alphas[1]) / 7);
		alphas[3] = (unsigned short)((5 * alphas[0] + 2 * alphas[1]) / 7);
		alphas[4] = (unsigned short)((4 * alphas[0] + 3 * alphas[1]) / 7);
		alphas[5] = (unsigned short)((3 * alphas[0] + 4 * alphas[1]) / 7);
		alphas[6] = (unsigned short)((2 * alphas[0] + 5 * alphas[1]) / 7);
		alphas[7] = (unsigned short)((1 * alphas[0] + 6 * alphas[1]) / 7);
	}
	else
	{
		alphas[2] = (unsigned short)((4 * alphas[0] + 1 * alphas[1]) / 5);
		alphas[3] = (unsigned short)((3 * alphas[0] + 2 * alphas[1]) / 5);
		alphas[4] = (unsigned short)((2 * alphas[0] + 3 * alphas[1]) / 5);
		alphas[5] = (unsigned short)((1 * alphas[0] + 4 * alphas[1]) / 5);
		alphas[6] = 0;
		alphas[7] = 0xFF;
	}
	if (row < 2)
	{
		packed = ((unsigned long)block[4] << 16) | ((unsigned long)block[3] << 8) | block[2];
		shift = (column + 4 * row) * 3;
	}
	else
	{
		packed = ((unsigned long)block[7] << 16) | ((unsigned long)block[6] << 8) | block[5];
		shift = (column + 4 * row - 8) * 3;
	}
	return (pixel & 0x00FFFFFFUL) | ((unsigned long)alphas[(packed >> shift) & 7] << 24);
}

/* K bitmap_get_swizzled_offsets (@retail 0x358d0), the two ORed: the
column and row bits both dimensions have interleaved, the longer one's
other bits above them */
static long bitmaps_halo2_swizzled_index(
	long width,
	long height,
	long column,
	long row)
{
	long width_bits = bitmaps_halo2_log2_floor(width);
	long height_bits = bitmaps_halo2_log2_floor(height);
	long common_bits = width_bits > height_bits ? height_bits : width_bits;
	unsigned long x_bits = 0;
	unsigned long y_bits = 0;
	long bit;

	for (bit = 0; bit < common_bits; bit++)
	{
		x_bits |= (unsigned long)((column >> bit) & 1) << (2 * bit);
		y_bits |= (unsigned long)((row >> bit) & 1) << (2 * bit);
	}
	y_bits <<= 1;
	if (width_bits > common_bits)
		x_bits |= (unsigned long)(column >> common_bits) << (common_bits * 2);
	else if (height_bits > common_bits)
		y_bits |= (unsigned long)(row >> common_bits) << (common_bits * 2);
	return (long)(x_bits | y_bits);
}

/* K bitmap_decode_pixel (@retail 0x135ca0), the formats Halo 2's level
and material bitmaps use; a palette index for the palette format, 0 for
the rest */
static unsigned long bitmaps_halo2_decode_pixel(
	unsigned char const *pixels,
	short format,
	long index)
{
	switch (format)
	{
	case 0: /* alpha 8 */
		return (unsigned long)pixels[index] << 24;
	case 1: /* gray 8 */
	{
		unsigned long value = pixels[index];
		return 0xFF000000UL | (value << 16) | (value << 8) | value;
	}
	case 2: /* alpha gray 8 */
	{
		unsigned long value = pixels[index];
		return (value << 24) | (value << 16) | (value << 8) | value;
	}
	case 3: /* alpha 8 gray 8: gray low, alpha high */
	{
		unsigned long value = (unsigned long)(pixels[index * 2] | (pixels[index * 2 + 1] << 8));
		unsigned long intensity = value & 0xFF;
		return ((value >> 8) << 24) | (intensity << 16) | (intensity << 8) | intensity;
	}
	case 6: /* r5 g6 b5 */
	{
		unsigned long value = (unsigned long)(pixels[index * 2] | (pixels[index * 2 + 1] << 8));
		unsigned long r = (value >> 11) & 0x1F, g = (value >> 5) & 0x3F, b = value & 0x1F;
		return 0xFF000000UL | (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | ((b << 3) | (b >> 2));
	}
	case 8: /* a1 r5 g5 b5 */
	{
		unsigned long value = (unsigned long)(pixels[index * 2] | (pixels[index * 2 + 1] << 8));
		unsigned long r = (value >> 10) & 0x1F, g = (value >> 5) & 0x1F, b = value & 0x1F;
		return ((value >> 15) ? 0xFF000000UL : 0) | (((r << 3) | (r >> 2)) << 16) | (((g << 3) | (g >> 2)) << 8) |
			((b << 3) | (b >> 2));
	}
	case 9: /* a4 r4 g4 b4 */
	{
		unsigned long value = (unsigned long)(pixels[index * 2] | (pixels[index * 2 + 1] << 8));
		unsigned long a = (value >> 12) & 0xF, r = (value >> 8) & 0xF, g = (value >> 4) & 0xF, b = value & 0xF;
		return (((a << 4) | a) << 24) | (((r << 4) | r) << 16) | (((g << 4) | g) << 8) | ((b << 4) | b);
	}
	case 10: /* color 8 */
	case 11: /* alpha 8 color 8 */
		return (unsigned long)pixels[index * 4] | ((unsigned long)pixels[index * 4 + 1] << 8) |
			((unsigned long)pixels[index * 4 + 2] << 16) | ((unsigned long)pixels[index * 4 + 3] << 24);
	case 18: /* palette: the index */
		return pixels[index];
	case 22: /* r8 g8: red low, green high */
	{
		unsigned long value = (unsigned long)(pixels[index * 2] | (pixels[index * 2 + 1] << 8));
		return 0xFF000000UL | ((value & 0xFF) << 16) | ((value >> 8) << 8);
	}
	case 23: /* g8 b8: blue low, green high */
		return 0xFF000000UL | (unsigned long)(pixels[index * 2] | (pixels[index * 2 + 1] << 8));
	default:
		/* (ours: the normal palette and the float formats aren't read
		here; surface lighting never samples them) */
		return 0;
	}
}

/* ---------- public code: a pixel on the processor */

/* K bitmap_sample_color (@retail 0x1362b0) at full size (detail 1): the
nearest pixel at wrapping coordinates, read from the texture cache's
pixels (K reads the bitmap's own, at the same place), loading it if it
isn't there; FALSE if it can't be read */
boolean bitmaps_halo2_sample_color(
	long bitmap_tag_index,
	long bitmap_index,
	real u,
	real v,
	unsigned long *pixel,
	short *format)
{
	struct bitmap_tag_halo2 const *definition;
	struct bitmap_element_halo2 const *bitmap;
	unsigned char const *pixels;
	long handle;
	long width;
	long height;
	long x;
	long y;

	if (!bitmaps_halo2_texture(bitmap_tag_index, bitmap_index) ||
		!(definition = tag_get(BITMAP_TAG_HALO2, bitmap_tag_index)) || definition->bitmaps.count <= 0 ||
		!(bitmap = bitmaps_halo2_element(definition, bitmap_index % definition->bitmaps.count)))
	{
		return FALSE;
	}
	handle = *bitmaps_halo2_block_index((struct bitmap_element_halo2 *)bitmap);
	if (handle == NONE || handle == BITMAPS_HALO2_FAILED || !(pixels = bitmaps_halo2_globals.pixels[handle & 0xFFFF]))
		return FALSE;
	width = bitmap->width > 1 ? bitmap->width : 1;
	height = bitmap->height > 1 ? bitmap->height : 1;
	if (bitmap->format >= _bitmap_format_halo2_dxt1 && bitmap->format <= _bitmap_format_halo2_dxt5)
	{
		width += -width & 3;
		height += -height & 3;
	}
	/* wrapping about the pixels' centers (K bitmap_round: to nearest) */
	x = (long)lrintf(width * u - 0.5f);
	y = (long)lrintf(height * v - 0.5f);
	x = !(width & (width - 1)) ? x & (width - 1) : (x % width + width) % width;
	y = !(height & (height - 1)) ? y & (height - 1) : (y % height + height) % height;
	*format = bitmap->format;
	if (bitmap->format >= _bitmap_format_halo2_dxt1 && bitmap->format <= _bitmap_format_halo2_dxt5)
	{
		/* K bitmap_read_pixel: compressed blocks in rows */
		long block_bytes = bitmap->format == _bitmap_format_halo2_dxt1 ? 8 : 16;
		unsigned char const *block = pixels + ((y / 4) * (width / 4) + (x / 4)) * block_bytes;

		if (block < pixels || block + block_bytes > pixels + bitmaps_halo2_globals.sizes[handle & 0xFFFF])
		{
			block = pixels;
			x = y = 0;
		}
		*pixel = bitmap->format == _bitmap_format_halo2_dxt1 ? bitmaps_halo2_dxt1_pixel(block, (short)(x & 3), (short)(y & 3)) :
			bitmap->format == 15 ? bitmaps_halo2_dxt3_pixel(block, (short)(x & 3), (short)(y & 3)) :
			bitmaps_halo2_dxt5_pixel(block, (short)(x & 3), (short)(y & 3));
		return TRUE;
	}
	/* K k_bitmap_is_swizzled_flag */
	*pixel = bitmaps_halo2_decode_pixel(pixels, bitmap->format, (bitmap->flags & 8) ?
		bitmaps_halo2_swizzled_index(width, height, x, y) : y * width + x);
	return TRUE;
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
		shaders_halo2_refused("bitmaps: %ld freed by the page cache, %ld pages of %ld bytes", bitmaps_halo2_globals.evictions,
			bitmaps_halo2_globals.pages ? bitmaps_halo2_globals.pages->page_count : 0L, (long)BITMAPS_HALO2_PAGE_SIZE);
}

/* ---------- public code: a check of every bitmap */

FILE *platform_host_fopen(char const *path, char const *mode);

/* (ours: HALO_H2_ENGINE_BITMAP_CHECK=<host file>) every element of every
bitmap tag read through the texture cache as a frame would, one line each
into the file: the tag's absolute index (its place in the index), the element, its width, height,
depth, type, format, flags and mipmap count from the tag, the texture
header's Format, Size and Common words as the device gets them, the
pixels' bytes and their CRC-32 (0 0: not read). The counts go in
*checked, *read and *failed (tools/test_halo2_render.py holds the file
against its own reading of the map) */
void bitmaps_halo2_check(
	char const *path,
	long *checked,
	long *read,
	long *failed)
{
	FILE *out = platform_host_fopen(path, "w");
	long absolute_index = 0;
	long tag_index;

	*checked = *read = *failed = 0;
	if (!out)
		return;
	while ((tag_index = cache_files_halo2_tag_iterator_next(&absolute_index, BITMAP_TAG_HALO2)) != NONE)
	{
		struct bitmap_tag_halo2 const *definition = tag_get(BITMAP_TAG_HALO2, tag_index);
		long index;

		for (index = 0; definition && index < definition->bitmaps.count; index++)
		{
			struct bitmap_element_halo2 *bitmap = bitmaps_halo2_element(definition, index);
			D3DTexture const *texture;
			unsigned long sum = 0, bytes = 0;
			long handle;

			if (!bitmap)
				continue;
			(*checked)++;
			/* (a frame on for each: the cache may free the ones before) */
			bitmaps_halo2_new_frame();
			texture = (D3DTexture const *)bitmaps_halo2_texture(tag_index, index);
			handle = *bitmaps_halo2_block_index(bitmap);
			if (texture && handle != NONE && handle != BITMAPS_HALO2_FAILED)
			{
				bytes = bitmaps_halo2_globals.sizes[handle & 0xFFFF];
				sum = halo2_mcc_crc32(bitmaps_halo2_globals.pixels[handle & 0xFFFF], bytes);
				(*read)++;
			}
			else
			{
				(*failed)++;
			}
			fprintf(out, "%ld %ld %d %d %d %d %d %04x %d %08lx %08lx %08lx %lu %08lx\n", absolute_index - 1, index,
				(int)bitmap->width, (int)bitmap->height, (int)bitmap->depth, (int)bitmap->type, (int)bitmap->format,
				(unsigned int)bitmap->flags, (int)bitmap->mipmap_count, texture ? (unsigned long)texture->Format : 0UL,
				texture ? (unsigned long)texture->Size : 0UL, texture ? (unsigned long)texture->Common : 0UL, bytes, sum);
		}
	}
	fclose(out);
}

#endif
