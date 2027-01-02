/*
GAME_ENGINE_TERRITORIES_HALO2.C

Halo 2's Territories (game_engine_halo2_types.h): up to eight territories,
each a cylinder around the map's territory markers. A player standing in a
neutral one captures it, in the variant's capture time; an enemy standing
in a held one while its holder is away neutralizes it, in the variant's
neutralization time. A territory belongs to one player, even in a team
game, and its holder scores a point each second. A held territory shows a
flag in its holder's colors, which nobody can carry off.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/hill_and_territories.cpp (c_territories_game_engine, from
line 902); each function cites its original.

The events (the opening, captured and lost, with the territory's name in
their text), the taken and lost counters, the points-to-win announcement
and a team change giving up the player's territories are here. What isn't
here yet, each where Kirk has it: the HUD markers and their colors (K
draw_player_hud, territory_marker_color), and the distributed mode updates
(K initialize_mode_state, build_mode_update, apply_mode_update: a
distributed client keeps its progress at zero and waits for the host's).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_events_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_results_halo2.h"
#include "game/game_engine_halo2.h"
#include "game/player_spawn_influences_halo2.h"
#include "game/players_halo2.h"
#include "items/weapons_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "../../port/common/halo2/definitions/scenario_definitions_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"
#include "../../port/common/halo2/render/halo2_render.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	TERRITORY_HALO2_COUNT = 8,              /* K k_maximum_territories */
	TERRITORY_HALO2_MAXIMUM_MARKERS = 8,    /* K k_territory_maximum_markers */
	TERRITORY_HALO2_NONE = 0xFF,            /* K k_territory_none */
	TERRITORY_HALO2_MINIMUM_SECONDS = 1,    /* K k_territory_minimum_seconds */
	TERRITORY_HALO2_PLAYER_LIMIT = 16,      /* K k_variant_player_limit */
	TERRITORY_HALO2_DECAY_TICKS = 3,        /* K k_territory_decay_ticks */
	TERRITORY_HALO2_HUD_PROGRESS_MAX = 63,  /* K k_territory_hud_progress_max */
	TERRITORY_HALO2_ALL_TINT_COLORS = 15,   /* K k_all_tint_colors_mask */
	TERRITORY_HALO2_PLAYER_SLOT_MASK = 0xFFFF, /* K k_record_pool_index_mask */

	/* K _territory_name_0 to _7 (string ids in the scenario's territory
	strings) */
	TERRITORY_HALO2_FIRST_NAME = 0x1A0006C5,
	TERRITORY_HALO2_NAME_COUNT = 8,
	/* K e_scenario_marker_type */
	_territory_halo2_marker = 10,
	/* K player_spawn_influences.h e_spawn_influence_type */
	_territory_halo2_spawn_friendly = 11,
};

#define TERRITORY_HALO2_HEIGHT_ABOVE_PADDING 0.8f  /* K k_territory_height_above_padding */
#define TERRITORY_HALO2_MINIMUM_RADIUS 1.0f        /* K k_territory_minimum_radius */
#define TERRITORY_HALO2_MINIMUM_DEPTH_BELOW 0.1f   /* K k_territory_minimum_depth_below */
#define TERRITORY_HALO2_MINIMUM_HEIGHT_ABOVE 0.9f  /* K k_territory_minimum_height_above */

/* ---------- structures */

/* K s_territories_state (hill_and_territories.cpp), in the match state's
game type state. In player_progress the two timers are one player's
progress; the two of the same names at the end are the ticks needed */
struct territory_halo2_progress
{
	short neutralization_ticks;
	short capture_ticks;
	unsigned char previous_territory;
	unsigned char current_territory;
	unsigned char hud_progress;
	unsigned char unknown7;
};

struct territory_halo2_state
{
	real radii[TERRITORY_HALO2_COUNT];
	real depths_below_center[TERRITORY_HALO2_COUNT];
	real heights_above_center[TERRITORY_HALO2_COUNT];
	unsigned short marker_indices[TERRITORY_HALO2_COUNT]; /* read as a short, 0xFFFF is NONE */
	long holder_indices[TERRITORY_HALO2_COUNT];           /* a player, NONE for neutral */
	struct territory_halo2_progress player_progress[TERRITORY_HALO2_PLAYER_LIMIT];
	unsigned short neutralization_ticks;
	unsigned short capture_ticks;
	unsigned short territory_count;
	unsigned char unknown116[2];
};
typedef char territory_halo2_state_check[sizeof(struct territory_halo2_state) == 0x118 &&
	offsetof(struct territory_halo2_state, marker_indices) == 0x60 &&
	offsetof(struct territory_halo2_state, neutralization_ticks) == 0x110 ? 1 : -1];
typedef char territory_halo2_state_fits[sizeof(struct territory_halo2_state) <=
	sizeof(((struct game_engine_halo2_globals *)0)->game_type_state) ? 1 : -1];

/* ---------- private code */

static struct territory_halo2_state *territory_halo2_state(
	void)
{
	return (struct territory_halo2_state *)game_engine_halo2_match_state()->game_type_state;
}

static boolean territory_halo2_finish_countdown_started(
	void)
{
	struct main_halo2_current_game const *game = main_halo2_current_game();

	return game && game->finish_countdown_started;
}

/* the territory's center marker, NONE for an inactive territory */
static short territory_halo2_marker(
	long territory)
{
	return (short)territory_halo2_state()->marker_indices[territory];
}

static boolean territory_halo2_center(
	long territory,
	real_point3d *center)
{
	struct scenario_marker_halo2 const *marker = game_engine_halo2_marker_get(territory_halo2_marker(territory));

	if (!marker)
		return FALSE;
	*center = marker->position;
	return TRUE;
}

static struct territory_halo2_progress *territory_halo2_progress(
	long player_index)
{
	return &territory_halo2_state()->player_progress[(player_index & TERRITORY_HALO2_PLAYER_SLOT_MASK) % TERRITORY_HALO2_PLAYER_LIMIT];
}

static void territory_halo2_clear_progress(
	struct territory_halo2_progress *progress)
{
	progress->neutralization_ticks = 0;
	progress->capture_ticks = 0;
	progress->hud_progress = 0;
}

/* K territory_drop_flag (hill_and_territories.cpp): the territory's flag
off the objective list and deleted */
static void territory_halo2_drop_flag(
	long territory)
{
	struct game_engine_halo2_objective *entry = game_engine_halo2_find_objective_entry((short)territory);

	if (entry && entry->object_index != NONE)
	{
		long item_index = entry->object_index;

		game_engine_halo2_unregister_objective(item_index);
		object_halo2_request_deletion(item_index);
	}
}

/* K territory_create_item (@retail 0x2c0980): a flag at the territory's
center in the holder's colors (the team color first in team games) with
its emblem, registered in the territory's slot. (K's simulation entities
come with a distributed game) */
static long territory_halo2_create_item(
	long player_index,
	long territory)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct object_halo2_placement placement;
	long tag_index, result;

	if (territory_halo2_marker(territory) == NONE || !player)
		return NONE;
	tag_index = game_engine_halo2_engine_object_definition(_game_engine_halo2_engine_object_flag);
	if (tag_index == NONE)
		return NONE;
	object_halo2_placement_set_defaults(&placement, tag_index);
	territory_halo2_center(territory, &placement.position);
	placement.tint_mask |= TERRITORY_HALO2_ALL_TINT_COLORS;
	/* K fills the colors whether or not they apply */
	player_halo2_get_colors(&player->settings.appearance, player->settings.team_index, placement.tint_colors);
	/* the player's emblem (K s_player_datum emblem at 0x89, as
	player_halo2_set_unit_configuration reads it) */
	memcpy(&placement.emblem_settings, (unsigned char const *)player + 0x89, sizeof(placement.emblem_settings));
	result = object_halo2_new(&placement);
	if (result != NONE)
		game_engine_halo2_register_objective(result, (short)territory);
	return result;
}

/* K territory_update_item_colors (@retail 0x2c0b70): the flag in its
holder's colors; kept without a holder */
static void territory_halo2_update_item_colors(
	long object_index)
{
	struct weapon_halo2 const *weapon = weapon_halo2_get(object_index);
	struct territory_halo2_state const *state = territory_halo2_state();
	long territory = weapon ? weapon->objective_index : NONE;
	real_rgb_color colors[PLAYER_HALO2_APPEARANCE_COLOR_COUNT];

	if (territory >= 0 && territory < (short)state->territory_count && state->holder_indices[territory] != NONE)
	{
		struct player_halo2 const *player = player_halo2_get(state->holder_indices[territory]);

		if (player)
		{
			player_halo2_get_colors(&player->settings.appearance, player->settings.team_index, colors);
			object_halo2_choose_tint_colors(object_index, TERRITORY_HALO2_ALL_TINT_COLORS, colors);
		}
	}
}

/* K territory_set_holder (@retail 0x2c0740): the new holder kept, the old
flag removed, and a flag made for a holder; unless silent, the taken and
lost counters and the loss, then the capture, announced (both name the
territory) */
static void territory_halo2_set_holder(
	long holder,
	long territory,
	boolean silent)
{
	struct territory_halo2_state *state = territory_halo2_state();
	long previous = state->holder_indices[territory];
	boolean teams = game_engine_halo2_is_team_variant();
	struct game_engine_event_halo2 event;

	if (previous == holder)
		return;
	state->holder_indices[territory] = holder;
	territory_halo2_drop_flag(territory);
	/* only players who still have a record get the credit */
	if (!silent)
	{
		if (previous != NONE && player_halo2_get(previous))
			game_engine_halo2_add_player_counter(previous, teams, _game_statistic_halo2_territories_lost, 1);
		if (holder != NONE && player_halo2_get(holder))
			game_engine_halo2_add_player_counter(holder, teams, _game_statistic_halo2_territories_taken, 1);
	}
	if (holder != NONE)
		territory_halo2_create_item(holder, territory);
	if (silent)
		return;
	if (previous != NONE && player_halo2_get(previous))
	{
		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_territories,
			teams ? _territories_event_halo2_team_lost : _territories_event_halo2_lost);
		event.cause_player_index = holder;
		event.effect_player_index = previous;
		if (teams)
		{
			if (holder != NONE)
				event.cause_team = game_engine_halo2_player_team(player_halo2_get(holder));
			event.effect_team = game_engine_halo2_player_team(player_halo2_get(previous));
		}
		event.territory_index = (short)territory;
		game_engine_event_halo2_send(&event);
	}
	if (holder != NONE)
	{
		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_territories,
			teams ? _territories_event_halo2_team_captured : _territories_event_halo2_captured);
		event.cause_player_index = holder;
		if (teams)
			event.cause_team = game_engine_halo2_player_team(player_halo2_get(holder));
		event.territory_index = (short)territory;
		game_engine_event_halo2_send(&event);
	}
}

/* K territories_update_players (@retail 0x2bfc40): each player's territory.
Outside all of them a player with a unit loses up to three ticks of
progress a tick; without a unit, the player forgets the last territory and
loses all progress only if still in one. Going back into the last
territory alone keeps the progress; in overlaps the last one wins */
static void territory_halo2_update_players(
	void)
{
	struct territory_halo2_state *state = territory_halo2_state();
	long index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		struct territory_halo2_progress *progress = territory_halo2_progress(index);

		if (player->unit_index != NONE)
		{
			real_point3d position;
			boolean inside = FALSE;
			long i;

			object_halo2_world_position(player->unit_index, &position);
			for (i = 0; i < (short)state->territory_count; i++)
			{
				real_point3d center;

				if (territory_halo2_center(i, &center))
				{
					real dx = position.x - center.x;
					real dy = position.y - center.y;
					real distance_squared = dy * dy + dx * dx;

					if (distance_squared < state->radii[i] * state->radii[i] &&
						state->heights_above_center[i] > position.z - center.z &&
						state->depths_below_center[i] > center.z - position.z)
					{
						inside = TRUE;
						if ((signed char)progress->current_territory != i)
						{
							progress->current_territory = (unsigned char)i;
							if ((signed char)progress->previous_territory != i)
								territory_halo2_clear_progress(progress);
							progress->previous_territory = TERRITORY_HALO2_NONE;
						}
					}
				}
			}
			if (!inside)
			{
				long remaining;

				if (progress->current_territory != TERRITORY_HALO2_NONE)
				{
					progress->previous_territory = progress->current_territory;
					progress->current_territory = TERRITORY_HALO2_NONE;
				}
				if (progress->neutralization_ticks > 0)
				{
					remaining = progress->neutralization_ticks - TERRITORY_HALO2_DECAY_TICKS;
					if (remaining < 0)
						remaining = 0;
					progress->capture_ticks = 0;
					progress->neutralization_ticks = (short)remaining;
					progress->hud_progress = (unsigned char)((short)remaining * TERRITORY_HALO2_HUD_PROGRESS_MAX /
						(short)state->neutralization_ticks);
				}
				else if (progress->capture_ticks > 0)
				{
					remaining = progress->capture_ticks - TERRITORY_HALO2_DECAY_TICKS;
					if (remaining < 0)
						remaining = 0;
					progress->neutralization_ticks = 0;
					progress->capture_ticks = (short)remaining;
					progress->hud_progress = (unsigned char)((short)remaining * TERRITORY_HALO2_HUD_PROGRESS_MAX /
						(short)state->capture_ticks);
				}
			}
		}
		else
		{
			progress->previous_territory = TERRITORY_HALO2_NONE;
			if (progress->current_territory != TERRITORY_HALO2_NONE)
			{
				progress->current_territory = TERRITORY_HALO2_NONE;
				territory_halo2_clear_progress(progress);
			}
		}
	}
}

/* K territories_update_scores (@retail 0x2c0a90): on each whole second of
an active round, a point to the holder of each held territory, and the
points left to win if the score moved */
static void territory_halo2_update_scores(
	void)
{
	struct game_engine_halo2_globals const *globals = game_engine_halo2_match_state();
	struct territory_halo2_state *state = territory_halo2_state();
	boolean on_whole_second = game_engine_halo2_game_time() % game_engine_halo2_ticks_per_second() == 0;
	long i;

	if (globals->round_state != _game_engine_halo2_round_active ||
		(!game_engine_halo2_distributed_client() && globals->requested_round_state != _game_engine_halo2_round_active) ||
		!on_whole_second)
	{
		return;
	}
	for (i = 0; i < (short)state->territory_count; i++)
	{
		if (territory_halo2_marker(i) != NONE && state->holder_indices[i] != NONE)
		{
			long holder = state->holder_indices[i];
			long old_score = game_engine_halo2_get_player_score(holder);
			long score;

			game_engine_halo2_add_player_score(1, holder);
			score = game_engine_halo2_get_player_score(holder);
			if (score != old_score)
				game_engine_halo2_announce_points_to_win(holder, score);
		}
	}
}

/* K territories_update_holders (@retail 0x2bff80): on neutral ground each
occupant's capture timer runs; on held ground only an enemy's
neutralization timer runs, and only while the holder is away (a holder
inside clears the enemy's progress). A finished timer changes the holder
at once; then everyone still inside a territory that changed hands starts
over */
static void territory_halo2_update_holders(
	void)
{
	struct territory_halo2_state *state = territory_halo2_state();
	unsigned long changed = 0;
	long index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 const *player = player_halo2_get(index);
		struct territory_halo2_progress *progress = territory_halo2_progress(index);
		long territory = (signed char)progress->current_territory;

		if (territory == NONE || player->unit_index == NONE)
			continue;
		if (state->holder_indices[territory] != NONE)
		{
			/* only the slot picks the holder's timer */
			long holder_slot = state->holder_indices[territory] & TERRITORY_HALO2_PLAYER_SLOT_MASK;

			if (holder_slot != (index & TERRITORY_HALO2_PLAYER_SLOT_MASK))
			{
				struct player_halo2 const *holder = player_halo2_get(state->holder_indices[territory]);
				short holder_team = holder ? holder->settings.team_index : NONE;

				if (game_engine_halo2_is_opposing_team(holder_team, player->settings.team_index))
				{
					if ((signed char)territory_halo2_progress(holder_slot)->current_territory == territory)
					{
						territory_halo2_clear_progress(progress);
					}
					else
					{
						progress->capture_ticks = 0;
						progress->neutralization_ticks++;
						if (progress->neutralization_ticks < (short)state->neutralization_ticks)
						{
							progress->hud_progress = (unsigned char)(progress->neutralization_ticks *
								TERRITORY_HALO2_HUD_PROGRESS_MAX / (short)state->neutralization_ticks);
						}
						else
						{
							territory_halo2_set_holder(NONE, territory, FALSE);
							changed |= 1UL << territory;
						}
					}
				}
			}
		}
		else
		{
			progress->neutralization_ticks = 0;
			progress->capture_ticks++;
			if (progress->capture_ticks < (short)state->capture_ticks)
			{
				progress->hud_progress = (unsigned char)(progress->capture_ticks * TERRITORY_HALO2_HUD_PROGRESS_MAX /
					(short)state->capture_ticks);
			}
			else
			{
				territory_halo2_set_holder(index, territory, FALSE);
				changed |= 1UL << territory;
			}
		}
	}
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct territory_halo2_progress *progress = territory_halo2_progress(index);
		long territory = (signed char)progress->current_territory;

		if (territory != NONE && player_halo2_get(index)->unit_index != NONE && (changed & (1UL << territory)))
			territory_halo2_clear_progress(progress);
	}
}

/* K c_territories_game_engine::set_up_for_map (@retail 0x2bf310): the
state cleared, no markers or holders, the variant's times in ticks (at
least a second each) */
static boolean territory_halo2_set_up_for_map(
	void)
{
	struct territory_halo2_state *state = territory_halo2_state();
	struct game_variant_halo2_territories_settings const *settings = &game_engine_halo2_variant()->settings.territories;
	long ticks_per_second = game_engine_halo2_ticks_per_second();
	long i;

	memset(state, 0, sizeof(*state));
	for (i = 0; i < TERRITORY_HALO2_COUNT; i++)
	{
		state->marker_indices[i] = (unsigned short)NONE;
		state->holder_indices[i] = NONE;
	}
	state->neutralization_ticks = (unsigned short)(ticks_per_second *
		(settings->neutralization_time < TERRITORY_HALO2_MINIMUM_SECONDS ? TERRITORY_HALO2_MINIMUM_SECONDS : settings->neutralization_time));
	state->capture_ticks = (unsigned short)(ticks_per_second *
		(settings->capture_time < TERRITORY_HALO2_MINIMUM_SECONDS ? TERRITORY_HALO2_MINIMUM_SECONDS : settings->capture_time));
	state->territory_count = (unsigned short)settings->territory_count;
	return TRUE;
}

/* K c_territories_game_engine::prepare_round (@retail 0x2bf3d0): held
territories neutral again, their flags removed */
static void territory_halo2_prepare_round(
	void)
{
	struct territory_halo2_state *state = territory_halo2_state();
	long i;

	for (i = 0; i < (short)state->territory_count; i++)
	{
		if (territory_halo2_marker(i) != NONE && state->holder_indices[i] != NONE)
		{
			state->holder_indices[i] = NONE;
			territory_halo2_drop_flag(i);
		}
	}
}

/* K c_territories_game_engine::add_spawn_influences (@retail 0x2bf740):
the friendly-territory influence at each territory the player or a
teammate holds */
static void territory_halo2_add_spawn_influences(
	long player_index,
	struct spawn_influence_halo2_list *list)
{
	struct territory_halo2_state const *state = territory_halo2_state();
	struct player_halo2 const *player = player_halo2_get(player_index);
	long i;

	for (i = 0; i < (short)state->territory_count; i++)
	{
		struct player_halo2 const *holder;
		real_point3d center;

		if (!territory_halo2_center(i, &center))
			continue;
		holder = state->holder_indices[i] != NONE ? player_halo2_get(state->holder_indices[i]) : NULL;
		if (state->holder_indices[i] == player_index ||
			(holder && player && holder->settings.team_index == player->settings.team_index))
		{
			spawn_influence_halo2_add_by_type(_territory_halo2_spawn_friendly, &center, list);
		}
	}
}

/* K c_territories_game_engine::on_game_started (@retail 0x2bf5b0): each
territory's cylinder from its markers: the first with its number is the
center, up to seven more widen the radius and the heights. A count of 0
searches all eight but leaves none in play */
static void territory_halo2_on_game_started(
	void)
{
	struct territory_halo2_state *state = territory_halo2_state();
	short configured_count = game_engine_halo2_variant()->settings.territories.territory_count;
	long i;

	for (i = 0; i < TERRITORY_HALO2_COUNT; i++)
	{
		long ids[TERRITORY_HALO2_MAXIMUM_MARKERS];
		long count, j;
		real_point3d center;

		if (configured_count != 0 && configured_count <= i)
			continue;
		count = game_engine_halo2_marker_find_matching(_territory_halo2_marker, NONE, (short)i,
			TERRITORY_HALO2_MAXIMUM_MARKERS, ids);
		if (count < 1)
			continue;
		state->marker_indices[i] = (unsigned short)ids[0];
		center = game_engine_halo2_marker_get(ids[0])->position;
		state->radii[i] = TERRITORY_HALO2_MINIMUM_RADIUS;
		state->depths_below_center[i] = TERRITORY_HALO2_MINIMUM_DEPTH_BELOW;
		state->heights_above_center[i] = TERRITORY_HALO2_MINIMUM_HEIGHT_ABOVE;
		for (j = 1; j < count; j++)
		{
			/* K territory_marker_extents_include */
			real_point3d point = game_engine_halo2_marker_get(ids[j])->position;
			real dx = point.x - center.x, dy = point.y - center.y;
			real distance = (real)sqrt(dy * dy + dx * dx);
			real below = center.z - point.z;
			real above = point.z - center.z + TERRITORY_HALO2_HEIGHT_ABOVE_PADDING;

			if (distance > state->radii[i])
				state->radii[i] = distance;
			if (below > state->depths_below_center[i])
				state->depths_below_center[i] = below;
			if (above > state->heights_above_center[i])
				state->heights_above_center[i] = above;
		}
	}
}

/* K c_territories_game_engine::can_pick_up_objective (@retail 0x2bfbe0):
never a flag or bomb, so nobody carries off a territory's flag */
static boolean territory_halo2_can_pick_up_objective(
	long player_index,
	long object_index)
{
	(void)player_index;
	return game_engine_halo2_weapon_objective_type(object_index) != _game_engine_halo2_weapon_objective_flag_or_bomb;
}

/* K c_territories_game_engine::update (@retail 0x2c0230): but on a
distributed client or in the finish countdown, the occupants, the
territories of holders gone or left made neutral, the holders, the scores */
static void territory_halo2_update(
	void)
{
	struct territory_halo2_state *state = territory_halo2_state();
	long i;

	if (game_engine_halo2_distributed_client() || territory_halo2_finish_countdown_started())
		return;
	territory_halo2_update_players();
	for (i = 0; i < (short)state->territory_count; i++)
	{
		if (territory_halo2_marker(i) != NONE && state->holder_indices[i] != NONE)
		{
			struct player_halo2 const *player = player_halo2_get(state->holder_indices[i]);

			if (!player || game_engine_halo2_player_flag(player, _player_halo2_has_left_bit))
				territory_halo2_set_holder(NONE, i, FALSE);
		}
	}
	territory_halo2_update_holders();
	territory_halo2_update_scores();
}

/* K c_territories_game_engine::on_objective_registered (@retail 0x2c0400) */
static void territory_halo2_on_objective_registered(
	long object_index)
{
	territory_halo2_update_item_colors(object_index);
}

/* (ours, for the log) the held territories and each player's progress */
static void territory_halo2_describe_state(
	char *line,
	long size)
{
	struct territory_halo2_state const *state = territory_halo2_state();
	long used = 0, i;

	used += snprintf(line + used, (size_t)(size - used), "territories:");
	for (i = 0; i < (short)state->territory_count && used < size; i++)
	{
		struct game_engine_halo2_objective const *entry;

		if (territory_halo2_marker(i) == NONE)
			continue;
		entry = game_engine_halo2_find_objective_entry((short)i);
		used += snprintf(line + used, (size_t)(size - used), " %ld holder %lx flag %lx;", i,
			(unsigned long)state->holder_indices[i], (unsigned long)(entry ? entry->object_index : NONE));
	}
	for (i = 0; i < TERRITORY_HALO2_PLAYER_LIMIT && used < size; i++)
	{
		struct territory_halo2_progress const *progress = &state->player_progress[i];

		if (progress->current_territory == 0 && progress->previous_territory == 0 && !progress->capture_ticks &&
			!progress->neutralization_ticks)
		{
			continue;
		}
		used += snprintf(line + used, (size_t)(size - used), " player %ld: in %d last %d capture %d neutralize %d hud %d;", i,
			(signed char)progress->current_territory, (signed char)progress->previous_territory, progress->capture_ticks,
			progress->neutralization_ticks, progress->hud_progress);
	}
}

/* (ours, for the log) the times and each territory's cylinder, at the start */
static void territory_halo2_describe_map(
	void (*print)(char const *format, ...))
{
	struct territory_halo2_state const *state = territory_halo2_state();
	long i;

	print("halo2 game engine: start: territories count %d, capture ticks %d, neutralization ticks %d", state->territory_count,
		state->capture_ticks, state->neutralization_ticks);
	for (i = 0; i < TERRITORY_HALO2_COUNT; i++)
	{
		real_point3d center;

		if (territory_halo2_center(i, &center))
		{
			print("halo2 game engine: start: territory %ld: marker %d at %.2f %.2f %.2f, radius %.2f, below %.2f, above %.2f", i,
				territory_halo2_marker(i), center.x, center.y, center.z, state->radii[i], state->depths_below_center[i],
				state->heights_above_center[i]);
		}
	}
}

/* ---------- public code */

/* (ours, a lab aid for the headless input) the nearest territory in play
to the point that the player's team doesn't hold */
boolean game_engine_halo2_territory_to_take(
	long player_index,
	real_point3d const *from,
	real_point3d *center)
{
	struct game_variant_halo2 const *variant;
	struct territory_halo2_state const *state;
	struct player_halo2 const *player = player_halo2_get(player_index);
	real best = -1.0f;
	long i;

	if (!player || !game_engine_halo2_is_active() || !(variant = game_engine_halo2_variant()) ||
		variant->engine_type != GAME_ENGINE_HALO2_TYPE_TERRITORIES)
	{
		return FALSE;
	}
	state = territory_halo2_state();
	for (i = 0; i < (short)state->territory_count; i++)
	{
		struct player_halo2 const *holder = state->holder_indices[i] != NONE ? player_halo2_get(state->holder_indices[i]) : NULL;
		real_point3d point;
		real dx, dy, distance;

		if (!territory_halo2_center(i, &point) || state->holder_indices[i] == player_index ||
			(holder && game_engine_halo2_is_team_game() && holder->settings.team_index == player->settings.team_index))
		{
			continue;
		}
		dx = point.x - from->x;
		dy = point.y - from->y;
		distance = dx * dx + dy * dy;
		if (best < 0.0f || distance < best)
		{
			best = distance;
			*center = point;
		}
	}
	return best >= 0.0f;
}

/* K c_territories_game_engine::on_player_ready (@retail 0x2bf480): the
opening message to the newly ready player */
static void territory_halo2_on_player_ready(
	long player_index)
{
	struct game_engine_event_halo2 event;

	game_engine_event_halo2_initialize(&event, _game_event_halo2_group_territories, _territories_event_halo2_start);
	event.recipient_player_index = player_index;
	game_engine_event_halo2_send(&event);
}

/* K c_territories_game_engine::on_player_team_changed (@retail 0x2bf4e0):
the player's territories given up and their flags removed */
static void territory_halo2_on_player_team_changed(
	long player_index)
{
	struct territory_halo2_state *state = territory_halo2_state();
	long i;

	if (game_engine_halo2_distributed_client())
		return;
	for (i = 0; i < (short)state->territory_count; i++)
	{
		if (territory_halo2_marker(i) != NONE && state->holder_indices[i] == player_index && state->holder_indices[i] != NONE)
		{
			state->holder_indices[i] = NONE;
			territory_halo2_drop_flag(i);
		}
	}
}

/* K c_territories_game_engine::get_event_token_text (@retail 0x2c02f0):
#territory_name, the scenario's name for territories 0 to 7 */
static long territory_halo2_get_event_token_text(
	unsigned short const *token,
	long token_length,
	struct game_engine_event_halo2 const *event,
	unsigned short *destination,
	long remaining)
{
	struct scenario_halo2 const *scenario = scenario_halo2_get();
	unsigned short text[GAME_ENGINE_HALO2_TEXT_CAPACITY];
	long result;

	if (!game_engine_event_halo2_token_is("#territory_name", token, token_length) || !event ||
		event->territory_index == NONE)
	{
		return 0;
	}
	/* K: 8 to 14 leave the handle unset */
	if (event->territory_index < 0 || event->territory_index >= TERRITORY_HALO2_NAME_COUNT)
		return 0;
	text[0] = 0;
	if (scenario && scenario->territory_string_list_index != NONE)
		strings_halo2_copy(scenario->territory_string_list_index, TERRITORY_HALO2_FIRST_NAME + event->territory_index, text);
	result = game_engine_event_halo2_put_text(destination, remaining, text);
	return result < 0 ? remaining : result;
}

/* K c_territories_game_engine (hill_and_territories.cpp): the methods that run so far */
/* ---------- private code: the HUD */

#define TERRITORY_HALO2_CLAIMED_MARKER_HEIGHT 0.4f /* K k_territory_claimed_marker_height */

/* K territory_marker_color (hill_and_territories.cpp @retail 0x2bf8d0):
gray without a viewer or a holder; the holder's team color in team games,
else the viewer's marker color */
static void territory_halo2_marker_color(
	long player_index,
	long territory,
	real_rgb_color *color)
{
	long holder = territory_halo2_state()->holder_indices[territory];
	struct player_halo2 const *player;

	if (player_index != NONE && holder != NONE && (player = player_halo2_get(holder)) != NULL)
	{
		if (game_engine_halo2_is_team_variant())
			player_halo2_team_color(game_engine_halo2_player_team(player), color);
		else
			hud_markers_halo2_local_color(color);
	}
	else
		*color = hud_marker_halo2_gray;
}

/* K c_territories_game_engine::draw_player_hud (hill_and_territories.cpp
@retail 0x2bf960): each territory's marker, raised for a held one (the
flag there or not), and for a viewer with a unit the nonhostile players' */
static void territory_halo2_draw_player_hud(
	long local_user_index)
{
	struct territory_halo2_state const *state = territory_halo2_state();
	long player_index = game_engine_halo2_local_user_player(local_user_index);
	long territory;

	for (territory = 0; territory < (short)state->territory_count; territory++)
	{
		struct scenario_marker_halo2 const *entry;
		struct hud_marker_halo2 marker;
		real_rgb_color color;

		if ((short)state->marker_indices[territory] == NONE ||
			!(entry = game_engine_halo2_marker_get((short)state->marker_indices[territory])))
		{
			continue;
		}
		territory_halo2_marker_color(player_index, territory, &color);
		marker.never_fades = FALSE;
		marker.has_border = FALSE;
		marker.label_index = HUD_MARKER_HALO2_LABEL_INDEX;
		marker.position = entry->position;
		marker.base_height = state->holder_indices[territory] != NONE && player_halo2_get(state->holder_indices[territory]) ?
			TERRITORY_HALO2_CLAIMED_MARKER_HEIGHT : 0.0f;
		marker.maximum_lift = HUD_MARKER_HALO2_DEFAULT_MAXIMUM_LIFT;
		marker.screen_height_offset = 0.0f;
		marker.ignored_object_index = NONE;
		marker.alpha = 1.0f;
		marker.fill_fraction = 1.0f;
		marker.icon_count = 1;
		marker.icons[0].kind = _hud_marker_icon_halo2_territory;
		marker.icons[0].primary_color = color;
		marker.icons[0].secondary_color = color;
		marker.icons[0].timer_fraction = 1.0f;
		marker.icons[0].player_index = NONE;
		marker.primary_color = color;
		marker.secondary_color = color;
		hud_markers_halo2_draw(&marker);
	}
	game_engine_halo2_draw_teammate_markers(player_index);
}

/* ---------- public code: the score display */

#define TERRITORY_HALO2_PROGRESS_MAXIMUM 63.0f /* K k_zone_progress_maximum */

/* K game_engine_build_score_display's Territories part (@retail 0x15f3a0,
K s_score_zone_view over the territories' state): a bar for each
territory with a marker. A held one shrinks, in the holder's team color
(gray without a team), as the furthest player in it nears neutralizing it;
a neutral one grows with the best capture in it (the lowest slot on a tie),
in that player's team color, or stays clear */
void game_engine_halo2_territories_score_zones(
	struct game_engine_halo2_score_display *display)
{
	struct territory_halo2_state const *state = territory_halo2_state();
	unsigned long present = 0;
	long index, territory;

	display->zone_count = 0;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
		present |= 1UL << (short)index;
	for (territory = 0; territory < (short)state->territory_count && display->zone_count < GAME_ENGINE_HALO2_HUD_ZONE_CAPACITY;
		territory++)
	{
		long holder = state->holder_indices[territory];
		unsigned char progress = 0;
		long slot;

		if ((short)state->marker_indices[territory] == NONE)
			continue;
		if (holder != NONE)
		{
			struct player_halo2 const *owner = player_halo2_get(holder);
			real_rgb_color color = hud_marker_halo2_gray;

			if (owner && game_engine_halo2_player_team(owner) != NONE)
				player_halo2_team_color(game_engine_halo2_player_team(owner), &color);
			for (slot = 0; slot < TERRITORY_HALO2_PLAYER_LIMIT; slot++)
			{
				struct territory_halo2_progress const *player = &state->player_progress[slot];

				if (((unsigned short)present & (1 << slot)) && (signed char)player->current_territory == territory &&
					progress <= player->hud_progress)
				{
					progress = player->hud_progress;
				}
			}
			display->zone_colors[display->zone_count] = fog_halo2_pack_color3f(color.n);
			display->zone_progress[display->zone_count] = 1.0f - (real)progress * (1.0f / TERRITORY_HALO2_PROGRESS_MAXIMUM);
		}
		else
		{
			long best = NONE;

			for (slot = 0; slot < TERRITORY_HALO2_PLAYER_LIMIT; slot++)
			{
				struct territory_halo2_progress const *player = &state->player_progress[slot];

				if (((unsigned short)present & (1 << slot)) && (signed char)player->current_territory == territory &&
					player->hud_progress > progress)
				{
					best = slot;
					progress = player->hud_progress;
				}
			}
			if (best != NONE)
			{
				struct player_halo2 const *capturing = player_halo2_get_by_slot(best);
				real_rgb_color color = hud_marker_halo2_gray;

				if (capturing && game_engine_halo2_player_team(capturing) != NONE)
					player_halo2_team_color(game_engine_halo2_player_team(capturing), &color);
				display->zone_colors[display->zone_count] = fog_halo2_pack_color3f(color.n);
				display->zone_progress[display->zone_count] = (real)progress * (1.0f / TERRITORY_HALO2_PROGRESS_MAXIMUM);
			}
			else
			{
				display->zone_colors[display->zone_count] = 0;
				display->zone_progress[display->zone_count] = 0.0f;
			}
		}
		display->zone_count++;
	}
}

/* K game_engine_build_score_display's charge bar in Territories: the
player's progress in the territory it's in, FALSE for none */
boolean game_engine_halo2_territories_player_charge(
	long player_index,
	real *fraction)
{
	struct territory_halo2_progress const *progress =
		&territory_halo2_state()->player_progress[(player_index & 0xFFFF) % TERRITORY_HALO2_PLAYER_LIMIT];

	if (!progress->hud_progress || (signed char)progress->current_territory == NONE)
		return FALSE;
	*fraction = (real)progress->hud_progress * (1.0f / TERRITORY_HALO2_PROGRESS_MAXIMUM);
	return TRUE;
}

struct game_engine_halo2_type const game_engine_halo2_territories = {
	GAME_ENGINE_HALO2_TYPE_TERRITORIES,
	territory_halo2_set_up_for_map,
	NULL,
	NULL,
	territory_halo2_update,
	NULL,
	NULL,
	NULL,
	NULL,
	/* K player_has_bonus (@retail 0x2c02e0): c_game_engine's */
	NULL,
	territory_halo2_can_pick_up_objective,
	NULL,
	NULL,
	territory_halo2_add_spawn_influences,
	territory_halo2_prepare_round,
	territory_halo2_describe_state,
	NULL,
	NULL,
	territory_halo2_on_game_started,
	NULL,
	territory_halo2_on_objective_registered,
	NULL,
	NULL,
	territory_halo2_describe_map,
	territory_halo2_get_event_token_text,
	territory_halo2_on_player_team_changed,
	NULL,
	territory_halo2_on_player_ready,
	territory_halo2_draw_player_hud,
	NULL,
};

#endif
