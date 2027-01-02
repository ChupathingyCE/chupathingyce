/*
GAME_ENGINE_CTF_HALO2.C

Halo 2's Capture the Flag and Assault (game_engine_halo2_types.h): one
engine for both. Each team (or the neutral slot, 8) has a flag or bomb,
made at its base's spawn marker; a flag is scored at its carrier's own
goal, a bomb is armed and planted at another team's. Dropped items go
home when their time runs out, when they fall below the kill plane, or
when a player of their team touches them (the touch-return option).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/ctf_assault.cpp (c_ctf_assault_engine),
K/src/game_rules/ctf_carrier_scoring.cpp (update_player),
K/src/game_rules/ctf_touch_return.cpp (on_player_at_objective),
K/src/game_rules/ctf_goal_lookup.cpp, K/include/game_rules/
ctf_assault.h and ctf_assault_engine.h; each function cites its original.

The events and their announcements (pickup, drop, returns, scores,
arming, the defender, refused actions) and the grab, score, plant and
return statistics and medals go through game_engine_events_halo2.c and
game_results_halo2.c. The bomb's blast goes through damage_apply_in_radius
(damage_halo2.c). What isn't here yet, each where Kirk has it: the
planted bomb's detonation and return effects (K ctf_return_objective_home:
effect_new_at_markers), the warning icons, the update
the host sends (build_mode_update, apply_mode_update) and the status
message.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_events_halo2.h"
#include "game/game_engine_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_results_halo2.h"
#include "game/players_halo2.h"
#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/damage_halo2.h"
#include "tag_files/tag_groups.h"
#include "units/units_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/scenario_definitions_halo2.h"
#include "../../port/common/halo2/definitions/weapon_definitions_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	CTF_HALO2_BASE_COUNT = GAME_ENGINE_HALO2_TEAM_DESIGNATOR_COUNT, /* K k_team_designator_count */
	CTF_HALO2_SLOT_COUNT = 9,           /* K k_objective_slot_count */
	CTF_HALO2_NEUTRAL_SLOT = 8,         /* K _objective_slot_neutral */
	CTF_HALO2_GOAL_COUNT = 2,           /* K k_base_goal_count */
	CTF_HALO2_MARKER_SEARCH = 8,        /* K k_marker_search_capacity */
	CTF_HALO2_PLAYER_LIMIT = 16,        /* K k_variant_player_limit */

	/* K scenario marker types and numbers */
	_ctf_halo2_marker_ctf_spawn = 0,
	_ctf_halo2_marker_ctf_goal = 1,
	_ctf_halo2_marker_assault_spawn = 2,
	CTF_HALO2_MARKER_ASSAULT_STRIDE = 2, /* K k_scenario_marker_assault_stride */
	CTF_HALO2_SPAWN_OR_GOAL_NUMBER = 0,  /* K k_ctf_spawn_or_goal_marker_number */
	CTF_HALO2_FIRST_BOUNDS_NUMBER = 1,   /* K k_ctf_first_goal_bounds_marker_number */

	/* K s_marker_entry::flags: the team modes a marker is used in */
	CTF_HALO2_MARKER_MULTI_TEAM_FLAG = 1,
	CTF_HALO2_MARKER_ONE_DEFENDER_FLAG = 2,
	CTF_HALO2_MARKER_NEUTRAL_FLAG = 4,

	/* K e_variant team modes (game_variant_validation.h) */
	_ctf_halo2_one_team_objective = 1,
	_ctf_halo2_neutral_objective = 2,
	_ctf_halo2_carrier_extra_damage = 0, /* K _variant_carrier_extra_damage */
	_ctf_halo2_carrier_speed_normal = 1, /* K e_carrier_speed_setting */
	_ctf_halo2_carrier_speed_fast = 2,

	/* K s_ctf_options::engine_flags (e_variant_engine_bit) */
	CTF_HALO2_OVERTIME_FLAG = 0x2,           /* K k_ctf_option_overtime_flag */
	CTF_HALO2_TOUCH_RETURN_FLAG = 0x4,       /* K k_ctf_touch_return_flag */
	CTF_HALO2_HOME_FLAG_TO_SCORE_FLAG = 0x8, /* K k_ctf_home_flag_to_score_flag */
	CTF_HALO2_RETAIN_CHARGE_FLAG = 0x20,     /* K k_assault_option_retain_charge_flag */
	CTF_HALO2_CARRIER_RESISTS_DAMAGE_FLAG = 1 << 6,
	CTF_HALO2_CARRIER_CAMOUFLAGE_FLAG = 1 << 7,

	/* K the slot flags */
	CTF_HALO2_AWAY_FROM_HOME_FLAG = 1 << 0,
	CTF_HALO2_PLANTED_FLAG = 1 << 1,
	CTF_HALO2_ELIGIBLE_PLAYER_NEARBY_FLAG = 1 << 2,
	CTF_HALO2_FULLY_CHARGED_FLAG = 1 << 3,

	/* K spawn zone objective conditions */
	CTF_HALO2_SPAWN_FLAG_AWAY = 1,
	CTF_HALO2_SPAWN_FLAG_HOME = 2,
	CTF_HALO2_SPAWN_BOMB_AWAY = 4,
	CTF_HALO2_SPAWN_BOMB_HOME = 8,

	CTF_HALO2_OVERRIDE_FIRST_TEAM_FLAG = 8,  /* K k_scenario_override_first_team_flag */
	CTF_HALO2_DROP_EVENT_SUPPRESSED = 1,     /* K k_drop_event_suppressed_flag */
	CTF_HALO2_UNATTENDED_SECONDS = 4,        /* K k_ctf_unattended_seconds */
	CTF_HALO2_MINIMUM_COUNTDOWN_SECONDS = 5, /* K k_ctf_minimum_countdown_ceiling_seconds */
	CTF_HALO2_DEFAULT_FUSE_SECONDS = 10,     /* K k_default_bomb_fuse_seconds */
	CTF_HALO2_CHARGE_DECAY_PER_TICK = 3,     /* K k_bomb_charge_decay_per_tick */

	/* K s_map_item_constants::pickup_radius */
	CTF_HALO2_PICKUP_RADIUS_OFFSET = 0xD8,
	/* K s_map_item_constants::detonation_damage_index */
	CTF_HALO2_DETONATION_DAMAGE_OFFSET = 0xE8,
};

#define CTF_HALO2_SLOW_CARRIER 0.75f            /* K k_carrier_speed_slow_multiplier */
#define CTF_HALO2_FAST_CARRIER 1.25f            /* K k_carrier_speed_fast_multiplier */
#define CTF_HALO2_OVERTIME_SECONDS 5.0f         /* K k_overtime_window_seconds */
#define CTF_HALO2_WARNING_SECONDS 4.0f          /* K k_action_blocked_warning_seconds */
#define CTF_HALO2_GOAL_MINIMUM_RADIUS 0.5f      /* K k_goal_minimum_radius */
#define CTF_HALO2_GOAL_LOWER_MARGIN 0.1f        /* K k_goal_lower_margin */
#define CTF_HALO2_GOAL_UPPER_MARGIN 0.9f        /* K k_goal_upper_margin */
#define CTF_HALO2_BOMB_TARGET_DISTANCE_SQUARED 0.09f /* K k_bomb_target_distance_squared */
#define CTF_HALO2_GOAL_DISTANCE_SQUARED 1.0f    /* K k_goal_trigger_distance_squared */
#define CTF_HALO2_HOME_DISTANCE 0.2f            /* K k_objective_home_distance */

/* ---------- structures */

/* K s_goal_bounds: the upright cylinder around a goal */
struct ctf_halo2_goal_bounds
{
	real radius;
	real below;
	real above;
};

/* K s_ctf_assault_state (ctf_assault_engine.h), at the start of the
match's game type state */
struct ctf_halo2_state
{
	unsigned char initialized;
	unsigned char unknown01;
	short spawn_markers[CTF_HALO2_BASE_COUNT];
	short first_goal_markers[CTF_HALO2_BASE_COUNT];
	short second_goal_markers[CTF_HALO2_BASE_COUNT];
	long neutral_spawn_marker_index;
	struct ctf_halo2_goal_bounds bounds[CTF_HALO2_GOAL_COUNT][CTF_HALO2_BASE_COUNT];
	short seconds_left[CTF_HALO2_SLOT_COUNT];
	short ticks_left_in_second[CTF_HALO2_SLOT_COUNT];
	short unattended_ticks[CTF_HALO2_SLOT_COUNT];
	unsigned char unknown14a[2];
	long top_scorers[CTF_HALO2_SLOT_COUNT];
	unsigned char flags[CTF_HALO2_SLOT_COUNT];
	unsigned char unknown179[3];
	long bomb_planters[CTF_HALO2_SLOT_COUNT];
	short charge_ticks[CTF_HALO2_SLOT_COUNT];
	unsigned char unknown1b2[2];
	long warning_ticks[CTF_HALO2_PLAYER_LIMIT];
	long defending_team;
	unsigned char unknown1f8[4];
	unsigned char can_extend_round;
	unsigned char unknown1fd[3];
	long overtime_ticks;
	unsigned short is_drop_event_suppressed;
	unsigned char unknown206[2];
};
typedef char ctf_halo2_state_check[sizeof(struct ctf_halo2_state) == 0x208 &&
	offsetof(struct ctf_halo2_state, seconds_left) == 0x114 &&
	offsetof(struct ctf_halo2_state, unattended_ticks) == 0x138 &&
	offsetof(struct ctf_halo2_state, top_scorers) == 0x14C &&
	offsetof(struct ctf_halo2_state, flags) == 0x170 &&
	offsetof(struct ctf_halo2_state, charge_ticks) == 0x1A0 ? 1 : -1];
typedef char ctf_halo2_state_fits[sizeof(struct ctf_halo2_state) <=
	sizeof(((struct game_engine_halo2_globals *)0)->game_type_state) ? 1 : -1];

/* ---------- private code: the options and the state */

static struct ctf_halo2_state *ctf_halo2_state(
	void)
{
	return (struct ctf_halo2_state *)game_engine_halo2_match_state()->game_type_state;
}

/* K s_ctf_options (the flag settings in the variant) */
static struct game_variant_halo2_flag_settings const *ctf_halo2_options(
	void)
{
	return &game_engine_halo2_variant()->settings.flag;
}

static boolean ctf_halo2_is_assault(
	void)
{
	return game_engine_halo2_match_state()->engine_index == GAME_ENGINE_HALO2_TYPE_ASSAULT;
}

/* the event group: Assault's or CTF's */
static long ctf_halo2_event_group(
	void)
{
	return ctf_halo2_is_assault() ? _game_event_halo2_group_assault : _game_event_halo2_group_ctf;
}

/* K ctf_get_objective_team: the slot's team, NONE for the neutral slot */
static long ctf_halo2_event_team(
	long slot)
{
	return slot == CTF_HALO2_NEUTRAL_SLOT ? NONE : slot;
}

/* an event of the mode's group, the cause a player (NONE: no one) */
static void ctf_halo2_send_event(
	long subtype,
	long cause_player_index,
	long effect_team)
{
	struct game_engine_event_halo2 event;

	game_engine_event_halo2_initialize(&event, ctf_halo2_event_group(), subtype);
	if (cause_player_index != NONE)
		game_engine_event_halo2_set_cause_player(&event, cause_player_index);
	event.effect_team = effect_team;
	game_engine_event_halo2_send(&event);
}

static long ctf_halo2_team_mode(
	void)
{
	return ctf_halo2_options()->objective_mode;
}

static boolean ctf_halo2_finish_countdown_started(
	void)
{
	struct main_halo2_current_game const *game = main_halo2_current_game();

	return game && game->finish_countdown_started;
}

/* K s_weapon objective_index: the item's slot, NONE for none */
static long ctf_halo2_item_slot(
	long object_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(object_index);

	return weapon ? weapon->objective_index : NONE;
}

static boolean ctf_halo2_is_carrier(
	long player_index)
{
	return game_engine_halo2_player_find_unit_item_of_type(player_index, _game_engine_halo2_weapon_objective_flag_or_bomb) != NONE;
}

static short ctf_halo2_player_team(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);

	return player ? game_engine_halo2_player_team(player) : NONE;
}

/* K ctf_get_objective_team: the slot's team, NONE for the neutral slot */
static long ctf_halo2_slot_team(
	long slot)
{
	return slot == CTF_HALO2_NEUTRAL_SLOT ? NONE : slot;
}

/* K MARKER_APPLIES: the marker is used in the variant's team mode */
static boolean ctf_halo2_marker_applies(
	unsigned short flags)
{
	long mode = ctf_halo2_team_mode();

	return ((flags & CTF_HALO2_MARKER_MULTI_TEAM_FLAG) && mode != _ctf_halo2_one_team_objective && mode != _ctf_halo2_neutral_objective) ||
		((flags & CTF_HALO2_MARKER_ONE_DEFENDER_FLAG) && mode == _ctf_halo2_one_team_objective) ||
		((flags & CTF_HALO2_MARKER_NEUTRAL_FLAG) && mode == _ctf_halo2_neutral_objective);
}

static boolean ctf_halo2_marker_position(
	long marker_index,
	real_point3d *position)
{
	struct scenario_marker_halo2 const *marker = marker_index != NONE ? game_engine_halo2_marker_get(marker_index) : NULL;

	if (!marker)
		return FALSE;
	*position = marker->position;
	return TRUE;
}

static real ctf_halo2_distance_squared(
	real_point3d const *a,
	real_point3d const *b)
{
	real di = a->x - b->x, dj = a->y - b->y, dk = a->z - b->z;

	return di * di + dj * dj + dk * dk;
}

static long ctf_halo2_goal_marker(
	struct ctf_halo2_state const *state,
	long base_index,
	long goal_index)
{
	return goal_index == 0 ? state->first_goal_markers[base_index] : state->second_goal_markers[base_index];
}

/* K s_map_item_constants::pickup_radius */
static real ctf_halo2_pickup_radius(
	void)
{
	unsigned char const *constants = game_engine_halo2_map_item_constants();
	real radius = 0.0f;

	if (constants)
		memcpy(&radius, constants + CTF_HALO2_PICKUP_RADIUS_OFFSET, sizeof(radius));
	return radius;
}

/* ---------- private code: the markers */

/* K ctf_find_scenario_markers (@retail 0x243b10): the first spawn or goal
marker numbered 0 at the base (NONE: any) used in the team mode, and the
second one if asked */
static long ctf_halo2_find_scenario_markers(
	long team_designator,
	boolean for_spawn,
	long *second_marker_index)
{
	long markers[CTF_HALO2_MARKER_SEARCH];
	long marker_type, count, i, result = NONE;

	if (for_spawn)
		marker_type = ctf_halo2_is_assault() ? _ctf_halo2_marker_assault_spawn : _ctf_halo2_marker_ctf_spawn;
	else
		marker_type = (ctf_halo2_is_assault() ? CTF_HALO2_MARKER_ASSAULT_STRIDE : 0) + _ctf_halo2_marker_ctf_goal;
	count = game_engine_halo2_marker_find_matching((short)marker_type, (short)team_designator, CTF_HALO2_SPAWN_OR_GOAL_NUMBER,
		CTF_HALO2_MARKER_SEARCH, markers);
	for (i = 0; i < count; i++)
	{
		struct scenario_marker_halo2 const *entry = game_engine_halo2_marker_get(markers[i]);

		if (entry && ctf_halo2_marker_applies(entry->flags))
		{
			if (result == NONE)
				result = markers[i];
			else
			{
				if (second_marker_index)
					*second_marker_index = markers[i];
				break;
			}
		}
	}
	return result;
}

/* K ctf_compute_goal_bounds (@retail 0x243c00): each goal's cylinder from
the base's markers numbered 1 (the first goal) or 2 (the second): out to
the farthest, at least 0.5, from the lowest to the highest, 0.1 more
below and 0.9 more above */
static void ctf_halo2_compute_goal_bounds(
	long base_index)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long goal_index;

	for (goal_index = 0; goal_index < CTF_HALO2_GOAL_COUNT; goal_index++)
	{
		long marker_index = ctf_halo2_goal_marker(state, base_index, goal_index);
		struct ctf_halo2_goal_bounds *bounds = &state->bounds[goal_index][base_index];
		long markers[CTF_HALO2_MARKER_SEARCH];
		long marker_type, count, j;
		real_point3d goal;

		if (marker_index == NONE || !ctf_halo2_marker_position(marker_index, &goal))
			continue;
		marker_type = (ctf_halo2_is_assault() ? CTF_HALO2_MARKER_ASSAULT_STRIDE : 0) + _ctf_halo2_marker_ctf_goal;
		count = game_engine_halo2_marker_find_matching((short)marker_type, (short)base_index,
			(short)(goal_index + CTF_HALO2_FIRST_BOUNDS_NUMBER), CTF_HALO2_MARKER_SEARCH, markers);
		bounds->radius = CTF_HALO2_GOAL_MINIMUM_RADIUS;
		bounds->below = 0.0f;
		bounds->above = 0.0f;
		for (j = 0; j < count; j++)
		{
			struct scenario_marker_halo2 const *other = game_engine_halo2_marker_get(markers[j]);

			if (other && ctf_halo2_marker_applies(other->flags))
			{
				real di = goal.x - other->position.x;
				real dj = goal.y - other->position.y;
				real distance = (real)sqrt(di * di + dj * dj);

				bounds->radius = distance > bounds->radius ? distance : bounds->radius;
				bounds->below = bounds->below > goal.z - other->position.z ? bounds->below : goal.z - other->position.z;
				bounds->above = bounds->above > other->position.z - goal.z ? bounds->above : other->position.z - goal.z;
			}
		}
		bounds->below += CTF_HALO2_GOAL_LOWER_MARGIN;
		bounds->above += CTF_HALO2_GOAL_UPPER_MARGIN;
	}
}

/* K ctf_get_spawn_marker (@retail 0x2421d0): where the slot's item starts */
static long ctf_halo2_get_spawn_marker(
	long slot)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();

	if (slot == CTF_HALO2_NEUTRAL_SLOT)
		return state->neutral_spawn_marker_index;
	if (slot >= 0 && slot < GAME_ENGINE_HALO2_TEAM_LIMIT)
	{
		long base_index = game_engine_halo2_find_team_designator(slot);

		if (base_index != NONE)
			return state->spawn_markers[base_index];
	}
	return NONE;
}

/* K ctf_goal_get_team (ctf_goal_lookup.cpp @retail 0x242b60): the team of
the first base with the marker as a goal, NONE */
static long ctf_halo2_goal_get_team(
	long marker_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	long base;

	for (base = 0; base < CTF_HALO2_BASE_COUNT; base++)
	{
		if (state->first_goal_markers[base] == marker_index || state->second_goal_markers[base] == marker_index)
			return game_engine_halo2_match_state()->team_designators[base];
	}
	return NONE;
}

/* ---------- private code: the items */

/* K ctf_slot_is_active (@retail 0x243a80): the rules call for an item in
the slot: a team with players (the defender's flag, or the others' bombs,
with one defender), or the neutral slot with a neutral item */
static boolean ctf_halo2_slot_is_active(
	long slot)
{
	long mode = ctf_halo2_team_mode();

	if (slot >= 0 && slot < GAME_ENGINE_HALO2_TEAM_LIMIT)
	{
		if (mode == _ctf_halo2_neutral_objective || !game_engine_halo2_team_has_players(slot))
			return FALSE;
		if (mode == _ctf_halo2_one_team_objective)
			return ctf_halo2_is_assault() ? slot != ctf_halo2_state()->defending_team : slot == ctf_halo2_state()->defending_team;
		return TRUE;
	}
	return slot == CTF_HALO2_NEUTRAL_SLOT && mode == _ctf_halo2_neutral_objective;
}

/* K ctf_apply_team_color (@retail 0x243a20): the first tint the slot's
team color, the neutral slot's too */
static void ctf_halo2_apply_team_color(
	long object_index)
{
	long slot = ctf_halo2_item_slot(object_index);
	real_rgb_color color;

	if (slot != NONE)
	{
		player_halo2_team_color((short)slot, &color);
		object_halo2_change_color_store(object_index, 0, &color);
	}
}

/* K ctf_create_objective (@retail 0x242210): the flag or bomb at the point.
(K's simulation entities come with a distributed game) */
static long ctf_halo2_create_objective(
	real_point3d const *position)
{
	long tag_index = game_engine_halo2_engine_object_definition(ctf_halo2_is_assault() ?
		_game_engine_halo2_engine_object_bomb : _game_engine_halo2_engine_object_flag);
	struct object_halo2_placement placement;

	if (tag_index == NONE)
		return NONE;
	object_halo2_placement_set_defaults(&placement, tag_index);
	placement.position = *position;
	return object_halo2_new(&placement);
}

/* K ctf_slot_spawn_objective (@retail 0x2422d0): the slot's charge, timer
and flags cleared; its item made at its spawn marker and registered */
static void ctf_halo2_slot_spawn_objective(
	long slot)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	real_point3d position;

	state->charge_ticks[slot] = NONE;
	state->seconds_left[slot] = NONE;
	state->ticks_left_in_second[slot] = 0;
	state->flags[slot] = 0;
	if (ctf_halo2_marker_position(ctf_halo2_get_spawn_marker(slot), &position))
	{
		long object_index = ctf_halo2_create_objective(&position);

		if (object_index != NONE)
			game_engine_halo2_register_objective(object_index, (short)slot);
	}
}

/* K ctf_reconcile_objective_slots (@retail 0x2423f0): one item per active
slot; the others off the list and deleted, missing ones made again */
static boolean ctf_halo2_reconcile_objective_slots(
	void)
{
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();
	long invalid[GAME_ENGINE_HALO2_OBJECTIVE_LIMIT];
	long slot_objects[CTF_HALO2_SLOT_COUNT];
	long invalid_count = 0, i;
	boolean result = TRUE;

	for (i = 0; i < CTF_HALO2_SLOT_COUNT; i++)
		slot_objects[i] = NONE;
	for (i = 0; i < globals->objective_count; i++)
	{
		long object_index = globals->objectives[i].object_index;
		long slot = ctf_halo2_item_slot(object_index);

		if (ctf_halo2_slot_is_active(slot) && slot_objects[slot] == NONE)
		{
			slot_objects[slot] = object_index;
			continue;
		}
		result = FALSE;
		invalid[invalid_count++] = object_index;
	}
	for (i = 0; i < invalid_count; i++)
	{
		game_engine_halo2_unregister_objective(invalid[i]);
		object_halo2_request_deletion(invalid[i]);
	}
	for (i = 0; i < CTF_HALO2_SLOT_COUNT; i++)
	{
		if (ctf_halo2_slot_is_active(i) && slot_objects[i] == NONE)
		{
			ctf_halo2_slot_spawn_objective(i);
			result = FALSE;
		}
	}
	return result;
}

/* K ctf_validate_objective_state (@retail 0x2447f0): the slots reconciled;
an item carried or more than 0.2 from its spawn marker is away */
static boolean ctf_halo2_validate_objective_state(
	void)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	boolean result = ctf_halo2_reconcile_objective_slots();
	long slot;

	for (slot = 0; slot < CTF_HALO2_SLOT_COUNT; slot++)
	{
		struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)slot);

		if (entry && entry->object_index != NONE && !(state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG))
		{
			if (entry->carrier_unit_index == NONE)
			{
				real_point3d position, home;

				if (!ctf_halo2_marker_position(ctf_halo2_get_spawn_marker(slot), &home))
					continue;
				object_halo2_world_position(entry->object_index, &position);
				if (!(ctf_halo2_distance_squared(&home, &position) > CTF_HALO2_HOME_DISTANCE * CTF_HALO2_HOME_DISTANCE))
					continue;
			}
			state->flags[slot] |= CTF_HALO2_AWAY_FROM_HOME_FLAG;
			result = FALSE;
		}
	}
	return result;
}

/* K ctf_has_eligible_player_nearby (@retail 0x244300): a unit inside the
pickup radius whose player's team can carry the item (any team for a
neutral item); the first such player */
static boolean ctf_halo2_has_eligible_player_nearby(
	long object_index,
	long *player_index)
{
	real radius = ctf_halo2_pickup_radius();
	long slot = ctf_halo2_item_slot(object_index);
	long team = ctf_halo2_slot_team(slot);
	real_point3d position;
	long index;

	if (slot == NONE)
		return FALSE;
	object_halo2_world_position(object_index, &position);
	for (index = players_halo2_next_index(NONE); index != NONE; index = players_halo2_next_index(index))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		long player_team = game_engine_halo2_player_team(player);

		if (player->unit_index == NONE)
			continue;
		if ((!ctf_halo2_is_assault() && player_team != team) || (ctf_halo2_is_assault() && player_team == team) ||
			ctf_halo2_team_mode() == _ctf_halo2_neutral_objective)
		{
			real_point3d unit_position;

			object_halo2_world_position(player->unit_index, &unit_position);
			if (ctf_halo2_distance_squared(&position, &unit_position) < radius * radius)
			{
				if (player_index)
					*player_index = index;
				return TRUE;
			}
		}
	}
	return FALSE;
}

/* K assault_get_bomb_target_team (@retail 0x242510): the highest team with
players and a goal under 0.3 from the planted bomb, NONE */
static long ctf_halo2_bomb_target_team(
	long object_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	long slot = ctf_halo2_item_slot(object_index);
	long result = NONE, team, goal_index;
	real_point3d position;

	if (slot == NONE || !(state->flags[slot] & CTF_HALO2_PLANTED_FLAG))
		return NONE;
	object_halo2_world_position(object_index, &position);
	for (team = 0; team < GAME_ENGINE_HALO2_TEAM_LIMIT; team++)
	{
		long base_index;

		if (!game_engine_halo2_team_has_players(team) || (base_index = game_engine_halo2_find_team_designator(team)) == NONE)
			continue;
		for (goal_index = 0; goal_index < CTF_HALO2_GOAL_COUNT; goal_index++)
		{
			real_point3d goal;

			if (ctf_halo2_marker_position(ctf_halo2_goal_marker(state, base_index, goal_index), &goal) &&
				ctf_halo2_distance_squared(&position, &goal) < CTF_HALO2_BOMB_TARGET_DISTANCE_SQUARED)
			{
				result = team;
				break;
			}
		}
	}
	return result;
}

/* K ctf_award_objective_point (@retail 0x242e00): a point for a capture or
a detonation, its statistic, and the score event (the effect the team
scored on) */
static void ctf_halo2_award_objective_point(
	long player_index,
	long team)
{
	struct game_engine_event_halo2 event;

	if (game_engine_halo2_add_player_score(1, player_index))
	{
		game_results_halo2_add_statistic(player_index & 0xFFFF, ctf_halo2_player_team(player_index),
			ctf_halo2_is_assault() ? _game_statistic_halo2_bomb_scores : _game_statistic_halo2_flag_scores, 1);
	}
	game_engine_event_halo2_initialize(&event, ctf_halo2_event_group(), _objective_event_halo2_scored);
	event.cause_player_index = player_index;
	event.cause_team = ctf_halo2_player_team(player_index);
	event.effect_team = team;
	game_engine_event_halo2_send(&event);
}

/* K ctf_return_objective_home (@retail 0x242660): a planted bomb
detonates first (unless skips_detonation or the game is finishing), which
can score for its planter; the timers and charge reset; with a spawn
marker the item is home again. A detonation's blast hurts what is near
(K damage_apply_in_radius). (The detonation and return effects come with
the effects) */
static void ctf_halo2_return_objective_home(
	long object_index,
	boolean skips_detonation)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long slot = ctf_halo2_item_slot(object_index);
	real_point3d home;

	if (slot == NONE)
		return;
	if (ctf_halo2_is_assault() && !ctf_halo2_finish_countdown_started() && !skips_detonation &&
		(state->flags[slot] & CTF_HALO2_PLANTED_FLAG))
	{
		long target_team = ctf_halo2_bomb_target_team(object_index);
		long planter_index = state->bomb_planters[slot];

		if (target_team != NONE && planter_index != NONE && player_halo2_get(planter_index))
		{
			ctf_halo2_award_objective_point(planter_index, target_team);
			state->bomb_planters[slot] = NONE;
		}
		/* the blast, with or without an effect, at the bomb for its owner
		(K damage_apply_in_radius) */
		{
			unsigned char const *constants = game_engine_halo2_map_item_constants();
			long damage_index = NONE;

			if (constants)
				memcpy(&damage_index, constants + CTF_HALO2_DETONATION_DAMAGE_OFFSET, sizeof(damage_index));
			if (damage_index != NONE)
			{
				struct object_halo2 const *bomb = object_halo2_get(object_index);
				struct damage_halo2_event damage;
				real_point3d position;

				object_halo2_world_position(object_index, &position);
				damage_halo2_event_initialize(&damage, damage_index);
				damage.owner.object_index = bomb->owner_object_index;
				damage.owner.player_index = bomb->credited_player_index;
				damage.owner.team = bomb->owner_team;
				damage.scale = 1.0f;
				damage.origin = position;
				damage.position = position;
				/* K object_get_root_location (@retail 0xba300) */
				damage.cluster_index = object_halo2_root_cluster_index(object_index);
				damage.direction.i = 0.0f;
				damage.direction.j = 0.0f;
				damage.direction.k = 1.0f;
				damage.damage_kind = _damage_halo2_bomb_blast;
				damage_halo2_apply_in_radius(&damage, NONE);
			}
		}
	}
	state->seconds_left[slot] = NONE;
	state->ticks_left_in_second[slot] = (short)game_engine_halo2_ticks_per_second();
	if (ctf_halo2_is_assault())
		state->charge_ticks[slot] = NONE;
	/* K: home before the carrier drops it */
	if (ctf_halo2_marker_position(ctf_halo2_get_spawn_marker(slot), &home))
	{
		state->flags[slot] &= (unsigned char)~(CTF_HALO2_AWAY_FROM_HOME_FLAG | CTF_HALO2_PLANTED_FLAG | CTF_HALO2_FULLY_CHARGED_FLAG);
		state->is_drop_event_suppressed |= CTF_HALO2_DROP_EVENT_SUPPRESSED;
		game_engine_halo2_return_objective(&home, object_index);
		state->is_drop_event_suppressed &= (unsigned short)~CTF_HALO2_DROP_EVENT_SUPPRESSED;
	}
}

/* K assault_plant_bomb (@retail 0x242ba0): the bomb moved to the goal, its
planter kept and its fuse started (ten seconds by default), its owner
cleared; the plant statistic, medal and event */
static void ctf_halo2_plant_bomb(
	long marker_index,
	long object_index,
	long player_index)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long slot = ctf_halo2_item_slot(object_index);
	real_point3d goal;
	struct weapon_halo2 *weapon;

	if (slot == NONE)
		return;
	if (ctf_halo2_is_assault())
	{
		/* K: even without a goal marker */
		game_results_halo2_add_statistic(player_index & 0xFFFF, ctf_halo2_player_team(player_index),
			_game_statistic_halo2_bomb_plants, 1);
		game_results_halo2_add_medal(player_index & 0xFFFF, _medal_halo2_assault_bomb_planted, 1);
	}
	if (!ctf_halo2_marker_position(marker_index, &goal))
		return;
	state->is_drop_event_suppressed |= CTF_HALO2_DROP_EVENT_SUPPRESSED;
	game_engine_halo2_return_objective(&goal, object_index);
	state->is_drop_event_suppressed &= (unsigned short)~CTF_HALO2_DROP_EVENT_SUPPRESSED;
	state->bomb_planters[slot] = player_index;
	state->seconds_left[slot] = ctf_halo2_options()->bomb_fuse_time;
	if (!state->seconds_left[slot])
		state->seconds_left[slot] = CTF_HALO2_DEFAULT_FUSE_SECONDS;
	state->ticks_left_in_second[slot] = (short)game_engine_halo2_ticks_per_second();
	state->flags[slot] |= CTF_HALO2_PLANTED_FLAG;
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_assault, _assault_event_halo2_bomb_planted);
		event.cause_player_index = player_index;
		event.cause_team = ctf_halo2_player_team(player_index);
		event.effect_team = ctf_halo2_goal_get_team(marker_index);
		game_engine_event_halo2_send(&event);
	}
	if ((weapon = weapon_halo2_get(object_index)) != NULL)
	{
		weapon->item.object.owner_object_index = NONE;
		weapon->item.object.credited_player_index = NONE;
		weapon->item.object.owner_team = NONE;
	}
}

/* K ctf_warn_action_blocked (@retail 0x2430a0): a refused score or return,
more than four seconds after the last for the player, is announced */
static void ctf_halo2_warn_action_blocked(
	long player_index,
	boolean is_score_refused)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long absolute_index = player_index & 0xFFFF;

	if (game_engine_halo2_distributed_client() || absolute_index >= CTF_HALO2_PLAYER_LIMIT)
		return;
	if (game_engine_halo2_game_time() > state->warning_ticks[absolute_index])
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, ctf_halo2_event_group(),
			is_score_refused ? _ctf_event_halo2_score_refused : _objective_event_halo2_return_refused);
		event.cause_player_index = player_index;
		event.cause_team = ctf_halo2_player_team(player_index);
		game_engine_event_halo2_send(&event);
		state->warning_ticks[absolute_index] = game_engine_halo2_game_time() +
			(long)((real)game_engine_halo2_ticks_per_second() * CTF_HALO2_WARNING_SECONDS);
	}
}

/* K ctf_update_overtime_eligibility (@retail 0x2431a0): with overtime on,
a carried item, a planted bomb or a player near an item of the player's
team keeps the round going */
static void ctf_halo2_update_overtime_eligibility(
	void)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long slot;

	state->can_extend_round = FALSE;
	if (!(ctf_halo2_options()->flags & CTF_HALO2_OVERTIME_FLAG))
		return;
	for (slot = 0; slot < CTF_HALO2_SLOT_COUNT; slot++)
	{
		struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)slot);

		if (entry)
		{
			unsigned char flags = state->flags[slot];
			boolean at_home = !(flags & CTF_HALO2_AWAY_FROM_HOME_FLAG);

			if (entry->carrier_player_index != NONE || (flags & CTF_HALO2_ELIGIBLE_PLAYER_NEARBY_FLAG) ||
				(ctf_halo2_is_assault() && (flags & CTF_HALO2_PLANTED_FLAG)) ||
				(at_home && ctf_halo2_has_eligible_player_nearby(entry->object_index, NULL)))
			{
				state->can_extend_round = TRUE;
				return;
			}
		}
	}
}

/* K ctf_announce_defending_team (@retail 0x243250): the sole defender
named, to one player or (NONE) to all */
static void ctf_halo2_announce_defending_team(
	long player_index)
{
	struct game_engine_event_halo2 event;

	if (game_engine_halo2_distributed_client() || ctf_halo2_team_mode() != _ctf_halo2_one_team_objective)
		return;
	game_engine_event_halo2_initialize(&event, ctf_halo2_event_group(), _objective_event_halo2_defending_team);
	event.cause_team = ctf_halo2_state()->defending_team;
	event.recipient_player_index = player_index;
	game_engine_event_halo2_send(&event);
}

/* K ctf_set_defending_team (@retail 0x2432e0): the items deleted, the new
defender, the bases assigned again and the items made again; overtime
cleared; the defender announced */
static void ctf_halo2_set_defending_team(
	long team)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long slot;

	if (!game_engine_halo2_distributed_client())
		game_engine_halo2_delete_all_objectives();
	state->defending_team = team;
	if (!game_engine_halo2_distributed_client())
	{
		game_engine_halo2_assign_team_designators();
		for (slot = 0; slot < CTF_HALO2_SLOT_COUNT; slot++)
		{
			if (ctf_halo2_slot_is_active(slot))
				ctf_halo2_slot_spawn_objective(slot);
		}
	}
	state->overtime_ticks = 0;
	ctf_halo2_announce_defending_team(NONE);
}

/* K ctf_slot_select_top_scorer (@retail 0x240740): the player with the
most kills on the item's team (anyone for a neutral item), the first in a
tie */
static void ctf_halo2_select_top_scorer(
	long object_index)
{
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();
	long slot = ctf_halo2_item_slot(object_index);
	long best = NONE, most_kills = (long)0x80000000UL, index;

	for (index = players_halo2_next_index(NONE); index != NONE; index = players_halo2_next_index(index))
	{
		if (slot == CTF_HALO2_NEUTRAL_SLOT || game_engine_halo2_player_team(player_halo2_get(index)) == slot)
		{
			long kills = globals->statborg.players[index & 0xFFFF].kills;

			if (kills > most_kills)
			{
				best = index;
				most_kills = kills;
			}
		}
	}
	if (slot >= 0 && slot < CTF_HALO2_SLOT_COUNT)
		ctf_halo2_state()->top_scorers[slot] = best;
}

/* K ctf_objective_update (@retail 0x240820): an item's nearby players, its
return timer or fuse (paused by a nearby player, but not on an armed
bomb), its return when the time runs out or below the kill plane, and the
top scorer, with the unattended and automatic return events. (The
holder's results and the local HUD warnings come with them) */
static void ctf_halo2_objective_update(
	long object_index)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long slot = ctf_halo2_item_slot(object_index);
	unsigned long ceiling = (unsigned long)ctf_halo2_options()->reset_time;
	struct game_engine_halo2_objective const *entry;
	boolean carried, at_home, nearby = FALSE, armed;
	long nearby_player_index = NONE;
	long ticks_per_second = game_engine_halo2_ticks_per_second();
	short seconds_left;

	if (slot == NONE)
		return;
	entry = game_engine_halo2_find_objective_entry((short)slot);
	if (ceiling <= CTF_HALO2_MINIMUM_COUNTDOWN_SECONDS)
		ceiling = CTF_HALO2_MINIMUM_COUNTDOWN_SECONDS;
	if (game_engine_halo2_distributed_client() || slot < 0 || slot >= CTF_HALO2_SLOT_COUNT || !entry)
		return;
	carried = entry->carrier_player_index != NONE;
	at_home = !(state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG);
	armed = ctf_halo2_is_assault() && (state->flags[slot] & CTF_HALO2_FULLY_CHARGED_FLAG) != 0;
	/* K ctf_assault.cpp:2154: the carrier's place in the game results (a
	bomb's type follows a flag's) */
	if (carried)
		game_results_halo2_record_objective_holder(entry->carrier_player_index,
			_game_results_halo2_objective_flag + ctf_halo2_is_assault(), entry->slot);
	if ((carried || at_home) && state->seconds_left[slot] != NONE)
		state->seconds_left[slot] = NONE;
	/* K: a bomb at home skips the test and clears the bit */
	if (!(ctf_halo2_is_assault() && at_home) && ctf_halo2_has_eligible_player_nearby(object_index, &nearby_player_index))
	{
		/* only a new arrival at an item left alone for a while is announced */
		if (!(state->flags[slot] & CTF_HALO2_ELIGIBLE_PLAYER_NEARBY_FLAG) &&
			state->unattended_ticks[slot] > CTF_HALO2_UNATTENDED_SECONDS * ticks_per_second)
		{
			ctf_halo2_send_event(ctf_halo2_is_assault() ? _assault_event_halo2_player_near_unattended :
				_ctf_event_halo2_player_near_unattended, nearby_player_index, ctf_halo2_event_team(slot));
		}
		state->flags[slot] |= CTF_HALO2_ELIGIBLE_PLAYER_NEARBY_FLAG;
		nearby = TRUE;
		state->unattended_ticks[slot] = 0;
	}
	else
	{
		if (!at_home && !carried)
			state->unattended_ticks[slot]++;
		else
			state->unattended_ticks[slot] = 0;
		state->flags[slot] &= (unsigned char)~CTF_HALO2_ELIGIBLE_PLAYER_NEARBY_FLAG;
	}
	seconds_left = state->seconds_left[slot];
	if (seconds_left != NONE && (armed || !nearby))
	{
		long ticks_left = state->ticks_left_in_second[slot] - 1;

		if (ticks_left < 0)
			ticks_left = 0;
		else if (ticks_left > ticks_per_second)
			ticks_left = ticks_per_second;
		state->ticks_left_in_second[slot] = (short)ticks_left;
		if (ticks_left == 0)
		{
			long next = seconds_left - 1;

			state->seconds_left[slot] = (short)(next < 0 ? 0 : ((unsigned long)next > ceiling ? (long)ceiling : next));
			if (state->seconds_left[slot] == 0)
			{
				struct weapon_halo2 const *weapon = weapon_halo2_get(object_index);

				if (!carried && weapon && ((weapon->item.object.object_flags >> _object_halo2_in_clusters_bit) & 1))
				{
					/* K: a fuse running out isn't announced as a return */
					if (!(ctf_halo2_is_assault() && (state->flags[slot] & CTF_HALO2_PLANTED_FLAG)) &&
						(state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG))
					{
						ctf_halo2_send_event(_objective_event_halo2_returned_automatically, NONE, ctf_halo2_event_team(slot));
					}
					ctf_halo2_return_objective_home(object_index, FALSE);
				}
				else
					state->ticks_left_in_second[slot] = (short)ticks_per_second;
			}
			else
				state->ticks_left_in_second[slot] = (short)ticks_per_second;
		}
	}
	if (game_engine_halo2_item_is_below_kill_plane(object_index))
	{
		ctf_halo2_send_event(_objective_event_halo2_returned_automatically, NONE, ctf_halo2_event_team(slot));
		ctf_halo2_return_objective_home(object_index, FALSE);
	}
	ctf_halo2_select_top_scorer(object_index);
}

/* K assault_is_in_arming_zone (@retail 0x244680): inside the cylinder of a
goal at another base whose team has players, its wall, top and bottom
out */
static boolean ctf_halo2_is_in_arming_zone(
	long team,
	long unit_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();
	short own_base = game_engine_halo2_find_team_designator(team);
	real_point3d position;
	long base, goal_index;

	object_halo2_world_position(unit_index, &position);
	for (base = 0; base < CTF_HALO2_BASE_COUNT; base++)
	{
		short base_team = globals->team_designators[base];

		if (base == own_base || base_team == NONE || !game_engine_halo2_team_has_players(base_team))
			continue;
		for (goal_index = 0; goal_index < CTF_HALO2_GOAL_COUNT; goal_index++)
		{
			struct ctf_halo2_goal_bounds const *bounds = &state->bounds[goal_index][base];
			real_point3d marker;

			if (ctf_halo2_marker_position(ctf_halo2_goal_marker(state, base, goal_index), &marker))
			{
				real dx = position.x - marker.x, dy = position.y - marker.y;

				if (dx * dx + dy * dy < bounds->radius * bounds->radius &&
					bounds->above > position.z - marker.z && bounds->below > marker.z - position.z)
				{
					return TRUE;
				}
			}
		}
	}
	return FALSE;
}

/* K ctf_find_nearby_goal (@retail 0x242ef0): a goal under one unit from
the carrier: a flag's own team's, a bomb's another team's (the defender's
only, in one-sided Assault); the last matching team's */
static long ctf_halo2_find_nearby_goal(
	real_point3d const *position,
	long team)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	long result = NONE, candidate, goal_index;

	for (candidate = 0; candidate < GAME_ENGINE_HALO2_TEAM_LIMIT; candidate++)
	{
		long base;

		if (!game_engine_halo2_team_has_players(candidate) || (base = game_engine_halo2_find_team_designator(candidate)) == NONE)
			continue;
		for (goal_index = 0; goal_index < CTF_HALO2_GOAL_COUNT; goal_index++)
		{
			long marker_index = ctf_halo2_goal_marker(state, base, goal_index);
			boolean valid;
			real_point3d marker;

			if (ctf_halo2_team_mode() == _ctf_halo2_one_team_objective && ctf_halo2_is_assault())
				valid = candidate != team && candidate == state->defending_team;
			else
				valid = ctf_halo2_is_assault() ? candidate != team : candidate == team;
			if (valid && ctf_halo2_marker_position(marker_index, &marker) &&
				ctf_halo2_distance_squared(position, &marker) < CTF_HALO2_GOAL_DISTANCE_SQUARED)
			{
				result = marker_index;
				break;
			}
		}
	}
	return result;
}

/* ---------- private code: the row */

/* K c_ctf_assault_engine::set_up_for_map (@retail 0x240160): each base's
spawn and goals, the neutral spawn; the timers, top scorers and planters
cleared */
static boolean ctf_halo2_set_up_for_map(
	void)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long i;

	memset(state, 0, sizeof(*state));
	for (i = 0; i < CTF_HALO2_BASE_COUNT; i++)
		state->second_goal_markers[i] = NONE;
	for (i = 0; i < CTF_HALO2_BASE_COUNT; i++)
	{
		long second = NONE;

		state->spawn_markers[i] = (short)ctf_halo2_find_scenario_markers(i, TRUE, NULL);
		state->first_goal_markers[i] = (short)ctf_halo2_find_scenario_markers(i, FALSE, &second);
		state->second_goal_markers[i] = (short)second;
		ctf_halo2_compute_goal_bounds(i);
	}
	state->neutral_spawn_marker_index = ctf_halo2_find_scenario_markers(NONE, TRUE, NULL);
	state->initialized = TRUE;
	for (i = 0; i < CTF_HALO2_SLOT_COUNT; i++)
	{
		state->seconds_left[i] = NONE;
		state->top_scorers[i] = NONE;
		state->bomb_planters[i] = NONE;
	}
	return TRUE;
}

/* K c_ctf_assault_engine::can_use_base (@retail 0x2420a0): a base with a
spawn or a goal */
static boolean ctf_halo2_can_use_base(
	long base_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();

	return state->spawn_markers[base_index] != NONE || state->first_goal_markers[base_index] != NONE;
}

/* K c_ctf_assault_engine::get_first_team (@retail 0x2413c0): the defender,
or the map's override, the first team with players */
static long ctf_halo2_get_first_team(
	void)
{
	struct scenario_halo2 const *scenario = scenario_halo2_get();

	if (scenario && (scenario->flags & CTF_HALO2_OVERRIDE_FIRST_TEAM_FLAG))
		return game_engine_halo2_next_playing_team(NONE);
	return ctf_halo2_state()->defending_team;
}

/* K c_ctf_assault_engine::on_game_started (@retail 0x240290): the sole
defender chosen, and the starting items made */
static void ctf_halo2_on_game_started(
	void)
{
	long slot;

	if (game_engine_halo2_distributed_client())
		return;
	if (ctf_halo2_team_mode() == _ctf_halo2_one_team_objective)
		ctf_halo2_state()->defending_team = game_engine_halo2_next_playing_team(NONE);
	for (slot = 0; slot < CTF_HALO2_SLOT_COUNT; slot++)
	{
		if (ctf_halo2_slot_is_active(slot))
			ctf_halo2_slot_spawn_objective(slot);
	}
}

/* K c_ctf_assault_engine::on_round_state_changed (@retail 0x241fc0): at a
round's start, the next defender (or the same one) */
static void ctf_halo2_on_round_state_changed(
	long round_state)
{
	if (round_state == _game_engine_halo2_round_active)
	{
		long team = ctf_halo2_state()->defending_team;
		long next = game_engine_halo2_next_playing_team(team);

		if (team != NONE && next == NONE)
			next = team;
		ctf_halo2_set_defending_team(next);
	}
}

/* K c_ctf_assault_engine::get_player_speed_multiplier (@retail 0x240e30) */
static real ctf_halo2_get_player_speed_multiplier(
	long player_index)
{
	if (!ctf_halo2_is_carrier(player_index))
		return 1.0f;
	switch (ctf_halo2_options()->carrier_speed)
	{
	case _ctf_halo2_carrier_speed_normal:
		return 1.0f;
	case _ctf_halo2_carrier_speed_fast:
		return CTF_HALO2_FAST_CARRIER;
	default:
		return CTF_HALO2_SLOW_CARRIER;
	}
}

/* K c_ctf_assault_engine::player_has_bonus (@retail 0x242010) */
static boolean ctf_halo2_player_has_bonus(
	long player_index,
	long bonus)
{
	struct game_variant_halo2_flag_settings const *options = ctf_halo2_options();

	if (!ctf_halo2_is_carrier(player_index))
		return game_engine_halo2_default_player_has_bonus(player_index, bonus);
	if (bonus == _game_engine_halo2_bonus_extra_damage)
		return options->carrier_damage == _ctf_halo2_carrier_extra_damage;
	if (bonus == _game_engine_halo2_bonus_damage_resistance)
		return (options->flags & CTF_HALO2_CARRIER_RESISTS_DAMAGE_FLAG) != 0;
	if (bonus == _game_engine_halo2_bonus_camouflage)
		return (options->flags & CTF_HALO2_CARRIER_CAMOUFLAGE_FLAG) != 0;
	return FALSE;
}

/* K c_ctf_assault_engine::get_round_ticks_remaining (@retail 0x241320): in
the last five seconds, the larger of the clock and overtime; an update
sets overtime to five seconds while the round can go on, or counts it
down */
static long ctf_halo2_get_round_ticks_remaining(
	long ticks,
	boolean updates_overtime,
	boolean allows_overtime)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long ticks_per_second = game_engine_halo2_ticks_per_second();

	if ((real)ticks / (real)ticks_per_second <= CTF_HALO2_OVERTIME_SECONDS)
	{
		if (updates_overtime)
		{
			if (allows_overtime && (ctf_halo2_options()->flags & CTF_HALO2_OVERTIME_FLAG))
			{
				if (state->can_extend_round)
					state->overtime_ticks = (long)((real)ticks_per_second * CTF_HALO2_OVERTIME_SECONDS);
				else
					state->overtime_ticks--;
			}
			else
				state->overtime_ticks = 0;
		}
		if (ticks <= state->overtime_ticks)
			ticks = state->overtime_ticks;
	}
	return ticks;
}

/* K c_ctf_assault_engine::meets_objective_conditions (@retail 0x2413f0):
a zone's home or away test on the player's team's item (the defender's,
with one defender); a missing item passes */
static boolean ctf_halo2_meets_objective_conditions(
	long player_index,
	unsigned long conditions)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	boolean assault = ctf_halo2_is_assault();
	boolean flag_test = (conditions & CTF_HALO2_SPAWN_FLAG_AWAY) || ((conditions & CTF_HALO2_SPAWN_FLAG_HOME) && !assault);
	boolean bomb_test = (conditions & CTF_HALO2_SPAWN_BOMB_AWAY) || ((conditions & CTF_HALO2_SPAWN_BOMB_HOME) && assault);
	unsigned long away_bit, home_bit;
	long team;

	if (flag_test)
	{
		away_bit = CTF_HALO2_SPAWN_FLAG_AWAY;
		home_bit = CTF_HALO2_SPAWN_FLAG_HOME;
	}
	else if (bomb_test)
	{
		away_bit = CTF_HALO2_SPAWN_BOMB_AWAY;
		home_bit = CTF_HALO2_SPAWN_BOMB_HOME;
	}
	else
		return TRUE;
	team = ctf_halo2_team_mode() == _ctf_halo2_one_team_objective ? state->defending_team : ctf_halo2_player_team(player_index);
	if (team >= 0 && team < CTF_HALO2_SLOT_COUNT && game_engine_halo2_find_objective_entry((short)team))
	{
		boolean at_home = !(state->flags[team] & CTF_HALO2_AWAY_FROM_HOME_FLAG);

		if (((conditions & away_bit) && at_home) || ((conditions & home_bit) && !at_home))
			return FALSE;
	}
	return TRUE;
}

/* K c_ctf_assault_engine::can_pick_up_objective (@retail 0x241520): only
in an active round; never a friendly flag, an enemy bomb or a planted
bomb */
static boolean ctf_halo2_can_pick_up_objective(
	long player_index,
	long object_index)
{
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();
	long slot;

	if (globals->round_state != _game_engine_halo2_round_active ||
		(!game_engine_halo2_distributed_client() && globals->requested_round_state != _game_engine_halo2_round_active))
	{
		return FALSE;
	}
	if (player_index == NONE || object_index == NONE)
		return TRUE;
	slot = ctf_halo2_item_slot(object_index);
	if (game_engine_halo2_weapon_objective_type(object_index) == _game_engine_halo2_weapon_objective_flag_or_bomb && slot != NONE)
	{
		long team = ctf_halo2_player_team(player_index);

		if (ctf_halo2_is_assault() && (ctf_halo2_state()->flags[slot] & CTF_HALO2_PLANTED_FLAG))
			return FALSE;
		if (slot != CTF_HALO2_NEUTRAL_SLOT && ((!ctf_halo2_is_assault() && slot == team) || (ctf_halo2_is_assault() && slot != team)))
			return FALSE;
	}
	return TRUE;
}

/* K c_ctf_assault_engine::on_objective_registered (@retail 0x240fe0) */
static void ctf_halo2_on_objective_registered(
	long object_index)
{
	ctf_halo2_apply_team_color(object_index);
}

/* K c_ctf_assault_engine::on_objective_picked_up (@retail 0x240ff0): away
from home, not planted, no timer; a grab from home counts (and for a flag
earns the medal), and the pickup is announced */
static void ctf_halo2_on_objective_picked_up(
	long object_index,
	long unit_index)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long player_index = unit ? unit->controlling_player : NONE;
	long slot;

	if (game_engine_halo2_distributed_client() ||
		game_engine_halo2_weapon_objective_type(object_index) != _game_engine_halo2_weapon_objective_flag_or_bomb ||
		(slot = ctf_halo2_item_slot(object_index)) == NONE || slot < 0 || slot >= CTF_HALO2_SLOT_COUNT)
	{
		return;
	}
	/* K: taking a dropped item earns no grab */
	if (player_index != NONE && !(state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG))
	{
		if (!ctf_halo2_is_assault())
		{
			game_results_halo2_add_statistic(player_index & 0xFFFF, ctf_halo2_player_team(player_index),
				_game_statistic_halo2_flags_grabbed, 1);
			game_results_halo2_add_medal(player_index & 0xFFFF, _medal_halo2_ctf_flag_grab, 1);
		}
		else
		{
			game_results_halo2_add_statistic(player_index & 0xFFFF, ctf_halo2_player_team(player_index),
				_game_statistic_halo2_bombs_grabbed, 1);
		}
	}
	state->flags[slot] |= CTF_HALO2_AWAY_FROM_HOME_FLAG;
	state->flags[slot] &= (unsigned char)~CTF_HALO2_PLANTED_FLAG;
	state->seconds_left[slot] = NONE;
	state->ticks_left_in_second[slot] = 0;
	if (player_index != NONE)
		ctf_halo2_send_event(_objective_event_halo2_picked_up, player_index, ctf_halo2_event_team(slot));
}

/* K c_ctf_assault_engine::on_objective_dropped (@retail 0x2411b0): away
from home, the return timer starts (cleared at home); a bomb keeps its
charge only away from home with retain charge; the drop is announced,
unless a plant or a return moved it */
static void ctf_halo2_on_objective_dropped(
	long object_index,
	long unit_index)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	struct game_variant_halo2_flag_settings const *options = ctf_halo2_options();
	struct unit_halo2 const *unit = unit_halo2_get(unit_index);
	long slot;

	if (game_engine_halo2_distributed_client() ||
		game_engine_halo2_weapon_objective_type(object_index) != _game_engine_halo2_weapon_objective_flag_or_bomb ||
		(slot = ctf_halo2_item_slot(object_index)) < 0 || slot >= CTF_HALO2_SLOT_COUNT)
	{
		return;
	}
	if (state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG)
	{
		/* K: only the setting's low half */
		state->seconds_left[slot] = (short)options->reset_time;
		state->ticks_left_in_second[slot] = (short)game_engine_halo2_ticks_per_second();
	}
	else
	{
		state->seconds_left[slot] = NONE;
		state->ticks_left_in_second[slot] = 0;
	}
	if (ctf_halo2_is_assault() &&
		(!(state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG) || !(options->flags & CTF_HALO2_RETAIN_CHARGE_FLAG)))
	{
		state->charge_ticks[slot] = NONE;
	}
	if (unit && unit->controlling_player != NONE && !(state->is_drop_event_suppressed & CTF_HALO2_DROP_EVENT_SUPPRESSED))
		ctf_halo2_send_event(_objective_event_halo2_dropped, unit->controlling_player, ctf_halo2_event_team(slot));
}

/* K c_ctf_assault_engine::update_player (ctf_carrier_scoring.cpp @retail
0x2403b0): a carrier on foot charges a bomb in an arming zone (it loses
charge outside), or at a goal scores the flag or plants the armed bomb;
with the home-flag rule, a capture needs the carrier's own flag home.
The arming is announced as it starts and as the bomb is armed; a
carrier without the camouflage bonus keeps half camouflage at most */
static void ctf_halo2_update_player(
	long player_index)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct unit_halo2 const *unit;
	long weapon_index, slot, team, goal;
	real_point3d position;
	boolean allowed = TRUE;

	if (game_engine_halo2_distributed_client() || !game_engine_halo2_is_round_active() || !player ||
		player->unit_index == NONE || !(unit = unit_halo2_get(player->unit_index)))
	{
		return;
	}
	weapon_index = unit->primary_weapon_slot >= 0 ? unit->weapon_object_indices[unit->primary_weapon_slot] : NONE;
	if (unit->parent_seat_index != NONE || weapon_index == NONE ||
		game_engine_halo2_weapon_objective_type(weapon_index) != _game_engine_halo2_weapon_objective_flag_or_bomb ||
		ctf_halo2_finish_countdown_started())
	{
		return;
	}
	if ((slot = ctf_halo2_item_slot(weapon_index)) == NONE)
		return;
	/* K: without the carrier's camouflage bonus, half camouflage at most */
	if (!game_engine_halo2_player_has_bonus(player_index, _game_engine_halo2_bonus_camouflage))
		game_engine_halo2_player_weaken_camouflage(player_index);
	team = game_engine_halo2_player_team(player);
	if (ctf_halo2_is_assault() && !(state->flags[slot] & CTF_HALO2_FULLY_CHARGED_FLAG))
	{
		if (team == NONE)
			return;
		if (ctf_halo2_is_in_arming_zone(team, player->unit_index))
		{
			long required = (long)ctf_halo2_options()->bomb_arming_time * game_engine_halo2_ticks_per_second();
			long ticks;

			if (state->charge_ticks[slot] == NONE)
				ctf_halo2_send_event(_assault_event_halo2_arming_started, player_index, NONE);
			ticks = state->charge_ticks[slot] + 1;
			ticks = ticks < required ? ticks : required;
			state->charge_ticks[slot] = (short)ticks;
			if ((short)ticks == required)
			{
				state->flags[slot] |= CTF_HALO2_FULLY_CHARGED_FLAG | CTF_HALO2_AWAY_FROM_HOME_FLAG;
				ctf_halo2_send_event(_assault_event_halo2_bomb_armed, player_index, NONE);
			}
		}
		else
		{
			long ticks = state->charge_ticks[slot] - CTF_HALO2_CHARGE_DECAY_PER_TICK;

			state->charge_ticks[slot] = (short)(ticks > NONE ? ticks : NONE);
		}
		return;
	}
	object_halo2_world_position(player->unit_index, &position);
	if ((goal = ctf_halo2_find_nearby_goal(&position, team)) == NONE)
		return;
	if ((ctf_halo2_options()->flags & CTF_HALO2_HOME_FLAG_TO_SCORE_FLAG) &&
		ctf_halo2_team_mode() != _ctf_halo2_one_team_objective && ctf_halo2_team_mode() != _ctf_halo2_neutral_objective &&
		!ctf_halo2_is_assault())
	{
		allowed = team >= 0 && team < CTF_HALO2_SLOT_COUNT && game_engine_halo2_find_objective_entry((short)team) ?
			!(state->flags[team] & CTF_HALO2_AWAY_FROM_HOME_FLAG) : FALSE;
	}
	if (!allowed)
	{
		ctf_halo2_warn_action_blocked(player_index, TRUE);
		return;
	}
	if (ctf_halo2_is_assault())
		ctf_halo2_plant_bomb(goal, weapon_index, player_index);
	else
	{
		/* K ctf_carrier_scoring.cpp:142 */
		game_results_halo2_record_flag_score(player_index, _game_results_halo2_objective_flag, slot);
		ctf_halo2_award_objective_point(player_index, ctf_halo2_slot_team(slot));
		ctf_halo2_return_objective_home(weapon_index, FALSE);
	}
}

/* K c_ctf_assault_engine::on_player_at_objective (ctf_touch_return.cpp
@retail 0x241620): a player's own flag, or another team's bomb, away from
home goes home at a touch with touch return; without it, a warning. (The
return counts (a flag's earns the medal) and is announced */
static void ctf_halo2_on_player_at_objective(
	long player_index,
	long object_index)
{
	struct ctf_halo2_state *state = ctf_halo2_state();
	long slot = ctf_halo2_item_slot(object_index);
	long team = ctf_halo2_player_team(player_index);

	if (slot == NONE || slot == CTF_HALO2_NEUTRAL_SLOT || slot < 0 || slot >= CTF_HALO2_SLOT_COUNT)
		return;
	if ((!ctf_halo2_is_assault() && slot == team) || (ctf_halo2_is_assault() && slot != team))
	{
		if (ctf_halo2_options()->flags & CTF_HALO2_TOUCH_RETURN_FLAG)
		{
			if (!game_engine_halo2_distributed_client() && !ctf_halo2_finish_countdown_started() &&
				(state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG))
			{
				game_results_halo2_add_statistic(player_index & 0xFFFF, team, ctf_halo2_is_assault() ?
					_game_statistic_halo2_bomb_returns : _game_statistic_halo2_flag_returns, 1);
				if (!ctf_halo2_is_assault())
					game_results_halo2_add_medal(player_index & 0xFFFF, _medal_halo2_ctf_flag_returned, 1);
				ctf_halo2_send_event(_objective_event_halo2_returned_by_player, player_index, ctf_halo2_event_team(slot));
				ctf_halo2_return_objective_home(object_index, FALSE);
			}
		}
		else if (state->flags[slot] & CTF_HALO2_AWAY_FROM_HOME_FLAG)
			ctf_halo2_warn_action_blocked(player_index, FALSE);
	}
}

/* K c_ctf_assault_engine::get_kill_event (@retail 0x240f90): a credited
kill of a carrier is announced as such */
static long ctf_halo2_get_kill_event(
	long killer,
	long victim,
	boolean kill_uncredited)
{
	if (killer != NONE && victim != NONE && !kill_uncredited &&
		game_engine_halo2_player_find_unit_item_of_type(victim, _game_engine_halo2_weapon_objective_flag_or_bomb) != NONE)
	{
		return ctf_halo2_is_assault() ? _match_event_halo2_bomb_carrier_killed : _match_event_halo2_flag_carrier_killed;
	}
	return NONE;
}

/* K c_ctf_assault_engine::on_player_ready (@retail 0x240300): the opening
announcement to a new player with a team, and the sole defender's name */
static void ctf_halo2_on_player_ready(
	long player_index)
{
	if (game_engine_halo2_distributed_client() || ctf_halo2_player_team(player_index) == NONE)
		return;
	game_engine_halo2_send_opening_event(ctf_halo2_event_group(), _objective_event_halo2_player_ready, player_index);
	if (ctf_halo2_team_mode() == _ctf_halo2_one_team_objective)
		ctf_halo2_announce_defending_team(player_index);
}

/* K c_ctf_assault_engine::update (@retail 0x240d70): in an active round,
the items checked and updated and overtime looked at; a sole defender
without players ends the round with no winner */
static void ctf_halo2_update(
	void)
{
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();
	long slot;

	if (globals->round_state != _game_engine_halo2_round_active ||
		(!game_engine_halo2_distributed_client() && globals->requested_round_state != _game_engine_halo2_round_active))
	{
		return;
	}
	if (!game_engine_halo2_distributed_client())
		ctf_halo2_validate_objective_state();
	for (slot = 0; slot < CTF_HALO2_SLOT_COUNT; slot++)
	{
		struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)slot);

		if (entry)
			ctf_halo2_objective_update(entry->object_index);
	}
	if (!game_engine_halo2_distributed_client())
	{
		ctf_halo2_update_overtime_eligibility();
		if (ctf_halo2_team_mode() == _ctf_halo2_one_team_objective)
		{
			long team = ctf_halo2_state()->defending_team;

			if (team >= 0 && team < GAME_ENGINE_HALO2_TEAM_LIMIT && !game_engine_halo2_team_has_players(team))
				game_engine_halo2_win_round(NONE, FALSE);
		}
	}
}

/* (ours, for the log) each base's spawn and goals, at the start */
static void ctf_halo2_describe_map(
	void (*print)(char const *format, ...))
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	long i;

	print("halo2 game engine: start: %s pickup radius %.3f, reset time %ld, carrier speed %ld, flags %08lx",
		ctf_halo2_is_assault() ? "assault" : "ctf", ctf_halo2_pickup_radius(), (long)ctf_halo2_options()->reset_time,
		(long)ctf_halo2_options()->carrier_speed, (unsigned long)ctf_halo2_options()->flags);
	for (i = 0; i < CTF_HALO2_BASE_COUNT; i++)
	{
		real_point3d spawn, goal;

		if (state->spawn_markers[i] == NONE && state->first_goal_markers[i] == NONE)
			continue;
		spawn.x = spawn.y = spawn.z = 0.0f;
		goal = spawn;
		ctf_halo2_marker_position(state->spawn_markers[i], &spawn);
		ctf_halo2_marker_position(state->first_goal_markers[i], &goal);
		print("halo2 game engine: start: %s base %ld: spawn %d at %.2f %.2f %.2f, goals %d %d, the first at %.2f %.2f %.2f "
			"radius %.2f", ctf_halo2_is_assault() ? "assault" : "ctf", i, (int)state->spawn_markers[i], spawn.x, spawn.y, spawn.z,
			(int)state->first_goal_markers[i], (int)state->second_goal_markers[i], goal.x, goal.y, goal.z, state->bounds[0][i].radius);
	}
}

/* (ours, for the log) the defender and each item: its slot, object,
carrier, flags, return time and charge, and a loose item's place */
static void ctf_halo2_describe_state(
	char *line,
	long size)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	long used, slot;

	used = snprintf(line, (size_t)size, "%s defender %ld", ctf_halo2_is_assault() ? "assault" : "ctf", state->defending_team);
	for (slot = 0; slot < CTF_HALO2_SLOT_COUNT && used < size - 1; slot++)
	{
		struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)slot);

		if (!entry)
			continue;
		/* (flags without the nearby bit and the seconds left, not the ticks, so a line means a change) */
		used += snprintf(line + used, (size_t)(size - used), "; slot %ld: object %08lx carrier %ld flags %x seconds %d charge %d",
			slot, (unsigned long)entry->object_index,
			entry->carrier_player_index != NONE ? entry->carrier_player_index & 0xFFFF : NONE,
			(unsigned)(state->flags[slot] & ~CTF_HALO2_ELIGIBLE_PLAYER_NEARBY_FLAG), (int)state->seconds_left[slot],
			(int)state->charge_ticks[slot]);
		if (entry->object_index != NONE && entry->carrier_unit_index == NONE && used < size - 1)
		{
			real_point3d position;

			object_halo2_world_position(entry->object_index, &position);
			used += snprintf(line + used, (size_t)(size - used), " at %.2f %.2f %.2f", position.x, position.y, position.z);
		}
	}
}

/* ---------- private code: the HUD */

/* K ctf_assault.cpp */
#define CTF_HALO2_BOMB_MARKER_BASE_HEIGHT 0.1f /* K k_bomb_marker_base_height */
#define CTF_HALO2_FLAG_MARKER_BASE_HEIGHT 0.8f /* K k_flag_marker_base_height */
#define CTF_HALO2_SITE_RING_HEIGHT 0.4f        /* K k_site_ring_height */
#define CTF_HALO2_SITE_RING_ANGLE_STEP 0.19634955f /* K k_site_ring_angle_step */
enum
{
	CTF_HALO2_MARKER_FUSE_SECONDS = 5, /* K k_marker_default_fuse_seconds */
	CTF_HALO2_SITE_RING_QUADRANT_STEPS = 8,
	/* K e_objective_marker_mode */
	_ctf_halo2_marker_dropped_only = 0,
	_ctf_halo2_marker_always = 1,
	_ctf_halo2_marker_away_from_home = 2,
	_assault_halo2_marker_always = 0,
	_assault_halo2_marker_dropped = 1,
	_assault_halo2_marker_armed = 2,
	_ctf_halo2_objective_marker_none = 3
};

static void ctf_halo2_marker_begin(
	struct hud_marker_halo2 *marker,
	real_rgb_color const *color)
{
	marker->never_fades = TRUE;
	marker->has_border = FALSE;
	marker->label_index = HUD_MARKER_HALO2_LABEL_INDEX;
	marker->base_height = 0.0f;
	marker->maximum_lift = HUD_MARKER_HALO2_DEFAULT_MAXIMUM_LIFT;
	marker->screen_height_offset = 0.0f;
	marker->ignored_object_index = NONE;
	marker->primary_color = *color;
	marker->secondary_color = *color;
	marker->alpha = 1.0f;
	marker->fill_fraction = 1.0f;
	marker->icon_count = 0;
}

/* K ctf_build_goal_marker (@retail 0x243ed0): the goal's marker, one full
icon in the viewer's marker color */
static void ctf_halo2_build_goal_marker(
	struct hud_marker_halo2 *marker,
	real_point3d const *position)
{
	real_rgb_color color;

	hud_markers_halo2_local_color(&color);
	ctf_halo2_marker_begin(marker, &color);
	marker->position = *position;
	marker->icon_count = 1;
	marker->icons[0].kind = _hud_marker_icon_halo2_goal;
	marker->icons[0].primary_color = color;
	marker->icons[0].secondary_color = color;
	marker->icons[0].timer_fraction = 1.0f;
	marker->icons[0].player_index = NONE;
}

/* K ctf_marker_add_item_icon (@retail 0x2440a0): a flag's or bomb's icon
for an item with a slot, while the marker has room; the timer is the
seconds left over the return time (one second for none), or for a planted
bomb over the fuse (five for none), zero while idle */
static void ctf_halo2_marker_add_item_icon(
	struct hud_marker_halo2 *marker,
	long object_index,
	real_rgb_color const *color)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	struct hud_marker_icon_halo2 *icon;
	long slot = ctf_halo2_item_slot(object_index);
	long return_seconds = ctf_halo2_options()->reset_time ? ctf_halo2_options()->reset_time : 1;
	long fuse_seconds = ctf_halo2_options()->bomb_fuse_time ? ctf_halo2_options()->bomb_fuse_time :
		CTF_HALO2_MARKER_FUSE_SECONDS;
	long remaining = NONE;

	if (marker->icon_count >= HUD_MARKER_HALO2_ICON_CAPACITY || slot == NONE)
		return;
	icon = &marker->icons[marker->icon_count];
	icon->primary_color = *color;
	icon->secondary_color = *color;
	icon->kind = ctf_halo2_is_assault() ? _hud_marker_icon_halo2_bomb : _hud_marker_icon_halo2_flag;
	icon->player_index = NONE;
	if (slot >= 0 && slot < CTF_HALO2_SLOT_COUNT)
		remaining = state->seconds_left[slot];
	if (ctf_halo2_is_assault() && slot >= 0 && slot < CTF_HALO2_SLOT_COUNT && (state->flags[slot] & CTF_HALO2_PLANTED_FLAG))
		icon->timer_fraction = remaining == NONE ? 0.0f : (real)remaining / (real)fuse_seconds;
	else
		icon->timer_fraction = remaining == NONE ? 0.0f : (real)remaining / (real)return_seconds;
	marker->never_fades = TRUE;
	marker->icon_count++;
}

/* K ctf_build_objective_marker (@retail 0x244240): over the item, or its
carrier's head */
static void ctf_halo2_build_objective_marker(
	struct hud_marker_halo2 *marker,
	long object_index,
	real_rgb_color const *color)
{
	ctf_halo2_marker_begin(marker, color);
	item_halo2_get_position_or_carrier_head(object_index, &marker->position);
	marker->base_height = ctf_halo2_is_assault() ? CTF_HALO2_BOMB_MARKER_BASE_HEIGHT : CTF_HALO2_FLAG_MARKER_BASE_HEIGHT;
	marker->ignored_object_index = object_index;
	ctf_halo2_marker_add_item_icon(marker, object_index, color);
}

/* K object_get_root: up the parents to the top */
static long ctf_halo2_object_root(
	long object_index)
{
	while (object_halo2_get(object_index)->parent_index != NONE)
		object_index = object_halo2_get(object_index)->parent_index;
	return object_index;
}

/* K ctf_is_riding_with_carrier (@retail 0x241900): the player's unit has a
parent and shares its root with a teammate carrying a flag or bomb (one
who left counts while the unit stays) */
static boolean ctf_halo2_is_riding_with_carrier(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	long root, index;
	boolean result = FALSE;

	if (!player || player->unit_index == NONE)
		return FALSE;
	root = ctf_halo2_object_root(player->unit_index);
	if (root == player->unit_index)
		return FALSE;
	for (index = game_engine_halo2_next_player(NONE, TRUE); index != NONE; index = game_engine_halo2_next_player(index, TRUE))
	{
		struct player_halo2 const *other = player_halo2_get(index);

		if (other->unit_index == NONE || index == player_index)
			continue;
		if (game_engine_halo2_player_team(other) == game_engine_halo2_player_team(player) && ctf_halo2_is_carrier(index) &&
			ctf_halo2_object_root(other->unit_index) == root)
		{
			result = TRUE;
		}
	}
	return result;
}

/* the neutral item's marker (K draw_player_hud's first part): an
uncarried neutral item shows unless markers are off; carried by an enemy,
by the marker setting; gray even on an enemy carrier */
static void ctf_halo2_draw_neutral_marker(
	short own_team)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry(CTF_HALO2_NEUTRAL_SLOT);
	long mode = ctf_halo2_options()->marker_mode;
	boolean at_home, carried, uncarried_away, carrier_is_friend = FALSE, armed, shows = FALSE;
	struct hud_marker_halo2 marker;

	if (!entry)
		return;
	at_home = !(state->flags[CTF_HALO2_NEUTRAL_SLOT] & CTF_HALO2_AWAY_FROM_HOME_FLAG);
	carried = entry->carrier_player_index != NONE;
	uncarried_away = !at_home && !carried;
	if (carried && ctf_halo2_player_team(entry->carrier_player_index) == own_team)
		carrier_is_friend = TRUE;
	armed = ctf_halo2_is_assault() && (state->flags[CTF_HALO2_NEUTRAL_SLOT] & CTF_HALO2_FULLY_CHARGED_FLAG);
	if (carried && carrier_is_friend)
		return;
	if (at_home || uncarried_away)
		shows = mode != _ctf_halo2_objective_marker_none;
	else if (ctf_halo2_is_assault())
		shows = mode == _assault_halo2_marker_always || (mode == _assault_halo2_marker_armed && armed);
	else
		shows = mode == _ctf_halo2_marker_always || mode == _ctf_halo2_marker_away_from_home;
	if (!shows)
		return;
	ctf_halo2_build_objective_marker(&marker, entry->object_index, &hud_marker_halo2_gray);
	hud_markers_halo2_draw(&marker);
}

/* K c_ctf_assault_engine::draw_player_hud (@retail 0x2419c0): the goals
a carrier (or a teammate riding with one) heads for; each team's item
unless a teammate carries it, enemy flags and the team's own bomb
whatever the marker setting; and the nonhostile players', a carried flag
or bomb as a second icon */
static void ctf_halo2_draw_player_hud(
	long local_user_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	long player_index = game_engine_halo2_local_user_player(local_user_index);
	long mode = ctf_halo2_options()->marker_mode;
	struct player_halo2 const *own;
	boolean shows_own_goals = FALSE, shows_enemy_goals = FALSE, shows_defending_goal = FALSE, heads_out;
	short own_team;
	long team, index;

	/* (ours) K reads the viewer's record whatever it is */
	if (player_index == NONE || !(own = player_halo2_get(player_index)))
		return;
	own_team = game_engine_halo2_player_team(own);
	heads_out = ctf_halo2_is_carrier(player_index) || ctf_halo2_is_riding_with_carrier(player_index);
	if (heads_out && ctf_halo2_is_assault())
	{
		if (ctf_halo2_team_mode() == _ctf_halo2_one_team_objective)
			shows_defending_goal = TRUE;
		else
			shows_enemy_goals = TRUE;
	}
	else if (heads_out)
		shows_own_goals = TRUE;
	if (ctf_halo2_team_mode() == _ctf_halo2_neutral_objective)
		ctf_halo2_draw_neutral_marker(own_team);
	for (team = 0; team < GAME_ENGINE_HALO2_TEAM_LIMIT; team++)
	{
		struct game_engine_halo2_objective const *entry;
		struct hud_marker_halo2 marker;

		if (!game_engine_halo2_team_has_players(team))
			continue;
		entry = game_engine_halo2_find_objective_entry((short)team);
		if ((team == own_team && shows_own_goals) || (team != own_team && shows_enemy_goals) ||
			(team == state->defending_team && shows_defending_goal))
		{
			long base = game_engine_halo2_find_team_designator(team), goal_index;

			for (goal_index = 0; base != NONE && goal_index < CTF_HALO2_GOAL_COUNT; goal_index++)
			{
				real_point3d position;

				if (ctf_halo2_marker_position(ctf_halo2_goal_marker(state, base, goal_index), &position))
				{
					ctf_halo2_build_goal_marker(&marker, &position);
					hud_markers_halo2_draw(&marker);
				}
			}
		}
		if (entry)
		{
			boolean at_home = !(state->flags[team] & CTF_HALO2_AWAY_FROM_HOME_FLAG);
			boolean carried = entry->carrier_player_index != NONE;
			boolean uncarried_away = !at_home && !carried;
			boolean armed = ctf_halo2_is_assault() && (state->flags[team] & CTF_HALO2_FULLY_CHARGED_FLAG);
			boolean shows = FALSE;
			real_rgb_color color;

			player_halo2_team_color((short)team, &color);
			if (carried && ctf_halo2_player_team(entry->carrier_player_index) == own_team)
				continue;
			if (ctf_halo2_is_assault())
			{
				if (team == own_team)
					shows = TRUE;
				else
					shows = mode == _assault_halo2_marker_always || (mode == _assault_halo2_marker_dropped && uncarried_away) ||
						(mode == _assault_halo2_marker_armed && armed);
			}
			else if (team != own_team)
				shows = TRUE;
			else
				shows = (mode == _ctf_halo2_marker_dropped_only && uncarried_away) || mode == _ctf_halo2_marker_always ||
					(mode == _ctf_halo2_marker_away_from_home && !at_home);
			if (shows)
			{
				ctf_halo2_build_objective_marker(&marker, entry->object_index, &color);
				hud_markers_halo2_draw(&marker);
			}
		}
	}
	if (own->unit_index == NONE)
		return;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct hud_marker_halo2 marker;
		long item;

		if (index == player_index || game_engine_halo2_is_opposing_team(game_engine_halo2_player_team(player_halo2_get(index)), own_team))
			continue;
		if (!hud_markers_halo2_build_player(index, &marker))
			continue;
		item = game_engine_halo2_player_find_unit_item_of_type(index, _game_engine_halo2_weapon_objective_flag_or_bomb);
		if (item != NONE)
		{
			long slot = ctf_halo2_item_slot(item);

			if (slot != NONE)
			{
				real_rgb_color color;

				if (slot == CTF_HALO2_NEUTRAL_SLOT)
					color = hud_marker_halo2_gray;
				else
					player_halo2_team_color((short)slot, &color);
				ctf_halo2_marker_add_item_icon(&marker, item, &color);
			}
		}
		hud_markers_halo2_draw(&marker);
	}
}

/* K assault_draw_site_ring (@retail 0x244470) and assault_queue_site_ring
(@retail 0x244630): a white ring of 32 points around the goal, eight to a
quadrant, its perimeter a side's length times 32 */
static void ctf_halo2_queue_site_ring(
	long base,
	long goal_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	struct game_engine_ring_halo2 ring;
	long step;
	real side_x, side_y;

	if (!ctf_halo2_marker_position(ctf_halo2_goal_marker(state, base, goal_index), &ring.center))
		return;
	ring.material_tag = game_engine_halo2_ring_material();
	ring.position = ring.center;
	ring.radius = state->bounds[goal_index][base].radius;
	ring.count = 4 * CTF_HALO2_SITE_RING_QUADRANT_STEPS;
	for (step = 0; step < CTF_HALO2_SITE_RING_QUADRANT_STEPS; step++)
	{
		real angle = (real)step * CTF_HALO2_SITE_RING_ANGLE_STEP;
		real sine = (real)sin(angle), cosine = (real)cos(angle);

		ring.vertices[step].x = ring.center.x + sine * ring.radius;
		ring.vertices[step].y = ring.center.y + cosine * ring.radius;
		ring.vertices[step + 8].x = ring.center.x + cosine * ring.radius;
		ring.vertices[step + 8].y = ring.center.y - sine * ring.radius;
		ring.vertices[step + 16].x = ring.center.x - sine * ring.radius;
		ring.vertices[step + 16].y = ring.center.y - cosine * ring.radius;
		ring.vertices[step + 24].x = ring.center.x - cosine * ring.radius;
		ring.vertices[step + 24].y = ring.center.y + sine * ring.radius;
	}
	side_x = ring.vertices[1].x - ring.vertices[0].x;
	side_y = ring.vertices[1].y - ring.vertices[0].y;
	ring.perimeter = (real)sqrt(side_x * side_x + side_y * side_y) * (real)ring.count;
	ring.color = hud_marker_halo2_white;
	ring.height = CTF_HALO2_SITE_RING_HEIGHT;
	game_engine_halo2_queue_ring(&ring);
}

/* K c_ctf_assault_engine::draw_objective_markers (@retail 0x2417a0): in
Assault, rings around the goals of the other teams with players; outside
neutral mode the viewer's team needs a registered bomb */
static void ctf_halo2_draw_objective_markers(
	long player_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();
	struct player_halo2 const *player;
	short team;
	long base;

	if (!ctf_halo2_is_assault() || !(player = player_halo2_get(player_index)))
		return;
	team = game_engine_halo2_player_team(player);
	if (ctf_halo2_team_mode() != _ctf_halo2_neutral_objective)
	{
		struct game_engine_halo2_objective const *entry;

		if (team == NONE)
			return;
		entry = game_engine_halo2_find_objective_entry(team);
		if (!entry || entry->object_index == NONE)
			return;
	}
	for (base = 0; base < CTF_HALO2_BASE_COUNT; base++)
	{
		short base_team = globals->team_designators[base];

		if (base_team == NONE || base_team == team || !game_engine_halo2_team_has_players(base_team))
			continue;
		if (state->first_goal_markers[base] != NONE)
			ctf_halo2_queue_site_ring(base, 0);
		if (state->second_goal_markers[base] != NONE)
			ctf_halo2_queue_site_ring(base, 1);
	}
}

/* ---------- public code */

/* K assault_bomb_charge_fraction (@retail 0x242140): the part of the
arming time the bomb has charged, 1 once armed, 0 without a slot; no
arming time counts as a second */
static real ctf_halo2_bomb_charge_fraction(
	long object_index)
{
	struct ctf_halo2_state const *state = ctf_halo2_state();
	long slot = ctf_halo2_item_slot(object_index);
	short arming_seconds = ctf_halo2_options()->bomb_arming_time;
	real arming_duration = (real)(arming_seconds == 0 ? 1 : arming_seconds);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	real seconds_per_tick = time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;

	if (slot == NONE || slot < 0 || slot >= CTF_HALO2_SLOT_COUNT)
		return 0.0f;
	if (state->flags[slot] & CTF_HALO2_FULLY_CHARGED_FLAG)
		return 1.0f;
	return seconds_per_tick / arming_duration * (real)(state->charge_ticks[slot] > 0 ? state->charge_ticks[slot] : 0);
}

/* K game_engine_is_assault_bomb (@retail 0x162b10): a flag-or-bomb weapon in Assault */
boolean game_engine_halo2_is_assault_bomb(
	long object_index)
{
	struct weapon_halo2 const *weapon;
	struct weapon_definition_halo2 const *definition;

	if (object_index == NONE || !game_engine_halo2_is_active() || !ctf_halo2_is_assault() ||
		!(weapon = weapon_halo2_get(object_index)))
	{
		return FALSE;
	}
	definition = tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->item.object.definition_index);
	return definition && definition->objective_type == _game_engine_halo2_weapon_objective_flag_or_bomb;
}

/* K assault_bomb_get_arming_progress (@retail 0x162b70): 0 to 1, 0 outside Assault */
real game_engine_halo2_assault_bomb_arming_progress(
	long object_index)
{
	return game_engine_halo2_is_active() && ctf_halo2_is_assault() ? ctf_halo2_bomb_charge_fraction(object_index) : 0.0f;
}

/* (ours, a lab aid for the headless input) the first goal where the
team's carrier scores: its own in Capture the Flag, the first other team's
with players in Assault */
boolean game_engine_halo2_ctf_goal_position(
	long team,
	real_point3d *position)
{
	struct game_variant_halo2 const *variant;
	long base, goal_team = team;

	if (!game_engine_halo2_is_active() || !(variant = game_engine_halo2_variant()) ||
		(variant->engine_type != GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG && variant->engine_type != GAME_ENGINE_HALO2_TYPE_ASSAULT))
	{
		return FALSE;
	}
	if (variant->engine_type == GAME_ENGINE_HALO2_TYPE_ASSAULT)
	{
		for (goal_team = 0; goal_team < GAME_ENGINE_HALO2_TEAM_LIMIT; goal_team++)
		{
			if (goal_team != team && game_engine_halo2_team_has_players(goal_team))
				break;
		}
	}
	if (goal_team >= GAME_ENGINE_HALO2_TEAM_LIMIT || (base = game_engine_halo2_find_team_designator(goal_team)) == NONE)
		return FALSE;
	return ctf_halo2_marker_position(ctf_halo2_state()->first_goal_markers[base], position);
}

#define CTF_HALO2_ROW(engine_type) \
{ \
	engine_type, \
	ctf_halo2_set_up_for_map, \
	NULL, \
	/* K on_player_kill (@retail 0x240ee0) only counts carrier kills for the game results */ \
	NULL, \
	ctf_halo2_update, \
	ctf_halo2_update_player, \
	NULL, \
	ctf_halo2_get_round_ticks_remaining, \
	ctf_halo2_get_player_speed_multiplier, \
	ctf_halo2_player_has_bonus, \
	ctf_halo2_can_pick_up_objective, \
	ctf_halo2_on_objective_picked_up, \
	ctf_halo2_on_objective_dropped, \
	NULL, \
	NULL, \
	ctf_halo2_describe_state, \
	ctf_halo2_can_use_base, \
	ctf_halo2_get_first_team, \
	ctf_halo2_on_game_started, \
	ctf_halo2_on_round_state_changed, \
	ctf_halo2_on_objective_registered, \
	ctf_halo2_on_player_at_objective, \
	ctf_halo2_meets_objective_conditions, \
	ctf_halo2_describe_map, \
	NULL, \
	NULL, \
	ctf_halo2_get_kill_event, \
	ctf_halo2_on_player_ready, \
	ctf_halo2_draw_player_hud, \
	ctf_halo2_draw_objective_markers, \
}

/* K c_ctf_assault_engine (g_game_engine_table[_match_engine_capture_the_flag]
and [_match_engine_assault]: the same engine; ours has a row for each, so
the row's type is the match's) */
struct game_engine_halo2_type const game_engine_halo2_ctf = CTF_HALO2_ROW(GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG);
struct game_engine_halo2_type const game_engine_halo2_assault = CTF_HALO2_ROW(GAME_ENGINE_HALO2_TYPE_ASSAULT);

#endif
