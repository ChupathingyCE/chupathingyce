/*
SOUND_HALO2_PRIVATE.H

What Halo 2's sound files share among themselves (source/sound/*_halo2.c;
the rest of the engine includes sound_halo2.h only): the playing sounds
(K s_sound_playback in g_sound_sources), the voices that stream them
(K s_sound_voice with our mixer's stream), the listeners and the system's
state (K s_sound_system_view), in host memory as K keeps them outside the
game state.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/sound/sound_playback.h, K/include/sound/sound_sources.h,
K/src/sound/sound_playback.cpp (s_sound_voice, s_sound_listener,
s_sound_system_view), K/include/sound/looping_sounds.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_HALO2_PRIVATE_H
#define __SOUND_HALO2_PRIVATE_H
#pragma once

#ifdef HALO_HALO2

#include "sound/sound_mcc_halo2.h"

#include <xtl.h>

/* ---------- constants */

enum
{
	/* K sound_playback.h */
	SOUND_HALO2_MAXIMUM_SOURCES = 384,
	SOUND_HALO2_LISTENER_COUNT = 4,
	SOUND_HALO2_FADE_OUT_MILLISECONDS = 300,
	SOUND_HALO2_OUTPUT_CROSSFADE_MILLISECONDS = 1000,
	/* K sound_system_initialize's counts: 36 mono voices, 36 stereo and
	one WMA */
	SOUND_HALO2_MONO_VOICES = 36,
	SOUND_HALO2_STEREO_VOICES = 36,
	SOUND_HALO2_WMA_VOICES = 1,
	SOUND_HALO2_VOICE_COUNT = SOUND_HALO2_MONO_VOICES + SOUND_HALO2_STEREO_VOICES + SOUND_HALO2_WMA_VOICES,
	/* K k_maximum_stream_chunks */
	SOUND_HALO2_STREAM_CHUNKS = 2,
	/* K k_longest_ignored_sound_delay */
	SOUND_HALO2_LONGEST_IGNORED_DELAY = 100,
	/* K k_impulse_sound_slot_count (globals.h) */
	SOUND_HALO2_IMPULSE_SLOT_COUNT = 16,
	/* K looping_sounds.cpp */
	SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS = 128,
	SOUND_HALO2_MAXIMUM_LOOPING_TRACKS = 3,
	SOUND_HALO2_MAXIMUM_LOOPING_DETAILS = 12,
	/* K k_maximum_background_sounds (sound_portal_paths.h) */
	SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS = 64,
	/* (ours) an MCC sound's PCM: a packet's frames, and the packets the
	device holds at once (0.4 s at 48 kHz) */
	SOUND_HALO2_PCM_PACKET_FRAMES = 4800,
	SOUND_HALO2_PCM_PACKETS_HELD = 4,
};

/* K e_sound_playback_state */
enum
{
	_sound_halo2_plays_once,
	_sound_halo2_plays_loop_start,
	_sound_halo2_plays_loop,
	_sound_halo2_plays_loop_end,
	_sound_halo2_plays_loop_last_chunks,
	SOUND_HALO2_LOOPING_STATE_MASK = (1 << _sound_halo2_plays_loop_start) | (1 << _sound_halo2_plays_loop) |
		(1 << _sound_halo2_plays_loop_end) | (1 << _sound_halo2_plays_loop_last_chunks),
};

/* K s_sound_playback_flags, by bit */
enum
{
	_sound_playback_halo2_has_distance_delay_bit,
	_sound_playback_halo2_holds_reference_bit,
	_sound_playback_halo2_has_no_listener_bit,
	_sound_playback_halo2_transition_pending_bit,
	_sound_playback_halo2_waits_for_chunk_bit,
	_sound_playback_halo2_source_lost_bit,
	_sound_playback_halo2_stop_requested_bit,
	_sound_playback_halo2_fading_bit,
	_sound_playback_halo2_unknown8_bit,
	_sound_playback_halo2_channel_initialized_bit,
};

/* K e_sound_flag */
enum
{
	_sound_halo2_flag_common = 0x1,
	_sound_halo2_flag_positional = 0x2,
};

/* K e_sound_spatialization, e_sound_distance_mode */
enum
{
	_sound_halo2_spatialization_none,
	_sound_halo2_spatialization_in_world,
	_sound_halo2_spatialization_relative_to_listener,
};
enum
{
	_sound_halo2_distance_from_point,
	_sound_halo2_distance_from_column,
};

/* K s_sound_source_location's flags, by bit */
enum
{
	_sound_location_halo2_is_ambient_bit = 0,
	_sound_location_halo2_has_no_position_bit,
	_sound_location_halo2_overrides_minimum_distance_bit,
	_sound_location_halo2_overrides_maximum_distance_bit,
	_sound_location_halo2_overrides_inner_cone_angle_bit,
	_sound_location_halo2_overrides_outer_cone_angle_bit,
	_sound_location_halo2_overrides_outer_cone_gain_bit,
	_sound_location_halo2_ignores_obstruction_bit,
	_sound_location_halo2_forces_audibility_bit,
	_sound_location_halo2_inverts_gain_bit,
	_sound_location_halo2_unread_bit,
	_sound_location_halo2_adds_nonspatial_output_bit,
	_sound_location_halo2_attenuates_across_portals_bit,
};

/* K e_sound_start_failure */
enum
{
	_sound_halo2_start_failure_none,
	_sound_halo2_start_failure_skipped,
	_sound_halo2_start_failure_rate_limited,
	_sound_halo2_start_failure_not_created,
	_sound_halo2_start_failure_inaudible,
	_sound_halo2_start_failure_unavailable,
	SOUND_HALO2_START_FAILURE_COUNT,
};

/* K e_sound_stop_reason */
enum
{
	_sound_halo2_stop_none,
	_sound_halo2_stop_detached,
	_sound_halo2_stop_finished,
	_sound_halo2_stop_source_lost,
	_sound_halo2_stop_faded_out,
	_sound_halo2_stop_source_voice_limit,
	_sound_halo2_stop_definition_voice_limit,
	_sound_halo2_stop_no_voice,
	_sound_halo2_stop_pitch_range_left,
	_sound_halo2_stop_outranked,
	_sound_halo2_stop_group_dropped,
	_sound_halo2_stop_later_rate_limit_stage,
	_sound_halo2_stop_unknown12,
	_sound_halo2_stop_replaced_on_object,
	_sound_halo2_stop_data_missing,
	SOUND_HALO2_STOP_REASON_COUNT,
};

/* K e_sound_fade_curve */
enum
{
	_sound_halo2_fade_linear,
	_sound_halo2_fade_square_root,
};

/* K e_sound_output_flag */
enum
{
	_sound_halo2_output_plain_flag = 0x1,
	_sound_halo2_output_positional_flag = 0x2,
};

/* K e_sound_speaker_mode (a looping track's) */
enum
{
	_sound_halo2_speakers_from_sends,
	_sound_halo2_speakers_front,
	_sound_halo2_speakers_rear,
	_sound_halo2_speakers_center,
};

/* K e_sound_stream_state */
enum
{
	_sound_halo2_stream_stopped,
	_sound_halo2_stream_no_chunks,
	_sound_halo2_stream_one_chunk,
	_sound_halo2_stream_two_chunks,
};

/* (ours) where a voice's samples come from: the Xbox's ADPCM chunks from
the sound cache straight to the device, or an MCC permutation decoded to
PCM (sound_mcc_halo2.c). One mixer; the stream's format says which */
enum
{
	_sound_halo2_source_xbox_adpcm,
	_sound_halo2_source_mcc_pcm,
};

/* K's silence, in decibels (sound_level_constants.h) */
#define SOUND_HALO2_SILENCE_DB -64.0f

/* ---------- structures */

struct sound_chunk_halo2;

/* K s_sound_source_location, the fields here (the gain in decibels as a
real, not its bits; the overrides beside the rest) */
struct sound_halo2_location
{
	unsigned short flags; /* _sound_location_halo2_..._bit */
	char distance_mode;
	char spatialization;
	real scale; /* 0 the lower playback values, 1 the upper */
	real gain; /* decibels */
	real_point3d position;
	real_vector3d forward;
	real_vector3d velocity;
	long leaf_index;
	short cluster_index;
	short pad;
	real minimum_distance; /* the overrides' */
	real maximum_distance;
	real height; /* a column's */
};

/* a playing sound (K s_sound_playback): times in milliseconds of the sound
clock */
struct sound_halo2_playback
{
	short salt; /* 0: the slot is free */
	char state; /* _sound_halo2_plays_... */
	char listener_index;
	unsigned short flags; /* _sound_playback_halo2_..._bit */
	short sound_flags;
	long definition_index;
	long object_index;
	struct sound_halo2_location location;
	long start_time;
	real pitch; /* cents */
	real gain; /* decibels */
	char pitch_range_index;
	char permutation_index;
	short chunk_index;
	char rate_limit_stage_index;
	char pad;
	short voice_index;
	short fade_curve;
	short pad2;
	real fade_gain; /* decibels */
	long fade_start_time;
	long fade_end_time;
	/* K's track links (s_looping_track_links), ours: the loop that owns the
	sound and its track, NONE for a one-shot of nobody's */
	long looping_sound_index;
	short track_index;
	short pad3;
	/* (ours) an impulse's slot, for the counts */
	long impulse_slot;
	/* (ours) an MCC loop's next permutation chosen, not yet decoded */
	boolean transition_pending_mcc;
	/* (ours) K g_sound_source_event_callback_table: a sound of the game
	events' queue, told when it stops (game_event_sounds_halo2.c) */
	boolean event_queue;
};

/* K s_sound_play_state's flags */
enum
{
	_sound_halo2_play_state_has_object_flag = 0x1,
	_sound_halo2_play_state_has_permutation_flag = 0x2,
	_sound_halo2_play_state_has_gain_flag = 0x4,
	_sound_halo2_play_state_has_flags_flag = 0x8,
};

/* a request to start a sound (K s_sound_play_state, the fields here) */
struct sound_halo2_play_state
{
	unsigned long flags; /* _sound_halo2_play_state_..._flag */
	short sound_flags;
	unsigned short playback_flags;
	struct sound_halo2_location location;
	long object_index;
	char pitch_range_index;
	char permutation_index;
	short pad;
	real gain; /* decibels */
	/* (ours) an impulse's slot, NONE for another */
	long impulse_slot;
	/* (ours) a sound of the game events' queue (K sound_play_queued_event) */
	boolean event_queue;
};

/* K s_sound_stream, the fields the ADPCM codec uses, over our mixer's
stream (port/linux/src/dsound_sdl.c) */
struct sound_halo2_stream
{
	IDirectSoundStream *stream;
	short state;
	short chunk_count;
	short started_count;
	boolean is_last_chunk;
	boolean positional; /* (ours) made 3D */
	struct sound_chunk_halo2 *chunks[SOUND_HALO2_STREAM_CHUNKS];
	long offset;
	/* (ours: the device gives a chunk back on its mixing thread; the game's
	thread takes the count there in its frame, as K's callback only marks
	the stream) */
	volatile long completed;
	long completed_taken;
};

/* a voice (K s_sound_voice): the sound it plays, its channel (ours: a
stream of the mixer made for the sound's format when the voice is bound)
and its chunks */
struct sound_halo2_voice
{
	long sound_index; /* NONE: free */
	unsigned char channel_type; /* K e_sound_channel_type */
	unsigned char output_flags;
	unsigned char previous_output_flags;
	boolean stream_paused;
	long crossfade_start_time;
	real playback_time;
	long source; /* _sound_halo2_source_... */
	long channels;
	long rate;
	/* (an MCC sound's PCM: the permutation decoded, the frames of it given,
	the packets given and the permutation it is) */
	struct sound_mcc_halo2_pcm pcm;
	unsigned long pcm_position;
	long pcm_packets;
	long pcm_permutation;
	struct sound_halo2_stream stream;
};

/* K s_sound_listener: a local player's ears in the world */
struct sound_halo2_listener
{
	long leaf_index;
	short cluster_index;
	boolean active;
	real_point3d position;
	real_vector3d forward;
	real_vector3d left;
	real_vector3d up;
	real_vector3d velocity;
};

/* K s_sound_system_view, the fields here */
struct sound_halo2_system_state
{
	long reference_count;
	boolean hardware_available;
	boolean initialized;
	boolean enabled;
	boolean sources_updated;
	LPDIRECTSOUND direct_sound;
	unsigned long last_update_ticks;
	long clock_milliseconds;
	real elapsed_time;
	real master_fade;
	long ambience_index;
	real ambience_time;
	long previous_ambience_index;
	real previous_ambience_time;
	unsigned long seed; /* (ours: K's local seed, g_random_seeds) */
	struct sound_halo2_listener listeners[SOUND_HALO2_LISTENER_COUNT];
	struct sound_halo2_playback sources[SOUND_HALO2_MAXIMUM_SOURCES];
	short next_salt;
	struct sound_halo2_voice voices[SOUND_HALO2_VOICE_COUNT];
	short playback_voice_count;
	/* (ours, for the tests and the log) */
	long packets_submitted;
	long chunks_finished;
	long starts;
	long start_failures[SOUND_HALO2_START_FAILURE_COUNT];
	long stops[SOUND_HALO2_STOP_REASON_COUNT];
	long voices_bound;
	long peak_voices;
	long impulses_played;
	long impulses_failed;
	long rate_limited;
	long cooldown_steps;
};

extern struct sound_halo2_system_state sound_halo2_system;

/* ---------- prototypes/SOUND_HALO2.C */

/* K's random (real_math_types.h) on the sound's seed */
unsigned long sound_halo2_random_next(unsigned long *seed);
short sound_halo2_random_index(unsigned long *seed, short range);
real sound_halo2_random_real(unsigned long *seed);
real sound_halo2_random_real_between(unsigned long *seed, real lower, real upper);

/* K sound_decibels_to_gain @retail 0x2195f0, sound_gain_to_decibels
@retail 0x2197f0 (decibels as reals here; the second in sound_halo2.h) */
real sound_halo2_decibels_to_gain(real decibels);
real sound_halo2_decibels_pin(real decibels);
/* K real_inverse_lerp_clamped (clamped_inverse_lerp.h) */
real sound_halo2_inverse_lerp_clamped(real start, real end, real position, boolean increasing);
/* K sound_apply_limited_delta (sound_playback.h) */
void sound_halo2_apply_limited_delta(real *current, real delta, real maximum);

/* K sound_choose_unused_permutation @retail 0x219110 (definition NULL for
an MCC sound: its skip chances aren't read) */
short sound_halo2_choose_unused_permutation(struct sound_definition_halo2 const *definition, short pitch_range_index,
	long count, unsigned long *used_mask, short previous, unsigned long *seed, boolean *all_used,
	boolean mirror_skip_chance);

/* the voices' streams: made for a format, fed, given back */
boolean sound_halo2_stream_create(struct sound_halo2_stream *stream, long source, long channels, long rate, boolean positional);
void sound_halo2_stream_dispose(struct sound_halo2_stream *stream);
void sound_halo2_stream_take_completions(struct sound_halo2_stream *stream);
void sound_halo2_stream_update(struct sound_halo2_stream *stream);
boolean sound_halo2_stream_add_chunk(struct sound_halo2_stream *stream, struct sound_chunk_halo2 *chunk);

/* the loaded section's structure tag (NULL: none) */
unsigned char *sound_halo2_structure(void);

/* ---------- prototypes/SOUND_PLAYBACK_HALO2.C */

struct sound_halo2_play_state;

/* the system's playbacks and voices, at the map's start and end */
void sound_halo2_playbacks_reset(void);
void sound_halo2_playbacks_stop_all(void);

struct sound_halo2_playback *sound_halo2_playback_get(long sound_index);
/* K sound_playback_start @retail 0x125f70 */
long sound_halo2_playback_start(long definition_index, struct sound_halo2_play_state const *request, long *reason);
/* K sound_playback_stop @retail 0x127320 */
void sound_halo2_playback_stop(long sound_index, long reason);
/* K sound_playback_fade_out @retail 0x126360 */
void sound_halo2_playback_fade_out(long sound_index);
/* K sound_playbacks_crossfade @retail 0x126df0 */
void sound_halo2_playbacks_crossfade(short curve, long fade_in_index, long fade_out_index, real duration);
/* K sound_playback_set_chunk @retail 0x1286b0 */
void sound_halo2_playback_set_chunk(long sound_index, long definition_index, short pitch_range_index,
	short permutation_index, short chunk_index);
/* K sound_playback_request_chunk @retail 0x125e60 */
boolean sound_halo2_playback_request_chunk(struct sound_halo2_playback *sound);
/* a new record of the pool (K record_pool_allocate on g_sound_sources),
cleared; NONE if full */
long sound_halo2_playback_allocate(void);

/* K sound_definition_can_play @retail 0x126bd0 (MCC: a sound with a codec
this port plays) */
boolean sound_halo2_definition_can_play(long definition_index);
/* K sound_get_minimum_distance @retail 0x124fc0 and
sound_get_maximum_distance @retail 0x125010 */
real sound_halo2_minimum_distance(struct sound_halo2_location const *location, long definition_index);
real sound_halo2_maximum_distance(struct sound_halo2_location const *location, long definition_index);
/* K sound_definition_choose_pitch_range @retail 0x218f50 */
short sound_halo2_choose_pitch_range(struct sound_definition_halo2 const *definition, short previous, real pitch);
/* K sound_source_find_listener @retail 0x127d00 */
long sound_halo2_source_find_listener(struct sound_halo2_location const *source, real maximum_distance, real *distance);
/* the first local player's listener (K sound_local_player_first_index) */
long sound_halo2_local_player_first_index(void);

/* K sound_playbacks_update @retail, sound_playbacks_assign_voices
@retail 0x1282d0, sound_voices_update_chunks @retail 0x1290d0 and
sound_voices_update_output @retail 0x1293f0 */
void sound_halo2_voices_update_chunks(void);
void sound_halo2_playbacks_update(void);
void sound_halo2_playbacks_assign_voices(void);
void sound_halo2_voices_update_output(void);
/* K sound_listeners_update @retail 0x127400 */
void sound_halo2_listeners_update(void);
/* K sound_class_fades_update @retail 0x221900 */
void sound_halo2_class_fades_update(real delta);
/* K sound_set_ambience @retail 0x1272c0 */
void sound_halo2_set_ambience(long ambience_index);

/* ---------- prototypes/LOOPING_SOUNDS_HALO2.C */

/* the loops' pool at the map's start and end */
void looping_sounds_halo2_reset(void);
/* K looping_sounds_update @retail 0x21b0e0 */
void looping_sounds_halo2_update(boolean sources_updated);
/* a loop's sound reached its permutation's end: TRUE with the playback
moved to its next permutation (K looping_sound_feed_voice's advance),
FALSE if the track's sound ends there */
boolean looping_sounds_halo2_next_permutation(long sound_index);
/* K looping_sound_track_stopped @retail: the track's sound is gone */
void looping_sounds_halo2_sound_stopped(long sound_index);
/* the gain a loop's sound is played at, beyond its own: the track's loop's
level (the background path's) */
real looping_sounds_halo2_sound_gain(long sound_index);
/* the scale a loop's sound plays at (its track's pitch scale) */
real looping_sounds_halo2_track_scale(long sound_index);
/* K game_looping_sounds_update @retail 0x18c060 */
void looping_sounds_halo2_game_update(real elapsed);
struct sound_halo2_statistics;
void looping_sounds_halo2_statistics(struct sound_halo2_statistics *statistics);

/* ---------- prototypes/SOUND_IMPULSE_HALO2.C */

/* K sound_impulse_slot_release_on_completion @retail 0x18c910
(sound_source_callbacks.cpp): the slot of a sound that stopped freed */
void sound_halo2_impulse_sound_stopped(long sound_index);
long sound_halo2_impulses_ambience(void);

#endif

#endif
