/*
CE_SETTINGS_TEST.C

Tests of the clean-up of a Custom Edition server's game settings
(port/linux/src/ce_settings.c): the map must be the challenge's, the game
type one Custom Edition has, and every roster number comes out in range.
Run by tools/test_ce_client.py.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "../src/ce_settings.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition) \
	do \
	{ \
		if (!(condition)) \
		{ \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			failures++; \
		} \
	} while (0)

static void make(struct ce_game_settings *settings)
{
	memset(settings, 0, sizeof(*settings));
	strcpy(settings->name, "a server");
	strcpy(settings->map, "bloodgulch");
	strcpy(settings->variant_name, "Slayer");
	settings->engine = 2;
	settings->maximum_players = 16;
	settings->difficulty = 1;
	settings->player_count = 1;
	strcpy(settings->players[0].name, "One");
	settings->players[0].color = 3;
	settings->players[0].team = 1;
}

static void test_map(void)
{
	struct ce_game_settings settings;
	struct ce_settings_clean clean;

	make(&settings);
	CHECK(ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OK);
	CHECK(strcmp(clean.map, "bloodgulch") == 0);
	/* (another map than the challenge's, or a name the join wouldn't take) */
	CHECK(ce_settings_clean(&settings, "dangercanyon", &clean) == CE_SETTINGS_OTHER_MAP);
	strcpy(settings.map, "../bloodgulch");
	CHECK(ce_settings_clean(&settings, "../bloodgulch", &clean) == CE_SETTINGS_OTHER_MAP);
	strcpy(settings.map, "blood\\gulch");
	CHECK(ce_settings_clean(&settings, "blood\\gulch", &clean) == CE_SETTINGS_OTHER_MAP);
	CHECK(ce_settings_clean(&settings, "", &clean) == CE_SETTINGS_OTHER_MAP);
	CHECK(ce_settings_clean(&settings, NULL, &clean) == CE_SETTINGS_OTHER_MAP);
	/* (a settings map with no end) */
	make(&settings);
	memset(settings.map, 'a', sizeof(settings.map));
	CHECK(ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OTHER_MAP);
}

static void test_engine(void)
{
	struct ce_game_settings settings;
	struct ce_settings_clean clean;
	int engine;

	make(&settings);
	for (engine = -1; engine <= 7; engine++)
	{
		settings.engine = engine;
		CHECK((ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OK) == (engine >= 1 && engine <= 5));
	}
}

static void test_ranges(void)
{
	struct ce_game_settings settings;
	struct ce_settings_clean clean;

	make(&settings);
	settings.maximum_players = 255;
	settings.difficulty = 9;
	settings.player_count = 40;
	/* (slot 1: past every table) */
	strcpy(settings.players[1].name, "Two");
	settings.players[1].color = 40;
	settings.players[1].team = 99;
	settings.players[1].machine = 3;
	/* (slot 2: a machine past 15, and one negative: empty) */
	strcpy(settings.players[2].name, "Three");
	settings.players[2].machine = 200;
	strcpy(settings.players[3].name, "Four");
	settings.players[3].machine = -1;
	/* (slot 4: a name with control characters) */
	memcpy(settings.players[4].name, "F\x01ve\x7f", 6);
	settings.players[4].color = -2;
	settings.players[4].team = -1;
	CHECK(ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OK);
	CHECK(clean.maximum_players == 16 && clean.difficulty == 1);
	CHECK(clean.players[0].present && clean.players[0].color == 3 && clean.players[0].team == 1);
	CHECK(clean.players[1].present && clean.players[1].color == 0 && clean.players[1].team == 1 &&
		clean.players[1].machine == 3);
	CHECK(!clean.players[2].present && !clean.players[3].present);
	CHECK(clean.players[4].present && strcmp(clean.players[4].name, "F?ve?") == 0 && clean.players[4].color == 0 &&
		clean.players[4].team == 4);
	CHECK(clean.player_count == 5);
	settings.maximum_players = 0;
	CHECK(ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OK && clean.maximum_players == 1);
	/* (the friendly fire penalty and time limit in the game's 16 bits:
	never negative, at most 32767) */
	settings.universal[21] = 0xffffffffu;
	settings.universal[23] = 0xffffffffu;
	CHECK(ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OK &&
		clean.friendly_fire_penalty == 32767 && clean.time_limit == 32767);
	settings.universal[21] = 5 * 30;
	settings.universal[23] = 10 * 60 * 30;
	CHECK(ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OK &&
		clean.friendly_fire_penalty == 5 && clean.time_limit == 10);
	settings.universal[21] = 32768u * 30;
	settings.universal[23] = 0;
	CHECK(ce_settings_clean(&settings, "bloodgulch", &clean) == CE_SETTINGS_OK &&
		clean.friendly_fire_penalty == 32767 && clean.time_limit == 0);
}

int main(void)
{
	test_map();
	test_engine();
	test_ranges();
	if (failures)
	{
		fprintf(stderr, "%d failed\n", failures);
		return 1;
	}
	printf("ok\n");
	return 0;
}
