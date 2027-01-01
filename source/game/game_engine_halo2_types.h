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

/* ---------- constants */

enum
{
	/* K e_player_bonus (game_engine_interface.h) */
	_game_engine_halo2_bonus_camouflage = 1,
	_game_engine_halo2_bonus_extra_damage = 2,
	_game_engine_halo2_bonus_damage_resistance = 3,
};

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
	/* (ours, for the log) the game type's own state in a line, "" for none;
	the log writes it whenever it changes */
	void (*describe_state)(char *line, long size);
};

/* ---------- prototypes/GAME_ENGINE_HALO2.C (the shared rules) */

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

/* ---------- the game types' rows (each in its own file) */

/* K c_juggernaut_engine (juggernaut.cpp): game_engine_juggernaut_halo2.c */
extern struct game_engine_halo2_type const game_engine_halo2_juggernaut;
/* K juggernaut_is (juggernaut.cpp @retail 0x192950): the player in this
slot is a juggernaut */
boolean game_engine_halo2_juggernaut_is(short player_slot);

#endif

#endif
