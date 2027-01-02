/*
OBJECT_FUNCTIONS_HALO2.C

Halo 2's object functions (object_functions_halo2.h). Each function cites
its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later).

The names arrive as the loaded map's string ids; each type's switch reads
them as Kirk's constants (string_id_halo2_to_kirk), so the same code
serves Xbox and MCC maps.

Not here yet, each labeled where Kirk reads it: the vehicle's own values
(K vehicle_query_function_value), the devices' (K device_export_function)
and a machine's phantoms (K machine_query_function_value), the player
emblem values (K object_query_emblem_function_value: the HUD's names). A name they
answer in Kirk falls through here to the definition's functions.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "objects/object_functions_halo2.h"
#include "animations/animation_state_halo2.h"
#include "animations/animation_graph_halo2.h"
#include "units/units_halo2.h"
#include "units/bipeds_halo2.h"
#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "items/projectiles_halo2.h"
#include "devices/devices_halo2.h"
#include "hs/hs_runtime_halo2.h"
#include "game/game_engine_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

FILE *platform_host_fopen(char const *path, char const *mode);

/* ---------- constants */

enum
{
	/* K object_function_evaluate.cpp: s_object_function_definition flags */
	OBJECT_FUNCTION_HALO2_INVERT_INPUT = 1 << 0,
	_object_function_halo2_require_enabled_input_bit = 1,
	OBJECT_FUNCTION_HALO2_FORCE_ENABLED = 1 << 2,
	OBJECT_FUNCTION_HALO2_OFFSET_BY_OBJECT = 1 << 3,
	/* K tag_function_data.h _function_periodic */
	OBJECT_FUNCTION_HALO2_CURVE_PERIODIC = 3,

	/* K object_function_lookup.h */
	_object_halo2_may_have_interpolated_values_bit = 9, /* rigid_body_flags */
	OBJECT_HALO2_RANDOM_MULTIPLIER = 0x19660d,
	OBJECT_HALO2_RANDOM_INCREMENT = 0x3c6ef35f,
	OBJECT_HALO2_RANDOM_SHIFT = 16,
	/* (_object_halo2_variant_child_bit, K bit 26: objects_halo2.h) */

	/* K s_object_globals (object_base_type.h) */
	OBJECT_GLOBALS_HALO2_LAST_LOUD_SHOT_TIME_OFFSET = 0x14,
	OBJECT_GLOBALS_HALO2_FUNCTION_VALUES_OFFSET = 0x70,
	OBJECT_GLOBALS_HALO2_WEAPON_OUTPUT_DISABLED_OFFSET = 0x82,
	OBJECT_GLOBALS_HALO2_FUNCTION_VALUE_COUNT = 4,

	/* K object_base_type.cpp */
	OBJECT_FUNCTION_HALO2_HOURS_PER_DAY = 24,
	OBJECT_FUNCTION_HALO2_CLOCK_FACE_HOURS = 12,
	OBJECT_FUNCTION_HALO2_LAST_MINUTE = 59,
	OBJECT_FUNCTION_HALO2_LAST_SECOND = 59,
	OBJECT_FUNCTION_HALO2_SECONDS_PER_MINUTE = 60,
	/* K curve_tables.h _transition_curve_cosine */
	OBJECT_FUNCTION_HALO2_TRANSITION_COSINE = 5,

	/* K unit_record.h */
	_unit_halo2_suppress_living_function_bit = 18,

	/* K weapons.h e_trigger_states, weapons.cpp */
	_weapon_halo2_trigger_charging = 1,
	_weapon_halo2_trigger_charged = 2,
	WEAPON_HALO2_RECENT_FIRE_TICKS = 1,
	WEAPON_HALO2_DISPLAY_RADIX = 10,

	/* K object_transforms.cpp e_function_animation_kind */
	_function_animation_halo2_value_picks_frame = 0,
	_function_animation_halo2_value_is_weight = 1,

	/* K object_interpolated_values_setup.h: 32 entries then their objects */
	OBJECT_HALO2_INTERPOLATED_VALUE_COUNT = 32,
	OBJECT_HALO2_INTERPOLATED_VALUES_MAP_ACTIVE_OFFSET = 0x300,
	OBJECT_HALO2_LATEST_BLEND_START_TICK = 0x7fffffff,
};

#define OBJECT_HALO2_RANDOM_SCALE 0.000015259022f    /* K k_object_random_scale */
#define OBJECT_FUNCTION_HALO2_HEADING_VERTICAL_LIMIT 0.995f /* K k_heading_vertical_limit */
#define OBJECT_FUNCTION_HALO2_TURNS_PER_RADIAN 0.15915494f  /* K k_turns_per_radian */
#define OBJECT_FUNCTION_HALO2_LOUD_SHOT_CUTOFF 1.0f          /* K k_loud_shot_cutoff_seconds */
#define OBJECT_FUNCTION_HALO2_LOUD_SHOT_RAMP_START 15.0f     /* K k_loud_shot_ramp_start_seconds */
#define OBJECT_FUNCTION_HALO2_LOUD_SHOT_RAMP_END 20.0f       /* K k_loud_shot_ramp_end_seconds */
#define OBJECT_FUNCTION_HALO2_LOUD_SHOT_RAMP_RATE 0.2f       /* K k_loud_shot_ramp_per_second */
#define UNIT_HALO2_AIM_SPEED_SCALE 255.0f                    /* K k_unit_aim_speed_scale */
#define WEAPON_HALO2_BYTE_SCALE 255.0f                       /* K k_weapon_byte_scale */
#define WEAPON_HALO2_DIGIT_SCALE 0.1f                        /* K k_weapon_digit_scale */
#define OBJECT_HALO2_SCRIPT_FRAMES_PER_SECOND 30.0f          /* K k_object_script_frames_per_second */
#define OBJECT_FUNCTION_HALO2_PI 3.14159265f                 /* K g_math_real_pi */
#define OBJECT_FUNCTION_ANIMATION_HALO2_RATE 0.033333335f    /* K k_function_animation_frames_per_second */

/* ---------- structures */

/* K s_interpolated_value (object_script_values.h) */
struct object_halo2_interpolated_value
{
	long name;
	real initial_value;
	real final_value;
	long start_time;
	long duration;
};

/* K s_interpolated_values: the entries, then whose each is (NONE free) */
struct object_halo2_interpolated_values
{
	struct object_halo2_interpolated_value entries[OBJECT_HALO2_INTERPOLATED_VALUE_COUNT];
	long object_indices[OBJECT_HALO2_INTERPOLATED_VALUE_COUNT];
};
typedef char object_halo2_interpolated_values_check[
	sizeof(struct object_halo2_interpolated_values) == OBJECT_HALO2_INTERPOLATED_VALUES_MAP_ACTIVE_OFFSET ? 1 : -1];

/* ---------- globals */

static struct
{
	FILE *file;
	unsigned long hash;
	long lines;
	boolean on;
	long function_animations; /* the clips sampled */
} object_functions_halo2_trace;

/* ---------- private code */

static struct object_halo2_interpolated_values *object_halo2_interpolated_values(
	void)
{
	return (struct object_halo2_interpolated_values *)main_halo2_storage.interpolated_values;
}

static real object_functions_halo2_pin(
	real value)
{
	return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static long object_functions_halo2_game_time(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

static real object_functions_halo2_seconds_per_tick(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time->seconds_per_tick : 1.0f / 30.0f;
}

static unsigned char *object_functions_halo2_object_globals(
	void)
{
	return objects_halo2_globals.object_globals;
}

static short object_functions_halo2_type(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	return header ? (short)header->type : NONE;
}

/* K local_time_get (the Xbox's GetLocalTime) */
static struct tm const *object_functions_halo2_local_time(
	void)
{
	time_t now = time(NULL);

	return localtime(&now);
}

/* K loud_shot_get_function_value (object_base_type.cpp @retail 0xbca70).
(Kirk's note: after one second the first test gives zero, so the branch
for more than twenty seconds can't be reached) */
static real object_functions_halo2_loud_shot(
	void)
{
	unsigned char const *globals = object_functions_halo2_object_globals();
	long stamp = globals ? *(long const *)(globals + OBJECT_GLOBALS_HALO2_LAST_LOUD_SHOT_TIME_OFFSET) : 0;
	long game_time = object_functions_halo2_game_time();
	real result = 1.0f;

	if (stamp && game_time > stamp)
	{
		real elapsed = (real)(game_time - stamp) * object_functions_halo2_seconds_per_tick();

		if (elapsed > OBJECT_FUNCTION_HALO2_LOUD_SHOT_CUTOFF)
			result = 0.0f;
		else if (elapsed > OBJECT_FUNCTION_HALO2_LOUD_SHOT_RAMP_END)
			result = 1.0f;
		else
			result = (elapsed - OBJECT_FUNCTION_HALO2_LOUD_SHOT_RAMP_START) * OBJECT_FUNCTION_HALO2_LOUD_SHOT_RAMP_RATE;
	}
	return result;
}

/* K clock_hour_get_function_value (@retail 0xbcad0), _minute (@0xbcb10),
_second (@0xbcb60), holiday_get_function_value (@0xbcbb0) with
holiday_get_today (holidays.cpp) */
static real object_functions_halo2_clock_hour(
	void)
{
	struct tm const *time = object_functions_halo2_local_time();
	long hour = time ? time->tm_hour : 0;

	if (hour < 1)
		hour = 1;
	else if (hour > OBJECT_FUNCTION_HALO2_HOURS_PER_DAY)
		hour = OBJECT_FUNCTION_HALO2_HOURS_PER_DAY;
	return (real)(hour % OBJECT_FUNCTION_HALO2_CLOCK_FACE_HOURS) / 12.0f;
}

static real object_functions_halo2_clock_minute(
	void)
{
	struct tm const *time = object_functions_halo2_local_time();
	long minute = time ? time->tm_min : 0;

	minute = minute < 0 ? 0 : minute > OBJECT_FUNCTION_HALO2_LAST_MINUTE ? OBJECT_FUNCTION_HALO2_LAST_MINUTE : minute;
	return (real)minute / 60.0f;
}

static real object_functions_halo2_clock_second(
	void)
{
	struct tm const *time = object_functions_halo2_local_time();
	long second = time ? time->tm_sec : 0;

	second = second < 0 ? 0 : second > OBJECT_FUNCTION_HALO2_LAST_SECOND ? OBJECT_FUNCTION_HALO2_LAST_SECOND : second;
	return (real)second / (real)OBJECT_FUNCTION_HALO2_SECONDS_PER_MINUTE;
}

static real object_functions_halo2_holiday(
	void)
{
	struct tm const *time = object_functions_halo2_local_time();
	int month = time ? time->tm_mon + 1 : 0, day = time ? time->tm_mday : 0;

	/* (Christmas, New Year's Day, Halloween, 7 July; 4 July and 12
	December are holidays too, with no value) */
	if (month == 12 && day == 25)
		return 0.25f;
	if (month == 1 && day == 1)
		return 0.5f;
	if (month == 10 && day == 31)
		return 0.75f;
	if (month == 7 && day == 7)
		return 1.0f;
	return 0.0f;
}

/* K light_switch_get_fraction (dynamic_lights.cpp @retail 0xc18e0): a
second's cosine from off to on, or back */
static real object_functions_halo2_light_switch(
	void)
{
	struct objects_halo2_light_globals const *globals = objects_halo2_globals.light_globals;
	real time, result;

	if (!globals)
		return 0.0f;
	time = (real)(object_functions_halo2_game_time() - globals->switch_start_time) * object_functions_halo2_seconds_per_tick();
	if (!(1.0f > time))
		time = 1.0f;
	result = curve_halo2_transition(time, OBJECT_FUNCTION_HALO2_TRANSITION_COSINE);
	if (!globals->is_switched_on)
		result = 1.0f - result;
	return result;
}

/* K angle_subtract_wrapped (object_baked_lighting.cpp @retail 0xbff60) */
static real object_functions_halo2_angle_subtract(
	real angle,
	real reference)
{
	real difference = angle - reference;

	/* (K g_angle_wrap_limit, pi, and g_angle_wrap_period, two pi) */
	if (difference >= OBJECT_FUNCTION_HALO2_PI)
		difference -= 2.0f * OBJECT_FUNCTION_HALO2_PI;
	if (-OBJECT_FUNCTION_HALO2_PI >= difference)
		difference = 2.0f * OBJECT_FUNCTION_HALO2_PI + difference;
	return difference;
}

static real object_functions_halo2_random(
	long object_index)
{
	unsigned long random = ((unsigned long)object_index * OBJECT_HALO2_RANDOM_MULTIPLIER + OBJECT_HALO2_RANDOM_INCREMENT) &
		0xFFFFFFFFUL;

	return (real)(random >> OBJECT_HALO2_RANDOM_SHIFT) * OBJECT_HALO2_RANDOM_SCALE;
}

/* K object_query_function_value (object_base_type.cpp @retail 0xbcc20):
the values every object has, clamped, on above zero */
static boolean object_halo2_query_function_value(
	long object_index,
	long name,
	real *out,
	boolean *active)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	unsigned char const *globals = object_functions_halo2_object_globals();
	boolean recognized = TRUE;
	real value = 0.0f;

	switch (string_id_halo2_to_kirk(name))
	{
	case _halo2_object_function_one:
		value = 1.0f;
		break;
	case _halo2_object_function_zero:
		value = 0.0f;
		break;
	case _halo2_object_function_alive:
		value = (object->vitality_flags & (1U << _object_halo2_body_depleted_bit)) ? 0.0f : 1.0f;
		break;
	/* 0.5 along the scenario's north, 1 nearly vertical */
	case _halo2_object_function_heading:
	{
		long count;
		real_matrix4x3 const *matrices = object_halo2_node_matrices_get(object_index, &count);
		struct scenario_halo2 const *scenario = scenario_halo2_get();

		if (matrices && count > 0 && fabs(matrices[0].forward.k) < OBJECT_FUNCTION_HALO2_HEADING_VERTICAL_LIMIT)
		{
			real angle = (real)atan2(matrices[0].forward.i, matrices[0].forward.j);

			value = object_functions_halo2_angle_subtract(angle, scenario ? scenario->north_angle : 0.0f) *
				OBJECT_FUNCTION_HALO2_TURNS_PER_RADIAN + 0.5f;
		}
		else
		{
			value = 1.0f;
		}
		break;
	}
	/* the one-based variant over the model's count */
	case _halo2_object_function_variant:
	{
		struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
		struct model_definition_halo2 const *model = definition && definition->model.index != NONE ?
			tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index) : NULL;

		if (model && model->variants.count > 0)
		{
			long variant = object->variant_index + 1;

			variant = variant < 0 ? 0 : variant > model->variants.count ? model->variants.count : variant;
			value = (real)variant / (real)model->variants.count;
		}
		break;
	}
	case _halo2_object_function_holiday:
		value = object_functions_halo2_holiday();
		break;
	case _halo2_object_function_loud_shot:
		value = object_functions_halo2_loud_shot();
		break;
	case _halo2_object_function_clock_hour:
		value = object_functions_halo2_clock_hour();
		break;
	case _halo2_object_function_constant_one_6b9:
		value = 1.0f;
		break;
	case _halo2_object_function_clock_minute:
		value = object_functions_halo2_clock_minute();
		break;
	case _halo2_object_function_clock_second:
		value = object_functions_halo2_clock_second();
		break;
	case _halo2_object_function_body_vitality:
		value = object->body_vitality;
		break;
	case _halo2_object_function_shield_vitality:
		value = object->shield_vitality;
		break;
	/* fixed by the object's index */
	case _halo2_object_function_random:
		value = object_functions_halo2_random(object_index);
		break;
	/* (K: in multiplayer a player's unit with no shield to lose
	(game_engine_get_maximum_shield) isn't depleted; the game engine's
	shield options aren't here, so every player's limit is the normal 1) */
	case _halo2_object_function_shield_empty:
		value = object->shield_vitality == 0.0f ? 1.0f : 0.0f;
		break;
	case _halo2_object_function_constant_one_6b4:
		value = 1.0f;
		break;
	case _halo2_object_function_recent_body_damage:
		value = object->recent_body_damage;
		break;
	case _halo2_object_function_light_switch:
		value = object_functions_halo2_light_switch();
		break;
	case _halo2_object_function_recent_shield_damage:
		value = object->recent_shield_damage;
		break;
	case _halo2_object_function_excess_shield:
		value = object->shield_vitality - 1.0f;
		break;
	/* the four every object shares, which scripts set [59] */
	case _halo2_object_function_script_0:
	case _halo2_object_function_script_1:
	case _halo2_object_function_script_2:
	case _halo2_object_function_script_3:
	{
		long index = string_id_halo2_to_kirk(name) - _halo2_object_function_script_0;

		value = globals ? ((real const *)(globals + OBJECT_GLOBALS_HALO2_FUNCTION_VALUES_OFFSET))[index] : 0.0f;
		break;
	}
	/* (the emblem's names, K object_query_emblem_function_value, aren't
	here: they fall to the definition) */
	default:
		recognized = FALSE;
		break;
	}
	*out = object_functions_halo2_pin(value);
	*active = *out > 0.0f;
	return recognized;
}

/* K vehicle_get_open_fraction (unit_object_type.cpp): a vehicle's base
channel through its open or close set; 1 otherwise (the unit's animation
state, units_halo2.c's sets) */
static real unit_halo2_open_fraction(
	long unit_index)
{
	struct animation_state_halo2 *state = animation_state_halo2_get(unit_index);
	struct animation_channel_halo2 *base;
	long set;

	if (!state)
		return 1.0f;
	base = &state->channels[_animation_state_halo2_channel_base];
	set = string_id_halo2_to_kirk(state->current.set);
	if (set == _halo2_animation_open)
	{
		return base->graph_tag_index != NONE && base->animation_id.index != NONE ?
			animation_channel_halo2_get_frame_ratio(base) : 0.0f;
	}
	if (set == _halo2_animation_close)
	{
		return 1.0f - (base->graph_tag_index != NONE && base->animation_id.index != NONE ?
			animation_channel_halo2_get_frame_ratio(base) : 0.0f);
	}
	return 1.0f;
}

/* K unit_get_boost_fraction (unit_accessors.cpp @retail 0xd1210) */
static real unit_halo2_boost_fraction(
	struct unit_halo2 const *unit)
{
	struct unit_definition_halo2 const *definition = tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, unit->object.definition_index);

	if (unit->boost_cycle_time > 0.0f && definition)
	{
		if (unit->boost_cooldown_time == 0.0f)
		{
			if (definition->unit.boost.boost_rise_time > unit->boost_cycle_time)
				return unit->boost_cycle_time / definition->unit.boost.boost_rise_time;
			return 1.0f;
		}
		if (unit->boost_cycle_time > unit->boost_cooldown_time)
			return (unit->boost_cycle_time - unit->boost_cooldown_time) / definition->unit.boost.boost_fall_time;
	}
	return 0.0f;
}

static boolean weapon_halo2_query_function_value(long weapon_index, long name, real *value, boolean *active);

/* K unit_get_function_value (unit_object_type.cpp @retail 0xc6b90): the
unit's and its seats' values; barrel spin and the weapon's light from the
primary weapon */
static boolean unit_halo2_query_function_value(
	long unit_index,
	long name,
	real *value,
	boolean *active)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long kirk_name = string_id_halo2_to_kirk(name);
	boolean found = TRUE;
	real result = 0.0f;

	if (!unit)
		return FALSE;
	switch (kirk_name)
	{
	case _halo2_unit_function_living:
		result = (unit->object.vitality_flags & (1U << _object_halo2_body_depleted_bit)) ||
			(unit->state_flags & (1UL << _unit_halo2_suppress_living_function_bit)) ? 0.0f : 1.0f;
		break;
	case _halo2_animation_mode_crouched:
		result = unit->crouch;
		break;
	case _halo2_unit_function_boost:
		result = unit_halo2_boost_fraction(unit);
		break;
	case _halo2_unit_function_open:
		result = unit_halo2_open_fraction(unit_index);
		break;
	case _halo2_unit_function_closed:
		result = 1.0f - unit_halo2_open_fraction(unit_index);
		break;
	case _halo2_unit_function_aim_speed:
		result = (real)unit->aim_speed_fraction * (1.0f / UNIT_HALO2_AIM_SPEED_SCALE);
		break;
	case _halo2_unit_function_overlay_weight:
		result = unit->default_overlay_weight;
		break;
	case _halo2_unit_function_vertical_throttle:
		result = unit->throttle.k;
		break;
	case _halo2_unit_function_camouflage:
		result = unit->camouflage_strength;
		break;
	case _halo2_unit_function_driver_power:
		result = unit->seat_power[0];
		break;
	case _halo2_unit_function_gunner_power:
		result = unit->seat_power[1];
		break;
	case _halo2_unit_function_driver_or_control:
		result = unit->driver_index != NONE || (unit->state_flags & (1UL << _unit_halo2_controlled_bit)) ? 1.0f : 0.0f;
		break;
	case _halo2_unit_function_gunner:
		result = unit->gunner_index != NONE ? 1.0f : 0.0f;
		break;
	case _halo2_unit_function_flashlight:
		result = unit->flashlight_brightness;
		break;
	case _halo2_unit_function_horizontal_aim_speed:
		result = (real)unit->horizontal_aim_speed_fraction * (1.0f / UNIT_HALO2_AIM_SPEED_SCALE);
		break;
	default:
		found = FALSE;
		break;
	}
	if (found)
	{
		*value = object_functions_halo2_pin(result);
		*active = result > 0.0f;
	}
	else if (kirk_name == _halo2_unit_function_barrel_cycle || kirk_name == _halo2_unit_function_weapon_output)
	{
		long weapon_name = string_id_halo2_resolve(kirk_name == _halo2_unit_function_weapon_output ?
			_halo2_weapon_function_shot_charge_or_heat : _halo2_unit_function_barrel_cycle);
		short slot = unit->primary_weapon_slot;

		if (slot != NONE && slot >= 0 && slot < UNIT_HALO2_WEAPON_SLOT_COUNT && unit->weapon_object_indices[slot] != NONE)
			found = weapon_halo2_query_function_value(unit->weapon_object_indices[slot], weapon_name, value, active);
	}
	return found;
}

/* K biped_query_function_value (biped_object_callbacks.cpp @retail
0xde3b0): flight (always answered), stun while its timer runs, the flight
speed over the flying limit */
static boolean biped_halo2_query_function_value(
	long biped_index,
	long name,
	real *magnitude,
	boolean *active)
{
	struct biped_halo2 const *biped = biped_halo2_get(biped_index);
	struct biped_definition_halo2 const *definition = biped ?
		tag_get(BIPED_DEFINITION_HALO2_GROUP_TAG, biped->unit.object.definition_index) : NULL;
	real raw = 0.0f;

	if (!biped || !definition)
		return FALSE;
	switch (string_id_halo2_to_kirk(name))
	{
	case _halo2_animation_mode_flying:
		raw = biped->physics_mode == _biped_halo2_physics_flying ? 1.0f : 0.0f;
		break;
	/* (K _biped_function_stunned: its number is the Xbox's impulse
	reaction animation mode's) */
	case _halo2_animation_mode_impulse_reaction:
		if (biped->biped_stun_ticks > 0)
		{
			*magnitude = 1.0f;
			*active = TRUE;
			return TRUE;
		}
		return FALSE;
	case _halo2_biped_function_flight_speed_fraction:
	{
		real maximum = definition->biped.physics.flying_physics.max_velocity;
		real_vector3d const *velocity = &biped->unit.object.linear_velocity;

		if (!(maximum > 0.0f))
			return FALSE;
		raw = (real)sqrt(velocity->i * velocity->i + velocity->j * velocity->j + velocity->k * velocity->k) / maximum;
		break;
	}
	default:
		return FALSE;
	}
	*magnitude = object_functions_halo2_pin(raw);
	*active = raw > 0.0f;
	return TRUE;
}

/* K weapon_trigger_get_charge_fraction (weapon_holder.cpp @retail) */
static real weapon_halo2_trigger_charge_fraction(
	struct weapon_halo2 const *weapon,
	struct weapon_definition_halo2 const *definition,
	short trigger_index)
{
	struct weapon_trigger_definition_halo2 const *trigger;

	if (trigger_index >= definition->triggers.count || trigger_index >= WEAPON_HALO2_TRIGGER_SLOTS)
		return 0.0f;
	trigger = TAG_BLOCK_HALO2_GET(&definition->triggers, trigger_index, struct weapon_trigger_definition_halo2);
	if (!trigger)
		return 0.0f;
	switch (weapon->triggers[trigger_index].state)
	{
	case _weapon_halo2_trigger_charging:
		return 1.0f - (real)weapon->triggers[trigger_index].timer / trigger->charge_build_time *
			object_functions_halo2_seconds_per_tick();
	case _weapon_halo2_trigger_charged:
		return 1.0f;
	}
	return 0.0f;
}

static boolean weapon_halo2_held_in_hand(
	long weapon_index)
{
	struct item_halo2 const *item = item_halo2_get(weapon_index);

	return item && (item->item.flags & (1U << _item_halo2_carried_bit)) && !(item->item.flags & (1U << _item_halo2_stowed_bit));
}

/* K weapon_get_function_value (weapons.cpp @retail 0xff5f0): the weapon's
model inputs, clamped, on above zero; FALSE leaves both alone */
static boolean weapon_halo2_query_function_value(
	long weapon_index,
	long name,
	real *value,
	boolean *active)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(weapon_index);
	struct weapon_definition_halo2 const *definition = weapon ?
		tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->item.object.definition_index) : NULL;
	unsigned char const *globals = object_functions_halo2_object_globals();
	long kirk_name = string_id_halo2_to_kirk(name);
	real result = 0.0f;
	long index, i;

	if (!weapon || !definition)
		return FALSE;
	switch (kirk_name)
	{
	/* scripts can turn this output off without touching the charge */
	case _halo2_weapon_function_enabled_output:
		if (globals && globals[OBJECT_GLOBALS_HALO2_WEAPON_OUTPUT_DISABLED_OFFSET])
			result = 0.0f;
		else
			return weapon_halo2_query_function_value(weapon_index, string_id_halo2_resolve(_halo2_weapon_function_shot_charge_or_heat),
				value, active);
		break;
	/* the strongest of the shots, the charge and the heat */
	case _halo2_weapon_function_shot_charge_or_heat:
	{
		real candidate;

		for (i = 0; i < definition->barrels.count && i < WEAPON_HALO2_BARREL_SLOTS; i++)
			result = result > weapon->barrels[i].shot_output ? result : weapon->barrels[i].shot_output;
		for (i = 0; i < definition->triggers.count && i < WEAPON_HALO2_TRIGGER_SLOTS; i++)
		{
			struct weapon_trigger_definition_halo2 const *trigger =
				TAG_BLOCK_HALO2_GET(&definition->triggers, i, struct weapon_trigger_definition_halo2);

			if (!trigger)
				continue;
			if (trigger->charge_build_time > 0.0f)
			{
				candidate = weapon_halo2_trigger_charge_fraction(weapon, definition, (short)i) * trigger->charge_output_scale;
				result = result > candidate ? result : candidate;
			}
			if (weapon->triggers[i].state == _weapon_halo2_trigger_charged)
			{
				candidate = trigger->charge_output_scale + (1.0f - trigger->charge_output_scale) * weapon->charged_output_fraction;
				result = result > candidate ? result : candidate;
			}
		}
		candidate = weapon->heat * definition->heat_output_scale;
		if (!(result > candidate))
			result = candidate;
		break;
	}
	/* (K: the battery's number is the Xbox's shader input system_age) */
	case _halo2_shader_input_system_age:
		result = weapon->battery_used_fraction;
		break;
	case _halo2_weapon_function_heat:
		result = weapon->heat;
		break;
	case _halo2_animation_draw:
		if (weapon_halo2_held_in_hand(weapon_index))
			result = 1.0f;
		break;
	case _halo2_weapon_function_switch:
		result = weapon->switch_value;
		break;
	case _halo2_weapon_function_battery_ready:
		if (!weapon_halo2_held_in_hand(weapon_index) || (weapon->status_flags & (1U << _weapon_halo2_draw_delay_elapsed_bit)))
		{
			if (weapon->battery_used_fraction < 1.0f)
				result = 1.0f;
		}
		break;
	case _halo2_animation_overheated:
		if ((weapon->status_flags & (1U << _weapon_halo2_overheated_bit)) && definition->overheat_recovery_threshold != 1.0f)
		{
			result = (weapon->heat - definition->overheat_recovery_threshold) /
				(1.0f - definition->overheat_recovery_threshold);
		}
		break;
	case _halo2_unit_function_barrel_cycle:
		result = (real)weapon->barrel_cycle * (1.0f / WEAPON_HALO2_BYTE_SCALE);
		break;
	/* K: in multiplayer, an objective that is the assault bomb
	(game_engine_is_assault_bomb, assault_bomb_get_arming_progress): three
	indicators and the arming fraction */
	case _halo2_weapon_function_bomb_armed:
	case _halo2_weapon_function_bomb_arming:
	case _halo2_weapon_function_bomb_unarmed:
	case _halo2_weapon_function_bomb_arming_progress:
		result = 0.0f;
		if (main_halo2_current_game() && main_halo2_current_game()->options.game_mode == _main_halo2_game_mode_multiplayer &&
			weapon->objective_index != NONE && game_engine_halo2_is_assault_bomb(weapon_index))
		{
			real progress = game_engine_halo2_assault_bomb_arming_progress(weapon_index);

			if (kirk_name == _halo2_weapon_function_bomb_arming_progress)
				result = progress;
			else if (kirk_name == _halo2_weapon_function_bomb_unarmed)
				result = progress == 0.0f ? 1.0f : 0.0f;
			else if (kirk_name == _halo2_weapon_function_bomb_arming)
				result = progress > 0.0f && progress < 1.0f ? 1.0f : 0.0f;
			else
				result = progress == 1.0f ? 1.0f : 0.0f;
		}
		break;
	/* this barrel's level through the tick after the last shot */
	case _halo2_weapon_function_recent_fire_0:
	case _halo2_weapon_function_recent_fire_1:
		index = kirk_name == _halo2_weapon_function_recent_fire_0 ? 0 : 1;
		if (index < definition->barrels.count && index < WEAPON_HALO2_BARREL_SLOTS)
		{
			result = weapon->barrels[index].firing_level;
			if (object_functions_halo2_game_time() - weapon->last_shot_time > WEAPON_HALO2_RECENT_FIRE_TICKS)
				result = 0.0f;
		}
		break;
	case _halo2_weapon_function_charge_0:
	case _halo2_weapon_function_charge_1:
		index = kirk_name == _halo2_weapon_function_charge_0 ? 0 : 1;
		if (index < definition->triggers.count)
			result = weapon_halo2_trigger_charge_fraction(weapon, definition, (short)index);
		break;
	case _halo2_weapon_function_magazine_fraction_0:
	case _halo2_weapon_function_magazine_fraction_1:
		index = kirk_name == _halo2_weapon_function_magazine_fraction_0 ? 0 : 1;
		if (index < definition->magazines.count && index < WEAPON_HALO2_MAGAZINE_SLOTS)
		{
			struct weapon_magazine_definition_halo2 const *magazine =
				TAG_BLOCK_HALO2_GET(&definition->magazines, index, struct weapon_magazine_definition_halo2);

			if (magazine && magazine->rounds_loaded_maximum != 0)
				result = (real)weapon->magazines[index].rounds_loaded / (real)magazine->rounds_loaded_maximum;
		}
		break;
	case _halo2_weapon_function_firing_level_0:
	case _halo2_weapon_function_firing_level_1:
		index = kirk_name == _halo2_weapon_function_firing_level_0 ? 0 : 1;
		if (index < definition->barrels.count && index < WEAPON_HALO2_BARREL_SLOTS)
			result = weapon->barrels[index].firing_level;
		break;
	case _halo2_weapon_function_shot_pulse_0:
	case _halo2_weapon_function_shot_pulse_1:
		index = kirk_name == _halo2_weapon_function_shot_pulse_0 ? 0 : 1;
		if (index < definition->barrels.count && index < WEAPON_HALO2_BARREL_SLOTS)
			result = weapon->barrels[index].shot_pulse;
		break;
	case _halo2_weapon_function_primary_pressed:
		if (weapon->input_commands & WEAPON_HALO2_CONTROL_PRIMARY)
			result = 1.0f;
		break;
	case _halo2_weapon_function_secondary_pressed:
		if (weapon->input_commands & WEAPON_HALO2_CONTROL_SECONDARY)
			result = 1.0f;
		break;
	/* the ammunition display's digits */
	case _halo2_weapon_function_rounds_ones:
		if (definition->magazines.count > 0)
			result = (real)(weapon->magazines[0].rounds_loaded % WEAPON_HALO2_DISPLAY_RADIX) * WEAPON_HALO2_DIGIT_SCALE;
		break;
	case _halo2_weapon_function_rounds_tens:
		if (definition->magazines.count > 0)
		{
			result = (real)((weapon->magazines[0].rounds_loaded / WEAPON_HALO2_DISPLAY_RADIX) % WEAPON_HALO2_DISPLAY_RADIX) *
				WEAPON_HALO2_DIGIT_SCALE;
		}
		break;
	default:
		return FALSE;
	}
	*value = object_functions_halo2_pin(result);
	*active = *value > 0.0f;
	return TRUE;
}

typedef boolean (*object_halo2_query_function)(long object_index, long name, real *value, boolean *enabled);

/* K's type hierarchies (object_type_linking.cpp), base first: the types'
query_function_value slots that are here */
static short object_functions_halo2_hierarchy(
	short type,
	object_halo2_query_function queries[3])
{
	short count = 0;

	queries[count++] = object_halo2_query_function_value;
	switch (type)
	{
	case _object_halo2_biped:
		queries[count++] = unit_halo2_query_function_value;
		queries[count++] = biped_halo2_query_function_value;
		break;
	case _object_halo2_vehicle:
		/* (then K vehicle_query_function_value, not here) */
		queries[count++] = unit_halo2_query_function_value;
		break;
	case _object_halo2_weapon:
		/* (the item type answers none) */
		queries[count++] = weapon_halo2_query_function_value;
		break;
	case _object_halo2_projectile:
		queries[count++] = projectile_halo2_query_function_value;
		break;
	case _object_halo2_machine:
	case _object_halo2_control:
	case _object_halo2_light_fixture:
		/* K device_export_function (devices_halo2.c); (a machine's or
		crate's phantoms, K machine_query_function_value, aren't here) */
		queries[count++] = device_halo2_query_function_value;
		break;
	default:
		break;
	}
	return count;
}

static boolean object_halo2_has_interpolated_values(
	struct object_halo2 const *object)
{
	return (object->rigid_body_flags & (1U << _object_halo2_may_have_interpolated_values_bit)) != 0;
}

/* ---------- public code */

/* K object_dispatch_query_function_value (object_dispatch_sse.cpp @retail
0x108d90): the first type to know the name wins, even when it's off */
boolean object_halo2_dispatch_query_function_value(
	long object_index,
	long name,
	real *value,
	boolean *enabled)
{
	object_halo2_query_function queries[3];
	short count = object_functions_halo2_hierarchy(object_functions_halo2_type(object_index), queries), i;
	boolean found = FALSE;

	*value = 0.0f;
	*enabled = FALSE;
	if (!object_halo2_get(object_index))
		return FALSE;
	for (i = 0; !found && i < count; i++)
		found = queries[i](object_index, name, value, enabled);
	if (!found)
	{
		*value = 0.0f;
		*enabled = FALSE;
	}
	return found;
}

/* K object_function_evaluate (object_function_evaluate.cpp @retail
0xba8c0): the input through the curve (a periodic one times game time),
the scale, the threshold and the gate; 0 when off, else clamped */
boolean object_halo2_function_evaluate(
	struct object_function_definition_halo2 const *function,
	long object_index,
	real *function_value_out)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	boolean implicit_enable = !((function->flags >> _object_function_halo2_require_enabled_input_bit) & 1);
	boolean enabled = FALSE;
	real value = 0.0f;
	unsigned char const *curve = function->curve.address && function->curve.size > 0 ?
		(unsigned char const *)xbox_pointer(function->curve.address) : NULL;
	boolean periodic = curve && curve[0] == OBJECT_FUNCTION_HALO2_CURVE_PERIODIC;

	*function_value_out = 0.0f;
	if (!object)
		return FALSE;
	if (object_halo2_has_interpolated_values(object))
	{
		long blend_index;

		if (object_halo2_interpolated_value_get(object_index, function->input_name, function_value_out, &blend_index))
			return TRUE;
	}
	object_halo2_dispatch_query_function_value(object_index, function->input_name, &value, &enabled);
	/* with the implicit enable a curve that isn't periodic decides: on
	above zero */
	if ((enabled || implicit_enable) && !periodic)
	{
		if (function->flags & OBJECT_FUNCTION_HALO2_INVERT_INPUT)
			value = 1.0f - value;
		value = tag_function_halo2_evaluate(&function->curve, value, 1.0f);
		if (implicit_enable)
			enabled = value > 0.0f;
	}
	else if (periodic)
	{
		/* the input times a function of game time, offset (up to a
		second) by the object */
		real seconds = (real)object_functions_halo2_game_time() * object_functions_halo2_seconds_per_tick();

		if (function->flags & OBJECT_FUNCTION_HALO2_OFFSET_BY_OBJECT)
			seconds += object_functions_halo2_random(object_index);
		value *= tag_function_halo2_evaluate(&function->curve, seconds, 1.0f);
	}
	if (function->scale_name)
	{
		real scale;
		boolean scale_enabled = object_halo2_find_named_value(object_index, function->scale_name, &scale);

		value = scale * value;
		enabled = enabled && scale_enabled;
	}
	if (enabled && function->threshold > 0.0f)
		enabled = value > function->threshold;
	/* even a forced result passes the gate */
	if (function->flags & OBJECT_FUNCTION_HALO2_FORCE_ENABLED)
		enabled = TRUE;
	if (function->enable_name && enabled)
	{
		real ignored = 0.0f;
		boolean gate = FALSE;

		object_halo2_dispatch_query_function_value(object_index, function->enable_name, &ignored, &gate);
		if (!gate)
			enabled = FALSE;
	}
	*function_value_out = !enabled ? 0.0f : object_functions_halo2_pin(value);
	return enabled;
}

/* K object_find_named_value (object_function_lookup.cpp @retail 0xbab40):
a script's blend, the constants, the types, the definition's functions
(the last of the name wins), a variant child's parent */
boolean object_halo2_find_named_value(
	long object_index,
	long name,
	real *value)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	long kirk_name = string_id_halo2_to_kirk(name);
	boolean enabled = FALSE, found;
	long blend_index;

	*value = 0.0f;
	if (object && object_halo2_has_interpolated_values(object) &&
		object_halo2_interpolated_value_get(object_index, name, value, &blend_index))
	{
		return TRUE;
	}
	/* an empty name is the constant one too; zero is off */
	if (name == 0 || kirk_name == _halo2_object_function_one)
	{
		*value = 1.0f;
		return TRUE;
	}
	if (kirk_name == _halo2_object_function_zero)
		return FALSE;
	if (!object)
		return FALSE;
	found = object_halo2_dispatch_query_function_value(object_index, name, value, &enabled);
	if (!found)
	{
		struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
		long i;

		for (i = 0; definition && i < definition->functions.count; i++)
		{
			struct object_function_definition_halo2 const *function =
				TAG_BLOCK_HALO2_GET(&definition->functions, i, struct object_function_definition_halo2);

			if (function && function->output_name == name)
			{
				enabled = object_halo2_function_evaluate(function, object_index, value);
				found = TRUE;
			}
		}
		if (!found)
		{
			if ((object->object_flags & (1UL << _object_halo2_variant_child_bit)) && object->parent_index != NONE)
				return object_halo2_find_named_value(object->parent_index, name, value);
			*value = 0.0f;
			return FALSE;
		}
	}
	return enabled;
}

/* K object_apply_function_animations (object_transforms.cpp @retail
0xbd970): each of the state's graph's function animations with a value
name, on a channel of its own: the value picks the frame (0 the first, 1
the last), or weights the clip as it runs with game time (the object's
index keeps like objects out of step) */
void object_halo2_apply_function_animations(
	long object_index,
	struct animation_state_halo2 *state,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *orientations)
{
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(state->graph_tag_index);
	long index;

	for (index = 0; graph && index < graph->function_animations.count; index++)
	{
		struct animation_function_halo2 const *entry =
			TAG_BLOCK_HALO2_GET(&graph->function_animations, index, struct animation_function_halo2);
		struct animation_channel_halo2 channel;
		struct animation_halo2 *animation;
		real value;

		if (!entry || !entry->value_name || state->graph_tag_index == NONE)
			continue;
		memset(&channel, 0, sizeof(channel));
		channel.graph_tag_index = NONE;
		channel.animation_id.index = NONE;
		if (!animation_state_halo2_channel_play(state, &channel, entry->animation,
			ANIMATION_CHANNEL_HALO2_USUAL_FLAGS | ANIMATION_CHANNEL_HALO2_INTERPOLATES_FLAG))
		{
			continue;
		}
		/* (K reads the clip's frames without a check) */
		animation = animation_channel_halo2_get_clip(&channel);
		if (!animation)
			continue;
		object_halo2_find_named_value(object_index, entry->value_name, &value);
		object_functions_halo2_trace.function_animations++;
		if (entry->kind == _function_animation_halo2_value_picks_frame)
		{
			animation_channel_halo2_set_frame_position(&channel, (real)(animation->frame_count - 1) * value);
			animation_channel_halo2_sample(&channel, 1.0f, node_mask, node_count, orientations);
		}
		else if (entry->kind == _function_animation_halo2_value_is_weight)
		{
			real frame = (real)fmod((real)(unsigned long)((unsigned long)object_functions_halo2_game_time() + (unsigned long)object_index) *
				object_functions_halo2_seconds_per_tick() * OBJECT_FUNCTION_ANIMATION_HALO2_RATE, (real)animation->frame_count);

			animation_channel_halo2_set_frame_position(&channel, frame);
			animation_channel_halo2_sample(&channel, value, node_mask, node_count, orientations);
		}
	}
}

/* K object_interpolated_value_get (object_interpolated_values.cpp
@retail 0x10aac0): a finished blend keeps its final value */
boolean object_halo2_interpolated_value_get(
	long object_index,
	long name,
	real *value,
	long *blend_index)
{
	struct object_halo2_interpolated_values *values = object_halo2_interpolated_values();
	long i;

	*blend_index = NONE;
	if (object_index == NONE || !values)
		return FALSE;
	for (i = 0; i < OBJECT_HALO2_INTERPOLATED_VALUE_COUNT; i++)
	{
		if (values->object_indices[i] == object_index && values->entries[i].name == name)
		{
			struct object_halo2_interpolated_value const *entry = &values->entries[i];
			long elapsed = object_functions_halo2_game_time() - entry->start_time;

			if (elapsed < entry->duration && entry->duration)
				*value = (real)elapsed / (real)entry->duration * (entry->final_value - entry->initial_value) + entry->initial_value;
			else
				*value = entry->final_value;
			*blend_index = i;
			return TRUE;
		}
	}
	return FALSE;
}

/* K object_interpolated_value_start (@retail 0x10ab80): from the current
value (a new name starts at the target) over frames at 30 a second; the
first free entry or the oldest */
void object_halo2_interpolated_value_start(
	long object_index,
	long name,
	real target,
	real frames)
{
	struct object_halo2_interpolated_values *values = object_halo2_interpolated_values();
	struct main_halo2_game_time const *time = main_halo2_game_time();
	struct object_halo2 *object = object_halo2_get(object_index);
	real seconds = frames * (1.0f / OBJECT_HALO2_SCRIPT_FRAMES_PER_SECOND);
	long index = NONE, i;
	real current, initial;

	if (object_index == NONE || !name || name == NONE || !values || !object || !time)
		return;
	initial = object_halo2_interpolated_value_get(object_index, name, &current, &index) ? current : target;
	if (index == NONE)
	{
		long oldest_index = NONE, oldest_time = OBJECT_HALO2_LATEST_BLEND_START_TICK;

		for (i = 0; i < OBJECT_HALO2_INTERPOLATED_VALUE_COUNT; i++)
		{
			if (values->object_indices[i] == NONE)
			{
				index = i;
				break;
			}
			if (values->entries[i].start_time < oldest_time)
			{
				oldest_time = values->entries[i].start_time;
				oldest_index = i;
			}
		}
		if (index == NONE)
			index = oldest_index;
	}
	if (index == NONE)
		return;
	values->object_indices[index] = object_index;
	values->entries[index].name = name;
	values->entries[index].initial_value = initial;
	values->entries[index].final_value = target;
	values->entries[index].start_time = time->game_time;
	/* (K rounds by the FPU's mode: to nearest) */
	values->entries[index].duration = lrintf((real)time->ticks_per_second * (0.0f > seconds ? 0.0f : seconds));
	object->rigid_body_flags |= (unsigned short)(1U << _object_halo2_may_have_interpolated_values_bit);
}

/* K object_interpolated_value_clear (object_value_fades.cpp @retail
0x10aca0) */
void object_halo2_interpolated_value_clear(
	long object_index,
	long name)
{
	struct object_halo2_interpolated_values *values = object_halo2_interpolated_values();
	long i;

	if (object_index == NONE || !name || name == NONE || !values)
		return;
	for (i = 0; i < OBJECT_HALO2_INTERPOLATED_VALUE_COUNT; i++)
	{
		if (values->object_indices[i] == object_index && values->entries[i].name == name)
			values->object_indices[i] = NONE;
	}
}

/* K object_interpolated_values_clear_all (@retail 0x10ace0): also when the
object is deleted */
void object_halo2_interpolated_values_clear_all(
	long object_index)
{
	struct object_halo2_interpolated_values *values = object_halo2_interpolated_values();
	struct object_halo2 *object = object_halo2_get(object_index);
	long i;

	if (object_index == NONE || !object || !object_halo2_has_interpolated_values(object))
		return;
	for (i = 0; values && i < OBJECT_HALO2_INTERPOLATED_VALUE_COUNT; i++)
	{
		if (values->object_indices[i] == object_index)
			values->object_indices[i] = NONE;
	}
	object->rigid_body_flags &= (unsigned short)~(1U << _object_halo2_may_have_interpolated_values_bit);
}

/* K object_interpolated_values_open (object_interpolated_values_setup.cpp
@retail 0x10a9e0) */
void object_halo2_interpolated_values_open(
	void)
{
	struct object_halo2_interpolated_values *values = object_halo2_interpolated_values();
	long i;

	if (!values)
		return;
	for (i = 0; i < OBJECT_HALO2_INTERPOLATED_VALUE_COUNT; i++)
		values->object_indices[i] = NONE;
	((unsigned char *)values)[OBJECT_HALO2_INTERPOLATED_VALUES_MAP_ACTIVE_OFFSET] = TRUE;
}

/* K object_interpolated_values_close (@retail 0x10aab0) */
void object_halo2_interpolated_values_close(
	void)
{
	struct object_halo2_interpolated_values *values = object_halo2_interpolated_values();

	if (values)
		((unsigned char *)values)[OBJECT_HALO2_INTERPOLATED_VALUES_MAP_ACTIVE_OFFSET] = FALSE;
}

/* ---------- the scripts' functions (K hs_game_evaluators.cpp) */

/* K hs_object_set_global_value (@retail 0x2a16b0) [59]: one of the four
shared values, pinned to 0..1 (K object_globals_set_function_value) */
static void hs_halo2_object_set_global_value(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		unsigned char *globals = object_functions_halo2_object_globals();
		long index = arguments[0].long_integer;

		if (globals && index >= 0 && index < OBJECT_GLOBALS_HALO2_FUNCTION_VALUE_COUNT)
			((real *)(globals + OBJECT_GLOBALS_HALO2_FUNCTION_VALUES_OFFSET))[index] = object_functions_halo2_pin(arguments[1].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_object_blend_named_value (@retail 0x2a1720) [60] */
static void hs_halo2_object_blend_named_value(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		object_halo2_interpolated_value_start(arguments[0].long_integer, arguments[1].long_integer, arguments[2].real,
			arguments[3].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_object_clear_named_value (@retail 0x2a1770) [61] */
static void hs_halo2_object_clear_named_value(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		object_halo2_interpolated_value_clear(arguments[0].long_integer, arguments[1].long_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* K hs_object_clear_all_values (@retail 0x2a17c0) [62] */
static void hs_halo2_object_clear_all_values(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		object_halo2_interpolated_values_clear_all(arguments[0].long_integer);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

struct hs_halo2_evaluator_name const hs_halo2_object_evaluators[] =
{
	{ "hs_object_set_global_value", hs_halo2_object_set_global_value },
	{ "hs_object_blend_named_value", hs_halo2_object_blend_named_value },
	{ "hs_object_clear_named_value", hs_halo2_object_clear_named_value },
	{ "hs_object_clear_all_values", hs_halo2_object_clear_all_values },
};
long const hs_halo2_object_evaluator_count = (long)NUMBEROF(hs_halo2_object_evaluators);

/* ---------- the trace (ours) */

static void object_functions_halo2_trace_line(
	char const *line)
{
	char const *text;

	for (text = line; *text; text++)
	{
		object_functions_halo2_trace.hash ^= (unsigned char)*text;
		object_functions_halo2_trace.hash = (object_functions_halo2_trace.hash * 16777619UL) & 0xFFFFFFFFUL;
	}
	object_functions_halo2_trace.lines++;
	if (object_functions_halo2_trace.file)
		fputs(line, object_functions_halo2_trace.file);
}

void object_functions_halo2_trace_open(
	void)
{
	char const *path = getenv("HALO_H2_ENGINE_FUNCTION_TRACE");

	object_functions_halo2_trace_close();
	object_functions_halo2_trace.hash = 2166136261UL;
	object_functions_halo2_trace.lines = 0;
	object_functions_halo2_trace.function_animations = 0;
	object_functions_halo2_trace.on = path && *path;
	if (object_functions_halo2_trace.on)
		object_functions_halo2_trace.file = platform_host_fopen(path, "w");
}

/* a line per unit and weapon: each definition function's output (the
map's string id) as find_named_value gives it, barrel spin, and what they
read */
void object_functions_halo2_trace_tick(
	void)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	long game_time = object_functions_halo2_game_time();
	long index;

	if (!object_functions_halo2_trace.on || !headers || !headers->valid)
		return;
	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		short type = object_functions_halo2_type(index);
		struct object_halo2 const *object = object_halo2_get(index);
		struct object_definition_halo2 const *definition;
		char line[1024];
		size_t used;
		real value;
		boolean on;
		long i;

		if (!object || (type != _object_halo2_biped && type != _object_halo2_vehicle && type != _object_halo2_weapon))
			continue;
		definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
		on = object_halo2_find_named_value(index, string_id_halo2_resolve(_halo2_unit_function_barrel_cycle), &value);
		used = (size_t)snprintf(line, sizeof(line), "%ld object %ld type %d tag %lx barrel_spin %.6f %d", game_time, index & 0xFFFF,
			(int)type, (unsigned long)(object->definition_index & 0xFFFF), value, (int)on);
		if (type == _object_halo2_weapon)
		{
			struct weapon_halo2 const *weapon = weapon_halo2_get(index);

			if (weapon && used < sizeof(line))
			{
				used += (size_t)snprintf(line + used, sizeof(line) - used, " cycle %d rounds %d heat %.6f", (int)weapon->barrel_cycle,
					(int)weapon->magazines[0].rounds_loaded, weapon->heat);
			}
		}
		else if (used < sizeof(line))
		{
			used += (size_t)snprintf(line + used, sizeof(line) - used, " shield %.6f recent %.6f body %.6f", object->shield_vitality,
				object->recent_shield_damage, object->body_vitality);
		}
		for (i = 0; definition && i < definition->functions.count && used < sizeof(line); i++)
		{
			struct object_function_definition_halo2 const *function =
				TAG_BLOCK_HALO2_GET(&definition->functions, i, struct object_function_definition_halo2);

			if (!function)
				continue;
			on = object_halo2_find_named_value(index, function->output_name, &value);
			used += (size_t)snprintf(line + used, sizeof(line) - used, " %lx=%.6f/%d", (unsigned long)function->output_name,
				value, (int)on);
		}
		if (used < sizeof(line) - 1)
		{
			line[used++] = '\n';
			line[used] = 0;
		}
		else
		{
			line[sizeof(line) - 2] = '\n';
		}
		object_functions_halo2_trace_line(line);
	}
}

long object_functions_halo2_function_animation_count(
	void)
{
	return object_functions_halo2_trace.function_animations;
}

unsigned long object_functions_halo2_trace_digest(
	long *lines)
{
	if (lines)
		*lines = object_functions_halo2_trace.lines;
	return object_functions_halo2_trace.hash;
}

void object_functions_halo2_trace_close(
	void)
{
	if (object_functions_halo2_trace.file)
		fclose(object_functions_halo2_trace.file);
	object_functions_halo2_trace.file = NULL;
	object_functions_halo2_trace.on = FALSE;
}

#endif
