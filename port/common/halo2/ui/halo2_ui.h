/*
HALO2_UI.H

Halo 2's interface (port/common/halo2/ui/README.md): the fonts and text
drawing, the HUD and the menus' screens. The one header the rest of the
engine includes for them. The tag records are in
port/common/halo2/definitions (ui_, hud_ and text_definitions_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors); each unit names the
Kirk files and functions it comes from.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __HALO2_UI_H
#define __HALO2_UI_H
#pragma once

#ifdef HALO_HALO2

#include <stddef.h>

struct font_header_halo2;
struct D3DBaseTexture;
struct font_character_header_halo2;

/* ---------- constants */

enum
{
	/* K text_layout.h e_text_justification */
	_text_justification_halo2_left = 0,
	_text_justification_halo2_right,
	_text_justification_halo2_center,

	/* K text_layout.h k_text_wraps_flag */
	TEXT_HALO2_WRAPS_FLAG = 1 << 0,
	/* K text_layout.cpp k_text_character_capacity: decoded characters of a
	string, with the terminator */
	TEXT_HALO2_CHARACTER_CAPACITY = 0x800,
	/* K globals.h s_draw_string_globals::k_maximum_tab_stops */
	TEXT_HALO2_MAXIMUM_TAB_STOPS = 16,

	/* K unicode_strings.h: the justification commands in decoded text */
	TEXT_HALO2_CHARACTER_LEFT = 0xE405,
	TEXT_HALO2_CHARACTER_RIGHT = 0xE406,
	TEXT_HALO2_CHARACTER_CENTER = 0xE407,

	/* K render_pass_states.h e_blend_mode, the two the menus use */
	_interface_blend_halo2_alpha = 0,
	_interface_blend_halo2_multiply,

	/* K e_gamepad_button, the menus' buttons (ours: the subset the screens
	handle) */
	_ui_halo2_button_a = 0,
	_ui_halo2_button_b,
	_ui_halo2_button_start,
	_ui_halo2_button_back,
	_ui_halo2_button_up,
	_ui_halo2_button_down,
	_ui_halo2_button_left,
	_ui_halo2_button_right,
	_ui_halo2_button_x,
	NUMBER_OF_UI_HALO2_BUTTONS,

	/* K glyph_cache.h */
	GLYPH_CACHE_HALO2_SIZE = 256,
	GLYPH_CACHE_HALO2_ENTRY_COUNT = 512
};

/* ---------- structures */

/* K real_math_types.h short_rectangle2d */
struct short_rectangle_halo2
{
	short top;
	short left;
	short bottom;
	short right;
};

/* K globals.h s_draw_string_globals: the text style (g_text_draw_state).
Colors are alpha, red, green, blue */
struct text_style_halo2
{
	long font; /* a slot of the font table */
	unsigned long flags; /* TEXT_HALO2_WRAPS_FLAG */
	long style; /* kept, not used to place glyphs */
	long justification;
	real color[4];
	boolean shadow;
	real shadow_color[4];
	short tab_stop_count;
	short tab_stops[TEXT_HALO2_MAXIMUM_TAB_STOPS];
	short first_line_indent;
	short hanging_indent;
};

/* what text_halo2_layout_lines calls for each glyph that shows (K
text_glyph_callback): x and y the glyph's top left corner, source_x and
source_y the first pixel of its picture to show, width and height not yet
scaled; colors packed alpha, red, green, blue from the top byte */
typedef void (*text_halo2_glyph_callback)(void *context, long font, unsigned long character, unsigned long color,
	unsigned long shadow, real x, real y, real source_x, real source_y, real width, real height, real scale);

/* ---------- prototypes/UI_HALO2.C */

/* at the map's start, once the device is there, and at its end */
boolean ui_halo2_map_begin(void);
void ui_halo2_map_end(void);
/* the interface over the frame's views, in the screen's pixels */
void ui_halo2_render(long width, long height);

/* ---------- prototypes/STRINGS_HALO2.C */

/* K string_table_load for the game's language, at the map's start */
boolean strings_halo2_initialize(void);
void strings_halo2_dispose(void);
/* (ours) the table is loaded: a headless run loads it at the game
engine's start, as K main_map_resources does for every map */
boolean strings_halo2_loaded(void);
/* K unicode_string_list_has_string */
boolean strings_halo2_list_has_string(long tag_index, long string_handle);
/* K localized_text_copy: a string list's text for a string id, into
LOCALIZED_TEXT_CAPACITY_HALO2 code units */
void strings_halo2_copy(long tag_index, long string_handle, unsigned short *buffer);

/* ---------- prototypes/LEVELS_HALO2.C */

struct multiplayer_level_halo2;

/* K level_find_multiplayer_map: the loaded map's globals' entry, or NULL */
struct multiplayer_level_halo2 const *levels_halo2_find_multiplayer(long map_id);
/* K level_get_scenario_path, multiplayer only (campaign_id NONE) */
char const *levels_halo2_scenario_path(long campaign_id, long map_id);
/* K level_get_multiplayer_name, and the description, in the game's language */
unsigned short const *levels_halo2_multiplayer_name(struct multiplayer_level_halo2 const *level);
unsigned short const *levels_halo2_multiplayer_description(struct multiplayer_level_halo2 const *level);
/* K level_first_multiplayer_map, of the maps here (ours) */
long levels_halo2_first_multiplayer_map(void);
/* K level_build_multiplayer_list: the ids of the maps here, in display order */
long levels_halo2_build_multiplayer_list(long *map_ids, long capacity);
/* (ours) an entry's map file is here */
boolean levels_halo2_multiplayer_present(struct multiplayer_level_halo2 const *level);
/* (ours) the map file of a scenario path ("d:\maps_halo2_xbox\<name>.map",
else MCC's folder); false when neither has it */
boolean levels_halo2_map_file(char const *scenario_path, char *file, size_t size);

/* ---------- prototypes/SCREENS_HALO2.C */

/* the window manager at the map's start (the main menu opens its
background and Press Start) and at its end */
void screens_halo2_map_begin(void);
void screens_halo2_map_end(void);
/* K window_manager_update: the menus' clock on by elapsed_ms */
void screens_halo2_update(long elapsed_ms);
/* K window_manager_dispatch_controller_event for a press of a
_ui_halo2_button_; TRUE if a screen took it */
boolean screens_halo2_button_pressed(long button, long controller_index);
/* K window_manager_render: the shared windows over the view */
void screens_halo2_render(long width, long height);
/* the screens in the menu and submenu windows (NONE without one), and the
widgets drawn last frame and those whose bitmap wasn't there yet */
void screens_halo2_statistics(long *screen_id_menu, long *screen_id_submenu, long *widgets_drawn,
	long *widgets_waiting);
/* (ours, for the logs) each window's screen and its widgets */
void screens_halo2_log_tree(void (*log)(char const *line));

/* ---------- prototypes/FONTS_HALO2.C */

/* K fonts_initialize: the font table in the folder (font_table.txt) and the
files it names, a header each; FALSE without a table */
boolean fonts_halo2_initialize(char const *directory);
void fonts_halo2_dispose(void);
/* K font_get(g_font_index_table[slot]): NULL for a slot without a file */
struct font_header_halo2 const *fonts_halo2_header(long slot);
/* the file a slot reads (K g_font_index_table), NONE without one */
long fonts_halo2_file_index(long slot);
/* K font_cache_get_character_header: the checked header of a character of
the slot's font, NULL if the file has none */
struct font_character_header_halo2 const *fonts_halo2_character(long slot, unsigned long character);
/* K font_cache_character_copy_pixels: the character's pixels as 16-bit
A4R4G4B4, width by height; FALSE if they don't fit in capacity */
boolean fonts_halo2_character_pixels(long slot, unsigned long character, unsigned short *pixels, long capacity);
/* K font_character_decode_pixels: the pixel count; a NULL destination only
counts */
long fonts_halo2_decode_pixels(long size, void const *pixels, unsigned short *destination);
/* K font_get_kerning */
short fonts_halo2_kerning(struct font_header_halo2 const *header, unsigned long first, unsigned long second);
/* K font_table_entry_line_spacing */
long fonts_halo2_line_spacing(long slot);

/* ---------- prototypes/TEXT_HALO2.C */

/* K g_text_draw_state */
struct text_style_halo2 *text_halo2_style(void);
/* K text_style_reset */
void text_halo2_style_reset(void);
/* K text_set_style (colors alpha, red, green, blue; a NULL shadow turns it off) */
void text_halo2_set_style(long font, long style, long justification, unsigned long flags, real const *color,
	real const *shadow_color);
/* K text_set_color (limited to K's brightest text) and text_set_color_unlimited */
void text_halo2_set_color(real const *color);
void text_halo2_set_color_unlimited(real const *color);
void text_halo2_set_font(long font);
void text_halo2_set_tab_stops(short const *tab_stops, short count);
/* K unicode_string_to_characters: a string's escapes decoded */
void text_halo2_decode(long maximum_count, unsigned short const *source, unsigned long *destination);
/* K text_layout_lines */
void text_halo2_layout_lines(text_halo2_glyph_callback callback, void *context, struct short_rectangle_halo2 const *bounds,
	short *end_position, struct short_rectangle_halo2 const *clip, short line_gap, real scale, unsigned long const *text);
/* K text_measure_string: the rectangle around its glyphs and a cursor's at
its end */
void text_halo2_measure_string(unsigned short const *text, struct short_rectangle_halo2 const *bounds,
	struct short_rectangle_halo2 *ink_bounds, struct short_rectangle_halo2 *cursor_bounds, real scale);
/* K text_character_is_colored_icon */
boolean text_halo2_character_is_colored_icon(unsigned long character);

/* ---------- prototypes/HUD_HALO2.C */

/* K new_hud_status_draw: the local player's HUD over a view of width by
height pixels, in the screen quads begun for it */
void hud_halo2_render(long width, long height);
/* the widgets' vertex program, made at the first draw of a map */
void hud_halo2_dispose(void);
/* the widgets drawn last frame, those whose bitmap wasn't there yet, and
the bitmaps drawn through their own shaders and through the stand-in quad */
void hud_halo2_statistics(long *widgets_drawn, long *widgets_waiting, long *widgets_shaded, long *widgets_unshaded);
/* the score display last frame: its layout (NONE: none), the frames it was
drawn in, its widgets drawn last frame and the lead indicator's place */
void hud_halo2_score_statistics(long *layout_index, long *frames, long *widgets_drawn, real *shown_lead);
/* the view the markers project into (render_halo2.c, before ui_halo2_render) */
struct rasterizer_halo2_camera;
void hud_halo2_camera_set(struct rasterizer_halo2_camera const *camera);
/* the view's camera this frame, NULL before one (the rings' fade) */
struct rasterizer_halo2_camera const *hud_halo2_camera_get(void);
/* (for hud_markers_halo2.c) the HUD's view in its own pixels: the camera,
the view's size (480 high) and the safe area (left, top, right, bottom);
FALSE outside a drawn frame (a headless run) */
boolean hud_halo2_marker_view(struct rasterizer_halo2_camera const **camera, real *width, real *height,
	real safe_area[4]);
/* K g_interface_draw_inputs' marker values, then K
interface_render_textured_widget: the bitmap's region (bounds x0, x1, y0,
y1) over four corners in the HUD's pixels, clockwise from the top left,
through the shader's widget pass. FALSE: not drawn (no texture yet, or no
pass) */
struct hud_marker_draw_inputs_halo2
{
	real marker_color[3];
	real secondary_marker_color[3];
	real marker_input;
	real marker_opacity;
	real icon_timer_fraction;
	real marker_fill_fraction;
	long player_index; /* K new_hud_set_colored_player: NONE for none */
};
boolean hud_halo2_draw_marker_quad(real const corners[4][2], real const bounds[4], long bitmap_tag_index,
	long bitmap_index, long shader_tag_index, struct hud_marker_draw_inputs_halo2 const *inputs);

/* ---------- prototypes/HUD_MARKERS_HALO2.C */

enum
{
	/* K hud_marker.h */
	HUD_MARKER_HALO2_ICON_CAPACITY = 2,
	HUD_MARKER_HALO2_LABEL_INDEX = 1, /* K k_hud_marker_label_index: every marker's pointer and border */
	/* K e_hud_marker_style */
	_hud_marker_style_halo2_default = 0,
	_hud_marker_style_halo2_alternate,
	/* K e_marker_icon_kind: the HUD globals' images the game types use
	(ctf_assault.cpp, player_hud_markers.cpp, hill_and_territories.cpp,
	game_engine_defaults.cpp, juggernaut.cpp) */
	_hud_marker_icon_halo2_goal = 0,
	_hud_marker_icon_halo2_flag = 1, /* K k_marker_icon_flag; the bomb's is the next */
	_hud_marker_icon_halo2_bomb = 2,
	_hud_marker_icon_halo2_player = 3,
	_hud_marker_icon_halo2_death = 4,
	_hud_marker_icon_halo2_ball = 5, /* K k_ball_marker_icon */
	_hud_marker_icon_halo2_hill = 6,
	_hud_marker_icon_halo2_territory = 7,
	/* K e_marker_activity (player_hud_markers.h) */
	_hud_marker_activity_halo2_none = 0,
	_hud_marker_activity_halo2_firing,
	_hud_marker_activity_halo2_white,
	_hud_marker_activity_halo2_damaged,
	_hud_marker_activity_halo2_lean_right,
	_hud_marker_activity_halo2_lean_left,
};
#define HUD_MARKER_HALO2_DEFAULT_MAXIMUM_LIFT 0.1f /* K k_marker_default_maximum_lift */

/* K s_marker_icon */
struct hud_marker_icon_halo2
{
	long kind;
	real_rgb_color primary_color;
	real_rgb_color secondary_color;
	real timer_fraction;
	long player_index;
};

/* K s_hud_marker: a marker's place in the world, its colors and up to two
icons (the game types and the players' markers fill it, hud_markers_halo2_draw
draws it) */
struct hud_marker_halo2
{
	boolean never_fades;
	boolean has_border;
	long label_index;
	real_point3d position;
	real base_height;
	real maximum_lift;
	real screen_height_offset;
	long ignored_object_index;
	real_rgb_color primary_color;
	real_rgb_color secondary_color;
	real alpha;
	real fill_fraction;
	long icon_count;
	struct hud_marker_icon_halo2 icons[HUD_MARKER_HALO2_ICON_CAPACITY];
};

/* K g_color_opaque_gray, red, blue, yellow, white, black (globals.cpp) */
extern real_rgb_color const hud_marker_halo2_gray;
extern real_rgb_color const hud_marker_halo2_red;
extern real_rgb_color const hud_marker_halo2_blue;
extern real_rgb_color const hud_marker_halo2_yellow;
extern real_rgb_color const hud_marker_halo2_white;
extern real_rgb_color const hud_marker_halo2_black;

/* (ours) the local user whose view the markers are for (K
g_render_view_storage.view_context.local_user): 0 */
long hud_markers_halo2_local_user(void);
/* K player_get_marker_color (player_marker_color.cpp @retail 0x13927e),
and the same choice inline (ctf_get_marker_color, hill's
local_marker_color_inline): the local player's HUD style's color */
void hud_markers_halo2_local_color(real_rgb_color *color);
/* K player_marker_build (player_hud_markers.cpp @retail 0x162550) */
boolean hud_markers_halo2_build_player(long player_index, struct hud_marker_halo2 *marker);
/* K hud_marker_draw (hud_marker_projection.cpp @retail 0x24e59f) */
void hud_markers_halo2_draw(struct hud_marker_halo2 const *marker);
/* (ours) the frame's markers: counted and, with logging on, a line each
(what the game handed the HUD, and where the HUD put it) */
void hud_markers_halo2_begin_frame(boolean log);
long hud_markers_halo2_frame_count(void);

/* ---------- prototypes/HUD_MESSAGES_HALO2.C */

/* K hud_reset_for_map's part: every local player's messages cleared */
void hud_messages_halo2_reset(void);
/* K hud_message_add_count (@retail 0x24caac): adds to a matching counting
message or starts one; the plural above one */
void hud_messages_halo2_add_count(long local_player_index, unsigned short const *text,
	unsigned short const *plural_text, long count);
/* K hud_message_queue_text (@retail 0x24cbee) */
void hud_messages_halo2_queue_text(long local_player_index, unsigned short const *text);
/* K hud_set_timed_event_text (@retail 0x24cc73): the event line, fading
over duration_ticks */
void hud_messages_halo2_set_timed_event_text(long local_player_index, unsigned short const *text, long duration_ticks);
/* K hud_tick_all_players' messages (hud_messages_update @retail 0x24cdd8),
once a tick */
void hud_messages_halo2_tick(void);
/* K hud_draw_player_messages (@retail 0x24cf66): the queue and the event
line, in the HUD's screen scaled to the view (safe_area: left, top, right,
bottom in the HUD's pixels) */
void hud_messages_halo2_render(long local_player_index, real scale, real const *safe_area);
/* (ours) the player's messages and event line in the log */
void hud_messages_halo2_log(long local_player_index, char const *when);

/* ---------- prototypes/INTERFACE_QUADS_HALO2.C */

/* K font_render_cache_initialize, with the screen quads' vertex program (K
render_device_initialize): at the map's start, once the device is there */
boolean interface_quads_halo2_initialize(void);
void interface_quads_halo2_dispose(void);
/* the screen's size in pixels for the quads that follow (K the screen view,
view_stack_activate_frame of a _view_mode_screen frame) */
void interface_quads_halo2_begin(long width, long height);
/* K text_draw_string: a string drawn in the text style (color, if not NULL,
red, green, blue tints it); clip NULL for the screen */
/* the screen transform the quads' and the HUD widgets' programs read */
void interface_quads_halo2_set_screen_transform(void);
void interface_quads_halo2_draw_string(struct short_rectangle_halo2 const *bounds, unsigned short const *string,
	struct short_rectangle_halo2 const *clip, short *position, long line_gap, real scale, real const *color);
/* K interface_render_textured_widget with the quad material: a bitmap's
region (texture coordinates per corner) over four corners in pixels, clockwise
from the top left, tinted argb */
void interface_quads_halo2_draw_bitmap(struct D3DBaseTexture *texture, real const corners[4][2],
	real const coordinates[4][2], unsigned long argb);
/* K render_state_set_blend_mode for the quads that follow
(_interface_blend_halo2_) */
void interface_quads_halo2_set_blend_mode(long mode);
/* K interface_rectangle_fill: four corners in pixels, one color */
void interface_quads_halo2_fill(real const corners[4][2], unsigned long argb);
/* K the glyph cache's counts (tests) */
void interface_quads_halo2_statistics(long *glyphs_cached, long *quads_drawn);

#endif

#endif
