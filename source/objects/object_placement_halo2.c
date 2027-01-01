/*
OBJECT_PLACEMENT_HALO2.C

Halo 2's scenario object placement (object_placement_halo2.h): the
scenario's placements turned into objects when a map starts (the named,
persistent and unrestricted ones) and when a section of the level loads
(the rest that belong to it). Row 57 of the subsystem table is this
system's.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/maps/scenario_object_placement.cpp,
K/src/maps/scenario_placement_setup.cpp,
K/src/objects/object_attachment.cpp (object_create_from_scenario),
K/src/base/math/matrix4x3.cpp (the angles).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "memory/loop_allocator_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_placement_halo2.h"
#include "objects/object_types_halo2.h"
#include "saved games/game_state_halo2.h"
#include "main/main_halo2.h"
#include "cache/cache_files_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K scenario_object_placement.cpp */
	_scenario_placement_halo2_skip_automatic_bit = 0,
	_scenario_placement_halo2_skip_creation_bit = 6,
	_scenario_placement_halo2_physics_at_rest_bit = 8,
	_scenario_bsp_policy_halo2_default = 0,
	_scenario_bsp_policy_halo2_allow_transitions = 1,
	_scenario_bsp_policy_halo2_bsp_mask = 2,
	_object_bsp_policy_halo2_allow_transitions = 0,
	_object_bsp_policy_halo2_origin_bsp = 1,
	_object_bsp_policy_halo2_bsp_mask = 2,
	OBJECT_PLACEMENT_HALO2_ALL_ENGINES_MASK = 0x7F,
	/* K k_scenario_placement_limit: one bit per placement a map can have */
	OBJECT_PLACEMENT_HALO2_LIMIT = 5176,
	/* K e_match_engine */
	_match_engine_halo2_capture_the_flag = 1,
	_match_engine_halo2_slayer = 2,
	_match_engine_halo2_oddball = 3,
	_match_engine_halo2_king_of_the_hill = 4,
	_match_engine_halo2_juggernaut = 7,
	_match_engine_halo2_territories = 8,
	_match_engine_halo2_assault = 9,
	/* K s_current_game: the match's engine */
	MAIN_HALO2_CURRENT_GAME_ENGINE_INDEX_OFFSET = 0x180,
	/* K placement flags */
	_object_placement_halo2_at_rest_bit = 3,
};

#define OBJECT_PLACEMENT_HALO2_PERSISTENT_MASK (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_ITEM_MASK | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_machine) | OBJECT_HALO2_TYPE_BIT(_object_halo2_control) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_crate) | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))
#define OBJECT_PLACEMENT_HALO2_TRANSITIONS_MASK (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_ITEM_MASK | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_crate) | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))
#define OBJECT_PLACEMENT_HALO2_AT_REST_MASK (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_machine) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_crate) | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))
#define OBJECT_PLACEMENT_HALO2_TINTED_MASK (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_weapon) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_scenery) | OBJECT_HALO2_TYPE_BIT(_object_halo2_crate))

/* ---------- structures */

/* where each type's placements are in the scenario (K's type tables:
scenario_datums_offset, scenario_palette_offset, scenario_datum_size);
garbage and projectiles have none */
struct object_placement_halo2_type
{
	short placements_offset;
	short palette_offset;
	short placement_size;
};

/* ---------- globals */

static struct object_placement_halo2_type const object_placement_halo2_types[OBJECT_HALO2_TYPE_COUNT] =
{
	{ offsetof(struct scenario_halo2, biped_placements), offsetof(struct scenario_halo2, biped_palette), 0x54 },
	{ offsetof(struct scenario_halo2, vehicle_placements), offsetof(struct scenario_halo2, vehicle_palette), 0x54 },
	{ offsetof(struct scenario_halo2, weapon_placements), offsetof(struct scenario_halo2, weapon_palette), 0x54 },
	{ offsetof(struct scenario_halo2, equipment_placements), offsetof(struct scenario_halo2, equipment_palette), 0x38 },
	{ NONE, NONE, NONE },
	{ NONE, NONE, NONE },
	{ offsetof(struct scenario_halo2, scenery_placements), offsetof(struct scenario_halo2, scenery_palette), 0x5C },
	{ offsetof(struct scenario_halo2, machine_placements), offsetof(struct scenario_halo2, machine_palette), 0x48 },
	{ offsetof(struct scenario_halo2, control_placements), offsetof(struct scenario_halo2, control_palette), 0x44 },
	{ offsetof(struct scenario_halo2, light_fixture_placements), offsetof(struct scenario_halo2, light_fixture_palette), 0x54 },
	{ offsetof(struct scenario_halo2, sound_scenery_placements), offsetof(struct scenario_halo2, sound_scenery_palette), 0x50 },
	{ offsetof(struct scenario_halo2, crate_placements), offsetof(struct scenario_halo2, crate_palette), 0x4C },
	{ offsetof(struct scenario_halo2, creature_placements), offsetof(struct scenario_halo2, creature_palette), 0x34 },
};

/* K g_object_placement_globals: the last structure placed for */
static long *object_placement_halo2_last_bsp;
/* (ours) placements whose object couldn't be made, since the map began */
static long object_placement_halo2_failures;

/* ---------- private code */

static struct tag_block_halo2 *object_placement_halo2_block(
	struct scenario_halo2 *scenario,
	long type,
	boolean palette)
{
	short offset = palette ? object_placement_halo2_types[type].palette_offset : object_placement_halo2_types[type].placements_offset;

	return offset == NONE ? NULL : (struct tag_block_halo2 *)((unsigned char *)scenario + offset);
}

static struct scenario_object_placement_halo2 *object_placement_halo2_record(
	struct scenario_halo2 *scenario,
	long type,
	long index)
{
	struct tag_block_halo2 *block = object_placement_halo2_block(scenario, type, FALSE);

	return block ? tag_block_halo2_element(block, index, object_placement_halo2_types[type].placement_size) : NULL;
}

/* K scenario_get_placement_palette_entry (@retail 0xd58a0) */
static struct scenario_palette_entry_halo2 *object_placement_halo2_palette_entry(
	struct scenario_object_placement_halo2 const *record,
	struct scenario_halo2 *scenario)
{
	long type = record->type;
	struct tag_block_halo2 *palette;

	if (record->palette_index == NONE || type < 0 || type >= OBJECT_HALO2_TYPE_COUNT)
		return NULL;
	palette = object_placement_halo2_block(scenario, type, TRUE);
	return palette ? TAG_BLOCK_HALO2_GET(palette, record->palette_index, struct scenario_palette_entry_halo2) : NULL;
}

/* K object_placement_can_persist (@retail 0xd5990): by type, or scenery
whose model has damage info */
static boolean object_placement_halo2_can_persist(
	long type,
	long tag_index)
{
	struct object_definition_halo2 const *definition;
	struct model_definition_halo2 const *model;

	if (OBJECT_HALO2_TYPE_BIT(type) & OBJECT_PLACEMENT_HALO2_PERSISTENT_MASK)
		return TRUE;
	if (type != _object_halo2_scenery)
		return FALSE;
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, tag_index);
	if (!definition || definition->model.index == NONE)
		return FALSE;
	model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
	return model && model->damage_info.count > 0;
}

/* K object_placement_get_bsp_policy (@retail 0xd5a70) */
static long object_placement_halo2_bsp_policy(
	struct scenario_object_placement_halo2 const *record)
{
	switch (record->bsp_policy)
	{
	case _scenario_bsp_policy_halo2_default:
		switch (record->source)
		{
		case _object_halo2_source_with_origin_bsp:
			return _object_bsp_policy_halo2_origin_bsp;
		case _object_halo2_source_ignoring_origin_bsp:
			if (record->origin_bsp_index == NONE ||
				(OBJECT_HALO2_TYPE_BIT(record->type) & OBJECT_PLACEMENT_HALO2_TRANSITIONS_MASK))
			{
				return _object_bsp_policy_halo2_allow_transitions;
			}
			return _object_bsp_policy_halo2_origin_bsp;
		}
		return NONE;
	case _scenario_bsp_policy_halo2_allow_transitions:
		return _object_bsp_policy_halo2_allow_transitions;
	case _scenario_bsp_policy_halo2_bsp_mask:
		return _object_bsp_policy_halo2_bsp_mask;
	}
	return NONE;
}

/* K object_placement_is_map_spawn (@retail 0xd59f0) */
static boolean object_placement_halo2_is_map_spawn(
	struct scenario_object_placement_halo2 const *record,
	struct scenario_halo2 *scenario)
{
	boolean creatable = !(record->flags & (1UL << _scenario_placement_halo2_skip_automatic_bit));
	boolean persistent = FALSE;

	if (record->name_index != NONE)
	{
		persistent = TRUE;
	}
	else
	{
		struct scenario_palette_entry_halo2 *entry = object_placement_halo2_palette_entry(record, scenario);

		if (entry && entry->tag_index != NONE)
			persistent = object_placement_halo2_can_persist(record->type, entry->tag_index);
	}
	return creatable && (persistent || record->name_index != NONE ||
		object_placement_halo2_bsp_policy(record) != _object_bsp_policy_halo2_origin_bsp);
}

/* the BSP pass's copy of K object_placement_can_spawn_here (@retail
0xd5910), as K object_placement_spawn_missing_bsp_objects inlines it */
static boolean object_placement_halo2_is_bsp_eligible(
	struct scenario_object_placement_halo2 const *record,
	struct scenario_halo2 *scenario)
{
	short loaded = cache_files_halo2_loaded_structure_index();

	if (record->flags & (1UL << _scenario_placement_halo2_skip_automatic_bit))
		return FALSE;
	if (record->bsp_policy != _scenario_bsp_policy_halo2_bsp_mask)
	{
		return record->origin_bsp_index == NONE || record->origin_bsp_index == loaded || record->name_index != NONE ||
			object_placement_halo2_is_map_spawn(record, scenario);
	}
	return loaded >= 0 && loaded < 16 && (record->bsp_mask & (1U << loaded));
}

/* K matrix4x3_from_euler_angles (@retail, matrix4x3.cpp) as K
angles_get_forward_and_up (@retail 0x11df60) uses it */
static void object_placement_halo2_forward_and_up(
	real_vector3d const *rotation,
	real_vector3d *forward,
	real_vector3d *up)
{
	real cos_roll = (real)cos(rotation->k), sin_roll = (real)sin(rotation->k);
	real cos_pitch = (real)cos(rotation->j), sin_pitch = (real)sin(rotation->j);
	real cos_yaw = (real)cos(rotation->i), sin_yaw = (real)sin(rotation->i);
	real sin_pitch_cos_roll = sin_pitch * cos_roll;
	real sin_pitch_sin_roll = sin_pitch * sin_roll;

	forward->j = sin_yaw * cos_roll - sin_pitch_sin_roll * cos_yaw;
	forward->i = cos_yaw * cos_pitch;
	forward->k = sin_pitch_cos_roll * cos_yaw + sin_yaw * sin_roll;
	up->i = 0.0f - sin_pitch;
	up->j = 0.0f - cos_pitch * sin_roll;
	up->k = cos_pitch * cos_roll;
}

/* K's engine test for scenery with its own multiplayer mask */
static boolean object_placement_halo2_engine_allows(
	unsigned short multiplayer_flags,
	long engine_index)
{
	long bit;

	switch (engine_index)
	{
	case _match_engine_halo2_capture_the_flag: bit = 0; break;
	case _match_engine_halo2_slayer: bit = 1; break;
	case _match_engine_halo2_oddball: bit = 2; break;
	case _match_engine_halo2_king_of_the_hill: bit = 3; break;
	case _match_engine_halo2_juggernaut: bit = 4; break;
	case _match_engine_halo2_territories: bit = 5; break;
	case _match_engine_halo2_assault: bit = 6; break;
	default: return NONE;
	}
	return (multiplayer_flags >> bit) & 1;
}

/* K object_placement_build_from_scenario (@retail 0xd5060) */
static boolean object_placement_halo2_build(
	struct tag_block_halo2 const *palette,
	long type,
	long placement_index,
	struct scenario_object_placement_halo2 const *record,
	boolean start_at_rest,
	struct object_halo2_placement *placement)
{
	boolean create = !((record->flags >> _scenario_placement_halo2_skip_creation_bit) & 1);
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct scenario_palette_entry_halo2 const *entry;
	boolean result = FALSE;
	long i;

	if (type == _object_halo2_scenery && game && game->options.game_mode == _main_halo2_game_mode_multiplayer)
	{
		unsigned short multiplayer_flags = record->multiplayer_flags;

		if (multiplayer_flags != 0 && multiplayer_flags != OBJECT_PLACEMENT_HALO2_ALL_ENGINES_MASK)
		{
			long allows = object_placement_halo2_engine_allows(multiplayer_flags,
				*(long *)((unsigned char *)game + MAIN_HALO2_CURRENT_GAME_ENGINE_INDEX_OFFSET));

			if (allows != NONE)
				create = (boolean)allows;
		}
	}
	if (!create || record->palette_index == NONE)
		return FALSE;
	entry = TAG_BLOCK_HALO2_GET(palette, record->palette_index, struct scenario_palette_entry_halo2);
	if (!entry)
		return FALSE;
	if (entry->tag_index != NONE)
	{
		object_halo2_placement_set_defaults(placement, entry->tag_index);
		placement->position = record->position;
		placement->scale = record->scale > 0.0f ? record->scale : 1.0f;
		object_placement_halo2_forward_and_up(&record->rotation, &placement->forward, &placement->up);
		placement->bsp_policy = (signed char)object_placement_halo2_bsp_policy(record);
		result = TRUE;
		if ((OBJECT_HALO2_TYPE_BIT(type) & OBJECT_PLACEMENT_HALO2_TINTED_MASK) &&
			object_placement_halo2_types[type].placement_size >= SCENARIO_PLACEMENT_COMMON_SIZE_HALO2)
		{
			placement->model_variant_override = record->model_choice_id;
			placement->tint_mask = record->tint_mask;
			/* K unpack_color3f: the bytes of 0x00RRGGBB over 255 */
			for (i = 0; i < SCENARIO_PLACEMENT_TINT_COLOR_COUNT_HALO2; i++)
			{
				placement->tint_colors[i].red = (real)((record->tint_colors[i] >> 16) & 0xFF) / 255.0f;
				placement->tint_colors[i].green = (real)((record->tint_colors[i] >> 8) & 0xFF) / 255.0f;
				placement->tint_colors[i].blue = (real)(record->tint_colors[i] & 0xFF) / 255.0f;
			}
		}
	}
	placement->unique_id = record->unique_id;
	placement->origin_bsp_index = record->origin_bsp_index;
	placement->type = record->type;
	placement->source = record->source;
	if ((start_at_rest && (OBJECT_HALO2_TYPE_BIT(record->type) & OBJECT_PLACEMENT_HALO2_AT_REST_MASK)) ||
		((record->flags >> _scenario_placement_halo2_physics_at_rest_bit) & 1))
	{
		placement->flags |= 1UL << _object_placement_halo2_at_rest_bit;
	}
	else
	{
		placement->flags &= ~(1UL << _object_placement_halo2_at_rest_bit);
	}
	placement->scenario_placement_index = (short)placement_index;
	return result;
}

/* K object_create_from_scenario (object_attachment.cpp @retail 0xbf0f0).
A game here is always local, so K simulation_object_can_create_here's
distributed-client test passes. (The simulation's entities come with it) */
static long object_placement_halo2_create(
	struct scenario_object_placement_halo2 const *record,
	long type,
	long placement_index,
	struct tag_block_halo2 const *palette,
	boolean start_at_rest)
{
	struct object_halo2_placement placement;
	long *names = objects_halo2_globals.indices_by_name;
	long result;

	if (record->palette_index == NONE)
		return NONE;
	if (record->name_index != NONE && record->name_index >= 0 && record->name_index < OBJECTS_HALO2_SCENARIO_NAME_COUNT &&
		names[record->name_index] != NONE)
	{
		return NONE;
	}
	if (!object_placement_halo2_build(palette, type, placement_index, record, start_at_rest, &placement))
		return NONE;
	result = object_halo2_new(&placement);
	if (result == NONE)
		object_placement_halo2_failures++;
	if (result != NONE)
		object_halo2_dispatch_place(result, record);
	if (result != NONE && record->name_index != NONE)
		object_halo2_claim_scenario_name(result, record->name_index);
	return result;
}

/* ---------- public code */

/* K object_placement_allocate_globals (scenario_placement_setup.cpp
@retail 0xd4de0) */
void object_placement_halo2_allocate_globals(
	void)
{
	object_placement_halo2_last_bsp = game_state_halo2_reserve_block("object placement", NULL, 4);
}

/* K object_placement_on_map_load (@retail 0xd4e20) */
void object_placement_halo2_map_begin(
	void)
{
	if (object_placement_halo2_last_bsp)
		*object_placement_halo2_last_bsp = NONE;
	object_placement_halo2_failures = 0;
}

long object_placement_halo2_failure_count(
	void)
{
	return object_placement_halo2_failures;
}

/* K object_placement_spawn_map_objects (@retail 0xd5560). (K collects the
garbage after each object; the objects here make none yet) */
void object_placement_halo2_spawn_map_objects(
	boolean skip_existing)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long type, i;

	if (!scenario || !objects_halo2_globals.headers)
		return;
	for (type = 0; type < OBJECT_HALO2_TYPE_COUNT; type++)
	{
		struct tag_block_halo2 *block = object_placement_halo2_block(scenario, type, FALSE);
		struct tag_block_halo2 *palette = object_placement_halo2_block(scenario, type, TRUE);

		if (!block || !palette)
			continue;
		for (i = 0; i < block->count; i++)
		{
			struct scenario_object_placement_halo2 *record = object_placement_halo2_record(scenario, type, i);

			if (!record)
				break;
			if (skip_existing && object_placement_halo2_find(record) != NONE)
				continue;
			if (object_placement_halo2_is_map_spawn(record, scenario))
				object_placement_halo2_create(record, type, i, palette, TRUE);
		}
	}
}

/* K object_placement_spawn_missing_bsp_objects (@retail 0xd5640): the
placements of the loaded section not yet in the world, unnamed and not
persistent (those are the map's start). Ours marks each type's placements
from that type's own count, where K gives each type a slice of its
placement limit table: the same bits */
void object_placement_halo2_spawn_missing_bsp_objects(
	void)
{
	static unsigned long existing[(OBJECT_PLACEMENT_HALO2_LIMIT + 31) / 32];
	long first_bits[OBJECT_HALO2_TYPE_COUNT];
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct data_halo2_iterator iterator;
	struct object_halo2_header *header;
	long bit_count = 0, type, i;

	if (!scenario || !objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	memset(existing, 0, sizeof(existing));
	for (type = 0; type < OBJECT_HALO2_TYPE_COUNT; type++)
	{
		struct tag_block_halo2 *block = object_placement_halo2_block(scenario, type, FALSE);

		first_bits[type] = block ? bit_count : NONE;
		if (block)
			bit_count += block->count;
	}
	if (bit_count > OBJECT_PLACEMENT_HALO2_LIMIT)
		return;

	data_halo2_iterator_new(&iterator, objects_halo2_globals.headers);
	while ((header = data_halo2_iterator_next(&iterator)) != NULL)
	{
		struct object_halo2 const *object = xbox_pointer(header->object);
		long bit;

		if (!object || object->placement_source > _object_halo2_source_ignoring_origin_bsp ||
			object->object_type >= OBJECT_HALO2_TYPE_COUNT || first_bits[object->object_type] == NONE ||
			object->scenario_placement_index < 0)
		{
			continue;
		}
		bit = first_bits[object->object_type] + object->scenario_placement_index;
		if (bit < bit_count)
			existing[bit >> 5] |= 1UL << (bit & 31);
	}

	for (type = 0; type < OBJECT_HALO2_TYPE_COUNT; type++)
	{
		struct tag_block_halo2 *block = object_placement_halo2_block(scenario, type, FALSE);
		struct tag_block_halo2 *palette = object_placement_halo2_block(scenario, type, TRUE);

		if (!block || !palette)
			continue;
		loop_allocator_halo2_compact(objects_halo2_globals.memory);
		for (i = 0; i < block->count; i++)
		{
			long bit = first_bits[type] + i;
			struct scenario_object_placement_halo2 *record;
			struct scenario_palette_entry_halo2 *entry;

			if (existing[bit >> 5] & (1UL << (bit & 31)))
				continue;
			record = object_placement_halo2_record(scenario, type, i);
			if (!record)
				break;
			if (record->name_index != NONE)
				continue;
			entry = object_placement_halo2_palette_entry(record, scenario);
			if (entry && entry->tag_index != NONE && object_placement_halo2_can_persist(record->type, entry->tag_index))
				continue;
			if (object_placement_halo2_is_bsp_eligible(record, scenario))
				object_placement_halo2_create(record, type, i, palette, TRUE);
		}
	}
}

/* K object_placement_on_bsp_change (@retail 0xd4e60): the section left
remembered. (Hiding, deleting and restoring the objects that can't stay
comes with object activation: the levels that change section are
campaign's) */
void object_placement_halo2_before_bsp_change(
	short structure_index)
{
	if (object_placement_halo2_last_bsp)
		*object_placement_halo2_last_bsp = structure_index;
}

/* K object_placement_on_bsp_load (@retail 0xd4e30): no cutscene skips
placement yet */
void object_placement_halo2_bsp_begin(
	void)
{
	object_placement_halo2_spawn_missing_bsp_objects();
}

/* K object_find_by_identifier, for placements: the live object with the
placement's identifier (its unique ID, type and source, and for
_placement_source_with_origin_bsp its origin too) */
long object_placement_halo2_find(
	struct scenario_object_placement_halo2 const *record)
{
	struct data_halo2_iterator iterator;
	struct object_halo2_header *header;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return NONE;
	data_halo2_iterator_new(&iterator, objects_halo2_globals.headers);
	while ((header = data_halo2_iterator_next(&iterator)) != NULL)
	{
		struct object_halo2 const *object = xbox_pointer(header->object);

		if (object && object->unique_id == record->unique_id && object->object_type == (unsigned char)record->type &&
			object->placement_source == (unsigned char)record->source &&
			(record->source != _object_halo2_source_with_origin_bsp || object->origin_bsp_index == record->origin_bsp_index))
		{
			return iterator.datum_index;
		}
	}
	return NONE;
}

/* (ours, for the headless log and the tests) each type's placements in the
scenario */
void object_placement_halo2_counts(
	long counts[OBJECT_HALO2_TYPE_COUNT])
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long type;

	for (type = 0; type < OBJECT_HALO2_TYPE_COUNT; type++)
	{
		struct tag_block_halo2 *block = scenario ? object_placement_halo2_block(scenario, type, FALSE) : NULL;

		counts[type] = block ? block->count : 0;
	}
}

#endif
