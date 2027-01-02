/*
GAME_EVENT_SOUNDS_HALO2.H

Halo 2's multiplayer event sounds (kind 1, beside sound_halo2.c): the
announcer's lines, played at once or in order through a five-entry queue.
Except for the respawn cues, an event asks for each of four sounds once; a
repeat of the same event less than 0.9 seconds on asks nothing new.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/game_event_sounds.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __GAME_EVENT_SOUNDS_HALO2_H
#define __GAME_EVENT_SOUNDS_HALO2_H
#pragma once

#ifdef HALO_HALO2

struct game_engine_event_halo2;

/* (ours, for the tests and the log) */
struct game_event_sounds_halo2_statistics
{
	long requested, queued, played_now, played_queued, failed, suppressed;
};

/* K game_event_sound_request @retail 0x23ef80: played now (the delay
ignored) or queued with its delay if there is room */
void game_event_sounds_halo2_request(long sound_index, long delay_ticks, struct game_engine_event_halo2 const *event,
	boolean is_queued);
/* K game_event_sounds_initialize @retail 0x23f0a0: the history forgotten,
the queue started with a silent two-second entry */
void game_event_sounds_halo2_initialize(void);
/* K game_event_sound_on_stop @retail 0x23f120 */
void game_event_sounds_halo2_on_stop(long playback_index);
/* K game_event_sound_queue_update @retail 0x23f000: the first entry a
tick on */
void game_event_sounds_halo2_queue_update(void);
struct game_event_sounds_halo2_statistics const *game_event_sounds_halo2_statistics(void);

#endif

#endif
