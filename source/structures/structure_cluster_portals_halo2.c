/*
STRUCTURE_CLUSTER_PORTALS_HALO2.C

Halo 2's cluster walks (structure_cluster_portals_halo2.h). Each function
cites its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled,
commit 3768648, GPL-3.0-or-later). The section's records are read in place
through the window.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "cache/cache_files_halo2.h"
#include "structures/structure_cluster_portals_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/collision_bsp_definitions_halo2.h"

#include <math.h>
#include <stddef.h>

/* ---------- constants */

enum
{
	/* K k_portal_vertex_limit */
	STRUCTURE_HALO2_PORTAL_VERTEX_LIMIT = 128,
};

/* ---------- structures */

/* K s_structure_portal (structure_geometry.h) */
struct structure_halo2_portal
{
	short back_cluster_index;
	short front_cluster_index;
	long plane_index;
	real_point3d center;
	real radius;
	long flags;
	struct tag_block_halo2 vertices; /* real_point3d each */
};
typedef char structure_halo2_portal_size_check[sizeof(struct structure_halo2_portal) == 0x24 ? 1 : -1];

/* K s_level_cluster's portals (0xB0 bytes each) */
struct structure_halo2_cluster_view
{
	unsigned char unknown00[0x8C];
	struct tag_block_halo2 portal_indices; /* shorts */
	unsigned char unknown94[0xB0 - 0x94];
};
typedef char structure_halo2_cluster_size_check[sizeof(struct structure_halo2_cluster_view) == 0xB0 ? 1 : -1];

/* K s_structure_bsp_tag, the fields read here */
struct structure_halo2_portals_view
{
	unsigned char unknown00[0x18];
	XPTR(struct collision_bsp_halo2) bsp;
	unsigned char unknown1c[0x5C - 0x1C];
	struct tag_block_halo2 portals;
	unsigned char unknown64[0x9C - 0x64];
	struct tag_block_halo2 clusters;
};
typedef char structure_halo2_portals_view_check[offsetof(struct structure_halo2_portals_view, clusters) == 0x9C ? 1 : -1];

/* ---------- globals */

struct structure_halo2_cluster_marks structure_halo2_cluster_marks;

/* K g_projection_axis_order_table (polygon_clip_and_projection.cpp): the
two coordinates kept for each axis and side */
static short const structure_halo2_projection_axis_order[6][2] =
{
	{ 2, 1 }, { 1, 2 }, { 0, 2 }, { 2, 0 }, { 1, 0 }, { 0, 1 },
};

/* ---------- private code */

static struct structure_halo2_portals_view const *structure_halo2_loaded(
	void)
{
	return cache_files_halo2_structure_bsp_data();
}

static real structure_halo2_coordinate(
	real const *point,
	short axis)
{
	return point[axis];
}

/* K vector3f_get_dominant_axis (vector_dominant_axis.cpp @retail 0x120850):
of equal ones the last counts */
static short structure_halo2_dominant_axis(
	real_vector3d const *vector)
{
	real abs_i = (real)fabs(vector->i);
	real abs_j = (real)fabs(vector->j);
	real abs_k = (real)fabs(vector->k);

	if (abs_k >= abs_j && abs_k >= abs_i)
		return 2;
	if (abs_j >= abs_i)
		return 1;
	return 0;
}

/* K polygon2d_is_point_within_margin (polygon2d_geometry.cpp @retail
0x23a160): inside the convex polygon or at most |radius| outside each
nonzero edge's line */
static boolean structure_halo2_point2d_within_margin(
	real_point2d const *point,
	real radius,
	short count,
	real_point2d const *points)
{
	real radius_squared = radius * radius;
	short i;

	for (i = 0; i < count; i++)
	{
		long next = (i + 1 >= count) ? 0 : i + 1;
		real_point2d const *current = &points[i];
		real edge_x = points[next].x - current->x;
		real edge_y = points[next].y - current->y;
		real offset_x = point->x - current->x;
		real offset_y = point->y - current->y;
		real length_squared = edge_x * edge_x + edge_y * edge_y;

		if (length_squared != 0.0f)
		{
			real cross = offset_x * edge_y - offset_y * edge_x;

			if (cross > 0.0f && cross * cross > length_squared * radius_squared)
				return FALSE;
		}
	}
	return TRUE;
}

/* K cluster_portal_touches_sphere (@retail 0x14a370): the sphere crosses
the portal's plane and passes its bounding sphere and its edges, with the
sphere's section at the plane as the margin (mere contact fails). The
vertex count isn't checked against the limit in K; ours stops at it */
static boolean structure_halo2_portal_touches_sphere(
	struct structure_halo2_portals_view const *bsp,
	real_point3d const *point,
	short portal_index,
	real radius)
{
	struct structure_halo2_portal const *portal = TAG_BLOCK_HALO2_GET(&bsp->portals, portal_index, struct structure_halo2_portal);
	struct collision_bsp_halo2 const *collision_bsp = bsp->bsp ? xbox_pointer(bsp->bsp) : NULL;
	struct collision_bsp_plane_halo2 const *structure_plane;
	real distance;

	if (!portal || !collision_bsp)
		return FALSE;
	structure_plane = TAG_BLOCK_HALO2_GET(&collision_bsp->planes, portal->plane_index, struct collision_bsp_plane_halo2);
	if (!structure_plane)
		return FALSE;
	distance = structure_plane->plane.n.i * point->x + structure_plane->plane.n.j * point->y +
		structure_plane->plane.n.k * point->z - structure_plane->plane.d;
	if (radius > (real)fabs(distance))
	{
		real_vector3d offset;
		real portal_radius = portal->radius + radius;

		offset.i = portal->center.x - point->x;
		offset.j = portal->center.y - point->y;
		offset.k = portal->center.z - point->z;
		if (offset.j * offset.j + offset.i * offset.i + offset.k * offset.k < portal_radius * portal_radius)
		{
			short axis = structure_halo2_dominant_axis(&structure_plane->plane.n);
			long positive = (&structure_plane->plane.n.i)[axis] > 0.0f;
			short const *order = structure_halo2_projection_axis_order[axis * 2 + positive];
			real projected[3];
			real_point2d point2d;
			real_point2d vertices[STRUCTURE_HALO2_PORTAL_VERTEX_LIMIT];
			short count = 0;
			long i;

			/* dropping the dominant axis gives the portal and the sphere's
			section one 2D plane */
			projected[0] = structure_plane->plane.n.i * (0.0f - distance) + point->x;
			projected[1] = structure_plane->plane.n.j * (0.0f - distance) + point->y;
			projected[2] = structure_plane->plane.n.k * (0.0f - distance) + point->z;
			point2d.x = structure_halo2_coordinate(projected, order[0]);
			point2d.y = structure_halo2_coordinate(projected, order[1]);
			for (i = 0; i < portal->vertices.count && i < STRUCTURE_HALO2_PORTAL_VERTEX_LIMIT; i++)
			{
				real_point3d const *vertex = TAG_BLOCK_HALO2_GET(&portal->vertices, i, real_point3d);

				if (!vertex)
					break;
				vertices[count].x = structure_halo2_coordinate(&vertex->x, order[0]);
				vertices[count].y = structure_halo2_coordinate(&vertex->x, order[1]);
				count++;
			}
			if (structure_halo2_point2d_within_margin(&point2d, (real)sqrt(radius * radius - distance * distance),
				count, vertices))
			{
				return TRUE;
			}
		}
	}
	return FALSE;
}

/* ---------- public code */

long structure_halo2_cluster_count(
	void)
{
	struct structure_halo2_portals_view const *bsp = structure_halo2_loaded();

	return bsp ? bsp->clusters.count : 0;
}

/* K structure_clusters_from_bit_vector (@retail 0x14a550) */
short structure_halo2_clusters_from_bit_vector(
	unsigned long const *bits,
	short *count,
	short maximum_count,
	short *clusters)
{
	long cluster_count = structure_halo2_cluster_count();
	short written = 0;
	long i;

	*count = 0;
	for (i = 0; i < cluster_count; i++)
	{
		if (bits[i >> 5] & (1UL << (i & 31)))
		{
			if (written < maximum_count)
				clusters[written++] = (short)i;
			(*count)++;
		}
	}
	return written;
}

/* K structure_flood_from_sphere (@retail 0x14a5b0) */
short structure_halo2_flood_from_sphere(
	short cluster_index,
	real_point3d const *point,
	real radius,
	short maximum_count,
	short *clusters)
{
	struct structure_halo2_portals_view const *bsp = structure_halo2_loaded();
	struct structure_halo2_cluster_view const *cluster;
	short count;
	long i;

	if (maximum_count-- > 0)
		*clusters++ = cluster_index;
	structure_halo2_cluster_marks.cluster_visit_stamps[cluster_index] = structure_halo2_cluster_marks.current_cluster_stamp;
	count = 1;
	cluster = bsp ? TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct structure_halo2_cluster_view) : NULL;
	for (i = 0; cluster && i < cluster->portal_indices.count; i++)
	{
		short const *portal_index = TAG_BLOCK_HALO2_GET(&cluster->portal_indices, i, short);
		struct structure_halo2_portal const *portal =
			portal_index ? TAG_BLOCK_HALO2_GET(&bsp->portals, *portal_index, struct structure_halo2_portal) : NULL;
		short other_cluster;

		if (!portal)
			continue;
		other_cluster = portal->back_cluster_index == cluster_index ? portal->front_cluster_index : portal->back_cluster_index;
		if (other_cluster < 0 || other_cluster >= STRUCTURE_HALO2_MAXIMUM_CLUSTERS)
			continue;
		if (structure_halo2_cluster_marks.cluster_visit_stamps[other_cluster] != structure_halo2_cluster_marks.current_cluster_stamp &&
			structure_halo2_portal_touches_sphere(bsp, point, *portal_index, radius))
		{
			short added = structure_halo2_flood_from_sphere(other_cluster, point, radius, maximum_count, clusters);

			clusters += added;
			count += added;
			maximum_count -= added;
		}
	}
	return count;
}

#endif
