/*
GAME_ALLEGIANCES_HALO2.H

Halo 2's alliances between campaign teams (kind 3): who is an enemy of
whom, the alliances scripts make (ai_create_alliance) and break, and the
row's map callback (main_halo2.c, "game_allegiance_globals_allocate").

Kirk's notice (K/include/game_rules/game_allegiances.h):
	Defines campaign alliances and the tests for allies and enemies in
	campaign and multiplayer games. Campaign allies can turn hostile after
	repeated incidents and make peace as incidents expire. In multiplayer
	the active game engine decides which teams oppose each other.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/game_rules/game_allegiances.h, K/src/game_rules/game_allegiances.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_ALLEGIANCES_HALO2_H
#define __GAME_ALLEGIANCES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "cseries.h"

/* ---------- constants */

enum
{
	GAME_ALLEGIANCES_HALO2_TEAM_COUNT = 16,
	GAME_ALLEGIANCES_HALO2_MAXIMUM = 8,
	GAME_ALLEGIANCES_HALO2_WORD_COUNT = 16 * 16 / 32,
	GAME_ALLEGIANCES_HALO2_GLOBALS_SIZE = 0xE4,
};

/* ---------- structures */

/* K s_team_alliance */
struct game_alliance_halo2
{
	short team_a;
	short team_b;
	short incident_threshold; /* NONE: never breaks */
	short incident_decay_ticks; /* NONE: never decays */
	unsigned char team_b_provokes;
	unsigned char team_a_provokes;
	unsigned char broken;
	unsigned char changed;
	short incidents;
	short decay_timer;
	long last_incident_time;
};

/* K s_game_allegiance_globals: the alliances, and a bit per pair of teams
(the first team times 16 plus the second) */
struct game_allegiance_globals_halo2
{
	short allegiance_count;
	unsigned char unknown02[2];
	struct game_alliance_halo2 allegiances[GAME_ALLEGIANCES_HALO2_MAXIMUM];
	unsigned long ally_bits[GAME_ALLEGIANCES_HALO2_WORD_COUNT];
	unsigned long peace_bits[GAME_ALLEGIANCES_HALO2_WORD_COUNT];
};

/* ---------- prototypes/GAME_ALLEGIANCES_HALO2.C */

/* K game_allegiance_globals_allocate (@retail 0x1df460) and
game_allegiances_reset_for_map (@retail 0x1df4b0): the row */
void game_allegiances_halo2_allocate(void);
void game_allegiances_halo2_reset_for_map(void);
/* K game_allegiances_update (@retail 0x1df500) */
void game_allegiances_halo2_update(void);

/* K game_is_team_hostile (@retail 0x1df560), game_has_team_alliance
(@retail 0x1df5d0) */
boolean game_allegiances_halo2_team_hostile(short team_a, short team_b);
boolean game_allegiances_halo2_team_alliance(short team_a, short team_b);
/* K game_allegiance_set (@retail 0x1df6c0), game_allegiance_disband_team_alliance
(@retail 0x1df770) */
void game_allegiances_halo2_set(short team_a, short team_b, boolean team_b_provokes, boolean team_a_provokes,
	short incident_threshold, short incident_decay_ticks);
boolean game_allegiances_halo2_disband(short team_a, short team_b);

struct game_allegiance_globals_halo2 *game_allegiances_halo2_globals(void);

#endif

#endif
