/*
UI_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
menus' tags. The screens ('wgit'), the list skins ('skin'), the interface
globals ('wigl'), the shared globals of the main menu, the campaign and
multiplayer ('wgtz'), and the interface tags the globals tag names.

Kirk's notice (K/include/menus_and_screens/screen_widgets.h):
	A menu screen is a tree of widgets: the screen itself, its buttons and
	lists, and its labels and pictures. The records named _definition or
	_block describe a screen in the interface tags, the menus' data in a map
	file. A pane there is one layout of a screen's contents, and a screen can
	have several.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/menus_and_screens/screen_widgets.h (the screen, its panes and
blocks), ui_widget_base.h (the list skin), window_channels.h (the interface
globals, the animations and widget sets, the dialogs), ui_definition.h (the
shared globals and the interface tag references). Count and pointer pairs
are blocks (their address an XPTR). Where Kirk's view names only a
reference's tag index, the four bytes before it are the reference's group
(ours, from the maps: 'bitm', 'unic', 'wgit'), so the pair is a
tag_reference_halo2. The sizes Kirk doesn't check are ours, from the
elements' strides in the Xbox maps (tools/test_halo2_ui.py).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __UI_DEFINITIONS_HALO2_H
#define __UI_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define SCREEN_DEFINITION_HALO2_GROUP_TAG 0x77676974UL /* 'wgit' */
#define LIST_SKIN_HALO2_GROUP_TAG 0x736B696EUL /* 'skin' */
#define UI_GLOBALS_HALO2_GROUP_TAG 0x7769676CUL /* 'wigl' */
#define UI_SHARED_GLOBALS_HALO2_GROUP_TAG 0x7767747AUL /* 'wgtz' */

enum
{
	/* K ui_definition.h k_interface_asset_count */
	UI_INTERFACE_ASSET_COUNT_HALO2 = 16,
	/* K window_channels.h k_screen_title_set_count */
	UI_SCREEN_TITLE_SET_COUNT_HALO2 = 4,
	/* K screen_widgets.h k_ui_model_name_capacity */
	UI_MODEL_NAME_CAPACITY_HALO2 = 32,
	UI_CAMERA_AXIS_COUNT_HALO2 = 3,
	/* K ui_drawing_and_resources.h k_ui_sound_count: the interface
	globals' sounds (0x90 to 0xf8) */
	UI_SOUND_COUNT_HALO2 = 13
};

/* the interface tags' slots (K's _interface_tag_ numbers, which
hud.cpp, hud_prompts_and_item_messages.cpp and radar_blip_rendering.cpp
each define for themselves; the colors ours, from the maps) */
enum
{
	_interface_tag_halo2_screen_colors = 2,
	_interface_tag_halo2_hud_colors = 3,
	_interface_tag_halo2_hud_globals = 6,
	_interface_tag_halo2_motion_sensor_pulse = 7,
	_interface_tag_halo2_motion_sensor_mask = 8,
	_interface_tag_halo2_teammate_marker = 9,
	_interface_tag_halo2_motion_sensor_blip = 12,
	_interface_tag_halo2_motion_sensor_pulsing_blip = 13
};

/* s_text_block::flags and s_button_block::flags. Text without an alignment
flag is centered, and left wins over right. Buttons use only the alignment
and pulse flags */
enum
{
	_text_block_halo2_align_left_bit = 0,
	_text_block_halo2_align_right_bit = 1,
	_text_block_halo2_pulses_bit = 2,
	_text_block_halo2_typed_out_bit = 3, /* one character after the other */
	_text_block_halo2_short_buffer_bit = 4 /* 32 words including the terminator */
};

/* s_screen_definition::flags. The title set flags choose one of the title
sets in the interface globals: the first in the order 3, 2, 1 wins, and
without one set zero applies */
enum
{
	_screen_definition_halo2_title_set_3_bit = 0,
	_screen_definition_halo2_dynamic_panes_bit = 1,
	_screen_definition_halo2_no_title_bit = 2,
	_screen_definition_halo2_title_set_2_bit = 3,
	_screen_definition_halo2_title_set_1_bit = 4,
	_screen_definition_halo2_ignores_underlying_windows_bit = 5
};

/* s_bitmap_block::flags */
enum
{
	_bitmap_block_halo2_excluded_from_bounds_bit = 0,
	_bitmap_block_halo2_focus_frames_bit = 1,
	_bitmap_block_halo2_progress_bar_bit = 2
};

/* the screens of the main menu the window manager opens first (K
screen_ids.h e_menu_screen) */
enum
{
	_screen_halo2_menu_background = 0x5,
	_screen_halo2_top_menu = 0x6,
	_screen_halo2_title = 0x9
};

/* ---------- structures */

/* Widgets keep pixel bounds relative to the center of the view. Positive y
points up (K s_widget_bounds) */
struct widget_bounds_halo2
{
	short top;
	short left;
	short bottom;
	short right;
};
HALO2_CHECK_SIZE(struct widget_bounds_halo2, 0x8);

/* A list of values in a screen's definition, such as string handles.
Screens look one up by block and position, for example to choose a label (K
s_screen_value_block) */
struct screen_value_block_halo2
{
	byte unknown00[4];
	struct tag_block_halo2 values; /* longs */
};
HALO2_CHECK_SIZE(struct screen_value_block_halo2, 0xC);

/* Defines a pane's list: the skin for its rows, their number and their
starting position in pixels (K s_list_definition) */
struct list_definition_halo2
{
	unsigned long flags; /* bit zero lets focus wrap from one end of the list to the other */
	short skin_index;
	short item_count; /* number of row widgets to lay out */
	short x;
	short y;
	short animation_index; /* one-based, zero for no animation */
	short intro_delay; /* milliseconds */
};
HALO2_CHECK_SIZE(struct list_definition_halo2, 0x10);

/* Defines a label in a pane or a widget group. In a pane, string_handle
selects a screen string. A group also uses string_handle as a widget role
to identify item text and placeholders (K s_text_block) */
struct text_block_halo2
{
	unsigned long flags; /* _text_block_halo2_..._bit */
	short animation_index; /* one-based, zero for no animation */
	short intro_delay; /* milliseconds */
	short unknown08;
	short font; /* the font table's slot (text_definitions_halo2.h) */
	real color[4]; /* alpha, red, green, blue */
	struct widget_bounds_halo2 bounds;
	long string_handle;
	short layer;
	byte unknown2a[2];
};
HALO2_CHECK_OFFSET(struct text_block_halo2, font, 0xA);
HALO2_CHECK_OFFSET(struct text_block_halo2, color, 0xC);
HALO2_CHECK_OFFSET(struct text_block_halo2, bounds, 0x1C);
HALO2_CHECK_OFFSET(struct text_block_halo2, string_handle, 0x24);
HALO2_CHECK_SIZE(struct text_block_halo2, 0x2C);

/* Defines a button in a pane. Buttons use the text alignment and pulse
flags and always use the short buffer (K s_button_block) */
struct button_block_halo2
{
	unsigned long flags;
	short animation_index; /* one-based, zero for no animation */
	short intro_delay; /* milliseconds */
	byte unknown08[2];
	short font;
	byte unknown0c[4];
	real color[3]; /* red, green, blue */
	struct widget_bounds_halo2 bounds;
	struct tag_reference_halo2 bitmap; /* NONE for a text-only button */
	/* positive offsets move the picture right and down, in pixels */
	short bitmap_offset_x;
	short bitmap_offset_y;
	long string_handle;
	short layer;
	byte unknown36[2];
	unsigned long navigation_block_flags;
};
HALO2_CHECK_OFFSET(struct button_block_halo2, color, 0x10);
HALO2_CHECK_OFFSET(struct button_block_halo2, bounds, 0x1C);
HALO2_CHECK_OFFSET(struct button_block_halo2, bitmap.index, 0x28);
HALO2_CHECK_OFFSET(struct button_block_halo2, string_handle, 0x30);
HALO2_CHECK_SIZE(struct button_block_halo2, 0x3C);

/* An image in a pane or group (K s_bitmap_block) */
struct bitmap_block_halo2
{
	unsigned long flags; /* _bitmap_block_halo2_..._bit */
	short animation_index; /* one-based, zero for no animation */
	short intro_delay; /* milliseconds */
	short draw_mode; /* K _blend_mode_multiply (render_pass_states.h); any other mode blends by alpha */
	/* initial frame, or zero if invalid. Timed playback always counts from zero */
	short frame_index;
	/* top left in widget pixels */
	short x;
	short y;
	real scroll_speed_x; /* image widths per second */
	real scroll_speed_y; /* image heights per second */
	struct tag_reference_halo2 bitmap;
	short layer;
	byte unknown22[2];
	real frames_per_second;
	short progress_right; /* right edge of a full bar in pixels */
	short progress_bottom; /* bottom edge in widget coordinates */
	long role; /* a widget role in a widget group */
	byte unknown30[0x38 - 0x30];
};
HALO2_CHECK_OFFSET(struct bitmap_block_halo2, draw_mode, 0x8);
HALO2_CHECK_OFFSET(struct bitmap_block_halo2, scroll_speed_x, 0x10);
HALO2_CHECK_OFFSET(struct bitmap_block_halo2, bitmap.index, 0x1C);
HALO2_CHECK_OFFSET(struct bitmap_block_halo2, frames_per_second, 0x24);
HALO2_CHECK_OFFSET(struct bitmap_block_halo2, progress_right, 0x28);
HALO2_CHECK_OFFSET(struct bitmap_block_halo2, role, 0x2C);
HALO2_CHECK_SIZE(struct bitmap_block_halo2, 0x38);

/* A model view names objects and lights in the menu scenario and supplies a
camera. The record is aligned to 2 bytes (K s_model_block) */
#pragma pack(push, 2)
struct model_block_halo2
{
	byte unknown00[4];
	short animation_index; /* one-based, zero for no animation */
	short intro_delay; /* milliseconds */
	short layer;
	byte unknown0a[2];
	struct tag_block_halo2 objects; /* names of UI_MODEL_NAME_CAPACITY_HALO2 characters */
	struct tag_block_halo2 lights; /* the same */
	real camera_shift[UI_CAMERA_AXIS_COUNT_HALO2]; /* scale the animation offsets in x, z, y order */
	real camera_position[3];
	real field_of_view; /* degrees, clamped to 1 through 359 */
	struct widget_bounds_halo2 bounds;
	byte unknown40[0x4C - 0x40];
};
#pragma pack(pop)
HALO2_CHECK_OFFSET(struct model_block_halo2, objects, 0xC);
HALO2_CHECK_OFFSET(struct model_block_halo2, bounds, 0x38);
HALO2_CHECK_SIZE(struct model_block_halo2, 0x4C);

/* A player's emblem (K s_emblem_block) */
struct emblem_block_halo2
{
	unsigned long flags;
	short animation_index; /* zero-based, unlike in the other blocks: the emblem widget takes it directly */
	short intro_delay; /* milliseconds */
	short layer;
	short bitmap_index;
	struct tag_reference_halo2 bitmap;
	struct tag_reference_halo2 shader;
	struct widget_bounds_halo2 bounds;
};
HALO2_CHECK_OFFSET(struct emblem_block_halo2, bitmap_index, 0xA);
HALO2_CHECK_OFFSET(struct emblem_block_halo2, bitmap.index, 0x10);
HALO2_CHECK_OFFSET(struct emblem_block_halo2, shader.index, 0x18);
HALO2_CHECK_SIZE(struct emblem_block_halo2, 0x24);

/* A pane or group repeats a widget group across a grid. Positions and steps
are in pixels. A row or column count below one acts as one (K
s_widget_grid_block) */
struct widget_grid_block_halo2
{
	byte unknown00[4];
	struct tag_reference_halo2 group; /* the widget group for every cell; NONE builds empty cells */
	short x;
	short y;
	char order; /* K e_widget_grid_order: by rows, by columns */
	char count; /* number of cells to build */
	char rows;
	char columns;
	short y_step;
	short x_step;
};
HALO2_CHECK_OFFSET(struct widget_grid_block_halo2, group.index, 0x8);
HALO2_CHECK_SIZE(struct widget_grid_block_halo2, 0x18);

/* One of a list skin's row animations, for a focus state (K
s_list_item_animation) */
struct list_item_animation_halo2
{
	long unknown00;
	long playback_time; /* milliseconds for the whole cycle */
	struct tag_block_halo2 keyframes; /* widget_animation_key_halo2 */
};
HALO2_CHECK_SIZE(struct list_item_animation_halo2, 0x10);

/* A list's skin ('skin'): its scroll arrows and row animations, then the
children each row builds, as a widget group has them (K s_list_skin and
s_widget_group_definition). The arrow positions are in pixels, to the right
of the list's left edge and up from its bottom, and give the top left of
each arrow */
struct list_skin_halo2
{
	byte unknown00[4];
	/* the arrows, or NONE. The first image points up, the second down */
	struct tag_reference_halo2 arrows;
	short up_arrow_x;
	short up_arrow_y;
	short down_arrow_x;
	short down_arrow_y;
	/* indexed by K e_list_row_animation: gets focus, loses focus, without */
	struct tag_block_halo2 item_animations; /* list_item_animation_halo2 */
	struct tag_block_halo2 texts; /* text_block_halo2 */
	struct tag_block_halo2 bitmaps; /* bitmap_block_halo2 */
	struct tag_block_halo2 emblems; /* emblem_block_halo2 */
	struct tag_block_halo2 widget_grids; /* widget_grid_block_halo2 */
};
HALO2_CHECK_OFFSET(struct list_skin_halo2, arrows.index, 0x8);
HALO2_CHECK_OFFSET(struct list_skin_halo2, up_arrow_x, 0xC);
HALO2_CHECK_OFFSET(struct list_skin_halo2, item_animations, 0x14);
HALO2_CHECK_OFFSET(struct list_skin_halo2, texts, 0x1C);
HALO2_CHECK_OFFSET(struct list_skin_halo2, widget_grids, 0x34);
HALO2_CHECK_SIZE(struct list_skin_halo2, 0x3C);

/* One layout of a screen's contents. The screen builds buttons or a list
before the pane's other widgets (K s_screen_pane) */
struct screen_pane_halo2
{
	byte unknown00[2];
	short animation_index; /* one-based, zero for no animation */
	struct tag_block_halo2 buttons; /* button_block_halo2 */
	struct tag_block_halo2 lists; /* list_definition_halo2 */
	byte unknown14[0x1C - 0x14];
	struct tag_block_halo2 texts; /* text_block_halo2 */
	struct tag_block_halo2 bitmaps; /* bitmap_block_halo2 */
	struct tag_block_halo2 models; /* model_block_halo2 */
	byte unknown34[0x3C - 0x34];
	struct tag_block_halo2 emblems; /* emblem_block_halo2 */
	struct tag_block_halo2 widget_grids; /* widget_grid_block_halo2 */
};
HALO2_CHECK_OFFSET(struct screen_pane_halo2, buttons, 0x4);
HALO2_CHECK_OFFSET(struct screen_pane_halo2, lists, 0xC);
HALO2_CHECK_OFFSET(struct screen_pane_halo2, texts, 0x1C);
HALO2_CHECK_OFFSET(struct screen_pane_halo2, bitmaps, 0x24);
HALO2_CHECK_OFFSET(struct screen_pane_halo2, models, 0x2C);
HALO2_CHECK_OFFSET(struct screen_pane_halo2, emblems, 0x3C);
HALO2_CHECK_OFFSET(struct screen_pane_halo2, widget_grids, 0x44);
HALO2_CHECK_SIZE(struct screen_pane_halo2, 0x4C);

/* A screen as the interface tag describes it ('wgit'): its panes, strings
and shared artwork. A screen with dynamic panes and no container for them
starts on pane zero. If it has a list, the list then chooses the pane (K
s_screen_definition) */
struct screen_definition_halo2
{
	unsigned long flags; /* _screen_definition_halo2_..._bit */
	short screen_id; /* K screen_ids.h and dialog_screens.h */
	short subtitle_type; /* selects a string from the subtitle list in the interface globals */
	real subtitle_color[4]; /* alpha, red, green, blue */
	struct tag_reference_halo2 string_list; /* 'unic' */
	struct tag_block_halo2 panes; /* screen_pane_halo2 */
	short widget_set; /* one-based index into the shared sets, zero for none */
	byte unknown2a[2];
	long title_string_id;
	struct tag_block_halo2 value_blocks; /* screen_value_block_halo2 */
	/* textures to request when the screen loads */
	struct tag_block_halo2 bitmaps; /* tag_reference_halo2 */
};
HALO2_CHECK_OFFSET(struct screen_definition_halo2, screen_id, 0x4);
HALO2_CHECK_OFFSET(struct screen_definition_halo2, subtitle_color, 0x8);
HALO2_CHECK_OFFSET(struct screen_definition_halo2, string_list.index, 0x1C);
HALO2_CHECK_OFFSET(struct screen_definition_halo2, panes, 0x20);
HALO2_CHECK_OFFSET(struct screen_definition_halo2, widget_set, 0x28);
HALO2_CHECK_OFFSET(struct screen_definition_halo2, title_string_id, 0x2C);
HALO2_CHECK_OFFSET(struct screen_definition_halo2, value_blocks, 0x30);
HALO2_CHECK_OFFSET(struct screen_definition_halo2, bitmaps, 0x38);
HALO2_CHECK_SIZE(struct screen_definition_halo2, 0x40);

/* a keyframe of a widget animation (K s_widget_animation_key) */
struct widget_animation_key_halo2
{
	long unused_key_word;
	real opacity;
	real offset[3];
};
HALO2_CHECK_SIZE(struct widget_animation_key_halo2, 0x14);

/* K s_widget_animation_keys */
struct widget_animation_keys_halo2
{
	long playback_time; /* milliseconds for the whole sequence */
	struct tag_block_halo2 keyframes; /* widget_animation_key_halo2 */
};
HALO2_CHECK_SIZE(struct widget_animation_keys_halo2, 0xC);

/* A new screen plays its opening sequence while the old one plays its
replacing sequence. Going back reverses both sequences and swaps their
roles. Idle plays between transitions (K s_widget_animation_definition) */
struct widget_animation_definition_halo2
{
	byte unknown00[4];
	struct widget_animation_keys_halo2 opening;
	struct widget_animation_keys_halo2 replacing;
	long idle_playback_time; /* milliseconds per cycle */
	short idle_playback; /* once, back and forth or on repeat */
	short pad22;
	struct tag_block_halo2 idle_keyframes; /* widget_animation_key_halo2 */
};
HALO2_CHECK_OFFSET(struct widget_animation_definition_halo2, replacing, 0x10);
HALO2_CHECK_OFFSET(struct widget_animation_definition_halo2, idle_keyframes, 0x24);
HALO2_CHECK_SIZE(struct widget_animation_definition_halo2, 0x2C);

/* the sets of models and bitmaps that several screens can share (K
s_widget_set) */
struct widget_set_halo2
{
	byte unknown00[8];
	struct tag_block_halo2 models; /* model_block_halo2 */
	struct tag_block_halo2 bitmaps; /* bitmap_block_halo2 */
};
HALO2_CHECK_SIZE(struct widget_set_halo2, 0x18);

/* one dialog in a group. A zero text handle or default choice inherits the
group setting (K s_dialog_entry) */
struct dialog_entry_halo2
{
	long dialog_id;
	byte flags; /* K k_dialog_uses_other_screen_flag selects the alternate choice screen */
	byte unknown05;
	char default_choice;
	byte unknown07;
	long title;
	long message;
	long first_choice;
	long second_choice;
};
HALO2_CHECK_SIZE(struct dialog_entry_halo2, 0x18);

/* dialogs that share a string list, default text and initial focus (K
s_dialog_group) */
struct dialog_group_halo2
{
	byte unknown00[4];
	byte flags;
	byte unknown05;
	char default_choice; /* zero leaves focus unspecified, 1 selects the first choice and 2 the second */
	byte unknown07;
	struct tag_reference_halo2 string_list; /* NONE if no list is supplied */
	long title;
	long message;
	long first_choice;
	long second_choice;
	struct tag_block_halo2 dialogs; /* dialog_entry_halo2 */
};
HALO2_CHECK_OFFSET(struct dialog_group_halo2, string_list.index, 0xC);
HALO2_CHECK_SIZE(struct dialog_group_halo2, 0x28);

/* the first range containing the player level picks its icon; both ends
are inclusive (K s_user_interface_globals_range) */
struct ui_globals_range_halo2
{
	short lower;
	short upper;
};
HALO2_CHECK_SIZE(struct ui_globals_range_halo2, 0x4);

/* the title and subtitle of a title set (K s_ui_globals_definition's
title_bounds) */
struct ui_title_bounds_halo2
{
	struct widget_bounds_halo2 title;
	struct widget_bounds_halo2 subtitle;
};
HALO2_CHECK_SIZE(struct ui_title_bounds_halo2, 0x10);

/* The interface globals tag ('wigl') holds the texts, sounds, animations
and drawing settings that all screens share. Campaign, multiplayer and the
main menu each select shared globals that can name this tag (K
s_ui_globals_definition) */
struct ui_globals_definition_halo2
{
	byte unknown00[0x48];
	/* milliseconds between characters in text that appears one character at a time */
	short typing_delay;
	unsigned short cursor_character;
	real typewriter_text_scale;
	real progress_bar_color[4];
	/* the manager copies these depths before updating the windows */
	real depth_range[3];
	/* the screen fade scales the opacity of this background tint */
	real tint[4];
	byte unknown7c[0x88 - 0x7C];
	struct tag_block_halo2 dialog_groups; /* dialog_group_halo2 */
	/* indexed by K e_ui_sound */
	struct tag_reference_halo2 sounds[UI_SOUND_COUNT_HALO2];
	byte unknownf8[0x110 - 0xF8];
	struct tag_reference_halo2 cursor_bitmap;
	/* text shared by all screens */
	struct tag_reference_halo2 string_list; /* 'unic' */
	struct tag_block_halo2 animations; /* widget_animation_definition_halo2 */
	struct tag_block_halo2 widget_sets; /* widget_set_halo2 */
	byte unknown130[0x138 - 0x130];
	struct tag_block_halo2 skins; /* tag_reference_halo2 ('skin') */
	byte unknown140[0x144 - 0x140];
	/* string list for screen subtitles */
	long subtitle_string_list_index;
	byte unknown148[4];
	/* string list for game type names */
	long game_type_string_list_index;
	byte unknown150[0x158 - 0x150];
	struct tag_block_halo2 ranges; /* ui_globals_range_halo2 */
	/* screen flags select the title font and the bounds of both labels; the
	subtitle uses the default font */
	short title_fonts[UI_SCREEN_TITLE_SET_COUNT_HALO2];
	real title_color[4]; /* alpha, red, green, blue */
	struct ui_title_bounds_halo2 title_bounds[UI_SCREEN_TITLE_SET_COUNT_HALO2];
	/* looping sound for the main menu */
	struct tag_reference_halo2 main_menu_music;
	/* the idle timer requests silence this many milliseconds before the
	attract movie */
	long main_menu_music_silence_time;
};
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, typing_delay, 0x48);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, cursor_character, 0x4A);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, progress_bar_color, 0x50);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, dialog_groups, 0x88);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, sounds, 0x90);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, cursor_bitmap, 0x110);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, string_list, 0x118);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, animations, 0x120);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, widget_sets, 0x128);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, skins, 0x138);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, game_type_string_list_index, 0x14C);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, ranges, 0x158);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, title_fonts, 0x160);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, title_color, 0x168);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, title_bounds, 0x178);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, main_menu_music, 0x1B8);
HALO2_CHECK_OFFSET(struct ui_globals_definition_halo2, main_menu_music_silence_time, 0x1C0);

/* The campaign, multiplayer and the main menu each have a shared globals
tag of their own ('wgtz'). The type of the loaded scenario picks it (K
s_user_interface_shared_globals) */
struct ui_shared_globals_halo2
{
	struct tag_reference_halo2 ui_definition; /* 'wigl' */
	/* the window manager looks up screens by ID (K ui_definition_find_screen_tag) */
	struct tag_block_halo2 screens; /* tag_reference_halo2 ('wgit') */
	struct tag_reference_halo2 game_variant_settings;
	/* the names and descriptions of matchmaking playlists */
	struct tag_reference_halo2 game_variant_strings;
};
HALO2_CHECK_OFFSET(struct ui_shared_globals_halo2, screens, 0x8);
HALO2_CHECK_OFFSET(struct ui_shared_globals_halo2, game_variant_settings.index, 0x14);
HALO2_CHECK_SIZE(struct ui_shared_globals_halo2, 0x20);

/* The tags of the HUD and the menus: the globals tag's interface tags
block. Code reads only the first entry of the block (K s_ui_tag_references) */
struct ui_tag_references_halo2
{
	/* K interface_globals_tag_at looks these up by the _interface_tag_halo2_ numbers */
	struct tag_reference_halo2 interface_assets[UI_INTERFACE_ASSET_COUNT_HALO2];
	struct tag_reference_halo2 main_menu_shared_globals; /* 'wgtz' */
	struct tag_reference_halo2 campaign_shared_globals;
	struct tag_reference_halo2 multiplayer_shared_globals;
};
HALO2_CHECK_OFFSET(struct ui_tag_references_halo2, main_menu_shared_globals.index, 0x84);
HALO2_CHECK_OFFSET(struct ui_tag_references_halo2, campaign_shared_globals.index, 0x8C);
HALO2_CHECK_OFFSET(struct ui_tag_references_halo2, multiplayer_shared_globals.index, 0x94);
HALO2_CHECK_SIZE(struct ui_tag_references_halo2, 0x98);

#endif
