/*
SOUND_HALO2.C

Halo 2's sound system (sound_halo2.h). Each function cites its original
in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors).

The device is ours: the DirectSound of port/linux/src/dsound_sdl.c, the
mixer Halo 1 plays through (one audio system). A stream takes Xbox ADPCM
packets as the Xbox's did, so the ADPCM codec gives it the cache's chunks
as they are (K c_adpcm_codec).

What the Xbox's system does that isn't here yet, in its place in the
order, is said where it goes ("(comes with ...)").

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include "cache/cache_files_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "main/main_halo2.h"
#include "sound/sound_cache_halo2.h"
#include "sound/sound_tags_halo2.h"
#include "sound/sound_halo2.h"
#include "sound/sound_mcc_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <xtl.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K k_maximum_stream_chunks: a stream holds two chunks, the one playing
	and the next */
	SOUND_HALO2_STREAM_CHUNKS = 2,
	/* K k_smallest_adpcm_packet_size: one stereo or two mono blocks */
	SOUND_HALO2_SMALLEST_PACKET = 2 * SOUND_HALO2_PACKED_BLOCK_BYTES,
	/* (ours, until the voices come: K has 36 mono and 36 stereo voices
	and 82 channels; a looping sound has at most this many tracks) */
	SOUND_HALO2_MAXIMUM_VOICES = 8,
	/* (ours) an MCC sound's PCM: a packet's frames, and the packets the
	device holds at once (0.4 s at 48 kHz) */
	SOUND_HALO2_PCM_PACKET_FRAMES = 4800,
	SOUND_HALO2_PCM_PACKETS_HELD = 4,
	/* K k_sound_milliseconds_per_second */
	SOUND_HALO2_MILLISECONDS_PER_SECOND = 1000,
};

/* K e_sound_stream_state */
enum
{
	_sound_halo2_stream_stopped,
	_sound_halo2_stream_no_chunks, /* the queue is empty, but the stream wasn't stopped */
	_sound_halo2_stream_one_chunk,
	_sound_halo2_stream_two_chunks,
};

/* (ours) where a voice's samples come from: the Xbox's, its ADPCM chunks
from the sound cache straight to the device; MCC's, a permutation decoded
to PCM (sound_mcc_halo2.c) and given to the device in packets. One mixer,
the stream's format says which */
enum
{
	_sound_halo2_source_xbox_adpcm,
	_sound_halo2_source_mcc_pcm,
};

/* K e_sound_speaker_mode */
enum
{
	_sound_halo2_speakers_from_sends,
	_sound_halo2_speakers_front,
	_sound_halo2_speakers_rear,
	_sound_halo2_speakers_center,
};

/* K's random seed (real_math_types.h) */
#define SOUND_HALO2_RANDOM_MULTIPLIER 0x19660DUL
#define SOUND_HALO2_RANDOM_INCREMENT 0x3C6EF35FUL
#define SOUND_HALO2_MAXIMUM_RANDOM_WORD 65535.0f
#define SOUND_HALO2_MAXIMUM_SKIP_CHANCE 65535.0f
#define SOUND_HALO2_MIRROR_SKIP_THRESHOLD 0.5f

/* ---------- structures */

/* K s_sound_stream, the fields the ADPCM codec uses */
struct sound_halo2_stream
{
	IDirectSoundStream *stream;
	short state;
	short chunk_count;
	short started_count;
	struct sound_chunk_halo2 *chunks[SOUND_HALO2_STREAM_CHUNKS];
	long offset; /* a requested byte skip, at least 72 bytes left */
	/* (ours: the device gives a chunk back on its mixing thread; the game's
	thread takes the count there in its frame, as K's callback only marks
	the stream) */
	volatile long completed;
	long completed_taken;
};

/* One voice (K s_sound_voice): a track's loop playing, a permutation's
chunks given to its stream in turn, a new permutation when one ends */
struct sound_halo2_voice
{
	long definition_index; /* NONE: free */
	struct sound_definition_halo2 *definition;
	struct sound_pitch_range_halo2 *pitch_range;
	struct sound_permutation_halo2 *permutation;
	short next_chunk_index;
	short previous_permutation;
	unsigned long used_permutations;
	long source;
	/* (an MCC sound's: its first range's permutations, the one decoded and
	the frames of it given to the device, the packets given) */
	struct sound_mcc_halo2_range mcc_range;
	struct sound_mcc_halo2_pcm pcm;
	unsigned long pcm_position;
	long pcm_packets;
	struct sound_halo2_stream stream;
};

/* K s_sound_system_view, the fields here */
static struct
{
	long reference_count;
	boolean hardware_available;
	boolean initialized;
	boolean enabled;
	LPDIRECTSOUND direct_sound;
	unsigned long last_update_ticks;
	long clock_milliseconds;
	real elapsed_time;
	real master_fade;
	unsigned long seed;
	/* the level's background sound playing (NONE: none yet) */
	long background_index;
	boolean background_tried;
	struct sound_halo2_voice voices[SOUND_HALO2_MAXIMUM_VOICES];
	long packets_submitted;
	long chunks_finished;
} sound_halo2_system;

static boolean sound_halo2_hardware_wanted = FALSE;

/* ---------- private code */

/* K random_next, random_index (real_math_types.h) */
static unsigned long sound_halo2_random_next(
	unsigned long *seed)
{
	*seed = (*seed * SOUND_HALO2_RANDOM_MULTIPLIER + SOUND_HALO2_RANDOM_INCREMENT) & 0xFFFFFFFFUL;
	return *seed >> 16;
}

static short sound_halo2_random_index(
	unsigned long *seed,
	short range)
{
	return (short)((sound_halo2_random_next(seed) * (unsigned long)range) >> 16);
}

/* K sound_choose_unused_permutation @retail 0x219110: a random permutation
the mask doesn't mark yet; each pick marks it, even one its skip chance
rejects; a full mask starts again, keeping the previous choice if there's
another. (The console masks the shift to five bits: at 32 every draw
resets; the host's shift is kept below 32 the same way) */
static short sound_halo2_choose_unused_permutation(
	struct sound_pitch_range_halo2 const *pitch_range,
	long count,
	unsigned long *used_mask,
	short previous,
	unsigned long *seed,
	boolean mirror_skip_chance)
{
	long rejection_limit = count * 2;
	long rejections = 0;
	unsigned long all = ((1UL << (count & 31)) - 1) & 0xFFFFFFFFUL;
	short index;

	for (;;)
	{
		struct sound_permutation_halo2 *permutation;
		real skip_chance;

		index = sound_halo2_random_index(seed, (short)count);
		if (!(~*used_mask & all))
		{
			*used_mask = 0;
			if (count > 1 && previous != NONE)
				*used_mask = 1UL << previous;
			previous = NONE;
		}
		if (*used_mask & (1UL << index))
			continue;
		*used_mask |= 1UL << index;
		/* (an MCC sound's skip chances aren't read yet: none) */
		permutation = pitch_range ? sound_halo2_permutation(pitch_range, index) : NULL;
		skip_chance = permutation ? permutation->skip_chance * (1.0f / SOUND_HALO2_MAXIMUM_SKIP_CHANCE) : 0.0f;
		if (mirror_skip_chance && skip_chance >= SOUND_HALO2_MIRROR_SKIP_THRESHOLD)
			skip_chance = 1.0f - skip_chance;
		if ((real)sound_halo2_random_next(seed) * (1.0f / SOUND_HALO2_MAXIMUM_RANDOM_WORD) >= skip_chance)
			break;
		if (++rejections == rejection_limit)
			break;
	}
	return index;
}

/* K sound_stream_release_chunk @retail (sound_stream_codecs.cpp): the
stream's first chunk taken off, its lock given back */
static void sound_halo2_stream_release_chunk(
	struct sound_halo2_stream *stream)
{
	struct sound_chunk_halo2 *chunk = stream->chunks[0];

	stream->started_count--;
	stream->chunk_count--;
	sound_cache_halo2_chunk_unlock(chunk);
	memmove(&stream->chunks[0], &stream->chunks[1], stream->chunk_count * sizeof(stream->chunks[0]));
	memset(&stream->chunks[stream->chunk_count], 0, (SOUND_HALO2_STREAM_CHUNKS - stream->chunk_count) * sizeof(stream->chunks[0]));
	if (stream->chunk_count == 0)
		stream->state = _sound_halo2_stream_no_chunks;
	else if (stream->chunk_count == 1)
		stream->state = _sound_halo2_stream_one_chunk;
}

/* K c_adpcm_codec::chunk_finished @retail 0x2aeac0: the completed chunk
taken from the stream, its reference given back */
static void sound_halo2_adpcm_chunk_finished(
	struct sound_halo2_stream *stream)
{
	struct sound_chunk_halo2 *chunk = stream->chunks[0];

	sound_halo2_stream_release_chunk(stream);
	sound_cache_halo2_chunk_dereference(chunk);
	sound_halo2_system.chunks_finished++;
}

/* K c_adpcm_codec::get_packet @retail 0x2ae9d0: a packet of the next
chunk's bytes, straight from the cache; an offset backed up to leave 72
bytes. (The chunk rides in the packet's context: our device gives that
back to the callback; K carries it in hCompletionEvent) */
static boolean sound_halo2_adpcm_get_packet(
	struct sound_halo2_stream *stream,
	XMEDIAPACKET *packet)
{
	struct sound_chunk_halo2 *chunk = stream->chunks[stream->started_count];
	unsigned char *chunk_bytes = sound_cache_halo2_chunk_get_data(chunk);
	long size = (long)SOUND_CHUNK_HALO2_SIZE(chunk);
	long offset = size - SOUND_HALO2_SMALLEST_PACKET;

	if (!chunk_bytes)
		return FALSE;
	if (offset < 0)
		offset = 0;
	if (stream->offset < offset)
		offset = stream->offset;
	memset(packet, 0, sizeof(*packet));
	packet->pvBuffer = chunk_bytes + offset;
	packet->dwMaxSize = (DWORD)(size - offset);
	packet->pContext = chunk;
	return TRUE;
}

/* K c_adpcm_codec::packet_submitted @retail 0x2aea50 */
static void sound_halo2_adpcm_packet_submitted(
	struct sound_halo2_stream *stream)
{
	stream->started_count++;
	stream->offset = 0;
	sound_halo2_system.packets_submitted++;
}

/* K c_adpcm_codec::packet_failed @retail 0x2aea80 */
static void sound_halo2_adpcm_packet_failed(
	struct sound_halo2_stream *stream)
{
	sound_cache_halo2_chunk_dereference(stream->chunks[stream->started_count]);
}

/* K sound_stream_update @retail (sound_stream_codecs.cpp): while the device
is ready and the codec has a chunk it hasn't given, a packet; a
discontinuity after any */
static void sound_halo2_stream_update(
	struct sound_halo2_stream *stream)
{
	boolean submitted = FALSE;
	boolean success;

	do
	{
		DWORD status;
		XMEDIAPACKET packet;

		success = FALSE;
		if ((stream->state == _sound_halo2_stream_one_chunk || stream->state == _sound_halo2_stream_two_chunks) &&
			IDirectSoundStream_GetStatus(stream->stream, &status) >= 0 &&
			(status & XMO_STATUSF_ACCEPT_INPUT_DATA) &&
			stream->chunk_count > stream->started_count && /* K c_adpcm_codec::can_submit @retail 0x2aeb00 */
			sound_halo2_adpcm_get_packet(stream, &packet))
		{
			success = IDirectSoundStream_Process(stream->stream, &packet, NULL) >= 0;
			if (success)
			{
				sound_halo2_adpcm_packet_submitted(stream);
				submitted = TRUE;
			}
			else
				sound_halo2_adpcm_packet_failed(stream);
		}
	}
	while (success);
	if (submitted)
		IDirectSoundStream_Discontinuity(stream->stream);
}

/* the device's completion (K's stream callback): counted for the game's
thread */
static void CALLBACK sound_halo2_stream_callback(
	void *stream_context,
	void *packet_context,
	unsigned long status)
{
	struct sound_halo2_stream *stream = (struct sound_halo2_stream *)stream_context;

	(void)packet_context;
	(void)status;
	__atomic_fetch_add(&stream->completed, 1, __ATOMIC_RELEASE);
}

/* the chunks the device gave back, taken off their stream */
static void sound_halo2_stream_take_completions(
	struct sound_halo2_stream *stream)
{
	long completed = __atomic_load_n(&stream->completed, __ATOMIC_ACQUIRE);

	while (stream->completed_taken < completed && stream->started_count > 0)
	{
		sound_halo2_adpcm_chunk_finished(stream);
		stream->completed_taken++;
	}
	stream->completed_taken = completed;
}

/* K sound_driver_channel_create (sound_stream_codecs.cpp, the ADPCM half):
a stream of the sound's channels and rate, in Xbox ADPCM */
static boolean sound_halo2_stream_create(
	struct sound_halo2_stream *stream,
	long source,
	long channels,
	long rate)
{
	XBOXADPCMWAVEFORMAT wave_format;
	DSSTREAMDESC description;

	memset(stream, 0, sizeof(*stream));
	memset(&wave_format, 0, sizeof(wave_format));
	if (source == _sound_halo2_source_mcc_pcm)
	{
		wave_format.wfx.wFormatTag = WAVE_FORMAT_PCM;
		wave_format.wfx.wBitsPerSample = 16;
		wave_format.wfx.nChannels = (WORD)channels;
		wave_format.wfx.nBlockAlign = (WORD)(2 * channels);
		wave_format.wfx.nSamplesPerSec = (DWORD)rate;
		wave_format.wfx.nAvgBytesPerSec = (DWORD)(rate * 2 * channels);
	}
	else
	{
		wave_format.wfx.wFormatTag = WAVE_FORMAT_XBOX_ADPCM;
		wave_format.wfx.wBitsPerSample = 4;
		wave_format.wfx.nChannels = (WORD)channels;
		wave_format.wfx.nBlockAlign = (WORD)(SOUND_HALO2_PACKED_BLOCK_BYTES * channels);
		wave_format.wfx.nSamplesPerSec = (DWORD)rate;
		wave_format.wfx.nAvgBytesPerSec = (DWORD)(rate / SOUND_HALO2_PACKED_BLOCK_SAMPLES * SOUND_HALO2_PACKED_BLOCK_BYTES * channels);
		wave_format.wfx.cbSize = 2;
		wave_format.wSamplesPerBlock = SOUND_HALO2_PACKED_BLOCK_SAMPLES;
	}
	memset(&description, 0, sizeof(description));
	description.dwMaxAttachedPackets = source == _sound_halo2_source_mcc_pcm ? SOUND_HALO2_PCM_PACKETS_HELD : SOUND_HALO2_STREAM_CHUNKS;
	description.lpwfxFormat = &wave_format.wfx;
	description.lpfnCallback = sound_halo2_stream_callback;
	description.lpvContext = stream;
	if ((IDirectSound_CreateSoundStream(sound_halo2_system.direct_sound, &description, &stream->stream, NULL)) < 0)
	{
		stream->stream = NULL;
		return FALSE;
	}
	stream->state = _sound_halo2_stream_no_chunks;
	return TRUE;
}

static void sound_halo2_stream_dispose(
	struct sound_halo2_stream *stream)
{
	if (!stream->stream)
		return;
	/* (the flush gives every packet back through the callback at once) */
	IDirectSoundStream_Flush(stream->stream);
	sound_halo2_stream_take_completions(stream);
	while (stream->chunk_count > 0)
	{
		if (stream->started_count > 0)
			sound_halo2_adpcm_chunk_finished(stream);
		else
		{
			stream->started_count++;
			sound_halo2_stream_release_chunk(stream);
		}
	}
	IDirectSoundStream_Release(stream->stream);
	memset(stream, 0, sizeof(*stream));
}

/* K sound_voice_update_chunks @retail 0x12a450, the queue: while the stream
has room, the permutation's next chunk loaded and locked for it; at the
permutation's end the loop's next one (K looping_sounds.cpp, a loop's
permutation chosen again) */
static void sound_halo2_voice_queue_chunks(
	struct sound_halo2_voice *voice)
{
	struct sound_halo2_stream *stream = &voice->stream;

	while (stream->chunk_count < SOUND_HALO2_STREAM_CHUNKS)
	{
		struct sound_chunk_halo2 *chunk;
		unsigned long result;

		if (!voice->permutation || voice->next_chunk_index >= voice->permutation->chunk_count)
		{
			short index = sound_halo2_choose_unused_permutation(voice->pitch_range, voice->pitch_range->permutation_count,
				&voice->used_permutations,
				voice->previous_permutation, &sound_halo2_system.seed, FALSE);

			voice->permutation = sound_halo2_permutation(voice->pitch_range, index);
			voice->previous_permutation = index;
			voice->next_chunk_index = 0;
			if (!voice->permutation || voice->permutation->chunk_count <= 0)
				return;
		}
		chunk = sound_halo2_chunk(voice->permutation, voice->next_chunk_index);
		if (!chunk)
			return;
		result = sound_cache_halo2_chunk_acquire_page(voice->definition_index, chunk,
			_sound_cache_halo2_load_flag | _sound_cache_halo2_lock_flag);
		if (!(result & _sound_cache_halo2_locked_flag))
			return;
		if (!(result & _sound_cache_halo2_read_finished_flag))
		{
			/* (the cache had no room this frame: tried again in the next) */
			sound_cache_halo2_chunk_unlock(chunk);
			return;
		}
		stream->chunks[stream->chunk_count++] = chunk;
		stream->state = stream->chunk_count == 1 ? _sound_halo2_stream_one_chunk : _sound_halo2_stream_two_chunks;
		voice->next_chunk_index++;
	}
}

/* (ours) an MCC voice fed: the packets the device gave back counted, then
packets of the decoded permutation while it holds fewer than four; at its
end the loop's next permutation decoded (the device copies a PCM packet as
it takes it, so the buffer can go) */
static void sound_halo2_voice_feed_pcm(
	struct sound_halo2_voice *voice)
{
	struct sound_halo2_stream *stream = &voice->stream;
	long completed = __atomic_load_n(&stream->completed, __ATOMIC_ACQUIRE);

	sound_halo2_system.chunks_finished += completed - stream->completed_taken;
	stream->completed_taken = completed;
	while (voice->pcm_packets - completed < SOUND_HALO2_PCM_PACKETS_HELD)
	{
		XMEDIAPACKET packet;
		DWORD status;
		unsigned long frames;

		if (!voice->pcm.samples || voice->pcm_position >= voice->pcm.frames)
		{
			short index = sound_halo2_choose_unused_permutation(NULL, voice->mcc_range.permutation_count,
				&voice->used_permutations, voice->previous_permutation, &sound_halo2_system.seed, FALSE);

			if (voice->pcm.samples)
				free(voice->pcm.samples);
			voice->pcm_position = 0;
			voice->previous_permutation = index;
			if (!sound_mcc_halo2_permutation_decode(voice->definition_index, voice->mcc_range.first_permutation + index, &voice->pcm))
				return;
		}
		if (IDirectSoundStream_GetStatus(stream->stream, &status) < 0 || !(status & XMO_STATUSF_ACCEPT_INPUT_DATA))
			return;
		frames = voice->pcm.frames - voice->pcm_position;
		if (frames > SOUND_HALO2_PCM_PACKET_FRAMES)
			frames = SOUND_HALO2_PCM_PACKET_FRAMES;
		memset(&packet, 0, sizeof(packet));
		packet.pvBuffer = voice->pcm.samples + voice->pcm_position * voice->pcm.channels;
		packet.dwMaxSize = (DWORD)(frames * voice->pcm.channels * sizeof(short));
		if (IDirectSoundStream_Process(stream->stream, &packet, NULL) < 0)
			return;
		voice->pcm_position += frames;
		voice->pcm_packets++;
		sound_halo2_system.packets_submitted++;
	}
}

static void sound_halo2_voice_free(
	struct sound_halo2_voice *voice)
{
	sound_halo2_stream_dispose(&voice->stream);
	if (voice->pcm.samples)
		free(voice->pcm.samples);
	memset(voice, 0, sizeof(*voice));
	voice->definition_index = NONE;
}

/* a track's loop given a voice (K looping_sound_start's track, the loop
alone: (the start, end and alternate sounds, fades and the detail sounds
come with the looping sounds)) */
static boolean sound_halo2_track_start(
	struct looping_track_halo2 const *track)
{
	struct sound_definition_halo2 *definition = sound_halo2_definition(track->loop_sound.index);
	struct sound_halo2_voice *voice = NULL;
	real gain;
	long i;

	struct sound_mcc_halo2_sound mcc_sound;
	boolean mcc = sound_mcc_halo2_active();

	if (mcc)
	{
		/* (MCC's: its own records, decoded to PCM) */
		if (!sound_mcc_halo2_sound(track->loop_sound.index, &mcc_sound) || !mcc_sound.kind)
			return FALSE;
	}
	/* (an Xbox map's WMA loop comes with the WMA codec) */
	else if (!definition || !sound_halo2_definition_is_packed(definition))
		return FALSE;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_VOICES && !voice; i++)
	{
		if (sound_halo2_system.voices[i].definition_index == NONE)
			voice = &sound_halo2_system.voices[i];
	}
	if (!voice)
		return FALSE;
	if (mcc)
	{
		memset(voice, 0, sizeof(*voice));
		voice->source = _sound_halo2_source_mcc_pcm;
		voice->previous_permutation = NONE;
		if (!sound_mcc_halo2_range(track->loop_sound.index, 0, &voice->mcc_range) ||
			!sound_halo2_stream_create(&voice->stream, voice->source, mcc_sound.channels, mcc_sound.rate))
		{
			memset(voice, 0, sizeof(*voice));
			voice->definition_index = NONE;
			return FALSE;
		}
		voice->definition_index = track->loop_sound.index;
	}
	else if (!sound_halo2_stream_create(&voice->stream, _sound_halo2_source_xbox_adpcm, sound_halo2_channel_count(definition),
		sound_halo2_sample_rate(definition->sample_rate_index)))
		return FALSE;
	else
	{
	voice->source = _sound_halo2_source_xbox_adpcm;
	voice->definition_index = track->loop_sound.index;
	voice->definition = definition;
	voice->pitch_range = sound_halo2_pitch_range(definition, 0);
	voice->permutation = NULL;
	voice->previous_permutation = NONE;
	voice->used_permutations = 0;
	if (!voice->pitch_range || voice->pitch_range->permutation_count <= 0)
	{
		sound_halo2_voice_free(voice);
		return FALSE;
	}
	}
	/* the track's gain, in decibels (K's level is in hundredths: the
	device's); (the class's and the mix's levels come with the classes) */
	memcpy(&gain, &track->base_gain, sizeof(gain));
	IDirectSoundStream_SetVolume(voice->stream.stream, (LONG)(gain * 100.0f));
	/* K c_sound_effects::add_source_mixbins: the track's speakers; the
	device folds the rear pair to the front on stereo */
	if (track->speaker_mode == _sound_halo2_speakers_rear)
		IDirectSoundStream_SetMixBins(voice->stream.stream, DSMIXBIN_BACK_LEFT | DSMIXBIN_BACK_RIGHT);
	else if (track->speaker_mode == _sound_halo2_speakers_center)
		IDirectSoundStream_SetMixBins(voice->stream.stream, DSMIXBIN_FRONT_CENTER);
	else
		IDirectSoundStream_SetMixBins(voice->stream.stream, DSMIXBIN_FRONT_LEFT | DSMIXBIN_FRONT_RIGHT);
	return TRUE;
}

/* the level's background sound, its tracks started. (Ours until the
listeners and the looping paths come: K sound_looping_paths.cpp plays
the listener's cluster's background sound, fading between clusters; here
the level's first one plays everywhere) */
static void sound_halo2_background_update(
	void)
{
	struct scenario_halo2 *scenario;
	struct cache_file_halo2_structure_reference const *reference;
	unsigned char *structure;
	struct tag_block_halo2 block;
	long i;

	if (sound_halo2_system.background_tried)
		return;
	sound_halo2_system.background_tried = TRUE;
	scenario = scenario_halo2_get();
	if (!scenario || cache_files_halo2_loaded_structure_index() == NONE)
		return;
	reference = TAG_BLOCK_HALO2_GET(&scenario->structure_references, cache_files_halo2_loaded_structure_index(),
		struct cache_file_halo2_structure_reference);
	structure = reference ? (unsigned char *)cache_files_halo2_tag_get(STRUCTURE_BSP_HALO2_GROUP_TAG, reference->bsp_tag_index) : NULL;
	if (!structure)
		return;
	memcpy(&block, structure + STRUCTURE_BSP_HALO2_BACKGROUND_SOUNDS_OFFSET, sizeof(block));
	for (i = 0; i < block.count; i++)
	{
		struct structure_background_sound_halo2 *background =
			TAG_BLOCK_HALO2_GET(&block, i, struct structure_background_sound_halo2);
		struct looping_sound_halo2 *loop = background ? sound_halo2_looping_sound(background->tag) : NULL;
		long track_index, started = 0;

		if (!loop)
			continue;
		for (track_index = 0; track_index < loop->tracks.count; track_index++)
		{
			struct looping_track_halo2 *track = TAG_BLOCK_HALO2_GET(&loop->tracks, track_index, struct looping_track_halo2);

			if (track && sound_halo2_track_start(track))
				started++;
		}
		sound_halo2_system.background_index = i;
		platform_log("halo2 sound: background %s, %ld of %ld tracks", cache_files_halo2_tag_name(background->tag), started,
			loop->tracks.count);
		return;
	}
}

/* K sound_system_update_time @retail 0x1269f0, the clock (the master fade
of a reverting campaign game comes with the checkpoints) */
static void sound_halo2_update_time(
	void)
{
	unsigned long now = system_milliseconds();
	long elapsed = (long)(now - sound_halo2_system.last_update_ticks);

	sound_halo2_system.last_update_ticks = now;
	sound_halo2_system.elapsed_time = (real)elapsed / SOUND_HALO2_MILLISECONDS_PER_SECOND;
	sound_halo2_system.clock_milliseconds += elapsed;
	sound_halo2_system.master_fade = 1.0f;
}

/* ---------- public code */

void sound_halo2_set_hardware_available(
	boolean available)
{
	sound_halo2_hardware_wanted = available;
}

void sound_halo2_system_initialize(
	void)
{
	long i;

	if (sound_halo2_system.reference_count == 0)
	{
		memset(&sound_halo2_system, 0, sizeof(sound_halo2_system));
		sound_halo2_system.hardware_available = sound_halo2_hardware_wanted;
		sound_halo2_system.background_index = NONE;
		for (i = 0; i < SOUND_HALO2_MAXIMUM_VOICES; i++)
			sound_halo2_system.voices[i].definition_index = NONE;
		/* the cache first, its 3 MB from the program's memory */
		if (sound_cache_halo2_initialize())
		{
			/* (the sound sources, voices, looping sounds, effects and the
			driver's channels come with their systems; our device is the
			mixer's: K sound_driver_initialize's DirectSoundCreate) */
			if (!sound_halo2_system.hardware_available ||
				DirectSoundCreate(NULL, &sound_halo2_system.direct_sound, NULL) >= 0)
				sound_halo2_system.initialized = TRUE;
		}
	}
	sound_halo2_system.reference_count++;
}

void sound_halo2_system_dispose(
	void)
{
	long i;

	if (sound_halo2_system.reference_count <= 0 || --sound_halo2_system.reference_count != 0)
		return;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_VOICES; i++)
	{
		if (sound_halo2_system.voices[i].definition_index != NONE)
			sound_halo2_voice_free(&sound_halo2_system.voices[i]);
	}
	sound_cache_halo2_dispose();
	if (sound_halo2_system.direct_sound)
		IDirectSound_Release(sound_halo2_system.direct_sound);
	memset(&sound_halo2_system, 0, sizeof(sound_halo2_system));
}

void sound_halo2_system_reset_for_map(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();

	if (!sound_halo2_system.initialized)
		return;
	sound_halo2_system.master_fade = 1.0f;
	sound_halo2_system.enabled = sound_halo2_globals() != NULL;
	sound_halo2_system.last_update_ticks = system_milliseconds();
	sound_halo2_system.clock_milliseconds = 0;
	sound_halo2_system.background_index = NONE;
	sound_halo2_system.background_tried = FALSE;
	/* (ours: the seed from the game's, until K's sound seed comes) */
	sound_halo2_system.seed = game ? (unsigned long)game->options.initial_random_state : 0;
	/* (ours: the cache reads from the map the game options name) */
	sound_cache_halo2_set_map(game ? game->options.map_path : NULL);
	/* (an MCC map's sounds_neutral.dat, beside it) */
	sound_mcc_halo2_set_map(game ? game->options.map_path : NULL);
	/* (the ambience, environments, listeners, the mix, the effects'
	defaults, the impulses and the WMA output come with their systems) */
}

void sound_halo2_system_fade_out_and_stop_all(
	void)
{
	long i;

	if (!sound_halo2_system.initialized)
		return;
	/* (K fades each sound out over 0.3 seconds first: with the playbacks) */
	for (i = 0; i < SOUND_HALO2_MAXIMUM_VOICES; i++)
	{
		if (sound_halo2_system.voices[i].definition_index != NONE)
			sound_halo2_voice_free(&sound_halo2_system.voices[i]);
	}
	sound_halo2_system.enabled = FALSE;
	sound_halo2_system.background_index = NONE;
	sound_cache_halo2_unload_map();
	sound_cache_halo2_set_map(NULL);
	sound_mcc_halo2_set_map(NULL);
}

void sound_halo2_update_locations(
	void)
{
	/* (the sounds', listeners' and voices' clusters come with the
	listeners; a new section starts its background sound again) */
	if (sound_halo2_system_available())
		sound_halo2_system.background_tried = FALSE;
}

boolean sound_halo2_system_available(
	void)
{
	return sound_halo2_system.initialized && sound_halo2_system.hardware_available && sound_halo2_system.enabled;
}

void sound_halo2_system_update(
	void)
{
	long i;

	if (sound_halo2_system_available())
	{
		/* K sound_driver_begin_frame @retail 0x21ec00 */
		DirectSoundDoWork();
		/* (the pause's restart comes with the game time's pause) */
		sound_halo2_update_time();
		/* (class fades, listeners and looping sound controllers come with
		their systems) */
		sound_halo2_background_update();
		for (i = 0; i < SOUND_HALO2_MAXIMUM_VOICES; i++)
		{
			struct sound_halo2_voice *voice = &sound_halo2_system.voices[i];

			if (voice->definition_index == NONE)
				continue;
			if (voice->source == _sound_halo2_source_mcc_pcm)
			{
				sound_halo2_voice_feed_pcm(voice);
				continue;
			}
			/* K sound_voices_update_chunks */
			sound_halo2_stream_take_completions(&voice->stream);
			sound_halo2_voice_queue_chunks(voice);
			/* (playbacks, voice assignment and obstruction come with the
			playbacks) K sound_voices_update_output: the streams fed */
			sound_halo2_stream_update(&voice->stream);
		}
	}
	/* K physical_memory_new_frame on the sound cache's allocator */
	sound_cache_halo2_new_frame();
}

long sound_halo2_voices_playing(
	void)
{
	long i, count = 0;

	for (i = 0; i < SOUND_HALO2_MAXIMUM_VOICES; i++)
	{
		if (sound_halo2_system.voices[i].definition_index != NONE)
			count++;
	}
	return count;
}

long sound_halo2_packets_submitted(
	void)
{
	return sound_halo2_system.packets_submitted;
}

long sound_halo2_chunks_finished(
	void)
{
	return sound_halo2_system.chunks_finished;
}

#endif
