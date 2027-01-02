/*
GAME_ENGINE_EVENTS_HALO2.C

Halo 2's multiplayer events (game_engine_events_halo2.h): for each local
recipient, the response in the multiplayer globals' runtime block that fits
the event and their part in it, its message and timed text with the names
and scores put in (the HUD's, port/common/halo2/ui/hud_messages_halo2.c)
and its sound (the announcer's queue, source/sound/game_event_sounds_halo2.c).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/game_rules/game_engine_event_responses.cpp; each function cites its
original.

Ours: the game's language is English (the strings' and the sounds'); the
local tokens read local user 0's player (K the render view's user, one view
here); a player's name isn't run through K parse_text_substitutions (the
names have no substitution glyphs); every sent event and every response
presented is logged ("halo2 game event:"), for the lab tests.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "game/game_engine_events_halo2.h"
#include "game/game_engine_halo2.h"
#include "game/game_engine_halo2_types.h"
#include "game/game_variants_halo2.h"
#include "game/players_halo2.h"
#include "main/main_halo2.h"
#include "sound/game_event_sounds_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/globals_definitions_halo2.h"
#include "../../port/common/halo2/definitions/text_definitions_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K e_event_audience */
	_event_audience_cause_player = 0,
	_event_audience_cause_team,
	_event_audience_effect_player,
	_event_audience_effect_team,
	_event_audience_anyone,

	/* K e_event_condition */
	_event_condition_cause_player = 1,
	_event_condition_cause_team,
	_event_condition_effect_player,
	_event_condition_effect_team,

	/* K k_no_team_name: the name for no team follows the eight teams' */
	GAME_EVENT_HALO2_NO_TEAM_NAME = 8,
	/* K k_language_count, and English (ours: the game's language) */
	GAME_EVENT_HALO2_LANGUAGE_COUNT = 9,
	GAME_EVENT_HALO2_LANGUAGE = 0,
	/* K k_variant_team_limit */
	GAME_EVENT_HALO2_TEAM_LIMIT = 8,
	/* K k_lowest_score */
	GAME_EVENT_HALO2_LOWEST_SCORE = -0x7FFFFFFF - 1,

	/* K 'mulg' and s_multiplayer_globals_data's size */
	GAME_EVENT_HALO2_MULTIPLAYER_GLOBALS_TAG = 0x6D756C67,
	GAME_EVENT_HALO2_MULTIPLAYER_DATA_SIZE = 0x568,
	/* K s_event_globals: the strings' tag index at +0x8C, the responses'
	blocks from +0x98 */
	GAME_EVENT_HALO2_GLOBALS_STRINGS_OFFSET = 0x8C,
	GAME_EVENT_HALO2_GLOBALS_BLOCKS_OFFSET = 0x98,
	/* K s_multiplayer_globals_element::team_names.tag_index */
	GAME_EVENT_HALO2_UNIVERSAL_TEAM_NAMES_OFFSET = 0xC,
	GAME_EVENT_HALO2_UNIVERSAL_SIZE = 0x20,

	/* K e_match_engine, for the opponent score's units */
	GAME_EVENT_HALO2_ENGINE_ODDBALL = 3,
	GAME_EVENT_HALO2_ENGINE_KING = 4,
	GAME_EVENT_HALO2_ENGINE_TERRITORIES = 8,
};

/* ---------- structures */

/* K s_event_sound: a tag reference, one per language */
struct game_event_sound_halo2
{
	long group;
	long index;
};

/* K s_event_sound_permutation (0x50) */
struct game_event_sound_permutation_halo2
{
	unsigned char flags; /* bit 0 uses the sound queue */
	unsigned char unknown01[3];
	struct game_event_sound_halo2 sounds[GAME_EVENT_HALO2_LANGUAGE_COUNT];
	real weight;
};
HALO2_CHECK_SIZE(struct game_event_sound_permutation_halo2, 0x50);

/* K s_event_response (0xA8): what one audience sees and hears of one
kind of event */
struct game_event_response_halo2
{
	unsigned char flags; /* bit 0 plural */
	unsigned char unknown01[3];
	short subtype;
	short audience; /* _event_audience_ */
	unsigned char unknown08[4];
	long message_string_id;
	short required; /* _event_condition_ */
	short excluded;
	long timed_text_string_id;
	long text_display_seconds;
	long plural_string_id;
	unsigned char unknown20[0x3C - 0x20];
	real sound_delay; /* seconds, for a queued sound */
	unsigned char sound_flags; /* bit 0 uses the sound queue */
	unsigned char unknown41[3];
	struct game_event_sound_halo2 sounds[GAME_EVENT_HALO2_LANGUAGE_COUNT];
	unsigned char unknown8c[0xA0 - 0x8C];
	struct tag_block_halo2 permutations; /* game_event_sound_permutation_halo2 */
};
HALO2_CHECK_OFFSET(struct game_event_response_halo2, message_string_id, 0xC);
HALO2_CHECK_OFFSET(struct game_event_response_halo2, plural_string_id, 0x1C);
HALO2_CHECK_OFFSET(struct game_event_response_halo2, sound_delay, 0x3C);
HALO2_CHECK_OFFSET(struct game_event_response_halo2, sounds, 0x44);
HALO2_CHECK_OFFSET(struct game_event_response_halo2, permutations, 0xA0);
HALO2_CHECK_SIZE(struct game_event_response_halo2, 0xA8);

/* ---------- globals */

static struct game_engine_events_halo2_statistics game_engine_events_halo2_counts;
/* (ours) K g_random_seeds->local_seed, the permutations' draw: local, no
game state */
static unsigned long game_engine_events_halo2_local_seed = 0x2A1F3C5DUL;

/* ---------- private code: wide strings (the game's are 16-bit) */

static long game_event_halo2_length(
	unsigned short const *string)
{
	long length = 0;

	while (string[length])
		length++;
	return length;
}

/* wcsncmp: the literal's terminator counts as a character */
static boolean game_event_halo2_token_is(
	char const *name,
	unsigned short const *token,
	long token_length)
{
	long i;

	for (i = 0; i < token_length; i++)
	{
		unsigned short character = (unsigned short)(unsigned char)name[i];

		if (character != token[i])
			return FALSE;
		if (!character)
			return TRUE;
	}
	return TRUE;
}

static void game_event_halo2_copy(
	unsigned short *destination,
	unsigned short const *source,
	long count)
{
	long i;

	for (i = 0; i < count && source[i]; i++)
		destination[i] = source[i];
	for (; i < count; i++)
		destination[i] = 0;
}

/* K unicode_string_format_get_length(destination, remaining, L"%s", text):
the text written up to the room, its length; -1 if it didn't fit */
static long game_event_halo2_put(
	unsigned short *destination,
	long remaining,
	unsigned short const *text)
{
	long length = game_event_halo2_length(text);

	if (length > remaining)
	{
		game_event_halo2_copy(destination, text, remaining);
		return -1;
	}
	game_event_halo2_copy(destination, text, length);
	return length;
}

/* for the game types' tokens (get_event_token_text) */
boolean game_engine_event_halo2_token_is(
	char const *name,
	unsigned short const *token,
	long token_length)
{
	return game_event_halo2_token_is(name, token, token_length);
}

long game_engine_event_halo2_put_text(
	unsigned short *destination,
	long remaining,
	unsigned short const *text)
{
	return game_event_halo2_put(destination, remaining, text);
}

static void game_event_halo2_from_ascii(
	unsigned short *destination,
	long capacity,
	char const *text)
{
	long i;

	for (i = 0; i < capacity - 1 && text[i]; i++)
		destination[i] = (unsigned short)(unsigned char)text[i];
	destination[i] = 0;
}

/* ---------- private code: the tags */

/* K g_tag_instances[multiplayer_globals_tag_index]: the multiplayer
globals' tag, NULL without it */
static unsigned char const *game_event_halo2_multiplayer_globals(
	void)
{
	struct globals_halo2 *tags = globals_halo2_get();

	if (!tags || tags->multiplayer_globals_tag_index == NONE)
		return NULL;
	return tag_get(GAME_EVENT_HALO2_MULTIPLAYER_GLOBALS_TAG, tags->multiplayer_globals_tag_index);
}

/* K ((s_multiplayer_globals *)...)->globals: the runtime block's first
element, NULL without it */
static unsigned char const *game_event_halo2_event_globals(
	void)
{
	unsigned char const *multiplayer = game_event_halo2_multiplayer_globals();

	return multiplayer ? tag_block_halo2_element((struct tag_block_halo2 const *)(multiplayer + 0x8), 0,
		GAME_EVENT_HALO2_MULTIPLAYER_DATA_SIZE) : NULL;
}

static long game_event_halo2_read_long(
	unsigned char const *bytes)
{
	int32_t value;

	memcpy(&value, bytes, sizeof(value));
	return (long)value;
}

static struct player_halo2 *game_event_halo2_player(
	long player_index)
{
	return player_index == NONE ? NULL : player_halo2_get(player_index);
}

static long game_event_halo2_player_team(
	long player_index)
{
	struct player_halo2 *player = game_event_halo2_player(player_index);

	return player ? (long)game_engine_halo2_player_team(player) : NONE;
}

/* (ours) K the render view's local user: user 0's player, NONE for none */
static long game_event_halo2_local_player(
	void)
{
	struct players_halo2_globals *globals = players_halo2_globals();

	return globals ? globals->players_by_user[0] : NONE;
}

/* ---------- private code: the responses */

/* K game_engine_event_find_response (@retail 0x19df10): the first
response in tag order that fits the event, the audience and the player,
NULL for none (a group without a block, 5 and 7, has none) */
static struct game_event_response_halo2 const *game_event_halo2_find_response(
	struct game_engine_event_halo2 const *event,
	long player_index,
	long audience)
{
	unsigned char const *globals = game_event_halo2_event_globals();
	struct tag_block_halo2 const *block;
	long player_team = game_event_halo2_player_team(player_index);
	long i;

	if (!globals || event->type < 0 || event->type >= GAME_EVENT_HALO2_GROUP_COUNT || event->type == 5 ||
		event->type == 7)
		return NULL;
	block = (struct tag_block_halo2 const *)(globals + GAME_EVENT_HALO2_GLOBALS_BLOCKS_OFFSET +
		event->type * (long)sizeof(struct tag_block_halo2));
	for (i = 0; i < block->count; i++)
	{
		struct game_event_response_halo2 const *response =
			tag_block_halo2_element(block, i, sizeof(struct game_event_response_halo2));
		boolean has_required_participant = TRUE;
		boolean match;

		if (!response)
			break;
		if (response->subtype != event->subtype || response->audience != audience)
			continue;
		switch (response->required)
		{
		case _event_condition_cause_player: has_required_participant = event->cause_player_index != NONE; break;
		case _event_condition_cause_team: has_required_participant = event->cause_team != NONE; break;
		case _event_condition_effect_player: has_required_participant = event->effect_player_index != NONE; break;
		case _event_condition_effect_team: has_required_participant = event->effect_team != NONE; break;
		}
		switch (response->excluded)
		{
		case _event_condition_cause_player:
			match = has_required_participant && event->cause_player_index != player_index;
			break;
		case _event_condition_cause_team:
			match = has_required_participant && event->cause_team != player_team;
			break;
		case _event_condition_effect_player:
			match = has_required_participant && event->effect_player_index != player_index;
			break;
		case _event_condition_effect_team:
			match = has_required_participant && event->effect_team != player_team;
			break;
		default:
			match = has_required_participant;
			break;
		}
		if (match)
			return response;
	}
	return NULL;
}

/* K s_event_name_buffer::game_engine_event_player_name (@retail 0x19ea60):
at most the name's 32 characters */
static void game_event_halo2_player_name(
	long player_index,
	unsigned short *text)
{
	struct player_halo2 *player = game_event_halo2_player(player_index);

	text[0] = 0;
	if (player)
	{
		game_event_halo2_copy(text, player->settings.name, PLAYER_HALO2_NAME_CAPACITY);
		text[PLAYER_HALO2_NAME_CAPACITY] = 0;
	}
}

/* K s_event_name_buffer::game_engine_event_team_name (@retail 0x19eae0):
the universal block's team names, NONE the ninth (no team) */
static void game_event_halo2_team_name(
	long team,
	unsigned short *text)
{
	unsigned char const *multiplayer = game_event_halo2_multiplayer_globals();
	unsigned char const *universal = multiplayer ?
		tag_block_halo2_element((struct tag_block_halo2 const *)multiplayer, 0, GAME_EVENT_HALO2_UNIVERSAL_SIZE) : NULL;
	long team_names, number;

	text[0] = 0;
	if (!universal)
		return;
	team_names = game_event_halo2_read_long(universal + GAME_EVENT_HALO2_UNIVERSAL_TEAM_NAMES_OFFSET);
	if (team_names == NONE)
		return;
	number = team == NONE ? GAME_EVENT_HALO2_NO_TEAM_NAME : team;
	/* K string_get_number_handle (@retail 0x19fd00): 0 to 9, then 10 on */
	strings_halo2_copy(team_names, number < 10 ? 0x100030AL + number : 0x2000314L + (number - 10), text);
}

/* K game_engine_event_expand_token (@retail 0x19e1c0): one token's text,
the characters written; the first eligible name the token starts wins; a
token nobody knows stays as written */
static long game_event_halo2_expand_token(
	struct game_engine_event_halo2 const *event,
	long token_length,
	unsigned short const *token,
	unsigned short *destination,
	long remaining)
{
	unsigned short text[GAME_ENGINE_HALO2_TEXT_CAPACITY];
	long count = 0;

	text[0] = 0;
	if (game_event_halo2_token_is("#cause_player", token, token_length) && event && event->cause_player_index != NONE)
	{
		game_event_halo2_player_name(event->cause_player_index, text);
		count = game_event_halo2_length(text);
		count = remaining > count ? count : remaining;
		game_event_halo2_copy(destination, text, count);
	}
	else if (game_event_halo2_token_is("#effect_player", token, token_length) && event &&
		event->effect_player_index != NONE)
	{
		game_event_halo2_player_name(event->effect_player_index, text);
		count = game_event_halo2_length(text);
		count = remaining > count ? count : remaining;
		game_event_halo2_copy(destination, text, count);
	}
	else if (game_event_halo2_token_is("#cause_team", token, token_length) && event)
	{
		if ((event->type == _game_event_halo2_group_general && (event->subtype == _match_event_halo2_allows_no_team ||
			event->subtype == _match_event_halo2_changed_team)) || event->cause_team != NONE)
		{
			game_event_halo2_team_name(event->cause_team, text);
			count = game_event_halo2_length(text);
			count = remaining > count ? count : remaining;
			game_event_halo2_copy(destination, text, count);
		}
	}
	else if (game_event_halo2_token_is("#effect_team", token, token_length) && event)
	{
		if ((event->type == _game_event_halo2_group_general && (event->subtype == _match_event_halo2_allows_no_team ||
			event->subtype == _match_event_halo2_changed_team)) || event->effect_team != NONE)
		{
			game_event_halo2_team_name(event->effect_team, text);
			count = game_event_halo2_length(text);
			count = remaining > count ? count : remaining;
			game_event_halo2_copy(destination, text, count);
		}
	}
	else if (game_event_halo2_token_is("#cause_team_score", token, token_length) && event && event->cause_team != NONE)
	{
		game_engine_halo2_score_to_text(game_engine_halo2_get_team_score(event->cause_team), text, NUMBEROF(text));
		count = game_event_halo2_put(destination, remaining, text);
		if (count < 0)
			count = remaining;
	}
	/* (K reads the event without a test; ours needs one, as Kirk's port does) */
	else if (game_event_halo2_token_is("#cause_team_opponent_score", token, token_length) && event &&
		game_engine_halo2_is_team_variant())
	{
		struct game_engine_halo2_globals *match = game_engine_halo2_globals();
		long best_score = GAME_EVENT_HALO2_LOWEST_SCORE;
		long team, engine_type = match ? match->engine_index : NONE;
		char number[16];

		for (team = 0; team < GAME_EVENT_HALO2_TEAM_LIMIT; team++)
		{
			if (game_engine_halo2_team_has_players(team) && team != event->cause_team &&
				best_score <= game_engine_halo2_get_team_score(team))
				best_score = game_engine_halo2_get_team_score(team);
		}
		if (engine_type >= GAME_EVENT_HALO2_ENGINE_ODDBALL &&
			(engine_type <= GAME_EVENT_HALO2_ENGINE_KING || engine_type == GAME_EVENT_HALO2_ENGINE_TERRITORIES))
			game_engine_halo2_format_time(best_score, text, NUMBEROF(text));
		else
		{
			snprintf(number, sizeof(number), "%ld", best_score);
			game_event_halo2_from_ascii(text, NUMBEROF(text), number);
		}
		count = game_event_halo2_put(destination, remaining, text);
		if (count < 0)
			count = remaining;
	}
	else if (game_event_halo2_token_is("#local_player_score", token, token_length))
	{
		long player_index = game_event_halo2_local_player();

		if (player_index != NONE)
		{
			game_engine_halo2_score_to_text(game_engine_halo2_get_individual_score(player_index), text, NUMBEROF(text));
			count = game_event_halo2_put(destination, remaining, text);
			if (count < 0)
				count = remaining;
		}
	}
	else if (game_event_halo2_token_is("#local_team_score", token, token_length) && game_engine_halo2_is_team_game())
	{
		long player_index = game_event_halo2_local_player();
		long team = game_event_halo2_player_team(player_index);

		if (player_index != NONE && team != NONE)
		{
			game_engine_halo2_score_to_text(game_engine_halo2_get_team_score(team), text, NUMBEROF(text));
			count = game_event_halo2_put(destination, remaining, text);
			if (count < 0)
				count = remaining;
		}
	}
	else if (game_event_halo2_token_is("#score_to_win", token, token_length))
	{
		struct game_variant_halo2 const *variant = game_engine_halo2_variant();

		game_engine_halo2_score_to_text(variant ? variant->score_limit : 0, text, NUMBEROF(text));
		count = game_event_halo2_put(destination, remaining, text);
		if (count < 0)
			count = remaining;
	}
	else if (game_event_halo2_token_is("#local_spawn_time", token, token_length) ||
		game_event_halo2_token_is("#local_lives_remaining", token, token_length))
	{
		struct player_halo2 *player = game_event_halo2_player(game_event_halo2_local_player());

		if (player)
		{
			char number[16];

			snprintf(number, sizeof(number), "%ld", game_event_halo2_token_is("#local_spawn_time", token, token_length) ?
				player->respawn_seconds : (long)player->remaining_life_count);
			game_event_halo2_from_ascii(text, NUMBEROF(text), number);
			count = game_event_halo2_put(destination, remaining, text);
			if (count < 0)
				count = remaining;
		}
	}
	else if (game_event_halo2_token_is("#switch_side_time", token, token_length))
	{
		struct game_engine_halo2_globals *match = game_engine_halo2_globals();
		char number[16];

		snprintf(number, sizeof(number), "%d", match ? (int)match->round_time : 0);
		game_event_halo2_from_ascii(text, NUMBEROF(text), number);
		count = game_event_halo2_put(destination, remaining, text);
		if (count < 0)
			count = remaining;
	}
	else
	{
		struct game_engine_halo2_type const *engine = game_engine_halo2_get();
		long mode_characters = engine && engine->get_event_token_text ?
			engine->get_event_token_text(token, token_length, event, destination, remaining) : 0;

		if (mode_characters)
			count = mode_characters;
		else
		{
			count = remaining > token_length ? token_length : remaining;
			game_event_halo2_copy(destination, token, count);
		}
	}
	return count;
}

/* K game_engine_event_play_sound (@retail 0x19e770): the response's sound
(or a variation's) asked of the announcer's queue */
static void game_event_halo2_play_sound(
	struct game_event_response_halo2 const *response,
	struct game_engine_event_halo2 const *event)
{
	boolean use_queue = (response->sound_flags & 1) != 0;
	long language = use_queue ? GAME_EVENT_HALO2_LANGUAGE : 0;
	long sound_index = response->sounds[language].index;
	long delay_ticks = 0;
	long i;

	if (response->sound_delay != 0.0f)
		delay_ticks = (long)lrintf((real)game_engine_halo2_ticks_per_second() * response->sound_delay);
	if (response->permutations.count > 0)
	{
		real draw, cumulative_weight = 0.0f;

		game_engine_events_halo2_local_seed = (1664525UL * game_engine_events_halo2_local_seed + 1013904223UL) &
			0xFFFFFFFFUL;
		draw = (real)(game_engine_events_halo2_local_seed >> 16) / 65536.0f;
		for (i = 0; i < response->permutations.count; i++)
		{
			struct game_event_sound_permutation_halo2 const *permutation =
				tag_block_halo2_element(&response->permutations, i, sizeof(struct game_event_sound_permutation_halo2));

			if (!permutation)
				break;
			cumulative_weight += permutation->weight;
			/* (K: with weights that aren't negative only the first can win) */
			if (draw > cumulative_weight)
			{
				use_queue = (permutation->flags & 1) != 0;
				sound_index = permutation->sounds[language].index;
				break;
			}
		}
	}
	if (sound_index != NONE)
	{
		game_engine_events_halo2_counts.sounds_requested++;
		game_event_sounds_halo2_request(sound_index, delay_ticks, event, use_queue);
	}
}

/* K game_engine_event_present_response (@retail 0x19e890): a local
player's message, timed text and sound; once the finish countdown starts
only game over gets through */
static void game_event_halo2_present_response(
	long player_index,
	struct game_event_response_halo2 const *response,
	struct game_engine_event_halo2 const *event,
	long audience)
{
	struct player_halo2 *player = game_event_halo2_player(player_index);
	struct main_halo2_current_game *game = main_halo2_current_game();
	unsigned char const *globals = game_event_halo2_event_globals();
	long strings = globals ? game_event_halo2_read_long(globals + GAME_EVENT_HALO2_GLOBALS_STRINGS_OFFSET) : NONE;
	char message_line[160] = "", timed_line[160] = "";

	if (!player || player->user_index == NONE || (game && game->finish_countdown_started &&
		!(event->type == _game_event_halo2_group_general && event->subtype == _match_event_halo2_game_over)))
		return;
	game_engine_events_halo2_counts.presented++;
	if (response->message_string_id != NONE && response->message_string_id != 0)
	{
		unsigned short string[GAME_ENGINE_HALO2_TEXT_CAPACITY];
		unsigned short text[GAME_ENGINE_HALO2_TEXT_CAPACITY];

		string[0] = 0;
		strings_halo2_copy(strings, response->message_string_id, string);
		game_engine_event_halo2_format_text(string, GAME_ENGINE_HALO2_TEXT_CAPACITY, text, event);
		if (response->flags & 1)
		{
			unsigned short plural_string[GAME_ENGINE_HALO2_TEXT_CAPACITY];
			unsigned short plural_text[GAME_ENGINE_HALO2_TEXT_CAPACITY];

			plural_string[0] = 0;
			strings_halo2_copy(strings, response->plural_string_id, plural_string);
			game_engine_event_halo2_format_text(plural_string, GAME_ENGINE_HALO2_TEXT_CAPACITY, plural_text, event);
			hud_messages_halo2_add_count(player->user_index, text, plural_text, event->display_count);
		}
		else
			hud_messages_halo2_queue_text(player->user_index, text);
		game_engine_events_halo2_counts.messages++;
		game_engine_events_halo2_text_for_log(text, message_line, sizeof(message_line));
	}
	if (response->timed_text_string_id != NONE && response->timed_text_string_id != 0)
	{
		unsigned short string[GAME_ENGINE_HALO2_TEXT_CAPACITY];
		unsigned short text[GAME_ENGINE_HALO2_TEXT_CAPACITY];

		string[0] = 0;
		strings_halo2_copy(strings, response->timed_text_string_id, string);
		game_engine_event_halo2_format_text(string, GAME_ENGINE_HALO2_TEXT_CAPACITY, text, event);
		hud_messages_halo2_set_timed_event_text(player->user_index, text,
			(long)lrintf((real)game_engine_halo2_ticks_per_second() * (real)response->text_display_seconds));
		game_engine_events_halo2_counts.timed_texts++;
		game_engine_events_halo2_text_for_log(text, timed_line, sizeof(timed_line));
	}
	platform_log("halo2 game event: game time %ld, to player %ld (user %d, audience %ld): message %08lx \"%s\", timed "
		"%08lx \"%s\", sound %ld", game_engine_halo2_game_time(), player_index & 0xFFFF, (int)player->user_index, audience,
		response->message_string_id, message_line, response->timed_text_string_id,
		timed_line, response->sounds[(response->sound_flags & 1) ? GAME_EVENT_HALO2_LANGUAGE : 0].index & 0xFFFF);
	game_event_halo2_play_sound(response, event);
}

/* K game_engine_event_notify_player (@retail 0x19de80): the player's own
part before the team's, anyone's last */
static void game_event_halo2_notify_player(
	struct game_engine_event_halo2 const *event,
	long player_index)
{
	long team = game_event_halo2_player_team(player_index);
	struct game_event_response_halo2 const *response = NULL;
	long audience = NONE;

	if (player_index == event->cause_player_index &&
		(response = game_event_halo2_find_response(event, player_index, _event_audience_cause_player)) != NULL)
		audience = _event_audience_cause_player;
	else if (player_index == event->effect_player_index &&
		(response = game_event_halo2_find_response(event, player_index, _event_audience_effect_player)) != NULL)
		audience = _event_audience_effect_player;
	else if (team == event->cause_team &&
		(response = game_event_halo2_find_response(event, player_index, _event_audience_cause_team)) != NULL)
		audience = _event_audience_cause_team;
	else if (team == event->effect_team &&
		(response = game_event_halo2_find_response(event, player_index, _event_audience_effect_team)) != NULL)
		audience = _event_audience_effect_team;
	else if ((response = game_event_halo2_find_response(event, player_index, _event_audience_anyone)) != NULL)
		audience = _event_audience_anyone;
	if (response)
		game_event_halo2_present_response(player_index, response, event, audience);
}

/* ---------- public code */

struct game_engine_event_halo2 *game_engine_event_halo2_initialize(
	struct game_engine_event_halo2 *event,
	long type,
	long subtype)
{
	event->type = type;
	event->subtype = subtype;
	event->recipient_player_index = NONE;
	event->cause_player_index = NONE;
	event->cause_team = NONE;
	event->effect_player_index = NONE;
	event->effect_team = NONE;
	event->display_count = 0;
	event->territory_index = NONE;
	event->pad = 0;
	return event;
}

void game_engine_event_halo2_set_cause_player(
	struct game_engine_event_halo2 *event,
	long player_index)
{
	event->cause_player_index = player_index;
	event->cause_team = game_event_halo2_player_team(player_index);
}

void game_engine_event_halo2_set_effect_player(
	struct game_engine_event_halo2 *event,
	long player_index)
{
	event->effect_player_index = player_index;
	event->effect_team = game_event_halo2_player_team(player_index);
}

void game_engine_event_halo2_dispatch(
	struct game_engine_event_halo2 const *event)
{
	if (event->recipient_player_index == NONE)
	{
		long player_index;

		for (player_index = game_engine_halo2_next_player(NONE, FALSE); player_index != NONE;
			player_index = game_engine_halo2_next_player(player_index, FALSE))
			game_event_halo2_notify_player(event, player_index);
	}
	else
		game_event_halo2_notify_player(event, event->recipient_player_index);
}

/* (K simulation_event_send_game_engine sends it from a distributed host:
ours plays synchronous games, where every machine makes its own events) */
void game_engine_event_halo2_send(
	struct game_engine_event_halo2 *event)
{
	if (game_engine_halo2_distributed_client())
		return;
	game_engine_events_halo2_counts.sent++;
	platform_log("halo2 game event: game time %ld, sent group %ld subtype %ld to %ld, cause %ld/%ld, effect %ld/%ld, "
		"count %ld, territory %d", game_engine_halo2_game_time(), event->type, event->subtype,
		event->recipient_player_index == NONE ? NONE : (event->recipient_player_index & 0xFFFF),
		event->cause_player_index == NONE ? NONE : (event->cause_player_index & 0xFFFF), event->cause_team,
		event->effect_player_index == NONE ? NONE : (event->effect_player_index & 0xFFFF), event->effect_team,
		event->display_count, (int)event->territory_index);
	game_engine_event_halo2_dispatch(event);
}

void game_engine_event_halo2_format_text(
	unsigned short const *string,
	long size,
	unsigned short *buffer,
	struct game_engine_event_halo2 const *event)
{
	unsigned short const *source = string;
	unsigned short *destination = buffer;
	long remaining = size - 1;
	long length;

	for (;;)
	{
		unsigned short const *token = source;
		unsigned short const *end;
		long prefix_length, token_length, written;

		while (*token && *token != '#')
			token++;
		if (!*token)
			break;
		prefix_length = (long)(token - source);
		for (end = token + 1; (*end >= 'a' && *end <= 'z') || *end == '_'; end++)
			;
		token_length = (long)(end - token);
		if (prefix_length > remaining)
			prefix_length = remaining;
		game_event_halo2_copy(destination, source, prefix_length);
		destination += prefix_length;
		remaining -= prefix_length;
		written = game_event_halo2_expand_token(event, token_length, token, destination, remaining);
		destination += written;
		remaining -= written;
		source = end;
		/* (K: an empty substitution skips the next character; at the end
		the console skips past the terminator, Kirk's port stops there) */
		if (!written && *source)
			source++;
	}
	length = game_event_halo2_length(source);
	if (length > remaining)
		length = remaining;
	game_event_halo2_copy(destination, source, length);
	destination[length] = 0;
}

struct game_engine_events_halo2_statistics const *game_engine_events_halo2_statistics(
	void)
{
	return &game_engine_events_halo2_counts;
}

void game_engine_events_halo2_reset(
	void)
{
	memset(&game_engine_events_halo2_counts, 0, sizeof(game_engine_events_halo2_counts));
}

void game_engine_events_halo2_text_for_log(
	unsigned short const *text,
	char *line,
	long size)
{
	long used = 0;

	if (size <= 0)
		return;
	for (; text && *text && used < size - 7; text++)
	{
		if (*text >= 0x20 && *text < 0x7F && *text != '"' && *text != '\\')
			line[used++] = (char)*text;
		else
			used += snprintf(line + used, (size_t)(size - used), "\\u%04x", (unsigned)*text);
	}
	line[used] = 0;
}

#endif
