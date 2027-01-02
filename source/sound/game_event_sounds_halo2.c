/*
GAME_EVENT_SOUNDS_HALO2.C

Halo 2's multiplayer event sounds (game_event_sounds_halo2.h). Only the
queue's first entry counts down or plays; the game tries to play its sound
when the delay drops from zero to NONE, and a later tick takes the entry
off once it stops or if it couldn't start.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/game_event_sounds.cpp; each function cites its original.
Ours: each sound played is logged ("halo2 game event sound:").

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "main/main_halo2.h"
#include "game/game_engine_events_halo2.h"
#include "sound/game_event_sounds_halo2.h"
#include "sound/sound_halo2.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	GAME_EVENT_SOUNDS_HALO2_QUEUE_CAPACITY = 5,
	GAME_EVENT_SOUNDS_HALO2_HISTORY_CAPACITY = 4,
	GAME_EVENT_SOUNDS_HALO2_PER_EVENT = 4,
	GAME_EVENT_SOUNDS_HALO2_UNUSED_TIME = -1000,
};

#define GAME_EVENT_SOUNDS_HALO2_START_DELAY_SECONDS 2.0f
#define GAME_EVENT_SOUNDS_HALO2_REPEAT_SECONDS 0.9f

/* ---------- structures */

/* K s_queued_event_sound */
struct game_event_sound_queued_halo2
{
	long sound_index;
	long playback_index;
	unsigned char is_playing;
	short delay_ticks;
};

/* K s_event_history_entry: an event's hash and its first four sounds */
struct game_event_sound_history_halo2
{
	unsigned long hash;
	long sound_indices[GAME_EVENT_SOUNDS_HALO2_PER_EVENT];
	long last_request_tick;
};

/* K s_event_sound_globals (g_game_event_sounds) */
static struct
{
	struct game_event_sound_queued_halo2 queue[GAME_EVENT_SOUNDS_HALO2_QUEUE_CAPACITY];
	struct game_event_sound_history_halo2 history[GAME_EVENT_SOUNDS_HALO2_HISTORY_CAPACITY];
	long queue_count;
} game_event_sounds_halo2;

static struct game_event_sounds_halo2_statistics game_event_sounds_halo2_counts;

/* ---------- private code */

static long game_event_sounds_halo2_ticks(
	real seconds)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	/* K real_to_long: rounded */
	return time ? (long)lrintf((real)time->ticks_per_second * seconds) : 0;
}

/* K game_event_sound_enqueue @retail 0x23f140 */
static void game_event_sounds_halo2_enqueue(
	long sound_index,
	short delay_ticks)
{
	if (game_event_sounds_halo2.queue_count < GAME_EVENT_SOUNDS_HALO2_QUEUE_CAPACITY)
	{
		struct game_event_sound_queued_halo2 *entry = &game_event_sounds_halo2.queue[game_event_sounds_halo2.queue_count];

		entry->sound_index = sound_index;
		entry->delay_ticks = delay_ticks;
		entry->is_playing = FALSE;
		entry->playback_index = NONE;
		game_event_sounds_halo2.queue_count++;
		game_event_sounds_halo2_counts.queued++;
	}
}

/* K game_event_sound_get_history @retail 0x23f180: the entry of an event
seen less than 0.9 seconds ago, or the oldest taken over and cleared; the
event counts as seen now. The hash ignores the recipient */
static struct game_event_sound_history_halo2 *game_event_sounds_halo2_get_history(
	struct game_engine_event_halo2 const *key)
{
	struct main_halo2_game_time *time = main_halo2_game_time();
	long repeat_ticks = game_event_sounds_halo2_ticks(GAME_EVENT_SOUNDS_HALO2_REPEAT_SECONDS);
	unsigned long hash = (((((((unsigned long)key->subtype << 12) ^ (unsigned long)key->cause_team) << 4) ^
		~((unsigned long)key->effect_team << 8)) ^ ~(unsigned long)key->effect_player_index ^
		(unsigned long)key->cause_player_index ^ (unsigned long)key->type)) & 0xFFFFFFFFUL;
	long now = time ? time->game_time : 0;
	long history_index = NONE, oldest_age = NONE, i;
	boolean is_new = TRUE;

	for (i = 0; i < GAME_EVENT_SOUNDS_HALO2_HISTORY_CAPACITY; i++)
	{
		struct game_event_sound_history_halo2 *entry = &game_event_sounds_halo2.history[i];
		long age = now - entry->last_request_tick;

		if (entry->hash == hash && age < repeat_ticks)
		{
			history_index = i;
			is_new = FALSE;
			break;
		}
		if (age > oldest_age)
		{
			oldest_age = age;
			history_index = i;
		}
	}
	game_event_sounds_halo2.history[history_index].last_request_tick = now;
	if (is_new)
	{
		game_event_sounds_halo2.history[history_index].hash = hash;
		for (i = 0; i < GAME_EVENT_SOUNDS_HALO2_PER_EVENT; i++)
			game_event_sounds_halo2.history[history_index].sound_indices[i] = NONE;
	}
	return &game_event_sounds_halo2.history[history_index];
}

/* ---------- public code */

void game_event_sounds_halo2_request(
	long sound_index,
	long delay_ticks,
	struct game_engine_event_halo2 const *event,
	boolean is_queued)
{
	struct game_event_sound_history_halo2 *entry = game_event_sounds_halo2_get_history(event);
	boolean added = FALSE;
	long slot;

	game_event_sounds_halo2_counts.requested++;
	/* (ours, a test aid) HALO_H2_ENGINE_ANNOUNCER=0 holds the announcer
	back, for the tests that measure the map's own sound */
	{
		char const *announcer = getenv("HALO_H2_ENGINE_ANNOUNCER");

		if (announcer && announcer[0] == '0')
		{
			game_event_sounds_halo2_counts.suppressed++;
			return;
		}
	}
	for (slot = 0; slot < GAME_EVENT_SOUNDS_HALO2_PER_EVENT; slot++)
	{
		if (entry->sound_indices[slot] == sound_index)
			break;
		if (entry->sound_indices[slot] == NONE)
		{
			entry->sound_indices[slot] = sound_index;
			added = TRUE;
			break;
		}
	}
	if (((event->type == _game_event_halo2_group_general && (event->subtype == _match_event_halo2_respawn_countdown ||
		event->subtype == _match_event_halo2_respawning)) || added) && sound_index != NONE)
	{
		if (is_queued)
			game_event_sounds_halo2_enqueue(sound_index, (short)delay_ticks);
		else
		{
			long playback_index = sound_halo2_play_nonspatial(sound_index, 1.0f, FALSE);

			game_event_sounds_halo2_counts.played_now++;
			if (playback_index == NONE)
				game_event_sounds_halo2_counts.failed++;
			platform_log("halo2 game event sound: game time %ld, sound %ld now: %s", main_halo2_game_time() ?
				main_halo2_game_time()->game_time : 0, sound_index & 0xFFFF, playback_index == NONE ? "not started" : "plays");
		}
	}
	else
		game_event_sounds_halo2_counts.suppressed++;
}

void game_event_sounds_halo2_initialize(
	void)
{
	long i;

	memset(&game_event_sounds_halo2, 0, sizeof(game_event_sounds_halo2));
	memset(&game_event_sounds_halo2_counts, 0, sizeof(game_event_sounds_halo2_counts));
	game_event_sounds_halo2.queue[0].is_playing = FALSE;
	game_event_sounds_halo2.queue[0].sound_index = NONE;
	game_event_sounds_halo2.queue[0].playback_index = NONE;
	game_event_sounds_halo2.queue[0].delay_ticks = (short)game_event_sounds_halo2_ticks(
		GAME_EVENT_SOUNDS_HALO2_START_DELAY_SECONDS);
	game_event_sounds_halo2.queue_count = 1;
	for (i = 0; i < GAME_EVENT_SOUNDS_HALO2_HISTORY_CAPACITY; i++)
		game_event_sounds_halo2.history[i].last_request_tick = GAME_EVENT_SOUNDS_HALO2_UNUSED_TIME;
}

void game_event_sounds_halo2_on_stop(
	long playback_index)
{
	if (game_event_sounds_halo2.queue[0].playback_index == playback_index)
		game_event_sounds_halo2.queue[0].is_playing = FALSE;
}

void game_event_sounds_halo2_queue_update(
	void)
{
	struct game_event_sound_queued_halo2 *first = &game_event_sounds_halo2.queue[0];

	if (!game_event_sounds_halo2.queue_count)
		return;
	if (first->delay_ticks >= 0)
	{
		if (--first->delay_ticks == NONE)
		{
			long playback_index = NONE;

			if (first->sound_index != NONE)
			{
				playback_index = sound_halo2_play_nonspatial(first->sound_index, 1.0f, TRUE);
				game_event_sounds_halo2_counts.played_queued++;
				if (playback_index == NONE)
					game_event_sounds_halo2_counts.failed++;
				platform_log("halo2 game event sound: game time %ld, sound %ld from the queue: %s",
					main_halo2_game_time() ? main_halo2_game_time()->game_time : 0, first->sound_index & 0xFFFF,
					playback_index == NONE ? "not started" : "plays");
			}
			first->playback_index = playback_index;
			if (playback_index != NONE)
				first->is_playing = TRUE;
		}
	}
	else if (!first->is_playing)
	{
		long i;

		for (i = 1; i < game_event_sounds_halo2.queue_count; i++)
			game_event_sounds_halo2.queue[i - 1] = game_event_sounds_halo2.queue[i];
		game_event_sounds_halo2.queue_count--;
	}
}

struct game_event_sounds_halo2_statistics const *game_event_sounds_halo2_statistics(
	void)
{
	return &game_event_sounds_halo2_counts;
}

#endif
