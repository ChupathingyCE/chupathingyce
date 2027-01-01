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
@retail 0x121fc0, the fonts folder d:\maps\fonts\).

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

#include <stdlib.h>
#include <string.h>

/* ---------- constants */

/* (ours) the fonts beside the Xbox set's maps (the data folder's
maps_halo2_xbox, as main_halo2.c finds the maps; K d:\maps\fonts\) */
#define UI_HALO2_FONTS_DIRECTORY "d:\\maps_halo2_xbox\\fonts\\"

/* ---------- globals */

static struct
{
	boolean fonts;
	boolean quads;
} ui_halo2_globals;

/* ---------- public code */

/* at the map's start, once the device is there (K render_device_initialize
makes the glyph cache; K fonts_initialize reads the table at the game's start) */
boolean ui_halo2_map_begin(
	void)
{
	ui_halo2_map_end();
	ui_halo2_globals.fonts = fonts_halo2_initialize(UI_HALO2_FONTS_DIRECTORY);
	ui_halo2_globals.quads = interface_quads_halo2_initialize();
	text_halo2_style_reset();
	return ui_halo2_globals.fonts && ui_halo2_globals.quads;
}

void ui_halo2_map_end(
	void)
{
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

	if (!ui_halo2_globals.fonts || !ui_halo2_globals.quads)
		return;
	interface_quads_halo2_begin(width, height);
	/* K render_player_view: hud_draw_for_current_player */
	hud_halo2_render(width, height);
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
