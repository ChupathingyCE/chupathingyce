/*
VISIBILITY_HALO2.C

Halo 2's camera visibility (halo2_render.h): the camera's cluster, then the
clusters it sees through the portals, as Kirk's visibility_query_run does
for the camera's view. A window of the view starts in the camera's cluster;
each open portal it overlaps is projected, clipped to it and becomes a
window into the next cluster, until no new window is left.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/visibility_query.cpp (visibility_query_run,
visibility_query_begin, visibility_gather_clusters_and_instances
@retail 0x134390),
K/src/cameras/camera_observer_motion.cpp (visibility_find_clusters_through_portals
@retail 0x173130, visibility_flood_through_portals @retail 0x172840,
portal_get_projection @retail 0x173520, portal_get_view_side @retail 0x173890,
portal_contains_view_origin @retail 0x173910, visibility_window_clip
@retail 0x173380, visibility_window_add_full_view @retail 0x172bb0,
visibility_window_find_portal @retail 0x173350, short_list_table_push
@retail 0x173b00, visibility_windows_add_all_clusters @retail 0x1730a0),
K/src/rendering/render_queue.cpp (planar_camera_from_view @retail 0x441b0),
K/src/rendering/render_visibility_lists.cpp (camera_find_cluster @retail 0x3e8f0),
K/src/objects/machine_portals.cpp (machine_portals_apply_initial_flags
@retail 0x210e20),
K/src/base/math/polygon_clip_and_projection.cpp (polygon_clip_to_plane
@retail 0x11fc80, g_projection_axis_order_table),
K/src/base/math/polygon2d_geometry.cpp (polygon2d_clip_to_polygon
@retail 0x23a2b0, polygon2d_clip_to_line @retail 0x23a430,
polygon2d_is_point_inside @retail 0x23a220),
K/src/base/math/vector_dominant_axis.cpp (vector3f_get_dominant_axis @retail 0x120850).

Not yet Kirk's: the view volumes (K frustum_build_from_camera) and the
window merge that shapes them, so a found cluster's parts aren't tested
against them; the query's objects, lights and instances; the machines'
doors (the portals' open bits are the structure's first ones, K
machine_portals_initialize_for_bsp without machines).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "cache/cache_files_halo2.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include "rasterizer/rasterizer_halo2.h"
#include "objects/objects_halo2.h"

#include <float.h>
#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K camera_observer_motion.cpp */
	VISIBILITY_HALO2_WINDOW_LIMIT = 256,
	VISIBILITY_HALO2_POINT_LIMIT = 5120,
	VISIBILITY_HALO2_PORTAL_POINT_LIMIT = 64,
	VISIBILITY_HALO2_TEST_POINT_LIMIT = 128,
	VISIBILITY_HALO2_PORTAL_LIMIT = 512, /* K k_machine_portal_limit */
	VISIBILITY_HALO2_CLUSTER_MAXIMUM = 512, /* K k_maximum_clusters */
	/* K polygon2d_geometry.cpp */
	VISIBILITY_HALO2_CLIP_LINE_POINTS = 128,

	/* K e_portal_view_side */
	_portal_halo2_not_seen = 0,
	_portal_halo2_seen_from_front,
	_portal_halo2_seen_from_behind,
	_portal_halo2_seen_from_both_sides,

	/* K structure_geometry.h */
	PORTAL_HALO2_BLOCKS_VIEW_FROM_BEHIND_FLAG = 1 << 1,
	PORTAL_HALO2_STARTS_CLOSED_FLAG = 1 << 3,
	PORTAL_HALO2_BLOCKS_VIEW_FROM_FRONT_FLAG = 1 << 4,
};

#define VISIBILITY_HALO2_POLYGON_TOLERANCE 0.0001f /* K k_portal_polygon_tolerance */
#define VISIBILITY_HALO2_TOUCH_DISTANCE 0.015625f /* K k_portal_touch_distance */
#define VISIBILITY_HALO2_BOUNDS_MARGIN 0.00390625f /* K k_portal_bounds_margin */
#define VISIBILITY_HALO2_CLIP_DISTANCE 0.0078125f /* K k_portal_clip_distance */
#define VISIBILITY_HALO2_REAL_EPSILON 0.0001f /* K k_real_epsilon */

/* ---------- structures */

struct visibility_halo2_point2d
{
	real x, y;
};

struct visibility_halo2_box2d
{
	real x0, x1, y0, y1;
};

/* K s_planar_camera (the parts the portal search reads): the camera's
axes with x right, y up and z backward, so it looks down negative z */
struct visibility_halo2_camera
{
	real right[3], up[3], backward[3];
	real position[3];
	real far_distance;
	struct visibility_halo2_box2d rectangle; /* at a depth of 1 */
	struct visibility_halo2_point2d outline[4];
};

/* K s_visibility_window */
struct visibility_halo2_window
{
	short previous_index;
	short portal_index;
	short cluster_index;
	struct visibility_halo2_box2d rect;
	short corner_count;
	struct visibility_halo2_point2d *corners;
	real nearest_depth;
	unsigned long visited_portal_bits[VISIBILITY_HALO2_PORTAL_LIMIT / 32];
};

/* K s_portal_projection */
struct visibility_halo2_projection
{
	long flags;
	unsigned char state;
	short back_cluster_index;
	short front_cluster_index;
	real nearest_depth;
	struct visibility_halo2_box2d bounds;
	short count;
	struct visibility_halo2_point2d *points;
};

/* ---------- globals */

static struct
{
	/* K s_visibility_window_pool */
	long window_count;
	struct visibility_halo2_window windows[VISIBILITY_HALO2_WINDOW_LIMIT];
	long window_point_count;
	struct visibility_halo2_point2d window_points[VISIBILITY_HALO2_POINT_LIMIT];
	/* K s_visibility_window_lists */
	unsigned long list_valid[VISIBILITY_HALO2_CLUSTER_MAXIMUM / 32];
	short list_heads[VISIBILITY_HALO2_CLUSTER_MAXIMUM];
	short list_next[VISIBILITY_HALO2_WINDOW_LIMIT];
	/* K s_visibility_window_queue */
	long queue_head, queue_tail;
	short queue[VISIBILITY_HALO2_WINDOW_LIMIT];
	/* K s_portal_projection_cache */
	unsigned long projected[VISIBILITY_HALO2_PORTAL_LIMIT / 32];
	struct visibility_halo2_projection projections[VISIBILITY_HALO2_PORTAL_LIMIT];
	long projection_point_count;
	struct visibility_halo2_point2d projection_points[VISIBILITY_HALO2_POINT_LIMIT];
	/* K g_machine_portal_open_bits (the structure's first ones) */
	unsigned long open_bits[VISIBILITY_HALO2_PORTAL_LIMIT / 32];
	void const *open_bits_structure;
	/* K g_render_last_cluster_indices: kept when the camera leaves the level */
	short last_cluster_index;
	struct visibility_halo2_result result;
} visibility_halo2_globals = { 0 };

/* ---------- private code: the structure */

static struct structure_bsp_render_halo2 const *visibility_halo2_structure(
	void)
{
	return cache_files_halo2_structure_bsp_data();
}

static struct collision_bsp_halo2 const *visibility_halo2_collision_bsp(
	struct structure_bsp_render_halo2 const *bsp)
{
	return TAG_BLOCK_HALO2_GET(&bsp->collision_bsp, 0, struct collision_bsp_halo2);
}

/* K plane_distance_to_point */
static real visibility_halo2_plane_distance(
	real_plane3d const *plane,
	real const *point)
{
	return plane->n.i * point[0] + plane->n.j * point[1] + plane->n.k * point[2] - plane->d;
}

/* K machine_portals_initialize_for_bsp (@retail 0x210df0) and
machine_portals_apply_initial_flags (@retail 0x210e20), without machines:
every portal open but those that start closed */
static void visibility_halo2_open_bits_update(
	struct structure_bsp_render_halo2 const *bsp)
{
	long index;

	if (visibility_halo2_globals.open_bits_structure == bsp)
		return;
	memset(visibility_halo2_globals.open_bits, 0xFF, sizeof(visibility_halo2_globals.open_bits));
	for (index = 0; index < bsp->portals.count && index < VISIBILITY_HALO2_PORTAL_LIMIT; index++)
	{
		struct structure_portal_halo2 const *portal = TAG_BLOCK_HALO2_GET(&bsp->portals, index, struct structure_portal_halo2);

		if (portal && (portal->flags & PORTAL_HALO2_STARTS_CLOSED_FLAG))
			visibility_halo2_globals.open_bits[index >> 5] &= ~(1UL << (index & 31));
	}
	visibility_halo2_globals.open_bits_structure = bsp;
	visibility_halo2_globals.last_cluster_index = NONE;
}

/* ---------- private code: the plane's math */

/* K g_projection_axis_order_table: the two coordinates kept for each axis
and side */
static short const visibility_halo2_axis_order[6][2] =
{
	{ 2, 1 },
	{ 1, 2 },
	{ 0, 2 },
	{ 2, 0 },
	{ 1, 0 },
	{ 0, 1 },
};

/* K vector3f_get_dominant_axis (@retail 0x120850) */
static short visibility_halo2_dominant_axis(
	real const *vector)
{
	real abs_i = (real)fabs(vector[0]);
	real abs_j = (real)fabs(vector[1]);
	real abs_k = (real)fabs(vector[2]);

	if (abs_k >= abs_j && abs_k >= abs_i)
		return 2;
	if (abs_j >= abs_i)
		return 1;
	return 0;
}

/* K polygon_clip_to_plane (@retail 0x11fc80), with the camera plane
(0, 0, -1, 0): the points at least tolerance in front of the camera */
static long visibility_halo2_clip_in_front(
	real tolerance,
	long point_count,
	real const (*points)[3],
	long maximum_count,
	real (*out)[3])
{
	long count = 0;
	long i;

	if (point_count > 0)
	{
		real const *previous = points[point_count - 1];
		real previous_distance = -previous[2] - tolerance;
		boolean previous_inside = previous_distance >= 0.0f;

		for (i = 0; i < point_count; i++)
		{
			real const *current = points[i];
			real distance = -current[2] - tolerance;
			boolean inside = distance >= 0.0f;

			if (inside != previous_inside)
			{
				real t = previous_distance / (previous_distance - distance);

				if (count >= maximum_count)
					break;
				out[count][0] = (current[0] - previous[0]) * t + previous[0];
				out[count][1] = t * (current[1] - previous[1]) + previous[1];
				out[count][2] = t * (current[2] - previous[2]) + previous[2];
				count++;
			}
			if (inside)
			{
				if (count >= maximum_count)
					break;
				memcpy(out[count], current, sizeof(out[count]));
				count++;
			}
			previous = current;
			previous_distance = distance;
			previous_inside = inside;
		}
	}
	return count;
}

/* K polygon2d_is_point_inside (@retail 0x23a220) */
static boolean visibility_halo2_point_inside(
	struct visibility_halo2_point2d const *points,
	short count,
	struct visibility_halo2_point2d const *point,
	real epsilon)
{
	short i;

	for (i = 0; i < count; i++)
	{
		struct visibility_halo2_point2d const *current = &points[i];
		struct visibility_halo2_point2d const *next = &points[i + 1 >= count ? 0 : i + 1];
		real offset_i = point->x - current->x;
		real offset_j = point->y - current->y;
		real edge_i = next->x - current->x;
		real edge_j = next->y - current->y;

		if (edge_i * offset_j - edge_j * offset_i < -epsilon)
			return FALSE;
	}
	return TRUE;
}

/* K polygon2d_write_clip_intersection */
static boolean visibility_halo2_clip_intersection(
	real const *normal,
	real d,
	struct visibility_halo2_point2d const *first,
	struct visibility_halo2_point2d const *second,
	long count,
	short capacity,
	struct visibility_halo2_point2d *output)
{
	real dx = first->x - second->x;
	real dy = first->y - second->y;
	real denominator = normal[0] * dx + normal[1] * dy;

	if ((denominator < -VISIBILITY_HALO2_REAL_EPSILON || denominator > VISIBILITY_HALO2_REAL_EPSILON) && count < capacity)
	{
		real fraction = (first->y * normal[1] + first->x * normal[0] - d) / denominator;

		output->x = first->x - dx * fraction;
		output->y = first->y - dy * fraction;
		return TRUE;
	}
	return FALSE;
}

/* K polygon2d_clip_to_line (@retail 0x23a430): the side the normal points to */
static short visibility_halo2_clip_to_line(
	short count,
	struct visibility_halo2_point2d const *points,
	real const *normal,
	real d,
	real epsilon,
	short capacity,
	struct visibility_halo2_point2d *output)
{
	struct visibility_halo2_point2d copy[VISIBILITY_HALO2_CLIP_LINE_POINTS];
	signed char sides[VISIBILITY_HALO2_CLIP_LINE_POINTS];
	long positive_count = 0;
	long negative_count = 0;
	long output_count = 0;
	long previous, current;
	long i;

	if (count > VISIBILITY_HALO2_CLIP_LINE_POINTS)
		count = VISIBILITY_HALO2_CLIP_LINE_POINTS;
	if (points == output)
	{
		memcpy(copy, points, count * sizeof(*points));
		points = copy;
	}
	for (i = 0; i < count; i++)
	{
		real distance = points[i].y * normal[1] + points[i].x * normal[0] - d;

		if (distance > epsilon)
		{
			sides[i] = 1;
			positive_count++;
		}
		else if (0.0f - epsilon > distance)
		{
			sides[i] = 0;
			negative_count++;
		}
		else
		{
			sides[i] = NONE;
		}
	}
	if (!negative_count)
	{
		memcpy(output, points, count * sizeof(*points));
		return count;
	}
	if (!positive_count)
		return 0;
	previous = count - 1;
	for (current = 0; current < count; previous = current++)
	{
		if (sides[current] == 0)
		{
			if (sides[previous] == 1 &&
				visibility_halo2_clip_intersection(normal, d, &points[current], &points[previous], output_count, capacity,
					&output[output_count]))
			{
				output_count++;
			}
		}
		else
		{
			if (sides[current] == 1 && sides[previous] == 0 &&
				visibility_halo2_clip_intersection(normal, d, &points[previous], &points[current], output_count, capacity,
					&output[output_count]))
			{
				output_count++;
			}
			if (output_count < capacity)
				output[output_count++] = points[current];
		}
	}
	return (short)output_count;
}

/* K polygon2d_clip_to_polygon (@retail 0x23a2b0): inside the convex clip,
one edge after another */
static short visibility_halo2_clip_to_polygon(
	short count,
	struct visibility_halo2_point2d const *points,
	short clip_count,
	struct visibility_halo2_point2d const *clip,
	short capacity,
	struct visibility_halo2_point2d *output,
	real epsilon)
{
	struct visibility_halo2_point2d buffers[2][VISIBILITY_HALO2_CLIP_LINE_POINTS];
	short i;

	for (i = 0; i < clip_count && count > 0; i++)
	{
		short previous = i ? i - 1 : clip_count - 1;
		struct visibility_halo2_point2d *destination = i == clip_count - 1 ? output : buffers[i & 1];
		real normal[2];
		real length;

		normal[0] = clip[previous].y - clip[i].y;
		normal[1] = clip[i].x - clip[previous].x;
		length = (real)sqrt(normal[0] * normal[0] + normal[1] * normal[1]);
		if (!(fabs(length) < VISIBILITY_HALO2_REAL_EPSILON))
		{
			real inverse_length = 1.0f / length;

			normal[0] *= inverse_length;
			normal[1] *= inverse_length;
			count = visibility_halo2_clip_to_line(count, points, normal, normal[0] * clip[i].x + normal[1] * clip[i].y,
				epsilon, capacity, destination);
		}
		else
		{
			memcpy(destination, points, count * sizeof(*points));
		}
		points = destination;
	}
	return count;
}

/* ---------- private code: the camera */

static void visibility_halo2_cross(
	real const *a,
	real const *b,
	real *out)
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static void visibility_halo2_normalize(
	real *vector)
{
	real length = (real)sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);

	if (length > 0.0f)
	{
		vector[0] /= length;
		vector[1] /= length;
		vector[2] /= length;
	}
}

/* K planar_camera_from_view (@retail 0x441b0), with the rectangle at a
depth of 1 that K render_camera_get_projection_terms gives the view (the
same one rasterizer_halo2_view_begin projects with) */
static void visibility_halo2_camera_build(
	struct rasterizer_halo2_camera const *view,
	struct visibility_halo2_camera *camera)
{
	real width = (real)(view->right - view->left);
	real height = (real)(view->bottom - view->top);
	real vertical_tangent = (real)tan(view->horizontal_field_of_view * 0.5f) * (3.0f / 4.0f);
	real horizontal_tangent = height > 0.0f ? vertical_tangent * width / height : vertical_tangent;

	memset(camera, 0, sizeof(*camera));
	visibility_halo2_cross(view->forward, view->up, camera->right);
	visibility_halo2_cross(camera->right, view->forward, camera->up);
	camera->backward[0] = -view->forward[0];
	camera->backward[1] = -view->forward[1];
	camera->backward[2] = -view->forward[2];
	visibility_halo2_normalize(camera->right);
	visibility_halo2_normalize(camera->up);
	visibility_halo2_normalize(camera->backward);
	memcpy(camera->position, view->position, sizeof(camera->position));
	camera->far_distance = view->far_distance;
	camera->rectangle.x0 = -horizontal_tangent;
	camera->rectangle.x1 = horizontal_tangent;
	camera->rectangle.y0 = -vertical_tangent;
	camera->rectangle.y1 = vertical_tangent;
	/* K rectangle_corners */
	camera->outline[0].x = camera->rectangle.x0;
	camera->outline[0].y = camera->rectangle.y0;
	camera->outline[1].x = camera->rectangle.x1;
	camera->outline[1].y = camera->rectangle.y0;
	camera->outline[2].x = camera->rectangle.x1;
	camera->outline[2].y = camera->rectangle.y1;
	camera->outline[3].x = camera->rectangle.x0;
	camera->outline[3].y = camera->rectangle.y1;
}

/* K matrix4x3_apply_to_point_array with the camera's inverse: a world
point in the camera's axes */
static void visibility_halo2_to_camera(
	struct visibility_halo2_camera const *camera,
	real const *point,
	real *out)
{
	real offset[3];

	offset[0] = point[0] - camera->position[0];
	offset[1] = point[1] - camera->position[1];
	offset[2] = point[2] - camera->position[2];
	out[0] = camera->right[0] * offset[0] + camera->right[1] * offset[1] + camera->right[2] * offset[2];
	out[1] = camera->up[0] * offset[0] + camera->up[1] * offset[1] + camera->up[2] * offset[2];
	out[2] = camera->backward[0] * offset[0] + camera->backward[1] * offset[1] + camera->backward[2] * offset[2];
}

/* ---------- private code: the portals */

/* K portal_contains_view_origin (@retail 0x173910) */
static boolean visibility_halo2_portal_contains_view_origin(
	struct visibility_halo2_camera const *camera,
	real_plane3d const *plane,
	struct structure_portal_halo2 const *portal,
	real const (*vertices)[3])
{
	struct visibility_halo2_point2d points[VISIBILITY_HALO2_TEST_POINT_LIMIT];
	struct visibility_halo2_point2d point;
	short axis = visibility_halo2_dominant_axis(plane->n.n);
	long side = plane->n.n[axis] > 0.0f ? 1 : 0;
	short const *order = visibility_halo2_axis_order[axis * 2 + side];
	real distance = 0.0f - visibility_halo2_plane_distance(plane, camera->position);
	real projected[3];
	long i;

	projected[0] = plane->n.i * distance + camera->position[0];
	projected[1] = distance * plane->n.j + camera->position[1];
	projected[2] = plane->n.k * distance + camera->position[2];
	point.x = projected[order[0]];
	point.y = projected[order[1]];
	for (i = 0; i < portal->vertices.count && i < VISIBILITY_HALO2_TEST_POINT_LIMIT; i++)
	{
		points[i].x = vertices[i][order[0]];
		points[i].y = vertices[i][order[1]];
	}
	return visibility_halo2_point_inside(points, (short)i, &point, VISIBILITY_HALO2_POLYGON_TOLERANCE);
}

/* K portal_get_view_side (@retail 0x173890) */
static long visibility_halo2_portal_view_side(
	struct visibility_halo2_camera const *camera,
	real_plane3d const *plane,
	struct structure_portal_halo2 const *portal,
	real const (*vertices)[3],
	long point_count,
	boolean *inside)
{
	real distance = visibility_halo2_plane_distance(plane, camera->position);

	if (fabs(distance) > VISIBILITY_HALO2_TOUCH_DISTANCE)
	{
		*inside = FALSE;
		if (point_count <= 0)
			return _portal_halo2_not_seen;
		if (point_count >= 3)
			return distance < 0.0f ? _portal_halo2_seen_from_behind : _portal_halo2_seen_from_front;
		return _portal_halo2_seen_from_both_sides;
	}
	*inside = visibility_halo2_portal_contains_view_origin(camera, plane, portal, vertices);
	return !*inside && point_count <= 0 ? _portal_halo2_not_seen : _portal_halo2_seen_from_both_sides;
}

/* K portal_get_projection (@retail 0x173520): a portal projected onto the
view plane once a search, kept even when unseen (NULL: out of points) */
static struct visibility_halo2_projection *visibility_halo2_portal_projection(
	struct structure_bsp_render_halo2 const *bsp,
	struct collision_bsp_halo2 const *collision,
	struct visibility_halo2_camera const *camera,
	long portal_index)
{
	struct visibility_halo2_projection *result = &visibility_halo2_globals.projections[portal_index];
	unsigned long bit = 1UL << (portal_index & 31);
	struct structure_portal_halo2 const *portal;
	real_plane3d const *plane;
	real const (*vertices)[3];
	real transformed[VISIBILITY_HALO2_PORTAL_POINT_LIMIT][3];
	real clipped[VISIBILITY_HALO2_PORTAL_POINT_LIMIT][3];
	struct collision_bsp_plane_halo2 const *plane_record;
	long vertex_count;
	long count;
	long i;
	boolean inside;

	if (visibility_halo2_globals.projected[portal_index >> 5] & bit)
		return result;
	if (VISIBILITY_HALO2_POINT_LIMIT - visibility_halo2_globals.projection_point_count < VISIBILITY_HALO2_PORTAL_POINT_LIMIT)
		return NULL;
	portal = TAG_BLOCK_HALO2_GET(&bsp->portals, portal_index, struct structure_portal_halo2);
	plane_record = portal ? TAG_BLOCK_HALO2_GET(&collision->planes, portal->plane_index, struct collision_bsp_plane_halo2) : NULL;
	vertex_count = portal ? portal->vertices.count : 0;
	vertices = portal && vertex_count > 0 ? tag_block_halo2_element(&portal->vertices, 0, 12) : NULL;
	if (vertex_count > VISIBILITY_HALO2_PORTAL_POINT_LIMIT)
		vertex_count = VISIBILITY_HALO2_PORTAL_POINT_LIMIT;
	memset(result, 0, sizeof(*result));
	visibility_halo2_globals.projected[portal_index >> 5] |= bit;
	if (!portal || !plane_record || !vertices || !tag_block_halo2_valid(&portal->vertices, 12))
		return result;
	plane = &plane_record->plane;
	for (i = 0; i < vertex_count; i++)
		visibility_halo2_to_camera(camera, vertices[i], transformed[i]);
	count = visibility_halo2_clip_in_front(VISIBILITY_HALO2_CLIP_DISTANCE, vertex_count, (real const (*)[3])transformed,
		VISIBILITY_HALO2_PORTAL_POINT_LIMIT, clipped);
	result->state = (unsigned char)visibility_halo2_portal_view_side(camera, plane, portal, vertices, count, &inside);
	result->back_cluster_index = portal->back_cluster_index;
	result->front_cluster_index = portal->front_cluster_index;
	result->nearest_depth = FLT_MAX;
	result->bounds.x0 = FLT_MAX;
	result->bounds.x1 = -FLT_MAX;
	result->bounds.y0 = FLT_MAX;
	result->bounds.y1 = -FLT_MAX;
	/* (the whole portal's room taken, and the unused part given back below
	for a portal seen) */
	result->points = &visibility_halo2_globals.projection_points[visibility_halo2_globals.projection_point_count];
	visibility_halo2_globals.projection_point_count += VISIBILITY_HALO2_PORTAL_POINT_LIMIT;
	result->count = (short)count;
	result->flags = portal->flags;
	if (result->state)
	{
		/* the points in the other order for a view from behind */
		long index = result->state == _portal_halo2_seen_from_behind ? count - 1 : 0;
		long step = result->state == _portal_halo2_seen_from_behind ? -1 : 1;

		for (i = 0; i < count; i++, index += step)
		{
			struct visibility_halo2_point2d *point = &result->points[index];
			real inverse = -1.0f / clipped[i][2];
			real depth = 0.0f - clipped[i][2];

			point->x = clipped[i][0] * inverse;
			point->y = clipped[i][1] * inverse;
			if (result->bounds.x0 > point->x)
				result->bounds.x0 = point->x;
			if (point->x > result->bounds.x1)
				result->bounds.x1 = point->x;
			if (result->bounds.y0 > point->y)
				result->bounds.y0 = point->y;
			if (point->y > result->bounds.y1)
				result->bounds.y1 = point->y;
			if (result->nearest_depth > depth)
				result->nearest_depth = depth;
		}
		if (result->state == _portal_halo2_seen_from_both_sides)
		{
			if (inside)
			{
				/* from inside the portal the whole view goes through */
				if (result->nearest_depth > VISIBILITY_HALO2_TOUCH_DISTANCE)
					result->nearest_depth = VISIBILITY_HALO2_TOUCH_DISTANCE;
				result->bounds = camera->rectangle;
				result->count = 4;
				memcpy(result->points, camera->outline, sizeof(camera->outline));
			}
			else
			{
				result->bounds.x0 -= VISIBILITY_HALO2_BOUNDS_MARGIN;
				result->bounds.x1 += VISIBILITY_HALO2_BOUNDS_MARGIN;
				result->bounds.y0 -= VISIBILITY_HALO2_BOUNDS_MARGIN;
				result->bounds.y1 += VISIBILITY_HALO2_BOUNDS_MARGIN;
				result->points[0].x = result->bounds.x0;
				result->points[0].y = result->bounds.y0;
				result->points[1].x = result->bounds.x1;
				result->points[1].y = result->bounds.y0;
				result->points[2].x = result->bounds.x1;
				result->points[2].y = result->bounds.y1;
				result->points[3].x = result->bounds.x0;
				result->points[3].y = result->bounds.y1;
				result->count = 4;
			}
		}
		/* beyond the far plane: kept, unseen */
		if (result->nearest_depth > camera->far_distance)
			result->state = _portal_halo2_not_seen;
		visibility_halo2_globals.projection_point_count = (long)(result->points - visibility_halo2_globals.projection_points) +
			result->count;
	}
	return result;
}

/* ---------- private code: the windows */

/* K short_list_table_push (@retail 0x173b00) */
static void visibility_halo2_list_push(
	short cluster_index,
	short window_index)
{
	unsigned long *valid = &visibility_halo2_globals.list_valid[cluster_index >> 5];
	unsigned long bit = 1UL << (cluster_index & 31);

	visibility_halo2_globals.list_next[window_index] = (*valid & bit) ? visibility_halo2_globals.list_heads[cluster_index] : NONE;
	visibility_halo2_globals.list_heads[cluster_index] = window_index;
	*valid |= bit;
}

static short visibility_halo2_list_head(
	short cluster_index)
{
	return (visibility_halo2_globals.list_valid[cluster_index >> 5] & (1UL << (cluster_index & 31))) ?
		visibility_halo2_globals.list_heads[cluster_index] : NONE;
}

/* K visibility_window_find_portal (@retail 0x173350) */
static short visibility_halo2_window_find_portal(
	short index,
	short portal_index)
{
	while (index != NONE)
	{
		struct visibility_halo2_window const *window = &visibility_halo2_globals.windows[index];

		if (window->portal_index == portal_index)
			break;
		index = window->previous_index;
	}
	return index;
}

static void visibility_halo2_box_include(
	struct visibility_halo2_box2d *box,
	struct visibility_halo2_point2d const *points,
	long count)
{
	long i;

	for (i = 0; i < count; i++)
	{
		if (box->x0 > points[i].x)
			box->x0 = points[i].x;
		if (points[i].x > box->x1)
			box->x1 = points[i].x;
		if (box->y0 > points[i].y)
			box->y0 = points[i].y;
		if (points[i].y > box->y1)
			box->y1 = points[i].y;
	}
}

/* K visibility_flood_through_portals (@retail 0x172840): FALSE if it ran out
of windows, points or queue */
static boolean visibility_halo2_flood(
	struct structure_bsp_render_halo2 const *bsp,
	struct collision_bsp_halo2 const *collision,
	struct visibility_halo2_camera const *camera)
{
	boolean complete = TRUE;

	while (visibility_halo2_globals.queue_head != visibility_halo2_globals.queue_tail)
	{
		short index = visibility_halo2_globals.queue[visibility_halo2_globals.queue_head++];
		struct visibility_halo2_window *entry = &visibility_halo2_globals.windows[index];
		short cluster_index = entry->cluster_index;
		struct level_cluster_halo2 const *cluster = TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct level_cluster_halo2);
		long portal;

		if (visibility_halo2_globals.queue_head == VISIBILITY_HALO2_WINDOW_LIMIT)
			visibility_halo2_globals.queue_head = 0;
		for (portal = 0; cluster && portal < cluster->portal_indices.count; portal++)
		{
			short const *portal_index_pointer = TAG_BLOCK_HALO2_GET(&cluster->portal_indices, portal, short);
			long portal_index = portal_index_pointer ? *portal_index_pointer : NONE;
			unsigned long bit = 1UL << (portal_index & 31);
			long word_index = portal_index >> 5;
			struct visibility_halo2_projection *projection;
			struct visibility_halo2_window *next;
			short new_index;

			if (portal_index < 0 || portal_index >= bsp->portals.count || portal_index >= VISIBILITY_HALO2_PORTAL_LIMIT)
				continue;
			if (!(projection = visibility_halo2_portal_projection(bsp, collision, camera, portal_index)))
			{
				complete = FALSE;
				continue;
			}
			/* new to the path, open and in the window; a view from both sides
			ignores the side blocks */
			if ((entry->visited_portal_bits[word_index] & bit) || !(visibility_halo2_globals.open_bits[word_index] & bit))
				continue;
			if ((projection->state == _portal_halo2_seen_from_behind && (projection->flags & PORTAL_HALO2_BLOCKS_VIEW_FROM_BEHIND_FLAG)) ||
				(projection->state == _portal_halo2_seen_from_front && (projection->flags & PORTAL_HALO2_BLOCKS_VIEW_FROM_FRONT_FLAG)))
			{
				continue;
			}
			if (!((projection->state == _portal_halo2_seen_from_behind && projection->back_cluster_index == cluster_index) ||
				(projection->state == _portal_halo2_seen_from_front && projection->front_cluster_index == cluster_index) ||
				(projection->state == _portal_halo2_seen_from_both_sides &&
					visibility_halo2_window_find_portal(index, (short)portal_index) == NONE)))
			{
				continue;
			}
			if (!(projection->bounds.x1 >= entry->rect.x0 && entry->rect.x1 >= projection->bounds.x0 &&
				projection->bounds.y1 >= entry->rect.y0 && entry->rect.y1 >= projection->bounds.y0))
			{
				continue;
			}
			/* the new window: the part of the portal inside the old one */
			if (visibility_halo2_globals.window_count == VISIBILITY_HALO2_WINDOW_LIMIT ||
				VISIBILITY_HALO2_POINT_LIMIT - visibility_halo2_globals.window_point_count < VISIBILITY_HALO2_PORTAL_POINT_LIMIT)
			{
				complete = FALSE;
				continue;
			}
			new_index = (short)visibility_halo2_globals.window_count++;
			next = &visibility_halo2_globals.windows[new_index];
			next->corners = &visibility_halo2_globals.window_points[visibility_halo2_globals.window_point_count];
			visibility_halo2_globals.window_point_count += VISIBILITY_HALO2_PORTAL_POINT_LIMIT;
			/* K visibility_window_clip (@retail 0x173380) */
			next->corner_count = visibility_halo2_clip_to_polygon(projection->count, projection->points, entry->corner_count,
				entry->corners, VISIBILITY_HALO2_PORTAL_POINT_LIMIT, next->corners, VISIBILITY_HALO2_POLYGON_TOLERANCE);
			if (next->corner_count >= 3)
			{
				short other_cluster = projection->back_cluster_index == cluster_index ?
					projection->front_cluster_index : projection->back_cluster_index;

				next->previous_index = index;
				next->portal_index = (short)portal_index;
				next->cluster_index = other_cluster;
				next->rect.x0 = FLT_MAX;
				next->rect.x1 = -FLT_MAX;
				next->rect.y0 = FLT_MAX;
				next->rect.y1 = -FLT_MAX;
				next->nearest_depth = projection->nearest_depth;
				memcpy(next->visited_portal_bits, entry->visited_portal_bits, sizeof(next->visited_portal_bits));
				next->visited_portal_bits[word_index] |= bit;
				visibility_halo2_globals.window_point_count = (long)(next->corners - visibility_halo2_globals.window_points) +
					next->corner_count;
				visibility_halo2_box_include(&next->rect, next->corners, next->corner_count);
				if (other_cluster < 0 || other_cluster >= bsp->clusters.count || other_cluster >= VISIBILITY_HALO2_CLUSTER_MAXIMUM)
					continue;
				visibility_halo2_list_push(other_cluster, new_index);
				if ((visibility_halo2_globals.queue_tail + 1) % VISIBILITY_HALO2_WINDOW_LIMIT != visibility_halo2_globals.queue_head)
				{
					visibility_halo2_globals.queue[visibility_halo2_globals.queue_tail++] = new_index;
					if (visibility_halo2_globals.queue_tail == VISIBILITY_HALO2_WINDOW_LIMIT)
						visibility_halo2_globals.queue_tail = 0;
				}
				else
				{
					complete = FALSE;
				}
			}
			else
			{
				/* fewer than three corners: the room given back */
				visibility_halo2_globals.window_point_count = (long)(next->corners - visibility_halo2_globals.window_points);
				visibility_halo2_globals.window_count--;
			}
		}
	}
	return complete;
}

/* K visibility_find_clusters_through_portals (@retail 0x173130) for one
camera, with K visibility_windows_add_all_clusters (@retail 0x1730a0): a
cluster enters when the scan reaches the head of its list of windows */
static void visibility_halo2_find_clusters(
	struct structure_bsp_render_halo2 const *bsp,
	struct collision_bsp_halo2 const *collision,
	struct visibility_halo2_camera const *camera,
	short cluster_index,
	struct visibility_halo2_result *result)
{
	struct visibility_halo2_window *entry;
	long index;

	visibility_halo2_globals.window_count = 0;
	visibility_halo2_globals.window_point_count = 0;
	visibility_halo2_globals.projection_point_count = 0;
	memset(visibility_halo2_globals.projected, 0, sizeof(visibility_halo2_globals.projected));
	memset(visibility_halo2_globals.list_valid, 0, sizeof(visibility_halo2_globals.list_valid));
	result->complete = TRUE;
	if (cluster_index == NONE)
		return;
	/* K visibility_window_add_full_view (@retail 0x172bb0) */
	entry = &visibility_halo2_globals.windows[visibility_halo2_globals.window_count++];
	memset(entry, 0, sizeof(*entry));
	entry->previous_index = NONE;
	entry->portal_index = NONE;
	entry->cluster_index = cluster_index;
	entry->rect = camera->rectangle;
	entry->corners = visibility_halo2_globals.window_points;
	visibility_halo2_globals.window_point_count = 4;
	memcpy(entry->corners, camera->outline, sizeof(camera->outline));
	entry->corner_count = 4;
	visibility_halo2_list_push(cluster_index, 0);
	visibility_halo2_globals.queue_head = 0;
	visibility_halo2_globals.queue_tail = 1;
	visibility_halo2_globals.queue[0] = 0;
	result->complete = visibility_halo2_flood(bsp, collision, camera);
	result->windows = visibility_halo2_globals.window_count;
	for (index = 0; index < visibility_halo2_globals.window_count; index++)
	{
		short cluster = visibility_halo2_globals.windows[index].cluster_index;

		if (index != visibility_halo2_list_head(cluster))
			continue;
		if (result->cluster_count >= VISIBILITY_HALO2_VISIBLE_CLUSTER_LIMIT)
		{
			result->complete = FALSE;
			break;
		}
		result->clusters[result->cluster_count++] = cluster;
		result->cluster_bits[cluster >> 5] |= 1UL << (cluster & 31);
	}
}

/* ---------- public code */

/* K visibility_build_for_camera (render_first_person_geometry.cpp @retail
0x3f2c0) with K visibility_query_run for the camera's view: its cluster
(K camera_find_cluster, the last one kept when the camera is outside the
level), then the portal search from it */
struct visibility_halo2_result const *visibility_halo2_camera_run(
	struct rasterizer_halo2_camera const *view)
{
	struct visibility_halo2_result *result = &visibility_halo2_globals.result;
	struct structure_bsp_render_halo2 const *bsp = visibility_halo2_structure();
	struct collision_bsp_halo2 const *collision = bsp ? visibility_halo2_collision_bsp(bsp) : NULL;
	struct visibility_halo2_camera camera;
	real_point3d position;
	long leaf_index;
	short cluster_index;

	memset(result, 0, sizeof(*result));
	result->camera_cluster = NONE;
	if (!bsp || !collision)
		return result;
	visibility_halo2_open_bits_update(bsp);
	position.x = view->position[0];
	position.y = view->position[1];
	position.z = view->position[2];
	object_halo2_location_for_point(&position, &leaf_index, &cluster_index);
	if (cluster_index != NONE)
		visibility_halo2_globals.last_cluster_index = cluster_index;
	else
		result->camera_outside = TRUE;
	result->camera_cluster = visibility_halo2_globals.last_cluster_index;
	if (result->camera_cluster < 0 || result->camera_cluster >= bsp->clusters.count)
		result->camera_cluster = NONE;
	visibility_halo2_camera_build(view, &camera);
	visibility_halo2_find_clusters(bsp, collision, &camera, result->camera_cluster, result);
	return result;
}

struct visibility_halo2_result const *visibility_halo2_camera_result(
	void)
{
	return &visibility_halo2_globals.result;
}

void visibility_halo2_dispose(
	void)
{
	memset(&visibility_halo2_globals, 0, sizeof(visibility_halo2_globals));
	visibility_halo2_globals.last_cluster_index = NONE;
}

#endif
