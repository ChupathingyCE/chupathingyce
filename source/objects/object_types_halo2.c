/*
OBJECT_TYPES_HALO2.C

Halo 2's object types (object_types_halo2.h): the callbacks each type
gives creation, placement and the tick, and the dispatch that calls them
(the base object's first, then the type's, as K object_dispatch.cpp walks
a type's hierarchy; the base object fills none of these three). So far:
scenery, crates and sound scenery, what Lockout places.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/objects/scenery.cpp, crates.cpp, sound_emitter.cpp,
K/src/physics/physlib_scenery_map.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_types_halo2.h"
#include "objects/object_variants_halo2.h"
#include "units/bipeds_halo2.h"
#include "units/vehicles_halo2.h"
#include "units/unit_animation_halo2.h"
#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "items/projectiles_halo2.h"
#include "devices/devices_halo2.h"
#include "main/main_halo2.h"
#include "cache/cache_files_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K object_datum.h object_flags */
	_object_halo2_has_pathfinding_bit = 22,
	_object_halo2_skip_pathfinding_obstacle_bit = 23,

	/* K scenery.h */
	_scenery_halo2_pathfinding_skip_obstacle = 0,
	_scenery_halo2_pathfinding_bsp_owner = 1,
	_scenery_halo2_pathfinding_keep_obstacle = 2,
	_scenery_halo2_pathfinding_default = 3,
	_scenery_halo2_placement_inherit = 0,
	_scenery_halo2_placement_keep_obstacle = 1,
	_scenery_halo2_placement_skip_obstacle = 2,
	_scenery_halo2_placement_bsp_owner = 3,
	SCENERY_HALO2_DEFAULT_ANIMATION_PLAYING = 1,
	/* K physlib_scenery_map.cpp k_physlib_scenery_map_capacity */
	PHYSLIB_HALO2_SCENERY_MAP_CAPACITY = 2000,

	/* K crates.cpp */
	CRATE_HALO2_DEFINITION_SKIP_DAMAGE_COLLISION = 1,
	CRATE_HALO2_SKIP_DAMAGE_COLLISION = 2,

	/* K sound_emitter.h: seven words of overrides */
	SOUND_SCENERY_HALO2_OVERRIDE_COUNT = 7,
};

/* ---------- structures */

/* K scenery_animation.h s_scenery_object_datum */
struct scenery_halo2
{
	struct object_halo2 object;
	unsigned long flags;
	short pathfinding_owner_index;
	short pathfinding_policy;
	long lightmap_entry_index;
	long attached_object_index;
};
typedef char scenery_halo2_size_check[sizeof(struct scenery_halo2) == 0x13C ? 1 : -1];

/* K crates.cpp s_crate_object_view */
struct crate_halo2
{
	struct object_halo2 object;
	unsigned long crate_flags;
};
typedef char crate_halo2_size_check[sizeof(struct crate_halo2) == 0x130 ? 1 : -1];

/* K sound_emitter.h s_sound_emitter_datum, s_sound_emitter_placement */
struct sound_scenery_halo2
{
	struct object_halo2 object;
	unsigned long sound_overrides[SOUND_SCENERY_HALO2_OVERRIDE_COUNT];
};
typedef char sound_scenery_halo2_size_check[sizeof(struct sound_scenery_halo2) == 0x148 ? 1 : -1];

struct sound_scenery_placement_halo2
{
	unsigned char unknown00[0x34];
	unsigned long sound_overrides[SOUND_SCENERY_HALO2_OVERRIDE_COUNT];
};
typedef char sound_scenery_placement_halo2_size_check[sizeof(struct sound_scenery_placement_halo2) == 0x50 ? 1 : -1];

/* a scenery tag's two policies after the object's fields (K scenery.h) */
struct scenery_definition_halo2
{
	struct object_definition_halo2 object;
	short pathfinding_policy;
	unsigned char unknown0be[2];
	short lightmap_policy;
};
typedef char scenery_definition_halo2_check[offsetof(struct scenery_definition_halo2, pathfinding_policy) == 0xBC ? 1 : -1];

/* a crate tag's creation flags (K s_crate_definition_view) */
struct crate_definition_halo2
{
	struct object_definition_halo2 object;
	unsigned long creation_flags;
};
typedef char crate_definition_halo2_check[offsetof(struct crate_definition_halo2, creation_flags) == 0xBC ? 1 : -1];

#define SCENERY_HALO2_GROUP_TAG 0x7363656EUL /* 'scen' */
#define CRATE_HALO2_GROUP_TAG 0x626C6F63UL /* 'bloc' */

/* ---------- private code: scenery */

static long *object_types_halo2_scenery_map(
	void)
{
	return (long *)main_halo2_storage.physics_scenery_map;
}

/* K scenery_create (scenery.cpp @retail 0x10a1b0): the scenery map's
entry, no attached object, the default policy, at rest, its idle loop.
(The lightmap's entry and the idle loop come with the lightmaps and the
animations: no entry, no loop yet) */
static boolean scenery_halo2_create(
	long object_index,
	struct object_halo2_placement const *placement)
{
	struct scenery_halo2 *scenery = (struct scenery_halo2 *)object_halo2_get(object_index);
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long mapping_index = NONE;
	long *map = object_types_halo2_scenery_map();

	(void)placement;
	if (scenery->object.scenario_placement_index != NONE && scenario)
	{
		struct scenario_scenery_placement_halo2 const *record = TAG_BLOCK_HALO2_GET(&scenario->scenery_placements,
			scenery->object.scenario_placement_index, struct scenario_scenery_placement_halo2);

		if (record)
			mapping_index = record->mapping_index - 1;
	}
	scenery->lightmap_entry_index = NONE;
	scenery->attached_object_index = NONE;
	scenery->pathfinding_policy = _scenery_halo2_pathfinding_default;
	scenery->object.rigid_body_flags |= 1U << _object_halo2_physics_at_rest_bit;
	scenery->flags = 0;
	if (mapping_index != NONE && mapping_index >= 0 && mapping_index < PHYSLIB_HALO2_SCENERY_MAP_CAPACITY && map)
		map[mapping_index] = object_index;
	return TRUE;
}

/* K scenery_get_pathfinding_policy (@retail 0x10a040) */
static short scenery_halo2_pathfinding_policy(
	long definition_index,
	struct scenario_scenery_placement_halo2 const *placement)
{
	struct scenery_definition_halo2 const *definition;

	if (definition_index == NONE)
		return _scenery_halo2_pathfinding_default;
	switch (placement->pathfinding_policy)
	{
	case _scenery_halo2_placement_inherit:
		definition = tag_get(SCENERY_HALO2_GROUP_TAG, definition_index);
		return definition ? definition->pathfinding_policy : _scenery_halo2_pathfinding_default;
	case _scenery_halo2_placement_keep_obstacle:
		return _scenery_halo2_pathfinding_keep_obstacle;
	case _scenery_halo2_placement_skip_obstacle:
		return _scenery_halo2_pathfinding_skip_obstacle;
	case _scenery_halo2_placement_bsp_owner:
		return _scenery_halo2_pathfinding_bsp_owner;
	}
	return _scenery_halo2_pathfinding_default;
}

/* the owner of sectors a scenery object is in one BSP, and whether paths
go around it (K path_bind_objects_to_bsp, pathfinding_object_owners.cpp
@retail 0x295e60, the scenery's part; K scenery_apply_scenario_placement
does the same for the loaded BSP). A skip flag set before survives */
static void scenery_halo2_bind_pathfinding_owner(
	struct scenery_halo2 *scenery,
	struct scenario_scenery_placement_halo2 const *placement,
	short bsp_index)
{
	scenery->pathfinding_owner_index = NONE;
	scenery->object.object_flags &= ~(1UL << _object_halo2_has_pathfinding_bit);
	switch (scenery->pathfinding_policy)
	{
	case _scenery_halo2_pathfinding_bsp_owner:
		if (bsp_index >= 0 && bsp_index < placement->bsp_entries.count)
		{
			short const *entry = tag_block_halo2_element(&placement->bsp_entries, bsp_index, 4);

			if (entry)
			{
				scenery->pathfinding_owner_index = entry[1];
				if (entry[1] != NONE)
					scenery->object.object_flags |= 1UL << _object_halo2_has_pathfinding_bit;
			}
		}
		/* (on to skipping the obstacle, as K) */
	case _scenery_halo2_pathfinding_skip_obstacle:
	case _scenery_halo2_pathfinding_default:
		scenery->object.object_flags |= 1UL << _object_halo2_skip_pathfinding_obstacle_bit;
		break;
	default:
		break;
	}
}

/* K scenery_apply_scenario_placement (@retail 0x10a0f0). (The clusters'
record of the object is refreshed when objects enter the partitions) */
static void scenery_halo2_place(
	long object_index,
	void const *placement_record)
{
	struct scenery_halo2 *scenery = (struct scenery_halo2 *)object_halo2_get(object_index);
	struct scenario_scenery_placement_halo2 const *placement = placement_record;

	scenery->object.object_flags &= ~(1UL << _object_halo2_skip_pathfinding_obstacle_bit);
	scenery->pathfinding_policy = scenery_halo2_pathfinding_policy(scenery->object.definition_index, placement);
	scenery_halo2_bind_pathfinding_owner(scenery, placement, cache_files_halo2_loaded_structure_index());
}

void scenery_halo2_bind_to_bsp(
	long object_index,
	short bsp_index)
{
	struct scenery_halo2 *scenery = (struct scenery_halo2 *)object_halo2_get(object_index);
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct scenario_scenery_placement_halo2 const *placement = NULL;

	if (!scenery)
		return;
	/* (ours) the object's placement by its index, where K looks it up by
	its identifier (scenario_find_placed_object) */
	if (scenario && scenery->object.scenario_placement_index != NONE)
		placement = TAG_BLOCK_HALO2_GET(&scenario->scenery_placements, scenery->object.scenario_placement_index,
			struct scenario_scenery_placement_halo2);
	if (placement)
	{
		scenery->pathfinding_policy = scenery_halo2_pathfinding_policy(scenery->object.definition_index, placement);
		scenery_halo2_bind_pathfinding_owner(scenery, placement, bsp_index);
	}
	else
	{
		scenery->pathfinding_owner_index = NONE;
		scenery->object.object_flags &= ~(1UL << _object_halo2_has_pathfinding_bit);
	}
}

/* K scenery_advance_animation (@retail 0x10a2f0): awake while its base
clip has more than one frame. (No clips play until the animations come
over, so scenery sleeps) */
static boolean scenery_halo2_update(
	long object_index)
{
	(void)object_index;
	return FALSE;
}

/* ---------- private code: crates */

/* K crate_create (crates.cpp @retail 0x11bbf0): the crate skips damage
traces if its tag asks or all its bodies are of level 1 or 2; it needs a
physics model with a body (K object_model_bind_transforms) */
static boolean crate_halo2_create(
	long object_index,
	struct object_halo2_placement const *placement)
{
	struct crate_halo2 *crate = (struct crate_halo2 *)object_halo2_get(object_index);
	struct crate_definition_halo2 const *definition;
	struct model_definition_halo2 const *model = NULL;
	struct physics_model_halo2 const *physics_model = NULL;
	long i;

	crate->crate_flags = 0;
	if (placement->tag_index == NONE)
		return FALSE;
	definition = tag_get(CRATE_HALO2_GROUP_TAG, placement->tag_index);
	if (!definition)
		return FALSE;
	if (definition->creation_flags & CRATE_HALO2_DEFINITION_SKIP_DAMAGE_COLLISION)
		crate->crate_flags |= CRATE_HALO2_SKIP_DAMAGE_COLLISION;
	if (definition->object.model.index != NONE)
		model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->object.model.index);
	if (model && model->physics_model_index != NONE)
	{
		boolean has_other_body_level = FALSE;

		physics_model = tag_get(PHYSICS_MODEL_HALO2_GROUP_TAG, model->physics_model_index);
		for (i = 0; physics_model && i < physics_model->rigid_bodies.count; i++)
		{
			struct physics_model_rigid_body_halo2 const *body = TAG_BLOCK_HALO2_GET(&physics_model->rigid_bodies, i,
				struct physics_model_rigid_body_halo2);

			if (body && body->level != 1 && body->level != 2)
				has_other_body_level = TRUE;
		}
		if (physics_model && !has_other_body_level)
			crate->crate_flags |= CRATE_HALO2_SKIP_DAMAGE_COLLISION;
	}
	return physics_model && physics_model->rigid_bodies.count > 0;
}

/* K crate_update (@retail 0x11bce0): a moving crate stays awake and keeps
its last active time. (Phantom forces come with the phantoms) */
static boolean crate_halo2_update(
	long object_index)
{
	struct crate_halo2 *crate = (struct crate_halo2 *)object_halo2_get(object_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();

	if (!((crate->object.rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1))
	{
		crate->object.last_active_time = time ? time->game_time : 0;
		return TRUE;
	}
	return FALSE;
}

/* ---------- private code: equipment and garbage */

/* the item's creation (K g_object_type_item: item_create, items.cpp
@retail 0x10b2c0); equipment has none of its own */
static boolean equipment_halo2_create(
	long object_index,
	struct object_halo2_placement const *placement)
{
	(void)placement;
	return item_halo2_create(object_index);
}

/* K equipment_apply_scenario_placement (equipment.cpp @retail 0xf8090):
at rest as placed, exempt from cleanup, no shadow, impulses only if it
accelerates, lifted 0.05 if placed awake */
static void equipment_halo2_place(
	long object_index,
	void const *placement_record)
{
	unsigned long flags = *(unsigned long const *)((unsigned char const *)placement_record + 0x34);
	struct item_halo2 *equipment;

	object_halo2_set_physics_at_rest(object_index, (flags & 1) != 0);
	equipment = item_halo2_get(object_index);
	/* K k_object_cannot_be_garbage_flag */
	equipment->object.object_flags |= 0x8000UL;
	equipment->object.object_flags |= 1UL << _object_halo2_shadow_disabled_bit;
	if (!(flags & 4))
		equipment->item.flags |= 1U << _item_halo2_ignores_impulses_bit;
	else
		equipment->item.flags &= (unsigned short)~(1U << _item_halo2_ignores_impulses_bit);
	if (!(flags & 1))
		equipment->object.position.z += 0.05f;
}

/* the item's creation, then garbage's own (K garbage_create, garbage.cpp
@retail 0x11bb40), its shadow's part. (The garbage list, the delete on
deactivation and the expiry's random draw come with the garbage
collection) */
static boolean garbage_halo2_create(
	long object_index,
	struct object_halo2_placement const *placement)
{
	(void)placement;
	if (!item_halo2_create(object_index))
		return FALSE;
	object_halo2_get(object_index)->object_flags |= 1UL << _object_halo2_shadow_disabled_bit;
	return TRUE;
}

/* ---------- private code: sound scenery */

/* K sound_emitter_create (sound_emitter.cpp @retail 0x207b90) */
static boolean sound_scenery_halo2_create(
	long object_index,
	struct object_halo2_placement const *placement)
{
	(void)placement;
	object_halo2_get(object_index)->object_flags |= 1UL << _object_halo2_shadow_disabled_bit;
	return TRUE;
}

/* K sound_emitter_place (@retail 0x207bc0) */
static void sound_scenery_halo2_place(
	long object_index,
	void const *placement_record)
{
	struct sound_scenery_halo2 *scenery = (struct sound_scenery_halo2 *)object_halo2_get(object_index);
	struct sound_scenery_placement_halo2 const *placement = placement_record;

	memcpy(scenery->sound_overrides, placement->sound_overrides, sizeof(scenery->sound_overrides));
}

/* ---------- globals */

/* each type's callbacks (K g_object_type_* create, place, update) */
static struct
{
	boolean (*create)(long object_index, struct object_halo2_placement const *placement);
	void (*place)(long object_index, void const *placement_record);
	boolean (*update)(long object_index);
} const object_types_halo2[OBJECT_HALO2_TYPE_COUNT] =
{
	{ biped_halo2_create, NULL, biped_halo2_update },
	{ vehicle_halo2_create, vehicle_halo2_place, vehicle_halo2_update },
	{ weapon_halo2_create, weapon_halo2_place, weapon_halo2_update },
	{ equipment_halo2_create, equipment_halo2_place, item_halo2_advance_tick },
	{ garbage_halo2_create, NULL, item_halo2_advance_tick },
	{ projectile_halo2_create, NULL, projectile_halo2_update },
	{ scenery_halo2_create, scenery_halo2_place, scenery_halo2_update },
	{ device_halo2_create, device_halo2_place, device_halo2_update },
	{ device_halo2_create, device_halo2_place, device_halo2_update },
	{ device_halo2_create, device_halo2_place, device_halo2_update },
	{ sound_scenery_halo2_create, sound_scenery_halo2_place, NULL },
	{ crate_halo2_create, NULL, crate_halo2_update },
	{ NULL, NULL, NULL }, /* creature */
};

/* ---------- public code */

/* K object_dispatch_create: TRUE when every callback of the type's
hierarchy agrees (a type without one agrees) */
boolean object_halo2_dispatch_create(
	long object_index,
	struct object_halo2_placement const *placement)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || header->type >= OBJECT_HALO2_TYPE_COUNT || !object_types_halo2[header->type].create)
		return TRUE;
	return object_types_halo2[header->type].create(object_index, placement);
}

/* K object_dispatch_place: the scenario placement given to the type */
void object_halo2_dispatch_place(
	long object_index,
	void const *placement_record)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (header && header->type < OBJECT_HALO2_TYPE_COUNT && object_types_halo2[header->type].place)
		object_types_halo2[header->type].place(object_index, placement_record);
}

/* K object_dispatch_update: TRUE to stay awake */
boolean object_halo2_dispatch_update(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || header->type >= OBJECT_HALO2_TYPE_COUNT || !object_types_halo2[header->type].update)
		return FALSE;
	return object_types_halo2[header->type].update(object_index);
}

/* K object_dispatch_finish_creation (object_dispatch_sse.cpp @retail
0x108b80), the base object's first: its variant's children (K
g_object_type_base's finish_creation, object_create_variant_objects
@retail 0xbe760). (The unit's, K unit_on_creation_finished @retail 0xc4820:
its starting weapons, the weapon switch request and its driver and
gunner, is not here yet) */
void object_halo2_dispatch_finish_creation(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || header->type >= OBJECT_HALO2_TYPE_COUNT)
		return;
	object_halo2_create_variant_objects(object_index);
}

/* K object_dispatch_adjust_node_matrices (object_dispatch.cpp @retail
0x109140): only the unit's (K g_object_type_unit: unit_adjust_node_matrices
@retail 0x1130f0) */
void object_halo2_dispatch_adjust_node_matrices(
	long object_index,
	long node_count,
	real_matrix4x3 *nodes)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (header && (header->type == _object_halo2_biped || header->type == _object_halo2_vehicle))
		unit_animation_halo2_adjust_node_matrices(object_index, node_count, nodes);
}

void object_halo2_dispatch_adjust_node_orientations(
	long object_index,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *orientations)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header)
		return;
	/* the unit's (K g_object_type_unit: unit_adjust_node_orientations
	@retail 0x112070) for bipeds and vehicles; (the vehicle's own, K
	vehicle_adjust_node_orientations, is not here yet); the devices' (K
	g_object_type_device: device_adjust_node_orientations @retail 0x107000) */
	if (header->type == _object_halo2_biped || header->type == _object_halo2_vehicle)
		unit_animation_halo2_adjust_node_orientations(object_index, node_mask, node_count, orientations);
	else if (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_DEVICE_MASK)
		device_halo2_adjust_node_orientations(object_index, node_mask, node_count, orientations);
}

/* K object_dispatch_remove_object: the devices' (K device_on_removal
@retail 0x106780), the only type's here */
void object_halo2_dispatch_remove(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_DEVICE_MASK))
		device_halo2_remove(object_index);
}

/* what the types set, for the headless log: scenery in the scenery map,
scenery that skips pathfinding as an obstacle, sound scenery without a
shadow, crates skipping damage traces */
void object_types_halo2_statistics(
	long *scenery_mapped,
	long *scenery_skipping_obstacle,
	long *sound_scenery_shadowless,
	long *crates_skipping_damage)
{
	long const *map = object_types_halo2_scenery_map();
	long index;

	*scenery_mapped = *scenery_skipping_obstacle = *sound_scenery_shadowless = *crates_skipping_damage = 0;
	for (index = 0; map && index < PHYSLIB_HALO2_SCENERY_MAP_CAPACITY; index++)
	{
		if (map[index] != NONE)
			(*scenery_mapped)++;
	}
	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);
		struct object_halo2 const *object = object_halo2_get(index);

		if (header->type == _object_halo2_scenery &&
			((object->object_flags >> _object_halo2_skip_pathfinding_obstacle_bit) & 1))
			(*scenery_skipping_obstacle)++;
		else if (header->type == _object_halo2_sound_scenery &&
			((object->object_flags >> _object_halo2_shadow_disabled_bit) & 1))
			(*sound_scenery_shadowless)++;
		else if (header->type == _object_halo2_crate &&
			(((struct crate_halo2 const *)object)->crate_flags & CRATE_HALO2_SKIP_DAMAGE_COLLISION))
			(*crates_skipping_damage)++;
	}
}

/* K physlib_scenery_map_clear (physlib_scenery_map.cpp, row 59's map
begin) */
void physlib_halo2_scenery_map_clear(
	void)
{
	long *map = object_types_halo2_scenery_map();

	if (map)
		memset(map, 0xFF, PHYSLIB_HALO2_SCENERY_MAP_CAPACITY * sizeof(*map));
}

#endif
