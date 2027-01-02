/*
UNIT_ANIMATION_HALO2.C

Halo 2's unit animation control (unit_animation_halo2.h). Each function
cites its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled,
commit 3768648, GPL-3.0-or-later); where Kirk calls a system that isn't
here yet, the comment says so. The trace at the end is ours.

Kirk's lists of sets (which may repeat, which may give way) are his switch
statements on his string id constants: a set is turned back into Kirk's
constant (string_id_halo2_to_kirk) so the same switch works on MCC maps.
Kirk's _animation_suppress_fall_dialogue (0xe0000c3) is left out of them:
its length byte (14) isn't its index's string's ("board", 5, which is
_animation_board 0x50000c3), so no map's id equals it and the Xbox never
takes those cases.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

/* ---------- headers */

#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "main/main_halo2.h"
#include "units/unit_animation_halo2.h"
#include "units/units_halo2.h"
#include "units/bipeds_halo2.h"
#include "items/weapons_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "objects/object_markers_halo2.h"
#include "animations/animation_graph_halo2.h"
#include "../../port/common/halo2/render/render_definitions_halo2.h"
#include "animations/animation_codecs_halo2.h"
#include "cache/cache_files_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

FILE *platform_host_fopen(char const *path, char const *mode);

/* ---------- constants */

/* K k_animation_interrupt_event: 1 << _animation_event_interrupt (4) in triggered_events */
#define UNIT_ANIMATION_HALO2_INTERRUPT_EVENT (1 << 4)
/* K unit_animation_control.h k_action_blend_seconds, unit_animation_control.cpp
k_animation_half_blend_seconds, k_full_aim_weight; K k_real_epsilon */
#define UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS 0.267f
#define UNIT_ANIMATION_HALO2_HALF_BLEND_SECONDS 0.1335f
#define UNIT_ANIMATION_HALO2_FULL_AIM_WEIGHT 0.9999f
#define UNIT_ANIMATION_HALO2_REAL_EPSILON 0.0001f
/* K k_ride_overlay_midpoint (unit_animation_control.cpp) */
#define UNIT_ANIMATION_HALO2_RIDE_OVERLAY_MIDPOINT 0.5f

enum
{
	/* K unit_animation_control.h: the unit definition's flags */
	_unit_animation_halo2_skip_aim_update_bit = 10,
	_unit_animation_halo2_skip_control_update_bit = 11,
	/* K animation_graph_lookups.h: a clip's playback flags */
	_unit_animation_halo2_disable_aim_bit = 4,
	_unit_animation_halo2_disable_look_bit = 5
};

/* ---------- private code */

#define UNIT_ANIMATION_HALO2_ID(name) string_id_halo2_resolve(_halo2##name)

/* K's UNIT_ANIMATION_STATE and UNIT_ANIMATION_CONTROL */
static struct animation_state_halo2 *unit_animation_halo2_state(
	long unit_index)
{
	return animation_state_halo2_get(unit_index);
}

/* K unit_animation_is_seat_entry (unit_seat_entry_animation.cpp @retail
0xc7070): the current set is one of the seat entries (K
g_unit_seat_entry_animation_table) */
boolean unit_animation_halo2_is_seat_entry(
	long unit_index)
{
	struct animation_state_halo2 const *state = unit_animation_halo2_state(unit_index);
	long i;

	if (!state)
		return FALSE;
	for (i = 0; i < UNIT_ANIMATION_HALO2_SEAT_ENTRY_COUNT; i++)
	{
		if (unit_animation_halo2_seat_entry_name(i) == state->current.set)
			return TRUE;
	}
	return FALSE;
}

long unit_animation_halo2_seat_entry_name(
	long index)
{
	switch (index)
	{
	case 0: return UNIT_ANIMATION_HALO2_ID(_animation_enter);
	case 1: return UNIT_ANIMATION_HALO2_ID(_animation_seat_entry_1);
	case 2: return UNIT_ANIMATION_HALO2_ID(_animation_seat_entry_2);
	case 3: return UNIT_ANIMATION_HALO2_ID(_animation_seat_entry_3);
	case 4: return UNIT_ANIMATION_HALO2_ID(_animation_seat_entry_4);
	}
	return NONE;
}

/* K unit_animation_get_start_matrix (unit_animation_access.cpp @retail
0x10f9b0): the root's matrix at the start of the mode and set's clip (the
default weapon class with use_default_weapon_class, else the unit's;
the default weapon type); FALSE without one */
boolean unit_animation_halo2_get_start_matrix(
	long unit_index,
	long mode,
	long set,
	long lookup_flags,
	real_matrix4x3 *matrix,
	boolean use_default_weapon_class)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_names_halo2 names, found;
	struct animation_in_graph_halo2 animation_id;

	if (!state)
		return FALSE;
	animation_id.graph_index = NONE;
	animation_id.index = NONE;
	animation_state_halo2_animation_lookup(state, &names, &found, mode,
		use_default_weapon_class ? UNIT_ANIMATION_HALO2_ID(_string_id_default) : UNIT_ANIMATION_HALO2_ID(_string_id_current),
		UNIT_ANIMATION_HALO2_ID(_string_id_default), set, lookup_flags, &animation_id);
	if (animation_id.index == NONE)
		return FALSE;
	animation_state_halo2_animation_matrix_get(state, animation_id, 0.0f, matrix);
	return TRUE;
}

static void unit_animation_halo2_start_default_overlay(long unit_index);

/* K unit_animation_state_finished (unit_animation_access.cpp @retail 0x10ee20) */
static boolean unit_animation_halo2_state_finished(
	struct animation_state_halo2 const *state)
{
	struct animation_channel_halo2 const *transition = &state->channels[_animation_state_halo2_channel_transition];
	struct animation_channel_halo2 const *base = &state->channels[_animation_state_halo2_channel_base];

	if (state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG)
		return TRUE;
	if (animation_channel_halo2_valid(transition))
		return animation_channel_halo2_is_stopped(transition);
	if (animation_channel_halo2_valid(base))
		return animation_channel_halo2_is_stopped(base);
	return FALSE;
}

/* K unit_animation_state_can_repeat (unit_animation_control.cpp @retail 0x111010) */
static boolean unit_animation_halo2_state_can_repeat(
	long unit_index)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);

	if (unit_animation_halo2_is_seat_entry(unit_index))
		return FALSE;
	switch (string_id_halo2_to_kirk(state->current.set))
	{
	case _halo2_animation_exit:
	case _halo2_animation_gesture_immediate_8:
	case _halo2_animation_gesture_directed_9:
	case _halo2_animation_melee:
	case _halo2_animation_draw:
	case _halo2_animation_board:
	case _halo2_animation_gesture_immediate_2:
	case _halo2_animation_gesture_directed_5:
	case _halo2_animation_gesture_directed_6:
	case _halo2_animation_gesture_directed_7:
	case _halo2_animation_random_idle:
	case _halo2_animation_hard_flinch:
	case _halo2_animation_enter_vertical:
	case _halo2_animation_exit_vertical:
	case _halo2_animation_plant_weapon:
	case _halo2_animation_play_once:
	case _halo2_animation_flinch:
	case _halo2_animation_takeoff:
	case _halo2_animation_gesture_directed_10:
	case _halo2_animation_eject:
	case _halo2_animation_squad_spawn:
	case _halo2_animation_gesture_immediate_11:
	case _halo2_animation_turn_left:
	case _halo2_animation_dive_back:
	case _halo2_animation_dive_left:
	case _halo2_animation_landing_0:
	case _halo2_animation_landing_1:
	case _halo2_animation_turn_right:
	case _halo2_animation_dive_forward:
	case _halo2_animation_dive_right:
	case _halo2_animation_evade_left:
	case _halo2_animation_prepare_jump:
	case _halo2_animation_melee_rising:
	case _halo2_animation_smash_ahead_or_left:
	case _halo2_animation_melee_variant_1:
	case _halo2_animation_gesture_other:
	case _halo2_animation_evade_right:
	case _halo2_animation_smash_right:
	case _halo2_animation_lunge_strike:
	case _halo2_animation_melee_first:
	case _halo2_animation_melee_second:
	case _halo2_animation_melee_third:
	case _halo2_animation_melee_flurry:
	case _halo2_animation_melee_variant_3:
	case _halo2_animation_throw_grenade:
	case _halo2_animation_surprise_rear:
	case _halo2_animation_smash_other:
	case _halo2_animation_surprise_front:
	case _halo2_animation_melee_airborne:
	case _halo2_animation_revival_end_alternate:
	case _halo2_animation_scripted:
	case _halo2_animation_melee_variant_2:
	case _halo2_animation_revival_release:
	case _halo2_animation_throw_grenade_alternate:
	case _halo2_animation_melee_after_first:
	case _halo2_animation_melee_after_second:
	case _halo2_animation_airborne_lunge_strike:
		return FALSE;
	}
	return TRUE;
}

/* K the sets that a requested idle, move, turn or landing may always
interrupt (unit_animation_can_change_to's overlay lists) */
static boolean unit_animation_halo2_request_always_allowed(
	long requested)
{
	switch (requested)
	{
	case _halo2_animation_idle:
	case _halo2_animation_hard_flinch:
	case _halo2_animation_turn_left:
	case _halo2_animation_move_back:
	case _halo2_animation_move_left:
	case _halo2_animation_landing_0:
	case _halo2_animation_landing_1:
	case _halo2_animation_landing_attack:
	case _halo2_animation_turn_right:
	case _halo2_animation_move_forward:
	case _halo2_animation_move_right:
		return TRUE;
	}
	return FALSE;
}

/* K unit_animation_can_change_to (unit_animation_control.cpp @retail 0x1103a0) */
static boolean unit_animation_halo2_can_change_to(
	long unit_index,
	long requested_set,
	boolean allow_idle)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	long requested = string_id_halo2_to_kirk(requested_set);
	boolean result = TRUE, weapons_ready = FALSE, interruptible = FALSE, overlay_interruptible = FALSE;

	/* a player's busy weapons can hold the next action */
	if (unit->controlling_player != NONE)
	{
		long primary = unit->primary_weapon_slot == NONE ? NONE : unit->weapon_object_indices[unit->primary_weapon_slot];
		long offhand = unit->secondary_weapon_slot == NONE ? NONE : unit->weapon_object_indices[unit->secondary_weapon_slot];
		struct weapon_halo2 *weapon;

		if (primary != NONE && (weapon = weapon_halo2_get(primary)) != NULL)
			weapons_ready = weapon->state_ticks <= 0;
		if (offhand != NONE && (weapon = weapon_halo2_get(offhand)) != NULL && weapon->state_ticks > 0)
			weapons_ready = FALSE;
		if (state->channels[_animation_state_halo2_channel_base].triggered_events & UNIT_ANIMATION_HALO2_INTERRUPT_EVENT)
			interruptible = TRUE;
	}
	if (unit_animation_halo2_is_seat_entry(unit_index))
	{
		result = interruptible;
	}
	else
	{
		switch (string_id_halo2_to_kirk(state->current.set))
		{
		case _halo2_animation_exit:
		case _halo2_animation_scripted:
			result = interruptible;
			break;
		case _halo2_animation_gesture_immediate_8:
		case _halo2_animation_gesture_directed_9:
		case _halo2_animation_gesture_immediate_2:
		case _halo2_animation_gesture_directed_5:
		case _halo2_animation_gesture_directed_6:
		case _halo2_animation_gesture_directed_7:
		case _halo2_animation_random_idle:
		case _halo2_animation_flinch:
		case _halo2_animation_takeoff:
		case _halo2_animation_gesture_directed_10:
		case _halo2_animation_gesture_immediate_11:
		case _halo2_animation_prepare_jump:
		case _halo2_animation_smash_ahead_or_left:
		case _halo2_animation_gesture_other:
		case _halo2_animation_smash_right:
		case _halo2_animation_throw_grenade:
		case _halo2_animation_surprise_rear:
		case _halo2_animation_smash_other:
		case _halo2_animation_surprise_front:
			case _halo2_animation_throw_grenade_alternate:
			if (requested != _halo2_animation_hard_flinch)
				result = interruptible;
			break;
		case _halo2_animation_melee:
		case _halo2_animation_draw:
		case _halo2_animation_melee_rising:
		case _halo2_animation_melee_variant_1:
		case _halo2_animation_lunge_strike:
		case _halo2_animation_melee_first:
		case _halo2_animation_melee_second:
		case _halo2_animation_melee_third:
		case _halo2_animation_melee_flurry:
		case _halo2_animation_melee_variant_3:
		case _halo2_animation_melee_airborne:
		case _halo2_animation_melee_variant_2:
		case _halo2_animation_melee_after_first:
		case _halo2_animation_melee_after_second:
		case _halo2_animation_airborne_lunge_strike:
			result = weapons_ready;
			break;
		case _halo2_animation_board:
		case _halo2_animation_eject:
			result = interruptible;
			break;
		case _halo2_animation_hard_flinch:
			switch (requested)
			{
			case _halo2_animation_indexed_death:
			case _halo2_animation_indexed_death_over_threshold:
			case _halo2_animation_landing_0:
			case _halo2_animation_landing_1:
			case _halo2_animation_landing_attack:
			case _halo2_animation_death_grounded:
			case _halo2_animation_death_airborne:
				result = TRUE;
				break;
			default:
				result = interruptible;
				break;
			}
			break;
		case _halo2_animation_indexed_death:
		case _halo2_animation_indexed_death_over_threshold:
		case _halo2_animation_death_grounded:
		case _halo2_animation_death_airborne:
			result = requested == _halo2_animation_death_grounded || requested == _halo2_animation_death_airborne ? TRUE :
				interruptible;
			break;
		case _halo2_animation_enter_vertical:
		case _halo2_animation_exit_vertical:
		case _halo2_animation_plant_weapon:
		case _halo2_animation_dive_back:
		case _halo2_animation_dive_left:
		case _halo2_animation_landing_attack:
		case _halo2_animation_dive_forward:
		case _halo2_animation_dive_right:
		case _halo2_animation_evade_left:
		case _halo2_animation_evade_right:
			result = interruptible;
			break;
		case _halo2_animation_open:
		case _halo2_animation_close:
		case _halo2_animation_squad_spawn:
		case _halo2_animation_turn_left:
		case _halo2_animation_turn_right:
			if (requested == _halo2_animation_idle)
				result = allow_idle;
			break;
		case _halo2_animation_move_up:
		case _halo2_animation_move_down:
		case _halo2_animation_revival_hold_1:
		case _halo2_animation_revival_hold_0:
		case _halo2_animation_revival_end_alternate:
		case _halo2_animation_revival_release:
			result = FALSE;
			break;
		}
	}
	/* an action overlay playing a smash, melee or grenade lets only these
	sets through (the action channel stays empty until the unit's actions
	come, so this passes through) */
	if (unit->controlling_player != NONE &&
		(control->channels[0].triggered_events & UNIT_ANIMATION_HALO2_INTERRUPT_EVENT))
	{
		overlay_interruptible = TRUE;
	}
	switch (string_id_halo2_to_kirk(control->channels[0].set_id))
	{
	case _halo2_animation_smash_ahead_or_left:
	case _halo2_animation_smash_right:
	case _halo2_animation_smash_other:
		result = unit_animation_halo2_request_always_allowed(requested) ? TRUE : overlay_interruptible;
		break;
	case _halo2_animation_melee:
	case _halo2_animation_melee_rising:
	case _halo2_animation_melee_variant_1:
	case _halo2_animation_lunge_strike:
	case _halo2_animation_melee_first:
	case _halo2_animation_melee_second:
	case _halo2_animation_melee_third:
	case _halo2_animation_melee_flurry:
	case _halo2_animation_melee_variant_3:
	case _halo2_animation_throw_grenade:
	case _halo2_animation_melee_airborne:
	case _halo2_animation_melee_variant_2:
	case _halo2_animation_throw_grenade_alternate:
	case _halo2_animation_melee_after_first:
	case _halo2_animation_melee_after_second:
	case _halo2_animation_airborne_lunge_strike:
		result = unit_animation_halo2_request_always_allowed(requested) ? TRUE : weapons_ready;
		break;
	}
	return result;
}

/* K unit_animation_mode_from_stance (unit_animation_access.cpp @retail 0x10eef0) */
long unit_animation_halo2_mode_from_stance(
	long unit_index,
	boolean crouched,
	boolean no_request)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	long mode = UNIT_ANIMATION_HALO2_ID(_string_id_current);

	switch (string_id_halo2_to_kirk(unit->stance_name))
	{
	case _halo2_animation_mode_vertical:
	case _halo2_animation_mode_retreat:
	case _halo2_unit_mode_ignores_facing:
	case _halo2_animation_flinch:
	case _halo2_unit_mode_skip_idle_turn:
	case _halo2_animation_mode_impulse_reaction:
		mode = unit->stance_name;
		break;
	case _halo2_animation_mode_after_script:
		mode = crouched ? UNIT_ANIMATION_HALO2_ID(_animation_mode_crouched) : unit->stance_name;
		break;
	case _halo2_animation_mode_default:
		/* K adds one for the crouched mode, which follows the default in
		the Xbox's string table; MCC's table is renumbered, so by name */
		mode = crouched ? UNIT_ANIMATION_HALO2_ID(_animation_mode_crouched) : unit->stance_name;
		break;
	}
	/* a change from a known mode waits four requests (K preloads the new
	mode's resources meanwhile: the cache reads them when wanted) */
	if (mode != UNIT_ANIMATION_HALO2_ID(_string_id_current) && mode != UNIT_ANIMATION_HALO2_ID(_animation_mode_vertical) &&
		!no_request)
	{
		long current_mode, current_set;

		if (unit_animation_halo2_get_current_names(unit_index, &current_mode, &current_set) && current_mode != mode)
		{
			if (--control->stance_request_delay < 0)
				control->stance_request_delay = UNIT_ANIMATION_HALO2_STANCE_PRELOAD_REQUESTS;
			else
				mode = current_mode;
		}
	}
	return mode;
}

/* K mirrored_name_get (unit_animation_control.cpp, g_unit_animation_mirror_table) */
static long unit_animation_halo2_mirrored_name(
	long set)
{
	switch (string_id_halo2_to_kirk(set))
	{
	case _halo2_animation_move_forward:
		return UNIT_ANIMATION_HALO2_ID(_animation_move_back);
	case _halo2_animation_move_back:
		return UNIT_ANIMATION_HALO2_ID(_animation_move_forward);
	case _halo2_animation_move_left:
		return UNIT_ANIMATION_HALO2_ID(_animation_move_right);
	case _halo2_animation_move_right:
		return UNIT_ANIMATION_HALO2_ID(_animation_move_left);
	}
	return NONE;
}

/* K overlay_channel_clear_animation and overlay_channel_reset_playback
(unit_animation_layers.cpp) */
static void unit_animation_halo2_overlay_channel_reset(
	struct animation_channel_halo2 *channel)
{
	animation_channel_halo2_reset(channel);
}

/* K unit_animation_overlay_channels_reset (unit_animation_layers.cpp @retail 0x10f040) */
static void unit_animation_halo2_overlay_channels_reset(
	struct unit_animation_control_halo2 *control)
{
	long i;

	control->offhand_weapon_type = NONE;
	control->saved_primary_weapon_class = NONE;
	for (i = 0; i < UNIT_ANIMATION_HALO2_OVERLAY_CHANNEL_COUNT; i++)
		unit_animation_halo2_overlay_channel_reset(&control->channels[i]);
	control->stance_request_delay = 0;
	for (i = 0; i < UNIT_ANIMATION_HALO2_CACHED_POSE_COUNT; i++)
	{
		control->cached_animations[i].graph_index = NONE;
		control->cached_animations[i].index = NONE;
	}
	for (i = 0; i < UNIT_ANIMATION_HALO2_RIDE_OVERLAY_COUNT; i++)
	{
		control->ride_overlays[i].graph_index = NONE;
		control->ride_overlays[i].index = NONE;
	}
	control->flags &= (unsigned short)~UNIT_ANIMATION_HALO2_HAS_RIDE_OVERLAYS_FLAG;
}

/* K animation_channel_running (unit_animation_control.cpp): it plays and is
neither paused nor ended */
static boolean unit_animation_halo2_channel_running(
	struct animation_channel_halo2 const *channel)
{
	return (channel->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) &&
		!(channel->status_flags & (ANIMATION_CHANNEL_HALO2_IS_PAUSED_FLAG | ANIMATION_CHANNEL_HALO2_HAS_ENDED_FLAG));
}

/* K unit_animation_keeps_overlays_at_end (@retail 0x110fc0): the first
action overlay charges or overheats, which keeps either overlay at its end */
static boolean unit_animation_halo2_keeps_overlays_at_end(
	struct unit_animation_control_halo2 const *control)
{
	long set = control->channels[_unit_animation_halo2_action_channel].set_id;

	return set == UNIT_ANIMATION_HALO2_ID(_animation_charge_0) || set == UNIT_ANIMATION_HALO2_ID(_animation_charge_1) ||
		set == UNIT_ANIMATION_HALO2_ID(_animation_overheated) ||
		set == UNIT_ANIMATION_HALO2_ID(_animation_offhand_overheated);
}

/* K unit_animation_allows_layer (@retail 0x111590): FALSE when the base clip
or the action overlay disables the layer (bit of the playback flags, read
as a word) */
static boolean unit_animation_halo2_allows_layer(
	long unit_index,
	long bit)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_halo2 *animation;
	boolean result = TRUE;

	if (!state || !control)
		return TRUE;
	if (state->channels[_animation_state_halo2_channel_base].animation_id.index != NONE &&
		(animation = animation_channel_halo2_get_clip(&state->channels[_animation_state_halo2_channel_base])) &&
		((1 << bit) & (animation->playback_flags | (animation->unknown19[0] << 8))))
	{
		result = FALSE;
	}
	if (control->channels[0].animation_id.index != NONE && (animation = animation_channel_halo2_get_clip(&control->channels[0])) &&
		((1 << bit) & (animation->playback_flags | (animation->unknown19[0] << 8))))
	{
		return FALSE;
	}
	return result;
}

/* K unit_animation_layer_weights_advance (@retail 0x113910) */
static boolean unit_animation_halo2_layer_weights_advance(
	struct unit_animation_control_halo2 *control)
{
	boolean result = animation_blend_counter_halo2_advance(&control->fades[_unit_animation_halo2_fade_weapon_grip]);

	result |= animation_blend_counter_halo2_advance(&control->fades[_unit_animation_halo2_fade_parent_hold]);
	result |= animation_blend_counter_halo2_advance(&control->fades[_unit_animation_halo2_fade_weapon_lowering]);
	result |= animation_blend_counter_halo2_advance(&control->fades[_unit_animation_halo2_fade_look]);
	result |= animation_blend_counter_halo2_advance(&control->fades[_unit_animation_halo2_fade_aim]);
	return result;
}

/* K unit_aim_fade_set_active: in over 0.267 seconds, out over half that */
static void unit_animation_halo2_aim_fade_set_active(
	struct animation_blend_counter_halo2 *fade,
	boolean active)
{
	animation_blend_counter_halo2_set(fade, active,
		active ? UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS : UNIT_ANIMATION_HALO2_HALF_BLEND_SECONDS);
}

/* K aim_overlay_get_angle_limits: right, left, down, up in radians */
static void unit_animation_halo2_aim_limits(
	struct animation_blend_screen_halo2 const *screen,
	real *bounds)
{
	bounds[_unit_animation_halo2_aim_limit_right] = 0.0f - screen->right_frame_count * screen->right_yaw_per_frame;
	bounds[_unit_animation_halo2_aim_limit_left] = screen->left_frame_count * screen->left_yaw_per_frame;
	bounds[_unit_animation_halo2_aim_limit_down] = 0.0f - screen->down_frame_count * screen->down_pitch_per_frame;
	bounds[_unit_animation_halo2_aim_limit_up] = screen->up_frame_count * screen->up_pitch_per_frame;
}

/* K vector_to_unit_space: a world direction as the unit's forward, left, up */
static void unit_animation_halo2_to_unit_space(
	real_vector3d const *forward,
	real_vector3d const *left,
	real_vector3d const *up,
	real_vector3d const *direction,
	real_vector3d *result)
{
	real x = direction->i, y = direction->j, z = direction->k;

	result->i = forward->k * z + forward->j * y;
	result->i += x * forward->i;
	result->j = left->k * z + left->j * y;
	result->j += x * left->i;
	result->k = up->k * z + up->j * y;
	result->k += x * up->i;
}

/* K vector3f_get_yaw_and_pitch (quaternion_and_segment_math.cpp @retail 0x11df30) */
static void unit_animation_halo2_yaw_and_pitch(
	real_vector3d const *direction,
	real *yaw,
	real *pitch)
{
	*yaw = (real)atan2(direction->j, direction->i);
	*pitch = (real)atan2(direction->k, sqrt(direction->j * direction->j + direction->i * direction->i));
}

/* K object_get_facing_in_world (object_attachment.cpp @retail 0xb9fc0): an
attached object's axes through its parent's node (K object_rotate_direction) */
static void unit_animation_halo2_facing_in_world(
	long object_index,
	real_vector3d *forward,
	real_vector3d *up)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	real_matrix4x3 const *matrices;
	long count, node;

	*forward = object->forward;
	*up = object->up;
	if (object->parent_index == NONE)
		return;
	matrices = object_halo2_node_matrices_get(object->parent_index, &count);
	node = object->attached_node_index;
	if (!matrices || node < 0 || node >= count)
		return;
	{
		real_matrix4x3 const *m = &matrices[node];
		real_vector3d const in_forward = object->forward, in_up = object->up;

		forward->i = m->up.i * in_forward.k + m->left.i * in_forward.j + m->forward.i * in_forward.i;
		forward->j = m->up.j * in_forward.k + m->left.j * in_forward.j + m->forward.j * in_forward.i;
		forward->k = m->up.k * in_forward.k + m->left.k * in_forward.j + m->forward.k * in_forward.i;
		up->i = m->up.i * in_up.k + m->left.i * in_up.j + m->forward.i * in_up.i;
		up->j = m->up.j * in_up.k + m->left.j * in_up.j + m->forward.j * in_up.i;
		up->k = m->up.k * in_up.k + m->left.k * in_up.j + m->forward.k * in_up.i;
	}
}

/* K real_is_near_zero */
static boolean unit_animation_halo2_near_zero(
	real value)
{
	return fabs(value) < UNIT_ANIMATION_HALO2_REAL_EPSILON;
}

/* K aim_pose_has_effect: the raised pose is skipped centered at full weight */
static boolean unit_animation_halo2_aim_has_effect(
	real weight,
	boolean centered)
{
	return weight < UNIT_ANIMATION_HALO2_FULL_AIM_WEIGHT || !centered;
}

/* ---------- public code */

struct unit_animation_control_halo2 *unit_animation_halo2_control(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	if (!unit || unit->animation_control_offset == NONE ||
		unit->animation_control_size < (short)sizeof(struct unit_animation_control_halo2))
	{
		return NULL;
	}
	return (struct unit_animation_control_halo2 *)((unsigned char *)unit + unit->animation_control_offset);
}

void unit_animation_halo2_reset(
	long unit_index)
{
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	long i;

	if (!control)
		return;
	unit_animation_halo2_overlay_channels_reset(control);
	control->attached_object_index = NONE;
	control->flags = 0;
	memset(control->aim_angle_limits, 0, sizeof(control->aim_angle_limits));
	memset(control->look_angle_limits, 0, sizeof(control->look_angle_limits));
	control->periodic_frame_countdown = 0;
	control->stance_request_delay = 0;
	/* (K finds the eye nodes by name in the model here: with the eyes) */
	control->first_eye_node_index = NONE;
	control->second_eye_node_index = NONE;
	if (state)
	{
		state->current.weapon_class = NONE;
		state->current.weapon_type = NONE;
	}
	/* K unit_animation_channel_blend_reset (@retail 0x10e920) and
	unit_animation_periodic_layer_reset (@retail 0x10dbc0): cleared, the
	channel as NONE (the lips' and 13 poses' clips are looked up with
	them) */
	memset(control->channel_blend, 0, sizeof(control->channel_blend));
	*(short *)(control->channel_blend + 0x10) = NONE;
	memset(control->periodic_layer, 0, sizeof(control->periodic_layer));
	*(long *)(control->periodic_layer + 0x8) = NONE;
	/* K unit_animation_fades_reset (@retail 0x113870): cleared, quintic for
	the weapon's lowering (the third), smoothstep for the others */
	for (i = 0; i < UNIT_ANIMATION_HALO2_FADE_COUNT; i++)
	{
		memset(&control->fades[i], 0, sizeof(control->fades[i]));
		control->fades[i].curve_type = i == 2 ? 2 : _animation_blend_halo2_smoothstep;
	}
	control->saved_primary_weapon_class = NONE;
	control->offhand_weapon_type = NONE;
	control->next_mode = NONE;
}

boolean unit_animation_halo2_get_current_names(
	long unit_index,
	long *mode,
	long *set)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);

	if (state && animation_channel_halo2_valid(&state->channels[_animation_state_halo2_channel_base]))
	{
		*mode = state->current.mode;
		*set = state->current.set;
		return TRUE;
	}
	*mode = NONE;
	*set = NONE;
	return FALSE;
}

/* K name_is_mirrored (unit_animation_control.cpp): the four movement sets */
static boolean unit_animation_halo2_name_is_mirrored(
	long name)
{
	switch (string_id_halo2_to_kirk(name))
	{
	case _halo2_animation_move_forward:
	case _halo2_animation_move_back:
	case _halo2_animation_move_left:
	case _halo2_animation_move_right:
		return TRUE;
	}
	return FALSE;
}

/* K unit_animation_get_blend_time (unit_animation_control.cpp @retail
0x1137b0): the seconds to blend into the new base clip, at least minimum.
Landings take half the time unless the mode or weapon changes */
static real unit_animation_halo2_get_blend_time(
	boolean weapon_changed,
	real minimum,
	boolean mode_changed,
	long set,
	long current_set)
{
	real result = UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS;

	switch (string_id_halo2_to_kirk(set))
	{
	case _halo2_animation_landing_0:
	case _halo2_animation_landing_1:
	case _halo2_animation_landing_attack:
		result = UNIT_ANIMATION_HALO2_HALF_BLEND_SECONDS;
		break;
	}
	if (mode_changed || weapon_changed)
		result = UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS;
	/* idle and the movement sets take the usual time */
	if (current_set == UNIT_ANIMATION_HALO2_ID(_animation_idle))
	{
		if (unit_animation_halo2_name_is_mirrored(set))
			result = UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS;
	}
	else if (unit_animation_halo2_name_is_mirrored(current_set) &&
		(unit_animation_halo2_name_is_mirrored(set) || set == UNIT_ANIMATION_HALO2_ID(_animation_idle)))
	{
		result = UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS;
	}
	return result > minimum ? result : minimum;
}

boolean unit_animation_halo2_base_change(
	long unit_index,
	long mode,
	long weapon_class,
	long weapon_type,
	long set,
	real blend,
	boolean force,
	long flags)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	long const current = UNIT_ANIMATION_HALO2_ID(_string_id_current);
	long current_set, old_mode;
	boolean result;

	if (!unit || !state)
		return FALSE;
	current_set = state->current.set;
	old_mode = state->current.mode;
	if (current_set != NONE)
	{
		if (current_set == set || set == current)
			flags |= ANIMATION_SET_HALO2_KEEPS_FRACTION_FLAG;
		else if (current_set == unit_animation_halo2_mirrored_name(set))
			flags |= ANIMATION_SET_HALO2_REVERSES_FRACTION_FLAG;
	}
	/* K g_unit_player_animation_transitions_enabled is false: a player's
	unit skips transitions */
	if (unit->controlling_player != NONE)
		flags |= ANIMATION_SET_HALO2_WITHOUT_TRANSITION_FLAG;
	if (mode == current && set == current)
		result = TRUE;
	else
		result = animation_state_halo2_animation_set(state, mode, weapon_class, weapon_type, set, flags,
			ANIMATION_CHANNEL_HALO2_USUAL_FLAGS);
	if (result)
	{
		boolean mode_changed = (old_mode != mode && mode != current) || force;
		boolean set_changed = (current_set != set && set != current) || force;

		/* (a changed mode refreshes the overlay channels and the ride
		overlays' flag in K: with the overlay channels) */
		if (mode_changed || set_changed)
		{
			real seconds = unit_animation_halo2_get_blend_time(FALSE, blend, mode_changed, set, current_set);

			if (seconds > 0.0f && !(state->flags & ANIMATION_STATE_HALO2_BLEND_FORBIDDEN_FLAG))
				object_halo2_blend_node_orientations(unit_index, seconds);
			unit_animation_halo2_find_overlays(unit_index);
		}
	}
	return result;
}

/* K unit_animation_supports_weapon (unit_animation_access.cpp @retail
0x10fcd0): the mode has an idle for the weapon's class and type */
boolean unit_animation_halo2_supports_weapon(
	long unit_index,
	long mode,
	long weapon_class,
	long weapon_type)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_names_halo2 names, found;
	struct animation_in_graph_halo2 animation_id;

	if (!state)
		return FALSE;
	animation_id.graph_index = NONE;
	animation_id.index = NONE;
	animation_state_halo2_animation_lookup(state, &names, &found, mode, weapon_class, weapon_type,
		UNIT_ANIMATION_HALO2_ID(_animation_idle), ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG, &animation_id);
	return animation_id.index != NONE;
}

boolean unit_animation_halo2_set_weapon(
	long unit_index,
	long weapon_type,
	long weapon_class,
	boolean primary)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	long const current = UNIT_ANIMATION_HALO2_ID(_string_id_current);
	long const default_name = UNIT_ANIMATION_HALO2_ID(_string_id_default);
	boolean takes_offhand = !primary && weapon_type != default_name;
	boolean drops_offhand = !primary && weapon_type == default_name;
	long old_weapon_class, old_weapon_type, base_weapon_type = weapon_type;
	boolean result;

	if (!unit || !control || !state)
		return FALSE;
	if ((unit->object.vitality_flags >> _object_halo2_body_depleted_bit) & 1)
		return TRUE;
	old_weapon_class = state->current.weapon_class;
	old_weapon_type = state->current.weapon_type;
	/* the offhand keeps the base weapon type */
	if (takes_offhand)
	{
		weapon_class = UNIT_ANIMATION_HALO2_ID(_animation_dual_weapon_class);
		base_weapon_type = current;
	}
	else if (drops_offhand)
	{
		weapon_class = control->saved_primary_weapon_class;
		base_weapon_type = current;
	}
	result = animation_state_halo2_animation_set(state, current, weapon_class, base_weapon_type, current,
		ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG | ANIMATION_SET_HALO2_ACCEPTS_NAMES_FLAG |
		ANIMATION_SET_HALO2_KEEPS_FRACTION_FLAG, ANIMATION_CHANNEL_HALO2_USUAL_FLAGS);
	if (result)
	{
		boolean class_changed = old_weapon_class != weapon_class && weapon_class != current;
		boolean type_changed = old_weapon_type != base_weapon_type && base_weapon_type != current;

		if (class_changed || type_changed)
		{
			real seconds = unit_animation_halo2_get_blend_time(TRUE, 0.0f, FALSE, state->current.set, state->current.set);

			/* (K refreshes the action and flinch overlays here: with the
			overlay channels) */
			if (seconds > 0.0f && !(state->flags & ANIMATION_STATE_HALO2_BLEND_FORBIDDEN_FLAG))
				object_halo2_blend_node_orientations(unit_index, seconds);
			if (takes_offhand)
			{
				control->saved_primary_weapon_class = old_weapon_class;
				control->offhand_weapon_type = weapon_type;
				animation_channel_halo2_clear(&control->channels[1]);
				/* (K's refresh of the just-cleared channel returns false) */
				result = FALSE;
			}
			else if (drops_offhand)
			{
				animation_channel_halo2_clear(&control->channels[1]);
				control->offhand_weapon_type = NONE;
				control->saved_primary_weapon_class = NONE;
			}
			unit_animation_halo2_find_overlays(unit_index);
		}
	}
	return result;
}

boolean unit_animation_halo2_advance_channels(
	long unit_index,
	struct unit_animation_request_halo2 const *request)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_channel_halo2 *base;
	long const current = UNIT_ANIMATION_HALO2_ID(_string_id_current);
	long next_mode = current, next_set = current, change_flags = 0;
	boolean must_replace_base = FALSE, skip_interrupt_check = FALSE, allow_idle = FALSE, is_running = FALSE;
	boolean is_change_requested = FALSE, is_change_forced = FALSE;

	if (!unit || !control || !state)
		return FALSE;
	base = &state->channels[_animation_state_halo2_channel_base];
	unit_animation_halo2_layer_weights_advance(control);
	if (request->mode != NONE && request->mode)
		next_mode = request->mode;
	if (request->set != NONE && request->set)
	{
		next_set = request->set;
		allow_idle = request->allow_idle;
	}
	/* an unattached unit's request follows its pose and stance */
	if (unit->object.parent_index == NONE)
	{
		if (state->current.mode == UNIT_ANIMATION_HALO2_ID(_animation_mode_menu_preview))
			next_mode = state->current.mode;
		else if ((unit->object.vitality_flags >> _object_halo2_body_depleted_bit) & 1)
			next_mode = UNIT_ANIMATION_HALO2_ID(_animation_mode_default);
		else
		{
			/* (K keeps the set while the unit's actions hold a pose mode:
			with the actions) */
			if (next_mode == current)
				next_mode = unit_animation_halo2_mode_from_stance(unit_index, request->crouched, FALSE);
			if (unit->death_delay_ticks > 0)
				next_mode = UNIT_ANIMATION_HALO2_ID(_unit_mode_skip_idle_turn);
			if (control->next_mode != NONE)
				next_mode = control->next_mode;
		}
	}
	if (animation_channel_halo2_valid(base))
	{
		long playing_set;
		struct animation_orientation_halo2 *previous, *orientations;
		long orientation_count;

		/* (K passes object_play_animation_event too: with the events) */
		orientations = object_halo2_pose_orientations_get(unit_index, &previous, &orientation_count);
		animation_state_halo2_update(state, orientation_count, previous, orientations);
		playing_set = state->current.set;
		/* (K unit_action_on_animation_event on the base's events: with the
		actions) */
		{
			struct animation_halo2 *animation = animation_channel_halo2_get_clip(base);

			if (!(state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG) &&
				(base->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) &&
				!(base->status_flags & (ANIMATION_CHANNEL_HALO2_IS_PAUSED_FLAG | ANIMATION_CHANNEL_HALO2_HAS_ENDED_FLAG)) &&
				animation && animation->frame_count > 1)
			{
				is_running = TRUE;
				if (base->status_flags & ANIMATION_CHANNEL_HALO2_IS_AT_END_MASK)
				{
					unsigned long channel_flags = base->flags;

					if ((channel_flags & ANIMATION_CHANNEL_HALO2_SCRIPTED_FLAG) && (channel_flags & ANIMATION_CHANNEL_HALO2_LOOPS_FLAG))
					{
						must_replace_base = FALSE;
					}
					else if ((channel_flags & ANIMATION_CHANNEL_HALO2_SCRIPTED_FLAG) &&
						!(control->flags & UNIT_ANIMATION_HALO2_RELEASES_ON_END_FLAG))
					{
						state->flags |= ANIMATION_STATE_HALO2_IS_FROZEN_FLAG;
						must_replace_base = FALSE;
					}
					else
					{
						/* an action can choose what follows without another
						interrupt check (K unit_action_on_animation_end) */
						long following_mode = current, following_set = current;

						unit_halo2_action_on_animation_end(unit_index, playing_set, &following_mode, &following_set);
						if (following_mode != current || following_set != current)
						{
							next_mode = following_mode;
							next_set = following_set;
							skip_interrupt_check = TRUE;
						}
						switch (string_id_halo2_to_kirk(playing_set))
						{
						case _halo2_animation_move_up:
						case _halo2_animation_move_down:
							/* (K moves a biped by the pelvis's offset since frame
							zero: with the climbs) */
							break;
						case _halo2_animation_open:
						case _halo2_animation_close:
						{
							/* the transition, the base and the slow stride paused */
							static short const order[ANIMATION_STATE_HALO2_CHANNEL_COUNT] = {
								_animation_state_halo2_channel_transition, _animation_state_halo2_channel_base,
								_animation_state_halo2_channel_slow_movement };
							long i;

							for (i = 0; i < ANIMATION_STATE_HALO2_CHANNEL_COUNT; i++)
							{
								struct animation_channel_halo2 *channel = &state->channels[order[i]];

								if (animation_channel_halo2_valid(channel) && (channel->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG))
									channel->status_flags |= ANIMATION_CHANNEL_HALO2_IS_PAUSED_FLAG;
							}
							break;
						}
						case _halo2_animation_landing_0:
						case _halo2_animation_landing_1:
						case _halo2_animation_landing_attack:
							/* (K biped_clear_landing: the landings come with
							the bipeds' recovery) */
							if (object_halo2_header_get(unit_index)->type == _object_halo2_biped)
								must_replace_base = TRUE;
							break;
						case _halo2_animation_scripted:
							/* (K unit_end_scripted_animation: with the scripts'
							animations) */
							skip_interrupt_check = TRUE;
							break;
						case _halo2_animation_death_airborne:
							must_replace_base = FALSE;
							break;
						case _halo2_animation_death_grounded:
							/* the last pose held (K deletes a body whose unit
							destroys on death: with the deaths) */
							control->flags |= UNIT_ANIMATION_HALO2_HOLDS_DEATH_POSE_FLAG;
							state->flags |= ANIMATION_STATE_HALO2_IS_FROZEN_FLAG;
							break;
						}
						if (!unit_animation_halo2_state_can_repeat(unit_index))
						{
							must_replace_base = TRUE;
							if (next_set == current)
								next_set = UNIT_ANIMATION_HALO2_ID(_animation_idle);
						}
						/* (a boarding seat's target: with the seats) */
					}
				}
			}
		}
	}
	/* a missing base or the end of a set that can't repeat forces a try */
	if (next_mode != state->current.mode && next_mode != current)
		is_change_requested = TRUE;
	if (next_set != state->current.set && next_set != current)
		is_change_requested = TRUE;
	if (must_replace_base || !animation_channel_halo2_valid(base))
		is_change_forced = TRUE;
	if ((is_change_requested && (skip_interrupt_check || unit_animation_halo2_can_change_to(unit_index, next_set, allow_idle))) ||
		is_change_forced)
	{
		if (!unit_animation_halo2_base_change(unit_index, next_mode, current, current, next_set, 0.0f, FALSE,
			change_flags | ANIMATION_SET_HALO2_MAY_WAIT_FLAG | ANIMATION_SET_HALO2_IS_UNUSED_FLAG))
		{
			long const idle = UNIT_ANIMATION_HALO2_ID(_animation_idle);

			if (((next_set == current && state->current.set == idle) || next_set == idle) &&
				!(state->transition_flags & ANIMATION_STATE_HALO2_TRANSITION_WAITS_FOR_EVENT_FLAG))
			{
				animation_state_halo2_channels_clear(state);
			}
		}
		if (state->graph_tag_index != NONE && animation_channel_halo2_valid(base) && !unit_animation_halo2_state_finished(state))
			is_running = TRUE;
	}
	/* (otherwise K spreads resource requests over sixteen phases: the
	animation cache reads what it's asked for) */
	/* the flinch channel; a hit reaction's end clears it and restarts the
	default overlay */
	if (!(state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG))
	{
		struct animation_channel_halo2 *flinch = &control->channels[_unit_animation_halo2_flinch_channel];

		if (animation_channel_halo2_valid(flinch))
		{
			animation_state_halo2_channel_update(state, flinch);
			if ((flinch->status_flags & ANIMATION_CHANNEL_HALO2_IS_AT_END_MASK) &&
				(control->flags & UNIT_ANIMATION_HALO2_IS_PLAYING_HIT_REACTION_FLAG))
			{
				animation_channel_halo2_clear(flinch);
				control->flags &= (unsigned short)~UNIT_ANIMATION_HALO2_IS_PLAYING_HIT_REACTION_FLAG;
				unit_animation_halo2_start_default_overlay(unit_index);
			}
			if (animation_channel_halo2_valid(flinch) && unit_animation_halo2_channel_running(flinch))
				is_running = TRUE;
		}
	}
	/* the first action overlay: when it is about to end, ends or repeats,
	it ends (a looping script's keeps going). (K ends its script,
	unit_end_scripted_animation, and tells the unit's actions of its events
	and end, unit_action_on_animation_event and _end, which may ask for
	another cycle: with the actions) */
	if (!(state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG))
	{
		struct animation_channel_halo2 *first = &control->channels[_unit_animation_halo2_action_channel];

		if (animation_channel_halo2_valid(first))
		{
			long first_name;

			animation_state_halo2_channel_update(state, first);
			first_name = first->set_id;
			if (first->status_flags & (ANIMATION_CHANNEL_HALO2_IS_AT_END_MASK | ANIMATION_CHANNEL_HALO2_HAS_LOOPED_FLAG))
			{
				unsigned long channel_flags = first->flags;

				if (!((channel_flags & ANIMATION_CHANNEL_HALO2_SCRIPTED_FLAG) && (channel_flags & ANIMATION_CHANNEL_HALO2_LOOPS_FLAG)))
				{
					if (first->set_id == first_name && !unit_animation_halo2_keeps_overlays_at_end(control))
					{
						animation_channel_halo2_clear(first);
						if (unit->object.object_type != _object_halo2_vehicle)
							object_halo2_blend_node_orientations(unit_index, UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS);
					}
				}
			}
			if (animation_channel_halo2_valid(first) && unit_animation_halo2_channel_running(first))
				is_running = TRUE;
		}
	}
	/* the offhand's overlay, with a faster blend out except on vehicles */
	if (!(state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG))
	{
		struct animation_channel_halo2 *second = &control->channels[_unit_animation_halo2_secondary_action_channel];

		if (animation_channel_halo2_valid(second))
		{
			long second_name;

			animation_state_halo2_channel_update(state, second);
			second_name = second->set_id;
			if (second->status_flags & (ANIMATION_CHANNEL_HALO2_IS_AT_END_MASK | ANIMATION_CHANNEL_HALO2_HAS_LOOPED_FLAG))
			{
				if (second->set_id == second_name && !unit_animation_halo2_keeps_overlays_at_end(control))
				{
					animation_channel_halo2_clear(second);
					if (unit->object.object_type != _object_halo2_vehicle)
						object_halo2_blend_node_orientations(unit_index, UNIT_ANIMATION_HALO2_HALF_BLEND_SECONDS);
				}
			}
			if (animation_channel_halo2_valid(second) && unit_animation_halo2_channel_running(second))
				is_running = TRUE;
		}
	}
	/* (K's periodic layer, the lips, and the 13 poses' blends advance next:
	with the layers) */
	return is_running;
}

/* the seat the unit rides in, NULL out of one (K unit_get_seat_definition) */
static struct unit_seat_definition_halo2 const *unit_animation_halo2_seat(
	long unit_index)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct unit_halo2 const *parent;
	struct unit_definition_halo2 const *definition;

	if (!unit || unit->object.parent_index == NONE || unit->parent_seat_index == NONE ||
		!(parent = unit_halo2_get(unit->object.parent_index)) ||
		!(definition = tag_get(0x756E6974UL /* 'unit' */, parent->object.definition_index)))
	{
		return NULL;
	}
	return TAG_BLOCK_HALO2_GET(&definition->unit.seats, unit->parent_seat_index, struct unit_seat_definition_halo2);
}

boolean unit_animation_halo2_is_playing_hit_reaction(
	long unit_index)
{
	struct unit_animation_control_halo2 const *control = unit_animation_halo2_control(unit_index);
	struct animation_channel_halo2 const *flinch;

	if (!control)
		return FALSE;
	flinch = &control->channels[_unit_animation_halo2_flinch_channel];
	return animation_channel_halo2_valid(flinch) && (flinch->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) &&
		!(flinch->status_flags & ANIMATION_CHANNEL_HALO2_STANDS_STILL_MASK) &&
		(control->flags & UNIT_ANIMATION_HALO2_IS_PLAYING_HIT_REACTION_FLAG);
}

/* a channel's place in seconds, zero without a clip (K channel_elapsed_seconds_get) */
static real unit_animation_halo2_channel_seconds(
	struct animation_channel_halo2 const *channel)
{
	return animation_channel_halo2_valid(channel) ? channel->frame_position * (1.0f / ANIMATION_CHANNEL_HALO2_NORMAL_TICKS_PER_SECOND) :
		0.0f;
}

real unit_animation_halo2_get_elapsed_time(
	long unit_index,
	real *duration)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_channel_halo2 const *base;

	if (duration)
		*duration = 0.0f;
	if (!state)
		return 0.0f;
	base = &state->channels[_animation_state_halo2_channel_base];
	if (duration && animation_channel_halo2_valid(base))
	{
		struct animation_halo2 const *animation = animation_channel_halo2_get_clip(base);

		*duration = animation ? (real)animation->frame_count * (1.0f / ANIMATION_CHANNEL_HALO2_NORMAL_TICKS_PER_SECOND) : 0.0f;
	}
	return unit_animation_halo2_channel_seconds(base);
}

real unit_animation_halo2_get_event_time(
	long unit_index)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);

	return state ? animation_channel_halo2_get_event_time(&state->channels[_animation_state_halo2_channel_base]) : -1.0f;
}

/* K g_unit_hit_animation_index_table, _set_table, _mode_table and
g_unit_animation_hit_reaction_table (unit_animation_control.cpp): what each
reaction plays, by _unit_animation_halo2_reaction_* */
static long const unit_animation_halo2_hit_index_table[UNIT_ANIMATION_HALO2_REACTION_COUNT] =
{
	NONE, 0, 1, 2,
	2, NONE, NONE, 3
};

static long unit_animation_halo2_hit_set(
	long type)
{
	switch (type)
	{
	case _unit_animation_halo2_reaction_hard:
		return UNIT_ANIMATION_HALO2_ID(_animation_hard_flinch);
	case _unit_animation_halo2_death_grounded:
	case 4:
	case _unit_animation_halo2_death_strong:
	case _unit_animation_halo2_death_over_threshold:
		return UNIT_ANIMATION_HALO2_ID(_animation_death_grounded);
	case _unit_animation_halo2_death_airborne:
		return UNIT_ANIMATION_HALO2_ID(_animation_death_airborne);
	}
	return NONE;
}

static long unit_animation_halo2_indexed_hit_set(
	long lookup)
{
	switch (lookup)
	{
	case 0:
		return UNIT_ANIMATION_HALO2_ID(_animation_soft_flinch);
	case 1:
		return UNIT_ANIMATION_HALO2_ID(_animation_hard_flinch);
	case 2:
		return UNIT_ANIMATION_HALO2_ID(_animation_indexed_death);
	case 3:
		return UNIT_ANIMATION_HALO2_ID(_animation_indexed_death_over_threshold);
	}
	return NONE;
}

/* K unit_animation_play_hit_reaction (@retail 0x10ff40). (The actions'
pose is none until the actions come, so only the seat, the set and the
biped's air can force the overlay) */
boolean unit_animation_halo2_play_hit_reaction(
	long unit_index,
	long type,
	short side,
	short variant,
	boolean *played_indexed_animation,
	short *side_out,
	short *variant_out)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct unit_definition_halo2 const *definition;
	struct animation_channel_halo2 *overlay = NULL;
	long set, mode, lookup, indexed_set = NONE;
	boolean force_overlay = FALSE, result = FALSE;

	*played_indexed_animation = FALSE;
	if (!unit || !control || !state || type < 0 || type >= UNIT_ANIMATION_HALO2_REACTION_COUNT ||
		!(definition = tag_get(0x756E6974UL /* 'unit' */, unit->object.definition_index)))
	{
		return FALSE;
	}
	set = unit_animation_halo2_hit_set(type);
	mode = type >= _unit_animation_halo2_death_grounded ? UNIT_ANIMATION_HALO2_ID(_animation_mode_default) : NONE;
	lookup = unit_animation_halo2_hit_index_table[type];
	if (lookup != NONE)
		indexed_set = unit_animation_halo2_indexed_hit_set(lookup);
	if (set != NONE)
	{
		/* a death, or a hard flinch over one past its interrupt time, skips
		the seat, pose, air and set tests */
		if (type < _unit_animation_halo2_death_grounded &&
			(state->current.set != UNIT_ANIMATION_HALO2_ID(_animation_hard_flinch) ||
				!(unit_animation_halo2_channel_seconds(&state->channels[_animation_state_halo2_channel_base]) >
					definition->unit.hard_ping_interrupt_time)))
		{
			if (!unit_animation_halo2_can_change_to(unit_index, set, TRUE) || unit_animation_halo2_seat(unit_index))
				force_overlay = TRUE;
			else if (object_halo2_header_get(unit_index)->type == _object_halo2_biped && biped_halo2_is_airborne(unit_index))
				force_overlay = TRUE;
		}
		if (indexed_set != NONE)
		{
			/* the side's hit tried on a copy of the base channel first */
			struct animation_channel_halo2 copy = state->channels[_animation_state_halo2_channel_base];

			if (!animation_state_halo2_channel_play_indexed(state, &copy, indexed_set, side, variant, NULL, NULL))
				force_overlay = TRUE;
		}
		/* only hard flinches and deaths over the threshold fall back to
		the flinch channel */
		if (force_overlay)
		{
			if (indexed_set == UNIT_ANIMATION_HALO2_ID(_animation_hard_flinch))
			{
				indexed_set = UNIT_ANIMATION_HALO2_ID(_animation_soft_flinch);
				set = NONE;
			}
			else if (indexed_set == UNIT_ANIMATION_HALO2_ID(_animation_indexed_death_over_threshold))
			{
				indexed_set = UNIT_ANIMATION_HALO2_ID(_animation_indexed_death);
				set = NONE;
			}
			else
			{
				return result;
			}
		}
	}
	if (set == NONE)
	{
		overlay = &control->channels[_unit_animation_halo2_flinch_channel];
		/* a hit reaction still before the soft interrupt time isn't cut */
		if ((control->flags & UNIT_ANIMATION_HALO2_IS_PLAYING_HIT_REACTION_FLAG) && animation_channel_halo2_valid(overlay) &&
			definition->unit.soft_ping_interrupt_time >= overlay->frame_position * (1.0f / ANIMATION_CHANNEL_HALO2_NORMAL_TICKS_PER_SECOND))
		{
			return result;
		}
	}
	if (set != NONE)
	{
		long const current = UNIT_ANIMATION_HALO2_ID(_string_id_current);
		long selected_mode = current;
		long play_flags = ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG;

		if (indexed_set != NONE)
			play_flags |= ANIMATION_SET_HALO2_ACCEPTS_NAMES_FLAG | ANIMATION_SET_HALO2_ONLY_LOOKS_UP_FLAG;
		if ((unit->object.parent_index == NONE || unit->parent_seat_index == NONE) && mode != NONE)
			selected_mode = mode;
		result = unit_animation_halo2_base_change(unit_index, selected_mode, current, current, set, 0.0f, FALSE, play_flags);
	}
	if (indexed_set != NONE)
	{
		boolean animated;

		state = unit_animation_halo2_state(unit_index);
		if (overlay)
		{
			animated = animation_state_halo2_channel_play_indexed(state, overlay, indexed_set, side, variant, side_out,
				variant_out);
			if (animated)
				control->flags |= UNIT_ANIMATION_HALO2_IS_PLAYING_HIT_REACTION_FLAG;
		}
		else
		{
			animated = animation_state_halo2_play_indexed(state, indexed_set, side, variant, side_out, variant_out);
		}
		if (animated)
			*played_indexed_animation = result = TRUE;
	}
	return result;
}

boolean unit_animation_halo2_play_name(
	long unit_index,
	long name,
	real blend,
	struct animation_channel_halo2 **output,
	long overlay_weapon_choice)
{
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_channel_halo2 *channel;
	long const current = UNIT_ANIMATION_HALO2_ID(_string_id_current);
	long weapon_class = current, weapon_type = current;
	long current_mode, current_set;
	boolean allows_blend_out;

	if (!control || !state)
		return FALSE;
	channel = &control->channels[overlay_weapon_choice == _unit_animation_halo2_action_secondary ?
		_unit_animation_halo2_secondary_action_channel : _unit_animation_halo2_action_channel];
	if (overlay_weapon_choice == _unit_animation_halo2_action_use_offhand_weapon ||
		overlay_weapon_choice == _unit_animation_halo2_action_secondary)
	{
		weapon_class = UNIT_ANIMATION_HALO2_ID(_animation_dual_weapon_class);
		weapon_type = control->offhand_weapon_type;
	}
	else if (overlay_weapon_choice == _unit_animation_halo2_action_use_primary_weapon &&
		state->current.weapon_class == UNIT_ANIMATION_HALO2_ID(_animation_dual_weapon_class))
	{
		weapon_class = control->saved_primary_weapon_class;
	}
	allows_blend_out = animation_channel_halo2_allows_blend_out(channel);
	if (animation_state_halo2_overlay_play(state, channel,
			ANIMATION_CHANNEL_HALO2_USUAL_FLAGS | ANIMATION_CHANNEL_HALO2_STARTS_LATE_FLAG, name, weapon_class, weapon_type))
	{
		if (blend > 0.0f && allows_blend_out && animation_channel_halo2_allows_blend_in(channel))
			object_halo2_blend_node_orientations(unit_index, blend);
		if (output)
			*output = channel;
		return TRUE;
	}
	if (unit_animation_halo2_get_current_names(unit_index, &current_mode, &current_set) && current_set == name)
	{
		if (output)
			*output = &state->channels[_animation_state_halo2_channel_base];
		return TRUE;
	}
	if (unit_animation_halo2_base_change(unit_index, current, current, current, name, blend, FALSE, 0))
	{
		if (output)
			*output = &state->channels[_animation_state_halo2_channel_base];
		return TRUE;
	}
	return FALSE;
}

/* K unit_animation_start_default_overlay (unit_animation_control.cpp
@retail 0x114330): the graph's constant overlay for the mode and weapon on
the flinch channel, which ends a hit reaction playing there */
static void unit_animation_halo2_start_default_overlay(
	long unit_index)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	long const set = UNIT_ANIMATION_HALO2_ID(_animation_flinch_channel_overlay);

	if (state->graph_tag_index != NONE)
	{
		struct animation_in_graph_halo2 animation_id = animation_graph_halo2_overlay_get(
			animation_graph_halo2_get(state->graph_tag_index), state->current.mode, state->current.weapon_class,
			state->current.weapon_type, set, NULL, NULL, NULL);

		if (animation_id.index != NONE &&
			animation_state_halo2_channel_start(state, &control->channels[_unit_animation_halo2_flinch_channel], animation_id,
				set, NONE, NONE, _animation_channel_halo2_source_overlay,
				ANIMATION_CHANNEL_HALO2_USUAL_FLAGS | ANIMATION_CHANNEL_HALO2_STARTS_LATE_FLAG))
		{
			control->flags &= (unsigned short)~UNIT_ANIMATION_HALO2_IS_PLAYING_HIT_REACTION_FLAG;
		}
	}
}

void unit_animation_halo2_find_overlays(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_in_graph_halo2 *poses;
	long raised_set = NONE, lowered_set = NONE, weapon_class, weapon_type, offhand_weapon_type;

	if (!unit || !control || !state)
		return;
	poses = control->cached_animations;
	weapon_class = state->current.weapon_class;
	weapon_type = state->current.weapon_type;
	offhand_weapon_type = control->offhand_weapon_type;
	/* the raised and lowered aiming sets: standing, moving, or none */
	switch (string_id_halo2_to_kirk(state->current.set))
	{
	case _halo2_animation_idle:
	case _halo2_animation_open:
	case _halo2_animation_close:
	case _halo2_animation_airborne:
	case _halo2_animation_turn_left:
	case _halo2_animation_landing_0:
	case _halo2_animation_landing_1:
	case _halo2_animation_landing_attack:
	case _halo2_animation_turn_right:
	case _halo2_animation_aim_without_grip_1:
	case _halo2_animation_aim_without_grip_2:
	case _halo2_animation_aim_without_grip_0:
	case _halo2_animation_aim_without_grip_3:
		raised_set = UNIT_ANIMATION_HALO2_ID(_animation_aim_raised);
		lowered_set = UNIT_ANIMATION_HALO2_ID(_animation_aim_lowered);
		break;
	case _halo2_animation_exit:
	case _halo2_animation_enter:
		/* an attached unit skips both during entry and exit */
		if (unit->object.parent_index == NONE)
		{
			raised_set = UNIT_ANIMATION_HALO2_ID(_animation_aim_raised);
			lowered_set = UNIT_ANIMATION_HALO2_ID(_animation_aim_lowered);
		}
		break;
	case _halo2_animation_move_back:
	case _halo2_animation_move_left:
	case _halo2_animation_move_forward:
	case _halo2_animation_move_right:
	case _halo2_animation_move_other_1:
	case _halo2_animation_move_turn_left:
	case _halo2_animation_evade_left:
	case _halo2_animation_move_other_0:
	case _halo2_animation_move_turn_right:
	case _halo2_animation_evade_right:
	case _halo2_animation_move_direction_9:
	case _halo2_animation_move_direction_7:
	case _halo2_animation_move_direction_8:
	case _halo2_animation_move_direction_6:
		raised_set = UNIT_ANIMATION_HALO2_ID(_animation_move_aim_raised);
		lowered_set = UNIT_ANIMATION_HALO2_ID(_animation_move_aim_lowered);
		break;
	}
	poses[_unit_animation_halo2_raised_aim] = animation_state_halo2_overlay_or_animation_get(state, weapon_class, raised_set,
		weapon_type);
	poses[_unit_animation_halo2_lowered_aim] = animation_state_halo2_overlay_or_animation_get(state, weapon_class, lowered_set,
		weapon_type);
	poses[_unit_animation_halo2_look] = animation_state_halo2_overlay_or_animation_get(state, weapon_class,
		UNIT_ANIMATION_HALO2_ID(_animation_look), weapon_type);
	/* a pose and a grip for each weapon; offhand type NONE is the current */
	if (weapon_class == UNIT_ANIMATION_HALO2_ID(_animation_dual_weapon_class))
	{
		poses[_unit_animation_halo2_primary_dual] = animation_state_halo2_overlay_or_animation_get(state, weapon_class,
			UNIT_ANIMATION_HALO2_ID(_animation_dual_pose), weapon_type);
		poses[_unit_animation_halo2_secondary_dual] = animation_state_halo2_overlay_or_animation_get(state, weapon_class,
			UNIT_ANIMATION_HALO2_ID(_animation_dual_pose), offhand_weapon_type);
		poses[_unit_animation_halo2_primary_grip] = animation_state_halo2_overlay_or_animation_get(state, weapon_class,
			UNIT_ANIMATION_HALO2_ID(_animation_grip), weapon_type);
		poses[_unit_animation_halo2_secondary_grip] = animation_state_halo2_overlay_or_animation_get(state, weapon_class,
			UNIT_ANIMATION_HALO2_ID(_animation_grip), offhand_weapon_type);
	}
	else
	{
		poses[_unit_animation_halo2_primary_dual].graph_index = NONE;
		poses[_unit_animation_halo2_primary_dual].index = NONE;
		poses[_unit_animation_halo2_secondary_dual].graph_index = NONE;
		poses[_unit_animation_halo2_secondary_dual].index = NONE;
		poses[_unit_animation_halo2_primary_grip] = animation_state_halo2_overlay_or_animation_get(state, weapon_class,
			UNIT_ANIMATION_HALO2_ID(_animation_grip), weapon_type);
		poses[_unit_animation_halo2_secondary_grip] = animation_state_halo2_overlay_or_animation_get(state, weapon_class,
			UNIT_ANIMATION_HALO2_ID(_animation_grip), weapon_type);
	}
	unit_animation_halo2_start_default_overlay(unit_index);
	/* a ride can have an overlay for each axis of acceleration (K
	s_animation_state::acceleration_overlay_get @retail 0x1cc1a0) */
	{
		static long const sets[UNIT_ANIMATION_HALO2_RIDE_OVERLAY_COUNT] = {
			_halo2_animation_overlay_forward_acceleration,
			_halo2_animation_overlay_sideways_acceleration,
			_halo2_animation_overlay_vertical_acceleration,
		};
		struct animation_graph_halo2 *graph = animation_graph_halo2_get(state->graph_tag_index);
		boolean any_overlay = FALSE;
		long i;

		for (i = 0; i < UNIT_ANIMATION_HALO2_RIDE_OVERLAY_COUNT; i++)
		{
			control->ride_overlays[i] = animation_graph_halo2_overlay_get(graph, state->current.mode, state->current.weapon_class,
				state->current.weapon_type, string_id_halo2_resolve(sets[i]), NULL, NULL, NULL);
			if (control->ride_overlays[i].index != NONE)
				any_overlay = TRUE;
		}
		if (any_overlay)
			control->flags |= UNIT_ANIMATION_HALO2_HAS_RIDE_OVERLAYS_FLAG;
		else
			control->flags &= (unsigned short)~UNIT_ANIMATION_HALO2_HAS_RIDE_OVERLAYS_FLAG;
	}
}

void unit_animation_halo2_adjust_node_orientations(
	long unit_index,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *orientations)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct unit_definition_halo2 const *definition;
	struct animation_graph_halo2 *graph;
	struct animation_channel_halo2 channel;
	unsigned long const flags = 0;

	if (!unit || !control || !state)
		return;
	definition = tag_get(0x756E6974UL /* 'unit' */, unit->object.definition_index);
	/* both action channels give their poses even after playback stops,
	then the flinch channel (K unit_channel_has_animation: a clip set), a
	seated unit's hit reaction at the seat's flinch weight */
	{
		long i;

		for (i = 0; i < UNIT_ANIMATION_HALO2_OVERLAY_CHANNEL_COUNT; i++)
		{
			real weight = 1.0f;

			if (!animation_channel_halo2_valid(&control->channels[i]))
				continue;
			if (i == _unit_animation_halo2_flinch_channel && unit_animation_halo2_is_playing_hit_reaction(unit_index))
			{
				struct unit_seat_definition_halo2 const *seat = unit_animation_halo2_seat(unit_index);

				if (seat && seat->flinch_weight > 0.0f)
					weight = seat->flinch_weight;
			}
			animation_channel_halo2_sample(&control->channels[i], weight, node_mask, node_count, orientations);
		}
	}
	/* each dual weapon pose moves only its own arm */
	if (control->cached_animations[_unit_animation_halo2_primary_dual].index != NONE)
	{
		animation_channel_halo2_reset(&channel);
		if (animation_state_halo2_channel_play(state, &channel, control->cached_animations[_unit_animation_halo2_primary_dual],
				ANIMATION_CHANNEL_HALO2_RIGHT_ARM_ONLY_FLAG))
		{
			animation_channel_halo2_sample(&channel, 1.0f, node_mask, node_count, orientations);
		}
	}
	if (control->cached_animations[_unit_animation_halo2_secondary_dual].index != NONE)
	{
		animation_channel_halo2_reset(&channel);
		if (animation_state_halo2_channel_play(state, &channel, control->cached_animations[_unit_animation_halo2_secondary_dual],
				ANIMATION_CHANNEL_HALO2_LEFT_ARM_ONLY_FLAG))
		{
			animation_channel_halo2_sample(&channel, 1.0f, node_mask, node_count, orientations);
		}
	}
	control->flags &= (unsigned short)~(UNIT_ANIMATION_HALO2_AIM_LIMITS_FLAG | UNIT_ANIMATION_HALO2_LOOK_LIMITS_FLAG);
	if (!definition || ((definition->unit.flags >> _unit_animation_halo2_skip_control_update_bit) & 1) ||
		state->graph_tag_index == NONE || !(graph = animation_graph_halo2_get(state->graph_tag_index)))
	{
		goto grips;
	}
	/* (K plays the default overlay by the sound's weight here, for a unit
	without lip poses: with the lips) */
	if (state->current.set == UNIT_ANIMATION_HALO2_ID(_animation_scripted))
		goto grips;
	/* the ride overlays: the smoothed acceleration from -1 to 1 spans each
	clip, and near the middle none plays */
	if (control->flags & UNIT_ANIMATION_HALO2_HAS_RIDE_OVERLAYS_FLAG)
	{
		struct unit_halo2 const *rider = unit_halo2_get(unit_index);
		long i;

		for (i = 0; i < UNIT_ANIMATION_HALO2_RIDE_OVERLAY_COUNT; i++)
		{
			struct animation_in_graph_halo2 id = control->ride_overlays[i];
			real ratio;

			/* (K c_animation_in_graph::valid: the index alone; a graph
			index of NONE is the unit's own graph) */
			if (id.index == NONE)
				continue;
			ratio = (&rider->smoothed_ride_acceleration.i)[i] * UNIT_ANIMATION_HALO2_RIDE_OVERLAY_MIDPOINT +
				UNIT_ANIMATION_HALO2_RIDE_OVERLAY_MIDPOINT;
			ratio = PIN(ratio, 0.0f, 1.0f);
			animation_channel_halo2_reset(&channel);
			if (!unit_animation_halo2_near_zero(ratio - UNIT_ANIMATION_HALO2_RIDE_OVERLAY_MIDPOINT) &&
				animation_state_halo2_channel_play(state, &channel, id, 0))
			{
				animation_channel_halo2_sample_ratio(&channel, ratio, 1.0f, node_count, orientations, node_mask);
			}
		}
	}
	/* aim and look share a frame, so the head turns relative to the weapon */
	if (!((definition->unit.flags >> _unit_animation_halo2_skip_aim_update_bit) & 1))
	{
		struct animation_in_graph_halo2 raised = control->cached_animations[_unit_animation_halo2_raised_aim];
		struct animation_in_graph_halo2 lowered = control->cached_animations[_unit_animation_halo2_lowered_aim];
		real_vector3d forward, left, up, local_direction;
		real aim_yaw = 0.0f, aim_pitch = 0.0f;
		boolean active = FALSE;

		unit_animation_halo2_facing_in_world(unit_index, &forward, &up);
		/* K cross3f_staged(up, forward, left) */
		left.i = up.j * forward.k - up.k * forward.j;
		left.j = up.k * forward.i - up.i * forward.k;
		left.k = up.i * forward.j - up.j * forward.i;
		if (raised.index != NONE || lowered.index != NONE)
		{
			struct animation_blend_screen_halo2 const *raised_screen = NULL, *lowered_screen = NULL;

			if (raised.index != NONE)
				raised_screen = animation_graph_halo2_get_aiming_screen(graph, raised);
			if (lowered.index != NONE)
				lowered_screen = animation_graph_halo2_get_aiming_screen(graph, lowered);
			if (raised_screen || lowered_screen)
			{
				boolean centered;

				unit_animation_halo2_to_unit_space(&forward, &left, &up, &unit->aim_direction, &local_direction);
				unit_animation_halo2_yaw_and_pitch(&local_direction, &aim_yaw, &aim_pitch);
				control->flags |= UNIT_ANIMATION_HALO2_AIM_LIMITS_FLAG;
				unit_animation_halo2_aim_limits(raised_screen ? raised_screen : lowered_screen, control->aim_angle_limits);
				active = unit_animation_halo2_allows_layer(unit_index, _unit_animation_halo2_disable_aim_bit);
				if ((state->current.set == UNIT_ANIMATION_HALO2_ID(_animation_open) ||
					state->current.set == UNIT_ANIMATION_HALO2_ID(_animation_close)) && !unit_animation_halo2_state_finished(state))
				{
					active = FALSE;
				}
				centered = unit_animation_halo2_near_zero(aim_pitch) && unit_animation_halo2_near_zero(aim_yaw);
				if (control->fades[_unit_animation_halo2_fade_aim].duration_ticks)
				{
					real weight = animation_blend_counter_halo2_get_weight(&control->fades[_unit_animation_halo2_fade_aim]);
					real blend = animation_blend_counter_halo2_get_weight(&control->fades[_unit_animation_halo2_fade_weapon_lowering]);
					struct animation_channel_halo2 raised_channel, lowered_channel;

					animation_channel_halo2_reset(&raised_channel);
					animation_channel_halo2_reset(&lowered_channel);
					animation_state_halo2_channel_play(state, &raised_channel, raised, flags);
					animation_state_halo2_channel_play(state, &lowered_channel, lowered, flags);
					if (weight > UNIT_ANIMATION_HALO2_REAL_EPSILON)
					{
						if (raised_screen && lowered_screen)
						{
							/* the two poses share the aim's weight; a tiny share
							gives the other all of it, the lowered if both */
							real raised_weight = (1.0f - blend) * weight;
							real lowered_weight = blend * weight;

							if (UNIT_ANIMATION_HALO2_REAL_EPSILON > raised_weight)
							{
								lowered_weight = 1.0f;
							}
							else
							{
								if (UNIT_ANIMATION_HALO2_REAL_EPSILON > lowered_weight)
								{
									raised_weight = 1.0f;
									lowered_weight = 0.0f;
								}
								if (raised_weight > UNIT_ANIMATION_HALO2_REAL_EPSILON &&
									unit_animation_halo2_aim_has_effect(raised_weight, centered))
								{
									animation_channel_halo2_sample_aiming(&raised_channel, aim_yaw, aim_pitch, raised_weight,
										node_mask, node_count, orientations);
								}
							}
							if (lowered_weight > UNIT_ANIMATION_HALO2_REAL_EPSILON)
							{
								animation_channel_halo2_sample_aiming(&lowered_channel, aim_yaw, aim_pitch, lowered_weight,
									node_mask, node_count, orientations);
							}
						}
						else if (raised_screen)
						{
							if (unit_animation_halo2_aim_has_effect(weight, centered))
								animation_channel_halo2_sample_aiming(&raised_channel, aim_yaw, aim_pitch, weight, node_mask,
									node_count, orientations);
						}
						else
						{
							animation_channel_halo2_sample_aiming(&lowered_channel, aim_yaw, aim_pitch, weight, node_mask,
								node_count, orientations);
						}
					}
				}
			}
		}
		unit_animation_halo2_aim_fade_set_active(&control->fades[_unit_animation_halo2_fade_aim], active);
		active = FALSE;
		/* the look needs a primary weapon slot or a player controlling the unit */
		if (unit->primary_weapon_slot != NONE || unit->controlling_player != NONE)
		{
			struct animation_in_graph_halo2 id = control->cached_animations[_unit_animation_halo2_look];

			if (id.index != NONE)
			{
				animation_channel_halo2_reset(&channel);
				animation_state_halo2_channel_play(state, &channel, id, flags);
				if (animation_channel_halo2_valid(&channel))
				{
					struct animation_blend_screen_halo2 const *screen = animation_graph_halo2_get_aiming_screen(graph, id);

					if (screen)
					{
						real look_yaw, look_pitch;

						unit_animation_halo2_to_unit_space(&forward, &left, &up, &unit->look_direction, &local_direction);
						unit_animation_halo2_yaw_and_pitch(&local_direction, &look_yaw, &look_pitch);
						control->flags |= UNIT_ANIMATION_HALO2_LOOK_LIMITS_FLAG;
						look_yaw -= aim_yaw;
						look_pitch -= aim_pitch;
						unit_animation_halo2_aim_limits(screen, control->look_angle_limits);
						active = unit_animation_halo2_allows_layer(unit_index, _unit_animation_halo2_disable_look_bit);
						if (control->fades[_unit_animation_halo2_fade_look].duration_ticks)
						{
							real weight = animation_blend_counter_halo2_get_weight(&control->fades[_unit_animation_halo2_fade_look]);

							if (weight > UNIT_ANIMATION_HALO2_REAL_EPSILON && (weight < UNIT_ANIMATION_HALO2_FULL_AIM_WEIGHT ||
								!(unit_animation_halo2_near_zero(look_yaw) && unit_animation_halo2_near_zero(look_pitch))))
							{
								animation_channel_halo2_sample_aiming(&channel, look_yaw, look_pitch, weight, node_mask, node_count,
									orientations);
							}
						}
					}
				}
			}
		}
		unit_animation_halo2_aim_fade_set_active(&control->fades[_unit_animation_halo2_fade_look], active);
	}
grips:
	/* the grips adjust the arms after the aim: one weapon's grip moves only
	the right arm once the hand's reach for the weapon has faded out; with
	a weapon in each hand, each grip moves its own arm */
	if (!(unit->primary_weapon_slot != NONE && unit->secondary_weapon_slot != NONE))
	{
		struct animation_in_graph_halo2 grip = control->cached_animations[_unit_animation_halo2_primary_grip];

		if (grip.index != NONE)
		{
			unsigned long grip_flags = 0;

			if (control->fades[_unit_animation_halo2_fade_weapon_grip].duration_ticks &&
				animation_blend_counter_halo2_get_weight(&control->fades[_unit_animation_halo2_fade_weapon_grip]) <
					UNIT_ANIMATION_HALO2_REAL_EPSILON)
			{
				grip_flags = ANIMATION_CHANNEL_HALO2_RIGHT_ARM_ONLY_FLAG;
			}
			animation_channel_halo2_reset(&channel);
			if (animation_state_halo2_channel_play(state, &channel, grip, grip_flags))
				animation_channel_halo2_sample(&channel, 1.0f, node_mask, node_count, orientations);
		}
	}
	else
	{
		if (control->cached_animations[_unit_animation_halo2_primary_grip].index != NONE)
		{
			animation_channel_halo2_reset(&channel);
			if (animation_state_halo2_channel_play(state, &channel, control->cached_animations[_unit_animation_halo2_primary_grip],
					ANIMATION_CHANNEL_HALO2_RIGHT_ARM_ONLY_FLAG))
			{
				animation_channel_halo2_sample(&channel, 1.0f, node_mask, node_count, orientations);
			}
		}
		if (control->cached_animations[_unit_animation_halo2_secondary_grip].index != NONE)
		{
			animation_channel_halo2_reset(&channel);
			if (animation_state_halo2_channel_play(state, &channel, control->cached_animations[_unit_animation_halo2_secondary_grip],
					ANIMATION_CHANNEL_HALO2_LEFT_ARM_ONLY_FLAG))
			{
				animation_channel_halo2_sample(&channel, 1.0f, node_mask, node_count, orientations);
			}
		}
	}
}

/* ---------- the hand's reach (K unit_adjust_node_matrices) */

#define UNIT_ANIMATION_HALO2_QUARTER_BLEND_SECONDS 0.06675f /* K k_animation_quarter_blend_seconds */
#define UNIT_ANIMATION_HALO2_TWO_BONE_REACH 0.98f /* K k_two_bone_maximum_reach_fraction */
#define UNIT_ANIMATION_HALO2_RENDER_MODEL_GROUP_TAG 0x6D6F6465UL /* 'mode' */

enum
{
	/* K animation_graph_lookups.h playback flags */
	_unit_animation_halo2_disable_parent_hold_bit = 2,
	_unit_animation_halo2_disable_weapon_grip_bit = 3,
	UNIT_ANIMATION_HALO2_NODE_MASK_WORDS = 8,
};

static real unit_animation_halo2_distance_squared(
	real_point3d const *a,
	real_point3d const *b)
{
	real dx = a->x - b->x, dy = a->y - b->y, dz = a->z - b->z;

	return dz * dz + dy * dy + dx * dx;
}

/* K cross3f_staged (vector_products.h): result may be either input */
static void unit_animation_halo2_cross(
	real_vector3d const *first,
	real_vector3d const *second,
	real_vector3d *result)
{
	real k = first->i * second->j - first->j * second->i;
	real j = first->k * second->i - first->i * second->k;
	real i = first->j * second->k - first->k * second->j;

	result->i = i;
	result->j = j;
	result->k = k;
}

/* K vector3f_normalize_get_length: shorter than 0.0001 is kept */
static void unit_animation_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (length >= UNIT_ANIMATION_HALO2_REAL_EPSILON)
	{
		real scale = 1.0f / length;

		vector->i *= scale;
		vector->j *= scale;
		vector->k *= scale;
	}
}

/* K two_bone_chain_reach_target (two_bone_chain.cpp @retail 0x120220): both
bones bent in the plane through the root, the old middle joint and the
target, the target pulled in to 98% of their length; the end takes the
target. Nothing changes for a bone or a reach of squared length 0.0001 or
less */
static void unit_animation_halo2_two_bone_reach(
	real_matrix4x3 *target,
	real_matrix4x3 *end,
	real_matrix4x3 *root,
	real_matrix4x3 *mid)
{
	real mid_root_squared = unit_animation_halo2_distance_squared(&mid->position, &root->position);
	real end_mid_squared = unit_animation_halo2_distance_squared(&end->position, &mid->position);
	real root_target_squared = unit_animation_halo2_distance_squared(&root->position, &target->position);
	real mid_root, end_mid, root_target, inverse, limit, along, remaining, height_squared, height;
	real_vector3d to_mid, target_direction, plane_normal, bend_direction;
	real_point3d new_mid;

	if (!(mid_root_squared > UNIT_ANIMATION_HALO2_REAL_EPSILON && end_mid_squared > UNIT_ANIMATION_HALO2_REAL_EPSILON &&
		root_target_squared > UNIT_ANIMATION_HALO2_REAL_EPSILON))
	{
		return;
	}
	mid_root = (real)sqrt(mid_root_squared);
	end_mid = (real)sqrt(end_mid_squared);
	root_target = (real)sqrt(root_target_squared);
	to_mid.i = mid->position.x - root->position.x;
	to_mid.j = mid->position.y - root->position.y;
	to_mid.k = mid->position.z - root->position.z;
	inverse = 1.0f / root_target;
	target_direction.i = (target->position.x - root->position.x) * inverse;
	target_direction.j = (target->position.y - root->position.y) * inverse;
	target_direction.k = (target->position.z - root->position.z) * inverse;
	unit_animation_halo2_cross(&target_direction, &to_mid, &plane_normal);
	unit_animation_halo2_normalize(&plane_normal);
	unit_animation_halo2_cross(&plane_normal, &target_direction, &bend_direction);
	limit = (end_mid + mid_root) * UNIT_ANIMATION_HALO2_TWO_BONE_REACH;
	if (root_target > limit)
	{
		target->position.x = limit * target_direction.i + root->position.x;
		target->position.y = limit * target_direction.j + root->position.y;
		target->position.z = limit * target_direction.k + root->position.z;
		root_target = limit;
	}
	along = (root_target * root_target + mid_root * mid_root - end_mid * end_mid) / (root_target * 2.0f);
	remaining = root_target - along;
	height_squared = mid_root * mid_root - along * along;
	height = height_squared >= UNIT_ANIMATION_HALO2_REAL_EPSILON ? (real)sqrt(height_squared) : 0.0f;
	/* the root bone at the solved middle joint */
	root->forward.i = along * target_direction.i + bend_direction.i * height;
	root->forward.j = along * target_direction.j + bend_direction.j * height;
	root->forward.k = along * target_direction.k + bend_direction.k * height;
	unit_animation_halo2_normalize(&root->forward);
	unit_animation_halo2_cross(&root->forward, &root->left, &root->up);
	unit_animation_halo2_normalize(&root->up);
	unit_animation_halo2_cross(&root->up, &root->forward, &root->left);
	new_mid.x = root->position.x;
	new_mid.x += root->forward.i * mid_root;
	new_mid.y = root->position.y;
	new_mid.y += root->forward.j * mid_root;
	new_mid.z = root->position.z;
	new_mid.z += root->forward.k * mid_root;
	/* the second bone from the new joint to the target */
	mid->forward.i = remaining * target_direction.i - bend_direction.i * height;
	mid->forward.j = remaining * target_direction.j - bend_direction.j * height;
	mid->forward.k = remaining * target_direction.k - bend_direction.k * height;
	unit_animation_halo2_normalize(&mid->forward);
	unit_animation_halo2_cross(&mid->forward, &mid->left, &mid->up);
	unit_animation_halo2_normalize(&mid->up);
	unit_animation_halo2_cross(&mid->up, &mid->forward, &mid->left);
	mid->position = new_mid;
	*end = *target;
}

/* K render_model_build_child_node_matrices (render_model_nodes_and_permutations.cpp
@retail 0x16d8d0): delta applied to every descendant of the node */
static void unit_animation_halo2_build_child_node_matrices(
	struct render_model_tag_halo2 const *definition,
	real_matrix4x3 const *delta,
	long node_index,
	long node_count,
	real_matrix4x3 *nodes)
{
	struct render_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&definition->nodes, node_index, struct render_model_node_halo2);
	long child_index = node ? node->first_child_node_index : NONE;

	while (child_index >= 0 && child_index < definition->nodes.count && child_index < node_count)
	{
		struct render_model_node_halo2 const *child = TAG_BLOCK_HALO2_GET(&definition->nodes, child_index,
			struct render_model_node_halo2);

		matrix4x3_multiply(delta, &nodes[child_index], &nodes[child_index]);
		if (child->first_child_node_index != NONE)
			unit_animation_halo2_build_child_node_matrices(definition, delta, child_index, node_count, nodes);
		child_index = child->next_sibling_node_index;
	}
}

/* K render_model_reach_marker_target (render_model_attachment_transforms.cpp
@retail 0x1d90e0): the node's grandparent and parent bent to bring its
marker to the target; the weight blends the node's position only, the
marker takes the target's rotation; the descendants follow the node */
static void unit_animation_halo2_reach_marker_target(
	long render_model_index,
	long node_index,
	real_matrix4x3 *nodes,
	real_matrix4x3 const *marker_matrix,
	real_matrix4x3 const *target_matrix,
	real weight,
	long node_count)
{
	struct render_model_tag_halo2 const *definition = tag_get(UNIT_ANIMATION_HALO2_RENDER_MODEL_GROUP_TAG, render_model_index);
	struct render_model_node_halo2 const *node = definition ?
		TAG_BLOCK_HALO2_GET(&definition->nodes, node_index, struct render_model_node_halo2) : NULL;
	struct render_model_node_halo2 const *parent;
	real_matrix4x3 target, node_inverse, delta;
	short parent_node_index, grandparent_node_index;

	if (!node || (parent_node_index = node->parent_node_index) == NONE)
		return;
	parent = TAG_BLOCK_HALO2_GET(&definition->nodes, parent_node_index, struct render_model_node_halo2);
	if (!parent || (grandparent_node_index = parent->parent_node_index) == NONE)
		return;
	/* the marker's offset taken off: the target for the node itself */
	matrix4x3_inverse(marker_matrix, &target);
	matrix4x3_multiply(target_matrix, &target, &target);
	matrix4x3_inverse(&nodes[node_index], &node_inverse);
	if (!(fabs(weight - 1.0f) < UNIT_ANIMATION_HALO2_REAL_EPSILON))
	{
		target.position.x = nodes[node_index].position.x * (1.0f - weight) + target.position.x * weight;
		target.position.y = nodes[node_index].position.y * (1.0f - weight) + target.position.y * weight;
		target.position.z = nodes[node_index].position.z * (1.0f - weight) + target.position.z * weight;
	}
	unit_animation_halo2_two_bone_reach(&target, &nodes[node_index], &nodes[grandparent_node_index], &nodes[parent_node_index]);
	matrix4x3_multiply(&nodes[node_index], &node_inverse, &delta);
	unit_animation_halo2_build_child_node_matrices(definition, &delta, node_index, node_count, nodes);
}

/* K unit_animation_pull_limbs_to_object (unit_animation_control.cpp @retail
0x113980): each pair of the graph's (the mode and weapon class for a
weapon, the mode for a parent) whose limb marker is on the unit and whose
target is on the object bends that limb; the first such pair claims the
limb's node */
static void unit_animation_halo2_pull_limbs_to_object(
	long object_index,
	long target_index,
	boolean uses_weapon_class,
	real weight,
	struct animation_state_halo2 *state,
	struct animation_pair_iterator_halo2 *iterator,
	long node_count,
	real_matrix4x3 *nodes)
{
	struct object_halo2 const *object;
	struct object_definition_halo2 const *definition;
	struct model_definition_halo2 const *model;
	struct animation_graph_halo2 *graph;
	unsigned long claimed[UNIT_ANIMATION_HALO2_NODE_MASK_WORDS];

	if (object_index == NONE || target_index == NONE || !(weight > 0.0f) || !state || state->graph_tag_index == NONE)
		return;
	object = object_halo2_get(object_index);
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	model = definition && definition->model.index != NONE ? tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index) : NULL;
	graph = animation_graph_halo2_get(state->graph_tag_index);
	if (!model || !graph)
		return;
	memset(claimed, 0, sizeof(claimed));
	for (;;)
	{
		struct object_marker_halo2 marker, target;
		boolean found;

		iterator->mode = state->current.mode;
		iterator->weapon_class = state->current.weapon_class;
		found = uses_weapon_class ? animation_graph_halo2_next_weapon_pair(graph, iterator) :
			animation_graph_halo2_next_mode_pair(graph, iterator);
		if (!found)
			break;
		/* a missing target leaves the node for another pair */
		if (iterator->target_marker_name == NONE || !iterator->target_marker_name ||
			iterator->marker_name == NONE || !iterator->marker_name)
		{
			continue;
		}
		if (!object_halo2_find_markers(object_index, iterator->marker_name, &marker, 1) ||
			marker.node_index < 0 || marker.node_index >= UNIT_ANIMATION_HALO2_NODE_MASK_WORDS * 32 ||
			((claimed[marker.node_index >> 5] >> (marker.node_index & 31)) & 1))
		{
			continue;
		}
		if (object_halo2_find_markers(target_index, iterator->target_marker_name, &target, 1))
		{
			unit_animation_halo2_reach_marker_target(model->render_model_index, marker.node_index, nodes,
				&marker.node_matrix, &target.matrix, weight, node_count);
			claimed[marker.node_index >> 5] |= 1UL << (marker.node_index & 31);
		}
	}
}

/* K unit_animation_can_hold_parent (@retail 0x111490): a seated unit whose
base set and clips allow it */
static boolean unit_animation_halo2_can_hold_parent(
	long unit_index)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	boolean result = FALSE;

	if (unit->object.parent_index != NONE && unit->parent_seat_index != NONE)
	{
		result = TRUE;
		if (unit_animation_halo2_is_seat_entry(unit_index))
			result = FALSE;
		else
		{
			switch (string_id_halo2_to_kirk(state->current.set))
			{
			case _halo2_animation_exit:
			case _halo2_animation_gesture_immediate_8:
			case _halo2_animation_gesture_directed_9:
			case _halo2_animation_board:
			case _halo2_animation_gesture_immediate_2:
			case _halo2_animation_gesture_directed_5:
			case _halo2_animation_gesture_directed_6:
			case _halo2_animation_gesture_directed_7:
			case _halo2_animation_hard_flinch:
			case _halo2_animation_gesture_directed_10:
			case _halo2_animation_eject:
			case _halo2_animation_gesture_immediate_11:
			case _halo2_animation_gesture_other:
			case _halo2_animation_death_grounded:
			case _halo2_animation_surprise_rear:
			case _halo2_animation_death_airborne:
			case _halo2_animation_surprise_front:
			case _halo2_animation_revival_end_alternate:
			/* (K's _animation_suppress_fall_dialogue: no map id, above) */
			case _halo2_animation_revival_release:
				result = FALSE;
				break;
			}
		}
		if (!unit_animation_halo2_allows_layer(unit_index, _unit_animation_halo2_disable_parent_hold_bit))
			result = FALSE;
	}
	return result;
}

/* K unit_animation_can_hold_weapon (@retail 0x1112f0): the action overlay's
set among the ones that keep the grip (or none), a base set that allows it,
and neither clip disabling it */
static boolean unit_animation_halo2_can_hold_weapon(
	long unit_index)
{
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	boolean result = TRUE;

	if (control->channels[0].set_id != NONE)
	{
		switch (string_id_halo2_to_kirk(control->channels[0].set_id))
		{
		case _halo2_animation_melee:
		case _halo2_animation_fire_0:
		case _halo2_animation_fire_1:
		case _halo2_animation_chamber_0:
		case _halo2_animation_chamber_1:
		case _halo2_animation_charge_0:
		case _halo2_animation_charge_1:
		case _halo2_animation_melee_rising:
		case _halo2_animation_melee_variant_1:
		case _halo2_animation_lunge:
		case _halo2_animation_lunge_strike:
		case _halo2_animation_melee_first:
		case _halo2_animation_melee_second:
		case _halo2_animation_melee_third:
		case _halo2_animation_melee_flurry:
		case _halo2_animation_melee_variant_3:
		case _halo2_animation_melee_airborne:
		case _halo2_animation_melee_random_0:
		case _halo2_animation_melee_random_1:
		case _halo2_animation_melee_random_2:
		case _halo2_animation_melee_random_3:
		case _halo2_animation_melee_variant_2:
		case _halo2_animation_melee_after_first:
		case _halo2_animation_melee_after_second:
		case _halo2_animation_airborne_lunge:
		case _halo2_animation_airborne_lunge_strike:
			break;
		default:
			result = FALSE;
			break;
		}
	}
	if (unit_animation_halo2_is_seat_entry(unit_index))
		result = FALSE;
	else
	{
		switch (string_id_halo2_to_kirk(state->current.set))
		{
		case _halo2_animation_exit:
		case _halo2_animation_hard_flinch:
		case _halo2_animation_prepare_jump:
		case _halo2_animation_aim_without_grip_1:
		case _halo2_animation_aim_without_grip_2:
		case _halo2_animation_death_grounded:
		case _halo2_animation_aim_without_grip_0:
		case _halo2_animation_aim_without_grip_3:
		case _halo2_animation_rising:
		case _halo2_animation_death_airborne:
		case _halo2_animation_revival_end_alternate:
		case _halo2_animation_scripted:
		case _halo2_animation_revival_release:
		case _halo2_animation_on_live_biped:
			result = FALSE;
			break;
		}
	}
	if (!unit_animation_halo2_allows_layer(unit_index, _unit_animation_halo2_disable_weapon_grip_bit))
		result = FALSE;
	return result;
}

/* K unit_animation_hold_weapon (@retail 0x113ba0) and
unit_animation_hold_parent (@retail 0x113c60): the limbs pulled to the
object's markers by the fade's weight */
static void unit_animation_halo2_hold(
	long unit_index,
	long target_index,
	long fade,
	boolean uses_weapon_class,
	long node_count,
	real_matrix4x3 *nodes)
{
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_pair_iterator_halo2 iterator;
	real weight;

	if (state->graph_tag_index == NONE || state->channels[_animation_state_halo2_channel_base].graph_tag_index == NONE ||
		state->channels[_animation_state_halo2_channel_base].animation_id.index == NONE || target_index == NONE ||
		!control->fades[fade].duration_ticks)
	{
		return;
	}
	weight = animation_blend_counter_halo2_get_weight(&control->fades[fade]);
	if (fabs(weight) < UNIT_ANIMATION_HALO2_REAL_EPSILON)
		return;
	animation_pair_iterator_halo2_reset(&iterator);
	unit_animation_halo2_pull_limbs_to_object(unit_index, target_index, uses_weapon_class, weight, state, &iterator,
		node_count, nodes);
}

/* K unit_adjust_node_matrices (unit_animation_control.cpp @retail 0x1130f0):
the parent hold's and the weapon grip's fades set (in over 0.267 seconds,
out over a quarter of that; no grip with a weapon in each hand), then the
limbs reach for the parent's markers and the primary weapon's */
void unit_animation_halo2_adjust_node_matrices(
	long unit_index,
	long node_count,
	real_matrix4x3 *nodes)
{
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	struct unit_definition_halo2 const *definition;
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	boolean can_hold_parent, can_hold_weapon;

	if (!unit || !control || !state)
		return;
	definition = tag_get(0x756E6974UL /* 'unit' */, unit->object.definition_index);
	if (!definition || ((definition->unit.flags >> _unit_animation_halo2_skip_control_update_bit) & 1) || state->graph_tag_index == NONE ||
		state->channels[_animation_state_halo2_channel_base].graph_tag_index == NONE ||
		state->channels[_animation_state_halo2_channel_base].animation_id.index == NONE)
	{
		return;
	}
	can_hold_parent = unit_animation_halo2_can_hold_parent(unit_index);
	can_hold_weapon = unit_animation_halo2_can_hold_weapon(unit_index);
	/* K unit_is_dual_wielding (unit_dual_wielding.cpp @retail 0xcd660) */
	if (unit->primary_weapon_slot != NONE && unit->secondary_weapon_slot != NONE)
		can_hold_weapon = FALSE;
	animation_blend_counter_halo2_set(&control->fades[_unit_animation_halo2_fade_parent_hold], can_hold_parent,
		can_hold_parent ? UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS : UNIT_ANIMATION_HALO2_QUARTER_BLEND_SECONDS);
	animation_blend_counter_halo2_set(&control->fades[_unit_animation_halo2_fade_weapon_grip], can_hold_weapon,
		can_hold_weapon ? UNIT_ANIMATION_HALO2_ACTION_BLEND_SECONDS : UNIT_ANIMATION_HALO2_QUARTER_BLEND_SECONDS);
	unit_animation_halo2_hold(unit_index, unit->object.parent_index, _unit_animation_halo2_fade_parent_hold, FALSE,
		node_count, nodes);
	unit = unit_halo2_get(unit_index);
	if (unit->primary_weapon_slot != NONE && state->current.weapon_class != NONE && state->current.weapon_type != NONE)
	{
		/* K unit_inventory_weapon_index */
		unit_animation_halo2_hold(unit_index, unit->weapon_object_indices[unit->primary_weapon_slot],
			_unit_animation_halo2_fade_weapon_grip, TRUE, node_count, nodes);
		/* (K clears playing_impulse here, which nothing reads) */
	}
}

/* ---------- public code: the trace (ours) */

static struct
{
	FILE *file;
	FILE *nodes; /* HALO_H2_ENGINE_NODE_TRACE */
	boolean rendered; /* HALO_H2_ENGINE_NODE_TRACE_RENDERED */
	unsigned long hash;
	long lines;
} unit_animation_halo2_trace;

/* (HALO_H2_ENGINE_NODE_TRACE=<file>: every biped's node matrices each tick,
with what built them (its overlays and grips, its change colors, the
weapon in its hand): its tags, its base, slow and transition channels, the
pose blend and the pose it started from, and its placement. Reals in C's
%a, exact) */
static void unit_animation_halo2_trace_nodes(
	long game_time,
	long index,
	struct object_halo2 const *object,
	struct animation_state_halo2 const *state)
{
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	struct model_definition_halo2 const *model = definition && definition->model.index != NONE ?
		tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index) : NULL;
	struct animation_channel_halo2 const *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 const *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct animation_channel_halo2 const *transition = &state->channels[_animation_state_halo2_channel_transition];
	real_matrix4x3 const *matrices;
	long count, n;

	/* (HALO_H2_ENGINE_NODE_TRACE_RENDERED=1: the matrices as the renderer
	sees them, the deferred nodes completed first, K
	object_nodes_complete_for_rendering) */
	if (unit_animation_halo2_trace.rendered)
		object_halo2_nodes_complete_for_rendering(index);
	matrices = object_halo2_node_matrices_get(index, &count);
	if (!model || !matrices)
		return;
	fprintf(unit_animation_halo2_trace.nodes, "%ld biped %ld nodes %ld awake %d model %s render %s graph %s\n", game_time,
		index & 0xFFFF, count, (int)object->awake_ticks, cache_files_halo2_tag_name(definition->model.index),
		model->render_model_index == NONE ? "-" : cache_files_halo2_tag_name(model->render_model_index),
		state->graph_tag_index == NONE ? "-" : cache_files_halo2_tag_name(state->graph_tag_index));
	fprintf(unit_animation_halo2_trace.nodes, "base %d %d flags %x rate %a frame %a slow %d %d flags %x rate %a frame %a blend %a "
		"transition %d %d frame %a pose %u %u %u %u\n",
		(int)base->animation_id.graph_index, (int)base->animation_id.index, (unsigned)base->flags, base->rate,
		base->frame_position, (int)slow->animation_id.graph_index, (int)slow->animation_id.index, (unsigned)slow->flags,
		slow->rate, slow->frame_position, state->movement_blend, (int)transition->animation_id.graph_index,
		(int)transition->animation_id.index, transition->frame_position, state->pose_blend.progress_ticks,
		state->pose_blend.duration_ticks, state->pose_blend.curve_type, state->pose_blend.blend_flags);
	fprintf(unit_animation_halo2_trace.nodes, "at %a %a %a forward %a %a %a up %a %a %a scale %a flags %lx\n",
		object->position.x, object->position.y, object->position.z, object->forward.i, object->forward.j, object->forward.k,
		object->up.i, object->up.j, object->up.k, object->scale, (unsigned long)object->object_flags);
	{
		struct unit_halo2 const *unit = unit_halo2_get(index);
		struct unit_animation_control_halo2 const *control = unit_animation_halo2_control(index);

		if (unit && control)
		{
			struct animation_in_graph_halo2 const *poses = control->cached_animations;
			struct animation_blend_counter_halo2 const *aim = &control->fades[_unit_animation_halo2_fade_aim];
			struct animation_blend_counter_halo2 const *look = &control->fades[_unit_animation_halo2_fade_look];
			struct animation_blend_counter_halo2 const *lowering = &control->fades[_unit_animation_halo2_fade_weapon_lowering];

			fprintf(unit_animation_halo2_trace.nodes, "aim %a %a %a look %a %a %a raised %d %d lowered %d %d looking %d %d "
				"fades %u %u %u %u %u %u %u %u %u %u %u %u weapon %d player %lx\n", unit->aim_direction.i, unit->aim_direction.j,
				unit->aim_direction.k, unit->look_direction.i, unit->look_direction.j, unit->look_direction.k,
				(int)poses[_unit_animation_halo2_raised_aim].graph_index, (int)poses[_unit_animation_halo2_raised_aim].index,
				(int)poses[_unit_animation_halo2_lowered_aim].graph_index, (int)poses[_unit_animation_halo2_lowered_aim].index,
				(int)poses[_unit_animation_halo2_look].graph_index, (int)poses[_unit_animation_halo2_look].index,
				aim->progress_ticks, aim->duration_ticks, aim->curve_type, aim->blend_flags, look->progress_ticks,
				look->duration_ticks, look->curve_type, look->blend_flags, lowering->progress_ticks, lowering->duration_ticks,
				lowering->curve_type, lowering->blend_flags, (int)unit->primary_weapon_slot,
				(unsigned long)unit->controlling_player);
		}
		else
		{
			fputs("aim -\n", unit_animation_halo2_trace.nodes);
		}
		/* the other overlays: the action, offhand action and flinch channels,
		the dual poses and the grips */
		if (control)
		{
			struct animation_in_graph_halo2 const *poses = control->cached_animations;
			long c;

			fputs("overlays", unit_animation_halo2_trace.nodes);
			for (c = 0; c < UNIT_ANIMATION_HALO2_OVERLAY_CHANNEL_COUNT; c++)
			{
				struct animation_channel_halo2 const *overlay = &control->channels[c];

				fprintf(unit_animation_halo2_trace.nodes, " %d %d %x %a %a",
					animation_channel_halo2_valid(overlay) ? (int)overlay->animation_id.graph_index : -1,
					animation_channel_halo2_valid(overlay) ? (int)overlay->animation_id.index : -1, (unsigned)overlay->flags,
					overlay->rate, overlay->frame_position);
			}
			fprintf(unit_animation_halo2_trace.nodes, " dual %d %d %d %d grip %d %d %d %d fade %u %u %u %u mode %lx class %lx\n",
				(int)poses[_unit_animation_halo2_primary_dual].graph_index, (int)poses[_unit_animation_halo2_primary_dual].index,
				(int)poses[_unit_animation_halo2_secondary_dual].graph_index, (int)poses[_unit_animation_halo2_secondary_dual].index,
				(int)poses[_unit_animation_halo2_primary_grip].graph_index, (int)poses[_unit_animation_halo2_primary_grip].index,
				(int)poses[_unit_animation_halo2_secondary_grip].graph_index, (int)poses[_unit_animation_halo2_secondary_grip].index,
				control->fades[_unit_animation_halo2_fade_weapon_grip].progress_ticks,
				control->fades[_unit_animation_halo2_fade_weapon_grip].duration_ticks,
				control->fades[_unit_animation_halo2_fade_weapon_grip].curve_type,
				control->fades[_unit_animation_halo2_fade_weapon_grip].blend_flags, (unsigned long)state->current.mode,
				(unsigned long)state->current.weapon_class);
		}
		/* the change colors, current ones (K object_get_tint_color) */
		{
			real_rgb_color color;
			long tint;

			fputs("tints", unit_animation_halo2_trace.nodes);
			for (tint = 0; object_halo2_get_tint_color(index, tint, &color); tint++)
				fprintf(unit_animation_halo2_trace.nodes, " %a %a %a", color.red, color.green, color.blue);
			fputs("\n", unit_animation_halo2_trace.nodes);
		}
		/* the weapon in the primary hand: its place on the parent's node and
		its node matrices */
		if (unit && unit->primary_weapon_slot != NONE && unit->weapon_object_indices[unit->primary_weapon_slot] != NONE)
		{
			long weapon_index = unit->weapon_object_indices[unit->primary_weapon_slot];
			struct object_halo2 const *weapon = object_halo2_get(weapon_index);
			real_matrix4x3 const *weapon_matrices = weapon ? object_halo2_node_matrices_get(weapon_index, &count) : NULL;

			if (weapon)
			{
				struct animation_state_halo2 const *weapon_state = animation_state_halo2_get(weapon_index);
				struct animation_channel_halo2 const *weapon_base = weapon_state ?
					&weapon_state->channels[_animation_state_halo2_channel_base] : NULL;

				fprintf(unit_animation_halo2_trace.nodes, "held %ld parent %ld node %d at %a %a %a forward %a %a %a up %a %a %a "
					"nodes %ld base %d %d flags %x rate %a frame %a\n", weapon_index & 0xFFFF,
					weapon->parent_index == NONE ? -1L : weapon->parent_index & 0xFFFF,
					(int)weapon->attached_node_index, weapon->position.x, weapon->position.y, weapon->position.z,
					weapon->forward.i, weapon->forward.j, weapon->forward.k, weapon->up.i, weapon->up.j, weapon->up.k,
					weapon_matrices ? count : 0L, weapon_base ? (int)weapon_base->animation_id.graph_index : -1,
					weapon_base ? (int)weapon_base->animation_id.index : -1, weapon_base ? (unsigned)weapon_base->flags : 0U,
					weapon_base ? weapon_base->rate : 0.0f, weapon_base ? weapon_base->frame_position : 0.0f);
				for (n = 0; weapon_matrices && n < count; n++)
				{
					real_matrix4x3 const *m = &weapon_matrices[n];

					fprintf(unit_animation_halo2_trace.nodes, "%a %a %a %a %a %a %a %a %a %a %a %a %a\n", m->scale,
						m->forward.i, m->forward.j, m->forward.k, m->left.i, m->left.j, m->left.k, m->up.i, m->up.j,
						m->up.k, m->position.x, m->position.y, m->position.z);
				}
			}
		}
		/* the object it rides: its seat and its node matrices */
		if (unit && object->parent_index != NONE)
		{
			real_matrix4x3 const *ride_matrices = object_halo2_node_matrices_get(object->parent_index, &count);

			fprintf(unit_animation_halo2_trace.nodes, "ride %ld seat %d nodes %ld fade %u %u %u %u overlays %d %d %d %d %d %d %x\n",
				object->parent_index & 0xFFFF, (int)unit->parent_seat_index, ride_matrices ? count : 0L,
				control ? control->fades[_unit_animation_halo2_fade_parent_hold].progress_ticks : 0U,
				control ? control->fades[_unit_animation_halo2_fade_parent_hold].duration_ticks : 0U,
				control ? control->fades[_unit_animation_halo2_fade_parent_hold].curve_type : 0U,
				control ? control->fades[_unit_animation_halo2_fade_parent_hold].blend_flags : 0U,
				control ? (int)control->ride_overlays[0].graph_index : -1, control ? (int)control->ride_overlays[0].index : -1,
				control ? (int)control->ride_overlays[1].graph_index : -1, control ? (int)control->ride_overlays[1].index : -1,
				control ? (int)control->ride_overlays[2].graph_index : -1, control ? (int)control->ride_overlays[2].index : -1,
				control ? (unsigned)control->flags : 0U);
			fprintf(unit_animation_halo2_trace.nodes, "accel %a %a %a local %a %a %a\n",
				unit->smoothed_ride_acceleration.i, unit->smoothed_ride_acceleration.j, unit->smoothed_ride_acceleration.k,
				unit->local_ride_acceleration.i, unit->local_ride_acceleration.j, unit->local_ride_acceleration.k);
			for (n = 0; ride_matrices && n < count; n++)
			{
				real_matrix4x3 const *m = &ride_matrices[n];

				fprintf(unit_animation_halo2_trace.nodes, "%a %a %a %a %a %a %a %a %a %a %a %a %a\n", m->scale,
					m->forward.i, m->forward.j, m->forward.k, m->left.i, m->left.j, m->left.k, m->up.i, m->up.j,
					m->up.k, m->position.x, m->position.y, m->position.z);
			}
		}
		matrices = object_halo2_node_matrices_get(index, &count);
	}
	/* the pose a blend started from, while it runs */
	if (state->pose_blend.duration_ticks && !(state->pose_blend.blend_flags & ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG))
	{
		struct animation_orientation_halo2 *previous, *orientations;
		long saved_count;

		orientations = object_halo2_pose_orientations_get(index, &previous, &saved_count);
		fprintf(unit_animation_halo2_trace.nodes, "saved %ld\n", orientations ? saved_count : 0L);
		for (n = 0; orientations && n < saved_count; n++)
		{
			fprintf(unit_animation_halo2_trace.nodes, "%a %a %a %a %a %a %a %a\n", previous[n].rotation.i,
				previous[n].rotation.j, previous[n].rotation.k, previous[n].rotation.w, previous[n].position.x,
				previous[n].position.y, previous[n].position.z, previous[n].scale);
		}
	}
	for (n = 0; n < count; n++)
	{
		real_matrix4x3 const *m = &matrices[n];

		fprintf(unit_animation_halo2_trace.nodes, "%a %a %a %a %a %a %a %a %a %a %a %a %a\n", m->scale, m->forward.i,
			m->forward.j, m->forward.k, m->left.i, m->left.j, m->left.k, m->up.i, m->up.j, m->up.k, m->position.x,
			m->position.y, m->position.z);
	}
}

static void unit_animation_halo2_trace_line(
	char const *line)
{
	char const *text;

	for (text = line; *text; text++)
	{
		unit_animation_halo2_trace.hash ^= (unsigned char)*text;
		unit_animation_halo2_trace.hash = (unit_animation_halo2_trace.hash * 16777619UL) & 0xFFFFFFFFUL;
	}
	unit_animation_halo2_trace.lines++;
	if (unit_animation_halo2_trace.file)
		fputs(line, unit_animation_halo2_trace.file);
}

void unit_animation_halo2_trace_open(
	void)
{
	char const *path = getenv("HALO_H2_ENGINE_ANIMATION_TRACE");

	unit_animation_halo2_trace_close();
	unit_animation_halo2_trace.hash = 2166136261UL;
	unit_animation_halo2_trace.lines = 0;
	if (path && *path)
		unit_animation_halo2_trace.file = platform_host_fopen(path, "w");
	path = getenv("HALO_H2_ENGINE_NODE_TRACE");
	if (path && *path)
		unit_animation_halo2_trace.nodes = platform_host_fopen(path, "w");
	path = getenv("HALO_H2_ENGINE_NODE_TRACE_RENDERED");
	unit_animation_halo2_trace.rendered = path && *path && *path != '0';
}

void unit_animation_halo2_trace_tick(
	void)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long index;

	if ((!unit_animation_halo2_trace.file && !unit_animation_halo2_trace.nodes) || !headers || !headers->valid || !time)
		return;
	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		struct object_halo2_header *header = object_halo2_header_get(index);
		struct animation_state_halo2 *state;
		struct animation_channel_halo2 *base;
		struct animation_halo2 *animation;
		struct object_halo2 *object;
		char line[320];

		if (!header || header->type != _object_halo2_biped || !(object = object_halo2_get(index)) ||
			!(state = animation_state_halo2_get(index)))
		{
			continue;
		}
		if (unit_animation_halo2_trace.nodes)
			unit_animation_halo2_trace_nodes((long)time->game_time, index, object, state);
		if (!unit_animation_halo2_trace.file)
			continue;
		base = &state->channels[_animation_state_halo2_channel_base];
		animation = animation_channel_halo2_get_clip(base);
		snprintf(line, sizeof(line), "%ld biped %ld graph %ld clip %d %d name %lx frame %.3f rate %.3f mode %lx set %lx "
			"slow %d blend %.3f at %.3f %.3f %.3f\n", (long)time->game_time, index & 0xFFFF,
			state->graph_tag_index == NONE ? -1L : (state->graph_tag_index & 0xFFFF), (int)base->animation_id.graph_index,
			(int)base->animation_id.index, animation ? (unsigned long)animation->name : 0xFFFFFFFFUL, base->frame_position,
			base->rate, (unsigned long)state->current.mode, (unsigned long)state->current.set,
			(int)state->channels[_animation_state_halo2_channel_slow_movement].animation_id.index, state->movement_blend,
			object->position.x, object->position.y, object->position.z);
		unit_animation_halo2_trace_line(line);
	}
}

unsigned long unit_animation_halo2_trace_digest(
	long *lines)
{
	if (lines)
		*lines = unit_animation_halo2_trace.lines;
	return unit_animation_halo2_trace.hash;
}

void unit_animation_halo2_trace_close(
	void)
{
	if (unit_animation_halo2_trace.file)
	{
		fprintf(unit_animation_halo2_trace.file, "end %ld lines hash %08lx\n", unit_animation_halo2_trace.lines,
			unit_animation_halo2_trace.hash);
		fclose(unit_animation_halo2_trace.file);
		unit_animation_halo2_trace.file = NULL;
	}
	if (unit_animation_halo2_trace.nodes)
	{
		fputs("end\n", unit_animation_halo2_trace.nodes);
		fclose(unit_animation_halo2_trace.nodes);
		unit_animation_halo2_trace.nodes = NULL;
	}
}

/* K unit_animation_is_changing_seat (unit_object_type.cpp @retail): a
seat entry, or the base set an eject, exit or board */
static boolean unit_animation_halo2_is_changing_seat(
	long unit_index)
{
	struct animation_state_halo2 const *state = unit_animation_halo2_state(unit_index);
	long name;

	if (unit_animation_halo2_is_seat_entry(unit_index))
		return TRUE;
	name = state ? string_id_halo2_to_kirk(state->current.set) : NONE;
	return name == _halo2_animation_eject || name == _halo2_animation_exit || name == _halo2_animation_board;
}

boolean unit_animation_halo2_has_action(
	long unit_index,
	long mode,
	long set)
{
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	struct animation_names_halo2 names, found;
	struct animation_in_graph_halo2 animation_id;
	long const current = UNIT_ANIMATION_HALO2_ID(_string_id_current);

	if (!state || state->graph_tag_index == NONE)
		return FALSE;
	animation_id.index = NONE;
	animation_state_halo2_animation_lookup(state, &names, &found, mode, current, current, set, 0, &animation_id);
	return animation_id.index != NONE;
}

boolean unit_animation_halo2_has_throw_animation(
	long unit_index)
{
	struct animation_state_halo2 *state = unit_index != NONE ? unit_animation_halo2_state(unit_index) : NULL;
	struct animation_graph_halo2 *graph;
	long const set = UNIT_ANIMATION_HALO2_ID(_animation_throw_grenade);
	long mode;

	if (!state || state->graph_tag_index == NONE || !(graph = animation_graph_halo2_get(state->graph_tag_index)))
		return FALSE;
	mode = state->current.mode;
	if (mode == NONE)
		mode = UNIT_ANIMATION_HALO2_ID(_animation_mode_default);
	if (animation_graph_halo2_overlay_get(graph, mode, state->current.weapon_class, state->current.weapon_type, set,
			NULL, NULL, NULL).index != NONE)
		return TRUE;
	return unit_animation_halo2_has_action(unit_index, UNIT_ANIMATION_HALO2_ID(_string_id_current), set);
}

boolean unit_animation_halo2_blocks_new_action(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct unit_animation_control_halo2 *control = unit_animation_halo2_control(unit_index);
	struct animation_state_halo2 *state = unit_animation_halo2_state(unit_index);
	boolean result = FALSE, weapons_ready = FALSE, interruptible = FALSE;

	if (!unit || !control || !state)
		return FALSE;
	/* only a player can start early, by a weapon timer or the interrupt
	event */
	if (unit->controlling_player != NONE)
	{
		long primary = unit->primary_weapon_slot == NONE ? NONE : unit->weapon_object_indices[unit->primary_weapon_slot];
		long offhand = unit->secondary_weapon_slot == NONE ? NONE : unit->weapon_object_indices[unit->secondary_weapon_slot];
		struct weapon_halo2 *weapon;

		if (primary != NONE && (weapon = weapon_halo2_get(primary)) != NULL)
			weapons_ready = weapon->state_ticks <= 0;
		if (offhand != NONE && (weapon = weapon_halo2_get(offhand)) != NULL && weapon->state_ticks > 0)
			weapons_ready = FALSE;
		if (state->channels[_animation_state_halo2_channel_base].triggered_events & UNIT_ANIMATION_HALO2_INTERRUPT_EVENT)
			interruptible = TRUE;
	}
	if (unit_animation_halo2_is_changing_seat(unit_index))
	{
		result = TRUE;
	}
	else
	{
		switch (string_id_halo2_to_kirk(state->current.set))
		{
		/* (K's list also has _animation_suppress_fall_dialogue, 0xe0000c3,
		which names no string of its length in the Xbox maps: left out) */
		case _halo2_animation_exit:
		case _halo2_animation_gesture_immediate_8:
		case _halo2_animation_gesture_directed_9:
		case _halo2_animation_board:
		case _halo2_animation_gesture_immediate_2:
		case _halo2_animation_gesture_directed_5:
		case _halo2_animation_gesture_directed_6:
		case _halo2_animation_gesture_directed_7:
		case _halo2_animation_random_idle:
		case _halo2_animation_hard_flinch:
		case _halo2_animation_enter_vertical:
		case _halo2_animation_exit_vertical:
		case _halo2_animation_plant_weapon:
		case _halo2_animation_flinch:
		case _halo2_animation_takeoff:
		case _halo2_animation_gesture_directed_10:
		case _halo2_animation_eject:
		case _halo2_animation_gesture_immediate_11:
		case _halo2_animation_dive_back:
		case _halo2_animation_dive_left:
		case _halo2_animation_dive_forward:
		case _halo2_animation_dive_right:
		case _halo2_animation_evade_left:
		case _halo2_animation_prepare_jump:
		case _halo2_animation_smash_ahead_or_left:
		case _halo2_animation_gesture_other:
		case _halo2_animation_evade_right:
		case _halo2_animation_smash_right:
		case _halo2_animation_revival_hold_1:
		case _halo2_animation_death_grounded:
		case _halo2_animation_revival_hold_0:
		case _halo2_animation_surprise_rear:
		case _halo2_animation_death_airborne:
		case _halo2_animation_smash_other:
		case _halo2_animation_surprise_front:
		case _halo2_animation_revival_end_alternate:
		case _halo2_animation_revival_release:
		case _halo2_animation_on_live_biped:
			result = !interruptible;
			break;
		case _halo2_animation_melee:
		case _halo2_animation_draw:
		case _halo2_animation_melee_rising:
		case _halo2_animation_melee_variant_1:
		case _halo2_animation_lunge_strike:
		case _halo2_animation_melee_first:
		case _halo2_animation_melee_second:
		case _halo2_animation_melee_third:
		case _halo2_animation_melee_flurry:
		case _halo2_animation_melee_variant_3:
		case _halo2_animation_throw_grenade:
		case _halo2_animation_melee_airborne:
		case _halo2_animation_melee_variant_2:
		case _halo2_animation_throw_grenade_alternate:
		case _halo2_animation_melee_after_first:
		case _halo2_animation_melee_after_second:
		case _halo2_animation_airborne_lunge_strike:
			result = !weapons_ready;
			break;
		}
	}
	/* an overlay can override even a seat animation */
	switch (string_id_halo2_to_kirk(control->channels[_unit_animation_halo2_action_channel].set_id))
	{
	case _halo2_animation_smash_ahead_or_left:
	case _halo2_animation_smash_right:
	case _halo2_animation_smash_other:
		result = !interruptible;
		break;
	case _halo2_animation_melee:
	case _halo2_animation_melee_rising:
	case _halo2_animation_melee_variant_1:
	case _halo2_animation_lunge_strike:
	case _halo2_animation_melee_first:
	case _halo2_animation_melee_second:
	case _halo2_animation_melee_third:
	case _halo2_animation_melee_flurry:
	case _halo2_animation_melee_variant_3:
	case _halo2_animation_throw_grenade:
	case _halo2_animation_melee_airborne:
	case _halo2_animation_melee_variant_2:
	case _halo2_animation_throw_grenade_alternate:
	case _halo2_animation_melee_after_first:
	case _halo2_animation_melee_after_second:
	case _halo2_animation_airborne_lunge_strike:
		result = !weapons_ready;
		break;
	}
	return result;
}

boolean unit_animation_halo2_is_playing_name(
	long unit_index,
	long name)
{
	struct unit_animation_control_halo2 const *control = unit_animation_halo2_control(unit_index);
	long mode = NONE, set = NONE;

	if (!control)
		return FALSE;
	if (control->channels[_unit_animation_halo2_action_channel].set_id == name ||
		control->channels[_unit_animation_halo2_secondary_action_channel].set_id == name)
		return TRUE;
	return unit_animation_halo2_get_current_names(unit_index, &mode, &set) && set == name;
}

#endif
