/*
GAME_ALLEGIANCES_HALO2.C

Halo 2's alliances between campaign teams (game_allegiances_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/game_allegiances.cpp; each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_allegiances_halo2.h"
#include "game/game_engine_halo2.h"
#include "saved games/game_state_halo2.h"
#include "main/main_halo2.h"
#include "../../port/common/halo2/definitions/tag_links_halo2.h"

#include <stddef.h>
#include <string.h>

HALO2_CHECK_SIZE(struct game_alliance_halo2, 0x14);
HALO2_CHECK_OFFSET(struct game_allegiance_globals_halo2, ally_bits, 0xA4);
HALO2_CHECK_OFFSET(struct game_allegiance_globals_halo2, peace_bits, 0xC4);
HALO2_CHECK_SIZE(struct game_allegiance_globals_halo2, GAME_ALLEGIANCES_HALO2_GLOBALS_SIZE);

/* ---------- private code */

static boolean game_allegiances_halo2_campaign(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	return game && game->options.game_mode == _main_halo2_game_mode_campaign_level;
}

static boolean game_allegiances_halo2_has_bit(
	unsigned long const *vector,
	long bit)
{
	return (vector[bit >> 5] & (1UL << (bit & 31))) != 0;
}

/* K bit_vector_assign_bit (@retail 0x1dfaa0) */
static void game_allegiances_halo2_assign_bit(
	unsigned long *vector,
	long bit,
	boolean enabled)
{
	if (enabled)
		vector[bit >> 5] |= 1UL << (bit & 31);
	else
		vector[bit >> 5] &= ~(1UL << (bit & 31));
}

/* K game_allegiance_apply_change (@retail 0x1df9c0): an alliance broken,
restored or removed, its bits set both ways. (K tells the AI's clumps with
ai_on_allegiance_changed: ours reads the bits at each sight check) */
static void game_allegiances_halo2_apply_change(
	struct game_alliance_halo2 *allegiance,
	boolean broken,
	boolean removed)
{
	struct game_allegiance_globals_halo2 *globals = game_allegiances_halo2_globals();

	if (!removed && allegiance->broken == broken)
		return;
	allegiance->broken = broken;
	if (allegiance->team_a < GAME_ALLEGIANCES_HALO2_TEAM_COUNT && allegiance->team_b < GAME_ALLEGIANCES_HALO2_TEAM_COUNT)
	{
		long ab = allegiance->team_a * GAME_ALLEGIANCES_HALO2_TEAM_COUNT + allegiance->team_b;
		long ba = allegiance->team_b * GAME_ALLEGIANCES_HALO2_TEAM_COUNT + allegiance->team_a;

		game_allegiances_halo2_assign_bit(globals->ally_bits, ab, !removed);
		game_allegiances_halo2_assign_bit(globals->ally_bits, ba, !removed);
		game_allegiances_halo2_assign_bit(globals->peace_bits, ab, !broken);
		game_allegiances_halo2_assign_bit(globals->peace_bits, ba, !broken);
	}
	allegiance->changed = TRUE;
}

/* ---------- public code */

struct game_allegiance_globals_halo2 *game_allegiances_halo2_globals(
	void)
{
	return (struct game_allegiance_globals_halo2 *)main_halo2_storage.allegiance;
}

/* K game_allegiance_globals_allocate (@retail 0x1df460) */
void game_allegiances_halo2_allocate(
	void)
{
	main_halo2_storage.allegiance = game_state_halo2_reserve_block("game allegiance globals", "game_allegiance_globals",
		GAME_ALLEGIANCES_HALO2_GLOBALS_SIZE);
	if (main_halo2_storage.allegiance)
		memset(main_halo2_storage.allegiance, 0, GAME_ALLEGIANCES_HALO2_GLOBALS_SIZE);
}

/* K game_allegiances_reset_for_map (@retail 0x1df4b0): no alliances, each
team at peace with itself */
void game_allegiances_halo2_reset_for_map(
	void)
{
	struct game_allegiance_globals_halo2 *globals = game_allegiances_halo2_globals();
	short team;

	if (!globals)
		return;
	memset(globals, 0, sizeof(*globals));
	for (team = 0; team < GAME_ALLEGIANCES_HALO2_TEAM_COUNT; team++)
		game_allegiances_halo2_assign_bit(globals->peace_bits, team * GAME_ALLEGIANCES_HALO2_TEAM_COUNT + team, TRUE);
}

/* K game_allegiances_update (@retail 0x1df500): an incident expires when
its timer runs out; peace comes back with the last */
void game_allegiances_halo2_update(
	void)
{
	struct game_allegiance_globals_halo2 *globals = game_allegiances_halo2_globals();
	short i;

	if (!globals)
		return;
	for (i = 0; i < globals->allegiance_count && i < GAME_ALLEGIANCES_HALO2_MAXIMUM; i++)
	{
		struct game_alliance_halo2 *allegiance = &globals->allegiances[i];

		if (allegiance->decay_timer > 0 && --allegiance->decay_timer == 0)
		{
			if (--allegiance->incidents == 0)
				game_allegiances_halo2_apply_change(allegiance, FALSE, FALSE);
			else
				allegiance->decay_timer = allegiance->incident_decay_ticks;
		}
	}
}

/* K game_is_team_hostile (@retail 0x1df560): a campaign's peace bits, a
multiplayer game's engine (K game_engine_is_opposing_team), else different
teams */
boolean game_allegiances_halo2_team_hostile(
	short team_a,
	short team_b)
{
	struct game_allegiance_globals_halo2 *globals = game_allegiances_halo2_globals();
	struct main_halo2_current_game *game = main_halo2_current_game();

	if (team_a == NONE || team_b == NONE)
		return TRUE;
	if (game && game->options.game_mode == _main_halo2_game_mode_multiplayer)
		return game_engine_halo2_is_opposing_team(team_a, team_b);
	if (!game_allegiances_halo2_campaign() || !globals)
		return team_a != team_b;
	if (team_a >= 0 && team_a < GAME_ALLEGIANCES_HALO2_TEAM_COUNT && team_b >= 0 && team_b < GAME_ALLEGIANCES_HALO2_TEAM_COUNT)
		return !game_allegiances_halo2_has_bit(globals->peace_bits, team_a * GAME_ALLEGIANCES_HALO2_TEAM_COUNT + team_b);
	return TRUE;
}

/* K game_has_team_alliance (@retail 0x1df5d0) */
boolean game_allegiances_halo2_team_alliance(
	short team_a,
	short team_b)
{
	struct game_allegiance_globals_halo2 *globals = game_allegiances_halo2_globals();

	if (team_a == NONE || team_b == NONE)
		return FALSE;
	if (!game_allegiances_halo2_campaign() || !globals)
		return team_a == team_b;
	if (team_a >= 0 && team_a < GAME_ALLEGIANCES_HALO2_TEAM_COUNT && team_b >= 0 && team_b < GAME_ALLEGIANCES_HALO2_TEAM_COUNT)
		return game_allegiances_halo2_has_bit(globals->ally_bits, team_a * GAME_ALLEGIANCES_HALO2_TEAM_COUNT + team_b);
	return FALSE;
}

/* K game_allegiance_set (@retail 0x1df6c0): the alliance made or renewed,
at peace; a ninth is ignored */
void game_allegiances_halo2_set(
	short team_a,
	short team_b,
	boolean team_b_provokes,
	boolean team_a_provokes,
	short incident_threshold,
	short incident_decay_ticks)
{
	struct game_allegiance_globals_halo2 *globals = game_allegiances_halo2_globals();
	short count, i;

	if (!game_allegiances_halo2_campaign() || !globals)
		return;
	count = globals->allegiance_count;
	for (i = 0; i < globals->allegiance_count; i++)
	{
		struct game_alliance_halo2 const *allegiance = &globals->allegiances[i];

		if ((allegiance->team_a == team_a && allegiance->team_b == team_b) ||
			(allegiance->team_b == team_a && allegiance->team_a == team_b))
			break;
	}
	if (i >= count && count < GAME_ALLEGIANCES_HALO2_MAXIMUM)
	{
		i = count++;
		globals->allegiance_count = count;
	}
	if (i < globals->allegiance_count)
	{
		struct game_alliance_halo2 *allegiance = &globals->allegiances[i];

		allegiance->team_b_provokes = team_b_provokes ? TRUE : FALSE;
		allegiance->team_a_provokes = team_a_provokes ? TRUE : FALSE;
		allegiance->team_a = team_a;
		allegiance->team_b = team_b;
		allegiance->incident_threshold = incident_threshold;
		allegiance->incident_decay_ticks = incident_decay_ticks;
		allegiance->incidents = 0;
		allegiance->decay_timer = 0;
		/* broken first, so that renewing one at peace still makes the change */
		allegiance->broken = TRUE;
		game_allegiances_halo2_apply_change(allegiance, FALSE, FALSE);
		allegiance->changed = FALSE;
	}
}

/* K game_allegiance_disband_team_alliance (@retail 0x1df770) */
boolean game_allegiances_halo2_disband(
	short team_a,
	short team_b)
{
	struct game_allegiance_globals_halo2 *globals = game_allegiances_halo2_globals();
	short i;

	if (!game_allegiances_halo2_campaign() || !globals)
		return FALSE;
	for (i = 0; i < globals->allegiance_count; i++)
	{
		struct game_alliance_halo2 *allegiance = &globals->allegiances[i];

		if ((allegiance->team_a == team_a && allegiance->team_b == team_b) ||
			(allegiance->team_b == team_a && allegiance->team_a == team_b))
		{
			game_allegiances_halo2_apply_change(allegiance, TRUE, TRUE);
			globals->allegiance_count--;
			if (globals->allegiance_count > i)
				globals->allegiances[i] = globals->allegiances[globals->allegiance_count];
			return TRUE;
		}
	}
	return FALSE;
}

#endif
