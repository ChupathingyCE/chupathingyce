/*
GAME_ENGINE_HALO2_TYPES.H

(ours) The inside of Halo 2's multiplayer game engine that its game types
share: the row each game type fills in the table (K c_game_engine_interface,
the methods that run so far) and the shared rules the types call
(game_engine_halo2.c). Only the game types' files include it.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/game_rules/game_engine_interface.h,
K/include/game_rules/multiplayer_mode_classes.h,
K/src/game_rules/game_engine_shared_rules.cpp; each function cites its
original where it is defined.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_ENGINE_HALO2_TYPES_H
#define __GAME_ENGINE_HALO2_TYPES_H
#pragma once

#ifdef HALO_HALO2

#include "game/game_engine_halo2.h"
#include "game/player_spawn_influences_halo2.h"

/* ---------- constants */

enum
{
	/* K e_player_bonus (game_engine_interface.h) */
	_game_engine_halo2_bonus_camouflage = 1,
	_game_engine_halo2_bonus_extra_damage = 2,
	_game_engine_halo2_bonus_damage_resistance = 3,

	/* K e_engine_object (engine_object_definition.h) */
	_game_engine_halo2_engine_object_flag = 0,
	_game_engine_halo2_engine_object_bomb = 1,
	_game_engine_halo2_engine_object_held_item = 2, /* the ball */

	/* K weapon objective types (weapon_objective_type.h, game_engine_defaults.h) */
	_game_engine_halo2_weapon_objective_flag_or_bomb = 1,
	_game_engine_halo2_weapon_objective_ball = 2,
};

struct scenario_marker_halo2;
struct game_engine_event_halo2;

/* ---------- structures */

/* K c_game_engine_interface, the methods that run so far: each game type's
row, NULL for c_game_engine's default (K game_engine_defaults.cpp,
game_engine_player_defaults.cpp) */
struct game_engine_halo2_type
{
	long type;
	boolean (*set_up_for_map)(void);
	void (*on_player_joined)(long player_index);
	void (*on_player_kill)(long killer, long victim, boolean kill_uncredited, long kill_award);
	void (*update)(void);
	void (*update_player)(long player_index);
	boolean (*teams_are_hostile)(short team, short other_team);
	long (*get_round_ticks_remaining)(long ticks_remaining, boolean updates_overtime, boolean allows_overtime);
	/* NULL: K c_game_engine::get_player_speed_multiplier (@retail 0x24dd50), 1 */
	real (*get_player_speed_multiplier)(long player_index);
	/* NULL: K c_game_engine::player_has_bonus (@retail 0x24dda0), the variant's */
	boolean (*player_has_bonus)(long player_index, long bonus);
	/* NULL: TRUE (K c_game_engine::can_pick_up_objective) */
	boolean (*can_pick_up_objective)(long player_index, long object_index);
	void (*on_objective_picked_up)(long object_index, long unit_index);
	void (*on_objective_dropped)(long object_index, long unit_index);
	void (*add_spawn_influences)(long player_index, struct spawn_influence_halo2_list *list);
	/* NULL: nothing (K c_game_engine::prepare_round); called by
	game_engine_prepare_round and, for King of the Hill, at the round's start */
	void (*prepare_round)(void);
	/* (ours, for the log) the game type's own state in a line, "" for none;
	the log writes it whenever it changes */
	void (*describe_state)(char *line, long size);
	/* NULL: every base (K c_game_engine::can_use_base) */
	boolean (*can_use_base)(long base_index);
	/* NULL: team 0 (K c_game_engine::get_first_team, NONE) */
	long (*get_first_team)(void);
	/* NULL: nothing (K c_game_engine::on_game_started), after the game's start */
	void (*on_game_started)(void);
	/* NULL: nothing (K c_game_engine::on_round_state_changed @retail
	0x72c70), before the new round state is kept */
	void (*on_round_state_changed)(long round_state);
	/* NULL: nothing (K c_game_engine::on_objective_registered) */
	void (*on_objective_registered)(long object_index);
	/* NULL: nothing (K c_game_engine::on_player_at_objective), a player
	touching an objective item */
	void (*on_player_at_objective)(long player_index, long object_index);
	/* NULL: TRUE (K c_game_engine::meets_objective_conditions), a spawn
	zone's objective conditions */
	boolean (*meets_objective_conditions)(long player_index, unsigned long objective_conditions);
	/* (ours, for the log) the game type's map setup, at the start; NULL for none */
	void (*describe_map)(void (*print)(char const *format, ...));
	/* NULL: 0 (K c_game_engine::get_event_token_text @retail 0x241510): a
	token of the game type's in event text, the characters written, 0 for
	one it doesn't know */
	long (*get_event_token_text)(unsigned short const *token, long token_length,
		struct game_engine_event_halo2 const *event, unsigned short *destination, long remaining);
	/* NULL: nothing (K c_game_engine::on_player_team_changed), after a
	player's team changes */
	void (*on_player_team_changed)(long player_index);
	/* NULL: NONE, the usual announcement (K c_game_engine::get_kill_event
	@retail 0x24dd90); else the general event that replaces it */
	long (*get_kill_event)(long killer, long victim, boolean kill_uncredited);
	/* NULL: nothing (K c_game_engine::on_player_ready), a player's machine ready */
	void (*on_player_ready)(long player_index);
	/* NULL: nothing (K c_game_engine::draw_player_hud): the game type's
	markers on the local user's HUD (K game_engine_render_hud_for_player) */
	void (*draw_player_hud)(long local_user_index);
	/* NULL: nothing (K c_game_engine::draw_objective_markers): the game
	type's marks in the world, the rings (K
	game_engine_render_world_for_player) */
	void (*draw_objective_markers)(long player_index);
};

/* ---------- prototypes/GAME_ENGINE_HALO2.C (the shared rules) */

/* K game_engine_get: the game type in play, NULL for none */
struct game_engine_halo2_type const *game_engine_halo2_get(void);
/* the match state (never NULL once a game type runs) and the variant in play */
struct game_engine_halo2_globals *game_engine_halo2_match_state(void);
struct game_variant_halo2 const *game_engine_halo2_variant(void);
boolean game_engine_halo2_distributed_client(void);
long game_engine_halo2_ticks_per_second(void);
long game_engine_halo2_game_time(void);
/* K game_engine_is_team_variant (game_engine_shared_rules.h) */
boolean game_engine_halo2_is_team_variant(void);
/* K player_iterator_next: the players who haven't left (with_left: every
record, K data_iterator_next) */
long game_engine_halo2_next_player(long index, boolean with_left);
short game_engine_halo2_player_team(struct player_halo2 const *player);
boolean game_engine_halo2_player_flag(struct player_halo2 const *player, long bit);
/* K player_is_out_of_lives (@retail 0x15db30) */
boolean game_engine_halo2_player_is_out_of_lives(long player_index);
/* K player_respawn_is_queued (@retail 0x15d770) */
boolean game_engine_halo2_player_respawn_is_queued(long player_index);
/* K game_engine_add_player_score (@retail 0x15b7c0) */
boolean game_engine_halo2_add_player_score(long delta, long player_index);
/* K c_game_engine::player_has_bonus (game_engine_defaults.cpp @retail
0x24dda0): the variant gives each bonus to everyone or no one */
boolean game_engine_halo2_default_player_has_bonus(long player_index, long bonus);

/* the opening announcement to a newly ready player (the game types'
on_player_ready) */
void game_engine_halo2_send_opening_event(long type, long subtype, long player_index);
/* K game_engine_get_player_score (@retail 0x19fc70) */
long game_engine_halo2_get_player_score(long player_index);
/* K player_announce_points_to_win (@retail 0x19f470) */
void game_engine_halo2_announce_points_to_win(long player_index, long score);
/* K game_results_add_player_counter (@retail 0x15b930) */
void game_engine_halo2_add_player_counter(long player_index, boolean by_team, long counter, long delta);

/* K game_engine_team_has_players (game_engine_team_lookup.cpp @retail 0x161e80) */
boolean game_engine_halo2_team_has_players(long team);
/* K game_engine_next_playing_team (game_engine_team_lookup.cpp @retail
0x161eb0): the next of the seven teams after team with players, NONE */
long game_engine_halo2_next_playing_team(long team);
/* K game_engine_assign_team_designators (@retail 0x157670) */
void game_engine_halo2_assign_team_designators(void);
/* K game_engine_win_round (@retail 0x15b3a0) */
void game_engine_halo2_win_round(long player_or_team, boolean finish_game);
/* K mp_globals_block()->constants (multiplayer_starting_weapons.h
s_map_item_constants), NULL without them */
unsigned char const *game_engine_halo2_map_item_constants(void);

/* K game_engine_find_objective_entry (game_engine_team_lookup.cpp): the
first entry in the slot, NULL for none or without a game type */
struct game_engine_halo2_objective *game_engine_halo2_find_objective_entry(short objective_slot);
/* K game_engine_register_objective (@retail 0x15e050) */
void game_engine_halo2_register_objective(long object_index, short objective_slot);
/* K game_engine_return_objective (@retail 0x15e360): the objective item
dropped by its carrier and moved to the point */
void game_engine_halo2_return_objective(real_point3d const *point, long object_index);
/* K item_is_below_kill_plane (item_abandonment_tests.cpp @retail 0x162b90) */
boolean game_engine_halo2_item_is_below_kill_plane(long item_index);
/* K game_engine_unregister_objective (@retail 0x15e130) and
game_engine_delete_all_objectives (@retail 0x15e4d0) */
void game_engine_halo2_unregister_objective(long object_index);
void game_engine_halo2_delete_all_objectives(void);
/* K player_weaken_camouflage (@retail 0x15fe70) */
void game_engine_halo2_player_weaken_camouflage(long player_index);

/* K player_find_unit_item_of_type (player_queries.cpp) */
long game_engine_halo2_player_find_unit_item_of_type(long player_index, long objective_type);
/* K weapon_get_special_kind: the weapon definition's objective type, 0
for none or not a weapon */
short game_engine_halo2_weapon_objective_type(long object_index);
/* K engine_object_definition (engine_object_definition.h) */
long game_engine_halo2_engine_object_definition(long engine_object);
/* K marker_find_matching (marker_search.cpp @retail 0x19ec40), without a point */
long game_engine_halo2_marker_find_matching(short marker_type, short team_designator, short marker_number,
	long maximum_count, long *results);
/* K g_scenario->marker_entries[marker_index], NULL out of range */
struct scenario_marker_halo2 const *game_engine_halo2_marker_get(long marker_index);

/* K c_kill_scoring_engine::draw_player_hud's loop (game_engine_teammate_markers.cpp
@retail 0x24dc60), which King and Juggernaut write out the same: the
markers of the other players the game type doesn't call enemies, for a
viewer with a unit */
void game_engine_halo2_draw_teammate_markers(long player_index);
/* a hill's or bomb site's ring (game_engine_rings_halo2.c; K hill_ring_draw's arguments) */
struct game_engine_ring_halo2
{
	long material_tag;
	real_point3d position; /* where it sorts */
	long count;
	real_point2d vertices[32];
	real_point3d center;
	real radius;
	real perimeter;
	real_rgb_color color;
	real height;
};
/* K multiplayer globals' constants, the ring material (NONE for none) */
long game_engine_halo2_ring_material(void);
/* K render_queue_add_surface's transparent item for the ring: FALSE if not queued */
boolean game_engine_halo2_queue_ring(struct game_engine_ring_halo2 const *ring);
void game_engine_halo2_rings_begin_frame(void);
/* (ours, tests) the rings queued, the strips drawn and the passes that couldn't be */
void game_engine_halo2_ring_statistics(long *queued, long *strips, long *passes_missing);
/* the local user's player (K players_by_user), NONE for none */
long game_engine_halo2_local_user_player(long local_user_index);

/* ---------- the game types' rows (each in its own file) */

/* K c_juggernaut_engine (juggernaut.cpp): game_engine_juggernaut_halo2.c */
extern struct game_engine_halo2_type const game_engine_halo2_juggernaut;
/* K juggernaut_is (juggernaut.cpp @retail 0x192950): the player in this
slot is a juggernaut */
boolean game_engine_halo2_juggernaut_is(short player_slot);
/* K c_ball_possession_engine (game_engine_defaults.cpp, team_ball_scoring.cpp):
game_engine_oddball_halo2.c */
extern struct game_engine_halo2_type const game_engine_halo2_ctf;
extern struct game_engine_halo2_type const game_engine_halo2_assault;
extern struct game_engine_halo2_type const game_engine_halo2_oddball;
/* K c_hill_game_engine (hill_game_engine.cpp, hill_and_territories.cpp):
game_engine_king_halo2.c */
extern struct game_engine_halo2_type const game_engine_halo2_king;
/* K c_territories_game_engine (hill_and_territories.cpp):
game_engine_territories_halo2.c */
extern struct game_engine_halo2_type const game_engine_halo2_territories;

#endif

#endif
