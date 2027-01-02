/*
GAME_ENGINE_ODDBALL_HALO2.C

Halo 2's Oddball (game_engine_halo2_types.h): up to three balls, each
made at its home marker; the carrier scores a point a second.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/game_engine_defaults.cpp (c_ball_possession_engine),
K/src/game_rules/team_ball_scoring.cpp, K/include/game_rules/
game_engine_defaults.h; each function cites its original.

The events (the opening, spawn, pickup, drop, return and every fifth
interval), the carrier counters and the points-to-win announcement are
here, with the holder's record, the ball's HUD markers and the carrier's
weakened camouflage. What isn't here yet, where Kirk has it: the status
message.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_events_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_results_halo2.h"
#include "game/player_spawn_influences_halo2.h"
#include "game/players_halo2.h"
#include "items/items_halo2.h"
#include "items/weapons_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "tag_files/tag_groups.h"
#include "units/units_halo2.h"
#include "../../port/common/halo2/definitions/scenario_definitions_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"
#include "../../port/common/halo2/definitions/weapon_definitions_halo2.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	ODDBALL_HALO2_MAXIMUM_BALLS = 3,           /* K k_maximum_balls */
	ODDBALL_HALO2_TALLY_ANNOUNCE_INTERVAL = 5, /* K k_ball_tally_announce_interval */
	_oddball_halo2_marker_spawn = 4,           /* K _scenario_marker_oddball_spawn */
	ODDBALL_HALO2_HOME_TEAM_DESIGNATOR = 8,    /* K k_oddball_home_team_designator */
	ODDBALL_HALO2_RETURN_SECONDS = 40,         /* K k_ball_return_seconds */

	/* K globals.h oddball_rules */
	ODDBALL_HALO2_CARRIER_CAMOUFLAGE_FLAG = 1 << 1,
	ODDBALL_HALO2_CARRIER_DAMAGE_RESISTANCE_FLAG = 1 << 2,
	/* K _variant_carrier_extra_damage */
	_oddball_halo2_carrier_extra_damage = 0,
	/* K ctf_assault.cpp e_carrier_speed */
	_oddball_halo2_carrier_speed_normal = 1,
	_oddball_halo2_carrier_speed_fast = 2,
};

#define ODDBALL_HALO2_HOME_RADIUS_SQUARED 0.25f       /* K k_ball_home_radius_squared */
#define ODDBALL_HALO2_CARRIER_SPEED_SLOW 0.75f        /* K k_carrier_speed_slow_multiplier */
#define ODDBALL_HALO2_CARRIER_SPEED_FAST 1.25f        /* K k_carrier_speed_fast_multiplier */

/* ---------- structures */

/* K s_oddball_state (game_engine_defaults.h), in the match state's game
type state */
struct oddball_halo2_state
{
	unsigned char unknown00[0xC];
	long home_marker_indices[ODDBALL_HALO2_MAXIMUM_BALLS];
	signed char next_point_ticks[ODDBALL_HALO2_MAXIMUM_BALLS];
	signed char possession_intervals[ODDBALL_HALO2_MAXIMUM_BALLS];
	short ticks_away[ODDBALL_HALO2_MAXIMUM_BALLS];
};
typedef char oddball_halo2_state_check[sizeof(struct oddball_halo2_state) == 0x24 &&
	offsetof(struct oddball_halo2_state, next_point_ticks) == 0x18 ? 1 : -1];

/* ---------- private code */

static struct oddball_halo2_state *oddball_halo2_state(
	void)
{
	return (struct oddball_halo2_state *)game_engine_halo2_match_state()->game_type_state;
}

static long oddball_halo2_ball_count(
	void)
{
	long count = game_engine_halo2_variant()->settings.ball.ball_count;

	return count < ODDBALL_HALO2_MAXIMUM_BALLS ? count : ODDBALL_HALO2_MAXIMUM_BALLS;
}

/* the ball's slot (K s_weapon objective_index), NONE outside 0 to 2 */
static long oddball_halo2_ball_index(
	long item_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(item_index);
	long ball_index = weapon ? weapon->objective_index : NONE;

	return ball_index >= 0 && ball_index < ODDBALL_HALO2_MAXIMUM_BALLS ? ball_index : NONE;
}

static boolean oddball_halo2_is_carrier(
	long player_index)
{
	return game_engine_halo2_player_find_unit_item_of_type(player_index, _game_engine_halo2_weapon_objective_ball) != NONE;
}

/* K oddball_get_home_position (team_ball_scoring.cpp @retail 0x2bc1b0) */
static boolean oddball_halo2_get_home_position(
	real_point3d *position,
	long ball_index)
{
	long marker_index = oddball_halo2_state()->home_marker_indices[ball_index];
	struct scenario_marker_halo2 const *marker;

	if (marker_index == NONE || !(marker = game_engine_halo2_marker_get(marker_index)))
		return FALSE;
	if (position)
		*position = marker->position;
	return TRUE;
}

/* K ball_is_away_from_home (game_engine_defaults.cpp @retail 0x2bd020): a
loose ball more than half a world unit from its home */
static boolean oddball_halo2_ball_is_away_from_home(
	long ball_index)
{
	struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)ball_index);
	real_point3d home, position;
	real di, dj, dk;

	if (!entry || entry->carrier_unit_index != NONE || !oddball_halo2_get_home_position(&home, ball_index))
		return FALSE;
	object_halo2_world_position(entry->object_index, &position);
	di = position.x - home.x;
	dj = position.y - home.y;
	dk = position.z - home.z;
	return dk * dk + di * di + dj * dj > ODDBALL_HALO2_HOME_RADIUS_SQUARED;
}

/* K oddball_return_ball_home (team_ball_scoring.cpp @retail 0x2bc340): the
ball moved back to its home marker */
static void oddball_halo2_return_ball_home(
	long ball_index)
{
	struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)ball_index);
	real_point3d position;

	if (entry)
	{
		/* (ours: only with a home; K ignores the lookup's result, but a ball is made only at its home) */
		if (oddball_halo2_get_home_position(&position, ball_index))
			game_engine_halo2_return_objective(&position, entry->object_index);
	}
}

/* K oddball_spawn_ball (team_ball_scoring.cpp @retail 0x2bc1f0): the ball
(the multiplayer globals' held item) at its home marker, registered as the
slot's objective, and announced. (The simulation entities come with the
distributed game) */
static void oddball_halo2_spawn_ball(
	long ball_index)
{
	long tag_index = game_engine_halo2_engine_object_definition(_game_engine_halo2_engine_object_held_item);
	struct object_halo2_placement placement;
	long object_index;

	if (tag_index == NONE)
		return;
	object_halo2_placement_set_defaults(&placement, tag_index);
	if (!oddball_halo2_get_home_position(&placement.position, ball_index))
		return;
	object_index = object_halo2_new(&placement);
	if (object_index != NONE)
	{
		struct game_engine_event_halo2 event;

		game_engine_halo2_register_objective(object_index, (short)ball_index);
		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_oddball, _oddball_event_halo2_spawned);
		game_engine_event_halo2_send(&event);
	}
}

/* an Oddball event caused by a carrier */
static void oddball_halo2_send_carrier_event(
	long subtype,
	long player_index)
{
	struct game_engine_event_halo2 event;

	game_engine_event_halo2_initialize(&event, _game_event_halo2_group_oddball, subtype);
	game_engine_event_halo2_set_cause_player(&event, player_index);
	game_engine_event_halo2_send(&event);
}

/* K oddball_award_carrier_point (team_ball_scoring.cpp @retail 0x2bce70):
the point, the time-with-ball counter, and the points left to win */
static void oddball_halo2_award_carrier_point(
	long player_index)
{
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();

	if (globals->round_state == _game_engine_halo2_round_active &&
		(game_engine_halo2_distributed_client() || globals->requested_round_state == _game_engine_halo2_round_active))
	{
		long old_score = game_engine_halo2_get_player_score(player_index);
		long score;

		if (game_engine_halo2_add_player_score(1, player_index))
			game_engine_halo2_add_player_counter(player_index, game_engine_halo2_is_team_variant(), _game_statistic_halo2_time_with_ball, 1);
		score = game_engine_halo2_get_player_score(player_index);
		if (old_score != score)
			game_engine_halo2_announce_points_to_win(player_index, score);
	}
}

/* K oddball_update_ball (team_ball_scoring.cpp @retail 0x2bc990): a loose
ball's time away from home, its return home; the carrier's point each
second and every fifth second announced. (K's first position read,
item_get_position_or_carrier_head, goes unused) */
static void oddball_halo2_update_ball(
	long ball_index)
{
	struct oddball_halo2_state *state = oddball_halo2_state();
	struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)ball_index);
	long maximum_away_ticks = game_engine_halo2_ticks_per_second() * ODDBALL_HALO2_RETURN_SECONDS;

	if (!entry || entry->object_index == NONE)
		return;
	if (entry->carrier_player_index == NONE && oddball_halo2_ball_is_away_from_home(ball_index))
	{
		long ticks = state->ticks_away[ball_index] + 1;

		if (ticks > maximum_away_ticks)
			ticks = maximum_away_ticks;
		state->ticks_away[ball_index] = (short)ticks;
	}
	else
		state->ticks_away[ball_index] = 0;
	/* a loose ball home after its time away or below the kill plane, with no
	parent and in the level's clusters */
	{
		struct weapon_halo2 const *weapon = weapon_halo2_get(entry->object_index);
		struct weapon_definition_halo2 const *definition =
			tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG, weapon->item.object.definition_index);

		if (definition && definition->objective_type == _game_engine_halo2_weapon_objective_ball &&
			!((weapon->item.item.flags >> _item_halo2_carried_bit) & 1) &&
			(state->ticks_away[ball_index] >= maximum_away_ticks || game_engine_halo2_item_is_below_kill_plane(entry->object_index)) &&
			weapon->item.object.parent_index == NONE &&
			((weapon->item.object.object_flags >> _object_halo2_in_clusters_bit) & 1))
		{
			struct game_engine_event_halo2 event;

			game_engine_event_halo2_initialize(&event, _game_event_halo2_group_oddball, _oddball_event_halo2_returned);
			game_engine_event_halo2_send(&event);
			oddball_halo2_return_ball_home(ball_index);
		}
	}
	if (entry->carrier_player_index != NONE)
	{
		if (state->next_point_ticks[ball_index] != NONE)
		{
			state->next_point_ticks[ball_index]--;
			if (state->next_point_ticks[ball_index] <= 0)
			{
				/* K team_ball_scoring.cpp:258 */
				game_results_halo2_record_objective_holder(entry->carrier_player_index, _game_results_halo2_objective_ball,
					entry->slot);
				oddball_halo2_award_carrier_point(entry->carrier_player_index);
				state->next_point_ticks[ball_index] = (signed char)game_engine_halo2_ticks_per_second();
				state->possession_intervals[ball_index]++;
				/* K: the recorder can cap either change */
				game_engine_halo2_add_player_counter(entry->carrier_player_index, game_engine_halo2_is_team_variant(),
					_game_statistic_halo2_time_with_ball, 1);
				if (state->possession_intervals[ball_index] % ODDBALL_HALO2_TALLY_ANNOUNCE_INTERVAL == 0)
					oddball_halo2_send_carrier_event(_oddball_event_halo2_five_possession_intervals, entry->carrier_player_index);
			}
		}
	}
	else
		state->possession_intervals[ball_index] = 0;
}

/* K c_ball_possession_engine::set_up_for_map (game_engine_defaults.cpp
@retail 0x2bc2e0): up to three home markers, oddball spawns at base 8 */
static boolean oddball_halo2_set_up_for_map(
	void)
{
	struct oddball_halo2_state *state = oddball_halo2_state();

	memset(state, 0, sizeof(*state));
	state->home_marker_indices[0] = NONE;
	state->home_marker_indices[1] = NONE;
	state->home_marker_indices[2] = NONE;
	game_engine_halo2_marker_find_matching(_oddball_halo2_marker_spawn, ODDBALL_HALO2_HOME_TEAM_DESIGNATOR, NONE,
		ODDBALL_HALO2_MAXIMUM_BALLS, state->home_marker_indices);
	return TRUE;
}

/* K c_ball_possession_engine::get_player_speed_multiplier (@retail 0x2bc3d0) */
static real oddball_halo2_get_player_speed_multiplier(
	long player_index)
{
	if (!oddball_halo2_is_carrier(player_index))
		return 1.0f;
	switch (game_engine_halo2_variant()->settings.ball.carrier_speed)
	{
	case _oddball_halo2_carrier_speed_normal:
		return 1.0f;
	case _oddball_halo2_carrier_speed_fast:
		return ODDBALL_HALO2_CARRIER_SPEED_FAST;
	default:
		return ODDBALL_HALO2_CARRIER_SPEED_SLOW;
	}
}

/* K c_ball_possession_engine::on_objective_picked_up (@retail 0x2bc420):
the slot's one-second timer starts; a player's pickup is announced */
static void oddball_halo2_on_objective_picked_up(
	long item_index,
	long unit_index)
{
	long ball_index = oddball_halo2_ball_index(item_index);
	struct unit_halo2 const *unit = unit_index != NONE ? unit_halo2_get(unit_index) : NULL;

	if (ball_index == NONE)
		return;
	oddball_halo2_state()->next_point_ticks[ball_index] = (signed char)game_engine_halo2_ticks_per_second();
	if (unit && unit->controlling_player != NONE)
		oddball_halo2_send_carrier_event(_oddball_event_halo2_picked_up, unit->controlling_player);
}

/* K c_ball_possession_engine::on_objective_dropped (@retail 0x2bc4f0): the
timer stops; a player's drop is announced */
static void oddball_halo2_on_objective_dropped(
	long item_index,
	long unit_index)
{
	long ball_index = oddball_halo2_ball_index(item_index);
	struct unit_halo2 const *unit = unit_index != NONE ? unit_halo2_get(unit_index) : NULL;

	if (ball_index == NONE)
		return;
	if (unit && unit->controlling_player != NONE)
		oddball_halo2_send_carrier_event(_oddball_event_halo2_dropped, unit->controlling_player);
	oddball_halo2_state()->next_point_ticks[ball_index] = NONE;
}

/* K c_ball_possession_engine::on_player_kill (team_ball_scoring.cpp
@retail 0x2bcc10): the carrier kills and the kills by a carrier counted */
static void oddball_halo2_on_player_kill(
	long killer,
	long victim,
	boolean kill_uncredited,
	long kill_award)
{
	(void)kill_award;
	if (killer == NONE || kill_uncredited || killer == victim)
		return;
	if (game_engine_halo2_player_find_unit_item_of_type(victim, _game_engine_halo2_weapon_objective_ball) != NONE)
		game_engine_halo2_add_player_counter(killer, game_engine_halo2_is_team_variant(), _game_statistic_halo2_ball_carriers_killed, 1);
	if (game_engine_halo2_player_find_unit_item_of_type(killer, _game_engine_halo2_weapon_objective_ball) != NONE)
		game_engine_halo2_add_player_counter(killer, game_engine_halo2_is_team_variant(), _game_statistic_halo2_kills_as_ball_carrier, 1);
}

/* K c_ball_possession_engine::on_player_ready (game_engine_defaults.cpp
@retail 0x2bc370): the opening message to a newly ready player */
static void oddball_halo2_on_player_ready(
	long player_index)
{
	game_engine_halo2_send_opening_event(_game_event_halo2_group_oddball, _oddball_event_halo2_player_ready, player_index);
}

/* K c_ball_possession_engine::update (@retail 0x2bcbb0): each ball with a
home updated, or made if it has no entry */
static void oddball_halo2_update(
	void)
{
	struct oddball_halo2_state const *state = oddball_halo2_state();
	long i, count = oddball_halo2_ball_count();

	if (game_engine_halo2_distributed_client())
		return;
	for (i = 0; i < count; i++)
	{
		if (state->home_marker_indices[i] != NONE)
		{
			if (game_engine_halo2_find_objective_entry((short)i))
				oddball_halo2_update_ball(i);
			else
				oddball_halo2_spawn_ball(i);
		}
	}
}

/* K c_ball_possession_engine::player_has_bonus (team_ball_scoring.cpp
@retail 0x2bcc90): the carrier's, from the Oddball settings */
static boolean oddball_halo2_player_has_bonus(
	long player_index,
	long bonus)
{
	struct game_variant_halo2_ball_settings const *settings = &game_engine_halo2_variant()->settings.ball;

	if (!oddball_halo2_is_carrier(player_index))
		return game_engine_halo2_default_player_has_bonus(player_index, bonus);
	if (bonus == _game_engine_halo2_bonus_extra_damage)
		return settings->carrier_damage == _oddball_halo2_carrier_extra_damage;
	if (bonus == _game_engine_halo2_bonus_camouflage)
		return (settings->flags & ODDBALL_HALO2_CARRIER_CAMOUFLAGE_FLAG) != 0;
	if (bonus == _game_engine_halo2_bonus_damage_resistance)
		return (settings->flags & ODDBALL_HALO2_CARRIER_DAMAGE_RESISTANCE_FLAG) != 0;
	return FALSE;
}

/* K c_ball_possession_engine::add_spawn_influences (@retail 0x2bcd50): two
influences at each ball's bounds center, 6 before 5 */
static void oddball_halo2_add_spawn_influences(
	long player_index,
	struct spawn_influence_halo2_list *list)
{
	long ball_index, count = oddball_halo2_ball_count();

	(void)player_index;
	for (ball_index = 0; ball_index < count; ball_index++)
	{
		struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)ball_index);

		if (entry && entry->object_index != NONE)
		{
			real_point3d center;

			/* (ours: the bounds' center worked out, as players_halo2 does, since
			objects don't keep theirs yet) */
			player_halo2_object_bounds_center(entry->object_index, &center);
			spawn_influence_halo2_add_by_type(_spawn_influence_halo2_ball_added_first, &center, list);
			spawn_influence_halo2_add_by_type(_spawn_influence_halo2_ball_added_second, &center, list);
		}
	}
}

/* (ours, for the log) each ball: its home, object, carrier and timers */
static void oddball_halo2_describe_state(
	char *line,
	long size)
{
	struct oddball_halo2_state const *state = oddball_halo2_state();
	long used, i, count = oddball_halo2_ball_count();

	used = snprintf(line, (size_t)size, "oddball homes %ld %ld %ld", state->home_marker_indices[0], state->home_marker_indices[1],
		state->home_marker_indices[2]);
	for (i = 0; i < count && used < size - 1; i++)
	{
		struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)i);

		/* (the timers that change every tick stay out, so a line means a change; a loose ball's place,
		which changes only while it falls) */
		used += snprintf(line + used, (size_t)(size - used), "; ball %ld: object %08lx carrier %ld intervals %d, %s", i,
			entry ? (unsigned long)entry->object_index : 0xFFFFFFFFUL,
			entry && entry->carrier_player_index != NONE ? entry->carrier_player_index & 0xFFFF : NONE,
			(int)state->possession_intervals[i], state->ticks_away[i] ? "away" : "home or carried");
		if (entry && entry->object_index != NONE && entry->carrier_unit_index == NONE && used < size - 1)
		{
			real_point3d position;

			object_halo2_world_position(entry->object_index, &position);
			used += snprintf(line + used, (size_t)(size - used), ", loose at %.2f %.2f %.2f", position.x, position.y, position.z);
		}
	}
}

/* ---------- public code */

/* K c_ball_possession_engine (g_game_engine_table[_match_engine_oddball]) */
/* ---------- private code: the HUD (K game_engine_defaults.cpp) */

#define ODDBALL_HALO2_MARKER_HEIGHT 0.1f /* K k_ball_marker_height */
enum
{
	/* K e_ball_marker_mode */
	_oddball_halo2_marker_loose_or_enemy = 0,
	_oddball_halo2_marker_loose_only = 1,
	_oddball_halo2_marker_teammates_only = 2,
	_oddball_halo2_marker_hidden = 3
};

/* K marker_add_ball_icon (@retail 0x2bcf10): a ball's icon while there's room */
static void oddball_halo2_marker_add_ball_icon(
	struct hud_marker_halo2 *marker,
	real_rgb_color const *color)
{
	struct hud_marker_icon_halo2 *icon;

	if (marker->icon_count >= HUD_MARKER_HALO2_ICON_CAPACITY)
		return;
	marker->never_fades = TRUE;
	icon = &marker->icons[marker->icon_count++];
	icon->kind = _hud_marker_icon_halo2_ball;
	icon->primary_color = *color;
	icon->secondary_color = *color;
	icon->timer_fraction = 0.0f;
	icon->player_index = NONE;
}

/* K marker_build_for_item (@retail 0x2bcf90): over the item or its carrier's head */
static void oddball_halo2_marker_build_for_item(
	struct hud_marker_halo2 *marker,
	real_rgb_color const *color,
	long item_index)
{
	marker->never_fades = TRUE;
	marker->has_border = FALSE;
	marker->label_index = HUD_MARKER_HALO2_LABEL_INDEX;
	item_halo2_get_position_or_carrier_head(item_index, &marker->position);
	marker->base_height = ODDBALL_HALO2_MARKER_HEIGHT;
	marker->maximum_lift = HUD_MARKER_HALO2_DEFAULT_MAXIMUM_LIFT;
	marker->screen_height_offset = 0.0f;
	marker->ignored_object_index = item_index;
	marker->primary_color = *color;
	marker->secondary_color = *color;
	marker->alpha = 1.0f;
	marker->fill_fraction = 1.0f;
	marker->icon_count = 0;
	oddball_halo2_marker_add_ball_icon(marker, color);
}

/* K ball_marker_color (@retail 0x2bc5c0): gray while no player carries it;
the carrier's team color in team games, else the viewer's marker color */
static void oddball_halo2_marker_color(
	long ball_index,
	real_rgb_color *color)
{
	struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)ball_index);

	if (!entry)
		return;
	if (entry->carrier_player_index == NONE)
		*color = hud_marker_halo2_gray;
	else if (game_engine_halo2_is_team_variant())
		player_halo2_team_color(game_engine_halo2_player_team(player_halo2_get(entry->carrier_player_index)), color);
	else
		hud_markers_halo2_local_color(color);
}

/* K c_ball_possession_engine::draw_player_hud (@retail 0x2bc6e0): the
balls the marker setting picks (loose, or loose and enemy-held), and in
team games the teammates', a carried ball as a second icon unless balls
are hidden */
static void oddball_halo2_draw_player_hud(
	long local_user_index)
{
	long player_index = game_engine_halo2_local_user_player(local_user_index);
	struct player_halo2 const *player = player_index != NONE ? player_halo2_get(player_index) : NULL;
	long mode = game_engine_halo2_variant()->settings.ball.marker_mode;
	long ball_index, count = oddball_halo2_ball_count(), index;
	real_rgb_color color = hud_marker_halo2_gray;
	struct hud_marker_halo2 marker;

	/* (ours) K reads the viewer's record whatever it is */
	if (!player)
		return;
	for (ball_index = 0; ball_index < count; ball_index++)
	{
		struct game_engine_halo2_objective const *entry = game_engine_halo2_find_objective_entry((short)ball_index);

		oddball_halo2_marker_color(ball_index, &color);
		if (!entry)
			continue;
		if (mode == _oddball_halo2_marker_loose_or_enemy)
		{
			if (entry->carrier_player_index != NONE && !game_engine_halo2_is_opposing_team(
				game_engine_halo2_player_team(player_halo2_get(entry->carrier_player_index)), game_engine_halo2_player_team(player)))
			{
				continue;
			}
		}
		else if (mode == _oddball_halo2_marker_loose_only)
		{
			if (entry->carrier_player_index != NONE)
				continue;
		}
		else
			continue;
		oddball_halo2_marker_build_for_item(&marker, &color, entry->object_index);
		hud_markers_halo2_draw(&marker);
	}
	if (!game_engine_halo2_is_team_variant() || player->unit_index == NONE)
		return;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		long ball;

		if (index == player_index || game_engine_halo2_is_opposing_team(game_engine_halo2_player_team(player_halo2_get(index)),
			game_engine_halo2_player_team(player)))
		{
			continue;
		}
		if (!hud_markers_halo2_build_player(index, &marker))
			continue;
		ball = game_engine_halo2_player_find_unit_item_of_type(index, _game_engine_halo2_weapon_objective_ball);
		if (ball != NONE && mode != _oddball_halo2_marker_hidden)
		{
			oddball_halo2_marker_color(oddball_halo2_ball_index(ball), &color);
			oddball_halo2_marker_add_ball_icon(&marker, &color);
		}
		hud_markers_halo2_draw(&marker);
	}
}

/* K c_ball_possession_engine::update_player (team_ball_scoring.cpp
@retail 0x2bc920): a ball carrier without the camouflage bonus keeps half
camouflage at most; a distributed client leaves it to the host */
static void oddball_halo2_update_player(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);

	if (player && player->unit_index != NONE &&
		game_engine_halo2_player_find_unit_item_of_type(player_index, _game_engine_halo2_weapon_objective_ball) != NONE &&
		!game_engine_halo2_player_has_bonus(player_index, _game_engine_halo2_bonus_camouflage) &&
		!game_engine_halo2_distributed_client())
	{
		game_engine_halo2_player_weaken_camouflage(player_index);
	}
}

struct game_engine_halo2_type const game_engine_halo2_oddball =
{
	GAME_ENGINE_HALO2_TYPE_ODDBALL,
	oddball_halo2_set_up_for_map,
	NULL,
	oddball_halo2_on_player_kill,
	oddball_halo2_update,
	oddball_halo2_update_player,
	NULL,
	NULL,
	oddball_halo2_get_player_speed_multiplier,
	oddball_halo2_player_has_bonus,
	NULL,
	oddball_halo2_on_objective_picked_up,
	oddball_halo2_on_objective_dropped,
	oddball_halo2_add_spawn_influences,
	NULL,
	oddball_halo2_describe_state,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	oddball_halo2_on_player_ready,
	oddball_halo2_draw_player_hud,
	NULL,
};

#endif
