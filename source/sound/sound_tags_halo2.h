/*
SOUND_TAGS_HALO2.H

Halo 2's sound tags read (docs/halo2-engine.md, kind 1 beside Halo 1's
sound/sound_definitions.c): a sound tag's pitch ranges, permutations and
chunks through the map's sound globals (the records are in
port/common/halo2/definitions/sound_definitions_halo2.h), and a
permutation's samples decoded through the sound cache.

Every index is checked against its table, so a damaged map gives NULL, not
a read past a block.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/sound_playback.cpp (sound_system_reset_for_map: the sound
globals; sound_definition_can_play), K/include/sound/sound_definition_records.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_TAGS_HALO2_H
#define __SOUND_TAGS_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- structures */

struct sound_definition_halo2;
struct sound_globals_halo2;
struct sound_pitch_range_halo2;
struct sound_permutation_halo2;
struct sound_chunk_halo2;
struct sound_class_halo2;
struct looping_sound_halo2;

/* what a permutation decodes to */
struct sound_halo2_samples
{
	/* its channels and rate */
	long channels;
	long rate;
	/* the frames decoded, and (for the level) the sum of their samples'
	squares and the largest magnitude, over every channel */
	unsigned long frames;
	double sum_of_squares;
	long peak;
};

/* a decoded block of frames, interleaved (channels samples a frame) */
typedef void (*sound_halo2_frames_proc)(void *context, short const *frames, long frame_count, long channels);

/* ---------- prototypes/SOUND_TAGS_HALO2.C */

/* the loaded map's sound globals (K g_sound_globals_definition, as K
sound_system_reset_for_map @retail 0x125690 finds it: the globals' sound
globals element, +0x20); NULL if there is none */
struct sound_globals_halo2 *sound_halo2_globals(void);
/* the sound tag of an index ('snd!'), NULL if it isn't one */
struct sound_definition_halo2 *sound_halo2_definition(long definition_index);
/* the sound class of an index (K sound_class_by_index @retail 0x221810) */
struct sound_class_halo2 *sound_halo2_class(long class_index);
struct looping_sound_halo2 *sound_halo2_looping_sound(long looping_sound_index);

/* a sound's pitch range (its own index), a range's permutation and a
permutation's chunk; NULL if out of range */
struct sound_pitch_range_halo2 *sound_halo2_pitch_range(struct sound_definition_halo2 const *definition, long range_index);
struct sound_permutation_halo2 *sound_halo2_permutation(struct sound_pitch_range_halo2 const *range, long permutation_index);
struct sound_chunk_halo2 *sound_halo2_chunk(struct sound_permutation_halo2 const *permutation, long chunk_index);

/* the sample rate (Hz) of K e_sound_sample_rate; 0 if none */
long sound_halo2_sample_rate(long sample_rate_index);
/* a packed sound's channels: 1 mono, 2 stereo; 0 for another */
long sound_halo2_channel_count(struct sound_definition_halo2 const *definition);

/* K sound_definition_can_play @retail 0x126bd0, the packed half: a packed
format and a permutation in the first pitch range (the WMA half is the
sound system's: sound_halo2.c) */
boolean sound_halo2_definition_is_packed(struct sound_definition_halo2 const *definition);

/* a packed permutation's frames, from its byte count (64 a channel block) */
unsigned long sound_halo2_permutation_frames(struct sound_definition_halo2 const *definition,
	struct sound_permutation_halo2 const *permutation);

/* A packed permutation decoded (Xbox ADPCM, content_audio.h) through the
sound cache: each chunk loaded for owner and locked, its blocks decoded and
given to give (NULL: only counted), then let go. FALSE if a chunk can't be
had or isn't whole blocks. */
boolean sound_halo2_permutation_decode(long owner, struct sound_definition_halo2 const *definition,
	struct sound_permutation_halo2 const *permutation, sound_halo2_frames_proc give, void *context,
	struct sound_halo2_samples *samples);

#endif

#endif
