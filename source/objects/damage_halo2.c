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
#include "units/bipeds_halo2.h"
#include "items/items_halo2.h"
#include "items/projectiles_halo2.h"
#include "game/players_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "memory/data_halo2.h"
#include "physics/physlib_halo2.h"
#include "physics/collision_bsp_halo2.h"

#include <math.h>
#include <stddef.h>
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
	DAMAGE_HALO2_EVENT_OUTSIDE_BLAST = 0x2000,
	DAMAGE_HALO2_RULE_EXCLUDE_OWNER = 0x1,
	DAMAGE_HALO2_RULE_ENEMIES_ONLY = 0x8,
	DAMAGE_HALO2_RULE_EXCLUDE_CAMPAIGN_PLAYERS = 0x8000,
	/* K k_area_preserve_scale, k_area_players_only */
	DAMAGE_HALO2_AREA_PRESERVE_SCALE = 0x1,
	DAMAGE_HALO2_AREA_PLAYERS_ONLY = 0x2,
	/* K unit_record.h _unit_ignore_reaction_bit */
	DAMAGE_HALO2_UNIT_IGNORE_REACTION_BIT = 19,
	/* K k_damage_info_blast_hits_children */
	DAMAGE_HALO2_INFO_BLAST_HITS_CHILDREN = 0x8,
	/* K k_maximum_area_of_effect_objects */
	DAMAGE_HALO2_MAXIMUM_AREA_OBJECTS = 64,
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
/* K damage.cpp: k_blast_surface_tolerance, k_impulse_threshold,
k_item_detonation_scale_threshold, k_blast_impulse_lift, k_extra_throw_lift,
k_heavy_object_impulse_threshold */
#define DAMAGE_HALO2_BLAST_SURFACE_TOLERANCE 0.05f
#define DAMAGE_HALO2_IMPULSE_THRESHOLD 0.001f
#define DAMAGE_HALO2_ITEM_DETONATION_SCALE_THRESHOLD 0.5f
#define DAMAGE_HALO2_BLAST_IMPULSE_LIFT 0.15f
#define DAMAGE_HALO2_EXTRA_THROW_LIFT 0.3f
#define DAMAGE_HALO2_HEAVY_OBJECT_IMPULSE_THRESHOLD 0.3f
/* K k_object_units_machines_crates_creatures_mask */
#define DAMAGE_HALO2_HEAVY_OBJECT_MASK (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_machine) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_crate) | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))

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
	real minimum_radius;             /* K s_damage_definition: the blast's falloff */
	real maximum_radius;
	byte unknown08[4];
	unsigned long area_flags;        /* DAMAGE_HALO2_AREA_* */
	short side_effect;
	short category;
	unsigned long flags;             /* the hit rules */
	real ray_spread;
	real minimum_damage;
	real damage_lower;
	real damage_upper;
	real cone_inner_angle;
	real cone_outer_angle;
	byte unknown30[0x40 - 0x30];
	real impulse;                    /* K s_damage_effect_definition at 0x30 */
	byte unknown44[0x50 - 0x44];
	long damage_group;               /* string ids for the armor table */
	long damage_group_b;
	real ai_impulse_radius;
	byte unknown5c[0x64 - 0x5C];
	real player_radius;
	real shield_bypass_radius;
};
typedef char damage_halo2_effect_check[offsetof(struct damage_halo2_effect, shield_bypass_radius) == 0x68 ? 1 : -1];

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
	event->ignored_object_index = NONE;
	event->feedback_scale = 1.0f;
}

/* K damage_apply_aftermath's impulse (@retail 0xd9640): a direct target
inside the blast with an acceleration scale is pushed along the blow (a
blast's along the direction to its center) by the effect's impulse times
that scale; its owner becomes the attacker's. A unit that ignores
reactions isn't pushed. Vehicles, machines and crates take the push lifted
a little at the origin (a hit's on its node, unlifted), items and
projectiles and bipeds a throw lifted more; heavy objects only past 0.3.
(The campaign's triple impulse and creatures come with them) */
static void damage_halo2_apply_impulse(
	struct damage_halo2_event const *event,
	struct damage_halo2_effect const *effect,
	long object_index,
	short node_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = object ?
		tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	real_vector3d direction, impulse, lifted, thrown;
	unsigned long type_bit;
	real scale, length;
	boolean blast = (event->flags & DAMAGE_HALO2_EVENT_BLAST) != 0;

	if (!definition || !(definition->acceleration_scale > DAMAGE_HALO2_IMPULSE_THRESHOLD))
		return;
	direction = blast ? event->node_direction : event->direction;
	scale = effect->impulse * definition->acceleration_scale;
	if ((event->flags & DAMAGE_HALO2_EVENT_OUTSIDE_BLAST) || !(scale > DAMAGE_HALO2_IMPULSE_THRESHOLD))
		return;
	type_bit = OBJECT_HALO2_TYPE_BIT(object->object_type);
	if (!(type_bit & OBJECT_HALO2_TYPE_BIT(_object_halo2_projectile)))
	{
		object->credited_player_index = event->owner.player_index;
		object->owner_object_index = event->owner.object_index;
		object->owner_team = event->owner.team;
	}
	if ((type_bit & OBJECT_HALO2_UNIT_MASK) &&
		((((struct unit_halo2 const *)object)->state_flags >> DAMAGE_HALO2_UNIT_IGNORE_REACTION_BIT) & 1))
	{
		return;
	}
	impulse.i = direction.i * scale;
	impulse.j = direction.j * scale;
	impulse.k = direction.k * scale;
	direction.k += DAMAGE_HALO2_BLAST_IMPULSE_LIFT;
	length = (real)sqrt(direction.i * direction.i + direction.j * direction.j + direction.k * direction.k);
	if (length > 0.0f)
	{
		direction.i /= length;
		direction.j /= length;
		direction.k /= length;
	}
	lifted.i = direction.i * scale;
	lifted.j = direction.j * scale;
	lifted.k = direction.k * scale;
	direction.k += DAMAGE_HALO2_EXTRA_THROW_LIFT;
	length = (real)sqrt(direction.i * direction.i + direction.j * direction.j + direction.k * direction.k);
	if (length > 0.0f)
	{
		direction.i /= length;
		direction.j /= length;
		direction.k /= length;
	}
	thrown.i = direction.i * scale;
	thrown.j = direction.j * scale;
	thrown.k = direction.k * scale;
	if ((type_bit & DAMAGE_HALO2_HEAVY_OBJECT_MASK) && !(scale > DAMAGE_HALO2_HEAVY_OBJECT_IMPULSE_THRESHOLD))
		return;
	switch (object->object_type)
	{
	case _object_halo2_vehicle:
	case _object_halo2_machine:
	case _object_halo2_crate:
		if (blast)
			object_halo2_apply_impulse(object_index, NONE, &event->origin, &lifted, NULL);
		else
			object_halo2_apply_impulse(object_index, node_index, &event->origin, &impulse, NULL);
		break;
	case _object_halo2_projectile:
		projectile_halo2_apply_impulse(object_index, &thrown);
		break;
	case _object_halo2_weapon:
	case _object_halo2_equipment:
	case _object_halo2_garbage:
		item_halo2_apply_impulse(&thrown, object_index, event->damage_multiplier * event->scale > DAMAGE_HALO2_ITEM_DETONATION_SCALE_THRESHOLD &&
			(effect->flags & DAMAGE_HALO2_RULE_PENETRATE_PROTECTION));
		break;
	case _object_halo2_biped:
		biped_halo2_apply_damage_impulse(object_index, &thrown);
		break;
	}
}

/* K damage_apply_aftermath (@retail 0xd9640), the parts that exist, with
the report K damage_build_object_report (@retail 0xd9490) makes: an
unscored hit's flag travels in the event (K k_damage_unscored); the unit
chooses its reaction, the direct target is pushed (above), a unit's death
on a machine that runs the rules is scored (K
game_engine_score_unit_death), then the unit takes the hit (K
unit_on_damaged). (The hints, the deletion and the simulation's event come
with them) */
static void damage_halo2_apply_aftermath(
	struct damage_halo2_event const *event,
	struct damage_halo2_effect const *effect,
	struct damage_halo2_result const *result,
	long object_index,
	boolean direct_target,
	short node_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct unit_damage_halo2_report report;
	boolean distributed_client = game && game->options.simulation_mode == DAMAGE_HALO2_SIMULATION_DISTRIBUTED_CLIENT;

	if (!header)
		return;
	if (!(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
	{
		if (direct_target)
			damage_halo2_apply_impulse(event, effect, object_index, node_index);
		return;
	}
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
	report.direction = (event->flags & DAMAGE_HALO2_EVENT_BLAST) ? event->node_direction : event->direction;
	report.no_reaction = (event->flags & DAMAGE_HALO2_EVENT_NO_REACTION) != 0;
	report.force_reaction = FALSE;
	report.effect_flags = effect->flags;
	report.side_effect = effect->side_effect;
	report.impulse = effect->impulse;
	report.reaction_type = 0;
	unit_damage_halo2_set_reaction_to_damage(object_index, &report);
	if (direct_target)
		damage_halo2_apply_impulse(event, effect, object_index, node_index);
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
		damage_halo2_apply_aftermath(event, effect, &result, current_index, i == 0, node_index);
		damage = result.damage;
	}
}

/* K damage_can_affect_object (damage.cpp @retail 0xd72e0): not hidden nor
going away; a players-only blast only players' units; otherwise not the
owner if the effect excludes it, and a unit only if not a campaign player
the effect excludes and, for enemies only, hostile to the owner's team */
static boolean damage_halo2_can_affect_object(
	long object_index,
	struct damage_halo2_event const *event,
	struct damage_halo2_effect const *effect)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct main_halo2_current_game *game = main_halo2_current_game();
	unsigned long type_bit;

	if (!header || !object || (header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION) ||
		((object->object_flags >> _object_halo2_hidden_bit) & 1))
	{
		return FALSE;
	}
	type_bit = OBJECT_HALO2_TYPE_BIT(header->type);
	if (effect->area_flags & DAMAGE_HALO2_AREA_PLAYERS_ONLY)
		return (type_bit & OBJECT_HALO2_UNIT_MASK) && ((struct unit_halo2 const *)object)->controlling_player != NONE;
	if ((effect->flags & DAMAGE_HALO2_RULE_EXCLUDE_OWNER) && object_index == event->owner.object_index)
		return FALSE;
	if (!(type_bit & OBJECT_HALO2_UNIT_MASK))
		return TRUE;
	if ((effect->flags & DAMAGE_HALO2_RULE_EXCLUDE_CAMPAIGN_PLAYERS) && game &&
		game->options.game_mode == _main_halo2_game_mode_campaign_level &&
		((struct unit_halo2 const *)object)->controlling_player != NONE)
	{
		return FALSE;
	}
	return !(effect->flags & DAMAGE_HALO2_RULE_ENEMIES_ONLY) ||
		game_allegiances_halo2_team_hostile(((struct unit_halo2 const *)object)->team, event->owner.team);
}

/* K objects_search_by_radius (object_transforms.cpp @retail 0xbb050): the
objects of the types (0: all) whose bounds touch the sphere, up to the
most. K walks the clusters the sphere floods to in both partitions; the
partitions' links aren't kept yet, so this walks the objects in the world
(in clusters) in the objects' order (ours) */
static long damage_halo2_objects_by_radius(
	unsigned long type_mask,
	real_point3d const *position,
	real radius,
	long *objects,
	long maximum_count)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	long count = 0, index;

	if (!type_mask)
		type_mask = 0xFFFFFFFFUL;
	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);
		real_point3d center;
		real object_radius, combined, dx, dy, dz;

		if (!header || !(type_mask & OBJECT_HALO2_TYPE_BIT(header->type)) || !(header->flags & OBJECT_HALO2_HEADER_IN_CLUSTERS))
			continue;
		player_halo2_object_bounds(index, &center, &object_radius);
		combined = object_radius + radius;
		dx = center.x - position->x;
		dy = center.y - position->y;
		dz = center.z - position->z;
		if (dz * dz + dy * dy + dx * dx <= combined * combined)
		{
			if (count >= maximum_count)
				break;
			objects[count++] = index;
		}
	}
	return count;
}

static long damage_halo2_object_root(
	long object_index)
{
	long root = NONE;

	while (object_index != NONE)
	{
		root = object_index;
		object_index = object_halo2_get(object_index)->parent_index;
	}
	return root;
}

static real damage_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (length > 0.0f)
	{
		vector->i /= length;
		vector->j /= length;
		vector->k /= length;
	}
	return length;
}

/* K damage_path_is_blocked (damage.cpp @retail 0xd6f90): cover between
the blast and the target's point; for a unit with a ray spread, four rays
from around the origin (each first stopped at cover) must all be blocked.
(Ours: the level and its instances; the objects' cover comes with the
object traces) */
static boolean damage_halo2_path_is_blocked(
	long object_index,
	real_point3d const *point,
	struct damage_halo2_event const *event,
	struct damage_halo2_effect const *effect)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct collision_halo2_result collision;
	real_vector3d offset;
	long root = damage_halo2_object_root(object_index);

	if ((OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK) && effect->ray_spread > DAMAGE_HALO2_EPSILON)
	{
		real_vector3d side, up;
		real abs_i, abs_j, abs_k;
		boolean result = TRUE;
		long i;

		offset.i = point->x - event->origin.x;
		offset.j = point->y - event->origin.y;
		offset.k = point->z - event->origin.z;
		damage_halo2_normalize(&offset);
		/* K vector3f_get_any_perpendicular (@retail 0x11d000) */
		abs_i = (real)fabs(offset.i);
		abs_j = (real)fabs(offset.j);
		abs_k = (real)fabs(offset.k);
		if (abs_j >= abs_i && abs_k >= abs_i)
		{
			side.i = 0.0f;
			side.j = offset.k;
			side.k = -offset.j;
		}
		else if (abs_k >= abs_j)
		{
			side.i = -offset.k;
			side.j = 0.0f;
			side.k = offset.i;
		}
		else
		{
			side.i = offset.j;
			side.j = -offset.i;
			side.k = 0.0f;
		}
		damage_halo2_normalize(&side);
		up.i = offset.j * side.k - offset.k * side.j;
		up.j = offset.k * side.i - offset.i * side.k;
		up.k = offset.i * side.j - offset.j * side.i;
		damage_halo2_normalize(&up);
		for (i = 0; i < 4 && result; i++)
		{
			real_vector3d const *axis = i < 2 ? &side : &up;
			real spread = (i & 1) ? -effect->ray_spread : effect->ray_spread;
			real_point3d start;
			real_vector3d to_point;

			offset.i = axis->i * spread;
			offset.j = axis->j * spread;
			offset.k = axis->k * spread;
			if (collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK, &event->origin, &offset,
				root, &collision))
			{
				start = collision.point;
			}
			else
			{
				start.x = event->origin.x + offset.i;
				start.y = event->origin.y + offset.j;
				start.z = event->origin.z + offset.k;
			}
			to_point.i = point->x - start.x;
			to_point.j = point->y - start.y;
			to_point.k = point->z - start.z;
			result = collision_halo2_trace_line(COLLISION_HALO2_GEOMETRY_ANY_HIT_MASK, &start, &to_point, root, &collision);
		}
		return result;
	}
	offset.i = point->x - event->origin.x;
	offset.j = point->y - event->origin.y;
	offset.k = point->z - event->origin.z;
	return collision_halo2_trace_line(COLLISION_HALO2_GEOMETRY_ANY_HIT_MASK, &event->origin, &offset, root, &collision);
}

/* K damage_apply_area_to_object (damage.cpp @retail 0xd74e0): the blast
on one object, scaled by the distance to its surface and the angle in the
cone; the model can pass it to the attached objects (children skip the
cover test and go on to their siblings). The surface point is K
object_find_surface_point's fallback, the bounds' center with an up
normal (ours until K physlib_component_find_closest_point); the center a
body's object aims at is its main body's center of mass (K: its first
body's unless one is fixed). (Creatures and the distributed client's
feedback come with them) */
static void damage_halo2_apply_area_to_object(
	struct damage_halo2_event *event,
	struct damage_halo2_effect const *effect,
	long object_index,
	boolean child)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!object || !header)
		return;
	if (damage_halo2_can_affect_object(object_index, event, effect))
	{
		struct damage_halo2_info const *info = damage_halo2_object_info(object_index);
		real_point3d surface_point;
		real_vector3d surface_normal = { 0.0f, 0.0f, 1.0f };
		real_point3d const *origin = &event->origin;
		real_vector3d *direction = &event->direction;
		boolean outside = FALSE;
		real scale = 0.0f, radius;

		player_halo2_object_bounds(object_index, &surface_point, &radius);
		direction->i = surface_point.x - origin->x;
		direction->j = surface_point.y - origin->y;
		direction->k = surface_point.z - origin->z;
		event->distance = damage_halo2_normalize(direction);
		if (object->physics_component_index == NONE)
		{
			event->node_direction = event->direction;
		}
		else
		{
			real_point3d node_center;
			real dx, dy, dz;

			if (physlib_halo2_object_main_body(object_index) >= 0)
				physlib_halo2_object_center_of_mass(object_index, &node_center);
			else
				node_center = surface_point;
			event->node_direction.i = node_center.x - origin->x;
			event->node_direction.j = node_center.y - origin->y;
			event->node_direction.k = node_center.z - origin->z;
			damage_halo2_normalize(&event->node_direction);
			dx = origin->x - surface_point.x;
			dy = origin->y - surface_point.y;
			dz = origin->z - surface_point.z;
			if (DAMAGE_HALO2_BLAST_SURFACE_TOLERANCE * DAMAGE_HALO2_BLAST_SURFACE_TOLERANCE > dz * dz + dy * dy + dx * dx)
			{
				event->node_direction.i -= surface_normal.i;
				event->node_direction.j -= surface_normal.j;
				event->node_direction.k -= surface_normal.k;
			}
			else
			{
				event->node_direction.i += direction->i;
				event->node_direction.j += direction->j;
				event->node_direction.k += direction->k;
				damage_halo2_normalize(&event->node_direction);
			}
		}
		/* with a unit cone direction, the angle's falloff between the cones */
		if (effect->cone_outer_angle != 0.0f)
		{
			real_vector3d const *cone = &event->cone_direction;

			if (!(fabs(1.0f - (cone->i * cone->i + cone->j * cone->j + cone->k * cone->k)) > DAMAGE_HALO2_EPSILON))
			{
				real dot = cone->k * direction->k + cone->j * direction->j + cone->i * direction->i;
				real angle = (real)acos(dot < -1.0f ? -1.0f : (dot > 1.0f ? 1.0f : dot));

				if (!(effect->cone_inner_angle + DAMAGE_HALO2_EPSILON > angle))
				{
					if (effect->cone_outer_angle > angle)
					{
						real cone_scale = 1.0f - (angle - effect->cone_inner_angle) /
							(effect->cone_outer_angle - effect->cone_inner_angle);

						event->damage_multiplier = cone_scale < 0.0f ? 0.0f : (cone_scale > 1.0f ? 1.0f : cone_scale);
					}
					else
					{
						scale = 0.0f;
						outside = TRUE;
					}
				}
			}
		}
		if (!outside)
		{
			real falloff = 1.0f;

			if (effect->maximum_radius - effect->minimum_radius > 0.0f)
			{
				falloff = 1.0f - (event->distance - effect->minimum_radius) / (effect->maximum_radius - effect->minimum_radius);
				if (0.0f > falloff)
				{
					outside = TRUE;
					falloff = 0.0f;
				}
				else if (falloff > 1.0f)
				{
					falloff = 1.0f;
				}
			}
			scale = falloff;
		}
		event->distance_scale = scale;
		event->feedback_scale = scale;
		if (outside)
		{
			event->damage_multiplier = 0.0f;
			event->flags |= DAMAGE_HALO2_EVENT_OUTSIDE_BLAST;
		}
		if (!(effect->area_flags & DAMAGE_HALO2_AREA_PRESERVE_SCALE))
			event->scale = scale;
		/* a player's feedback can reach past the damage */
		if (effect->player_radius > 0.0f)
		{
			if ((OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK) &&
				((struct unit_halo2 const *)object)->controlling_player != NONE)
			{
				real fraction = event->distance / effect->player_radius;

				event->feedback_scale = 1.0f - (fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction));
			}
			else
			{
				event->feedback_scale = 0.0f;
			}
		}
		event->in_shield_bypass_radius = effect->shield_bypass_radius > event->distance;
		if (scale > 0.0f || event->in_shield_bypass_radius || event->feedback_scale > 0.0f)
		{
			if (!child && damage_halo2_path_is_blocked(object_index, &surface_point, event, effect))
				return;
			damage_halo2_apply_to_object(event, object_index, NONE, NONE, NONE);
			object = object_halo2_get(object_index);
			if (object && info && (info->flags & DAMAGE_HALO2_INFO_BLAST_HITS_CHILDREN) && object->first_child_index != NONE)
				damage_halo2_apply_area_to_object(event, effect, object->first_child_index, TRUE);
		}
	}
	object = object_halo2_get(object_index);
	if (child && object && object->next_sibling_index != NONE)
		damage_halo2_apply_area_to_object(event, effect, object->next_sibling_index, TRUE);
}

/* K damage_apply_in_radius (damage.cpp @retail 0xd6c80): the objects
around the blast at its widest radius (apart from the players' feedback),
then the players whose roots reach only the feedback's sphere; each gets
its own copy of the event. The first unit is preferred, a later one only
if it still has a player. (Breakable surfaces come with them) */
long damage_halo2_apply_in_radius(
	struct damage_halo2_event *event,
	long ignore_object_index)
{
	struct damage_halo2_effect const *effect = tag_get(DAMAGE_EFFECT_HALO2_GROUP_TAG, event->definition_index);
	long objects[DAMAGE_HALO2_MAXIMUM_AREA_OBJECTS];
	long object_count, i, last_object_index = NONE, preferred_unit_index = NONE;
	real radius;

	if (!effect)
		return NONE;
	radius = effect->maximum_radius;
	if (effect->ai_impulse_radius > radius || effect->shield_bypass_radius > radius)
		radius = effect->ai_impulse_radius > effect->shield_bypass_radius ? effect->ai_impulse_radius : effect->shield_bypass_radius;
	object_count = damage_halo2_objects_by_radius((effect->area_flags & DAMAGE_HALO2_AREA_PLAYERS_ONLY) ? OBJECT_HALO2_UNIT_MASK : 0,
		&event->position, radius, objects, DAMAGE_HALO2_MAXIMUM_AREA_OBJECTS);
	event->flags |= DAMAGE_HALO2_EVENT_BLAST;
	if (effect->player_radius > radius && main_halo2_storage.players)
	{
		long player_slot;

		for (player_slot = data_halo2_next_index(main_halo2_storage.players, NONE); player_slot != NONE;
			player_slot = data_halo2_next_index(main_halo2_storage.players, player_slot))
		{
			struct player_halo2 const *player = data_halo2_datum_get_absolute(main_halo2_storage.players, player_slot);
			real_point3d center;
			real root_radius, inner, outer, dx, dy, dz, distance_squared;

			if (!player || player->unit_index == NONE || object_count >= DAMAGE_HALO2_MAXIMUM_AREA_OBJECTS)
				continue;
			player_halo2_object_bounds(damage_halo2_object_root(player->unit_index), &center, &root_radius);
			dx = center.x - event->position.x;
			dy = center.y - event->position.y;
			dz = center.z - event->position.z;
			distance_squared = dz * dz + dy * dy + dx * dx;
			inner = root_radius + radius;
			if (distance_squared <= inner * inner)
				continue;
			outer = effect->player_radius + root_radius;
			if (distance_squared <= outer * outer)
				objects[object_count++] = player->unit_index;
		}
	}
	for (i = 0; i < object_count; i++)
	{
		long object_index = objects[i];
		struct object_halo2_header const *header = object_halo2_header_get(object_index);
		boolean unit = header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK);
		struct damage_halo2_event copy;

		if ((effect->area_flags & DAMAGE_HALO2_AREA_PLAYERS_ONLY) &&
			(!unit || ((struct unit_halo2 const *)object_halo2_get(object_index))->controlling_player == NONE))
		{
			continue;
		}
		if (object_index == ignore_object_index)
			continue;
		copy = *event;
		damage_halo2_apply_area_to_object(&copy, effect, object_index, FALSE);
		last_object_index = object_index;
		if (unit)
		{
			struct unit_halo2 const *rechecked = object_halo2_get(object_index);

			if (preferred_unit_index == NONE)
				preferred_unit_index = object_index;
			else if (rechecked && rechecked->controlling_player != NONE)
				preferred_unit_index = object_index;
		}
	}
	return preferred_unit_index != NONE ? preferred_unit_index : last_object_index;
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
