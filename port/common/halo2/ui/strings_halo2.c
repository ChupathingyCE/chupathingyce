/*
STRINGS_HALO2.C

Halo 2's localized strings (halo2_ui.h): the globals tag's string table of
the game's language read from the map, and a string list's text looked up
by its string id. A list tag ('unic') names a range of the table for each
language, so one handle gives the text in any of them.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/text/localized_string_tables.cpp (string_table_find
@retail 0x1a02d0, string_table_has_string @retail 0x1a0310,
string_table_get_string @retail 0x1a0350, unicode_string_list_has_string
@retail 0x1a0120, localized_text_copy @retail 0x1a0180, string_table_load
@retail 0x1a01e0), K/src/maps/main_map_resources.cpp (the table of the
current language loaded with the map).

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
#include "cache/cache_files_halo2.h"
#include "halo2_ui.h"

#include <stdlib.h>
#include <string.h>

/* ---------- globals */

/* (ours) K string_table_load puts the references and the text in fixed
physical memory and its pointers in the globals tag; ours are host copies,
so the map's tag data stays as the file has it */
static struct
{
	boolean loaded;
	long language;
	long count;
	long data_size;
	struct string_reference_halo2 *references;
	char *data;
} strings_halo2_globals;

/* ---------- private code */

/* K string_table_find (@retail 0x1a02d0): the text of a handle in the
list's range of the table, or an empty string */
static char const *strings_halo2_find(
	long first,
	long count,
	long string_handle)
{
	long i;

	for (i = first; i < first + count; i++)
	{
		if (i >= 0 && i < strings_halo2_globals.count &&
			strings_halo2_globals.references[i].string_handle == string_handle &&
			strings_halo2_globals.references[i].offset >= 0 &&
			strings_halo2_globals.references[i].offset < strings_halo2_globals.data_size)
		{
			return strings_halo2_globals.data + strings_halo2_globals.references[i].offset;
		}
	}
	return "";
}

/* (ours) K utf8_string_to_utf16_string, a library call: UTF-8 into at most
capacity - 1 code units and a terminator; characters past the first plane
and bad bytes become U+FFFD */
static void strings_halo2_utf8_to_utf16(
	char const *source,
	unsigned short *destination,
	long capacity)
{
	unsigned char const *bytes = (unsigned char const *)source;
	long length = 0;

	while (*bytes && length < capacity - 1)
	{
		unsigned long character = *bytes++;
		long extra = 0;

		if (character >= 0xF0)
		{
			character &= 0x07;
			extra = 3;
		}
		else if (character >= 0xE0)
		{
			character &= 0x0F;
			extra = 2;
		}
		else if (character >= 0xC0)
		{
			character &= 0x1F;
			extra = 1;
		}
		else if (character >= 0x80)
		{
			character = 0xFFFD;
		}
		for (; extra > 0; extra--)
		{
			if ((*bytes & 0xC0) != 0x80)
			{
				character = 0xFFFD;
				break;
			}
			character = (character << 6) | (*bytes++ & 0x3F);
		}
		destination[length++] = (unsigned short)(character > 0xFFFF ? 0xFFFD : character);
	}
	destination[length] = 0;
}

/* the list's range of the loaded language, FALSE without a list */
static boolean strings_halo2_list_range(
	long tag_index,
	long *first,
	long *count)
{
	struct unicode_string_list_halo2 const *list;

	if (tag_index == NONE || !strings_halo2_globals.loaded)
		return FALSE;
	list = (struct unicode_string_list_halo2 const *)cache_files_halo2_tag_get(UNICODE_STRING_LIST_HALO2_GROUP_TAG,
		tag_index);
	if (!list)
		return FALSE;
	*first = list->languages[strings_halo2_globals.language].first;
	*count = list->languages[strings_halo2_globals.language].count;
	return TRUE;
}

/* ---------- public code */

/* K string_table_load (@retail 0x1a01e0) for the current language, at the
map's start (K main_map_resources.cpp); (ours) English until the game's
language setting comes over */
boolean strings_halo2_initialize(
	void)
{
	char const *globals = (char const *)globals_halo2_get();
	struct string_table_halo2 const *table;

	strings_halo2_dispose();
	if (!globals)
		return FALSE;
	strings_halo2_globals.language = _language_halo2_english;
	table = (struct string_table_halo2 const *)(globals + STRING_TABLES_HALO2_GLOBALS_OFFSET) +
		strings_halo2_globals.language;
	if (table->count <= 0 || table->data_size <= 0)
		return FALSE;
	strings_halo2_globals.references =
		(struct string_reference_halo2 *)malloc((size_t)table->count * sizeof(struct string_reference_halo2));
	strings_halo2_globals.data = (char *)malloc((size_t)table->data_size + 1);
	if (!strings_halo2_globals.references || !strings_halo2_globals.data ||
		!cache_files_halo2_location_read((unsigned long)table->references_offset,
			table->count * (long)sizeof(struct string_reference_halo2), strings_halo2_globals.references) ||
		!cache_files_halo2_location_read((unsigned long)table->data_offset, table->data_size, strings_halo2_globals.data))
	{
		strings_halo2_dispose();
		return FALSE;
	}
	strings_halo2_globals.data[table->data_size] = 0;
	strings_halo2_globals.count = table->count;
	strings_halo2_globals.data_size = table->data_size;
	strings_halo2_globals.loaded = TRUE;
	return TRUE;
}

boolean strings_halo2_loaded(
	void)
{
	return strings_halo2_globals.loaded;
}

void strings_halo2_dispose(
	void)
{
	if (strings_halo2_globals.references)
		free(strings_halo2_globals.references);
	if (strings_halo2_globals.data)
		free(strings_halo2_globals.data);
	memset(&strings_halo2_globals, 0, sizeof(strings_halo2_globals));
}

/* K unicode_string_list_has_string (@retail 0x1a0120) */
boolean strings_halo2_list_has_string(
	long tag_index,
	long string_handle)
{
	long first, count, i;

	if (!strings_halo2_list_range(tag_index, &first, &count))
		return FALSE;
	for (i = first; i < first + count; i++)
	{
		if (i >= 0 && i < strings_halo2_globals.count && strings_halo2_globals.references[i].string_handle == string_handle)
			return TRUE;
	}
	return FALSE;
}

/* K localized_text_copy (@retail 0x1a0180) with string_table_get_string
(@retail 0x1a0350): the list's text for the handle into a buffer of
LOCALIZED_TEXT_CAPACITY_HALO2 code units; a missing handle clears it, a
missing list or table leaves it */
void strings_halo2_copy(
	long tag_index,
	long string_handle,
	unsigned short *buffer)
{
	long first, count;

	if (!strings_halo2_list_range(tag_index, &first, &count))
		return;
	strings_halo2_utf8_to_utf16(strings_halo2_find(first, count, string_handle), buffer, LOCALIZED_TEXT_CAPACITY_HALO2);
}

#endif
