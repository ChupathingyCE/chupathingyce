/*
GAME_ENGINE_JUGGERNAUT_HALO2.C

Halo 2's Juggernaut (game_engine_halo2_types.h): a player takes the role by
killing the juggernaut and scores by killing players without it; the host
chooses a juggernaut at random when nobody holds the role.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/juggernaut.cpp; each function cites its original.

The events (the new juggernaut, the opening, the juggernaut killed) and
the statistics (control time, kills as the juggernaut, juggernauts killed)
are here. What isn't here yet, each where Kirk has it: the status message
(get_player_status_message), the markers over the hunters' allies
(draw_player_hud), and a distributed game's mode update
(initialize/build/apply_mode_update: ours is synchronous, every machine
runs the same ticks). on_player_left has no caller yet (players don't leave
during a game); update clears a departed player's role as K's does.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_events_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_results_halo2.h"
#include "game/players_halo2.h"
#include "main/main_halo2.h"

#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K e_juggernaut_speed */
	_juggernaut_halo2_speed_slow = 0,
	_juggernaut_halo2_speed_normal = 1,
	_juggernaut_halo2_speed_fast = 2,

	/* K globals.h juggernaut_rules: the game type's engine flags */
	JUGGERNAUT_HALO2_CAMOUFLAGE_FLAG = 1 << 2,
	JUGGERNAUT_HALO2_BYSTANDER_KILL_PENALTY_FLAG = 1 << 3,
	JUGGERNAUT_HALO2_EXTRA_DAMAGE_FLAG = 1 << 4,
	JUGGERNAUT_HALO2_DAMAGE_RESISTANCE_FLAG = 1 << 6,
};

#define JUGGERNAUT_HALO2_SPEED_SLOW_MULTIPLIER 0.75f   /* K k_juggernaut_speed_slow_multiplier */
#define JUGGERNAUT_HALO2_SPEED_NORMAL_MULTIPLIER 1.0f  /* K k_juggernaut_speed_normal_multiplier */
#define JUGGERNAUT_HALO2_SPEED_FAST_MULTIPLIER 1.5f    /* K k_juggernaut_speed_fast_multiplier */

/* ---------- structures */

/* K s_juggernaut_globals, in the match state's game type state: a bit for
each player who is a juggernaut, and one for each of their teams */
struct juggernaut_halo2_globals
{
	unsigned short players;
	unsigned short teams;
};

/* ---------- private code */

static struct juggernaut_halo2_globals *juggernaut_halo2_globals(
	void)
{
	return (struct juggernaut_halo2_globals *)game_engine_halo2_match_state()->game_type_state;
}

/* K juggernaut_update_teams (@retail 0x192b20): the teams with a
juggernaut, from the players' mask */
static void juggernaut_halo2_update_teams(
	void)
{
	struct juggernaut_halo2_globals *globals = juggernaut_halo2_globals();
	long index;

	globals->teams = 0;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		if (globals->players & (1 << (signed char)index))
			globals->teams |= (unsigned short)(1 << game_engine_halo2_player_team(player_halo2_get(index)));
	}
}

/* K juggernaut_set (@retail 0x192970): the host announces a new
juggernaut before setting the bit */
static void juggernaut_halo2_set(
	long player_index,
	boolean juggernaut)
{
	struct juggernaut_halo2_globals *globals = juggernaut_halo2_globals();
	long slot = player_index & 0xFFFF;

	if (juggernaut)
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_juggernaut, _juggernaut_event_halo2_new_juggernaut);
		event.cause_player_index = player_index;
		if (!game_engine_halo2_distributed_client())
			game_engine_event_halo2_send(&event);
		globals->players |= (unsigned short)(1 << slot);
	}
	else
		globals->players &= (unsigned short)~(1 << slot);
	juggernaut_halo2_update_teams();
}

/* K juggernaut_choose_random (@retail 0x192a30): a random player who isn't
a juggernaut or the excluded one, with a unit and neither queued to
respawn nor out of lives, or whose machine isn't ready yet */
static void juggernaut_halo2_choose_random(
	long excluded_player_index)
{
	struct juggernaut_halo2_globals *globals = juggernaut_halo2_globals();
	long candidates[PLAYERS_HALO2_LIMIT];
	long count = 0, index;

	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		struct player_halo2 const *player;
		boolean queued_or_out_of_lives;

		if ((globals->players & (1 << (index & 0xFFFF))) || excluded_player_index == index)
			continue;
		player = player_halo2_get(index);
		queued_or_out_of_lives = game_engine_halo2_player_respawn_is_queued(index) || game_engine_halo2_player_is_out_of_lives(index);
		if ((!queued_or_out_of_lives && player->unit_index != NONE) ||
			(!game_engine_halo2_player_flag(player, _player_halo2_connected_bit) &&
				!game_engine_halo2_player_flag(player, _player_halo2_has_left_bit)))
		{
			candidates[count++] = index;
		}
	}
	if (count > 0)
		juggernaut_halo2_set(candidates[main_halo2_random(main_halo2_deterministic_seed()) % (unsigned int)count], TRUE);
}

/* K c_juggernaut_engine::set_up_for_map (@retail 0x1921d0) */
static boolean juggernaut_halo2_set_up_for_map(
	void)
{
	memset(juggernaut_halo2_globals(), 0, sizeof(struct juggernaut_halo2_globals));
	return TRUE;
}

/* K c_juggernaut_engine::on_player_joined (@retail 0x1921f0): the slot's
role cleared */
static void juggernaut_halo2_on_player_joined(
	long player_index)
{
	if (!game_engine_halo2_distributed_client())
	{
		juggernaut_halo2_globals()->players &= (unsigned short)~(1 << (short)player_index);
		juggernaut_halo2_update_teams();
	}
}

/* K c_juggernaut_engine::update (@retail 0x192530): a departed juggernaut,
or one queued to respawn or out of lives once its machine is ready, loses
the role; with nobody in it, a random choice */
static void juggernaut_halo2_update(
	void)
{
	struct juggernaut_halo2_globals *globals = juggernaut_halo2_globals();
	unsigned short players = 0;
	long count = 0, index;

	if (game_engine_halo2_distributed_client())
		return;
	for (index = game_engine_halo2_next_player(NONE, FALSE); index != NONE; index = game_engine_halo2_next_player(index, FALSE))
	{
		long slot = index & 0xFFFF;

		if (globals->players & (1 << slot))
		{
			struct player_halo2 const *player = player_halo2_get(index);
			boolean remove = game_engine_halo2_player_flag(player, _player_halo2_has_left_bit) ||
				(game_engine_halo2_player_flag(player, _player_halo2_connected_bit) &&
					(game_engine_halo2_player_respawn_is_queued(index) || game_engine_halo2_player_is_out_of_lives(index)));

			if (remove)
				juggernaut_halo2_set(index, FALSE);
			else
			{
				players |= (unsigned short)(1 << slot);
				count++;
			}
		}
	}
	/* the iterator skips departed players: rebuilding the mask clears them */
	if (globals->players ^ players)
		globals->players = players;
	if (count == 0)
		juggernaut_halo2_choose_random(NONE);
}

/* K c_juggernaut_engine::get_player_speed_multiplier (@retail 0x1924c0) */
static real juggernaut_halo2_get_player_speed_multiplier(
	long player_index)
{
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();
	real result = JUGGERNAUT_HALO2_SPEED_NORMAL_MULTIPLIER;

	if (juggernaut_halo2_globals()->players & (1 << (short)player_index))
	{
		/* K juggernaut_speed: the king settings' mode parameter */
		switch (variant->settings.king.mode_parameter)
		{
		case _juggernaut_halo2_speed_slow:
			result = JUGGERNAUT_HALO2_SPEED_SLOW_MULTIPLIER;
			break;
		case _juggernaut_halo2_speed_normal:
			result = JUGGERNAUT_HALO2_SPEED_NORMAL_MULTIPLIER;
			break;
		case _juggernaut_halo2_speed_fast:
			result = JUGGERNAUT_HALO2_SPEED_FAST_MULTIPLIER;
			break;
		}
	}
	return result;
}

/* K c_juggernaut_engine::teams_are_hostile (@retail 0x192670): two teams
are enemies if either has a juggernaut; with none in play, any two */
static boolean juggernaut_halo2_teams_are_hostile(
	short team_a,
	short team_b)
{
	unsigned short teams = juggernaut_halo2_globals()->teams;

	if (team_a == team_b)
		return FALSE;
	if (!teams)
		return TRUE;
	return ((teams & (1 << team_a)) != 0) | ((teams & (1 << team_b)) != 0);
}

/* K c_juggernaut_engine::on_player_kill (@retail 0x1922a0): killing the
juggernaut takes the role; the juggernaut's kill scores a point; the
variant can take one for a kill between two others; the juggernaut's
suicide draws another at once; the juggernaut's death is announced, and
the kills counted */
static void juggernaut_halo2_on_player_kill(
	long killer,
	long victim,
	boolean kill_uncredited,
	long kill_award)
{
	struct juggernaut_halo2_globals *globals = juggernaut_halo2_globals();
	struct game_variant_halo2 const *variant = game_engine_halo2_variant();

	(void)kill_uncredited;
	(void)kill_award;
	if (game_engine_halo2_distributed_client())
		return;
	if (killer != victim && victim != NONE && (globals->players & (1 << (signed char)victim)))
	{
		struct game_engine_event_halo2 event;

		game_engine_event_halo2_initialize(&event, _game_event_halo2_group_juggernaut, _juggernaut_event_halo2_killed);
		event.cause_player_index = killer;
		event.effect_player_index = victim;
		game_engine_event_halo2_send(&event);
		juggernaut_halo2_set(victim, FALSE);
		/* with no killer, the next update draws a replacement */
		if (killer != NONE)
		{
			juggernaut_halo2_set(killer, TRUE);
			game_results_halo2_add_statistic(killer & 0xFFFF, NONE, _game_statistic_halo2_juggernauts_killed, 1);
		}
	}
	else if (killer != NONE && (globals->players & (1 << (killer & 0xFFFF))) && killer != victim && victim != NONE)
	{
		game_engine_halo2_add_player_score(1, killer);
		game_results_halo2_add_statistic(killer & 0xFFFF, NONE, _game_statistic_halo2_kills_as_juggernaut, 1);
	}
	else if ((variant->settings.engine_flags & JUGGERNAUT_HALO2_BYSTANDER_KILL_PENALTY_FLAG) && killer != NONE && victim != NONE &&
		killer != victim && !game_engine_halo2_juggernaut_is((short)killer) && !game_engine_halo2_juggernaut_is((short)victim))
	{
		game_engine_halo2_add_player_score(-1, killer);
	}
	else if (victim != NONE && (globals->players & (1 << (signed char)victim)))
	{
		juggernaut_halo2_set(victim, FALSE);
		juggernaut_halo2_choose_random(victim);
	}
}

/* K c_juggernaut_engine::player_has_bonus (@retail 0x1926c0): the
juggernaut's own flags; the others, the shared rules */
static boolean juggernaut_halo2_player_has_bonus(
	long player_index,
	long bonus)
{
	unsigned long flags = game_engine_halo2_variant()->settings.engine_flags;

	if (!game_engine_halo2_juggernaut_is((short)player_index))
		return game_engine_halo2_default_player_has_bonus(player_index, bonus);
	if (bonus == _game_engine_halo2_bonus_camouflage)
		return (flags & JUGGERNAUT_HALO2_CAMOUFLAGE_FLAG) != 0;
	if (bonus == _game_engine_halo2_bonus_extra_damage)
		return (flags & JUGGERNAUT_HALO2_EXTRA_DAMAGE_FLAG) != 0;
	if (bonus == _game_engine_halo2_bonus_damage_resistance)
		return (flags & JUGGERNAUT_HALO2_DAMAGE_RESISTANCE_FLAG) != 0;
	return FALSE;
}

/* (ours, for the log) the masks */
static void juggernaut_halo2_describe_state(
	char *line,
	long size)
{
	struct juggernaut_halo2_globals const *globals = juggernaut_halo2_globals();

	snprintf(line, (size_t)size, "juggernaut players %04x teams %04x", (unsigned)globals->players, (unsigned)globals->teams);
}

/* ---------- public code */

/* K juggernaut_is (@retail 0x192950) */
boolean game_engine_halo2_juggernaut_is(
	short player_slot)
{
	return (juggernaut_halo2_globals()->players & (1 << player_slot)) != 0;
}

/* K c_juggernaut_engine::update_player (@retail 0x192420): a second of
control time for a juggernaut with a unit, each second of an active round */
static void juggernaut_halo2_update_player(
	long player_index)
{
	struct player_halo2 const *player = player_halo2_get(player_index);

	if (!game_engine_halo2_is_round_active() || game_engine_halo2_game_time() % game_engine_halo2_ticks_per_second())
		return;
	if ((juggernaut_halo2_globals()->players & (1 << (player_index & 0xFFFF))) && player && player->unit_index != NONE)
		game_results_halo2_add_statistic(player_index & 0xFFFF, NONE, _game_statistic_halo2_juggernaut_time, 1);
}

/* K c_juggernaut_engine::on_player_ready (@retail 0x192240): the opening
event to the newly ready player */
static void juggernaut_halo2_on_player_ready(
	long player_index)
{
	game_engine_halo2_send_opening_event(_game_event_halo2_group_juggernaut, _juggernaut_event_halo2_started, player_index);
}

/* K c_juggernaut_engine (g_game_engine_table[_match_engine_juggernaut]) */
/* K c_juggernaut_engine::draw_player_hud (juggernaut.cpp @retail
0x192780): the nonhostile players' markers, for those who hunt the
juggernaut only */
static void juggernaut_halo2_draw_player_hud(
	long local_user_index)
{
	long player_index = game_engine_halo2_local_user_player(local_user_index);

	if (player_index == NONE || (juggernaut_halo2_globals()->players & (1 << (player_index & 0xFFFF))))
		return;
	game_engine_halo2_draw_teammate_markers(player_index);
}

struct game_engine_halo2_type const game_engine_halo2_juggernaut =
{
	GAME_ENGINE_HALO2_TYPE_JUGGERNAUT,
	juggernaut_halo2_set_up_for_map,
	juggernaut_halo2_on_player_joined,
	juggernaut_halo2_on_player_kill,
	juggernaut_halo2_update,
	juggernaut_halo2_update_player,
	juggernaut_halo2_teams_are_hostile,
	NULL,
	juggernaut_halo2_get_player_speed_multiplier,
	juggernaut_halo2_player_has_bonus,
	NULL,
	NULL,
	NULL,
	NULL,
	NULL,
	juggernaut_halo2_describe_state,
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
	juggernaut_halo2_on_player_ready,
	juggernaut_halo2_draw_player_hud,
	NULL,
};

#endif
