/*
GAME_ENGINE_HALO2.H

Halo 2's multiplayer game engine (game_engine_halo2.c): the match state in
the game state, the table of game types with their rules, the teams and
their bases, rounds and the round clock, the score table (the statborg),
deaths, respawns and the game's end.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/game_rules/game_engine_shared_rules.h,
K/include/game_rules/multiplayer_mode_classes.h,
K/src/game_rules/game_engine_shared_rules.cpp,
K/src/game_rules/multiplayer_match_transitions.cpp,
K/src/game_rules/multiplayer_score_tracking.cpp,
K/src/game_rules/game_engine_standings.cpp,
K/src/game_rules/game_engine_defaults.cpp,
K/src/game_rules/slayer_player_targets.cpp; each function cites its
original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_ENGINE_HALO2_H
#define __GAME_ENGINE_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "game/game_variants_halo2.h"
#include "game/players_halo2.h"

/* ---------- constants */

enum
{
	/* K s_game_engine_globals (CHECK_SIZE 0xc9c) */
	GAME_ENGINE_HALO2_GLOBALS_SIZE = 0xC9C,
	GAME_ENGINE_HALO2_STATBORG_SIZE = 0x254,
	GAME_ENGINE_HALO2_STANDINGS_SIZE = 0x6C,
	GAME_ENGINE_HALO2_TEAM_LIMIT = 8,             /* K k_variant_team_limit */
	GAME_ENGINE_HALO2_TEAM_DESIGNATOR_COUNT = 9,  /* K k_team_designator_count */
	GAME_ENGINE_HALO2_NETGAME_ENTRY_COUNT = 100,
	GAME_ENGINE_HALO2_TELEPORTER_LIMIT = 16,
	GAME_ENGINE_HALO2_OBJECTIVE_LIMIT = 8,
	GAME_ENGINE_HALO2_LOCAL_LIMIT = 4,
	GAME_ENGINE_HALO2_PLAYER_SCORE_COLUMNS = 14,  /* K k_player_score_columns */
	GAME_ENGINE_HALO2_TEAM_SCORE_COLUMNS = 9,     /* K k_replicated_score_columns */
	GAME_ENGINE_HALO2_STATISTIC_LIMIT = 30000,    /* K k_statistic_limit */
	GAME_ENGINE_HALO2_LAST_ROUND_INDEX = 31,      /* K k_last_round_index */

	/* K e_match_round_state */
	_game_engine_halo2_round_none = 0,
	_game_engine_halo2_round_active = 1,
	_game_engine_halo2_round_ended = 2,
	_game_engine_halo2_round_waiting = 3,

	/* K the statborg's columns (k_round_score_field and on) */
	_game_engine_halo2_round_score_field = 0,
	_game_engine_halo2_total_score_field = 1,
	_game_engine_halo2_kills_field = 2,
	_game_engine_halo2_deaths_field = 3,
	_game_engine_halo2_suicides_field = 4,
	_game_engine_halo2_betrayals_field = 5,
	_game_engine_halo2_assists_field = 6,
	_game_engine_halo2_rounds_won_field = 7,
	_game_engine_halo2_betrayal_assists_field = 8,

	/* K game_engine_standings.h */
	_game_engine_halo2_rank_current_round = 0,
	_game_engine_halo2_rank_whole_game = 1,
};

/* ---------- structures */

/* K s_statborg_player */
struct statborg_halo2_player
{
	short round_score;
	short total_score;
	short kills;
	short deaths;
	short suicides;
	short betrayals;
	short assists;
	short rounds_won;
	short betrayal_assists;
	short kills_this_life;
	short rapid_kill_chain;
	unsigned char unknown16[2];
	long last_kill_time;
};

/* K s_statborg_team: the nine columns players and teams share */
struct statborg_halo2_team
{
	short round_score;
	short total_score;
	short kills;
	short deaths;
	short suicides;
	short betrayals;
	short assists;
	short rounds_won;
	short betrayal_assists;
};

/* K s_statborg: the match's score table */
struct statborg_halo2
{
	unsigned char valid;
	unsigned char unknown01[3];
	struct statborg_halo2_player players[PLAYERS_HALO2_LIMIT];
	struct statborg_halo2_team teams[GAME_ENGINE_HALO2_TEAM_LIMIT];
};

/* K s_standings (globals.h): the sorted players and teams with their ranks */
struct game_engine_halo2_standings
{
	long players[PLAYERS_HALO2_LIMIT];
	short teams[GAME_ENGINE_HALO2_TEAM_LIMIT];
	signed char player_ranks[PLAYERS_HALO2_LIMIT];
	signed char team_ranks[GAME_ENGINE_HALO2_TEAM_LIMIT];
	short player_count;
	short team_count;
};

/* K s_game_engine_player_state: the death marker and the marker's timers */
struct game_engine_halo2_player_state
{
	unsigned char has_death_marker;
	unsigned char unknown01[3];
	real_point3d death_position;
	short death_marker_duration_ticks;
	short death_marker_remaining_ticks;
	unsigned char marker_activity;
	unsigned char activity_ticks_remaining;
	signed char queued_activity;
	unsigned char unknown17;
};

/* K s_netgame_entry_state */
struct game_engine_halo2_netgame_entry
{
	long index;
	short respawn_time;
	short abandoned_time;
};

/* K s_game_engine_objective */
struct game_engine_halo2_objective
{
	long object_index;
	short slot;
	unsigned char unknown06[2];
	long carrier_unit_index;
	long carrier_player_index;
};

/* K s_game_engine_globals: the match state, in the game state */
struct game_engine_halo2_globals
{
	unsigned long flags;                      /* K k_scores_changed, the starting player counts */
	unsigned short present_bases;
	unsigned short chosen_teams;
	unsigned short assigned_bases;
	unsigned short selectable_teams;
	unsigned short playing_teams;
	unsigned short participating_teams;
	short team_designators[GAME_ENGINE_HALO2_TEAM_DESIGNATOR_COUNT];
	unsigned char unknown22[2];
	long globals_entity_index;
	long statborg_entity_index;
	long player_entity_indices[PLAYERS_HALO2_LIMIT];
	short round_state;
	short current_round_index;
	long round_start_time;
	struct game_engine_halo2_standings previous_standings;
	short round_time;
	unsigned char unknowne2[2];
	real local_fades[GAME_ENGINE_HALO2_LOCAL_LIMIT];
	unsigned char geometry_wait_flags;
	unsigned char geometry_wait_draws[GAME_ENGINE_HALO2_LOCAL_LIMIT];
	unsigned char unknownf9;
	short inactive_ticks;
	unsigned char game_type_state[0x304 - 0xFC];   /* the game type's (K s_game_type_state_prefix and its tail) */
	struct statborg_halo2 statborg;
	struct game_engine_halo2_player_state players[PLAYERS_HALO2_LIMIT];
	long last_connection_update_tick;
	unsigned char connection_statistics[PLAYERS_HALO2_LIMIT][0x10];
	struct game_engine_halo2_netgame_entry netgame_entries[GAME_ENGINE_HALO2_NETGAME_ENTRY_COUNT];
	unsigned char teleporters[GAME_ENGINE_HALO2_TELEPORTER_LIMIT][0x10];
	long teleporter_count;
	long round_transition_ticks;
	long requested_round_state;
	unsigned char has_finished;
	unsigned char unknownc09[3];
	long cleanup_population;
	unsigned short match_size_flags;
	unsigned char unknownc12[2];
	long engine_index;
	long objective_count;
	struct game_engine_halo2_objective objectives[GAME_ENGINE_HALO2_OBJECTIVE_LIMIT];
};

/* K s_player_score_display (hud_status.h, 0xFC): the local player's score
bars, built by game_engine_build_score_display */
enum
{
	GAME_ENGINE_HALO2_HUD_VARIANT_NAME_CAPACITY = 32, /* K k_hud_variant_name_capacity */
	GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY = 8,    /* K k_hud_score_text_capacity */
	GAME_ENGINE_HALO2_HUD_ZONE_CAPACITY = 8,          /* K k_hud_zone_capacity */
	/* K e_score_display_type */
	_game_engine_halo2_score_display_none = 0,
	_game_engine_halo2_score_display_normal,
	_game_engine_halo2_score_display_flag,
	_game_engine_halo2_score_display_bomb
};

struct game_engine_halo2_score_display
{
	long score_display_type;
	boolean teams;
	unsigned char unknown05[3];
	long limit;
	unsigned short name[GAME_ENGINE_HALO2_HUD_VARIANT_NAME_CAPACITY];
	boolean timer;
	unsigned char unknown4d;
	unsigned short timer_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	unsigned char unknown5e[2];
	real_rgb_color color;
	boolean leading;
	unsigned char unknown6d[3];
	long player_index;
	long score;
	unsigned short score_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	boolean rival;
	unsigned char unknown89[3];
	long rival_index;
	real_rgb_color rival_color;
	long rival_score;
	unsigned short rival_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	boolean charge;
	unsigned char unknownb1[3];
	real charge_fraction;
	long zone_count;
	unsigned long zone_colors[GAME_ENGINE_HALO2_HUD_ZONE_CAPACITY];
	real zone_progress[GAME_ENGINE_HALO2_HUD_ZONE_CAPACITY];
};

/* ---------- prototypes/GAME_ENGINE_HALO2.C */

/* the row (K game_subsystem_callbacks.cpp:121): K game_engine_state_allocate
(@retail 0x157450), game_engine_set_up_for_map (@retail 0x1574c0),
game_engine_close_for_map (@retail 0x157bb0) */
void game_engine_halo2_state_allocate(void);
void game_engine_halo2_set_up_for_map(void);
void game_engine_halo2_close_for_map(void);

/* the match state, or NULL before the game state has it */
struct game_engine_halo2_globals *game_engine_halo2_globals(void);
/* K game_engine_is_active (@retail 0x15dea0): a game type is selected */
boolean game_engine_halo2_is_active(void);
/* K game_engine_is_round_active (@retail 0x15b2f0) */
boolean game_engine_halo2_is_round_active(void);
/* K game_engine_carrier_can_use_vehicles (game_engine_shared_rules.cpp
@retail 0x159d80): the rules waive a carried objective's seat limits.
Only capture the flag, assault and oddball bar the carrier, by their
rules; those engines and their rules aren't here, so it is TRUE */
boolean game_engine_halo2_carrier_can_use_vehicles(void);
/* K game_engine_is_team_game (@retail 0x15eaf0) */
boolean game_engine_halo2_is_team_game(void);
/* K game_engine_is_opposing_team (game_allegiances.cpp): the game type's
hostility; FALSE without one */
boolean game_engine_halo2_is_opposing_team(short team, short other_team);
/* K game_engine_get_statborg (@retail 0x162030): NULL without a game type */
struct statborg_halo2 *game_engine_halo2_get_statborg(void);
/* K game_engine_get_individual_score (@retail 0x1587b0) */
long game_engine_halo2_get_individual_score(long player_index);
/* K statborg_get_team_score (@retail 0x1587f0): NONE for a team not in the
match, or without teams */
long game_engine_halo2_get_team_score(long team);
/* K game_engine_team_has_participated (@retail 0x161e60) */
boolean game_engine_halo2_team_has_participated(long team);
/* K game_engine_get_player_rank (@retail 0x23f260) and
game_engine_get_team_rank (@retail 0x23f360): twice the number ahead, plus
one for a tie */
long game_engine_halo2_get_player_rank(long player_index, long excluded_team, long mode);
long game_engine_halo2_get_team_rank(long team, long mode);
/* K game_engine_build_standings (@retail 0x23f3e0) */
void game_engine_halo2_build_standings(struct game_engine_halo2_standings *standings, long mode, boolean break_ties_by_team_index);
/* K game_engine_find_team_designator (@retail 0x158990): the team's base, or NONE */
short game_engine_halo2_find_team_designator(long team);

/* K game_engine_start_game (@retail 0x158530), from the map's start */
void game_engine_halo2_start_game(void);
/* K game_engine_on_player_joined (@retail 0x157be0), from player_create */
void game_engine_halo2_on_player_joined(long player_index);
/* K c_game_engine_interface::on_player_ready, from players_update_connections
(@retail 0x14d2a0) when a player's machine becomes ready */
void game_engine_halo2_on_player_ready(long player_index);
/* K game_engine_kill_player_changing_team (@retail 0x158090), before the
settings change, and game_engine_on_player_team_changed (@retail
0x1582d0), after: the team change's announcement and the game type's say */
void game_engine_halo2_kill_player_changing_team(long player_index, short new_team);
void game_engine_halo2_on_player_team_changed(long player_index);
/* K game_engine_distributed_client: a distributed client's rules wait for the host's */
boolean game_engine_halo2_distributed_client(void);
/* K game_engine_tick_gameplay (@retail 0x15c150): before the objects' tick */
void game_engine_halo2_tick_gameplay(void);
/* K game_engine_update_round_transitions (@retail 0x15ca10): after the physics */
void game_engine_halo2_update_round_transitions(void);
/* K game_engine_update_player_respawn (@retail 0x15dd40): TRUE if the player
may spawn now (no game type: always) */
boolean game_engine_halo2_update_player_respawn(long player_index);
/* K game_engine_update_respawn_holds (@retail 0x15ed60) */
void game_engine_halo2_update_respawn_holds(void);
/* K game_engine_score_unit_death (multiplayer_score_tracking.cpp @retail
0x1e9fa0): a unit's body emptied by the damage owner's player and team
(either may be NONE), with the report's damage kind */
void game_engine_halo2_score_unit_death(long object_index, long reported_player, short reported_team,
	unsigned char reported_damage_kind);

/* K game_engine_damage_scale_between_players (@retail 0x15dec0): the
damage's multiplier from one player to another (either NONE); 1 without a
game type */
real game_engine_halo2_damage_scale_between_players(long attacker_index, long victim_index);

/* K game_engine_player_has_bonus (@retail 0x15ff50): the game type's
bonus (camouflage 1, extra damage 2, damage resistance 3); FALSE without
a game type */
boolean game_engine_halo2_player_has_bonus(long player_index, long bonus);
/* K game_engine_player_has_shields (@retail 0x15eb20): TRUE without a game
type or a player */
boolean game_engine_halo2_player_has_shields(long player_index);
/* K game_engine_get_maximum_shield (@retail 0x1588b0), the player's limit
as a multiple of the usual shield */
real game_engine_halo2_get_maximum_shield(long player_index);

/* the objective items (K game_engine_shared_rules.cpp): an item's holder,
its pickup and drop (items_halo2.c), the game type's say on a pickup
(units_halo2.c) and its spawn influences (player_spawn_influences_halo2.c) */
void game_engine_halo2_update_objective_holder(long object_index);
void game_engine_halo2_on_objective_picked_up(long object_index, long unit_index);
void game_engine_halo2_on_objective_dropped(long object_index, long unit_index);
boolean game_engine_halo2_can_pick_up_objective(long player_index, long object_index);
/* K game_engine_on_player_at_weapon (@retail 0x15e8e0): a player touching
a weapon (K player_touch_item's end) */
void game_engine_halo2_on_player_at_weapon(long object_index, long player_index);
/* K meets_objective_conditions: a spawn zone's objective conditions */
boolean game_engine_halo2_meets_objective_conditions(long player_index, unsigned long objective_conditions);
struct spawn_influence_halo2_list;
void game_engine_halo2_add_spawn_influences(long player_index, struct spawn_influence_halo2_list *list);

/* (ours, a lab aid for the headless input) King of the Hill's hill
center, FALSE without a valid hill (game_engine_king_halo2.c) */
boolean game_engine_halo2_king_hill_center(real_point3d *center);
/* (ours, a lab aid for the headless input) the first goal where the
team's carrier scores in Capture the Flag (its own) or Assault (another
team's), FALSE without one (game_engine_ctf_halo2.c) */
boolean game_engine_halo2_ctf_goal_position(long team, real_point3d *position);
/* (ours, a lab aid for the headless input) the nearest territory in play
to the point that the player's team doesn't hold, FALSE without one
(game_engine_territories_halo2.c) */
boolean game_engine_halo2_territory_to_take(long player_index, real_point3d const *from, real_point3d *center);

/* K game_finish_countdown_start (game_loop.cpp @retail 0x1389c0),
game_finish_countdown_done (@retail 0x138a10) and
game_finish_countdown_update (@retail 0x138eb0) */
void game_engine_halo2_finish_countdown_start(void);
boolean game_engine_halo2_finish_countdown_done(void);
void game_engine_halo2_finish_countdown_update(void);

/* (ours, for the headless log) the scores, rounds and the game's end */
void game_engine_halo2_describe(char const *when, void (*print)(char const *format, ...));
/* (ours, for the headless log) a line when a kill, a death or a score
changes, with the tick and every player's score and kills (the machines'
logs compare them) */
void game_engine_halo2_log_score_changes(long tick, void (*print)(char const *format, ...));
/* K game_engine_build_score_display (@retail 0x15f3a0): the player's score
bars, TRUE if the HUD can draw them */
boolean game_engine_halo2_build_score_display(long player_index, struct game_engine_halo2_score_display *display);
boolean game_engine_halo2_scores_changed(void);
/* K game_engine_is_assault_bomb (@retail 0x162b10) and
assault_bomb_get_arming_progress (@retail 0x162b70), in
game_engine_ctf_halo2.c */
boolean game_engine_halo2_is_assault_bomb(long object_index);
real game_engine_halo2_assault_bomb_arming_progress(long object_index);
/* the score display's Territories bars and charge (game_engine_territories_halo2.c) */
void game_engine_halo2_territories_score_zones(struct game_engine_halo2_score_display *display);
boolean game_engine_halo2_territories_player_charge(long player_index, real *fraction);
/* K game_engine_score_to_text (@retail 0x159130) and
game_engine_format_time (game_engine_round_clock.cpp @retail 0x161be0);
capacity counts wide characters */
void game_engine_halo2_score_to_text(long score, unsigned short *text, long capacity);
void game_engine_halo2_format_time(long seconds, unsigned short *text, long capacity);
/* (ours, for the log) the player's score bars */
void game_engine_halo2_describe_score_display(long player_index, void (*print)(char const *format, ...));
/* (ours, for the log) a player's spawn at the start */
void game_engine_halo2_note_spawn(long player_index, short location_index);

/* K game_engine_render_hud_for_player (@retail 0x15ea50): the game type's
markers on the local user's HUD */
void game_engine_halo2_render_hud_for_player(long local_user_index);
/* K game_engine_render_world_for_player (@retail 0x1595d0): the game
type's marks in the world for the view's local player (the rings) */
void game_engine_halo2_render_world_for_player(void);
/* K player_marker_set_activity (player_marker_activity.cpp @retail
0x1628f0): an activity on the player's marker for half a second, or queued */
void game_engine_halo2_player_marker_set_activity(long player_index, long activity);
/* K g_multiplayer_match_state->players[slot]: the player's marker state
(the HUD's player markers), NULL without a game type */
struct game_engine_halo2_player_state const *game_engine_halo2_player_marker_state(long player_index);
/* K game_engine_player_take_hit (@retail 0x15cbf0) */
void game_engine_halo2_player_take_hit(long attacker_index, long victim_index, boolean nonhostile);

#endif

#endif
