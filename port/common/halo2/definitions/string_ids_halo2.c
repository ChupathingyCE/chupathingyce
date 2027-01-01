/*
STRING_IDS_HALO2.C

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
string id resolver (string_ids_halo2.h). Ours: Kirk's game reads one map
set, whose numbers his constants are.

On the first call after an MCC map loads (halo2_mcc_load_number changes),
the map's string table is walked once, and each of Kirk's constants whose
text it finds gets the map's id for that text (its length in the high byte,
its number below). Lookups afterward are a binary search by the Xbox id.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include <stdlib.h>
#include <string.h>
#include "string_ids_halo2.h"
#include "../mcc/halo2_mcc.h"

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	STRING_ID_HALO2_LENGTH_SHIFT = 24,
	STRING_ID_HALO2_INDEX_MASK = 0xFFFFFF
};

/* ---------- structures */

struct string_id_halo2_entry
{
	long xbox_id;
	char const *name;
	char const *text;
};

/* ---------- globals */

static struct string_id_halo2_entry const string_id_halo2_entries[] =
{
#define HALO2_STRING_ID_ENTRY(name, id, text) { id, #name, text },
	HALO2_STRING_ID_LIST(HALO2_STRING_ID_ENTRY)
#undef HALO2_STRING_ID_ENTRY
#define HALO2_STRING_ID_OTHER_ENTRY(name, id, text, file) { id, #name, text },
	HALO2_STRING_ID_OTHER_LIST(HALO2_STRING_ID_OTHER_ENTRY)
#undef HALO2_STRING_ID_OTHER_ENTRY
};

#define STRING_ID_HALO2_COUNT ((long)(sizeof(string_id_halo2_entries) / sizeof(string_id_halo2_entries[0])))

static struct
{
	boolean sorted;
	boolean resolved; /* for the MCC map of load_number */
	unsigned long load_number;
	boolean logged_unknown;
	short order[STRING_ID_HALO2_COUNT]; /* the entries by Xbox id */
	long mcc_ids[STRING_ID_HALO2_COUNT]; /* by entry, NONE not found */
	boolean logged[STRING_ID_HALO2_COUNT];
} string_id_halo2_globals;

/* ---------- private code */

static int string_id_halo2_order_compare(
	void const *a,
	void const *b)
{
	long x = string_id_halo2_entries[*(short const *)a].xbox_id;
	long y = string_id_halo2_entries[*(short const *)b].xbox_id;

	return x < y ? -1 : x > y;
}

/* the entry of an Xbox id, or NONE */
static long string_id_halo2_entry_find(
	long xbox_id)
{
	long lower = 0, upper = STRING_ID_HALO2_COUNT;

	if (!string_id_halo2_globals.sorted)
	{
		long i;

		for (i = 0; i < STRING_ID_HALO2_COUNT; i++)
			string_id_halo2_globals.order[i] = (short)i;
		qsort(string_id_halo2_globals.order, (size_t)STRING_ID_HALO2_COUNT, sizeof(short),
			string_id_halo2_order_compare);
		string_id_halo2_globals.sorted = TRUE;
	}
	while (lower < upper)
	{
		long middle = (lower + upper) / 2;
		long entry = string_id_halo2_globals.order[middle];
		long id = string_id_halo2_entries[entry].xbox_id;

		if (id == xbox_id)
			return entry;
		if (id < xbox_id)
			lower = middle + 1;
		else
			upper = middle;
	}
	return NONE;
}

static void string_ids_halo2_resolve_all(
	void)
{
	unsigned long count = halo2_mcc_string_count(), index;
	long entry;

	for (entry = 0; entry < STRING_ID_HALO2_COUNT; entry++)
		string_id_halo2_globals.mcc_ids[entry] = NONE;
	for (index = 0; index < count && index <= STRING_ID_HALO2_INDEX_MASK; index++)
	{
		char const *text = halo2_mcc_string(index);
		size_t length = strlen(text);

		if (!length || length > 0xFF)
			continue;
		for (entry = 0; entry < STRING_ID_HALO2_COUNT; entry++)
		{
			struct string_id_halo2_entry const *e = &string_id_halo2_entries[entry];

			/* (the first of two equal strings, as the Xbox's table has
			each once) */
			if ((unsigned long)e->xbox_id >> STRING_ID_HALO2_LENGTH_SHIFT == length &&
				string_id_halo2_globals.mcc_ids[entry] == NONE && !memcmp(e->text, text, length))
			{
				string_id_halo2_globals.mcc_ids[entry] = (long)((length << STRING_ID_HALO2_LENGTH_SHIFT) | index);
			}
		}
	}
	string_id_halo2_globals.resolved = TRUE;
	string_id_halo2_globals.load_number = halo2_mcc_load_number();
	string_id_halo2_globals.logged_unknown = FALSE;
	memset(string_id_halo2_globals.logged, 0, sizeof(string_id_halo2_globals.logged));
}

/* ---------- public code */

long string_id_halo2_resolve(
	long xbox_id)
{
	long entry, id;

	if (xbox_id == 0 || xbox_id == NONE || !halo2_mcc_loaded())
		return xbox_id;
	if (!string_id_halo2_globals.resolved || string_id_halo2_globals.load_number != halo2_mcc_load_number())
		string_ids_halo2_resolve_all();
	entry = string_id_halo2_entry_find(xbox_id);
	if (entry == NONE)
	{
		if (!string_id_halo2_globals.logged_unknown)
		{
			platform_log("halo2: string id 0x%lx isn't one of Kirk's: NONE on MCC maps", (unsigned long)xbox_id);
			string_id_halo2_globals.logged_unknown = TRUE;
		}
		return NONE;
	}
	id = string_id_halo2_globals.mcc_ids[entry];
	if (id == NONE && !string_id_halo2_globals.logged[entry])
	{
		platform_log("halo2: this MCC map has no string \"%s\" (%s): NONE",
			string_id_halo2_entries[entry].text, string_id_halo2_entries[entry].name);
		string_id_halo2_globals.logged[entry] = TRUE;
	}
	return id;
}

long string_id_halo2_to_kirk(
	long map_id)
{
	long entry;

	if (map_id == 0 || map_id == NONE || !halo2_mcc_loaded())
		return map_id;
	if (!string_id_halo2_globals.resolved || string_id_halo2_globals.load_number != halo2_mcc_load_number())
		string_ids_halo2_resolve_all();
	for (entry = 0; entry < STRING_ID_HALO2_COUNT; entry++)
	{
		if (string_id_halo2_globals.mcc_ids[entry] == map_id)
			return string_id_halo2_entries[entry].xbox_id;
	}
	return NONE;
}

char const *string_id_halo2_text(
	long xbox_id)
{
	long entry = string_id_halo2_entry_find(xbox_id);

	return entry == NONE ? "" : string_id_halo2_entries[entry].text;
}

#endif
