/*
OBJECTS_HALO2.H

Halo 2's objects (kind 1, beside objects.c): the object system's row of
the subsystem table (main_halo2.c, row 27) and what it takes of the game
state, in the Xbox's order: the widgets and each widget type's pool, the
object types' own storage, the lights, the objects' array and memory, the
object globals, the scenario names' objects, and the two cluster
partitions. Halo 1's objects.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/object_lifecycle.cpp,
K/src/objects/object_type_linking.cpp, K/src/objects/devices.cpp,
K/src/effects/object_widgets.cpp, K/src/effects/flexible_chain.cpp,
K/src/effects/cloth_pool.cpp, K/src/effects/liquids.cpp,
K/src/rendering/dynamic_lights.cpp, K/include/objects/object_base_type.h,
K/include/objects/object_datum.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECTS_HALO2_H
#define __OBJECTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "structures/cluster_partitions_halo2.h"

/* ---------- constants */

enum
{
	/* K object_lifecycle.h, object_lifecycle.cpp, object_base_type.h */
	OBJECTS_HALO2_CAPACITY = 0x800,
	OBJECTS_HALO2_MEMORY_BYTES = 0x100000,
	OBJECTS_HALO2_SCENARIO_NAME_COUNT = 0x280,
	OBJECTS_HALO2_HEADER_SIZE = 0xC,
	OBJECTS_HALO2_GLOBALS_SIZE = 0x84,
	OBJECTS_HALO2_CLUSTER_RECORD_SIZE = 0x14,

	/* K object_widgets.cpp, flexible_chain.cpp, cloth_pool.cpp, liquids.cpp */
	OBJECTS_HALO2_WIDGET_CAPACITY = 0x40,
	OBJECTS_HALO2_WIDGET_SIZE = 0xC,
	OBJECTS_HALO2_ANTENNA_CAPACITY = 12,
	OBJECTS_HALO2_ANTENNA_SIZE = 0x2BC,
	OBJECTS_HALO2_CLOTH_CAPACITY = 8,
	OBJECTS_HALO2_CLOTH_SIZE = 0x1258,
	OBJECTS_HALO2_LIQUID_CAPACITY = 64,
	OBJECTS_HALO2_LIQUID_SIZE = 0x110,

	/* K devices.cpp, devices.h */
	OBJECTS_HALO2_DEVICE_GROUP_CAPACITY = 0x400,
	OBJECTS_HALO2_DEVICE_GROUP_SIZE = 0xC,

	/* K dynamic_lights.cpp, light_datum.h, hs_game_evaluators.h */
	OBJECTS_HALO2_LIGHT_CAPACITY = 350,
	OBJECTS_HALO2_LIGHT_SIZE = 0x110,
	OBJECTS_HALO2_LIGHT_GLOBALS_SIZE = 0xC,
};

/* ---------- structures */

/* K s_object_header_datum */
struct object_halo2_header
{
	short identifier;
	unsigned char flags;
	unsigned char type;          /* the object type (K e_object_kind) */
	short cluster_index;         /* NONE until placed */
	short size;                  /* bytes with the extra blocks and alignment */
	XPTR(void) object;
};

/* K s_light_globals */
struct objects_halo2_light_globals
{
	unsigned char is_switched_on;
	unsigned char pad01[3];
	long switch_start_time;
	unsigned char is_rendering_enabled;
	unsigned char pad09[3];
};

/* K e_object_kind: the types in the Xbox's order */
enum object_halo2_type
{
	_object_halo2_biped = 0,
	_object_halo2_vehicle,
	_object_halo2_weapon,
	_object_halo2_equipment,
	_object_halo2_garbage,
	_object_halo2_projectile,
	_object_halo2_scenery,
	_object_halo2_machine,
	_object_halo2_control,
	_object_halo2_light_fixture,
	_object_halo2_sound_scenery,
	_object_halo2_crate,
	_object_halo2_creature,
	OBJECT_HALO2_TYPE_COUNT
};

/* K object_kinds.h's masks */
#define OBJECT_HALO2_TYPE_BIT(type) (1UL << (type))
#define OBJECT_HALO2_UNIT_MASK (OBJECT_HALO2_TYPE_BIT(_object_halo2_biped) | OBJECT_HALO2_TYPE_BIT(_object_halo2_vehicle))
#define OBJECT_HALO2_ITEM_MASK (OBJECT_HALO2_TYPE_BIT(_object_halo2_weapon) | OBJECT_HALO2_TYPE_BIT(_object_halo2_equipment) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_garbage))
#define OBJECT_HALO2_DEVICE_MASK (OBJECT_HALO2_TYPE_BIT(_object_halo2_machine) | OBJECT_HALO2_TYPE_BIT(_object_halo2_control) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_light_fixture))

enum
{
	/* K object_lifecycle.h, object_datum.h */
	OBJECT_HALO2_HEADER_ACTIVE = 1,
	OBJECT_HALO2_HEADER_AWAKE = 2,
	OBJECT_HALO2_HEADER_LATE_UPDATE = 4,
	OBJECT_HALO2_HEADER_DEFERRED = 8,
	OBJECT_HALO2_HEADER_PENDING_DELETION = 0x10,
	OBJECT_HALO2_HEADER_IN_CLUSTERS = 0x40,
	OBJECT_HALO2_HEADER_HAS_PARENT = 0x80,
	_object_halo2_hidden_bit = 0,
	_object_halo2_removed_from_world_bit = 7,
	_object_halo2_always_active_bit = 1,
	_object_halo2_in_clusters_bit = 8,
	_object_halo2_outside_structure_bit = 18,
	_object_halo2_collision_exclusion_bit = 20, /* K object_datum.h */
	_object_halo2_all_clusters_bit = 21,
	_object_halo2_has_lightmap_models_bit = 31, /* K object_creation.cpp */
	_object_halo2_physics_active_bit = 6,
	_object_halo2_collidable_bit = 9,
	_object_halo2_mirrored_bit = 10,
	_object_halo2_animation_initialized_bit = 11, /* K object_creation.cpp */
	_object_halo2_shadow_disabled_bit = 16,
	_object_halo2_variant_child_bit = 26, /* K unit_object_type.h */
	_object_halo2_physics_at_rest_bit = 8,
	/* K s_object_common_datum vitality_flags */
	_object_halo2_body_depleted_bit = 2,
	OBJECT_HALO2_DATUM_SIZE = 0x12C,
	/* K placement_identifier.h */
	_object_halo2_source_with_origin_bsp = 0,
	_object_halo2_source_ignoring_origin_bsp = 1,
	_object_halo2_source_created_in_game = 2,
};

/* a size and an offset from the object's start; NONE for an empty block
(K s_object_block_reference) */
struct object_halo2_block
{
	short size;
	short offset;
};

/* the part every object starts with (K s_object_common_datum) */
struct object_halo2
{
	long definition_index;
	unsigned long object_flags;
	unsigned char unknown08[4];
	long next_sibling_index;
	long first_child_index;
	long parent_index;
	signed char attached_node_index;
	unsigned char ai_combat_flags;
	short scenario_placement_index;
	long next_garbage_index;
	long garbage_time;
	long emblem_settings;
	long leaf_index;
	short cluster_index;          /* (K s_location: the cluster, then the BSP) */
	short location_bsp_index;
	real_point3d bounds_center;
	real bounds_radius;
	real_point3d world_bounding_sphere_center;
	real world_bounding_sphere_radius;
	real_point3d dynamic_light_sphere_center;
	real dynamic_light_sphere_radius;
	long cluster_partition_index;
	real_point3d position;
	real_vector3d forward;
	real_vector3d up;
	real_vector3d linear_velocity;
	real_vector3d angular_velocity;
	real scale;
	long unique_id;
	short origin_bsp_index;
	unsigned char object_type;
	unsigned char placement_source;
	short name_index;
	unsigned char bsp_index;
	signed char map_item_index;
	unsigned char bsp_policy;
	signed char variant_index;
	unsigned char ai_flags;
	unsigned char awake_ticks;
	long physics_component_index;
	long platform_index;
	long last_active_time;
	unsigned short rigid_body_flags;
	short owner_team;
	long credited_player_index;
	long owner_object_index;
	long lighting_cache_index;
	short baked_lighting_index;
	unsigned char unknownd2[2];
	long replication_entity_index;
	unsigned char smoothing_flags;
	unsigned char unknownd9[3];
	long widget_head;
	short broken_constraint_mask;
	short loosened_constraint_mask;
	real maximum_body_vitality;
	real maximum_shield_vitality;
	real body_vitality;
	real shield_vitality;
	real recent_shield_damage;
	real recent_body_damage;
	real lingering_shield_damage;
	real lingering_body_damage;
	short shield_stun_ticks;
	short body_stun_ticks;
	unsigned char shield_damage_ticks;
	unsigned char body_damage_ticks;
	unsigned short vitality_flags;
	struct object_halo2_block previous_orientations;
	struct object_halo2_block orientations;
	struct object_halo2_block node_matrices;
	struct object_halo2_block region_permutations;
	struct object_halo2_block attachments;
	struct object_halo2_block region_states;
	struct object_halo2_block change_colors;
	struct object_halo2_block animation_state;
};

/* what each link from a cluster to an object stores: the type, the
collision flags (K collision_object_flags; 0 in the noncolliding
partition) and the world bounding sphere (K s_object_cluster_record) */
struct object_halo2_cluster_record
{
	short type;
	unsigned short flags;
	real_point3d center;
	real radius;
};

/* a walk over the objects of one cluster (K s_object_cluster_iterator) */
struct object_halo2_cluster_iterator
{
	long next;
};

/* a walk over the clusters of an object's root (K s_object_link_iterator) */
struct object_halo2_link_iterator
{
	struct cluster_partition_halo2 *owner;
	long index;
};

/* K s_object_search_marks (object_search_marks.h): a mark per object slot
(host memory in K too) */
struct objects_halo2_search_marks
{
	boolean active;
	unsigned char unknown_1[3];
	long stamp;
	long marks[OBJECTS_HALO2_CAPACITY];
};

enum
{
	/* K k_search_collidable_objects_flag, k_search_noncollidable_objects_flag */
	OBJECTS_HALO2_SEARCH_COLLIDABLE_FLAG = 1,
	OBJECTS_HALO2_SEARCH_NONCOLLIDABLE_FLAG = 2,
};

/* what creating an object is given (K s_object_placement_data): ours is
host memory, never saved, so only the fields creation reads are kept */
struct object_halo2_placement
{
	long tag_index;
	unsigned long flags;           /* K _placement_*_bit */
	long unique_id;
	short origin_bsp_index;        /* the placement identifier's last four bytes */
	signed char type;
	signed char source;            /* NONE: a new identifier */
	short scenario_placement_index;
	real_point3d position;
	real_vector3d forward;
	real_vector3d up;
	real_vector3d linear_velocity;
	real_vector3d angular_velocity;
	real scale;
	signed char bsp_policy;
	long model_variant_override;
	unsigned long hidden_region_mask; /* K: a region per bit that shows nothing */
	long tint_mask;
	real_rgb_color tint_colors[4];
	short owner_team;
	long owner_player_index;
	long owner_object_index;
	long emblem_settings;
	short broken_constraint_mask;
	short loosened_constraint_mask;
};

/* what the row keeps: the Xbox's globals of the same names (K
g_object_widgets, g_antennas, g_cloths, g_liquids, g_device_groups,
g_lights, g_light_globals, g_object_headers, g_object_memory,
g_object_globals, g_object_indices_by_name, the partitions) */
struct objects_halo2_globals
{
	struct data_halo2_array *widgets;
	struct data_halo2_array *antennas;
	struct data_halo2_array *cloths;
	struct data_halo2_array *liquids;
	struct data_halo2_array *device_groups;
	struct data_halo2_array *lights;
	struct objects_halo2_light_globals *light_globals;
	struct cluster_partition_halo2 light_partition;
	struct data_halo2_array *headers;
	struct loop_allocator_halo2 *memory;
	unsigned char *object_globals;
	long *indices_by_name;
	struct cluster_partition_halo2 colliding_partition;
	struct cluster_partition_halo2 noncolliding_partition;
};

extern struct objects_halo2_globals objects_halo2_globals;
/* K g_object_search_marks */
extern struct objects_halo2_search_marks objects_halo2_search_marks;

/* ---------- prototypes/OBJECTS_HALO2.C */

/* K objects_system_create (@retail 0xb67c0) */
void objects_halo2_system_create(void);
/* K objects_system_shut_down: the pointers dropped (the memory is the
game state's) */
void objects_halo2_system_dispose(void);
/* an object's common part, or NULL (K OBJECT_DATUM_AT / object_try_get) */
struct object_halo2 *object_halo2_get(long object_index);
struct object_halo2_header *object_halo2_header_get(long object_index);
/* K object_allocate (@retail 0xbc280): a header and size zeroed bytes in
the objects' memory; NONE without room */
long object_halo2_allocate(short size);
/* K object_free (@retail 0xbc300) */
void object_halo2_free(long object_index);
/* K object_memory_append (@retail 0xbc380): a zeroed block at the object's
end, its size and offset in the block reference at that offset */
boolean object_halo2_memory_append(long object_index, long block_offset, short size, long alignment_bits);
/* K object_placement_set_defaults (@retail 0xb7930), with no creator or
owner */
void object_halo2_placement_set_defaults(struct object_halo2_placement *placement, long tag_index);
/* K object_new_from_placement (@retail 0xb7b40); NONE on failure */
long object_halo2_new(struct object_halo2_placement *placement);
/* K object_claim_scenario_name (object_memory_and_update.cpp) */
void object_halo2_claim_scenario_name(long object_index, short name_index);
/* how many objects of each type there are (ours, for the tests and logs) */
void objects_halo2_count_by_type(long counts[OBJECT_HALO2_TYPE_COUNT]);

/* K bsp3d_find_leaf (structure_cluster_portals.cpp @retail 0x14a280): the
leaf of a collision BSP (the level's or an instance's) holding the point,
NONE in solid space */
struct collision_bsp_halo2;
long object_halo2_bsp3d_find_leaf(struct collision_bsp_halo2 const *bsp, real_point3d const *point);
/* K location_find_for_position (structure_location.cpp): the point's leaf
and cluster in the loaded section (NONE outside it, or with none loaded) */
void object_halo2_location_for_point(real_point3d const *point, long *leaf_index, short *cluster_index);
/* K object_add_to_clusters (object_attachment.cpp @retail 0xb8600): the
object located by its bounding sphere's centre (else its origin), linked to
the clusters the sphere reaches (every cluster with the all-clusters bit)
in its partition, and made active or not by the active clusters */
void object_halo2_add_to_clusters(long object_index);
/* K object_build_cluster_record (object_transforms.cpp @retail 0xb88e0) */
void object_halo2_build_cluster_record(long object_index, struct object_halo2_cluster_record *record);
/* K object_refresh_cluster_record (@retail 0xb8b70): a collidable
object's record in each of its clusters brought up to date */
void object_halo2_refresh_cluster_record(long object_index);
/* K object_update_bounding_sphere (object_attachment.cpp @retail 0xbdef0):
the bounds and the light sphere; a move of the cluster sphere past 0.1 or
any change of its radius renews the clusters. TRUE if that sphere changed */
boolean object_halo2_update_bounding_sphere(long object_index);
/* K cluster_first_collidable_object (@retail 0xb8940),
cluster_next_collidable_object (@retail 0xb89b0) and
cluster_first_noncollidable_object (@retail 0xb8a10): the objects of a
cluster and the records kept for them there; NONE at the end */
long object_halo2_cluster_first_collidable(long cluster_index, struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator);
long object_halo2_cluster_next_collidable(struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator);
long object_halo2_cluster_first_noncollidable(long cluster_index, struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator);
long object_halo2_cluster_next_noncollidable(struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator);
/* K object_cluster_walk_begin (object_cluster_walk.cpp @retail 0xb8a80)
and object_cluster_walk_advance (object_transforms.cpp @retail 0xb8b20):
the clusters of the object's root; NONE at the end */
short object_halo2_cluster_walk_begin(long object_index, struct object_halo2_link_iterator *iterator);
short object_halo2_cluster_walk_advance(struct object_halo2_link_iterator *iterator);
/* K objects_search_by_radius (object_transforms.cpp @retail 0xbb050): the
distinct objects of the partitions (OBJECTS_HALO2_SEARCH_*; 0: both) and
types (0: all) whose bounds touch the sphere, in the clusters it reaches
from location_cluster_index; the first past maximum_count ends it */
short objects_halo2_search_by_radius(long partition_mask, unsigned long type_mask, short location_cluster_index,
	real_point3d const *position, real radius, long *objects, short maximum_count);
/* K object_make_active (@retail, object_attachment.cpp) and its reverse */
void object_halo2_make_active(long object_index);
void object_halo2_make_inactive(long object_index);
/* K object_remove_from_clusters (object_attachment.cpp @retail 0xb87b0):
out of its partition's clusters (the callers make it inactive, as K's) */
void object_halo2_remove_from_clusters(long object_index);
/* K object_link_to_parent_node (@retail 0xb93b0) at the parent's root, and
K object_detach_from_parent (@retail 0xb9a90): the child out of the world
and into the parent's children, or back */
void object_halo2_attach(long parent_index, long child_index);
void object_halo2_detach(long object_index);
/* K object_link_to_parent_node (@retail 0xb93b0): the child on the
parent's node, keeping its pose in the world */
void object_halo2_link_to_parent_node(long parent_index, long child_index, short node_index);
/* K object_attach_by_markers (@retail 0xb8ee0): the child's marker (its
origin for a name of zero or NONE) on the parent's, on the parent marker's
node */
void object_halo2_attach_by_markers(long parent_index, long parent_marker_name, long child_index, long child_marker_name);
/* K object_set_position_and_axes (object_transforms.cpp @retail 0xb75a0):
moved and turned (NULL keeps the point, or both axes), the bodies
following, woken */
void object_halo2_set_position_and_axes(long object_index, real_point3d const *point, real_vector3d const *forward,
	real_vector3d const *up);
/* K object_move_by_marker (object_attachment.cpp @retail 0xb92d0): the
object turned and moved so its marker (a K s_object_marker) lies on the
target */
struct object_marker_halo2;
void object_halo2_move_by_marker(long object_index, struct object_marker_halo2 const *marker, real_matrix4x3 const *target);
/* K object_reset_for_teleport (object_attachment.cpp @retail 0xb73b0):
stopped, woken, its physics made again at its place */
void object_halo2_reset_for_teleport(long object_index);
/* K object_request_deletion (object_deletion.cpp @retail 0xb8540): freed
with its children at the end of the tick */
void object_halo2_request_deletion(long object_index);
/* K object_choose_tint_colors (object_base_type.cpp @retail 0xbe240): the
masked colors from colors, the others chosen from the definition's ranges */
void object_halo2_choose_tint_colors(long object_index, unsigned long color_mask, real_rgb_color const *colors);
/* K object_change_color_store (object_regions.cpp @retail 0xbacc0): the
base and current change color of the index; FALSE without it */
boolean object_halo2_change_color_store(long object_index, long tint_index, real_rgb_color const *color);
/* K object_get_tint_color (@retail 0xbad50): the current change color */
boolean object_halo2_get_tint_color(long object_index, long tint_index, real_rgb_color *color);
/* K object_get_world_position (@retail 0xb9dd0): the object's position in
the world, a child's through its parent's node */
void object_halo2_world_position(long object_index, real_point3d *position);

/* K object_get_root_location (object_queries.cpp @retail 0xba300): the
cluster of the object's root */
short object_halo2_root_cluster_index(long object_index);

/* K objects_enter_structure_bsp (@retail 0xb6bb0) and the leaving */
void objects_halo2_enter_structure_bsp(void);
void objects_halo2_leave_structure_bsp(void);
/* K object_set_physics_at_rest (object_attachment.cpp @retail 0xb9b90) */
void object_halo2_set_physics_at_rest(long object_index, boolean at_rest);
/* K object_wake_with_parents (simulation_entity_create.cpp) */
void object_halo2_wake(long object_index);
/* K object_request_late_update (@retail 0xbba20) */
void object_halo2_request_late_update(long object_index);
/* K object_apply_impulse (@retail 0xb7880) */
void object_halo2_apply_impulse(long object_index, long node_index, real_point3d const *point,
	real_vector3d const *velocity_change, real_vector3d const *spin);
/* the tick's object passes (K object_lifecycle.cpp): before physics (K
objects_run_tick_updates @retail 0xb6f10), after it (K
objects_update_after_physics), and the deferred ones (K objects_finish_tick
@retail 0xb7150) */
void objects_halo2_run_tick_updates(void);
void objects_halo2_update_after_physics(void);
void objects_halo2_finish_tick(void);
/* K objects_update_active_clusters (@retail 0xb6df0) */
void objects_halo2_update_active_clusters(unsigned long const *old_mask, unsigned long const *new_mask, long cluster_count);
struct collision_bsp_halo2;
/* the loaded section's collision BSP (K g_structure_collision_bsp), or NULL */
struct collision_bsp_halo2 const *objects_halo2_structure_collision_bsp(void);
/* the loaded section's cluster count (0: none loaded) */
long objects_halo2_structure_cluster_count(void);

/* K objects_system_begin_map (@retail 0xb69d0) and end_map (@retail 0xb6ab0) */
void objects_halo2_system_begin_map(void);
void objects_halo2_system_end_map(void);

#endif

#endif
