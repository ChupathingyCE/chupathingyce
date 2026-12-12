/*
MENU_QUIT.C

The Chupathingy menus' QUIT question on the overlay (issue #1935), in
place of chupathingy/quit.xml's widgets while display.menus_engine is
"overlay": the Xbox's question box (ui.map's alert box over the shade),
"ARE YOU SURE?", the question, and B=CANCEL and A=OK in the box. The main
menu's QUIT row and its B open it (menu_screens.c's table).

A (Start, Enter) quits, as "main menu quit game" did; B (Back, Escape)
goes back to the main menu. A click on a prompt is its button; a right
click is B.
*/

#include "halo_console_features.h"
#include "halo_port_features.h"

#ifdef HALO_GUIDE

#include "cseries.h"
#include "input/input.h"
#include "interface/ui_widget.h"
#include "../src/ui_overlay.h"
#include "halo_ui_pointer.h"
#include "halo_menu_screens.h"

#include <stdio.h>
#include <string.h>

void platform_request_quit(void);

enum
{
	SOUND_FORWARD = 2,
	SOUND_BACK = 3,

	/* the screen takes no A this soon after it opens */
	OPEN_SETTLE = 300,
};

/* the look: quit.xml's places (640 by 480) */
#define BOX_X 192.0f
#define BOX_Y 176.0f
#define HEADER_X 205.0f
#define HEADER_Y 180.0f
#define TEXT_X (BOX_X + 13.0f)
#define TEXT_Y (BOX_Y + 36.0f)
#define TEXT_SIZE 21.2f
#define TEXT_LINE 21.0f
#define PROMPT_Y 310.0f
#define PROMPT_SIZE 15.6f
#define CANCEL_X 227.0f
#define OK_X 349.0f
#define COLOR_TEXT 0x2896FFFF

static struct
{
	/* the prompts' places, for the pointer */
	float cancel[4], ok[4];
} menu_quit;

static void quit_open(
	void)
{
	memset(&menu_quit, 0, sizeof(menu_quit));
}

static void quit_press(
	short button)
{
	switch (button)
	{
	case _gamepad_analog_button_a:
	case _gamepad_binary_button_start:
		if (menu_screens_open_time() < OPEN_SETTLE)
			break;
		ui_play_audio_feedback_sound(SOUND_FORWARD);
		platform_request_quit();
		break;
	case _gamepad_analog_button_b:
	case _gamepad_binary_button_back:
		ui_play_audio_feedback_sound(SOUND_BACK);
		menu_screens_close();
		break;
	default:
		break;
	}
}

static boolean inside(
	float const box[4],
	short x,
	short y)
{
	return box[2] > box[0] && x >= box[0] && x < box[2] && y >= box[1] && y < box[3];
}

static void quit_pointer(
	struct halo_ui_pointer const *pointer)
{
	if (pointer->right_clicks)
	{
		quit_press(_gamepad_analog_button_b);
		return;
	}
	if (!pointer->left_clicks)
		return;
	if (inside(menu_quit.cancel, pointer->click_x, pointer->click_y))
		quit_press(_gamepad_analog_button_b);
	else if (inside(menu_quit.ok, pointer->click_x, pointer->click_y))
		quit_press(_gamepad_analog_button_a);
}

/* a small prompt as the box's: the button, then "=WORD"; its place */
static void prompt(
	int glyph,
	char const *word,
	float x,
	float box[4],
	unsigned int alpha)
{
	unsigned int color = (COLOR_TEXT & 0xFFFFFF00) | alpha;
	float width = ui_overlay_button(glyph, UI_PROMPT_BUTTON_SIZE_SMALL, x, PROMPT_Y + 3.5f, 0xFFFFFF00 | alpha) + 1.0f;

	/* (the "=" close to the word, as the widgets' pictures have it) */
	width += ui_overlay_text(UI_FONT_MENU, PROMPT_SIZE, x + width, PROMPT_Y + 1.5f, UI_ALIGN_LEFT, color, "=") - 2.5f;
	width += ui_overlay_text(UI_FONT_MENU, PROMPT_SIZE, x + width, PROMPT_Y + 1.5f, UI_ALIGN_LEFT, color, word);
	box[0] = x - 2.0f;
	box[1] = PROMPT_Y - 3.0f;
	box[2] = x + width + 2.0f;
	box[3] = PROMPT_Y + 18.0f;
}

void menu_screens_question(
	char const *header,
	char const *text,
	char const *cancel_word,
	char const *ok_word,
	float width,
	float cancel[4],
	float ok[4],
	unsigned int alpha)
{
	unsigned int color = (COLOR_TEXT & 0xFFFFFF00) | alpha;
	float y = TEXT_Y;

	/* (the shade over the screen under it, then the box: ui.map's, else
	ours) */
	if (!menu_picture("ui\\shell\\bitmaps\\semi_transparent_grey", 0, -400.0f, 0.0f, 1440.0f, 480.0f, 0xFFFFFF00 | alpha))
		ui_overlay_rect(-400.0f, 0.0f, 1440.0f, 480.0f, 0.0f, 0x00000080 * alpha / 0xFF);
	/* (at its own size, as the widget draws it, or stretched across a
	wider widget) */
	if (!menu_picture("ui\\shell\\bitmaps\\alert_bkd", 0, BOX_X, BOX_Y, width, 0.0f, 0xFFFFFF00 | alpha))
		menu_picture("pc\\bitmaps\\alert_bkd", 0, BOX_X, BOX_Y, width, 0.0f, 0xFFFFFF00 | alpha);
	ui_overlay_text(UI_FONT_MENU, TEXT_SIZE, HEADER_X, HEADER_Y, UI_ALIGN_LEFT, color, header);
	while (text && *text)
	{
		char line[128];
		size_t length = strcspn(text, "\n");

		snprintf(line, sizeof(line), "%.*s", (int)length, text);
		ui_overlay_text(UI_FONT_MENU, TEXT_SIZE, TEXT_X, y, UI_ALIGN_LEFT, color, line);
		y += TEXT_LINE;
		text += length;
		if (*text)
			text++;
	}
	if (cancel_word)
		prompt(UI_BUTTON_B, cancel_word, CANCEL_X, cancel, alpha);
	if (ok_word)
		prompt(UI_BUTTON_A, ok_word, OK_X, ok, alpha);
}

static void quit_render(
	void)
{
	menu_screens_question("ARE YOU SURE?", "Are you sure you want\nto quit Halo?", "CANCEL", "OK", 0.0f, menu_quit.cancel,
		menu_quit.ok, 0xFF);
}

struct menu_screen_class const menu_quit_screen =
{
	"pc\\chupathingy\\quit_screen",
	"quit",
	FALSE,
	quit_open,
	quit_press,
	quit_pointer,
	quit_render,
	NULL,
	NULL,
};

#endif
