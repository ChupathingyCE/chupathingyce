/*
GAME_ENGINE_ITEMS_HALO2.H

Halo 2's multiplayer map items and the player's start
(game_engine_items_halo2.c). From Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later):
K/src/game_rules/game_engine_shared_rules.cpp, K/src/players.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_ENGINE_ITEMS_HALO2_H
#define __GAME_ENGINE_ITEMS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"

/* ---------- constants */

/* K saved_game_variant_types.h e_match_engine */
enum
{
	GAME_ENGINE_HALO2_TYPE_INACTIVE = 0,
	GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG = 1,
	GAME_ENGINE_HALO2_TYPE_SLAYER = 2,
	GAME_ENGINE_HALO2_TYPE_ODDBALL = 3,
	GAME_ENGINE_HALO2_TYPE_KING_OF_THE_HILL = 4,
	GAME_ENGINE_HALO2_TYPE_JUGGERNAUT = 7,
	GAME_ENGINE_HALO2_TYPE_TERRITORIES = 8,
	GAME_ENGINE_HALO2_TYPE_ASSAULT = 9,
};

/* ---------- prototypes/GAME_ENGINE_ITEMS_HALO2.C */

/* K game_engine_restart_map_items: the game type's placements try to spawn
at their next check */
void game_engine_items_halo2_start(short game_type);
void game_engine_items_halo2_stop(void);
/* K game_engine_update_map_items: once a tick */
void game_engine_items_halo2_update(void);
/* the game type's items have started (the players may spawn) */
boolean game_engine_items_halo2_started(void);
/* K player_get_representation (@retail 0x14f040): the unit tag and model
variant of a player's model */
void game_engine_items_halo2_player_representation(long model, long *unit_tag_index, long *model_variant);
/* K player_choose_spawn_location (@retail 0x14ef00), deterministic: the
start, or NONE; the player's spawn count advances */
short game_engine_items_halo2_choose_spawn_location(long player_index);
/* (ours, for the log) player 0's last spawn */
void game_engine_items_halo2_player_spawned(long player_index, short location_index, long unit_index);
/* what the map items hold, for the headless log */
/* K game_engine_give_starting_equipment (@retail 0x15e970) */
void game_engine_items_halo2_give_starting_equipment(long unit_index);
void game_engine_items_halo2_statistics(long *placements, long *matching, long *with_objects,
	long by_type[OBJECT_HALO2_TYPE_COUNT], short *player_location_index, long *player_unit_index);

#endif

#endif
