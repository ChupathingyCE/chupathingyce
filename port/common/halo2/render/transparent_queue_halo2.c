/*
TRANSPARENT_QUEUE_HALO2.C
Halo 2's transparent queue (halo2_render.h): the view's transparent items,
sorted by type, then by a sort plane or, without one, farthest first, and
drawn after the transparent mode.
From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_device.cpp (transparent_queue_new_item @retail
0x1e2d0, transparent_items_compare @retail 0x1e700, transparent_queue_draw
@retail 0x1e370, transparent_plane_find @retail 0x1e280),
K/src/rendering/render_queue.cpp (render_queue_add_visible_part @retail
0x41040: the item's depth),
K/src/base/array_sort.cpp (c_array_sorter::sort_2byte @retail 0x13df80,
shortsort_2byte @retail 0x13e140: the sort, so that equal items and the
planes' order come out as on the Xbox).
Not yet Kirk's: the stipple states transparent_queue_draw resets (our
device has no stipple); the queue's other items (effects, contrails,
antennas, merged depth groups, first-person items).
SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "halo2_render.h"

#include <string.h>

/* ---------- constants */

enum
{
	/* K k_transparent_queue_limit */
	TRANSPARENT_QUEUE_HALO2_LIMIT = 1024,
	/* K array_sort.cpp's k_sort_selection_cutoff and k_sort_stack_size */
	TRANSPARENT_QUEUE_HALO2_SORT_CUTOFF = 8,
	TRANSPARENT_QUEUE_HALO2_SORT_STACK_SIZE = 30,
};

/* ---------- structures */

/* K s_transparent_draw_item */
struct transparent_queue_halo2_item
{
	long type; /* lower types draw first */
	real depth; /* the negated camera depth, less any bias: far items first */
	long flags;
	boolean has_sort_plane;
	real_plane3d sort_plane;
	transparent_queue_halo2_callback callback;
	unsigned char payload[TRANSPARENT_QUEUE_HALO2_PAYLOAD_SIZE];
	real_point3d position;
};

/* ---------- globals */

static struct
{
	struct transparent_queue_halo2_item items[TRANSPARENT_QUEUE_HALO2_LIMIT];
	unsigned short sorted_indices[TRANSPARENT_QUEUE_HALO2_LIMIT];
	long count;
	long dropped;
	boolean logged;
	real camera_position[3];
	real camera_forward[3];
} transparent_queue_halo2_globals;

/* ---------- private code */

/* K transparent_items_compare (@retail 0x1e700): TRUE if the first goes
after the second. Within a type, an item across the first one's plane from
the camera draws before it (a point on the plane counts as the plane's
front); without a plane, the farthest first, then by flags */
static boolean transparent_queue_halo2_compare(
	unsigned short first,
	unsigned short second)
{
	struct transparent_queue_halo2_item const *a = &transparent_queue_halo2_globals.items[first];
	struct transparent_queue_halo2_item const *b = &transparent_queue_halo2_globals.items[second];
	real const *camera_position = transparent_queue_halo2_globals.camera_position;
	long comparison = a->type - b->type;

	if (!comparison)
	{
		if (a->has_sort_plane)
		{
			real point = b->position.z * a->sort_plane.n.k + b->position.y * a->sort_plane.n.j + b->position.x * a->sort_plane.n.i;
			real camera = a->sort_plane.n.k * camera_position[2] + a->sort_plane.n.j * camera_position[1] +
				a->sort_plane.n.i * camera_position[0];
			long camera_side = a->sort_plane.d > camera ? 1 : 0;
			long point_side = a->sort_plane.d > point ? 1 : 0;

			comparison = camera_side != point_side ? 1 : -1;
		}
		else if (b->has_sort_plane)
		{
			real point = a->position.z * b->sort_plane.n.k + a->position.y * b->sort_plane.n.j + a->position.x * b->sort_plane.n.i;
			real camera = b->sort_plane.n.k * camera_position[2] + b->sort_plane.n.j * camera_position[1] +
				b->sort_plane.n.i * camera_position[0];
			long camera_side = b->sort_plane.d > camera ? 1 : 0;
			long point_side = b->sort_plane.d > point ? 1 : 0;

			comparison = camera_side == point_side ? 1 : -1;
		}
		else if (a->depth > b->depth)
			comparison = 1;
		else if (b->depth > a->depth)
			comparison = -1;
		else
			comparison = a->flags - b->flags;
	}
	return comparison > 0;
}

/* K c_array_sorter::shortsort_2byte (@retail 0x13e140): the largest left
moved to the end until one is left */
static void transparent_queue_halo2_shortsort(
	unsigned short *lo,
	unsigned short *hi)
{
	while (hi > lo)
	{
		unsigned short *max = lo;
		unsigned short *element;
		unsigned short swap;

		for (element = lo + 1; element <= hi; element++)
		{
			if (transparent_queue_halo2_compare(*element, *max))
				max = element;
		}
		swap = *max;
		*max = *hi;
		*hi = swap;
		hi--;
	}
}

/* K c_array_sorter::sort_2byte (@retail 0x13df80) */
static void transparent_queue_halo2_sort(
	unsigned short *elements,
	unsigned long count)
{
	unsigned short *lo_stack[TRANSPARENT_QUEUE_HALO2_SORT_STACK_SIZE];
	unsigned short *hi_stack[TRANSPARENT_QUEUE_HALO2_SORT_STACK_SIZE];
	long stack_index = 0;
	unsigned short *lo = elements;
	unsigned short *hi;

	if (count < 2)
		return;
	hi = elements + (count - 1);
	for (;;)
	{
		unsigned long size = (unsigned long)(hi - lo) + 1;

		if (size <= TRANSPARENT_QUEUE_HALO2_SORT_CUTOFF)
			transparent_queue_halo2_shortsort(lo, hi);
		else
		{
			/* the middle one as the pivot, at lo */
			unsigned short *middle = lo + (size / 2);
			unsigned short swap = *middle;
			unsigned short *lo_scan = lo;
			unsigned short *hi_scan = hi + 1;

			*middle = *lo;
			*lo = swap;
			for (;;)
			{
				do
				{
					lo_scan++;
				} while (lo_scan <= hi && !transparent_queue_halo2_compare(*lo_scan, *lo));
				do
				{
					hi_scan--;
				} while (hi_scan > lo && !transparent_queue_halo2_compare(*lo, *hi_scan));
				if (hi_scan < lo_scan)
					break;
				swap = *lo_scan;
				*lo_scan = *hi_scan;
				*hi_scan = swap;
			}
			swap = *lo;
			*lo = *hi_scan;
			*hi_scan = swap;
			/* the larger side stacked, the smaller sorted next */
			if (hi_scan - 1 - lo >= hi - lo_scan)
			{
				if (lo + 1 < hi_scan)
				{
					lo_stack[stack_index] = lo;
					hi_stack[stack_index] = hi_scan - 1;
					stack_index++;
				}
				if (lo_scan < hi)
				{
					lo = lo_scan;
					continue;
				}
			}
			else
			{
				if (lo_scan < hi)
				{
					lo_stack[stack_index] = lo_scan;
					hi_stack[stack_index] = hi;
					stack_index++;
				}
				if (lo + 1 < hi_scan)
				{
					hi = hi_scan - 1;
					continue;
				}
			}
		}
		stack_index--;
		if (stack_index < 0)
			break;
		lo = lo_stack[stack_index];
		hi = hi_stack[stack_index];
	}
}

/* ---------- public code */

void transparent_queue_halo2_begin(
	real const *camera_position,
	real const *camera_forward)
{
	transparent_queue_halo2_globals.count = 0;
	transparent_queue_halo2_globals.dropped = 0;
	memcpy(transparent_queue_halo2_globals.camera_position, camera_position, sizeof(transparent_queue_halo2_globals.camera_position));
	memcpy(transparent_queue_halo2_globals.camera_forward, camera_forward, sizeof(transparent_queue_halo2_globals.camera_forward));
}

boolean transparent_queue_halo2_add(
	long type,
	real_point3d const *position,
	real sort_depth_bias,
	real_plane3d const *sort_plane,
	transparent_queue_halo2_callback callback,
	void const *payload,
	long size)
{
	struct transparent_queue_halo2_item *item;
	real const *camera_position = transparent_queue_halo2_globals.camera_position;
	real const *forward = transparent_queue_halo2_globals.camera_forward;
	real depth;

	if (transparent_queue_halo2_globals.count >= TRANSPARENT_QUEUE_HALO2_LIMIT ||
		size < 0 || size > TRANSPARENT_QUEUE_HALO2_PAYLOAD_SIZE)
	{
		transparent_queue_halo2_globals.dropped++;
		return FALSE;
	}
	item = &transparent_queue_halo2_globals.items[transparent_queue_halo2_globals.count++];
	memset(item, 0, sizeof(*item));
	item->type = type;
	item->flags = 0;
	item->callback = callback;
	if (size)
		memcpy(item->payload, payload, (size_t)size);
	depth = (position->x - camera_position[0]) * forward[0] + (position->y - camera_position[1]) * forward[1] +
		(position->z - camera_position[2]) * forward[2];
	item->depth = (0.0f - depth) - sort_depth_bias;
	item->position = *position;
	item->has_sort_plane = sort_plane != NULL;
	if (sort_plane)
		item->sort_plane = *sort_plane;
	return TRUE;
}

long transparent_queue_halo2_draw(
	void)
{
	long count = transparent_queue_halo2_globals.count;
	long drawn = 0;
	long index;

	for (index = 0; index < count; index++)
		transparent_queue_halo2_globals.sorted_indices[index] = (unsigned short)index;
	transparent_queue_halo2_sort(transparent_queue_halo2_globals.sorted_indices, (unsigned long)count);
	/* (debug 16384: the first frame's items in their order, once) */
	if ((shaders_halo2_debug() & 16384) && count > 0 && !transparent_queue_halo2_globals.logged)
	{
		transparent_queue_halo2_globals.logged = TRUE;
		for (index = 0; index < count; index++)
		{
			struct transparent_queue_halo2_item const *item =
				&transparent_queue_halo2_globals.items[transparent_queue_halo2_globals.sorted_indices[index]];

			platform_log("halo2 engine: transparent item %ld (queued %u): type %ld depth %.2f at (%.2f %.2f %.2f)%s",
				index, (unsigned)transparent_queue_halo2_globals.sorted_indices[index], item->type, item->depth,
				item->position.x, item->position.y, item->position.z, item->has_sort_plane ? " with a sort plane" : "");
		}
	}
	for (index = 0; index < count; index++)
	{
		struct transparent_queue_halo2_item const *item =
			&transparent_queue_halo2_globals.items[transparent_queue_halo2_globals.sorted_indices[index]];

		if (item->callback)
		{
			item->callback(item->payload);
			drawn++;
		}
	}
	return drawn;
}

void transparent_queue_halo2_statistics(
	long *count,
	long *dropped)
{
	*count = transparent_queue_halo2_globals.count;
	*dropped = transparent_queue_halo2_globals.dropped;
}

#endif
