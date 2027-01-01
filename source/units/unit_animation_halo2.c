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
#include "items/weapons_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "cache/cache_files_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

FILE *platform_host_fopen(char const *path, char const *mode);

/* ---------- constants */

/* K k_animation_interrupt_event: 1 << _animation_event_interrupt (4) in triggered_events */
#define UNIT_ANIMATION_HALO2_INTERRUPT_EVENT (1 << 4)

/* ---------- private code */

#define UNIT_ANIMATION_HALO2_ID(name) string_id_halo2_resolve(_halo2##name)

/* K's UNIT_ANIMATION_STATE and UNIT_ANIMATION_CONTROL */
static struct animation_state_halo2 *unit_animation_halo2_state(
	long unit_index)
{
	return animation_state_halo2_get(unit_index);
}

/* K unit_animation_is_seat_entry (unit_seat_entry_animation.cpp @retail):
(the seats come with the vehicles' lane: no unit sits in one here) */
static boolean unit_animation_halo2_is_seat_entry(
	long unit_index)
{
	(void)unit_index;
	return FALSE;
}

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
static long unit_animation_halo2_mode_from_stance(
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

	(void)blend;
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
	/* (a changed mode or set refreshes the overlay channels, blends the
	pose over unit_animation_get_blend_time and finds the overlays in K:
	with the overlays and the pose) */
	(void)old_mode;
	(void)force;
	return result;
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

		/* (K refreshes the action and flinch overlays, blends the pose and
		finds the overlays here: with the overlays) */
		if (class_changed || type_changed)
		{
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
	/* (K unit_animation_layer_weights_advance first: with the layers) */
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

		/* (K passes object_play_animation_event and the pose's blend
		buffers: with the events and the pose) */
		animation_state_halo2_update(state);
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
						/* (K unit_action_on_animation_end may choose the next
						clip here: with the actions) */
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
	/* (otherwise K spreads resource requests over sixteen phases; the
	flinch and action overlays, the lips and the 13 poses advance next:
	with the overlays and layers) */
	return is_running;
}

/* ---------- public code: the trace (ours) */

static struct
{
	FILE *file;
	FILE *nodes; /* HALO_H2_ENGINE_NODE_TRACE */
	unsigned long hash;
	long lines;
} unit_animation_halo2_trace;

/* (HALO_H2_ENGINE_NODE_TRACE=<file>: every biped's node matrices each tick,
with what built them: its tags, its base and slow channels and its
placement. Reals in C's %a, exact) */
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
	real_matrix4x3 const *matrices;
	long count, n;

	matrices = object_halo2_node_matrices_get(index, &count);
	if (!model || !matrices)
		return;
	fprintf(unit_animation_halo2_trace.nodes, "%ld biped %ld nodes %ld awake %d model %s render %s graph %s\n", game_time,
		index & 0xFFFF, count, (int)object->awake_ticks, cache_files_halo2_tag_name(definition->model.index),
		model->render_model_index == NONE ? "-" : cache_files_halo2_tag_name(model->render_model_index),
		state->graph_tag_index == NONE ? "-" : cache_files_halo2_tag_name(state->graph_tag_index));
	fprintf(unit_animation_halo2_trace.nodes, "base %d %d flags %x rate %a frame %a slow %d %d flags %x rate %a frame %a blend %a\n",
		(int)base->animation_id.graph_index, (int)base->animation_id.index, (unsigned)base->flags, base->rate,
		base->frame_position, (int)slow->animation_id.graph_index, (int)slow->animation_id.index, (unsigned)slow->flags,
		slow->rate, slow->frame_position, state->movement_blend);
	fprintf(unit_animation_halo2_trace.nodes, "at %a %a %a forward %a %a %a up %a %a %a scale %a flags %lx\n",
		object->position.x, object->position.y, object->position.z, object->forward.i, object->forward.j, object->forward.k,
		object->up.i, object->up.j, object->up.k, object->scale, (unsigned long)object->object_flags);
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

#endif
