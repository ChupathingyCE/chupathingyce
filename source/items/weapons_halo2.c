/*
WEAPONS_HALO2.C

Halo 2's weapons (weapons_halo2.h): a weapon's creation and placement, its
tick (the draw delay, the switch, heat and overheating, the magazines, the
triggers and the barrels, in the Xbox's order, so a trigger can request a
shot and the barrel take it on the same tick), the holder's controls, and
the queued shots.

What the Xbox's weapons do that isn't here yet: animations (and the
weapon states they carry, the chambering frame and the first-person
view), effects and sounds (firing, overheat, switch, dry fire), the reload
(K weapon_request_unit_reload asks the unit's actions, which come with
them: an empty magazine with reserve rounds waits), charging, tracking and
lock-on triggers (they fire as their first barrel until their systems
come), press-and-hold triggers, battery, detonation, recoil damage and the
view's kick, camouflage, AI noise, zoom, the network's replicated shots,
objectives, and dual wield's blend timers.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/weapons/weapons.cpp, weapon_holder.cpp,
K/src/characters/unit_actions.cpp (weapon_begin_draw),
K/src/characters/unit_accessors.cpp (unit_weapon_get_barrel_blend).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "items/weapons_halo2.h"
#include "ai/ai_halo2.h"
#include "memory/data_halo2.h"
#include "objects/damage_halo2.h"
#include "items/projectiles_halo2.h"
#include "effects/effects_halo2.h"
#include "units/units_halo2.h"
#include "main/main_halo2.h"
#include "game/game_engine_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"
#include "objects/objects_halo2.h"
#include "animations/animation_state_halo2.h"
#include "units/first_person_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

typedef char weapon_halo2_size_check[sizeof(struct weapon_halo2) == WEAPON_HALO2_SIZE ? 1 : -1];
typedef char weapon_halo2_status_check[offsetof(struct weapon_halo2, status_flags) == 0x16C ? 1 : -1];
typedef char weapon_halo2_state_check[offsetof(struct weapon_halo2, state) == 0x178 ? 1 : -1];
typedef char weapon_halo2_heat_check[offsetof(struct weapon_halo2, heat) == 0x180 ? 1 : -1];
typedef char weapon_halo2_draw_check[offsetof(struct weapon_halo2, draw_delay_ticks) == 0x19E ? 1 : -1];
typedef char weapon_halo2_barrels_check[offsetof(struct weapon_halo2, barrels) == 0x1A4 ? 1 : -1];
typedef char weapon_halo2_triggers_check[offsetof(struct weapon_halo2, triggers) == 0x20C ? 1 : -1];
typedef char weapon_halo2_magazines_check[offsetof(struct weapon_halo2, magazines) == 0x224 ? 1 : -1];
typedef char weapon_halo2_overheat_check[offsetof(struct weapon_halo2, overheat_effect_index) == 0x244 ? 1 : -1];
typedef char weapon_halo2_barrel_size_check[sizeof(struct weapon_halo2_barrel) == 0x34 ? 1 : -1];
typedef char weapon_halo2_barrel_level_check[offsetof(struct weapon_halo2_barrel, firing_level) == 0x10 ? 1 : -1];
typedef char weapon_halo2_barrel_effect_check[offsetof(struct weapon_halo2_barrel, effect_index) == 0x30 ? 1 : -1];
typedef char weapon_halo2_trigger_size_check[sizeof(struct weapon_halo2_trigger) == 0xC ? 1 : -1];
typedef char weapon_halo2_magazine_size_check[sizeof(struct weapon_halo2_magazine) == 0x10 ? 1 : -1];

enum
{
	/* K weapons.cpp k_barrel_timer_limit, sizeof(s_weapon_firing_effect) */
	WEAPON_HALO2_BARREL_TIMER_LIMIT = 127,
	WEAPON_FIRING_EFFECT_HALO2_SIZE = 0x34,
	/* K s_weapon_firing_effect: effects[3] (shot, failure, dry fire) at 4,
	as references */
	WEAPON_FIRING_EFFECT_HALO2_EFFECTS_OFFSET = 4,
	WEAPON_HALO2_FIRING_EFFECT_SHOT = 0,
	WEAPON_HALO2_FIRING_EFFECT_DRY_FIRE = 2,
	/* K weapons.h k_weapon_wake_commands: every command but the block */
	WEAPON_HALO2_WAKE_COMMANDS = WEAPON_HALO2_CONTROL_SWITCH | WEAPON_HALO2_CONTROL_PRIMARY | WEAPON_HALO2_CONTROL_SECONDARY |
		WEAPON_HALO2_CONTROL_REPLICATED_PRIMARY | WEAPON_HALO2_CONTROL_REPLICATED_SECONDARY | WEAPON_HALO2_CONTROL_ZOOM |
		WEAPON_HALO2_CONTROL_DRY_FIRE | WEAPON_HALO2_CONTROL_THIRD,
	/* K k_weapon_exempt_from_cleanup (object_flags) */
	WEAPON_HALO2_EXEMPT_FROM_CLEANUP = 0x8000,
	/* K e_weapon_input */
	_weapon_halo2_input_primary = 0,
	_weapon_halo2_input_secondary,
	_weapon_halo2_input_third,
	WEAPON_HALO2_INPUT_COUNT,
	/* K weapons.h _weapon_style_second_barrel_overheat, interruptible reload */
	_weapon_halo2_style_interruptible_reload = 1,
	_weapon_halo2_style_second_barrel_overheat = 2,
};

/* K weapons.cpp */
#define WEAPON_HALO2_BYTE_SCALE 255.0f
#define WEAPON_HALO2_PLACEMENT_LIFT 0.05f
#define WEAPON_HALO2_BARREL_CYCLE_TICKS 7.0f
/* K k_unit_barrel_blend_rate: the blend falls by one in 0.3 seconds */
#define WEAPON_HALO2_BARREL_BLEND_RATE (10.0f / 3.0f)
#define WEAPON_HALO2_EPSILON 0.000001f

#define WEAPON_HALO2_TEST(flags, bit) ((boolean)(((flags) >> (bit)) & 1))
#define WEAPON_HALO2_SET(flags, bit, value) \
	((value) ? ((flags) |= (unsigned short)(1U << (bit))) : ((flags) &= (unsigned short)~(1U << (bit))))

/* ---------- structures */

/* K s_scenario_weapon_view: the scenario's weapon placement after the
common part */
struct weapon_halo2_scenario_placement
{
	unsigned char common[0x4C];
	short rounds_total;
	short rounds_loaded;
	unsigned long flags;             /* bit 0 at rest, bit 2 accelerates */
};
typedef char weapon_halo2_scenario_placement_check[sizeof(struct weapon_halo2_scenario_placement) == 0x54 ? 1 : -1];

/* ---------- private code */

static struct weapon_definition_halo2 const *weapon_halo2_definition(
	struct weapon_halo2 const *weapon)
{
	return tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->item.object.definition_index);
}

static struct weapon_magazine_definition_halo2 const *weapon_halo2_magazine_definition(
	struct weapon_definition_halo2 const *definition,
	long index)
{
	return TAG_BLOCK_HALO2_GET(&definition->magazines, index, struct weapon_magazine_definition_halo2);
}

static struct weapon_trigger_definition_halo2 const *weapon_halo2_trigger_definition(
	struct weapon_definition_halo2 const *definition,
	long index)
{
	return TAG_BLOCK_HALO2_GET(&definition->triggers, index, struct weapon_trigger_definition_halo2);
}

static struct weapon_barrel_definition_halo2 const *weapon_halo2_barrel_definition(
	struct weapon_definition_halo2 const *definition,
	long index)
{
	return TAG_BLOCK_HALO2_GET(&definition->barrels, index, struct weapon_barrel_definition_halo2);
}

static long weapon_halo2_count(
	struct tag_block_halo2 const *block,
	long slots)
{
	return block->count < slots ? block->count : slots;
}

static struct main_halo2_game_time const *weapon_halo2_time(
	void)
{
	static struct main_halo2_game_time const none = { 0, 0, 30, 1.0f / 30.0f };
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time : &none;
}

/* K weapon_get_owner_unit_index (weapons.cpp): the carrier of a weapon in
an inventory */
static long weapon_halo2_owner_unit(
	struct weapon_halo2 const *weapon)
{
	return WEAPON_HALO2_TEST(weapon->item.item.flags, _item_halo2_carried_bit) ? weapon->item.item.unit_index : NONE;
}

/* K unit_weapon_get_barrel_blend (unit_accessors.cpp @retail 0xd1490): the
weight of the alternate spread and damage, 1 just after the other hand
fires, falling to 0 in 0.3 seconds; 1 without a unit */
static real weapon_halo2_barrel_blend(
	long unit_index,
	long weapon_index)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	unsigned char counter;
	real value;

	if (!unit || weapon_index == NONE)
		return 1.0f;
	if (unit->primary_weapon_slot != NONE && unit->weapon_object_indices[unit->primary_weapon_slot] == weapon_index)
		counter = unit->secondary_fire_blend_ticks;
	else
		counter = unit->primary_fire_blend_ticks;
	if (counter == 0)
		return 0.0f;
	value = (real)counter * weapon_halo2_time()->seconds_per_tick * WEAPON_HALO2_BARREL_BLEND_RATE;
	return value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
}

/* K weapon_is_dual_wielded: a weapon in each of the holder's hands */
static boolean weapon_halo2_is_dual_wielded(
	long weapon_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);
	struct unit_halo2 const *unit = unit_halo2_get(weapon ? weapon_halo2_owner_unit(weapon) : NONE);

	return unit && unit->primary_weapon_slot != NONE && unit->secondary_weapon_slot != NONE &&
		(unit->weapon_object_indices[unit->primary_weapon_slot] == weapon_index ||
		 unit->weapon_object_indices[unit->secondary_weapon_slot] == weapon_index);
}

/* K weapon_magazine_set_rounds (@retail 0x101980) */
static void weapon_halo2_magazine_set_rounds(
	long weapon_index,
	short rounds_loaded,
	short magazine_index,
	short rounds_total)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_magazine_definition_halo2 const *magazine = weapon_halo2_magazine_definition(weapon_halo2_definition(weapon), magazine_index);
	short loaded = rounds_loaded < 0 ? 0 : rounds_loaded;
	short unloaded = (short)(rounds_total - loaded < 0 ? 0 : rounds_total - loaded);

	if (!magazine)
		return;
	weapon->magazines[magazine_index].rounds_loaded = loaded > magazine->rounds_loaded_maximum ? magazine->rounds_loaded_maximum : loaded;
	weapon->magazines[magazine_index].rounds_unloaded = unloaded;
}

/* K weapon_get_reserve_rounds, the weapon's own reserve (the unit's shared
ammunition comes with the inventory's later parts) */
static long weapon_halo2_reserve_rounds(
	struct weapon_halo2 const *weapon,
	long magazine_index)
{
	return weapon->magazines[magazine_index].rounds_unloaded;
}

/* K weapon_barrel_clear_dry_fire (@retail 0x102f70) */
static void weapon_halo2_barrel_clear_dry_fire(
	struct weapon_halo2 *weapon,
	short barrel_index)
{
	if (barrel_index >= 0 && barrel_index < WEAPON_HALO2_BARREL_SLOTS && weapon->barrels[barrel_index].state != _weapon_halo2_barrel_firing)
		WEAPON_HALO2_SET(weapon->barrels[barrel_index].flags, _weapon_halo2_barrel_dry_fired_bit, FALSE);
}

/* K weapon_barrel_can_fire (@retail 0x102540). (A submerged muzzle, boost
and the interruptible reload's chambering come with their systems) */
static boolean weapon_halo2_barrel_can_fire(
	long weapon_index,
	short barrel_index,
	boolean ignore_magazine_state)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon_halo2_definition(weapon);
	struct weapon_barrel_definition_halo2 const *barrel_definition;
	struct weapon_halo2_barrel const *barrel;

	if (barrel_index < 0 || barrel_index >= weapon_halo2_count(&definition->barrels, WEAPON_HALO2_BARREL_SLOTS))
		return FALSE;
	barrel = &weapon->barrels[barrel_index];
	barrel_definition = weapon_halo2_barrel_definition(definition, barrel_index);
	if (WEAPON_HALO2_TEST(definition->flags, _weapon_definition_halo2_stops_when_depleted_bit) && weapon->battery_used_fraction >= 1.0f &&
		WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_dry_fired_bit))
		return FALSE;
	if (WEAPON_HALO2_TEST(definition->flags, _weapon_definition_halo2_blocks_on_parent_death_bit) &&
		weapon->item.object.parent_index != NONE &&
		WEAPON_HALO2_TEST(object_halo2_get(weapon->item.object.parent_index)->vitality_flags, _object_halo2_body_depleted_bit))
		return FALSE;
	if (WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_disabled_bit) || barrel->state == _weapon_halo2_barrel_recovering)
		return FALSE;
	if (WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_overheated_bit))
		return FALSE;
	if (definition->triggers.count == 1 && definition->barrels.count == WEAPON_HALO2_BARREL_SLOTS &&
		weapon_halo2_trigger_definition(definition, 0)->behavior == _weapon_trigger_halo2_lock_on &&
		weapon->barrels[barrel_index == 0].state == _weapon_halo2_barrel_recovering)
		return FALSE;
	if (barrel_definition->magazine_index != NONE)
	{
		struct weapon_halo2_magazine const *magazine = &weapon->magazines[barrel_definition->magazine_index];
		boolean dry = WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_dry_fired_bit);

		if (magazine->rounds_loaded < barrel_definition->rounds_per_shot &&
			!WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_allows_partial_shots_bit) &&
			(definition->weapon_behavior_style == _weapon_halo2_style_interruptible_reload || dry))
			return FALSE;
		if (magazine->rounds_loaded < barrel_definition->rounds_minimum && dry)
			return FALSE;
		if (magazine->state != _weapon_halo2_magazine_idle && !ignore_magazine_state)
			return FALSE;
	}
	return TRUE;
}

/* K weapon_barrel_shot_is_due (weapon_holder.cpp @retail 0x102100) */
static boolean weapon_halo2_barrel_shot_is_due(
	short barrel_index,
	long weapon_index,
	boolean *can_end_burst,
	boolean *must_end_burst)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon_halo2_definition(weapon);
	struct weapon_barrel_definition_halo2 const *barrel_definition = weapon_halo2_barrel_definition(definition, barrel_index);
	struct weapon_halo2_barrel *barrel = &weapon->barrels[barrel_index];
	boolean shot_due = FALSE, blocked = FALSE;
	real ticks_per_shot;
	real shots_per_second = (barrel_definition->final_shots_per_second - barrel_definition->initial_shots_per_second) *
		barrel->firing_level + barrel_definition->initial_shots_per_second;

	if (shots_per_second > WEAPON_HALO2_EPSILON)
		ticks_per_shot = (real)weapon_halo2_time()->ticks_per_second / shots_per_second;
	else
		ticks_per_shot = 0.0f;
	if (definition->battery_delay_scale > 0.0f)
		ticks_per_shot = (weapon->battery_used_fraction * definition->battery_delay_scale + 1.0f) * ticks_per_shot;
	if ((WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_burst_end_bit) ||
		 WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_recovery_end_bit)) &&
		definition->barrels.count > 1)
	{
		struct weapon_halo2_barrel const *other = &weapon->barrels[barrel_index == 0];

		if (other->state == _weapon_halo2_barrel_firing && WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_burst_end_bit))
			blocked = TRUE;
		if ((other->state == _weapon_halo2_barrel_late_recovery || other->state == _weapon_halo2_barrel_recovering) &&
			WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_recovery_end_bit))
			blocked = TRUE;
	}
	/* the first shot needs no delay; later shots include the current tick */
	if (!blocked && (!barrel->burst_shot_count || (real)barrel->timer + 1.0f >= ticks_per_shot))
		shot_due = TRUE;
	if (barrel_definition->minimum_burst && barrel->burst_shot_count < (unsigned short)barrel_definition->minimum_burst)
	{
		*can_end_burst = FALSE;
		*must_end_burst = FALSE;
	}
	else if (barrel_definition->maximum_burst && barrel->burst_shot_count >= (unsigned short)barrel_definition->maximum_burst)
	{
		*can_end_burst = FALSE;
		*must_end_burst = TRUE;
		shot_due = FALSE;
	}
	else
	{
		*can_end_burst = TRUE;
		*must_end_burst = FALSE;
	}
	if (WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_dry_fired_bit))
	{
		shot_due = FALSE;
		*must_end_burst = TRUE;
	}
	else if (shot_due)
	{
		struct unit_halo2 const *holder = WEAPON_HALO2_TEST(weapon->item.item.flags, _item_halo2_carried_bit) ?
			unit_halo2_get(weapon->item.item.unit_index) : NULL;

		/* an identical weapon in the other hand, firing this barrel with its
		timer at zero, makes this one wait */
		if (holder)
		{
			long primary = holder->primary_weapon_slot != NONE ? holder->weapon_object_indices[holder->primary_weapon_slot] : NONE;
			long secondary = holder->secondary_weapon_slot != NONE ? holder->weapon_object_indices[holder->secondary_weapon_slot] : NONE;
			long other_index = weapon_index == primary ? secondary : (weapon_index == secondary ? primary : NONE);

			if (other_index != NONE)
			{
				struct weapon_halo2 const *other = weapon_halo2_get(other_index);

				if (other && other->item.object.definition_index == weapon->item.object.definition_index &&
					other->barrels[barrel_index].state == _weapon_halo2_barrel_firing && !other->barrels[barrel_index].timer)
					shot_due = FALSE;
			}
		}
		if (shot_due && 1.0f > ticks_per_shot && ticks_per_shot > WEAPON_HALO2_EPSILON)
			barrel->shots_due += 1.0f / ticks_per_shot;
	}
	return shot_due;
}

/* K weapon_barrel_reset (@retail 0x103dd0) */
static void weapon_halo2_barrel_reset(
	struct weapon_halo2 *weapon,
	struct weapon_barrel_definition_halo2 const *barrel_definition,
	short barrel_index)
{
	struct weapon_halo2_barrel *barrel = &weapon->barrels[barrel_index];

	barrel->timer = 0;
	barrel->burst_shot_count = 0;
	barrel->state = _weapon_halo2_barrel_idle;
	if (!WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_keeps_fire_request_bit))
		WEAPON_HALO2_SET(barrel->flags, _weapon_halo2_barrel_fire_requested_bit, FALSE);
}

/* K weapon_barrel_begin_recovery (@retail 0x103e60) */
static void weapon_halo2_barrel_begin_recovery(
	struct weapon_halo2 *weapon,
	struct weapon_barrel_definition_halo2 const *barrel_definition,
	short barrel_index)
{
	struct weapon_halo2_barrel *barrel = &weapon->barrels[barrel_index];
	real total = (real)weapon_halo2_time()->ticks_per_second * barrel_definition->recovery_time;
	real partial = (1.0f - barrel_definition->late_recovery_fraction) * total;
	long ticks = (long)floor(partial);
	real fraction = (real)(total - floor(total));

	barrel->recovery_tick_remainder += fraction;
	if (barrel->recovery_tick_remainder >= 1.0f)
	{
		real whole = (real)floor(barrel->recovery_tick_remainder);

		barrel->recovery_tick_remainder -= whole;
		ticks += (long)whole;
	}
	barrel->ticks = (short)ticks;
	barrel->state = _weapon_halo2_barrel_recovering;
}

/* K weapon_barrel_begin_late_recovery (@retail 0x103f60) */
static void weapon_halo2_barrel_begin_late_recovery(
	struct weapon_halo2 *weapon,
	struct weapon_barrel_definition_halo2 const *barrel_definition,
	short barrel_index)
{
	struct weapon_halo2_barrel *barrel = &weapon->barrels[barrel_index];
	real ticks_per_second = (real)weapon_halo2_time()->ticks_per_second;
	long total_ticks = (long)floor(ticks_per_second * barrel_definition->recovery_time);
	long skipped_ticks = (long)floor((1.0f - barrel_definition->late_recovery_fraction) * ticks_per_second * barrel_definition->recovery_time);
	long ticks = total_ticks - skipped_ticks;

	barrel->state = _weapon_halo2_barrel_late_recovery;
	barrel->ticks = (short)ticks;
	if (!ticks)
		weapon_halo2_barrel_reset(weapon, barrel_definition, barrel_index);
}

/* K weapon_barrel_reload_if_empty (@retail 0x1023d0): TRUE while an empty
magazine has a reload to wait for. (The unit's reload request comes with
its actions; until then the weapon waits with its reserve) */
static boolean weapon_halo2_barrel_reload_if_empty(
	long weapon_index,
	short barrel_index)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon_halo2_definition(weapon);
	struct weapon_barrel_definition_halo2 const *barrel_definition = weapon_halo2_barrel_definition(definition, barrel_index);
	struct weapon_magazine_definition_halo2 const *magazine_definition;
	struct weapon_halo2_magazine const *magazine;
	long i;

	if (barrel_definition->magazine_index == NONE)
		return FALSE;
	magazine_definition = weapon_halo2_magazine_definition(definition, barrel_definition->magazine_index);
	magazine = &weapon->magazines[barrel_definition->magazine_index];
	if (!((magazine->rounds_loaded < barrel_definition->rounds_per_shot &&
		   !WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_allows_partial_shots_bit)) ||
		  magazine->rounds_loaded < barrel_definition->rounds_minimum || magazine->rounds_loaded == 0))
		return FALSE;
	if (weapon_halo2_reserve_rounds(weapon, barrel_definition->magazine_index) > 0 &&
		magazine->rounds_loaded < magazine_definition->rounds_loaded_maximum)
		return TRUE;
	for (i = 0; i < weapon_halo2_count(&definition->triggers, WEAPON_HALO2_TRIGGER_SLOTS); i++)
	{
		weapon->triggers[i].state = _weapon_halo2_trigger_idle;
		weapon->triggers[i].timer = 0;
	}
	for (i = 0; i < weapon_halo2_count(&definition->barrels, WEAPON_HALO2_BARREL_SLOTS); i++)
	{
		if (weapon->barrels[i].state == _weapon_halo2_barrel_firing)
			weapon_halo2_barrel_begin_recovery(weapon, weapon_halo2_barrel_definition(definition, i), (short)i);
	}
	return FALSE;
}

/* K weapon_state_replaceable (weapons.cpp @retail, inlined): idle gives way
to any state, firing to a later one */
static boolean weapon_halo2_state_replaceable(
	short current,
	short state)
{
	switch (current)
	{
	case _weapon_halo2_state_idle:
		return TRUE;
	case _weapon_halo2_state_fire_0:
	case _weapon_halo2_state_fire_1:
		return state >= current;
	}
	return FALSE;
}

/* K weapon_change_state_and_animation (weapons.cpp @retail 0x1058b0): the
state's set on the weapon's own graph (the dual class first while its
unit wields two), the state taken only if a clip plays; any state falls
back to idle's clip, and idle's request succeeds even when no names match.
The holder is told (K unit_on_weapon_state_changed) */
boolean weapon_halo2_change_state_and_animation(
	long weapon_index,
	short state,
	boolean force)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct animation_state_halo2 *animation;
	long set, state_flags, weapon_class, unit_index;

	if (!weapon)
		return FALSE;
	object_halo2_wake(weapon_index);
	if (!force && !weapon_halo2_state_replaceable(weapon->state, state))
		return FALSE;
	animation = animation_state_halo2_get(weapon_index);
	if (animation && animation->graph_tag_index != NONE)
	{
		switch (state)
		{
		case _weapon_halo2_state_idle: set = string_id_halo2_resolve(_halo2_animation_idle); break;
		case _weapon_halo2_state_fire_0: set = string_id_halo2_resolve(_halo2_animation_fire_0); break;
		case _weapon_halo2_state_fire_1: set = string_id_halo2_resolve(_halo2_animation_fire_1); break;
		case _weapon_halo2_state_chamber_0: set = string_id_halo2_resolve(_halo2_animation_chamber_0); break;
		case _weapon_halo2_state_chamber_1: set = string_id_halo2_resolve(_halo2_animation_chamber_1); break;
		/* both magazines reload as 0 and both triggers charge as 1 */
		case _weapon_halo2_state_reload_0:
		case _weapon_halo2_state_reload_1: set = string_id_halo2_resolve(_halo2_animation_reload_0); break;
		case _weapon_halo2_state_charged_0:
		case _weapon_halo2_state_charged_1: set = string_id_halo2_resolve(_halo2_animation_charge_1); break;
		case _weapon_halo2_state_draw: set = string_id_halo2_resolve(_halo2_animation_draw); break;
		case _weapon_halo2_state_stowing: set = string_id_halo2_resolve(_halo2_animation_put_away); break;
		default: return FALSE;
		}
		state_flags = WEAPON_HALO2_ANIMATION_FLAGS;
		if (state == _weapon_halo2_state_idle)
			state_flags |= ANIMATION_SET_HALO2_ACCEPTS_NAMES_FLAG | ANIMATION_SET_HALO2_CLEARS_FIRST_FLAG;
		weapon_class = string_id_halo2_resolve(_halo2_string_id_default);
		unit_index = weapon_halo2_inventory_owner(weapon_index);
		/* K unit_is_dual_wielding (unit_dual_wielding.cpp): both hands hold a slot */
		if (unit_index != NONE && unit_halo2_get(unit_index) && unit_halo2_get(unit_index)->primary_weapon_slot != NONE &&
			unit_halo2_get(unit_index)->secondary_weapon_slot != NONE)
			weapon_class = string_id_halo2_resolve(_halo2_animation_dual_weapon_class);
		if (animation_state_halo2_animation_set(animation, string_id_halo2_resolve(_halo2_string_id_current), weapon_class,
				string_id_halo2_resolve(_halo2_string_id_default), set, state_flags, ANIMATION_CHANNEL_HALO2_USUAL_FLAGS))
		{
			weapon->state = state;
		}
		else if (weapon_class == string_id_halo2_resolve(_halo2_animation_dual_weapon_class) &&
			animation_state_halo2_animation_set(animation, string_id_halo2_resolve(_halo2_string_id_current),
				string_id_halo2_resolve(_halo2_string_id_default), string_id_halo2_resolve(_halo2_string_id_default), set,
				state_flags, ANIMATION_CHANNEL_HALO2_USUAL_FLAGS))
		{
			weapon->state = state;
		}
	}
	/* the holder hears of it even if no clip was found */
	weapon = weapon_halo2_get(weapon_index);
	if (weapon_halo2_owner_unit(weapon) != NONE)
		unit_halo2_on_weapon_state_changed(weapon_halo2_owner_unit(weapon), weapon_index, state);
	return TRUE;
}

/* K weapon_on_chambering_frame_event (weapons.cpp @retail 0x105740): a
barrel that pulses on chambering raises shot_pulse at the chambering
clip's event instead of on the shot */
static void weapon_halo2_on_chambering_frame_event(
	long weapon_index)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon_halo2_definition(weapon);
	short barrel_index;

	if (weapon->state == _weapon_halo2_state_chamber_0)
		barrel_index = 0;
	else if (weapon->state == _weapon_halo2_state_chamber_1)
		barrel_index = 1;
	else
		return;
	if (barrel_index < weapon_halo2_count(&definition->barrels, WEAPON_HALO2_BARREL_SLOTS))
	{
		struct weapon_barrel_definition_halo2 const *barrel_definition = weapon_halo2_barrel_definition(definition, barrel_index);

		if (barrel_definition->shot_pulse_setting > 0.0f &&
			WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_pulses_on_chambering_bit))
		{
			weapon->barrels[barrel_index].shot_pulse = 1.0f;
		}
	}
}

/* K weapon_on_animation_finished (weapons.cpp @retail 0x105800): back to
idle, unless charged or being put away */
static void weapon_halo2_on_animation_finished(
	long weapon_index)
{
	switch (weapon_halo2_get(weapon_index)->state)
	{
	case _weapon_halo2_state_charged_0:
	case _weapon_halo2_state_charged_1:
	case _weapon_halo2_state_stowing:
		break;
	default:
		weapon_halo2_change_state_and_animation(weapon_index, _weapon_halo2_state_idle, TRUE);
	}
}

/* K weapon_barrel_take_shot (@retail 0x102fb0), the parts that exist: the
extra shots due, the rounds (spent only by a player-held weapon), the
firing effects' turn with its draws from the shared seed, the burst, the
heat, and the queued shot. (The effects themselves, battery failure and
drain, recoil, kick, camouflage, noise and detonation come with their
systems) */
static void weapon_halo2_barrel_take_shot(
	long weapon_index,
	short barrel_index)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon_halo2_definition(weapon);
	struct weapon_barrel_definition_halo2 const *barrel_definition = weapon_halo2_barrel_definition(definition, barrel_index);
	struct weapon_halo2_barrel *barrel = &weapon->barrels[barrel_index];
	unsigned int *seed = main_halo2_deterministic_seed();
	boolean shot_accepted = FALSE;
	long rounds = barrel_definition->rounds_per_shot;
	long extra_shot_count = 0;
	long effect_tag_index = NONE;
	long effect_kind;
	unsigned char const *firing_entry;
	real effect_strength = 0.0f;
	real heat_fraction = 0.0f;

	object_halo2_wake(weapon_index);
	if (barrel->shots_due >= 1.0f)
	{
		extra_shot_count = (long)floor(barrel->shots_due);
		rounds *= extra_shot_count + 1;
	}
	if (barrel_definition->magazine_index != NONE)
	{
		struct weapon_halo2_magazine *magazine = &weapon->magazines[barrel_definition->magazine_index];

		if (magazine->rounds_loaded < rounds && magazine->rounds_loaded >= barrel_definition->rounds_per_shot)
		{
			extra_shot_count = 0;
			rounds = barrel_definition->rounds_per_shot;
		}
		if ((magazine->rounds_loaded >= rounds || WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_allows_partial_shots_bit)) &&
			(!WEAPON_HALO2_TEST(definition->flags, _weapon_definition_halo2_stops_when_depleted_bit) || !(weapon->battery_used_fraction >= 1.0f)) &&
			magazine->rounds_loaded >= barrel_definition->rounds_minimum &&
			!WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_disabled_bit))
		{
			if (WEAPON_HALO2_TEST(weapon->item.item.flags, _item_halo2_held_by_player_bit))
				magazine->rounds_loaded -= (short)rounds;
			if (magazine->rounds_loaded <= 0)
				magazine->rounds_loaded = 0;
			shot_accepted = TRUE;
		}
	}
	else if (!WEAPON_HALO2_TEST(definition->flags, _weapon_definition_halo2_stops_when_depleted_bit) || !(weapon->battery_used_fraction >= 1.0f))
	{
		shot_accepted = TRUE;
	}

	/* the firing effects' turn: a fixed or random count of attempts each */
	if (barrel_definition->firing_effects.count > 0)
	{
		long effect_count = barrel_definition->firing_effects.count;

		if (barrel->firing_effect_attempts_remaining <= 0)
		{
			short previous_effect = barrel->firing_effect_index;
			short effect_index = previous_effect;

			if (WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_randomizes_firing_effects_bit))
				effect_index = (short)((long)main_halo2_random(seed) % effect_count);
			do
			{
				unsigned char const *entry;
				short lower, upper;

				if (barrel->used_firing_effects == ((1 << effect_count) - 1))
					barrel->used_firing_effects = 0;
				do
				{
					++effect_index;
					if (effect_index >= effect_count)
						effect_index = 0;
				} while (barrel->used_firing_effects & (1 << effect_index));
				entry = tag_block_halo2_element(&barrel_definition->firing_effects, effect_index, WEAPON_FIRING_EFFECT_HALO2_SIZE);
				barrel->firing_effect_index = effect_index;
				barrel->used_firing_effects |= (unsigned short)(1 << effect_index);
				lower = ((short const *)entry)[0];
				upper = ((short const *)entry)[1];
				if (lower == upper)
					barrel->firing_effect_attempts_remaining = lower;
				else
					barrel->firing_effect_attempts_remaining = (short)(lower + (((long)main_halo2_random(seed) * (upper - lower)) >> 16));
			} while (barrel->firing_effect_attempts_remaining <= 0 && effect_index != previous_effect);
		}
		--barrel->firing_effect_attempts_remaining;
		firing_entry = tag_block_halo2_element(&barrel_definition->firing_effects, barrel->firing_effect_index,
			WEAPON_FIRING_EFFECT_HALO2_SIZE);
		/* K: the effect for the outcome (no battery failure yet): a dry
		fire's at full strength, a shot's at the firing level and the
		heat before this shot's */
		if (!shot_accepted)
		{
			WEAPON_HALO2_SET(barrel->flags, _weapon_halo2_barrel_dry_fired_bit, TRUE);
			WEAPON_HALO2_SET(barrel->flags, _weapon_halo2_barrel_unreported_dry_fire_bit, TRUE);
			effect_kind = WEAPON_HALO2_FIRING_EFFECT_DRY_FIRE;
			effect_strength = 1.0f;
		}
		else
		{
			effect_kind = WEAPON_HALO2_FIRING_EFFECT_SHOT;
			effect_strength = barrel->firing_level;
			heat_fraction = definition->overheat_threshold == 0.0f ? 0.0f : weapon->heat / definition->overheat_threshold;
		}
		if (firing_entry)
			memcpy(&effect_tag_index, firing_entry + WEAPON_FIRING_EFFECT_HALO2_EFFECTS_OFFSET +
				effect_kind * (long)sizeof(struct tag_reference_halo2) + 4, sizeof(effect_tag_index));
	}
	if (shot_accepted)
	{
		struct main_halo2_game_time const *time = weapon_halo2_time();

		if (extra_shot_count)
			barrel->shots_due -= (real)extra_shot_count;
		barrel->burst_shot_count += (unsigned short)(extra_shot_count + 1);
		barrel->extra_shots = (short)extra_shot_count;
		++barrel->marker_counter;
		weapon->last_shot_time = time->game_time;
		/* K weapon_notify_player_view (no battery failure yet) */
		first_person_halo2_weapon_state(weapon_index, barrel_index ? _first_person_halo2_state_fire_1 :
			_first_person_halo2_state_fire_0);
		if (barrel_definition->shot_pulse_setting > 0.0f && !WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_pulses_on_chambering_bit))
			barrel->shot_pulse = 1.0f;
		if (barrel_definition->shot_output_setting > 0.0f)
			barrel->shot_output = 1.0f;
		/* K: in multiplayer, the shooter's marker shows the firing (a
		distributed client ignores it) */
		if (main_halo2_current_game() && main_halo2_current_game()->options.game_mode == _main_halo2_game_mode_multiplayer)
		{
			long controlling_unit_index = weapon_halo2_operating_unit(weapon_index);

			if (controlling_unit_index != NONE && unit_halo2_get(controlling_unit_index)->controlling_player != NONE)
			{
				game_engine_halo2_player_marker_set_activity(unit_halo2_get(controlling_unit_index)->controlling_player,
					_hud_marker_activity_halo2_firing);
			}
			weapon = weapon_halo2_get(weapon_index);
		}
		weapon->heat += barrel_definition->heat_per_shot;
		if (!WEAPON_HALO2_TEST(weapon->item.item.flags, _item_halo2_held_by_player_bit) && weapon->heat > definition->overheat_threshold)
			weapon->heat = definition->overheat_threshold;
		else if (weapon->heat > 1.0f)
			weapon->heat = 1.0f;
		weapon_halo2_change_state_and_animation(weapon_index, barrel_index ? _weapon_halo2_state_fire_1 : _weapon_halo2_state_fire_0,
			FALSE);
		weapon = weapon_halo2_get(weapon_index);
		WEAPON_HALO2_SET(barrel->flags, _weapon_halo2_barrel_pending_shot_bit, TRUE);
		WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_pending_shot_bit, TRUE);
		/* K unit_report_weapon_noise (object_lifecycle.cpp @retail 0xbfc30)
		with the barrel's firing noise: the AI hears the shot. (K's last
		loud shot time comes with its users) */
		ai_actors_halo2_report_weapon_noise(weapon_halo2_owner_unit(weapon), 1, barrel_definition->firing_noise);
		weapon = weapon_halo2_get(weapon_index);
		if (definition->weapon_behavior_style == _weapon_halo2_style_second_barrel_overheat && barrel_index == 1)
			WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_second_barrel_overheat_bit, TRUE);
	}
	barrel->timer = 0;
	/* K weapon_barrel_fire: the firing effect after the attempt (a cycling
	barrel's marker counter comes with the markers' nodes) */
	barrel->effect_index = effects_halo2_weapon_play(weapon_index, weapon_halo2_owner_unit(weapon), effect_tag_index,
		barrel->effect_index, effect_strength, heat_fraction);
}

/* K weapon_magazine_update (@retail weapons.cpp), the parts that exist:
the recharge, with fractions carried into later ticks, and the phase
counters. (The reload and chambering phases come with the unit's
actions) */
static boolean weapon_halo2_magazine_update(
	struct weapon_halo2 *weapon,
	struct weapon_definition_halo2 const *definition,
	long magazine_index)
{
	struct weapon_halo2_magazine *magazine = &weapon->magazines[magazine_index];
	struct weapon_magazine_definition_halo2 const *magazine_definition = weapon_halo2_magazine_definition(definition, magazine_index);
	long ticks_per_second = weapon_halo2_time()->ticks_per_second;
	boolean result = FALSE;

	if (magazine_definition->recharge_rounds_per_second > 0 && magazine->rounds_loaded < magazine_definition->rounds_loaded_maximum &&
		ticks_per_second > 0)
	{
		magazine->rounds_loaded += (short)(magazine_definition->recharge_rounds_per_second / ticks_per_second);
		magazine->rounds_fraction += (short)(magazine_definition->recharge_rounds_per_second % ticks_per_second);
		if (magazine->rounds_fraction >= ticks_per_second)
		{
			magazine->rounds_loaded++;
			magazine->rounds_fraction -= (short)ticks_per_second;
		}
		if (magazine->rounds_loaded > magazine_definition->rounds_loaded_maximum)
			magazine->rounds_loaded = magazine_definition->rounds_loaded_maximum;
		result = TRUE;
	}
	if (magazine->ticks > 0)
	{
		magazine->ticks--;
		result = TRUE;
	}
	if (magazine->remaining_load_ticks > 0)
	{
		magazine->remaining_load_ticks--;
		result = TRUE;
	}
	if (magazine->state != _weapon_halo2_magazine_idle)
		result = TRUE;
	return result;
}

/* the part of K weapon_tick's trigger loop for an idle trigger: each
behavior's request of its barrels. (Charging, press-and-hold and a
player's lock-on come with their systems: a lock-on trigger with a player
requests its first barrel as K does without a recent target) */
static void weapon_halo2_idle_trigger(
	long weapon_index,
	struct weapon_halo2 *weapon,
	struct weapon_halo2_trigger *trigger,
	struct weapon_trigger_definition_halo2 const *trigger_definition,
	boolean local_down,
	boolean replicated_down,
	long player_index)
{
	short first = trigger_definition->first_barrel_index;
	short second = trigger_definition->second_barrel_index;

	switch (trigger_definition->behavior)
	{
	case _weapon_trigger_halo2_automatic:
		if ((local_down || replicated_down) && first != NONE && weapon_halo2_barrel_can_fire(weapon_index, first, FALSE))
		{
			trigger->flags |= 1UL << _weapon_halo2_trigger_requesting_fire_bit;
			WEAPON_HALO2_SET(weapon->barrels[first].flags, _weapon_halo2_barrel_fire_requested_bit, TRUE);
		}
		else
		{
			trigger->flags &= ~(1UL << _weapon_halo2_trigger_requesting_fire_bit);
		}
		if (!local_down || replicated_down)
			weapon_halo2_barrel_clear_dry_fire(weapon, first);
		break;
	case _weapon_trigger_halo2_once_per_pull:
	case _weapon_trigger_halo2_lock_on:
	case _weapon_trigger_halo2_zoom_select:
		if (local_down)
		{
			short barrel = first;

			if (trigger_definition->behavior == _weapon_trigger_halo2_zoom_select &&
				(weapon->input_commands & WEAPON_HALO2_CONTROL_ZOOM))
				barrel = second;
			if (trigger_definition->behavior == _weapon_trigger_halo2_lock_on && player_index == NONE)
				barrel = second;
			if ((trigger->flags >> _weapon_halo2_trigger_rearmed_bit) & 1 && barrel != NONE &&
				weapon_halo2_barrel_can_fire(weapon_index, barrel, FALSE))
			{
				WEAPON_HALO2_SET(weapon->barrels[barrel].flags, _weapon_halo2_barrel_fire_requested_bit, TRUE);
				trigger->flags &= ~(1UL << _weapon_halo2_trigger_rearmed_bit);
			}
		}
		else
		{
			trigger->flags |= 1UL << _weapon_halo2_trigger_rearmed_bit;
			weapon_halo2_barrel_clear_dry_fire(weapon, first);
			if (trigger_definition->behavior != _weapon_trigger_halo2_once_per_pull)
				weapon_halo2_barrel_clear_dry_fire(weapon, second);
		}
		break;
	default:
		break;
	}
}

/* ---------- public code */

struct weapon_halo2 *weapon_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || header->type != _object_halo2_weapon)
		return NULL;
	return (struct weapon_halo2 *)object_halo2_get(object_index);
}

/* K item_create (items.cpp @retail 0x10b2c0), then K weapon_initialize
(@retail 0xfdad0): idle without a target, each magazine's initial rounds
loaded up to its capacity and the rest in reserve, the barrels' timers at
127 */
boolean weapon_halo2_create(
	long weapon_index,
	struct object_halo2_placement const *placement)
{
	struct weapon_halo2 *weapon;
	struct weapon_definition_halo2 const *definition;
	long i;

	(void)placement;
	if (!item_halo2_create(weapon_index))
		return FALSE;
	weapon = weapon_halo2_get(weapon_index);
	definition = weapon_halo2_definition(weapon);
	if (!definition)
		return FALSE;
	weapon->state = _weapon_halo2_state_idle;
	weapon->overheat_effect_index = NONE;
	weapon->switch_target = 0.0f;
	weapon->switch_value = 0.0f;
	weapon_halo2_change_state_and_animation(weapon_index, _weapon_halo2_state_idle, TRUE);
	weapon->target_object_index = NONE;
	weapon->target_marker_index = NONE;
	weapon->last_target_time = 0;
	weapon->pull_direction = 0;
	weapon->trigger_hold_ticks = 0;
	weapon->pull_baseline = 0;
	weapon->previous_trigger_pull = 0;
	for (i = 0; i < weapon_halo2_count(&definition->magazines, WEAPON_HALO2_MAGAZINE_SLOTS); i++)
	{
		struct weapon_magazine_definition_halo2 const *magazine = weapon_halo2_magazine_definition(definition, i);
		long remaining;

		weapon->magazines[i].rounds_loaded = magazine->initial_rounds > magazine->rounds_loaded_maximum ?
			magazine->rounds_loaded_maximum : magazine->initial_rounds;
		remaining = magazine->initial_rounds - weapon->magazines[i].rounds_loaded;
		weapon->magazines[i].rounds_unloaded = (short)(remaining > magazine->rounds_unloaded_maximum ?
			magazine->rounds_unloaded_maximum : remaining);
	}
	for (i = 0; i < weapon_halo2_count(&definition->triggers, WEAPON_HALO2_TRIGGER_SLOTS); i++)
		weapon->triggers[i].effect_index = NONE;
	for (i = 0; i < weapon_halo2_count(&definition->barrels, WEAPON_HALO2_BARREL_SLOTS); i++)
	{
		weapon->barrels[i].timer = WEAPON_HALO2_BARREL_TIMER_LIMIT;
		weapon->barrels[i].effect_index = NONE;
	}
	weapon->objective_index = NONE;
	weapon->animation_graph_index = NONE;
	return TRUE;
}

/* K weapon_place_from_scenario (@retail 0xfda00): the first magazine's
rounds (halved by campaign's modifier, which comes with the skulls), rest,
exempt from cleanup, impulses unless it accelerates, lifted if not at
rest */
void weapon_halo2_place(
	long weapon_index,
	void const *placement_record)
{
	struct weapon_halo2_scenario_placement const *placement = placement_record;
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ? weapon_halo2_definition(weapon) : NULL;
	boolean at_rest = (placement->flags & 1) != 0;

	if (!definition)
		return;
	if (definition->magazines.count > 0)
		weapon_halo2_magazine_set_rounds(weapon_index, placement->rounds_loaded, 0, placement->rounds_total);
	object_halo2_set_physics_at_rest(weapon_index, at_rest);
	weapon = weapon_halo2_get(weapon_index);
	weapon->item.object.object_flags |= WEAPON_HALO2_EXEMPT_FROM_CLEANUP;
	WEAPON_HALO2_SET(weapon->item.item.flags, _item_halo2_ignores_impulses_bit, !(placement->flags & 4));
	if (!at_rest)
		weapon->item.object.position.z += WEAPON_HALO2_PLACEMENT_LIFT;
}

/* K weapon_tick (@retail 0xfdfb0), after the item's own update (K
g_object_type_weapon's hierarchy: item_advance_tick first): the draw delay, the switch, heat and
overheating, the magazines, the triggers and then the barrels, so a
trigger can request a shot and its barrel take it on the same tick; the
firing level, barrel cycle, spread and kick. TRUE to stay awake */
boolean weapon_halo2_update(
	long weapon_index)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ? weapon_halo2_definition(weapon) : NULL;
	struct main_halo2_game_time const *time = weapon_halo2_time();
	real seconds = time->seconds_per_tick;
	boolean keep_awake = FALSE, fire_blocked = FALSE;
	boolean pressed[WEAPON_HALO2_INPUT_COUNT], replicated[WEAPON_HALO2_INPUT_COUNT];
	long unit_index, operating_unit, player_index = NONE, i;
	real barrel_blend;

	if (!definition)
		return FALSE;
	keep_awake = item_halo2_advance_tick(weapon_index);
	weapon = weapon_halo2_get(weapon_index);
	unit_index = weapon_halo2_owner_unit(weapon);
	barrel_blend = weapon_halo2_barrel_blend(unit_index, weapon_index);
	if (WEAPON_HALO2_TEST(definition->flags, _weapon_definition_halo2_uses_dual_wield_spread_bit))
		barrel_blend = weapon_halo2_is_dual_wielded(weapon_index) ? 1.0f : 0.0f;
	operating_unit = weapon_halo2_operating_unit(weapon_index);
	if (operating_unit != NONE)
		player_index = unit_halo2_get(operating_unit)->controlling_player;
	if (weapon->target_object_index != NONE && !object_halo2_get(weapon->target_object_index))
		weapon->target_object_index = NONE;

	/* the weapon's own animation (K weapon_update): the state's channels
	advance; the chambering event, else a clip's end (or a clip of one
	frame) finishes the state. (K weapon_animation_update's holder clips,
	weapon_play_holder_animation, come with the scripts that play them; the
	frame events' sounds and effects with the events) */
	{
		struct animation_state_halo2 *state = animation_state_halo2_get(weapon_index);

		if (state)
		{
			struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];
			struct animation_halo2 const *animation = animation_channel_halo2_get_clip(base);

			animation_state_halo2_update(state, 0, NULL, NULL);
			if (base->triggered_events & WEAPON_HALO2_CHAMBER_EVENT)
				weapon_halo2_on_chambering_frame_event(weapon_index);
			else if ((base->status_flags & ANIMATION_CHANNEL_HALO2_IS_ENDING_FLAG) || (animation && animation->frame_count == 1))
				weapon_halo2_on_animation_finished(weapon_index);
			weapon = weapon_halo2_get(weapon_index);
			state = animation_state_halo2_get(weapon_index);
			base = &state->channels[_animation_state_halo2_channel_base];
			animation = animation_channel_halo2_get_clip(base);
			if (base->graph_tag_index != NONE && base->animation_id.index != NONE &&
				(base->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) &&
				!(base->status_flags & ANIMATION_CHANNEL_HALO2_STANDS_STILL_MASK) && animation && animation->frame_count > 1)
			{
				keep_awake = TRUE;
			}
		}
	}

	/* the draw delay */
	if (!WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_draw_delay_elapsed_bit))
	{
		--weapon->draw_delay_ticks;
		if (weapon->draw_delay_ticks <= 0)
			WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_draw_delay_elapsed_bit, TRUE);
		keep_awake = TRUE;
	}

	/* holding the switch command toggles the target every tick */
	if (weapon->input_commands & WEAPON_HALO2_CONTROL_SWITCH)
	{
		WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_switch_effect_handled_bit, FALSE);
		weapon->switch_target = weapon->switch_target == 0.0f ? 1.0f : 0.0f;
	}
	if (weapon->switch_value != weapon->switch_target)
	{
		WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_switch_effect_handled_bit, TRUE);
		if (weapon->switch_target > weapon->switch_value)
		{
			weapon->switch_value += definition->switch_on_rate * seconds;
			if (weapon->switch_value > weapon->switch_target)
				weapon->switch_value = weapon->switch_target;
		}
		else
		{
			weapon->switch_value -= definition->switch_off_rate * seconds;
			if (!(weapon->switch_value > weapon->switch_target))
				weapon->switch_value = weapon->switch_target;
		}
		keep_awake = TRUE;
	}

	/* overheat at the upper threshold, recover below the lower one */
	if (weapon->heat > 0.0f)
	{
		if (weapon->heat >= definition->overheat_threshold && !WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_overheated_bit))
		{
			WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_overheated_bit, TRUE);
			if (definition->weapon_behavior_style == _weapon_halo2_style_second_barrel_overheat &&
				WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_second_barrel_overheat_bit))
				WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_second_barrel_overheat_bit, FALSE);
		}
		if (weapon->charged_output_fraction == 0.0f)
		{
			boolean overheated = WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_overheated_bit);
			real rate = overheated && definition->overheated_cooling_rate > 0.0f ? definition->overheated_cooling_rate : definition->cooling_rate;
			real delta = seconds * rate;

			if (definition->battery_cooling_penalty > 0.0f)
				delta *= 1.0f - weapon->battery_used_fraction * definition->battery_cooling_penalty;
			weapon->heat -= delta;
			if (weapon->heat < 0.0f)
				weapon->heat = 0.0f;
			/* (the recovery animation's request waits for the animations;
			the overheat ends below the recovery threshold) */
		}
		if (WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_overheated_bit) && definition->overheat_recovery_threshold > weapon->heat)
		{
			WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_overheated_bit, FALSE);
			WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_started_recovery_bit, FALSE);
		}
		keep_awake = TRUE;
	}

	weapon->charged_output_fraction = 0.0f;
	if (weapon->state_ticks > 0)
	{
		--weapon->state_ticks;
		keep_awake = TRUE;
	}

	/* local presses and remote requests; blocked input, a state in
	progress or an overheat block both */
	replicated[_weapon_halo2_input_primary] = (weapon->input_commands & WEAPON_HALO2_CONTROL_REPLICATED_PRIMARY) != 0;
	replicated[_weapon_halo2_input_secondary] = (weapon->input_commands & WEAPON_HALO2_CONTROL_REPLICATED_SECONDARY) != 0;
	replicated[_weapon_halo2_input_third] = FALSE;
	pressed[_weapon_halo2_input_primary] = (weapon->input_commands & WEAPON_HALO2_CONTROL_PRIMARY) != 0;
	pressed[_weapon_halo2_input_secondary] = (weapon->input_commands & WEAPON_HALO2_CONTROL_SECONDARY) != 0;
	pressed[_weapon_halo2_input_third] = (weapon->input_commands & WEAPON_HALO2_CONTROL_THIRD) != 0;
	if ((weapon->input_commands & WEAPON_HALO2_CONTROL_BLOCK_FIRE) || weapon->state_ticks > 0 ||
		WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_overheated_bit))
	{
		weapon->trigger_hold_ticks = 0;
		fire_blocked = TRUE;
		keep_awake = TRUE;
	}

	for (i = 0; i < weapon_halo2_count(&definition->magazines, WEAPON_HALO2_MAGAZINE_SLOTS); i++)
		keep_awake |= weapon_halo2_magazine_update(weapon, definition, i);
	for (i = 0; i < weapon_halo2_count(&definition->triggers, WEAPON_HALO2_TRIGGER_SLOTS); i++)
	{
		struct weapon_halo2_trigger *trigger = &weapon->triggers[i];
		struct weapon_trigger_definition_halo2 const *trigger_definition = weapon_halo2_trigger_definition(definition, i);
		boolean local_down = FALSE, replicated_down = FALSE;

		if (trigger->timer > 0)
		{
			--trigger->timer;
			keep_awake = TRUE;
		}
		if (!fire_blocked)
		{
			long input = trigger_definition->input_index;

			if (input >= 0 && input < WEAPON_HALO2_INPUT_COUNT)
			{
				local_down = pressed[input];
				replicated_down = replicated[input];
			}
			if ((trigger->flags >> _weapon_halo2_trigger_forced_down_bit) & 1)
				local_down = TRUE;
		}
		if (trigger->state == _weapon_halo2_trigger_idle)
			weapon_halo2_idle_trigger(weapon_index, weapon, trigger, trigger_definition, local_down, replicated_down, player_index);
		if (trigger->state != _weapon_halo2_trigger_idle || local_down || replicated_down)
			keep_awake = TRUE;
	}

	for (i = 0; i < weapon_halo2_count(&definition->barrels, WEAPON_HALO2_BARREL_SLOTS); i++)
	{
		struct weapon_halo2_barrel *barrel = &weapon->barrels[i];
		struct weapon_barrel_definition_halo2 const *barrel_definition = weapon_halo2_barrel_definition(definition, i);
		boolean active = FALSE;

		if (barrel->shot_pulse > 0.0f)
		{
			barrel->shot_pulse -= barrel_definition->shot_pulse_decay * seconds;
			if (barrel->shot_pulse <= 0.0f)
				barrel->shot_pulse = 0.0f;
			keep_awake = TRUE;
		}
		if (barrel->shot_output > 0.0f)
		{
			barrel->shot_output -= barrel_definition->shot_output_decay * seconds;
			if (barrel->shot_output <= 0.0f)
				barrel->shot_output = 0.0f;
			keep_awake = TRUE;
		}
		if (barrel->ticks > 0)
		{
			--barrel->ticks;
			keep_awake = TRUE;
		}
		switch (barrel->state)
		{
		case _weapon_halo2_barrel_idle:
			if (fire_blocked)
			{
				WEAPON_HALO2_SET(barrel->flags, _weapon_halo2_barrel_fire_requested_bit, FALSE);
			}
			else if (WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_fire_requested_bit))
			{
				boolean wait = FALSE;

				if ((WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_burst_end_bit) ||
					 WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_recovery_end_bit)) &&
					definition->barrels.count > 1)
				{
					struct weapon_halo2_barrel const *other = &weapon->barrels[i == 0];

					if (other->state == _weapon_halo2_barrel_firing && WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_burst_end_bit))
						wait = TRUE;
					if (other->state == _weapon_halo2_barrel_late_recovery &&
						WEAPON_HALO2_TEST(barrel_definition->flags, _weapon_barrel_halo2_waits_for_recovery_end_bit))
						wait = TRUE;
				}
				if (!wait)
					barrel->state = _weapon_halo2_barrel_firing;
				keep_awake = TRUE;
			}
			else if (weapon_halo2_barrel_reload_if_empty(weapon_index, (short)i))
			{
				keep_awake = TRUE;
			}
			if (barrel->state != _weapon_halo2_barrel_firing)
				break;
			/* an idle barrel can enter firing and shoot on the same tick */
		case _weapon_halo2_barrel_firing:
			{
				boolean can_end_burst = FALSE, must_end_burst = FALSE;

				if (fire_blocked)
				{
					weapon_halo2_barrel_begin_recovery(weapon, barrel_definition, (short)i);
				}
				else if (weapon_halo2_barrel_shot_is_due((short)i, weapon_index, &can_end_burst, &must_end_burst))
				{
					if (can_end_burst && !WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_fire_requested_bit))
					{
						weapon_halo2_barrel_begin_recovery(weapon, barrel_definition, (short)i);
					}
					else
					{
						WEAPON_HALO2_SET(barrel->flags, _weapon_halo2_barrel_fire_requested_bit, FALSE);
						active = TRUE;
						weapon_halo2_barrel_take_shot(weapon_index, (short)i);
					}
				}
				else if (must_end_burst || (can_end_burst && !WEAPON_HALO2_TEST(barrel->flags, _weapon_halo2_barrel_fire_requested_bit)))
				{
					weapon_halo2_barrel_begin_recovery(weapon, barrel_definition, (short)i);
				}
				else
				{
					long ticks = barrel->timer + 1;

					active = TRUE;
					barrel->timer = (signed char)(ticks > WEAPON_HALO2_BARREL_TIMER_LIMIT ? WEAPON_HALO2_BARREL_TIMER_LIMIT : ticks);
				}
			}
			break;
		case _weapon_halo2_barrel_recovering:
			if (!barrel->ticks)
				weapon_halo2_barrel_begin_late_recovery(weapon, barrel_definition, (short)i);
			break;
		case _weapon_halo2_barrel_late_recovery:
			if (!barrel->ticks)
				weapon_halo2_barrel_reset(weapon, barrel_definition, (short)i);
			break;
		}
		if (barrel->state != _weapon_halo2_barrel_idle || barrel->ticks > 0)
			keep_awake = TRUE;

		/* the firing level (the firing permutation comes with the regions) */
		if (active)
		{
			barrel->firing_level += barrel_definition->firing_level_rise * seconds;
			if (barrel->firing_level > 1.0f)
				barrel->firing_level = 1.0f;
		}
		else if (barrel->firing_level > 0.0f)
		{
			barrel->firing_level -= barrel_definition->firing_level_decay * seconds;
			if (barrel->firing_level < 0.0f)
				barrel->firing_level = 0.0f;
			keep_awake = TRUE;
		}

		/* both barrels feed the HUD's cycle; each update drops fractional bytes */
		if (barrel->firing_level > 0.0f)
		{
			real cycle = (real)weapon->barrel_cycle * (1.0f / WEAPON_HALO2_BYTE_SCALE);
			real increment = barrel->firing_level * (1.0f / WEAPON_HALO2_BARREL_CYCLE_TICKS);

			if (barrel_definition->barrel_cycle_scale > 0.0f)
				increment = (barrel->firing_level * (1.0f / WEAPON_HALO2_BARREL_CYCLE_TICKS)) * barrel_definition->barrel_cycle_scale;
			weapon->barrel_cycle = (unsigned char)(long)((increment + cycle) * WEAPON_HALO2_BYTE_SCALE);
		}

		/* spread and kick */
		if (active)
		{
			barrel->kick_fraction += barrel_definition->kick_rise * seconds;
			barrel->kick_fraction = (real)(barrel->kick_fraction > 1.0 ? 1.0 : barrel->kick_fraction);
			barrel->spread_fraction += ((1.0f - barrel_blend) * barrel_definition->spread_rise +
				barrel_blend * barrel_definition->alternate_spread_rise) * seconds;
			barrel->spread_fraction = barrel->spread_fraction > 1.0f ? 1.0f : barrel->spread_fraction;
			keep_awake = TRUE;
		}
		else if (barrel->spread_fraction > 0.0f)
		{
			barrel->kick_fraction -= barrel_definition->kick_decay * seconds;
			barrel->kick_fraction = (real)(barrel->kick_fraction > 0.0 ? barrel->kick_fraction : 0.0);
			barrel->spread_fraction -= ((1.0f - barrel_blend) * barrel_definition->spread_decay +
				barrel_blend * barrel_definition->alternate_spread_decay) * seconds;
			barrel->spread_fraction = barrel->spread_fraction > 0.0f ? barrel->spread_fraction : 0.0f;
			keep_awake = TRUE;
		}
	}
	return keep_awake;
}

/* K weapon_set_control_input (@retail 0x100430). (A player's lock-on
target comes with the aim assist) */
void weapon_halo2_set_control_input(
	long weapon_index,
	unsigned short commands,
	real trigger_pull)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);

	if (!weapon)
		return;
	weapon->input_commands = (short)commands;
	weapon->trigger_pull = (unsigned char)(long)(trigger_pull * WEAPON_HALO2_BYTE_SCALE);
	if (commands & WEAPON_HALO2_WAKE_COMMANDS)
		object_halo2_wake(weapon_index);
}

/* K weapon_begin_draw (unit_actions.cpp @retail 0xfff40): the triggers and
magazines reset, the draw state's animation, the draw delay started unless
immediate. (The state ticks follow the first-person view's draw, and the
draw effect comes with the effects) */
void weapon_halo2_begin_draw(
	long weapon_index,
	boolean silent,
	boolean immediate)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ? weapon_halo2_definition(weapon) : NULL;
	long i;

	(void)silent;
	if (!definition)
		return;
	for (i = 0; i < weapon_halo2_count(&definition->triggers, WEAPON_HALO2_TRIGGER_SLOTS); i++)
	{
		weapon->triggers[i].state = _weapon_halo2_trigger_idle;
		weapon->triggers[i].timer = 0;
	}
	for (i = 0; i < weapon_halo2_count(&definition->magazines, WEAPON_HALO2_MAGAZINE_SLOTS); i++)
	{
		weapon->magazines[i].state = _weapon_halo2_magazine_idle;
		weapon->magazines[i].ticks = NONE;
	}
	object_halo2_wake(weapon_index);
	weapon_halo2_change_state_and_animation(weapon_index, _weapon_halo2_state_draw, TRUE);
	weapon = weapon_halo2_get(weapon_index);
	if (immediate)
	{
		weapon->state_ticks = 0;
	}
	else
	{
		WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_draw_delay_elapsed_bit, FALSE);
		weapon->draw_delay_ticks = (short)lroundf((real)weapon_halo2_time()->ticks_per_second * definition->draw_delay);
	}
}

/* K weapon_get_inventory_owner (weapon_holder.cpp @retail 0x101f20) */
long weapon_halo2_inventory_owner(
	long weapon_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);

	return weapon ? weapon_halo2_owner_unit(weapon) : NONE;
}

/* K weapon_find_operating_unit (weapon_holder.cpp @retail 0x101fb0): the
unit parent, or its gunner. (A seat that passes control to the parent
comes with the vehicles) */
long weapon_halo2_operating_unit(
	long weapon_index)
{
	struct object_halo2 const *object = object_halo2_get(weapon_index);
	struct unit_halo2 const *parent;

	if (!object || object->parent_index == NONE)
		return NONE;
	parent = unit_halo2_get(object->parent_index);
	if (!parent)
		return NONE;
	return parent->gunner_index != NONE ? parent->gunner_index : object->parent_index;
}

/* K weapon_can_dual_wield (weapons.cpp) */
boolean weapon_halo2_can_dual_wield(
	long weapon_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ? weapon_halo2_definition(weapon) : NULL;

	return definition && (WEAPON_HALO2_TEST(definition->flags, _weapon_definition_halo2_can_dual_wield_bit) ||
		WEAPON_HALO2_TEST(definition->flags, _weapon_definition_halo2_is_offhand_only_bit));
}

/* K weapon_has_ammunition (weapons.cpp): not with a spent battery, nor
with an empty first magazine that holds rounds */
boolean weapon_halo2_has_ammunition(
	long weapon_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ? weapon_halo2_definition(weapon) : NULL;
	struct weapon_magazine_definition_halo2 const *magazine = definition ? weapon_halo2_magazine_definition(definition, 0) : NULL;

	if (!weapon)
		return FALSE;
	if (weapon->battery_used_fraction >= 1.0f)
		return FALSE;
	if (magazine && magazine->rounds_loaded_maximum > 0 && weapon->magazines[0].rounds_loaded == 0 &&
		weapon->magazines[0].rounds_unloaded == 0)
	{
		return FALSE;
	}
	return TRUE;
}

void weapon_halo2_rounds(
	long weapon_index,
	short magazine_index,
	short *loaded,
	short *unloaded)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);

	*loaded = *unloaded = 0;
	if (weapon && magazine_index >= 0 && magazine_index < WEAPON_HALO2_MAGAZINE_SLOTS)
	{
		*loaded = weapon->magazines[magazine_index].rounds_loaded;
		*unloaded = weapon->magazines[magazine_index].rounds_unloaded;
	}
}

/* K weapon_fire_pending_barrels (@retail 0xfd980): each barrel's queued
shot fired once and its flag cleared, then the weapon's */
static void weapon_halo2_fire_pending_barrels(
	long weapon_index)
{
	struct weapon_halo2 *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon_halo2_definition(weapon);
	long i;

	for (i = 0; definition && i < weapon_halo2_count(&definition->barrels, WEAPON_HALO2_BARREL_SLOTS); i++)
	{
		if (WEAPON_HALO2_TEST(weapon->barrels[i].flags, _weapon_halo2_barrel_pending_shot_bit))
		{
			projectile_halo2_create_from_barrel(weapon_index, (short)i, weapon_halo2_barrel_blend(weapon_halo2_owner_unit(weapon), weapon_index));
			weapon = weapon_halo2_get(weapon_index);
			WEAPON_HALO2_SET(weapon->barrels[i].flags, _weapon_halo2_barrel_pending_shot_bit, FALSE);
		}
	}
	WEAPON_HALO2_SET(weapon->status_flags, _weapon_halo2_pending_shot_bit, FALSE);
}

/* K weapons_fire_pending_shots (@retail 0xfd910): the awake weapons' */
void weapons_halo2_fire_pending_shots(
	void)
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);

		if (header->type == _object_halo2_weapon && (header->flags & OBJECT_HALO2_HEADER_AWAKE))
		{
			struct weapon_halo2 const *weapon = weapon_halo2_get(index);

			if (WEAPON_HALO2_TEST(weapon->status_flags, _weapon_halo2_pending_shot_bit))
				weapon_halo2_fire_pending_barrels(index);
		}
	}
}


/* the weapons at the end of a run: "weapons: 15 (1 held, 14 loose);
shots 16, waiting 16", then each loose one "loose weapon i: tag at x y z" */
void weapons_halo2_describe(
	char const *when,
	void (*print)(char const *format, ...))
{
	long index, count = 0, held = 0, shots = 0, waiting = 0, object_hits = 0, level_hits = 0;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		if (object_halo2_header_get(index)->type == _object_halo2_weapon)
		{
			count++;
			if (weapon_halo2_get(index)->item.item.unit_index != NONE)
				held++;
		}
	}
	projectiles_halo2_statistics(&shots, &waiting);
	projectiles_halo2_hit_counts(&object_hits, &level_hits);
	print("halo2 engine: %s: weapons: %ld (%ld held, %ld loose); shots %ld, waiting %ld; hits %ld on objects, %ld on the level",
		when, count, held, count - held, shots, waiting, object_hits, level_hits);
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct weapon_halo2 const *weapon;

		if (object_halo2_header_get(index)->type != _object_halo2_weapon)
			continue;
		weapon = weapon_halo2_get(index);
		if (weapon->item.item.unit_index == NONE)
		{
			print("halo2 engine: %s: loose weapon %08lx: tag %08lx at %.4f %.4f %.4f", when, (unsigned long)index,
				(unsigned long)weapon->item.object.definition_index, weapon->item.object.position.x,
				weapon->item.object.position.y, weapon->item.object.position.z);
		}
	}
}
/* the headless run's target (ours, for the tests): a biped of the local
player's kind, distance ahead of its eyes along its aim on the ground
below, facing it; then each run's end logs its vitality */
static long weapons_halo2_test_target = NONE;

void weapons_halo2_place_test_target(
	real distance)
{
	long index;

	weapons_halo2_test_target = NONE;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct unit_halo2 const *unit;
		struct object_halo2_placement placement;
		real_point3d eye;

		if (object_halo2_header_get(index)->type != _object_halo2_biped)
			continue;
		unit = unit_halo2_get(index);
		if (unit->controlling_player == NONE)
			continue;
		unit_halo2_eye_position(index, &eye);
		object_halo2_placement_set_defaults(&placement, unit->object.definition_index);
		placement.position = unit->object.position;
		placement.position.x += unit->aim_direction.i * distance;
		placement.position.y += unit->aim_direction.j * distance;
		placement.forward.i = -unit->object.forward.i;
		placement.forward.j = -unit->object.forward.j;
		placement.forward.k = 0.0f;
		placement.up.i = 0.0f;
		placement.up.j = 0.0f;
		placement.up.k = 1.0f;
		weapons_halo2_test_target = object_halo2_new(&placement);
		break;
	}
}

void weapons_halo2_describe_test_target(
	char const *when,
	void (*print)(char const *format, ...))
{
	struct object_halo2 const *target = weapons_halo2_test_target != NONE ? object_halo2_get(weapons_halo2_test_target) : NULL;
	long hits, depleted, killing_hit;

	if (!target)
		return;
	damage_halo2_statistics(&hits, &depleted, &killing_hit);
	print("halo2 engine: %s: target %08lx tag %08lx: body %.6f of %.4f, shield %.6f of %.4f, flags %04x, hits %ld, depleted %ld at hit %ld",
		when, (unsigned long)weapons_halo2_test_target, (unsigned long)target->definition_index, target->body_vitality, target->maximum_body_vitality,
		target->shield_vitality, target->maximum_shield_vitality, (unsigned)target->vitality_flags, hits, depleted, killing_hit);
}

#endif
