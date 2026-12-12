/*
HALO_MENU_SCREENS.H

The Chupathingy menus' screens drawn on the overlay, as the Delta Guide is
(port/linux/game/menu_screens.c): Video Setup, Audio Setup, Network Setup
and Delta Privacy, and the screens of the other files in its table, in
place of their widgets while display.menus_engine is "overlay". Only with HALO_GUIDE (not on the
consoles, which have the Xbox's menus).
*/

#ifndef HALO_MENU_SCREENS_H
#define HALO_MENU_SCREENS_H

struct halo_ui_pointer;

/* the page of widgets named (its tag's name, "pc\\chupathingy\\settings\\
video_settings_screen") opened on the overlay instead, when
display.menus_engine says so: TRUE if it was */
boolean menu_screens_open_in_place_of(char const *tag_name);
/* whether one is up, taking the input; each frame: update (debug.menu_open's
"settings/video" and so on, to look at one), process, the pointer, render */
boolean menu_screens_active(void);
void menu_screens_update(boolean menu_open);
void menu_screens_process(void);
void menu_screens_pointer(struct halo_ui_pointer const *pointer);
void menu_screens_render(void);
/* whether the menus under the screen up are drawn (a question's, over the
screen it was asked from), or not (a page's, which covers them) */
boolean menu_screens_over_menus(void);

/* ---------- the screens of the other files

A screen of the Chupathingy menus drawn by code: the widget it stands in for
(its tag's name), debug.menu_open's name for it, whether the menus are drawn
under it, and what it does when it opens, when a button is pressed (the
d-pad's and the stick's repeated while held, the others once), at the
pointer, and each frame to draw it. menu_screens.c's table lists them; one
is up at a time, until it calls menu_screens_close. */
struct menu_screen_class
{
	char const *tag_name;
	char const *debug_name;
	boolean over_menus;
	void (*open)(void);
	void (*press)(short button);
	void (*pointer)(struct halo_ui_pointer const *pointer);
	void (*render)(void);
	/* back after a screen of widgets it opened closed, or one of the table
	(NULL: nothing to do) */
	void (*resume)(void);
	/* each frame before the input: TRUE when it took the input itself (a
	key or button asked for), and the screen gets none (NULL: never) */
	boolean (*process)(void);
};

void menu_screens_close(void);
/* a screen of widgets (one not drawn on the overlay yet: CHANGE NAME's)
opened from the screen of the table up, over the menus under it; the screen
comes back when it closes. FALSE if it didn't open */
boolean menu_screens_open_widget(char const *name);
/* whether a screen waits so (the main menu, back under it, leaves the
profile being edited alone) */
boolean menu_screens_waiting(void);
/* milliseconds since the screen up opened (it takes no A at first: the A
that opened it) */
unsigned long menu_screens_open_time(void);

/* a page laid out as the settings pages (Video Setup's), its parts: the
title (NULL: none), the band and the prompts' bar; a row's back from y, height high,
lit when chosen (at the pages' left and width); a value's arrow, left
(direction -1) or right (1), x its middle and y its top; text's size made
smaller to fit width (never cut); and the help under the rows, broken to
fit, from top */
void menu_screens_page_frame(char const *title);
void menu_screens_row_back(float y, float height, boolean lit);
void menu_screens_arrow(float x, float y, short direction);
float menu_screens_fitted_size(int font, float size, float width, char const *text);
void menu_screens_help(char const *help, float top, unsigned int color);

/* ---------- pictures (menu_pictures.c)

A bitmap of the game's, by its tag's name (ui.map's "ui\\shell\\bitmaps\\
alert_bkd", or the menus' own "pc\\..."), its index-th picture: drawn at x, y
(the menus' 640 by 480), width by height (0: the bitmap's own size), tinted
by color (0xFFFFFFFF as it is); FALSE when there is none. The menus' own art
is drawn from its PNG, at the window's resolution. _part draws the share
from u0, v0 to u1, v1 (0 to 1); _size gives a picture's size in the menus'
pixels. */
boolean menu_picture(char const *name, short index, float x, float y, float width, float height, unsigned int color);
boolean menu_picture_part(char const *name, short index, float u0, float v0, float u1, float v1, float x, float y,
	float width, float height, unsigned int color);
boolean menu_picture_size(char const *name, short index, short *width, short *height);
/* as a widget from x0, y0 to x1, y1 draws its bitmap: one to a texel from
its top left, cut at the widget's edges (a frame of ui.map's the menus scale:
at its size and place, menu_tags.c) */
boolean menu_picture_in_widget(char const *name, short index, float x0, float y0, float x1, float y1,
	unsigned int color);

#endif
