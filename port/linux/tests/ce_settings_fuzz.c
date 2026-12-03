/*
CE_SETTINGS_FUZZ.C

libFuzzer's entry for the clean-up of a Custom Edition server's game
settings (port/linux/src/ce_settings.c): each input's bytes fill the
settings as they come (every field anything, no string terminated), the
first 16 bytes after them the challenge's map name; every value that comes
out must be in its range. Built by tools/test_host_fuzz.py (target
ce_settings).

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "../src/ce_settings.h"

#include <stdint.h>
#include <string.h>

static void check_text(const char *text, size_t size)
{
	size_t index;

	for (index = 0; index < size && text[index]; index++)
	{
		if ((unsigned char)text[index] < 0x20 || (unsigned char)text[index] >= 0x7f)
			__builtin_trap();
	}
	if (index == size)
		__builtin_trap();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct ce_game_settings settings;
	struct ce_settings_clean clean;
	char map[CE_SETTINGS_MAP + 1];
	size_t taken = size < sizeof(settings) ? size : sizeof(settings);
	int result, index;

	memset(&settings, 0, sizeof(settings));
	memcpy(&settings, data, taken);
	/* (the challenge's map: the bytes after the settings, or the settings'
	own name half the time, so the rest is reached) */
	memset(map, 0, sizeof(map));
	if (size > taken && (data[taken] & 1))
		memcpy(map, data + taken + 1, size - taken - 1 < 16 ? size - taken - 1 : 16);
	else
		memcpy(map, settings.map, sizeof(map) - 1);
	result = ce_settings_clean(&settings, map, &clean);
	if (result != CE_SETTINGS_OK)
	{
		if (result != CE_SETTINGS_OTHER_MAP && result != CE_SETTINGS_ENGINE)
			__builtin_trap();
		return 0;
	}
	check_text(clean.map, sizeof(clean.map));
	check_text(clean.name, sizeof(clean.name));
	check_text(clean.variant_name, sizeof(clean.variant_name));
	if (!clean.map[0] || strcmp(clean.map, map) != 0)
		__builtin_trap();
	if (clean.engine < CE_SETTINGS_FIRST_ENGINE || clean.engine > CE_SETTINGS_LAST_ENGINE ||
		clean.maximum_players < 1 || clean.maximum_players > CE_SETTINGS_PLAYERS ||
		clean.difficulty < 0 || clean.difficulty >= CE_SETTINGS_DIFFICULTIES ||
		clean.player_count < 0 || clean.player_count > CE_SETTINGS_PLAYERS)
	{
		__builtin_trap();
	}
	for (index = 0; index < CE_SETTINGS_PLAYERS; index++)
	{
		const struct ce_settings_player *player = &clean.players[index];

		if (!player->present)
			continue;
		if (index >= clean.player_count || !player->name[0])
			__builtin_trap();
		check_text(player->name, sizeof(player->name));
		if (player->color < 0 || player->color >= CE_SETTINGS_COLORS || player->machine < 0 ||
			player->machine >= CE_SETTINGS_MACHINES || player->team < 0 || player->team >= CE_SETTINGS_TEAMS)
		{
			__builtin_trap();
		}
	}
	return 0;
}
