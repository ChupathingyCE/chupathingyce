/*
AI_SQUADS_HALO2.C

Halo 2's squads (ai_halo2.h): the scenario's squads and groups loaded at a
map's start, their spawns at their starting locations, the actors created
for them (the character's unit placed and given its loadout, then the
actor that controls it), the squads' members, and what scripts spawn
(ai_place: K ai_spawn_selection).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/ai/squads/squad_management.cpp, K/src/ai/squads/squad_actor_placement.cpp,
K/src/ai/actor_lifecycle.cpp (actor_create_from_placement,
actor_initialize_unit_loadout), K/src/ai/actor_unit_management.cpp
(actor_initialize_unit_controller), K/src/scripts/ai_script_commands.cpp
(ai_spawn_selection); each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "memory/data_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K squad_management.cpp: 32 starting locations per mask word */
	AI_SQUADS_HALO2_PLACEMENT_MASK_WORDS = 8,
	AI_SQUADS_HALO2_MAXIMUM_LOCATIONS = AI_SQUADS_HALO2_PLACEMENT_MASK_WORDS * 32,
	/* K e_game_difficulty */
	_ai_squads_halo2_difficulty_easy = 0,
	_ai_squads_halo2_difficulty_normal,
	_ai_squads_halo2_difficulty_heroic,
	_ai_squads_halo2_difficulty_legendary,
	/* K squad_management.cpp: a group's squads, parents up to this deep */
	AI_SQUADS_HALO2_GROUP_DEPTH_LIMIT = 32,
	/* K k_character_variant_capacity (actor_unit_management.cpp): the
	model variant indices counted */
	AI_SQUADS_HALO2_CHARACTER_VARIANT_CAPACITY = 64,
	/* K k_character_crouch_settings_size */
	AI_SQUADS_HALO2_CROUCH_SETTINGS_SIZE = 0x10,
};

/* K k_random_multiplier, k_random_increment, k_random_result_shift */
#define AI_SQUADS_HALO2_RANDOM_MULTIPLIER 1664525U
#define AI_SQUADS_HALO2_RANDOM_INCREMENT 1013904223U
#define AI_SQUADS_HALO2_RANDOM_SHIFT 16

/* K g_actor_default_team_table (squad_management.cpp): the default team by
character type, in g_hs_actor_type_names' order */
static short const ai_squads_halo2_default_teams[AI_HALO2_CHARACTER_TYPE_COUNT] =
{
	_ai_halo2_team_covenant, /* elite */
	_ai_halo2_team_prophet, /* jackal */
	_ai_halo2_team_covenant, /* grunt */
	_ai_halo2_team_covenant, /* hunter */
	_ai_halo2_team_covenant, /* engineer */
	_ai_halo2_team_covenant, /* assassin */
	_ai_halo2_team_player, /* player */
	_ai_halo2_team_human, /* marine */
	_ai_halo2_team_human, /* crew */
	_ai_halo2_team_flood, /* combat_form */
	_ai_halo2_team_flood, /* infection_form */
	_ai_halo2_team_flood, /* carrier_form */
	_ai_halo2_team_sentinel, /* monitor */
	_ai_halo2_team_sentinel, /* sentinel */
	NONE, /* none */
	_ai_halo2_team_covenant, /* mounted_weapon */
	_ai_halo2_team_prophet, /* brute */
	_ai_halo2_team_prophet, /* prophet */
	_ai_halo2_team_prophet, /* bugger */
	_ai_halo2_team_flood, /* juggernaut */
};

/* ---------- private code */

static struct ai_globals_halo2 *ai_squads_halo2_globals(void)
{
	return (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
}

static boolean ai_squads_halo2_active(void)
{
	struct ai_globals_halo2 *globals = ai_squads_halo2_globals();

	return globals && globals->active;
}

/* K random_next on g_random_seeds->deterministic_seed: the game's shared
seed (main_halo2_storage.random[0]) */
static unsigned int ai_squads_halo2_random(
	void)
{
	unsigned int *seeds = main_halo2_storage.random;

	if (!seeds)
		return 0;
	seeds[0] = seeds[0] * AI_SQUADS_HALO2_RANDOM_MULTIPLIER + AI_SQUADS_HALO2_RANDOM_INCREMENT;
	return seeds[0] >> AI_SQUADS_HALO2_RANDOM_SHIFT;
}

static short ai_squads_halo2_difficulty(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	if (game && game->options.game_mode == _main_halo2_game_mode_campaign_level)
		return game->options.difficulty;
	return _ai_squads_halo2_difficulty_normal;
}

/* the scenario's character reference's tag, or NONE */
static long ai_squads_halo2_character_tag(
	short character_type_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct tag_reference_halo2 const *reference;

	if (!scenario || character_type_index < 0)
		return NONE;
	reference = TAG_BLOCK_HALO2_GET(&scenario->characters, character_type_index, struct tag_reference_halo2);
	return reference ? reference->index : NONE;
}

/* the weapon palette's tag, or NONE */
static long ai_squads_halo2_weapon_tag(
	short palette_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct scenario_palette_entry_halo2 const *entry;

	if (!scenario || palette_index < 0)
		return NONE;
	entry = TAG_BLOCK_HALO2_GET(&scenario->weapon_palette, palette_index, struct scenario_palette_entry_halo2);
	return entry ? entry->tag_index : NONE;
}

static struct squad_starting_location_halo2 *ai_squads_halo2_location(
	struct squad_definition_halo2 const *definition,
	short location_index)
{
	return TAG_BLOCK_HALO2_GET(&definition->starting_locations, location_index, struct squad_starting_location_halo2);
}

/* K yaw_pitch_get_forward_and_up */
static void ai_squads_halo2_forward_and_up(
	real yaw,
	real pitch,
	real_vector3d *forward,
	real_vector3d *up)
{
	forward->i = (real)(cos(yaw) * cos(pitch));
	forward->j = (real)(sin(yaw) * cos(pitch));
	forward->k = (real)sin(pitch);
	up->i = (real)(-cos(yaw) * sin(pitch));
	up->j = (real)(-sin(yaw) * sin(pitch));
	up->k = (real)cos(pitch);
}

/* K squad_create_from_definition (@retail 0x200c20): the squad's record,
its team from the squad, else the character's unit (or creature), else
the character type's default */
static void ai_squads_halo2_create_from_definition(
	long index,
	struct squad_definition_halo2 const *definition)
{
	long squad_index = data_halo2_datum_new_at_index(main_halo2_storage.squads, index);
	struct squad_halo2 *squad = squad_index == NONE ? NULL :
		data_halo2_datum_get_absolute(main_halo2_storage.squads, index);
	unsigned char team;

	if (!squad)
		return;
	squad->flags = 0;
	if (definition->flags & (1UL << _squad_definition_halo2_start_blind_bit))
		squad->flags |= 1;
	if (definition->flags & (1UL << _squad_definition_halo2_start_deaf_bit))
		squad->flags |= 2;
	squad->first_actor_index = NONE;
	squad->first_vehicle_index = NONE;
	squad->activation_time = NONE;
	squad->inactive_ticks = 0;
	squad->maximum_alertness = 0;
	squad->order_index = NONE;
	squad->pending_order_index = NONE;
	squad->order_delay_ticks = NONE;
	squad->target_object_index = NONE;
	squad->order_start_time = NONE;
	squad->target_area_update_time = NONE;
	squad->spawn_count = 0;
	squad->uses_alternate_areas = 0;
	squad->parent_group_index = definition->parent;
	squad->next_squad_index = NONE;
	squad->bsp_index = NONE;
	memset(squad->enabled_types, 0xFF, sizeof(squad->enabled_types));
	team = (unsigned char)definition->team;
	if (!team)
	{
		long character_index = ai_squads_halo2_character_tag(definition->character_type_index);
		struct character_definition_halo2 *character = character_index == NONE ? NULL :
			tag_get(CHARACTER_HALO2_GROUP_TAG, character_index);

		if (character)
		{
			/* the squad takes the low byte of the tag's team */
			if (character->unit_definition_index != NONE)
			{
				struct unit_definition_halo2 *unit = tag_get(0x756E6974L /* 'unit' */, character->unit_definition_index);

				if (unit)
					team = (unsigned char)unit->unit.default_team;
			}
			else if (character->creature_definition_index != NONE)
			{
				struct creature_definition_halo2 *creature = tag_get(0x63726561L /* 'crea' */, character->creature_definition_index);

				if (creature)
					team = (unsigned char)creature->team;
			}
			if (!team)
			{
				struct character_general_halo2 *general = character_halo2_general_settings(character_index);

				if (general && general->type >= 0 && general->type < AI_HALO2_CHARACTER_TYPE_COUNT)
					team = (unsigned char)ai_squads_halo2_default_teams[general->type];
			}
		}
	}
	squad->team = (signed char)team;
}

/* K squad_find_placed_vehicle (@retail 0x201330) and the vehicle's spawn
request wait on the vehicles (S5): no placed vehicle is found, so a
location with one is unavailable (K squad_mark_unavailable_placements
@retail 0x201460) */
static void ai_squads_halo2_mark_unavailable_placements(
	struct squad_definition_halo2 const *definition,
	unsigned long *blocked)
{
	short i;

	for (i = 0; i < definition->starting_locations.count && i < AI_SQUADS_HALO2_MAXIMUM_LOCATIONS; i++)
	{
		struct squad_starting_location_halo2 const *location = ai_squads_halo2_location(definition, i);

		if (location && location->placement_index != NONE)
			blocked[i >> 5] |= 1UL << (i & 31);
	}
}

static boolean ai_squads_halo2_marked(
	unsigned long const *mask,
	short i)
{
	return (mask[i >> 5] >> (i & 31)) & 1;
}

/* K placement_priority: a preferred location first, then the seat mode */
static short ai_squads_halo2_placement_priority(
	struct squad_starting_location_halo2 const *location)
{
	if (location->flags & (1 << _squad_location_halo2_preferred_bit))
		return SQUAD_LOCATION_HALO2_PREFERRED_PRIORITY;
	return location->vehicle_seat_mode;
}

/* K squad_choose_spawn_placement (@retail 0x2039d0): the highest priority
available and unblocked location, ties broken with one draw; the
available set refilled only once it is empty */
static short ai_squads_halo2_choose_spawn_placement(
	struct squad_definition_halo2 const *definition,
	unsigned long *available,
	unsigned long const *blocked)
{
	short count = (short)definition->starting_locations.count;
	short highest_priority = NONE, highest_priority_count = 0;
	short choice, found, i;

	if (count > AI_SQUADS_HALO2_MAXIMUM_LOCATIONS)
		count = AI_SQUADS_HALO2_MAXIMUM_LOCATIONS;
	for (;;)
	{
		short available_count = 0, blocked_count = 0;

		highest_priority = NONE;
		highest_priority_count = 0;
		for (i = 0; i < count; i++)
		{
			struct squad_starting_location_halo2 const *location = ai_squads_halo2_location(definition, i);

			if (!location)
				continue;
			if (ai_squads_halo2_marked(blocked, i))
				blocked_count++;
			else if (ai_squads_halo2_marked(available, i))
			{
				short priority = ai_squads_halo2_placement_priority(location);

				available_count++;
				if (priority > highest_priority)
				{
					highest_priority = priority;
					highest_priority_count = 1;
				}
				else if (priority == highest_priority)
					highest_priority_count++;
			}
		}
		if (blocked_count == count)
			return NONE;
		if (!available_count && count > 0)
			memset(available, 0xFF, ((count + 31) >> 5) * sizeof(unsigned long));
		else
			break;
	}
	if (!highest_priority_count)
		return NONE;
	choice = highest_priority_count > 1 ?
		(short)((ai_squads_halo2_random() * (unsigned int)highest_priority_count) >> AI_SQUADS_HALO2_RANDOM_SHIFT) : 0;
	for (found = 0, i = 0; i < count; i++)
	{
		struct squad_starting_location_halo2 const *location = ai_squads_halo2_location(definition, i);

		if (location && ai_squads_halo2_marked(available, i) && !ai_squads_halo2_marked(blocked, i) &&
			ai_squads_halo2_placement_priority(location) == highest_priority)
		{
			if (found == choice)
			{
				available[i >> 5] &= ~(1UL << (i & 31));
				return i;
			}
			found++;
		}
	}
	return NONE;
}

/* a weapon of the tag, made to be given (K object_placement_set_defaults
and object_new_from_placement, as game_engine_give_starting_equipment
makes them) */
static long ai_squads_halo2_new_weapon(
	long weapon_tag)
{
	struct object_halo2_placement creation;

	object_halo2_placement_set_defaults(&creation, weapon_tag);
	return object_halo2_new(&creation);
}

/* K actor_initialize_unit_loadout (actor_lifecycle.cpp @retail 0x1e04a0):
the vitality limits by difficulty, the weapons, then the grenades */
static void ai_squads_halo2_initialize_unit_loadout(
	long primary_tag,
	long character_index,
	long unit_index,
	long secondary_tag,
	short grenade_type)
{
	struct character_vitality_halo2 *vitality = character_halo2_block(character_index,
		offsetof(struct character_definition_halo2, vitality_settings), sizeof(struct character_vitality_halo2), 0);
	struct object_halo2 *object = object_halo2_get(unit_index);
	struct ai_halo2_statistics *counts = ai_halo2_statistics();

	if (vitality && object)
	{
		real body, shield;

		switch (ai_squads_halo2_difficulty())
		{
		case _ai_squads_halo2_difficulty_legendary:
			body = vitality->high_difficulty_body_vitality;
			shield = vitality->high_difficulty_shield_vitality;
			if (body <= 0.0f && shield <= 0.0f)
			{
				body = vitality->body_vitality;
				shield = vitality->shield_vitality;
			}
			break;
		case _ai_squads_halo2_difficulty_heroic:
			if (vitality->high_difficulty_body_vitality <= 0.0f && vitality->high_difficulty_shield_vitality <= 0.0f)
			{
				body = vitality->body_vitality;
				shield = vitality->shield_vitality;
			}
			else
			{
				body = (vitality->body_vitality + vitality->high_difficulty_body_vitality) * 0.5f;
				shield = (vitality->high_difficulty_shield_vitality + vitality->shield_vitality) * 0.5f;
			}
			break;
		default:
			body = vitality->body_vitality;
			shield = vitality->shield_vitality;
			break;
		}
		/* K object_set_vitality_limits: the maximums, the current at full */
		if (body > 0.0f || shield > 0.0f)
		{
			object->maximum_body_vitality = body;
			object->maximum_shield_vitality = shield;
		}
	}
	/* a primary strips the unit's weapons first, even if its creation
	fails; grenades stay */
	if (primary_tag != NONE)
	{
		long weapon_index;

		unit_halo2_strip_weapons(unit_index);
		weapon_index = ai_squads_halo2_new_weapon(primary_tag);
		if (weapon_index != NONE)
		{
			if (unit_halo2_give_weapon(unit_index, weapon_index, _unit_halo2_give_weapon_best_immediate))
				counts->weapons_given++;
			else
				object_halo2_request_deletion(weapon_index);
		}
	}
	if (secondary_tag != NONE)
	{
		long weapon_index = ai_squads_halo2_new_weapon(secondary_tag);

		if (weapon_index != NONE)
		{
			struct character_general_halo2 *general = character_halo2_general_settings(character_index);

			if ((general && (general->flags & (1UL << _character_halo2_try_offhand_bit)) &&
				unit_halo2_give_weapon(unit_index, weapon_index, _unit_halo2_give_weapon_offhand)) ||
				unit_halo2_give_weapon(unit_index, weapon_index, _unit_halo2_give_weapon_best_immediate))
			{
				counts->weapons_given++;
			}
			else
			{
				object_halo2_request_deletion(weapon_index);
			}
		}
	}
	/* both ends of the count range are possible */
	if (grenade_type != NONE)
	{
		struct character_grenade_halo2 *settings = ai_halo2_character_grenade_settings(character_index, grenade_type);

		if (settings)
		{
			short lower = settings->minimum_count;
			short upper = (short)(settings->maximum_count + 1);
			long count = (long)((main_halo2_random(main_halo2_deterministic_seed()) * (unsigned long)(upper - lower)) >> 16) + lower;

			unit_halo2_give_grenades(unit_index, grenade_type, (short)count);
			ai_halo2_statistics()->grenades_given += count;
		}
	}
}

/* K actor_initialize_unit_controller (actor_unit_management.cpp @retail
0x1e0160): the actor for the unit, in its squad, on the squad's team (else
the unit's, else the character type's), inactive if the squad starts so;
freed if its unit is outside the loaded level's clusters */
static long ai_squads_halo2_initialize_unit_controller(
	long character_index,
	long squad_index,
	long unit_index,
	boolean start_inactive)
{
	struct squad_halo2 *squad = squad_index == NONE ? NULL : squad_halo2_get(squad_index);
	struct squad_definition_halo2 *definition = squad_index == NONE ? NULL : ai_squads_halo2_definition(squad_index);
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct actor_halo2 *actor;
	long actor_index;
	short team;

	if (unit_index == NONE || character_index == NONE || !unit)
		return NONE;
	actor_index = actor_halo2_create(character_index);
	actor = actor_halo2_get(actor_index);
	if (!actor)
		return NONE;
	ai_actors_halo2_take_control(actor_index, unit_index);
	if (squad_index == NONE)
		ai_squads_halo2_add_unassigned(actor_index);
	else
		ai_squads_halo2_add_actor(actor_index, (short)squad_index, FALSE);
	team = definition ? definition->team : 0;
	if (team != 0)
		ai_actors_halo2_assign_allegiance(actor_index, team);
	else if (unit->team != NONE && unit->team != 0)
		ai_actors_halo2_assign_allegiance(actor_index, unit->team);
	else if (actor->behavior_class >= 0 && actor->behavior_class < AI_HALO2_CHARACTER_TYPE_COUNT)
		ai_actors_halo2_assign_allegiance(actor_index, ai_squads_halo2_default_teams[actor->behavior_class]);
	if (squad && !squad->team && actor->team != 0)
		squad->team = (signed char)actor->team;
	actor->activity_mode = start_inactive ? _actor_halo2_activity_inactive : _actor_halo2_activity_intermediate;
	ai_actors_halo2_refresh_movement_state(actor_index);
	if (actor->object_location.cluster_index == NONE)
	{
		actor_halo2_release(actor_index);
		return NONE;
	}
	return actor_index;
}

/* K actor_choose_character_variant (actor_unit_management.cpp @retail
0x1e06b0): the model variant name for a new unit of the character, 0 (the
model's default) without one. One variant is taken as it is; of several,
the least used among the actors' units of this character (sleeping ones
too) that name one, ties broken by one draw on the deterministic seed (a
draw even for a single survivor). The counts are signed bytes, as K's */
static long ai_squads_halo2_choose_character_variant(
	long character_index)
{
	struct character_definition_halo2 *definition = tag_get(CHARACTER_HALO2_GROUP_TAG, character_index);
	signed char counts[AI_SQUADS_HALO2_CHARACTER_VARIANT_CAPACITY];
	signed char tied_entry_indices[AI_SQUADS_HALO2_CHARACTER_VARIANT_CAPACITY];
	struct character_variant_halo2 const *entry;
	short choice_count = 0, minimum = SHRT_MAX, i;
	long actor_index;

	if (!definition || definition->variants.count <= 0)
		return 0;
	if (definition->variants.count == 1)
	{
		entry = TAG_BLOCK_HALO2_GET(&definition->variants, 0, struct character_variant_halo2);
		return entry ? entry->model_variant_override : 0;
	}
	memset(counts, 0, sizeof(counts));
	for (actor_index = main_halo2_storage.actors && main_halo2_storage.actors->valid ?
			data_halo2_next_index(main_halo2_storage.actors, NONE) : NONE;
		actor_index != NONE; actor_index = data_halo2_next_index(main_halo2_storage.actors, actor_index))
	{
		struct actor_halo2 *actor = actor_halo2_get(actor_index);
		struct object_halo2 *unit;

		if (!actor || actor->character_index != character_index || actor->unit_index == NONE)
			continue;
		unit = object_halo2_get(actor->unit_index);
		if (unit && unit->variant_index >= 0 && unit->variant_index < AI_SQUADS_HALO2_CHARACTER_VARIANT_CAPACITY)
			counts[unit->variant_index]++;
	}
	for (i = 0; i < definition->variants.count; i++)
	{
		entry = TAG_BLOCK_HALO2_GET(&definition->variants, i, struct character_variant_halo2);
		if (entry && entry->model_variant_override && entry->model_variant_index >= 0 &&
			entry->model_variant_index < AI_SQUADS_HALO2_CHARACTER_VARIANT_CAPACITY)
		{
			short count = counts[entry->model_variant_index];

			if (count < minimum)
			{
				tied_entry_indices[0] = (signed char)i;
				choice_count = 1;
				minimum = count;
			}
			else if (count == minimum)
				tied_entry_indices[choice_count++] = (signed char)i;
		}
	}
	if (choice_count > 0)
	{
		short choice = (short)((ai_squads_halo2_random() * (unsigned int)choice_count) >> AI_SQUADS_HALO2_RANDOM_SHIFT);

		entry = TAG_BLOCK_HALO2_GET(&definition->variants, tied_entry_indices[choice], struct character_variant_halo2);
		return entry ? entry->model_variant_override : 0;
	}
	return 0;
}

/* K actor_create_from_placement (actor_lifecycle.cpp @retail 0x1e0850), the
parts that exist: the character's unit at the location, facing its yaw and
pitch, its loadout and its actor; an unalerted start. (A swarm, the
character's substitutes, a first move and flying or climbing starts come
with their systems: swarms are counted) */
static long ai_squads_halo2_create_actor_from_placement(
	long character_index,
	long squad_index,
	struct squad_starting_location_halo2 const *placement)
{
	struct character_definition_halo2 *definition = tag_get(CHARACTER_HALO2_GROUP_TAG, character_index);
	struct character_general_halo2 *general = character_halo2_general_settings(character_index);
	struct squad_definition_halo2 *squad = squad_index == NONE ? NULL : ai_squads_halo2_definition(squad_index);
	struct ai_halo2_statistics *counts = ai_halo2_statistics();
	struct object_halo2_placement creation;
	long actor_index = NONE, unit_index;
	boolean start_inactive;

	if (!definition || !general)
		return NONE;
	start_inactive = squad && (squad->flags & (1UL << _squad_definition_halo2_start_inactive_bit)) ? TRUE : FALSE;
	if (general->flags & (1UL << _character_halo2_swarm_bit))
	{
		counts->swarms_waiting++;
		return NONE;
	}
	if (definition->unit_definition_index == NONE)
		return NONE;
	object_halo2_placement_set_defaults(&creation, definition->unit_definition_index);
	/* K path_point_get_world_position: a node's binding comes with the
	objects' nodes (none on the maps here) */
	creation.position = placement->position.point;
	ai_squads_halo2_forward_and_up(placement->yaw, placement->pitch, &creation.forward, &creation.up);
	/* the placement's variant, else the character's choice; 0 is the
	model's default (K object_set_variant) */
	creation.model_variant_override = placement->variant;
	if (!creation.model_variant_override)
		creation.model_variant_override = ai_squads_halo2_choose_character_variant(character_index);
	unit_index = object_halo2_new(&creation);
	if (unit_index != NONE)
	{
		long primary = NONE, secondary = NONE;
		short primary_index = NONE, secondary_index = NONE, grenade = NONE;

		if (placement->primary_weapon_index != NONE)
			primary_index = placement->primary_weapon_index;
		else if (squad && squad->primary_weapon_index != NONE)
			primary_index = squad->primary_weapon_index;
		primary = ai_squads_halo2_weapon_tag(primary_index);
		if (placement->secondary_weapon_index != NONE)
			secondary_index = placement->secondary_weapon_index;
		else if (squad && squad->secondary_weapon_index != NONE)
			secondary_index = squad->secondary_weapon_index;
		secondary = ai_squads_halo2_weapon_tag(secondary_index);
		/* zero takes the squad's; the others count from one */
		if (placement->grenade_type - 1 != NONE)
			grenade = (short)(placement->grenade_type - 1);
		else if (squad && squad->grenade_type - 1 != NONE)
			grenade = (short)(squad->grenade_type - 1);
		/* (ours) HALO_H2_ENGINE_AI_GRENADE_TYPE: a test's grenade type (0
		human, 1 plasma) for the placements and squads that give none (a
		test's encounter on a map whose squads near each other have none) */
		if (grenade == NONE && getenv("HALO_H2_ENGINE_AI_GRENADE_TYPE"))
			grenade = (short)atoi(getenv("HALO_H2_ENGINE_AI_GRENADE_TYPE"));
		ai_squads_halo2_initialize_unit_loadout(primary, character_index, unit_index, secondary, grenade);
		actor_index = ai_squads_halo2_initialize_unit_controller(character_index, squad_index, unit_index, start_inactive);
	}
	if (actor_index != NONE)
	{
		struct actor_halo2 *actor = actor_halo2_get(actor_index);

		if (placement->flags & (1 << _squad_location_halo2_start_unalerted_bit))
			actor->alert_state = _actor_halo2_alert_inactive;
		counts->actors_created++;
	}
	else
		counts->actors_failed++;
	return actor_index;
}

/* K squad_spawn_actor_at_location (squad_actor_placement.cpp @retail
0x203780): the location's character, else the squad's. (A vehicle's spawn
marker comes with the vehicles; the garbage collection with the objects') */
static long ai_squads_halo2_spawn_actor_at_location(
	short location_index,
	short squad_index)
{
	struct squad_definition_halo2 *definition = ai_squads_halo2_definition(squad_index);
	struct squad_starting_location_halo2 *location;
	short character_type;
	long character_index, actor_index;

	if (location_index == NONE || !definition)
		return NONE;
	location = ai_squads_halo2_location(definition, location_index);
	if (!location)
		return NONE;
	character_type = location->character_type_index != NONE ? location->character_type_index :
		definition->character_type_index;
	character_index = ai_squads_halo2_character_tag(character_type);
	if (character_index == NONE)
		return NONE;
	actor_index = ai_squads_halo2_create_actor_from_placement(character_index, squad_index, location);
	if (actor_index != NONE)
		actor_halo2_get(actor_index)->starting_location_name = location->location_name;
	return actor_index;
}

/* K squad_is_in_group: the squad's parents, up the groups' definitions */
static boolean ai_squads_halo2_in_group(
	long squad_index,
	long group_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct squad_definition_halo2 *definition = ai_squads_halo2_definition(squad_index);
	long parent, depth;

	if (!scenario || !definition)
		return FALSE;
	parent = definition->parent;
	for (depth = 0; parent != NONE && depth < AI_SQUADS_HALO2_GROUP_DEPTH_LIMIT; depth++)
	{
		struct squad_group_definition_halo2 const *group;

		if (parent == group_index)
			return TRUE;
		group = TAG_BLOCK_HALO2_GET(&scenario->squad_groups, parent, struct squad_group_definition_halo2);
		if (!group)
			break;
		parent = group->parent;
	}
	return FALSE;
}

/* K actor_apply_squad_orders (actor_state_and_controls.cpp @retail
0x1e4570): the actor lets go of its firing position. (The order's
camouflage, close approach, vehicle avoidance and alertness come with
their systems) */
static void ai_squads_halo2_apply_actor_orders(
	long actor_index,
	struct scenario_order_halo2 const *order)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_reference_halo2 none;

	if (!actor)
		return;
	none.entry_index = NONE;
	none.block_or_type = NONE;
	ai_firing_positions_halo2_claim(actor_index, none);
	actor->reached_firing_position_flag = FALSE;
	(void)order;
}

/* K squad_set_orders (squad_management.cpp @retail 0x202e90). (The
target-player orders' areas, the order's script and the clumps' alertness
come with their systems) */
static void ai_squads_halo2_set_orders(
	long squad_index,
	short order_index,
	boolean is_own_order)
{
	struct squad_halo2 *squad = squad_halo2_get(squad_index);
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct main_halo2_game_time *time = main_halo2_game_time();

	if (!squad || !scenario)
		return;
	squad->order_start_time = time ? time->game_time : 0;
	squad->pending_order_index = NONE;
	squad->order_delay_ticks = NONE;
	squad->uses_alternate_areas = FALSE;
	if (squad->order_index != order_index ||
		(boolean)((squad->flags >> _squad_halo2_own_order_bit) & 1) != is_own_order)
	{
		struct scenario_order_halo2 *order = order_index >= 0 && order_index < scenario->orders.count ?
			TAG_BLOCK_HALO2_GET(&scenario->orders, order_index, struct scenario_order_halo2) : NULL;
		long actor_index;

		squad->order_index = order_index;
		if (is_own_order)
			squad->flags |= 1 << _squad_halo2_own_order_bit;
		else
			squad->flags &= ~(1 << _squad_halo2_own_order_bit);
		squad->target_object_index = NONE;
		for (actor_index = squad->first_actor_index; actor_index != NONE;)
		{
			struct actor_halo2 *actor = actor_halo2_get(actor_index);

			if (!actor)
				break;
			ai_squads_halo2_apply_actor_orders(actor_index, order);
			actor_index = actor->next_actor_index;
		}
		if (order)
		{
			if (order->style_index == NONE)
				memset(squad->enabled_types, 0xFF, sizeof(squad->enabled_types));
			else if (order->style_index >= 0 && order->style_index < scenario->styles.count)
			{
				struct tag_reference_halo2 *reference = TAG_BLOCK_HALO2_GET(&scenario->styles, order->style_index,
					struct tag_reference_halo2);
				struct ai_style_halo2 *style = reference && reference->index != NONE ?
					tag_get(STYLE_HALO2_GROUP_TAG, reference->index) : NULL;

				if (style)
					memcpy(squad->enabled_types, style->allowed_behavior_bits, sizeof(squad->enabled_types));
			}
		}
		/* (ours) without an order the mask stays: K's default set comes
		with the behaviors' types */
	}
}

/* K squad_initialize_orders_and_activity (squad_initialization.cpp
@retail 0x2011f0), the squad's first order (its own), then the clumps
regrouped. (The groups' orders, the structure binding, the statistics and
the activation come with their systems) */
static void ai_squads_halo2_initialize_orders(
	long squad_index)
{
	struct squad_halo2 *squad = squad_halo2_get(squad_index);
	struct squad_definition_halo2 *definition = ai_squads_halo2_definition(squad_index);
	struct scenario_halo2 *scenario = scenario_halo2_get();

	if (!squad || !definition || !scenario)
		return;
	if (!((squad->flags >> _squad_halo2_orders_initialized_bit) & 1))
	{
		squad->flags |= 1 << _squad_halo2_orders_initialized_bit;
		if (definition->order_index >= 0 && definition->order_index < scenario->orders.count)
			ai_squads_halo2_set_orders(squad_index, definition->order_index, TRUE);
	}
	ai_clumps_halo2_regroup_all();
}

/* ---------- public code */

struct scenario_order_halo2 *ai_squads_halo2_order(
	struct squad_halo2 const *squad)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	if (!squad || !scenario || squad->order_index == NONE)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&scenario->orders, squad->order_index, struct scenario_order_halo2);
}

struct ai_style_halo2 *ai_squads_halo2_actor_style(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct scenario_order_halo2 *order;
	struct tag_reference_halo2 *reference;

	/* the command scripts' styles come with the scripts */
	if (!actor || actor->squad_index == NONE || !scenario)
		return NULL;
	order = ai_squads_halo2_order(squad_halo2_get(actor->squad_index));
	if (!order || order->style_index < 0 || order->style_index >= scenario->styles.count)
		return NULL;
	reference = TAG_BLOCK_HALO2_GET(&scenario->styles, order->style_index, struct tag_reference_halo2);
	return reference && reference->index != NONE ? tag_get(STYLE_HALO2_GROUP_TAG, reference->index) : NULL;
}

unsigned long const *ai_squads_halo2_crouch_settings(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_style_halo2 *style = ai_squads_halo2_actor_style(actor_index);
	long block_offset = offsetof(struct character_definition_halo2, style_blocks) +
		_character_halo2_style_crouch * sizeof(struct character_block_halo2);
	short settings_index = 0;
	void *result;

	if (!actor)
		return NULL;
	if (style)
		settings_index = style->block_indices[0] ? (short)(style->block_indices[0] - 1) : style->default_index;
	/* K: an index past the block's end gives its first entry */
	result = character_halo2_block(actor->character_index, block_offset, AI_SQUADS_HALO2_CROUCH_SETTINGS_SIZE,
		settings_index);
	if (!result)
		result = character_halo2_block(actor->character_index, block_offset, AI_SQUADS_HALO2_CROUCH_SETTINGS_SIZE, 0);
	return (unsigned long const *)result;
}

struct squad_definition_halo2 *ai_squads_halo2_definition(
	long squad_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();

	if (!scenario || squad_index == NONE)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&scenario->squads, squad_index & AI_INDEX_HALO2_VALUE_MASK, struct squad_definition_halo2);
}

/* K squad_load_scenario_definitions (@retail 0x200b30): both pools
emptied, a squad for each of the scenario's and a group for each group.
(K squad_build_group_hierarchy links the groups: ours reads their parents
from the definitions when a script names a group) */
void ai_squads_halo2_load_scenario(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long i;

	if (!main_halo2_storage.squads || !main_halo2_storage.squad_groups)
		return;
	data_halo2_make_valid(main_halo2_storage.squads);
	data_halo2_delete_all(main_halo2_storage.squads);
	data_halo2_make_valid(main_halo2_storage.squad_groups);
	data_halo2_delete_all(main_halo2_storage.squad_groups);
	if (!scenario)
		return;
	for (i = 0; i < scenario->squads.count && i < AI_HALO2_MAXIMUM_SQUADS; i++)
	{
		struct squad_definition_halo2 const *definition = TAG_BLOCK_HALO2_GET(&scenario->squads, i,
			struct squad_definition_halo2);

		if (definition)
			ai_squads_halo2_create_from_definition(i, definition);
	}
	for (i = 0; i < scenario->squad_groups.count && i < AI_HALO2_MAXIMUM_SQUAD_GROUPS; i++)
	{
		struct squad_group_definition_halo2 const *definition = TAG_BLOCK_HALO2_GET(&scenario->squad_groups, i,
			struct squad_group_definition_halo2);
		long group_index = data_halo2_datum_new(main_halo2_storage.squad_groups);
		struct squad_group_halo2 *group = data_halo2_datum_get(main_halo2_storage.squad_groups, group_index);

		if (!group || !definition)
			continue;
		group->next_sibling_index = NONE;
		group->first_child_index = NONE;
		group->first_squad_index = NONE;
		group->order_index = NONE;
		group->unit_count = NONE;
		group->actor_count = NONE;
		group->in_combat = 0;
		group->initial_count = NONE;
		group->combatant_count = NONE;
		group->maximum_alertness = 0;
		group->orders_initialized = 0;
		group->parent_index = definition->parent;
	}
}

/* K squad_spawn_on_map_start (@retail 0x200d80): the squads flagged to
spawn at the start */
void ai_squads_halo2_spawn_on_map_start(
	void)
{
	long index;

	if (!ai_squads_halo2_active())
		return;
	for (index = 0; index < main_halo2_storage.squads->high_water_index; index++)
	{
		struct squad_definition_halo2 *definition;

		if (!data_halo2_datum_get_absolute(main_halo2_storage.squads, index))
			continue;
		definition = ai_squads_halo2_definition(index);
		if (definition && (definition->flags & (1UL << _squad_definition_halo2_spawn_at_start_bit)))
			ai_squads_halo2_spawn(NONE, index, NONE, FALSE);
	}
}

/* K squad_spawn (@retail 0x201520), the parts that exist: the count for
the difficulty, a location chosen for each, the actor spawned there.
(Vehicles, the squad's orders, placement scripts and its first order come
with their systems: vehicle spawns are counted) */
void ai_squads_halo2_spawn(
	short actor_count,
	long squad_index,
	short location_index,
	boolean collect_garbage)
{
	struct squad_halo2 *squad;
	struct squad_definition_halo2 *definition;
	unsigned long available[AI_SQUADS_HALO2_PLACEMENT_MASK_WORDS];
	unsigned long blocked[AI_SQUADS_HALO2_PLACEMENT_MASK_WORDS];
	struct ai_halo2_statistics *counts = ai_halo2_statistics();
	short attempt;

	(void)collect_garbage;
	if (!ai_squads_halo2_active())
		return;
	squad = squad_halo2_get(squad_index);
	definition = ai_squads_halo2_definition(squad_index);
	if (!squad || !definition)
		return;
	if (location_index != NONE)
		actor_count = 1;
	if (actor_count == NONE)
	{
		switch (ai_squads_halo2_difficulty())
		{
		case _ai_squads_halo2_difficulty_heroic:
			actor_count = (short)((definition->normal_count + definition->legendary_count) / 2);
			break;
		case _ai_squads_halo2_difficulty_legendary:
			actor_count = definition->legendary_count;
			break;
		default:
			actor_count = definition->normal_count;
			break;
		}
	}
	memset(available, 0xFF, sizeof(available));
	memset(blocked, 0, sizeof(blocked));
	if (location_index == NONE)
		ai_squads_halo2_mark_unavailable_placements(definition, blocked);
	else
	{
		struct squad_starting_location_halo2 const *location = ai_squads_halo2_location(definition, location_index);

		/* K squad_is_placement_available: a placed vehicle waits */
		if (location && location->placement_index != NONE)
			actor_count = 0;
	}
	counts->squads_spawned++;
	for (attempt = 0; attempt < actor_count; attempt++)
	{
		short chosen = location_index == NONE ? ai_squads_halo2_choose_spawn_placement(definition, available, blocked) :
			location_index;
		struct squad_starting_location_halo2 const *location;
		short vehicle_type_index;

		if (chosen < 0 || chosen >= definition->starting_locations.count)
			continue;
		location = ai_squads_halo2_location(definition, chosen);
		if (!location)
			continue;
		vehicle_type_index = location->vehicle_type_index != NONE ? location->vehicle_type_index :
			definition->vehicle_type_index;
		if (vehicle_type_index != NONE && location->vehicle_seat_mode != SQUAD_LOCATION_HALO2_SPAWN_ACTOR_ONLY)
			counts->vehicles_waiting++;
		if (location->vehicle_seat_mode != SQUAD_LOCATION_HALO2_SPAWN_VEHICLE_ONLY &&
			ai_squads_halo2_spawn_actor_at_location(chosen, (short)squad_index) != NONE)
			squad->spawn_count++;
	}
	ai_squads_halo2_initialize_orders(squad_index);
}

/* K squad_add_actor (@retail 0x203d70), the parts that exist: the actor at
the head of the squad's list, on its team. (The squad's structure change
and its waking come with the squads' activation) */
void ai_squads_halo2_add_actor(
	long actor_index,
	short squad_index,
	boolean keep_team)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct squad_halo2 *squad = squad_halo2_get((unsigned short)squad_index);

	if (!ai_squads_halo2_active() || !actor || !squad)
		return;
	actor->intended_squad_index = NONE;
	actor->next_actor_index = squad->first_actor_index;
	squad->first_actor_index = actor_index;
	actor->squad_index = (unsigned short)squad_index;
	if (actor->team != squad->team && !keep_team)
		ai_actors_halo2_assign_allegiance(actor_index, squad->team);
	squad->actor_count++;
	squad->flags |= 1 << _squad_halo2_update_statistics_bit;
}

/* K squad_remove_actor */
void ai_squads_halo2_remove_actor(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct squad_halo2 *squad = actor ? squad_halo2_get(actor->squad_index) : NULL;
	long *link;

	if (!actor || !squad)
		return;
	for (link = &squad->first_actor_index; *link != NONE;)
	{
		struct actor_halo2 *member = actor_halo2_get(*link);

		if (!member)
			break;
		if (*link == actor_index)
		{
			*link = actor->next_actor_index;
			break;
		}
		link = &member->next_actor_index;
	}
	actor->next_actor_index = NONE;
	actor->squad_index = NONE;
	if (squad->actor_count > 0)
		squad->actor_count--;
	squad->flags |= 1 << _squad_halo2_update_statistics_bit;
}

/* K actor_add_to_unassigned_list */
void ai_squads_halo2_add_unassigned(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_globals_halo2 *globals = ai_squads_halo2_globals();

	if (!actor || !globals)
		return;
	actor->is_unassigned = TRUE;
	actor->next_actor_index = globals->first_unassigned_actor_index;
	globals->first_unassigned_actor_index = actor_index;
}

/* K actor_remove_from_unassigned_list */
void ai_squads_halo2_remove_unassigned(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_globals_halo2 *globals = ai_squads_halo2_globals();
	long *link;

	if (!actor || !globals || !actor->is_unassigned)
		return;
	for (link = &globals->first_unassigned_actor_index; *link != NONE;)
	{
		struct actor_halo2 *member = actor_halo2_get(*link);

		if (!member)
			break;
		if (*link == actor_index)
		{
			*link = actor->next_actor_index;
			break;
		}
		link = &member->next_actor_index;
	}
	actor->next_actor_index = NONE;
	actor->is_unassigned = FALSE;
}

/* K squad_update_all, the part that exists: each squad's counts and its
center from its members (K squad_update_statistics). (Activation, orders
and their transitions come with the orders) */
void ai_squads_halo2_update_all(
	void)
{
	long index;

	if (!ai_squads_halo2_active())
		return;
	for (index = 0; index < main_halo2_storage.squads->high_water_index; index++)
	{
		struct squad_halo2 *squad = data_halo2_datum_get_absolute(main_halo2_storage.squads, index);
		long actor_index;
		short units = 0;

		if (!squad || !(squad->flags & (1 << _squad_halo2_update_statistics_bit)))
			continue;
		squad->position.x = squad->position.y = squad->position.z = 0.0f;
		for (actor_index = squad->first_actor_index; actor_index != NONE;)
		{
			struct actor_halo2 *actor = actor_halo2_get(actor_index);

			if (!actor)
				break;
			if (actor->unit_index != NONE)
			{
				squad->position.x += actor->position.x;
				squad->position.y += actor->position.y;
				squad->position.z += actor->position.z;
				units++;
			}
			actor_index = actor->next_actor_index;
		}
		squad->unit_count = units;
		squad->flags &= ~(1 << _squad_halo2_update_statistics_bit);
	}
}

/* K ai_spawn_selection (ai_script_commands.cpp @retail 0x273480): a squad,
a group's squads or one starting location */
void ai_squads_halo2_spawn_selection(
	long ai_index)
{
	struct ai_globals_halo2 *globals = ai_squads_halo2_globals();
	long type;

	if (ai_index == NONE || !globals)
		return;
	type = ((unsigned long)ai_index) >> AI_INDEX_HALO2_TYPE_SHIFT;
	if (type == _ai_index_halo2_squad || type == _ai_index_halo2_squad_group)
	{
		long value = ai_index & AI_INDEX_HALO2_VALUE_MASK;
		long index;

		if (!main_halo2_storage.squads)
			return;
		for (index = 0; index < main_halo2_storage.squads->high_water_index; index++)
		{
			if (!data_halo2_datum_get_absolute(main_halo2_storage.squads, index))
				continue;
			if ((type == _ai_index_halo2_squad && index == value) ||
				(type == _ai_index_halo2_squad_group && ai_squads_halo2_in_group(index, value)))
				ai_squads_halo2_spawn(NONE, index, NONE, TRUE);
		}
		globals->last_spawn_selection = ai_index;
	}
	else if (type == _ai_index_halo2_starting_location)
	{
		short squad_index = (short)((ai_index >> 16) & AI_INDEX_HALO2_LOCATION_SQUAD_MASK);
		short location_index = (short)ai_index;
		struct squad_definition_halo2 *definition = ai_squads_halo2_definition(squad_index);

		if (definition && location_index >= 0 && location_index < definition->starting_locations.count)
		{
			ai_squads_halo2_spawn(1, squad_index, location_index, TRUE);
			globals->last_spawn_selection = (unsigned short)squad_index;
		}
	}
}

/* (ours) HALO_H2_ENGINE_AI_PLACE: squads placed by name at the start, each
"name" or "name:team", comma separated; a team given overrides the squad's
(a test's encounter on a map whose squads are all friends) */
long ai_squads_halo2_place_from_text(
	char const *text)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long placed = 0;

	if (!text || !scenario || !ai_squads_halo2_active())
		return 0;
	while (*text)
	{
		char name[40];
		size_t length = strcspn(text, ",:");
		short team = NONE;
		long index;

		if (length >= sizeof(name))
			length = sizeof(name) - 1;
		memcpy(name, text, length);
		name[length] = 0;
		text += strcspn(text, ",:");
		if (*text == ':')
		{
			team = (short)strtol(text + 1, NULL, 10);
			text += strcspn(text, ",");
		}
		if (*text == ',')
			text++;
		/* "ally=A-B": the alliance a script's ai_allegiance would make */
		if (!strncmp(name, "ally=", 5))
		{
			char *end;
			short team_a = (short)strtol(name + 5, &end, 10);

			if (*end == '-')
				ai_scripts_halo2_create_team_alliance(team_a, (short)strtol(end + 1, NULL, 10));
			continue;
		}
		for (index = 0; index < scenario->squads.count && index < AI_HALO2_MAXIMUM_SQUADS; index++)
		{
			struct squad_definition_halo2 *definition = ai_squads_halo2_definition(index);
			struct squad_halo2 *squad = squad_halo2_get(index);
			long actor_index;

			if (!definition || !squad || strncmp(definition->name, name, sizeof(definition->name)))
				continue;
			if (team != NONE)
				squad->team = (signed char)team;
			ai_squads_halo2_spawn(NONE, index, NONE, FALSE);
			for (actor_index = squad->first_actor_index; team != NONE && actor_index != NONE;)
			{
				struct actor_halo2 *actor = actor_halo2_get(actor_index);

				if (!actor)
					break;
				ai_actors_halo2_assign_allegiance(actor_index, team);
				actor_index = actor->next_actor_index;
			}
			placed++;
			break;
		}
	}
	return placed;
}

/* (ours) the scenario's squads in the log, one line each: its name, team,
character, counts, starting locations and where the first is, its flags */
void ai_squads_halo2_describe(
	void (*log_line)(char const *format, ...))
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long index;

	if (!scenario)
		return;
	log_line("halo2 ai: %ld squads, %ld groups, %ld characters, %ld orders, %ld zones", scenario->squads.count,
		scenario->squad_groups.count, scenario->characters.count, scenario->orders.count, scenario->zones.count);
	for (index = 0; index < scenario->squads.count && index < AI_HALO2_MAXIMUM_SQUADS; index++)
	{
		struct squad_definition_halo2 *definition = ai_squads_halo2_definition(index);
		struct squad_starting_location_halo2 *first;
		struct squad_halo2 *squad = squad_halo2_get(index);

		if (!definition)
			continue;
		first = ai_squads_halo2_location(definition, 0);
		log_line("halo2 ai: squad %ld %.32s team %d (%d) character %d counts %d %d locations %ld%s at %.2f %.2f %.2f "
			"flags %08lx zone %d order %d", index, definition->name, definition->team, squad ? squad->team : -1,
			definition->character_type_index, definition->normal_count, definition->legendary_count,
			definition->starting_locations.count, first && first->character_type_index != NONE ? " (own characters)" : "",
			first ? first->position.point.x : 0.0f, first ? first->position.point.y : 0.0f,
			first ? first->position.point.z : 0.0f, (unsigned long)definition->flags, definition->starting_zone,
			definition->order_index);
	}
}

#endif
