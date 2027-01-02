/*
UNITS_HALO2.C

Halo 2's units (units_halo2.h): a unit's creation, its controls from a
player, its aim and look turned toward their goals, its weapons' controls,
and its inventory.

What the Xbox's units do that isn't here yet: seats and vehicles,
animation control, dialogue, actions (reload, melee, grenades: the unit
requests), camouflage, the flashlight, boost, damage reports and the AI's
hooks. Their blocks are appended in creation as the Xbox's are, so the
layout is the Xbox's.

Each function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/characters/unit_object_type.cpp, units.cpp, unit_weapon_queries.cpp,
K/src/base/math/motion_smoothing.cpp, K/src/weapons/weapon_holder.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "units/units_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "items/projectiles_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "units/bipeds_halo2.h"
#include "units/unit_animation_halo2.h"
#include "physics/physlib_halo2.h"
#include "ai/ai_halo2.h"
#include "effects/effects_halo2.h"
#include "animations/animation_state_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZEs and CHECK_OFFSETs) */
typedef char unit_halo2_size_check[sizeof(struct unit_halo2) == UNIT_HALO2_RECORD_SIZE ? 1 : -1];
typedef char unit_halo2_state_flags_check[offsetof(struct unit_halo2, state_flags) == 0x134 ? 1 : -1];
typedef char unit_halo2_controlling_check[offsetof(struct unit_halo2, controlling_player) == 0x13C ? 1 : -1];
typedef char unit_halo2_facing_check[offsetof(struct unit_halo2, facing_goal) == 0x150 ? 1 : -1];
typedef char unit_halo2_look_check[offsetof(struct unit_halo2, look_direction) == 0x18C ? 1 : -1];
typedef char unit_halo2_throttle_check[offsetof(struct unit_halo2, throttle) == 0x1B0 ? 1 : -1];
typedef char unit_halo2_aim_target_check[offsetof(struct unit_halo2, aim_target.primary_score) == 0x1E4 ? 1 : -1];
typedef char unit_halo2_seat_check[offsetof(struct unit_halo2, parent_seat_index) == 0x1FC ? 1 : -1];
typedef char unit_halo2_weapon_set_check[offsetof(struct unit_halo2, weapon_set_version) == 0x210 ? 1 : -1];
typedef char unit_halo2_weapons_check[offsetof(struct unit_halo2, weapon_object_indices) == 0x218 ? 1 : -1];
typedef char unit_halo2_grenades_check[offsetof(struct unit_halo2, grenade_counts) == 0x23E ? 1 : -1];
typedef char unit_halo2_driver_check[offsetof(struct unit_halo2, driver_index) == 0x248 ? 1 : -1];
typedef char unit_halo2_ride_check[offsetof(struct unit_halo2, smoothed_ride_acceleration) == 0x288 ? 1 : -1];
typedef char unit_halo2_camouflage_check[offsetof(struct unit_halo2, camouflage_fade_rate) == 0x2B8 ? 1 : -1];
typedef char unit_halo2_crouch_check[offsetof(struct unit_halo2, crouch) == 0x2C4 ? 1 : -1];
typedef char unit_halo2_death_check[offsetof(struct unit_halo2, death_time) == 0x2E0 ? 1 : -1];
typedef char unit_halo2_sources_check[offsetof(struct unit_halo2, damage_sources) == 0x2F0 ? 1 : -1];
typedef char unit_halo2_blocks_check[offsetof(struct unit_halo2, animation_control_offset) == 0x33E ? 1 : -1];
typedef char unit_halo2_actions_check[offsetof(struct unit_halo2, actions_offset) == 0x346 ? 1 : -1];
typedef char unit_halo2_actions_size_check[sizeof(struct unit_actions_halo2) == 0x44 ? 1 : -1];
typedef char unit_halo2_actions_melee_check[offsetof(struct unit_actions_halo2, melee_name) == 0x2C ? 1 : -1];
typedef char unit_halo2_actions_pose_check[offsetof(struct unit_actions_halo2, pose_mode) == 0x36 ? 1 : -1];
typedef char unit_halo2_control_input_size_check[sizeof(struct unit_halo2_control_input) == UNIT_HALO2_CONTROL_INPUT_SIZE ? 1 : -1];
typedef char unit_halo2_control_input_buttons_check[offsetof(struct unit_halo2_control_input, buttons) == 0x10 ? 1 : -1];
typedef char unit_halo2_control_input_heading_check[offsetof(struct unit_halo2_control_input, desired_heading) == 0x28 ? 1 : -1];
typedef char unit_halo2_control_input_aim_check[offsetof(struct unit_halo2_control_input, aim_target) == 0x58 ? 1 : -1];
typedef char unit_halo2_aim_target_size_check[sizeof(struct unit_halo2_aim_target) == UNIT_HALO2_AIM_TARGET_SIZE ? 1 : -1];

enum
{
	/* K's block sizes: s_unit_animation_control, s_unit_dialogue_state,
	s_unit_actions */
	UNIT_HALO2_ANIMATION_CONTROL_SIZE = 0x124,
	UNIT_HALO2_DIALOGUE_SIZE = 0x58,
	UNIT_HALO2_ACTIONS_SIZE = sizeof(struct unit_actions_halo2),
	/* K s_unit_animation_control next_mode (unit_animation_access.h,
	CHECK_OFFSET 0x2c), s_unit_actions fields */
	UNIT_HALO2_ANIMATION_NEXT_MODE_OFFSET = 0x2C,
	UNIT_HALO2_DIALOGUE_TAG_OFFSET = 0x0,
	UNIT_HALO2_DIALOGUE_UNUSED_OFFSET = 0x4,
	/* K unit_object_type.cpp k_unit_creation_object_flag */
	UNIT_HALO2_CREATION_OBJECT_FLAG = 0x1000,
	/* K unit_object_type.h _unit_aim_casual */
	_unit_halo2_aim_default = 0,
	_unit_halo2_aim_casual = 1,
	/* K k_unit_aim_speed_scale */
	UNIT_HALO2_AIM_SPEED_SCALE = 255,
	/* K k_unit_body_depleted (the vitality flags) */
	_unit_halo2_body_depleted_bit = 2,
	/* K k_unit_weapon_version_mask, player_interaction.cpp k_player_weapon_limit */
	UNIT_HALO2_WEAPON_VERSION_MASK = 0xF,
	UNIT_HALO2_PLAYER_WEAPON_LIMIT = 2,
};

/* K k_unit_aim_change_threshold */
#define UNIT_HALO2_AIM_CHANGE_THRESHOLD 0.0001f

/* ---------- private code */

static struct weapon_definition_halo2 const *unit_halo2_weapon_definition(long weapon_index);

static struct unit_definition_halo2 const *unit_halo2_definition(
	struct unit_halo2 const *unit)
{
	return tag_get(0x756E6974UL /* 'unit' */, unit->object.definition_index);
}

static void unit_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (length > 0.0f)
	{
		vector->i /= length;
		vector->j /= length;
		vector->k /= length;
	}
}

/* K vector3f_turn_with_acceleration (motion_smoothing.cpp @retail 0x11f0d0) */
static void unit_halo2_turn_with_acceleration(
	real_vector3d *forward,
	real_vector3d const *target,
	real time_step,
	real_vector3d *angular_velocity,
	real speed_limit,
	real acceleration_limit)
{
	real_vector3d desired, delta, axis;
	real cosine, angle, desired_speed, step, delta_squared, rotation;

	if (0.0f >= acceleration_limit && 0.0f >= speed_limit)
	{
		memset(angular_velocity, 0, sizeof(*angular_velocity));
		*forward = *target;
		return;
	}
	cosine = forward->i * target->i + (target->j * forward->j + target->k * forward->k);
	cosine = cosine < -1.0f ? -1.0f : cosine > 1.0f ? 1.0f : cosine;
	angle = (real)acos(cosine) * acceleration_limit;
	angle = angle + angle;
	desired_speed = angle >= speed_limit * speed_limit ? speed_limit : (real)sqrt(angle);
	desired.i = forward->j * target->k - forward->k * target->j;
	desired.j = forward->k * target->i - forward->i * target->k;
	desired.k = forward->i * target->j - forward->j * target->i;
	unit_halo2_normalize(&desired);
	desired.i *= desired_speed;
	desired.j *= desired_speed;
	desired.k *= desired_speed;
	delta.i = desired.i - angular_velocity->i;
	delta.j = desired.j - angular_velocity->j;
	delta.k = desired.k - angular_velocity->k;
	delta_squared = delta.k * delta.k + delta.j * delta.j + delta.i * delta.i;
	step = time_step * acceleration_limit;
	if (step * step * 5.0f > delta_squared)
	{
		if (step > desired_speed)
		{
			memset(angular_velocity, 0, sizeof(*angular_velocity));
			*forward = *target;
			return;
		}
		*angular_velocity = desired;
	}
	else
	{
		double scale = step / sqrt(delta_squared);

		angular_velocity->i = (real)(delta.i * scale + angular_velocity->i);
		angular_velocity->j = (real)(delta.j * scale + angular_velocity->j);
		angular_velocity->k = (real)(delta.k * scale + angular_velocity->k);
	}
	axis = *angular_velocity;
	rotation = (real)sqrt(axis.i * axis.i + axis.j * axis.j + axis.k * axis.k);
	unit_halo2_normalize(&axis);
	rotation *= time_step;
	if (rotation != 0.0f)
	{
		real sine = (real)sin(rotation);
		real cos_rotation = (real)cos(rotation);
		real dot = (forward->i * axis.i + (forward->j * axis.j + forward->k * axis.k)) * (1.0f - cos_rotation);
		real cross_j = forward->k * axis.i - forward->i * axis.k;
		real cross_k = forward->i * axis.j - forward->j * axis.i;
		real cross_i = forward->j * axis.k - forward->k * axis.j;

		forward->i = forward->i * cos_rotation + axis.i * dot - cross_i * sine;
		forward->j = forward->j * cos_rotation + axis.j * dot - cross_j * sine;
		forward->k = forward->k * cos_rotation + axis.k * dot - cross_k * sine;
		unit_halo2_normalize(forward);
	}
}

/* K unit_update_aim_and_look (@retail 0xc60c0), without the animation's
angle limits (they come with the animation control): the aim and the
look turned toward their goals at the definition's speeds */
static boolean unit_halo2_update_aim_and_look(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_definition_halo2 const *definition = unit_halo2_definition(unit);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real_vector3d old_aim, old_look;
	real scale, seconds;

	if (!definition || !time || ((unit->object.vitality_flags >> _unit_halo2_body_depleted_bit) & 1))
		return FALSE;
	old_aim = unit->aim_direction;
	old_look = unit->look_direction;
	seconds = time->seconds_per_tick;
	scale = unit->aiming_mode == _unit_halo2_aim_casual ? definition->unit.casual_aiming_modifier : 1.0f;
	unit_halo2_turn_with_acceleration(&unit->aim_direction, &unit->aim_goal, seconds, &unit->aim_angular_velocity,
		definition->unit.aiming_velocity_maximum * scale, definition->unit.aiming_acceleration_maximum * scale);
	if (definition->unit.aiming_velocity_maximum == 0.0f)
	{
		unit->aim_speed_fraction = 0;
		unit->horizontal_aim_speed_fraction = 0;
	}
	else
	{
		real cosine = old_aim.i * unit->aim_direction.i + old_aim.j * unit->aim_direction.j + old_aim.k * unit->aim_direction.k;
		real fraction = (real)acos(cosine < -1.0f ? -1.0f : cosine > 1.0f ? 1.0f : cosine) /
			(seconds * definition->unit.aiming_velocity_maximum);

		fraction = fraction < 0.0f ? 0.0f : fraction > 1.0f ? 1.0f : fraction;
		unit->aim_speed_fraction = (unsigned char)(long)(fraction * UNIT_HALO2_AIM_SPEED_SCALE);
	}
	unit_halo2_turn_with_acceleration(&unit->look_direction, &unit->look_goal, seconds, &unit->look_angular_velocity,
		definition->unit.looking_velocity_maximum * scale, definition->unit.looking_acceleration_maximum * scale);
	if (!(UNIT_HALO2_AIM_CHANGE_THRESHOLD > (real)fabs(old_aim.i - unit->aim_direction.i) &&
		UNIT_HALO2_AIM_CHANGE_THRESHOLD > (real)fabs(old_aim.j - unit->aim_direction.j) &&
		UNIT_HALO2_AIM_CHANGE_THRESHOLD > (real)fabs(old_aim.k - unit->aim_direction.k) &&
		UNIT_HALO2_AIM_CHANGE_THRESHOLD > (real)fabs(old_look.i - unit->look_direction.i) &&
		UNIT_HALO2_AIM_CHANGE_THRESHOLD > (real)fabs(old_look.j - unit->look_direction.j) &&
		UNIT_HALO2_AIM_CHANGE_THRESHOLD > (real)fabs(old_look.k - unit->look_direction.k)))
	{
		object_halo2_header_get(unit_index)->flags |= OBJECT_HALO2_HEADER_LATE_UPDATE;
		return TRUE;
	}
	return FALSE;
}

/* K unit_update_control_input (@retail, unit_object_type.cpp), the part
that exists: a unit no one controls has its controls reset each tick.
(Forced buttons, boost and the vehicle's crew come with them) */
static boolean unit_halo2_update_control_input(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	if (!((unit->state_flags >> _unit_halo2_controlled_bit) & 1))
	{
		struct unit_halo2_control_input idle;

		unit_halo2_control_state_set_defaults(&idle);
		idle.desired_heading = unit->facing_goal;
		idle.target_direction = unit->aim_goal;
		idle.head_direction = unit->look_goal;
		unit_halo2_apply_control_state(unit_index, &idle);
	}
	if (unit->forced_button_ticks > 0)
	{
		unit->forced_button_ticks--;
		unit->input_buttons |= unit->forced_buttons;
		return TRUE;
	}
	return FALSE;
}

/* K unit_weapon_set_advance (@retail 0xcea00): the four-bit inventory
version moved on, so choices made for the old inventory are refused */
static void unit_halo2_weapon_set_advance(
	struct unit_halo2 *unit)
{
	short counter = (short)((unsigned char)(unit->weapon_set_version + 1) & UNIT_HALO2_WEAPON_VERSION_MASK);

	unit->weapon_set_version = counter;
	unit->weapon_selection_version = counter;
}

/* K unit_set_slot_weapon (@retail 0xcea70): a weapon put in the slot,
owned and stowed; or the slot emptied, its weapon deleted or dropped */
static void unit_halo2_set_slot_weapon(
	long unit_index,
	short slot,
	long weapon_index,
	boolean delete_old)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	if (weapon_index != NONE)
	{
		item_halo2_set_owner_unit(weapon_index, unit_index);
		item_halo2_put_in_inventory(weapon_index);
		unit = unit_halo2_get(unit_index);
		unit->weapon_object_indices[slot] = weapon_index;
		unit->last_weapon_ready_time[slot] = 0;
	}
	else
	{
		long old_weapon_index = unit->weapon_object_indices[slot];

		unit->weapon_object_indices[slot] = NONE;
		if (old_weapon_index != NONE && delete_old)
			object_halo2_request_deletion(old_weapon_index);
	}
	unit_halo2_weapon_set_advance(unit_halo2_get(unit_index));
}

/* K unit_attach_weapon_to_hand (unit_object_type.cpp @retail 0xd0870): the
weapon at the unit's right hand marker, or its left for the secondary hand;
on the weapon, the unit's preferred gun marker if the weapon has it, else
the weapon's own hand marker (its origin for none) */
static void unit_halo2_attach_weapon_to_hand(
	long weapon_index,
	long unit_index,
	boolean secondary)
{
	struct unit_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG,
		object_halo2_get(unit_index)->definition_index);
	struct weapon_definition_halo2 const *weapon_definition = unit_halo2_weapon_definition(weapon_index);
	struct object_marker_halo2 marker;
	long parent_marker_name = secondary ? definition->unit.left_hand_marker_name : definition->unit.right_hand_marker_name;
	long marker_name = definition->unit.preferred_gun_marker_name;

	if (marker_name == NONE || marker_name == 0 || !object_halo2_find_markers(weapon_index, marker_name, &marker, 1))
		marker_name = weapon_definition ? weapon_definition->hand_marker_name : 0;
	item_halo2_attach_to_unit_marker(weapon_index, unit_index, parent_marker_name, marker_name);
}

/* K unit_can_ready_weapon (unit_object_type.cpp @retail 0xcd6a0): a seat
that allows weapons and an idle for the weapon in the mode (the seat's
label for a rider, NONE or current meaning that one); vehicles skip both;
the weapon may exclude players */
boolean unit_halo2_can_ready_weapon(
	long unit_index,
	long mode_name,
	long weapon_index)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct weapon_definition_halo2 const *weapon = unit_halo2_weapon_definition(weapon_index);
	long const current = string_id_halo2_resolve(_halo2_string_id_current);
	long seat_mode_name = current;
	boolean seat_blocks = FALSE, result;

	if (!unit || !weapon)
		return FALSE;
	if (unit->object.parent_index != NONE && unit->parent_seat_index != NONE)
	{
		struct unit_halo2 const *parent = unit_halo2_get(unit->object.parent_index);
		struct unit_definition_halo2 const *definition = parent ? unit_halo2_definition(parent) : NULL;
		struct unit_seat_definition_halo2 const *seat = definition ?
			TAG_BLOCK_HALO2_GET(&definition->unit.seats, unit->parent_seat_index, struct unit_seat_definition_halo2) : NULL;

		if (seat)
		{
			seat_mode_name = seat->label;
			seat_blocks = !((seat->flags >> _unit_seat_halo2_allows_weapons_bit) & 1);
		}
	}
	if (mode_name == NONE || mode_name == current)
		mode_name = seat_mode_name;
	if (object_halo2_header_get(unit_index)->type == _object_halo2_vehicle)
		result = TRUE;
	else if (seat_blocks)
		result = FALSE;
	else
		result = unit_animation_halo2_supports_weapon(unit_index, mode_name, weapon->animation_weapon_class,
			weapon->animation_weapon_type);
	if (unit->controlling_player != NONE && ((weapon->flags >> _weapon_definition_halo2_exclude_players_bit) & 1))
		result = FALSE;
	return result;
}

/* K unit_action_reset_weapon_animations (unit_actions.cpp @retail 0xe8620):
the hand's default weapon names, a gunner that can't steer taking its
parent's primary weapon's */
void unit_halo2_reset_weapon_animations(
	long unit_index,
	boolean primary)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long weapon_class = string_id_halo2_resolve(_halo2_string_id_default);
	long weapon_type = weapon_class;

	if (unit->object.parent_index != NONE && unit->parent_seat_index != NONE)
	{
		struct unit_halo2 const *parent = unit_halo2_get(unit->object.parent_index);
		struct unit_definition_halo2 const *definition = unit_halo2_definition(parent);
		struct unit_seat_definition_halo2 const *seat =
			TAG_BLOCK_HALO2_GET(&definition->unit.seats, unit->parent_seat_index, struct unit_seat_definition_halo2);
		long weapon_index = parent->primary_weapon_slot != NONE ? parent->weapon_object_indices[parent->primary_weapon_slot] : NONE;

		if (seat && ((seat->flags >> _unit_seat_halo2_controls_weapon_bit) & 1) &&
			!((seat->flags >> _unit_seat_halo2_can_steer_bit) & 1) && weapon_index != NONE)
		{
			struct weapon_definition_halo2 const *weapon = unit_halo2_weapon_definition(weapon_index);

			weapon_class = weapon->animation_weapon_class;
			weapon_type = weapon->animation_weapon_type;
		}
	}
	unit_animation_halo2_set_weapon(unit_index, weapon_type, weapon_class, primary);
}

/* K unit_action_stow_weapon (unit_actions.cpp @retail 0xe8460): the hand's
weapon into the inventory at once. (K's weapon_finish_late_reloads,
weapon_begin_stow, the cleared triggers and magazines and the first-person
view come with the weapon's actions) */
void unit_halo2_stow_weapon(
	long unit_index,
	boolean primary)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	signed char *slot = primary ? &unit->primary_weapon_slot : &unit->secondary_weapon_slot;
	long weapon_index = *slot != NONE ? unit->weapon_object_indices[*slot] : NONE;

	if (weapon_index != NONE)
	{
		item_halo2_put_in_inventory(weapon_index);
		unit = unit_halo2_get(unit_index);
		slot = primary ? &unit->primary_weapon_slot : &unit->secondary_weapon_slot;
		*slot = NONE;
	}
}

/* K unit_action_holster_weapon (unit_actions.cpp @retail 0xe8510) and
unit_action_draw_weapon (@retail 0xe8720), as an immediate switch does
them: the hand's weapon stowed, the desired one attached to the hand,
made current and drawn. (The holster and draw animations, the first
person view and the zoom come with the unit's actions) */
static void unit_halo2_switch_hand_weapon(
	long unit_index,
	long hand,
	boolean silent,
	long mode_name)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	signed char *current = hand == _unit_halo2_hand_primary ? &unit->primary_weapon_slot : &unit->secondary_weapon_slot;
	signed char desired = hand == _unit_halo2_hand_primary ? unit->desired_primary_slot : unit->desired_secondary_slot;
	signed char other = hand == _unit_halo2_hand_primary ? unit->secondary_weapon_slot : unit->primary_weapon_slot;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long weapon_index;

	/* K unit_action_weapon_switch (@retail 0xe8980): a desired weapon the
	unit can't ready (none in the slot, or no idle for it in the mode)
	leaves the switch undone */
	if (desired != NONE && (unit->weapon_object_indices[desired] == NONE ||
		!unit_halo2_can_ready_weapon(unit_index, mode_name, unit->weapon_object_indices[desired])))
	{
		return;
	}
	if (*current != NONE)
	{
		weapon_index = unit->weapon_object_indices[*current];
		if (weapon_index != NONE)
			item_halo2_put_in_inventory(weapon_index);
		unit = unit_halo2_get(unit_index);
		current = hand == _unit_halo2_hand_primary ? &unit->primary_weapon_slot : &unit->secondary_weapon_slot;
		*current = NONE;
	}
	if (desired == NONE || desired == other)
		return;
	weapon_index = unit->weapon_object_indices[desired];
	if (weapon_index == NONE)
		return;
	unit_halo2_attach_weapon_to_hand(weapon_index, unit_index, hand != _unit_halo2_hand_primary);
	unit = unit_halo2_get(unit_index);
	if (hand == _unit_halo2_hand_primary)
		unit->primary_weapon_slot = desired;
	else
		unit->secondary_weapon_slot = desired;
	unit->last_weapon_ready_time[desired] = time ? time->game_time : 0;
	/* K unit_action_draw_weapon: the weapon's animation names (K
	unit_animation_set_weapon @retail 0x10fd40; K first asks
	unit_animation_supports_weapon: with the actions) */
	{
		struct weapon_definition_halo2 const *weapon_definition = unit_halo2_weapon_definition(weapon_index);
		/* the other hand's desired weapon makes the class dual */
		signed char other_desired = hand == _unit_halo2_hand_primary ? unit->desired_secondary_slot : unit->desired_primary_slot;

		if (weapon_definition)
			unit_animation_halo2_set_weapon(unit_index, weapon_definition->animation_weapon_type,
				other_desired != NONE && unit->weapon_object_indices[other_desired] != NONE ?
				string_id_halo2_resolve(_halo2_animation_dual_weapon_class) :
				weapon_definition->animation_weapon_class, hand == _unit_halo2_hand_primary);
	}
	weapon_halo2_begin_draw(weapon_index, silent, silent);
}

/* K unit_find_next_grenade_type (unit_object_type.cpp @retail 0xcbec0):
the next type the unit has, from the given one (type 0 for NONE), back for
a negative direction, else forward; direction 0 takes the given type first;
NONE without grenades */
static short unit_halo2_find_next_grenade_type(
	long unit_index,
	short grenade_type,
	short direction)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	short result = NONE, type;

	if (grenade_type == NONE)
		grenade_type = 0;
	type = grenade_type;
	do
	{
		if (unit->grenade_counts[type] > 0)
		{
			result = type;
			if (type != grenade_type || direction == 0)
				break;
		}
		if (direction < 0)
			type = type == 0 ? UNIT_HALO2_GRENADE_TYPE_COUNT - 1 : type - 1;
		else
			type = type == UNIT_HALO2_GRENADE_TYPE_COUNT - 1 ? 0 : type + 1;
	} while (type != grenade_type);
	return result;
}

/* K unit_update_weapon_control (unit_object_type.cpp @retail 0xc58f0), the
parts that exist: a death's delayed weapon drop; the fire blends counted
down; for a living unit each
hand's ready time and the switch to its desired weapon (immediate until
the unit's actions, which animate it); then each hand's weapon given its
commands from the input bits and its pull, and the grenade type chosen.
(The raised and lowered weapon, reloads and the zoom's sounds come
with the unit's actions and animations; block-fire while an action plays
with them too) */
static boolean unit_halo2_update_weapon_control(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	boolean changed = FALSE;
	long hand;

	/* a death animation delays the weapon drop */
	if ((signed char)unit->weapon_drop_ticks > 0)
	{
		if (--unit->weapon_drop_ticks == 0)
		{
			unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_offhand);
			unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_primary);
		}
		changed = TRUE;
	}
	if (unit->primary_fire_blend_ticks > 0)
	{
		unit->primary_fire_blend_ticks--;
		changed = TRUE;
	}
	if (unit->secondary_fire_blend_ticks > 0)
	{
		unit->secondary_fire_blend_ticks--;
		changed = TRUE;
	}
	if (!((unit->object.vitality_flags >> _unit_halo2_body_depleted_bit) & 1))
	{
		for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
		{
			signed char current = hand == _unit_halo2_hand_primary ? unit->primary_weapon_slot : unit->secondary_weapon_slot;
			signed char wanted = hand == _unit_halo2_hand_primary ? unit->desired_primary_slot : unit->desired_secondary_slot;

			if (current != NONE && time)
				unit->last_weapon_ready_time[current] = time->game_time;
			if (wanted != current)
			{
				unit_halo2_switch_hand_weapon(unit_index, hand, FALSE, NONE);
				unit = unit_halo2_get(unit_index);
			}
		}
		/* (the reload requests come with the reloads) the grenade type
		chosen, the requested one first */
		if (unit->next_grenade_index != unit->current_grenade_index && !unit_animation_halo2_blocks_new_action(unit_index))
		{
			short grenade_type = unit_halo2_find_next_grenade_type(unit_index, unit->next_grenade_index, 0);

			unit = unit_halo2_get(unit_index);
			if (grenade_type != NONE)
				unit->current_grenade_index = (signed char)grenade_type;
		}
		unit->current_zoom_level = unit->desired_zoom_level;
	}
	for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
	{
		signed char slot = hand == _unit_halo2_hand_primary ? unit->primary_weapon_slot : unit->secondary_weapon_slot;
		unsigned long buttons = unit->input_buttons;
		unsigned short flags = 0;
		long weapon_index;
		real pull;

		if (slot == NONE || (weapon_index = unit->weapon_object_indices[slot]) == NONE)
			continue;
#define UNIT_HALO2_BUTTON(bit, flag) if ((buttons >> (bit)) & 1) flags |= (flag)
		if (hand == _unit_halo2_hand_primary)
		{
			UNIT_HALO2_BUTTON(_unit_halo2_input_primary_trigger_bit, WEAPON_HALO2_CONTROL_PRIMARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_secondary_trigger_bit, WEAPON_HALO2_CONTROL_SECONDARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_main_replicated_primary_bit, WEAPON_HALO2_CONTROL_REPLICATED_PRIMARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_main_replicated_secondary_bit, WEAPON_HALO2_CONTROL_REPLICATED_SECONDARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_main_switch_bit, WEAPON_HALO2_CONTROL_SWITCH);
			UNIT_HALO2_BUTTON(_unit_halo2_input_main_dry_fire_bit, WEAPON_HALO2_CONTROL_DRY_FIRE);
			memcpy(&pull, &unit->main_fire_pull, sizeof(pull));
		}
		else
		{
			UNIT_HALO2_BUTTON(_unit_halo2_input_offhand_primary_bit, WEAPON_HALO2_CONTROL_PRIMARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_offhand_secondary_bit, WEAPON_HALO2_CONTROL_SECONDARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_offhand_replicated_primary_bit, WEAPON_HALO2_CONTROL_REPLICATED_PRIMARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_offhand_replicated_secondary_bit, WEAPON_HALO2_CONTROL_REPLICATED_SECONDARY);
			UNIT_HALO2_BUTTON(_unit_halo2_input_offhand_switch_bit, WEAPON_HALO2_CONTROL_SWITCH);
			UNIT_HALO2_BUTTON(_unit_halo2_input_offhand_dry_fire_bit, WEAPON_HALO2_CONTROL_DRY_FIRE);
			memcpy(&pull, &unit->offhand_fire_pull, sizeof(pull));
		}
		UNIT_HALO2_BUTTON(_unit_halo2_input_third_trigger_bit, WEAPON_HALO2_CONTROL_THIRD);
#undef UNIT_HALO2_BUTTON
		if (unit->current_zoom_level != NONE)
			flags |= WEAPON_HALO2_CONTROL_ZOOM;
		weapon_halo2_set_control_input(weapon_index, flags, pull);
		unit = unit_halo2_get(unit_index);
	}
	return changed;
}

/* ---------- public code */

struct unit_halo2 *unit_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || !(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
		return NULL;
	return (struct unit_halo2 *)object_halo2_get(object_index);
}

/* K unit_control_state_set_defaults (@retail 0xc6ef0) */
void unit_halo2_control_state_set_defaults(
	struct unit_halo2_control_input *state)
{
	memset(state, 0, sizeof(*state));
	state->aiming_mode = _unit_halo2_aim_default;
	/* K _animation_mode_default ("combat"), the map's number for it */
	state->stance_name = string_id_halo2_resolve(_halo2_animation_mode_default);
	state->weapon_set_identifier = NONE;
	state->main_hand_slot = NONE;
	state->offhand_slot = NONE;
	state->grenade_index = NONE;
	state->magnification_step = NONE;
	state->desired_heading.i = 1.0f;
	state->target_direction.i = 1.0f;
	state->head_direction.i = 1.0f;
	state->aim_target.object_index = NONE;
	state->aim_target.marker_index = NONE;
	state->aim_target.player_index = NONE;
}

/* K unit_apply_control_state (@retail 0xc6de0) */
void unit_halo2_apply_control_state(
	long unit_index,
	struct unit_halo2_control_input const *state)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	if (!unit)
		return;
	unit->throttle = state->throttle;
	unit->main_fire_pull = state->main_fire_pull;
	unit->offhand_fire_pull = state->offhand_fire_pull;
	unit->aiming_mode = (signed char)state->aiming_mode;
	if (state->weapon_set_identifier == unit->weapon_selection_version)
	{
		unit->desired_primary_slot = state->main_hand_slot;
		unit->desired_secondary_slot = state->offhand_slot;
	}
	if (state->grenade_index != NONE)
		unit->next_grenade_index = (signed char)state->grenade_index;
	unit->desired_zoom_level = (signed char)state->magnification_step;
	unit->input_buttons = state->buttons;
	unit->look_goal = state->head_direction;
	unit->aim_goal = state->target_direction;
	unit->facing_goal = state->desired_heading;
	unit->stance_name = state->stance_name;
	unit->eye_target_point = state->eye_target_point;
	unit->aim_target = state->aim_target;
}

/* K unit_set_active (units.cpp @retail 0xcbf60), with the weapons'
held-by-player flags. (The vehicle's driver and gunner come with them) */
void unit_halo2_set_active(
	long unit_index,
	boolean active)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	long slot;

	if (!unit)
		return;
	if (unit->actor_index != NONE || unit->actor_slot_index != NONE || unit->controlling_player != NONE)
		active = TRUE;
	if ((unit->object.vitality_flags >> _unit_halo2_body_depleted_bit) & 1)
		active = FALSE;
	if (active)
		unit->state_flags |= (1UL << _unit_halo2_controlled_bit) | (1UL << _unit_halo2_active_bit);
	else
		unit->state_flags &= ~((1UL << _unit_halo2_controlled_bit) | (1UL << _unit_halo2_active_bit));
	for (slot = 0; slot < UNIT_HALO2_WEAPON_SLOT_COUNT; slot++)
	{
		if (unit->weapon_object_indices[slot] != NONE)
			item_halo2_update_held_by_player(unit->weapon_object_indices[slot]);
	}
}

/* K unit_on_creation (unit_object_type.cpp @retail 0xc4410): empty hands,
no controller, the three blocks appended (animation control, dialogue,
actions), facing, looking and aiming along the spawn direction, the
definition's grenades and the placement's team. (The animation's
default pose, the dialogue's definition and the eye nodes come with the
animations and dialogue) */
boolean unit_halo2_create(
	long unit_index,
	struct object_halo2_placement const *placement)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_definition_halo2 const *definition = unit ? unit_halo2_definition(unit) : NULL;
	struct main_halo2_current_game const *game = main_halo2_current_game();
	long i;

	if (!unit || !definition)
		return FALSE;
	unit->equipment_index = NONE;
	memset(unit->weapon_object_indices, 0xFF, sizeof(unit->weapon_object_indices));
	unit->weapon_selection_version = 0;
	unit->weapon_set_version = 0;
	unit->secondary_weapon_slot = NONE;
	unit->primary_weapon_slot = NONE;
	unit->desired_secondary_slot = NONE;
	unit->desired_primary_slot = NONE;
	unit->current_grenade_index = NONE;
	unit->next_grenade_index = NONE;
	unit->current_zoom_level = NONE;
	unit->desired_zoom_level = NONE;
	unit->controlling_player = NONE;
	unit->previous_player_index = NONE;
	unit->actor_index = NONE;
	unit->actor_slot_index = NONE;
	unit->parent_seat_index = NONE;
	unit->driver_index = NONE;
	unit->gunner_index = NONE;
	unit->replicated_parent_index = NONE;
	unit->replicated_seat_index = NONE;
	unit->replicated_player_index = NONE;
	unit->replicated_actor_slot_index = NONE;
	unit->forced_button_ticks = 0;
	unit->pending_damage_category = 0;
	unit->damage_report_delay_ticks = 0;
	unit->peak_recent_damage = 0.0f;
	unit->pending_attacker_index = NONE;
	unit->death_time = NONE;
	unit->last_vehicle_index = NONE;
	unit->last_vehicle_interaction_time = NONE;
	unit->seat_impulse_ticks = 0;
	unit->last_squad_index = NONE;
	unit->death_delay_ticks = 0;
	unit->unused2d4 = NONE;
	unit->recent_enemy_kill_count = 0;
	unit->last_enemy_kill_time = NONE;
	unit->first_eye_node_index = NONE;
	unit->second_eye_node_index = NONE;
	unit->boost_cycle_time = 0.0f;
	unit->boost_cooldown_time = 0.0f;
	memset(&unit->aim_target, 0, sizeof(unit->aim_target));
	unit->aim_target.object_index = NONE;
	unit->aim_target.marker_index = NONE;
	for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
	{
		unit->damage_sources[i].time = NONE;
		unit->damage_sources[i].amount = 0.0f;
		unit->damage_sources[i].object_index = NONE;
		unit->damage_sources[i].player_index = NONE;
		unit->damage_codes[i] = 0;
	}
	unit->aim_target.player_index = NONE;
	for (i = 0; i < UNIT_HALO2_DAMAGE_SOURCE_COUNT; i++)
	{
		unit->damage_sources[i].time = NONE;
		unit->damage_sources[i].amount = 0.0f;
		unit->damage_sources[i].object_index = NONE;
		unit->damage_sources[i].player_index = NONE;
		unit->damage_codes[i] = 0;
	}
	if (unit->object.animation_state.offset == NONE || unit->object.animation_state.size == 0)
		return FALSE;
	if (!object_halo2_memory_append(unit_index, offsetof(struct unit_halo2, animation_control_size), UNIT_HALO2_ANIMATION_CONTROL_SIZE, 0) ||
		!object_halo2_memory_append(unit_index, offsetof(struct unit_halo2, dialogue_size), UNIT_HALO2_DIALOGUE_SIZE, 0) ||
		!object_halo2_memory_append(unit_index, offsetof(struct unit_halo2, actions_size), UNIT_HALO2_ACTIONS_SIZE, 0))
	{
		return FALSE;
	}
	unit = unit_halo2_get(unit_index);
	{
		struct unit_actions_halo2 *actions = (struct unit_actions_halo2 *)((unsigned char *)unit + unit->actions_offset);
		unsigned char *dialogue = (unsigned char *)unit + unit->dialogue_offset;
		long none = NONE;

		/* K unit_new's s_unit_actions: the grenade projectile and type, the
		smash target and the melee name */
		actions->grenade_projectile_index = NONE;
		actions->grenade_type = NONE;
		actions->smash_target_index = NONE;
		actions->melee_name = NONE;
		memcpy((unsigned char *)unit + unit->animation_control_offset + UNIT_HALO2_ANIMATION_NEXT_MODE_OFFSET, &none, sizeof(none));
		/* K unit_animation_reset (unit_object_type.cpp:5401) */
		unit_animation_halo2_reset(unit_index);
		unit = unit_halo2_get(unit_index);
		dialogue = (unsigned char *)unit + unit->dialogue_offset;
		memcpy(dialogue + UNIT_HALO2_DIALOGUE_TAG_OFFSET, &none, sizeof(none));
		memcpy(dialogue + UNIT_HALO2_DIALOGUE_UNUSED_OFFSET, &none, sizeof(none));
	}
	unit->look_direction = unit->object.forward;
	unit->look_goal = unit->object.forward;
	unit->aim_direction = unit->object.forward;
	unit->aim_goal = unit->object.forward;
	unit->facing_goal = unit->object.forward;
	/* K unit_on_create (unit_object_type.cpp:5415): _animation_mode_default */
	unit->stance_name = string_id_halo2_resolve(_halo2_animation_mode_default);
	if (definition->unit.grenade_type >= 0 && definition->unit.grenade_type < UNIT_HALO2_GRENADE_TYPE_COUNT &&
		definition->unit.grenade_count >= 0)
	{
		unit->grenade_counts[definition->unit.grenade_type] = (signed char)definition->unit.grenade_count;
	}
	unit->object.object_flags |= UNIT_HALO2_CREATION_OBJECT_FLAG;
	unit->team = placement->owner_team;
	if (game && game->options.game_mode == _main_halo2_game_mode_campaign_level && unit->team == NONE)
		unit->team = definition->unit.default_team;
	return TRUE;
}

/* K k_ride_*_weight (unit_object_type.cpp) */
/* K k_unit_clearance_attempts (unit_object_type.cpp) */
#define UNIT_HALO2_CLEARANCE_ATTEMPTS 3
#define UNIT_HALO2_RIDE_PREVIOUS_WEIGHT 0.7f
#define UNIT_HALO2_RIDE_SAMPLE_WEIGHT 0.3f
#define UNIT_HALO2_RIDE_SMOOTHED_PREVIOUS_WEIGHT 0.95f
#define UNIT_HALO2_RIDE_SMOOTHED_SAMPLE_WEIGHT 0.05f

/* K unit_get_acceleration_frame (unit_object_type.cpp:2942): a rider's
seat marker axes at its parent's place and the seat's settings, or the
unit's own facing, place and settings */
static boolean unit_halo2_get_acceleration_frame(
	long unit_index,
	real_matrix4x3 *matrix,
	struct unit_seat_acceleration_halo2 *settings)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);

	matrix->scale = 1.0f;
	if (unit->object.parent_index != NONE && unit->parent_seat_index != NONE)
	{
		struct unit_definition_halo2 const *definition = unit_halo2_definition(unit_halo2_get(unit->object.parent_index));
		struct unit_seat_definition_halo2 const *seat = definition ?
			TAG_BLOCK_HALO2_GET(&definition->unit.seats, unit->parent_seat_index, struct unit_seat_definition_halo2) : NULL;
		struct object_marker_halo2 marker;

		if (!seat || !object_halo2_find_markers(unit->object.parent_index, seat->marker_name, &marker, 1))
			return FALSE;
		*matrix = marker.matrix;
		object_halo2_world_position(unit->object.parent_index, &matrix->position);
		*settings = seat->acceleration;
	}
	else
	{
		struct unit_definition_halo2 const *definition = unit_halo2_definition(unit);

		if (!definition)
			return FALSE;
		object_halo2_world_position(unit_index, &matrix->position);
		matrix->forward = unit->object.forward;
		matrix->up = unit->object.up;
		*settings = definition->unit.acceleration;
	}
	return TRUE;
}

/* K unit_update_ride_acceleration (unit_object_type.cpp @retail 0xce0c0):
the frame's acceleration from two differences of its place, along its
axes and scaled; the limits' flags from it; a smoothed copy for the ride
overlays, a skipped sample counting as zero */
static void unit_halo2_update_ride_acceleration(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real_matrix4x3 matrix;
	struct unit_seat_acceleration_halo2 settings;
	real previous_weight = UNIT_HALO2_RIDE_PREVIOUS_WEIGHT, sample_weight = UNIT_HALO2_RIDE_SAMPLE_WEIGHT;
	boolean skip_sample = FALSE;

	unit->state_flags &= ~((1UL << _unit_halo2_ride_unseats_rider_bit) | (1UL << _unit_halo2_ride_blocks_actions_bit));
	if ((unit->object.vitality_flags >> _object_halo2_body_depleted_bit) & 1)
	{
		struct biped_halo2 const *biped = object_halo2_header_get(unit_index)->type == _object_halo2_biped ?
			biped_halo2_get(unit_index) : NULL;

		skip_sample = !biped || !((biped->biped_flags >> _biped_halo2_airborne_bit) & 1);
	}
	if (unit_halo2_get_acceleration_frame(unit_index, &matrix, &settings) && !skip_sample)
	{
		real const ticks_per_second = time ? (real)time->ticks_per_second : 30.0f;
		real_vector3d velocity, acceleration, left;
		real forward, sideways, vertical, limit;

		left.i = matrix.up.j * matrix.forward.k - matrix.up.k * matrix.forward.j;
		left.j = matrix.up.k * matrix.forward.i - matrix.up.i * matrix.forward.k;
		left.k = matrix.up.i * matrix.forward.j - matrix.up.j * matrix.forward.i;
		velocity.i = (matrix.position.x - unit->previous_ride_position.x) * ticks_per_second;
		velocity.j = (matrix.position.y - unit->previous_ride_position.y) * ticks_per_second;
		velocity.k = (matrix.position.z - unit->previous_ride_position.z) * ticks_per_second;
		acceleration.i = (velocity.i - unit->previous_ride_velocity.i) * ticks_per_second;
		acceleration.j = (velocity.j - unit->previous_ride_velocity.j) * ticks_per_second;
		acceleration.k = (velocity.k - unit->previous_ride_velocity.k) * ticks_per_second;
		unit->local_ride_acceleration.i = (matrix.forward.i * acceleration.i + matrix.forward.j * acceleration.j +
			matrix.forward.k * acceleration.k) * settings.axis_scale.i;
		unit->local_ride_acceleration.j = (left.i * acceleration.i + left.j * acceleration.j +
			left.k * acceleration.k) * settings.axis_scale.j;
		unit->local_ride_acceleration.k = (matrix.up.i * acceleration.i + matrix.up.j * acceleration.j +
			matrix.up.k * acceleration.k) * settings.axis_scale.k;
		forward = fabsf(unit->local_ride_acceleration.i);
		sideways = fabsf(unit->local_ride_acceleration.j);
		vertical = fabsf(unit->local_ride_acceleration.k);
		limit = settings.action_limit;
		if (limit > 0.0f && (forward > limit || sideways > limit || vertical > limit))
			unit->state_flags |= 1UL << _unit_halo2_ride_blocks_actions_bit;
		/* (K skips the exit test on a distributed multiplayer client: the
		simulation here is the host's) */
		limit = settings.attach_limit;
		if (limit > 0.0f && unit->object.parent_index != NONE && unit->parent_seat_index != NONE &&
			(forward > limit || sideways > limit || vertical > limit))
		{
			unit->state_flags |= 1UL << _unit_halo2_ride_unseats_rider_bit;
		}
		unit->previous_ride_position = matrix.position;
		unit->previous_ride_velocity = velocity;
	}
	else
	{
		unit->local_ride_acceleration.i = 0.0f;
		unit->local_ride_acceleration.j = 0.0f;
		unit->local_ride_acceleration.k = 0.0f;
	}
	if ((unit->state_flags >> _unit_halo2_smooth_acceleration_bit) & 1)
	{
		previous_weight = UNIT_HALO2_RIDE_SMOOTHED_PREVIOUS_WEIGHT;
		sample_weight = UNIT_HALO2_RIDE_SMOOTHED_SAMPLE_WEIGHT;
		unit->state_flags &= ~(1UL << _unit_halo2_smooth_acceleration_bit);
	}
	unit->smoothed_ride_acceleration.i = unit->smoothed_ride_acceleration.i * previous_weight +
		unit->local_ride_acceleration.i * sample_weight;
	unit->smoothed_ride_acceleration.j = sample_weight * unit->local_ride_acceleration.j +
		previous_weight * unit->smoothed_ride_acceleration.j;
	unit->smoothed_ride_acceleration.k = unit->smoothed_ride_acceleration.k * previous_weight +
		unit->local_ride_acceleration.k * sample_weight;
}

HALO2_CHECK_SIZE(struct unit_powered_seat_halo2, 0x8);

/* K unit_update_seats (unit_object_type.cpp @retail 0xc5eb0), the ride's
part: the acceleration for a unit that updates its controls, then a ride
rough enough to unseat the rider asks for its immediate exit (K
unit_request_by_type(_unit_request_vehicle_exit_immediate); a distributed
client leaves that to the host: the simulation here is the host's), and
the powered seats: each of the definition's seat powers rises to 1 over its
transition time while its seat is powered and falls to 0 otherwise or once
the body is gone, and a power still moving keeps the unit awake (K returns
TRUE). (K unit_follow_network_seat is a distributed client's: ours has none
yet) */
static boolean unit_halo2_update_seats(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_definition_halo2 const *definition = unit_halo2_definition(unit);
	boolean result = FALSE;

	if (definition && !((definition->unit.flags >> _unit_definition_halo2_skip_control_update_bit) & 1))
	{
		struct main_halo2_game_time const *time = main_halo2_game_time();
		real const ticks_per_second = time ? (real)time->ticks_per_second : 30.0f;
		long i;

		unit_halo2_update_ride_acceleration(unit_index);
		unit = unit_halo2_get(unit_index);
		if (((unit->state_flags >> _unit_halo2_ride_unseats_rider_bit) & 1) && unit->object.parent_index != NONE &&
			unit->parent_seat_index != NONE)
		{
			unit->state_flags &= ~(1UL << _unit_halo2_ride_unseats_rider_bit);
			unit_halo2_request_vehicle_exit_immediate(unit_index);
			unit = unit_halo2_get(unit_index);
		}
		for (i = 0; i < definition->unit.powered_seats.count && i < UNIT_HALO2_POWERED_SEAT_COUNT; i++)
		{
			struct unit_powered_seat_halo2 const *power =
				TAG_BLOCK_HALO2_GET(&definition->unit.powered_seats, i, struct unit_powered_seat_halo2);
			boolean active = FALSE;

			/* the gunner's seat needs someone other than the driver */
			if (i == _unit_halo2_driver_power)
				active = unit->driver_index != NONE || ((unit->state_flags >> _unit_halo2_controlled_bit) & 1);
			else if (i == _unit_halo2_gunner_power)
				active = unit->gunner_index != NONE && unit->gunner_index != unit->driver_index;
			/* a destroyed vehicle loses power even with riders aboard */
			if (!((unit->object.vitality_flags >> _object_halo2_body_depleted_bit) & 1) && active)
			{
				if (unit->seat_power[i] != 1.0f)
				{
					if (power->transition_seconds > 0.0f)
						unit->seat_power[i] += 1.0f / (ticks_per_second * power->transition_seconds);
					else
						unit->seat_power[i] = 1.0f;
					if (unit->seat_power[i] > 1.0f)
						unit->seat_power[i] = 1.0f;
					result = TRUE;
				}
			}
			else if (unit->seat_power[i] != 0.0f)
			{
				if (power->transition_seconds > 0.0f)
					unit->seat_power[i] -= 1.0f / (ticks_per_second * power->transition_seconds);
				else
					unit->seat_power[i] = 0.0f;
				if (0.0f > unit->seat_power[i])
					unit->seat_power[i] = 0.0f;
				result = TRUE;
			}
		}
	}
	return result;
}

/* K unit_reset_ride_acceleration (unit_object_type.cpp @retail 0xd1000) */
void unit_halo2_reset_ride_acceleration(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_seat_acceleration_halo2 settings;
	real_matrix4x3 matrix;

	if (unit_halo2_get_acceleration_frame(unit_index, &matrix, &settings))
		unit->previous_ride_position = matrix.position;
	unit->previous_ride_velocity.i = 0.0f;
	unit->previous_ride_velocity.j = 0.0f;
	unit->previous_ride_velocity.k = 0.0f;
}

/* K unit_action_draw_weapon (unit_actions.cpp @retail 0xe8720) for the main
hand, not silent, as an immediate switch does it, readied in mode_name */
void unit_halo2_draw_weapon(
	long unit_index,
	long mode_name)
{
	unit_halo2_switch_hand_weapon(unit_index, _unit_halo2_hand_primary, FALSE, mode_name);
}

/* K object_move_to_clear_spot (unit_object_type.cpp @retail 0xc5460): an
unattached object with a main body searches near position (NULL: where it
is) at up to K k_unit_clearance_attempts radii, doubling the radius after
each miss (K physlib_component_find_clear_position, physlib_halo2.c), in
the bipeds' layer for a biped and the vehicles' for the rest; the candidate
point is tested with the object's center of mass offset. A player whose
ignore_index is a root object also needs a clear line from that root's
center of mass. Found: the object moved there and woken. (K makes a
temporary component for an object outside every cluster that has none;
every object that comes here has one. With physics off K moves straight
to position: the seam is always on) */
boolean object_halo2_move_to_clear_spot(
	long object_index,
	long ignore_index,
	real_point3d const *position,
	real_point3d *result,
	real minimum_radius,
	real radius,
	boolean allow_downward)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct unit_halo2 const *unit = unit_halo2_get(object_index);
	real_point3d world_position, center, target, root_center, *root_point = NULL;
	real_vector3d offset;
	long root_index = NONE;
	long leaf_index;
	short cluster_index;
	short attempt;
	boolean found = FALSE;

	if (!header || unit->object.parent_index != NONE || physlib_halo2_object_main_body(object_index) < 0)
		return FALSE;
	object_halo2_world_position(object_index, &world_position);
	physlib_halo2_object_center_of_mass(object_index, &center);
	offset.i = center.x - world_position.x;
	offset.j = center.y - world_position.y;
	offset.k = center.z - world_position.z;
	target = position ? *position : world_position;
	/* (K reads controlling_player through the unit's layout for any kind) */
	if (unit->controlling_player != NONE && ignore_index != NONE && object_halo2_get(ignore_index)->parent_index == NONE)
	{
		root_index = ignore_index;
		physlib_halo2_object_center_of_mass(ignore_index, &root_center);
		root_point = &root_center;
	}
	for (attempt = 0; attempt < UNIT_HALO2_CLEARANCE_ATTEMPTS; attempt++)
	{
		if (physlib_halo2_find_clear_position(object_index,
			header->type != _object_halo2_biped ? HALO2_LAYER_VEHICLE : HALO2_LAYER_BIPED, &target, &offset,
			minimum_radius, radius, allow_downward, root_point, root_index, &world_position, &leaf_index, &cluster_index))
		{
			if (result)
				*result = world_position;
			found = TRUE;
			break;
		}
		radius *= 2.0f;
	}
	if (found)
	{
		object_halo2_set_position_and_axes(object_index, &world_position, NULL, NULL);
		object_halo2_set_physics_at_rest(object_index, FALSE);
	}
	return found;
}

/* K unit_on_update (unit_object_type.cpp @retail 0xc6b30), the parts that
exist: the controls, the weapons' controls, the aim and look, the seats'
ride. (Damage timers, dialogue, team, camouflage and the light come with
them) */
boolean unit_halo2_update(
	long unit_index)
{
	boolean keep_awake = unit_halo2_update_control_input(unit_index);

	keep_awake |= unit_halo2_update_weapon_control(unit_index);
	keep_awake |= unit_halo2_update_aim_and_look(unit_index);
	keep_awake |= unit_halo2_update_seats(unit_index);
	return keep_awake;
}

long unit_halo2_current_weapon(
	long unit_index)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);

	if (!unit || unit->primary_weapon_slot == NONE)
		return NONE;
	return unit->weapon_object_indices[unit->primary_weapon_slot];
}

static struct weapon_definition_halo2 const *unit_halo2_weapon_definition(
	long weapon_index)
{
	struct object_halo2 const *weapon = object_halo2_get(weapon_index);

	return weapon ? tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->definition_index) : NULL;
}

static long unit_halo2_hand_weapon(
	struct unit_halo2 const *unit,
	long hand)
{
	signed char slot = hand == _unit_halo2_hand_primary ? unit->primary_weapon_slot : unit->secondary_weapon_slot;

	return slot != NONE ? unit->weapon_object_indices[slot] : NONE;
}

/* K e_unit_request_type's weapon animation requests */
enum
{
	_unit_halo2_request_fire_0 = 2,
	_unit_halo2_request_fire_1,
	_unit_halo2_request_chamber_0,
	_unit_halo2_request_chamber_1,
	_unit_halo2_request_charge_0,
	_unit_halo2_request_charge_1,
	_unit_halo2_request_offhand_fire_0 = 12,
	_unit_halo2_request_offhand_fire_1,
	_unit_halo2_request_offhand_chamber_0,
	_unit_halo2_request_offhand_chamber_1,
	_unit_halo2_request_offhand_charge_0,
	_unit_halo2_request_offhand_charge_1
};

/* K k_animation_quarter_blend_seconds (unit_animation_control.h) */
#define UNIT_HALO2_QUARTER_BLEND_SECONDS 0.06675f

/* K unit_request_by_type (unit_request_by_type.cpp) through
unit_request_dispatch (unit_request_dispatch.cpp @retail 0xe6900) to
g_unit_request_weapon_animation's handler, unit_action_play_weapon_animation
(unit_actions.cpp @retail 0xe7440): the unit's overlay for a weapon that
fires, chambers or charges, each hand on its own channel; firing skips the
overlay blend. (K's dispatch records the request for the unit's player,
player_request_record_unit_action: with the player's requests) */
static boolean unit_halo2_request_weapon_animation(
	long unit_index,
	long type)
{
	real blend = UNIT_HALO2_QUARTER_BLEND_SECONDS;
	long channel = _unit_animation_halo2_action_default, name;

	switch (type)
	{
	case _unit_halo2_request_fire_0:
	case _unit_halo2_request_fire_1:
	case _unit_halo2_request_offhand_fire_0:
	case _unit_halo2_request_offhand_fire_1:
		blend = 0.0f;
		break;
	}
	switch (type)
	{
	case _unit_halo2_request_offhand_fire_0:
	case _unit_halo2_request_offhand_fire_1:
	case _unit_halo2_request_offhand_chamber_0:
	case _unit_halo2_request_offhand_chamber_1:
	case _unit_halo2_request_offhand_charge_0:
	case _unit_halo2_request_offhand_charge_1:
		channel = _unit_animation_halo2_action_secondary;
		break;
	}
	switch (type)
	{
	case _unit_halo2_request_fire_0: name = string_id_halo2_resolve(_halo2_animation_fire_0); break;
	case _unit_halo2_request_fire_1: name = string_id_halo2_resolve(_halo2_animation_fire_1); break;
	case _unit_halo2_request_chamber_0: name = string_id_halo2_resolve(_halo2_animation_chamber_0); break;
	case _unit_halo2_request_chamber_1: name = string_id_halo2_resolve(_halo2_animation_chamber_1); break;
	case _unit_halo2_request_charge_0: name = string_id_halo2_resolve(_halo2_animation_charge_0); break;
	case _unit_halo2_request_charge_1: name = string_id_halo2_resolve(_halo2_animation_charge_1); break;
	case _unit_halo2_request_offhand_fire_0: name = string_id_halo2_resolve(_halo2_animation_offhand_fire_0); break;
	case _unit_halo2_request_offhand_fire_1: name = string_id_halo2_resolve(_halo2_animation_offhand_fire_1); break;
	case _unit_halo2_request_offhand_chamber_0: name = string_id_halo2_resolve(_halo2_animation_offhand_chamber_0); break;
	case _unit_halo2_request_offhand_chamber_1: name = string_id_halo2_resolve(_halo2_animation_offhand_chamber_1); break;
	case _unit_halo2_request_offhand_charge_0: name = string_id_halo2_resolve(_halo2_animation_offhand_charge_0); break;
	case _unit_halo2_request_offhand_charge_1: name = string_id_halo2_resolve(_halo2_animation_offhand_charge_1); break;
	default: return FALSE;
	}
	object_halo2_wake(unit_index);
	return unit_animation_halo2_play_name(unit_index, name, blend, NULL, channel);
}

struct unit_actions_halo2 *unit_halo2_actions_get(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	if (!unit || unit->actions_offset == NONE || unit->actions_size < (short)sizeof(struct unit_actions_halo2))
		return NULL;
	return (struct unit_actions_halo2 *)((unsigned char *)unit + unit->actions_offset);
}

void unit_halo2_on_weapon_state_changed(
	long unit_index,
	long weapon_index,
	long weapon_state)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long request_type;
	boolean offhand;

	if (!unit || weapon_state == _weapon_halo2_state_idle)
		return;
	if (weapon_index == unit_halo2_hand_weapon(unit, _unit_halo2_hand_primary))
		offhand = FALSE;
	else if (weapon_index == unit_halo2_hand_weapon(unit, _unit_halo2_hand_offhand))
		offhand = TRUE;
	else
		return;
	switch (weapon_state)
	{
	case _weapon_halo2_state_chamber_0: request_type = _unit_halo2_request_chamber_0; break;
	case _weapon_halo2_state_chamber_1: request_type = _unit_halo2_request_chamber_1; break;
	case _weapon_halo2_state_fire_0: request_type = _unit_halo2_request_fire_0; break;
	case _weapon_halo2_state_fire_1: request_type = _unit_halo2_request_fire_1; break;
	case _weapon_halo2_state_charged_0: request_type = _unit_halo2_request_charge_0; break;
	case _weapon_halo2_state_charged_1: request_type = _unit_halo2_request_charge_1; break;
	default: return;
	}
	if (offhand)
		request_type += _unit_halo2_request_offhand_fire_0 - _unit_halo2_request_fire_0;
	/* the gunner gets the same request even if the unit's fails */
	unit_halo2_request_weapon_animation(unit_index, request_type);
	if (unit->gunner_index != NONE)
		unit_halo2_request_weapon_animation(unit->gunner_index, request_type);
}

static long unit_halo2_desired_hand_weapon(
	struct unit_halo2 const *unit,
	long hand)
{
	signed char slot = hand == _unit_halo2_hand_primary ? unit->desired_primary_slot : unit->desired_secondary_slot;

	return slot != NONE ? unit->weapon_object_indices[slot] : NONE;
}

/* K player_restrict_weapon_pickup_options (player_interaction.cpp @retail
0x1509e0): a player carries two weapons that count; an unstowable weapon
in a hand, or a parent, blocks the hand */
static void unit_halo2_restrict_player_pickup_options(
	long unit_index,
	long weapon_index,
	boolean *options)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long held[UNIT_HALO2_HAND_COUNT], pending[UNIT_HALO2_HAND_COUNT];
	long hand, slot, counted = 0;

	for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
	{
		struct weapon_definition_halo2 const *definition;

		held[hand] = unit_halo2_hand_weapon(unit, hand);
		pending[hand] = unit_halo2_desired_hand_weapon(unit, hand);
		definition = held[hand] != NONE ? unit_halo2_weapon_definition(held[hand]) : NULL;
		if (definition && ((definition->flags >> _weapon_definition_halo2_cannot_be_stowed_bit) & 1))
		{
			options[hand] = FALSE;
			options[hand + _unit_halo2_pickup_replace_primary] = FALSE;
		}
	}
	if (unit->object.parent_index != NONE)
	{
		for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
		{
			options[hand] = FALSE;
			options[hand + _unit_halo2_pickup_replace_primary] = FALSE;
		}
	}
	for (slot = 0; slot < UNIT_HALO2_WEAPON_SLOT_COUNT; slot++)
	{
		long inventory_weapon = unit->weapon_object_indices[slot];
		struct weapon_definition_halo2 const *definition = inventory_weapon != NONE ? unit_halo2_weapon_definition(inventory_weapon) : NULL;

		if (definition && !((definition->flags >> _weapon_definition_halo2_exempt_from_weapon_limit_bit) & 1) &&
			(!weapon_halo2_can_dual_wield(weapon_index) || inventory_weapon != held[_unit_halo2_hand_offhand] ||
			 inventory_weapon != pending[_unit_halo2_hand_offhand]))
		{
			counted++;
		}
	}
	if (counted >= UNIT_HALO2_PLAYER_WEAPON_LIMIT)
	{
		struct weapon_definition_halo2 const *pickup = unit_halo2_weapon_definition(weapon_index);
		boolean pickup_exempt = pickup && ((pickup->flags >> _weapon_definition_halo2_exempt_from_weapon_limit_bit) & 1);

		for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
		{
			struct weapon_definition_halo2 const *definition = held[hand] != NONE ? unit_halo2_weapon_definition(held[hand]) : NULL;
			boolean held_exempt = definition && ((definition->flags >> _weapon_definition_halo2_exempt_from_weapon_limit_bit) & 1);

			if (hand == _unit_halo2_hand_offhand)
			{
				if (held[hand] != NONE && !held_exempt)
					options[hand] = FALSE;
			}
			else if (!pickup_exempt)
			{
				options[hand] = FALSE;
				if (held[hand] != NONE && held_exempt)
					options[hand + _unit_halo2_pickup_replace_primary] = FALSE;
			}
		}
	}
}

/* K unit_get_weapon_pickup_options (@retail 0xcd7b0), the parts that
exist. (K unit_can_ready_weapon asks the animations, which every weapon
passes until they come; the charging triggers, battery and objectives come
with their systems) */
boolean unit_halo2_get_weapon_pickup_options(
	long unit_index,
	long weapon_index,
	boolean *options)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ? unit_halo2_weapon_definition(weapon_index) : NULL;
	boolean weapon_empty = FALSE, has_empty = FALSE, has_nonempty = FALSE, has_matching_rounds = FALSE;
	boolean dual_wieldable, offhand_only, can_pair[UNIT_HALO2_HAND_COUNT];
	long first_matching_slot = NONE, matching_rounds = 0, held[UNIT_HALO2_HAND_COUNT];
	long i, hand, magazine_count;

	if (!unit || !definition)
		return FALSE;
	magazine_count = definition->magazines.count < WEAPON_HALO2_MAGAZINE_SLOTS ? definition->magazines.count : WEAPON_HALO2_MAGAZINE_SLOTS;
	for (i = 0; i < magazine_count; i++)
	{
		struct weapon_magazine_definition_halo2 const *magazine = TAG_BLOCK_HALO2_GET(&definition->magazines, i,
			struct weapon_magazine_definition_halo2);

		if (magazine->pickup_check > 0)
		{
			if (weapon->magazines[i].rounds_loaded == 0 && weapon->magazines[i].rounds_unloaded == 0)
				has_empty = TRUE;
			else
				has_nonempty = TRUE;
		}
	}
	weapon_empty = has_empty && !has_nonempty;
	dual_wieldable = ((definition->flags >> _weapon_definition_halo2_can_dual_wield_bit) & 1) ||
		((definition->flags >> _weapon_definition_halo2_is_offhand_only_bit) & 1);
	offhand_only = (definition->flags >> _weapon_definition_halo2_is_offhand_only_bit) & 1;
	for (i = 0; i < UNIT_HALO2_WEAPON_SLOT_COUNT; i++)
	{
		long carried = unit->weapon_object_indices[i];
		long carried_definition = carried != NONE ? object_halo2_get(carried)->definition_index : NONE;

		if (carried != NONE && (carried_definition == weapon->item.object.definition_index ||
			carried_definition == definition->depleted_definition_index))
		{
			long m;

			if (first_matching_slot == NONE)
				first_matching_slot = i;
			for (m = 0; m < magazine_count; m++)
			{
				short loaded, unloaded;

				weapon_halo2_rounds(carried, (short)m, &loaded, &unloaded);
				if (unloaded > 0)
				{
					has_matching_rounds = TRUE;
					matching_rounds += unloaded;
				}
			}
		}
	}
	memset(options, 0, UNIT_HALO2_PICKUP_OPTION_COUNT * sizeof(*options));
	for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
	{
		options[hand] = TRUE;
		options[hand + UNIT_HALO2_HAND_COUNT] = TRUE;
		held[hand] = unit_halo2_hand_weapon(unit, hand);
		if (held[hand] != NONE)
		{
			struct weapon_definition_halo2 const *held_definition = unit_halo2_weapon_definition(held[hand]);

			if (held_definition && ((held_definition->flags >> _weapon_definition_halo2_cannot_be_stowed_bit) & 1))
				options[hand] = FALSE;
		}
		else
		{
			options[hand + UNIT_HALO2_HAND_COUNT] = FALSE;
		}
	}
	can_pair[0] = can_pair[1] = FALSE;
	if (dual_wieldable)
	{
		if (held[_unit_halo2_hand_primary] == NONE || !weapon_halo2_can_dual_wield(held[_unit_halo2_hand_primary]))
		{
			options[_unit_halo2_pickup_add_offhand] = FALSE;
			options[_unit_halo2_pickup_replace_offhand] = FALSE;
		}
		if (offhand_only)
		{
			options[_unit_halo2_pickup_add_primary] = FALSE;
			options[_unit_halo2_pickup_replace_primary] = FALSE;
		}
		can_pair[_unit_halo2_hand_primary] = held[_unit_halo2_hand_offhand] != NONE;
		can_pair[_unit_halo2_hand_offhand] = held[_unit_halo2_hand_primary] != NONE;
	}
	else
	{
		options[_unit_halo2_pickup_add_offhand] = FALSE;
		options[_unit_halo2_pickup_replace_offhand] = FALSE;
	}
	if (first_matching_slot != NONE)
	{
		/* a duplicate needs a partner in the other hand (a better battery
		can justify a swap, which comes with the battery) */
		for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
		{
			if (!can_pair[hand])
				options[hand] = FALSE;
			if (options[hand + UNIT_HALO2_HAND_COUNT])
			{
				long held_definition = object_halo2_get(held[hand])->definition_index;

				if (held_definition == weapon->item.object.definition_index ||
					definition->depleted_definition_index == held_definition || !can_pair[hand])
				{
					options[hand + UNIT_HALO2_HAND_COUNT] = FALSE;
					options[hand] = FALSE;
				}
			}
		}
	}
	if (weapon_empty)
	{
		for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
		{
			if (!has_matching_rounds)
			{
				can_pair[hand] = FALSE;
			}
			else if (can_pair[hand] && held[hand] != NONE &&
				object_halo2_get(held[hand])->definition_index == weapon->item.object.definition_index)
			{
				short loaded, unloaded;

				weapon_halo2_rounds(held[hand], 0, &loaded, &unloaded);
				if (unloaded == matching_rounds)
					can_pair[hand] = FALSE;
			}
			if (!can_pair[hand])
			{
				options[hand] = FALSE;
				options[hand + UNIT_HALO2_HAND_COUNT] = FALSE;
			}
		}
	}
	if (unit->actor_index != NONE && weapon_empty)
	{
		for (i = 0; i < UNIT_HALO2_PICKUP_OPTION_COUNT; i++)
			options[i] = FALSE;
	}
	if (unit->controlling_player != NONE)
		unit_halo2_restrict_player_pickup_options(unit_index, weapon_index, options);
	for (hand = 0; hand < UNIT_HALO2_HAND_COUNT; hand++)
	{
		if (options[hand] || options[hand + UNIT_HALO2_HAND_COUNT])
			return TRUE;
	}
	return FALSE;
}

/* K unit_find_next_weapon_slot (@retail 0xcdeb0): from the slot after
slot, the first usable weapon not in the offhand; an unstowable one wins;
direction 0 keeps the most recently ready */
short unit_halo2_find_next_weapon_slot(
	long unit_index,
	short slot,
	short direction)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	short result = NONE, i;
	boolean best_unstowable = FALSE;
	long best_ready_time = 0;

	slot = slot != NONE ? (short)((slot + direction + UNIT_HALO2_WEAPON_SLOT_COUNT) % UNIT_HALO2_WEAPON_SLOT_COUNT) : 0;
	i = slot;
	do
	{
		if (unit->weapon_object_indices[i] != NONE && i != unit->secondary_weapon_slot)
		{
			struct weapon_definition_halo2 const *definition = unit_halo2_weapon_definition(unit->weapon_object_indices[i]);
			long time = unit->last_weapon_ready_time[i];
			boolean unstowable = definition && ((definition->flags >> _weapon_definition_halo2_cannot_be_stowed_bit) & 1);
			boolean better;

			if (result == NONE)
				better = TRUE;
			else if (best_unstowable)
				better = FALSE;
			else if (unstowable)
				better = TRUE;
			else if (direction == 0)
				better = time > best_ready_time;
			else
				better = FALSE;
			if (better)
			{
				result = i;
				best_ready_time = time;
				best_unstowable = unstowable;
			}
		}
		i = (short)(direction < 0 ? (i + UNIT_HALO2_WEAPON_SLOT_COUNT - 1) % UNIT_HALO2_WEAPON_SLOT_COUNT :
			(i + 1) % UNIT_HALO2_WEAPON_SLOT_COUNT);
	} while (i != slot);
	return result;
}

/* K k_minimum_toss_speed, k_maximum_toss_speed, k_toss_speed_limit,
k_unit_toss_cone (unit_object_type.cpp) */
#define UNIT_HALO2_MINIMUM_TOSS_SPEED 0.8f
#define UNIT_HALO2_MAXIMUM_TOSS_SPEED 1.2f
#define UNIT_HALO2_TOSS_SPEED_LIMIT 4.0f
#define UNIT_HALO2_TOSS_CONE 0.3926991f

/* K's drop modes (unit_object_type.h); K game_loop.h
_simulation_distributed_client */
enum
{
	UNIT_HALO2_SIMULATION_DISTRIBUTED_CLIENT = 4,
	_unit_halo2_drop_default = 0,
	_unit_halo2_drop_delete,
	_unit_halo2_drop_offhand,
	_unit_halo2_drop_dual_primary,
};

/* K object_root_read_velocities (object_queries.cpp @retail 0xba1d0): the
outermost parent's velocity, zero at rest. (The root's own velocity, which
the physics copies from its main body each tick) */
static void unit_halo2_root_velocity(
	long object_index,
	real_vector3d *velocity)
{
	struct object_halo2 const *root = object_halo2_get(object_index);

	while (root && root->parent_index != NONE)
		root = object_halo2_get(root->parent_index);
	if (!root || ((root->rigid_body_flags >> _object_halo2_physics_at_rest_bit) & 1))
	{
		velocity->i = velocity->j = velocity->k = 0.0f;
		return;
	}
	*velocity = root->linear_velocity;
}

/* K object_move_out_of_wall (object_attachment.cpp @retail 0xbc1d0): a
clear line from the point to an object in a cluster leaves it; otherwise
it goes to where the line meets the level, if that point is in a cluster */
static boolean unit_halo2_move_out_of_wall(
	long object_index,
	real_point3d const *point,
	long ignore_unit_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct collision_halo2_result collision;
	real_vector3d displacement;
	long leaf_index;
	short cluster_index;

	displacement.i = object->position.x - point->x;
	displacement.j = object->position.y - point->y;
	displacement.k = object->position.z - point->z;
	if (!collision_halo2_trace_line_ignoring(COLLISION_HALO2_LEVEL_GEOMETRY_MASK | COLLISION_HALO2_ADJUST_HIT_POINT_FLAG,
		point, &displacement, object_index, ignore_unit_index, &collision))
	{
		return object->cluster_index != NONE;
	}
	object_halo2_location_for_point(&collision.point, &leaf_index, &cluster_index);
	if (cluster_index == NONE)
		return FALSE;
	if ((object->object_flags >> _object_halo2_in_clusters_bit) & 1)
		object_halo2_remove_from_clusters(object_index);
	object = object_halo2_get(object_index);
	object->position = collision.point;
	object_halo2_add_to_clusters(object_index);
	return TRUE;
}

/* K unit_toss_object (unit_object_type.cpp @retail 0xce6b0): the item on
the toss marker (the unit's "drop", else "right_hand"), let go there, stood
up, and thrown along the aim within 22.5 degrees at 0.8 to 1.2 world units
a second plus the unit's ride, at most 4; it passes through the unit while
it leaves (K item_apply_impulse gives it the push and a spin) and is
moved out of a wall. (Campaign's deletion of an item stuck in a wall comes
with the campaign's rules) */
static void unit_halo2_toss_object(
	long unit_index,
	long marker_name,
	long object_index,
	real scale)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct item_halo2 *item;
	unsigned int *seed = main_halo2_deterministic_seed();
	real_vector3d velocity, root_velocity;
	real_point3d center;
	real speed, length_squared;

	if (marker_name == NONE || marker_name == 0)
	{
		struct object_marker_halo2 marker;
		long const drop = string_id_halo2_resolve(_halo2_marker_toss_default);

		marker_name = object_halo2_find_markers(unit_index, drop, &marker, 1) ? drop :
			string_id_halo2_resolve(_halo2_marker_toss_fallback);
	}
	object_halo2_attach_by_markers(unit_index, marker_name, object_index, 0);
	object_halo2_detach(object_index);
	item_halo2_stand_upright(object_index);
	speed = UNIT_HALO2_MINIMUM_TOSS_SPEED + (UNIT_HALO2_MAXIMUM_TOSS_SPEED - UNIT_HALO2_MINIMUM_TOSS_SPEED) *
		((real)main_halo2_random(seed) * (1.0f / 65535.0f));
	item = item_halo2_get(object_index);
	memset(&item->object.linear_velocity, 0, sizeof(item->object.linear_velocity));
	memset(&item->object.angular_velocity, 0, sizeof(item->object.angular_velocity));
	unit = unit_halo2_get(unit_index);
	velocity = unit->aim_direction;
	projectile_halo2_random_vector_in_cone(seed, &velocity, 0.0f, scale * UNIT_HALO2_TOSS_CONE);
	speed *= scale;
	velocity.i *= speed;
	velocity.j *= speed;
	velocity.k *= speed;
	unit_halo2_root_velocity(unit_index, &root_velocity);
	velocity.i = root_velocity.i + velocity.i;
	velocity.j = root_velocity.j + velocity.j;
	velocity.k = root_velocity.k + velocity.k;
	/* (K's uncapped toss bit in the unit's rigid body flags isn't set by
	anything here) */
	length_squared = velocity.j * velocity.j;
	length_squared += velocity.k * velocity.k;
	length_squared += velocity.i * velocity.i;
	if (length_squared > UNIT_HALO2_TOSS_SPEED_LIMIT * UNIT_HALO2_TOSS_SPEED_LIMIT)
	{
		real factor = UNIT_HALO2_TOSS_SPEED_LIMIT / (real)sqrt(length_squared);

		velocity.i *= factor;
		velocity.j *= factor;
		velocity.k *= factor;
	}
	item = item_halo2_get(object_index);
	item->item.ignore_object_index = unit_index;
	item_halo2_apply_impulse(&velocity, object_index, FALSE);
	physlib_halo2_object_center_of_mass(unit_index, &center);
	unit_halo2_move_out_of_wall(object_index, &center, unit_index);
}

/* K unit_discard_object (unit_object_type.cpp @retail 0xce470): out of the
inventory and no one's, then deleted (an item without a model, or the
delete mode) or tossed from the hand's marker. (The unit's delete-drops
state bit is set by nothing here) */
static void unit_halo2_discard_object(
	long unit_index,
	long object_index,
	long mode)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = object ?
		tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	long marker_name = 0;

	if (!definition || definition->model.index == NONE)
		mode = _unit_halo2_drop_delete;
	item_halo2_take_out_of_inventory(object_index);
	item_halo2_set_owner_unit(object_index, NONE);
	if (mode == _unit_halo2_drop_delete)
	{
		object_halo2_request_deletion(object_index);
		return;
	}
	if (mode == _unit_halo2_drop_dual_primary)
		marker_name = string_id_halo2_resolve(_halo2_marker_toss_dual_primary);
	else if (mode == _unit_halo2_drop_offhand)
		marker_name = string_id_halo2_resolve(_halo2_marker_toss_offhand);
	unit_halo2_toss_object(unit_index, marker_name, object_index, 1.0f);
}

/* K unit_remove_weapon_from_slot (unit_object_type.cpp @retail 0xce920):
deleted instead on a distributed client, with a spent battery, or in
multiplayer when it has no rounds and can't be dual wielded; the slot
emptied (K unit_set_slot_weapon), and a hand that wanted it wants the next
weapon (select_next) or none */
static void unit_halo2_remove_weapon_from_slot(
	long unit_index,
	short slot,
	long mode,
	boolean select_next)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct main_halo2_current_game const *game = main_halo2_current_game();
	struct weapon_halo2 const *weapon;
	long weapon_index = unit->weapon_object_indices[slot];

	if (weapon_index == NONE)
		return;
	weapon = weapon_halo2_get(weapon_index);
	if ((game && game->options.simulation_mode == UNIT_HALO2_SIMULATION_DISTRIBUTED_CLIENT) ||
		(weapon && weapon->battery_used_fraction >= 1.0f) ||
		(game && game->options.game_mode == _main_halo2_game_mode_multiplayer && !weapon_halo2_has_ammunition(weapon_index) &&
			!weapon_halo2_can_dual_wield(weapon_index)))
	{
		mode = _unit_halo2_drop_delete;
	}
	unit->weapon_object_indices[slot] = NONE;
	unit_halo2_discard_object(unit_index, weapon_index, mode);
	unit = unit_halo2_get(unit_index);
	unit_halo2_weapon_set_advance(unit);
	if (unit->desired_primary_slot == slot)
		unit->desired_primary_slot = select_next ? (signed char)unit_halo2_find_next_weapon_slot(unit_index, NONE, 0) : NONE;
	if (unit->desired_secondary_slot == slot)
		unit->desired_secondary_slot = select_next ? (signed char)unit_halo2_find_next_weapon_slot(unit_index, NONE, 0) : NONE;
}

/* K unit_action_drop_weapon (unit_actions.cpp @retail 0xe8de0): a hand's
weapon dropped. A matching weapon in the other hand would keep the better
battery (K weapon_merge_ammunition: with the ammunition's sharing); the
weapon stowed, then taken from its slot and tossed from the hand's marker
(an offhand from "drop_left", a dual primary from "drop_right"); only a
primary drop that doesn't leave the hand empty picks the next weapon.
(The interrupted actions, the draw of the next weapon, which the weapon
control does on the unit's next tick, and the HUD's pickup count come with
the unit's actions and the HUD) */
boolean unit_halo2_action_drop_weapon(
	long unit_index,
	long hand,
	boolean leave_hand_empty)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	boolean primary = hand == _unit_halo2_hand_primary;
	signed char slot;
	long mode;
	boolean select_next;

	if (!unit)
		return FALSE;
	slot = primary ? unit->primary_weapon_slot : unit->secondary_weapon_slot;
	if (slot == NONE || unit->weapon_object_indices[slot] == NONE)
		return FALSE;
	if (!primary)
	{
		mode = _unit_halo2_drop_offhand;
		select_next = FALSE;
	}
	else
	{
		mode = unit_halo2_hand_weapon(unit, _unit_halo2_hand_offhand) != NONE ? _unit_halo2_drop_dual_primary :
			_unit_halo2_drop_default;
		select_next = !leave_hand_empty;
	}
	unit_halo2_stow_weapon(unit_index, primary);
	unit_halo2_remove_weapon_from_slot(unit_index, slot, mode, select_next);
	return TRUE;
}

/* the drop request (K _unit_request_drop_weapon and
_unit_request_offhand_drop_weapon, made at once until the unit's actions) */
boolean unit_halo2_drop_hand_weapon(
	long unit_index,
	long hand)
{
	return unit_halo2_action_drop_weapon(unit_index, hand, FALSE);
}

/* K unit_drop_weapon (unit_object_type.cpp @retail 0xce520): a weapon in
one of the unit's slots dropped: a hand's through the drop request (K's
perform, unit_action_drop_weapon, with leave_hand_empty !select_next; the
request history a player's hints keep comes with the hints), a stowed one
out of its slot (K unit_remove_weapon_from_slot, the default drop) */
void unit_halo2_drop_weapon(
	long unit_index,
	long weapon_index,
	boolean select_next)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	short slot;

	if (!unit || weapon_index == NONE)
		return;
	for (slot = 0; slot < UNIT_HALO2_WEAPON_SLOT_COUNT && unit->weapon_object_indices[slot] != weapon_index; slot++)
		;
	if (slot == UNIT_HALO2_WEAPON_SLOT_COUNT)
		return; /* (ours: K's caller always gives one of the unit's weapons) */
	if (slot == unit->primary_weapon_slot)
	{
		object_halo2_wake(unit_index);
		unit_halo2_action_drop_weapon(unit_index, _unit_halo2_hand_primary, !select_next);
	}
	else if (slot == unit->secondary_weapon_slot)
		unit_halo2_action_drop_weapon(unit_index, _unit_halo2_hand_offhand, !select_next);
	else
		unit_halo2_remove_weapon_from_slot(unit_index, slot, _unit_halo2_drop_default, select_next);
}

/* K unit_give_weapon (unit_object_type.cpp @retail 0xcd0c0). The unit's
requests it makes (the drops that free a hand, the weapon switch) are done
at once until the unit's actions come; an offhand that can't pair with
the new weapon is put away. (The pickup event for the network comes with
the simulation) */
boolean unit_halo2_give_weapon(
	long unit_index,
	long weapon_index,
	short mode)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct item_halo2 const *weapon = item_halo2_get(weapon_index);
	boolean options[UNIT_HALO2_PICKUP_OPTION_COUNT];
	long hand;
	short slot;

	if (!unit || !weapon_halo2_get(weapon_index))
		return FALSE;
	if ((weapon->object.object_flags >> _object_halo2_removed_from_world_bit) & 1)
		return FALSE;
	if ((weapon->item.flags >> _item_halo2_carried_bit) & 1)
		return FALSE;
	if (mode == _unit_halo2_give_weapon_strip_inventory)
	{
		unit_halo2_strip_weapons(unit_index);
	}
	else if (mode == _unit_halo2_give_weapon_primary || mode == _unit_halo2_give_weapon_replace_primary)
	{
		long offhand = unit_halo2_hand_weapon(unit, _unit_halo2_hand_offhand);

		if (offhand != NONE && (!weapon_halo2_can_dual_wield(weapon_index) || !weapon_halo2_can_dual_wield(offhand)))
		{
			unit->desired_secondary_slot = NONE;
			unit_halo2_switch_hand_weapon(unit_index, _unit_halo2_hand_offhand, TRUE, NONE);
		}
		if (mode == _unit_halo2_give_weapon_replace_primary)
			unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_primary);
	}
	else if (mode == _unit_halo2_give_weapon_offhand || mode == _unit_halo2_give_weapon_replace_offhand ||
		mode == _unit_halo2_give_weapon_offhand_immediate)
	{
		long primary = unit_halo2_hand_weapon(unit, _unit_halo2_hand_primary);

		if (primary == NONE || !weapon_halo2_can_dual_wield(primary) || !weapon_halo2_can_dual_wield(weapon_index))
			return FALSE;
		if (mode == _unit_halo2_give_weapon_replace_offhand)
			unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_offhand);
	}
	hand = mode == _unit_halo2_give_weapon_offhand || mode == _unit_halo2_give_weapon_replace_offhand ||
		mode == _unit_halo2_give_weapon_offhand_immediate;
	if (!unit_halo2_get_weapon_pickup_options(unit_index, weapon_index, options) || !options[hand])
		return FALSE;
	unit = unit_halo2_get(unit_index);
	for (slot = 0; slot < UNIT_HALO2_WEAPON_SLOT_COUNT && unit->weapon_object_indices[slot] != NONE; slot++)
		;
	if (slot == UNIT_HALO2_WEAPON_SLOT_COUNT)
		return FALSE;
	if (weapon->object.parent_index != NONE)
		object_halo2_detach(weapon_index);
	unit_halo2_set_slot_weapon(unit_index, slot, weapon_index, FALSE);
	unit = unit_halo2_get(unit_index);
	switch (mode)
	{
	case _unit_halo2_give_weapon_best:
	case _unit_halo2_give_weapon_best_immediate:
		unit->desired_primary_slot = (signed char)unit_halo2_find_next_weapon_slot(unit_index, NONE, 0);
		if (mode == _unit_halo2_give_weapon_best_immediate && unit->desired_primary_slot == slot)
			unit_halo2_switch_hand_weapon(unit_index, _unit_halo2_hand_primary, TRUE, NONE);
		break;
	case _unit_halo2_give_weapon_strip_inventory:
	case _unit_halo2_give_weapon_primary:
	case _unit_halo2_give_weapon_replace_primary:
		unit->desired_primary_slot = (signed char)slot;
		break;
	default:
		unit->desired_secondary_slot = (signed char)slot;
		if (mode == _unit_halo2_give_weapon_offhand_immediate)
			unit_halo2_switch_hand_weapon(unit_index, _unit_halo2_hand_offhand, TRUE, NONE);
		break;
	}
	return TRUE;
}

/* K unit_strip_weapons (unit_object_type.cpp @retail) and
unit_empty_weapon_slots (@retail 0xccf20): both hands emptied at once, the
weapons deleted */
void unit_halo2_strip_weapons(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	short slot;

	if (!unit)
		return;
	unit->desired_primary_slot = NONE;
	if (unit->primary_weapon_slot != NONE)
		unit_halo2_switch_hand_weapon(unit_index, _unit_halo2_hand_primary, TRUE, NONE);
	unit = unit_halo2_get(unit_index);
	unit->desired_secondary_slot = NONE;
	if (unit->secondary_weapon_slot != NONE)
		unit_halo2_switch_hand_weapon(unit_index, _unit_halo2_hand_offhand, TRUE, NONE);
	for (slot = 0; slot < UNIT_HALO2_WEAPON_SLOT_COUNT; slot++)
	{
		if (unit_halo2_get(unit_index)->weapon_object_indices[slot] != NONE)
			unit_halo2_set_slot_weapon(unit_index, slot, NONE, TRUE);
	}
}

/* K unit_has_weapon_definition */
boolean unit_halo2_has_weapon_definition(
	long unit_index,
	long definition_index)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long slot;

	for (slot = 0; unit && slot < UNIT_HALO2_WEAPON_SLOT_COUNT; slot++)
	{
		long weapon_index = unit->weapon_object_indices[slot];

		if (weapon_index != NONE && object_halo2_get(weapon_index)->definition_index == definition_index)
			return TRUE;
	}
	return FALSE;
}

/* K unit_get_eye_position (unit_eye_position.cpp @retail 0xcafc0), the
parts that exist: a living biped without a parent looks from its camera
height (standing to crouching), scaled; others from their position. (The
pitch offset of the camera and the wall traces come with the camera; a
level aim has no offset) */
void unit_halo2_eye_position(
	long unit_index,
	real_point3d *position)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct object_halo2_header const *header = object_halo2_header_get(unit_index);

	object_halo2_world_position(unit_index, position);
	if (unit && header && header->type == _object_halo2_biped && unit->object.parent_index == NONE &&
		!((unit->object.vitality_flags >> _unit_halo2_body_depleted_bit) & 1))
	{
		struct biped_definition_halo2 const *definition = tag_get(BIPED_DEFINITION_HALO2_GROUP_TAG, unit->object.definition_index);

		if (definition)
		{
			real standing = (1.0f - unit->crouch) * definition->biped.standing_camera_height;
			real crouching = definition->biped.crouching_camera_height * unit->crouch;

			position->z += (standing + crouching) * unit->object.scale;
		}
	}
}

/* K unit_get_aim_origin (unit_object_type.cpp @retail 0xc8290): the aim,
the point projected onto the aim line through the eyes, moved by the
offsets forward, left and up along the aim, and the root's velocity.
(Clipping the point back toward the eyes at a wall comes with the
collision's point moves: the point starts at the eyes until the markers
come, so there is nothing between) */
void unit_halo2_aim_origin(
	long unit_index,
	real_point3d *point,
	real_vector3d *aim,
	real_vector3d *velocity,
	real const *offsets,
	boolean project,
	boolean use_aim)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct object_halo2 const *root;
	real_point3d eye;
	long index;

	unit_halo2_eye_position(unit_index, &eye);
	if (use_aim)
		*aim = unit->aim_direction;
	if (project)
	{
		real along = aim->i * (point->x - eye.x) + aim->j * (point->y - eye.y) + aim->k * (point->z - eye.z);

		point->x = eye.x + aim->i * along;
		point->y = eye.y + aim->j * along;
		point->z = eye.z + aim->k * along;
	}
	if (offsets)
	{
		real_vector3d left, up;
		real length;

		/* left = up x aim; near vertical, world left */
		left.i = 0.0f * aim->k - 1.0f * aim->j;
		left.j = 1.0f * aim->i - 0.0f * aim->k;
		left.k = 0.0f * aim->j - 0.0f * aim->i;
		length = (real)sqrt(left.i * left.i + left.j * left.j + left.k * left.k);
		if (length == 0.0f)
		{
			left.i = 0.0f;
			left.j = 1.0f;
			left.k = 0.0f;
		}
		else
		{
			left.i /= length;
			left.j /= length;
			left.k /= length;
		}
		up.i = aim->j * left.k - aim->k * left.j;
		up.j = aim->k * left.i - aim->i * left.k;
		up.k = aim->i * left.j - aim->j * left.i;
		length = (real)sqrt(up.i * up.i + up.j * up.j + up.k * up.k);
		if (length > 0.0f)
		{
			up.i /= length;
			up.j /= length;
			up.k /= length;
		}
		point->x += aim->i * offsets[0] + left.i * offsets[1] + up.i * offsets[2];
		point->y += aim->j * offsets[0] + left.j * offsets[1] + up.j * offsets[2];
		point->z += aim->k * offsets[0] + left.k * offsets[1] + up.k * offsets[2];
	}
	for (index = unit_index, root = NULL; index != NONE; index = object_halo2_get(index)->parent_index)
		root = object_halo2_get(index);
	*velocity = root ? root->linear_velocity : unit->object.linear_velocity;
}

/* ---------- grenades (K unit_actions.cpp, unit_object_type.cpp) */

static struct unit_halo2_grenade_statistics unit_halo2_grenade_statistics;

/* K k_grenade_creation_tick, k_grenade_blend_seconds,
k_interrupted_throw_min_speed and _max_speed (unit_actions.cpp) */
#define UNIT_HALO2_GRENADE_CREATION_TICK 2
#define UNIT_HALO2_GRENADE_BLEND_SECONDS 0.1335f
#define UNIT_HALO2_INTERRUPTED_THROW_MINIMUM_SPEED 0.6f
#define UNIT_HALO2_INTERRUPTED_THROW_MAXIMUM_SPEED 1.4f
/* K k_placement_allow_no_cluster_flag (object_placement_data.h): a grenade
placed in a hand can start outside the clusters */
#define UNIT_HALO2_PLACEMENT_ALLOW_NO_CLUSTER_FLAG (1UL << 2)

/* K e_unit_request_type: the requests a throw breaks off or makes */
enum
{
	_unit_halo2_request_reload_0 = 0,
	_unit_halo2_request_weapon_switch = 8,
	_unit_halo2_request_offhand_reload_0 = 10,
	_unit_halo2_request_offhand_weapon_switch = 18,
	_unit_halo2_request_offhand_drop_weapon = 19,
	_unit_halo2_request_melee_attack = 27,
};

/* the globals' grenade of a type (K unit_action_grenade_get and
grenade_type_entry_get): NULL for an empty table */
static struct unit_action_grenade_halo2 const *unit_halo2_grenade_type(
	short grenade_type)
{
	struct globals_halo2 *globals = globals_halo2_get();

	if (!globals || !globals->grenades.count || grenade_type < 0 || grenade_type >= globals->grenades.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->grenades, grenade_type, struct unit_action_grenade_halo2);
}

struct unit_action_grenade_halo2 const *unit_halo2_grenade_definition(
	short grenade_type)
{
	return unit_halo2_grenade_type(grenade_type);
}

short unit_halo2_grenades_left_of_type(
	long unit_index,
	short grenade_type)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);

	if (!unit || grenade_type == NONE || grenade_type < 0 || grenade_type >= UNIT_HALO2_GRENADE_TYPE_COUNT)
		return 0;
	return unit->grenade_counts[grenade_type];
}

short unit_halo2_give_grenades(
	long unit_index,
	short grenade_type,
	short delta)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	if (!unit || grenade_type < 0 || grenade_type >= UNIT_HALO2_GRENADE_TYPE_COUNT)
		return 0;
	unit->grenade_counts[grenade_type] = (signed char)(unit->grenade_counts[grenade_type] + delta);
	unit->next_grenade_index = (signed char)grenade_type;
	unit->current_grenade_index = (signed char)grenade_type;
	return unit->grenade_counts[grenade_type];
}

/* K weapon_blocks_grenades (weapons.cpp @retail 0x101440): its definition
or its state (reloading through stowing) stops a throw */
static boolean unit_halo2_weapon_blocks_grenades(
	long weapon_index)
{
	struct weapon_halo2 const *weapon = weapon_index != NONE ? weapon_halo2_get(weapon_index) : NULL;
	struct weapon_definition_halo2 const *definition = weapon ? unit_halo2_weapon_definition(weapon_index) : NULL;

	if (!weapon || !definition)
		return FALSE;
	if ((definition->flags >> _weapon_definition_halo2_prevents_grenade_throwing_bit) & 1)
		return TRUE;
	return weapon->state >= _weapon_halo2_state_reload_0 && weapon->state <= _weapon_halo2_state_stowing;
}

/* K unit_weapon_is_awaiting_recovery (unit_weapon_queries.cpp @retail
0xee8a0): overheated and its recovery not begun */
static boolean unit_halo2_weapon_is_awaiting_recovery(
	long unit_index,
	long hand)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long weapon_index = unit ? unit_halo2_hand_weapon(unit, hand) : NONE;
	struct weapon_halo2 const *weapon = weapon_index != NONE ? weapon_halo2_get(weapon_index) : NULL;

	return weapon && ((weapon->status_flags >> _weapon_halo2_overheated_bit) & 1) &&
		!((weapon->status_flags >> _weapon_halo2_started_recovery_bit) & 1);
}

/* K unit_action_face_aim (unit_actions.cpp @retail 0xedff0) and
unit_action_set_horizontal_facing: an unattached unit stood up and turned
to its aim's horizontal part */
static void unit_halo2_action_face_aim(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	real x = unit->aim_direction.i, y = unit->aim_direction.j;
	real length = (real)sqrt(x * x + y * y);

	if (length < 0.0001f || unit->object.parent_index != NONE)
		return;
	unit->object.forward.i = x / length;
	unit->object.forward.j = y / length;
	unit->object.forward.k = 0.0f;
	unit->object.up.i = 0.0f;
	unit->object.up.j = 0.0f;
	unit->object.up.k = 1.0f;
}

/* K unit_action_create_held_grenade (unit_actions.cpp @retail 0xe7730): a
unit without an actor spends one (the AI's come from its character); the
grenade is made at the hand's marker (or the first node), along the aim,
and linked to that node. A failure counts as released. (K's network mark
of the changed count comes with the entities) */
static void unit_halo2_action_create_held_grenade(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_actions_halo2 *actions = unit_halo2_actions_get(unit_index);

	if (unit->current_grenade_index != NONE)
	{
		struct unit_action_grenade_halo2 const *grenade = unit_halo2_grenade_type(unit->current_grenade_index);
		boolean has_grenade = TRUE;

		/* a failed placement gives no refund */
		if (unit->actor_index == NONE && !actions->grenade_is_only_shown)
		{
			if (unit->grenade_counts[unit->current_grenade_index] > 0)
				unit->grenade_counts[unit->current_grenade_index]--;
			else
				has_grenade = FALSE;
		}
		if (grenade && has_grenade && grenade->projectile_tag_index != NONE)
		{
			struct object_marker_halo2 marker;
			struct object_halo2_placement placement;
			long projectile_index;

			memset(&marker, 0, sizeof(marker));
			object_halo2_find_markers(unit_index, string_id_halo2_resolve(_halo2_marker_grenade), &marker, 1);
			unit = unit_halo2_get(unit_index);
			object_halo2_placement_set_defaults(&placement, grenade->projectile_tag_index);
			placement.owner_player_index = unit->controlling_player;
			placement.owner_object_index = unit_index;
			placement.owner_team = unit->team;
			placement.flags |= UNIT_HALO2_PLACEMENT_ALLOW_NO_CLUSTER_FLAG;
			placement.forward = unit->aim_direction;
			projectile_halo2_perpendicular(&placement.forward, &placement.up);
			placement.position = marker.matrix.position;
			projectile_index = object_halo2_new(&placement);
			actions = unit_halo2_actions_get(unit_index);
			if (projectile_index != NONE)
			{
				object_halo2_link_to_parent_node(unit_index, projectile_index, marker.node_index);
				actions = unit_halo2_actions_get(unit_index);
				actions->grenade_projectile_index = projectile_index;
				actions->grenade_type = unit_halo2_get(unit_index)->current_grenade_index;
				actions->grenade_state = _unit_halo2_grenade_in_hand;
				unit_halo2_grenade_statistics.created++;
				return;
			}
		}
	}
	actions->grenade_state = _unit_halo2_grenade_released;
}

/* K unit_action_release_grenade (unit_actions.cpp @retail 0xe7900): the
held grenade let go and thrown: an actor's along its planned launch (K
actor_get_grenade_launch_velocity), a player's from its eyes' offsets at
the unit's grenade speed (the overrides replace the eyes and aim); an
early interruption mixes in a toss along the aim; the impulse is the
change in velocity; a grenade that can't leave the wall is deleted.
(Boarding seats' grenades, the distributed client's request, the ride's
velocity, the entity and the camouflage come with their systems) */
static void unit_halo2_action_release_grenade(
	long unit_index,
	boolean interrupted,
	real_point3d const *origin_override,
	real_vector3d const *direction_override)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_actions_halo2 *actions = unit_halo2_actions_get(unit_index);
	struct unit_definition_halo2 const *unit_tag = unit_halo2_definition(unit);
	long projectile_index = actions->grenade_projectile_index;
	struct object_halo2 *projectile;
	real_vector3d velocity;
	real_point3d eye;

	if (projectile_index == NONE || !(projectile = object_halo2_get(projectile_index)))
	{
		actions->grenade_state = _unit_halo2_grenade_released;
		return;
	}
	actions->grenade_projectile_index = NONE;
	actions->grenade_type = NONE;
	/* (K keeps deactivation from deleting it while it lets go) */
	object_halo2_detach(projectile_index);
	unit = unit_halo2_get(unit_index);
	actions = unit_halo2_actions_get(unit_index);
	if (!actions->grenade_is_only_shown)
	{
		if (unit->actor_index != NONE)
		{
			real_point3d position;

			object_halo2_world_position(projectile_index, &position);
			ai_halo2_actor_grenade_launch_velocity(unit->actor_index, &position, &velocity);
		}
		else
		{
			real_point3d origin;
			real_vector3d direction;

			if (origin_override && direction_override)
			{
				origin = *origin_override;
				direction = *direction_override;
			}
			else
			{
				unit_halo2_eye_position(unit_index, &origin);
				direction = unit_halo2_get(unit_index)->aim_direction;
			}
			unit = unit_halo2_get(unit_index);
			/* a player's release point is offset, and keeps its full speed */
			if (unit->controlling_player != NONE)
			{
				struct globals_halo2 *globals = globals_halo2_get();
				struct unit_player_settings_halo2 const *settings = globals && globals->player_information ?
					(struct unit_player_settings_halo2 const *)xbox_pointer(globals->player_information) : NULL;
				real_vector3d left, up;
				real_point3d position;
				real length;

				/* K cross3f(up, forward, left) */
				left.i = 0.0f * direction.k - 1.0f * direction.j;
				left.j = 1.0f * direction.i - 0.0f * direction.k;
				left.k = 0.0f * direction.j - 0.0f * direction.i;
				length = (real)sqrt(left.i * left.i + left.j * left.j + left.k * left.k);
				if (length < 0.0001f)
				{
					left.i = 0.0f;
					left.j = 0.0f;
					left.k = 1.0f;
				}
				else
				{
					left.i /= length;
					left.j /= length;
					left.k /= length;
				}
				up.i = direction.j * left.k - direction.k * left.j;
				up.j = direction.k * left.i - direction.i * left.k;
				up.k = direction.i * left.j - direction.j * left.i;
				length = (real)sqrt(up.i * up.i + up.j * up.j + up.k * up.k);
				if (length >= 0.0001f)
				{
					up.i /= length;
					up.j /= length;
					up.k /= length;
				}
				position = origin;
				if (settings)
				{
					position.x += direction.i * settings->grenade_forward_offset;
					position.y += direction.j * settings->grenade_forward_offset;
					position.z += direction.k * settings->grenade_forward_offset;
					position.x += left.i * settings->grenade_left_offset;
					position.y += left.j * settings->grenade_left_offset;
					position.z += left.k * settings->grenade_left_offset;
					position.x += up.i * settings->grenade_up_offset;
					position.y += up.j * settings->grenade_up_offset;
					position.z += up.k * settings->grenade_up_offset;
				}
				object_halo2_set_position_and_axes(projectile_index, &position, NULL, NULL);
				interrupted = FALSE;
			}
			velocity.i = direction.i * (unit_tag ? unit_tag->unit.grenade_velocity : 0.0f);
			velocity.j = direction.j * (unit_tag ? unit_tag->unit.grenade_velocity : 0.0f);
			velocity.k = direction.k * (unit_tag ? unit_tag->unit.grenade_velocity : 0.0f);
		}
		unit = unit_halo2_get(unit_index);
		actions = unit_halo2_actions_get(unit_index);
		/* an earlier interruption weighs a random-speed toss along the aim more */
		if (interrupted && actions->grenade_release_ticks > 0)
		{
			real ratio = (real)actions->grenade_elapsed_ticks / (real)actions->grenade_release_ticks;

			if (1.0f > ratio)
			{
				unsigned int *seed = main_halo2_deterministic_seed();
				real speed = UNIT_HALO2_INTERRUPTED_THROW_MINIMUM_SPEED + (UNIT_HALO2_INTERRUPTED_THROW_MAXIMUM_SPEED -
					UNIT_HALO2_INTERRUPTED_THROW_MINIMUM_SPEED) * ((real)main_halo2_random(seed) * (1.0f / 65535.0f));
				real aim_weight = 1.0f - ratio;

				velocity.i = unit->aim_direction.i * speed * aim_weight + velocity.i * ratio;
				velocity.j = unit->aim_direction.j * speed * aim_weight + velocity.j * ratio;
				velocity.k = unit->aim_direction.k * speed * aim_weight + velocity.k * ratio;
			}
		}
		projectile = object_halo2_get(projectile_index);
		velocity.i -= projectile->linear_velocity.i;
		velocity.j -= projectile->linear_velocity.j;
		velocity.k -= projectile->linear_velocity.k;
		projectile_halo2_apply_impulse(projectile_index, &velocity);
		unit_halo2_eye_position(unit_index, &eye);
		if (unit_halo2_move_out_of_wall(projectile_index, &eye, unit_index))
		{
			struct main_halo2_game_time const *time = main_halo2_game_time();

			unit_halo2_grenade_statistics.thrown++;
			unit_halo2_grenade_statistics.last_throw_time = time ? time->game_time : 0;
			unit_halo2_grenade_statistics.last_throw_object_index = projectile_index;
			object_halo2_world_position(projectile_index, &unit_halo2_grenade_statistics.last_throw_position);
			unit_halo2_grenade_statistics.last_throw_velocity = object_halo2_get(projectile_index)->linear_velocity;
			unit_halo2_actions_get(unit_index)->grenade_state = _unit_halo2_grenade_released;
			return;
		}
	}
	object_halo2_request_deletion(projectile_index);
	unit_halo2_actions_get(unit_index)->grenade_state = _unit_halo2_grenade_released;
}

/* K unit_action_throw_grenade_update (unit_actions.cpp @retail 0xe8380):
the grenade made on the second tick, let go at the release event's tick,
and the request over once both throw names are gone */
static boolean unit_halo2_action_throw_grenade_update(
	long unit_index)
{
	struct unit_actions_halo2 *actions = unit_halo2_actions_get(unit_index);
	boolean result = TRUE;
	char count = ++actions->grenade_elapsed_ticks;

	switch (actions->grenade_state)
	{
	case _unit_halo2_grenade_waiting:
		if (count >= UNIT_HALO2_GRENADE_CREATION_TICK)
			unit_halo2_action_create_held_grenade(unit_index);
		break;
	case _unit_halo2_grenade_in_hand:
		if (count >= actions->grenade_release_ticks)
			unit_halo2_action_release_grenade(unit_index, FALSE, NULL, NULL);
		break;
	case _unit_halo2_grenade_released:
		if (!unit_animation_halo2_is_playing_name(unit_index, string_id_halo2_resolve(_halo2_animation_throw_grenade)) &&
			!unit_animation_halo2_is_playing_name(unit_index, string_id_halo2_resolve(_halo2_animation_throw_grenade_alternate)))
		{
			actions->grenade_state = _unit_halo2_grenade_idle;
			result = FALSE;
		}
		break;
	}
	return result;
}

/* K unit_action_throw_grenade_interrupted (@retail 0xe8420) */
static void unit_halo2_action_throw_grenade_interrupted(
	long unit_index)
{
	unit_halo2_action_release_grenade(unit_index, TRUE, NULL, NULL);
	unit_halo2_actions_get(unit_index)->grenade_state = _unit_halo2_grenade_idle;
}

/* K unit_action_interrupt (unit_actions.cpp @retail 0xe69c0), for the
requests a throw breaks off: the throw's own handler runs; the others'
(reloads, switches, the melee attack) come with those requests. The bit
is cleared either way */
static void unit_halo2_action_interrupt(
	long unit_index,
	long request_type)
{
	struct unit_actions_halo2 *actions;

	if (request_type == _unit_halo2_request_throw_grenade)
		unit_halo2_action_throw_grenade_interrupted(unit_index);
	actions = unit_halo2_actions_get(unit_index);
	actions->active[request_type >> 5] &= ~(1UL << (request_type & 31));
}

/* K unit_grenade_begin_throw (unit_actions.cpp @retail 0xe7fb0): a
biped's throw, TRUE only if a timed throw starts. The weapon, the
animation, the ride and the seat can block it; with none left nothing
happens (the HUD's warning comes with the HUD); otherwise the other
actions are broken off, the offhand's weapon dropped, and the throw
animation played (the alternate for an overheated weapon), its first
event the release. An immediate throw makes and lets go of the grenade at
once and returns FALSE. (The first-person state, the zoom's cancel, the
pickup's load and the network event come with their systems) */
static boolean unit_halo2_grenade_begin_throw(
	long unit_index,
	boolean immediate,
	boolean is_only_shown,
	real_point3d const *origin,
	real_vector3d const *direction)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_actions_halo2 *actions = unit_halo2_actions_get(unit_index);
	struct unit_action_grenade_halo2 const *grenade = NULL;
	struct animation_channel_halo2 *channel = NULL;
	boolean alternate;
	real event_time;

	if (!unit || !actions)
		return FALSE;
	if (unit->current_grenade_index != NONE)
		grenade = unit_halo2_grenade_type(unit->current_grenade_index);
	if (object_halo2_header_get(unit_index)->type != _object_halo2_biped ||
		unit_halo2_weapon_blocks_grenades(unit_halo2_hand_weapon(unit, _unit_halo2_hand_primary)))
		return FALSE;
	if ((unit_animation_halo2_blocks_new_action(unit_index) ||
		((unit_halo2_get(unit_index)->state_flags >> _unit_halo2_ride_blocks_actions_bit) & 1)) && !immediate)
		return FALSE;
	unit = unit_halo2_get(unit_index);
	if (unit->object.parent_index != NONE && unit->parent_seat_index != NONE)
	{
		struct unit_halo2 const *parent = unit_halo2_get(unit->object.parent_index);
		struct unit_definition_halo2 const *definition = parent ? unit_halo2_definition(parent) : NULL;
		struct unit_seat_definition_halo2 const *seat = definition ?
			TAG_BLOCK_HALO2_GET(&definition->unit.seats, unit->parent_seat_index, struct unit_seat_definition_halo2) : NULL;

		if (seat && ((seat->flags >> _unit_seat_halo2_is_boarding_seat_bit) & 1))
		{
			struct object_marker_halo2 marker;

			/* (ours until the boarding seat's grenade: refused) */
			if (!seat->grenade_marker_name ||
				object_halo2_find_markers(unit->object.parent_index, seat->grenade_marker_name, &marker, 1) != 1)
				return FALSE;
			return FALSE;
		}
	}
	if (!grenade || unit_halo2_grenades_left_of_type(unit_index, unit_halo2_get(unit_index)->current_grenade_index) <= 0)
	{
		unit_halo2_grenade_statistics.refused_empty++;
		return FALSE;
	}
	actions = unit_halo2_actions_get(unit_index);
	if (!immediate && ((actions->active[_unit_halo2_request_throw_grenade >> 5] >> (_unit_halo2_request_throw_grenade & 31)) & 1))
		return FALSE;
	alternate = unit_halo2_weapon_is_awaiting_recovery(unit_index, _unit_halo2_hand_primary);
	unit_halo2_action_interrupt(unit_index, _unit_halo2_request_throw_grenade);
	unit_halo2_action_interrupt(unit_index, _unit_halo2_request_weapon_switch);
	unit_halo2_action_interrupt(unit_index, _unit_halo2_request_offhand_weapon_switch);
	unit_halo2_action_interrupt(unit_index, _unit_halo2_request_reload_0);
	unit_halo2_action_interrupt(unit_index, _unit_halo2_request_offhand_reload_0);
	unit_halo2_action_interrupt(unit_index, _unit_halo2_request_melee_attack);
	/* K unit_request_by_type(_unit_request_offhand_drop_weapon) */
	unit_halo2_drop_hand_weapon(unit_index, _unit_halo2_hand_offhand);
	actions = unit_halo2_actions_get(unit_index);
	if (immediate)
	{
		actions->grenade_state = _unit_halo2_grenade_waiting;
		actions->grenade_elapsed_ticks = 0;
		actions->grenade_is_only_shown = FALSE;
		unit_halo2_action_create_held_grenade(unit_index);
		unit_halo2_action_release_grenade(unit_index, FALSE, origin, direction);
		return FALSE;
	}
	if (!(alternate && unit_animation_halo2_play_name(unit_index, string_id_halo2_resolve(_halo2_animation_throw_grenade_alternate),
			UNIT_HALO2_GRENADE_BLEND_SECONDS, &channel, _unit_animation_halo2_action_default)) &&
		!unit_animation_halo2_play_name(unit_index, string_id_halo2_resolve(_halo2_animation_throw_grenade),
			UNIT_HALO2_GRENADE_BLEND_SECONDS, &channel, _unit_animation_halo2_action_default))
	{
		unit_halo2_grenade_statistics.refused_animation++;
		return FALSE;
	}
	actions = unit_halo2_actions_get(unit_index);
	actions->grenade_state = _unit_halo2_grenade_waiting;
	actions->grenade_elapsed_ticks = 0;
	actions->grenade_release_ticks = 0;
	actions->grenade_is_only_shown = (unsigned char)is_only_shown;
	event_time = channel ? animation_channel_halo2_get_event_time(channel) : -1.0f;
	if (event_time >= 0.0f)
	{
		struct main_halo2_game_time const *time = main_halo2_game_time();

		/* K game_time_seconds_to_ticks: rounded */
		actions->grenade_release_ticks = (char)lrintf(event_time * (time ? (real)time->ticks_per_second : 30.0f));
	}
	if (unit_halo2_get(unit_index)->object.parent_index == NONE)
		unit_halo2_action_face_aim(unit_index);
	if (grenade->throw_effect_index != NONE)
		effects_halo2_new_on_object(grenade->throw_effect_index, NULL, unit_index, 0.0f, 0.0f);
	actions = unit_halo2_actions_get(unit_index);
	actions->active[_unit_halo2_request_throw_grenade >> 5] |= 1UL << (_unit_halo2_request_throw_grenade & 31);
	unit_halo2_grenade_statistics.started++;
	return TRUE;
}

boolean unit_halo2_request_throw_grenade(
	long unit_index,
	boolean immediate,
	real_point3d const *origin,
	real_vector3d const *direction)
{
	/* K unit_request_dispatch (@retail 0xe6900): the unit and its parents woken */
	long current;

	for (current = unit_index; current != NONE; current = object_halo2_get(current)->parent_index)
		object_halo2_wake(current);
	unit_halo2_grenade_statistics.requests++;
	return unit_halo2_grenade_begin_throw(unit_index, immediate, FALSE, origin, direction);
}

boolean unit_halo2_advance_grenade_request(
	long unit_index)
{
	struct unit_actions_halo2 *actions = unit_halo2_actions_get(unit_index);

	if (!actions || !((actions->active[_unit_halo2_request_throw_grenade >> 5] >> (_unit_halo2_request_throw_grenade & 31)) & 1))
		return FALSE;
	if (unit_halo2_action_throw_grenade_update(unit_index))
		return TRUE;
	actions = unit_halo2_actions_get(unit_index);
	actions->active[_unit_halo2_request_throw_grenade >> 5] &= ~(1UL << (_unit_halo2_request_throw_grenade & 31));
	return FALSE;
}

long unit_halo2_action_get_grenade_state(
	long unit_index)
{
	struct unit_actions_halo2 const *actions = unit_halo2_actions_get(unit_index);

	return actions ? actions->grenade_state : _unit_halo2_grenade_idle;
}

void unit_halo2_grenade_counts(
	struct unit_halo2_grenade_statistics *counts)
{
	*counts = unit_halo2_grenade_statistics;
}

#endif
