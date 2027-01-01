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
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZEs and CHECK_OFFSETs) */
typedef char unit_halo2_size_check[sizeof(struct unit_halo2) == UNIT_HALO2_RECORD_SIZE ? 1 : -1];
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
	UNIT_HALO2_ACTIONS_SIZE = 0x44,
	/* K s_unit_animation_control next_mode, s_unit_actions fields */
	UNIT_HALO2_ANIMATION_NEXT_MODE_OFFSET = 0x4,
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
	/* K string ids: _animation_mode_default ("default") */
	UNIT_HALO2_STANCE_DEFAULT = 0,
};

/* K k_unit_aim_change_threshold */
#define UNIT_HALO2_AIM_CHANGE_THRESHOLD 0.0001f

/* ---------- private code */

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

/* K unit_update_weapon_control (unit_object_type.cpp), the part that
exists until the weapons: the fire blends counted down */
static boolean unit_halo2_update_weapon_control(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	boolean changed = FALSE;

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
	state->stance_name = UNIT_HALO2_STANCE_DEFAULT;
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

/* K unit_set_active (units.cpp @retail 0xcbf60). (The weapons' held-by-
player flags and the vehicle's driver and gunner come with them) */
void unit_halo2_set_active(
	long unit_index,
	boolean active)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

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
		unsigned char *actions = (unsigned char *)unit + unit->actions_offset;
		unsigned char *dialogue = (unsigned char *)unit + unit->dialogue_offset;
		long none = NONE;

		/* K s_unit_actions: the grenade projectile, grenade type, smash
		target, melee name */
		memcpy(actions + 0x00, &none, sizeof(none));
		*(short *)(actions + 0x04) = NONE;
		memcpy(actions + 0x08, &none, sizeof(none));
		memcpy(actions + 0x0C, &none, sizeof(none));
		memcpy((unsigned char *)unit + unit->animation_control_offset + UNIT_HALO2_ANIMATION_NEXT_MODE_OFFSET, &none, sizeof(none));
		memcpy(dialogue + UNIT_HALO2_DIALOGUE_TAG_OFFSET, &none, sizeof(none));
		memcpy(dialogue + UNIT_HALO2_DIALOGUE_UNUSED_OFFSET, &none, sizeof(none));
	}
	unit->look_direction = unit->object.forward;
	unit->look_goal = unit->object.forward;
	unit->aim_direction = unit->object.forward;
	unit->aim_goal = unit->object.forward;
	unit->facing_goal = unit->object.forward;
	unit->stance_name = UNIT_HALO2_STANCE_DEFAULT;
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

/* K unit_on_update (unit_object_type.cpp @retail), the parts that exist:
the controls, the weapons' controls, the aim and look. (Seats, damage
timers, dialogue, team, camouflage and the light come with them) */
boolean unit_halo2_update(
	long unit_index)
{
	boolean keep_awake = unit_halo2_update_control_input(unit_index);

	keep_awake |= unit_halo2_update_weapon_control(unit_index);
	keep_awake |= unit_halo2_update_aim_and_look(unit_index);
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

#endif
