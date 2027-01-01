/*
LOOPING_SOUNDS_HALO2.C

Halo 2's looping sounds (sound_halo2_private.h): a loop's tracks each play
their start sound, then their loop sound a permutation after another, then
their end sound when the loop is asked to stop; its detail sounds play now
and then around the listener. The listener's background sounds are loops
the level's clusters name (sound_halo2_ambience_update). Each function
cites its original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled,
commit 3768648, GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/looping_sounds.cpp, object_looping_sound_playback.cpp,
sound_looping_paths.cpp, sound_portal_paths.cpp, sound_cluster_audibility.cpp,
sound_frame_sources.cpp, K/src/maps/structure_cluster_portals.cpp.

K keeps two records for a loop, the object's (the tag, its level and
scale, in the game state) and the instance that plays its tracks; here one
record holds both. What isn't here (the alternate tracks, the
synchronized controllers, the shared loops, overlapping pitch ranges, the
objects' loops) is said where it goes.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "main/main_halo2.h"
#include "cache/cache_files_halo2.h"
#include "hs/cinematics_halo2.h"
#include "objects/objects_halo2.h"
#include "sound/sound_tags_halo2.h"
#include "sound/sound_halo2.h"
#include "sound/sound_mcc_halo2.h"
#include "sound/sound_halo2_private.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <float.h>
#include <math.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K e_looping_track_phase (the normal ones) */
	_looping_track_halo2_start,
	_looping_track_halo2_loop,
	_looping_track_halo2_end,
	_looping_track_halo2_done,
	/* the loop's flags */
	_looping_sound_halo2_stop_requested_flag = 0x1,
	_looping_sound_halo2_ended_flag = 0x2, /* K _looping_sound_ended_flag: played once */
	_looping_sound_halo2_started_flag = 0x4,
	_looping_sound_halo2_no_details_flag = 0x8,
	_looping_sound_halo2_wanted_flag = 0x10,
	/* the tag's active loop, a script's (K looping_sound_set_active_instance) */
	_looping_sound_halo2_active_flag = 0x20,
	/* K k_maximum_chosen_background_loops */
	SOUND_HALO2_CHOSEN_BACKGROUND_LOOPS = 2,
	/* the structure's blocks (K s_structure_bsp_tag, globals.h) */
	SOUND_HALO2_STRUCTURE_BSP_BLOCK = 0x14,
	SOUND_HALO2_STRUCTURE_PORTALS = 0x5C,
	SOUND_HALO2_STRUCTURE_CLUSTERS = 0x9C,
	SOUND_HALO2_STRUCTURE_CLUSTER_PAIRS = 0xE4,
	SOUND_HALO2_STRUCTURE_SOUND_PATHS = 0x148,
	SOUND_HALO2_STRUCTURE_AUDIBILITY = 0x224,
	/* K k_portal_starts_closed_flag (structure_geometry.h) and
	k_portal_blocks_sound_flag */
	SOUND_HALO2_PORTAL_CLOSED_FLAGS = (1 << 3) | 0x20,
	/* K sound_cluster_audibility.cpp */
	SOUND_HALO2_CLUSTER_OUT_OF_REACH = 0xFF,
	SOUND_HALO2_PACKED_CLUSTER_BLOCKED = 0x80,
	/* K _looping_sound_hard_to_see_flag (looping_sounds.h) */
	SOUND_HALO2_LOOP_HARD_TO_SEE_FLAG = 0x1,
};

#define SOUND_HALO2_MILLISECONDS_PER_SECOND 1000.0f
/* K sound_looping_paths.cpp */
#define SOUND_HALO2_DEFAULT_AMBIENT_FADE_SECONDS 2.0f
#define SOUND_HALO2_AMBIENT_FADE_EPSILON 0.0001f
#define SOUND_HALO2_SILENT_GAIN_THRESHOLD 0.0001f
#define SOUND_HALO2_AMBIENT_FALLBACK_RANGE 20.0f
/* K sound_cluster_audibility.h */
#define SOUND_HALO2_OUT_OF_REACH_DISTANCE 256.0f
#define SOUND_HALO2_MINIMUM_PATH_DISTANCE 0.001f
#define SOUND_HALO2_CLUSTER_DISTANCE_INTERVALS 253.0f
#define SOUND_HALO2_INITIAL_CLUSTER_DISTANCE 255.0f
#define SOUND_HALO2_PACKED_DISTANCE_MAXIMUM 127.0f
/* K k_loop_resume_fade_seconds (looping_sounds.cpp) */
#define SOUND_HALO2_LOOP_RESUME_FADE_SECONDS 0.5f
/* K looping_sounds_stop_tag's fast fade */
#define SOUND_HALO2_LOOP_QUICK_FADE_SECONDS 0.01f

/* ---------- structures */

/* K s_looping_track_state, the fields here */
struct looping_sound_halo2_track
{
	long primary_sound_index;
	char phase;
	char next_phase;
	short pad;
	unsigned long used_permutations;
	real pitch_scale;
};

/* a loop (K s_looping_sound_datum with s_looping_sound_instance) */
struct looping_sound_halo2_instance
{
	short salt; /* 0: free */
	unsigned short flags;
	long definition_index; /* the 'lsnd' */
	real scale;
	real decibels; /* K's datum's level: a background path's */
	long ambient_source_index; /* the background sound, NONE for another loop */
	short cluster_index;
	short pad;
	long playing_sound_count;
	struct sound_halo2_location source;
	struct looping_sound_halo2_track tracks[SOUND_HALO2_MAXIMUM_LOOPING_TRACKS];
	long detail_times[SOUND_HALO2_MAXIMUM_LOOPING_DETAILS];
};

/* K s_portal_path_list: the portals from a cluster toward other sounds */
struct sound_halo2_portal_path_list
{
	long unknown00;
	struct tag_block_halo2 portals; /* shorts: the portal, the side in bit 15 */
	unsigned char unknown0c[8];
};

/* K s_level_cluster, the fields here (the renderer's view is
level_cluster_halo2) */
struct sound_halo2_level_cluster
{
	unsigned char unknown00[0x72];
	short sound_index; /* its background sound, or NONE */
	short environment_index;
	short weather_index;
	short sound_path_index; /* the portals toward clusters with another */
	unsigned char unknown7a[0xB0 - 0x7A];
};

/* K s_structure_portal, the fields here */
struct sound_halo2_structure_portal
{
	short clusters[2];
	long plane_index;
	real_point3d center;
	real radius;
	unsigned long flags;
	unsigned char unknown1c[8];
};

/* K s_structure_audibility (sound_cluster_audibility.h) */
struct sound_halo2_structure_audibility
{
	long door_count;
	real distance_lower;
	real distance_upper;
	struct tag_block_halo2 door_side_cluster_bits;
	struct tag_block_halo2 door_bits;
	struct tag_block_halo2 cluster_pair_bits;
	struct tag_block_halo2 cluster_pair_distances;
	struct tag_block_halo2 door_portal_references;
};

/* K s_bsp3d (the planes) and a plane */
struct sound_halo2_bsp3d
{
	struct tag_block_halo2 nodes;
	struct tag_block_halo2 planes;
	unsigned char unknown10[0x40 - 0x10];
};
struct sound_halo2_plane
{
	real_vector3d normal;
	real distance;
};

/* ---------- globals */

static struct
{
	struct looping_sound_halo2_instance instances[SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS];
	short next_salt;
	/* the listener's detail loop (K s_looping_sound_globals.indices[0]) */
	long detail_index;
	/* (for the tests and the log) */
	long loops_started;
	long details_started;
	long ambience_switches;
	long ambience_primary;
	long last_primary_tag;
} looping_sounds_halo2;

/* ---------- private code: the loops */

static struct looping_sound_halo2_instance *looping_sound_halo2_get(
	long index)
{
	struct looping_sound_halo2_instance *sound;

	if (index == NONE || (index & 0xFFFF) >= SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS)
		return NULL;
	sound = &looping_sounds_halo2.instances[index & 0xFFFF];
	return sound->salt && sound->salt == (short)((unsigned long)index >> 16) ? sound : NULL;
}

static long looping_sound_halo2_index(
	long absolute_index)
{
	return ((long)(unsigned short)looping_sounds_halo2.instances[absolute_index].salt << 16) | absolute_index;
}

static struct looping_track_halo2 *looping_sound_halo2_track_definition(
	struct looping_sound_halo2_instance const *sound,
	long track_index)
{
	struct looping_sound_halo2 *definition = sound_halo2_looping_sound(sound->definition_index);

	return definition ? TAG_BLOCK_HALO2_GET(&definition->tracks, track_index, struct looping_track_halo2) : NULL;
}

/* the track's sound of a phase (K g_looping_sound_reference_offset_table,
the normal phases) */
static long looping_sound_halo2_phase_sound(
	struct looping_track_halo2 const *track,
	long phase)
{
	switch (phase)
	{
	case _looping_track_halo2_start:
		return track->start_sound.index;
	case _looping_track_halo2_loop:
		return track->loop_sound.index;
	case _looping_track_halo2_end:
		return track->end_sound.index;
	}
	return NONE;
}

/* K looping_sound_new_attached (object_looping_sound_playback.cpp) with
looping_sound_create_instance @retail 0x21aeb0: a loop without a place,
under explicit control, at the scale; its details' first times drawn */
static long looping_sound_halo2_new(
	long definition_index,
	real scale)
{
	struct looping_sound_halo2 *definition = sound_halo2_looping_sound(definition_index);
	long i, j;

	if (!definition)
		return NONE;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; i++)
	{
		struct looping_sound_halo2_instance *sound = &looping_sounds_halo2.instances[i];

		if (sound->salt)
			continue;
		memset(sound, 0, sizeof(*sound));
		if (++looping_sounds_halo2.next_salt <= 0)
			looping_sounds_halo2.next_salt = 1;
		sound->salt = looping_sounds_halo2.next_salt;
		sound->definition_index = definition_index;
		sound->scale = scale;
		sound->ambient_source_index = NONE;
		sound->cluster_index = NONE;
		sound->source.distance_mode = _sound_halo2_distance_from_point;
		sound->source.spatialization = _sound_halo2_spatialization_none;
		sound->source.scale = scale;
		sound->source.leaf_index = NONE;
		sound->source.cluster_index = NONE;
		for (j = 0; j < SOUND_HALO2_MAXIMUM_LOOPING_TRACKS; j++)
		{
			sound->tracks[j].primary_sound_index = NONE;
			sound->tracks[j].pitch_scale = scale;
		}
		for (j = 0; j < SOUND_HALO2_MAXIMUM_LOOPING_DETAILS && j < definition->detail_sounds.count; j++)
		{
			struct looping_detail_halo2 *detail = TAG_BLOCK_HALO2_GET(&definition->detail_sounds, j, struct looping_detail_halo2);

			if (!detail || (detail->flags & (1 << _looping_detail_halo2_starts_at_once_bit)))
				sound->detail_times[j] = sound_halo2_system.clock_milliseconds;
			else
				sound->detail_times[j] = sound_halo2_system.clock_milliseconds + (long)(sound_halo2_random_real_between(
					&sound_halo2_system.seed, detail->period_lower, detail->period_upper) * SOUND_HALO2_MILLISECONDS_PER_SECOND);
		}
		looping_sounds_halo2.loops_started++;
		return looping_sound_halo2_index(i);
	}
	return NONE;
}

/* K looping_sound_remove_datum @retail 0x21b070: its sounds stopped */
static void looping_sound_halo2_delete(
	long index)
{
	struct looping_sound_halo2_instance *sound = looping_sound_halo2_get(index);
	long i;

	if (!sound)
		return;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		struct sound_halo2_playback *playing = &sound_halo2_system.sources[i];

		if (playing->salt && playing->looping_sound_index == index)
		{
			playing->looping_sound_index = NONE;
			sound_halo2_playback_stop(((long)(unsigned short)playing->salt << 16) | i, _sound_halo2_stop_group_dropped);
		}
	}
	if (looping_sounds_halo2.detail_index == index)
		looping_sounds_halo2.detail_index = NONE;
	memset(sound, 0, sizeof(*sound));
}

/* K looping_sound_track_start_sound @retail 0x21b940: a track's sound
started if a listener hears the loop: the lower pitch bound, the track's
base gain, a range by the pitch and a permutation by the track's mask */
static long looping_sound_halo2_track_start_sound(
	long looping_sound_index,
	long definition_index,
	short track_index,
	char playback_state)
{
	struct looping_sound_halo2_instance *sound = looping_sound_halo2_get(looping_sound_index);
	struct looping_track_halo2 *track_definition = sound ? looping_sound_halo2_track_definition(sound, track_index) : NULL;
	struct looping_sound_halo2_track *track;
	struct sound_halo2_playback *playing;
	struct sound_definition_halo2 *played;
	long result, listener_index, permutation_count;
	short range_index, permutation;
	real base_gain;

	if (!track_definition || !sound_halo2_definition_can_play(definition_index))
		return NONE;
	listener_index = sound_halo2_source_find_listener(&sound->source,
		sound_halo2_maximum_distance(&sound->source, definition_index), NULL);
	if (listener_index == NONE)
		return NONE;
	result = sound_halo2_playback_allocate();
	if (result == NONE)
		return NONE;
	track = &sound->tracks[track_index];
	playing = sound_halo2_playback_get(result);
	played = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(definition_index);
	playing->listener_index = (char)listener_index;
	playing->flags = 0;
	/* K draws between the lower bound and itself: the seed still moves */
	{
		struct sound_globals_halo2 *globals = sound_halo2_globals();
		struct sound_playback_bounds_halo2 *bounds = globals && played ?
			TAG_BLOCK_HALO2_GET(&globals->playback_bounds, played->playback_bounds_index, struct sound_playback_bounds_halo2) : NULL;
		real lower = bounds ? (real)bounds->pitch.lower : 0.0f;

		playing->pitch = sound_halo2_random_real_between(&sound_halo2_system.seed, lower, lower);
	}
	memcpy(&base_gain, &track_definition->base_gain, sizeof(base_gain));
	playing->gain = base_gain;
	playing->looping_sound_index = looping_sound_index;
	playing->track_index = track_index;
	playing->location = sound->source;
	playing->state = playback_state;
	playing->sound_flags = sound->source.spatialization ? (_sound_halo2_flag_common | _sound_halo2_flag_positional) :
		_sound_halo2_flag_common;
	playing->start_time = sound_halo2_system.clock_milliseconds;
	playing->fade_start_time = 0;
	playing->fade_end_time = 0;
	range_index = played ? sound_halo2_choose_pitch_range(played, NONE, playing->pitch) : 0;
	if (range_index == NONE)
		range_index = 0;
	permutation_count = played ? (sound_halo2_pitch_range(played, range_index) ?
		sound_halo2_pitch_range(played, range_index)->permutation_count : 0) : 0;
	if (!played)
	{
		struct sound_mcc_halo2_range range;

		permutation_count = sound_mcc_halo2_range(definition_index, range_index, &range) ? range.permutation_count : 0;
	}
	/* (the track keeps its mask: K's per-track history for a loop in the
	loop phase, the range's for another, are one here) */
	permutation = sound_halo2_choose_unused_permutation(played, range_index, permutation_count, &track->used_permutations, NONE,
		&sound_halo2_system.seed, NULL, FALSE);
	sound_halo2_playback_set_chunk(result, definition_index, range_index, permutation, 0);
	sound_halo2_playback_request_chunk(playing);
	sound->playing_sound_count++;
	return result;
}

/* K looping_sound_track_advance_state @retail 0x21c190: the primary sound
goes on as the next phase's sound, its first chunk pending */
static void looping_sound_halo2_track_advance_state(
	struct looping_sound_halo2_instance *sound,
	struct looping_sound_halo2_track *track,
	struct looping_track_halo2 const *track_definition,
	long sound_index)
{
	struct sound_halo2_playback *playing = sound_halo2_playback_get(sound_index);
	long definition_index = looping_sound_halo2_phase_sound(track_definition, track->next_phase);
	struct sound_definition_halo2 *played = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(definition_index);
	short range_index = played ? sound_halo2_choose_pitch_range(played, playing->pitch_range_index, playing->pitch) : 0;
	long count;
	short permutation;

	(void)sound;
	if (range_index == NONE)
		range_index = 0;
	if (played)
	{
		struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(played, range_index);

		count = range ? range->permutation_count : 0;
	}
	else
	{
		struct sound_mcc_halo2_range range;

		count = sound_mcc_halo2_range(definition_index, range_index, &range) ? range.permutation_count : 0;
	}
	permutation = sound_halo2_choose_unused_permutation(played, range_index, count, &track->used_permutations, NONE,
		&sound_halo2_system.seed, NULL, FALSE);
	sound_halo2_playback_set_chunk(sound_index, definition_index, range_index, permutation, 0);
	if (track->next_phase == _looping_track_halo2_loop)
		playing->state = _sound_halo2_plays_loop;
	else if (track->next_phase == _looping_track_halo2_end)
		playing->state = _sound_halo2_plays_loop_end;
	track->phase = track->next_phase;
	/* (K's voice limit test for the new sound comes with the shared
	voices) */
}

/* K looping_sound_fade_out @retail 0x21bd00 and fade_in @retail 0x21be20 */
static void looping_sound_halo2_fade(
	long sound_index,
	short curve,
	real duration,
	boolean fade_in)
{
	if (fade_in)
		sound_halo2_playbacks_crossfade(curve, sound_index, NONE, duration);
	else
		sound_halo2_playbacks_crossfade(curve, NONE, sound_index, duration);
}

/* K looping_sound_start_or_continue @retail 0x21a250 (the normal
version): a new loop's tracks begin (the start sound as the primary, or
under an overlapping start a one-shot and the loop fading in); a running
track's idle loop starts; a loop asked to stop ends its tracks (the end
sound next, or a fade out) */
static void looping_sound_halo2_start_or_continue(
	long looping_sound_index)
{
	struct looping_sound_halo2_instance *sound = looping_sound_halo2_get(looping_sound_index);
	struct looping_sound_halo2 *definition = sound ? sound_halo2_looping_sound(sound->definition_index) : NULL;
	boolean begin, end;
	long track_index;

	if (!definition)
		return;
	begin = !(sound->flags & _looping_sound_halo2_started_flag);
	end = (sound->flags & _looping_sound_halo2_stop_requested_flag) != 0;
	if ((end || (sound->flags & _looping_sound_halo2_ended_flag)) && sound->playing_sound_count == 0 &&
		!begin)
	{
		looping_sound_halo2_delete(looping_sound_index);
		return;
	}
	sound->source.scale = sound->scale;
	for (track_index = 0; track_index < definition->tracks.count && track_index < SOUND_HALO2_MAXIMUM_LOOPING_TRACKS; track_index++)
	{
		struct looping_track_halo2 *track_definition = looping_sound_halo2_track_definition(sound, track_index);
		struct looping_sound_halo2_track *track = &sound->tracks[track_index];

		if (!track_definition)
			continue;
		track->pitch_scale = sound->scale;
		if (begin || track->primary_sound_index == NONE)
		{
			if (begin)
			{
				track->primary_sound_index = NONE;
				track->phase = track->next_phase = _looping_track_halo2_start;
			}
		}
		if (begin && track_definition->start_sound.index != NONE && !end)
		{
			if (!(track_definition->flags & (1 << _looping_track_halo2_overlaps_start_bit)))
			{
				track->primary_sound_index = looping_sound_halo2_track_start_sound(looping_sound_index,
					track_definition->start_sound.index, (short)track_index, _sound_halo2_plays_loop_start);
				track->next_phase = _looping_track_halo2_loop;
			}
			else
				looping_sound_halo2_track_start_sound(looping_sound_index, track_definition->start_sound.index,
					(short)track_index, _sound_halo2_plays_once);
			track->phase = _looping_track_halo2_start;
		}
		if (!end && !(sound->flags & _looping_sound_halo2_ended_flag))
		{
			if (track->primary_sound_index == NONE && track_definition->loop_sound.index != NONE)
			{
				long new_sound_index = looping_sound_halo2_track_start_sound(looping_sound_index,
					track_definition->loop_sound.index, (short)track_index, _sound_halo2_plays_loop);

				if (new_sound_index != NONE)
				{
					if (begin)
					{
						if (track_definition->flags & (1 << _looping_track_halo2_overlaps_start_bit))
							looping_sound_halo2_fade(new_sound_index, _sound_halo2_fade_square_root, track_definition->fade_in_duration, TRUE);
					}
					else
						looping_sound_halo2_fade(new_sound_index, _sound_halo2_fade_square_root, SOUND_HALO2_LOOP_RESUME_FADE_SECONDS, TRUE);
					track->primary_sound_index = new_sound_index;
					track->phase = track->next_phase = _looping_track_halo2_loop;
				}
			}
		}
		else if (track->phase != _looping_track_halo2_end && track->phase != _looping_track_halo2_done)
		{
			boolean overlap_end = (track_definition->flags & (1 << _looping_track_halo2_overlaps_end_bit)) != 0;
			long end_tag_index = track_definition->end_sound.index;

			if (track->primary_sound_index != NONE && (overlap_end || (end_tag_index == NONE &&
				!(definition->flags & (1 << _looping_sound_halo2_plays_once_bit)))))
				looping_sound_halo2_fade(track->primary_sound_index, _sound_halo2_fade_linear, track_definition->fade_out_duration, FALSE);
			if (end_tag_index != NONE)
			{
				if (overlap_end)
					looping_sound_halo2_track_start_sound(looping_sound_index, end_tag_index, (short)track_index, _sound_halo2_plays_once);
				else if (track->primary_sound_index != NONE)
				{
					struct sound_halo2_playback *playing = sound_halo2_playback_get(track->primary_sound_index);

					if (playing && playing->voice_index != NONE)
					{
						track->next_phase = _looping_track_halo2_end;
						playing->state = _sound_halo2_plays_loop_end;
					}
				}
			}
			track->phase = _looping_track_halo2_done;
		}
	}
	sound->flags |= _looping_sound_halo2_started_flag;
	/* K: a loop with nothing playing that no listener hears goes */
	if (sound->playing_sound_count == 0 && !begin && sound_halo2_source_find_listener(&sound->source,
		(sound->source.flags & (1 << _sound_location_halo2_overrides_maximum_distance_bit)) ? sound->source.maximum_distance :
		definition->maximum_distance, NULL) == NONE)
		looping_sound_halo2_delete(looping_sound_index);
}

/* K looping_sound_prepare_detail @retail 0x21cc60 and
looping_sound_choose_offset @retail 0x21ce60: a detail of a loop without a
place plays at a random offset from the listener (K: a random local
player's camera) */
static boolean looping_sound_halo2_prepare_detail(
	struct looping_detail_halo2 const *detail,
	struct sound_halo2_play_state *request)
{
	struct sound_halo2_listener *listener = &sound_halo2_system.listeners[sound_halo2_local_player_first_index()];
	long channel_type = NONE;
	real distance;

	memset(request, 0, sizeof(*request));
	request->object_index = NONE;
	request->impulse_slot = NONE;
	if (!listener->active)
		return FALSE;
	if (!sound_mcc_halo2_active())
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(detail->sound.index);

		channel_type = definition ? definition->type : NONE;
	}
	else
	{
		struct sound_mcc_halo2_sound mcc;

		channel_type = sound_mcc_halo2_sound(detail->sound.index, &mcc) && mcc.channels == 1 ? _sound_channel_type_halo2_mono : NONE;
	}
	request->sound_flags = channel_type != _sound_channel_type_halo2_mono ? 0 : _sound_halo2_flag_positional;
	request->playback_flags = 1 << _sound_playback_halo2_waits_for_chunk_bit;
	request->flags = _sound_halo2_play_state_has_flags_flag;
	request->location.distance_mode = _sound_halo2_distance_from_point;
	request->location.spatialization = _sound_halo2_spatialization_in_world;
	request->location.scale = 1.0f;
	request->location.flags = 1 << _sound_location_halo2_ignores_obstruction_bit;
	distance = sound_halo2_random_real_between(&sound_halo2_system.seed, detail->distance_lower, detail->distance_upper);
	request->location.position = listener->position;
	if (distance != 0.0f)
	{
		real pitch = sound_halo2_random_real_between(&sound_halo2_system.seed, detail->pitch_lower, detail->pitch_upper);
		real yaw = sound_halo2_random_real_between(&sound_halo2_system.seed, detail->yaw_lower, detail->yaw_upper);

		/* K direction_from_angles */
		request->location.position.x += (real)(cos(yaw) * cos(pitch)) * distance;
		request->location.position.y += (real)(sin(yaw) * cos(pitch)) * distance;
		request->location.position.z += (real)sin(pitch) * distance;
	}
	request->location.forward.i = 1.0f;
	request->location.leaf_index = listener->leaf_index;
	request->location.cluster_index = listener->cluster_index;
	return TRUE;
}

/* ---------- private code: the background sounds */

static struct sound_halo2_level_cluster *sound_halo2_structure_cluster(
	unsigned char *structure,
	long cluster_index)
{
	return TAG_BLOCK_HALO2_GET((struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_CLUSTERS), cluster_index,
		struct sound_halo2_level_cluster);
}

static struct structure_background_sound_halo2 *sound_halo2_background_sound(
	unsigned char *structure,
	long index)
{
	return TAG_BLOCK_HALO2_GET((struct tag_block_halo2 *)(structure + STRUCTURE_BSP_HALO2_BACKGROUND_SOUNDS_OFFSET), index,
		struct structure_background_sound_halo2);
}

/* K sound_cluster_pair_distance @retail 0x249d60
(sound_cluster_audibility.cpp): how far sound goes between two clusters,
by the audibility table, else the packed pair bytes */
static real sound_halo2_cluster_pair_distance(
	unsigned char *structure,
	long cluster_a,
	long cluster_b)
{
	struct tag_block_halo2 *clusters = (struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_CLUSTERS);
	struct tag_block_halo2 *audibility_block = (struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_AUDIBILITY);
	long low = cluster_a < cluster_b ? cluster_a : cluster_b;
	long high = cluster_a < cluster_b ? cluster_b : cluster_a;
	long pair;

	if (cluster_a == cluster_b)
		return 0.0f;
	pair = (clusters->count - 1) * low - (low + 1) * low / 2 + high - 1;
	if (audibility_block->count > 0)
	{
		struct sound_halo2_structure_audibility *audibility = TAG_BLOCK_HALO2_GET(audibility_block, 0,
			struct sound_halo2_structure_audibility);
		unsigned char *encoded = audibility ? TAG_BLOCK_HALO2_GET(&audibility->cluster_pair_distances, pair, unsigned char) : NULL;

		if (!encoded)
			return SOUND_HALO2_INITIAL_CLUSTER_DISTANCE;
		if (*encoded == 0)
			return 0.0f;
		if (*encoded == SOUND_HALO2_CLUSTER_OUT_OF_REACH)
			return SOUND_HALO2_OUT_OF_REACH_DISTANCE;
		return (real)(*encoded - 1) * (1.0f / SOUND_HALO2_CLUSTER_DISTANCE_INTERVALS) *
			(audibility->distance_upper - audibility->distance_lower) + audibility->distance_lower;
	}
	{
		unsigned char *packed = TAG_BLOCK_HALO2_GET((struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_CLUSTER_PAIRS), pair,
			unsigned char);

		if (!packed)
			return SOUND_HALO2_INITIAL_CLUSTER_DISTANCE;
		return (real)(*packed & ~SOUND_HALO2_PACKED_CLUSTER_BLOCKED) * (SOUND_HALO2_OUT_OF_REACH_DISTANCE / SOUND_HALO2_PACKED_DISTANCE_MAXIMUM);
	}
}

/* K sound_get_packed_cluster_audibility (@retail 0x249ed0): the pair's
packed byte without an audibility table, the blocked bit on top; a cluster
with itself is 0 */
static unsigned char sound_halo2_packed_cluster_audibility(
	unsigned char *structure,
	long cluster_a,
	long cluster_b)
{
	struct tag_block_halo2 *clusters = (struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_CLUSTERS);
	unsigned char *packed;
	long low = cluster_a < cluster_b ? cluster_a : cluster_b;
	long high = cluster_a < cluster_b ? cluster_b : cluster_a;

	if (cluster_a == cluster_b)
		return 0;
	packed = TAG_BLOCK_HALO2_GET((struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_CLUSTER_PAIRS),
		(clusters->count - 1) * low - (low + 1) * low / 2 + high - 1, unsigned char);
	return packed ? *packed : 0;
}

/* K structure_portal_distance_to_point @retail 0x14b240
(structure_cluster_portals.cpp): to the portal's disk */
static real sound_halo2_portal_distance(
	unsigned char *structure,
	struct sound_halo2_structure_portal const *portal,
	real_point3d const *point)
{
	struct sound_halo2_bsp3d *bsp = TAG_BLOCK_HALO2_GET((struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_BSP_BLOCK), 0,
		struct sound_halo2_bsp3d);
	struct sound_halo2_plane *plane = bsp ? TAG_BLOCK_HALO2_GET(&bsp->planes, portal->plane_index & 0x7FFFFFFF,
		struct sound_halo2_plane) : NULL;
	real offset[3], along, height, squared;

	offset[0] = point->x - portal->center.x;
	offset[1] = point->y - portal->center.y;
	offset[2] = point->z - portal->center.z;
	if (!plane)
		return (real)sqrt(offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2]);
	along = plane->normal.i * offset[0] + plane->normal.j * offset[1] + plane->normal.k * offset[2];
	offset[0] -= plane->normal.i * along;
	offset[1] -= plane->normal.j * along;
	offset[2] -= plane->normal.k * along;
	height = along * (plane->normal.i * plane->normal.i + plane->normal.j * plane->normal.j + plane->normal.k * plane->normal.k);
	squared = offset[0] * offset[0] + offset[1] * offset[1] + offset[2] * offset[2];
	if (portal->radius * portal->radius >= squared)
		return (real)fabs(height);
	return (real)sqrt((sqrt(squared) - portal->radius) * (sqrt(squared) - portal->radius) + height * height);
}

/* K's smooth step from full at no distance to silence at the range, in
linear gain (portal_path_gain), decibels */
static real sound_halo2_path_gain(
	real distance,
	real range)
{
	real fraction = sound_halo2_inverse_lerp_clamped(range, 0.0f, distance, FALSE);
	real smooth = fraction * fraction * 3.0f - fraction * fraction * fraction * 2.0f;
	real lower = sound_halo2_decibels_to_gain(SOUND_HALO2_SILENCE_DB);

	smooth = smooth < 0.0f ? 0.0f : smooth > 1.0f ? 1.0f : smooth;
	return sound_halo2_gain_to_decibels((1.0f - lower) * smooth + lower);
}

/* K sound_portal_find_ambient_paths @retail 0x18d730
(sound_portal_paths.cpp): each background sound in range once, nearest
first by its shortest path (the clusters' travel and the listener's
distance to the portal); the listener's own at no distance, with its
nearest way out */
static long sound_halo2_find_ambient_paths(
	unsigned char *structure,
	long cluster_index,
	real_point3d const *point,
	long *indices,
	real *gains,
	long *portals,
	long *clusters)
{
	struct tag_block_halo2 *sounds = (struct tag_block_halo2 *)(structure + STRUCTURE_BSP_HALO2_BACKGROUND_SOUNDS_OFFSET);
	struct tag_block_halo2 *paths = (struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_SOUND_PATHS);
	struct tag_block_halo2 *portal_block = (struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_PORTALS);
	struct sound_halo2_level_cluster *cluster = sound_halo2_structure_cluster(structure, cluster_index);
	struct sound_halo2_portal_path_list *list;
	real distances[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
	long nearest_portals[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
	long nearest_clusters[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
	long order[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
	boolean reached[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
	real nearest_distance = FLT_MAX;
	long sound_count = sounds->count < SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS ? sounds->count : SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS;
	long count = 0, i, j;

	if (!cluster)
		return 0;
	memset(reached, 0, sizeof(reached));
	if (cluster->sound_index >= 0 && cluster->sound_index < sound_count)
	{
		nearest_clusters[cluster->sound_index] = cluster_index;
		nearest_portals[cluster->sound_index] = NONE;
		distances[cluster->sound_index] = 0.0f;
		reached[cluster->sound_index] = TRUE;
	}
	list = cluster->sound_path_index != NONE ? TAG_BLOCK_HALO2_GET(paths, cluster->sound_path_index, struct sound_halo2_portal_path_list) : NULL;
	for (i = 0; list && i < list->portals.count; i++)
	{
		short *encoded = TAG_BLOCK_HALO2_GET(&list->portals, i, short);
		struct sound_halo2_structure_portal *portal;
		struct sound_halo2_level_cluster *other;
		long other_index;
		real travel, distance;

		if (!encoded || !(portal = TAG_BLOCK_HALO2_GET(portal_block, *encoded & 0x7FFF, struct sound_halo2_structure_portal)))
			continue;
		other_index = portal->clusters[((unsigned short)*encoded >> 15) & 1];
		other = sound_halo2_structure_cluster(structure, other_index);
		if (!other || (portal->flags & SOUND_HALO2_PORTAL_CLOSED_FLAGS) || other->sound_index == cluster->sound_index)
			continue;
		travel = sound_halo2_cluster_pair_distance(structure, cluster_index, other_index);
		distance = sound_halo2_portal_distance(structure, portal, point) + travel;
		if (nearest_distance >= distance && cluster->sound_index >= 0 && cluster->sound_index < sound_count)
		{
			nearest_portals[cluster->sound_index] = *encoded & 0x7FFF;
			nearest_distance = distance;
		}
		if (other->sound_index >= 0 && other->sound_index < sound_count)
		{
			struct structure_background_sound_halo2 *sound = sound_halo2_background_sound(structure, other->sound_index);
			real limit = sound ? sound->range : SOUND_HALO2_AMBIENT_FALLBACK_RANGE;

			if (limit >= travel)
			{
				if (reached[other->sound_index])
					limit = distances[other->sound_index];
				if (limit >= distance)
				{
					distances[other->sound_index] = distance;
					nearest_clusters[other->sound_index] = other_index;
					nearest_portals[other->sound_index] = *encoded & 0x7FFF;
					reached[other->sound_index] = TRUE;
				}
			}
		}
	}
	/* by distance, the unreached last (K's c_array_sorter: here an
	insertion sort, stable) */
	for (i = 0; i < sound_count; i++)
	{
		order[i] = i;
		if (!reached[i])
			distances[i] = FLT_MAX;
	}
	for (i = 1; i < sound_count; i++)
	{
		long key = order[i];

		for (j = i - 1; j >= 0 && distances[order[j]] > distances[key]; j--)
			order[j + 1] = order[j];
		order[j + 1] = key;
	}
	for (i = 0; i < sound_count; i++)
	{
		long index = order[i];
		struct structure_background_sound_halo2 *sound;

		if (!reached[index])
			break;
		sound = sound_halo2_background_sound(structure, index);
		indices[count] = index;
		gains[count] = sound_halo2_path_gain(distances[index], sound && sound->range > SOUND_HALO2_MINIMUM_PATH_DISTANCE ?
			sound->range : SOUND_HALO2_MINIMUM_PATH_DISTANCE);
		portals[count] = nearest_portals[index];
		clusters[count] = nearest_clusters[index];
		count++;
	}
	return count;
}

/* K loop_path_fade_time: a background sound's fade, two seconds for none */
static real sound_halo2_background_fade_time(
	unsigned char *structure,
	long source)
{
	struct structure_background_sound_halo2 *sound = sound_halo2_background_sound(structure, source);

	return sound && !(fabs(sound->fade_time) < SOUND_HALO2_AMBIENT_FADE_EPSILON) ? sound->fade_time :
		SOUND_HALO2_DEFAULT_AMBIENT_FADE_SECONDS;
}

static real sound_halo2_background_inside_gain(
	struct structure_background_sound_halo2 const *sound)
{
	return (sound->flags & (1 << _background_sound_halo2_has_gains_bit)) ? sound->inside : 1.0f;
}

/* K sound_ambience_update_loops @retail 0x18ae80
(sound_looping_paths.cpp): the nearest two distinct background loops fade
toward their paths' levels, blended from the portal gain to the inside or
outside gain over the sound's range; the rest fade out and stop; the
listener's detail loop is the first sound's when its path is the
listener's own. (The weather's fade comes with the weather) */
static void sound_halo2_ambience_update_loops(
	unsigned char *structure,
	real_point3d const *point,
	long cluster_index,
	real elapsed)
{
	struct
	{
		long tag, source, cluster;
		real decibels, scale, step, inside, portal, outside, portal_distance;
		boolean allow_details;
	} targets[SOUND_HALO2_CHOSEN_BACKGROUND_LOOPS];
	long target_count = 0, primary_sound = NONE, detail, i, j;
	boolean used[SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS];

	if (cluster_index != NONE)
	{
		long indices[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS], portals[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
		long clusters[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
		real gains[SOUND_HALO2_MAXIMUM_BACKGROUND_SOUNDS];
		long count = sound_halo2_find_ambient_paths(structure, cluster_index, point, indices, gains, portals, clusters);
		boolean inside;

		for (i = 0; i < count && target_count != SOUND_HALO2_CHOSEN_BACKGROUND_LOOPS; i++)
		{
			struct structure_background_sound_halo2 *sound = sound_halo2_background_sound(structure, indices[i]);
			boolean duplicate = FALSE;

			if (!sound || sound->tag == NONE)
				continue;
			for (j = 0; j < target_count && !duplicate; j++)
				duplicate = targets[j].tag == sound->tag;
			if (duplicate)
				continue;
			targets[target_count].tag = sound->tag;
			targets[target_count].source = indices[i];
			targets[target_count].decibels = gains[i];
			targets[target_count].cluster = clusters[i];
			if (sound->flags & (1 << _background_sound_halo2_has_gains_bit))
			{
				targets[target_count].inside = sound->inside;
				targets[target_count].portal = sound->portal;
				targets[target_count].outside = sound->outside;
			}
			else
				targets[target_count].inside = targets[target_count].portal = targets[target_count].outside = 1.0f;
			if (portals[i] != NONE)
			{
				struct sound_halo2_structure_portal *portal = TAG_BLOCK_HALO2_GET((struct tag_block_halo2 *)(structure +
					SOUND_HALO2_STRUCTURE_PORTALS), portals[i], struct sound_halo2_structure_portal);

				targets[target_count].portal_distance = portal ? sound_halo2_portal_distance(structure, portal, point) : 0.0f;
			}
			else
				targets[target_count].portal_distance = 0.0f;
			target_count++;
		}
		inside = count > 0 && cluster_index == clusters[0];
		if (count > 1 && target_count && inside)
		{
			struct structure_background_sound_halo2 *sound = sound_halo2_background_sound(structure, targets[0].source);

			for (i = 1; i < count && sound; i++)
			{
				struct structure_background_sound_halo2 *other = sound_halo2_background_sound(structure, indices[i]);

				if (other && other->tag == targets[0].tag)
				{
					struct sound_halo2_structure_portal *portal = portals[i] != NONE ? TAG_BLOCK_HALO2_GET((struct tag_block_halo2 *)(structure +
						SOUND_HALO2_STRUCTURE_PORTALS), portals[i], struct sound_halo2_structure_portal) : NULL;

					if (portal)
						targets[0].portal_distance = sound_halo2_portal_distance(structure, portal, point);
					if (sound->flags & (1 << _background_sound_halo2_outside_like_next_bit))
						targets[0].outside = sound_halo2_background_inside_gain(other);
					if (sound->flags & (1 << _background_sound_halo2_portal_like_next_bit))
						targets[0].portal = sound_halo2_background_inside_gain(other);
					break;
				}
			}
		}
		for (i = 0; i < target_count; i++)
		{
			struct structure_background_sound_halo2 *sound = sound_halo2_background_sound(structure, targets[i].source);
			real fraction = sound_halo2_inverse_lerp_clamped(0.0f, sound ? sound->range : 0.0f, targets[i].portal_distance, TRUE);
			real blend = fraction * fraction * 3.0f - fraction * fraction * fraction * 2.0f;
			real scale = inside ? targets[i].inside : targets[i].outside;

			blend = blend < 0.0f ? 0.0f : blend > 1.0f ? 1.0f : blend;
			targets[i].scale = (scale - targets[i].portal) * blend + targets[i].portal;
			targets[i].allow_details = i == 0 && !(cinematics_halo2_cutscene() && cinematics_halo2_cutscene()->is_playing);
			targets[i].step = elapsed / sound_halo2_background_fade_time(structure, targets[i].source);
		}
		if (inside && target_count)
			primary_sound = targets[0].source;
	}
	/* the loops with a background source, none wanted yet */
	for (i = 0; i < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; i++)
	{
		used[i] = FALSE;
		if (looping_sounds_halo2.instances[i].salt && looping_sounds_halo2.instances[i].ambient_source_index != NONE)
			looping_sounds_halo2.instances[i].flags &= ~_looping_sound_halo2_wanted_flag;
	}
	for (i = 0; i < target_count; i++)
	{
		long index = NONE;
		struct looping_sound_halo2_instance *sound;
		real current;

		for (j = 0; j < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; j++)
		{
			struct looping_sound_halo2_instance *candidate = &looping_sounds_halo2.instances[j];

			if (candidate->salt && candidate->ambient_source_index != NONE && !used[j] && candidate->definition_index == targets[i].tag &&
				!(candidate->flags & _looping_sound_halo2_stop_requested_flag))
			{
				index = looping_sound_halo2_index(j);
				used[j] = TRUE;
				break;
			}
		}
		if (index == NONE)
		{
			index = looping_sound_halo2_new(targets[i].tag, targets[i].scale);
			if (index != NONE)
			{
				looping_sound_halo2_get(index)->decibels = SOUND_HALO2_SILENCE_DB;
				used[index & 0xFFFF] = TRUE;
			}
		}
		if (!(sound = looping_sound_halo2_get(index)))
			continue;
		current = sound_halo2_decibels_to_gain(sound->decibels);
		sound_halo2_apply_limited_delta(&current, sound_halo2_decibels_to_gain(targets[i].decibels) - current, targets[i].step);
		sound->decibels = sound_halo2_gain_to_decibels(current);
		sound->flags |= _looping_sound_halo2_wanted_flag;
		if (targets[i].allow_details)
			sound->flags &= ~_looping_sound_halo2_no_details_flag;
		else
			sound->flags |= _looping_sound_halo2_no_details_flag;
		sound->cluster_index = (short)targets[i].cluster;
		sound_halo2_apply_limited_delta(&sound->scale, targets[i].scale - sound->scale, targets[i].step);
		sound->ambient_source_index = targets[i].source;
	}
	/* the unwanted fade out; under the threshold they stop */
	for (i = 0; i < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; i++)
	{
		struct looping_sound_halo2_instance *sound = &looping_sounds_halo2.instances[i];

		if (sound->salt && sound->ambient_source_index != NONE && !(sound->flags & _looping_sound_halo2_wanted_flag))
		{
			real step = elapsed / sound_halo2_background_fade_time(structure, sound->ambient_source_index);
			real gain = sound_halo2_decibels_to_gain(sound->decibels);

			sound_halo2_apply_limited_delta(&gain, 0.0f - gain, step);
			sound_halo2_apply_limited_delta(&sound->scale, 0.0f - sound->scale, step);
			if (fabs(gain) < SOUND_HALO2_SILENT_GAIN_THRESHOLD)
				sound->flags |= _looping_sound_halo2_stop_requested_flag;
			else
				sound->decibels = sound_halo2_gain_to_decibels(gain);
		}
	}
	/* the listener's detail loop */
	detail = NONE;
	if (primary_sound != NONE)
	{
		struct structure_background_sound_halo2 *sound = sound_halo2_background_sound(structure, primary_sound);

		detail = sound ? sound->detail_tag : NONE;
		if (sound && sound->tag != looping_sounds_halo2.last_primary_tag)
		{
			looping_sounds_halo2.last_primary_tag = sound->tag;
			looping_sounds_halo2.ambience_switches++;
			platform_log("halo2 sound: background %s (cluster %ld)", cache_files_halo2_tag_name(sound->tag), cluster_index);
		}
	}
	looping_sounds_halo2.ambience_primary = primary_sound;
	{
		struct looping_sound_halo2_instance *current = looping_sound_halo2_get(looping_sounds_halo2.detail_index);

		if (current && current->definition_index != detail)
		{
			current->flags |= _looping_sound_halo2_stop_requested_flag;
			looping_sounds_halo2.detail_index = NONE;
			current = NULL;
		}
		if (!current)
			looping_sounds_halo2.detail_index = NONE;
		if (looping_sounds_halo2.detail_index == NONE && detail != NONE)
			looping_sounds_halo2.detail_index = looping_sound_halo2_new(detail, 1.0f);
	}
}

/* ---------- public code */

void looping_sounds_halo2_reset(
	void)
{
	memset(&looping_sounds_halo2, 0, sizeof(looping_sounds_halo2));
	looping_sounds_halo2.detail_index = NONE;
	looping_sounds_halo2.ambience_primary = NONE;
	looping_sounds_halo2.last_primary_tag = NONE;
}

/* K game_looping_sounds_update @retail 0x18c060 (sound_frame_sources.cpp)
with sound_listener_update_environments @retail 0x18bb80: the first
listener's background loops by its cluster, the ambience that ducks (a
cutscene's first, then a sound that asked for it), then each loop's
request. (K runs it each frame the game time moves; ours each sound frame.
The environments' reverbs come with the environments) */
void looping_sounds_halo2_game_update(
	real elapsed)
{
	struct sound_halo2_listener *listener = &sound_halo2_system.listeners[sound_halo2_local_player_first_index()];
	struct cinematics_halo2_cutscene *cutscene = cinematics_halo2_cutscene();
	unsigned char *structure = sound_halo2_structure();
	long ambience_index = NONE;
	long i;

	if (structure && listener->active && listener->cluster_index != NONE)
		sound_halo2_ambience_update_loops(structure, &listener->position, listener->cluster_index, elapsed);
	if (cutscene && cutscene->is_playing)
		ambience_index = _sound_ambience_halo2_cutscene;
	else
		ambience_index = sound_halo2_impulses_ambience();
	sound_halo2_set_ambience(ambience_index);
	for (i = 0; i < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; i++)
	{
		if (looping_sounds_halo2.instances[i].salt)
			looping_sound_halo2_start_or_continue(looping_sound_halo2_index(i));
	}
	sound_halo2_system.sources_updated = TRUE;
}

/* K looping_sounds_update @retail 0x21b0e0: each loop's due details (a
skip also draws the next time). (The pitch scale's rate of change and the
overlapping ranges' gains come with the scripts' and objects' loops) */
void looping_sounds_halo2_update(
	boolean sources_updated)
{
	long i, j;

	(void)sources_updated;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; i++)
	{
		struct looping_sound_halo2_instance *sound = &looping_sounds_halo2.instances[i];
		struct looping_sound_halo2 *definition;

		if (!sound->salt || (sound->flags & (_looping_sound_halo2_stop_requested_flag | _looping_sound_halo2_no_details_flag)) ||
			!(definition = sound_halo2_looping_sound(sound->definition_index)))
			continue;
		for (j = 0; j < definition->detail_sounds.count && j < SOUND_HALO2_MAXIMUM_LOOPING_DETAILS; j++)
		{
			struct looping_detail_halo2 *detail = TAG_BLOCK_HALO2_GET(&definition->detail_sounds, j, struct looping_detail_halo2);
			struct sound_halo2_play_state request;
			long reason;

			if (!detail || detail->sound.index == NONE || sound->detail_times[j] >= sound_halo2_system.clock_milliseconds)
				continue;
			if (detail->flags & (1 << _looping_detail_halo2_only_with_alternate_bit))
				continue;
			if (!looping_sound_halo2_prepare_detail(detail, &request))
				continue;
			if (sound_halo2_playback_start(detail->sound.index, &request, &reason) != NONE)
				looping_sounds_halo2.details_started++;
			else if (reason != _sound_halo2_start_failure_skipped)
				continue;
			sound->detail_times[j] = (long)(sound_halo2_random_real_between(&sound_halo2_system.seed, detail->period_lower,
				detail->period_upper) * SOUND_HALO2_MILLISECONDS_PER_SECOND) + sound_halo2_system.clock_milliseconds;
		}
	}
}

/* K looping_sound_feed_voice's advance at a permutation's end: the primary
sound's next phase, else the loop's next permutation by the track's mask;
a loop that plays once ends there */
boolean looping_sounds_halo2_next_permutation(
	long sound_index)
{
	struct sound_halo2_playback *playing = sound_halo2_playback_get(sound_index);
	struct looping_sound_halo2_instance *sound = playing ? looping_sound_halo2_get(playing->looping_sound_index) : NULL;
	struct looping_sound_halo2 *definition = sound ? sound_halo2_looping_sound(sound->definition_index) : NULL;
	struct looping_track_halo2 *track_definition;
	struct looping_sound_halo2_track *track;
	struct sound_definition_halo2 *played;
	long count;

	if (!definition || playing->track_index < 0 || playing->track_index >= SOUND_HALO2_MAXIMUM_LOOPING_TRACKS ||
		!(track_definition = looping_sound_halo2_track_definition(sound, playing->track_index)))
		return FALSE;
	track = &sound->tracks[playing->track_index];
	if (track->primary_sound_index == sound_index && track->next_phase != track->phase &&
		looping_sound_halo2_phase_sound(track_definition, track->next_phase) != NONE)
	{
		looping_sound_halo2_track_advance_state(sound, track, track_definition, sound_index);
		return TRUE;
	}
	if (playing->state == _sound_halo2_plays_loop_end || playing->state == _sound_halo2_plays_loop_start)
	{
		/* an ending (or a start without a loop) has nothing after it */
		playing->state = _sound_halo2_plays_loop_last_chunks;
		return FALSE;
	}
	if (definition->flags & (1 << _looping_sound_halo2_plays_once_bit))
	{
		playing->state = _sound_halo2_plays_loop_last_chunks;
		if (track->primary_sound_index == sound_index)
			sound->flags |= _looping_sound_halo2_ended_flag;
		return FALSE;
	}
	played = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(playing->definition_index);
	if (played)
	{
		struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(played, playing->pitch_range_index);

		count = range ? range->permutation_count : 0;
	}
	else
	{
		struct sound_mcc_halo2_range range;

		count = sound_mcc_halo2_range(playing->definition_index, playing->pitch_range_index, &range) ? range.permutation_count : 0;
	}
	if (count <= 0)
		return FALSE;
	sound_halo2_playback_set_chunk(sound_index, playing->definition_index, playing->pitch_range_index,
		sound_halo2_choose_unused_permutation(played, playing->pitch_range_index, count, &track->used_permutations,
			playing->permutation_index, &sound_halo2_system.seed, NULL, FALSE), 0);
	return TRUE;
}

/* K looping_sound_find_by_tag @retail 0x18d1c0
(looping_sound_tag_lookup.cpp): the tag's active loop */
static long looping_sound_halo2_find_by_tag(
	long tag_index)
{
	long i;

	for (i = 0; i < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; i++)
	{
		struct looping_sound_halo2_instance *sound = &looping_sounds_halo2.instances[i];

		if (sound->salt && sound->definition_index == tag_index && (sound->flags & _looping_sound_halo2_active_flag))
			return looping_sound_halo2_index(i);
	}
	return NONE;
}

/* K looping_sounds_stop_tag: the tag's active loop asked to stop, with its
end tracks or (quickly) its sounds faded over 10 ms */
static void looping_sound_halo2_stop_tag(
	long tag_index,
	boolean quickly)
{
	long index = looping_sound_halo2_find_by_tag(tag_index);
	struct looping_sound_halo2_instance *sound = looping_sound_halo2_get(index);
	long i;

	if (!sound)
		return;
	sound->flags |= _looping_sound_halo2_stop_requested_flag;
	sound->flags &= ~_looping_sound_halo2_active_flag;
	if (!quickly)
		return;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		struct sound_halo2_playback *playing = &sound_halo2_system.sources[i];

		if (playing->salt && playing->looping_sound_index == index && !playing->fade_end_time)
			looping_sound_halo2_fade(((long)(unsigned short)playing->salt << 16) | i, _sound_halo2_fade_linear,
				SOUND_HALO2_LOOP_QUICK_FADE_SECONDS, FALSE);
	}
}

/* K looping_sound_start_by_tag @retail 0x18a430
(object_looping_sound_playback.cpp): the tag's active loop stopped, a new
one begun, on the object if there is one. (The object's loop follows it
and a music track's detaches it with the objects' loops; here the loop
stays where the object was) */
void looping_sounds_halo2_start_by_tag(
	long tag_index,
	long object_index,
	real scale)
{
	struct looping_sound_halo2 *definition = sound_halo2_looping_sound(tag_index);
	struct looping_sound_halo2_instance *sound;
	long index;

	if (tag_index == NONE || !definition)
		return;
	looping_sound_halo2_stop_tag(tag_index, FALSE);
	index = looping_sound_halo2_new(tag_index, scale);
	if (!(sound = looping_sound_halo2_get(index)))
		return;
	sound->flags |= _looping_sound_halo2_active_flag;
	if (object_index != NONE)
	{
		struct object_halo2 *object = object_halo2_get(object_index);

		if (object)
		{
			sound->source.spatialization = _sound_halo2_spatialization_in_world;
			sound->source.position = object->bounds_center;
			sound->source.forward = object->forward;
			object_halo2_location_for_point(&sound->source.position, &sound->source.leaf_index, &sound->source.cluster_index);
		}
	}
}

/* K looping_sound_stop_by_tag @retail 0x18a4d0 and
looping_sound_stop_tag_quickly @retail 0x18a530 */
void looping_sounds_halo2_stop_by_tag(
	long tag_index,
	boolean quickly)
{
	if (tag_index != NONE)
		looping_sound_halo2_stop_tag(tag_index, quickly);
}

/* K looping_sound_track_stopped @retail 0x21adb0 */
void looping_sounds_halo2_sound_stopped(
	long sound_index)
{
	struct sound_halo2_playback *playing = sound_halo2_playback_get(sound_index);
	struct looping_sound_halo2_instance *sound = playing ? looping_sound_halo2_get(playing->looping_sound_index) : NULL;

	if (!sound)
		return;
	if (sound->playing_sound_count > 0)
		sound->playing_sound_count--;
	if (playing->track_index >= 0 && playing->track_index < SOUND_HALO2_MAXIMUM_LOOPING_TRACKS &&
		sound->tracks[playing->track_index].primary_sound_index == sound_index)
		sound->tracks[playing->track_index].primary_sound_index = NONE;
}

/* the loop's level for its sounds: the background path's */
real looping_sounds_halo2_sound_gain(
	long sound_index)
{
	struct sound_halo2_playback *playing = sound_halo2_playback_get(sound_index);
	struct looping_sound_halo2_instance *sound = playing ? looping_sound_halo2_get(playing->looping_sound_index) : NULL;

	return sound ? sound->decibels : 0.0f;
}

real looping_sounds_halo2_track_scale(
	long sound_index)
{
	struct sound_halo2_playback *playing = sound_halo2_playback_get(sound_index);
	struct looping_sound_halo2_instance *sound = playing ? looping_sound_halo2_get(playing->looping_sound_index) : NULL;

	if (!sound || playing->track_index < 0 || playing->track_index >= SOUND_HALO2_MAXIMUM_LOOPING_TRACKS)
		return playing ? playing->location.scale : 0.0f;
	return sound->scale;
}

void looping_sounds_halo2_statistics(
	struct sound_halo2_statistics *statistics)
{
	long i;

	for (i = 0; i < SOUND_HALO2_MAXIMUM_LOOPING_SOUNDS; i++)
	{
		struct looping_sound_halo2_instance *sound = &looping_sounds_halo2.instances[i];

		if (!sound->salt)
			continue;
		statistics->looping_sounds++;
		if (sound->ambient_source_index != NONE)
		{
			statistics->ambience_loops++;
			if (sound->ambient_source_index == looping_sounds_halo2.ambience_primary)
				statistics->ambience_gain = sound_halo2_decibels_to_gain(sound->decibels);
		}
	}
	statistics->loops_started = looping_sounds_halo2.loops_started;
	statistics->details_started = looping_sounds_halo2.details_started;
	statistics->ambience_primary = looping_sounds_halo2.ambience_primary;
	statistics->ambience_switches = looping_sounds_halo2.ambience_switches;
}

/* ---------- public code: the clusters' sound paths, for the AI's hearing */

/* K sound_cluster_pair_is_blocked (sound_cluster_audibility.cpp @retail
0x249c20): the audibility table's bit, else the packed byte's top bit */
boolean sound_halo2_cluster_pair_is_blocked(
	long cluster_a,
	long cluster_b)
{
	unsigned char *structure = sound_halo2_structure();
	struct tag_block_halo2 *clusters, *audibility_block;

	if (!structure || cluster_a == cluster_b)
		return FALSE;
	clusters = (struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_CLUSTERS);
	audibility_block = (struct tag_block_halo2 *)(structure + SOUND_HALO2_STRUCTURE_AUDIBILITY);
	if (audibility_block->count > 0)
	{
		struct sound_halo2_structure_audibility *audibility = TAG_BLOCK_HALO2_GET(audibility_block, 0,
			struct sound_halo2_structure_audibility);
		long low = cluster_a < cluster_b ? cluster_a : cluster_b;
		long high = cluster_a < cluster_b ? cluster_b : cluster_a;
		long index = (clusters->count - 1) * low - (low + 1) * low / 2 + high - 1;
		unsigned long *bits = audibility ?
			TAG_BLOCK_HALO2_GET(&audibility->cluster_pair_bits, index >> 5, unsigned long) : NULL;

		return bits && (*bits & (1UL << (index & 31))) ? TRUE : FALSE;
	}
	return (sound_halo2_packed_cluster_audibility(structure, cluster_a, cluster_b) & SOUND_HALO2_PACKED_CLUSTER_BLOCKED) ?
		TRUE : FALSE;
}

/* K sound_cluster_pair_distance (@retail 0x249d60) for the loaded
structure; 0 within a cluster */
real sound_halo2_cluster_pair_distance_loaded(
	long cluster_a,
	long cluster_b)
{
	unsigned char *structure = sound_halo2_structure();

	return structure ? sound_halo2_cluster_pair_distance(structure, cluster_a, cluster_b) :
		(cluster_a != cluster_b ? SOUND_HALO2_INITIAL_CLUSTER_DISTANCE : 0.0f);
}

/* K location_is_hard_to_see_in (location_queries.cpp @retail 0x11bf30):
the cluster's background loop has the hard-to-see flag (the lsnd's first
byte, K _looping_sound_hard_to_see_flag) */
boolean sound_halo2_cluster_is_hard_to_see_in(
	long cluster_index)
{
	unsigned char *structure = sound_halo2_structure();
	struct sound_halo2_level_cluster *cluster;
	struct structure_background_sound_halo2 *entry;
	unsigned char const *loop;

	if (!structure || cluster_index == NONE)
		return FALSE;
	cluster = sound_halo2_structure_cluster(structure, cluster_index);
	if (!cluster || cluster->sound_index == NONE)
		return FALSE;
	entry = sound_halo2_background_sound(structure, cluster->sound_index);
	if (!entry || entry->tag == NONE)
		return FALSE;
	loop = (unsigned char const *)sound_halo2_looping_sound(entry->tag);
	return loop && (loop[0] & SOUND_HALO2_LOOP_HARD_TO_SEE_FLAG) ? TRUE : FALSE;
}

#endif
