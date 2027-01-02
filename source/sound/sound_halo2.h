/*
SOUND_HALO2.H

Halo 2's sound system (docs/halo2-engine.md, kind 1 beside Halo 1's
sound/sound_manager.c and sound_dsound_xbox.c): the Xbox's order over our
mixer, the one audio system (port/linux/src/dsound_sdl.c gives the
DirectSound streams the Xbox's driver fed).

What is here: K sound_system_initialize, dispose, reset_for_map,
fade_out_and_stop_all and update, the sound cache's frame, the ADPCM
stream codec (packets straight from the cache), the playing sounds and
their voices (sound_playback_halo2.c), the impulses the scripts play, the
permutation history and the class fades (sound_impulse_halo2.c), and the
looping sounds with the listener's background sounds
(looping_sounds_halo2.c). On an MCC map a voice's source
is MCC's own sound decoded to PCM (sound_mcc_halo2.h) on a PCM stream of
the same mixer. What comes with its system is
said where it goes.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/sound_playback.cpp, K/src/sound/sound_stream_codecs.cpp,
K/src/sound/sound_permutation_selection.cpp, K/src/sound/looping_sounds.cpp,
K/src/main/program_lifecycle.cpp, K/src/main/game_subsystem_callbacks.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_HALO2_H
#define __SOUND_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "math/real_math.h"

/* ---------- prototypes/SOUND_HALO2.C */

/* (ours) whether the system has the device: K sets hardware_available
always; a headless run without sound (the engine's tests) leaves it off,
so the system and the cache start but no stream is made */
void sound_halo2_set_hardware_available(boolean available);

/* K sound_system_initialize @retail 0x1253d0: counted, as K
program_initialize and the subsystem table's row both call it; the cache
and the device's streams the first time */
void sound_halo2_system_initialize(void);
/* K sound_system_dispose */
void sound_halo2_system_dispose(void);
/* K sound_system_reset_for_map @retail 0x125690 (the row's map_begin): the
map's sound globals, playback enabled, the clock from zero, the cache's
files the map's */
void sound_halo2_system_reset_for_map(void);
/* K sound_system_fade_out_and_stop_all (the row's map_end): every voice
stopped, playback off until the next map, the cache's chunks given back */
void sound_halo2_system_fade_out_and_stop_all(void);
/* K sound_update_locations @retail 0x125920 (the row's bsp_begin) */
void sound_halo2_update_locations(void);
/* K sound_system_update @retail 0x125b40: one frame, after the render */
void sound_halo2_system_update(void);

/* K sound_system_available @retail 0x125a60 */
boolean sound_halo2_system_available(void);

/* (for the tests and the log) the voices playing, the packets given to the
device and the chunks it gave back */
long sound_halo2_voices_playing(void);
long sound_halo2_packets_submitted(void);
long sound_halo2_chunks_finished(void);

/* what the system holds, for the tests and the log */
enum
{
	SOUND_HALO2_STATISTICS_FAILURES = 6, /* K e_sound_start_failure */
	SOUND_HALO2_STATISTICS_STOPS = 15, /* K e_sound_stop_reason */
};
struct sound_halo2_statistics
{
	long voices_playing, peak_voices, voices_bound, playbacks;
	long starts, start_failures[SOUND_HALO2_STATISTICS_FAILURES], stops[SOUND_HALO2_STATISTICS_STOPS];
	long impulses_played, impulses_failed, rate_limited, cooldown_steps;
	long looping_sounds, loops_started, details_started;
	long ambience_loops, ambience_primary, ambience_switches;
	short listener_cluster;
	real_point3d listener_position;
	real ambience_gain;
};
struct sound_halo2_statistics const *sound_halo2_statistics(void);

/* ---------- prototypes/SOUND_IMPULSE_HALO2.C */

/* K sound_update_cooldowns @retail 0x20b660: once a tick, after the
players' spawns and before the game engine's gameplay tick (K
game_loop_tick_update) */
void sound_halo2_update_cooldowns(void);
/* K object_looping_sounds_initialize_for_new_map @retail 0x188870 and
sound_class_fades_begin_map @retail 0x2218a0 */
void sound_halo2_impulses_reset_for_map(void);

/* the script functions' (hs_functions_halo2.c): K
sound_definition_request_first_chunk @retail 0x125f10,
sound_impulse_slot_play_permutation @retail 0x189cd0 (gains in decibels,
ignored as K's are; label a string id or NONE), sound_impulse_tag_time_left
@retail 0x18a1c0, sound_impulse_get_remaining_ticks @retail 0x18a2f0,
sound_impulse_permutation_time_left @retail 0x18a240,
sound_impulse_slot_fade_and_release @retail 0x18a380,
sound_classes_fade_by_name @retail 0x221980 (seconds) and
sound_classes_set_ducking @retail 0x221a20 */
void sound_halo2_request_first_chunk(long definition_index);
/* K sound_play_at_position @retail 0x1895f0 and, at the node's point,
sound_play_on_node @retail 0x189060: the sound's index or NONE */
long sound_halo2_play_at_position(long definition_index, long object_index, real_point3d const *position,
	real_vector3d const *forward, real scale);
/* K sound_play_nonspatial @retail 0x1896c0, and with queued_event
K sound_play_queued_event @retail 0x189710: the sound's index or NONE */
long sound_halo2_play_nonspatial(long definition_index, real scale, boolean queued_event);
void sound_halo2_impulse_play(long definition_index, long object_index, real scale, real first_decibels,
	real second_decibels, long label);
long sound_halo2_impulse_tag_time_left(long definition_index);
long sound_halo2_impulse_remaining_ticks(long definition_index, long duration_in_thirtieths);
long sound_halo2_impulse_permutation_time_left(long definition_index);
void sound_halo2_impulse_fade_and_release(long definition_index);
/* K sound_gain_to_decibels @retail 0x2197f0: 20 log10, from -64 to 0 */
real sound_halo2_gain_to_decibels(real gain);

void sound_halo2_classes_fade_by_name(char const *name, real target_decibels, real seconds);
void sound_halo2_classes_set_ducking(char const *name, boolean enable_ducking);
/* the scripts' loops (hs looping_sound_start, _stop, _fadeout):
K looping_sound_start_by_tag @retail 0x18a430, looping_sound_stop_by_tag
@retail 0x18a4d0 and looping_sound_stop_tag_quickly @retail 0x18a530 */
void looping_sounds_halo2_start_by_tag(long tag_index, long object_index, real scale);
void looping_sounds_halo2_stop_by_tag(long tag_index, boolean quickly);
/* a class's fade now (decibels), for the tests */
real sound_halo2_class_fade_current(long class_index);
/* the loaded structure's cluster sound paths, for the AI's hearing:
K sound_cluster_pair_is_blocked @retail 0x249c20, sound_cluster_pair_distance
@retail 0x249d60 and location_is_hard_to_see_in @retail 0x11bf30 */
boolean sound_halo2_cluster_pair_is_blocked(long cluster_a, long cluster_b);
real sound_halo2_cluster_pair_distance_loaded(long cluster_a, long cluster_b);
boolean sound_halo2_cluster_is_hard_to_see_in(long cluster_index);

#endif

#endif
