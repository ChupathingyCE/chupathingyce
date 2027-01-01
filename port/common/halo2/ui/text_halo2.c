/*
TEXT_HALO2.C

Halo 2's text layout (halo2_ui.h): the text style, a string's escapes
decoded, and the lines and characters placed, a callback for each glyph
that shows (measuring and drawing both go through it).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/text/text_layout.cpp (text_measure_add_glyph
@retail 0x13e8e0, text_measure_string @retail 0x13e9c0,
text_measure_characters @retail 0x13ea60, text_set_tab_stops
@retail 0x13eb20, text_set_color_unlimited @retail 0x13eb60, text_set_color
@retail 0x13ec70, text_set_font @retail 0x13ed90, text_set_style
@retail 0x13edb0, text_measure_line @retail 0x13ef40, text_layout_lines
@retail 0x13f0e0, text_iterator_initialize @retail 0x13f470,
text_iterator_next @retail 0x13f5a0, text_character_is_colored_icon
@retail 0x13f660, text_layout_line_characters @retail 0x13f700),
K/include/menus_and_screens/text/text_style_clear.h (text_style_clear),
K/src/base/unicode_strings.cpp (unicode_escape_character_lookup
@retail 0x13fbd0, unicode_line_break_allowed @retail 0x13fd20,
unicode_character_is_east_asian @retail 0x13fd90,
unicode_character_cannot_begin_line @retail 0x13fde0,
unicode_character_cannot_end_line @retail 0x140260).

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

#include <limits.h>
#include <string.h>

/* ---------- constants */

/* K text_layout.cpp k_maximum_text_brightness */
#define TEXT_HALO2_MAXIMUM_BRIGHTNESS 0.68f
#define TEXT_HALO2_COLOR_SCALE 255.0f
#define TEXT_HALO2_COUNT(array) (sizeof(array) / sizeof((array)[0]))
/* K text_layout.cpp: the range of a screen rectangle's coordinates */
#define TEXT_HALO2_LEAST_COORDINATE -32768.0f
#define TEXT_HALO2_GREATEST_COORDINATE 32767.0f

enum
{
	/* K text_layout.cpp: text_iterator_next's tokens */
	_text_token_halo2_end = 0,
	_text_token_halo2_newline,
	_text_token_halo2_tab,
	_text_token_halo2_justification,
	_text_token_halo2_character,

	/* K text_layout.cpp: the C0 controls aren't drawn */
	TEXT_HALO2_LAST_C0_CONTROL = 31,
	/* K text_layout.cpp: the icons' characters, and the weapons' that draw like letters */
	TEXT_HALO2_FIRST_ICON = 0xE000,
	TEXT_HALO2_LAST_ICON = 0xE3FF,
	TEXT_HALO2_FIRST_PLAIN_ICON = 0xE112, /* K _text_glyph_battle_rifle */
	TEXT_HALO2_LAST_PLAIN_ICON = 0xE12B, /* K _text_glyph_silenced_smg */
	/* K bitmap_pixels.h k_pixel32_rgb_mask */
	TEXT_HALO2_PIXEL_RGB_MASK = 0xFFFFFF
};

/* ---------- structures */

/* K box2f */
struct text_box_halo2
{
	real x0, x1, y0, y1;
};

/* K s_text_iterator */
struct text_iterator_halo2
{
	long font;
	struct font_header_halo2 const *active_font;
	unsigned long const *string;
	short index; /* the character to read next */
	short style;
	short justification; /* changed by the commands in the text */
	unsigned long character;
	unsigned long previous_character; /* for kerning, or 0 */
	boolean can_break;
	boolean check_breaks;
	long token;
	long previous_token;
	unsigned long color; /* packed, as shadow_tint is */
	unsigned long shadow_tint; /* 0 without a shadow */
};

/* K s_text_line_measurement */
struct text_line_measurement_halo2
{
	real width;
	long resume_index;
};

/* K s_text_bounds */
struct text_bounds_halo2
{
	struct short_rectangle_halo2 rectangle;
	short ascending_height;
	short descending_height;
};

/* ---------- globals */

/* K g_text_draw_state */
static struct text_style_halo2 text_halo2_draw_state;
/* K g_text_measured_bounds */
static struct text_bounds_halo2 text_halo2_measured_bounds;

/* ---------- private code: unicode_strings.cpp */

/* K unicode_escape_character_lookup (@retail 0x13fbd0): an escape after '|';
an unknown one gives the bar */
static unsigned long text_halo2_escape_lookup(
	unsigned short character,
	boolean *found)
{
	switch (character)
	{
	case '|': *found = TRUE; return '|';
	case 'l': *found = TRUE; return TEXT_HALO2_CHARACTER_LEFT;
	case 'r': *found = TRUE; return TEXT_HALO2_CHARACTER_RIGHT;
	case 'c': *found = TRUE; return TEXT_HALO2_CHARACTER_CENTER;
	case 'n': *found = TRUE; return '\r';
	case 't': *found = TRUE; return '\t';
	}
	*found = FALSE;
	return '|';
}

/* K g_unicode_white_space_ranges */
static boolean text_halo2_is_white_space(
	unsigned long character)
{
	static unsigned short const ranges[][2] =
	{
		{ 0x9, 0xD }, { 0x20, 0x20 }, { 0x85, 0x85 }, { 0xA0, 0xA0 }, { 0x1680, 0x1680 }, { 0x180E, 0x180E },
		{ 0x2000, 0x200A }, { 0x2028, 0x2028 }, { 0x2029, 0x2029 }, { 0x202F, 0x202F }, { 0x205F, 0x205F },
		{ 0x3000, 0x3000 }
	};
	/* K unicode_ranges_contain: a binary search on the low 16 bits */
	long low = 0, high = (long)TEXT_HALO2_COUNT(ranges) - 1;
	unsigned short value = (unsigned short)character;

	while (low <= high)
	{
		long mid = (low + high) / 2;

		if (value < ranges[mid][0])
			high = mid - 1;
		else if (value > ranges[mid][1])
			low = mid + 1;
		else
			return TRUE;
	}
	return FALSE;
}

/* K unicode_character_is_east_asian (@retail 0x13fd90) */
static boolean text_halo2_is_east_asian(
	unsigned long character)
{
	return (character >= 0x1100 && character <= 0x11FF) || (character >= 0x3000 && character <= 0xD7AF) ||
		(character >= 0xF900 && character <= 0xFAFF) || (character >= 0xFF00 && character <= 0xFFDC);
}

static boolean text_halo2_in_list(
	unsigned long character,
	unsigned short const *list,
	long count)
{
	long i;

	for (i = 0; i < count; i++)
	{
		if (list[i] == character)
			return TRUE;
	}
	return FALSE;
}

/* K unicode_character_cannot_begin_line (@retail 0x13fde0) */
static boolean text_halo2_cannot_begin_line(
	unsigned long character)
{
	static unsigned short const list[] =
	{
		0x21, 0x22, 0x25, 0x29, 0x2C, 0x2E, 0x3A, 0x3B, 0x3F, 0x5D, 0x7D,
		0xB0, 0xB7, 0x2013, 0x2014, 0x2019, 0x201D, 0x2022, 0x2026, 0x2027, 0x2032, 0x2033, 0x2103, 0x3001,
		0x3002, 0x3009, 0x300B, 0x300D, 0x300F, 0x3011, 0x3015, 0x301E,
		0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E, 0x30A1, 0x30A3, 0x30A5,
		0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, 0x30FC,
		0xFE30, 0xFE50, 0xFE51, 0xFE52, 0xFE54, 0xFE55, 0xFE56, 0xFE57, 0xFE5A, 0xFE5C, 0xFE5E, 0xFF01, 0xFF05,
		0xFF09, 0xFF0C, 0xFF0E, 0xFF1A, 0xFF1B, 0xFF1F, 0xFF3D, 0xFF5D, 0xFF61, 0xFF64, 0xFF70, 0xFF9E, 0xFF9F,
		0xFFE0
	};

	return text_halo2_in_list(character, list, (long)TEXT_HALO2_COUNT(list));
}

/* K unicode_character_cannot_end_line (@retail 0x140260) */
static boolean text_halo2_cannot_end_line(
	unsigned long character)
{
	static unsigned short const list[] =
	{
		0x22, 0x24, 0x28, 0x5B, 0x5C, 0x7B,
		0x2018, 0x201C, 0x2035, 0x3008, 0x300A, 0x300C, 0x300E, 0x3010, 0x3014, 0x301D,
		0xFE59, 0xFE5B, 0xFE5D, 0xFF04, 0xFF08, 0xFF3B, 0xFF5B, 0xFFE1, 0xFFE5, 0xFFE6
	};

	return text_halo2_in_list(character, list, (long)TEXT_HALO2_COUNT(list));
}

/* K unicode_line_break_allowed (@retail 0x13fd20) */
static boolean text_halo2_line_break_allowed(
	unsigned long previous,
	unsigned long character)
{
	if (!previous)
		return FALSE;
	return (text_halo2_is_white_space(previous) || text_halo2_is_east_asian(previous) ||
		text_halo2_is_east_asian(character)) && !text_halo2_cannot_begin_line(character) &&
		!text_halo2_cannot_end_line(previous);
}

/* ---------- private code: text_layout.cpp */

/* K alpha_rgb_to_pixel32: alpha, red, green, blue from the top byte */
static unsigned long text_halo2_pack(
	real alpha,
	real const *rgb)
{
	unsigned long pixel = (unsigned long)(long)(alpha * TEXT_HALO2_COLOR_SCALE);

	pixel = (pixel << 8) | (unsigned long)(long)(rgb[0] * TEXT_HALO2_COLOR_SCALE);
	pixel = (pixel << 8) | (unsigned long)(long)(rgb[1] * TEXT_HALO2_COLOR_SCALE);
	pixel = (pixel << 8) | (unsigned long)(long)(rgb[2] * TEXT_HALO2_COLOR_SCALE);
	return pixel & 0xFFFFFFFFUL;
}

/* K text_iterator_initialize (@retail 0x13f470) */
static boolean text_halo2_iterator_initialize(
	struct text_iterator_halo2 *iterator,
	long font,
	short justification,
	unsigned long const *string,
	short style,
	real const *color,
	boolean shadow,
	real const *shadow_color)
{
	memset(iterator, 0, sizeof(*iterator));
	iterator->string = string;
	iterator->style = style;
	iterator->justification = justification;
	iterator->font = font;
	iterator->check_breaks = (text_halo2_draw_state.flags & TEXT_HALO2_WRAPS_FLAG) != 0;
	iterator->color = text_halo2_pack(color[0], color + 1);
	if (shadow)
		iterator->shadow_tint = text_halo2_pack(shadow_color[0] > color[0] ? color[0] : shadow_color[0], shadow_color + 1);
	iterator->active_font = fonts_halo2_header(font);
	return iterator->active_font != NULL;
}

static boolean text_halo2_iterator_begin(
	struct text_iterator_halo2 *iterator,
	unsigned long const *string)
{
	return text_halo2_iterator_initialize(iterator, text_halo2_draw_state.font, (short)text_halo2_draw_state.justification,
		string, (short)text_halo2_draw_state.style, text_halo2_draw_state.color, text_halo2_draw_state.shadow,
		text_halo2_draw_state.shadow_color);
}

/* K text_iterator_next (@retail 0x13f5a0): line feeds skipped */
static void text_halo2_iterator_next(
	struct text_iterator_halo2 *iterator)
{
	unsigned long character;
	long token;

	do
	{
		character = iterator->string[iterator->index++];
		switch (character)
		{
		case 0:
			token = _text_token_halo2_end;
			break;
		case '\t':
			token = _text_token_halo2_tab;
			break;
		case '\n':
			token = NONE;
			break;
		case '\r':
			token = _text_token_halo2_newline;
			break;
		case TEXT_HALO2_CHARACTER_LEFT:
			iterator->justification = _text_justification_halo2_left;
			token = _text_token_halo2_justification;
			break;
		case TEXT_HALO2_CHARACTER_RIGHT:
			iterator->justification = _text_justification_halo2_right;
			token = _text_token_halo2_justification;
			break;
		case TEXT_HALO2_CHARACTER_CENTER:
			iterator->justification = _text_justification_halo2_center;
			token = _text_token_halo2_justification;
			break;
		default:
			iterator->can_break = iterator->check_breaks ? text_halo2_line_break_allowed(iterator->character, character) : FALSE;
			token = _text_token_halo2_character;
			break;
		}
	} while (token == NONE);
	/* K: the character before counts for kerning only if the token two
	steps back was a character too */
	iterator->previous_character = iterator->previous_token != _text_token_halo2_character ? 0 : iterator->character;
	iterator->character = character;
	iterator->previous_token = iterator->token;
	iterator->token = token;
}

/* K text_measure_line (@retail 0x13ef40) */
static struct text_line_measurement_halo2 text_halo2_measure_line(
	struct text_iterator_halo2 *iterator,
	real const *position,
	struct text_box_halo2 const *bounds,
	real scale)
{
	struct text_line_measurement_halo2 result;
	long resume_index = 0;
	real width = 0.0f;
	long break_index = 0;
	long glyph_count = 0;
	real break_width = 0.0f;
	boolean done = FALSE;

	do
	{
		boolean saved_break_selected = FALSE;

		text_halo2_iterator_next(iterator);
		if (iterator->token == _text_token_halo2_character)
		{
			struct font_character_header_halo2 const *header = fonts_halo2_character(iterator->font, iterator->character);

			if (header)
			{
				real kerning = fonts_halo2_kerning(iterator->active_font, iterator->previous_character, iterator->character) * scale;
				real bearing_x = header->bearing_x * scale;
				real advance = (short)header->advance_width * scale;

				if (iterator->can_break)
				{
					break_index = resume_index;
					break_width = width;
				}
				/* the first glyph always fits */
				if (!(bounds->x1 > position[0] + advance + bearing_x + kerning + width) && glyph_count)
				{
					if (text_halo2_draw_state.flags & TEXT_HALO2_WRAPS_FLAG)
					{
						if (break_index > 0)
						{
							resume_index = break_index;
							width = break_width;
							saved_break_selected = TRUE;
						}
						done = TRUE;
					}
				}
				else
				{
					width = advance + bearing_x + kerning + width;
					glyph_count++;
				}
			}
		}
		else
		{
			done = TRUE;
		}
		if (!saved_break_selected)
			resume_index = iterator->index;
	} while (!done);
	result.width = width;
	result.resume_index = resume_index;
	return result;
}

/* K text_layout_line_characters (@retail 0x13f700) */
static void text_halo2_layout_line_characters(
	struct text_box_halo2 const *bounds,
	struct text_box_halo2 const *clip,
	short first,
	text_halo2_glyph_callback callback,
	void *context,
	real *position,
	unsigned long color,
	unsigned long shadow,
	unsigned long const *text,
	short end_index,
	real scale)
{
	real left = TEXT_HALO2_LEAST_COORDINATE;
	real top = TEXT_HALO2_LEAST_COORDINATE;
	real right = TEXT_HALO2_GREATEST_COORDINATE;
	real bottom = TEXT_HALO2_GREATEST_COORDINATE;
	struct text_iterator_halo2 iterator;

	if (bounds)
	{
		if (bounds->x0 > left)
			left = bounds->x0;
		if (bounds->x1 < right)
			right = bounds->x1;
		if (bounds->y0 > top)
			top = bounds->y0;
		if (bounds->y1 < bottom)
			bottom = bounds->y1;
	}
	if (clip)
	{
		if (clip->x0 > left)
			left = clip->x0;
		if (clip->x1 < right)
			right = clip->x1;
		if (clip->y0 > top)
			top = clip->y0;
		if (clip->y1 < bottom)
			bottom = clip->y1;
	}
	if (!(right > left && bottom > top) || !text_halo2_iterator_begin(&iterator, text))
		return;
	iterator.index = first;
	while (iterator.index < end_index)
	{
		struct font_character_header_halo2 const *header;

		text_halo2_iterator_next(&iterator);
		if (!iterator.character)
			break;
		if (iterator.token != _text_token_halo2_character || ((long)iterator.character >= 0 &&
			(long)iterator.character <= TEXT_HALO2_LAST_C0_CONTROL))
		{
			continue;
		}
		header = fonts_halo2_character(iterator.font, iterator.character);
		if (header)
		{
			real source_x = 0.0f;
			real source_y = 0.0f;
			real width = header->width;
			real height = header->height;
			real kerning = fonts_halo2_kerning(iterator.active_font, iterator.previous_character, iterator.character) * scale;
			real bearing_x = header->bearing_x * scale;
			real advance = (short)header->advance_width * scale;
			real x = position[0] + bearing_x + kerning;
			real y = position[1] - header->bearing_y * scale;

			/* K: clipped unscaled, as the original */
			if (x + width > right)
				width = right - x;
			if (x < left)
			{
				source_x = left - x;
				x = left;
				width -= source_x;
			}
			if (y + height > bottom)
				height = bottom - y;
			if (y < top)
			{
				source_y = top - y;
				y = top;
				height -= source_y;
			}
			if (width > 0.0f && height > 0.0f)
			{
				unsigned long pixel = color;

				/* an icon of its own colors drawn white with the text's alpha */
				if (text_halo2_character_is_colored_icon(iterator.character))
					pixel |= TEXT_HALO2_PIXEL_RGB_MASK;
				callback(context, iterator.font, iterator.character, pixel, shadow, x, y, source_x, source_y, width, height,
					scale);
			}
			/* even a glyph clipped away moves the pen */
			position[0] = advance + position[0] + bearing_x + kerning;
		}
	}
}

/* K text_measure_add_glyph (@retail 0x13e8e0) */
static void text_halo2_measure_add_glyph(
	void *context,
	long font,
	unsigned long character,
	unsigned long color,
	unsigned long shadow,
	real x,
	real y,
	real source_x,
	real source_y,
	real width,
	real height,
	real scale)
{
	struct font_header_halo2 const *header = fonts_halo2_header(font);
	real right = x + width * scale + 1.0f;
	real bottom = y + height * scale + 1.0f;

	(void)context;
	(void)character;
	(void)color;
	(void)shadow;
	(void)source_x;
	(void)source_y;
	if (text_halo2_measured_bounds.rectangle.left > x)
		text_halo2_measured_bounds.rectangle.left = (short)x;
	if (text_halo2_measured_bounds.rectangle.top > y)
		text_halo2_measured_bounds.rectangle.top = (short)y;
	if (right > text_halo2_measured_bounds.rectangle.right)
		text_halo2_measured_bounds.rectangle.right = (short)right;
	if (bottom > text_halo2_measured_bounds.rectangle.bottom)
		text_halo2_measured_bounds.rectangle.bottom = (short)bottom;
	if (header)
	{
		text_halo2_measured_bounds.ascending_height = header->ascending_height;
		text_halo2_measured_bounds.descending_height = header->descending_height;
	}
}

/* ---------- public code */

struct text_style_halo2 *text_halo2_style(
	void)
{
	return &text_halo2_draw_state;
}

/* K text_style_reset (@retail 0x13e8a0), text_style_clear */
void text_halo2_style_reset(
	void)
{
	static real const white[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

	memset(&text_halo2_draw_state, 0, sizeof(text_halo2_draw_state));
	text_halo2_draw_state.justification = _text_justification_halo2_left;
	text_halo2_set_color(white);
}

/* K text_set_color_unlimited (@retail 0x13eb60): each channel clamped to 0
through 1 */
void text_halo2_set_color_unlimited(
	real const *color)
{
	long i;

	for (i = 0; i < 4; i++)
	{
		real value = color[i];

		text_halo2_draw_state.color[i] = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
	}
}

/* K text_set_color (@retail 0x13ec70): a color brighter than text may be in
all of red, green and blue is scaled down until its darkest is 0.68 */
void text_halo2_set_color(
	real const *color)
{
	real limited[4];

	memcpy(limited, color, sizeof(limited));
	if (limited[1] > TEXT_HALO2_MAXIMUM_BRIGHTNESS && limited[2] > TEXT_HALO2_MAXIMUM_BRIGHTNESS &&
		limited[3] > TEXT_HALO2_MAXIMUM_BRIGHTNESS)
	{
		real minimum = limited[2] > limited[3] ? limited[3] : limited[2];
		real scale;

		minimum = limited[1] > minimum ? minimum : limited[1];
		if (TEXT_HALO2_MAXIMUM_BRIGHTNESS > minimum)
			minimum = TEXT_HALO2_MAXIMUM_BRIGHTNESS;
		else if (minimum > 1.0f)
			minimum = 1.0f;
		scale = TEXT_HALO2_MAXIMUM_BRIGHTNESS / minimum;
		limited[1] *= scale;
		limited[2] *= scale;
		limited[3] *= scale;
	}
	text_halo2_set_color_unlimited(limited);
}

/* K text_set_font (@retail 0x13ed90) */
void text_halo2_set_font(
	long font)
{
	text_halo2_draw_state.font = font;
}

/* K text_set_style (@retail 0x13edb0) */
void text_halo2_set_style(
	long font,
	long style,
	long justification,
	unsigned long flags,
	real const *color,
	real const *shadow_color)
{
	text_halo2_draw_state.font = font;
	text_halo2_set_color(color);
	if (shadow_color)
	{
		text_halo2_draw_state.shadow = TRUE;
		memcpy(text_halo2_draw_state.shadow_color, shadow_color, sizeof(text_halo2_draw_state.shadow_color));
	}
	else
	{
		text_halo2_draw_state.shadow = FALSE;
	}
	text_halo2_draw_state.style = style;
	text_halo2_draw_state.justification = justification;
	text_halo2_draw_state.flags = flags;
}

/* K text_set_tab_stops (@retail 0x13eb20) */
void text_halo2_set_tab_stops(
	short const *tab_stops,
	short count)
{
	text_halo2_draw_state.tab_stop_count = count > TEXT_HALO2_MAXIMUM_TAB_STOPS ? TEXT_HALO2_MAXIMUM_TAB_STOPS : count;
	if (text_halo2_draw_state.tab_stop_count > 0)
		memcpy(text_halo2_draw_state.tab_stops, tab_stops, (size_t)text_halo2_draw_state.tab_stop_count * sizeof(short));
}

/* K unicode_string_to_characters (text_layout.cpp) */
void text_halo2_decode(
	long maximum_count,
	unsigned short const *source,
	unsigned long *destination)
{
	while (maximum_count > 0)
	{
		unsigned long character;
		unsigned short const *next = source + 1;

		if (maximum_count == 1)
		{
			*destination = 0;
			break;
		}
		if (*source == '|')
		{
			boolean found = FALSE;

			character = text_halo2_escape_lookup(*next, &found);
			if (found)
				next++;
		}
		else
		{
			character = *source;
		}
		source = next;
		*destination = character;
		if (!character)
			break;
		destination++;
		maximum_count--;
	}
}

/* K text_character_is_colored_icon (@retail 0x13f660) */
boolean text_halo2_character_is_colored_icon(
	unsigned long character)
{
	switch (character)
	{
	case 0xE000: case 0xE001: case 0xE002: case 0xE004: case 0xE008:
	case 0xE106: case 0xE107: case 0xE108: case 0xE109: case 0xE10A: case 0xE10B: case 0xE10C: case 0xE10D:
	case 0xE10E: case 0xE10F: case 0xE110: case 0xE111:
	case 0xE12C: case 0xE12D: case 0xE12E: case 0xE12F: case 0xE130: case 0xE131:
		return FALSE;
	}
	if (character >= TEXT_HALO2_FIRST_PLAIN_ICON && character <= TEXT_HALO2_LAST_PLAIN_ICON)
		return FALSE;
	return character >= TEXT_HALO2_FIRST_ICON && character <= TEXT_HALO2_LAST_ICON;
}

/* K text_layout_lines (@retail 0x13f0e0): a row between two carriage
returns, tabs dividing it into columns, each column wrapped on its own */
void text_halo2_layout_lines(
	text_halo2_glyph_callback callback,
	void *context,
	struct short_rectangle_halo2 const *bounds,
	short *end_position,
	struct short_rectangle_halo2 const *clip,
	short line_gap,
	real scale,
	unsigned long const *text)
{
	long column = 0;
	long row_start = 0;
	long most_wraps = 0;
	long column_wraps = 0;
	real position[2];
	struct text_iterator_halo2 iterator;

	position[0] = (real)bounds->left;
	position[1] = (real)bounds->top;
	if (text_halo2_iterator_begin(&iterator, text))
	{
		do
		{
			long first = iterator.index;
			long justification = iterator.justification;
			struct text_box_halo2 line_bounds;
			struct font_header_halo2 const *header;
			struct text_line_measurement_halo2 measured;
			long line_height, ascent;

			line_bounds.x0 = (real)bounds->left;
			line_bounds.x1 = (real)bounds->right;
			line_bounds.y0 = (real)bounds->top;
			line_bounds.y1 = (real)bounds->bottom;
			if (text_halo2_draw_state.tab_stop_count > 0)
			{
				if ((short)column != 0)
					line_bounds.x0 = text_halo2_draw_state.tab_stops[(short)column - 1] * scale;
				else if ((short)row_start != 0)
					line_bounds.x0 += text_halo2_draw_state.hanging_indent * scale;
				else
					line_bounds.x0 += text_halo2_draw_state.first_line_indent * scale;
				if ((short)column < text_halo2_draw_state.tab_stop_count)
					line_bounds.x1 = text_halo2_draw_state.tab_stops[(short)column] * scale;
			}
			else if ((short)row_start != 0)
			{
				line_bounds.x0 += text_halo2_draw_state.hanging_indent * scale;
			}
			else
			{
				line_bounds.x0 += text_halo2_draw_state.first_line_indent * scale;
			}
			header = iterator.active_font;
			position[0] = header->horizontal_inset * scale + line_bounds.x0;
			line_height = header->descending_height + line_gap;
			line_height += header->leading_height;
			ascent = header->ascending_height;
			line_height += ascent;
			position[1] = (ascent + line_height * ((short)column_wraps + (short)row_start)) * scale + line_bounds.y0;
			measured = text_halo2_measure_line(&iterator, position, &line_bounds, scale);
			header = iterator.active_font;
			switch (justification)
			{
			case _text_justification_halo2_right:
				/* K: only the left inset scales, as the original */
				position[0] = line_bounds.x1 - line_bounds.x0 + line_bounds.x0 - measured.width - header->horizontal_inset;
				break;
			case _text_justification_halo2_center:
				position[0] = (line_bounds.x1 - line_bounds.x0 - measured.width) * 0.5f + line_bounds.x0;
				break;
			}
			if (line_bounds.y1 > position[1])
			{
				struct text_box_halo2 clip_bounds;

				if (clip)
				{
					clip_bounds.x0 = clip->left;
					clip_bounds.x1 = clip->right;
					clip_bounds.y0 = clip->top;
					clip_bounds.y1 = clip->bottom;
				}
				text_halo2_layout_line_characters(&line_bounds, clip ? &clip_bounds : NULL, (short)first, callback, context,
					position, iterator.color, iterator.shadow_tint, text, (short)measured.resume_index, scale);
			}
			iterator.index = (short)measured.resume_index;
			switch (iterator.token)
			{
			case _text_token_halo2_character:
				column_wraps++;
				if ((short)column_wraps > (short)most_wraps)
					most_wraps = column_wraps;
				break;
			case _text_token_halo2_tab:
				if ((short)column < text_halo2_draw_state.tab_stop_count)
				{
					column++;
					column_wraps = 0;
				}
				break;
			case _text_token_halo2_newline:
				column = 0;
				row_start += most_wraps + 1;
				most_wraps = 0;
				column_wraps = 0;
				break;
			case _text_token_halo2_justification:
				column_wraps = 0;
				break;
			}
		} while (iterator.token != _text_token_halo2_end);
	}
	if (end_position)
	{
		end_position[0] = (short)position[0];
		end_position[1] = (short)position[1];
	}
}

/* K text_measure_string (@retail 0x13e9c0), text_measure_characters
(@retail 0x13ea60) */
void text_halo2_measure_string(
	unsigned short const *text,
	struct short_rectangle_halo2 const *bounds,
	struct short_rectangle_halo2 *ink_bounds,
	struct short_rectangle_halo2 *cursor_bounds,
	real scale)
{
	static unsigned long characters[TEXT_HALO2_CHARACTER_CAPACITY];
	struct font_header_halo2 const *header = fonts_halo2_header(text_halo2_draw_state.font);
	short position[2];

	text_halo2_decode(TEXT_HALO2_CHARACTER_CAPACITY, text, characters);
	text_halo2_measured_bounds.rectangle.top = SHRT_MAX;
	text_halo2_measured_bounds.rectangle.left = SHRT_MAX;
	text_halo2_measured_bounds.rectangle.bottom = SHRT_MIN;
	text_halo2_measured_bounds.rectangle.right = SHRT_MIN;
	if (header)
	{
		text_halo2_measured_bounds.ascending_height = header->ascending_height;
		text_halo2_measured_bounds.descending_height = header->descending_height;
	}
	text_halo2_layout_lines(text_halo2_measure_add_glyph, NULL, bounds, position, NULL, 0, scale, characters);
	cursor_bounds->left = position[0];
	cursor_bounds->right = position[0] + 1;
	cursor_bounds->top = position[1] - text_halo2_measured_bounds.ascending_height;
	cursor_bounds->bottom = position[1] + text_halo2_measured_bounds.descending_height;
	*ink_bounds = text_halo2_measured_bounds.rectangle;
}

#endif
