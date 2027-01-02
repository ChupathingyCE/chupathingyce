/*
GAME_ENGINE_EVENTS_HALO2.H

Halo 2's multiplayer events (kind 1 beside Halo 1's game engine): the game
rules announce an event (a kill, a flag taken, a lead change, the time
left) to one player or to everyone. Each local player's part in it (the
cause, the one affected, a teammate of either, anyone else) picks a
response in the multiplayer globals' runtime block: a HUD message, a timed
event line and an announcer sound, each optional.

Start with game_engine_event_halo2_initialize, set the players and teams,
then game_engine_event_halo2_send. On a synchronous game (ours: every
machine runs the same ticks) each machine sends its own, so nothing goes
over the network; a distributed client waits for the host's.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/game_rules/game_engine_events.h,
K/src/game_rules/game_engine_event_responses.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_ENGINE_EVENTS_HALO2_H
#define __GAME_ENGINE_EVENTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

enum
{
	/* K e_game_event_group: each selects a block of responses in the
	multiplayer globals (5 and 7 are gaps) */
	_game_event_halo2_group_general = 0,
	_game_event_halo2_group_kill_bonus = 1,
	_game_event_halo2_group_slayer = 2,
	_game_event_halo2_group_ctf = 3,
	_game_event_halo2_group_oddball = 4,
	_game_event_halo2_group_king_of_the_hill = 6,
	_game_event_halo2_group_juggernaut = 8,
	_game_event_halo2_group_territories = 9,
	_game_event_halo2_group_assault = 10,
	GAME_EVENT_HALO2_GROUP_COUNT,

	/* K e_match_event, the general group's subtypes */
	_match_event_halo2_kill = 0,
	_match_event_halo2_suicide = 1,
	_match_event_halo2_betrayal = 2,
	/* K e_score_warning_event (player_queries.cpp) */
	_match_event_halo2_points_to_win_first = 7,
	_match_event_halo2_sixty_points_left = 7,
	_match_event_halo2_team_sixty_points_left = 8,
	_match_event_halo2_thirty_points_left = 9,
	_match_event_halo2_team_thirty_points_left = 10,
	_match_event_halo2_ten_points_left = 0x2F,
	_match_event_halo2_team_ten_points_left = 0x30,
	_match_event_halo2_left = 11,
	_match_event_halo2_joined = 12,
	_match_event_halo2_no_attacker = 13,
	_match_event_halo2_thirty_minutes = 14,
	_match_event_halo2_fifteen_minutes = 15,
	_match_event_halo2_five_minutes = 16,
	_match_event_halo2_one_minute = 17,
	_match_event_halo2_time_up = 18,
	_match_event_halo2_game_over = 19,
	_match_event_halo2_respawn_countdown = 20,
	_match_event_halo2_respawning = 21,
	_match_event_halo2_teleported = 22,
	_match_event_halo2_changed_team = 23,
	_match_event_halo2_rejoined = 24,
	_match_event_halo2_player_took_lead = 25,
	_match_event_halo2_team_took_lead = 26,
	_match_event_halo2_player_lost_lead = 27,
	_match_event_halo2_team_lost_lead = 28,
	_match_event_halo2_player_tied_lead = 29,
	_match_event_halo2_team_tied_lead = 30,
	_match_event_halo2_round_end = 31,
	_match_event_halo2_thirty_seconds = 32,
	_match_event_halo2_ten_seconds = 33,
	_match_event_halo2_fatal_fall = 34,
	_match_event_halo2_collision = 35,
	_match_event_halo2_melee = 36,
	_match_event_halo2_round_clock_adjusted = 37,
	_match_event_halo2_player_booted = 38,
	_match_event_halo2_flag_carrier_killed = 39,
	_match_event_halo2_bomb_carrier_killed = 40,
	_match_event_halo2_stuck = 41,
	_match_event_halo2_sniper_kill = 42,
	_match_event_halo2_stealth = 43,
	_match_event_halo2_boarding = 44,
	_match_event_halo2_allows_no_team = 45,
	_match_event_halo2_teleporter_blocked = 46,

	/* K slayer_player_targets.cpp */
	_slayer_event_halo2_opening = 0,

	/* K ctf_assault.h: CTF's and Assault's */
	_objective_event_halo2_player_ready = 0,
	_objective_event_halo2_picked_up = 1,
	_objective_event_halo2_dropped = 2,
	_objective_event_halo2_returned_by_player = 3,
	_objective_event_halo2_returned_automatically = 4,
	_objective_event_halo2_scored = 5,
	_objective_event_halo2_defending_team = 6,
	_objective_event_halo2_return_refused = 7,
	_ctf_event_halo2_player_near_unattended = 12,
	_ctf_event_halo2_score_refused = 13,
	_assault_event_halo2_bomb_planted = 13,
	_assault_event_halo2_arming_started = 14,
	_assault_event_halo2_bomb_armed = 15,
	_assault_event_halo2_player_near_unattended = 16,

	/* K game_engine_defaults.cpp and team_ball_scoring.cpp */
	_oddball_event_halo2_player_ready = 0,
	_oddball_event_halo2_spawned = 1,
	_oddball_event_halo2_picked_up = 2,
	_oddball_event_halo2_dropped = 3,
	_oddball_event_halo2_returned = 4,
	_oddball_event_halo2_five_possession_intervals = 5,

	/* K hill_game_engine.cpp */
	_hill_event_halo2_opening = 0,
	_hill_event_halo2_controlled = 1,
	_hill_event_halo2_contested = 2,
	_hill_event_halo2_moved = 4,
	_hill_event_halo2_team_controlled = 5,
	_hill_event_halo2_team_contested = 6,

	/* K juggernaut.cpp */
	_juggernaut_event_halo2_started = 0,
	_juggernaut_event_halo2_new_juggernaut = 1,
	_juggernaut_event_halo2_killed = 2,

	/* K hill_and_territories.cpp */
	_territories_event_halo2_start = 0,
	_territories_event_halo2_captured = 1,
	_territories_event_halo2_lost = 2,
	_territories_event_halo2_team_captured = 4,
	_territories_event_halo2_team_lost = 5,

	/* K k_engine_text_capacity (game_engine_shared_rules.h) */
	GAME_ENGINE_HALO2_TEXT_CAPACITY = 256,
};

/* ---------- structures */

/* K s_event (0x24): the cause is the player or team that acted, the
effect the one the event affects; NONE for either side missing. A team
can act without a player */
struct game_engine_event_halo2
{
	long type; /* _game_event_halo2_group_ */
	long subtype;
	long recipient_player_index; /* NONE: everyone */
	long cause_player_index;
	long cause_team;
	long effect_player_index;
	long effect_team;
	long display_count; /* added to the HUD message's count */
	short territory_index; /* Territories' 0 to 7, else NONE */
	short pad;
};

/* (ours, for the tests and the log) what the events did on this machine */
struct game_engine_events_halo2_statistics
{
	long sent;
	long presented; /* responses to local players */
	long messages, timed_texts, sounds_requested;
};

/* ---------- prototypes/GAME_ENGINE_EVENTS_HALO2.C */

/* K game_engine_event_initialize (@retail 0x19ebb0): a broadcast with no
players or teams, no territory and a count of zero */
struct game_engine_event_halo2 *game_engine_event_halo2_initialize(struct game_engine_event_halo2 *event, long type,
	long subtype);
/* K game_engine_event_set_cause_player (@retail 0x19ebe0) and
game_engine_event_set_effect_player (@retail 0x19ec10): the player and
their team now */
void game_engine_event_halo2_set_cause_player(struct game_engine_event_halo2 *event, long player_index);
void game_engine_event_halo2_set_effect_player(struct game_engine_event_halo2 *event, long player_index);
/* K game_engine_event_send (@retail 0x19eb90): announced here (and sent
from a distributed host); a distributed client does nothing */
void game_engine_event_halo2_send(struct game_engine_event_halo2 *event);
/* K game_engine_event_dispatch (@retail 0x19eb30): presented to its
recipient, or to every player; only local players see it */
/* for the game types' tokens: K wcsncmp on a token, and
unicode_string_format_get_length(destination, remaining, L"%s", text)
(-1 if it didn't fit) */
boolean game_engine_event_halo2_token_is(char const *name, unsigned short const *token, long token_length);
long game_engine_event_halo2_put_text(unsigned short *destination, long remaining, unsigned short const *text);
void game_engine_event_halo2_dispatch(struct game_engine_event_halo2 const *event);
/* K game_engine_event_format_text (@retail 0x19e0f0): string with each
token (#cause_player and so on) replaced, into size code units; event
may be NULL (status text) */
void game_engine_event_halo2_format_text(unsigned short const *string, long size, unsigned short *buffer,
	struct game_engine_event_halo2 const *event);

/* (ours) the counts, reset at the map's start */
struct game_engine_events_halo2_statistics const *game_engine_events_halo2_statistics(void);
void game_engine_events_halo2_reset(void);
/* (ours) a string for the log: ASCII, anything else as \uXXXX */
void game_engine_events_halo2_text_for_log(unsigned short const *text, char *line, long size);

#endif

#endif
