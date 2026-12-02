/*
SPV3_MODE.C

An early first look at SPV3 on this engine: SPV3 is a campaign mod for Halo
Custom Edition by the SPV3 team, played on OpenSauce (Kornner Studios). It
is played as a map pack whose folder is maps_spv3, holding the files SPV3's
installer puts in its maps folder (its missions' .yelo files, ui.yelo, and
its own bitmaps.map, sounds.map and loc.map), with game.pack_menus = "spv3".
Bring your own copy: none of its files ship.

SPV3's maps are Custom Edition caches (version 609) built with OpenSauce's
tools: OpenSauce's header in the cache header's padding (at 0x70) asks for
its memory upgrades, which the game reads for any OpenSauce map with the
larger window mapped (a 64-bit desktop build with an SPV3 install:
xbox_heap.c, opensauce_maps.c). With this mode on, the Custom Edition loader
reads them so:

- maps_spv3\<name>.yelo is <name>@ce (map_families.c), and ui.yelo the menus;
- maps_spv3's resource maps are read before maps_ce's (map_families.c);
- every map is read with OpenSauce's tag cache size (opensauce_maps.c), as
  this mode always read them.

What OpenSauce adds that the engine has no code for is passed over as Halo
PC's engine would pass over it, and logged: its tag groups are never looked
up, its extensions in stock tags' padding are never read, and scripts that
call its functions are dropped one by one (hs_compile.c). Everything about a
map is logged once, with a "spv3:" prefix in SPV3 mode (debug.txt), by
OpenSauce's map log (opensauce_survey.c), which logs any OpenSauce map: the
survey, the scripts the game lacks, resource misses and the loader's
corrections.

OpenSauce's formats and limits are read from its source (GPL-3.0) as facts
(cache_files_structures_yelo.hpp, blam_memory_upgrades.hpp); no code of it
is here.
*/

#include "cseries.h"
#include "cseries/cseries_windows.h"
#include "errors.h"
#include "halo_map_packs.h"
#include "opensauce_survey.h"
#include "spv3_mode.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- public code */

boolean spv3_mode_active(
	void)
{
/* (only the 64-bit desktop builds map the larger tag window its maps need,
as the launcher offers the mode there alone: xbox_heap.c, launcher.c. The
consoles, the original Xbox among them, have map packs but never this) */
#if !defined(HALO_MAP_LIST) || !defined(HALO_64BIT) || defined(HALO_WINDOW_TRANSLATED) || \
	defined(HALO_XBOX_CONSOLE) || defined(HALO_CONSOLE)
	return FALSE;
#else
	static int active = -1;

	if (active < 0)
	{
		char const *pack = map_pack_menus();

		active = pack && !_stricmp(pack, SPV3_MODE_PACK_ID);
	}
	return active ? TRUE : FALSE;
#endif
}

void spv3_mode_log(
	char const *format,
	...)
{
	char text[768];
	va_list arguments;

	if (!spv3_mode_active())
		return;
	va_start(arguments, format);
	vsnprintf(text, sizeof(text), format, arguments);
	va_end(arguments);
	error(_error_silent, "spv3: %s", text);
}

static boolean spv3_file_exists(
	char const *path)
{
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

	if (file == INVALID_HANDLE_VALUE)
		return FALSE;
	CloseHandle(file);
	return TRUE;
}

boolean spv3_mode_pack_present(
	char const *pack)
{
	char path[256];

	if (!pack || _stricmp(pack, SPV3_MODE_PACK_ID))
		return FALSE;
	snprintf(path, sizeof(path), "d:\\%s\\ui.yelo", SPV3_MODE_FOLDER);
	return spv3_file_exists(path);
}

boolean spv3_mode_map_path(
	char const *file,
	char *path,
	long size)
{
	static char const *const endings[] = { ".yelo", ".map" };
	long index;

	if (!spv3_mode_active() || !file || !file[0] || strpbrk(file, "\\/:@"))
		return FALSE;
	for (index = 0; index < (long)NUMBEROF(endings); index++)
	{
		if (snprintf(path, (size_t)size, "d:\\%s\\%s%s", SPV3_MODE_FOLDER, file, endings[index]) < (int)size &&
			spv3_file_exists(path))
		{
			return TRUE;
		}
	}
	path[0] = 0;
	return FALSE;
}

boolean spv3_mode_is_ui(
	char const *map_name)
{
	return map_name && !_stricmp(map_name, "ui") && spv3_mode_active();
}

/* (whether the ui open now is SPV3's own file, maps_spv3\ui.yelo, and not
another ui the loader fell back to: spv3_mode_note_map_opened) */
static boolean spv3_own_ui_open;

void spv3_mode_note_map_opened(
	char const *map_name,
	char const *path)
{
	char own[256];

	if (!spv3_mode_is_ui(map_name))
		return;
	snprintf(own, sizeof(own), "d:\\%s\\ui.yelo", SPV3_MODE_FOLDER);
	spv3_own_ui_open = path && !_stricmp(path, own);
	if (!spv3_own_ui_open)
		spv3_mode_log("ui: %s is not %s: its scripts may not change the level", path ? path : "(none)", own);
}

boolean spv3_mode_own_ui_open(
	char const *map_name)
{
	return spv3_mode_is_ui(map_name) && spv3_own_ui_open;
}

boolean spv3_mode_level_name(
	char const *file,
	char *name,
	long size)
{
	static char dropped[16][32];
	static long dropped_count;
	char path[256];
	size_t length = file ? strlen(file) : 0;
	size_t index;
	boolean valid = length > 0 && length < sizeof(dropped[0]) && _stricmp(file, "ui");
	long logged;

	if (size > 0)
		name[0] = 0;
	/* (a level's name: letters, digits and underscores, which no path,
	family or pack suffix is made of) */
	for (index = 0; valid && index < length; index++)
	{
		char c = file[index];

		valid = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
	}
	if (valid && spv3_mode_active() &&
		snprintf(path, sizeof(path), "d:\\%s\\%s.yelo", SPV3_MODE_FOLDER, file) < (int)sizeof(path) &&
		spv3_file_exists(path) &&
		snprintf(name, (size_t)size, "%s@ce", file) < (int)size)
	{
		return TRUE;
	}
	if (size > 0)
		name[0] = 0;
	/* (each name dropped is said once) */
	for (logged = 0; logged < dropped_count; logged++)
	{
		if (!strncmp(dropped[logged], file ? file : "", sizeof(dropped[0]) - 1))
			return FALSE;
	}
	if (dropped_count < (long)NUMBEROF(dropped))
	{
		snprintf(dropped[dropped_count], sizeof(dropped[0]), "%s", file ? file : "");
		dropped_count++;
	}
	spv3_mode_log("ui: map_name %.64s is not a level in %s: dropped", file ? file : "", SPV3_MODE_FOLDER);
	return FALSE;
}

/* ---------- the log of its maps */

void spv3_mode_note_correction(
	char const *what)
{
	if (spv3_mode_active())
		opensauce_survey_note_correction(what);
}

/* ---------- its launcher's initc.txt

SPV3's launcher (HXE, its source zlib-licensed: Kernel.cs, doc/initc.txt,
doc/resume.txt) starts the game with OpenSauce, which runs initc.txt, the
launcher's file of console commands, beside the game: its settings, the
difficulty, and the mission SPV3's menus' CONTINUE resumes (a global its
menus' start-up script reads). Before each start the launcher rewrites the
mission and difficulty from player 1's last profile's checkpoint
(lastprof.txt, then that profile's savegame.bin), as its campaign table
(spv33.xml) names them: the global, each mission's checkpoint map and its
value, each difficulty's number and its word. A checkpoint of no mission in
the table, a mission without a value, or none at all, starts the table's
first mission at its first difficulty. Without it the global is never set
and CONTINUE waits on its RESUMING box with nothing to load.

Here initc.txt runs from maps_spv3 after init.txt, as console_startup runs
init.txt (console_execute_initial_commands), and the launcher's two lines
after it, so the file the player has is never written. */

#if defined(HALO_MAP_LIST) && defined(HALO_64BIT) && !defined(HALO_WINDOW_TRANSLATED) && \
	!defined(HALO_XBOX_CONSOLE) && !defined(HALO_CONSOLE)
#include "hs/hs.h"
#include "main/console.h"
#include "saved games/game_state.h"
#include "saved games/saved_game_files.h"
#include "tag_files/files.h"

/* the text of the first <tag>...</tag> from text up to end into value (a
plain word: letters, digits, '_' and '-'), and where it ends; NULL if none */
static char const *spv3_initc_element(
	char const *text,
	char const *end,
	char const *tag,
	char *value,
	long size)
{
	char open[32];
	char close[32];
	char const *start;
	char const *stop;
	long length;

	snprintf(open, sizeof(open), "<%s>", tag);
	snprintf(close, sizeof(close), "</%s>", tag);
	start = strstr(text, open);
	if (!start || start >= end)
		return NULL;
	start += strlen(open);
	stop = strstr(start, close);
	if (!stop || stop > end)
		return NULL;
	while (start < stop && (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n'))
		start++;
	while (stop > start && (stop[-1] == ' ' || stop[-1] == '\t' || stop[-1] == '\r' || stop[-1] == '\n'))
		stop--;
	length = (long)(stop - start);
	if (length <= 0 || length >= size || (long)strspn(start, "abcdefghijklmnopqrstuvwxyz"
		"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") < length)
	{
		return NULL;
	}
	memcpy(value, start, (size_t)length);
	value[length] = 0;
	return stop + strlen(close);
}

/* the launcher's resume: the global's line and the difficulty's, from the
table and the checkpoint (map, its file's name; difficulty, its number; map
"" for none) */
static void spv3_initc_resume(
	char const *table,
	char const *map,
	short difficulty)
{
	char const *block;
	char const *block_end;
	char global[32];
	char enabled[8];
	char value[32];
	char word[32];
	char mission[32] = "";
	char first_mission[32] = "";
	char level[32] = "";
	char first_level[32] = "";
	char command[96];
	boolean found = FALSE;

	/* (<Resume>: whether the mod resumes, and its global) */
	block = strstr(table, "<Resume>");
	block_end = block ? strstr(block, "</Resume>") : NULL;
	if (!block_end || !spv3_initc_element(block, block_end, "Enabled", enabled, sizeof(enabled)) ||
		_stricmp(enabled, "true") || !spv3_initc_element(block, block_end, "Initiation", global, sizeof(global)))
	{
		spv3_mode_log("initc.txt: the campaign table names no resume global: CONTINUE resumes nothing");
		return;
	}
	/* (<Mission>: its checkpoint map, <Value>, and its value, <Initiation>) */
	for (block = strstr(table, "<Mission>"); block; block = strstr(block_end, "<Mission>"))
	{
		block_end = strstr(block, "</Mission>");
		if (!block_end)
			break;
		if (!spv3_initc_element(block, block_end, "Value", value, sizeof(value)))
			continue;
		if (!spv3_initc_element(block, block_end, "Initiation", word, sizeof(word)))
			word[0] = 0;
		if (!first_mission[0] && word[0])
			snprintf(first_mission, sizeof(first_mission), "%s", word);
		if (map[0] && !_stricmp(value, map))
		{
			found = TRUE;
			snprintf(mission, sizeof(mission), "%s", word);
		}
	}
	/* (<Difficulty>: its number, <Value>, and its word, <Initiation>) */
	for (block = strstr(table, "<Difficulty>"); block; block = strstr(block_end, "<Difficulty>"))
	{
		block_end = strstr(block, "</Difficulty>");
		if (!block_end)
			break;
		if (!spv3_initc_element(block, block_end, "Value", value, sizeof(value)) ||
			!spv3_initc_element(block, block_end, "Initiation", word, sizeof(word)))
		{
			continue;
		}
		if (!first_level[0])
			snprintf(first_level, sizeof(first_level), "%s", word);
		if (atoi(value) == difficulty)
			snprintf(level, sizeof(level), "%s", word);
	}
	/* (no checkpoint, one of no mission in the table, or one without a
	value: the first mission at the first difficulty) */
	if (!found || !mission[0])
	{
		snprintf(mission, sizeof(mission), "%s", first_mission);
		snprintf(level, sizeof(level), "%s", first_level);
	}
	if (!mission[0] || !level[0])
	{
		spv3_mode_log("initc.txt: the campaign table has no mission or difficulty to resume");
		return;
	}
	snprintf(command, sizeof(command), "set %s %s", global, mission);
	hs_compile_and_evaluate(command);
	snprintf(command, sizeof(command), "game_difficulty_set %s", level);
	hs_compile_and_evaluate(command);
	spv3_mode_log("initc.txt: CONTINUE resumes %s (%s %s, %s)", found && map[0] ? "the checkpoint's mission" :
		"from the start", global, mission, level);
}

void spv3_mode_run_initc(
	void)
{
	char path[64];
	char directory[MAXIMUM_FILENAME_LENGTH + 1];
	char map[32] = "";
	char table[16384];
	struct game_state_header header;
	short difficulty = 0;
	FILE *file;
	size_t length;

	if (!spv3_mode_active())
		return;
	snprintf(path, sizeof(path), "d:\\%s\\initc.txt", SPV3_MODE_FOLDER);
	if (!spv3_file_exists(path))
	{
		spv3_mode_log("initc.txt: not in %s: CONTINUE resumes nothing", SPV3_MODE_FOLDER);
		return;
	}
	console_execute_initial_commands(path);
	snprintf(path, sizeof(path), "d:\\%s\\spv33.xml", SPV3_MODE_FOLDER);
	file = fopen(path, "rb");
	if (!file)
	{
		spv3_mode_log("initc.txt: run; no spv33.xml in %s, so its own mission stays", SPV3_MODE_FOLDER);
		return;
	}
	length = fread(table, 1, sizeof(table) - 1, file);
	fclose(file);
	table[length] = 0;
	/* (player 1's last profile's saved game: its map's file name, as the
	launcher reads savegame.bin's, unchecked as it reads it; one never
	written names no map) */
	if (saved_game_file_retrieve_player1_last_used_profile_directory(directory) &&
		game_state_read_persistent_storage_header_in(directory, &header, sizeof(header)))
	{
		char const *leaf = header.map_name;
		char const *cursor;
		size_t leaf_length;

		for (cursor = header.map_name; *cursor; cursor++)
		{
			if (*cursor == '\\' || *cursor == '/')
				leaf = cursor + 1;
		}
		leaf_length = strcspn(leaf, "@.");
		if (leaf_length < sizeof(map))
		{
			memcpy(map, leaf, leaf_length);
			map[leaf_length] = 0;
		}
		difficulty = header.difficulty;
	}
	spv3_initc_resume(table, map, difficulty);
}

#else

void spv3_mode_run_initc(
	void)
{
	return;
}

#endif
