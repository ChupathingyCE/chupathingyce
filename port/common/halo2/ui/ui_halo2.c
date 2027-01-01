/*
UI_HALO2.C

Halo 2's interface at the frame (halo2_ui.h): the fonts and the screen
quads made at the map's start, and the interface drawn over the views
before the present, as K's player view draws its HUD and then the
window manager's screens.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/fullscreen_passes.cpp (render_player_view: the scene, then
hud_draw_for_current_player, screen_flash_draw and window_manager_render),
K/src/rendering/render_single_views.cpp (render_interface_frame
@retail 0x2c8a0: a frame of the interface alone),
K/src/menus_and_screens/text/font_table_startup.cpp (fonts_initialize
@retail 0x121fc0, the fonts folder d:\maps\fonts\),
K/src/main/main_loop_frame.cpp (main_loop_run_frame: window_manager_update
before the ticks), K/src/maps/main_map_resources.cpp (the string table of
the language loaded with the map).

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
#include "../render/shader_animations_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

/* (ours) the fonts beside the Xbox set's maps (the data folder's
maps_halo2_xbox, as main_halo2.c finds the maps; K d:\maps\fonts\) */
#define UI_HALO2_FONTS_DIRECTORY "d:\\maps_halo2_xbox\\fonts\\"

/* (ours) the menus' clock step per drawn frame while the native frames run
headless: 30 frames a second, as the ticks run */
#define UI_HALO2_FRAME_MILLISECONDS 33

/* (ours) HALO_H2_ENGINE_MENU_INPUT: scripted presses for the menus */
#define UI_HALO2_SCRIPTED_PRESS_LIMIT 32

/* ---------- globals */

static struct
{
	boolean fonts;
	boolean quads;
	boolean strings;
	long frame;
	long log_frame;
	long press_count;
	struct
	{
		long frame;
		long button;
	} presses[UI_HALO2_SCRIPTED_PRESS_LIMIT];
} ui_halo2_globals;

/* ---------- private code */

static void ui_halo2_log_line(
	char const *line)
{
	platform_log("%s", line);
}

/* (ours) HALO_H2_ENGINE_MENU_INPUT="<frame>:<button>,...": a button pressed
on controller 0 at that drawn frame (a, b, start, back, up, down, left,
right); HALO_H2_ENGINE_MENU_LOG=<frame>: the windows' widgets logged then */
static void ui_halo2_scripted_input_open(
	void)
{
	static char const *const names[NUMBER_OF_UI_HALO2_BUTTONS] =
		{ "a", "b", "start", "back", "up", "down", "left", "right" };
	char const *text = getenv("HALO_H2_ENGINE_MENU_INPUT");
	char const *log_text = getenv("HALO_H2_ENGINE_MENU_LOG");

	ui_halo2_globals.log_frame = log_text && *log_text ? strtol(log_text, NULL, 10) : NONE;
	while (text && *text && ui_halo2_globals.press_count < UI_HALO2_SCRIPTED_PRESS_LIMIT)
	{
		char *end;
		long frame = strtol(text, &end, 10);
		long button;

		if (end == text || *end != ':')
			break;
		text = end + 1;
		for (button = 0; button < NUMBER_OF_UI_HALO2_BUTTONS; button++)
		{
			size_t length = strlen(names[button]);

			if (!strncmp(text, names[button], length) && (text[length] == ',' || text[length] == 0))
				break;
		}
		if (button < NUMBER_OF_UI_HALO2_BUTTONS)
		{
			ui_halo2_globals.presses[ui_halo2_globals.press_count].frame = frame;
			ui_halo2_globals.presses[ui_halo2_globals.press_count].button = button;
			ui_halo2_globals.press_count++;
		}
		text = strchr(text, ',');
		if (text)
			text++;
	}
}

/* ---------- public code */

/* at the map's start, once the device is there (K render_device_initialize
makes the glyph cache; K fonts_initialize reads the table at the game's start) */
boolean ui_halo2_map_begin(
	void)
{
	ui_halo2_map_end();
	ui_halo2_globals.fonts = fonts_halo2_initialize(UI_HALO2_FONTS_DIRECTORY);
	ui_halo2_globals.quads = interface_quads_halo2_initialize();
	ui_halo2_globals.strings = strings_halo2_initialize();
	text_halo2_style_reset();
	screens_halo2_map_begin();
	ui_halo2_scripted_input_open();
	return ui_halo2_globals.fonts && ui_halo2_globals.quads;
}

void ui_halo2_map_end(
	void)
{
	screens_halo2_map_end();
	hud_halo2_dispose();
	if (ui_halo2_globals.strings)
		strings_halo2_dispose();
	if (ui_halo2_globals.quads)
		interface_quads_halo2_dispose();
	if (ui_halo2_globals.fonts)
		fonts_halo2_dispose();
	memset(&ui_halo2_globals, 0, sizeof(ui_halo2_globals));
}

/* the interface over the frame's views, in the screen's pixels */
void ui_halo2_render(
	long width,
	long height)
{
	char const *debug_text = getenv("HALO_H2_ENGINE_TEXT");
	long i;

	if (!ui_halo2_globals.fonts || !ui_halo2_globals.quads)
		return;
	/* K main_loop_run_frame: the menus' presses and window_manager_update
	before the frame's ticks; (ours) here, once a drawn frame */
	for (i = 0; i < ui_halo2_globals.press_count; i++)
	{
		if (ui_halo2_globals.presses[i].frame == ui_halo2_globals.frame)
		{
			boolean taken = screens_halo2_button_pressed(ui_halo2_globals.presses[i].button, 0);

			platform_log("halo2 engine: menu press %ld at frame %ld: %s", ui_halo2_globals.presses[i].button,
				ui_halo2_globals.frame, taken ? "taken" : "not taken");
		}
	}
	screens_halo2_update(UI_HALO2_FRAME_MILLISECONDS);
	/* the time the shaders' time-driven curves read, the world's and the
	HUD's alike: K shader_function_evaluate (@retail 0x1b230) reads
	g_frame_parameters.time, which draw_all_views (@retail 0x2b5d0) sets
	from g_render_time for the frame the world and the HUD draw in
	(render_interface_frame @retail 0x2c8a0 leaves it 0). g_render_time
	adds the frame's game seconds (game_loop_frame_update @retail 0x137ed0,
	so it stops while the game is paused) and restarts at 0 for each map
	(render_reset_for_map @retail 0x2b540). (ours) The native frames keep no
	game seconds yet, so it counts the frames at the UI's step until render
	keeps K's clock */
	shader_animations_halo2_time_set((real)ui_halo2_globals.frame * (real)UI_HALO2_FRAME_MILLISECONDS / 1000.0f);
	interface_quads_halo2_begin(width, height);
	/* K render_player_view: hud_draw_for_current_player, then the window
	manager's screens */
	hud_halo2_render(width, height);
	screens_halo2_render(width, height);
	if (ui_halo2_globals.frame == ui_halo2_globals.log_frame)
	{
		long menu, submenu, drawn, waiting, shaded, unshaded;

		screens_halo2_statistics(&menu, &submenu, &drawn, &waiting);
		platform_log("halo2 engine: menus at frame %ld: screen %ld, submenu %ld, %ld widgets drawn, %ld waiting",
			ui_halo2_globals.frame, menu, submenu, drawn, waiting);
		screens_halo2_log_tree(ui_halo2_log_line);
		hud_halo2_statistics(&drawn, &waiting, &shaded, &unshaded);
		platform_log("halo2 engine: hud at frame %ld: %ld widgets drawn, bitmaps %ld through their shaders and %ld "
			"through the stand-in quad, %ld waiting", ui_halo2_globals.frame, drawn, shaded, unshaded, waiting);
	}
	ui_halo2_globals.frame++;
	/* (debug: HALO_H2_ENGINE_TEXT, a string in font 2 at the top left) */
	if (debug_text && *debug_text)
	{
		static real const color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		unsigned short string[256];
		struct short_rectangle_halo2 bounds;
		long i;

		for (i = 0; debug_text[i] && i < 255; i++)
			string[i] = (unsigned char)debug_text[i];
		string[i] = 0;
		bounds.top = 40;
		bounds.left = 40;
		bounds.bottom = (short)(height - 40);
		bounds.right = (short)(width - 40);
		text_halo2_set_style(2, 0, _text_justification_halo2_left, 0, color, NULL);
		interface_quads_halo2_draw_string(&bounds, string, NULL, NULL, 0, 1.0f, NULL);
	}
}

#endif
