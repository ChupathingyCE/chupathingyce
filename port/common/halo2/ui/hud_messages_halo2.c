/*
HUD_MESSAGES_HALO2.C

Halo 2's HUD messages (halo2_ui.h): each local player's queue of four
messages (a game event's, or a count that grows, as "+2 Kills") and the
timed event line near the bottom of the view, which fades out. The queue
draws newest first below the top left corner of the safe area; each
message keeps the HUD's opacity for the HUD globals' display time and fades
over their fade time.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/hud/hud_message_display.cpp,
K/src/menus_and_screens/hud/hud.cpp (hud_reset_for_map,
hud_tick_all_players), K/src/menus_and_screens/hud/player_marker_color.cpp;
each function cites its original.

What isn't here yet, each where Kirk has it: the action prompt and its
flash (K hud_prompt_set_text, hud_update_action_prompt), the tutorial and
the timed map message (K hud_set_tutorial_message, hud_start_timed_message),
the script countdown (K hud_timer_start), the game status line under the
event line (K game_engine_get_status_text), split screen's smaller font
and shorter queue (one view here), the alternate marker color of the
Elite models (K new_hud_is_alternate_style) and K text_string_is_ready
(our glyph cache makes glyphs as they are drawn).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include "halo2_ui.h"
#include "main/main_halo2.h"
#include "tag_files/tag_groups.h"
#include "../definitions/definitions_halo2.h"
#include "../definitions/globals_definitions_halo2.h"
#include "../definitions/hud_definitions_halo2.h"
#include "../definitions/ui_definitions_halo2.h"
#include "game/game_engine_events_halo2.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K k_hud_user_count */
	HUD_MESSAGES_HALO2_USER_COUNT = 4,
	/* K k_hud_message_count, k_hud_message_length */
	HUD_MESSAGES_HALO2_COUNT = 4,
	HUD_MESSAGES_HALO2_LENGTH = 0x3F,
	/* K's fonts for the messages (text_set_style's numbers) */
	HUD_MESSAGES_HALO2_FONT = 6,
	/* K's places, in pixels of the HUD's screen */
	HUD_MESSAGES_HALO2_TOP_OFFSET = 60,
	HUD_MESSAGES_HALO2_EVENT_LINE_BOTTOM_OFFSET = 40,
	HUD_MESSAGES_HALO2_BOX_LINE_COUNT = 5,
	HUD_MESSAGES_HALO2_MEASURE_SIZE = 1000,
};

#define HUD_MESSAGES_HALO2_MESSAGE_FADE_POWER 1.9f
#define HUD_MESSAGES_HALO2_EVENT_FADE_POWER 0.4f

/* K g_hud_marker_style_colors[_hud_marker_style_default] (ctf_assault.cpp):
alpha, red, green, blue */
static real const hud_messages_halo2_marker_color[4] = { 1.0f, 0.45882353f, 0.7294118f, 1.0f };

/* ---------- structures */

/* K s_hud_message */
struct hud_message_halo2
{
	long time; /* the last update, in game ticks */
	unsigned short text[HUD_MESSAGES_HALO2_LENGTH];
	boolean active;
	unsigned char sequence; /* breaks ties between the same tick's */
	boolean has_count;
	boolean expired;
	short count;
};

/* K s_hud_player, the queue and the event line */
struct hud_messages_halo2_player
{
	struct hud_message_halo2 messages[HUD_MESSAGES_HALO2_COUNT];
	long event_set_time;
	unsigned short event_text[HUD_MESSAGES_HALO2_LENGTH];
	boolean was_event_set;
	unsigned char event_sequence;
	long event_start_time;
	long event_duration_ticks;
};

/* K s_hud_state, the parts here */
static struct
{
	struct hud_messages_halo2_player players[HUD_MESSAGES_HALO2_USER_COUNT];
	unsigned char next_sequence;
	/* (ours) the messages drawn last frame, and whether the event line was */
	long drawn;
	boolean event_drawn;
} hud_messages_halo2;

/* ---------- private code */

static long hud_messages_halo2_now(
	void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

static void hud_messages_halo2_copy(
	unsigned short *destination,
	unsigned short const *source,
	long capacity)
{
	long i;

	/* K unicode_string_copy: at most capacity - 1 characters and the zero */
	for (i = 0; source && i < capacity - 1 && source[i]; i++)
		destination[i] = source[i];
	destination[i] = 0;
}

static boolean hud_messages_halo2_equal(
	unsigned short const *first,
	unsigned short const *second)
{
	long i;

	/* K wcsncmp(first, second, k_hud_message_length) */
	for (i = 0; i < HUD_MESSAGES_HALO2_LENGTH; i++)
	{
		if (first[i] != second[i])
			return FALSE;
		if (!first[i])
			break;
	}
	return TRUE;
}

static struct hud_messages_halo2_player *hud_messages_halo2_player(
	long local_player_index)
{
	if (local_player_index < 0 || local_player_index >= HUD_MESSAGES_HALO2_USER_COUNT)
		return NULL;
	return &hud_messages_halo2.players[local_player_index];
}

/* the map's HUD globals (K g_hud_tag_settings, hud_reset_for_map: the
interface list's hud globals), NULL without them */
static struct hud_globals_definition_halo2 const *hud_messages_halo2_settings(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct ui_tag_references_halo2 const *references;

	if (!globals || globals->interface_tags.count <= 0)
		return NULL;
	references = TAG_BLOCK_HALO2_GET(&globals->interface_tags, 0, struct ui_tag_references_halo2 const);
	if (!references || references->interface_assets[_interface_tag_halo2_hud_globals].index == NONE)
		return NULL;
	return tag_get(HUD_GLOBALS_HALO2_GROUP_TAG, references->interface_assets[_interface_tag_halo2_hud_globals].index);
}

/* K hud_message_select_slot (@retail 0x24ccdb): the first free slot or
matching counting message, else the oldest, taken */
static struct hud_message_halo2 *hud_messages_halo2_select_slot(
	struct hud_messages_halo2_player *player,
	unsigned short const *text,
	unsigned short const *plural_text)
{
	long oldest_time = LONG_MAX;
	short oldest_index = 0;
	short i;

	for (i = 0; i < HUD_MESSAGES_HALO2_COUNT; i++)
	{
		struct hud_message_halo2 *message = &player->messages[i];

		if (!message->active)
			return message;
		if (message->has_count && !message->expired && text && plural_text &&
			hud_messages_halo2_equal(message->text, message->count > 1 ? plural_text : text))
			return message;
		if (oldest_time > message->time)
		{
			oldest_time = message->time;
			oldest_index = i;
		}
	}
	player->messages[oldest_index].active = FALSE;
	return &player->messages[oldest_index];
}

/* K hud_message_compare (@retail 0x24cd7a): newest first, then by
sequence; an active second before an inactive first */
static int hud_messages_halo2_compare(
	void const *first,
	void const *second)
{
	struct hud_message_halo2 const *first_message = first;
	struct hud_message_halo2 const *second_message = second;
	int result;

	if (second_message->active && !first_message->active)
		return 1;
	result = (int)(second_message->time - first_message->time);
	if (!result)
		result = (int)second_message->sequence - (int)first_message->sequence;
	return result;
}

/* ---------- public code */

void hud_messages_halo2_reset(
	void)
{
	memset(&hud_messages_halo2, 0, sizeof(hud_messages_halo2));
}

void hud_messages_halo2_add_count(
	long local_player_index,
	unsigned short const *text,
	unsigned short const *plural_text,
	long count)
{
	struct hud_messages_halo2_player *player = hud_messages_halo2_player(local_player_index);
	struct hud_message_halo2 *message;

	if (!player)
		return;
	message = hud_messages_halo2_select_slot(player, text, plural_text);
	if (!message->active)
		message->count = 0;
	message->count = (short)(message->count + count);
	hud_messages_halo2_copy(message->text, message->count > 1 ? plural_text : text, HUD_MESSAGES_HALO2_LENGTH);
	message->has_count = TRUE;
	message->expired = FALSE;
	message->time = hud_messages_halo2_now();
	message->active = TRUE;
	message->sequence = hud_messages_halo2.next_sequence++;
}

void hud_messages_halo2_queue_text(
	long local_player_index,
	unsigned short const *text)
{
	struct hud_messages_halo2_player *player = hud_messages_halo2_player(local_player_index);
	struct hud_message_halo2 *message;

	if (!player || !text || !*text)
		return;
	message = hud_messages_halo2_select_slot(player, NULL, NULL);
	hud_messages_halo2_copy(message->text, text, HUD_MESSAGES_HALO2_LENGTH);
	message->time = hud_messages_halo2_now();
	message->active = TRUE;
	message->has_count = FALSE;
	message->expired = FALSE;
	message->sequence = hud_messages_halo2.next_sequence++;
}

void hud_messages_halo2_set_timed_event_text(
	long local_player_index,
	unsigned short const *text,
	long duration_ticks)
{
	struct hud_messages_halo2_player *player = hud_messages_halo2_player(local_player_index);

	if (!player)
		return;
	hud_messages_halo2_copy(player->event_text, text, HUD_MESSAGES_HALO2_LENGTH);
	player->event_set_time = hud_messages_halo2_now();
	player->was_event_set = TRUE;
	player->event_sequence = hud_messages_halo2.next_sequence++;
	player->event_start_time = hud_messages_halo2_now();
	player->event_duration_ticks = duration_ticks;
}

/* K hud_tick_all_players (hud.cpp @retail 0x1917b2), the messages' part:
the tick's sequence starts over, then K hud_messages_update (@retail
0x24cdd8) for each local player: messages past their display and fade go.
(K's cutscene and HUD-visibility tests come with those) */
void hud_messages_halo2_tick(
	void)
{
	struct hud_globals_definition_halo2 const *settings = hud_messages_halo2_settings();
	struct main_halo2_game_time *time = main_halo2_game_time();
	long user, i;

	hud_messages_halo2.next_sequence = 0;
	if (!settings || !time)
		return;
	for (user = 0; user < HUD_MESSAGES_HALO2_USER_COUNT; user++)
	{
		for (i = 0; i < HUD_MESSAGES_HALO2_COUNT; i++)
		{
			struct hud_message_halo2 *message = &hud_messages_halo2.players[user].messages[i];

			if (message->active && (real)(time->game_time - message->time) * time->seconds_per_tick >=
				settings->fade_time + settings->display_time)
			{
				message->time = NONE;
				message->active = FALSE;
			}
		}
	}
}

/* K hud_draw_player_messages (@retail 0x24cf66), the queue and the event
line: in the HUD's screen of 480 pixels high, scaled by scale to the
view's pixels, safe_area its left, top, right and bottom */
void hud_messages_halo2_render(
	long local_player_index,
	real scale,
	real const *safe_area)
{
	struct hud_globals_definition_halo2 const *settings = hud_messages_halo2_settings();
	struct hud_messages_halo2_player *player = hud_messages_halo2_player(local_player_index);
	struct main_halo2_game_time *time = main_halo2_game_time();
	long line_height = fonts_halo2_line_spacing(HUD_MESSAGES_HALO2_FONT);
	struct short_rectangle_halo2 bounds, ink, cursor;
	real color[4], shadow[4];
	real top;
	short i;

	hud_messages_halo2.drawn = 0;
	hud_messages_halo2.event_drawn = FALSE;
	if (!settings || !player || !time)
		return;
	/* the queue, newest first, below the top left anchor */
	top = safe_area[1] + HUD_MESSAGES_HALO2_TOP_OFFSET;
	qsort(player->messages, HUD_MESSAGES_HALO2_COUNT, sizeof(struct hud_message_halo2), hud_messages_halo2_compare);
	for (i = 0; i < HUD_MESSAGES_HALO2_COUNT; i++)
	{
		struct hud_message_halo2 *message = &player->messages[i];
		real age;
		long message_height;

		if (!message->active)
			break;
		age = (real)(time->game_time - message->time) * time->seconds_per_tick;
		memcpy(color, hud_messages_halo2_marker_color, sizeof(color));
		shadow[0] = 1.0f;
		shadow[1] = shadow[2] = shadow[3] = 0.0f;
		if (age > settings->display_time && settings->fade_time > 0.0f)
		{
			real remaining = 1.0f - (age - settings->display_time) / settings->fade_time;
			real fade = remaining < 0.0f ? 0.0f : remaining > 1.0f ? 1.0f : remaining;
			real factor = (real)pow((double)fade, (double)HUD_MESSAGES_HALO2_MESSAGE_FADE_POWER);

			color[0] *= factor;
			shadow[0] *= factor;
		}
		text_halo2_set_style(HUD_MESSAGES_HALO2_FONT, NONE, _text_justification_halo2_left, 0, color, shadow);
		/* K hud_measure_message_text (@retail 0x24ce9d) in the view's pixels */
		bounds.left = (short)(safe_area[0] * scale);
		bounds.top = (short)(top * scale);
		bounds.right = (short)((safe_area[0] + HUD_MESSAGES_HALO2_MEASURE_SIZE) * scale);
		bounds.bottom = (short)((top + HUD_MESSAGES_HALO2_MEASURE_SIZE) * scale);
		text_halo2_measure_string(message->text, &bounds, &ink, &cursor, scale);
		message_height = ink.bottom > ink.top ? (long)((real)(ink.bottom - ink.top) / scale) : 0;
		/* (K: a count message's text reads its count through
		parse_text_substitutions; ours keeps the text as formatted) */
		interface_quads_halo2_draw_string(&bounds, message->text, NULL, NULL, 0, scale, NULL);
		hud_messages_halo2.drawn++;
		top = (real)message_height * settings->line_spacing + top;
	}
	/* the event line near the bottom, while it fades */
	if (time->game_time >= player->event_start_time &&
		time->game_time < player->event_start_time + player->event_duration_ticks)
	{
		long duration = player->event_duration_ticks ? player->event_duration_ticks : 1;
		real fade = (real)pow(1.0 - (double)(time->game_time - player->event_start_time) / (double)duration,
			(double)HUD_MESSAGES_HALO2_EVENT_FADE_POWER);
		real line_top = safe_area[3] - HUD_MESSAGES_HALO2_EVENT_LINE_BOTTOM_OFFSET;

		memcpy(color, hud_messages_halo2_marker_color, sizeof(color));
		color[0] = fade;
		shadow[0] = fade;
		shadow[1] = shadow[2] = shadow[3] = 0.0f;
		text_halo2_set_style(HUD_MESSAGES_HALO2_FONT, NONE, _text_justification_halo2_center, 0, color, shadow);
		bounds.left = (short)(safe_area[0] * scale);
		bounds.right = (short)(safe_area[2] * scale);
		bounds.top = (short)(line_top * scale);
		bounds.bottom = (short)((line_top + line_height * HUD_MESSAGES_HALO2_BOX_LINE_COUNT) * scale);
		interface_quads_halo2_draw_string(&bounds, player->event_text, NULL, NULL, 0, scale, NULL);
		hud_messages_halo2.event_drawn = TRUE;
	}
}

void hud_messages_halo2_log(
	long local_player_index,
	char const *when)
{
	struct hud_messages_halo2_player *player = hud_messages_halo2_player(local_player_index);
	long i;

	if (!player)
		return;
	for (i = 0; i < HUD_MESSAGES_HALO2_COUNT; i++)
	{
		struct hud_message_halo2 const *message = &player->messages[i];
		char line[160];

		if (!message->active)
			continue;
		game_engine_events_halo2_text_for_log(message->text, line, sizeof(line));
		platform_log("halo2 hud message: %s: user %ld slot %ld: \"%s\" at %ld (count %d)", when, local_player_index, i,
			line, message->time, message->has_count ? (int)message->count : 0);
	}
	if (player->was_event_set)
	{
		char line[160];

		game_engine_events_halo2_text_for_log(player->event_text, line, sizeof(line));
		platform_log("halo2 hud message: %s: user %ld event line: \"%s\" from %ld for %ld", when, local_player_index, line,
			player->event_start_time, player->event_duration_ticks);
	}
	platform_log("halo2 hud message: %s: user %ld drew %ld messages%s last frame", when, local_player_index,
		hud_messages_halo2.drawn, hud_messages_halo2.event_drawn ? " and the event line" : "");
}

#endif
