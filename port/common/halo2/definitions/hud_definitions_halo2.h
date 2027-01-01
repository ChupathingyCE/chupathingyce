/*
HUD_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
HUD's tags. The new HUD's layouts ('nhdt') with their bitmap, text and
overlay widgets, and the HUD globals ('hudg').

Kirk's notice (K/include/menus_and_screens/hud/hud_widgets.h):
	The records of a HUD layout tag: the bitmaps, texts and screen effects
	that the HUD draws, and where they stand for each viewport size. It lists
	the three kinds of widgets and says when a weapon warns of low
	ammunition. All widgets begin with the fields of s_hud_widget.
	Conditions choose which ones appear. Each widget selects four inputs,
	numbers such as the shield level or the loaded rounds. They drive the
	functions that move the widget and go to its shader. For shield layers
	and zones, drawing replaces some of the shader's numbers.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/menus_and_screens/hud/hud_widgets.h (the layout and its widgets),
K/src/menus_and_screens/hud/new_hud_widget_layout.cpp (the transform),
K/include/main/globals.h (the HUD globals, its warning icons and hint
panels). Count and pointer pairs are blocks (their address an XPTR). Where
Kirk's view names only a reference's tag index, the four bytes before it are
the reference's group (ours, from the maps: 'bitm', 'shad', 'unic'), so the
pair is a tag_reference_halo2. Kirk's flag masks are bit numbers here.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __HUD_DEFINITIONS_HALO2_H
#define __HUD_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define NEW_HUD_DEFINITION_HALO2_GROUP_TAG 0x6E686474UL /* 'nhdt' */
#define HUD_GLOBALS_HALO2_GROUP_TAG 0x68756467UL /* 'hudg' */

/* The size of a player's part of the screen. new_hud_get_layout_size picks
it for each widget (K e_hud_layout_size) */
enum
{
	_hud_layout_halo2_full_screen = 0,
	_hud_layout_halo2_half_screen,
	_hud_layout_halo2_quarter_screen,
	NUMBER_OF_HUD_LAYOUT_SIZES_HALO2
};

/* The points of the screen that widgets are placed from: the corners of the
safe area, and the HUD center. Any other value follows the primary weapon's
stored target position while it locks on (K e_hud_anchor) */
enum
{
	_hud_anchor_halo2_top_right = 0,
	_hud_anchor_halo2_top_left,
	_hud_anchor_halo2_bottom_left,
	_hud_anchor_halo2_bottom_right,
	_hud_anchor_halo2_center
};

/* The numbers that a widget can select as its four inputs (K
e_hud_widget_input). The weapon inputs, from 48 to 57, are zero without a
weapon. For the shader, each shield layer replaces inputs 0 and 1 with its
displayed and current fill */
enum
{
	_hud_input_halo2_zero = 0,
	_hud_input_halo2_one,
	_hud_input_halo2_game_seconds,
	_hud_input_halo2_opacity,

	_hud_input_halo2_shield = 16, /* one for a full shield, more for an overcharged one */
	_hud_input_halo2_body,
	_hud_input_halo2_full_primary_aim, /* one at full primary aim strength, zero otherwise */
	_hud_input_halo2_no_selected_grenades,
	_hud_input_halo2_first_grenade_count,
	_hud_input_halo2_second_grenade_count,
	_hud_input_halo2_game_seconds_if_shield_low,
	_hud_input_halo2_camouflage_left = 24,
	_hud_input_halo2_zero_32 = 32,
	_hud_input_halo2_zero_33,

	_hud_input_halo2_loaded_rounds = 48,
	_hud_input_halo2_heat,
	_hud_input_halo2_battery_percent,
	_hud_input_halo2_reserve_rounds,
	_hud_input_halo2_barrel_cycle,
	_hud_input_halo2_is_overheated,
	_hud_input_halo2_loaded_fraction,
	_hud_input_halo2_game_seconds_if_overheated,
	_hud_input_halo2_battery_fraction,
	_hud_input_halo2_target_fraction,

	_hud_input_halo2_score_fraction = 64,
	_hud_input_halo2_rival_score_fraction,
	_hud_input_halo2_shown_lead,
	_hud_input_halo2_charge_fraction,

	HUD_WIDGET_INPUT_COUNT_HALO2 = 4
};

/* the four masks of a widget's required and excluded conditions (K
e_hud_condition_mask) */
enum
{
	_hud_conditions_halo2_unit = 0,
	_hud_conditions_halo2_target,
	_hud_conditions_halo2_weapon,
	_hud_conditions_halo2_game,
	NUMBER_OF_HUD_CONDITION_MASKS_HALO2
};

/* What holds for the player's unit. The always bit is set for everyone, so
it satisfies the required conditions by itself (K e_hud_unit_conditions) */
enum
{
	_hud_unit_halo2_always_bit = 0,
	_hud_unit_halo2_no_grenade_type_bit,
	_hud_unit_halo2_first_grenade_type_bit,
	_hud_unit_halo2_second_grenade_type_bit,
	_hud_unit_halo2_holds_one_weapon_bit,
	_hud_unit_halo2_holds_two_weapons_bit,
	_hud_unit_halo2_not_zoomed_bit,
	_hud_unit_halo2_first_zoom_step_bit,
	_hud_unit_halo2_second_zoom_step_bit,
	_hud_unit_halo2_seat_disallows_weapons_bit,
	_hud_unit_halo2_zoomed_with_nonzooming_weapon_bit,
	_hud_unit_halo2_has_motion_sensor_bit,
	_hud_unit_halo2_has_shields_bit,
	_hud_unit_halo2_alternate_style_bit
};

/* what the player aims at (K e_hud_target_conditions) */
enum
{
	_hud_aims_at_halo2_not_hostile_bit = 0,
	_hud_aims_at_halo2_trackable_bit,
	_hud_aims_at_halo2_first_mark_bit,
	_hud_aims_at_halo2_second_mark_bit,
	_hud_aims_at_halo2_unused_bit
};

/* The state of the weapon that the layout belongs to. The layouts of a
unit, a seat or the score have none and leave every flag clear (K
e_hud_weapon_conditions) */
enum
{
	_hud_weapon_halo2_is_primary_bit = 0,
	_hud_weapon_halo2_is_secondary_bit,
	_hud_weapon_halo2_is_stowed_bit,
	_hud_weapon_halo2_battery_used_below_limit_bit,
	_hud_weapon_halo2_loaded_below_limit_bit,
	_hud_weapon_halo2_reserve_below_limit_bit,
	_hud_weapon_halo2_overheated_bit,
	_hud_weapon_halo2_depleted_bit,
	_hud_weapon_halo2_can_lock_on_bit,
	_hud_weapon_halo2_locking_on_bit,
	_hud_weapon_halo2_target_locked_bit
};

/* the kind of game and what the score display shows (K
e_hud_game_conditions) */
enum
{
	_hud_game_halo2_campaign_bit = 0,
	_hud_game_halo2_cooperative_bit,
	_hud_game_halo2_free_for_all_bit,
	_hud_game_halo2_teams_bit,
	_hud_game_halo2_leading_bit,
	_hud_game_halo2_not_leading_bit,
	_hud_game_halo2_has_timer_bit,
	_hud_game_halo2_no_timer_bit,
	_hud_game_halo2_has_rival_bit,
	_hud_game_halo2_no_rival_bit,
	_hud_game_halo2_shows_charge_bit,
	_hud_game_halo2_has_talker_bit
};

/* A bitmap widget's flags. The flips reverse the image. The mirrors add a
copy to the right or below, and both together add a third copy diagonally
opposite. Extend moves the left edge left by ten widths and the top edge up
by ten heights (K e_hud_bitmap_widget_flags) */
enum
{
	_hud_bitmap_halo2_flip_horizontal_bit = 0,
	_hud_bitmap_halo2_flip_vertical_bit,
	_hud_bitmap_halo2_mirror_right_bit,
	_hud_bitmap_halo2_mirror_below_bit,
	_hud_bitmap_halo2_extend_bit
};

/* what sets a bitmap widget's shader colors (K e_hud_color_source) */
enum
{
	_hud_color_halo2_player_appearance = 1,
	_hud_color_halo2_rival_appearance,
	_hud_color_halo2_player,
	_hud_color_halo2_rival,
	_hud_color_halo2_shield_layers,
	_hud_color_halo2_zones = 7 /* Territories: the widget is drawn once for each zone, side by side */
};

/* A text widget's flags. If the number and talker flags are both set, the
widget shows the number. Without either the text is a message (K
e_hud_text_widget_flags) */
enum
{
	_hud_text_halo2_shows_number_bit = 0,
	_hud_text_halo2_two_digits_bit,
	_hud_text_halo2_three_digits_bit,
	_hud_text_halo2_shows_talker_bit
};

/* where the anchor lies on the line of text (K e_hud_text_alignment) */
enum
{
	_hud_text_halo2_starts_at_anchor = 0,
	_hud_text_halo2_centered_on_anchor,
	_hud_text_halo2_ends_at_anchor
};

/* which steps a transform takes (K e_hud_transform_flags) */
enum
{
	_hud_transform_halo2_scale_bit = 0,
	_hud_transform_halo2_rotation_bit,
	_hud_transform_halo2_offset_bit
};

/* ---------- structures */

/* One step of a transform. name selects the HUD value that goes into the
curve in function (K s_widget_transform_function) */
struct hud_widget_transform_function_halo2
{
	long name; /* a string id */
	byte unknown04[8];
	struct tag_block_halo2 function; /* K s_tag_data: size, then the bytes' address */
};
HALO2_CHECK_SIZE(struct hud_widget_transform_function_halo2, 0x14);

/* How a widget moves as it is drawn: the first transform, if present,
rotates the axes, moves the origin along them and scales them. Each step is
optional (K s_widget_transform) */
struct hud_widget_transform_halo2
{
	unsigned long flags; /* _hud_transform_halo2_..._bit */
	struct hud_widget_transform_function_halo2 scale_x;
	struct hud_widget_transform_function_halo2 scale_y;
	struct hud_widget_transform_function_halo2 rotation;
	struct hud_widget_transform_function_halo2 offset_x;
	struct hud_widget_transform_function_halo2 offset_y;
};
HALO2_CHECK_OFFSET(struct hud_widget_transform_halo2, rotation, 0x2C);
HALO2_CHECK_SIZE(struct hud_widget_transform_halo2, 0x68);

/* When the HUD draws a widget: at least one required condition holds and
no excluded one does. The three limits set the below-limit flags of the
weapon conditions for the layout's weapon (K s_condition_masks) */
struct hud_condition_masks_halo2
{
	unsigned short required[NUMBER_OF_HUD_CONDITION_MASKS_HALO2];
	unsigned short excluded[NUMBER_OF_HUD_CONDITION_MASKS_HALO2];
	byte battery_used_limit; /* flag set while the used fraction, from 0 to 1, is below this whole number */
	byte loaded_round_limit; /* flag set with fewer rounds in the magazine than this */
	byte reserve_round_limit; /* flag set with fewer rounds in reserve than this */
	byte unknown13[0x1];
};
HALO2_CHECK_OFFSET(struct hud_condition_masks_halo2, excluded, 0x8);
HALO2_CHECK_OFFSET(struct hud_condition_masks_halo2, battery_used_limit, 0x10);
HALO2_CHECK_SIZE(struct hud_condition_masks_halo2, 0x14);

/* The layout tag gives every widget the same input, visibility and
placement fields (K s_hud_widget) */
struct hud_widget_halo2
{
	byte unknown00[0x4];
	byte input_selectors[HUD_WIDGET_INPUT_COUNT_HALO2]; /* _hud_input_halo2_... */
	struct hud_condition_masks_halo2 conditions;
	unsigned short anchor; /* _hud_anchor_halo2_... */
	unsigned short flags; /* _hud_bitmap_halo2_..._bit or _hud_text_halo2_..._bit */
};
HALO2_CHECK_OFFSET(struct hud_widget_halo2, input_selectors, 0x4);
HALO2_CHECK_OFFSET(struct hud_widget_halo2, conditions, 0x8);
HALO2_CHECK_OFFSET(struct hud_widget_halo2, anchor, 0x1C);
HALO2_CHECK_OFFSET(struct hud_widget_halo2, flags, 0x1E);
HALO2_CHECK_SIZE(struct hud_widget_halo2, 0x20);

/* A layout image with a sequence, pixel offset and pivot for each size. A
sequence is a numbered group of images in the bitmap tag. Both bitmap and
shader are required (K s_new_hud_bitmap_widget) */
struct new_hud_bitmap_widget_halo2
{
	struct hud_widget_halo2 widget;
	struct tag_reference_halo2 bitmap;
	struct tag_reference_halo2 shader; /* 'shad' */
	char sequences[NUMBER_OF_HUD_LAYOUT_SIZES_HALO2];
	byte unknown33[0x1];
	short full_x;
	short full_y;
	short half_x;
	short half_y;
	short quarter_x;
	short quarter_y;
	/* the point of the image that lies on the anchor, as parts of its width
	and height. The pixel offset above and then the transform move it from
	there */
	real full_pivot[2];
	real half_pivot[2];
	real quarter_pivot[2];
	struct tag_block_halo2 transform; /* hud_widget_transform_halo2 */
	unsigned short color_source; /* _hud_color_halo2_... */
	byte unknown62[0x2];
};
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, bitmap.index, 0x24);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, shader.index, 0x2C);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, sequences, 0x30);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, full_x, 0x34);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, half_x, 0x38);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, quarter_x, 0x3C);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, full_pivot, 0x40);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, half_pivot, 0x48);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, quarter_pivot, 0x50);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, transform, 0x58);
HALO2_CHECK_OFFSET(struct new_hud_bitmap_widget_halo2, color_source, 0x60);
HALO2_CHECK_SIZE(struct new_hud_bitmap_widget_halo2, 0x64);

/* A layout label or number with a font and pixel offset for each size.
Nothing is drawn if the shader is NONE or text is zero. With the number
flag, text names the HUD value; with the talker flag, any other ID shows the
name of the player who is talking; with neither, text is the ID of a HUD
message (K s_text_widget) */
struct new_hud_text_widget_halo2
{
	struct hud_widget_halo2 widget;
	struct tag_reference_halo2 shader; /* 'shad' */
	long text; /* a string id */
	unsigned short alignment; /* _hud_text_halo2_... */
	byte unknown2e[0x2];
	char fonts[NUMBER_OF_HUD_LAYOUT_SIZES_HALO2]; /* 0 or 1 selects a HUD font (K new_hud_font_from_selector) */
	byte unknown33[0xD];
	short full_x;
	short full_y;
	short half_x;
	short half_y;
	short quarter_x;
	short quarter_y;
	struct tag_block_halo2 transform; /* hud_widget_transform_halo2 */
};
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, shader.index, 0x24);
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, text, 0x28);
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, alignment, 0x2C);
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, fonts, 0x30);
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, full_x, 0x40);
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, half_x, 0x44);
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, quarter_x, 0x48);
HALO2_CHECK_OFFSET(struct new_hud_text_widget_halo2, transform, 0x4C);
HALO2_CHECK_SIZE(struct new_hud_text_widget_halo2, 0x54);

/* A layout overlay covers the whole view with a screen effect centered on
its anchor plus the pixel offset. An effect of NONE skips it (K
s_new_hud_overlay_widget) */
struct new_hud_overlay_widget_halo2
{
	struct hud_widget_halo2 widget;
	struct tag_reference_halo2 bitmap;
	struct tag_reference_halo2 full_screen_effect;
	struct tag_reference_halo2 half_screen_effect;
	struct tag_reference_halo2 quarter_screen_effect;
	char sequences[NUMBER_OF_HUD_LAYOUT_SIZES_HALO2];
	byte unknown43;
	short full_x;
	short full_y;
	short half_x;
	short half_y;
	short quarter_x;
	short quarter_y;
};
HALO2_CHECK_OFFSET(struct new_hud_overlay_widget_halo2, bitmap.index, 0x24);
HALO2_CHECK_OFFSET(struct new_hud_overlay_widget_halo2, full_screen_effect.index, 0x2C);
HALO2_CHECK_OFFSET(struct new_hud_overlay_widget_halo2, half_screen_effect.index, 0x34);
HALO2_CHECK_OFFSET(struct new_hud_overlay_widget_halo2, quarter_screen_effect.index, 0x3C);
HALO2_CHECK_OFFSET(struct new_hud_overlay_widget_halo2, sequences, 0x40);
HALO2_CHECK_OFFSET(struct new_hud_overlay_widget_halo2, full_x, 0x44);
HALO2_CHECK_SIZE(struct new_hud_overlay_widget_halo2, 0x50);

/* The HUD layout tag ('nhdt') that a weapon, unit, seat or score display
names. Each hand's weapon uses its own layout's ammunition warning
thresholds; no other layout warns (K s_new_hud_layout_definition) */
struct new_hud_definition_halo2
{
	byte unknown00[0x8];
	struct tag_block_halo2 bitmap_widgets; /* new_hud_bitmap_widget_halo2 */
	struct tag_block_halo2 text_widgets; /* new_hud_text_widget_halo2 */
	short low_magazine_threshold; /* warn at or below this many loaded rounds if the magazine has capacity */
	/* at or below this many rounds in reserve, the icon warns of a low
	reserve if the magazine is idle */
	short low_reserve_threshold;
	/* without magazine capacity, warn at or below this percent remaining */
	real low_battery_percent;
	struct tag_block_halo2 overlay_widgets; /* new_hud_overlay_widget_halo2 */
};
HALO2_CHECK_OFFSET(struct new_hud_definition_halo2, bitmap_widgets, 0x8);
HALO2_CHECK_OFFSET(struct new_hud_definition_halo2, text_widgets, 0x10);
HALO2_CHECK_OFFSET(struct new_hud_definition_halo2, low_magazine_threshold, 0x18);
HALO2_CHECK_OFFSET(struct new_hud_definition_halo2, low_reserve_threshold, 0x1A);
HALO2_CHECK_OFFSET(struct new_hud_definition_halo2, low_battery_percent, 0x1C);
HALO2_CHECK_OFFSET(struct new_hud_definition_halo2, overlay_widgets, 0x20);
HALO2_CHECK_SIZE(struct new_hud_definition_halo2, 0x28);

/* The HUD reserves space above the message queue for display_ticks plus
fade_ticks (K s_hud_timed_message_definition) */
struct hud_timed_message_definition_halo2
{
	unsigned long color;
	byte unknown04[0x1C - 0x4];
	short display_ticks;
	short fade_ticks;
};
HALO2_CHECK_SIZE(struct hud_timed_message_definition_halo2, 0x20);

/* A HUD warning icon and optional sound. The HUD uses the sequence's first
bitmap and first sprite bounds (K s_hud_warning_icon_definition) */
struct hud_warning_icon_definition_halo2
{
	struct tag_reference_halo2 bitmap;
	struct tag_reference_halo2 shader;
	short sequence_index;
	byte unknown12[0x6];
	long sound_tag_index; /* NONE for a silent warning */
};
HALO2_CHECK_OFFSET(struct hud_warning_icon_definition_halo2, bitmap.index, 0x4);
HALO2_CHECK_OFFSET(struct hud_warning_icon_definition_halo2, shader.index, 0xC);
HALO2_CHECK_OFFSET(struct hud_warning_icon_definition_halo2, sequence_index, 0x10);
HALO2_CHECK_OFFSET(struct hud_warning_icon_definition_halo2, sound_tag_index, 0x18);
HALO2_CHECK_SIZE(struct hud_warning_icon_definition_halo2, 0x1C);

/* each HUD style uses four textures for the panel behind a hint (K
s_hint_panel_bitmaps) */
struct hud_hint_panel_bitmaps_halo2
{
	struct tag_reference_halo2 diagonal;
	struct tag_reference_halo2 edge;
	struct tag_reference_halo2 corner;
	struct tag_reference_halo2 center;
};
HALO2_CHECK_SIZE(struct hud_hint_panel_bitmaps_halo2, 0x20);

/* The map's HUD globals ('hudg') supply message timing and colors, the
motion sensor settings, waypoint art, warning icons, sounds and hint panels
(K s_hud_globals_definition) */
struct hud_globals_definition_halo2
{
	byte unknown00[0x58];
	real display_time; /* seconds before a message starts fading */
	real fade_time; /* seconds spent fading */
	byte unknown60[0x80 - 0x60];
	real line_spacing; /* multiple of message height */
	byte unknown84[0xA4 - 0x84];
	unsigned long message_color;
	unsigned long alternate_tutorial_color;
	byte unknownac[0xB6 - 0xAC];
	byte tutorial_color_flags; /* bit 0 selects an alternate color for unhighlighted tutorial text */
	byte unknownb7[0xCC - 0xB7];
	struct hud_timed_message_definition_halo2 timed_message;
	byte unknownec[0x11C - 0xEC];
	struct tag_reference_halo2 scripted_waypoint; /* NONE hides all scripted waypoints */
	byte unknown124[0x290 - 0x124];
	real motion_sensor_range; /* world units */
	real motion_sensor_minimum_speed; /* world units per second */
	byte unknown298[0x29C - 0x298];
	short default_title_bounds[4]; /* for cutscene titles without bounds */
	byte unknown2a4[0x3F8 - 0x2A4];
	struct tag_reference_halo2 string_list; /* the HUD strings ('unic') */
	struct tag_block_halo2 warning_icons; /* hud_warning_icon_definition_halo2 */
	struct tag_block_halo2 labels; /* K s_hud_marker_label_definition */
	struct tag_block_halo2 images; /* K s_hud_marker_icon_definition */
	struct tag_block_halo2 sounds; /* K s_interface_sound_entry */
	struct tag_block_halo2 hints; /* K s_player_hint_definition, indexed by e_player_hint */
	struct tag_reference_halo2 prompt_sound;
	struct tag_reference_halo2 alternate_prompt_sound;
	long boot_betrayer_prompt; /* a string id */
	long betrayal_message; /* a string id */
	struct tag_reference_halo2 hint_shader;
	struct hud_hint_panel_bitmaps_halo2 hint_panel;
	struct hud_hint_panel_bitmaps_halo2 alternate_hint_panel;
};
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, message_color, 0xA4);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, scripted_waypoint.index, 0x120);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, default_title_bounds, 0x29C);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, string_list.index, 0x3FC);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, warning_icons, 0x400);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, labels, 0x408);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, images, 0x410);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, sounds, 0x418);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, hints, 0x420);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, prompt_sound.index, 0x42C);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, alternate_prompt_sound.index, 0x434);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, boot_betrayer_prompt, 0x438);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, betrayal_message, 0x43C);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, hint_shader.index, 0x444);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, hint_panel, 0x448);
HALO2_CHECK_OFFSET(struct hud_globals_definition_halo2, alternate_hint_panel, 0x468);
HALO2_CHECK_SIZE(struct hud_globals_definition_halo2, 0x488);

#endif
