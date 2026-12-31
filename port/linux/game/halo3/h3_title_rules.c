/*
H3_TITLE_RULES.C

Halo 3's rules for the code the titles share (titles/title_rules.h): what a
Halo 2 file used to ask h3_level_direct_loaded() for and then call Halo 3's
code itself. h3_level.c sets this table while a direct Halo 3 level is
loaded.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#include "h3_campaign.h"
#include "h3_damage_response.h"
#include "h3_medals.h"
#include "h3_results.h"
#include "h3_title_rules.h"

/* (h2_territories.c) the territory's taker captured it: territories_captures */
static void h3tr_territory_taken(long player_index)
{
	h3_results_add(player_index, _h3_results_territories_captures, 1);
}

struct title_rules const h3_title_rules =
{
	.name = "halo3",

	/* damage */
	.damage_screen_flash = h3_damage_response_hit,
	.damage_screen_flash_update = h3_damage_response_update,
	.object_cannot_die = h3_campaign_object_pinned,

	/* game modes */
	.mode_round_ended = h3_results_round_ended,
	.mode_bomb_planted = h3_medals_bomb_planted,
	.mode_territory_taken = h3tr_territory_taken,
};
