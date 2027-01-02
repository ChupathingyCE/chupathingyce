/*
AI_PATH_HALO2.C

Halo 2's path search over the level's sectors (ai_halo2.h): the structure
BSP's pathfinding data (its sectors, edges, 2D trees and links), the sector
under a point and under an actor, the straight traces across sectors, the
search itself (the open nodes by estimated cost, outward from the start),
the route it gives (at most four steps, needless turns dropped), the
distance estimates firing positions are ranked by, and the bindings that
make path points move with a node of a placed object (doors, lifts).

Kirk's notice (K/src/ai/movement/README.md):
	The surface of a level is divided into sectors, patches that paths
	cross. A link leads from one sector to the next, over an edge or by a
	special move such as a jump or a climb.

What is ours until Kirk's pieces come (docs/halo2-engine.md "The AI"):
- the obstacle detours (K avoidance_build_path_steps, obstacle_list_*): a
  route is the smoothed steps, as Kirk gives an actor that ignores
  obstacles;
- the ballistic test for a jump between two bindings
  (projectile_solve_ballistic_arc): such a jump is not taken;
- the start of a climb or a vertical move takes Kirk's fallback for an
  actor without the animation (path_get_animation_start_location comes
  with the animations);
- breakable surfaces count as intact (their mask comes with them);
- a biped's ground: our bipeds keep no collision surface (their contacts
  are the physics layer's), so K biped_find_support_surface's probe runs
  whenever an actor's location is refreshed, not once per tick;
- object hits come from the objects' collision models
  (collision_objects_halo2.c), with their BSP keys.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/ai/movement/pathfinding_surfaces.cpp, path_sector_traces.cpp,
path_search_heap.cpp, path.cpp, path_obstacles_and_smoothing.cpp
(path_smooth_steps and the corners), path_transitions.cpp
(path_build_transition_endpoints), path_node_bindings.cpp,
ai_path_locations.cpp, actor_path_settings.cpp, actor_path_planning.cpp
(actor_initialize_path_source); K/src/characters/bipeds.cpp
(biped_get_ground_location, biped_find_support_surface,
biped_probe_ground); K/src/base/math/vector_dominant_axis.cpp,
vector_angle_and_perpendicular.cpp; each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "cache/cache_files_halo2.h"
#include "cseries/xbox_address.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "units/units_halo2.h"
#include "units/bipeds_halo2.h"
#include "devices/devices_halo2.h"
#include "objects/object_types_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K pathfinding_surfaces.cpp */
	AI_PATH_HALO2_EDGE_ITERATOR_MAXIMUM_STEPS = 2000,
	_ai_path_halo2_contact_structure = 1,
	_ai_path_halo2_contact_instance = 3,
	_ai_path_halo2_contact_object = 4,
	/* K path.h, path.cpp */
	AI_PATH_HALO2_HEAP_ROOT = 1,
	AI_PATH_HALO2_LAST_EXCLUSION_MASK = 32,
	AI_PATH_HALO2_HASH_TABLE_SIZE = 4096,
	AI_PATH_HALO2_HASH_BUCKET_MASK = 511,
	AI_PATH_HALO2_HASH_BUCKET_STRIDE = 8,
	AI_PATH_HALO2_HASH_TABLE_MASK = 4095,
	AI_PATH_HALO2_RECONSTRUCTED_MAXIMUM_STEPS = 40,
	AI_PATH_HALO2_MAXIMUM_COLLECTED_LINKS = 10,
	AI_PATH_HALO2_MAXIMUM_OUTGOING_LINKS = 64,
	AI_PATH_HALO2_QUANTIZED_COST_LIMIT = 32767,
	AI_PATH_HALO2_TRANSITION_STEPS = 2,
	/* K path_sector_traces.cpp */
	AI_PATH_HALO2_TRACE_CROSSING_LIMIT = 200,
	/* K path_obstacles_and_smoothing.cpp */
	AI_PATH_HALO2_MAXIMUM_BOUNDARY_VERTEX_STEPS = 50,
	/* K path_node_bindings.cpp */
	AI_PATH_HALO2_NODE_BINDING_COUNT = 100,
	/* K actor_path_settings.cpp */
	AI_PATH_HALO2_DEFAULT_LINK_MASK = 0xFF,
	AI_PATH_HALO2_EDGE_LINK_FLAG = 1,
	AI_PATH_HALO2_LINK_MASK_SHIFT = 1,
	AI_PATH_HALO2_DRIVER_JUMP_MASK = 1,
	/* K ai_globals_definition.h, character_tag_accessors.h */
	AI_PATH_HALO2_JUMP_HEIGHT_COUNT = 6,
	AI_PATH_HALO2_FIRST_UNRESTRICTED_JUMP_CLASS = 7,
	/* K actor_datum.h k_alert_fast_notice, actor_threat_assessment.h
	_threat_position_checked */
	AI_PATH_HALO2_ALERT_FAST_NOTICE = 3,
	AI_PATH_HALO2_THREAT_POSITION_CHECKED = 3,
	/* K path.h: the obstacle markers a character can use */
	AI_PATH_HALO2_CLIMB_MARKER_0_FLAG = 0x400,
	AI_PATH_HALO2_CLIMB_MARKER_1_FLAG = 0x800,
	AI_PATH_HALO2_CLIMB_MARKER_2_FLAG = 0x1000,
	AI_PATH_HALO2_SKIP_JUMP_FEASIBILITY_FLAG = 1,
	/* K path.cpp: the climb types a climb link allows */
	AI_PATH_HALO2_CLIMB_LINK_0_FLAG = 1,
	AI_PATH_HALO2_CLIMB_LINK_1_FLAG = 2,
	AI_PATH_HALO2_CLIMB_LINK_2_FLAG = 4,
	/* K's object offsets (s_pathfinding_object) */
	AI_PATH_HALO2_SCENERY_OWNER_OFFSET = 0x130,
	AI_PATH_HALO2_MACHINE_OWNER_OFFSET = 0x1D4,
	/* K k_bsp_key_node_mask */
	AI_PATH_HALO2_BSP_KEY_NODE_MASK = 0xFF,
};

/* K path.cpp */
#define AI_PATH_HALO2_SECTOR_WALL_MASK (PATHFINDING_SECTOR_HALO2_UP_POSITIVE_Y_FLAG | \
	PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_Y_FLAG | PATHFINDING_SECTOR_HALO2_UP_POSITIVE_X_FLAG | \
	PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_X_FLAG)
#define AI_PATH_HALO2_MINIMUM_START_HEIGHT -1000.0f
#define AI_PATH_HALO2_DIRECTION_LOOKAHEAD_DISTANCE 0.8f
#define AI_PATH_HALO2_EDGE_CLEARANCE_RADIUS_SCALE 1.2f
#define AI_PATH_HALO2_MAXIMUM_STEP_DISTANCE_SQUARED 1600.0f
#define AI_PATH_HALO2_COST_QUANTIZATION_SCALE 10.0f
#define AI_PATH_HALO2_ENTRY_PROXIMITY_SQUARED 0.09f
#define AI_PATH_HALO2_MINIMUM_CLEARANCE_RADIUS 0.2f
#define AI_PATH_HALO2_SEARCH_CUTOFF_MINIMUM_DISTANCE 5.0f
#define AI_PATH_HALO2_SEARCH_CUTOFF_SCALE 10.0f
#define AI_PATH_HALO2_LINK_PROJECTION_MINIMUM_LENGTH_SQUARED 16.0f
/* K path_sector_traces.cpp */
#define AI_PATH_HALO2_TRACE_INITIAL_DISTANCE -0.1f
#define AI_PATH_HALO2_TRACE_BACKWARD_STEP_LIMIT -0.1f
#define AI_PATH_HALO2_TRACE_MINIMUM_DIRECTION_LENGTH 1e-5f
#define AI_PATH_HALO2_TRACE_DISTANCE_EPSILON 0.0001f
#define AI_PATH_HALO2_TRACE_TARGET_OVERSHOOT_TOLERANCE 0.01f
#define AI_PATH_HALO2_GROUND_PROBE_START_HEIGHT 0.5f
#define AI_PATH_HALO2_GROUND_PROBE_DISPLACEMENT -4.0f
/* K k_real_math_minimum_length */
#define AI_PATH_HALO2_MINIMUM_LENGTH 0.0001f
/* K path_obstacles_and_smoothing.cpp */
#define AI_PATH_HALO2_MAXIMUM_SMOOTH_DISTANCE_SQUARED 400.0f
/* K k_cover_trace_distance (firing_position_scoring.cpp), K
k_pathfinding_edge_cover_flag (bit 3 of the edge flags' high byte), K
k_edge_corner_start_flag, k_edge_corner_end_flag and
k_cover_corner_distance_limit (firing_position_geometry.cpp), K
e_cover_side's right (the start) and left (the end) */
#define AI_PATH_HALO2_COVER_TRACE_DISTANCE 0.35f
#define AI_PATH_HALO2_EDGE_COVER_FLAG 0x8
#define AI_PATH_HALO2_EDGE_CORNER_START_FLAG 0x10
#define AI_PATH_HALO2_EDGE_CORNER_END_FLAG 0x20
#define AI_PATH_HALO2_COVER_CORNER_DISTANCE_LIMIT 0.4f
#define AI_PATH_HALO2_COVER_SIDE_NONE 0
#define AI_PATH_HALO2_COVER_SIDE_START 1
#define AI_PATH_HALO2_COVER_SIDE_END 2
#define AI_PATH_HALO2_CORNER_CROSS_TOLERANCE 0.0001f
#define AI_PATH_HALO2_CORNER_SIDE_TOLERANCE 0.001f
#define AI_PATH_HALO2_CORNER_CLEARANCE 0.05f
#define AI_PATH_HALO2_CORNER_MAXIMUM_DISTANCE_FACTOR_SQUARED 4.0f
#define AI_PATH_HALO2_RADIANS_PER_TURN 6.2831855f
/* K path_transitions.cpp */
#define AI_PATH_HALO2_VERTICAL_FALLBACK_TRACE_DISTANCE 0.2f
/* K actor_path_planning.cpp */
#define AI_PATH_HALO2_NORMAL_LINK_PENALTY 5.0f
#define AI_PATH_HALO2_THREATENED_LINK_PENALTY 1.0f
/* K bipeds.cpp */
#define AI_PATH_HALO2_SUPPORT_PROBE_LIFT 0.05f
#define AI_PATH_HALO2_SUPPORT_PROBE_LENGTH 2.0f
#define AI_PATH_HALO2_GROUND_PROBE_BACKSTEP 0.4f

/* K k_collision_pathfinding_mask */
#define AI_PATH_HALO2_COLLISION_PATHFINDING_MASK (COLLISION_HALO2_LEVEL_GEOMETRY_MASK | \
	COLLISION_HALO2_WITH_OBJECTS_FLAG | COLLISION_HALO2_REQUIRE_PATHFINDING_FLAG)

/* ---------- structures */

/* the level's pathfinding blocks, read where they lie (K's
s_pathfinding_data as pointers) */
struct ai_path_halo2_data
{
	struct pathfinding_sector_halo2 const *sectors;
	long sector_count;
	struct pathfinding_edge_halo2 const *edges;
	long edge_count;
	long const *surface_roots;
	long surface_root_count;
	struct pathfinding_tree2d_node_halo2 const *tree_nodes;
	long tree_node_count;
	real_point3d const *vertices;
	long vertex_count;
	struct pathfinding_sector_owner_halo2 const *owners;
	long owner_count;
	struct pathfinding_link_halo2 const *links;
	long link_count;
	short const *instance_owners;
	long instance_count; /* instances: two shorts each */
};

/* K s_edge_iterator */
struct ai_path_halo2_edge_iterator
{
	unsigned short edge_index;
	unsigned short first_edge_index;
	unsigned short next_edge_index;
	long sector_index;
	long vertex;
	long link_index;
	long next_link_index;
	boolean on_second_side;
	struct ai_path_halo2_data const *pathfinding;
	short count;
};

/* K s_path_trace_result */
struct ai_path_halo2_trace
{
	boolean blocked;
	real_point3d point;
	long sector_index;
	long edge_index;
	real distance;
	boolean has_jump_transition;
	real jump_transition_distance;
};

/* K s_avoidance_trace */
struct ai_path_halo2_avoidance_trace
{
	real distance;
	long sector;
	long edge;
	short obstacle;
	short group;
};

/* K s_path_search_node (the search's own, not the game state's) */
struct ai_path_halo2_node
{
	short child;
	short parent;
	long previous_sector_index;
	long sector_index;
	boolean blocks_same_kind;
	boolean is_wall_sector;
	boolean uses_entry_position;
	struct ai_path_halo2_link_target target;
	struct path_node_position_halo2 entry_point;
	real entry_distance;
	real repeller_distance;
	real path_distance;
	real cost;
	real estimated_cost;
	short quantized_cost;
	short depth;
	short heap_index;
};

/* K s_path_heap_entry */
struct ai_path_halo2_heap_entry
{
	short node;
	short cost;
};

/* K s_path_search_state, in our layout (a scratch buffer, not game
state) */
struct ai_path_halo2_search
{
	struct ai_path_halo2_source source;
	boolean destination_valid;
	struct path_node_position_halo2 destination;
	long destination_sector_index;
	real destination_radius;
	struct ai_path_halo2_link_exclusions link_exclusions;
	struct ai_path_halo2_data const *pathfinding;
	/* K s_path_closest_view */
	short closest_node_index;
	real closest_distance;
	real closest_estimated_cost;
	struct path_node_position_halo2 closest_point;
	boolean forces_obstacle_avoidance;
	short node_count;
	struct ai_path_halo2_node nodes[AI_PATH_HALO2_SEARCH_MAXIMUM_NODES];
	short heap_count;
	struct ai_path_halo2_heap_entry heap[AI_PATH_HALO2_SEARCH_MAXIMUM_NODES + 1];
	short hash_table[AI_PATH_HALO2_HASH_TABLE_SIZE];
	struct ai_path_halo2_settings settings;
};

/* K s_path_link_view */
struct ai_path_halo2_link_view
{
	long sector_index;
	short sector_flags;
	struct ai_path_halo2_link_target target;
	struct path_node_position_halo2 point;
	real_vector3d vector;
	boolean requires_clearance;
	boolean is_stored_link;
	boolean uses_entry_position;
};

/* K s_path_node_binding */
struct ai_path_halo2_node_binding
{
	long object_index;
	short unknown04;
	short node_index;
	unsigned char unknown08[2];
	unsigned char vertical_axis;
	unsigned char projection_side;
	unsigned char unknown0c[4];
};
HALO2_CHECK_SIZE(struct ai_path_halo2_node_binding, 0x10);

/* ---------- globals */

static struct ai_path_halo2_data ai_path_halo2_current;
/* K ai_scratch_buffer_get: two searches can be live at once (a target's
and the actor's) */
static struct ai_path_halo2_search ai_path_halo2_scratch[2];
static boolean ai_path_halo2_scratch_used[2];

/* K g_projection_axis_order_table and g_projection_inverse_axis_table */
static short const ai_path_halo2_axis_order[6][3] =
{
	{ 2, 1, 0 }, { 1, 2, 0 }, { 0, 2, 1 }, { 2, 0, 1 }, { 1, 0, 2 }, { 0, 1, 2 },
};
static short const ai_path_halo2_inverse_axis_order[6][3] =
{
	{ 2, 1, 0 }, { 2, 0, 1 }, { 0, 2, 1 }, { 1, 2, 0 }, { 1, 0, 2 }, { 0, 1, 2 },
};

/* ---------- private code: math */

static real ai_path_halo2_dot3(real_vector3d const *a, real_vector3d const *b)
{
	return a->i * b->i + a->j * b->j + a->k * b->k;
}

static void ai_path_halo2_vector_between(real_point3d const *a, real_point3d const *b, real_vector3d *out)
{
	out->i = b->x - a->x;
	out->j = b->y - a->y;
	out->k = b->z - a->z;
}

/* K vector3f_normalize_get_length: 0 and unchanged under 0.0001 */
static real ai_path_halo2_normalize3(real_vector3d *vector)
{
	real length = (real)sqrt(ai_path_halo2_dot3(vector, vector));

	if (fabs(length) < AI_PATH_HALO2_MINIMUM_LENGTH)
		return 0.0f;
	vector->i /= length;
	vector->j /= length;
	vector->k /= length;
	return length;
}

static real ai_path_halo2_normalize2(real_point2d *vector)
{
	real length = (real)sqrt(vector->x * vector->x + vector->y * vector->y);

	if (fabs(length) < AI_PATH_HALO2_MINIMUM_LENGTH)
		return 0.0f;
	vector->x *= 1.0f / length;
	vector->y *= 1.0f / length;
	return length;
}

static void ai_path_halo2_between2(real_point2d const *a, real_point2d const *b, real_point2d *out)
{
	out->x = b->x - a->x;
	out->y = b->y - a->y;
}

static real ai_path_halo2_dot2(real_point2d const *a, real_point2d const *b)
{
	return a->x * b->x + a->y * b->y;
}

static real ai_path_halo2_cross2(real_point2d const *a, real_point2d const *b)
{
	return a->x * b->y - a->y * b->x;
}

static real ai_path_halo2_coordinate(real const *point, short axis)
{
	return point[axis];
}

/* K vector3f_get_dominant_axis (@retail 0x120850): of equal ones the last */
static short ai_path_halo2_dominant_axis(real_vector3d const *vector)
{
	real i = (real)fabs(vector->i), j = (real)fabs(vector->j), k = (real)fabs(vector->k);

	if (k >= j && k >= i)
		return 2;
	if (j >= i)
		return 1;
	return 0;
}

/* K vector2f_signed_angle_between */
static real ai_path_halo2_signed_angle(real_point2d const *from, real_point2d const *to)
{
	real dot = from->x * to->x + from->y * to->y;
	real cosine = dot < -1.0f ? -1.0f : dot > 1.0f ? 1.0f : dot;
	real angle = (real)acos(cosine);

	if (from->x * to->y - from->y * to->x < 0.0f)
		angle = 0.0f - angle;
	return angle;
}

/* ---------- private code: the pathfinding data */

static struct ai_path_halo2_data const *ai_path_halo2_get_current(void)
{
	unsigned char *structure = (unsigned char *)cache_files_halo2_structure_bsp_data();
	struct pathfinding_data_halo2 const *block;
	struct ai_path_halo2_data *data = &ai_path_halo2_current;

	memset(data, 0, sizeof(*data));
	if (!structure)
		return NULL;
	block = tag_block_halo2_element((struct tag_block_halo2 const *)(structure + STRUCTURE_BSP_HALO2_PATHFINDING_OFFSET), 0,
		sizeof(struct pathfinding_data_halo2));
	if (!block)
		return NULL;
#define AI_PATH_HALO2_TABLE(field, count_field, type) \
	data->count_field = block->field.count > 0 && tag_block_halo2_element(&block->field, 0, sizeof(type)) ? block->field.count : 0; \
	data->field = data->count_field ? (type const *)tag_block_halo2_element(&block->field, 0, sizeof(type)) : NULL
	AI_PATH_HALO2_TABLE(sectors, sector_count, struct pathfinding_sector_halo2);
	AI_PATH_HALO2_TABLE(edges, edge_count, struct pathfinding_edge_halo2);
	AI_PATH_HALO2_TABLE(surface_roots, surface_root_count, long);
	AI_PATH_HALO2_TABLE(tree_nodes, tree_node_count, struct pathfinding_tree2d_node_halo2);
	AI_PATH_HALO2_TABLE(vertices, vertex_count, real_point3d);
	AI_PATH_HALO2_TABLE(owners, owner_count, struct pathfinding_sector_owner_halo2);
	AI_PATH_HALO2_TABLE(links, link_count, struct pathfinding_link_halo2);
#undef AI_PATH_HALO2_TABLE
	/* short pairs, one per instance */
	data->instance_count = block->instance_owners.count > 0 &&
		tag_block_halo2_element(&block->instance_owners, 0, 2 * sizeof(short)) ? block->instance_owners.count : 0;
	data->instance_owners = data->instance_count ?
		(short const *)tag_block_halo2_element(&block->instance_owners, 0, 2 * sizeof(short)) : NULL;
	if (data->sector_count <= 0 || !data->edges || !data->vertices)
		return NULL;
	return data;
}

/* ---------- private code: sectors (pathfinding_surfaces.cpp) */

/* K pathfinding_find_sector_leaf (@retail 0x1fa590) */
static long ai_path_halo2_find_sector_leaf(long index, real_point2d const *point, struct ai_path_halo2_data const *pathfinding)
{
	while (index != NONE)
	{
		struct pathfinding_tree2d_node_halo2 const *node;

		if (!((unsigned long)index & PATHFINDING_TREE2D_HALO2_NODE_FLAG))
			return index;
		index = (long)((unsigned long)index & PATHFINDING_TREE2D_HALO2_INDEX_MASK);
		if (index < 0 || index >= pathfinding->tree_node_count)
			break;
		node = &pathfinding->tree_nodes[index];
		if (node->i * point->x + node->j * point->y - node->d > 0.0f)
			index = node->front;
		else
			index = node->back;
	}
	return NONE;
}

/* K pathfinding_get_sector_up (@retail 0x1fa600) */
static void ai_path_halo2_sector_up(real_vector3d *up, long flags)
{
	if (flags & PATHFINDING_SECTOR_HALO2_UP_POSITIVE_Z_FLAG)
		up->i = 0.0f, up->j = 0.0f, up->k = 1.0f;
	else if (flags & PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_Z_FLAG)
		up->i = 0.0f, up->j = 0.0f, up->k = -1.0f;
	else if (flags & PATHFINDING_SECTOR_HALO2_UP_POSITIVE_Y_FLAG)
		up->i = 0.0f, up->j = 1.0f, up->k = 0.0f;
	else if (flags & PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_Y_FLAG)
		up->i = 0.0f, up->j = -1.0f, up->k = 0.0f;
	else if (flags & PATHFINDING_SECTOR_HALO2_UP_POSITIVE_X_FLAG)
		up->i = 1.0f, up->j = 0.0f, up->k = 0.0f;
	else if (flags & PATHFINDING_SECTOR_HALO2_UP_NEGATIVE_X_FLAG)
		up->i = -1.0f, up->j = 0.0f, up->k = 0.0f;
}

/* K pathfinding_sector_has_broken_surface (@retail 0x1fa6b0). (Ours: every
breakable surface is intact until the breakable surfaces' mask comes) */
static boolean ai_path_halo2_sector_has_broken_surface(struct ai_path_halo2_data const *pathfinding,
	struct pathfinding_sector_halo2 const *sector)
{
	(void)pathfinding;
	(void)sector;
	return FALSE;
}

/* K pathfinding_edge_iterator_next (@retail 0x1fa720) */
static struct pathfinding_edge_halo2 const *ai_path_halo2_edge_iterator_next(struct ai_path_halo2_edge_iterator *iterator)
{
	struct pathfinding_edge_halo2 const *edge = NULL;

	while (iterator->next_link_index != NONE)
	{
		struct pathfinding_link_halo2 const *link;

		iterator->link_index = iterator->next_link_index;
		iterator->edge_index = (unsigned short)NONE;
		link = &iterator->pathfinding->links[iterator->link_index];
		iterator->next_link_index = link->next;
		if (link->type == _pathfinding_halo2_link_edge)
		{
			iterator->edge_index = (unsigned short)link->u.edge.index;
			edge = &iterator->pathfinding->edges[iterator->edge_index];
			iterator->on_second_side = edge->sector_indices[1] == iterator->sector_index;
			goto found;
		}
	}
	if (iterator->next_edge_index != (unsigned short)NONE)
	{
		iterator->edge_index = iterator->next_edge_index;
		iterator->link_index = NONE;
		edge = &iterator->pathfinding->edges[iterator->edge_index];
		iterator->on_second_side = edge->sector_indices[1] == iterator->sector_index;
		iterator->next_edge_index = edge->next_edges[iterator->on_second_side];
		if (iterator->next_edge_index == iterator->first_edge_index)
			iterator->next_edge_index = (unsigned short)NONE;
found:
		iterator->vertex = iterator->on_second_side ? edge->vertices[0] : edge->vertices[1];
	}
	if (++iterator->count > AI_PATH_HALO2_EDGE_ITERATOR_MAXIMUM_STEPS)
		edge = NULL;
	return edge;
}

/* K edge_iterator_new (path_sector_traces.cpp) */
static void ai_path_halo2_edge_iterator_new(struct ai_path_halo2_edge_iterator *iterator,
	struct ai_path_halo2_data const *pathfinding, long sector_index, boolean include_links)
{
	struct pathfinding_sector_halo2 const *sector = &pathfinding->sectors[sector_index];

	iterator->next_edge_index = (unsigned short)sector->first_edge;
	iterator->first_edge_index = (unsigned short)sector->first_edge;
	iterator->sector_index = sector_index;
	iterator->edge_index = (unsigned short)NONE;
	iterator->vertex = iterator->link_index = NONE;
	iterator->pathfinding = pathfinding;
	iterator->next_link_index = include_links && pathfinding->link_count > 0 ? sector->first_link_index : NONE;
	iterator->count = 0;
	iterator->on_second_side = FALSE;
}

/* K path_get_object_owner_index (pathfinding_object_owners.cpp @retail
0x296230): the owner index scenery and machines keep (K's object view) */
static short ai_path_halo2_object_owner_index(long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	unsigned char const *object = (unsigned char const *)object_halo2_get(object_index);
	short result = NONE;

	if (!header || !object)
		return NONE;
	if (header->type == _object_halo2_scenery)
		memcpy(&result, object + AI_PATH_HALO2_SCENERY_OWNER_OFFSET, sizeof(result));
	else if (header->type == _object_halo2_machine)
		memcpy(&result, object + AI_PATH_HALO2_MACHINE_OWNER_OFFSET, sizeof(result));
	return result;
}

/* the level's plane of a collision surface (K bsp3d_get_plane: the high bit
reverses it) */
static boolean ai_path_halo2_surface_plane(long surface_index, real_plane3d *plane)
{
	struct collision_bsp_halo2 const *bsp = objects_halo2_structure_collision_bsp();
	struct collision_bsp_surface_halo2 const *surface;
	struct collision_bsp_plane_halo2 const *planes;
	unsigned short plane_index;

	if (!bsp || surface_index < 0 || surface_index >= bsp->surfaces.count)
		return FALSE;
	surface = TAG_BLOCK_HALO2_GET(&bsp->surfaces, surface_index, struct collision_bsp_surface_halo2);
	if (!surface)
		return FALSE;
	plane_index = surface->plane_index;
	planes = TAG_BLOCK_HALO2_GET(&bsp->planes, plane_index & COLLISION_BSP_HALO2_PLANE_INDEX_MASK,
		struct collision_bsp_plane_halo2);
	if (!planes)
		return FALSE;
	*plane = planes->plane;
	if (plane_index & COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG)
	{
		plane->n.i = -plane->n.i;
		plane->n.j = -plane->n.j;
		plane->n.k = -plane->n.k;
		plane->d = -plane->d;
	}
	return TRUE;
}

/* K pathfinding_find_contact_sector (@retail 0x1fa3a0) */
static long ai_path_halo2_find_contact_sector(long instance_index, long surface_index, long object_index, long bsp_key,
	real_point3d const *point)
{
	struct ai_path_halo2_data const *pathfinding = ai_path_halo2_get_current();
	long type = object_index != NONE ? _ai_path_halo2_contact_object :
		(instance_index != NONE ? _ai_path_halo2_contact_instance : _ai_path_halo2_contact_structure);
	long result = NONE;

	if (!pathfinding)
		return NONE;
	switch (type)
	{
	case _ai_path_halo2_contact_object:
	{
		short owner_index = ai_path_halo2_object_owner_index(object_index);

		if (owner_index >= 0 && owner_index < pathfinding->owner_count)
		{
			struct pathfinding_sector_owner_halo2 const *owner = &pathfinding->owners[owner_index];
			long i;

			for (i = 0; i < owner->ranges.count; i++)
			{
				struct pathfinding_sector_range_halo2 const *range =
					TAG_BLOCK_HALO2_GET(&owner->ranges, i, struct pathfinding_sector_range_halo2);

				if (range && range->bsp_key == bsp_key)
				{
					result = range->first_sector;
					if (result == NONE || surface_index < 0 || surface_index > range->last_sector - result)
						result = NONE;
					else
					{
						result += surface_index;
						if (result < 0 || result >= pathfinding->sector_count)
							result = NONE;
					}
					break;
				}
			}
		}
		break;
	}
	case _ai_path_halo2_contact_instance:
		if (instance_index >= 0 && instance_index < pathfinding->instance_count)
		{
			short owner_index = pathfinding->instance_owners[instance_index * 2];

			if (owner_index >= 0 && owner_index < pathfinding->owner_count)
			{
				struct pathfinding_sector_owner_halo2 const *owner = &pathfinding->owners[owner_index];
				long first_sector = owner->first_sector;

				if (first_sector == NONE || surface_index < 0 || surface_index > owner->last_sector - first_sector)
					result = NONE;
				else
				{
					result = first_sector + surface_index;
					if (result < 0 || result >= pathfinding->sector_count)
						result = NONE;
				}
			}
		}
		break;
	case _ai_path_halo2_contact_structure:
		if (surface_index != NONE && surface_index >= 0 && surface_index < pathfinding->surface_root_count)
		{
			real_plane3d plane;

			if (ai_path_halo2_surface_plane(surface_index, &plane))
			{
				short axis = ai_path_halo2_dominant_axis(&plane.n);
				short side = ai_path_halo2_coordinate(&plane.n.i, axis) > 0.0f;
				short const *order = ai_path_halo2_axis_order[axis * 2 + side];
				real_point2d projected;

				/* K point3f_project_along_axis */
				projected.x = ai_path_halo2_coordinate(&point->x, order[0]);
				projected.y = ai_path_halo2_coordinate(&point->x, order[1]);
				result = ai_path_halo2_find_sector_leaf(pathfinding->surface_roots[surface_index], &projected, pathfinding);
			}
		}
		break;
	}
	return result;
}

/* ---------- private code: the bindings (path_node_bindings.cpp) */

static struct ai_path_halo2_node_binding *ai_path_halo2_bindings(void)
{
	return (struct ai_path_halo2_node_binding *)main_halo2_storage.ai_path_bindings;
}

/* K path_node_binding_at (the port's bounds check) */
static struct ai_path_halo2_node_binding const *ai_path_halo2_binding_at(short index)
{
	static struct ai_path_halo2_node_binding unbound = { NONE };
	struct ai_path_halo2_node_binding *bindings = ai_path_halo2_bindings();

	return bindings && index >= 0 && index < AI_PATH_HALO2_NODE_BINDING_COUNT ? &bindings[index] : &unbound;
}

/* the binding's node matrix, or NULL (K's object->node_matrices lookup) */
static real_matrix4x3 const *ai_path_halo2_binding_matrix(struct ai_path_halo2_node_binding const *binding)
{
	real_matrix4x3 const *matrices;
	long count = 0;

	if (binding->object_index == NONE || !object_halo2_get(binding->object_index))
		return NULL;
	matrices = object_halo2_node_matrices_get(binding->object_index, &count);
	if (!matrices || binding->node_index < 0 || binding->node_index >= count)
		return NULL;
	return &matrices[binding->node_index];
}

/* K path_permute_node_axes (@retail 0x210d10), path_restore_node_axes
(@retail 0x210d60) */
static void ai_path_halo2_permute_axes(short vertical_axis, unsigned char side, real const *in, real_point3d *out,
	boolean inverse)
{
	short const *order = inverse ? ai_path_halo2_inverse_axis_order[vertical_axis * 2 + side] :
		ai_path_halo2_axis_order[vertical_axis * 2 + side];
	real x = in[order[0]], y = in[order[1]], z = in[order[2]];

	out->x = x;
	out->y = y;
	out->z = z;
}

/* K transform4x3f_apply_point / matrix4x3_turn_and_scale_vector, and the
two unapplies */
static void ai_path_halo2_apply(real_matrix4x3 const *matrix, real_point3d const *in, boolean point, real_point3d *out)
{
	real x = in->x * matrix->scale, y = in->y * matrix->scale, z = in->z * matrix->scale;
	real_point3d result;

	result.x = matrix->forward.i * x + matrix->left.i * y + matrix->up.i * z;
	result.y = matrix->forward.j * x + matrix->left.j * y + matrix->up.j * z;
	result.z = matrix->forward.k * x + matrix->left.k * y + matrix->up.k * z;
	if (point)
	{
		result.x += matrix->position.x;
		result.y += matrix->position.y;
		result.z += matrix->position.z;
	}
	*out = result;
}

static void ai_path_halo2_unapply(real_matrix4x3 const *matrix, real_point3d const *in, boolean point, real_point3d *out)
{
	real_vector3d offset;
	real inverse = matrix->scale != 0.0f ? 1.0f / matrix->scale : 0.0f;

	offset.i = in->x - (point ? matrix->position.x : 0.0f);
	offset.j = in->y - (point ? matrix->position.y : 0.0f);
	offset.k = in->z - (point ? matrix->position.z : 0.0f);
	out->x = ai_path_halo2_dot3(&offset, &matrix->forward) * inverse;
	out->y = ai_path_halo2_dot3(&offset, &matrix->left) * inverse;
	out->z = ai_path_halo2_dot3(&offset, &matrix->up) * inverse;
}

/* K path_node_point_to_world (@retail 0x2104b0) and path_node_vector_to_world
(@retail 0x2105b0) */
static boolean ai_path_halo2_node_to_world(short binding_index, real_point3d const *in, boolean point, real_point3d *out)
{
	struct ai_path_halo2_node_binding const *binding;
	real_matrix4x3 const *matrix;
	real_point3d local;

	if (binding_index == NONE)
	{
		*out = *in;
		return TRUE;
	}
	binding = ai_path_halo2_binding_at(binding_index);
	matrix = ai_path_halo2_binding_matrix(binding);
	if (!matrix)
	{
		*out = *in;
		return FALSE;
	}
	ai_path_halo2_permute_axes((signed char)binding->vertical_axis, binding->projection_side, &in->x, &local, TRUE);
	ai_path_halo2_apply(matrix, &local, point, out);
	return TRUE;
}

/* K path_node_point_from_world (@retail 0x210690) and
path_node_vector_from_world (@retail 0x210770) */
static boolean ai_path_halo2_node_from_world(short binding_index, real_point3d const *in, boolean point, real_point3d *out)
{
	struct ai_path_halo2_node_binding const *binding;
	real_matrix4x3 const *matrix;
	real_point3d local;

	if (binding_index == NONE)
	{
		*out = *in;
		return TRUE;
	}
	binding = ai_path_halo2_binding_at(binding_index);
	matrix = ai_path_halo2_binding_matrix(binding);
	if (!matrix)
	{
		*out = *in;
		return FALSE;
	}
	ai_path_halo2_unapply(matrix, in, point, &local);
	ai_path_halo2_permute_axes((signed char)binding->vertical_axis, binding->projection_side, &local.x, out, FALSE);
	return TRUE;
}

/* K path_point_distance (@retail 0x210970) */
static real ai_path_halo2_point_distance(struct path_node_position_halo2 const *first, struct path_node_position_halo2 const *second)
{
	real_point3d a = first->point, b = second->point;
	real_vector3d delta;

	if (first->binding_index != second->binding_index)
	{
		ai_path_halo2_world_position(first, &a);
		ai_path_halo2_world_position(second, &b);
	}
	ai_path_halo2_vector_between(&a, &b, &delta);
	return (real)sqrt(ai_path_halo2_dot3(&delta, &delta));
}

/* K path_point_vector_between (@retail 0x210be0) */
static void ai_path_halo2_point_vector_between(struct path_node_position_halo2 const *first,
	struct path_node_position_halo2 const *second, real_vector3d *out)
{
	if (first->binding_index == second->binding_index)
	{
		ai_path_halo2_vector_between(&first->point, &second->point, out);
		if (first->binding_index != NONE)
		{
			real_point3d vector = { out->i, out->j, out->k };

			ai_path_halo2_node_to_world(first->binding_index, &vector, FALSE, &vector);
			out->i = vector.x;
			out->j = vector.y;
			out->k = vector.z;
		}
	}
	else
	{
		real_point3d a, b;

		ai_path_halo2_world_position(first, &a);
		ai_path_halo2_world_position(second, &b);
		ai_path_halo2_vector_between(&a, &b, out);
	}
}

/* K path_get_object_node_binding_index (@retail 0x210310). (K's collision
model lookup checks only that the object has one) */
static short ai_path_halo2_object_node_binding_index(long object_index, long bsp_key)
{
	struct ai_path_halo2_data const *pathfinding = ai_path_halo2_get_current();
	short owner_index;

	if (!pathfinding || bsp_key == NONE)
		return NONE;
	owner_index = ai_path_halo2_object_owner_index(object_index);
	if (owner_index >= 0 && owner_index < pathfinding->owner_count)
	{
		struct pathfinding_sector_owner_halo2 const *owner = &pathfinding->owners[owner_index];
		short node_index = (short)(bsp_key & AI_PATH_HALO2_BSP_KEY_NODE_MASK);

		if ((owner->flags & 1) && node_index >= 0 && node_index < owner->nodes.count)
		{
			struct pathfinding_object_node_halo2 const *node =
				TAG_BLOCK_HALO2_GET(&owner->nodes, node_index, struct pathfinding_object_node_halo2);

			return node ? node->binding_index : NONE;
		}
	}
	return NONE;
}

/* K path_bind_object_nodes (@retail 0x2101d0) */
static void ai_path_halo2_bind_object_nodes(struct ai_path_halo2_data const *pathfinding, long object_index)
{
	struct ai_path_halo2_node_binding *bindings = ai_path_halo2_bindings();
	short owner_index = ai_path_halo2_object_owner_index(object_index);
	struct pathfinding_sector_owner_halo2 const *owner;
	long i;

	if (!bindings || owner_index < 0 || owner_index >= pathfinding->owner_count)
		return;
	owner = &pathfinding->owners[owner_index];
	if (!(owner->flags & 1))
		return;
	for (i = 0; i < owner->nodes.count; i++)
	{
		struct pathfinding_object_node_halo2 const *node =
			TAG_BLOCK_HALO2_GET(&owner->nodes, i, struct pathfinding_object_node_halo2);

		/* (the port's check: the level's number must have a place) */
		if (!node || node->binding_index < 0 || node->binding_index >= AI_PATH_HALO2_NODE_BINDING_COUNT)
			continue;
		bindings[node->binding_index].node_index = (short)i;
		bindings[node->binding_index].object_index = object_index;
		bindings[node->binding_index].vertical_axis = node->vertical_axis;
		bindings[node->binding_index].projection_side = node->projection_side;
	}
}

/* ---------- private code: the ground (ai_path_locations.cpp,
path_sector_traces.cpp, bipeds.cpp) */

/* K path_probe_ground_along_axis (@retail 0x26d100) */
static long ai_path_halo2_probe_ground_along_axis(real_vector3d const *up, real_point3d const *point,
	struct path_node_position_halo2 *ground_point_out)
{
	struct collision_halo2_result hit;
	real_point3d start;
	real_vector3d direction;
	long sector_index = NONE;

	start.x = up->i * AI_PATH_HALO2_GROUND_PROBE_START_HEIGHT + point->x;
	start.y = up->j * AI_PATH_HALO2_GROUND_PROBE_START_HEIGHT + point->y;
	start.z = up->k * AI_PATH_HALO2_GROUND_PROBE_START_HEIGHT + point->z;
	direction.i = up->i * AI_PATH_HALO2_GROUND_PROBE_DISPLACEMENT;
	direction.j = up->j * AI_PATH_HALO2_GROUND_PROBE_DISPLACEMENT;
	direction.k = up->k * AI_PATH_HALO2_GROUND_PROBE_DISPLACEMENT;
	memset(&hit, 0, sizeof(hit));
	hit.material_type = NONE;
	if (collision_halo2_trace_line(AI_PATH_HALO2_COLLISION_PATHFINDING_MASK, &start, &direction, NONE, &hit))
	{
		/* the whole BSP key picks the part of an object's model hit */
		sector_index = ai_path_halo2_find_contact_sector(hit.type == _collision_halo2_hit_instance ? hit.geometry_instance_index : NONE,
			hit.surface_index, hit.struck_object_index, (long)hit.bsp_key, &start);
		if (ground_point_out)
		{
			if (hit.struck_object_index == NONE)
			{
				ground_point_out->point = hit.point;
				ground_point_out->binding_index = NONE;
			}
			else
			{
				short binding_index = ai_path_halo2_object_node_binding_index(hit.struck_object_index, (long)hit.bsp_key);

				if (binding_index != NONE && ai_path_halo2_node_from_world(binding_index, &hit.point, TRUE, &ground_point_out->point))
					ground_point_out->binding_index = binding_index;
				else
				{
					ground_point_out->point = hit.point;
					ground_point_out->binding_index = NONE;
				}
			}
		}
	}
	else if (ground_point_out)
	{
		ground_point_out->point = *point;
		ground_point_out->binding_index = NONE;
	}
	return sector_index;
}

/* K biped_get_ground_location (bipeds.cpp @retail 0xdfdb0), through K
biped_find_support_surface (@retail 0xdfba0) and biped_probe_ground
(@retail 0xdf880) straight down from the last ground position. (Ours: the
probe each time and its contact kept here, not in the biped, see the notes
at the top; a flying biped comes with flight) */
static long ai_path_halo2_biped_ground_location(long biped_index, real_point3d *point)
{
	struct biped_halo2 *biped = biped_halo2_get(biped_index);
	struct collision_halo2_result hit;
	real_point3d start;
	real_vector3d vector;

	if (!biped)
		return NONE;
	*point = biped->last_ground_position;
	start = biped->last_ground_position;
	/* the support probe's lift, and biped_probe_ground's start just behind
	the point along the probe */
	start.z += AI_PATH_HALO2_SUPPORT_PROBE_LIFT + AI_PATH_HALO2_GROUND_PROBE_BACKSTEP;
	vector.i = 0.0f;
	vector.j = 0.0f;
	vector.k = -AI_PATH_HALO2_SUPPORT_PROBE_LENGTH;
	memset(&hit, 0, sizeof(hit));
	hit.material_type = NONE;
	if (!collision_halo2_trace_line(AI_PATH_HALO2_COLLISION_PATHFINDING_MASK, &start, &vector, NONE, &hit))
		return NONE;
	*point = hit.point;
	return ai_path_halo2_find_contact_sector(hit.type == _collision_halo2_hit_instance ? hit.geometry_instance_index : NONE,
		hit.surface_index, hit.struck_object_index, (long)hit.bsp_key, &hit.point);
}

/* K path_find_root_ground_point (ai_path_locations.cpp @retail 0x26bfa0).
(Vehicles: their ground location comes with the AI's drivers; they take
the default probe here) */
void ai_path_halo2_find_root_ground_point(long object_index, long *sector_out, struct path_node_position_halo2 *location)
{
	long root_index = NONE;
	struct object_halo2_header *header;
	struct object_halo2 *object;
	long sector = NONE;

	while (object_index != NONE && object_halo2_get(object_index))
	{
		root_index = object_index;
		object_index = object_halo2_get(object_index)->parent_index;
	}
	header = object_halo2_header_get(root_index);
	object = object_halo2_get(root_index);
	if (!header || !object)
	{
		if (sector_out)
			*sector_out = NONE;
		return;
	}
	if (header->type == _object_halo2_biped)
	{
		real_point3d point;

		sector = ai_path_halo2_biped_ground_location(root_index, &point);
		if (location)
		{
			/* K path_point_from_ground_contact: the point on an object's node
			(no object contacts yet) */
			location->point = point;
			location->binding_index = NONE;
		}
	}
	else if (ai_path_halo2_get_current())
	{
		real_vector3d up = { 0.0f, 0.0f, 1.0f };
		real_point3d probe_point = object->bounds_center;

		sector = ai_path_halo2_probe_ground_along_axis(&up, &probe_point, location);
	}
	if (sector_out)
		*sector_out = sector;
}

/* K biped_can_update_ground_location (ai_path_locations.cpp) */
static boolean ai_path_halo2_biped_can_update_ground_location(long object_index)
{
	struct biped_halo2 *biped = biped_halo2_get(object_index);

	if (biped && biped->physics_mode == _biped_halo2_physics_walking)
		return !((biped->biped_flags >> _biped_halo2_airborne_bit) & 1);
	return TRUE;
}

/* K path_can_update_root_location (@retail 0x26be90). (Creatures come
with the swarms) */
static boolean ai_path_halo2_can_update_root_location(long object_index)
{
	long root = NONE;
	struct object_halo2_header *header;

	while (object_index != NONE && object_halo2_get(object_index))
	{
		root = object_index;
		object_index = object_halo2_get(object_index)->parent_index;
	}
	header = object_halo2_header_get(root);
	if (header && header->type == _object_halo2_biped)
		return ai_path_halo2_biped_can_update_ground_location(root);
	return TRUE;
}

/* ---------- private code: traces across sectors (path_sector_traces.cpp) */

/* K path_trace_edge_crossing (@retail 0x26c380) */
static boolean ai_path_halo2_trace_edge_crossing(struct ai_path_halo2_data const *pathfinding, real_point3d const *origin,
	boolean on_second_side, long sector_index, long edge_index, real_vector3d const *direction, long *next_sector_index,
	real distance0, real distance1, real_point3d const *point0, real_point3d const *point1, struct ai_path_halo2_trace *result)
{
	if (distance1 >= 0.0f && distance0 <= 0.0f)
	{
		struct pathfinding_edge_halo2 const *edge = &pathfinding->edges[edge_index];
		long next_sector = edge->sector_indices[!on_second_side];
		real_point2d edge_vector, offset, line;
		real denominator;

		if (next_sector == NONE || next_sector == (unsigned short)NONE)
			result->blocked = TRUE;
		else
		{
			struct pathfinding_sector_halo2 const *sector = &pathfinding->sectors[next_sector];

			result->blocked = !(sector->flags & PATHFINDING_SECTOR_HALO2_WALKABLE_FLAG) ||
				((sector->flags & PATHFINDING_SECTOR_HALO2_BREAKABLE_FLAG) && ai_path_halo2_sector_has_broken_surface(pathfinding, sector));
		}
		result->sector_index = sector_index;
		result->edge_index = edge_index;
		edge_vector.x = point0->x - point1->x;
		edge_vector.y = point0->y - point1->y;
		offset.x = origin->x - point1->x;
		offset.y = origin->y - point1->y;
		line.x = direction->i;
		line.y = direction->j;
		denominator = ai_path_halo2_cross2(&line, &edge_vector);
		if (denominator != 0.0f)
		{
			result->distance = ai_path_halo2_cross2(&edge_vector, &offset) / denominator;
			result->point.x = direction->i * result->distance + origin->x;
			result->point.y = direction->j * result->distance + origin->y;
			result->point.z = origin->z;
			result->distance = 0.0f > result->distance ? 0.0f : result->distance;
		}
		else
		{
			result->distance = 0.0f;
			result->point = *origin;
		}
		if (next_sector_index)
			*next_sector_index = next_sector;
		return TRUE;
	}
	return FALSE;
}

/* K path_edge_is_excluded (path.cpp @retail 0x270600) */
static boolean ai_path_halo2_edge_is_excluded(long edge_index, struct ai_path_halo2_link_exclusions const *exclusions)
{
	short i;

	for (i = 0; i < exclusions->saved_link_count && i < AI_PATH_HALO2_SAVED_LINK_COUNT; i++)
	{
		if (exclusions->saved_links[i].type == NONE && exclusions->saved_links[i].index == edge_index &&
			(exclusions->exclusion_mask & (1 << i)))
			return TRUE;
	}
	return FALSE;
}

static void ai_path_halo2_point_along(real_point3d const *origin, real_vector3d const *direction, real distance, real_point3d *out)
{
	out->x = direction->i * distance + origin->x;
	out->y = direction->j * distance + origin->y;
	out->z = direction->k * distance + origin->z;
}

/* K path_trace_sectors (@retail 0x26c590) */
static boolean ai_path_halo2_trace_sectors(struct ai_path_halo2_data const *pathfinding, real_point3d const *origin,
	long sector_index, long target_sector_index, real_vector3d const *direction, real distance,
	struct ai_path_halo2_link_exclusions const *exclusions, struct ai_path_halo2_trace *result)
{
	boolean is_blocked = FALSE;
	long current_sector_index = sector_index;
	short crossing_count = 0;
	struct pathfinding_edge_halo2 const *edge = NULL;
	real last_distance = AI_PATH_HALO2_TRACE_INITIAL_DISTANCE;

	result->blocked = FALSE;
	result->sector_index = NONE;
	result->edge_index = (unsigned short)NONE;
	result->distance = distance;
	result->jump_transition_distance = FLT_MAX;
	result->has_jump_transition = FALSE;
	if (pathfinding && sector_index != target_sector_index && sector_index >= 0 && sector_index < pathfinding->sector_count)
	{
		/* the line's normal: up cross direction */
		real_point2d normal;

		normal.x = -direction->j;
		normal.y = direction->i;
		if ((real)sqrt(normal.x * normal.x + normal.y * normal.y) > AI_PATH_HALO2_TRACE_MINIMUM_DIRECTION_LENGTH)
		{
			real line_d = origin->x * normal.x + origin->y * normal.y;
			long next_sector_index = sector_index;

			while (NONE != next_sector_index)
			{
				long previous_sector_index = current_sector_index;
				struct ai_path_halo2_edge_iterator iterator;
				boolean is_first_ring_edge = TRUE, crossed_edge = FALSE;
				real distance1 = 0.0f;
				real_point3d const *point1 = NULL;
				struct pathfinding_sector_halo2 const *current_sector;

				current_sector_index = next_sector_index;
				next_sector_index = NONE;
				current_sector = &pathfinding->sectors[current_sector_index];
				if (!(current_sector->flags & PATHFINDING_SECTOR_HALO2_UP_POSITIVE_Z_FLAG) && !result->has_jump_transition &&
					(edge == NULL || (edge->flags & PATHFINDING_EDGE_HALO2_JUMP_TRANSITION_FLAG)))
				{
					result->has_jump_transition = TRUE;
					result->jump_transition_distance = last_distance;
				}
				if (current_sector_index == target_sector_index)
					break;
				ai_path_halo2_edge_iterator_new(&iterator, pathfinding, current_sector_index, TRUE);
				edge = ai_path_halo2_edge_iterator_next(&iterator);
				while (edge)
				{
					boolean on_second_side = iterator.on_second_side;
					real_point3d const *point0;
					real distance0;

					if (iterator.link_index != NONE)
					{
						point1 = &pathfinding->vertices[iterator.vertex];
						point0 = &pathfinding->vertices[on_second_side ? edge->vertices[1] : edge->vertices[0]];
						distance0 = point0->x * normal.x + point0->y * normal.y - line_d;
						distance1 = point1->x * normal.x + point1->y * normal.y - line_d;
					}
					else
					{
						if (is_first_ring_edge)
						{
							point0 = &pathfinding->vertices[on_second_side ? edge->vertices[1] : edge->vertices[0]];
							distance0 = point0->x * normal.x + point0->y * normal.y - line_d;
							is_first_ring_edge = FALSE;
						}
						else
						{
							distance0 = distance1;
							point0 = point1;
						}
						point1 = &pathfinding->vertices[iterator.vertex];
						distance1 = point1->x * normal.x + point1->y * normal.y - line_d;
					}
					crossed_edge = ai_path_halo2_trace_edge_crossing(pathfinding, origin, on_second_side, current_sector_index,
						iterator.edge_index, direction, &next_sector_index, distance0, distance1, point0, point1, result);
					if (crossed_edge)
					{
						if (result->blocked || next_sector_index != previous_sector_index)
						{
							if (result->distance - last_distance < AI_PATH_HALO2_TRACE_BACKWARD_STEP_LIMIT && crossing_count > 0)
							{
								is_blocked = FALSE;
								goto finish;
							}
							last_distance = result->distance;
							if (result->distance - distance > AI_PATH_HALO2_TRACE_DISTANCE_EPSILON)
							{
								if (target_sector_index != NONE && target_sector_index != result->sector_index)
								{
									if (next_sector_index == target_sector_index &&
										result->distance - distance < AI_PATH_HALO2_TRACE_TARGET_OVERSHOOT_TOLERANCE)
									{
										result->blocked = FALSE;
										result->sector_index = next_sector_index;
										result->edge_index = (unsigned short)NONE;
										result->distance = distance;
										ai_path_halo2_point_along(origin, direction, distance, &result->point);
										return FALSE;
									}
									result->distance = 0.0f;
									result->blocked = TRUE;
									result->edge_index = (unsigned short)NONE;
									ai_path_halo2_point_along(origin, direction, distance, &result->point);
									return TRUE;
								}
								result->blocked = FALSE;
								result->edge_index = (unsigned short)NONE;
								result->distance = distance;
								ai_path_halo2_point_along(origin, direction, distance, &result->point);
								return FALSE;
							}
							if (result->blocked)
								return TRUE;
							if (exclusions && (edge->flags & PATHFINDING_EDGE_HALO2_REQUIRES_CLEARANCE_FLAG) &&
								ai_path_halo2_edge_is_excluded(iterator.edge_index, exclusions))
							{
								result->blocked = TRUE;
								return TRUE;
							}
							if (crossing_count > AI_PATH_HALO2_TRACE_CROSSING_LIMIT)
							{
								is_blocked = FALSE;
								goto finish;
							}
							++crossing_count;
							break;
						}
						crossed_edge = FALSE;
					}
					edge = ai_path_halo2_edge_iterator_next(&iterator);
				}
				if (!crossed_edge)
				{
					result->sector_index = current_sector_index;
					result->blocked = TRUE;
					result->edge_index = (unsigned short)NONE;
					result->distance = distance;
					ai_path_halo2_point_along(origin, direction, distance, &result->point);
					return TRUE;
				}
			}
		}
	}
finish:
	result->blocked = FALSE;
	result->edge_index = (unsigned short)NONE;
	result->sector_index = current_sector_index;
	result->distance = distance;
	ai_path_halo2_point_along(origin, direction, distance, &result->point);
	return is_blocked;
}

/* K trace_normalize_direction */
static real ai_path_halo2_trace_normalize(real_vector3d *vector)
{
	real distance = (real)sqrt(ai_path_halo2_dot3(vector, vector));

	if (fabs(distance) < AI_PATH_HALO2_MINIMUM_LENGTH)
		return 0.0f;
	vector->i *= 1.0f / distance;
	vector->j *= 1.0f / distance;
	vector->k *= 1.0f / distance;
	return distance;
}

/* K path_trace_horizontal_segment (@retail 0x26c4e0) */
static boolean ai_path_halo2_trace_horizontal_segment(struct ai_path_halo2_data const *pathfinding, real_point3d const *origin,
	long sector_index, real_point3d const *target, long target_sector_index,
	struct ai_path_halo2_link_exclusions const *exclusions, struct ai_path_halo2_trace *trace)
{
	real_vector3d direction;
	real distance;

	direction.i = target->x - origin->x;
	direction.j = target->y - origin->y;
	direction.k = 0.0f;
	distance = ai_path_halo2_trace_normalize(&direction);
	return ai_path_halo2_trace_sectors(pathfinding, origin, sector_index, target_sector_index, &direction, distance, exclusions, trace);
}

/* K path_is_segment_blocked (@retail 0x26cbe0) */
static boolean ai_path_halo2_is_segment_blocked(struct ai_path_halo2_data const *pathfinding, real_point3d const *origin,
	real_point3d const *target, long sector_index, long target_sector_index, struct ai_path_halo2_link_exclusions const *exclusions)
{
	real_vector3d direction;
	real distance;
	struct ai_path_halo2_trace trace;

	ai_path_halo2_vector_between(origin, target, &direction);
	distance = ai_path_halo2_trace_normalize(&direction);
	if (distance > 0.0f)
		return ai_path_halo2_trace_sectors(pathfinding, origin, sector_index, target_sector_index, &direction, distance,
			exclusions, &trace);
	return FALSE;
}

/* K avoidance_trace_clearance (@retail 0x26ccb0), without obstacles (the
obstacle lists come with the detours) */
static boolean ai_path_halo2_trace_clearance(struct ai_path_halo2_data const *pathfinding, real_point2d const *origin,
	long sector, long target_sector, real_point2d const *direction, real radius, real distance, boolean stop_at_goal,
	struct ai_path_halo2_link_exclusions const *exclusions, struct ai_path_halo2_avoidance_trace *trace)
{
	boolean is_blocked = FALSE;
	real limit;
	real_point3d start, end;
	real_vector3d forward, lateral;
	struct ai_path_halo2_trace lateral_trace, side_trace, center_trace;
	long pass;

	trace->distance = distance;
	trace->sector = NONE;
	trace->edge = PATHFINDING_HALO2_INVALID_INDEX;
	trace->obstacle = NONE;
	trace->group = NONE;
	if (sector == NONE || sector == PATHFINDING_HALO2_INVALID_INDEX)
		return TRUE;
	limit = stop_at_goal ? distance - radius : distance;
	start.x = origin->x;
	start.y = origin->y;
	start.z = 0.0f;
	forward.i = direction->x;
	forward.j = direction->y;
	forward.k = 0.0f;
	if (!(pathfinding->sectors[sector].flags & PATHFINDING_SECTOR_HALO2_UP_POSITIVE_Z_FLAG))
		return TRUE;
	ai_path_halo2_point_along(&start, &forward, distance, &end);
	if (ai_path_halo2_trace_sectors(pathfinding, &start, sector, target_sector, &forward, distance, exclusions, &center_trace) &&
		(center_trace.distance < limit || (target_sector != NONE && center_trace.sector_index != target_sector)))
	{
		is_blocked = TRUE;
		trace->distance = center_trace.distance;
		trace->edge = center_trace.edge_index;
	}
	lateral.i = 0.0f - direction->y;
	lateral.j = direction->x;
	lateral.k = 0.0f;
	for (pass = 0; pass < 2; pass++)
	{
		if (pass == 1)
		{
			lateral.i *= -1.0f;
			lateral.j *= -1.0f;
			lateral.k *= -1.0f;
		}
		ai_path_halo2_trace_sectors(pathfinding, &start, sector, NONE, &lateral, radius, NULL, &lateral_trace);
		if (ai_path_halo2_trace_sectors(pathfinding, &lateral_trace.point, lateral_trace.sector_index, NONE, &forward,
				trace->distance, exclusions, &side_trace) &&
			side_trace.distance < trace->distance && side_trace.distance < limit &&
			(center_trace.blocked || ai_path_halo2_is_segment_blocked(pathfinding, &side_trace.point, &end,
				side_trace.sector_index, target_sector, exclusions)))
		{
			is_blocked = TRUE;
			trace->distance = side_trace.distance;
			trace->edge = side_trace.edge_index;
		}
	}
	ai_path_halo2_trace_sectors(pathfinding, &start, sector, target_sector, &forward, trace->distance, exclusions, &center_trace);
	trace->sector = center_trace.sector_index;
	return is_blocked;
}

/* ---------- private code: smoothing (path_obstacles_and_smoothing.cpp) */

/* K path_corner_build_waypoint (@retail 0x2c2910) */
static void ai_path_halo2_corner_build_waypoint(real_point2d const *tangent_points, real_point2d const *center,
	real_point2d const *previous, real radius, real_point2d *result)
{
	real_point2d first_offset, second_offset, direction, incoming;
	real cross, magnitude;

	ai_path_halo2_between2(center, &tangent_points[0], &first_offset);
	ai_path_halo2_between2(center, &tangent_points[1], &second_offset);
	cross = first_offset.x * second_offset.y - second_offset.x * first_offset.y;
	if (!(fabs(cross) < AI_PATH_HALO2_CORNER_CROSS_TOLERANCE))
	{
		real factor = radius * radius / cross;
		real_point2d delta;

		result->y = center->y + (first_offset.x - second_offset.x) * factor;
		result->x = center->x - (first_offset.y - second_offset.y) * factor;
		ai_path_halo2_between2(center, result, &delta);
		if (!(ai_path_halo2_dot2(&delta, &delta) > radius * radius * AI_PATH_HALO2_CORNER_MAXIMUM_DISTANCE_FACTOR_SQUARED))
			return;
	}
	ai_path_halo2_between2(previous, tangent_points, &direction);
	incoming = direction;
	magnitude = ai_path_halo2_normalize2(&incoming);
	if (magnitude == 0.0f)
	{
		incoming.x = 0.0f;
		incoming.y = 1.0f;
	}
	result->x = tangent_points[0].x + incoming.x * radius;
	result->y = tangent_points[0].y + incoming.y * radius;
}

/* K path_corner_get_tangent_point (@retail 0x2c2740) */
static void ai_path_halo2_corner_tangent_point(real_point2d const *point, real_point2d const *center, real radius,
	boolean right_side, real_point2d *result)
{
	real_point2d direction, candidates[2];
	real distance_squared, factor, tangent_squared;

	ai_path_halo2_between2(center, point, &direction);
	distance_squared = ai_path_halo2_dot2(&direction, &direction);
	factor = distance_squared > 0.0f ? radius / distance_squared : 0.0f;
	tangent_squared = distance_squared - radius * radius;
	if (tangent_squared > 0.0f)
	{
		real tangent = (real)sqrt(tangent_squared);
		real_point2d first, second;
		long orientation;

		candidates[0].x = center->x + (direction.y * tangent + direction.x * radius) * factor;
		candidates[0].y = center->y + (direction.y * radius - direction.x * tangent) * factor;
		candidates[1].x = center->x + (direction.x * radius - direction.y * tangent) * factor;
		candidates[1].y = center->y + (direction.x * tangent + direction.y * radius) * factor;
		ai_path_halo2_between2(point, &candidates[0], &first);
		ai_path_halo2_between2(point, &candidates[1], &second);
		orientation = first.x * second.y - first.y * second.x > 0.0f ? 1 : 0;
		*result = candidates[orientation != (long)right_side];
	}
	else
	{
		real_point2d offset;

		ai_path_halo2_between2(center, point, &offset);
		candidates[0] = offset;
		if (ai_path_halo2_normalize2(&candidates[0]) == 0.0f)
		{
			candidates[0].x = 0.0f;
			candidates[0].y = 1.0f;
		}
		result->x = center->x + candidates[0].x * radius;
		result->y = center->y + candidates[0].y * radius;
	}
}

/* K path_sector_is_open */
static boolean ai_path_halo2_sector_is_open(struct ai_path_halo2_data const *pathfinding, long index)
{
	if (index == NONE || index == PATHFINDING_HALO2_INVALID_INDEX || index < 0 || index >= pathfinding->sector_count)
		return FALSE;
	return (pathfinding->sectors[index].flags & PATHFINDING_SECTOR_HALO2_WALKABLE_FLAG) &&
		(!(pathfinding->sectors[index].flags & PATHFINDING_SECTOR_HALO2_BREAKABLE_FLAG) ||
			!ai_path_halo2_sector_has_broken_surface(pathfinding, &pathfinding->sectors[index]));
}

/* K path_find_boundary_corner (@retail 0x2c3030) */
static boolean ai_path_halo2_find_boundary_corner(struct ai_path_halo2_data const *pathfinding, real_point2d const *origin,
	real radius, long edge_index, boolean right_side, real_point2d *result)
{
	long first_vertex = NONE, previous_vertex = NONE, current_edge = edge_index;

	for (;;)
	{
		struct pathfinding_edge_halo2 const *edge = &pathfinding->edges[current_edge];
		boolean first_open = ai_path_halo2_sector_is_open(pathfinding, edge->sector_indices[0]);
		long sector_index = edge->sector_indices[!first_open];
		struct pathfinding_sector_halo2 const *sector;
		long from_vertex, to_vertex, vertex;
		real_point2d const *start, *end;
		real_point2d direction, normal, open_side_origin, closed_side_origin, open_side_to_start, closed_side_to_start;
		boolean continue_along_boundary = FALSE;

		if (!ai_path_halo2_sector_is_open(pathfinding, sector_index))
			return FALSE;
		sector = &pathfinding->sectors[sector_index];
		if (previous_vertex != NONE)
		{
			short link_index = edge->link_index;

			if (link_index != NONE && pathfinding->link_count > 0)
			{
				struct pathfinding_edge_halo2 const *linked_edge = &pathfinding->edges[pathfinding->links[link_index].u.edge.index];
				long opposite_sector = linked_edge->sector_indices[linked_edge->sector_indices[1] != sector_index];

				if (ai_path_halo2_sector_is_open(pathfinding, opposite_sector))
				{
					result->x = pathfinding->vertices[previous_vertex].x;
					result->y = pathfinding->vertices[previous_vertex].y;
					return TRUE;
				}
			}
		}
		if (first_open)
		{
			from_vertex = edge->vertices[1];
			to_vertex = edge->vertices[0];
		}
		else
		{
			from_vertex = edge->vertices[0];
			to_vertex = edge->vertices[1];
		}
		start = (real_point2d const *)&pathfinding->vertices[from_vertex];
		end = (real_point2d const *)&pathfinding->vertices[to_vertex];
		ai_path_halo2_between2(start, end, &direction);
		normal.x = direction.y;
		normal.y = 0.0f - direction.x;
		ai_path_halo2_normalize2(&normal);
		open_side_origin.x = origin->x + normal.x * radius;
		open_side_origin.y = origin->y + normal.y * radius;
		closed_side_origin.x = origin->x + normal.x * (0.0f - radius);
		closed_side_origin.y = origin->y + normal.y * (0.0f - radius);
		ai_path_halo2_between2(&open_side_origin, start, &open_side_to_start);
		ai_path_halo2_between2(&closed_side_origin, start, &closed_side_to_start);
		if ((ai_path_halo2_dot2(&open_side_to_start, &direction) < 0.0f ? 1 : 0) == (long)right_side &&
			ai_path_halo2_cross2(&open_side_to_start, &direction) < 0.0f)
			continue_along_boundary = TRUE;
		if (ai_path_halo2_cross2(&closed_side_to_start, &direction) < 0.0f)
			continue_along_boundary = TRUE;
		if (first_vertex == NONE)
			continue_along_boundary = TRUE;
		vertex = ((continue_along_boundary != first_open) == right_side) ? edge->vertices[1] : edge->vertices[0];
		if (vertex == previous_vertex)
		{
			result->x = pathfinding->vertices[vertex].x;
			result->y = pathfinding->vertices[vertex].y;
			return TRUE;
		}
		if (vertex == first_vertex)
			return FALSE;
		if (first_vertex == NONE)
		{
			if ((edge->flags & 0xFF) & PATHFINDING_EDGE_HALO2_ENDS_CORNER_WALK_FLAG)
			{
				result->x = pathfinding->vertices[vertex].x;
				result->y = pathfinding->vertices[vertex].y;
				return TRUE;
			}
			first_vertex = vertex;
		}
		if (!(sector->flags & PATHFINDING_SECTOR_HALO2_IGNORES_LINKS_FLAG))
		{
			long link_index;
			boolean moved = FALSE;

			for (link_index = sector->first_link_index; link_index != NONE && pathfinding->link_count > 0;
				link_index = pathfinding->links[link_index].next)
			{
				struct pathfinding_link_halo2 const *portal = &pathfinding->links[link_index];

				if (portal->type == _pathfinding_halo2_link_edge)
				{
					struct pathfinding_edge_halo2 const *source = &pathfinding->edges[portal->u.edge.index];
					struct pathfinding_edge_halo2 const *target;

					if (portal->v.portal_edge_indices[!right_side] != current_edge)
						continue;
					target = &pathfinding->edges[portal->u.edge.linked_edge_or_instance_index];
					if (ai_path_halo2_sector_is_open(pathfinding, target->sector_indices[0]) ||
						ai_path_halo2_sector_is_open(pathfinding, target->sector_indices[1]))
					{
						current_edge = portal->u.edge.linked_edge_or_instance_index;
						previous_vertex = right_side ? source->vertices[0] : source->vertices[1];
						first_vertex = NONE;
						moved = TRUE;
						break;
					}
				}
			}
			if (moved)
				continue;
		}
		{
			short step_count = 0;
			long first_edge = current_edge;

			for (;;)
			{
				boolean forward = vertex == edge->vertices[1];

				if (ai_path_halo2_sector_is_open(pathfinding, edge->sector_indices[!forward]) == right_side)
					break;
				current_edge = edge->next_edges[!forward];
				if (current_edge == PATHFINDING_HALO2_INVALID_INDEX)
					return FALSE;
				edge = &pathfinding->edges[current_edge];
				if (current_edge == first_edge || ++step_count > AI_PATH_HALO2_MAXIMUM_BOUNDARY_VERTEX_STEPS)
					return FALSE;
			}
		}
		previous_vertex = vertex;
	}
}

/* K path_is_right_corner_preferred (@retail 0x2c2a70) */
static boolean ai_path_halo2_is_right_corner_preferred(real_point2d const *previous_point, real_point2d const *endpoint,
	real_point2d const *right_corner, real_point2d const *left_corner, real_point2d const *current_point)
{
	real_point2d direction, normal, right_to_previous, left_to_previous;
	real left_side, right_side;

	ai_path_halo2_between2(previous_point, endpoint, &direction);
	if (ai_path_halo2_normalize2(&direction) <= 0.0f)
		return TRUE;
	normal.x = 0.0f - direction.y;
	normal.y = direction.x;
	ai_path_halo2_between2(right_corner, previous_point, &right_to_previous);
	ai_path_halo2_normalize2(&right_to_previous);
	ai_path_halo2_between2(left_corner, previous_point, &left_to_previous);
	ai_path_halo2_normalize2(&left_to_previous);
	left_side = ai_path_halo2_dot2(&left_to_previous, &normal);
	right_side = ai_path_halo2_dot2(&right_to_previous, &normal);
	if (fabs(left_side) < AI_PATH_HALO2_CORNER_SIDE_TOLERANCE)
		left_side = 0.0f;
	if (fabs(right_side) < AI_PATH_HALO2_CORNER_SIDE_TOLERANCE)
		right_side = 0.0f;
	if (right_side * left_side >= 0.0f)
	{
		real_point2d right_to_current, left_to_current, right_to_endpoint, left_to_endpoint;
		real right_from_current, right_to_end, left_from_current, left_to_end;

		ai_path_halo2_between2(right_corner, current_point, &right_to_current);
		ai_path_halo2_normalize2(&right_to_current);
		ai_path_halo2_between2(left_corner, current_point, &left_to_current);
		ai_path_halo2_normalize2(&left_to_current);
		ai_path_halo2_between2(right_corner, endpoint, &right_to_endpoint);
		ai_path_halo2_normalize2(&right_to_endpoint);
		ai_path_halo2_between2(left_corner, endpoint, &left_to_endpoint);
		ai_path_halo2_normalize2(&left_to_endpoint);
		right_from_current = ai_path_halo2_signed_angle(&right_to_current, &right_to_previous);
		right_to_end = ai_path_halo2_signed_angle(&right_to_previous, &right_to_endpoint);
		left_from_current = ai_path_halo2_signed_angle(&left_to_current, &left_to_previous);
		left_to_end = ai_path_halo2_signed_angle(&left_to_previous, &left_to_endpoint);
		if (left_to_end > 0.0f)
			left_to_end -= AI_PATH_HALO2_RADIANS_PER_TURN;
		if (right_to_end < 0.0f)
			right_to_end += AI_PATH_HALO2_RADIANS_PER_TURN;
		return right_from_current + right_to_end < 0.0f - (left_from_current + left_to_end);
	}
	else
	{
		real_point2d a, b, c, d;

		ai_path_halo2_between2(current_point, right_corner, &a);
		ai_path_halo2_between2(endpoint, right_corner, &b);
		ai_path_halo2_between2(current_point, left_corner, &c);
		ai_path_halo2_between2(endpoint, left_corner, &d);
		return (real)sqrt(ai_path_halo2_dot2(&a, &a)) + (real)sqrt(ai_path_halo2_dot2(&b, &b)) <
			(real)sqrt(ai_path_halo2_dot2(&c, &c)) + (real)sqrt(ai_path_halo2_dot2(&d, &d));
	}
}

/* the squared distance of a step from the route's start (K's binding-aware
check in path_smooth_steps and path_reconstruct_steps) */
static real ai_path_halo2_distance_squared_from(struct path_node_position_halo2 const *origin,
	struct path_node_position_halo2 const *point)
{
	real_point3d start = origin->point, end = point->point;
	real_vector3d delta;

	if (origin->binding_index != point->binding_index)
	{
		if (origin->binding_index != NONE && !ai_path_halo2_node_to_world(origin->binding_index, &origin->point, TRUE, &start))
			start = origin->point;
		if (point->binding_index != NONE && !ai_path_halo2_node_to_world(point->binding_index, &point->point, TRUE, &end))
			end = point->point;
	}
	ai_path_halo2_vector_between(&start, &end, &delta);
	return ai_path_halo2_dot3(&delta, &delta);
}

/* K path_smooth_steps (@retail 0x2c2060) */
static void ai_path_halo2_smooth_steps(struct ai_path_halo2_search *query, short count,
	struct actor_path_entry_halo2 const *points, short *result_count, struct actor_path_entry_halo2 *result, boolean *complete)
{
	real source_radius = query->source.radius;
	real radius = source_radius + AI_PATH_HALO2_CORNER_CLEARANCE;
	struct ai_path_halo2_data const *pathfinding = query->pathfinding;
	struct path_node_position_halo2 const *source = &query->source.point;
	short index = 0, emitted_count = 0;
	boolean copied_last = FALSE;
	real_point2d origin;
	long sector;

	if (!pathfinding)
	{
		*result_count = 0;
		*complete = FALSE;
		return;
	}
	if (count <= 1)
	{
		*result_count = 1;
		result[0] = points[0];
		return;
	}
	origin.x = source->point.x;
	origin.y = source->point.y;
	sector = points[0].sector_index;
	while (index < count)
	{
		long blocking_edge = PATHFINDING_HALO2_INVALID_INDEX;
		short next = NONE, link_index = NONE, type = NONE, binding_index = NONE;
		boolean has_special_link_or_blocked_step = FALSE;
		struct actor_path_entry_halo2 const *step = &points[index];
		struct actor_path_entry_halo2 *out;
		real distance_squared;

		if (points[index].type != NONE)
		{
			next = index;
			link_index = points[index].link_index;
			type = points[index].type;
		}
		else
		{
			short end = index, candidate;

			while (end < count)
			{
				if (points[end].type != NONE)
				{
					next = end;
					blocking_edge = PATHFINDING_HALO2_INVALID_INDEX;
					has_special_link_or_blocked_step = TRUE;
					break;
				}
				++end;
			}
			for (candidate = end - 1; candidate >= index; --candidate)
			{
				real_point2d direction, target;
				struct ai_path_halo2_avoidance_trace trace;
				real distance;

				target.x = points[candidate].point.point.x;
				target.y = points[candidate].point.point.y;
				ai_path_halo2_between2(&origin, &target, &direction);
				distance = ai_path_halo2_normalize2(&direction);
				if (!(distance > 0.0f))
					break;
				if (!ai_path_halo2_trace_clearance(pathfinding, &origin, sector, points[candidate].sector_index, &direction,
					source_radius, distance, candidate == count - 1, &query->link_exclusions, &trace))
					break;
				blocking_edge = trace.edge;
				next = candidate;
				has_special_link_or_blocked_step = TRUE;
			}
			if (!has_special_link_or_blocked_step)
			{
				result[emitted_count++] = points[count - 1];
				copied_last = TRUE;
				break;
			}
			if (blocking_edge != PATHFINDING_HALO2_INVALID_INDEX && blocking_edge >= 0 && blocking_edge < pathfinding->edge_count)
			{
				struct actor_path_entry_halo2 const *next_step = &points[next];

				if (next_step->type == NONE)
				{
					real_point2d right_corner, left_corner;
					boolean has_right = ai_path_halo2_find_boundary_corner(pathfinding, &origin, source_radius, blocking_edge, TRUE,
						&right_corner);
					boolean has_left = ai_path_halo2_find_boundary_corner(pathfinding, &origin, source_radius, blocking_edge, FALSE,
						&left_corner);

					if (has_left && has_right)
					{
						real_point2d previous, endpoint;
						boolean right_side;
						short attempt;
						real_point3d start = { origin.x, origin.y, 0.0f }, target = { 0.0f, 0.0f, 0.0f };
						boolean emitted = FALSE;

						previous.x = next > 0 ? points[next - 1].point.point.x : source->point.x;
						previous.y = next > 0 ? points[next - 1].point.point.y : source->point.y;
						endpoint.x = next_step->point.point.x;
						endpoint.y = next_step->point.point.y;
						right_side = ai_path_halo2_is_right_corner_preferred(&previous, &endpoint, &right_corner, &left_corner, &origin);
						for (attempt = 0; attempt < 2; ++attempt)
						{
							real_point2d center = right_side ? right_corner : left_corner;
							real_point2d tangents[2], candidate_point;
							struct ai_path_halo2_trace first_leg, second_leg;

							ai_path_halo2_corner_tangent_point(&origin, &center, radius, right_side, &tangents[0]);
							ai_path_halo2_corner_tangent_point(&endpoint, &center, radius, !right_side, &tangents[1]);
							ai_path_halo2_corner_build_waypoint(tangents, &center, &origin, radius, &candidate_point);
							target.x = candidate_point.x;
							target.y = candidate_point.y;
							ai_path_halo2_trace_horizontal_segment(pathfinding, &start, sector, &target, NONE, &query->link_exclusions,
								&first_leg);
							if (!first_leg.blocked &&
								!ai_path_halo2_trace_horizontal_segment(pathfinding, &target, first_leg.sector_index,
									&next_step->point.point, next_step->sector_index, &query->link_exclusions, &second_leg))
							{
								sector = first_leg.sector_index;
								origin = candidate_point;
								binding_index = next_step->point.binding_index;
								emitted = TRUE;
								break;
							}
							right_side = !right_side;
						}
						if (emitted)
							goto emit;
					}
				}
			}
		}
		if (next != 0 && next != index)
		{
			origin.x = points[next - 1].point.point.x;
			origin.y = points[next - 1].point.point.y;
			binding_index = points[next - 1].point.binding_index;
			sector = points[next - 1].sector_index;
		}
		else
		{
			origin.x = points[next].point.point.x;
			origin.y = points[next].point.point.y;
			sector = points[next].sector_index;
			binding_index = points[next].point.binding_index;
			next = index + 1;
		}
emit:
		out = &result[emitted_count++];
		memset(out, 0, sizeof(*out));
		out->sector_index = sector;
		out->point.point.x = origin.x;
		out->point.point.y = origin.y;
		out->point.point.z = step->point.point.z;
		out->point.binding_index = binding_index;
		out->unused_step_value = step->unused_step_value;
		if (type != NONE)
		{
			out->type = step->type;
			out->link_index = link_index;
		}
		else
		{
			out->type = NONE;
			out->link_index = NONE;
		}
		if (emitted_count >= AI_HALO2_ACTOR_PATH_STEP_COUNT)
			break;
		distance_squared = ai_path_halo2_distance_squared_from(source, &out->point);
		if (distance_squared > AI_PATH_HALO2_MAXIMUM_SMOOTH_DISTANCE_SQUARED)
			break;
		index = next;
	}
	*result_count = emitted_count;
	if (!copied_last)
		*complete = FALSE;
}

/* ---------- private code: transitions (path_transitions.cpp) */

/* K path_build_transition_endpoints (@retail 0x26f3f0). (Ours for climbs
and vertical moves: K's start without the animation, see the notes) */
static boolean ai_path_halo2_build_transition_endpoints(struct path_node_position_halo2 *start_out,
	struct ai_path_halo2_search *state, long link_index, struct path_node_position_halo2 const *parent_point,
	long parent_sector_index, long *start_sector_out, struct path_node_position_halo2 *out, long *end_sector_out)
{
	struct ai_path_halo2_data const *pathfinding = state->pathfinding;
	struct pathfinding_link_halo2 const *link = &pathfinding->links[link_index];

	switch (link->type)
	{
	case _pathfinding_halo2_link_jump:
	case _pathfinding_halo2_link_perch_jump:
		if (parent_point)
		{
			real_point3d const *takeoff_start = &pathfinding->vertices[link->u.vertices[0]];
			real_point3d const *takeoff_end = &pathfinding->vertices[link->u.vertices[1]];
			real_point3d const *landing_start = &pathfinding->vertices[link->u.vertices[2]];
			real_point3d const *landing_end = &pathfinding->vertices[link->u.vertices[3]];
			real_vector3d takeoff_direction, landing_direction;
			real takeoff_length, landing_length;

			ai_path_halo2_vector_between(takeoff_start, takeoff_end, &takeoff_direction);
			takeoff_length = ai_path_halo2_normalize3(&takeoff_direction);
			if (takeoff_length > 0.0f)
			{
				ai_path_halo2_vector_between(landing_start, landing_end, &landing_direction);
				landing_length = ai_path_halo2_normalize3(&landing_direction);
				if (landing_length > 0.0f)
				{
					real_vector3d parent = { parent_point->point.x, parent_point->point.y, parent_point->point.z };
					real_vector3d origin = { takeoff_start->x, takeoff_start->y, takeoff_start->z };
					real inverse_length = 1.0f / takeoff_length;
					real fraction = (ai_path_halo2_dot3(&parent, &takeoff_direction) -
						ai_path_halo2_dot3(&origin, &takeoff_direction)) * inverse_length;

					if (takeoff_length > state->source.radius * 2.0f)
					{
						real margin = inverse_length * state->source.radius;

						if (margin > fraction)
							fraction = margin;
						else if (fraction > 1.0f - margin)
							fraction = 1.0f - margin;
					}
					else
						fraction = 0.5f;
					ai_path_halo2_point_along(takeoff_start, &takeoff_direction, fraction * takeoff_length, &start_out->point);
					ai_path_halo2_point_along(landing_start, &landing_direction, fraction * landing_length, &out->point);
					start_out->binding_index = parent_point->binding_index;
					out->binding_index = link->v.jump.destination_binding_index;
					*start_sector_out = parent_sector_index;
					*end_sector_out = link->v.jump.jump_destination_sector;
					return TRUE;
				}
			}
			start_out->point = *takeoff_start;
			start_out->binding_index = parent_point->binding_index;
			*start_sector_out = parent_sector_index;
			out->point = *landing_start;
			out->binding_index = link->v.jump.destination_binding_index;
			*end_sector_out = link->v.jump.jump_destination_sector;
			return TRUE;
		}
		return FALSE;
	case _pathfinding_halo2_link_climb:
		*start_out = *parent_point;
		*start_sector_out = parent_sector_index;
		out->point = pathfinding->vertices[link->u.move.second_vertex];
		out->binding_index = parent_point->binding_index;
		*end_sector_out = link->u.move.destination_sector;
		return TRUE;
	case _pathfinding_halo2_link_vertical:
	{
		real_point3d const *direction_point = &pathfinding->vertices[link->u.move.second_vertex];
		real_point3d const *position = &pathfinding->vertices[link->u.move.first_vertex];
		real_vector3d direction = { direction_point->x, direction_point->y, direction_point->z };
		struct ai_path_halo2_trace trace;

		out->point = *position;
		out->binding_index = parent_point->binding_index;
		*end_sector_out = parent_sector_index;
		ai_path_halo2_trace_sectors(pathfinding, position, parent_sector_index, NONE, &direction,
			AI_PATH_HALO2_VERTICAL_FALLBACK_TRACE_DISTANCE, NULL, &trace);
		start_out->point = trace.point;
		start_out->binding_index = parent_point->binding_index;
		*start_sector_out = trace.sector_index;
		return TRUE;
	}
	default:
		return FALSE;
	}
}

/* ---------- private code: the search (path_search_heap.cpp, path.cpp) */

/* K path_heap_sift_up (@retail 0x271e50) */
static void ai_path_halo2_heap_sift_up(struct ai_path_halo2_search *state, short index)
{
	short node = state->heap[index].node, cost = state->heap[index].cost;

	while (index > AI_PATH_HALO2_HEAP_ROOT)
	{
		short parent = index >> 1;
		short parent_node = state->heap[parent].node, parent_cost = state->heap[parent].cost;

		if (cost >= parent_cost)
			break;
		state->heap[index].node = parent_node;
		state->heap[index].cost = parent_cost;
		state->nodes[parent_node].heap_index = index;
		index = parent;
	}
	state->heap[index].node = node;
	state->heap[index].cost = cost;
	state->nodes[node].heap_index = index;
}

/* K path_heap_sift_down (@retail 0x271ef0) */
static void ai_path_halo2_heap_sift_down(struct ai_path_halo2_search *state, short index)
{
	short node = state->heap[index].node, cost = state->heap[index].cost;

	for (;;)
	{
		short best = index, best_node = node, best_cost = cost, child_number, child = index * 2;

		for (child_number = 0; child_number < 2; child_number++, child++)
		{
			if (child >= state->heap_count)
				break;
			if (state->heap[child].cost < best_cost)
			{
				best_node = state->heap[child].node;
				best = child;
				best_cost = state->heap[child].cost;
			}
		}
		if (best == index)
			break;
		state->heap[index].cost = best_cost;
		state->heap[index].node = best_node;
		state->nodes[best_node].heap_index = index;
		index = best;
	}
	state->heap[index].node = node;
	state->heap[index].cost = cost;
	state->nodes[node].heap_index = index;
}

/* K path_heap_push (@retail 0x271fd0) */
static void ai_path_halo2_heap_push(struct ai_path_halo2_search *state, short node_index, short cost)
{
	short index = state->heap_count;

	if (index < AI_PATH_HALO2_SEARCH_MAXIMUM_NODES)
	{
		state->heap_count = index + 1;
		state->heap[index].node = node_index;
		state->heap[index].cost = cost;
		ai_path_halo2_heap_sift_up(state, index);
	}
}

/* K path_heap_pop */
static short ai_path_halo2_heap_pop(struct ai_path_halo2_search *state)
{
	short index;

	if (state->heap_count <= AI_PATH_HALO2_HEAP_ROOT)
		return NONE;
	index = state->heap[AI_PATH_HALO2_HEAP_ROOT].node;
	state->nodes[index].heap_index = NONE;
	if (--state->heap_count > AI_PATH_HALO2_HEAP_ROOT)
	{
		state->heap[AI_PATH_HALO2_HEAP_ROOT] = state->heap[state->heap_count];
		ai_path_halo2_heap_sift_down(state, AI_PATH_HALO2_HEAP_ROOT);
	}
	return index;
}

/* K path_find_search_node (@retail 0x272700) */
static short ai_path_halo2_find_search_node(struct ai_path_halo2_search const *state, long sector_index)
{
	short hash_index = (short)((sector_index & AI_PATH_HALO2_HASH_BUCKET_MASK) * AI_PATH_HALO2_HASH_BUCKET_STRIDE);
	short result;

	do
	{
		result = state->hash_table[hash_index];
		hash_index = (short)((hash_index + 1) & AI_PATH_HALO2_HASH_TABLE_MASK);
	}
	while (result != NONE && state->nodes[result].sector_index != sector_index);
	return result;
}

/* K path_repeller_sample_segment (@retail 0x272740) */
static void ai_path_halo2_repeller_sample_segment(real_point3d const *repeller, real_point3d const *start, real_point3d const *end,
	real_point3d *out)
{
	real_vector3d delta, offset;
	real length_squared;

	ai_path_halo2_vector_between(start, end, &delta);
	length_squared = delta.i * delta.i + delta.j * delta.j + delta.k * delta.k;
	if (length_squared > 0.0f)
	{
		real fraction;

		ai_path_halo2_vector_between(repeller, start, &offset);
		fraction = (offset.j * delta.j + offset.k * delta.k + offset.i * delta.i) / length_squared;
		if (fraction < 0.0f || fraction > 1.0f)
			*out = *end;
		else
		{
			out->x = delta.i * fraction + start->x;
			out->y = delta.j * fraction + start->y;
			out->z = delta.k * fraction + start->z;
		}
	}
	else
		*out = *start;
}

/* K path_segment_cost_modifier (@retail 0x272810) */
static real ai_path_halo2_segment_cost_modifier(struct ai_path_halo2_search const *state,
	struct path_node_position_halo2 const *start, real_point3d const *end, real *distance_out)
{
	struct ai_path_halo2_source const *input = &state->source;
	real weight = 0.0f, distance = FLT_MAX, length_squared, distance_squared;
	real_point3d local_end, local_repeller, sample_point;
	real_vector3d delta;

	ai_path_halo2_node_from_world(start->binding_index, end, TRUE, &local_end);
	ai_path_halo2_node_from_world(start->binding_index, &input->repeller_point, TRUE, &local_repeller);
	ai_path_halo2_vector_between(&start->point, &local_end, &delta);
	length_squared = delta.k * delta.k + delta.i * delta.i + delta.j * delta.j;
	if (length_squared > 0.0f)
	{
		real_vector3d offset;
		real fraction;

		ai_path_halo2_vector_between(&local_repeller, &start->point, &offset);
		fraction = ai_path_halo2_dot3(&offset, &delta) / length_squared;
		if (fraction < 0.0f || fraction > 1.0f)
			sample_point = local_end;
		else
		{
			sample_point.x = delta.i * fraction + start->point.x;
			sample_point.y = delta.j * fraction + start->point.y;
			sample_point.z = delta.k * fraction + start->point.z;
		}
	}
	else
		sample_point = start->point;
	ai_path_halo2_vector_between(&local_repeller, &sample_point, &delta);
	distance_squared = ai_path_halo2_dot3(&delta, &delta);
	if (input->repeller_radius * input->repeller_radius > distance_squared)
	{
		distance = (real)sqrt(distance_squared);
		weight = (1.0f - distance / input->repeller_radius) * input->repeller_weight;
	}
	*distance_out = distance;
	return weight;
}

/* K path_search_seed (@retail 0x2713f0) */
static boolean ai_path_halo2_search_seed(struct ai_path_halo2_search *state)
{
	struct ai_path_halo2_source *input = &state->source;
	real distance = 0.0f;
	long quantized_cost = 0;

	if (!state->pathfinding)
		return FALSE;
	if (input->start_sector_index < 0 || input->start_sector_index >= state->pathfinding->sector_count ||
		!(input->point.point.z > AI_PATH_HALO2_MINIMUM_START_HEIGHT))
		return FALSE;
	if (state->destination_valid)
	{
		distance = ai_path_halo2_point_distance(&input->point, &state->destination);
		quantized_cost = (long)(distance * AI_PATH_HALO2_COST_QUANTIZATION_SCALE);
	}
	if (quantized_cost < AI_PATH_HALO2_QUANTIZED_COST_LIMIT)
	{
		struct pathfinding_sector_halo2 const *sector = &state->pathfinding->sectors[input->start_sector_index];
		short index = state->node_count++;
		struct ai_path_halo2_node *node = &state->nodes[index];

		node->parent = NONE;
		node->child = NONE;
		node->previous_sector_index = NONE;
		node->sector_index = input->start_sector_index;
		node->entry_point = input->point;
		node->entry_distance = 0.0f;
		node->path_distance = 0.0f;
		node->repeller_distance = FLT_MAX;
		node->cost = 0.0f;
		node->estimated_cost = distance;
		node->quantized_cost = (short)quantized_cost;
		node->depth = 0;
		node->blocks_same_kind = (sector->flags >> PATHFINDING_SECTOR_HALO2_BLOCKS_SAME_KIND_BIT) & 1;
		node->is_wall_sector = (sector->flags & AI_PATH_HALO2_SECTOR_WALL_MASK) != 0;
		node->uses_entry_position = FALSE;
		node->target.type = NONE;
		node->target.index = NONE;
		if (state->destination_valid)
		{
			state->closest_node_index = index;
			state->closest_distance = distance;
			state->closest_point = input->point;
			state->closest_estimated_cost = distance;
		}
		state->hash_table[(node->sector_index & AI_PATH_HALO2_HASH_BUCKET_MASK) * AI_PATH_HALO2_HASH_BUCKET_STRIDE] = index;
		ai_path_halo2_heap_push(state, index, (short)quantized_cost);
		return TRUE;
	}
	return FALSE;
}

/* K path_collect_outgoing_links (@retail 0x272020) */
static short ai_path_halo2_collect_outgoing_links(struct ai_path_halo2_data const *pathfinding,
	struct ai_path_halo2_node const *node, struct ai_path_halo2_link_view *links, struct ai_path_halo2_search const *state)
{
	struct pathfinding_sector_halo2 const *sectors = pathfinding->sectors;
	long sector_index = node->sector_index;
	short binding_index = node->entry_point.binding_index;
	short count = 0;
	long stored_link_index = sectors[sector_index].first_link_index;

	if (pathfinding->link_count > 0 && stored_link_index != NONE)
	{
		do
		{
			struct pathfinding_link_halo2 const *stored_link;

			if (count >= AI_PATH_HALO2_MAXIMUM_OUTGOING_LINKS || stored_link_index < 0 || stored_link_index >= pathfinding->link_count)
				break;
			stored_link = &pathfinding->links[stored_link_index];
			if (state->settings.flags & (1 << stored_link->type))
			{
				switch (stored_link->type)
				{
				case _pathfinding_halo2_link_edge:
				{
					long edge_index = stored_link->u.edge.index;
					struct pathfinding_edge_halo2 const *edge = &pathfinding->edges[edge_index];
					unsigned short next_sector_index = edge->sector_indices[sector_index != edge->sector_indices[1]];

					if (next_sector_index != (unsigned short)NONE)
					{
						struct ai_path_halo2_link_view *link = &links[count];
						real_point3d const *first_vertex = &pathfinding->vertices[edge->vertices[0]];
						real_point3d const *second_vertex = &pathfinding->vertices[edge->vertices[1]];

						link->sector_index = next_sector_index;
						link->target.index = edge_index;
						link->target.type = NONE;
						link->sector_flags = (short)sectors[next_sector_index].flags;
						link->point.point = *first_vertex;
						link->point.binding_index = binding_index;
						ai_path_halo2_vector_between(first_vertex, second_vertex, &link->vector);
						link->requires_clearance = (edge->flags >> PATHFINDING_EDGE_HALO2_REQUIRES_CLEARANCE_BIT) & 1;
						link->is_stored_link = TRUE;
						link->uses_entry_position = FALSE;
						++count;
					}
					break;
				}
				case _pathfinding_halo2_link_jump:
				case _pathfinding_halo2_link_perch_jump:
				{
					unsigned short next_sector_index = stored_link->v.jump.jump_destination_sector;
					short sector_flags;
					real_point3d const *link_point, *link_end;
					struct ai_path_halo2_link_view *link;

					if (!state->settings.skips_jump_mask_overlap_test &&
						(state->settings.jump_type_mask & stored_link->v.jump.jump_type_mask) <= 0)
						break;
					if (next_sector_index == (unsigned short)NONE)
						break;
					sector_flags = (short)sectors[next_sector_index].flags;
					if (node->is_wall_sector)
					{
						real_vector3d delta;

						ai_path_halo2_vector_between(&pathfinding->vertices[stored_link->u.vertices[0]], &node->entry_point.point, &delta);
						if (ai_path_halo2_dot3(&delta, &delta) > AI_PATH_HALO2_ENTRY_PROXIMITY_SQUARED)
							break;
					}
					/* (ours: a jump between two bindings waits on the ballistic test) */
					if (!(stored_link->v.jump.transition_flags & AI_PATH_HALO2_SKIP_JUMP_FEASIBILITY_FLAG) &&
						stored_link->v.jump.source_binding_index != stored_link->v.jump.destination_binding_index)
						break;
					link_point = &pathfinding->vertices[stored_link->u.vertices[2]];
					link_end = &pathfinding->vertices[stored_link->u.vertices[3]];
					link = &links[count];
					link->target.type = stored_link->type;
					link->target.index = stored_link_index;
					link->sector_index = next_sector_index;
					link->requires_clearance = TRUE;
					link->is_stored_link = TRUE;
					link->sector_flags = sector_flags | PATHFINDING_SECTOR_HALO2_WALKABLE_FLAG;
					link->point.point = *link_point;
					link->point.binding_index = stored_link->v.jump.destination_binding_index;
					link->uses_entry_position = stored_link->type == _pathfinding_halo2_link_perch_jump;
					ai_path_halo2_vector_between(link_point, link_end, &link->vector);
					++count;
					break;
				}
				case _pathfinding_halo2_link_vertical:
				{
					unsigned short next_sector_index = stored_link->u.move.destination_sector;
					real_point3d const *point;
					struct ai_path_halo2_link_view *link;

					if (next_sector_index == (unsigned short)NONE)
						break;
					point = &pathfinding->vertices[stored_link->u.move.first_vertex];
					if (stored_link->u.move.vertical_mode == _pathfinding_halo2_vertical_near_entry ||
						stored_link->u.move.vertical_mode == _pathfinding_halo2_vertical_exit)
					{
						real dx = node->entry_point.point.x - point->x;
						real dy = node->entry_point.point.y - point->y;

						if (dy * dy + dx * dx > AI_PATH_HALO2_ENTRY_PROXIMITY_SQUARED)
							break;
					}
					link = &links[count];
					link->target.index = stored_link_index;
					link->target.type = _pathfinding_halo2_link_vertical;
					link->sector_index = next_sector_index;
					link->sector_flags = (short)(sectors[link->sector_index].flags | PATHFINDING_SECTOR_HALO2_WALKABLE_FLAG);
					link->point.point = *point;
					link->point.binding_index = binding_index;
					link->vector.i = link->vector.j = link->vector.k = 0.0f;
					link->requires_clearance = TRUE;
					link->is_stored_link = TRUE;
					link->uses_entry_position = stored_link->u.move.vertical_mode == _pathfinding_halo2_vertical_distinct_entry;
					++count;
					break;
				}
				case _pathfinding_halo2_link_climb:
				{
					unsigned short next_sector_index = stored_link->u.move.destination_sector;
					long marker_flags = state->settings.marker_flags;
					unsigned char flags = stored_link->v.jump.transition_flags;
					struct ai_path_halo2_link_view *link;

					if (next_sector_index == (unsigned short)NONE)
						break;
					if (!(((marker_flags & AI_PATH_HALO2_CLIMB_MARKER_0_FLAG) && (flags & AI_PATH_HALO2_CLIMB_LINK_0_FLAG)) ||
						((marker_flags & AI_PATH_HALO2_CLIMB_MARKER_1_FLAG) && (flags & AI_PATH_HALO2_CLIMB_LINK_1_FLAG)) ||
						((marker_flags & AI_PATH_HALO2_CLIMB_MARKER_2_FLAG) && (flags & AI_PATH_HALO2_CLIMB_LINK_2_FLAG))))
						break;
					link = &links[count];
					link->target.index = stored_link_index;
					link->target.type = _pathfinding_halo2_link_climb;
					link->sector_index = next_sector_index;
					link->sector_flags = (short)sectors[link->sector_index].flags;
					link->point.point = pathfinding->vertices[stored_link->u.move.second_vertex];
					link->point.binding_index = binding_index;
					link->vector.i = link->vector.j = link->vector.k = 0.0f;
					link->requires_clearance = TRUE;
					link->is_stored_link = TRUE;
					link->uses_entry_position = FALSE;
					++count;
					break;
				}
				}
			}
			stored_link_index = stored_link->next;
		}
		while (stored_link_index != NONE);
	}
	if ((sectors[sector_index].flags & PATHFINDING_SECTOR_HALO2_WALKABLE_FLAG) || (count == 0 && node->parent == NONE))
	{
		long edge_index = sectors[sector_index].first_edge;
		long steps = 0;

		do
		{
			struct pathfinding_edge_halo2 const *edge;
			boolean on_second_side;
			long next_sector_index;

			if (edge_index < 0 || edge_index >= pathfinding->edge_count || ++steps > AI_PATH_HALO2_EDGE_ITERATOR_MAXIMUM_STEPS)
				break;
			edge = &pathfinding->edges[edge_index];
			on_second_side = sector_index == edge->sector_indices[1];
			next_sector_index = edge->sector_indices[!on_second_side];
			if (next_sector_index != NONE && next_sector_index != PATHFINDING_HALO2_INVALID_INDEX)
			{
				struct ai_path_halo2_link_view *link = &links[count];
				real_point3d const *first_vertex = &pathfinding->vertices[edge->vertices[0]];
				real_point3d const *second_vertex = &pathfinding->vertices[edge->vertices[1]];

				link->target.index = edge_index;
				link->sector_index = next_sector_index;
				link->target.type = NONE;
				link->sector_flags = (short)sectors[next_sector_index].flags;
				link->requires_clearance = (edge->flags >> PATHFINDING_EDGE_HALO2_REQUIRES_CLEARANCE_BIT) & 1;
				link->is_stored_link = FALSE;
				link->uses_entry_position = FALSE;
				link->point.point = *first_vertex;
				link->point.binding_index = binding_index;
				ai_path_halo2_vector_between(first_vertex, second_vertex, &link->vector);
				++count;
			}
			if (count >= AI_PATH_HALO2_MAXIMUM_OUTGOING_LINKS)
				break;
			edge_index = edge->next_edges[on_second_side];
		}
		while (edge_index != sectors[sector_index].first_edge);
	}
	return count;
}

/* K path_node_matches_link */
static boolean ai_path_halo2_node_matches_link(struct ai_path_halo2_node const *candidate, struct ai_path_halo2_link_view const *link)
{
	real dx, dy, dz;

	if (candidate->sector_index != link->sector_index)
		return FALSE;
	if (!candidate->uses_entry_position && !link->uses_entry_position)
		return TRUE;
	dx = candidate->entry_point.point.x - link->point.point.x;
	dy = candidate->entry_point.point.y - link->point.point.y;
	dz = candidate->entry_point.point.z - link->point.point.z;
	return !(dx * dx + dz * dz + dy * dy > AI_PATH_HALO2_ENTRY_PROXIMITY_SQUARED);
}

/* K path_link_child_node */
static short ai_path_halo2_link_child_node(struct ai_path_halo2_search *state, struct ai_path_halo2_link_view const *link,
	long quantized_cost)
{
	short hash = (short)((link->sector_index & AI_PATH_HALO2_HASH_BUCKET_MASK) * AI_PATH_HALO2_HASH_BUCKET_STRIDE);
	short next = state->hash_table[hash], result = NONE;

	while (next != NONE)
	{
		struct ai_path_halo2_node const *candidate = &state->nodes[next];

		if (ai_path_halo2_node_matches_link(candidate, link))
		{
			if (quantized_cost < candidate->quantized_cost && candidate->heap_index != NONE)
				result = next;
			return result;
		}
		hash = (short)((hash + 1) & AI_PATH_HALO2_HASH_TABLE_MASK);
		next = state->hash_table[hash];
	}
	if (state->node_count < AI_PATH_HALO2_SEARCH_MAXIMUM_NODES)
	{
		result = state->node_count++;
		state->hash_table[hash] = result;
		state->nodes[result].heap_index = NONE;
		state->nodes[result].child = NONE;
	}
	return result;
}

/* K path_expand_open_nodes (@retail 0x271630) */
static boolean ai_path_halo2_expand_open_nodes(struct ai_path_halo2_search *state)
{
	struct ai_path_halo2_source const *input = &state->source;
	struct ai_path_halo2_link_exclusions const *exclusions = &state->link_exclusions;
	real radius = AI_PATH_HALO2_MINIMUM_CLEARANCE_RADIUS > input->radius ? AI_PATH_HALO2_MINIMUM_CLEARANCE_RADIUS : input->radius;
	real link_penalty = input->link_penalty;
	static struct ai_path_halo2_link_view links[AI_PATH_HALO2_MAXIMUM_OUTGOING_LINKS + 1];
	short index;

	while ((index = ai_path_halo2_heap_pop(state)) != NONE)
	{
		struct ai_path_halo2_node *node = &state->nodes[index];
		short count, i;

		if (state->destination_valid)
		{
			real limit;

			if (node->sector_index == state->destination_sector_index)
			{
				state->closest_node_index = index;
				state->closest_distance = 0.0f;
				state->closest_point = state->destination;
				break;
			}
			limit = AI_PATH_HALO2_SEARCH_CUTOFF_MINIMUM_DISTANCE > state->closest_distance ?
				AI_PATH_HALO2_SEARCH_CUTOFF_MINIMUM_DISTANCE : state->closest_distance;
			if (node->estimated_cost > limit * AI_PATH_HALO2_SEARCH_CUTOFF_SCALE + state->closest_estimated_cost)
				break;
		}
		count = ai_path_halo2_collect_outgoing_links(state->pathfinding, node, links, state);
		for (i = 0; i < count; ++i)
		{
			struct ai_path_halo2_link_view *link = &links[i];
			boolean blocked = FALSE;
			real length_squared, distance, entry_distance, path_distance, repeller_distance, entry_cost, cost, estimated_cost;
			real destination_distance = 0.0f;
			long quantized_cost;
			struct path_node_position_halo2 point;
			short child_index;
			struct ai_path_halo2_node *child;

			if (link->sector_index == node->previous_sector_index && !link->uses_entry_position && !node->uses_entry_position)
				continue;
			if (!(link->sector_flags & PATHFINDING_SECTOR_HALO2_WALKABLE_FLAG) ||
				(node->blocks_same_kind && (link->sector_flags & PATHFINDING_SECTOR_HALO2_BLOCKS_SAME_KIND_FLAG)))
				continue;
			if (state->link_exclusions.exclusion_mask > 0)
			{
				short j;

				for (j = 0; j < exclusions->saved_link_count && j < AI_PATH_HALO2_SAVED_LINK_COUNT; ++j)
				{
					if ((exclusions->exclusion_mask & (1 << j)) && link->target.type == exclusions->saved_links[j].type &&
						link->target.index == exclusions->saved_links[j].index)
					{
						blocked = TRUE;
						break;
					}
				}
			}
			if (blocked || (!input->can_cross_broken_surfaces && (link->sector_flags & PATHFINDING_SECTOR_HALO2_BREAKABLE_FLAG) &&
				ai_path_halo2_sector_has_broken_surface(state->pathfinding, &state->pathfinding->sectors[link->sector_index])))
				continue;
			length_squared = ai_path_halo2_dot3(&link->vector, &link->vector);
			if (link->requires_clearance && !link->is_stored_link && (radius * 2.0f) * (radius * 2.0f) > length_squared)
				continue;
			point.point.x = link->vector.i * 0.5f + link->point.point.x;
			point.point.y = link->vector.j * 0.5f + link->point.point.y;
			point.point.z = link->vector.k * 0.5f + link->point.point.z;
			point.binding_index = link->point.binding_index;
			point.unknown0e[0] = point.unknown0e[1] = 0;
			if (state->destination_valid && length_squared > AI_PATH_HALO2_LINK_PROJECTION_MINIMUM_LENGTH_SQUARED &&
				length_squared > (radius * 2.0f) * (radius * 2.0f))
			{
				real length = (real)sqrt(length_squared);
				real_vector3d to_destination;
				real fraction, margin;

				ai_path_halo2_point_vector_between(&link->point, &state->destination, &to_destination);
				fraction = ai_path_halo2_dot3(&link->vector, &to_destination) / ai_path_halo2_dot3(&link->vector, &link->vector);
				margin = radius / length;
				if (margin > fraction)
					fraction = margin;
				else if (fraction > 1.0f - margin)
					fraction = 1.0f - margin;
				point.point.x = link->vector.i * fraction + link->point.point.x;
				point.point.y = link->vector.j * fraction + link->point.point.y;
				point.point.z = link->vector.k * fraction + link->point.point.z;
			}
			distance = ai_path_halo2_point_distance(&node->entry_point, &point);
			entry_distance = distance;
			path_distance = distance + node->path_distance;
			if (input->repeller_valid)
			{
				real weight = ai_path_halo2_segment_cost_modifier(state, &node->entry_point, &point.point, &repeller_distance);

				entry_cost = (weight + 1.0f) * entry_distance;
				repeller_distance = node->repeller_distance > repeller_distance ? repeller_distance : node->repeller_distance;
			}
			else
			{
				repeller_distance = 0.0f;
				entry_cost = entry_distance;
			}
			if (link_penalty > 0.0f && link->target.type != NONE)
			{
				switch (link->target.type)
				{
				case _pathfinding_halo2_link_jump:
				case _pathfinding_halo2_link_vertical:
				case _pathfinding_halo2_link_climb:
				case _pathfinding_halo2_link_perch_jump:
					entry_cost += link_penalty;
					break;
				}
			}
			cost = node->cost + entry_cost;
			estimated_cost = cost;
			if (state->destination_valid)
			{
				destination_distance = ai_path_halo2_point_distance(&point, &state->destination);
				estimated_cost = destination_distance + cost;
			}
			quantized_cost = (long)(estimated_cost * AI_PATH_HALO2_COST_QUANTIZATION_SCALE);
			if (quantized_cost >= AI_PATH_HALO2_QUANTIZED_COST_LIMIT ||
				(input->distance_limit_valid && path_distance > input->distance_limit))
				continue;
			child_index = ai_path_halo2_link_child_node(state, link, quantized_cost);
			if (child_index == NONE)
				continue;
			child = &state->nodes[child_index];
			child->parent = index;
			child->previous_sector_index = node->sector_index;
			child->sector_index = link->sector_index;
			child->entry_point = point;
			child->entry_distance = entry_distance;
			child->repeller_distance = repeller_distance;
			child->path_distance = path_distance;
			child->cost = cost;
			child->estimated_cost = estimated_cost;
			child->quantized_cost = (short)quantized_cost;
			child->blocks_same_kind = ((unsigned long)(unsigned short)link->sector_flags >> PATHFINDING_SECTOR_HALO2_BLOCKS_SAME_KIND_BIT) & 1;
			child->is_wall_sector = (link->sector_flags & AI_PATH_HALO2_SECTOR_WALL_MASK) > 0;
			child->uses_entry_position = link->uses_entry_position;
			child->target = link->target;
			switch (child->target.type)
			{
			case _pathfinding_halo2_link_jump:
			case _pathfinding_halo2_link_climb:
			case _pathfinding_halo2_link_perch_jump:
				child->depth = node->depth + AI_PATH_HALO2_TRANSITION_STEPS;
				break;
			case _pathfinding_halo2_link_vertical:
				child->depth = state->pathfinding->links[child->target.index].u.move.vertical_mode ==
					_pathfinding_halo2_vertical_with_endpoints ? node->depth + AI_PATH_HALO2_TRANSITION_STEPS : node->depth + 1;
				break;
			default:
				child->depth = node->depth + 1;
				break;
			}
			if (child->heap_index == NONE)
				ai_path_halo2_heap_push(state, child_index, (short)quantized_cost);
			else
			{
				state->heap[child->heap_index].cost = (short)quantized_cost;
				ai_path_halo2_heap_sift_up(state, child->heap_index);
			}
			if (state->destination_valid && state->destination_radius > 0.0f && state->closest_distance > destination_distance)
			{
				state->closest_node_index = child_index;
				state->closest_distance = destination_distance;
				state->closest_point = child->entry_point;
				state->closest_estimated_cost = estimated_cost;
			}
		}
	}
	if (state->destination_valid)
		return state->destination_radius >= state->closest_distance;
	return TRUE;
}

/* K path_reconstruct_steps (@retail 0x270d90) */
static short ai_path_halo2_reconstruct_steps(struct ai_path_halo2_search *state,
	struct path_node_position_halo2 const *path_destination, short node_index, short maximum_steps,
	struct actor_path_entry_halo2 *steps, boolean *complete_out, short *link_count_out,
	struct ai_path_halo2_link_target *links, short maximum_links)
{
	struct ai_path_halo2_source const *input = &state->source;
	long edge_indices[AI_PATH_HALO2_RECONSTRUCTED_MAXIMUM_STEPS];
	short child_index = NONE, link_count = 0, count = 0, index, i;
	struct ai_path_halo2_node *child = NULL, *node = &state->nodes[node_index];
	boolean complete = TRUE;
	real margin;

	index = node->depth + 1 < maximum_steps ? node->depth + 1 : maximum_steps;
	for (i = 0; i < index; i++)
	{
		edge_indices[i] = NONE;
		memset(&steps[i], 0, sizeof(steps[i]));
		steps[i].type = NONE;
		steps[i].link_index = NONE;
		steps[i].unused_step_value = 0;
	}
	while (node_index != NONE)
	{
		node = &state->nodes[node_index];
		if (link_count < maximum_links)
		{
			struct ai_path_halo2_data const *pathfinding = state->pathfinding;
			boolean can_exclude = FALSE;

			if (node->target.type != NONE)
				can_exclude = TRUE;
			else if (node->target.index >= 0 && node->target.index < pathfinding->edge_count)
				can_exclude = ((unsigned long)(signed char)(pathfinding->edges[node->target.index].flags & 0xFF) >>
					PATHFINDING_EDGE_HALO2_REQUIRES_CLEARANCE_BIT) & 1;
			if (can_exclude)
				links[link_count++] = node->target;
		}
		if (node->depth >= maximum_steps)
			complete = FALSE;
		else
		{
			boolean needs_transition = FALSE;

			if (count == 0)
				count = node->depth + 1;
			steps[node->depth].sector_index = node->sector_index;
			if (child_index == NONE)
				steps[node->depth].point = *path_destination;
			else
			{
				steps[node->depth].point = child->entry_point;
				if (child->target.type == NONE)
					edge_indices[node->depth] = child->target.index;
			}
			if (node->target.type == _pathfinding_halo2_link_vertical &&
				state->pathfinding->links[node->target.index].u.move.vertical_mode == _pathfinding_halo2_vertical_with_endpoints)
				needs_transition = TRUE;
			if ((node->target.type == _pathfinding_halo2_link_jump || node->target.type == _pathfinding_halo2_link_perch_jump ||
				node->target.type == _pathfinding_halo2_link_climb || needs_transition) && node->depth > 0)
			{
				struct ai_path_halo2_node *parent = &state->nodes[node->parent];

				steps[node->depth - 1].type = node->target.type;
				steps[node->depth - 1].link_index = (short)node->target.index;
				ai_path_halo2_build_transition_endpoints(&node->entry_point, state, node->target.index, &parent->entry_point,
					parent->sector_index, &parent->sector_index, &steps[node->depth - 1].point,
					&steps[node->depth - 1].sector_index);
			}
			else if (node->target.type == _pathfinding_halo2_link_vertical && node->depth > 0)
			{
				steps[node->depth - 1].type = node->target.type;
				steps[node->depth - 1].link_index = (short)node->target.index;
			}
		}
		child_index = node_index;
		child = node;
		node_index = node->parent;
	}
	margin = input->radius * AI_PATH_HALO2_EDGE_CLEARANCE_RADIUS_SCALE;
	for (index = 0; index < count; index++)
	{
		long edge_index = edge_indices[index];

		if (edge_index >= 0 && edge_index < state->pathfinding->edge_count && edge_index != (unsigned short)NONE)
		{
			struct path_node_position_halo2 const *previous_point = index > 0 ? &steps[index - 1].point : &input->point;
			struct pathfinding_edge_halo2 const *edge = &state->pathfinding->edges[edge_index];
			struct path_node_position_halo2 *point = &steps[index].point;
			real_point3d const *first_vertex = &state->pathfinding->vertices[edge->vertices[0]];
			real_point3d const *second_vertex = &state->pathfinding->vertices[edge->vertices[1]];
			real_vector3d edge_vector, offset;
			real length;

			ai_path_halo2_vector_between(first_vertex, second_vertex, &edge_vector);
			ai_path_halo2_vector_between(first_vertex, &previous_point->point, &offset);
			length = ai_path_halo2_normalize3(&edge_vector);
			if (length > margin * 2.0f)
			{
				real projection = ai_path_halo2_dot3(&offset, &edge_vector);

				if (margin > projection)
					projection = margin;
				else if (projection > length - margin)
					projection = length - margin;
				ai_path_halo2_point_along(first_vertex, &edge_vector, projection, &point->point);
			}
			if (ai_path_halo2_distance_squared_from(&input->point, point) > AI_PATH_HALO2_MAXIMUM_STEP_DISTANCE_SQUARED &&
				index < count - 1)
			{
				count = index + 1;
				complete = FALSE;
			}
		}
	}
	if (complete_out)
		*complete_out = complete;
	if (link_count_out)
		*link_count_out = link_count;
	return count;
}

/* ---------- public code */

void ai_path_halo2_world_position(
	struct path_node_position_halo2 const *point,
	real_point3d *out)
{
	/* K path_point_get_world_position (@retail 0x210850) */
	if (point->binding_index != NONE)
	{
		if (!ai_path_halo2_node_to_world(point->binding_index, &point->point, TRUE, out))
			*out = point->point;
	}
	else
		*out = point->point;
}

long ai_path_halo2_sector_count(
	void)
{
	struct ai_path_halo2_data const *data = ai_path_halo2_get_current();

	return data ? data->sector_count : 0;
}

struct ai_path_halo2_search *ai_path_halo2_scratch_get(
	void)
{
	long i;

	/* K ai_scratch_buffer_get */
	for (i = 0; i < 2; i++)
	{
		if (!ai_path_halo2_scratch_used[i])
		{
			ai_path_halo2_scratch_used[i] = TRUE;
			return &ai_path_halo2_scratch[i];
		}
	}
	return NULL;
}

void ai_path_halo2_scratch_release(
	struct ai_path_halo2_search *search)
{
	long i;

	for (i = 0; i < 2; i++)
	{
		if (search == &ai_path_halo2_scratch[i])
			ai_path_halo2_scratch_used[i] = FALSE;
	}
}

short ai_path_halo2_search_node_count(
	struct ai_path_halo2_search const *search)
{
	return search ? search->node_count : 0;
}

void ai_path_halo2_source_initialize(
	struct ai_path_halo2_source *source,
	real radius,
	boolean can_cross_broken_surfaces,
	long object_index,
	real link_penalty)
{
	/* K path_source_initialize (path.h) */
	memset(source, 0, sizeof(*source));
	source->radius = radius;
	source->can_cross_broken_surfaces = can_cross_broken_surfaces;
	source->object_index = object_index;
	source->ignored_object_index = NONE;
	source->link_penalty = link_penalty;
}

void ai_path_halo2_source_assign_origin(
	struct ai_path_halo2_source *source,
	struct path_node_position_halo2 const *point,
	long sector_index)
{
	/* K path_source_assign_origin (@retail 0x270590) */
	source->has_point = TRUE;
	source->point = *point;
	source->start_sector_index = sector_index;
}

void ai_path_halo2_source_set_repeller(
	struct ai_path_halo2_source *source,
	real_point3d const *point,
	real radius,
	long object_index,
	real weight,
	boolean avoids_repeller)
{
	/* K path_source_set_repeller (@retail 0x2705c0) */
	source->repeller_valid = TRUE;
	source->repeller_point = *point;
	source->repeller_object_index = object_index;
	source->repeller_radius = radius;
	source->repeller_weight = weight;
	source->avoids_repeller = avoids_repeller;
}

void ai_path_halo2_search_initialize(
	struct ai_path_halo2_search *state,
	struct ai_path_halo2_link_exclusions const *link_exclusions,
	struct ai_path_halo2_settings const *settings,
	struct ai_path_halo2_source const *source)
{
	/* K path_search_initialize (path_search_heap.cpp @retail 0x271300) */
	state->destination_valid = FALSE;
	state->closest_node_index = NONE;
	state->node_count = 0;
	state->heap_count = 0;
	if (link_exclusions)
		state->link_exclusions = *link_exclusions;
	else
		memset(&state->link_exclusions, 0, sizeof(state->link_exclusions));
	state->pathfinding = ai_path_halo2_get_current();
	state->source = *source;
	state->forces_obstacle_avoidance = FALSE;
	if (settings)
		state->settings = *settings;
	else
		memset(&state->settings, 0, sizeof(state->settings));
}

void ai_path_halo2_set_destination(
	struct ai_path_halo2_search *state,
	struct path_node_position_halo2 const *point,
	long sector_index,
	real radius)
{
	/* K path_set_destination (@retail 0x2713c0) */
	state->destination_valid = TRUE;
	state->destination = *point;
	state->destination_sector_index = sector_index;
	state->destination_radius = radius;
}

boolean ai_path_halo2_search_run(
	struct ai_path_halo2_search *state)
{
	/* K path_search_run (@retail 0x2715a0) */
	boolean result = FALSE;

	state->node_count = 0;
	state->heap_count = AI_PATH_HALO2_HEAP_ROOT;
	memset(state->hash_table, 0xFF, sizeof(state->hash_table));
	state->closest_node_index = NONE;
	state->closest_distance = FLT_MAX;
	state->closest_estimated_cost = FLT_MAX;
	if (ai_path_halo2_search_seed(state))
		result = ai_path_halo2_expand_open_nodes(state);
	/* (ours) the log's counts */
	ai_halo2_statistics()->path_searches++;
	ai_halo2_statistics()->path_search_nodes += state->node_count;
	if (result)
		ai_halo2_statistics()->path_searches_found++;
	if (!result)
	{
		if (state->link_exclusions.exclusion_mask == 0)
			state->link_exclusions.exclusion_mask = AI_PATH_HALO2_LAST_EXCLUSION_MASK;
		else if (++state->link_exclusions.exclusion_mask > AI_PATH_HALO2_LAST_EXCLUSION_MASK)
			state->link_exclusions.exclusion_mask = 0;
	}
	return result;
}

struct ai_path_halo2_link_exclusions const *ai_path_halo2_search_exclusions(
	struct ai_path_halo2_search const *state)
{
	return &state->link_exclusions;
}

boolean ai_path_halo2_estimate_distance(
	struct ai_path_halo2_search *state,
	long sector_index,
	struct path_node_position_halo2 const *target,
	real *distance,
	real *repeller_distance,
	real_vector3d *direction)
{
	/* K path_estimate_distance (@retail 0x270750) */
	short index = ai_path_halo2_find_search_node(state, sector_index);

	if (index != NONE)
	{
		struct ai_path_halo2_node *node = &state->nodes[index];
		real path_distance = ai_path_halo2_point_distance(&node->entry_point, target) + node->path_distance;
		real closest_distance = 0.0f;

		if (state->source.repeller_valid)
		{
			real_point3d start, end, sample;
			real_vector3d delta;

			ai_path_halo2_world_position(&node->entry_point, &start);
			ai_path_halo2_world_position(target, &end);
			ai_path_halo2_repeller_sample_segment(&state->source.repeller_point, &start, &end, &sample);
			ai_path_halo2_vector_between(&state->source.repeller_point, &sample, &delta);
			closest_distance = (real)sqrt(delta.j * delta.j + delta.i * delta.i + delta.k * delta.k);
			if (closest_distance > node->repeller_distance)
				closest_distance = node->repeller_distance;
		}
		if (repeller_distance)
			*repeller_distance = closest_distance;
		*distance = path_distance;
		if (direction)
		{
			short child = NONE, current = index;
			real lookahead = 0.0f;
			struct path_node_position_halo2 const *end;

			do
			{
				node = &state->nodes[current];
				node->child = child;
				child = current;
				current = node->parent;
			}
			while (current != NONE);
			current = child;
			while (current != NONE && lookahead < AI_PATH_HALO2_DIRECTION_LOOKAHEAD_DISTANCE)
			{
				node = &state->nodes[current];
				current = node->child;
				lookahead += node->entry_distance;
			}
			end = current == NONE ? target : &node->entry_point;
			ai_path_halo2_point_vector_between(&state->source.point, end, direction);
			ai_path_halo2_normalize3(direction);
		}
		return TRUE;
	}
	if (repeller_distance)
		*repeller_distance = FLT_MAX;
	if (direction)
		direction->i = direction->j = direction->k = 0.0f;
	*distance = FLT_MAX;
	return FALSE;
}

boolean ai_path_halo2_finalize_actor_route(
	long actor_index,
	struct ai_path_halo2_search *state)
{
	/* K path_finalize_actor_route (@retail 0x270930). (The obstacle detours
	are ours until they come: see the notes at the top) */
	struct actor_halo2 *actor = actor_index != NONE ? actor_halo2_get(actor_index) : NULL;
	struct ai_path_halo2_link_exclusions exclusions = state->link_exclusions;
	struct path_node_position_halo2 path_destination;
	long path_destination_sector_index = NONE;
	real path_destination_gap = 0.0f;
	short index = NONE;

	if (!actor)
		return FALSE;
	actor->has_valid_path = FALSE;
	actor->is_goal_obstructed[0] = FALSE;
	memset(&path_destination, 0, sizeof(path_destination));
	if (!state->destination_valid || !state->pathfinding)
	{
		memcpy(&actor->path_exclusion_mask, &exclusions, sizeof(exclusions));
		return FALSE;
	}
	index = ai_path_halo2_find_search_node(state, state->destination_sector_index);
	if (index != NONE)
	{
		path_destination = state->destination;
		path_destination_sector_index = state->destination_sector_index;
		path_destination_gap = 0.0f;
	}
	else if (state->destination_radius > state->closest_distance)
	{
		index = state->closest_node_index;
		path_destination = state->closest_point;
		path_destination_sector_index = state->nodes[index].sector_index;
		path_destination_gap = state->closest_distance;
	}
	if (index != NONE)
	{
		static struct actor_path_entry_halo2 reconstructed[AI_PATH_HALO2_RECONSTRUCTED_MAXIMUM_STEPS];
		struct actor_path_entry_halo2 simplified[AI_HALO2_ACTOR_PATH_STEP_COUNT + 1];
		struct ai_path_halo2_link_target links[AI_PATH_HALO2_MAXIMUM_COLLECTED_LINKS];
		short smoothed_count = 0, final_count, link_count = 0, raw_count;
		boolean complete = TRUE;

		raw_count = ai_path_halo2_reconstruct_steps(state, &path_destination, index, AI_PATH_HALO2_RECONSTRUCTED_MAXIMUM_STEPS,
			reconstructed, &complete, &link_count, links, AI_PATH_HALO2_MAXIMUM_COLLECTED_LINKS);
		ai_path_halo2_smooth_steps(state, raw_count, reconstructed, &smoothed_count, simplified, &complete);
		/* (ours) the smoothed steps as they are, as K gives an actor that
		ignores obstacles (K avoidance_build_path_steps comes with the
		detours) */
		final_count = smoothed_count > AI_HALO2_ACTOR_PATH_STEP_COUNT ? AI_HALO2_ACTOR_PATH_STEP_COUNT : smoothed_count;
		if (!actor->ignores_obstacles)
		{
			actor->blocking_object_index = NONE;
			actor->obstacle_action = NONE;
		}
		if (exclusions.exclusion_mask == 0)
		{
			if (link_count > 0)
				exclusions.saved_links[0] = links[0];
			if (link_count > 1)
				exclusions.saved_links[1] = links[link_count - 1];
			if (link_count > 2)
				exclusions.saved_links[2] = links[link_count / 2];
			exclusions.saved_link_count = link_count < 0 ? 0 :
				link_count > AI_PATH_HALO2_SAVED_LINK_COUNT ? AI_PATH_HALO2_SAVED_LINK_COUNT : link_count;
		}
		actor->is_path_complete = complete;
		actor->path_count = (signed char)final_count;
		actor->has_valid_path = TRUE;
		actor->path_index = 0;
		actor->path_start = state->source.point;
		memcpy(actor->path, simplified, final_count * sizeof(*simplified));
		actor->path_destination = path_destination;
		actor->path_destination_sector_index = path_destination_sector_index;
		actor->path_destination_gap = path_destination_gap;
		if (actor->is_path_complete)
		{
			if (actor->path_count > 0)
			{
				actor->path_destination = actor->path[actor->path_count - 1].point;
				actor->path_destination_sector_index = actor->path[actor->path_count - 1].sector_index;
			}
			else
			{
				actor->path_destination = state->source.point;
				actor->path_destination_sector_index = state->source.start_sector_index;
			}
			actor->path_destination_gap = ai_path_halo2_point_distance(&actor->path_destination, &state->destination);
		}
	}
	memcpy(&actor->path_exclusion_mask, &exclusions, sizeof(exclusions));
	if (actor->has_valid_path)
	{
		/* (ours) the log's counts */
		ai_halo2_statistics()->path_routes++;
		ai_halo2_statistics()->path_route_steps += actor->path_count;
		if (!actor->is_path_complete)
			ai_halo2_statistics()->path_routes_incomplete++;
		ai_movement_halo2_note_route(actor_index, actor->is_path_complete);
	}
	return actor->has_valid_path;
}

void ai_path_halo2_update_actor_location(
	long actor_index)
{
	/* K actor_update_path_location (ai_path_locations.cpp @retail 0x26c180) */
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	if (!actor || actor->has_cached_location)
		return;
	actor->path_location_point.point = actor->position;
	actor->has_cached_location = TRUE;
	actor->path_location_point.binding_index = NONE;
	actor->path_location_sector_index = NONE;
	if (actor->flying)
		object_halo2_world_position(actor->vehicle_index != NONE ? actor->vehicle_index : actor->unit_index,
			&actor->path_location_point.point);
	else if (actor->vehicle_index != NONE)
		ai_path_halo2_find_root_ground_point(actor->vehicle_index, &actor->path_location_sector_index, &actor->path_location_point);
	else if (actor->unit_index != NONE && ai_path_halo2_can_update_root_location(actor->unit_index))
		ai_path_halo2_find_root_ground_point(actor->unit_index, &actor->path_location_sector_index, &actor->path_location_point);
}

boolean ai_path_halo2_actor_can_update_location(
	long actor_index)
{
	/* K actor_can_update_path_location (@retail 0x26c120) */
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct object_halo2_header *header;

	if (!actor || actor->flying || actor->vehicle_index != NONE || actor->unit_index == NONE)
		return TRUE;
	header = object_halo2_header_get(actor->unit_index);
	if (header && header->type == _object_halo2_biped)
		return ai_path_halo2_biped_can_update_ground_location(actor->unit_index);
	return TRUE;
}

void ai_path_halo2_target_location(
	long object_index,
	struct ai_observation_halo2 *observation)
{
	/* K path_get_target_location (ai_path_locations.cpp @retail 0x26c240),
	with K actor_get_for_object (actor_object_lookup.cpp) for units.
	(Creatures' actors come with the swarms) */
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	long actor_index = NONE;

	if (header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
		actor_index = unit_halo2_get(object_index) ? unit_halo2_get(object_index)->actor_index : NONE;
	if (actor_index != NONE && actor_halo2_get(actor_index))
	{
		struct actor_halo2 *actor = actor_halo2_get(actor_index);

		ai_path_halo2_update_actor_location(actor_index);
		observation->sector_index = actor->path_location_sector_index;
		observation->path_position = actor->path_location_point;
	}
	else if (observation->vehicle_index != NONE)
		ai_path_halo2_find_root_ground_point(observation->vehicle_index, &observation->sector_index, &observation->path_position);
	else
		ai_path_halo2_find_root_ground_point(object_index, &observation->sector_index, &observation->path_position);
}

void ai_path_halo2_prop_update_location(
	long prop_ref_index)
{
	/* K prop_update_path_location (@retail 0x26c2d0) */
	struct ai_prop_reference_halo2 *prop_ref = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_observation_halo2 *observation = prop_ref ? ai_actors_halo2_observe(prop_ref_index) : NULL;

	if (!observation)
		return;
	if (prop_ref->state >= _prop_halo2_perceived && prop_ref->state <= _prop_halo2_just_lost)
	{
		if (ai_path_halo2_can_update_root_location(prop_ref->object_index) || !observation->is_path_location_valid)
		{
			ai_path_halo2_target_location(prop_ref->object_index, observation);
			observation->is_path_location_valid = TRUE;
		}
	}
	else if (!observation->is_path_location_valid)
	{
		real_vector3d up = { 0.0f, 0.0f, 1.0f };

		observation->sector_index = ai_path_halo2_get_current() ?
			ai_path_halo2_probe_ground_along_axis(&up, &observation->position, &observation->path_position) : NONE;
		observation->is_path_location_valid = TRUE;
	}
}

void ai_path_halo2_build_settings(
	long actor_index,
	struct ai_path_halo2_settings *settings)
{
	/* K actor_build_path_settings (actor_path_settings.cpp @retail 0x1f9240).
	(Command scripts' styles come with the scripts; drivers with the
	vehicles) */
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_definition_halo2 *character = actor ? tag_get(CHARACTER_HALO2_GROUP_TAG, actor->character_index) : NULL;
	struct ai_style_halo2 *style = character && character->style_tag_index != NONE ?
		tag_get(STYLE_HALO2_GROUP_TAG, character->style_tag_index) : NULL;
	struct character_movement_halo2 *movement;

	memset(settings, 0, sizeof(*settings));
	if (!actor)
		return;
	if (style)
	{
		long const *mask = TAG_BLOCK_HALO2_GET(&style->path_link_masks, 0, long);

		settings->flags = style->path_link_masks.count > 0 && mask ? *mask << AI_PATH_HALO2_LINK_MASK_SHIFT : 0;
	}
	else
		settings->flags = AI_PATH_HALO2_DEFAULT_LINK_MASK;
	if (actor->squad_index != NONE)
	{
		struct scenario_order_halo2 *order = ai_squads_halo2_order(squad_halo2_get(actor->squad_index));

		if (order)
		{
			struct tag_block_halo2 const *masks = NULL;

			if (order->path_link_masks.count > 0)
				masks = &order->path_link_masks;
			else
			{
				struct ai_style_halo2 *order_style = ai_squads_halo2_actor_style(actor_index);

				if (order_style && order_style->path_link_masks.count > 0)
					masks = &order_style->path_link_masks;
			}
			if (masks)
			{
				long const *mask = TAG_BLOCK_HALO2_GET(masks, 0, long);

				if (mask)
					settings->flags &= *mask << AI_PATH_HALO2_LINK_MASK_SHIFT;
			}
		}
	}
	settings->flags |= AI_PATH_HALO2_EDGE_LINK_FLAG;
	movement = character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, movement_settings),
		sizeof(struct character_movement_halo2), 0);
	if (actor->is_driver)
		settings->jump_type_mask = AI_PATH_HALO2_DRIVER_JUMP_MASK;
	else if (movement)
	{
		if (movement->jump_height_class > 0)
		{
			settings->jump_type_mask = (1 << (movement->jump_height_class > AI_PATH_HALO2_JUMP_HEIGHT_COUNT ?
				AI_PATH_HALO2_JUMP_HEIGHT_COUNT : movement->jump_height_class)) - 1;
			if (movement->jump_height_class >= AI_PATH_HALO2_FIRST_UNRESTRICTED_JUMP_CLASS)
				settings->skips_jump_mask_overlap_test = TRUE;
		}
		settings->marker_flags = movement->marker_flags;
		settings->max_ignore_priority = movement->max_ignore_priority;
		settings->max_smash_priority = movement->max_smash_priority;
		settings->min_jump_priority = movement->min_jump_priority;
		settings->max_jump_priority = movement->max_jump_priority;
	}
	settings->transition_object_index = actor->transition_object_index;
}

void ai_path_halo2_initialize_actor_source(
	long actor_index,
	struct ai_path_halo2_source *source)
{
	/* K actor_initialize_path_source (actor_path_planning.cpp @retail
	0x1f90f0). (Drivers come with the vehicles) */
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_movement_halo2 *movement = character_halo2_block(actor->character_index,
		offsetof(struct character_definition_halo2, movement_settings), sizeof(struct character_movement_halo2), 0);
	real radius = movement ? movement->radius : 0.0f;
	real link_penalty = actor->alert_state >= AI_PATH_HALO2_ALERT_FAST_NOTICE &&
		actor->threat_level >= AI_PATH_HALO2_THREAT_POSITION_CHECKED ?
		AI_PATH_HALO2_THREATENED_LINK_PENALTY : AI_PATH_HALO2_NORMAL_LINK_PENALTY;

	ai_path_halo2_source_initialize(source, radius, actor->can_cross_broken_surfaces[0], actor->unit_index, link_penalty);
	if (actor->flying)
	{
		struct path_node_position_halo2 point;

		memset(&point, 0, sizeof(point));
		point.point = actor->position;
		point.binding_index = NONE;
		ai_path_halo2_source_assign_origin(source, &point, NONE);
	}
	else
	{
		ai_path_halo2_update_actor_location(actor_index);
		ai_path_halo2_source_assign_origin(source, &actor->path_location_point, actor->path_location_sector_index);
	}
}

void ai_path_halo2_bind_objects_to_bsp(
	short bsp_index)
{
	/* K path_bind_objects_to_bsp (pathfinding_object_owners.cpp @retail
	0x295e60): the scenery, then the machines. (The clusters' record of
	each comes with the partitions' refresh) */
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	long pass;

	if (!headers || !headers->valid)
		return;
	for (pass = 0; pass < 2; pass++)
	{
		long object_index;

		for (object_index = data_halo2_next_index(headers, NONE); object_index != NONE;
			object_index = data_halo2_next_index(headers, object_index))
		{
			struct object_halo2_header *header = object_halo2_header_get(object_index);

			if (!header)
				continue;
			if (pass == 0 && header->type == _object_halo2_scenery)
				scenery_halo2_bind_to_bsp(object_index, bsp_index);
			else if (pass == 1 && header->type == _object_halo2_machine)
				machine_halo2_bind_to_bsp(object_index, bsp_index);
		}
	}
}

void ai_path_halo2_rebuild_node_bindings(
	void)
{
	/* K path_rebuild_node_bindings (@retail 0x210280). (Ours: the objects'
	order, not the placements'; the level gives each node its own binding) */
	struct ai_path_halo2_node_binding *bindings = ai_path_halo2_bindings();
	struct ai_path_halo2_data const *pathfinding = ai_path_halo2_get_current();
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	long i, pass;

	if (!bindings)
		return;
	for (i = 0; i < AI_PATH_HALO2_NODE_BINDING_COUNT; i++)
		bindings[i].object_index = NONE;
	if (!pathfinding || !headers || !headers->valid)
		return;
	for (pass = 0; pass < 2; pass++)
	{
		long object_index;

		for (object_index = data_halo2_next_index(headers, NONE); object_index != NONE;
			object_index = data_halo2_next_index(headers, object_index))
		{
			struct object_halo2_header *header = object_halo2_header_get(object_index);

			if (header && header->type == (pass == 0 ? _object_halo2_scenery : _object_halo2_machine))
				ai_path_halo2_bind_object_nodes(pathfinding, object_index);
		}
	}
}

void ai_path_halo2_points_vector(
	struct path_node_position_halo2 const *first,
	struct path_node_position_halo2 const *second,
	real_vector3d *out)
{
	ai_path_halo2_point_vector_between(first, second, out);
}

boolean ai_path_halo2_node_vector(
	short binding_index,
	real_vector3d const *in,
	boolean to_world,
	real_vector3d *out)
{
	real_point3d vector = { in->i, in->j, in->k };
	boolean result = to_world ? ai_path_halo2_node_to_world(binding_index, &vector, FALSE, &vector) :
		ai_path_halo2_node_from_world(binding_index, &vector, FALSE, &vector);

	out->i = vector.x;
	out->j = vector.y;
	out->k = vector.z;
	return result;
}

boolean ai_path_halo2_trace_along_sectors(
	long sector_index,
	real_point3d const *origin,
	real_vector3d const *direction,
	real distance,
	real *distance_out)
{
	struct ai_path_halo2_trace trace;

	ai_path_halo2_trace_sectors(ai_path_halo2_get_current(), origin, sector_index, NONE, direction, distance, NULL, &trace);
	*distance_out = trace.distance;
	return trace.blocked;
}

boolean ai_path_halo2_trace_to_sector(
	long sector_index,
	real_point3d const *origin,
	real_vector3d const *direction,
	real distance,
	real *distance_out,
	long *sector_out)
{
	struct ai_path_halo2_trace trace;

	ai_path_halo2_trace_sectors(ai_path_halo2_get_current(), origin, sector_index, NONE, direction, distance, NULL, &trace);
	*distance_out = trace.distance;
	*sector_out = trace.sector_index;
	return trace.blocked;
}

/* K pathfinding_get_edge_normal (firing_position_geometry.cpp @retail
0x29d740) */
static boolean ai_path_halo2_edge_normal(struct ai_path_halo2_data const *pathfinding, long edge_index,
	real_vector3d *normal)
{
	struct pathfinding_edge_halo2 const *edge = &pathfinding->edges[edge_index];
	real_point3d const *end = &pathfinding->vertices[edge->vertices[1]];
	real_point3d const *start = &pathfinding->vertices[edge->vertices[0]];

	normal->i = end->y - start->y;
	normal->j = 0.0f - (end->x - start->x);
	normal->k = 0.0f;
	return ai_path_halo2_normalize3(normal) > 0.0f;
}

boolean ai_path_halo2_find_cover_corner(
	long sector_index,
	short binding_index,
	real_point3d const *position,
	real_vector3d const *direction,
	real_point3d *point,
	real_vector3d *normal,
	short *side)
{
	/* the 0.35-unit trace of K firing_position_score_cover_edges
	(firing_position_scoring.cpp @retail 0x25e430), which must end on a
	cover edge, then K firing_position_find_cover_corner
	(firing_position_geometry.cpp @retail 0x29d7b0) */
	struct ai_path_halo2_data const *pathfinding = ai_path_halo2_get_current();
	struct ai_path_halo2_trace trace;
	struct pathfinding_edge_halo2 const *edge;
	real_vector3d edge_normal, local_direction, delta, offset, toward_start;
	real_point3d const *first;
	real length, distance_along_edge;
	boolean result = FALSE, check_start, check_end;

	*side = AI_PATH_HALO2_COVER_SIDE_NONE;
	if (!pathfinding)
		return FALSE;
	if (!ai_path_halo2_trace_sectors(pathfinding, position, sector_index, NONE, direction,
			AI_PATH_HALO2_COVER_TRACE_DISTANCE, NULL, &trace) ||
		!trace.blocked || trace.edge_index < 0 || trace.edge_index >= pathfinding->edge_count ||
		!((pathfinding->edges[trace.edge_index].flags >> 8) & AI_PATH_HALO2_EDGE_COVER_FLAG))
		return FALSE;
	if (!ai_path_halo2_edge_normal(pathfinding, trace.edge_index, &edge_normal))
		return FALSE;
	ai_path_halo2_node_from_world(binding_index, (real_point3d const *)direction, FALSE, (real_point3d *)&local_direction);
	if (0.0f > edge_normal.i * local_direction.i + edge_normal.j * local_direction.j + edge_normal.k * local_direction.k)
		return FALSE;
	*normal = edge_normal;
	edge = &pathfinding->edges[trace.edge_index];
	first = &pathfinding->vertices[edge->vertices[0]];
	delta.i = pathfinding->vertices[edge->vertices[1]].x - first->x;
	delta.j = pathfinding->vertices[edge->vertices[1]].y - first->y;
	delta.k = pathfinding->vertices[edge->vertices[1]].z - first->z;
	length = ai_path_halo2_normalize3(&delta);
	if (!(length > 0.0f))
		return FALSE;
	offset.i = position->x - first->x;
	offset.j = position->y - first->y;
	offset.k = position->z - first->z;
	distance_along_edge = offset.i * delta.i + offset.j * delta.j + offset.k * delta.k;
	if (0.0f > distance_along_edge)
		distance_along_edge = 0.0f;
	else if (distance_along_edge > length)
		distance_along_edge = length;
	/* the horizontal tangent points back toward the first vertex */
	toward_start.i = edge_normal.j;
	toward_start.j = 0.0f - edge_normal.i;
	toward_start.k = edge_normal.k;
	check_start = toward_start.i * local_direction.i + toward_start.j * local_direction.j +
		toward_start.k * local_direction.k > 0.0f;
	check_end = !check_start;
	if (check_start && AI_PATH_HALO2_COVER_CORNER_DISTANCE_LIMIT > distance_along_edge &&
		((edge->flags >> 8) & AI_PATH_HALO2_EDGE_CORNER_START_FLAG))
	{
		result = TRUE;
		distance_along_edge = 0.0f;
		*side = AI_PATH_HALO2_COVER_SIDE_START;
	}
	if (check_end)
	{
		if (AI_PATH_HALO2_COVER_CORNER_DISTANCE_LIMIT > length - distance_along_edge &&
			((edge->flags >> 8) & AI_PATH_HALO2_EDGE_CORNER_END_FLAG))
		{
			result = TRUE;
			distance_along_edge = length;
		}
		if (result)
			*side = AI_PATH_HALO2_COVER_SIDE_END;
	}
	point->x = delta.i * distance_along_edge + first->x;
	point->y = delta.j * distance_along_edge + first->y;
	point->z = delta.k * distance_along_edge + first->z;
	return result;
}

long ai_path_halo2_binding_count(
	void)
{
	struct ai_path_halo2_node_binding *bindings = ai_path_halo2_bindings();
	long i, count = 0;

	for (i = 0; bindings && i < AI_PATH_HALO2_NODE_BINDING_COUNT; i++)
	{
		if (bindings[i].object_index != NONE)
			count++;
	}
	return count;
}

#endif
