/*
COLLISION_BSP_HALO2.H

Halo 2's line traces through the collision BSPs (kind 1, beside Halo 1's
collision_bsp.c): the first surface a segment crosses in one BSP, and a
line through the loaded structure and its placed instances.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/physics/collision_bsp_queries.cpp, collision_bsp2d.cpp,
collision_queries.cpp, collision_cluster_trace.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __COLLISION_BSP_HALO2_H
#define __COLLISION_BSP_HALO2_H
#pragma once

#ifdef HALO_HALO2

struct collision_bsp_halo2;

/* ---------- constants */

/* K collision_flags.h e_collision_query_flags, the ones the traces here read */
enum
{
	COLLISION_HALO2_LEVEL_FLAG = 1 << 0,
	COLLISION_HALO2_FOG_PLANES_FLAG = 1 << 1,
	COLLISION_HALO2_INSTANCES_FLAG = 1 << 2,
	COLLISION_HALO2_WITH_OBJECTS_FLAG = 1 << 3,
	/* the object types, bit 4 on in the types' order (K k_collision_biped_bit) */
	COLLISION_HALO2_FIRST_OBJECT_TYPE_BIT = 4,
	COLLISION_HALO2_BIPED_FLAG = 1 << 4,
	COLLISION_HALO2_VEHICLE_FLAG = 1 << 5,
	COLLISION_HALO2_WEAPON_FLAG = 1 << 6,
	COLLISION_HALO2_EQUIPMENT_FLAG = 1 << 7,
	COLLISION_HALO2_GARBAGE_FLAG = 1 << 8,
	COLLISION_HALO2_PROJECTILE_FLAG = 1 << 9,
	COLLISION_HALO2_SCENERY_FLAG = 1 << 10,
	COLLISION_HALO2_MACHINE_FLAG = 1 << 11,
	COLLISION_HALO2_CONTROL_FLAG = 1 << 12,
	COLLISION_HALO2_LIGHT_FIXTURE_FLAG = 1 << 13,
	COLLISION_HALO2_SOUND_SCENERY_FLAG = 1 << 14,
	COLLISION_HALO2_CRATE_FLAG = 1 << 15,
	COLLISION_HALO2_CREATURE_FLAG = 1 << 16,
	/* K k_collision_object_types_mask: the 13 types' bits */
	COLLISION_HALO2_OBJECT_TYPES_MASK = 0x1FFF0,
	COLLISION_HALO2_SKIP_CHILDREN_FLAG = 1 << 17,
	COLLISION_HALO2_REQUIRE_PATHFINDING_FLAG = 1 << 18,
	COLLISION_HALO2_SKIP_EXCLUDED_FLAG = 1 << 19,
	COLLISION_HALO2_SKIP_DEPLETED_BIPEDS_FLAG = 1 << 20,
	COLLISION_HALO2_SKIP_CRATES_EXCLUDED_FROM_DAMAGE_FLAG = 1 << 21,
	COLLISION_HALO2_SKIP_BIPEDS_WITH_DEFINITION_BIT_SET_FLAG = 1 << 22,
	COLLISION_HALO2_ENTERING_SOLID_FLAG = 1 << 23,
	COLLISION_HALO2_LEAVING_SOLID_FLAG = 1 << 24,
	COLLISION_HALO2_SKIP_TWO_SIDED_FLAG = 1 << 25,
	COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG = 1 << 26,
	COLLISION_HALO2_SKIP_BREAKABLE_FLAG = 1 << 27,
	COLLISION_HALO2_ANY_HIT_FLAG = 1 << 28,
	COLLISION_HALO2_ADJUST_HIT_POINT_FLAG = 1 << 29,
	COLLISION_HALO2_REQUIRE_LIGHTMAP_FLAG = 1 << 30,

	/* K k_collision_level_geometry_mask and the two lightmap masks */
	COLLISION_HALO2_LEVEL_GEOMETRY_MASK = COLLISION_HALO2_LEVEL_FLAG | COLLISION_HALO2_INSTANCES_FLAG |
		COLLISION_HALO2_ENTERING_SOLID_FLAG,
	COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK = COLLISION_HALO2_LEVEL_GEOMETRY_MASK |
		COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG,
	/* K k_collision_geometry_any_hit_mask, k_collision_clear_position_mask */
	COLLISION_HALO2_GEOMETRY_ANY_HIT_MASK = COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK |
		COLLISION_HALO2_ANY_HIT_FLAG,
	COLLISION_HALO2_CLEAR_POSITION_MASK = COLLISION_HALO2_GEOMETRY_ANY_HIT_MASK | COLLISION_HALO2_WITH_OBJECTS_FLAG |
		COLLISION_HALO2_SCENERY_FLAG,
	COLLISION_HALO2_LIGHTMAP_SCENERY_MACHINES_MASK = COLLISION_HALO2_LEVEL_GEOMETRY_MASK |
		COLLISION_HALO2_WITH_OBJECTS_FLAG | COLLISION_HALO2_SCENERY_FLAG | COLLISION_HALO2_MACHINE_FLAG |
		COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG,
	COLLISION_HALO2_LIGHTMAP_OBJECTS_MASK = COLLISION_HALO2_LEVEL_GEOMETRY_MASK | COLLISION_HALO2_WITH_OBJECTS_FLAG |
		COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG | COLLISION_HALO2_REQUIRE_LIGHTMAP_FLAG,
	/* K collision_flags.h: the masks of the queries over objects */
	COLLISION_HALO2_GEOMETRY_AND_OBJECTS_MASK = COLLISION_HALO2_LEVEL_GEOMETRY_MASK | COLLISION_HALO2_WITH_OBJECTS_FLAG,
	COLLISION_HALO2_SCENERY_MACHINES_CRATES_MASK = COLLISION_HALO2_SCENERY_FLAG | COLLISION_HALO2_MACHINE_FLAG |
		COLLISION_HALO2_CRATE_FLAG,
	COLLISION_HALO2_CAMERA_OBSTRUCTION_MASK = COLLISION_HALO2_GEOMETRY_AND_OBJECTS_MASK |
		COLLISION_HALO2_SCENERY_MACHINES_CRATES_MASK,
	COLLISION_HALO2_EYE_POSITION_MASK = COLLISION_HALO2_CAMERA_OBSTRUCTION_MASK | COLLISION_HALO2_VEHICLE_FLAG |
		COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG,
	COLLISION_HALO2_SHOT_MASK = COLLISION_HALO2_GEOMETRY_AND_OBJECTS_MASK | COLLISION_HALO2_FOG_PLANES_FLAG |
		COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG | COLLISION_HALO2_ADJUST_HIT_POINT_FLAG,
	COLLISION_HALO2_ITEM_PLACEMENT_MASK = COLLISION_HALO2_CAMERA_OBSTRUCTION_MASK | COLLISION_HALO2_CONTROL_FLAG |
		COLLISION_HALO2_SKIP_DEPLETED_BIPEDS_FLAG | COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG |
		COLLISION_HALO2_ADJUST_HIT_POINT_FLAG,
	COLLISION_HALO2_DAMAGE_MASK = COLLISION_HALO2_EYE_POSITION_MASK | COLLISION_HALO2_SKIP_CRATES_EXCLUDED_FROM_DAMAGE_FLAG,
	COLLISION_HALO2_PROJECTILE_OBJECTS_MASK = COLLISION_HALO2_WITH_OBJECTS_FLAG | COLLISION_HALO2_ENTERING_SOLID_FLAG |
		COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG,
};

/* K e_collision_hit_type */
enum
{
	_collision_halo2_hit_nothing = 0,
	_collision_halo2_hit_level = 1,
	_collision_halo2_hit_fog_plane = 2,
	_collision_halo2_hit_instance = 3,
	_collision_halo2_hit_object = 4,
};

/* K collision_flags.h: a surface's flags */
enum
{
	COLLISION_SURFACE_HALO2_TWO_SIDED_FLAG = 1,
	COLLISION_SURFACE_HALO2_SHOT_PASS_THROUGH_FLAG = 2,
	COLLISION_SURFACE_HALO2_BREAKABLE_FLAG = 8,
	COLLISION_SURFACE_HALO2_EXCLUDED_FLAG = 0x10,
};

/* K k_bsp3d_plane_is_reversed_flag, k_bsp3d_plane_index_mask */
#define COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG 0x8000
#define COLLISION_BSP_HALO2_PLANE_INDEX_MASK 0x7FFF

enum
{
	/* K k_collision_bsp_index_capacity */
	COLLISION_BSP_HALO2_LEAF_CAPACITY = 256,
};

/* ---------- structures */

/* K s_bsp_trace_result */
struct collision_bsp_halo2_trace
{
	real fraction;
	real_plane3d const *plane;
	long leaf_index;
	long surface_index;
	long plane_index; /* with COLLISION_BSP_HALO2_PLANE_REVERSED_FLAG, as a signed short */
	unsigned char surface_flags;
	unsigned char breakable_index;
	short material_index;
	long leaf_count;
	long leaf_indices[COLLISION_BSP_HALO2_LEAF_CAPACITY];
};

/* K s_collision_test_result, the fields the traces here fill */
struct collision_halo2_result
{
	long type; /* _collision_halo2_hit_* */
	real t;
	real_point3d point;
	real_plane3d plane;
	long leaf_index; /* the level's leaf, or the instance definition's */
	long surface_index;
	long plane_index;
	unsigned char surface_flags;
	unsigned char breakable_index;
	short bsp_material_index;
	short material_type; /* the global material (K material_type), NONE without one */
	long geometry_instance_index;
	long struck_object_index;
	long start_leaf_index;
	long end_leaf_index;
	/* an object hit's model BSP (K bsp_key: node, BSP, permutation and
	region from the low byte up), its node and region */
	unsigned long bsp_key;
	short node_index;
	short region_index;
};

/* ---------- prototypes/COLLISION_BSP_HALO2.C */

/* K collision_bsp_trace_segment (@retail 0x1de630): the first accepted
crossing of the segment before maximum_fraction; test_flags are the
COLLISION_BSP_HALO2_TEST_* of K collision_flags_to_test_flags */
boolean collision_bsp_halo2_trace_segment(unsigned long test_flags, struct collision_bsp_halo2 const *bsp,
	struct collision_bsp_halo2_trace *result, real maximum_fraction, real_point3d const *start, real_vector3d const *offset);

/* K collision_trace_line (@retail 0x1697c0) through the loaded structure's
BSP, with COLLISION_HALO2_INSTANCES_FLAG its instances, and with
COLLISION_HALO2_WITH_OBJECTS_FLAG the objects of the clusters it crosses
(their collision models; no types named: every type). Ours: no fog planes
yet (the flag is read as not given). The first form ignores one object */
boolean collision_halo2_trace_line(unsigned long flags, real_point3d const *point, real_vector3d const *vector,
	long ignore_object_index, struct collision_halo2_result *result);
boolean collision_halo2_trace_line_ignoring(unsigned long flags, real_point3d const *point, real_vector3d const *vector,
	long ignore_object_index, long other_ignored_object_index, struct collision_halo2_result *result);

/* K collision_point_is_inside_solid (collision_queries.cpp @retail
0x168f40): outside the level's tree (no leaf) is solid; with
COLLISION_HALO2_INSTANCES_FLAG, inside an instance of the point's cluster
too, and with COLLISION_HALO2_WITH_OBJECTS_FLAG inside an object of the
types named (an empty mask is none). Ours: no fog planes yet */
boolean collision_halo2_point_is_inside_solid(unsigned long flags, real_point3d const *point,
	long ignore_object_index, long other_ignored_object_index);

/* K bsp3d_get_plane of a surface of the loaded structure (instance NONE) or
of one of its instances, in the world (K item_get_support_plane) */
boolean collision_halo2_surface_plane(long instance_index, long surface_index, real_plane3d *plane);

#endif

#endif
