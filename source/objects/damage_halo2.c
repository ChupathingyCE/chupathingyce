/*
DAMAGE_HALO2.C

Halo 2's damage (damage_halo2.h): the vitality limits, a damage effect's
hit on an object and its carriers (K damage_apply_to_object), the shield's
share and its overflow, the body's armor and the body's depletion.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/weapons/damage.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "objects/damage_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "units/unit_damage_halo2.h"
#include "game/game_engine_halo2.h"
#include "main/main_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include "units/vehicles_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K k_damage_info_* (damage.cpp) in s_damage_info's flags */
	DAMAGE_HALO2_INFO_SHIELD_COVERS_CHILDREN = 0x1,
	DAMAGE_HALO2_INFO_BODY_COVERS_CHILDREN = 0x2,
	DAMAGE_HALO2_INFO_SKIP_PARENT_BODY = 0x10,
	DAMAGE_HALO2_INFO_PROTECTED_BODY = 0x20,
	DAMAGE_HALO2_INFO_SKIP_PARENT_SHIELD = 0x40,
	DAMAGE_HALO2_INFO_CANNOT_DIE = 0x80,

	/* K damage.h: the event's flags, the effect's hit rules */
	DAMAGE_HALO2_EVENT_BLAST = 0x1,
	DAMAGE_HALO2_EVENT_KILL_OUTRIGHT = 0x4,
	DAMAGE_HALO2_EVENT_NO_REACTION = 0x10,
	DAMAGE_HALO2_EVENT_SKIP_SHIELD = 0x20,
	DAMAGE_HALO2_EVENT_UNSCORED = 0x80,
	DAMAGE_HALO2_EVENT_PASSED_TO_RIDER = 0x200,
	DAMAGE_HALO2_RULE_PENETRATE_PROTECTION = 0x20,
	DAMAGE_HALO2_RULE_SKIP_BODY = 0x40,
	DAMAGE_HALO2_RULE_SKIP_SHIELD = 0x200,
	DAMAGE_HALO2_SIDE_EFFECT_DRAIN_SHIELD = 3,
	/* K game_loop.h _simulation_distributed_client */
	DAMAGE_HALO2_SIMULATION_DISTRIBUTED_CLIENT = 4,
	DAMAGE_HALO2_CATEGORY_IGNORE_CAPACITY_DIFFICULTY = 1,

	/* K k_permanent_shield_stun, k_maximum_damage_objects_in_chain */
	DAMAGE_HALO2_PERMANENT_SHIELD_STUN = 0x7FFF,
	DAMAGE_HALO2_CHAIN_LIMIT = 16,

	/* K k_global_material_size and the globals' damage table at 0xd0 */
	DAMAGE_HALO2_GLOBAL_MATERIAL_SIZE = 0xB4,
	DAMAGE_HALO2_GLOBALS_DAMAGE_TABLE_OFFSET = 0xD0,
};

#define DAMAGE_HALO2_EPSILON 0.0001f

/* ---------- structures */

/* K s_damage_info (model_tag.h), 0xf8 */
struct damage_halo2_info
{
	unsigned long flags;
	byte unknown04[4];
	short default_region_index;
	byte unknown0a[0x28 - 0xA];
	real maximum_body_vitality;
	real body_stun_damage_threshold;
	real body_stun_time;
	byte unknown34[0x8C - 0x34];
	real maximum_shield_vitality;
	byte unknown90[4];
	real shield_stun_damage_threshold;
	real shield_stun_time;
	byte unknown9c[4];
	real shield_damaged_threshold;
	byte unknowna4[0xBC - 0xA4];
	struct tag_block_halo2 regions;
	struct tag_block_halo2 node_reactions;
	short shield_material_index;
	short default_material_index;
	byte unknownd0[0xF8 - 0xD0];
};
typedef char damage_halo2_info_check[sizeof(struct damage_halo2_info) == 0xF8 ? 1 : -1];

/* K s_damage_effect_definition (damage.h) at 0x10 of a 'jpt!' tag */
struct damage_halo2_effect
{
	byte area[0x10];
	short side_effect;
	short category;
	unsigned long flags;             /* the hit rules */
	real ray_spread;
	real minimum_damage;
	real damage_lower;
	real damage_upper;
	byte unknown28[0x40 - 0x28];
	real impulse;                    /* K s_damage_effect_definition at 0x30 */
	byte unknown44[0x50 - 0x44];
	long damage_group;               /* string ids for the armor table */
	long damage_group_b;
};

/* K s_damage_object_result, the parts that exist */
struct damage_halo2_result
{
	real base_damage;
	real damage;
	real shield_damage;
	real body_damage;
	struct damage_halo2_info const *info;
	short reaction_animation_index; /* the hit node's, NONE none */
	boolean body_depleted;
};

/* K s_damage_node (damage.cpp), 0x10: a node's reaction animation */
struct damage_halo2_node
{
	short reaction_animation_index;
	byte unknown02[0x10 - 2];
};
typedef char damage_halo2_node_check[sizeof(struct damage_halo2_node) == 0x10 ? 1 : -1];

/* ---------- globals */

static struct
{
	long hits;
	long depleted;
	long first_depleting_hit;        /* the hit that first emptied a body, 0 none */
} damage_halo2;

/* ---------- private code */

static struct damage_halo2_info const *damage_halo2_object_info(
	long object_index)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = object ?
		tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	struct model_definition_halo2 const *model = definition && definition->model.index != NONE ?
		tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index) : NULL;

	return model ? TAG_BLOCK_HALO2_GET(&model->damage_info, 0, struct damage_halo2_info) : NULL;
}

/* K global_material_get_by_index (material_impact_response.cpp): the
globals' material's armor groups (at 0xc and 0x10), FALSE for NONE */
static boolean damage_halo2_material_armor(
	short material_index,
	long *armor_a,
	long *armor_b)
{
	struct globals_halo2 *globals = globals_halo2_get();
	unsigned char const *material;

	if (!globals || material_index == NONE || material_index < 0 || material_index >= globals->materials.count)
		return FALSE;
	material = tag_block_halo2_element(&globals->materials, material_index, DAMAGE_HALO2_GLOBAL_MATERIAL_SIZE);
	if (!material)
		return FALSE;
	memcpy(armor_a, material + 0xC, sizeof(*armor_a));
	memcpy(armor_b, material + 0x10, sizeof(*armor_b));
	return TRUE;
}

/* the sorted search of K binary_search_elements with
cache_tag_group_compare: the element whose first long is key */
static long damage_halo2_find_sorted(
	struct tag_block_halo2 const *block,
	long element_size,
	long key)
{
	long low = 0, high = block->count - 1;

	while (low <= high)
	{
		long middle = (low + high) / 2;
		long value;

		memcpy(&value, tag_block_halo2_element(block, middle, element_size), sizeof(value));
		if (value == key)
			return middle;
		if ((unsigned long)value < (unsigned long)key)
			low = middle + 1;
		else
			high = middle - 1;
	}
	return NONE;
}

/* K damage_get_armor_multiplier (@retail 0xd5bc0): the product of the
damage table's factors for both groups against both armors, 1 for a pair
the table doesn't have */
static real damage_halo2_armor_multiplier(
	long group_a,
	long group_b,
	long armor_a,
	long armor_b)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct tag_block_halo2 const *tables;
	unsigned char const *table;
	long groups[2], armors[2], i, j;
	real result = 1.0f;

	if (!globals)
		return result;
	tables = (struct tag_block_halo2 const *)((unsigned char const *)globals + DAMAGE_HALO2_GLOBALS_DAMAGE_TABLE_OFFSET);
	table = tables->count > 0 ? tag_block_halo2_element(tables, 0, (long)sizeof(struct tag_block_halo2)) : NULL;
	if (!table)
		return result;
	groups[0] = group_a;
	groups[1] = group_b;
	armors[0] = armor_a;
	armors[1] = armor_b;
	for (i = 0; i < 2; i++)
	{
		struct tag_block_halo2 const *group_block = (struct tag_block_halo2 const *)table;
		long group_index = damage_halo2_find_sorted(group_block, 0xC, groups[i]);
		unsigned char const *group;

		if (group_index == NONE)
			continue;
		group = tag_block_halo2_element(group_block, group_index, 0xC);
		for (j = 0; j < 2; j++)
		{
			struct tag_block_halo2 const *modifiers = (struct tag_block_halo2 const *)(group + 4);
			long modifier_index = damage_halo2_find_sorted(modifiers, 8, armors[j]);

			if (modifier_index != NONE)
			{
				real multiplier;

				memcpy(&multiplier, (unsigned char const *)tag_block_halo2_element(modifiers, modifier_index, 8) + 4,
					sizeof(multiplier));
				result *= multiplier;
			}
		}
	}
	return result;
}

/* K object_body_capacity (@retail 0xd5d20) and object_shield_capacity
(@retail 0xd5d80). (The campaign difficulty's allegiance factors come with
campaign: outside it they are 1) */
static real damage_halo2_body_capacity(
	long object_index)
{
	return object_halo2_get(object_index)->maximum_body_vitality;
}

static real damage_halo2_shield_capacity(
	long object_index)
{
	return object_halo2_get(object_index)->maximum_shield_vitality;
}

static real damage_halo2_random_range(
	real lower,
	real upper)
{
	unsigned int *seed = main_halo2_deterministic_seed();
	real fraction = (real)main_halo2_random(seed) * (1.0f / 65535.0f);

	return lower + (upper - lower) * fraction;
}

/* K damage_get_target_player (@retail 0xd7ae0): the
player of the first unit from the object out through its carriers */
static long damage_halo2_target_player(
	long object_index)
{
	while (object_index != NONE)
	{
		struct object_halo2_header const *header = object_halo2_header_get(object_index);

		if (header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
		{
			struct unit_halo2 const *unit = unit_halo2_get(object_index);

			return unit ? unit->controlling_player : NONE;
		}
		object_index = object_halo2_get(object_index)->parent_index;
	}
	return NONE;
}

/* K damage_calculate_base_amount (@retail 0xd9b60): a random amount
between the bounds (none drawn when they are equal), blended with the
minimum by the scale; in a multiplayer game scaled between the players (K
game_engine_damage_scale_between_players), a zero clearing the shield's
bypass. (The actors' outgoing damage and the campaign's teams come with
their systems) */
static real damage_halo2_base_amount(
	struct damage_halo2_event *event,
	struct damage_halo2_effect const *effect,
	long object_index)
{
	real amount = effect->damage_lower;

	if (amount != effect->damage_upper)
		amount = damage_halo2_random_range(effect->damage_lower, effect->damage_upper);
	amount = ((1.0f - event->scale) * effect->minimum_damage + amount * event->scale) * event->damage_multiplier;
	if (game_engine_halo2_is_active())
	{
		real scale = game_engine_halo2_damage_scale_between_players(event->owner.player_index,
			damage_halo2_target_player(object_index));

		amount = scale * amount;
		if (scale == 0.0f)
			event->in_shield_bypass_radius = FALSE;
	}
	return amount;
}

/* K object_mark_shield_depleted (@retail) */
static void damage_halo2_mark_shield_depleted_at(
	struct object_halo2 *object)
{
	if (!((object->vitality_flags >> _damage_halo2_shield_depleted_bit) & 1))
	{
		object->recent_shield_damage = 0.0f;
		object->vitality_flags |= 1U << _damage_halo2_shield_depleted_bit;
	}
}

/* K object_mark_body_depleted (@retail 0xd6800), the parts that exist: the
flags, and a unit no longer active. (The regions destroyed on depletion,
the riders' kills and the parent vehicle's deferred death come with them) */
void damage_halo2_mark_body_depleted(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if ((object->vitality_flags >> _damage_halo2_body_depleted_bit) & 1)
		return;
	object->vitality_flags |= 1U << _damage_halo2_body_depleted_bit;
	damage_halo2_mark_shield_depleted_at(object);
	damage_halo2.depleted++;
	if (!damage_halo2.first_depleting_hit)
		damage_halo2.first_depleting_hit = damage_halo2.hits;
	if (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK)
		unit_halo2_set_active(object_index, FALSE);
}

/* K damage_apply_to_shield (@retail 0xd9110): the shield's share with its
armor factor, the overflow back to the body without it, the stun that
delays the recharge. (The shield effects come with the effects) */
static void damage_halo2_apply_to_shield(
	long object_index,
	struct damage_halo2_effect const *effect,
	struct damage_halo2_event *event,
	struct damage_halo2_result *result)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	real body_damage = result->damage;
	real shield_damage = body_damage > 0.0f ? body_damage : 0.0f;
	real vitality = object->shield_vitality > 0.0f ? object->shield_vitality : 0.0f;

	object->shield_vitality = vitality;
	if (vitality == 0.0f)
		shield_damage = 0.0f;
	if ((object->vitality_flags >> _damage_halo2_shield_overcharging_bit) & 1)
	{
		body_damage = 0.0f;
	}
	else if (!((object->vitality_flags >> _damage_halo2_invulnerable_bit) & 1))
	{
		real maximum_shield = damage_halo2_shield_capacity(object_index);
		real inverse_maximum_shield = maximum_shield > 0.0f ? 1.0f / maximum_shield : 0.0f;
		real multiplier = 1.0f;
		real fraction;
		long armor_a, armor_b;

		if (!event->in_shield_bypass_radius)
			body_damage -= shield_damage;
		if (shield_damage > 0.0f && damage_halo2_material_armor(result->info->shield_material_index, &armor_a, &armor_b))
			multiplier = damage_halo2_armor_multiplier(effect->damage_group, effect->damage_group_b, armor_a, armor_b);
		shield_damage = multiplier * shield_damage;
		fraction = inverse_maximum_shield * shield_damage;
		result->shield_damage = fraction;
		object->shield_vitality -= fraction;
		if (object->shield_vitality > 0.0f && effect->side_effect == DAMAGE_HALO2_SIDE_EFFECT_DRAIN_SHIELD &&
			event->in_shield_bypass_radius)
		{
			object->shield_vitality = 0.0f;
		}
		if (object->shield_vitality <= 0.0f)
		{
			if (object->shield_vitality < 0.0f)
			{
				real overflow = (0.0f - object->shield_vitality) * maximum_shield;

				if (overflow > 0.0f && multiplier > DAMAGE_HALO2_EPSILON)
					body_damage += overflow * (1.0f / multiplier);
				object->shield_vitality = 0.0f;
			}
			damage_halo2_mark_shield_depleted_at(object);
		}
		if (!((object->vitality_flags >> _damage_halo2_shield_damaged_bit) & 1) &&
			result->info->shield_damaged_threshold > object->shield_vitality)
		{
			object->vitality_flags |= 1U << _damage_halo2_shield_damaged_bit;
		}
		if (shield_damage > result->info->shield_stun_damage_threshold ||
			(object->shield_vitality == 0.0f && body_damage > DAMAGE_HALO2_EPSILON) ||
			(effect->side_effect == DAMAGE_HALO2_SIDE_EFFECT_DRAIN_SHIELD && event->in_shield_bypass_radius))
		{
			struct main_halo2_game_time const *time = main_halo2_game_time();

			if (object->shield_stun_ticks != DAMAGE_HALO2_PERMANENT_SHIELD_STUN && time)
				object->shield_stun_ticks = (short)lrintf((real)time->ticks_per_second * result->info->shield_stun_time);
		}
	}
	result->damage = body_damage;
}

/* K damage_apply_body_resistance (@retail 0xd9020) and
damage_apply_to_body (@retail 0xd8cb0), the parts that exist: the armor of
the event's material, the body's loss, the floor of an object that cannot
die, depletion at zero, the stun. (Lethal regions, the regions' stages and
absorption, riders, the allegiance factor and blast effects come with
their systems) */
static void damage_halo2_apply_to_body(
	long object_index,
	struct damage_halo2_effect const *effect,
	struct damage_halo2_event *event,
	struct damage_halo2_result *result)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct damage_halo2_info const *info = result->info;
	real damage = result->damage;
	long armor_a, armor_b;

	if ((object->vitality_flags >> _damage_halo2_invulnerable_bit) & 1)
		damage = 0.0f;
	if ((info->flags & DAMAGE_HALO2_INFO_PROTECTED_BODY) && !(effect->flags & DAMAGE_HALO2_RULE_PENETRATE_PROTECTION))
		damage = 0.0f;
	if (damage_halo2_material_armor(event->material_index, &armor_a, &armor_b))
		damage = damage_halo2_armor_multiplier(effect->damage_group, effect->damage_group_b, armor_a, armor_b) * damage;
	if (damage > 0.0f)
	{
		real maximum_body = damage_halo2_body_capacity(object_index);
		real inverse_maximum_body = maximum_body > 0.0f ? 1.0f / maximum_body : 0.0f;
		real body_damage = inverse_maximum_body * damage;

		object->body_vitality -= body_damage;
		if (((info->flags & DAMAGE_HALO2_INFO_CANNOT_DIE) || ((object->vitality_flags >> _damage_halo2_cannot_die_bit) & 1)) &&
			DAMAGE_HALO2_EPSILON > object->body_vitality)
		{
			object->body_vitality = DAMAGE_HALO2_EPSILON;
		}
		result->body_damage = body_damage;
	}
	if (object->maximum_body_vitality * object->body_vitality <= 0.0f &&
		!((object->vitality_flags >> _damage_halo2_body_depleted_bit) & 1))
	{
		damage_halo2_mark_body_depleted(object_index);
		object = object_halo2_get(object_index);
		result->body_depleted = TRUE;
	}
	if (damage > info->body_stun_damage_threshold)
	{
		struct main_halo2_game_time const *time = main_halo2_game_time();

		if (time)
			object->body_stun_ticks = (short)lrintf((real)time->ticks_per_second * info->body_stun_time);
	}
	result->damage -= damage;
}

/* ---------- public code */

void damage_halo2_mark_shield_depleted(
	long object_index)
{
	damage_halo2_mark_shield_depleted_at(object_halo2_get(object_index));
}

void damage_halo2_set_vitality_limits(
	long object_index)
{
	damage_halo2_set_vitality_limits_to(object_index, NULL, NULL);
}

void damage_halo2_set_vitality_limits_to(
	long object_index,
	real const *maximum_body_vitality,
	real const *maximum_shield_vitality)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct damage_halo2_info const *info = damage_halo2_object_info(object_index);
	real maximum_body = info ? info->maximum_body_vitality : 0.0f;
	real maximum_shield = info ? info->maximum_shield_vitality : 0.0f;

	if (maximum_body_vitality)
		maximum_body = *maximum_body_vitality;
	if (maximum_shield_vitality)
		maximum_shield = *maximum_shield_vitality;
	object->maximum_body_vitality = maximum_body;
	object->maximum_shield_vitality = maximum_shield;
	object->body_vitality = maximum_body > 0.0f ? 1.0f : 0.0f;
	object->shield_vitality = maximum_shield > 0.0f ? 1.0f : 0.0f;
}

void damage_halo2_event_initialize(
	struct damage_halo2_event *event,
	long definition_index)
{
	memset(event, 0, sizeof(*event));
	event->definition_index = definition_index;
	event->material_index = NONE;
	event->owner.object_index = NONE;
	event->owner.player_index = NONE;
	event->owner.team = NONE;
	event->scale = 1.0f;
	event->damage_multiplier = 1.0f;
	event->shot_identifier = NONE;
}

/* K damage_apply_aftermath (@retail 0xd7590), the parts that exist, with
the report K damage_build_object_report (@retail 0xd7400) makes: an
unscored hit's flag travels in the event (K k_damage_unscored); a unit's
death on a machine that runs the rules is scored (K
game_engine_score_unit_death), then the unit takes the hit (K
unit_on_damaged). (The impulses, the hints, the deletion and the
simulation's event come with them) */
static void damage_halo2_apply_aftermath(
	struct damage_halo2_event const *event,
	struct damage_halo2_effect const *effect,
	struct damage_halo2_result const *result,
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct unit_damage_halo2_report report;
	boolean distributed_client = game && game->options.simulation_mode == DAMAGE_HALO2_SIMULATION_DISTRIBUTED_CLIENT;

	if (!header || !(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
		return;
	report.definition_index = event->definition_index;
	report.owner = event->owner;
	report.shield_damage = result->shield_damage;
	report.body_damage = result->body_damage;
	report.damage_category = effect->category;
	report.damage_kind = event->damage_kind;
	report.body_depleted = result->body_depleted && !distributed_client;
	/* K damage_build_object_report's reaction parts: the node's variant,
	the blow's direction, the suppression, then the unit's choice (K
	unit_set_reaction_to_damage). (A blast's node direction comes with the
	area damage) */
	report.reaction_animation_index = result->reaction_animation_index;
	report.direction = event->direction;
	report.no_reaction = (event->flags & DAMAGE_HALO2_EVENT_NO_REACTION) != 0;
	report.force_reaction = FALSE;
	report.effect_flags = effect->flags;
	report.side_effect = effect->side_effect;
	report.impulse = effect->impulse;
	report.reaction_type = 0;
	unit_damage_halo2_set_reaction_to_damage(object_index, &report);
	if (!distributed_client && !(event->flags & DAMAGE_HALO2_EVENT_UNSCORED) && report.body_depleted)
		game_engine_halo2_score_unit_death(object_index, event->owner.player_index, event->owner.team, event->damage_kind);
	unit_damage_halo2_on_damaged(object_index, &report);
}

/* the chain from the target out through its carriers, each carrier
first; an object without damage info passes the hit on untouched. (Kills
outright and from behind, the shot log, reaction animations, riders,
constraints and the AI come with their systems; each object's report
goes to damage_halo2_apply_aftermath) */
void damage_halo2_apply_to_object(
	struct damage_halo2_event *event,
	long object_index,
	short node_index,
	short region_index,
	short material_index)
{
	unsigned char const *tag = tag_get(DAMAGE_EFFECT_HALO2_GROUP_TAG, event->definition_index);
	struct damage_halo2_effect const *effect = (struct damage_halo2_effect const *)tag;
	struct damage_halo2_info const *target_info;
	long objects[DAMAGE_HALO2_CHAIN_LIMIT], object_count = 0, i;
	boolean allow_parent_body = TRUE, allow_parent_shield = TRUE, recorded = FALSE;
	real amount, damage;

	(void)region_index;
	if (!effect || !object_halo2_get(object_index))
		return;
	damage_halo2.hits++;
	amount = damage_halo2_base_amount(event, effect, object_index);
	damage = amount;
	if (event->flags & (DAMAGE_HALO2_EVENT_BLAST | DAMAGE_HALO2_EVENT_KILL_OUTRIGHT | DAMAGE_HALO2_EVENT_PASSED_TO_RIDER))
	{
		objects[object_count++] = object_index;
	}
	else
	{
		long index;

		for (index = object_index; index != NONE && object_count < DAMAGE_HALO2_CHAIN_LIMIT;
			index = object_halo2_get(index)->parent_index)
		{
			objects[object_count++] = index;
		}
	}
	target_info = damage_halo2_object_info(object_index);
	if (target_info)
	{
		allow_parent_body = !(target_info->flags & DAMAGE_HALO2_INFO_SKIP_PARENT_BODY);
		allow_parent_shield = !(target_info->flags & DAMAGE_HALO2_INFO_SKIP_PARENT_SHIELD);
	}
	for (i = object_count - 1; i >= 0; i--)
	{
		long current_index = objects[i];
		struct object_halo2 *object = object_halo2_get(current_index);
		struct damage_halo2_info const *info = damage_halo2_object_info(current_index);
		struct damage_halo2_result result;

		memset(&result, 0, sizeof(result));
		result.base_damage = amount;
		result.damage = damage;
		result.reaction_animation_index = NONE;
		if (info)
		{
			boolean unshielded_region = FALSE;
			struct damage_halo2_node const *node = node_index >= 0 ?
				TAG_BLOCK_HALO2_GET(&info->node_reactions, node_index, struct damage_halo2_node) : NULL;

			result.info = info;
			/* each carrier tries the target's node for a reaction */
			if (node)
				result.reaction_animation_index = node->reaction_animation_index;
			if (current_index == object_index)
				event->material_index = material_index == NONE ? info->default_material_index : material_index;
			else if (event->flags & DAMAGE_HALO2_EVENT_BLAST)
				event->material_index = info->default_material_index;
			if (damage == 0.0f && i == 0 && object->shield_vitality > 0.0f && !unshielded_region)
			{
				event->material_index = info->shield_material_index;
				event->remaining_vitality = object->shield_vitality;
			}
			if (damage > 0.0f || event->in_shield_bypass_radius)
			{
				object->owner_object_index = event->owner.object_index;
				object->credited_player_index = event->owner.player_index;
				object->owner_team = event->owner.team;
				if (!(event->flags & DAMAGE_HALO2_EVENT_SKIP_SHIELD) && !(effect->flags & DAMAGE_HALO2_RULE_SKIP_SHIELD) &&
					(!unshielded_region || event->in_shield_bypass_radius) && object->maximum_shield_vitality > 0.0f &&
					(i == 0 || (allow_parent_shield && (info->flags & DAMAGE_HALO2_INFO_SHIELD_COVERS_CHILDREN))))
				{
					damage_halo2_apply_to_shield(current_index, effect, event, &result);
				}
				if (!(effect->flags & DAMAGE_HALO2_RULE_SKIP_BODY) &&
					(i == 0 || (allow_parent_body && (info->flags & DAMAGE_HALO2_INFO_BODY_COVERS_CHILDREN))))
				{
					damage_halo2_apply_to_body(current_index, effect, event, &result);
				}
				object = object_halo2_get(current_index);
				if (!recorded && (result.shield_damage > DAMAGE_HALO2_EPSILON || result.body_damage > DAMAGE_HALO2_EPSILON))
				{
					if (result.shield_damage > result.body_damage)
					{
						event->material_index = info->shield_material_index;
						event->remaining_vitality = object->shield_vitality;
					}
					else
					{
						event->remaining_vitality = object->body_vitality < 0.0f ? 0.0f :
							(object->body_vitality > 1.0f ? 1.0f : object->body_vitality);
					}
					object_halo2_wake(current_index);
					recorded = TRUE;
				}
			}
		}
		damage_halo2_apply_aftermath(event, effect, &result, current_index);
		damage = result.damage;
	}
}

/* K damage_on_vehicle_exit (damage.cpp @retail 0xdb670): once a living unit
has left and no biped rides the vehicle any more (K's rider walk, over
the vehicle's variant children too), the vehicle's deferred death is
cancelled, its body vitality raised to at least a quarter, and the unit's
partly damaged regions cleared */
void damage_halo2_on_vehicle_exit(
	long unit_index,
	long vehicle_index)
{
	struct object_halo2 *unit = object_halo2_get(unit_index);
	struct object_halo2 *vehicle = object_halo2_get(vehicle_index);
	struct unit_halo2_rider_iterator iterator;
	boolean no_bipeds = TRUE;

	if (!unit || !vehicle || ((unit->vitality_flags >> _object_halo2_body_depleted_bit) & 1))
		return;
	unit_halo2_rider_iterator_begin(&iterator, vehicle_index);
	while (unit_halo2_rider_iterator_next(&iterator))
	{
		if (object_halo2_header_get(iterator.child_index)->type == _object_halo2_biped)
			no_bipeds = FALSE;
	}
	if (no_bipeds)
	{
		long i, count = unit->region_states.size / DAMAGE_HALO2_REGION_STATE_SIZE;
		unsigned char *state = (unsigned char *)unit + unit->region_states.offset;

		vehicle = object_halo2_get(vehicle_index);
		vehicle->vitality_flags &= (unsigned short)~(1U << _damage_halo2_defers_vehicle_death_bit);
		if (vehicle->body_vitality < DAMAGE_HALO2_VEHICLE_EXIT_MINIMUM_VITALITY)
			vehicle->body_vitality = DAMAGE_HALO2_VEHICLE_EXIT_MINIMUM_VITALITY;
		for (i = 0; unit->region_states.offset != NONE && i < count; i++, state += DAMAGE_HALO2_REGION_STATE_SIZE)
		{
			if (state[DAMAGE_HALO2_REGION_STATE_LEVEL_OFFSET] > 0)
			{
				state[DAMAGE_HALO2_REGION_STATE_LEVEL_OFFSET] = 0;
				*(short *)(state + DAMAGE_HALO2_REGION_STATE_LEVEL_TICKS_OFFSET) = 0;
			}
		}
	}
}

void damage_halo2_statistics(
	long *hits,
	long *depleted,
	long *first_depleting_hit)
{
	*hits = damage_halo2.hits;
	*depleted = damage_halo2.depleted;
	*first_depleting_hit = damage_halo2.first_depleting_hit;
}

#endif
