/*
FONTS_HALO2.C

Halo 2's fonts (halo2_ui.h). They are files beside the maps (d:\maps\fonts\
on the Xbox, the maps folder's fonts\ here), not tags: font_table.txt names
the file of each text style (a slot, 11 of them), slots of one name share a
file. A file holds a header at 0x200 (the line heights and kerning), a long
for each character at 0x400 (where its header is, in 16-byte units from
0x40400), and each character's header and run-length pixels.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/text/font_table_startup.cpp (fonts_initialize
@retail 0x121fc0), K/src/menus_and_screens/text/font_loading.cpp
(font_header_load @retail 0x1223a0, font_get @retail 0x1224c0,
font_table_entry_line_spacing @retail 0x122540, font_get_kerning
@retail 0x122570, font_character_decode_pixels @retail 0x122610),
K/src/menus_and_screens/text/font_character_loading.cpp
(font_cache_get_character_header @retail 0x140900,
font_cache_character_copy_pixels @retail 0x140960,
font_cache_character_read_header_offset @retail 0x140dc0,
font_cache_character_read_header @retail 0x140f50,
font_character_header_verify @retail 0x140e40).

Ours: each file is read whole at the start (K reads a character's header
and pixels when text first asks for them, through the async queue and a
cache of characters; what text gets is the same). The table of the game's
language (font_table_<language>.txt, K font_table_get_name) isn't read:
English only, for now.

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
#include <string.h>

/* (host memory: the C library's, as halo2_mcc_map.c's) */
#undef malloc
#undef free
#include <stdlib.h>

/* ---------- constants */

enum
{
	/* K font_table_startup.cpp: a slot without a file (k_unused_font_table_slot) */
	FONT_TABLE_HALO2_UNUSED_SLOT = -2,
	/* K font_loading.cpp */
	FONT_HALO2_LINE_SPACING_WITHOUT_FONT = 10,
	FONT_HALO2_LAST_CHARACTER_WITH_KERNING = 0xFF,
	FONT_HALO2_KERNING_WORD_SHIFT = 5,
	FONT_HALO2_KERNING_BIT_MASK = 31,
	/* K font_character_decode_pixels's codes: two bits of type, six of a run
	or two three-bit alphas */
	FONT_PIXELS_HALO2_TYPE_SHIFT = 6,
	FONT_PIXELS_HALO2_RUN_MASK = 0x3F,
	FONT_PIXELS_HALO2_FIRST_ALPHA_SHIFT = 3,
	FONT_PIXELS_HALO2_ALPHA_MASK = 7,
	FONT_PIXELS_HALO2_ALPHA_SHIFT = 12,
	FONT_PIXELS_HALO2_SOLID = 0xF000,
	FONT_PIXELS_HALO2_COLOR_MASK = 0xFFF,
	/* (ours) the characters a file's table has room for */
	FONT_FILE_HALO2_CHARACTER_COUNT = (0x40400 - FONT_FILE_HALO2_CHARACTERS_OFFSET) / 4,
	/* (ours) a file's path */
	FONT_HALO2_PATH_SIZE = 512
};

/* K e_font_pixel_code */
enum
{
	_font_pixels_halo2_clear_run = 0,
	_font_pixels_halo2_solid_run,
	_font_pixels_halo2_one_and_run,
	_font_pixels_halo2_two
};

/* ---------- structures */

struct font_file_halo2
{
	unsigned char *bytes;
	long size;
	struct font_header_halo2 header;
	boolean loaded;
};

/* ---------- globals */

static struct
{
	/* K g_font_index_table */
	long index_table[FONT_TABLE_HALO2_SLOT_COUNT];
	struct font_file_halo2 files[FONT_HALO2_MAXIMUM_COUNT];
	/* (ours) the last character's checked header, as K's cache holds it */
	struct font_character_header_halo2 character;
	boolean initialized;
} fonts_halo2_globals;

/* ---------- private code */

static unsigned long fonts_halo2_read_long(
	unsigned char const *bytes)
{
	return (unsigned long)bytes[0] | ((unsigned long)bytes[1] << 8) | ((unsigned long)bytes[2] << 16) |
		((unsigned long)bytes[3] << 24);
}

static short fonts_halo2_read_short(
	unsigned char const *bytes)
{
	return (short)(bytes[0] | (bytes[1] << 8));
}

static unsigned char *fonts_halo2_read_file(
	char const *path,
	long *size)
{
	FILE *file = fopen(path, "rb");
	unsigned char *bytes = NULL;
	long length;

	*size = 0;
	if (!file)
		return NULL;
	if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) > 0 && !fseek(file, 0, SEEK_SET))
	{
		bytes = (unsigned char *)malloc((size_t)length + 1);
		if (bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length)
		{
			bytes[length] = 0;
			*size = length;
		}
		else
		{
			free(bytes);
			bytes = NULL;
		}
	}
	fclose(file);
	return bytes;
}

/* K font_header_load, font_header_read_work: the header at 0x200, read in
the Xbox's byte order */
static boolean fonts_halo2_header_load(
	struct font_file_halo2 *file)
{
	unsigned char const *bytes = file->bytes + FONT_FILE_HALO2_HEADER_OFFSET;
	long i;

	if (file->size < FONT_FILE_HALO2_HEADER_OFFSET + (long)sizeof(struct font_header_halo2))
		return FALSE;
	memset(&file->header, 0, sizeof(file->header));
	file->header.version = (long)fonts_halo2_read_long(bytes);
	file->header.ascending_height = fonts_halo2_read_short(bytes + 4);
	file->header.descending_height = fonts_halo2_read_short(bytes + 6);
	file->header.leading_height = fonts_halo2_read_short(bytes + 8);
	file->header.horizontal_inset = fonts_halo2_read_short(bytes + 0xA);
	file->header.kerning_pair_count = (long)fonts_halo2_read_long(bytes + 0x20);
	for (i = 0; i < FONT_HALO2_KERNING_PAIR_LIMIT; i++)
	{
		unsigned char const *pair = bytes + 0x24 + i * 4;

		file->header.kerning_pairs[i].first_character = pair[0];
		file->header.kerning_pairs[i].second_character = pair[1];
		file->header.kerning_pairs[i].offset = fonts_halo2_read_short(pair + 2);
	}
	for (i = 0; i < FONT_HALO2_KERNING_MASK_WORDS; i++)
		file->header.kerning_characters[i] = fonts_halo2_read_long(bytes + 0x24 + FONT_HALO2_KERNING_PAIR_LIMIT * 4 + i * 4);
	/* (K doesn't check the count: at most the pairs there are) */
	if (file->header.kerning_pair_count < 0 || file->header.kerning_pair_count > FONT_HALO2_KERNING_PAIR_LIMIT)
		file->header.kerning_pair_count = file->header.kerning_pair_count < 0 ? 0 : FONT_HALO2_KERNING_PAIR_LIMIT;
	return file->header.version == (long)FONT_HEADER_HALO2_VERSION;
}

/* K string_next_token (font_table_startup.cpp) */
static char *fonts_halo2_next_token(
	char *string,
	char const *delimiters,
	char **next)
{
	char *end = string;
	char *token;

	if (end)
	{
		end += strspn(end, delimiters);
		if (!*end)
			end = NULL;
	}
	token = end;
	if (end)
	{
		end = strpbrk(end, delimiters);
		if (end)
			*end++ = 0;
	}
	*next = end;
	return token;
}

/* ---------- public code */

/* K fonts_initialize (@retail 0x121fc0): the table's names, a file for each
distinct one (case kept), its header loaded */
boolean fonts_halo2_initialize(
	char const *directory)
{
	char path[FONT_HALO2_PATH_SIZE];
	char text[FONT_TABLE_HALO2_TEXT_SIZE];
	char *names[FONT_TABLE_HALO2_SLOT_COUNT];
	unsigned char *table;
	long table_size;
	long slot_count = 0, file_count = 0, i;
	char *token, *next;

	fonts_halo2_dispose();
	for (i = 0; i < FONT_TABLE_HALO2_SLOT_COUNT; i++)
		fonts_halo2_globals.index_table[i] = FONT_TABLE_HALO2_UNUSED_SLOT;
	snprintf(path, sizeof(path), "%sfont_table.txt", directory);
	table = fonts_halo2_read_file(path, &table_size);
	if (!table)
		return FALSE;
	if (table_size > (long)sizeof(text) - 1)
		table_size = (long)sizeof(text) - 1;
	memcpy(text, table, (size_t)table_size);
	text[table_size] = 0;
	free(table);
	memset(names, 0, sizeof(names));
	for (token = fonts_halo2_next_token(text, "\t\n\r ", &next); token; token = fonts_halo2_next_token(next, "\t\n\r ", &next))
	{
		long matching_slot = NONE;

		if (slot_count >= FONT_TABLE_HALO2_SLOT_COUNT)
			continue;
		names[slot_count] = token;
		for (i = 0; i < slot_count; i++)
		{
			if (!strcmp(token, names[i]))
			{
				matching_slot = i;
				break;
			}
		}
		/* K: the console loads an eleventh file past the end of the
		entries; the PC port (and we) use the first font for it */
		if (matching_slot == NONE && file_count >= FONT_HALO2_MAXIMUM_COUNT)
			matching_slot = 0;
		if (matching_slot != NONE)
		{
			fonts_halo2_globals.index_table[slot_count] = fonts_halo2_globals.index_table[matching_slot];
		}
		else
		{
			struct font_file_halo2 *file = &fonts_halo2_globals.files[file_count];

			fonts_halo2_globals.index_table[slot_count] = file_count;
			snprintf(path, sizeof(path), "%s%s", directory, token);
			file->bytes = fonts_halo2_read_file(path, &file->size);
			file->loaded = file->bytes && fonts_halo2_header_load(file);
			file_count++;
		}
		slot_count++;
	}
	fonts_halo2_globals.initialized = TRUE;
	return slot_count > 0;
}

void fonts_halo2_dispose(
	void)
{
	long i;

	for (i = 0; i < FONT_HALO2_MAXIMUM_COUNT; i++)
		free(fonts_halo2_globals.files[i].bytes);
	memset(&fonts_halo2_globals, 0, sizeof(fonts_halo2_globals));
}

long fonts_halo2_file_index(
	long slot)
{
	long index;

	if (slot < 0 || slot >= FONT_TABLE_HALO2_SLOT_COUNT || !fonts_halo2_globals.initialized)
		return NONE;
	index = fonts_halo2_globals.index_table[slot];
	return index >= 0 && index < FONT_HALO2_MAXIMUM_COUNT && fonts_halo2_globals.files[index].loaded ? index : NONE;
}

/* K font_get (@retail 0x1224c0) */
struct font_header_halo2 const *fonts_halo2_header(
	long slot)
{
	long index = fonts_halo2_file_index(slot);

	return index == NONE ? NULL : &fonts_halo2_globals.files[index].header;
}

/* K font_cache_character_read_header_offset (@retail 0x140dc0), _read_header
(@retail 0x140f50) and font_character_header_verify (@retail 0x140e40) */
struct font_character_header_halo2 const *fonts_halo2_character(
	long slot,
	unsigned long character)
{
	long index = fonts_halo2_file_index(slot);
	struct font_file_halo2 const *file;
	struct font_character_header_halo2 *header = &fonts_halo2_globals.character;
	unsigned long units;
	unsigned long at;
	unsigned char const *bytes;

	if (index == NONE || character >= FONT_FILE_HALO2_CHARACTER_COUNT)
		return NULL;
	file = &fonts_halo2_globals.files[index];
	at = FONT_FILE_HALO2_CHARACTERS_OFFSET + character * 4;
	if (at + 4 > (unsigned long)file->size)
		return NULL;
	units = fonts_halo2_read_long(file->bytes + at);
	at = (units + FONT_FILE_HALO2_FIRST_CHARACTER_UNIT) << FONT_FILE_HALO2_UNIT_SHIFT;
	if (at + sizeof(*header) > (unsigned long)file->size)
		return NULL;
	bytes = file->bytes + at;
	header->advance_width = (unsigned short)fonts_halo2_read_short(bytes);
	header->pixels_size = (unsigned short)fonts_halo2_read_short(bytes + 2);
	header->width = fonts_halo2_read_short(bytes + 4);
	header->height = fonts_halo2_read_short(bytes + 6);
	header->bearing_x = fonts_halo2_read_short(bytes + 8);
	header->bearing_y = fonts_halo2_read_short(bytes + 0xA);
	header->pixels_offset = fonts_halo2_read_long(bytes + 0xC);
	/* K font_character_header_verify */
	if (header->width < 0)
		header->width = 0;
	else if (header->width > FONT_CHARACTER_HALO2_MAXIMUM_SIDE)
		header->width = FONT_CHARACTER_HALO2_MAXIMUM_SIDE;
	if (header->height < 0)
		header->height = 0;
	else if (header->height > FONT_CHARACTER_HALO2_MAXIMUM_SIDE)
		header->height = FONT_CHARACTER_HALO2_MAXIMUM_SIDE;
	if ((short)header->pixels_size <= 0)
		header->pixels_size = 1;
	else if (header->pixels_size > FONT_CHARACTER_HALO2_MAXIMUM_PIXELS_SIZE)
		header->pixels_size = FONT_CHARACTER_HALO2_MAXIMUM_PIXELS_SIZE;
	return header;
}

/* K font_cache_character_copy_pixels (@retail 0x140960): the PC's checks,
that the header's size and the decoded pixels fit */
boolean fonts_halo2_character_pixels(
	long slot,
	unsigned long character,
	unsigned short *pixels,
	long capacity)
{
	struct font_character_header_halo2 const *header = fonts_halo2_character(slot, character);
	struct font_file_halo2 const *file;
	long count;

	if (!header)
		return FALSE;
	file = &fonts_halo2_globals.files[fonts_halo2_file_index(slot)];
	if ((long)header->width * header->height > capacity ||
		(unsigned long)header->pixels_offset + header->pixels_size > (unsigned long)file->size)
		return FALSE;
	count = fonts_halo2_decode_pixels(header->pixels_size, file->bytes + header->pixels_offset, NULL);
	if (count > capacity)
		return FALSE;
	fonts_halo2_decode_pixels(header->pixels_size, file->bytes + header->pixels_offset, pixels);
	return TRUE;
}

/* K font_character_pixel: a three-bit alpha (its low bit repeated to four)
above a 12-bit color */
static unsigned short fonts_halo2_pixel(
	long alpha,
	long color)
{
	return (unsigned short)((((alpha << 1) | (alpha & 1)) << FONT_PIXELS_HALO2_ALPHA_SHIFT) | color);
}

/* K font_character_decode_pixels (@retail 0x122610): the color starts white;
a zero-length clear run brings a literal pixel (high byte first), whose
color the pixels after it take */
long fonts_halo2_decode_pixels(
	long size,
	void const *pixels,
	unsigned short *destination)
{
	/* K e_font_short_run: the run after one pixel, by the code's low bits */
	static signed char const short_runs[8] = { 0, 4, 3, 2, 5, 4, 3, 2 };
	long remaining = size;
	long count = 0;
	unsigned char const *source = (unsigned char const *)pixels;
	unsigned short *output = destination;
	long color = FONT_PIXELS_HALO2_COLOR_MASK;

	while (remaining > 0)
	{
		unsigned long code = *source;
		unsigned long type = code >> FONT_PIXELS_HALO2_TYPE_SHIFT;
		long code_bytes = 1;

		if (type == _font_pixels_halo2_two)
		{
			if (output)
			{
				*output++ = fonts_halo2_pixel((long)(code >> FONT_PIXELS_HALO2_FIRST_ALPHA_SHIFT) & FONT_PIXELS_HALO2_ALPHA_MASK, color);
				*output++ = fonts_halo2_pixel((long)code & FONT_PIXELS_HALO2_ALPHA_MASK, color);
			}
			count += 2;
		}
		else if (type == _font_pixels_halo2_one_and_run)
		{
			long kind = (long)code & 7;
			long run = short_runs[kind];
			/* 1 through 3 solid, 4 through 7 clear */
			unsigned short pixel = (unsigned short)(kind >= 1 && kind <= 3 ? color | FONT_PIXELS_HALO2_SOLID : color);
			long i;

			if (output)
				*output++ = fonts_halo2_pixel((long)(code >> FONT_PIXELS_HALO2_FIRST_ALPHA_SHIFT) & FONT_PIXELS_HALO2_ALPHA_MASK, color);
			count++;
			if (run > 0 && output)
			{
				for (i = 0; i < run; i++)
					output[i] = pixel;
				output += run;
			}
			count += run;
		}
		else
		{
			long run = (long)code & FONT_PIXELS_HALO2_RUN_MASK;

			if (run == 0 && type == _font_pixels_halo2_clear_run)
			{
				unsigned short literal = (unsigned short)((source[1] << 8) | source[2]);

				color = literal & FONT_PIXELS_HALO2_COLOR_MASK;
				if (output)
					*output++ = literal;
				count++;
				code_bytes = 3;
			}
			else
			{
				if (output)
				{
					unsigned short pixel = fonts_halo2_pixel(type == _font_pixels_halo2_clear_run ? 0 : FONT_PIXELS_HALO2_ALPHA_MASK, color);
					long i;

					for (i = 0; i < run; i++)
						output[i] = pixel;
					output += run;
				}
				count += run;
			}
		}
		remaining -= code_bytes;
		source += code_bytes;
	}
	return count;
}

/* K font_get_kerning (@retail 0x122570): pairs sorted by the first
character, then the second */
short fonts_halo2_kerning(
	struct font_header_halo2 const *header,
	unsigned long first,
	unsigned long second)
{
	long index = 0;

	if (!header || !first || !second || first > FONT_HALO2_LAST_CHARACTER_WITH_KERNING ||
		second > FONT_HALO2_LAST_CHARACTER_WITH_KERNING ||
		!(header->kerning_characters[first >> FONT_HALO2_KERNING_WORD_SHIFT] & (1UL << (first & FONT_HALO2_KERNING_BIT_MASK))))
	{
		return 0;
	}
	while (index < header->kerning_pair_count)
	{
		if (header->kerning_pairs[index].first_character >= first)
		{
			if (header->kerning_pairs[index].first_character == first)
			{
				do
				{
					if (header->kerning_pairs[index].second_character >= second)
					{
						return header->kerning_pairs[index].second_character == second ? header->kerning_pairs[index].offset : 0;
					}
					index++;
				} while (index < header->kerning_pair_count && header->kerning_pairs[index].first_character == first);
			}
			break;
		}
		index++;
	}
	return 0;
}

/* K font_table_entry_line_spacing (@retail 0x122540) */
long fonts_halo2_line_spacing(
	long slot)
{
	struct font_header_halo2 const *header = fonts_halo2_header(slot);

	return header ? header->leading_height + header->descending_height + header->ascending_height :
		FONT_HALO2_LINE_SPACING_WITHOUT_FONT;
}

#endif
