/*
OBJECTS_HALO2.C

Halo 2's objects (objects_halo2.h). Each function cites its original in
Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "memory/loop_allocator_halo2.h"
#include "objects/objects_halo2.h"
#include "saved games/game_state_halo2.h"
#include "main/main_halo2.h"
#include "cache/cache_files_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZEs) */
typedef char objects_halo2_header_size_check[sizeof(struct object_halo2_header) == OBJECTS_HALO2_HEADER_SIZE ? 1 : -1];
typedef char objects_halo2_datum_size_check[sizeof(struct object_halo2) == OBJECT_HALO2_DATUM_SIZE ? 1 : -1];
typedef char objects_halo2_position_check[offsetof(struct object_halo2, position) == 0x64 ? 1 : -1];
typedef char objects_halo2_unique_id_check[offsetof(struct object_halo2, unique_id) == 0xA4 ? 1 : -1];
typedef char objects_halo2_physics_check[offsetof(struct object_halo2, physics_component_index) == 0xB4 ? 1 : -1];
typedef char objects_halo2_smoothing_check[offsetof(struct object_halo2, smoothing_flags) == 0xD8 ? 1 : -1];
typedef char objects_halo2_blocks_check[offsetof(struct object_halo2, previous_orientations) == 0x10C ? 1 : -1];
typedef char objects_halo2_animation_check[offsetof(struct object_halo2, animation_state) == 0x128 ? 1 : -1];
typedef char objects_halo2_light_globals_size_check[
	sizeof(struct objects_halo2_light_globals) == OBJECTS_HALO2_LIGHT_GLOBALS_SIZE ? 1 : -1];

enum
{
	/* K object_creation.cpp */
	OBJECT_HALO2_INITIAL_AWAKE_TICKS = 6,
	OBJECT_HALO2_DAMAGE_TIMER_UNSET = 0xFF,
	OBJECT_HALO2_ORIENTATION_ALIGNMENT_BITS = 4,
	OBJECT_HALO2_DEVICE_KEEPS_ORIENTATIONS = 4,
	/* K's element sizes: s_object_attachment_slot, s_object_region_state,
	color3f x 2 per tint set, transform4x3f, the region permutation bytes
	(two bytes and an 8-byte choice), s_animation_node_orientation,
	s_animation_state */
	OBJECT_HALO2_ATTACHMENT_SIZE = 8,
	OBJECT_HALO2_REGION_STATE_SIZE = 8,
	OBJECT_HALO2_TINT_SET_SIZE = 2 * 0xC,
	OBJECT_HALO2_NODE_MATRIX_SIZE = 0x34,
	OBJECT_HALO2_REGION_PERMUTATION_SIZE = 2 + 8,
	OBJECT_HALO2_ORIENTATION_SIZE = 0x20,
	OBJECT_HALO2_ANIMATION_STATE_SIZE = 0x90,
	/* K k_physlib_component_maximum_count */
	OBJECT_HALO2_PHYSICS_COMPONENT_LIMIT = 512,
	/* K placement flags */
	_object_halo2_placement_mirrored_bit = 0,
	_object_halo2_placement_at_rest_bit = 3,
};

#define OBJECT_HALO2_PHYSICS_MASK (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_machine) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_crate) | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))
/* K k_object_skip_orientations_mask */
#define OBJECT_HALO2_SKIP_ORIENTATIONS_MASK (OBJECT_HALO2_TYPE_BIT(_object_halo2_projectile) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_scenery) | OBJECT_HALO2_DEVICE_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_sound_scenery))

/* each type's datum size (K's type tables: sizeof s_biped, s_vehicle, ...) */
static short const objects_halo2_datum_sizes[OBJECT_HALO2_TYPE_COUNT] =
{
	0x464, 0x428, 0x25C, 0x184, 0x170, 0x1AC, 0x13C, 0x1E0, 0x1D4, 0x1E4, 0x148, 0x130, 0x208
};

/* ---------- globals */

struct objects_halo2_globals objects_halo2_globals;

/* ---------- private code */

/* K object_widgets_initialize (@retail 0xd4830): the widgets, then each
widget type's initialize in K g_object_widget_type_table's order: the
antennas (K antennas_pool_create @retail 0x115d10), the cloths (K
cloths_initialize @retail 0x116a10) and the liquids (K liquids_initialize
@retail 0xc3a40) */
static void objects_halo2_widgets_initialize(
	void)
{
	objects_halo2_globals.widgets = data_halo2_new("widget", OBJECTS_HALO2_WIDGET_CAPACITY, OBJECTS_HALO2_WIDGET_SIZE, 0);
	objects_halo2_globals.antennas = data_halo2_new("antenna", OBJECTS_HALO2_ANTENNA_CAPACITY, OBJECTS_HALO2_ANTENNA_SIZE, 0);
	objects_halo2_globals.cloths = data_halo2_new("cloth", OBJECTS_HALO2_CLOTH_CAPACITY, OBJECTS_HALO2_CLOTH_SIZE, 0);
	objects_halo2_globals.liquids = data_halo2_new("liquid", OBJECTS_HALO2_LIQUID_CAPACITY, OBJECTS_HALO2_LIQUID_SIZE, 0);
}

/* K object_type_list_link (@retail 0x1088e0): each object type's
initialize, once each, in the list's order. Of the 17 types only the
devices' takes anything (K device_groups_initialize @retail 0x106460); the
rest are empty or missing (K's type tables in scenery.cpp, bipeds.cpp,
vehicles.cpp, weapons.cpp, items.cpp, ...) */
static void objects_halo2_types_initialize(
	void)
{
	objects_halo2_globals.device_groups = data_halo2_new("device groups", OBJECTS_HALO2_DEVICE_GROUP_CAPACITY,
		OBJECTS_HALO2_DEVICE_GROUP_SIZE, 0);
}

/* K lights_pool_create (@retail 0xbffa0): the lights, their globals (cut
from the state in place: the same as a reserve of 0xC), and the lights'
partition if the lights fit */
static void objects_halo2_lights_initialize(
	void)
{
	objects_halo2_globals.lights = data_halo2_new("lights", OBJECTS_HALO2_LIGHT_CAPACITY, OBJECTS_HALO2_LIGHT_SIZE, 0);
	objects_halo2_globals.light_globals = game_state_halo2_reserve_block(NULL, NULL, OBJECTS_HALO2_LIGHT_GLOBALS_SIZE);
	if (objects_halo2_globals.light_globals)
		objects_halo2_globals.light_globals->is_rendering_enabled = TRUE;
	if (objects_halo2_globals.lights)
		cluster_partition_halo2_new(&objects_halo2_globals.light_partition, "light", 0);
}

/* the heads NONE and both directions' links valid and empty, as K's
begin_map does for each partition */
static void objects_halo2_partition_empty(
	struct cluster_partition_halo2 *partition)
{
	memset(partition->cluster_first_data_references, 0xFF, CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS * 4);
	data_halo2_make_valid(partition->cluster_references);
	data_halo2_make_valid(partition->data_references);
}

static void objects_halo2_partition_invalidate(
	struct cluster_partition_halo2 *partition)
{
	partition->cluster_references->valid = FALSE;
	partition->data_references->valid = FALSE;
}

/* ---------- public code */

/* K objects_system_create (@retail 0xb67c0) */
void objects_halo2_system_create(
	void)
{
	objects_halo2_widgets_initialize();
	objects_halo2_types_initialize();
	objects_halo2_lights_initialize();
	objects_halo2_globals.headers = data_halo2_new("object", OBJECTS_HALO2_CAPACITY, OBJECTS_HALO2_HEADER_SIZE, 0);
	objects_halo2_globals.memory = loop_allocator_halo2_new_in_game_state(OBJECTS_HALO2_MEMORY_BYTES, "objects");
	objects_halo2_globals.object_globals = game_state_halo2_reserve_block(NULL, NULL, OBJECTS_HALO2_GLOBALS_SIZE);
	if (objects_halo2_globals.object_globals)
		memset(objects_halo2_globals.object_globals, 0, OBJECTS_HALO2_GLOBALS_SIZE);
	objects_halo2_globals.indices_by_name = game_state_halo2_reserve_block(NULL, NULL, OBJECTS_HALO2_SCENARIO_NAME_COUNT * 4);
	cluster_partition_halo2_new(&objects_halo2_globals.colliding_partition, "collideable object",
		OBJECTS_HALO2_CLUSTER_RECORD_SIZE);
	cluster_partition_halo2_new(&objects_halo2_globals.noncolliding_partition, "noncollideable object",
		OBJECTS_HALO2_CLUSTER_RECORD_SIZE);
}

struct object_halo2_header *object_halo2_header_get(
	long object_index)
{
	if (!objects_halo2_globals.headers)
		return NULL;
	return data_halo2_datum_get(objects_halo2_globals.headers, object_index);
}

struct object_halo2 *object_halo2_get(
	long object_index)
{
	struct object_halo2_header *header = object_index == NONE ? NULL : object_halo2_header_get(object_index);

	return header ? xbox_pointer(header->object) : NULL;
}

/* K object_allocate (@retail 0xbc280) */
long object_halo2_allocate(
	short size)
{
	long index = data_halo2_datum_new(objects_halo2_globals.headers);
	struct object_halo2_header *header;

	if (index == NONE)
		return NONE;
	header = data_halo2_datum_get(objects_halo2_globals.headers, index);
	if (!loop_allocator_halo2_allocate(objects_halo2_globals.memory, &header->object, size))
	{
		data_halo2_datum_delete(objects_halo2_globals.headers, index);
		return NONE;
	}
	header->size = size;
	memset(xbox_pointer(header->object), 0, size);
	return index;
}

/* K object_free (@retail 0xbc300) */
void object_halo2_free(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);

	if (!header)
		return;
	header->flags = 0;
	if (header->object)
	{
		loop_allocator_halo2_free(objects_halo2_globals.memory, &header->object);
		header->object = 0;
	}
	data_halo2_datum_delete(objects_halo2_globals.headers, object_index);
}

/* K object_memory_append (@retail 0xbc380) */
boolean object_halo2_memory_append(
	long object_index,
	long block_offset,
	short size,
	long alignment_bits)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	struct object_halo2_block *block;
	long mask = (1L << alignment_bits) - 1;
	long extra = size + mask;
	short old_size;

	if (!header)
		return FALSE;
	if (size == 0)
	{
		block = (struct object_halo2_block *)((unsigned char *)xbox_pointer(header->object) + block_offset);
		block->offset = NONE;
		block->size = 0;
		return TRUE;
	}
	if (!loop_allocator_halo2_reallocate(objects_halo2_globals.memory, &header->object, header->size + extra))
		return FALSE;
	old_size = header->size;
	header->size += (short)extra;
	block = (struct object_halo2_block *)((unsigned char *)xbox_pointer(header->object) + block_offset);
	block->offset = (short)((old_size + mask) & ~mask);
	block->size = size;
	memset((unsigned char *)xbox_pointer(header->object) + old_size, 0, extra);
	return TRUE;
}

/* K object_placement_set_defaults (@retail 0xb7930) with no creator and no
owner */
void object_halo2_placement_set_defaults(
	struct object_halo2_placement *placement,
	long tag_index)
{
	memset(placement, 0, sizeof(*placement));
	placement->tag_index = tag_index;
	placement->forward.i = 1.0f;
	placement->up.k = 1.0f;
	placement->scale = 1.0f;
	placement->owner_team = NONE;
	placement->owner_player_index = NONE;
	placement->owner_object_index = NONE;
	placement->type = NONE;
	placement->source = NONE;
	placement->origin_bsp_index = NONE;
	placement->unique_id = NONE;
	placement->scenario_placement_index = NONE;
}

/* K physlib_object_type_can_have_component (physlib_world.cpp @retail
0x1c3930): units, machines, crates and creatures need room among the
physics components. Before the level's physics starts (no world in the seam)
the Xbox counts the objects against 512 (row 59's word) */
static boolean objects_halo2_physics_has_room(
	long type)
{
	long *count = (long *)main_halo2_storage.physics_word;

	if (!(OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_PHYSICS_MASK))
		return TRUE;
	if (!halo2_physics_world_exists())
		return !count || *count < OBJECT_HALO2_PHYSICS_COMPONENT_LIMIT;
	/* (the component pool comes with the objects' physics) */
	return TRUE;
}

/* K object_new_from_placement (@retail 0xb7b40). What is here: the
object's memory and its blocks sized as the Xbox sizes them, its identity,
its transform and its starting values. Still to come, each with its system
(named where K calls them): the types' adjust_placement and create
callbacks (object_dispatch_adjust_placement, object_dispatch_create), the
animation state (the graph's trial initialize: ours takes a graph's
presence), variants, permutations, tints and vitality, the bounds and the
clusters, the physics bodies (object_physics_add_to_world over the seam),
widgets and attachments, the creation effect and the carrier list */
long object_halo2_new(
	struct object_halo2_placement *placement)
{
	struct object_definition_halo2 const *definition;
	struct model_definition_halo2 const *model = NULL;
	struct object_halo2_header *header;
	struct object_halo2 *object;
	long result, type;
	long node_count = 1, region_count = 1, damage_region_count = 0;
	boolean has_animation_state = FALSE, needs_orientations = FALSE;
	struct main_halo2_game_time *time = main_halo2_game_time();

	if (placement->tag_index == NONE)
		return NONE;
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, placement->tag_index);
	if (!definition)
		return NONE;
	type = definition->object_type;
	if (type < 0 || type >= OBJECT_HALO2_TYPE_COUNT)
		return NONE;
	if (definition->model.index != NONE)
		model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
	result = object_halo2_allocate(objects_halo2_datum_sizes[type]);
	if (result == NONE)
		return NONE;
	header = object_halo2_header_get(result);
	object = xbox_pointer(header->object);

	header->flags |= OBJECT_HALO2_HEADER_DEFERRED;
	header->type = (unsigned char)type;
	object->definition_index = placement->tag_index;
	if (placement->source == NONE)
	{
		long *last_identifier = (long *)(objects_halo2_globals.object_globals + 0x18);

		*last_identifier += 1;
		object->object_type = (unsigned char)type;
		object->placement_source = _object_halo2_source_created_in_game;
		object->origin_bsp_index = NONE;
		object->unique_id = *last_identifier;
		object->scenario_placement_index = NONE;
		object->bsp_index = (unsigned char)cache_files_halo2_loaded_structure_index();
	}
	else
	{
		object->unique_id = placement->unique_id;
		object->origin_bsp_index = placement->origin_bsp_index;
		object->object_type = (unsigned char)placement->type;
		object->placement_source = (unsigned char)placement->source;
		object->scenario_placement_index = placement->scenario_placement_index;
		object->bsp_index = (unsigned char)object->origin_bsp_index;
	}

	object->position = placement->position;
	object->forward = placement->forward;
	object->up = placement->up;
	object->linear_velocity = placement->linear_velocity;
	object->angular_velocity = placement->angular_velocity;
	object->scale = placement->scale;
	if (placement->flags & (1UL << _object_halo2_placement_mirrored_bit))
		object->object_flags |= 1UL << _object_halo2_mirrored_bit;
	if (model && model->collision_model_index != NONE)
		object->object_flags |= 1UL << _object_halo2_collidable_bit;

	header->cluster_index = NONE;
	object->leaf_index = NONE;
	object->cluster_index = NONE;
	object->location_bsp_index = cache_files_halo2_loaded_structure_index();
	object->cluster_partition_index = NONE;
	object->bsp_policy = (unsigned char)placement->bsp_policy;
	object->parent_index = NONE;
	object->next_sibling_index = NONE;
	object->first_child_index = NONE;
	object->name_index = NONE;
	object->map_item_index = NONE;
	object->shield_damage_ticks = OBJECT_HALO2_DAMAGE_TIMER_UNSET;
	object->body_damage_ticks = OBJECT_HALO2_DAMAGE_TIMER_UNSET;
	if (definition->flags & 1)
		object->object_flags |= 1UL << _object_halo2_shadow_disabled_bit;
	object->owner_team = placement->owner_team;
	object->credited_player_index = placement->owner_player_index;
	object->owner_object_index = placement->owner_object_index;
	object->variant_index = NONE;
	object->lighting_cache_index = NONE;
	object->baked_lighting_index = NONE;
	object->rigid_body_flags = 0;
	if (placement->flags & (1UL << _object_halo2_placement_at_rest_bit))
		object->rigid_body_flags |= 1U << _object_halo2_physics_at_rest_bit;
	object->physics_component_index = NONE;
	object->replication_entity_index = NONE;
	object->smoothing_flags = 0;
	object->broken_constraint_mask = placement->broken_constraint_mask;
	object->loosened_constraint_mask = placement->loosened_constraint_mask;
	object->widget_head = NONE;
	object->awake_ticks = !(OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_TYPE_BIT(_object_halo2_machine)) && time &&
		time->game_time >= OBJECT_HALO2_INITIAL_AWAKE_TICKS ? OBJECT_HALO2_INITIAL_AWAKE_TICKS : 0;

	/* room for at least one node and one region, even without a model */
	if (model)
	{
		struct model_damage_info_halo2 const *damage = TAG_BLOCK_HALO2_GET(&model->damage_info, 0,
			struct model_damage_info_halo2);

		if (model->nodes.count >= 1)
			node_count = model->nodes.count;
		if (model->regions.count >= 1)
			region_count = model->regions.count;
		if (damage)
			damage_region_count = damage->regions.count;
		if (model->animation_graph_index != NONE)
		{
			has_animation_state = TRUE;
			needs_orientations = !(OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_SKIP_ORIENTATIONS_MASK);
			if ((OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_DEVICE_MASK) &&
				(((unsigned char const *)definition)[sizeof(*definition)] & OBJECT_HALO2_DEVICE_KEEPS_ORIENTATIONS))
			{
				needs_orientations = TRUE;
			}
		}
	}

	/* the blocks in the Xbox's order: appending can move the object */
	if (!object_halo2_memory_append(result, offsetof(struct object_halo2, attachments),
			(short)((unsigned short)definition->attachments.count * OBJECT_HALO2_ATTACHMENT_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, region_states),
			(short)(damage_region_count * OBJECT_HALO2_REGION_STATE_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, change_colors),
			(short)((unsigned short)definition->tint_sets.count * OBJECT_HALO2_TINT_SET_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, node_matrices),
			(short)(node_count * OBJECT_HALO2_NODE_MATRIX_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, region_permutations),
			(short)(region_count * OBJECT_HALO2_REGION_PERMUTATION_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, orientations),
			(short)(needs_orientations ? node_count * OBJECT_HALO2_ORIENTATION_SIZE : 0), OBJECT_HALO2_ORIENTATION_ALIGNMENT_BITS) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, previous_orientations),
			(short)(needs_orientations ? node_count * OBJECT_HALO2_ORIENTATION_SIZE : 0), OBJECT_HALO2_ORIENTATION_ALIGNMENT_BITS) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, animation_state),
			(short)(has_animation_state ? OBJECT_HALO2_ANIMATION_STATE_SIZE : 0), 0) ||
		!objects_halo2_physics_has_room(type))
	{
		object_halo2_free(result);
		return NONE;
	}
	object = object_halo2_get(result);
	if (!has_animation_state)
		object->awake_ticks = 0;
	if (definition->attachments.count > 0)
	{
		memset((unsigned char *)object + object->attachments.offset, 0xFF,
			(object->attachments.size / OBJECT_HALO2_ATTACHMENT_SIZE) * OBJECT_HALO2_ATTACHMENT_SIZE);
	}
	object->emblem_settings = placement->emblem_settings;
	return result;
}

/* K object_claim_scenario_name (object_memory_and_update.cpp) */
void object_halo2_claim_scenario_name(
	long object_index,
	short name_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);

	if (!object || name_index < 0 || name_index >= OBJECTS_HALO2_SCENARIO_NAME_COUNT)
		return;
	if (objects_halo2_globals.indices_by_name[name_index] == NONE)
	{
		objects_halo2_globals.indices_by_name[name_index] = object_index;
		object->name_index = name_index;
	}
}

void objects_halo2_count_by_type(
	long counts[OBJECT_HALO2_TYPE_COUNT])
{
	struct data_halo2_iterator iterator;
	struct object_halo2_header *header;

	memset(counts, 0, OBJECT_HALO2_TYPE_COUNT * sizeof(*counts));
	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	data_halo2_iterator_new(&iterator, objects_halo2_globals.headers);
	while ((header = data_halo2_iterator_next(&iterator)) != NULL)
	{
		if (header->type < OBJECT_HALO2_TYPE_COUNT)
			counts[header->type]++;
	}
}

void objects_halo2_system_dispose(
	void)
{
	memset(&objects_halo2_globals, 0, sizeof(objects_halo2_globals));
}

/* K objects_system_begin_map (@retail 0xb69d0): the widgets and their
pools made valid and emptied (K object_widgets_on_map_load @retail 0xd4890),
the object types' map_begin (only the devices' does anything: K
device_groups_open_for_map @retail 0x1064e0; the scenario's groups come with
the scenario's definitions), the lights reset (K lights_reset @retail
0xc0040), then the objects, their names and both partitions emptied and the
globals' per-map values reset */
void objects_halo2_system_begin_map(
	void)
{
	struct objects_halo2_globals *globals = &objects_halo2_globals;
	unsigned char *state = globals->object_globals;

	if (!globals->headers || !state)
		return;
	data_halo2_make_valid(globals->widgets);
	data_halo2_make_valid(globals->antennas);
	data_halo2_make_valid(globals->cloths);
	data_halo2_make_valid(globals->liquids);
	data_halo2_make_valid(globals->device_groups);
	data_halo2_make_valid(globals->lights);
	globals->light_globals->is_rendering_enabled = TRUE;
	objects_halo2_partition_empty(&globals->light_partition);
	globals->light_globals->is_switched_on = FALSE;
	globals->light_globals->switch_start_time = 0;

	data_halo2_make_valid(globals->headers);
	memset(globals->indices_by_name, 0xFF, OBJECTS_HALO2_SCENARIO_NAME_COUNT * 4);
	objects_halo2_partition_empty(&globals->colliding_partition);
	objects_halo2_partition_empty(&globals->noncolliding_partition);

	/* K s_object_globals: updating, the garbage count and first, the two
	unread words, the last loud shot, the sound curves and final pose flags */
	state[0x3] = 0;
	*(short *)(state + 0x4) = 0;
	*(long *)(state + 0x8) = NONE;
	*(long *)(state + 0xC) = 0;
	*(long *)(state + 0x10) = 0;
	*(long *)(state + 0x14) = 0;
	state[0x81] = 0;
	state[0x80] = 0;
}

/* K objects_system_end_map (@retail 0xb6ab0): the widgets and types closed
(K object_widgets_on_map_unload @retail 0xd48d0, device_groups_close_with_map
@retail 0x106500), the lights and their links invalid, every object freed, then the objects' array and
both partitions invalid */
void objects_halo2_system_end_map(
	void)
{
	struct objects_halo2_globals *globals = &objects_halo2_globals;

	if (!globals->headers)
		return;
	globals->antennas->valid = FALSE;
	globals->cloths->valid = FALSE;
	globals->liquids->valid = FALSE;
	globals->widgets->valid = FALSE;
	globals->device_groups->valid = FALSE;
	globals->lights->valid = FALSE;
	objects_halo2_partition_invalidate(&globals->light_partition);
	if (globals->headers->valid)
	{
		long index;

		for (index = data_halo2_next_index(globals->headers, NONE); index != NONE;
			index = data_halo2_next_index(globals->headers, index))
		{
			object_halo2_free(index);
		}
	}
	globals->headers->valid = FALSE;
	objects_halo2_partition_invalidate(&globals->colliding_partition);
	objects_halo2_partition_invalidate(&globals->noncolliding_partition);
}

#endif
