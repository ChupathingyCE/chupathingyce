/*
H3_GAMETYPES.C

Halo 3's game types this engine has no game engine of its own for, on a
Halo 3 level: Infection and VIP, played on Team Slayer by the host; Halo 3's
start of a Juggernaut game; and the level's own territories given to
Territories (h2_territories.c).

A game type here is a Team Slayer variant with a mark and a kind in the
variant's bytes past Slayer's three switches (zeros in every other Slayer
variant), so it travels with the variant: the names "infection" and "vip"
of game_engine_get_variant_by_name build them.

Infection (Halo 3's built-in variant: 3 rounds, a quarter of the players
start as zombies, respawn 3 s, 1 point for a zombie killed and 1 for a human
infected, -1 for a suicide or a betrayal):
- the red team is the humans, the blue team the zombies. A second after the
  round starts a quarter of the players (one at least) are made zombies, at
  random; the others are humans.
- a human who dies comes back a zombie. A zombie comes back a zombie.
- a round ends 3 s after the last human is gone; the next starts with
  everyone human again and new zombies. After the third the game ends.
- the points are Team Slayer's: one a kill of the other side, to the killer
  and to the side the killer is on then.
- a zombie carries the energy sword where the level has one.
Not from the disc's data, which lists none of these: that zombies carry the
sword, that any death (not only a zombie's kill) infects, and how the next
round's zombies are picked (the variant says "winner"; picked at random
here). The humans' and zombies' own traits and the last human's are not
applied.

VIP (Halo 3's built-in variant: teams, 10 points to win, 1 point for killing
the other team's VIP, respawn 5 s, the next VIP by "next kill"):
- each team has one VIP: a living player picked at random 3 s into the game.
- only a kill of the other team's VIP scores. A team whose VIP dies has none
  until one of its players gets a kill, who becomes it; after 10 s without
  one a living player is picked at random.
- the host's own screens mark each VIP with a nav point; a joined machine
  sees the teams and the score only.
The VIP's own traits are not applied (not in the disc's data read so far).

Juggernaut (Halo 3's built-in variant: a random first juggernaut, 3 s after
the game is without one; killing the juggernaut makes the killer it): this
engine's own Juggernaut waits for the first kill instead, so on a Halo 3
level a living player is picked at random after those 3 s.

HALO_H3_GAMETYPES_LOG=1: each change logged. Host authoritative: a client
does none of this.
*/

#include "cseries.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "game/game_engine_playlist.h"
#include "game/players.h"
#include "interface/hud_messaging.h"
#include "math/real_math.h"
#include "memory/data.h"
#include "objects/objects.h"
#include "tag_files/tag_groups.h"
#include "cache/cache_files.h"
#include "text/unicode.h"
#include "units/units.h"

#include "h2_port.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);
boolean network_game_distributed_client(void);
boolean halo3_mode_active(void);
boolean h3_level_direct_loaded(void);
/* team_change.c's: a player put on a team by a game type's own rule */
boolean team_change_rules_move(long player_index, short team);
/* h2_territories.c's */
void h2_territories_level_set(char const *map_name, long count, real_point3d const *centers, real const *radii, real const *below,
	real const *above);
void territories_variant_set(struct game_variant *variant, long territory_count, long contest_seconds, long control_seconds);
struct game_variant *build_game_variant_territories(struct game_variant *variant);

enum
{
	/* 'H3GT' */
	H3GT_MAGIC = 0x54473348,
	_h3gt_none = 0,
	_h3gt_infection,
	_h3gt_vip,
	H3GT_PLAYERS = HALO_PORT_MAXIMUM_NETWORK_PLAYERS,
	H3GT_HUMANS = 0,
	H3GT_ZOMBIES = 1,
	H3GT_INFECTION_ROUNDS = 3,
	H3GT_ROUND_START_TICKS = TICKS_PER_SECOND,
	H3GT_ROUND_END_TICKS = 3 * TICKS_PER_SECOND,
	H3GT_ROUND_SETTLE_TICKS = 10,
	H3GT_VIP_START_TICKS = 3 * TICKS_PER_SECOND,
	H3GT_VIP_WAIT_TICKS = 10 * TICKS_PER_SECOND,
	H3GT_JUGGERNAUT_DELAY_TICKS = 3 * TICKS_PER_SECOND,
};

/* the game type's bytes in the variant, where Slayer's are (Slayer's three
switches first) */
struct h3gt_variant
{
	boolean no_death_bonus;
	boolean no_kill_penalty;
	boolean kill_in_order;
	byte kind;
	unsigned long magic;
};

typedef char verify_h3gt_variant_size[sizeof(struct h3gt_variant) == 8 && sizeof(struct h3gt_variant) <= sizeof(union game_engine_variant) ? 1 : -1];

static struct
{
	/* the game the state is of (its time: one that went back is a new game) */
	long last_tick;
	/* Infection */
	long round;
	boolean assigned;
	long round_start_tick;
	long assigned_tick;
	long round_end_tick;
	boolean infect[H3GT_PLAYERS];
	long armed_unit[H3GT_PLAYERS];
	boolean over;
	/* VIP: each team's (NONE: none), the tick it lost one, a player whose kill makes them the next */
	long vip[2];
	boolean vip_died[2];
	long vip_lost_tick[2];
	long vip_next[2];
	/* Juggernaut: the tick the game was first seen without one */
	long juggernaut_none_tick;
	/* the level's territories */
	long territory_count;
	real_point3d territory_centers[MAXIMUM_TERRITORIES];
	real territory_radii[MAXIMUM_TERRITORIES];
	real territory_below[MAXIMUM_TERRITORIES];
	real territory_above[MAXIMUM_TERRITORIES];
	char territory_map[64];
} h3gt = { .vip = { NONE, NONE }, .vip_next = { NONE, NONE }, .juggernaut_none_tick = NONE };

static boolean h3gt_log(void)
{
	static int log = -1;

	if (log < 0)
		log = getenv("HALO_H3_GAMETYPES_LOG") && atoi(getenv("HALO_H3_GAMETYPES_LOG"));
	return log > 0;
}

/* ---------- the variants */

static long h3gt_kind_of(struct game_variant const *variant)
{
	struct h3gt_variant settings;

	if (!variant || variant->game_engine_index != game_engine_slayer || !variant->universal_variant.teams)
		return _h3gt_none;
	memcpy(&settings, &variant->game_engine_variant, sizeof(settings));
	return settings.magic == H3GT_MAGIC && (settings.kind == _h3gt_infection || settings.kind == _h3gt_vip) ? settings.kind : _h3gt_none;
}

static long h3gt_kind(void)
{
	return game_engine_running() ? h3gt_kind_of(game_engine_get_variant()) : _h3gt_none;
}

static void h3gt_build(struct game_variant *variant, long kind)
{
	struct game_variant result;
	struct h3gt_variant settings;

	build_game_variant_team_slayer(&result);
	ustrncpy(result.human_readable_game_description, kind == _h3gt_infection ? L"Infection" : L"VIP",
		NUMBEROF(result.human_readable_game_description) - 1);
	csmemset(&settings, 0, sizeof(settings));
	/* (Halo 3 has no faster dead players or slower killers) */
	settings.no_death_bonus = TRUE;
	settings.no_kill_penalty = TRUE;
	settings.kind = (byte)kind;
	settings.magic = H3GT_MAGIC;
	csmemset(&result.game_engine_variant, 0, sizeof(result.game_engine_variant));
	memcpy(&result.game_engine_variant, &settings, sizeof(settings));
	if (kind == _h3gt_infection)
	{
		/* (the rounds end the game, not the score) */
		result.universal_variant.score_to_win = 1000;
		result.universal_variant.respawn_time = 3 * TICKS_PER_SECOND;
		result.universal_variant.suicide_penalty = 5 * TICKS_PER_SECOND;
	}
	else
	{
		result.universal_variant.score_to_win = 10;
		result.universal_variant.respawn_time = 5 * TICKS_PER_SECOND;
		result.universal_variant.suicide_penalty = 10 * TICKS_PER_SECOND;
	}
	*variant = result;
}

/* (game_engine_get_variant_by_name) Halo 3's game types by name; and on a
Halo 3 game this engine's Juggernaut and Territories with Halo 3's times */
boolean h3_gametypes_variant_by_name(char const *name, struct game_variant *variant)
{
	if (!name || !variant)
		return FALSE;
	if (!strcmp(name, "infection"))
		h3gt_build(variant, _h3gt_infection);
	else if (!strcmp(name, "vip"))
		h3gt_build(variant, _h3gt_vip);
	else if (!strcmp(name, "juggernaut") && halo3_mode_active())
	{
		/* (Halo 3's: 10 points, respawn 5 s, a suicide 10 s more) */
		build_game_variant_juggernaut(variant);
		variant->universal_variant.suicide_penalty = 10 * TICKS_PER_SECOND;
	}
	else if (!strcmp(name, "territories") && halo3_mode_active())
	{
		/* (Halo 3's: every territory of the map, 30 s to take one, respawn 10 s, a suicide 10 s more; the score is this
		engine's - a second for each territory held each second, to 5 minutes) */
		build_game_variant_territories(variant);
		territories_variant_set(variant, MAXIMUM_TERRITORIES, 30, 30);
		variant->universal_variant.suicide_penalty = 10 * TICKS_PER_SECOND;
	}
	else
		return FALSE;
	return TRUE;
}

/* ---------- the players */

static boolean h3gt_host(void)
{
	return !network_game_distributed_client();
}

static long h3gt_absolute(long player_index)
{
	long absolute = player_index == NONE ? NONE : DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index);

	return absolute >= 0 && absolute < H3GT_PLAYERS ? absolute : NONE;
}

static boolean h3gt_living(struct player_datum const *player)
{
	struct unit_datum *unit = player->unit_index != NONE ? unit_try_and_get(player->unit_index) : NULL;

	return unit && !TEST_FLAG(unit->object.damage_flags, _object_dead_bit);
}

/* the players in the game (not quit), of a team (NONE: any), living only or not */
static long h3gt_players(long *out, long maximum, long team, boolean living)
{
	struct data_iterator iterator;
	struct player_datum *player;
	long count = 0;

	data_iterator_new(&iterator, player_data);
	while ((player = (struct player_datum *)data_iterator_next(&iterator)) != NULL)
	{
		if (player->quit_out_of_game || (team != NONE && player->team_index != team) || (living && !h3gt_living(player)))
			continue;
		if (count < maximum)
			out[count] = iterator.datum_index;
		count++;
	}
	return MIN(count, maximum);
}

static void h3gt_tell_all(wchar_t const *text)
{
	struct data_iterator iterator;
	struct player_datum *player;

	data_iterator_new(&iterator, player_data);
	while ((player = (struct player_datum *)data_iterator_next(&iterator)) != NULL)
	{
		if (player->local_player_index != NONE)
			hud_print_message(player->local_player_index, text);
	}
}

static void h3gt_new_game(void)
{
	long k;

	h3gt.round = 0;
	h3gt.assigned = FALSE;
	h3gt.round_start_tick = 0;
	h3gt.round_end_tick = NONE;
	h3gt.over = FALSE;
	csmemset(h3gt.infect, 0, sizeof(h3gt.infect));
	for (k = 0; k < H3GT_PLAYERS; k++)
		h3gt.armed_unit[k] = NONE;
	for (k = 0; k < 2; k++)
	{
		h3gt.vip[k] = NONE;
		h3gt.vip_died[k] = FALSE;
		h3gt.vip_next[k] = NONE;
		h3gt.vip_lost_tick[k] = NONE;
	}
	h3gt.juggernaut_none_tick = NONE;
}

/* ---------- Infection */

/* a zombie's new body takes the energy sword in hand, where the level has one */
static void h3gt_arm_zombie(long player_index, struct player_datum *player)
{
	long absolute = h3gt_absolute(player_index);
	struct tag_iterator tags;
	long tag_index, sword = NONE;

	if (absolute == NONE || player->unit_index == NONE || h3gt.armed_unit[absolute] == player->unit_index || !h3gt_living(player))
		return;
	h3gt.armed_unit[absolute] = player->unit_index;
	tag_iterator_new(&tags, 'weap');
	while ((tag_index = tag_iterator_next(&tags)) != NONE && sword == NONE)
	{
		char const *name = tag_get_name(tag_index);

		if (name && strstr(name, "energy_blade"))
			sword = tag_index;
	}
	if (sword != NONE)
	{
		struct object_placement_data data;
		long weapon_index;

		object_placement_data_new(&data, sword, NONE);
		data.position = object_get(player->unit_index)->object.position;
		weapon_index = object_new(&data);
		if (weapon_index != NONE)
		{
			unit_drop_current_weapon(player->unit_index, TRUE);
			if (!unit_add_weapon_to_inventory(player->unit_index, weapon_index, TRUE))
				object_delete(weapon_index);
		}
	}
	if (h3gt_log())
		platform_log("h3 gametypes %ld: infection: zombie %ld %s", (long)game_time_get(), absolute,
			sword != NONE ? "takes the energy sword" : "has no sword: the level has none");
}

static void h3gt_infection_assign(void)
{
	long players[H3GT_PLAYERS], count = h3gt_players(players, H3GT_PLAYERS, NONE, FALSE), zombies, k;
	boolean zombie[H3GT_PLAYERS];

	if (count < 2)
		return;
	/* (a quarter, to the nearest player, one at least) */
	zombies = MAX((count + 2) / 4, 1);
	csmemset(zombie, 0, sizeof(zombie));
	for (k = 0; k < zombies; k++)
	{
		long pick = random_range(0, (short)count), tries = 0;

		while (zombie[pick] && tries++ < count)
			pick = (pick + 1) % count;
		zombie[pick] = TRUE;
	}
	for (k = 0; k < count; k++)
	{
		struct player_datum *player = player_get(players[k]);
		short team = zombie[k] ? H3GT_ZOMBIES : H3GT_HUMANS;

		if (player->team_index != team)
			team_change_rules_move(players[k], team);
	}
	csmemset(h3gt.infect, 0, sizeof(h3gt.infect));
	h3gt.assigned = TRUE;
	h3gt.assigned_tick = game_time_get();
	h3gt.round++;
	h3gt.round_end_tick = NONE;
	platform_log("h3 gametypes %ld: infection: round %ld of %d starts: %ld of %ld players are zombies", (long)game_time_get(), h3gt.round,
		(int)H3GT_INFECTION_ROUNDS, zombies, count);
	h3gt_tell_all(L"Infection: a new round");
}

static void h3gt_infection_update(void)
{
	long now = game_time_get(), players[H3GT_PLAYERS], count, humans = 0, zombies = 0, k;

	if (h3gt.over)
		return;
	if (!h3gt.assigned)
	{
		if (now - h3gt.round_start_tick >= H3GT_ROUND_START_TICKS)
			h3gt_infection_assign();
		return;
	}
	/* (the players the new round moved are on their old team until their bodies are gone, a few updates: no zombie
	armed and no round ended on those) */
	if (now - h3gt.assigned_tick < H3GT_ROUND_SETTLE_TICKS)
		return;
	count = h3gt_players(players, H3GT_PLAYERS, NONE, FALSE);
	for (k = 0; k < count; k++)
	{
		struct player_datum *player = player_get(players[k]);
		long absolute = h3gt_absolute(players[k]);

		/* (a human who died: a zombie before coming back) */
		if (absolute != NONE && h3gt.infect[absolute] && player->team_index == H3GT_HUMANS && !h3gt_living(player))
		{
			if (team_change_rules_move(players[k], H3GT_ZOMBIES) && h3gt_log())
				platform_log("h3 gametypes %ld: infection: player %ld is a zombie now", now, absolute);
		}
		if (absolute != NONE && player->team_index == H3GT_ZOMBIES)
			h3gt.infect[absolute] = FALSE;
		if (player->team_index == H3GT_ZOMBIES)
		{
			zombies++;
			h3gt_arm_zombie(players[k], player);
		}
		else
			humans++;
	}
	/* (the zombies all left: one of the humans) */
	if (zombies == 0 && humans >= 2)
	{
		long pick = players[random_range(0, (short)count)];

		team_change_rules_move(pick, H3GT_ZOMBIES);
		platform_log("h3 gametypes %ld: infection: no zombie left: player %ld is one", now, h3gt_absolute(pick));
		return;
	}
	if (humans == 0 && zombies >= 2)
	{
		if (h3gt.round_end_tick == NONE)
		{
			h3gt.round_end_tick = now + H3GT_ROUND_END_TICKS;
			platform_log("h3 gametypes %ld: infection: round %ld is over: no human left", now, h3gt.round);
			h3gt_tell_all(L"Infection: everyone is infected");
		}
		else if (now >= h3gt.round_end_tick)
		{
			if (h3gt.round >= H3GT_INFECTION_ROUNDS)
			{
				h3gt.over = TRUE;
				platform_log("h3 gametypes %ld: infection: the last round is over: the game ends", now);
				game_engine_end_game();
			}
			else
			{
				h3gt.assigned = FALSE;
				/* (assigned at once: everyone goes back to the humans but the new zombies) */
				h3gt.round_start_tick = now - H3GT_ROUND_START_TICKS;
			}
		}
	}
	else
		h3gt.round_end_tick = NONE;
}

/* ---------- VIP */

static void h3gt_vip_set(long team, long player_index, char const *why)
{
	struct player_datum *player = player_get(player_index);
	wchar_t text[96];

	h3gt.vip[team] = player_index;
	h3gt.vip_died[team] = FALSE;
	h3gt.vip_next[team] = NONE;
	h3gt.vip_lost_tick[team] = NONE;
	platform_log("h3 gametypes %ld: vip: player %ld is team %ld's VIP (%s)", (long)game_time_get(), h3gt_absolute(player_index), team, why);
	usnprintf(text, NUMBEROF(text), L"%s is the %s team's VIP", player->name, team ? L"blue" : L"red");
	h3gt_tell_all(text);
}

static void h3gt_vip_update(void)
{
	long now = game_time_get(), team;

	for (team = 0; team < 2; team++)
	{
		struct player_datum *vip = h3gt.vip[team] != NONE ? player_try_and_get(h3gt.vip[team]) : NULL;

		/* (a VIP who died - seen here an update later, so the kill that took him is scored whichever of the game's calls
		came first -, left or changed sides) */
		if (h3gt.vip[team] != NONE && (h3gt.vip_died[team] || !vip || vip->quit_out_of_game || vip->team_index != team))
		{
			h3gt.vip_died[team] = FALSE;
			h3gt.vip[team] = NONE;
			h3gt.vip_lost_tick[team] = now;
			vip = NULL;
		}
		if (!vip)
		{
			long players[H3GT_PLAYERS], count;
			struct player_datum *next = h3gt.vip_next[team] != NONE ? player_try_and_get(h3gt.vip_next[team]) : NULL;

			if (next && !next->quit_out_of_game && next->team_index == team && h3gt_living(next))
				h3gt_vip_set(team, h3gt.vip_next[team], "its kill");
			else if (now >= H3GT_VIP_START_TICKS && (h3gt.vip_lost_tick[team] == NONE || now - h3gt.vip_lost_tick[team] >= H3GT_VIP_WAIT_TICKS) &&
				(count = h3gt_players(players, H3GT_PLAYERS, team, TRUE)) > 0)
			{
				h3gt_vip_set(team, players[random_range(0, (short)count)], "picked at random");
			}
			game_engine_clear_goal_position((short)team);
			continue;
		}
		/* (its nav point, over its head, for everyone but itself) */
		if (h3gt_living(vip))
		{
			real_point3d position = object_get(vip->unit_index)->object.position;

			game_engine_set_goal_position((short)team, &position, 0.8f, "default", NONE, NONE, h3gt.vip[team]);
		}
		else
			game_engine_clear_goal_position((short)team);
	}
}

/* ---------- the game's hooks */

/* (game_engine_update, each tick) */
void h3_gametypes_update(void)
{
	long kind = h3gt_kind(), now;

	if (kind == _h3gt_none || !h3gt_host())
		return;
	now = game_time_get();
	if (now < h3gt.last_tick || h3gt.last_tick == 0)
		h3gt_new_game();
	h3gt.last_tick = MAX(now, 1);
	if (kind == _h3gt_infection)
		h3gt_infection_update();
	else
		h3gt_vip_update();
}

/* (game_engine_should_end_game) a team game ends when only one team has players left. Infection is such a game on
purpose - its last human becomes a zombie, and its rounds end it */
boolean h3_gametypes_one_team_plays(void)
{
	return h3gt_kind() == _h3gt_infection && !h3gt.over;
}

/* (game_engine_slayer.c, a player killed by another of the other side, on the host) whether the kill scores its
point: every one in Infection, the other team's VIP's alone in VIP */
boolean h3_gametypes_kill_scores(long killing_player_index, long dead_player_index)
{
	long kind = h3gt_kind();
	struct player_datum *dead = dead_player_index != NONE ? player_try_and_get(dead_player_index) : NULL;
	struct player_datum *killer = killing_player_index != NONE ? player_try_and_get(killing_player_index) : NULL;

	if (kind != _h3gt_vip || !dead || !killer || !VALID_INDEX(dead->team_index, 2) || !VALID_INDEX(killer->team_index, 2))
		return TRUE;
	/* (a team without a VIP: the player whose kill this is becomes it) */
	if ((h3gt.vip[killer->team_index] == NONE || h3gt.vip_died[killer->team_index]) && h3gt.vip_next[killer->team_index] == NONE)
		h3gt.vip_next[killer->team_index] = killing_player_index;
	if (h3gt.vip[dead->team_index] != dead_player_index)
		return FALSE;
	platform_log("h3 gametypes %ld: vip: team %ld's VIP killed by player %ld: a point", (long)game_time_get(), (long)dead->team_index,
		h3gt_absolute(killing_player_index));
	return TRUE;
}

/* (game_engine_player_killed, every death, on the host) Infection: a human who dies comes back a zombie; VIP: a
team's VIP who dies is its VIP no more */
void h3_gametypes_player_died(long dead_player_index)
{
	long kind = h3gt_kind(), absolute = h3gt_absolute(dead_player_index);
	struct player_datum *dead = dead_player_index != NONE ? player_try_and_get(dead_player_index) : NULL;

	if (kind == _h3gt_none || !h3gt_host() || !dead || absolute == NONE)
		return;
	if (kind == _h3gt_infection && h3gt.assigned && dead->team_index == H3GT_HUMANS)
		h3gt.infect[absolute] = TRUE;
	if (kind == _h3gt_vip && VALID_INDEX(dead->team_index, 2) && h3gt.vip[dead->team_index] == dead_player_index)
	{
		h3gt.vip_died[dead->team_index] = TRUE;
		h3gt.vip_next[dead->team_index] = NONE;
		platform_log("h3 gametypes %ld: vip: team %ld's VIP died", (long)game_time_get(), (long)dead->team_index);
	}
}

/* ---------- Juggernaut */

/* (game_engine_oddball.c, the host, a Juggernaut game without a juggernaut) on a Halo 3 level: a living player picked
at random once the game has been without one for 3 s; NONE: not yet, or not a Halo 3 level */
long h3_gametypes_juggernaut_pick(void)
{
	long players[H3GT_PLAYERS], count, now = game_time_get();

	if (!h3_level_direct_loaded())
		return NONE;
	if (h3gt.juggernaut_none_tick == NONE || now < h3gt.juggernaut_none_tick || now - h3gt.juggernaut_none_tick > 60 * TICKS_PER_SECOND)
		h3gt.juggernaut_none_tick = now;
	if (now - h3gt.juggernaut_none_tick < H3GT_JUGGERNAUT_DELAY_TICKS || (count = h3gt_players(players, H3GT_PLAYERS, NONE, TRUE)) < 1)
		return NONE;
	h3gt.juggernaut_none_tick = NONE;
	platform_log("h3 gametypes %ld: juggernaut: a player picked at random of %ld living", now, count);
	return players[random_range(0, (short)count)];
}

/* ---------- Territories */

/* (h3_level.c, a multiplayer level's objects read) the level's territories: none, then each */
void h3_gametypes_territories_clear(char const *map_name)
{
	h3gt.territory_count = 0;
	snprintf(h3gt.territory_map, sizeof(h3gt.territory_map), "%s", map_name ? map_name : "");
}

void h3_gametypes_territory_add(float const position[3], float radius, float below, float above)
{
	long k = h3gt.territory_count;

	if (k >= MAXIMUM_TERRITORIES)
		return;
	h3gt.territory_centers[k].x = position[0];
	h3gt.territory_centers[k].y = position[1];
	h3gt.territory_centers[k].z = position[2];
	h3gt.territory_radii[k] = radius > 0.1f && radius < 100.0f ? radius : 2.5f;
	h3gt.territory_below[k] = below >= 0.1f && below < 100.0f ? below : 0.5f;
	h3gt.territory_above[k] = above >= 0.9f && above < 100.0f ? above : 2.0f;
	h3gt.territory_count++;
}

/* (game_engine_initialize_for_new_map, a Territories game starting) whether the level is a Halo 3 one with
territories: they are given to Territories' game */
boolean h3_gametypes_territories_level(void)
{
	if (!h3_level_direct_loaded() || h3gt.territory_count <= 0)
		return FALSE;
	h2_territories_level_set(h3gt.territory_map, h3gt.territory_count, h3gt.territory_centers, h3gt.territory_radii, h3gt.territory_below,
		h3gt.territory_above);
	return TRUE;
}
