/*
COLLISION_BSP_HALO2.C

Halo 2's line traces through the collision BSPs (collision_bsp_halo2.h).
The BSP's records are the tag's (port/common/halo2/definitions/
collision_bsp_definitions_halo2.h); a trace reads them in place.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/physics/collision_bsp_queries.cpp (collision_bsp_is_inside_surface
@retail 0x1debd0, collision_bsp_find_leaf_surface @retail 0x1dea00,
collision_bsp_trace_node @retail 0x1de6d0, collision_bsp_trace_segment
@retail 0x1de630), K/src/physics/collision_bsp2d.cpp
(collision_bsp2d_find_surface @retail 0x296520),
K/src/physics/collision_queries.cpp (collision_trace_line @retail 0x1697c0,
collision_trace_instance @retail, collision_instance_passes_filter,
collision_result_set_surface, collision_flags_to_test_flags),
K/src/physics/collision_cluster_trace.cpp
(collision_trace_cluster_instances @retail 0x244980),
K/src/base/math/quaternion_and_segment_math.cpp (segment_intersects_sphere),
K/src/base/math/matrix4x3.cpp (matrix4x3_unapply_point).

Ours:
- a cluster's instances are each tested in their list's order
  (K walks the cluster's instance tree, the physics library's search code,
  which only skips instances the line can't reach; the nearest hit is the
  same);
- no fog planes yet (the objects are collision_objects_halo2.c's);
- every breakable surface counts as intact (no breakage state yet).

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
#include "physics/collision_bsp_halo2.h"
#include "objects/objects_halo2.h"
#include "physics/collision_objects_halo2.h"
#include "structures/structure_cluster_portals_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K k_bsp_trace_* (collision_bsp_queries.h) */
	COLLISION_BSP_HALO2_TEST_ENTERING_SOLID = 1,
	COLLISION_BSP_HALO2_TEST_LEAVING_SOLID = 2,
	COLLISION_BSP_HALO2_TEST_SKIP_TWO_SIDED = 4,
	COLLISION_BSP_HALO2_TEST_SKIP_SHOT_PASS_THROUGH = 8,
	COLLISION_BSP_HALO2_TEST_SKIP_BREAKABLE = 0x10,
	COLLISION_BSP_HALO2_TEST_ANY_HIT = 0x20,
	/* K k_bsp_leaf_two_sided_flag */
	COLLISION_BSP_HALO2_LEAF_TWO_SIDED = 1,
	/* K k_bsp3d_child_is_leaf_flag, k_bsp3d_leaf_index_mask */
	COLLISION_BSP_HALO2_CHILD_IS_LEAF = 0x800000,
	COLLISION_BSP_HALO2_LEAF_INDEX_MASK = 0x7FFFFF,
	/* K k_bsp2d_leaf_flag, k_bsp2d_index_mask */
	COLLISION_BSP2D_HALO2_LEAF_FLAG = 0x8000,
	COLLISION_BSP2D_HALO2_INDEX_MASK = 0x7FFF,

	/* K s_structure_bsp_tag (globals.h) */
	STRUCTURE_HALO2_COLLISION_MATERIAL_COUNT_OFFSET = 0xC,
	STRUCTURE_HALO2_COLLISION_MATERIALS_OFFSET = 0x10,
	STRUCTURE_HALO2_COLLISION_BSP_OFFSET = 0x18,
	STRUCTURE_HALO2_LEAF_COUNT_OFFSET = 0x2C,
	STRUCTURE_HALO2_LEAVES_OFFSET = 0x30,
	STRUCTURE_HALO2_CLUSTER_COUNT_OFFSET = 0x9C,
	STRUCTURE_HALO2_CLUSTERS_OFFSET = 0xA0,
	STRUCTURE_HALO2_INSTANCE_DEFINITIONS_OFFSET = 0x138,
	STRUCTURE_HALO2_INSTANCES_OFFSET = 0x140,
	STRUCTURE_HALO2_LEAF_SIZE = 8,
	/* K s_collision_material_entry: bsp_material_index, the global
	material, at +8 */
	STRUCTURE_HALO2_COLLISION_MATERIAL_SIZE = 0x14,
	STRUCTURE_HALO2_COLLISION_MATERIAL_TYPE_OFFSET = 8,
	/* K s_level_cluster: its instances' indices (shorts) */
	STRUCTURE_HALO2_CLUSTER_SIZE = 0xB0,
	STRUCTURE_HALO2_CLUSTER_INSTANCES_OFFSET = 0x98,
	/* K s_structure_geometry_instance, s_structure_instance_definition */
	STRUCTURE_HALO2_INSTANCE_SIZE = 0x58,
	STRUCTURE_HALO2_INSTANCE_DEFINITION_SIZE = 0xC8,
	STRUCTURE_HALO2_INSTANCE_DEFINITION_BSP_OFFSET = 0x70,
};

/* K e_bsp_trace_leaf_state */
enum
{
	_collision_bsp_halo2_leaf_none = 0,
	_collision_bsp_halo2_leaf_inside,
	_collision_bsp_halo2_leaf_two_sided,
	_collision_bsp_halo2_leaf_outside,
};

/* K k_collision_hit_point_nudge_distance, k_collision_hit_point_parallel_step */
#define COLLISION_HALO2_HIT_POINT_NUDGE_DISTANCE 0.00024414062f
#define COLLISION_HALO2_HIT_POINT_PARALLEL_STEP 0.03125f

/* ---------- structures */

/* K s_bsp_collision_leaf */
struct collision_bsp_halo2_leaf
{
	unsigned char flags;
	unsigned char plane_reference_count;
	unsigned short first_plane_reference;
};

/* K s_bsp_plane_reference */
struct collision_bsp_halo2_plane_reference
{
	short plane_index;
	short bsp2d_node_index;
};

/* the BSP's arrays through the window (K s_bsp_collision_tree) */
struct collision_bsp_halo2_tree
{
	long node_count;
	struct collision_bsp3d_node_halo2 const *nodes;
	real_plane3d const *planes;
	long leaf_count;
	struct collision_bsp_halo2_leaf const *leaves;
	struct collision_bsp_halo2_plane_reference const *plane_references;
	struct collision_bsp2d_node_halo2 const *bsp2d_nodes;
	long surface_count;
	struct collision_bsp_surface_halo2 const *surfaces;
	struct collision_bsp_edge_halo2 const *edges;
	struct collision_bsp_vertex_halo2 const *vertices;
};

/* K s_bsp_trace_context */
struct collision_bsp_halo2_context
{
	unsigned long flags;
	struct collision_bsp_halo2_tree const *tree;
	real_point3d const *origin;
	real_vector3d const *offset;
	struct collision_bsp_halo2_trace *hit;
	long previous_leaf_index;
	unsigned char previous_leaf_state;
	long crossing_plane_index;
};

/* ---------- globals */

/* K g_projection_axis_order_table: the two coordinates kept for each axis
and side */
static short const collision_bsp_halo2_axis_order[6][2] =
{
	{ 2, 1 }, { 1, 2 }, { 0, 2 }, { 2, 0 }, { 1, 0 }, { 0, 1 },
};

/* ---------- private code */

static void const *collision_bsp_halo2_array(
	struct tag_block_halo2 const *block)
{
	return block->count > 0 && block->address ? xbox_pointer(block->address) : NULL;
}

static boolean collision_bsp_halo2_tree_get(
	struct collision_bsp_halo2 const *bsp,
	struct collision_bsp_halo2_tree *tree)
{
	tree->node_count = bsp->bsp3d_nodes.count;
	tree->nodes = collision_bsp_halo2_array(&bsp->bsp3d_nodes);
	tree->planes = collision_bsp_halo2_array(&bsp->planes);
	tree->leaf_count = bsp->leaves.count;
	tree->leaves = collision_bsp_halo2_array(&bsp->leaves);
	tree->plane_references = collision_bsp_halo2_array(&bsp->bsp2d_references);
	tree->bsp2d_nodes = collision_bsp_halo2_array(&bsp->bsp2d_nodes);
	tree->surface_count = bsp->surfaces.count;
	tree->surfaces = collision_bsp_halo2_array(&bsp->surfaces);
	tree->edges = collision_bsp_halo2_array(&bsp->edges);
	tree->vertices = collision_bsp_halo2_array(&bsp->vertices);
	return tree->nodes && tree->planes && tree->leaves && tree->surfaces && tree->edges && tree->vertices;
}

static real collision_bsp_halo2_coordinate(
	real_point3d const *point,
	short axis)
{
	return axis == 0 ? point->x : axis == 1 ? point->y : point->z;
}

static real collision_bsp_halo2_component(
	real_vector3d const *vector,
	short axis)
{
	return axis == 0 ? vector->i : axis == 1 ? vector->j : vector->k;
}

/* K vector3f_projection_axis (projection_axis.h) */
static short collision_bsp_halo2_projection_axis(
	real_vector3d const *vector)
{
	real x = (real)fabs(vector->i);
	real y = (real)fabs(vector->j);
	real z = (real)fabs(vector->k);

	if (z >= y && z >= x)
		return 2;
	if (y >= x)
		return 1;
	return 0;
}

/* K collision_bsp2d_find_surface (@retail 0x296520) */
static long collision_bsp_halo2_bsp2d_find_surface(
	struct collision_bsp_halo2_tree const *tree,
	long node_index,
	real const *point)
{
	while (!(node_index & COLLISION_BSP2D_HALO2_LEAF_FLAG))
	{
		struct collision_bsp2d_node_halo2 const *node = &tree->bsp2d_nodes[node_index & COLLISION_BSP2D_HALO2_INDEX_MASK];
		real distance = node->normal.j * point[1] + node->normal.i * point[0] - node->distance;

		node_index = node->children[distance >= 0.0f ? 1 : 0];
	}
	if ((short)node_index != NONE)
		return node_index & COLLISION_BSP2D_HALO2_INDEX_MASK;
	return NONE;
}

/* K collision_bsp_is_inside_surface (@retail 0x1debd0), every breakable
surface intact */
static boolean collision_bsp_halo2_inside_surface(
	struct collision_bsp_halo2_tree const *tree,
	long surface_index,
	short projection_axis,
	boolean positive_side,
	real const *point)
{
	struct collision_bsp_surface_halo2 const *surface = &tree->surfaces[surface_index];
	short const *order = collision_bsp_halo2_axis_order[projection_axis * 2 + (positive_side ? 1 : 0)];
	long start_edge_index = surface->first_edge_index;
	long edge_index = start_edge_index;
	long guard = 0;

	do
	{
		struct collision_bsp_edge_halo2 const *edge = &tree->edges[edge_index];
		long reversed = edge->reverse_surface_index == surface_index;
		real_point3d const *start = &tree->vertices[edge->endpoints[reversed]].position;
		real_point3d const *end = &tree->vertices[edge->endpoints[!reversed]].position;
		real start_x = collision_bsp_halo2_coordinate(start, order[0]);
		real start_y = collision_bsp_halo2_coordinate(start, order[1]);
		real point_x = point[0] - start_x;
		real point_y = point[1] - start_y;
		real edge_x = collision_bsp_halo2_coordinate(end, order[0]) - start_x;
		real edge_y = collision_bsp_halo2_coordinate(end, order[1]) - start_y;

		/* the projected outline runs counterclockwise: right of an edge is outside */
		if (point_x * edge_y - edge_x * point_y > 0.0f)
			return FALSE;
		edge_index = edge->next_edge_indices[reversed];
	}
	while (edge_index != start_edge_index && ++guard < 0x10000);
	return TRUE;
}

/* K collision_bsp_find_leaf_surface (@retail 0x1dea00) */
static long collision_bsp_halo2_find_leaf_surface(
	struct collision_bsp_halo2_tree const *tree,
	long leaf_index,
	real_point3d const *origin,
	real_vector3d const *offset,
	long crossed_plane_index,
	real fraction,
	boolean must_be_inside)
{
	struct collision_bsp_halo2_leaf const *leaf = &tree->leaves[leaf_index];
	long reference_index = leaf->first_plane_reference;
	long end_reference_index = reference_index + leaf->plane_reference_count;

	for (; reference_index < end_reference_index; ++reference_index)
	{
		struct collision_bsp_halo2_plane_reference const *reference = &tree->plane_references[reference_index];
		long packed_plane_index = reference->plane_index;

		if ((packed_plane_index & COLLISION_BSP_HALO2_PLANE_INDEX_MASK) == crossed_plane_index)
		{
			real_plane3d const *plane = &tree->planes[crossed_plane_index];
			short axis = collision_bsp_halo2_projection_axis(&plane->n);
			boolean positive = (collision_bsp_halo2_component(&plane->n, axis) > 0.0f) !=
				((packed_plane_index & COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG) != 0);
			short const *order = collision_bsp_halo2_axis_order[axis * 2 + (positive ? 1 : 0)];
			real_point3d crossing;
			real projected[2];
			long surface_index;

			crossing.x = offset->i * fraction + origin->x;
			crossing.y = offset->j * fraction + origin->y;
			crossing.z = offset->k * fraction + origin->z;
			projected[0] = collision_bsp_halo2_coordinate(&crossing, order[0]);
			projected[1] = collision_bsp_halo2_coordinate(&crossing, order[1]);
			surface_index = collision_bsp_halo2_bsp2d_find_surface(tree, reference->bsp2d_node_index, projected);
			if (!must_be_inside || (surface_index != NONE &&
				collision_bsp_halo2_inside_surface(tree, surface_index, axis, positive, projected)))
			{
				return surface_index;
			}
		}
	}
	return NONE;
}

/* K bsp3d_node_get_child: the signed 24-bit back (side 0) or front child */
static long collision_bsp_halo2_child(
	struct collision_bsp3d_node_halo2 const *node,
	long side)
{
	unsigned char const *child = node->children + side * 3;
	long index = (long)((unsigned long)child[0] | ((unsigned long)child[1] << 8) | ((unsigned long)child[2] << 16));

	if (index & 0x800000L)
		index |= ~0xFFFFFFL;
	return index;
}

/* K collision_bsp_trace_node (@retail 0x1de6d0) */
static boolean collision_bsp_halo2_trace_node(
	struct collision_bsp_halo2_context *context,
	long node_index,
	real start_fraction,
	real end_fraction)
{
	struct collision_bsp_halo2_tree const *tree = context->tree;
	long current_leaf_index = NONE;
	unsigned char current_leaf_state = _collision_bsp_halo2_leaf_outside;
	boolean must_be_inside = FALSE;
	unsigned long test_flags = context->flags;
	long tested_leaf_index = NONE;

	/* down the nodes, the near child first where the segment crosses a split */
	while (!(node_index & COLLISION_BSP_HALO2_CHILD_IS_LEAF))
	{
		struct collision_bsp3d_node_halo2 const *node;
		real_plane3d const *plane;
		real origin_distance;
		real distance_change;
		boolean starts_in_front;
		boolean ends_in_front;

		if ((node_index & COLLISION_BSP_HALO2_LEAF_INDEX_MASK) >= tree->node_count)
			return FALSE;
		node = &tree->nodes[node_index & COLLISION_BSP_HALO2_LEAF_INDEX_MASK];
		plane = &tree->planes[node->plane];
		origin_distance = plane->n.k * context->origin->z + plane->n.j * context->origin->y +
			plane->n.i * context->origin->x - plane->d;
		distance_change = plane->n.k * context->offset->k + plane->n.j * context->offset->j + plane->n.i * context->offset->i;
		starts_in_front = distance_change * start_fraction + origin_distance >= 0.0f;
		ends_in_front = distance_change * end_fraction + origin_distance >= 0.0f;
		if (starts_in_front != ends_in_front)
		{
			boolean far_side = distance_change > 0.0f;
			real crossing_fraction = -(origin_distance / distance_change);

			if (collision_bsp_halo2_trace_node(context, collision_bsp_halo2_child(node, !far_side), start_fraction, crossing_fraction))
				return TRUE;
			if (crossing_fraction >= context->hit->fraction)
				return FALSE;
			context->crossing_plane_index = node->plane;
			start_fraction = crossing_fraction;
			node_index = collision_bsp_halo2_child(node, far_side);
		}
		else
		{
			node_index = collision_bsp_halo2_child(node, starts_in_front);
		}
	}

	/* open (inside, two-sided) or solid (NONE) space, and the leaf whose
	surfaces this crossing tests */
	if (node_index != NONE)
	{
		current_leaf_index = node_index & COLLISION_BSP_HALO2_LEAF_INDEX_MASK;
		if (current_leaf_index >= tree->leaf_count)
			return FALSE;
		current_leaf_state = (tree->leaves[current_leaf_index].flags & COLLISION_BSP_HALO2_LEAF_TWO_SIDED) ?
			_collision_bsp_halo2_leaf_two_sided : _collision_bsp_halo2_leaf_inside;
	}
	if ((test_flags & COLLISION_BSP_HALO2_TEST_ENTERING_SOLID) &&
		(context->previous_leaf_state == _collision_bsp_halo2_leaf_inside ||
			context->previous_leaf_state == _collision_bsp_halo2_leaf_two_sided) &&
		current_leaf_state == _collision_bsp_halo2_leaf_outside)
	{
		tested_leaf_index = context->previous_leaf_index;
	}
	else if ((test_flags & COLLISION_BSP_HALO2_TEST_LEAVING_SOLID) &&
		context->previous_leaf_state == _collision_bsp_halo2_leaf_outside &&
		(current_leaf_state == _collision_bsp_halo2_leaf_inside || current_leaf_state == _collision_bsp_halo2_leaf_two_sided))
	{
		tested_leaf_index = current_leaf_index;
	}
	else if (!(test_flags & COLLISION_BSP_HALO2_TEST_SKIP_TWO_SIDED) &&
		context->previous_leaf_state == _collision_bsp_halo2_leaf_two_sided &&
		current_leaf_state == _collision_bsp_halo2_leaf_two_sided)
	{
		/* two leaves with two-sided surfaces can share one open on both sides */
		tested_leaf_index = (test_flags & COLLISION_BSP_HALO2_TEST_ENTERING_SOLID) ? context->previous_leaf_index : current_leaf_index;
		must_be_inside = TRUE;
	}

	if (tested_leaf_index != NONE && context->crossing_plane_index != NONE)
	{
		long surface_index = collision_bsp_halo2_find_leaf_surface(tree, tested_leaf_index, context->origin, context->offset,
			context->crossing_plane_index, start_fraction, must_be_inside);

		if (surface_index != NONE && surface_index < tree->surface_count)
		{
			struct collision_bsp_surface_halo2 const *surface = &tree->surfaces[surface_index];

			if (!((surface->flags & COLLISION_SURFACE_HALO2_SHOT_PASS_THROUGH_FLAG) &&
					(test_flags & COLLISION_BSP_HALO2_TEST_SKIP_SHOT_PASS_THROUGH)) &&
				!((surface->flags & COLLISION_SURFACE_HALO2_BREAKABLE_FLAG) && (test_flags & COLLISION_BSP_HALO2_TEST_SKIP_BREAKABLE)))
			{
				context->hit->fraction = start_fraction;
				context->hit->plane = &tree->planes[context->crossing_plane_index];
				context->hit->leaf_index = tested_leaf_index;
				context->hit->surface_index = surface_index;
				context->hit->plane_index = (short)surface->plane_index;
				context->hit->surface_flags = surface->flags;
				context->hit->breakable_index = surface->breakable_index;
				context->hit->material_index = surface->material_index;
				return TRUE;
			}
		}
	}

	/* the open leaves in order, the last replaced after 256 */
	if (current_leaf_index != NONE)
	{
		if (context->hit->leaf_count < COLLISION_BSP_HALO2_LEAF_CAPACITY)
			context->hit->leaf_indices[context->hit->leaf_count++] = current_leaf_index;
		else
			context->hit->leaf_indices[COLLISION_BSP_HALO2_LEAF_CAPACITY - 1] = current_leaf_index;
	}
	context->previous_leaf_index = current_leaf_index;
	context->previous_leaf_state = current_leaf_state;
	return FALSE;
}

/* K collision_flags_to_test_flags: query bits 23 to 28 as the BSP's */
static unsigned long collision_halo2_test_flags(
	unsigned long flags)
{
	return (flags >> 23) & 0x3F;
}

/* K segment_intersects_sphere */
static boolean collision_halo2_segment_meets_sphere(
	real_point3d const *start,
	real_vector3d const *displacement,
	real_point3d const *center,
	real radius)
{
	real_vector3d delta;
	real c;
	real b;
	real length_squared;
	real discriminant;
	real end_term;

	delta.i = start->x - center->x;
	delta.j = start->y - center->y;
	delta.k = start->z - center->z;
	c = delta.i * delta.i + delta.j * delta.j + delta.k * delta.k - radius * radius;
	if (c < 0.0f)
		return TRUE;
	b = delta.i * displacement->i + delta.j * displacement->j + delta.k * displacement->k;
	if (b >= 0.0f)
		return FALSE;
	length_squared = displacement->i * displacement->i + displacement->j * displacement->j + displacement->k * displacement->k;
	discriminant = b * b - length_squared * c;
	if (discriminant <= 0.0f)
		return FALSE;
	end_term = 0.0f - length_squared - b;
	if (end_term < 0.0f)
		return TRUE;
	return discriminant > end_term * end_term;
}

/* K matrix4x3_unapply_point, and the same for a vector (no position) */
static void collision_halo2_unapply(
	real_matrix4x3 const *matrix,
	real const *in,
	boolean point,
	real *out)
{
	real x = in[0];
	real y = in[1];
	real z = in[2];

	if (matrix->scale == 0.0f)
	{
		out[0] = out[1] = out[2] = 0.0f;
		return;
	}
	if (point)
	{
		x -= matrix->position.x;
		y -= matrix->position.y;
		z -= matrix->position.z;
	}
	if (matrix->scale != 1.0f)
	{
		real inverse = 1.0f / matrix->scale;

		x *= inverse;
		y *= inverse;
		z *= inverse;
	}
	out[0] = matrix->forward.i * x + matrix->forward.j * y + matrix->forward.k * z;
	out[1] = matrix->left.i * x + matrix->left.j * y + matrix->left.k * z;
	out[2] = matrix->up.i * x + matrix->up.j * y + matrix->up.k * z;
}

/* a geometry instance (K s_structure_geometry_instance: its transform at
0, its definition at +0x34, its world sphere at +0x3C and +0x48) and its
definition's collision BSP, if K collision_instance_passes_filter
(@retail 0x1689b0) lets it take part (no pathfinding query here): the last
surface of its tree collidable. NULL otherwise */
static unsigned char const *collision_halo2_instance(
	unsigned char const *structure,
	long instance_index,
	struct collision_bsp_halo2 const **bsp)
{
	struct tag_block_halo2 const *instances = (struct tag_block_halo2 const *)(structure + STRUCTURE_HALO2_INSTANCES_OFFSET);
	struct tag_block_halo2 const *definitions = (struct tag_block_halo2 const *)(structure + STRUCTURE_HALO2_INSTANCE_DEFINITIONS_OFFSET);
	unsigned char const *instance;
	unsigned char const *definition;
	short definition_index;
	struct collision_bsp_surface_halo2 const *surfaces;

	if (instance_index < 0 || instance_index >= instances->count || !instances->address)
		return NULL;
	instance = (unsigned char const *)xbox_pointer(instances->address) + instance_index * STRUCTURE_HALO2_INSTANCE_SIZE;
	definition_index = *(short const *)(instance + 0x34);
	if (definition_index < 0 || definition_index >= definitions->count || !definitions->address)
		return NULL;
	definition = (unsigned char const *)xbox_pointer(definitions->address) + definition_index * STRUCTURE_HALO2_INSTANCE_DEFINITION_SIZE;
	*bsp = (struct collision_bsp_halo2 const *)(definition + STRUCTURE_HALO2_INSTANCE_DEFINITION_BSP_OFFSET);
	if ((*bsp)->surfaces.count <= 0 || !(*bsp)->surfaces.address)
		return NULL;
	surfaces = xbox_pointer((*bsp)->surfaces.address);
	if (surfaces[(*bsp)->surfaces.count - 1].flags & COLLISION_SURFACE_HALO2_EXCLUDED_FLAG)
		return NULL;
	return instance;
}

/* K collision_trace_instance with K collision_instance_passes_filter and
collision_result_set_surface */
static boolean collision_halo2_trace_instance(
	unsigned char const *structure,
	long instance_index,
	unsigned long flags,
	unsigned long test_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	struct collision_halo2_result *result)
{
	unsigned char const *instance;
	struct collision_bsp_halo2 const *bsp = NULL;
	real_matrix4x3 const *transform;
	real_point3d local_point;
	real_vector3d local_vector;
	static struct collision_bsp_halo2_trace hit;

	instance = collision_halo2_instance(structure, instance_index, &bsp);
	if (!instance)
		return FALSE;
	transform = (real_matrix4x3 const *)instance;
	/* (the rest of K collision_instance_passes_filter, collision_queries.cpp
	@retail 0x1689b0: the surface test is collision_halo2_instance's) */
	if (flags & COLLISION_HALO2_REQUIRE_PATHFINDING_FLAG)
	{
		struct tag_block_halo2 const *pathfinding = (struct tag_block_halo2 const *)(structure + STRUCTURE_BSP_HALO2_PATHFINDING_OFFSET);

		if (pathfinding->count > 0 && pathfinding->address)
		{
			/* an instance can lack an entry; an entry's first short is its
			owner, or NONE */
			struct pathfinding_data_halo2 const *block = xbox_pointer(pathfinding->address);
			short const *owners = block->instance_owners.address ? xbox_pointer(block->instance_owners.address) : NULL;

			if (instance_index >= block->instance_owners.count || !owners || owners[instance_index * 2] == NONE)
				return FALSE;
		}
	}
	if (!collision_halo2_segment_meets_sphere(point, vector, (real_point3d const *)(instance + 0x3C), *(real const *)(instance + 0x48)))
		return FALSE;
	collision_halo2_unapply(transform, &point->x, TRUE, &local_point.x);
	collision_halo2_unapply(transform, &vector->i, FALSE, &local_vector.i);
	if (!collision_bsp_halo2_trace_segment(test_flags, bsp, &hit, result->t, &local_point, &local_vector))
		return FALSE;
	result->type = _collision_halo2_hit_instance;
	result->geometry_instance_index = instance_index;
	result->struck_object_index = NONE;
	result->t = hit.fraction;
	/* K collision_result_set_surface: the plane into the world */
	result->plane.n.i = transform->up.i * hit.plane->n.k + transform->left.i * hit.plane->n.j + transform->forward.i * hit.plane->n.i;
	result->plane.n.j = transform->up.j * hit.plane->n.k + transform->left.j * hit.plane->n.j + transform->forward.j * hit.plane->n.i;
	result->plane.n.k = transform->up.k * hit.plane->n.k + transform->left.k * hit.plane->n.j + transform->forward.k * hit.plane->n.i;
	result->plane.d = transform->position.z * result->plane.n.k + hit.plane->d * transform->scale +
		transform->position.y * result->plane.n.j + result->plane.n.i * transform->position.x;
	if (hit.plane_index & COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG)
	{
		result->plane.n.i = -result->plane.n.i;
		result->plane.n.j = -result->plane.n.j;
		result->plane.n.k = -result->plane.n.k;
		result->plane.d = -result->plane.d;
	}
	result->leaf_index = hit.leaf_index;
	result->surface_index = hit.surface_index;
	result->plane_index = hit.plane_index;
	result->surface_flags = hit.surface_flags;
	result->breakable_index = hit.breakable_index;
	result->bsp_material_index = hit.material_index;
	(void)flags;
	return TRUE;
}

/* K collision_point_inside_instance (collision_queries.cpp @retail
0x168d60): an instance that passes the filter, within its world sphere,
whose own tree has no leaf at the point */
static boolean collision_halo2_point_inside_instance(
	unsigned char const *structure,
	long instance_index,
	real_point3d const *point)
{
	struct collision_bsp_halo2 const *bsp = NULL;
	unsigned char const *instance = collision_halo2_instance(structure, instance_index, &bsp);
	real_point3d const *center;
	real radius;
	real_vector3d delta;
	real_point3d local_point;

	if (!instance)
		return FALSE;
	center = (real_point3d const *)(instance + 0x3C);
	radius = *(real const *)(instance + 0x48);
	delta.i = center->x - point->x;
	delta.j = center->y - point->y;
	delta.k = center->z - point->z;
	if (delta.j * delta.j + delta.k * delta.k + delta.i * delta.i > radius * radius)
		return FALSE;
	collision_halo2_unapply((real_matrix4x3 const *)instance, &point->x, TRUE, &local_point.x);
	return object_halo2_bsp3d_find_leaf(bsp, &local_point) == NONE;
}

/* ---------- public code */

boolean collision_halo2_point_is_inside_solid(
	unsigned long flags,
	real_point3d const *point,
	long ignore_object_index,
	long other_ignored_object_index)
{
	unsigned char const *structure = cache_files_halo2_structure_bsp_data();
	long leaf_index;
	short cluster_index;

	object_halo2_location_for_point(point, &leaf_index, &cluster_index);
	if (leaf_index == NONE)
		return TRUE;
	/* (K's fog planes with a material come with the fog's collision) */
	if ((flags & COLLISION_HALO2_INSTANCES_FLAG) && structure && cluster_index != NONE)
	{
		long cluster_count = *(long const *)(structure + STRUCTURE_HALO2_CLUSTER_COUNT_OFFSET);
		unsigned char const *clusters = xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_HALO2_CLUSTERS_OFFSET));
		struct tag_block_halo2 const *indices;
		short const *list;
		long i;

		if (!clusters || cluster_index >= cluster_count)
			return FALSE;
		indices = (struct tag_block_halo2 const *)(clusters + cluster_index * STRUCTURE_HALO2_CLUSTER_SIZE +
			STRUCTURE_HALO2_CLUSTER_INSTANCES_OFFSET);
		list = indices->count > 0 && indices->address ? xbox_pointer(indices->address) : NULL;
		for (i = 0; list && i < indices->count; i++)
		{
			if (collision_halo2_point_inside_instance(structure, list[i], point))
				return TRUE;
		}
	}
	/* K: the objects of the point's cluster, the types asked for by name
	(an empty mask is none here); an entry's type, flags and bounds are its
	own, the following siblings skip them */
	if ((flags & COLLISION_HALO2_WITH_OBJECTS_FLAG) && cluster_index != NONE)
	{
		struct object_halo2_cluster_record const *reference = NULL;
		unsigned short object_flags = collision_halo2_flags_to_object_flags(flags);
		unsigned short types = (unsigned short)((flags >> COLLISION_HALO2_FIRST_OBJECT_TYPE_BIT) & 0x1FFF);
		struct object_halo2_cluster_iterator iterator;
		long object_index;

		for (object_index = object_halo2_cluster_first_collidable(cluster_index, &reference, &iterator); object_index != NONE;
			object_index = object_halo2_cluster_next_collidable(&reference, &iterator))
		{
			if ((types & (1 << (unsigned char)reference->type)) && !(reference->flags & object_flags))
			{
				real x = reference->center.x - point->x;
				real y = reference->center.y - point->y;
				real z = reference->center.z - point->z;
				real distance_squared = x * x;

				distance_squared += y * y;
				distance_squared += z * z;
				if (distance_squared <= reference->radius * reference->radius &&
					object_index != ignore_object_index && object_index != other_ignored_object_index &&
					collision_halo2_point_inside_objects(object_index, TRUE, flags, point, ignore_object_index,
						other_ignored_object_index))
				{
					return TRUE;
				}
			}
		}
	}
	return FALSE;
}

boolean collision_bsp_halo2_trace_segment(
	unsigned long test_flags,
	struct collision_bsp_halo2 const *bsp,
	struct collision_bsp_halo2_trace *result,
	real maximum_fraction,
	real_point3d const *start,
	real_vector3d const *offset)
{
	struct collision_bsp_halo2_tree tree;
	struct collision_bsp_halo2_context context;
	real end_fraction = maximum_fraction < 0.0f ? 0.0f : (maximum_fraction > 1.0f ? 1.0f : maximum_fraction);

	result->fraction = maximum_fraction < 0.0f ? 0.0f : maximum_fraction;
	result->leaf_count = 0;
	if (!bsp || !collision_bsp_halo2_tree_get(bsp, &tree))
		return FALSE;
	context.flags = test_flags;
	context.tree = &tree;
	context.origin = start;
	context.offset = offset;
	context.hit = result;
	context.previous_leaf_index = NONE;
	context.previous_leaf_state = _collision_bsp_halo2_leaf_none;
	context.crossing_plane_index = NONE;
	return collision_bsp_halo2_trace_node(&context, 0, 0.0f, end_fraction);
}

boolean collision_halo2_trace_line(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	struct collision_halo2_result *result)
{
	return collision_halo2_trace_line_ignoring(flags, point, vector, ignore_object_index, NONE, result);
}

/* the surface's own tree for the hit point's test: an instance's
definition or an object's model BSP (K collision_reference_get_data
@retail 0x168ce0); NULL for the level */
static struct collision_bsp_halo2 const *collision_halo2_hit_bsp(
	unsigned char const *structure,
	struct collision_halo2_result const *result)
{
	struct collision_bsp_halo2 const *bsp = NULL;

	if (result->type == _collision_halo2_hit_instance)
	{
		collision_halo2_instance(structure, result->geometry_instance_index, &bsp);
		return bsp;
	}
	if (result->type == _collision_halo2_hit_object)
		return collision_halo2_object_hit_bsp(result->struck_object_index, result->bsp_key);
	return NULL;
}

boolean collision_halo2_trace_line_ignoring(
	unsigned long flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long ignore_object_index,
	long other_ignored_object_index,
	struct collision_halo2_result *result)
{
	static struct collision_bsp_halo2_trace trace;
	unsigned char const *structure = cache_files_halo2_structure_bsp_data();
	struct collision_bsp_halo2 const *bsp;
	unsigned long test_flags;
	boolean found = FALSE;

	if (!(flags & (COLLISION_HALO2_ENTERING_SOLID_FLAG | COLLISION_HALO2_LEAVING_SOLID_FLAG)))
		flags |= COLLISION_HALO2_ENTERING_SOLID_FLAG | COLLISION_HALO2_LEAVING_SOLID_FLAG;
	memset(result, 0, sizeof(*result));
	result->t = 1.0f;
	result->type = _collision_halo2_hit_nothing;
	result->leaf_index = NONE;
	result->surface_index = NONE;
	result->geometry_instance_index = NONE;
	result->struck_object_index = NONE;
	result->bsp_material_index = NONE;
	result->material_type = NONE;
	result->start_leaf_index = NONE;
	result->end_leaf_index = NONE;
	result->bsp_key = (unsigned long)NONE;
	result->node_index = NONE;
	result->region_index = NONE;
	if (!structure || *(long const *)(structure + 0x14) <= 0)
		return FALSE;
	bsp = xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_HALO2_COLLISION_BSP_OFFSET));
	test_flags = collision_halo2_test_flags(flags);
	if (collision_bsp_halo2_trace_segment(test_flags, bsp, &trace, 1.0f, point, vector) && (flags & COLLISION_HALO2_LEVEL_FLAG))
	{
		result->type = _collision_halo2_hit_level;
		result->t = trace.fraction;
		result->plane = *trace.plane;
		if (trace.plane_index & COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG)
		{
			result->plane.n.i = -result->plane.n.i;
			result->plane.n.j = -result->plane.n.j;
			result->plane.n.k = -result->plane.n.k;
			result->plane.d = -result->plane.d;
		}
		result->leaf_index = trace.leaf_index;
		result->surface_index = trace.surface_index;
		result->plane_index = trace.plane_index;
		result->surface_flags = trace.surface_flags;
		result->breakable_index = trace.breakable_index;
		result->bsp_material_index = trace.material_index;
		found = TRUE;
	}
	if (trace.leaf_count > 0)
	{
		result->start_leaf_index = trace.leaf_indices[0];
		result->end_leaf_index = trace.leaf_indices[trace.leaf_count - 1];
		/* each open leaf's cluster once: its instances, then its objects
		(ours: no fog planes yet). The cluster and object marks keep a
		cluster and an object entry from counting twice */
		if ((flags & (COLLISION_HALO2_INSTANCES_FLAG | COLLISION_HALO2_WITH_OBJECTS_FLAG)) &&
			(!found || !(flags & COLLISION_HALO2_ANY_HIT_FLAG)))
		{
			static unsigned char instance_seen[1024];
			long leaf_count = *(long const *)(structure + STRUCTURE_HALO2_LEAF_COUNT_OFFSET);
			unsigned char const *leaves = xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_HALO2_LEAVES_OFFSET));
			long cluster_count = *(long const *)(structure + STRUCTURE_HALO2_CLUSTER_COUNT_OFFSET);
			unsigned char const *clusters = xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_HALO2_CLUSTERS_OFFSET));
			long leaf;

			structure_halo2_cluster_marks.current_cluster_stamp++;
			structure_halo2_cluster_marks.is_cluster_walk_active = TRUE;
			if (flags & COLLISION_HALO2_INSTANCES_FLAG)
				memset(instance_seen, 0, sizeof(instance_seen));
			if (flags & COLLISION_HALO2_WITH_OBJECTS_FLAG)
			{
				objects_halo2_search_marks.stamp++;
				objects_halo2_search_marks.active = TRUE;
				if (!(flags & COLLISION_HALO2_OBJECT_TYPES_MASK))
					flags |= COLLISION_HALO2_OBJECT_TYPES_MASK;
			}
			for (leaf = 0; leaf < trace.leaf_count && leaves && clusters; leaf++)
			{
				long leaf_index = trace.leaf_indices[leaf];
				short cluster_index;

				if (leaf_index < 0 || leaf_index >= leaf_count)
					continue;
				cluster_index = *(short const *)(leaves + leaf_index * STRUCTURE_HALO2_LEAF_SIZE);
				if (cluster_index < 0 || cluster_index >= cluster_count || cluster_index >= STRUCTURE_HALO2_MAXIMUM_CLUSTERS ||
					structure_halo2_cluster_marks.cluster_visit_stamps[cluster_index] ==
						structure_halo2_cluster_marks.current_cluster_stamp)
				{
					continue;
				}
				structure_halo2_cluster_marks.cluster_visit_stamps[cluster_index] = structure_halo2_cluster_marks.current_cluster_stamp;
				if (flags & COLLISION_HALO2_INSTANCES_FLAG)
				{
					struct tag_block_halo2 const *indices = (struct tag_block_halo2 const *)(clusters +
						cluster_index * STRUCTURE_HALO2_CLUSTER_SIZE + STRUCTURE_HALO2_CLUSTER_INSTANCES_OFFSET);
					short const *list = indices->count > 0 && indices->address ? xbox_pointer(indices->address) : NULL;
					long i;

					for (i = 0; list && i < indices->count; i++)
					{
						long instance_index = list[i];

						if (instance_index < 0 || instance_index >= (long)sizeof(instance_seen) || instance_seen[instance_index])
							continue;
						instance_seen[instance_index] = 1;
						if (collision_halo2_trace_instance(structure, instance_index, flags, test_flags, point, vector, result))
						{
							found = TRUE;
							if (flags & COLLISION_HALO2_ANY_HIT_FLAG)
								break;
						}
					}
					if (found && (flags & COLLISION_HALO2_ANY_HIT_FLAG))
						break;
				}
				if (flags & COLLISION_HALO2_WITH_OBJECTS_FLAG)
				{
					/* K: the checks cover the cluster's entry; the chain tests the
					following siblings without their types, exclusions or
					bounds, and its walks don't check the marks */
					struct object_halo2_cluster_record const *reference = NULL;
					unsigned short object_flags = collision_halo2_flags_to_object_flags(flags);
					unsigned short type_mask = (unsigned short)((flags >> COLLISION_HALO2_FIRST_OBJECT_TYPE_BIT) & 0x1FFF);
					struct object_halo2_cluster_iterator iterator;
					long object_index;

					for (object_index = object_halo2_cluster_first_collidable(cluster_index, &reference, &iterator);
						object_index != NONE; object_index = object_halo2_cluster_next_collidable(&reference, &iterator))
					{
						long mark = object_index & 0xFFFF;

						if (objects_halo2_search_marks.marks[mark] == objects_halo2_search_marks.stamp)
							continue;
						objects_halo2_search_marks.marks[mark] = objects_halo2_search_marks.stamp;
						if ((type_mask & (1 << (unsigned char)reference->type)) && !(reference->flags & object_flags) &&
							collision_halo2_segment_meets_sphere(point, vector, &reference->center, reference->radius) &&
							object_index != ignore_object_index && object_index != other_ignored_object_index &&
							collision_halo2_trace_object_chain(object_index, TRUE, flags, test_flags, point, vector,
								ignore_object_index, other_ignored_object_index, result))
						{
							found = TRUE;
						}
						if (found && (flags & COLLISION_HALO2_ANY_HIT_FLAG))
							break;
					}
					if (found && (flags & COLLISION_HALO2_ANY_HIT_FLAG))
						break;
				}
			}
			if (flags & COLLISION_HALO2_WITH_OBJECTS_FLAG)
				objects_halo2_search_marks.active = FALSE;
			structure_halo2_cluster_marks.is_cluster_walk_active = FALSE;
		}
	}
	/* a miss leaves the point at the end of the line */
	result->point.x = point->x + vector->i * result->t;
	result->point.y = point->y + vector->j * result->t;
	result->point.z = point->z + vector->k * result->t;
	/* K collision_trace_line's k_collision_adjust_hit_point_flag: rounding
	can put the point behind the surface or in another leaf. The level's
	last leaf and, for an instance or an object, the surface's own tree's
	leaf (K gives that tree the world point, untransformed) are compared; a
	mismatch moves the point 1/4096 along the normal, and if either tree
	then has no leaf there, back along the line until both do */
	if (found && (flags & COLLISION_HALO2_ADJUST_HIT_POINT_FLAG))
	{
		struct collision_bsp_halo2 const *surface_bsp = collision_halo2_hit_bsp(structure, result);
		long leaf_index;
		short cluster_index;

		object_halo2_location_for_point(&result->point, &leaf_index, &cluster_index);
		if ((result->end_leaf_index != NONE && leaf_index != result->end_leaf_index) ||
			(surface_bsp && result->leaf_index != NONE && object_halo2_bsp3d_find_leaf(surface_bsp, &result->point) != result->leaf_index))
		{
			result->point.x += result->plane.n.i * COLLISION_HALO2_HIT_POINT_NUDGE_DISTANCE;
			result->point.y += result->plane.n.j * COLLISION_HALO2_HIT_POINT_NUDGE_DISTANCE;
			result->point.z += result->plane.n.k * COLLISION_HALO2_HIT_POINT_NUDGE_DISTANCE;
			object_halo2_location_for_point(&result->point, &leaf_index, &cluster_index);
			result->end_leaf_index = leaf_index;
			if (leaf_index == NONE || (surface_bsp && object_halo2_bsp3d_find_leaf(surface_bsp, &result->point) == NONE))
			{
				real normal_displacement = result->plane.n.k * vector->k;
				real step;

				normal_displacement += result->plane.n.j * vector->j;
				normal_displacement += vector->i * result->plane.n.i;
				step = normal_displacement != 0.0f ? COLLISION_HALO2_HIT_POINT_NUDGE_DISTANCE / (real)fabs(normal_displacement) :
					COLLISION_HALO2_HIT_POINT_PARALLEL_STEP;
				do
				{
					real previous = result->t - step;

					result->t = previous > 0.0f ? previous : 0.0f;
					result->point.x = point->x + vector->i * result->t;
					result->point.y = point->y + vector->j * result->t;
					result->point.z = point->z + vector->k * result->t;
					object_halo2_location_for_point(&result->point, &leaf_index, &cluster_index);
					result->end_leaf_index = leaf_index;
				}
				while (!(result->t <= 0.0f) &&
					(leaf_index == NONE || (surface_bsp && object_halo2_bsp3d_find_leaf(surface_bsp, &result->point) == NONE)));
			}
		}
	}
	/* K collision_test_line: a level or instance hit's global material,
	from the level section's collision materials (the entry's +8); an
	object's came from its model */
	if (found && result->type != _collision_halo2_hit_object && result->bsp_material_index != NONE)
	{
		long material_count = *(long const *)(structure + STRUCTURE_HALO2_COLLISION_MATERIAL_COUNT_OFFSET);
		unsigned char const *materials =
			xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_HALO2_COLLISION_MATERIALS_OFFSET));

		if (materials && result->bsp_material_index >= 0 && result->bsp_material_index < material_count)
			result->material_type = *(short const *)(materials + result->bsp_material_index *
				STRUCTURE_HALO2_COLLISION_MATERIAL_SIZE + STRUCTURE_HALO2_COLLISION_MATERIAL_TYPE_OFFSET);
	}
	return found;
}

/* K bsp3d_get_plane (structure_cluster_portals.cpp @retail 0x14a300) of a
surface, for K item_get_support_plane (items.cpp): the structure's own
surface (instance NONE) or an instance's, turned, scaled and moved into the
world. FALSE without the surface */
boolean collision_halo2_surface_plane(
	long instance_index,
	long surface_index,
	real_plane3d *plane)
{
	unsigned char const *structure = cache_files_halo2_structure_bsp_data();
	struct collision_bsp_halo2 const *bsp = NULL;
	struct collision_bsp_surface_halo2 const *surfaces;
	struct collision_bsp_plane_halo2 const *planes;
	unsigned char const *instance = NULL;
	long plane_index;

	if (!structure)
		return FALSE;
	if (instance_index == NONE)
		bsp = xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_HALO2_COLLISION_BSP_OFFSET));
	else if (!(instance = collision_halo2_instance(structure, instance_index, &bsp)))
		return FALSE;
	if (!bsp || surface_index < 0 || surface_index >= bsp->surfaces.count)
		return FALSE;
	surfaces = collision_bsp_halo2_array(&bsp->surfaces);
	planes = collision_bsp_halo2_array(&bsp->planes);
	if (!surfaces || !planes)
		return FALSE;
	plane_index = surfaces[surface_index].plane_index;
	if ((plane_index & COLLISION_BSP_HALO2_PLANE_INDEX_MASK) >= bsp->planes.count)
		return FALSE;
	*plane = planes[plane_index & COLLISION_BSP_HALO2_PLANE_INDEX_MASK].plane;
	if (plane_index & COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG)
	{
		plane->n.i = 0.0f - plane->n.i;
		plane->n.j = 0.0f - plane->n.j;
		plane->n.k = 0.0f - plane->n.k;
		plane->d = 0.0f - plane->d;
	}
	if (instance)
	{
		real_matrix4x3 const *transform = (real_matrix4x3 const *)instance;
		real_vector3d normal;

		/* K matrix_transform_vector, then the translation along the normal
		added to the scaled distance */
		normal.i = transform->up.i * plane->n.k + transform->left.i * plane->n.j + transform->forward.i * plane->n.i;
		normal.j = transform->up.j * plane->n.k + transform->left.j * plane->n.j + transform->forward.j * plane->n.i;
		normal.k = transform->up.k * plane->n.k + transform->left.k * plane->n.j + transform->forward.k * plane->n.i;
		plane->n = normal;
		plane->d = transform->position.x * normal.i + transform->position.y * normal.j + transform->position.z * normal.k +
			transform->scale * plane->d;
	}
	return TRUE;
}

#endif
