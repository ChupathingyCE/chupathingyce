/*
TEXT_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): text.
The string lists ('unic'), the globals tag's string tables, one a language,
that they select ranges of, and the font files. Halo 2's fonts are not tags:
the Xbox keeps them as files beside the maps (d:\fonts\, with a font table
naming the file of each text style) and reads their headers and characters
on demand. Their records are here with the tags' because the text system
reads both.

Kirk's notices (K/include/menus_and_screens/text/localized_string_tables.h,
font_loading.h):
	The globals tag holds a UTF-8 string table for each language. A string
	list tag selects a range of references in each table.

	Loads fonts through the font table, manages their copies on the utility
	drive and decodes character pixels. The table maps text styles to files.
	Each file supplies line heights, kerning pairs and the locations of its
	characters.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/menus_and_screens/text/localized_string_tables.h,
localized_string_table_records.h, languages.h, font_loading.h,
font_cache_characters.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __TEXT_DEFINITIONS_HALO2_H
#define __TEXT_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define UNICODE_STRING_LIST_HALO2_GROUP_TAG 0x756E6963UL /* 'unic' */

/* the game's languages (K languages.h e_language) */
enum
{
	_language_halo2_english = 0,
	_language_halo2_japanese,
	_language_halo2_german,
	_language_halo2_french,
	_language_halo2_spanish,
	_language_halo2_italian,
	_language_halo2_korean,
	_language_halo2_chinese,
	_language_halo2_portuguese,
	NUMBER_OF_LANGUAGES_HALO2
};

enum
{
	/* UTF-16 code units of a looked-up text, including the terminator (K
	k_localized_text_capacity) */
	LOCALIZED_TEXT_CAPACITY_HALO2 = 0x100,
	/* the globals tag's string tables start after its record (K
	s_string_table_globals::tables) */
	STRING_TABLES_HALO2_GLOBALS_OFFSET = 0x188
};

/* The layout of a font file (K font_loading.h). At the characters' offset
lies a table with a long for each character. It gives the position of the
character's own header in 16-byte units from 0x40400 */
enum
{
	FONT_TABLE_HALO2_SLOT_COUNT = 11, /* K k_font_table_slot_count: several slots may name the same file */
	FONT_HALO2_MAXIMUM_COUNT = 10, /* K k_maximum_font_count: distinct files */
	FONT_TABLE_HALO2_TEXT_SIZE = 0x800,
	FONT_FILE_HALO2_HEADER_OFFSET = 0x200,
	FONT_FILE_HALO2_CHARACTERS_OFFSET = 0x400,
	FONT_FILE_HALO2_UNIT_SHIFT = 4,
	FONT_FILE_HALO2_FIRST_CHARACTER_UNIT = 0x40400 >> 4,
	FONT_HALO2_KERNING_PAIR_LIMIT = 96,
	FONT_HALO2_KERNING_MASK_WORDS = 8,
	/* K font_character_header_verify: widths and heights 0 through 128
	pixels, compressed sizes 1 through 4096 bytes */
	FONT_CHARACTER_HALO2_MAXIMUM_SIDE = 128,
	FONT_CHARACTER_HALO2_MAXIMUM_PIXELS_SIZE = 4096
};

/* K font_loading.cpp k_font_header_version */
#define FONT_HEADER_HALO2_VERSION 0xF0000001UL

/* ---------- structures */

/* a string list's range of one language's table (K s_unicode_string_list's
languages) */
struct unicode_string_list_language_halo2
{
	short first;
	short count;
};
HALO2_CHECK_SIZE(struct unicode_string_list_language_halo2, 0x4);

/* A list tag ('unic') stores a range of references per language (K
s_unicode_string_list) */
struct unicode_string_list_halo2
{
	byte unknown00[0x10];
	struct unicode_string_list_language_halo2 languages[NUMBER_OF_LANGUAGES_HALO2];
};
HALO2_CHECK_OFFSET(struct unicode_string_list_halo2, languages, 0x10);
HALO2_CHECK_SIZE(struct unicode_string_list_halo2, 0x34);

/* a reference: the offset counts bytes from the start of the table's UTF-8
data (K s_string_reference) */
struct string_reference_halo2
{
	long string_handle; /* a string id */
	long offset;
};
HALO2_CHECK_SIZE(struct string_reference_halo2, 0x8);

/* The strings of one language, with separate cache offsets for the
references and the text (K s_string_table). The two pointers are the game's
once it has read the table (K string_table_load); the map stores zeros */
struct string_table_halo2
{
	XPTR(struct string_reference_halo2) references;
	XPTR(char) data;
	long count; /* number of string references */
	long data_size; /* bytes of UTF-8 text */
	long references_offset; /* byte offsets in the cache file */
	long data_offset;
	boolean loaded;
	byte unknown19[3];
};
HALO2_CHECK_OFFSET(struct string_table_halo2, count, 0x8);
HALO2_CHECK_OFFSET(struct string_table_halo2, references_offset, 0x10);
HALO2_CHECK_OFFSET(struct string_table_halo2, loaded, 0x18);
HALO2_CHECK_SIZE(struct string_table_halo2, 0x1C);

/* The offset moves the second character by this many pixels when it
follows the first (K s_kerning_pair) */
struct font_kerning_pair_halo2
{
	byte first_character;
	byte second_character;
	short offset;
};
HALO2_CHECK_SIZE(struct font_kerning_pair_halo2, 0x4);

/* The header at FONT_FILE_HALO2_HEADER_OFFSET gives the line heights in
pixels: ascending_height above the baseline, descending_height below it and
leading_height as the gap between two lines. Kerning pairs are sorted by
first character, then second. kerning_characters has a bit for each
character that starts a pair (K s_font_header) */
struct font_header_halo2
{
	long version; /* FONT_HEADER_HALO2_VERSION */
	short ascending_height;
	short descending_height;
	short leading_height;
	short horizontal_inset; /* pixels between the edge of a line and text aligned to it */
	byte unknown0c[0x20 - 0x0C];
	long kerning_pair_count;
	struct font_kerning_pair_halo2 kerning_pairs[FONT_HALO2_KERNING_PAIR_LIMIT];
	unsigned long kerning_characters[FONT_HALO2_KERNING_MASK_WORDS];
};
HALO2_CHECK_OFFSET(struct font_header_halo2, horizontal_inset, 0xA);
HALO2_CHECK_OFFSET(struct font_header_halo2, kerning_pair_count, 0x20);
HALO2_CHECK_SIZE(struct font_header_halo2, 0x1C4);

/* The header of a character in the font file (K s_font_character_header).
The loader clamps width and height to 0 through 128 pixels and the
compressed size to 1 through 4096 bytes */
struct font_character_header_halo2
{
	unsigned short advance_width; /* signed pixel advance added to bearing_x and kerning by text layout */
	unsigned short pixels_size; /* compressed bytes */
	short width;
	short height;
	/* from the pen to the left edge of the picture, and from the baseline
	up to its top edge, in pixels */
	short bearing_x;
	short bearing_y;
	unsigned long pixels_offset; /* byte offset in the font file */
};
HALO2_CHECK_OFFSET(struct font_character_header_halo2, bearing_x, 0x8);
HALO2_CHECK_OFFSET(struct font_character_header_halo2, pixels_offset, 0xC);
HALO2_CHECK_SIZE(struct font_character_header_halo2, 0x10);

#endif
