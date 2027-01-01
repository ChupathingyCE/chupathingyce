/*
HUD_HALO2.C

Halo 2's HUD over the player's view (halo2_ui.h): the local player's
unit layout and its weapon's layout, each widget drawn while its
conditions hold, its bitmap at its anchor and its numbers in the HUD font.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/hud/new_hud_state_and_layouts.cpp
(new_hud_build_condition_masks @retail 0x13a050, new_hud_widget_get_inputs
@retail 0x13ad48, new_hud_widget_conditions_met @retail 0x13ac87,
new_hud_layout_draw @retail 0x13a532),
K/src/menus_and_screens/hud/new_hud_bitmap_and_sound.cpp
(new_hud_get_widget_bitmap @retail 0x22ae21),
K/src/menus_and_screens/hud/new_hud_bitmap_drawing.cpp
(new_hud_draw_bitmap_widget @retail 0x22aff1),
K/src/menus_and_screens/hud/new_hud_anchors.cpp
(new_hud_get_anchor_position @retail 0x1396c7),
K/src/menus_and_screens/hud/new_hud_widget_layout.cpp
(new_hud_prepare_widget_text @retail 0x22a871, new_hud_font_from_selector
@retail 0x22a85b),
K/src/menus_and_screens/hud/interface_bitmap_quad.cpp
(interface_render_textured_widget @retail 0x22a664).

Not yet (README.md): the widgets' own shaders (so no meter fill, flash or
player colors: every bitmap draws whole, in its own colors), the widget
transforms, overlays, the motion tracker's blips, the score layout, the
HUD's fade, and the weapon's rounds (the native weapon has no magazine
state yet: the numbers are the definition's starting rounds).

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
#include "../render/render_definitions_halo2.h"
#include "../render/halo2_render.h"
#include "cache/cache_files_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "game/players_halo2.h"
#include "halo2_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

/* K k_hud_first_font, k_hud_second_font: the font table's slots a text
widget's selector 0 and 1 name (handel_gothic-11's slot 2 and conduit-12's
slot 1; K font_table.txt) */
#define HUD_HALO2_FIRST_FONT 2
#define HUD_HALO2_SECOND_FONT 1

/* the bitmap group (as bitmaps_halo2.c names it) */
#define HUD_HALO2_BITMAP_GROUP_TAG 0x6269746DUL /* 'bitm' */

/* K _hud_function_widget_input_0 (string_handles.h), the first of four */
#define HUD_HALO2_WIDGET_INPUT_0_STRING 0x0A0005CFL

enum
{
	/* K e_hud_weapon_role */
	_hud_weapon_halo2_none = NONE,
	_hud_weapon_halo2_primary = 0,
	_hud_weapon_halo2_secondary,
	_hud_weapon_halo2_stowed,
	_hud_weapon_halo2_vehicle
};

/* ---------- definitions */

/* K s_bitmap_sprite (bitmap_sequences.h): a part of one of the tag's
bitmaps */
struct bitmap_sprite_halo2
{
	short bitmap_index;
	byte unknown02[0x6];
	real bounds[4]; /* x0, x1, y0, y1, in parts of the bitmap */
	real pivot[2];
};
HALO2_CHECK_SIZE(struct bitmap_sprite_halo2, 0x20);

/* K s_bitmap_sequence (bitmap_sequences.h): a numbered group of frames,
whole bitmaps from first_bitmap or sprites */
struct bitmap_sequence_halo2
{
	byte unknown00[0x20];
	short first_bitmap;
	short bitmap_count;
	byte unknown24[0x10];
	struct tag_block_halo2 sprites; /* bitmap_sprite_halo2 */
};
HALO2_CHECK_OFFSET(struct bitmap_sequence_halo2, first_bitmap, 0x20);
HALO2_CHECK_OFFSET(struct bitmap_sequence_halo2, sprites, 0x34);
HALO2_CHECK_SIZE(struct bitmap_sequence_halo2, 0x3C);

/* the parts of K s_hud_weapon_record the widgets read */
struct hud_weapon_halo2
{
	long definition_index;
	long layout_index;
	short loaded_round_count;
	short reserve_round_count;
	short magazine_capacity;
	short reserve_capacity;
	real battery_used_fraction;
};

/* the parts of K s_hud_player_status the widgets read */
struct hud_status_halo2
{
	long unit_index;
	long unit_layout_index;
	real shield_vitality;
	real body_vitality;
	short selected_grenade_type;
	short grenade_counts[2];
	boolean has_shields;
	boolean has_motion_sensor;
	boolean has_weapon;
	struct hud_weapon_halo2 primary_weapon;
};

/* ---------- globals */

static struct
{
	long width;
	long height;
	long widgets_drawn;
	long widgets_waiting;
} hud_halo2_globals;

/* ---------- private code */

static boolean hud_halo2_tag_is(
	long tag_index,
	unsigned long group_tag)
{
	return tag_index != NONE && cache_files_halo2_tag_is_group(tag_index, group_tag);
}

/* (ours) the local player's status, as far as the native game keeps it
(K hud_player_status_build) */
static boolean hud_halo2_status_build(
	struct hud_status_halo2 *status)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct player_control_halo2_globals *control = player_control_halo2_globals();
	struct object_halo2 *object;
	struct unit_halo2 *unit;
	struct unit_definition_halo2 const *unit_definition;
	struct tag_reference_halo2 const *layout;
	long weapon_index;

	memset(status, 0, sizeof(*status));
	status->unit_index = NONE;
	status->unit_layout_index = NONE;
	status->primary_weapon.layout_index = NONE;
	status->selected_grenade_type = NONE;
	/* the first local user's player (K players_by_user), else its control's
	unit */
	if (globals && globals->players_by_user[0] != NONE)
	{
		struct player_halo2 *player = player_halo2_get(globals->players_by_user[0]);
		if (player)
			status->unit_index = player->unit_index;
	}
	if (status->unit_index == NONE && control)
		status->unit_index = control->entries[0].unit_index;
	if (status->unit_index == NONE)
		return FALSE;
	object = object_halo2_get(status->unit_index);
	unit = unit_halo2_get(status->unit_index);
	if (!object || !unit)
		return FALSE;
	unit_definition = (struct unit_definition_halo2 const *)cache_files_halo2_tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG,
		object->definition_index);
	if (!unit_definition)
		return FALSE;
	/* K: the seat's layout first, else the unit's first */
	layout = TAG_BLOCK_HALO2_GET(&unit_definition->unit.new_hud_interfaces, 0, struct tag_reference_halo2 const);
	if (layout && hud_halo2_tag_is(layout->index, NEW_HUD_DEFINITION_HALO2_GROUP_TAG))
		status->unit_layout_index = layout->index;
	status->shield_vitality = object->shield_vitality;
	status->body_vitality = object->body_vitality;
	status->has_shields = object->maximum_shield_vitality > 0.0f;
	/* (ours) the native objects don't take their vitality yet (objects_halo2.c
	object_halo2_new): a unit with none reads as a full shield and body */
	if (object->maximum_shield_vitality <= 0.0f && object->maximum_body_vitality <= 0.0f)
	{
		status->shield_vitality = 1.0f;
		status->body_vitality = 1.0f;
		status->has_shields = TRUE;
	}
	/* (ours) every multiplayer biped has the motion sensor */
	status->has_motion_sensor = TRUE;
	status->selected_grenade_type = unit->current_grenade_index;
	status->grenade_counts[0] = unit->grenade_counts[0];
	status->grenade_counts[1] = unit->grenade_counts[1];

	weapon_index = unit_halo2_current_weapon(status->unit_index);
	if (weapon_index != NONE)
	{
		struct object_halo2 *weapon = object_halo2_get(weapon_index);
		struct weapon_definition_halo2 const *definition = weapon ?
			(struct weapon_definition_halo2 const *)cache_files_halo2_tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG,
				weapon->definition_index) : NULL;
		if (definition)
		{
			struct weapon_magazine_definition_halo2 const *magazine =
				TAG_BLOCK_HALO2_GET(&definition->magazines, 0, struct weapon_magazine_definition_halo2 const);
			status->has_weapon = TRUE;
			status->primary_weapon.definition_index = weapon->definition_index;
			if (hud_halo2_tag_is(definition->hud_layout_index, NEW_HUD_DEFINITION_HALO2_GROUP_TAG))
				status->primary_weapon.layout_index = definition->hud_layout_index;
			if (magazine)
			{
				/* (ours) the starting rounds: no magazine state yet */
				status->primary_weapon.magazine_capacity = magazine->rounds_loaded_maximum;
				status->primary_weapon.reserve_capacity = magazine->rounds_unloaded_maximum;
				status->primary_weapon.loaded_round_count = magazine->rounds_loaded_maximum;
				status->primary_weapon.reserve_round_count =
					(short)(magazine->initial_rounds - magazine->rounds_loaded_maximum);
				if (status->primary_weapon.reserve_round_count < 0)
					status->primary_weapon.reserve_round_count = 0;
			}
		}
	}
	return TRUE;
}

/* K new_hud_build_condition_masks (@retail 0x13a050) */
static void hud_halo2_build_condition_masks(
	struct hud_status_halo2 const *status,
	long weapon_role,
	struct hud_weapon_halo2 const **weapon_out,
	unsigned short masks[NUMBER_OF_HUD_CONDITION_MASKS_HALO2])
{
	struct hud_weapon_halo2 const *weapon = weapon_role == _hud_weapon_halo2_primary ? &status->primary_weapon : NULL;
	unsigned short unit_conditions = FLAG(_hud_unit_halo2_always_bit);
	unsigned short weapon_conditions = 0;
	unsigned short game_conditions = 0;

	if (status->selected_grenade_type == NONE)
		unit_conditions |= FLAG(_hud_unit_halo2_no_grenade_type_bit);
	if (status->selected_grenade_type == 0)
		unit_conditions |= FLAG(_hud_unit_halo2_first_grenade_type_bit);
	if (status->selected_grenade_type == 1)
		unit_conditions |= FLAG(_hud_unit_halo2_second_grenade_type_bit);
	if (status->has_weapon)
		unit_conditions |= FLAG(_hud_unit_halo2_holds_one_weapon_bit);
	/* (ours) no zoom yet */
	unit_conditions |= FLAG(_hud_unit_halo2_not_zoomed_bit);
	if (status->has_motion_sensor)
		unit_conditions |= FLAG(_hud_unit_halo2_has_motion_sensor_bit);
	if (status->has_shields)
		unit_conditions |= FLAG(_hud_unit_halo2_has_shields_bit);

	if (weapon_role == _hud_weapon_halo2_primary)
		weapon_conditions |= FLAG(_hud_weapon_halo2_is_primary_bit);
	if (weapon)
	{
		if (weapon->magazine_capacity && !weapon->loaded_round_count && weapon->reserve_capacity &&
			!weapon->reserve_round_count)
		{
			weapon_conditions |= FLAG(_hud_weapon_halo2_depleted_bit);
		}
		if (weapon->battery_used_fraction >= 1.0f)
			weapon_conditions |= FLAG(_hud_weapon_halo2_depleted_bit);
	}

	/* (ours) a multiplayer game without teams, a timer or a rival */
	game_conditions |= FLAG(_hud_game_halo2_free_for_all_bit);
	game_conditions |= FLAG(_hud_game_halo2_not_leading_bit);
	game_conditions |= FLAG(_hud_game_halo2_no_timer_bit);
	game_conditions |= FLAG(_hud_game_halo2_no_rival_bit);

	*weapon_out = weapon;
	masks[_hud_conditions_halo2_unit] = unit_conditions;
	masks[_hud_conditions_halo2_target] = 0;
	masks[_hud_conditions_halo2_weapon] = weapon_conditions;
	masks[_hud_conditions_halo2_game] = game_conditions;
}

/* K new_hud_widget_conditions_met (@retail 0x13ac87) */
static boolean hud_halo2_widget_conditions_met(
	struct hud_condition_masks_halo2 const *conditions,
	unsigned short const masks[NUMBER_OF_HUD_CONDITION_MASKS_HALO2],
	struct hud_weapon_halo2 const *weapon)
{
	unsigned short wanted[NUMBER_OF_HUD_CONDITION_MASKS_HALO2];
	long i;

	memcpy(wanted, masks, sizeof(wanted));
	if (weapon)
	{
		unsigned short *bits = &wanted[_hud_conditions_halo2_weapon];
		if ((real)conditions->battery_used_limit > weapon->battery_used_fraction)
			*bits |= FLAG(_hud_weapon_halo2_battery_used_below_limit_bit);
		else
			*bits &= ~FLAG(_hud_weapon_halo2_battery_used_below_limit_bit);
		if (weapon->loaded_round_count < conditions->loaded_round_limit)
			*bits |= FLAG(_hud_weapon_halo2_loaded_below_limit_bit);
		else
			*bits &= ~FLAG(_hud_weapon_halo2_loaded_below_limit_bit);
		if (weapon->reserve_round_count < conditions->reserve_round_limit)
			*bits |= FLAG(_hud_weapon_halo2_reserve_below_limit_bit);
		else
			*bits &= ~FLAG(_hud_weapon_halo2_reserve_below_limit_bit);
	}
	for (i = 0; i < NUMBER_OF_HUD_CONDITION_MASKS_HALO2; i++)
	{
		if (conditions->required[i] & wanted[i])
			break;
	}
	if (i == NUMBER_OF_HUD_CONDITION_MASKS_HALO2)
		return FALSE;
	for (i = 0; i < NUMBER_OF_HUD_CONDITION_MASKS_HALO2; i++)
	{
		if (conditions->excluded[i] & wanted[i])
			return FALSE;
	}
	return TRUE;
}

/* K new_hud_widget_get_inputs (@retail 0x13ad48), the inputs the native
game has */
static void hud_halo2_widget_get_inputs(
	unsigned char const *selectors,
	real *values,
	struct hud_status_halo2 const *status,
	struct hud_weapon_halo2 const *weapon)
{
	long i;

	for (i = 0; i < HUD_WIDGET_INPUT_COUNT_HALO2; i++)
	{
		real value = 0.0f;
		switch (selectors[i])
		{
		case _hud_input_halo2_one:
		case _hud_input_halo2_opacity:
			value = 1.0f;
			break;
		case _hud_input_halo2_shield:
			value = status->shield_vitality;
			break;
		case _hud_input_halo2_body:
			value = status->body_vitality;
			break;
		case _hud_input_halo2_no_selected_grenades:
			value = status->selected_grenade_type == NONE ||
				status->grenade_counts[status->selected_grenade_type & 1] == 0 ? 1.0f : 0.0f;
			break;
		case _hud_input_halo2_first_grenade_count:
			value = status->grenade_counts[0];
			break;
		case _hud_input_halo2_second_grenade_count:
			value = status->grenade_counts[1];
			break;
		case _hud_input_halo2_loaded_rounds:
			value = weapon ? weapon->loaded_round_count : 0.0f;
			break;
		case _hud_input_halo2_battery_percent:
			value = weapon ? 100.0f - weapon->battery_used_fraction * 100.0f : 0.0f;
			break;
		case _hud_input_halo2_reserve_rounds:
			value = weapon ? weapon->reserve_round_count : 0.0f;
			break;
		case _hud_input_halo2_loaded_fraction:
			value = weapon && weapon->magazine_capacity ?
				(real)weapon->loaded_round_count / weapon->magazine_capacity : 0.0f;
			break;
		case _hud_input_halo2_battery_fraction:
			value = weapon ? 1.0f - weapon->battery_used_fraction : 0.0f;
			break;
		}
		values[i] = value;
	}
}

/* K new_hud_get_anchor_position (@retail 0x1396c7); (ours) the safe area
is the screen, and the center doesn't follow the camera's shift yet */
static void hud_halo2_anchor_position(
	long anchor,
	real *x,
	real *y)
{
	real right = (real)hud_halo2_globals.width;
	real bottom = (real)hud_halo2_globals.height;

	switch (anchor)
	{
	case _hud_anchor_halo2_top_right:
		*x = right;
		*y = 0.0f;
		break;
	case _hud_anchor_halo2_top_left:
		*x = 0.0f;
		*y = 0.0f;
		break;
	case _hud_anchor_halo2_bottom_left:
		*x = 0.0f;
		*y = bottom;
		break;
	case _hud_anchor_halo2_bottom_right:
		*x = right;
		*y = bottom;
		break;
	case _hud_anchor_halo2_center:
		*x = (real)floor(right * 0.5f + 0.5f);
		*y = (real)floor(bottom * 0.5f + 0.5f);
		break;
	default:
		/* K: a target's marker; none without one */
		*x = *y = 10000.0f;
		break;
	}
}

/* K new_hud_get_widget_bitmap (@retail 0x22ae21), the full-screen size */
static long hud_halo2_widget_bitmap(
	struct new_hud_bitmap_widget_halo2 const *widget,
	long *width,
	long *height,
	real bounds[4])
{
	struct bitmap_tag_halo2 const *tag;
	long sequence_index = widget->sequences[0];

	if (widget->shader.index == NONE || !hud_halo2_tag_is(widget->bitmap.index, HUD_HALO2_BITMAP_GROUP_TAG))
		return NONE;
	tag = (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(HUD_HALO2_BITMAP_GROUP_TAG, widget->bitmap.index);
	if (!tag)
		return NONE;
	bounds[0] = bounds[2] = 0.0f;
	bounds[1] = bounds[3] = 1.0f;
	if (sequence_index >= 0 && sequence_index < tag->sequences.count)
	{
		struct bitmap_sequence_halo2 const *sequence =
			TAG_BLOCK_HALO2_GET(&tag->sequences, sequence_index, struct bitmap_sequence_halo2 const);
		struct bitmap_element_halo2 const *bitmap;
		if (!sequence)
			return NONE;
		if (sequence->sprites.count > 0)
		{
			struct bitmap_sprite_halo2 const *sprite =
				TAG_BLOCK_HALO2_GET(&sequence->sprites, 0, struct bitmap_sprite_halo2 const);
			bitmap = sprite ? TAG_BLOCK_HALO2_GET(&tag->bitmaps, sprite->bitmap_index,
				struct bitmap_element_halo2 const) : NULL;
			if (!bitmap)
				return NONE;
			*width = bitmap->width;
			*height = bitmap->height;
			memcpy(bounds, sprite->bounds, 4 * sizeof(real));
			return sprite->bitmap_index;
		}
		if (sequence->bitmap_count > 0)
		{
			bitmap = TAG_BLOCK_HALO2_GET(&tag->bitmaps, sequence->first_bitmap, struct bitmap_element_halo2 const);
			if (!bitmap)
				return NONE;
			*width = bitmap->width;
			*height = bitmap->height;
			return sequence->first_bitmap;
		}
		return NONE;
	}
	if (sequence_index == 0 && tag->sequences.count == 0 && tag->bitmaps.count > 0)
	{
		struct bitmap_element_halo2 const *bitmap =
			TAG_BLOCK_HALO2_GET(&tag->bitmaps, 0, struct bitmap_element_halo2 const);
		if (!bitmap)
			return NONE;
		*width = bitmap->width;
		*height = bitmap->height;
		return 0;
	}
	return NONE;
}

/* K new_hud_draw_bitmap_widget (@retail 0x22aff1) and
interface_render_textured_widget (@retail 0x22a664), the full-screen size */
static void hud_halo2_draw_bitmap_widget(
	struct new_hud_bitmap_widget_halo2 const *widget)
{
	struct bitmap_element_halo2 const *bitmap;
	struct bitmap_tag_halo2 const *tag;
	struct D3DBaseTexture *texture;
	real bounds[4]; /* x0, x1, y0, y1 */
	real corners[4][2];
	real coordinates[4][2];
	real origin_x, origin_y, pivot_x, pivot_y;
	real texture_width, texture_height;
	long width = 0, height = 0;
	long bitmap_index = hud_halo2_widget_bitmap(widget, &width, &height, bounds);
	long i;

	if (bitmap_index == NONE)
		return;
	hud_halo2_anchor_position(widget->widget.anchor, &origin_x, &origin_y);
	origin_x += widget->full_x;
	origin_y += widget->full_y;
	pivot_x = bounds[0] + (bounds[1] - bounds[0]) * widget->full_pivot[0];
	pivot_y = bounds[2] + (bounds[3] - bounds[2]) * widget->full_pivot[1];
	for (i = 0; i < 4; i++)
	{
		boolean at_bottom = i > 1;
		boolean at_right = i == 1 || i == 2;
		real offset_y = at_bottom ? (real)ceil((bounds[3] - pivot_y) * height) :
			(real)-floor((pivot_y - bounds[2]) * height);
		real offset_x = at_right ? (real)ceil((bounds[1] - pivot_x) * width) :
			(real)-floor((pivot_x - bounds[0]) * width);
		corners[i][0] = origin_x + offset_x;
		corners[i][1] = origin_y + offset_y;
	}
	if (widget->widget.flags & FLAG(_hud_bitmap_halo2_flip_horizontal_bit))
	{
		real x0 = bounds[0];
		bounds[0] = bounds[1];
		bounds[1] = x0;
	}
	if (widget->widget.flags & FLAG(_hud_bitmap_halo2_flip_vertical_bit))
	{
		real y0 = bounds[2];
		bounds[2] = bounds[3];
		bounds[3] = y0;
	}
	/* K: only a linear bitmap takes its coordinates in pixels */
	tag = (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(HUD_HALO2_BITMAP_GROUP_TAG, widget->bitmap.index);
	bitmap = tag ? TAG_BLOCK_HALO2_GET(&tag->bitmaps, bitmap_index, struct bitmap_element_halo2 const) : NULL;
	if (!bitmap)
		return;
	texture_width = (bitmap->flags & BITMAP_HALO2_LINEAR_FLAG) ? (real)bitmap->width : 1.0f;
	texture_height = (bitmap->flags & BITMAP_HALO2_LINEAR_FLAG) ? (real)bitmap->height : 1.0f;
	coordinates[0][0] = coordinates[3][0] = bounds[0] * texture_width;
	coordinates[1][0] = coordinates[2][0] = bounds[1] * texture_width;
	coordinates[0][1] = coordinates[1][1] = bounds[2] * texture_height;
	coordinates[2][1] = coordinates[3][1] = bounds[3] * texture_height;
	/* K bitmap_predict_texture: nothing until the texture is there */
	texture = bitmaps_halo2_texture(widget->bitmap.index, bitmap_index);
	if (!texture)
	{
		hud_halo2_globals.widgets_waiting++;
		return;
	}
	interface_quads_halo2_draw_bitmap(texture, (real const (*)[2])corners, (real const (*)[2])coordinates, 0xFFFFFFFF);
	hud_halo2_globals.widgets_drawn++;
}

/* K new_hud_prepare_widget_text (@retail 0x22a871) and
new_hud_draw_text_widget (@retail 0x22aa16): a number widget's value, in
the HUD font at its anchor; (ours) a message widget waits for the HUD's
strings */
static void hud_halo2_draw_text_widget(
	struct new_hud_text_widget_halo2 const *widget,
	real const *inputs)
{
	unsigned short text[8];
	char digits[8];
	struct short_rectangle_halo2 bounds;
	real x, y;
	long value;
	long font;
	long i;
	short justification;


	if (!widget->text || widget->shader.index == NONE ||
		!(widget->widget.flags & FLAG(_hud_text_halo2_shows_number_bit)))
	{
		return;
	}
	/* K new_hud_function_evaluate (@retail 0x22ace7): the string ids
	_hud_function_widget_input_0..3 (K string_handles.h) read the inputs;
	(ours) the others show nothing yet */
	if (widget->text < HUD_HALO2_WIDGET_INPUT_0_STRING ||
		widget->text >= HUD_HALO2_WIDGET_INPUT_0_STRING + HUD_WIDGET_INPUT_COUNT_HALO2)
	{
		return;
	}
	value = (long)inputs[widget->text - HUD_HALO2_WIDGET_INPUT_0_STRING];
	if (widget->widget.flags & FLAG(_hud_text_halo2_two_digits_bit))
	{
		value = value < 0 ? 0 : value > 99 ? 99 : value;
		sprintf(digits, "%02ld", value);
	}
	else if (widget->widget.flags & FLAG(_hud_text_halo2_three_digits_bit))
	{
		value = value < 0 ? 0 : value > 999 ? 999 : value;
		sprintf(digits, "%03ld", value);
	}
	else
	{
		sprintf(digits, "%ld", value);
	}
	for (i = 0; digits[i] && i < (long)NUMBEROF(text) - 1; i++)
		text[i] = (unsigned short)digits[i];
	text[i] = 0;
	font = widget->fonts[0] == 0 ? HUD_HALO2_FIRST_FONT : widget->fonts[0] == 1 ? HUD_HALO2_SECOND_FONT : NONE;
	if (font == NONE)
		return;
	hud_halo2_anchor_position(widget->widget.anchor, &x, &y);
	x += widget->full_x;
	y += widget->full_y;
	switch (widget->alignment)
	{
	case _hud_text_halo2_centered_on_anchor:
		justification = _text_justification_halo2_center;
		bounds.left = (short)(x - 200.0f);
		bounds.right = (short)(x + 200.0f);
		break;
	case _hud_text_halo2_ends_at_anchor:
		justification = _text_justification_halo2_right;
		bounds.left = (short)(x - 400.0f);
		bounds.right = (short)x;
		break;
	default:
		justification = _text_justification_halo2_left;
		bounds.left = (short)x;
		bounds.right = (short)(x + 400.0f);
		break;
	}
	bounds.top = (short)y;
	bounds.bottom = (short)(y + 64.0f);
	text_halo2_style_reset();
	text_halo2_set_font(font);
	text_halo2_style()->justification = justification;
	interface_quads_halo2_draw_string(&bounds, text, NULL, NULL, 0, 1.0f, NULL);
	hud_halo2_globals.widgets_drawn++;
}

/* K new_hud_layout_draw (@retail 0x13a532): the bitmaps, then the texts */
static void hud_halo2_layout_draw(
	long layout_index,
	struct hud_status_halo2 const *status,
	long weapon_role)
{
	struct new_hud_definition_halo2 const *layout;
	struct hud_weapon_halo2 const *weapon;
	unsigned short masks[NUMBER_OF_HUD_CONDITION_MASKS_HALO2];
	real inputs[HUD_WIDGET_INPUT_COUNT_HALO2];
	long i;

	if (layout_index == NONE)
		return;
	layout = (struct new_hud_definition_halo2 const *)cache_files_halo2_tag_get(NEW_HUD_DEFINITION_HALO2_GROUP_TAG,
		layout_index);
	if (!layout)
		return;
	hud_halo2_build_condition_masks(status, weapon_role, &weapon, masks);
	for (i = 0; i < layout->bitmap_widgets.count; i++)
	{
		struct new_hud_bitmap_widget_halo2 const *widget =
			TAG_BLOCK_HALO2_GET(&layout->bitmap_widgets, i, struct new_hud_bitmap_widget_halo2 const);
		if (!widget || !hud_halo2_widget_conditions_met(&widget->widget.conditions, masks, weapon))
			continue;
		hud_halo2_widget_get_inputs(widget->widget.input_selectors, inputs, status, weapon);
		hud_halo2_draw_bitmap_widget(widget);
	}
	for (i = 0; i < layout->text_widgets.count; i++)
	{
		struct new_hud_text_widget_halo2 const *widget =
			TAG_BLOCK_HALO2_GET(&layout->text_widgets, i, struct new_hud_text_widget_halo2 const);
		if (!widget || !hud_halo2_widget_conditions_met(&widget->widget.conditions, masks, weapon))
			continue;
		hud_halo2_widget_get_inputs(widget->widget.input_selectors, inputs, status, weapon);
		hud_halo2_draw_text_widget(widget, inputs);
	}
}

/* ---------- public code */

/* K new_hud_status_draw (@retail 0x1394b9): the weapon's layout, then the
unit's */
void hud_halo2_render(
	long width,
	long height)
{
	struct hud_status_halo2 status;

	hud_halo2_globals.width = width;
	hud_halo2_globals.height = height;
	hud_halo2_globals.widgets_drawn = 0;
	hud_halo2_globals.widgets_waiting = 0;
	if (!hud_halo2_status_build(&status))
		return;
	hud_halo2_layout_draw(status.primary_weapon.layout_index, &status, _hud_weapon_halo2_primary);
	hud_halo2_layout_draw(status.unit_layout_index, &status, _hud_weapon_halo2_none);
}

void hud_halo2_statistics(
	long *widgets_drawn,
	long *widgets_waiting)
{
	if (widgets_drawn)
		*widgets_drawn = hud_halo2_globals.widgets_drawn;
	if (widgets_waiting)
		*widgets_waiting = hud_halo2_globals.widgets_waiting;
}

#endif
