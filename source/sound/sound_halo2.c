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
#include "sound/sound_halo2_private.h"
#include "objects/objects_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <xtl.h>
#include <string.h>
#include <math.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K k_smallest_adpcm_packet_size: one stereo or two mono blocks */
	SOUND_HALO2_SMALLEST_PACKET = 2 * SOUND_HALO2_PACKED_BLOCK_BYTES,
	/* K k_sound_milliseconds_per_second */
	SOUND_HALO2_MILLISECONDS_PER_SECOND = 1000,
};

/* K's random seed (real_math_types.h) */
#define SOUND_HALO2_RANDOM_MULTIPLIER 0x19660DUL
#define SOUND_HALO2_RANDOM_INCREMENT 0x3C6EF35FUL
#define SOUND_HALO2_MAXIMUM_RANDOM_WORD 65535.0f
#define SOUND_HALO2_MAXIMUM_SKIP_CHANCE 65535.0f
#define SOUND_HALO2_MIRROR_SKIP_THRESHOLD 0.5f
/* K sound_gain_curves.cpp */
#define SOUND_HALO2_DECADES_PER_DECIBEL 0.05f
#define SOUND_HALO2_NATURAL_LOG_OF_TEN 2.3025851f
#define SOUND_HALO2_DECIBELS_PER_DECADE 20.0f
/* K k_minimum_interpolation_range (clamped_inverse_lerp.h) */
#define SOUND_HALO2_MINIMUM_INTERPOLATION_RANGE 0.0001f
/* K k_minimum_sound_fade_seconds */
#define SOUND_HALO2_MINIMUM_FADE_SECONDS 0.001f

/* ---------- globals */

struct sound_halo2_system_state sound_halo2_system;

static boolean sound_halo2_hardware_wanted = FALSE;

/* ---------- private code */

/* K random_next, random_index, random_next_real (real_math_types.h) and
random_real_between */
unsigned long sound_halo2_random_next(
	unsigned long *seed)
{
	*seed = (*seed * SOUND_HALO2_RANDOM_MULTIPLIER + SOUND_HALO2_RANDOM_INCREMENT) & 0xFFFFFFFFUL;
	return *seed >> 16;
}

short sound_halo2_random_index(
	unsigned long *seed,
	short range)
{
	return (short)((sound_halo2_random_next(seed) * (unsigned long)range) >> 16);
}

real sound_halo2_random_real(
	unsigned long *seed)
{
	return (real)sound_halo2_random_next(seed) * (1.0f / SOUND_HALO2_MAXIMUM_RANDOM_WORD);
}

real sound_halo2_random_real_between(
	unsigned long *seed,
	real lower,
	real upper)
{
	return lower + (upper - lower) * sound_halo2_random_real(seed);
}

/* K decibels_pin (sound_playback.cpp): -64 to 0 */
real sound_halo2_decibels_pin(
	real decibels)
{
	if (decibels < SOUND_HALO2_SILENCE_DB)
		return SOUND_HALO2_SILENCE_DB;
	if (decibels > 0.0f)
		return 0.0f;
	return decibels;
}

/* K sound_decibels_to_gain @retail 0x2195f0: the level pinned first */
real sound_halo2_decibels_to_gain(
	real decibels)
{
	return (real)exp(sound_halo2_decibels_pin(decibels) * SOUND_HALO2_DECADES_PER_DECIBEL * SOUND_HALO2_NATURAL_LOG_OF_TEN);
}

/* K sound_gain_to_decibels @retail 0x2197f0 */
real sound_halo2_gain_to_decibels(
	real gain)
{
	real value = gain < 0.0f ? 0.0f : gain > 1.0f ? 1.0f : gain;

	if (gain > 0.0f)
	{
		value = (real)(SOUND_HALO2_DECIBELS_PER_DECADE * log10(value));
		if (!(value < SOUND_HALO2_SILENCE_DB))
			return value > 0.0f ? 0.0f : value;
	}
	return SOUND_HALO2_SILENCE_DB;
}

/* K real_inverse_lerp_clamped (clamped_inverse_lerp.cpp) */
real sound_halo2_inverse_lerp_clamped(
	real start,
	real end,
	real sample,
	boolean rising_step)
{
	real fraction;

	if (!(SOUND_HALO2_MINIMUM_INTERPOLATION_RANGE > fabs(start - end)))
		fraction = (sample - start) / (end - start);
	else
		fraction = (start > sample) == (rising_step != 0) ? 0.0f : 1.0f;
	if (fraction < 0.0f)
		fraction = 0.0f;
	else if (fraction > 1.0f)
		fraction = 1.0f;
	return fraction;
}

/* K sound_apply_limited_delta (sound_playback.h) */
void sound_halo2_apply_limited_delta(
	real *current,
	real delta,
	real maximum)
{
	if (delta > maximum)
		delta = maximum;
	else if (delta < -maximum)
		delta = -maximum;
	*current += delta;
}

/* K sound_choose_unused_permutation @retail 0x219110: a random permutation
the mask doesn't mark yet; each pick marks it, even one its skip chance
rejects; a full mask starts again, keeping the previous choice if there's
another. (The console masks the shift to five bits: at 32 every draw
resets; the host's shift is kept below 32 the same way. An MCC sound's skip
chances aren't read: none) */
short sound_halo2_choose_unused_permutation(
	struct sound_definition_halo2 const *definition,
	short pitch_range_index,
	long count,
	unsigned long *used_mask,
	short previous,
	unsigned long *seed,
	boolean *all_used,
	boolean mirror_skip_chance)
{
	struct sound_pitch_range_halo2 const *pitch_range = definition ? sound_halo2_pitch_range(definition, pitch_range_index) : NULL;
	long rejection_limit = count * 2;
	long rejections = 0;
	unsigned long all = ((1UL << (count & 31)) - 1) & 0xFFFFFFFFUL;
	short index;

	if (all_used)
		*all_used = FALSE;
	if (count <= 0)
		return 0;
	for (;;)
	{
		struct sound_permutation_halo2 *permutation;
		real skip_chance;

		index = sound_halo2_random_index(seed, (short)count);
		if (!(~*used_mask & all))
		{
			*used_mask = 0;
			if (count > 1 && previous != NONE)
				*used_mask = 1UL << (previous & 31);
			previous = NONE;
		}
		if (*used_mask & (1UL << index))
			continue;
		*used_mask |= 1UL << index;
		if (all_used && !(~*used_mask & all))
			*all_used = TRUE;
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
void sound_halo2_stream_update(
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
void sound_halo2_stream_take_completions(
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
a stream of the sound's channels and rate, in Xbox ADPCM (an MCC sound's in
PCM), 3D for a positioned sound */
boolean sound_halo2_stream_create(
	struct sound_halo2_stream *stream,
	long source,
	long channels,
	long rate,
	boolean positional)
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
	description.dwFlags = positional ? DSSTREAMCAPS_CTRL3D : 0;
	if ((IDirectSound_CreateSoundStream(sound_halo2_system.direct_sound, &description, &stream->stream, NULL)) < 0)
	{
		stream->stream = NULL;
		return FALSE;
	}
	stream->state = _sound_halo2_stream_no_chunks;
	stream->positional = positional;
	return TRUE;
}

void sound_halo2_stream_dispose(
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

/* K sound_stream_add_chunk (sound_stream_codecs.cpp): the chunk, locked
by the caller, queued behind the stream's one; FALSE if it holds two */
boolean sound_halo2_stream_add_chunk(
	struct sound_halo2_stream *stream,
	struct sound_chunk_halo2 *chunk)
{
	if (!stream->stream || stream->chunk_count >= SOUND_HALO2_STREAM_CHUNKS)
		return FALSE;
	stream->chunks[stream->chunk_count++] = chunk;
	stream->state = stream->chunk_count == 1 ? _sound_halo2_stream_one_chunk : _sound_halo2_stream_two_chunks;
	return TRUE;
}

/* the loaded section's structure tag (NULL: none) */
unsigned char *sound_halo2_structure(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct cache_file_halo2_structure_reference const *reference;

	if (!scenario || cache_files_halo2_loaded_structure_index() == NONE)
		return NULL;
	reference = TAG_BLOCK_HALO2_GET(&scenario->structure_references, cache_files_halo2_loaded_structure_index(),
		struct cache_file_halo2_structure_reference);
	return reference ? (unsigned char *)cache_files_halo2_tag_get(STRUCTURE_BSP_HALO2_GROUP_TAG, reference->bsp_tag_index) : NULL;
}

/* K sound_system_update_time @retail 0x1269f0: the clock and the
ambiences' timers; a reverting campaign game's master fade (out after
the mix's delay, in again after the revert; ours: the mix's times come
with the sound mix, so the fade is at once) */
static void sound_halo2_update_time(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();
	unsigned long now = system_milliseconds();
	long elapsed = (long)(now - sound_halo2_system.last_update_ticks);
	real seconds = (real)elapsed * (1.0f / SOUND_HALO2_MILLISECONDS_PER_SECOND);

	sound_halo2_system.last_update_ticks = now;
	sound_halo2_system.elapsed_time = (real)elapsed / SOUND_HALO2_MILLISECONDS_PER_SECOND;
	sound_halo2_system.clock_milliseconds += elapsed;
	sound_halo2_system.ambience_time += seconds;
	sound_halo2_system.previous_ambience_time += seconds;
	if (game && game->is_running && game->options.game_mode == _main_halo2_game_mode_campaign_level)
	{
		real step = sound_halo2_system.elapsed_time / SOUND_HALO2_MINIMUM_FADE_SECONDS;

		if (game->is_reverting)
			sound_halo2_apply_limited_delta(&sound_halo2_system.master_fade, 0.0f - sound_halo2_system.master_fade, step);
		else
			sound_halo2_apply_limited_delta(&sound_halo2_system.master_fade, 1.0f - sound_halo2_system.master_fade, step);
	}
	else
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
	if (sound_halo2_system.reference_count == 0)
	{
		memset(&sound_halo2_system, 0, sizeof(sound_halo2_system));
		sound_halo2_system.hardware_available = sound_halo2_hardware_wanted;
		sound_halo2_system.ambience_index = NONE;
		sound_halo2_system.previous_ambience_index = NONE;
		sound_halo2_system.playback_voice_count = SOUND_HALO2_VOICE_COUNT;
		sound_halo2_playbacks_reset();
		looping_sounds_halo2_reset();
		/* the cache first, its 3 MB from the program's memory */
		if (sound_cache_halo2_initialize())
		{
			/* our device is the mixer's: K sound_driver_initialize's
			DirectSoundCreate. K's voices are 3D with no rolloff (their
			minimum and maximum distances FLT_MAX): the game works out the
			distance gain itself (sound_get_position_gain), the device only
			places the sound */
			if (!sound_halo2_system.hardware_available ||
				DirectSoundCreate(NULL, &sound_halo2_system.direct_sound, NULL) >= 0)
			{
				if (sound_halo2_system.direct_sound)
					IDirectSound_SetRolloffFactor(sound_halo2_system.direct_sound, 0.0f, DS3D_IMMEDIATE);
				sound_halo2_system.initialized = TRUE;
			}
		}
	}
	sound_halo2_system.reference_count++;
}

void sound_halo2_system_dispose(
	void)
{
	if (sound_halo2_system.reference_count <= 0 || --sound_halo2_system.reference_count != 0)
		return;
	sound_halo2_playbacks_stop_all();
	looping_sounds_halo2_reset();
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
	sound_halo2_system.enabled = sound_halo2_globals() != NULL || sound_mcc_halo2_active();
	sound_halo2_system.last_update_ticks = system_milliseconds();
	sound_halo2_system.clock_milliseconds = 0;
	sound_halo2_system.ambience_index = NONE;
	sound_halo2_system.ambience_time = 0.0f;
	sound_halo2_system.previous_ambience_index = NONE;
	sound_halo2_system.previous_ambience_time = 0.0f;
	memset(sound_halo2_system.listeners, 0, sizeof(sound_halo2_system.listeners));
	{
		long i;

		for (i = 0; i < SOUND_HALO2_LISTENER_COUNT; i++)
		{
			sound_halo2_system.listeners[i].leaf_index = NONE;
			sound_halo2_system.listeners[i].cluster_index = NONE;
		}
	}
	/* (ours: the seed from the game's, K's g_random_seeds->local_seed) */
	sound_halo2_system.seed = game ? (unsigned long)game->options.initial_random_state : 0;
	/* (ours: the cache reads from the map the game options name) */
	sound_cache_halo2_set_map(game ? game->options.map_path : NULL);
	/* (an MCC map's sounds_neutral.dat, beside it) */
	sound_mcc_halo2_set_map(game ? game->options.map_path : NULL);
	/* K object_looping_sounds_initialize_for_new_map and
	sound_class_fades_begin_map (the game state's rows run them too; here
	the sound's) */
	sound_halo2_impulses_reset_for_map();
	/* (the environments, the mix, the effects' defaults and the WMA output
	come with their systems) */
}

void sound_halo2_system_fade_out_and_stop_all(
	void)
{
	if (!sound_halo2_system.initialized)
		return;
	/* (K fades each sound out over 0.3 seconds, the update while waiting
	running the device until then; a headless map's end stops them at
	once) */
	sound_halo2_playbacks_stop_all();
	looping_sounds_halo2_reset();
	sound_halo2_system.enabled = FALSE;
	sound_cache_halo2_unload_map();
	sound_cache_halo2_set_map(NULL);
	sound_mcc_halo2_set_map(NULL);
}

/* K sound_update_locations @retail 0x125920: the world sounds' and the
listeners' clusters found again in the new section */
void sound_halo2_update_locations(
	void)
{
	long i;

	if (!sound_halo2_system_available())
		return;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		struct sound_halo2_playback *sound = &sound_halo2_system.sources[i];

		if (sound->salt && sound->location.spatialization == _sound_halo2_spatialization_in_world)
			object_halo2_location_for_point(&sound->location.position, &sound->location.leaf_index, &sound->location.cluster_index);
	}
	for (i = 0; i < SOUND_HALO2_LISTENER_COUNT; i++)
	{
		struct sound_halo2_listener *listener = &sound_halo2_system.listeners[i];

		if (listener->active)
			object_halo2_location_for_point(&listener->position, &listener->leaf_index, &listener->cluster_index);
	}
	/* (the voices' buffers and the loops' sources: K
	sound_voices_update_locations, looping_sound_update_locations) */
}

boolean sound_halo2_system_available(
	void)
{
	return sound_halo2_system.initialized && sound_halo2_system.hardware_available && sound_halo2_system.enabled;
}

/* K sound_system_update @retail 0x125b40, in its order */
void sound_halo2_system_update(
	void)
{
	if (sound_halo2_system_available())
	{
		/* K sound_driver_begin_frame @retail 0x21ec00 */
		DirectSoundDoWork();
		/* (the pause's restart comes with the game time's pause) */
		sound_halo2_update_time();
		sound_halo2_class_fades_update(sound_halo2_system.elapsed_time);
		sound_halo2_listeners_update();
		/* (K looping_sound_controllers_update: the controllers come with
		the synchronized loops) K game_looping_sounds_update's background
		loops, then the loops */
		looping_sounds_halo2_game_update(sound_halo2_system.elapsed_time);
		looping_sounds_halo2_update(sound_halo2_system.sources_updated);
		sound_halo2_voices_update_chunks();
		sound_halo2_playbacks_update();
		sound_halo2_playbacks_assign_voices();
		/* (the obstruction tests come with the collision traces) */
		sound_halo2_voices_update_output();
		sound_halo2_system.sources_updated = FALSE;
	}
	/* K physical_memory_new_frame on the sound cache's allocator */
	sound_cache_halo2_new_frame();
}

long sound_halo2_voices_playing(
	void)
{
	long i, count = 0;

	for (i = 0; i < SOUND_HALO2_VOICE_COUNT; i++)
	{
		if (sound_halo2_system.voices[i].sound_index != NONE)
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

struct sound_halo2_statistics const *sound_halo2_statistics(
	void)
{
	static struct sound_halo2_statistics statistics;
	long i;

	memset(&statistics, 0, sizeof(statistics));
	statistics.voices_playing = sound_halo2_voices_playing();
	statistics.peak_voices = sound_halo2_system.peak_voices;
	statistics.voices_bound = sound_halo2_system.voices_bound;
	statistics.starts = sound_halo2_system.starts;
	for (i = 0; i < SOUND_HALO2_START_FAILURE_COUNT && i < SOUND_HALO2_STATISTICS_FAILURES; i++)
		statistics.start_failures[i] = sound_halo2_system.start_failures[i];
	for (i = 0; i < SOUND_HALO2_STOP_REASON_COUNT && i < SOUND_HALO2_STATISTICS_STOPS; i++)
		statistics.stops[i] = sound_halo2_system.stops[i];
	statistics.impulses_played = sound_halo2_system.impulses_played;
	statistics.impulses_failed = sound_halo2_system.impulses_failed;
	statistics.rate_limited = sound_halo2_system.rate_limited;
	statistics.cooldown_steps = sound_halo2_system.cooldown_steps;
	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		if (sound_halo2_system.sources[i].salt)
			statistics.playbacks++;
	}
	looping_sounds_halo2_statistics(&statistics);
	for (i = 0; i < SOUND_HALO2_LISTENER_COUNT; i++)
	{
		if (sound_halo2_system.listeners[i].active)
		{
			statistics.listener_cluster = sound_halo2_system.listeners[i].cluster_index;
			statistics.listener_position = sound_halo2_system.listeners[i].position;
			break;
		}
	}
	return &statistics;
}

#endif
