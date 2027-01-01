/*
LEVELS_HALO2.C

Halo 2's level catalog (halo2_ui.h): the globals tag's menu entries of the
multiplayer maps, found by map id, their scenario paths, names and
pictures, and the list the menus show in display order. (Ours: the list and
the first map hold only the maps whose files are here, in the Xbox set's
folder or MCC's, and a map's file is found from its scenario path.)

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/maps/level_catalog.cpp (level_first_multiplayer_map @retail 0x19c580,
level_find_multiplayer_map @retail 0x19c5f0, level_get_scenario_path
@retail 0x19c970, level_compare_multiplayer_order @retail 0x19c9a0,
level_build_multiplayer_list @retail 0x19c7e0),
K/src/menus_and_screens/text/localized_definition_text.cpp
(level_get_multiplayer_name), K/include/maps/level_definitions.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "tag_files/tag_groups.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

/* (ours) the game's language for the entries' names: English, as the string tables */
#define LEVELS_HALO2_LANGUAGE 0

/* ---------- private code */

/* K level_get_multiplayer_level_table: the globals tag's level
definitions, or NULL without them */
static struct level_definitions_halo2 const *levels_halo2_table(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();

	return globals && globals->level_definitions.count > 0 ?
		TAG_BLOCK_HALO2_GET(&globals->level_definitions, 0, struct level_definitions_halo2 const) : NULL;
}

static struct multiplayer_level_halo2 const *levels_halo2_entry(
	long index)
{
	struct level_definitions_halo2 const *table = levels_halo2_table();

	return table ? TAG_BLOCK_HALO2_GET(&table->multiplayer_levels, index, struct multiplayer_level_halo2 const) : NULL;
}

static long levels_halo2_count(
	void)
{
	struct level_definitions_halo2 const *table = levels_halo2_table();

	return table ? table->multiplayer_levels.count : 0;
}

/* (ours) a scenario path's map file name: its last part, after the last backslash */
static void levels_halo2_file_name(
	char const *scenario_path,
	char *name,
	size_t size)
{
	char const *last = strrchr(scenario_path, '\\');

	snprintf(name, size, "%s", last ? last + 1 : scenario_path);
}

static int levels_halo2_file_exists(
	char const *path)
{
	FILE *file = fopen(path, "rb");

	if (!file)
		return 0;
	fclose(file);
	return 1;
}

/* K level_compare_multiplayer_order (@retail 0x19c9a0), for qsort */
static int levels_halo2_compare_order(
	void const *first_map_id,
	void const *second_map_id)
{
	struct multiplayer_level_halo2 const *first = levels_halo2_find_multiplayer(*(long const *)first_map_id);
	struct multiplayer_level_halo2 const *second = levels_halo2_find_multiplayer(*(long const *)second_map_id);

	if (first->display_order > second->display_order)
		return 1;
	return first->display_order < second->display_order ? -1 : 0;
}

/* ---------- public code */

/* K level_find_multiplayer_map (@retail 0x19c5f0) */
struct multiplayer_level_halo2 const *levels_halo2_find_multiplayer(
	long map_id)
{
	long count = levels_halo2_count();
	long i;

	for (i = 0; i < count; i++)
	{
		struct multiplayer_level_halo2 const *entry = levels_halo2_entry(i);

		if (entry && entry->map_id == map_id)
			return entry;
	}
	return NULL;
}

/* K level_get_scenario_path (@retail 0x19c970), the multiplayer part (a
campaign id of NONE): NULL without an entry */
char const *levels_halo2_scenario_path(
	long campaign_id,
	long map_id)
{
	struct multiplayer_level_halo2 const *level;

	if (campaign_id != NONE)
		return NULL;
	level = levels_halo2_find_multiplayer(map_id);
	return level ? level->map_path : NULL;
}

/* K level_get_multiplayer_name: the entry's name in the game's language */
unsigned short const *levels_halo2_multiplayer_name(
	struct multiplayer_level_halo2 const *level)
{
	return level ? level->names[LEVELS_HALO2_LANGUAGE] : NULL;
}

unsigned short const *levels_halo2_multiplayer_description(
	struct multiplayer_level_halo2 const *level)
{
	return level ? level->descriptions[LEVELS_HALO2_LANGUAGE] : NULL;
}

/* (ours) the map file of a scenario path: the Xbox set's folder first, then
MCC's; false when neither has it */
boolean levels_halo2_map_file(
	char const *scenario_path,
	char *file,
	size_t size)
{
	static char const *const folders[] = { "maps_halo2_xbox", "maps_halo2_mcc" };
	char name[LEVEL_HALO2_PATH_LENGTH];
	size_t i;

	if (!scenario_path || !*scenario_path)
		return FALSE;
	levels_halo2_file_name(scenario_path, name, sizeof(name));
	for (i = 0; i < NUMBEROF(folders); i++)
	{
		snprintf(file, size, "d:\\%s\\%s.map", folders[i], name);
		if (levels_halo2_file_exists(file))
			return TRUE;
	}
	file[0] = 0;
	return FALSE;
}

/* (ours) the entry's map is here to play */
boolean levels_halo2_multiplayer_present(
	struct multiplayer_level_halo2 const *level)
{
	char file[LEVEL_HALO2_PATH_LENGTH + 32];

	return level && level->map_id != NONE && levels_halo2_map_file(level->map_path, file, sizeof(file));
}

/* K level_first_multiplayer_map (@retail 0x19c580): the lowest map id,
free slots skipped, NONE for none; (ours) of the maps that are here */
long levels_halo2_first_multiplayer_map(
	void)
{
	long count = levels_halo2_count();
	long result = NONE;
	long i;

	for (i = 0; i < count; i++)
	{
		struct multiplayer_level_halo2 const *entry = levels_halo2_entry(i);

		if (entry && entry->map_id != NONE && (result == NONE || entry->map_id < result) &&
			levels_halo2_multiplayer_present(entry))
			result = entry->map_id;
	}
	return result;
}

/* K level_build_multiplayer_list (@retail 0x19c7e0): the map ids in
display order, free slots skipped, into map_ids; the count. (Ours: only the
maps here; downloaded entries are listed as the others, the packages'
patches aren't read) */
long levels_halo2_build_multiplayer_list(
	long *map_ids,
	long capacity)
{
	long count = 0, total = levels_halo2_count();
	long i;

	for (i = 0; i < total && count < capacity && count < LEVEL_HALO2_MULTIPLAYER_LIMIT; i++)
	{
		struct multiplayer_level_halo2 const *entry = levels_halo2_entry(i);

		if (entry && entry->map_id != NONE && levels_halo2_multiplayer_present(entry))
			map_ids[count++] = entry->map_id;
	}
	qsort(map_ids, (size_t)count, sizeof(long), levels_halo2_compare_order);
	return count;
}

#endif
