/*
SOUND_TAGS_HALO2.C

Halo 2's sound tags read (sound_tags_halo2.h). Each function cites its
original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later). The bounds checks are ours.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "tag_files/tag_groups.h"
#include "math/real_math.h"
#include "cache/cache_files_halo2.h"
#include "sound/sound_cache_halo2.h"
#include "sound/sound_tags_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "content_audio.h"

#include <string.h>

/* ---------- constants */

enum
{
	/* the frames decoded at once (a packed chunk's blocks in turn) */
	SOUND_HALO2_DECODE_FRAMES = SOUND_HALO2_PACKED_BLOCK_SAMPLES,
};

/* K e_sound_sample_rate */
static long const sound_halo2_sample_rates[SOUND_HALO2_SAMPLE_RATE_COUNT] = { 22050, 44100, 32000 };

/* ---------- public code */

struct sound_globals_halo2 *sound_halo2_globals(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct globals_sound_halo2 *sound;

	if (!globals)
		return NULL;
	sound = TAG_BLOCK_HALO2_GET(&globals->sound_globals, 0, struct globals_sound_halo2);
	if (!sound || sound->sound_globals_tag_index == NONE)
		return NULL;
	return tag_get(SOUND_GLOBALS_HALO2_GROUP_TAG, sound->sound_globals_tag_index);
}

struct sound_definition_halo2 *sound_halo2_definition(
	long definition_index)
{
	if (definition_index == NONE)
		return NULL;
	return tag_get(SOUND_HALO2_GROUP_TAG, definition_index);
}

/* K sound_class_by_index (sound_class_definitions.cpp): the globals' sound
classes tag's entry */
struct sound_class_halo2 *sound_halo2_class(
	long class_index)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct globals_sound_halo2 *sound;
	struct sound_classes_halo2 *classes;

	if (!globals || class_index < 0 || class_index >= SOUND_HALO2_CLASS_COUNT)
		return NULL;
	sound = TAG_BLOCK_HALO2_GET(&globals->sound_globals, 0, struct globals_sound_halo2);
	if (!sound)
		return NULL;
	classes = tag_get(SOUND_CLASSES_HALO2_GROUP_TAG, sound->sound_classes_tag_index);
	return classes ? TAG_BLOCK_HALO2_GET(&classes->classes, class_index, struct sound_class_halo2) : NULL;
}

struct looping_sound_halo2 *sound_halo2_looping_sound(
	long looping_sound_index)
{
	if (looping_sound_index == NONE)
		return NULL;
	return tag_get(LOOPING_SOUND_HALO2_GROUP_TAG, looping_sound_index);
}

struct sound_pitch_range_halo2 *sound_halo2_pitch_range(
	struct sound_definition_halo2 const *definition,
	long range_index)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();

	if (!globals || !definition || range_index < 0 || range_index >= definition->pitch_range_count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->pitch_ranges, definition->pitch_range_base + range_index,
		struct sound_pitch_range_halo2);
}

struct sound_permutation_halo2 *sound_halo2_permutation(
	struct sound_pitch_range_halo2 const *range,
	long permutation_index)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();

	if (!globals || !range || permutation_index < 0 || permutation_index >= range->permutation_count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->permutations, range->first_permutation + permutation_index,
		struct sound_permutation_halo2);
}

struct sound_chunk_halo2 *sound_halo2_chunk(
	struct sound_permutation_halo2 const *permutation,
	long chunk_index)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();

	if (!globals || !permutation || chunk_index < 0 || chunk_index >= permutation->chunk_count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->chunks, permutation->first_chunk + chunk_index, struct sound_chunk_halo2);
}

long sound_halo2_sample_rate(
	long sample_rate_index)
{
	if (sample_rate_index < 0 || sample_rate_index >= SOUND_HALO2_SAMPLE_RATE_COUNT)
		return 0;
	return sound_halo2_sample_rates[sample_rate_index];
}

long sound_halo2_channel_count(
	struct sound_definition_halo2 const *definition)
{
	if (!definition || definition->format != _sound_format_halo2_packed)
		return 0;
	switch (definition->type)
	{
	case _sound_channel_type_halo2_mono:
		return 1;
	case _sound_channel_type_halo2_stereo:
		return 2;
	}
	return 0;
}

boolean sound_halo2_definition_is_packed(
	struct sound_definition_halo2 const *definition)
{
	struct sound_pitch_range_halo2 const *range;

	if (!definition || definition->format != _sound_format_halo2_packed || definition->type == _sound_channel_type_halo2_wma)
		return FALSE;
	if (!definition->pitch_range_count)
		return FALSE;
	range = sound_halo2_pitch_range(definition, 0);
	return range && range->permutation_count != 0;
}

unsigned long sound_halo2_permutation_frames(
	struct sound_definition_halo2 const *definition,
	struct sound_permutation_halo2 const *permutation)
{
	long channels = sound_halo2_channel_count(definition);

	if (!channels || !permutation || permutation->byte_count < 0)
		return 0;
	return (unsigned long)permutation->byte_count / (unsigned long)(SOUND_HALO2_PACKED_BLOCK_BYTES * channels) *
		SOUND_HALO2_PACKED_BLOCK_SAMPLES;
}

boolean sound_halo2_permutation_decode(
	long owner,
	struct sound_definition_halo2 const *definition,
	struct sound_permutation_halo2 const *permutation,
	sound_halo2_frames_proc give,
	void *context,
	struct sound_halo2_samples *samples)
{
	long channels = sound_halo2_channel_count(definition);
	long block_bytes = SOUND_HALO2_PACKED_BLOCK_BYTES * channels;
	long chunk_index;

	memset(samples, 0, sizeof(*samples));
	if (!channels || !permutation)
		return FALSE;
	samples->channels = channels;
	samples->rate = sound_halo2_sample_rate(definition->sample_rate_index);
	for (chunk_index = 0; chunk_index < permutation->chunk_count; chunk_index++)
	{
		struct sound_chunk_halo2 *chunk = sound_halo2_chunk(permutation, chunk_index);
		unsigned long result;
		unsigned char const *data;
		unsigned long size;
		unsigned long at;

		if (!chunk)
			return FALSE;
		size = SOUND_CHUNK_HALO2_SIZE(chunk);
		if (size % (unsigned long)block_bytes)
			return FALSE;
		result = sound_cache_halo2_chunk_acquire_page(owner, chunk,
			_sound_cache_halo2_load_flag | _sound_cache_halo2_lock_flag | _sound_cache_halo2_wait_flag);
		if (!(result & _sound_cache_halo2_read_finished_flag))
		{
			if (result & _sound_cache_halo2_locked_flag)
				sound_cache_halo2_chunk_unlock(chunk);
			return FALSE;
		}
		data = sound_cache_halo2_chunk_get_data(chunk);
		for (at = 0; data && at < size; at += (unsigned long)block_bytes)
		{
			short frames[SOUND_HALO2_DECODE_FRAMES * 2];
			long channel, k;

			for (channel = 0; channel < channels; channel++)
				content_xbox_adpcm_decode(data + at, (int)channels, (int)channel, frames + channel, channels);
			for (k = 0; k < SOUND_HALO2_DECODE_FRAMES * channels; k++)
			{
				long value = frames[k] < 0 ? -(long)frames[k] : frames[k];

				samples->sum_of_squares += (double)frames[k] * (double)frames[k];
				if (value > samples->peak)
					samples->peak = value;
			}
			samples->frames += SOUND_HALO2_DECODE_FRAMES;
			if (give)
				give(context, frames, SOUND_HALO2_DECODE_FRAMES, channels);
		}
		sound_cache_halo2_chunk_dereference(chunk);
		sound_cache_halo2_chunk_unlock(chunk);
		if (!data)
			return FALSE;
	}
	return TRUE;
}

#endif
