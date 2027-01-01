/*
SOUND_WMA_HALO2.C

Halo 2's WMA sounds on the Xbox's maps (the announcer's lines, the menu's
music): each permutation's chunk a whole ASF file, decoded straight to
16-bit PCM at its own rate and channels through our decoders
(port/linux/game/halo2/h2_sound_codec.c, as MCC's sounds are), for the
mixer's PCM streams. K plays them through its c_wma_codec into the same
voices (sound_playback.cpp's WMA voice); here nothing is converted to
another codec. The tag gives a WMA permutation's length as its byte count
in frames (K g_sound_samples_per_byte_table and
g_sound_inverse_channel_count_table, sound_permutation_timing.cpp, Kirk's
Halo 2 decomp, kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors); the check below holds
every permutation's decoded frames against it and the ASF header's.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "cache/cache_files_halo2.h"
#include "sound/sound_cache_halo2.h"
#include "sound/sound_tags_halo2.h"
#include "sound/sound_mcc_halo2.h"
#include "sound/sound_halo2.h"
#include "sound/sound_wma_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "h2_sound_codec.h" /* port: port/linux/game/halo2, our decoders */

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* the most of a chunk's start read for its ASF header (the codec's
	ASF_MAXIMUM_HEADER_BYTES) */
	SOUND_WMA_HALO2_HEADER_BYTES = 12 * 1024,
	/* (K e_sound_channel_type and e_sound_format) */
	SOUND_WMA_HALO2_FORMAT = 4,
};

/* K g_sound_samples_per_byte_table's packed format's (64 samples in 36
bytes) */
#define SOUND_WMA_HALO2_SAMPLES_PER_BYTE_PACKED 1.7777778f

/* ---------- structures */

struct sound_wma_halo2_memory
{
	unsigned char const *bytes;
	unsigned long size;
};

struct sound_wma_halo2_fill
{
	struct sound_mcc_halo2_pcm *pcm;
	unsigned long capacity;
};

/* ---------- globals */

static void *sound_wma_halo2_work_allocation, *sound_wma_halo2_work;
static size_t sound_wma_halo2_work_bytes;

/* ---------- private code */

static int sound_wma_halo2_read(
	void *context,
	uint32_t offset,
	uint32_t size,
	void *buffer)
{
	struct sound_wma_halo2_memory const *memory = (struct sound_wma_halo2_memory const *)context;

	if (offset > memory->size || size > memory->size - offset)
		return 0;
	memcpy(buffer, memory->bytes + offset, size);
	return 1;
}

static void sound_wma_halo2_give(
	void *context,
	int left,
	int right)
{
	struct sound_wma_halo2_fill *fill = (struct sound_wma_halo2_fill *)context;
	struct sound_mcc_halo2_pcm *pcm = fill->pcm;

	if (pcm->frames >= fill->capacity)
		return;
	pcm->samples[pcm->frames * pcm->channels] = (short)left;
	if (pcm->channels == 2)
		pcm->samples[pcm->frames * 2 + 1] = (short)right;
	pcm->frames++;
}

static struct sound_permutation_halo2 *sound_wma_halo2_permutation(
	struct sound_definition_halo2 const *definition,
	long range_index,
	long permutation_index)
{
	struct sound_pitch_range_halo2 *range;

	if (!definition || definition->type != _sound_channel_type_halo2_wma)
		return NULL;
	range = sound_halo2_pitch_range(definition, range_index);
	return range ? sound_halo2_permutation(range, permutation_index) : NULL;
}

/* the ASF header of the permutation's first chunk: its channels, rate and
frames; FALSE if it can't be read or isn't one the codec reads */
static boolean sound_wma_halo2_header(
	struct sound_permutation_halo2 const *permutation,
	long *channels,
	long *rate,
	unsigned long *frames)
{
	struct sound_chunk_halo2 *chunk = permutation ? sound_halo2_chunk(permutation, 0) : NULL;
	unsigned char *header;
	unsigned long bytes;
	int asf_channels = 0;
	long asf_rate = 0;
	uint32_t asf_frames;

	if (!chunk || !(bytes = SOUND_CHUNK_HALO2_SIZE(chunk)))
		return FALSE;
	if (bytes > SOUND_WMA_HALO2_HEADER_BYTES)
		bytes = SOUND_WMA_HALO2_HEADER_BYTES;
	header = (unsigned char *)malloc(bytes);
	if (!header)
		return FALSE;
	if (!sound_cache_halo2_read_location(chunk->file_offset, header, bytes))
	{
		free(header);
		return FALSE;
	}
	asf_frames = h2_sound_codec_asf_frames(header, (uint32_t)bytes, &asf_channels, &asf_rate);
	free(header);
	if (!asf_frames || (asf_channels != 1 && asf_channels != 2) || asf_rate <= 0)
		return FALSE;
	*channels = asf_channels;
	*rate = asf_rate;
	*frames = asf_frames;
	return TRUE;
}

/* ---------- public code */

boolean sound_wma_halo2_format(
	long definition_index,
	long range_index,
	long permutation_index,
	long *channels,
	long *rate)
{
	unsigned long frames;

	return sound_wma_halo2_header(sound_wma_halo2_permutation(sound_halo2_definition(definition_index), range_index,
		permutation_index), channels, rate, &frames);
}

/* the tag's length of a WMA permutation (K
sound_definition_permutation_duration's): its byte count taken as samples */
unsigned long sound_wma_halo2_tag_frames(
	struct sound_definition_halo2 const *definition,
	struct sound_permutation_halo2 const *permutation)
{
	if (!definition || !permutation || definition->type != _sound_channel_type_halo2_wma || permutation->byte_count < 0)
		return 0;
	/* (K g_sound_samples_per_byte_table by format; the WMA type's inverse
	channel count is 1) */
	return (unsigned long)((real)permutation->byte_count * (definition->format == SOUND_WMA_HALO2_FORMAT ? 1.0f :
		SOUND_WMA_HALO2_SAMPLES_PER_BYTE_PACKED));
}

boolean sound_wma_halo2_permutation_decode(
	long definition_index,
	long range_index,
	long permutation_index,
	struct sound_mcc_halo2_pcm *pcm)
{
	struct sound_definition_halo2 *definition = sound_halo2_definition(definition_index);
	struct sound_permutation_halo2 *permutation = sound_wma_halo2_permutation(definition, range_index, permutation_index);
	struct h2_sound_codec_chunk chunks[H2_SOUND_CODEC_MAXIMUM_CHUNKS];
	struct h2_sound_codec_stream stream;
	struct sound_wma_halo2_memory memory;
	struct sound_wma_halo2_fill fill;
	unsigned char *bytes = NULL;
	unsigned long total = 0, header_frames = 0;
	long channels = 0, rate = 0, i;
	uint32_t count = 0;
	enum h2_sound_codec_status status;

	memset(pcm, 0, sizeof(*pcm));
	if (!permutation || permutation->chunk_count <= 0 || permutation->chunk_count > H2_SOUND_CODEC_MAXIMUM_CHUNKS ||
		!sound_wma_halo2_header(permutation, &channels, &rate, &header_frames))
		return FALSE;
	if (!sound_wma_halo2_work)
	{
		/* (the codec's working memory, aligned to 16 bytes) */
		sound_wma_halo2_work_bytes = h2_sound_codec_work_bytes();
		if (!(sound_wma_halo2_work_allocation = malloc(sound_wma_halo2_work_bytes + 16)))
			return FALSE;
		sound_wma_halo2_work = (void *)(((__UINTPTR_TYPE__)sound_wma_halo2_work_allocation + 15) & ~(__UINTPTR_TYPE__)15);
	}
	for (i = 0; i < permutation->chunk_count; i++)
	{
		struct sound_chunk_halo2 *chunk = sound_halo2_chunk(permutation, i);

		if (!chunk)
			return FALSE;
		total += SOUND_CHUNK_HALO2_SIZE(chunk);
	}
	if (!total || !(bytes = (unsigned char *)malloc(total)))
		return FALSE;
	for (i = 0, total = 0; i < permutation->chunk_count; i++)
	{
		struct sound_chunk_halo2 *chunk = sound_halo2_chunk(permutation, i);
		unsigned long size = SOUND_CHUNK_HALO2_SIZE(chunk);

		if (!sound_cache_halo2_read_location(chunk->file_offset, bytes + total, size))
		{
			free(bytes);
			return FALSE;
		}
		chunks[i].offset = (uint32_t)total;
		chunks[i].bytes = (uint32_t)size;
		total += size;
	}
	memset(&stream, 0, sizeof(stream));
	stream.kind = H2_SOUND_CODEC_KIND_WMA;
	stream.channels = (int)channels;
	stream.rate = rate;
	stream.frames = (uint32_t)header_frames;
	stream.chunk_count = (uint32_t)permutation->chunk_count;
	stream.chunks = chunks;
	pcm->channels = channels;
	pcm->rate = rate;
	pcm->expected_frames = sound_wma_halo2_tag_frames(definition, permutation);
	pcm->samples = (short *)malloc((size_t)header_frames * (size_t)channels * sizeof(short));
	if (!pcm->samples)
	{
		free(bytes);
		return FALSE;
	}
	memory.bytes = bytes;
	memory.size = total;
	fill.pcm = pcm;
	fill.capacity = header_frames;
	status = h2_sound_codec_decode_frames(&stream, sound_wma_halo2_read, &memory, sound_wma_halo2_work, sound_wma_halo2_work_bytes,
		sound_wma_halo2_give, &fill, &count);
	free(bytes);
	if (status != _h2_sound_codec_ok || !pcm->frames)
	{
		free(pcm->samples);
		memset(pcm, 0, sizeof(*pcm));
		return FALSE;
	}
	return TRUE;
}

void sound_wma_halo2_check(
	struct sound_wma_halo2_check *check)
{
	long absolute_index = 0, tag_index;

	memset(check, 0, sizeof(*check));
	while ((tag_index = cache_files_halo2_tag_iterator_next(&absolute_index, SOUND_HALO2_GROUP_TAG)) != NONE)
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(tag_index);
		long range_index;
		real longest = 0.0f;
		long largest_bytes = 0;

		if (!definition || definition->type != _sound_channel_type_halo2_wma)
			continue;
		check->sounds++;
		if (definition->format != SOUND_WMA_HALO2_FORMAT)
			check->other_format++;
		for (range_index = 0; range_index < definition->pitch_range_count; range_index++)
		{
			struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(definition, range_index);
			long permutation_index;

			for (permutation_index = 0; range && permutation_index < range->permutation_count; permutation_index++)
			{
				struct sound_permutation_halo2 *permutation = sound_halo2_permutation(range, permutation_index);
				struct sound_mcc_halo2_pcm pcm;
				long channels = 0, rate = 0;
				unsigned long header_frames = 0;

				check->permutations++;
				if (permutation && permutation->byte_count > largest_bytes)
					largest_bytes = permutation->byte_count;
				if (!sound_wma_halo2_header(permutation, &channels, &rate, &header_frames))
				{
					check->unread++;
					continue;
				}
				if (rate != sound_halo2_sample_rate(definition->sample_rate_index))
					check->other_rate++;
				if (!sound_wma_halo2_permutation_decode(tag_index, range_index, permutation_index, &pcm))
				{
					check->failed++;
					continue;
				}
				check->decoded++;
				check->frames += pcm.frames;
				if ((real)pcm.frames * 1000.0f / (real)pcm.rate > longest)
					longest = (real)pcm.frames * 1000.0f / (real)pcm.rate;
				if (pcm.frames == header_frames)
					check->header_exact++;
				{
					unsigned long i;

					for (i = 0; i < pcm.frames * (unsigned long)pcm.channels; i++)
						check->sum_of_squares += (double)pcm.samples[i] * (double)pcm.samples[i];
					check->samples += pcm.frames * (unsigned long)pcm.channels;
				}
				free(pcm.samples);
			}
		}
		/* the tag's duration: K's of its largest permutation's bytes (the ASF
		file's, taken as samples), not its play length */
		if (longest > 0.0f)
		{
			real by_bytes = (real)largest_bytes * (definition->format == SOUND_WMA_HALO2_FORMAT ? 1.0f : SOUND_WMA_HALO2_SAMPLES_PER_BYTE_PACKED) *
				1000.0f / (real)sound_halo2_sample_rate(definition->sample_rate_index);

			if (fabs(by_bytes - (real)definition->duration) <= 1.0f)
				check->duration_from_bytes++;
			check->duration_milliseconds += definition->duration;
			check->decoded_milliseconds += longest;
		}
	}
}

#endif
