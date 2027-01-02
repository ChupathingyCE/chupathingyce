/*
SOUND_PLAYBACK_HALO2.C

Halo 2's playing sounds and their voices (sound_halo2_private.h): a sound
starts if a listener can hear it and its rate limit lets it, waits out
its distance's delay, takes a voice of its channel type (its class's
limits and priorities deciding who gives one up), streams its chunks and
fades, and stops when its last chunk is played. Each function cites its
original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/sound_playback.cpp unless another file is named.

The channel is ours: a voice makes a stream of our mixer
(port/linux/src/dsound_sdl.c) for its sound's format when it is bound. K's
channels are 3D voices with no distance rolloff, placed relative to the
listener, the game working out the distance and cone gains itself; ours
are placed head-relative (the listener's forward ahead, its left to the
left, its up up) with the system's rolloff off (sound_halo2.c), the gain
in the stream's volume and the sound's minimum distance for the pan's
narrowing near it.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "game/game_engine_items_halo2.h"
#include "sound/sound_cache_halo2.h"
#include "sound/sound_tags_halo2.h"
#include "sound/sound_halo2.h"
#include "sound/sound_mcc_halo2.h"
#include "sound/game_event_sounds_halo2.h"
#include "sound/sound_halo2_private.h"
#include "sound/sound_wma_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/definitions/scenario_definitions_halo2.h"

#include <xtl.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

/* K sound_playback.cpp */
#define SOUND_HALO2_MILLISECONDS_PER_SECOND 1000.0f
#define SOUND_HALO2_LISTENER_LOST_FADE_SECONDS 2.0f
#define SOUND_HALO2_LISTENER_FOUND_FADE_SECONDS 0.5f
#define SOUND_HALO2_MINIMUM_SOUND_DISTANCE 0.001f
#define SOUND_HALO2_MINIMUM_CONE_DISTANCE_GAIN 0.0001f
#define SOUND_HALO2_MINIMUM_FADE_SECONDS 0.001f
/* K g_sound_milliseconds_per_unit (globals.cpp) */
#define SOUND_HALO2_MILLISECONDS_PER_UNIT 8.964706f
/* K k_sound_cents_to_exponent: ln 2 / 1200 */
#define SOUND_HALO2_CENTS_TO_EXPONENT 0.00057762265f

enum
{
	/* K e_sound_class_pending_mode */
	_sound_halo2_class_pending_stop,
	_sound_halo2_class_pending_wait,
	/* K's largest voice count for one class */
	SOUND_HALO2_MAXIMUM_MATCHING_VOICES = SOUND_HALO2_VOICE_COUNT,
	/* K s_players_globals (player_lifecycle.h) and s_player_datum */
	SOUND_HALO2_PLAYERS_BY_USER = 0xC,
	SOUND_HALO2_PLAYER_UNIT_INDEX = 0x2C,
	/* the mixer's quietest level, in its hundredths of a decibel */
	SOUND_HALO2_DEVICE_SILENCE = -10000,
};

/* (ours) where a sound without its own tables takes its values: an MCC
map's sound records have no class, bounds or parameters this port reads
yet */
#define SOUND_HALO2_DEFAULT_MINIMUM_DISTANCE 1.0f
#define SOUND_HALO2_DEFAULT_MAXIMUM_DISTANCE 40.0f
#define SOUND_HALO2_DEFAULT_VOICE_LIMIT 8

/* ---------- structures */

/* K s_sound_voice_counts */
struct sound_halo2_voice_counts
{
	struct
	{
		short count;
		short limit;
		boolean started_this_tick;
		short voice_indices[SOUND_HALO2_MAXIMUM_MATCHING_VOICES];
	} definition, source;
};

/* K s_sound_channel_spatialization, the fields here */
struct sound_halo2_spatialization
{
	real position_gain; /* linear */
	real nonspatial_gain; /* decibels */
	real voice_gain; /* decibels */
	real_vector3d relative_position; /* forward, left, up */
	unsigned char output_flags;
};

/* ---------- private code: the sounds' tables */

/* the sound's class (NULL: an MCC sound's, the defaults) */
static struct sound_class_halo2 *sound_halo2_class_of(
	long definition_index)
{
	struct sound_definition_halo2 *definition;

	if (sound_mcc_halo2_active())
		return NULL;
	definition = sound_halo2_definition(definition_index);
	return definition ? sound_halo2_class(definition->sound_class_index) : NULL;
}

/* K sound_playback_bounds_by_index */
static struct sound_playback_bounds_halo2 *sound_halo2_bounds_of(
	long definition_index)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();
	struct sound_definition_halo2 *definition;

	if (!globals || sound_mcc_halo2_active() || !(definition = sound_halo2_definition(definition_index)))
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->playback_bounds, definition->playback_bounds_index, struct sound_playback_bounds_halo2);
}

static struct sound_playback_parameters_halo2 *sound_halo2_parameters_of(
	long definition_index)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();
	struct sound_definition_halo2 *definition;

	if (!globals || sound_mcc_halo2_active() || !(definition = sound_halo2_definition(definition_index)))
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->playback_parameters, definition->playback_index, struct sound_playback_parameters_halo2);
}

/* K sound_rate_limit_get (NULL: none) */
static struct sound_rate_limit_halo2 *sound_halo2_rate_limit_of(
	long definition_index)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();
	struct sound_definition_halo2 *definition;

	if (!globals || sound_mcc_halo2_active() || !(definition = sound_halo2_definition(definition_index)) ||
		definition->rate_limit_index == NONE)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->rate_limits, definition->rate_limit_index, struct sound_rate_limit_halo2);
}

static real sound_halo2_real_from_bits(
	long bits)
{
	real value;

	memcpy(&value, &bits, sizeof(value));
	return value;
}

/* the sound's channel type (K e_sound_channel_type; an MCC sound's from its
channels) */
static long sound_halo2_channel_type(
	long definition_index)
{
	if (sound_mcc_halo2_active())
	{
		struct sound_mcc_halo2_sound sound;

		if (!sound_mcc_halo2_sound(definition_index, &sound) || !sound.kind)
			return NONE;
		return sound.channels == 2 ? _sound_channel_type_halo2_stereo : _sound_channel_type_halo2_mono;
	}
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(definition_index);

		return definition ? definition->type : NONE;
	}
}

static unsigned short sound_halo2_definition_flags(
	long definition_index)
{
	struct sound_definition_halo2 *definition = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(definition_index);

	return definition ? definition->flags : 0;
}

/* the permutations of the sound's range */
static long sound_halo2_range_permutation_count(
	long definition_index,
	long range_index)
{
	if (sound_mcc_halo2_active())
	{
		struct sound_mcc_halo2_range range;

		return sound_mcc_halo2_range(definition_index, range_index, &range) ? range.permutation_count : 0;
	}
	{
		struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(sound_halo2_definition(definition_index), range_index);

		return range ? range->permutation_count : 0;
	}
}

static long sound_halo2_pitch_range_count(
	long definition_index)
{
	if (sound_mcc_halo2_active())
	{
		struct sound_mcc_halo2_sound sound;

		return sound_mcc_halo2_sound(definition_index, &sound) ? sound.range_count : 0;
	}
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(definition_index);

		return definition ? definition->pitch_range_count : 0;
	}
}

/* K sound_definition_can_play @retail 0x126bd0: a packed sound (the WMA
comes with the WMA codec) with a first range that has permutations; an
MCC sound whose codec this port plays */
boolean sound_halo2_definition_can_play(
	long definition_index)
{
	if (definition_index == NONE)
		return FALSE;
	if (sound_mcc_halo2_active())
		return sound_halo2_channel_type(definition_index) != NONE && sound_halo2_pitch_range_count(definition_index) > 0 &&
			sound_halo2_range_permutation_count(definition_index, 0) > 0;
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(definition_index);
		struct sound_pitch_range_halo2 *range;

		/* (K: a WMA sound when the WMA codec has decoded samples; ours
		decodes a permutation as it starts, sound_wma_halo2.c) */
		if (definition && definition->type == _sound_channel_type_halo2_wma)
			return definition->pitch_range_count > 0 && (range = sound_halo2_pitch_range(definition, 0)) && range->permutation_count > 0;
		return sound_halo2_definition_is_packed(definition);
	}
}

/* K sound_get_minimum_distance @retail 0x124fc0 */
real sound_halo2_minimum_distance(
	struct sound_halo2_location const *location,
	long definition_index)
{
	struct sound_playback_bounds_halo2 *bounds;
	struct sound_class_halo2 *sound_class;

	if (location->flags & (1 << _sound_location_halo2_overrides_minimum_distance_bit))
		return location->minimum_distance;
	sound_class = sound_halo2_class_of(definition_index);
	if (sound_class && (sound_halo2_definition_flags(definition_index) & (1 << _sound_definition_halo2_class_minimum_distance_bit)))
		return sound_class->minimum_distance;
	bounds = sound_halo2_bounds_of(definition_index);
	return bounds ? bounds->minimum_distance : SOUND_HALO2_DEFAULT_MINIMUM_DISTANCE;
}

/* K sound_get_maximum_distance @retail 0x125010 */
real sound_halo2_maximum_distance(
	struct sound_halo2_location const *location,
	long definition_index)
{
	struct sound_playback_bounds_halo2 *bounds;
	struct sound_class_halo2 *sound_class;

	if (location->flags & (1 << _sound_location_halo2_overrides_maximum_distance_bit))
		return location->maximum_distance;
	sound_class = sound_halo2_class_of(definition_index);
	if (sound_class && (sound_halo2_definition_flags(definition_index) & (1 << _sound_definition_halo2_class_maximum_distance_bit)))
		return sound_class->maximum_distance;
	bounds = sound_halo2_bounds_of(definition_index);
	return bounds ? bounds->maximum_distance : SOUND_HALO2_DEFAULT_MAXIMUM_DISTANCE;
}

/* K sound_get_distance_gain @retail 0x12ac20: 1 at the minimum (at least
0.001 units) to 0 at the maximum, times minimum over distance beyond the
minimum */
static real sound_halo2_distance_gain(
	long definition_index,
	struct sound_halo2_location const *location,
	real distance)
{
	real minimum = sound_halo2_minimum_distance(location, definition_index);
	real maximum = sound_halo2_maximum_distance(location, definition_index);
	real gain;

	if (!(minimum > SOUND_HALO2_MINIMUM_SOUND_DISTANCE))
		minimum = SOUND_HALO2_MINIMUM_SOUND_DISTANCE;
	gain = sound_halo2_inverse_lerp_clamped(maximum, minimum, distance, FALSE);
	return minimum / (minimum > distance ? minimum : distance) * gain;
}

/* K sound_get_position_gain @retail 0x12ad30: the distance gain, and the
cone's from the inner angle to the outer gain at the outer angle, for an
offset in the listener's frame. (A sound's cone comes with its facing: a
sound here has none, so the cone's test sees no direction) */
static real sound_halo2_position_gain(
	struct sound_halo2_location const *location,
	real_vector3d const *offset,
	long definition_index,
	real_vector3d const *direction)
{
	real length = (real)sqrt(offset->i * offset->i + offset->j * offset->j + offset->k * offset->k);
	real distance_gain = sound_halo2_distance_gain(definition_index, location, length);
	real cone_gain = 1.0f;
	real result;
	struct sound_playback_bounds_halo2 *bounds = sound_halo2_bounds_of(definition_index);
	real direction_length = (real)sqrt(direction->i * direction->i + direction->j * direction->j + direction->k * direction->k);

	if (bounds && !(sound_halo2_definition_flags(definition_index) & (1 << _sound_definition_halo2_no_cone_bit)) &&
		!(fabs(distance_gain) < SOUND_HALO2_MINIMUM_CONE_DISTANCE_GAIN) &&
		length >= SOUND_HALO2_MINIMUM_SOUND_DISTANCE && direction_length > 0.0f)
	{
		real cosine = -(direction->i * offset->i + direction->j * offset->j + direction->k * offset->k) / (length * direction_length);
		real angle = (real)acos(cosine < -1.0f ? -1.0f : cosine > 1.0f ? 1.0f : cosine);
		real fraction = sound_halo2_inverse_lerp_clamped(bounds->inner_cone_angle, bounds->outer_cone_angle, angle, TRUE);

		cone_gain = (sound_halo2_decibels_to_gain(sound_halo2_real_from_bits(bounds->outer_cone_gain)) - 1.0f) * fraction + 1.0f;
	}
	result = cone_gain * distance_gain;
	if (location->flags & (1 << _sound_location_halo2_inverts_gain_bit))
		result = 1.0f - result;
	return result;
}

/* the class's fade record (K g_sound_class_fades, in the game state) */
struct sound_halo2_class_fade
{
	real target;
	real current;
	real time;
	unsigned long flags; /* bit 0: ignores ducking */
};

static struct sound_halo2_class_fade *sound_halo2_class_fade(
	long class_index)
{
	struct sound_halo2_class_fade *fades = (struct sound_halo2_class_fade *)main_halo2_storage.sound_class_fades;

	return fades && class_index >= 0 && class_index < SOUND_HALO2_CLASS_COUNT ? &fades[class_index] : NULL;
}

/* K decibels_interpolate (sound_playback.cpp) */
static real sound_halo2_decibels_interpolate(
	real start,
	real end,
	real fraction)
{
	return start + (end - start) * fraction;
}

/* K sound_class_apply_ducking @retail 0x127010: the class's fade, and the
ambiences' ducking of it (the one selected fading in, the previous one out
over a second after its hold, as K's) */
static real sound_halo2_class_apply_ducking(
	long class_index)
{
	struct sound_halo2_class_fade *fade = sound_halo2_class_fade(class_index);
	struct sound_class_halo2 *sound_class = sound_mcc_halo2_active() ? NULL : sound_halo2_class(class_index);
	real gain = fade ? fade->current : 0.0f;

	if (!fade || (fade->flags & 1) || !sound_class)
		return gain;
	if (sound_halo2_system.previous_ambience_index != NONE &&
		sound_halo2_system.ambience_index == sound_halo2_system.previous_ambience_index)
	{
		real time_away = sound_halo2_system.ambience_time - sound_halo2_system.previous_ambience_time;
		struct sound_class_ducking_halo2 *ducking = &sound_class->duckings[sound_halo2_system.ambience_index];

		if (time_away > ducking->hold_time)
		{
			if (ducking->fade_in_time >= SOUND_HALO2_MINIMUM_FADE_SECONDS)
			{
				if (ducking->fade_out_time >= SOUND_HALO2_MINIMUM_FADE_SECONDS && ducking->fade_out_time + ducking->hold_time > time_away)
				{
					real overlap = ducking->fade_out_time * ((time_away - ducking->hold_time) / ducking->fade_in_time);
					real progress = (sound_halo2_system.ambience_time - time_away + overlap) / ducking->fade_in_time;

					gain += sound_halo2_decibels_interpolate(0.0f, ducking->gain, progress < 1.0f ? progress : 1.0f);
				}
				else
				{
					real progress = (sound_halo2_system.ambience_time - time_away) / ducking->fade_in_time;

					gain += sound_halo2_decibels_interpolate(0.0f, ducking->gain, progress < 1.0f ? progress : 1.0f);
				}
			}
		}
		else
			gain += ducking->gain;
	}
	else
	{
		if (sound_halo2_system.previous_ambience_index != NONE)
		{
			struct sound_class_ducking_halo2 *ducking = &sound_class->duckings[sound_halo2_system.previous_ambience_index];

			if (ducking->fade_out_time >= SOUND_HALO2_MINIMUM_FADE_SECONDS)
			{
				/* (K divides the hold alone by the fade time: the release
				always takes a second) */
				real progress = sound_halo2_system.previous_ambience_time - ducking->hold_time / ducking->fade_out_time;

				progress = progress < 0.0f ? 0.0f : progress > 1.0f ? 1.0f : progress;
				gain += sound_halo2_decibels_interpolate(ducking->gain, 0.0f, progress);
			}
		}
		if (sound_halo2_system.ambience_index != NONE)
		{
			struct sound_class_ducking_halo2 *ducking = &sound_class->duckings[sound_halo2_system.ambience_index];

			if (ducking->fade_in_time >= SOUND_HALO2_MINIMUM_FADE_SECONDS)
			{
				real progress = sound_halo2_system.ambience_time / ducking->fade_in_time;

				gain += sound_halo2_decibels_interpolate(0.0f, ducking->gain, progress < 1.0f ? progress : 1.0f);
			}
		}
	}
	return gain;
}

/* the sound's class index (an MCC sound's from its tag's third byte, its
class as the Xbox's record keeps it) */
static long sound_halo2_class_index(
	long definition_index)
{
	unsigned char const *record = sound_mcc_halo2_active() ? (unsigned char const *)sound_halo2_definition(definition_index) : NULL;
	struct sound_definition_halo2 *definition;

	if (record)
		return (signed char)record[2];
	definition = sound_halo2_definition(definition_index);
	return definition ? definition->sound_class_index : NONE;
}

/* K sound_definition_get_gain @retail 0x1251e0 with
sound_definition_gain_lower @retail 0x218d70 and gain_upper @retail
0x218de0 (sound_definition_bounds.cpp): the class's and the parameters'
gains lerped in linear gain by the scale, the class's fade and ducking and
the gain given */
static real sound_halo2_definition_gain(
	long definition_index,
	real gain,
	real interpolation)
{
	struct sound_class_halo2 *sound_class = sound_halo2_class_of(definition_index);
	struct sound_playback_parameters_halo2 *parameters = sound_halo2_parameters_of(definition_index);
	real lower_decibels = (sound_class ? sound_halo2_real_from_bits(sound_class->gain_lower) : 0.0f) +
		(parameters ? parameters->gain_lower : 0.0f);
	real upper_decibels = (sound_class ? sound_halo2_real_from_bits(sound_class->gain_upper) : 0.0f) +
		(parameters ? parameters->gain_upper : 0.0f);
	real lower = sound_halo2_decibels_to_gain(lower_decibels);
	real upper = sound_halo2_decibels_to_gain(upper_decibels);
	real interpolated = sound_halo2_gain_to_decibels((upper - lower) * interpolation + lower);

	return interpolated + (sound_halo2_class_apply_ducking(sound_halo2_class_index(definition_index)) + gain);
}

/* K sound_definition_random_gain @retail 0x125260 */
static real sound_halo2_random_gain(
	long definition_index)
{
	struct sound_playback_bounds_halo2 *bounds = sound_halo2_bounds_of(definition_index);
	real fraction = sound_halo2_random_real(&sound_halo2_system.seed);

	if (!bounds)
		return 0.0f;
	return sound_halo2_real_from_bits(bounds->gain_variance) * fraction + sound_halo2_real_from_bits(bounds->gain_base);
}

/* K sound_definition_random_pitch @retail 0x1252f0, in cents */
static real sound_halo2_random_pitch(
	long definition_index,
	unsigned long *seed)
{
	struct sound_playback_bounds_halo2 *bounds = sound_halo2_bounds_of(definition_index);

	if (!bounds)
	{
		sound_halo2_random_next(seed);
		return 0.0f;
	}
	return sound_halo2_random_real_between(seed, (real)bounds->pitch.lower, (real)bounds->pitch.upper);
}

static struct sound_pitch_bounds_halo2 *sound_halo2_pitch_bounds(
	struct sound_pitch_range_halo2 const *range)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();

	return globals && range ? TAG_BLOCK_HALO2_GET(&globals->pitch_bounds, range->bounds_index, struct sound_pitch_bounds_halo2) : NULL;
}

/* K sound_definition_choose_pitch_range @retail 0x218f50
(sound_permutation_timing.cpp): the previous range while its inner bounds
hold the pitch, else the first that holds it, else the nearest by its
outer bounds; an MCC sound's first */
short sound_halo2_choose_pitch_range(
	struct sound_definition_halo2 const *definition,
	short previous,
	real pitch)
{
	real best_distance = FLT_MAX;
	short best_index = NONE;
	long index;

	if (!definition)
		return 0;
	if (previous != NONE && previous < definition->pitch_range_count)
	{
		struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(definition, previous);
		struct sound_pitch_bounds_halo2 *bounds = sound_halo2_pitch_bounds(range);

		if (bounds && range->permutation_count > 0 && pitch >= bounds->inner.lower && pitch <= bounds->inner.upper)
			return previous;
	}
	for (index = 0; index < definition->pitch_range_count; index++)
	{
		struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(definition, index);
		struct sound_pitch_bounds_halo2 *bounds = sound_halo2_pitch_bounds(range);
		real distance;

		if (!bounds || range->permutation_count <= 0)
			continue;
		if (pitch >= bounds->inner.lower && pitch <= bounds->inner.upper)
			return (short)index;
		if (pitch > (real)bounds->outer.upper)
			distance = pitch - (real)bounds->outer.upper;
		else
			distance = (real)bounds->outer.lower - pitch;
		if (distance < best_distance)
		{
			best_index = (short)index;
			best_distance = distance;
		}
	}
	return best_index;
}

/* K sound_definition_rate_limit_pitch_range @retail 0x218f10 */
static short sound_halo2_rate_limit_pitch_range(
	long stage_index,
	long definition_index)
{
	struct sound_rate_limit_halo2 *limit = sound_halo2_rate_limit_of(definition_index);
	struct sound_rate_limit_stage_halo2 *stage = limit ? TAG_BLOCK_HALO2_GET(&limit->stages, stage_index,
		struct sound_rate_limit_stage_halo2) : NULL;

	return stage && stage->pitch_range_index != NONE ? stage->pitch_range_index : 0;
}

/* K sound_definition_rate_limited @retail 0x126ec0: each attempt counts
against the limit's stages (their counters lose one a millisecond); quick
attempts reach later stages; an allowed start holds its stage for its
duration (in tag memory, as K's) */
static boolean sound_halo2_rate_limited(
	long definition_index,
	long *stage_index)
{
	struct sound_rate_limit_halo2 *limit = sound_halo2_rate_limit_of(definition_index);
	long clock = sound_halo2_system.clock_milliseconds;
	boolean result;
	long elapsed, i;

	if (!limit)
	{
		*stage_index = NONE;
		return FALSE;
	}
	if (limit->end_time <= clock)
	{
		limit->active_stage_index = NONE;
		limit->end_time = 0;
	}
	elapsed = clock - limit->previous_check_time;
	for (i = 0; i < limit->counters.count; i++)
	{
		long *counter = TAG_BLOCK_HALO2_GET(&limit->counters, i, long);

		if (counter)
		{
			*counter -= elapsed;
			if (*counter < 0)
				*counter = 0;
		}
	}
	for (i = 0; i < limit->stages.count; i++)
	{
		long *counter = TAG_BLOCK_HALO2_GET(&limit->counters, i, long);
		struct sound_rate_limit_stage_halo2 *stage = TAG_BLOCK_HALO2_GET(&limit->stages, i, struct sound_rate_limit_stage_halo2);

		if (!counter || !stage)
			break;
		*counter += stage->increment;
		if (stage->count <= 0 || *counter < stage->threshold || i >= limit->stages.count - 1)
			break;
		*counter = 0;
	}
	if (i >= limit->stages.count)
		i = limit->stages.count - 1;
	*stage_index = i;
	result = i <= limit->active_stage_index && clock < limit->end_time;
	if (i >= limit->active_stage_index && !result)
	{
		struct sound_rate_limit_stage_halo2 *stage = TAG_BLOCK_HALO2_GET(&limit->stages, i, struct sound_rate_limit_stage_halo2);

		limit->active_stage_index = i;
		limit->end_time = (long)((stage ? stage->duration : 0.0f) * SOUND_HALO2_MILLISECONDS_PER_SECOND + (real)clock);
	}
	limit->previous_check_time = clock;
	return result;
}

/* the class keeps its choices in the permutation history (K
uses_separate_history) */
static boolean sound_halo2_uses_separate_history(
	struct sound_definition_halo2 const *definition)
{
	struct sound_class_halo2 *sound_class = definition ? sound_halo2_class(definition->sound_class_index) : NULL;

	return sound_class && (sound_class->behavior & (1 << _sound_class_halo2_uses_separate_history_bit));
}

/* K sound_permutation_get_used_mask @retail 0x2194c0 and set_used_mask
@retail 0x219560 (sound_permutation_selection.cpp): the range's bits in the
sound globals' used_permutation_bits */
static unsigned char *sound_halo2_used_bits(
	struct sound_definition_halo2 const *definition,
	struct sound_pitch_range_halo2 const *range,
	long *size)
{
	struct sound_globals_halo2 *globals = sound_halo2_globals();
	long offset;

	if (!globals || sound_halo2_uses_separate_history(definition) || range->permutation_count <= 1)
		return NULL;
	offset = range->history_bit_offset >> 3;
	*size = (range->permutation_count + 7) >> 3;
	if (*size > 4 || offset + *size > globals->used_permutation_bits.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&globals->used_permutation_bits, offset, unsigned char);
}

/* K sound_pitch_range_next_permutation @retail 0x219070
(sound_permutation_playback.cpp): the pending choice a late sound left, or
an unused one by the range's mask, remembered as the previous */
static short sound_halo2_pitch_range_next_permutation(
	long definition_index,
	short pitch_range_index)
{
	struct sound_definition_halo2 *definition = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(definition_index);
	struct sound_pitch_range_halo2 *range = definition ? sound_halo2_pitch_range(definition, pitch_range_index) : NULL;
	boolean separate = sound_halo2_uses_separate_history(definition);
	unsigned long used_mask = 0;
	unsigned char *bits;
	long size = 0;
	short permutation;

	if (!range)
	{
		/* (an MCC sound: a draw on no mask) */
		return sound_halo2_choose_unused_permutation(NULL, 0, sound_halo2_range_permutation_count(definition_index, pitch_range_index),
			&used_mask, NONE, &sound_halo2_system.seed, NULL, FALSE);
	}
	if (!separate && range->pending_permutation != NONE)
	{
		permutation = range->pending_permutation;
		range->pending_permutation = NONE;
		range->previous_permutation = (char)permutation;
		return permutation;
	}
	bits = sound_halo2_used_bits(definition, range, &size);
	if (bits)
		memcpy(&used_mask, bits, (size_t)size);
	permutation = sound_halo2_choose_unused_permutation(definition, pitch_range_index, range->permutation_count, &used_mask,
		separate ? NONE : range->previous_permutation, &sound_halo2_system.seed, NULL, FALSE);
	if (bits)
		memcpy(bits, &used_mask, (size_t)size);
	if (!separate)
		range->previous_permutation = (char)permutation;
	return permutation;
}

/* ---------- private code: the listeners */

static real_vector3d sound_halo2_cross(
	real_vector3d const *a,
	real_vector3d const *b)
{
	real_vector3d result;

	result.i = a->j * b->k - a->k * b->j;
	result.j = a->k * b->i - a->i * b->k;
	result.k = a->i * b->j - a->j * b->i;
	return result;
}

static void sound_halo2_normalize(
	real_vector3d *vector)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (length > 0.0001f)
	{
		vector->i /= length;
		vector->j /= length;
		vector->k /= length;
	}
}

/* K sound_local_player_first_index: the first local user with a player */
long sound_halo2_local_player_first_index(
	void)
{
	unsigned char *globals = main_halo2_storage.players_globals;
	long i;

	if (globals)
	{
		for (i = 0; i < SOUND_HALO2_LISTENER_COUNT; i++)
		{
			if (((long *)(globals + SOUND_HALO2_PLAYERS_BY_USER))[i] != NONE)
				return i;
		}
	}
	/* (ours: until the players come over, the one listener of the headless
	run is the first) */
	return 0;
}

/* (ours) the unit the first listener follows: the local player's, else
the unit the game engine spawned for the one player, or NONE */
static long sound_halo2_listener_unit(
	void)
{
	unsigned char *globals = main_halo2_storage.players_globals;
	long placements, matching, with_objects, by_type[OBJECT_HALO2_TYPE_COUNT], unit_index = NONE;
	short location_index;

	if (globals && main_halo2_storage.players)
	{
		long player_index = ((long *)(globals + SOUND_HALO2_PLAYERS_BY_USER))[0];
		unsigned char *player = player_index != NONE ? data_halo2_datum_get_absolute(main_halo2_storage.players, player_index & 0xFFFF) : NULL;

		if (player && *(long *)(player + SOUND_HALO2_PLAYER_UNIT_INDEX) != NONE)
			return *(long *)(player + SOUND_HALO2_PLAYER_UNIT_INDEX);
	}
	game_engine_items_halo2_statistics(&placements, &matching, &with_objects, by_type, &location_index, &unit_index);
	return unit_index;
}

/* K sound_listeners_update @retail 0x127400: the first local player's ears
at its view. (Ours until the cameras come over: the view is the player's
unit, at its place facing its way, else the scenario's first starting
location; K's seat blend and fog test come with the units and cameras. The
driver's listener stays at the origin: positions are relative) */
void sound_halo2_listeners_update(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct sound_halo2_listener *listener = &sound_halo2_system.listeners[0];
	long unit_index;
	real_point3d position;
	real_vector3d forward, up, velocity;
	boolean found = FALSE;

	if (!game || !game->is_running)
		return;
	up.i = 0.0f;
	up.j = 0.0f;
	up.k = 1.0f;
	velocity.i = velocity.j = velocity.k = 0.0f;
	unit_index = sound_halo2_listener_unit();
	if (unit_index != NONE)
	{
		struct object_halo2 *unit = object_halo2_get(unit_index);

		if (unit)
		{
			position = unit->position;
			forward = unit->forward;
			velocity = unit->linear_velocity;
			found = TRUE;
		}
	}
	if (!found)
	{
		struct scenario_halo2 *scenario = scenario_halo2_get();
		struct scenario_starting_location_halo2 *start = scenario ?
			TAG_BLOCK_HALO2_GET(&scenario->starting_locations, 0, struct scenario_starting_location_halo2) : NULL;

		if (start)
		{
			position = start->position;
			forward.i = (real)cos(start->yaw);
			forward.j = (real)sin(start->yaw);
			forward.k = 0.0f;
			found = TRUE;
		}
	}
	if (!found)
	{
		listener->active = FALSE;
		listener->leaf_index = NONE;
		listener->cluster_index = NONE;
		return;
	}
	sound_halo2_normalize(&forward);
	listener->left = sound_halo2_cross(&up, &forward);
	sound_halo2_normalize(&listener->left);
	listener->up = sound_halo2_cross(&forward, &listener->left);
	listener->forward = forward;
	listener->position = position;
	/* K world_vector_to_listener: the velocity in the listener's frame */
	listener->velocity.i = velocity.i * forward.i + velocity.j * forward.j + velocity.k * forward.k;
	listener->velocity.j = velocity.i * listener->left.i + velocity.j * listener->left.j + velocity.k * listener->left.k;
	listener->velocity.k = velocity.i * listener->up.i + velocity.j * listener->up.j + velocity.k * listener->up.k;
	listener->active = TRUE;
	object_halo2_location_for_point(&position, &listener->leaf_index, &listener->cluster_index);
}

/* K sound_source_get_listener_distance @retail 0x127e20: squared for a
world sound (a column's horizontal, FLT_MAX outside its height), plain for
a listener's own, 0 without a position */
static real sound_halo2_listener_distance(
	long listener_index,
	struct sound_halo2_location const *source)
{
	struct sound_halo2_listener const *listener;

	switch (source->spatialization)
	{
	case _sound_halo2_spatialization_none:
		return 0.0f;
	case _sound_halo2_spatialization_in_world:
	{
		real dx, dy, dz;

		if (listener_index < 0 || listener_index >= SOUND_HALO2_LISTENER_COUNT)
			return FLT_MAX;
		listener = &sound_halo2_system.listeners[listener_index];
		dz = listener->position.z - source->position.z;
		dx = listener->position.x - source->position.x;
		dy = listener->position.y - source->position.y;
		if (source->distance_mode == _sound_halo2_distance_from_column)
		{
			real clamped = 0.0f;

			if (!(0.0f > dz))
				clamped = dz > source->height ? source->height : dz;
			return clamped == dz ? dx * dx + dy * dy : FLT_MAX;
		}
		return dz * dz + dy * dy + dx * dx;
	}
	}
	return (real)sqrt(source->position.x * source->position.x + source->position.y * source->position.y +
		source->position.z * source->position.z);
}

/* K sound_source_find_listener @retail 0x127d00: a world sound's nearest
active listener within its maximum distance (forced audibility or the extra
plain output skip the range and fall back to the first player); any other
the first player at no distance. (K's reachability through the portals
comes with the obstruction) */
long sound_halo2_source_find_listener(
	struct sound_halo2_location const *source,
	real maximum_distance,
	real *distance)
{
	long listener_index = NONE;
	real listener_distance;

	if (source->spatialization != _sound_halo2_spatialization_in_world)
	{
		listener_index = sound_halo2_local_player_first_index();
		listener_distance = 0.0f;
	}
	else
	{
		real nearest = FLT_MAX;
		long i;

		for (i = 0; i < SOUND_HALO2_LISTENER_COUNT; i++)
		{
			if (sound_halo2_system.listeners[i].active)
			{
				real squared = sound_halo2_listener_distance(i, source);

				if (nearest > squared)
				{
					listener_index = i;
					nearest = squared;
				}
			}
		}
		listener_distance = (real)sqrt(nearest);
		if (!(source->flags & (1 << _sound_location_halo2_forces_audibility_bit)) &&
			!(source->flags & (1 << _sound_location_halo2_adds_nonspatial_output_bit)))
		{
			if (nearest > maximum_distance * maximum_distance)
			{
				listener_index = NONE;
				listener_distance = FLT_MAX;
			}
		}
		else if (listener_index == NONE)
			listener_index = sound_halo2_local_player_first_index();
	}
	if (distance)
		*distance = listener_distance;
	return listener_index;
}

/* ---------- private code: the playbacks */

struct sound_halo2_playback *sound_halo2_playback_get(
	long sound_index)
{
	struct sound_halo2_playback *sound;

	if (sound_index == NONE || (sound_index & 0xFFFF) >= SOUND_HALO2_MAXIMUM_SOURCES)
		return NULL;
	sound = &sound_halo2_system.sources[sound_index & 0xFFFF];
	return sound->salt && sound->salt == (short)((unsigned long)sound_index >> 16) ? sound : NULL;
}

/* K record_pool_allocate on g_sound_sources: the first free record,
cleared, its index salted */
long sound_halo2_playback_allocate(
	void)
{
	long i;

	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		struct sound_halo2_playback *sound = &sound_halo2_system.sources[i];

		if (!sound->salt)
		{
			memset(sound, 0, sizeof(*sound));
			if (++sound_halo2_system.next_salt <= 0)
				sound_halo2_system.next_salt = 1;
			sound->salt = sound_halo2_system.next_salt;
			sound->voice_index = NONE;
			sound->object_index = NONE;
			sound->looping_sound_index = NONE;
			sound->track_index = NONE;
			sound->impulse_slot = NONE;
			sound->rate_limit_stage_index = NONE;
			return ((long)(unsigned short)sound->salt << 16) | i;
		}
	}
	return NONE;
}

/* K sound_playback_set_chunk @retail 0x1286b0 */
void sound_halo2_playback_set_chunk(
	long sound_index,
	long definition_index,
	short pitch_range_index,
	short permutation_index,
	short chunk_index)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);

	if (!sound)
		return;
	sound->definition_index = definition_index;
	sound->pitch_range_index = (char)pitch_range_index;
	sound->permutation_index = (char)permutation_index;
	sound->chunk_index = chunk_index;
}

/* the playback's selected chunk (NULL: an MCC sound's, or none) */
static struct sound_chunk_halo2 *sound_halo2_playback_chunk(
	struct sound_halo2_playback const *sound,
	struct sound_permutation_halo2 **permutation_result)
{
	struct sound_definition_halo2 *definition;
	struct sound_pitch_range_halo2 *range;
	struct sound_permutation_halo2 *permutation;

	if (permutation_result)
		*permutation_result = NULL;
	if (sound_mcc_halo2_active() || !(definition = sound_halo2_definition(sound->definition_index)))
		return NULL;
	range = sound_halo2_pitch_range(definition, sound->pitch_range_index);
	permutation = sound_halo2_permutation(range, sound->permutation_index);
	if (permutation_result)
		*permutation_result = permutation;
	return sound_halo2_chunk(permutation, sound->chunk_index);
}

/* K sound_playback_request_chunk @retail 0x125e60: the selected chunk
asked of the cache; TRUE once its read has finished. (An MCC sound decodes
its whole permutation when its voice starts: always ready) */
boolean sound_halo2_playback_request_chunk(
	struct sound_halo2_playback *sound)
{
	struct sound_chunk_halo2 *chunk;

	if (sound_mcc_halo2_active())
		return TRUE;
	/* (a WMA sound's chunks are whole ASF files, decoded as the voice
	starts, sound_wma_halo2.c: none waits in the cache) */
	if (sound_halo2_channel_type(sound->definition_index) == _sound_channel_type_halo2_wma)
		return TRUE;
	chunk = sound_halo2_playback_chunk(sound, NULL);
	if (!chunk)
		return FALSE;
	return (sound_cache_halo2_chunk_acquire_page(sound->definition_index, chunk, _sound_cache_halo2_load_flag) &
		_sound_cache_halo2_read_finished_flag) != 0;
}

static void sound_halo2_voice_free(short voice_index);

/* K sound_playback_delete @retail 0x127390 and sound_playback_stop
@retail 0x127320: the voice freed, the source told (ours: the impulse's
slot, K sound_impulse_slot_release_on_completion, and the loop's track) */
void sound_halo2_playback_stop(
	long sound_index,
	long reason)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);
	long i;

	if (!sound)
		return;
	if (sound->voice_index != NONE)
	{
		sound_halo2_voice_free(sound->voice_index);
		sound->voice_index = NONE;
	}
	if (reason >= 0 && reason < SOUND_HALO2_STOP_REASON_COUNT)
		sound_halo2_system.stops[reason]++;
	if (sound->looping_sound_index != NONE)
		looping_sounds_halo2_sound_stopped(sound_index);
	if (sound->impulse_slot != NONE)
		sound_halo2_impulse_sound_stopped(sound_index);
	/* K game_event_sound_on_stop @retail 0x23f120, the event callbacks' stop */
	if (sound->event_queue)
		game_event_sounds_halo2_on_stop(sound_index);
	for (i = 0; i < SOUND_HALO2_VOICE_COUNT; i++)
	{
		if (sound_halo2_system.voices[i].sound_index == sound_index)
			sound_halo2_voice_free((short)i);
	}
	memset(sound, 0, sizeof(*sound));
}

/* K sound_curve_get_gain's interpolations: decibels from lower to upper,
even in linear gain or by its square root */
static real sound_halo2_fade_interpolate(
	short curve,
	real lower_decibels,
	real upper_decibels,
	real progress)
{
	real lower = sound_halo2_decibels_to_gain(lower_decibels);
	real upper = sound_halo2_decibels_to_gain(upper_decibels);
	real fraction = progress < 0.0f ? 0.0f : progress > 1.0f ? 1.0f : progress;

	if (curve == _sound_halo2_fade_square_root)
		fraction = upper > lower ? (real)sqrt(fraction) : 1.0f - (real)sqrt(1.0f - fraction);
	return sound_halo2_gain_to_decibels((upper - lower) * fraction + lower);
}

/* K sound_curve_get_gain @retail 0x12a6d0: a positive duration fades in
from silence, a negative one out from full */
static real sound_halo2_curve_gain(
	short curve,
	real elapsed,
	real duration)
{
	real progress = (real)fabs(elapsed / duration);

	progress = progress < 0.0f ? 0.0f : progress > 1.0f ? 1.0f : progress;
	if (0.0f > duration)
		progress = 1.0f - progress;
	return sound_halo2_fade_interpolate(curve, SOUND_HALO2_SILENCE_DB, 0.0f, progress);
}

/* K sound_playback_get_fade_gain @retail 0x12a810: 0 without a fade; a
fade's NONE end becomes now on first use; a later end fades in to full, a
later start out from the saved gain to silence */
static real sound_halo2_playback_fade_gain(
	struct sound_halo2_playback *sound)
{
	long start, end, latest;
	real progress, lower, upper;

	if (!(sound->flags & (1 << _sound_playback_halo2_fading_bit)))
		return 0.0f;
	if (sound->fade_start_time == NONE || sound->fade_end_time == NONE)
	{
		sound->fade_start_time += sound_halo2_system.clock_milliseconds + 1;
		sound->fade_end_time += sound_halo2_system.clock_milliseconds + 1;
	}
	start = sound->fade_start_time;
	end = sound->fade_end_time;
	latest = start > end ? start : end;
	progress = sound_halo2_inverse_lerp_clamped((real)(start - latest), (real)(end - latest),
		(real)(sound_halo2_system.clock_milliseconds - latest), start < end);
	lower = start < end ? sound->fade_gain : SOUND_HALO2_SILENCE_DB;
	upper = start >= end ? sound->fade_gain : 0.0f;
	return sound_halo2_decibels_pin(sound_halo2_fade_interpolate(sound->fade_curve, lower, upper, progress));
}

/* K sound_playback_fade_out @retail 0x126360: a one-shot out over 301 ms */
void sound_halo2_playback_fade_out(
	long sound_index)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);

	if (!sound || sound->state != _sound_halo2_plays_once)
		return;
	sound->fade_gain = sound_halo2_playback_fade_gain(sound);
	sound->fade_curve = _sound_halo2_fade_linear;
	sound->fade_start_time = SOUND_HALO2_FADE_OUT_MILLISECONDS;
	sound->fade_end_time = NONE;
	sound->flags |= 1 << _sound_playback_halo2_fading_bit;
}

/* K sound_playbacks_crossfade @retail 0x126df0 */
void sound_halo2_playbacks_crossfade(
	short curve,
	long fade_in_index,
	long fade_out_index,
	real duration)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(fade_in_index);

	if (sound)
	{
		sound->fade_gain = (sound->flags & (1 << _sound_playback_halo2_fading_bit)) ? sound_halo2_playback_fade_gain(sound) :
			SOUND_HALO2_SILENCE_DB;
		sound->fade_curve = curve;
		sound->fade_start_time = NONE;
		sound->fade_end_time = (long)(duration * SOUND_HALO2_MILLISECONDS_PER_SECOND);
		sound->flags |= 1 << _sound_playback_halo2_fading_bit;
	}
	sound = sound_halo2_playback_get(fade_out_index);
	if (sound)
	{
		sound->fade_gain = sound_halo2_playback_fade_gain(sound);
		sound->fade_curve = curve;
		sound->fade_start_time = (long)(duration * SOUND_HALO2_MILLISECONDS_PER_SECOND);
		sound->fade_end_time = NONE;
		sound->flags |= 1 << _sound_playback_halo2_fading_bit;
	}
}

/* K sound_can_be_heard @retail 0x126c30: the system up, the sound playable,
its random skip passed, a listener found and its estimated loudness above
silence (forced audibility or the extra plain output skip that) */
static boolean sound_halo2_can_be_heard(
	struct sound_halo2_play_state const *state,
	long definition_index,
	long *listener_index,
	long *reason)
{
	struct sound_halo2_location const *location = &state->location;
	struct sound_playback_parameters_halo2 *parameters = sound_halo2_parameters_of(definition_index);
	struct sound_playback_bounds_halo2 *bounds = sound_halo2_bounds_of(definition_index);
	real skip_roll, skip_chance, distance, loudness;
	boolean forced;

	*reason = _sound_halo2_start_failure_unavailable;
	if (!sound_halo2_system_available() || sound_halo2_channel_type(definition_index) == NONE)
		return FALSE;
	*reason = _sound_halo2_start_failure_skipped;
	skip_roll = sound_halo2_random_real(&sound_halo2_system.seed);
	skip_chance = parameters ? parameters->skip_fraction_lower +
		(parameters->skip_fraction_upper - parameters->skip_fraction_lower) * location->scale : 0.0f;
	if (!(skip_roll > skip_chance * (bounds ? bounds->skip_fraction_scale : 1.0f)))
		return FALSE;
	*reason = _sound_halo2_start_failure_inaudible;
	if (!sound_halo2_definition_can_play(definition_index))
		return FALSE;
	distance = sound_halo2_maximum_distance(location, definition_index);
	*listener_index = sound_halo2_source_find_listener(location, distance, &distance);
	if (*listener_index == NONE)
		return FALSE;
	loudness = (bounds ? sound_halo2_real_from_bits(bounds->gain_base) : 0.0f) +
		(sound_halo2_gain_to_decibels(sound_halo2_distance_gain(definition_index, location, distance)) +
		sound_halo2_definition_gain(definition_index, location->gain, location->scale));
	forced = (location->flags & (1 << _sound_location_halo2_adds_nonspatial_output_bit)) ||
		(location->flags & (1 << _sound_location_halo2_forces_audibility_bit));
		if (!forced && !(loudness > SOUND_HALO2_SILENCE_DB))
		return FALSE;
	*reason = _sound_halo2_start_failure_none;
	return TRUE;
}

/* K sound_playback_new @retail 0x126000: the playing sound, its pitch and
gain drawn, its range by the rate limit's stage or the pitch and its
permutation by the range's history, its arrival delayed by its distance
(sound takes 8.96 ms a unit; under 100 ms is none) */
static long sound_halo2_playback_new(
	long definition_index,
	long listener_index,
	struct sound_halo2_play_state const *state,
	long rate_limit_stage)
{
	real gain = ((state->flags & _sound_halo2_play_state_has_gain_flag) ? state->gain : 0.0f) +
		sound_halo2_random_gain(definition_index);
	real decibels = gain + sound_halo2_definition_gain(definition_index, state->location.gain, state->location.scale);
	struct sound_halo2_playback *sound;
	long sound_index, delay;

	if (!(decibels > SOUND_HALO2_SILENCE_DB))
		return NONE;
	sound_index = sound_halo2_playback_allocate();
	if (sound_index == NONE)
		return NONE;
	sound = sound_halo2_playback_get(sound_index);
	delay = (long)(sqrt(sound_halo2_listener_distance(listener_index, &state->location)) * SOUND_HALO2_MILLISECONDS_PER_UNIT);
	sound->state = _sound_halo2_plays_once;
	sound->sound_flags = state->sound_flags;
	sound->listener_index = (char)listener_index;
	sound->pitch = sound_halo2_random_pitch(definition_index, &sound_halo2_system.seed);
	sound->gain = gain;
	sound->flags = (state->flags & _sound_halo2_play_state_has_flags_flag) ? state->playback_flags : 0;
	sound->object_index = (state->flags & _sound_halo2_play_state_has_object_flag) ? state->object_index : NONE;
	sound->location = state->location;
	if (sound_halo2_definition_flags(definition_index) & (1 << _sound_definition_halo2_ambient_bit))
		sound->location.flags |= 1 << _sound_location_halo2_is_ambient_bit;
	sound->impulse_slot = state->impulse_slot;
	sound->event_queue = state->event_queue;
	if (state->flags & _sound_halo2_play_state_has_permutation_flag)
		sound_halo2_playback_set_chunk(sound_index, definition_index, state->pitch_range_index, state->permutation_index, 0);
	else
	{
		struct sound_definition_halo2 *definition = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(definition_index);
		short pitch_range_index;

		if (rate_limit_stage != NONE)
			pitch_range_index = sound_halo2_rate_limit_pitch_range(rate_limit_stage, definition_index);
		else
		{
			struct sound_playback_parameters_halo2 *parameters = sound_halo2_parameters_of(definition_index);
			real lower = parameters ? (real)parameters->pitch.lower : 0.0f;
			real upper = parameters ? (real)parameters->pitch.upper : 0.0f;

			pitch_range_index = sound_halo2_choose_pitch_range(definition, NONE, (upper - lower) * state->location.scale +
				sound->pitch + lower);
		}
		if (pitch_range_index == NONE)
			pitch_range_index = 0;
		sound_halo2_playback_set_chunk(sound_index, definition_index, pitch_range_index,
			sound_halo2_pitch_range_next_permutation(definition_index, pitch_range_index), 0);
	}
	sound->rate_limit_stage_index = (char)rate_limit_stage;
	sound->fade_end_time = 0;
	sound->fade_start_time = 0;
	if (delay > SOUND_HALO2_LONGEST_IGNORED_DELAY &&
		!(sound->location.flags & (1 << _sound_location_halo2_forces_audibility_bit)) &&
		!(sound->location.flags & (1 << _sound_location_halo2_adds_nonspatial_output_bit)))
	{
		sound->start_time = sound_halo2_system.clock_milliseconds + delay;
		sound->flags |= 1 << _sound_playback_halo2_has_distance_delay_bit;
	}
	else
		sound->start_time = sound_halo2_system.clock_milliseconds;
	sound_halo2_playback_request_chunk(sound);
	return sound_index;
}

/* K sound_playback_start @retail 0x125f70 */
long sound_halo2_playback_start(
	long definition_index,
	struct sound_halo2_play_state const *request,
	long *reason)
{
	long listener_index = NONE, stage_index, result = NONE, failure = _sound_halo2_start_failure_unavailable;

	if (sound_halo2_system_available() && sound_halo2_can_be_heard(request, definition_index, &listener_index, &failure))
	{
		if (sound_halo2_rate_limited(definition_index, &stage_index))
		{
			failure = _sound_halo2_start_failure_rate_limited;
			sound_halo2_system.rate_limited++;
		}
		else
		{
			result = sound_halo2_playback_new(definition_index, listener_index, request, stage_index);
			if (result == NONE)
				failure = _sound_halo2_start_failure_not_created;
		}
	}
	if (result != NONE)
		sound_halo2_system.starts++;
	else if (failure >= 0 && failure < SOUND_HALO2_START_FAILURE_COUNT)
		sound_halo2_system.start_failures[failure]++;
	if (reason)
		*reason = failure;
	return result;
}

/* ---------- private code: the voices */

/* K sound_voice_free @retail 0x12a5d0: the stream flushed and gone, the
chunks given back */
static void sound_halo2_voice_free(
	short voice_index)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
	unsigned char channel_type = voice->channel_type;

	sound_halo2_stream_dispose(&voice->stream);
	if (voice->pcm.samples)
		free(voice->pcm.samples);
	memset(voice, 0, sizeof(*voice));
	voice->sound_index = NONE;
	voice->channel_type = channel_type;
	voice->pcm_permutation = NONE;
}

/* K sound_voice_ensure_channel @retail 0x1295e0: (ours) the voice's stream
made for its sound: its channels and rate, in the sound's format, 3D for a
positioned sound */
static boolean sound_halo2_voice_ensure_channel(
	short voice_index)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
	struct sound_halo2_playback *sound = sound_halo2_playback_get(voice->sound_index);
	boolean positional;

	if (voice->stream.stream)
		return TRUE;
	if (!sound || !sound_halo2_system.direct_sound)
		return FALSE;
	if (sound_mcc_halo2_active())
	{
		struct sound_mcc_halo2_sound mcc_sound;

		if (!sound_mcc_halo2_sound(sound->definition_index, &mcc_sound) || !mcc_sound.kind)
			return FALSE;
		voice->source = _sound_halo2_source_mcc_pcm;
		voice->channels = mcc_sound.channels;
		voice->rate = mcc_sound.rate;
	}
	else
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(sound->definition_index);

		if (!definition)
			return FALSE;
		if (definition->type == _sound_channel_type_halo2_wma)
		{
			/* (a WMA sound: its permutation decoded to PCM, as an MCC sound's) */
			voice->source = _sound_halo2_source_mcc_pcm;
			if (!sound_wma_halo2_format(sound->definition_index, sound->pitch_range_index, sound->permutation_index,
				&voice->channels, &voice->rate))
				return FALSE;
		}
		else
		{
			voice->source = _sound_halo2_source_xbox_adpcm;
			voice->channels = sound_halo2_channel_count(definition);
			voice->rate = sound_halo2_sample_rate(definition->sample_rate_index);
		}
	}
	positional = (sound->sound_flags & _sound_halo2_flag_positional) != 0;
	if (!sound_halo2_stream_create(&voice->stream, voice->source, voice->channels, voice->rate, positional))
		return FALSE;
	voice->pcm_permutation = NONE;
	if (positional)
	{
		real minimum = sound_halo2_minimum_distance(&sound->location, sound->definition_index);

		IDirectSoundStream_SetMode(voice->stream.stream, DS3DMODE_HEADRELATIVE, DS3D_IMMEDIATE);
		IDirectSoundStream_SetMinDistance(voice->stream.stream, minimum > SOUND_HALO2_MINIMUM_SOUND_DISTANCE ? minimum :
			SOUND_HALO2_MINIMUM_SOUND_DISTANCE, DS3D_IMMEDIATE);
		IDirectSoundStream_SetMaxDistance(voice->stream.stream, FLT_MAX, DS3D_IMMEDIATE);
	}
	sound_halo2_system.voices_bound++;
	return TRUE;
}

/* K sound_voice_queue_chunk @retail 0x129f20: the chunk locked and given
to the stream */
static boolean sound_halo2_voice_queue_chunk(
	short voice_index,
	struct sound_halo2_playback *sound)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
	struct sound_chunk_halo2 *chunk;
	unsigned long result;

	if (voice->source == _sound_halo2_source_mcc_pcm)
		return TRUE;
	chunk = sound_halo2_playback_chunk(sound, NULL);
	if (!chunk || voice->stream.chunk_count >= SOUND_HALO2_STREAM_CHUNKS)
		return FALSE;
	result = sound_cache_halo2_chunk_acquire_page(sound->definition_index, chunk,
		_sound_cache_halo2_load_flag | _sound_cache_halo2_lock_flag);
	if (!(result & _sound_cache_halo2_locked_flag))
		return FALSE;
	if (!(result & _sound_cache_halo2_read_finished_flag) || !sound_halo2_stream_add_chunk(&voice->stream, chunk))
	{
		sound_cache_halo2_chunk_unlock(chunk);
		return FALSE;
	}
	if (voice->stream.chunk_count == 1)
		voice->playback_time = 0.0f;
	return TRUE;
}

/* (ours) an MCC voice fed: the device's finished packets counted, then
packets of the decoded permutation while it holds fewer than four; a new
permutation decoded when the playback selects one */
static void sound_halo2_voice_feed_pcm(
	short voice_index,
	struct sound_halo2_playback *sound)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
	struct sound_halo2_stream *stream = &voice->stream;
	long completed = __atomic_load_n(&stream->completed, __ATOMIC_ACQUIRE);

	sound_halo2_system.chunks_finished += completed - stream->completed_taken;
	stream->completed_taken = completed;
	while (voice->pcm_packets - completed < SOUND_HALO2_PCM_PACKETS_HELD)
	{
		XMEDIAPACKET packet;
		DWORD status;
		unsigned long frames;

		if (voice->pcm_permutation == NONE || voice->pcm_position >= voice->pcm.frames)
		{
			struct sound_mcc_halo2_range range;

			/* the permutation's end: the playback's next (a loop's), or the
			stream left to drain */
			if (voice->pcm_permutation != NONE)
			{
				if (!(sound->transition_pending_mcc))
				{
					sound->flags |= 1 << _sound_playback_halo2_stop_requested_bit;
					return;
				}
				sound->transition_pending_mcc = FALSE;
			}
			if (voice->pcm.samples)
				free(voice->pcm.samples);
			memset(&voice->pcm, 0, sizeof(voice->pcm));
			voice->pcm_position = 0;
			if (!sound_mcc_halo2_active() ? !sound_wma_halo2_permutation_decode(sound->definition_index, sound->pitch_range_index,
					sound->permutation_index, &voice->pcm) :
				!sound_mcc_halo2_range(sound->definition_index, sound->pitch_range_index, &range) ||
				!sound_mcc_halo2_permutation_decode(sound->definition_index, range.first_permutation + sound->permutation_index,
					&voice->pcm))
			{
				sound->flags |= 1 << _sound_playback_halo2_stop_requested_bit;
				return;
			}
			voice->pcm_permutation = sound->permutation_index;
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

/* whether the voice's stream has played everything it was given (K
SOUND_CHANNEL_IS_STOPPED) */
static boolean sound_halo2_voice_stopped(
	struct sound_halo2_voice const *voice)
{
	if (!voice->stream.stream)
		return TRUE;
	if (voice->source == _sound_halo2_source_mcc_pcm)
		return voice->pcm_packets <= __atomic_load_n(&voice->stream.completed, __ATOMIC_ACQUIRE);
	return voice->stream.chunk_count == 0;
}

/* K sound_voice_update_chunks @retail 0x12a450: the chunks the device gave
back taken off, the play time advanced */
static void sound_halo2_voice_update_chunks(
	short voice_index)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];

	if (voice->sound_index == NONE || !voice->stream.stream || voice->source == _sound_halo2_source_mcc_pcm)
		return;
	sound_halo2_stream_take_completions(&voice->stream);
	if (voice->stream.chunk_count > 0)
		voice->playback_time += sound_halo2_system.elapsed_time;
}

void sound_halo2_voices_update_chunks(
	void)
{
	short i;

	for (i = 0; i < sound_halo2_system.playback_voice_count; i++)
		sound_halo2_voice_update_chunks(i);
}

/* K sound_definition_priority: the class's */
static short sound_halo2_priority(
	long definition_index)
{
	struct sound_class_halo2 *sound_class = sound_halo2_class_of(definition_index);

	return sound_class ? sound_class->priority : 0;
}

/* K sound_playback_outranks @retail 0x128b90: a higher class priority,
then a later rate limit stage of the same sound, then the nearer */
static boolean sound_halo2_playback_outranks(
	long other_index,
	long sound_index,
	real other_distance)
{
	struct sound_halo2_playback *other = sound_halo2_playback_get(other_index);
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);
	short other_priority, priority;

	if (!other || !sound)
		return FALSE;
	other_priority = sound_halo2_priority(other->definition_index);
	priority = sound_halo2_priority(sound->definition_index);
	if (other_priority != priority)
		return other_priority > priority;
	if (other->definition_index == sound->definition_index)
	{
		if (other->rate_limit_stage_index != sound->rate_limit_stage_index)
			return other->rate_limit_stage_index > sound->rate_limit_stage_index;
	}
	return sound_halo2_listener_distance(sound->listener_index, &sound->location) > other_distance;
}

/* K sound_voice_find @retail 0x128920: the first free voice of the sound's
channel type, else one whose sound it outranks (the lowest of them) */
static short sound_halo2_voice_find(
	long sound_index,
	long *reason)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);
	long channel_type = sound ? sound_halo2_channel_type(sound->definition_index) : NONE;
	short candidate_voice_index = NONE;
	long candidate_sound_index = NONE;
	real candidate_distance = 0.0f;
	real distance;
	short i;

	*reason = _sound_halo2_stop_none;
	if (!sound)
		return NONE;
	distance = sound_halo2_listener_distance(sound->listener_index, &sound->location);
	for (i = 0; i < sound_halo2_system.playback_voice_count; i++)
	{
		struct sound_halo2_voice *voice = &sound_halo2_system.voices[i];

		if (voice->channel_type != channel_type)
			continue;
		if (voice->sound_index == NONE)
			return i;
		if (sound_halo2_playback_outranks(sound_index, voice->sound_index, distance) &&
			(candidate_voice_index == NONE || sound_halo2_playback_outranks(candidate_sound_index, voice->sound_index, candidate_distance)))
		{
			struct sound_halo2_playback *other = sound_halo2_playback_get(voice->sound_index);

			*reason = _sound_halo2_stop_outranked;
			candidate_sound_index = voice->sound_index;
			candidate_voice_index = i;
			candidate_distance = other ? sound_halo2_listener_distance(other->listener_index, &other->location) : 0.0f;
		}
	}
	return candidate_voice_index;
}

/* K sound_playback_count_matching_voices @retail 0x128500: the other
voices of the same sound, and of them those on the same object */
static void sound_halo2_count_matching_voices(
	long sound_index,
	struct sound_halo2_voice_counts *counts)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);
	struct sound_class_halo2 *sound_class = sound ? sound_halo2_class_of(sound->definition_index) : NULL;
	long channel_type = sound ? sound_halo2_channel_type(sound->definition_index) : NONE;
	short i;

	counts->definition.started_this_tick = FALSE;
	counts->definition.count = 0;
	counts->source.count = 0;
	counts->definition.limit = sound_class ? sound_class->definition_voice_limit : SOUND_HALO2_DEFAULT_VOICE_LIMIT;
	counts->source.limit = sound_class ? sound_class->source_voice_limit : SOUND_HALO2_DEFAULT_VOICE_LIMIT;
	if (!sound)
		return;
	for (i = 0; i < sound_halo2_system.playback_voice_count; i++)
	{
		struct sound_halo2_voice *voice = &sound_halo2_system.voices[i];
		struct sound_halo2_playback *other;

		if (voice->sound_index == NONE || voice->sound_index == sound_index ||
			!(other = sound_halo2_playback_get(voice->sound_index)))
			continue;
		if (voice->channel_type != channel_type || other->definition_index != sound->definition_index)
			continue;
		counts->definition.voice_indices[counts->definition.count++] = i;
		if (sound->object_index != NONE && other->object_index == sound->object_index)
		{
			counts->source.voice_indices[counts->source.count++] = i;
			if (sound_halo2_system.clock_milliseconds == other->start_time)
				counts->definition.started_this_tick = TRUE;
		}
	}
}

/* K sound_playback_choose_preempted_voice @retail 0x128a60: the oldest
past the class's preemption time, or one at an earlier rate limit stage */
static short sound_halo2_choose_preempted_voice(
	long sound_index,
	short voice_count,
	short const *voice_indices)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);
	struct sound_class_halo2 *sound_class = sound ? sound_halo2_class_of(sound->definition_index) : NULL;
	long preemption_time = sound_class ? sound_class->preemption_time : 0;
	long best_age = 0;
	short best = NONE;
	short i;

	if (!sound)
		return NONE;
	for (i = 0; i < voice_count; i++)
	{
		short voice_index = voice_indices[i];
		struct sound_halo2_playback *other = sound_halo2_playback_get(sound_halo2_system.voices[voice_index].sound_index);
		long age;

		if (!other)
			continue;
		age = sound_halo2_system.clock_milliseconds - other->start_time;
		if ((age >= preemption_time && age > best_age) || sound->rate_limit_stage_index > other->rate_limit_stage_index)
		{
			best = voice_index;
			best_age = age;
		}
	}
	return best;
}

/* K sound_voice_acquire @retail 0x128700: the voice the sound has, or one
its class's limits allow (a class that shares its object's voice takes the
object's). (K's same-source callback between weapons' holders comes with
the objects' sounds) */
static short sound_halo2_voice_acquire(
	long sound_index,
	long *reason)
{
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);
	struct sound_class_halo2 *sound_class;
	struct sound_halo2_voice_counts counts;

	*reason = _sound_halo2_stop_none;
	if (!sound)
		return NONE;
	if (sound->voice_index != NONE)
		return sound->voice_index;
	sound_class = sound_halo2_class_of(sound->definition_index);
	if (sound_class && (sound_class->flags & (1 << _sound_class_halo2_shares_object_voice_bit)) && sound->object_index != NONE)
	{
		long channel_type = sound_halo2_channel_type(sound->definition_index);
		long taken_sound_index = NONE;
		short voice_index = NONE;
		short i;

		for (i = 0; i < sound_halo2_system.playback_voice_count; i++)
		{
			struct sound_halo2_voice *voice = &sound_halo2_system.voices[i];
			struct sound_halo2_playback *other = sound_halo2_playback_get(voice->sound_index);
			struct sound_class_halo2 *other_class;

			if (!other || other->object_index != sound->object_index)
				continue;
			other_class = sound_halo2_class_of(other->definition_index);
			if (!other_class || !(other_class->flags & (1 << _sound_class_halo2_shares_object_voice_bit)))
				continue;
			if (voice->channel_type == channel_type)
			{
				sound->location.spatialization = other->location.spatialization;
				*reason = _sound_halo2_stop_replaced_on_object;
				voice_index = i;
				break;
			}
			taken_sound_index = voice->sound_index;
		}
		if (voice_index == NONE)
			voice_index = sound_halo2_voice_find(sound_index, reason);
		if (voice_index != NONE && taken_sound_index != NONE)
			sound_halo2_playback_stop(taken_sound_index, _sound_halo2_stop_replaced_on_object);
		return voice_index;
	}
	sound_halo2_count_matching_voices(sound_index, &counts);
	if (counts.definition.started_this_tick)
	{
		*reason = _sound_halo2_stop_source_voice_limit;
		return NONE;
	}
	if (counts.source.count >= counts.source.limit)
	{
		*reason = _sound_halo2_stop_source_voice_limit;
		return sound_halo2_choose_preempted_voice(sound_index, counts.source.count, counts.source.voice_indices);
	}
	if (counts.definition.count >= counts.definition.limit)
	{
		*reason = _sound_halo2_stop_definition_voice_limit;
		return sound_halo2_choose_preempted_voice(sound_index, counts.definition.count, counts.definition.voice_indices);
	}
	return sound_halo2_voice_find(sound_index, reason);
}

/* ---------- private code: the output */

/* K sound_voice_spatialize @retail 0x129aa0: the plain and positioned
outputs and their gains; a crossfade of a second when they change. (A
sound's facing comes with the objects' markers: none here) */
static void sound_halo2_voice_spatialize(
	short voice_index,
	real *gain,
	struct sound_halo2_spatialization *spatialization)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
	struct sound_halo2_playback *sound = sound_halo2_playback_get(voice->sound_index);
	long current_time = sound_halo2_system.clock_milliseconds;
	real_vector3d direction;

	voice->previous_output_flags = voice->output_flags;
	voice->output_flags = 0;
	direction.i = direction.j = direction.k = 0.0f;
	switch (sound->location.spatialization)
	{
	case _sound_halo2_spatialization_in_world:
	case _sound_halo2_spatialization_relative_to_listener:
	{
		real_vector3d relative;

		if (sound->location.spatialization == _sound_halo2_spatialization_in_world)
		{
			struct sound_halo2_listener *listener = &sound_halo2_system.listeners[sound->listener_index];
			real dx = sound->location.position.x - listener->position.x;
			real dy = sound->location.position.y - listener->position.y;
			real dz = sound->location.distance_mode == _sound_halo2_distance_from_column ? 0.0f :
				sound->location.position.z - listener->position.z;

			/* K matrix4x3_unapply_point: into the listener's frame */
			relative.i = dx * listener->forward.i + dy * listener->forward.j + dz * listener->forward.k;
			relative.j = dx * listener->left.i + dy * listener->left.j + dz * listener->left.k;
			relative.k = dx * listener->up.i + dy * listener->up.j + dz * listener->up.k;
		}
		else
		{
			relative.i = sound->location.position.x;
			relative.j = sound->location.position.y;
			relative.k = sound->location.position.z;
		}
		spatialization->position_gain = sound_halo2_position_gain(&sound->location, &relative, sound->definition_index, &direction);
		if (sound->sound_flags & _sound_halo2_flag_positional)
			voice->output_flags |= _sound_halo2_output_positional_flag;
		else
		{
			*gain += sound_halo2_gain_to_decibels(spatialization->position_gain);
			voice->output_flags |= _sound_halo2_output_plain_flag;
		}
		if (sound->location.flags & (1 << _sound_location_halo2_adds_nonspatial_output_bit))
			voice->output_flags |= _sound_halo2_output_plain_flag;
		spatialization->relative_position = relative;
		break;
	}
	default:
		voice->output_flags |= _sound_halo2_output_plain_flag;
		spatialization->position_gain = (sound->location.flags & (1 << _sound_location_halo2_forces_audibility_bit)) ? 0.0f : 1.0f;
		spatialization->relative_position.i = spatialization->relative_position.j = spatialization->relative_position.k = 0.0f;
		break;
	}
	if (!voice->previous_output_flags)
	{
		voice->crossfade_start_time = 0;
		spatialization->nonspatial_gain = (voice->output_flags & _sound_halo2_output_plain_flag) ? 0.0f : SOUND_HALO2_SILENCE_DB;
		spatialization->voice_gain = (voice->output_flags & _sound_halo2_output_positional_flag) ?
			sound_halo2_gain_to_decibels(spatialization->position_gain) : SOUND_HALO2_SILENCE_DB;
	}
	else
	{
		real fade_in_gain = 0.0f;
		real fade_out_gain = SOUND_HALO2_SILENCE_DB;

		if (voice->previous_output_flags != voice->output_flags)
		{
			long duration_minus_old_start = SOUND_HALO2_OUTPUT_CROSSFADE_MILLISECONDS - voice->crossfade_start_time;
			long offset = duration_minus_old_start - current_time;

			offset = offset < 0 ? 0 : offset > SOUND_HALO2_OUTPUT_CROSSFADE_MILLISECONDS ? SOUND_HALO2_OUTPUT_CROSSFADE_MILLISECONDS : offset;
			voice->crossfade_start_time = current_time - offset;
		}
		if (voice->crossfade_start_time > 0)
		{
			long elapsed = current_time - voice->crossfade_start_time;

			if (elapsed > SOUND_HALO2_OUTPUT_CROSSFADE_MILLISECONDS)
				voice->crossfade_start_time = 0;
			else
			{
				fade_in_gain = sound_halo2_curve_gain(_sound_halo2_fade_square_root, (real)elapsed, (real)SOUND_HALO2_OUTPUT_CROSSFADE_MILLISECONDS);
				fade_out_gain = sound_halo2_curve_gain(_sound_halo2_fade_square_root, (real)elapsed, -(real)SOUND_HALO2_OUTPUT_CROSSFADE_MILLISECONDS);
			}
		}
		voice->previous_output_flags = voice->output_flags;
		spatialization->nonspatial_gain = (voice->output_flags & _sound_halo2_output_plain_flag) ? fade_in_gain : fade_out_gain;
		spatialization->voice_gain = sound_halo2_gain_to_decibels(spatialization->position_gain) +
			((voice->output_flags & _sound_halo2_output_positional_flag) ? fade_in_gain : fade_out_gain);
	}
	spatialization->output_flags = voice->output_flags;
	if (sound->location.flags & (1 << _sound_location_halo2_adds_nonspatial_output_bit))
	{
		struct sound_class_halo2 *sound_class = sound_halo2_class_of(sound->definition_index);

		if (sound_class)
			spatialization->nonspatial_gain += sound_class->nonspatial_gain;
	}
}

/* (ours: K sound_driver_channel_prepare and channel_update on our
stream) the level, pitch and place. The two outputs share the one stream:
a positioned sound plays at its place at the louder of its positioned
and plain levels (their linear sum), a plain one unplaced */
static void sound_halo2_channel_update(
	short voice_index,
	real gain,
	real pitch,
	struct sound_halo2_spatialization const *spatialization)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
	IDirectSoundStream *stream = voice->stream.stream;
	real output, level;
	long millibels;

	if (!stream)
		return;
	if (spatialization->output_flags & _sound_halo2_output_positional_flag)
	{
		real sum = sound_halo2_decibels_to_gain(spatialization->voice_gain) +
			((spatialization->output_flags & _sound_halo2_output_plain_flag) ? sound_halo2_decibels_to_gain(spatialization->nonspatial_gain) : 0.0f);

		output = sound_halo2_gain_to_decibels(sum);
		/* K's frame (forward, left, up) to the mixer's head-relative one
		(right, up, ahead) */
		IDirectSoundStream_SetMode(stream, DS3DMODE_HEADRELATIVE, DS3D_IMMEDIATE);
		IDirectSoundStream_SetPosition(stream, -spatialization->relative_position.j, spatialization->relative_position.k,
			spatialization->relative_position.i, DS3D_IMMEDIATE);
	}
	else
	{
		output = spatialization->nonspatial_gain;
		if (voice->stream.positional)
			IDirectSoundStream_SetMode(stream, DS3DMODE_DISABLE, DS3D_IMMEDIATE);
	}
	level = sound_halo2_decibels_pin(gain) + output;
	millibels = (long)(level * 100.0f);
	if (level <= SOUND_HALO2_SILENCE_DB || millibels < SOUND_HALO2_DEVICE_SILENCE)
		millibels = SOUND_HALO2_DEVICE_SILENCE;
	IDirectSoundStream_SetVolume(stream, (LONG)millibels);
	/* the pitch in cents from the recorded rate */
	if (voice->rate > 0)
	{
		double frequency = (double)voice->rate * exp((double)pitch * SOUND_HALO2_CENTS_TO_EXPONENT);

		if (frequency < 1000.0)
			frequency = 1000.0;
		else if (frequency > 192000.0)
			frequency = 192000.0;
		IDirectSoundStream_SetFrequency(stream, (DWORD)frequency);
	}
}

/* the sound's pitch from its recorded pitch, in cents (K's pitch less its
range's natural pitch) */
static real sound_halo2_playback_pitch(
	struct sound_halo2_playback const *sound,
	real scale)
{
	struct sound_playback_parameters_halo2 *parameters = sound_halo2_parameters_of(sound->definition_index);
	struct sound_definition_halo2 *definition = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(sound->definition_index);
	struct sound_pitch_bounds_halo2 *bounds = definition ? sound_halo2_pitch_bounds(sound_halo2_pitch_range(definition,
		sound->pitch_range_index)) : NULL;
	real lower = parameters ? (real)parameters->pitch.lower : 0.0f;
	real upper = parameters ? (real)parameters->pitch.upper : 0.0f;

	return (upper - lower) * scale + sound->pitch + lower - (bounds ? (real)bounds->natural_pitch : 0.0f);
}

/* the gain of the playback's permutation, decibels */
static real sound_halo2_permutation_gain(
	struct sound_halo2_playback const *sound)
{
	struct sound_permutation_halo2 *permutation;

	sound_halo2_playback_chunk(sound, &permutation);
	return permutation ? (real)permutation->gain : 0.0f;
}

/* K sound_voice_update_one_shot @retail 0x128ca0 and looping_sound_feed_voice
@retail 0x21c400 (looping_sounds.cpp), the two feeds of a voice: its level
and pitch, then while the stream has room its next chunk, and at a
permutation's end the end (a one-shot's) or the loop's next permutation.
(K's sends, effects, impulses and Doppler come with the effects) */
static void sound_halo2_voice_feed(
	short voice_index,
	real output_gain,
	struct sound_halo2_spatialization const *spatialization)
{
	struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
	long sound_index = voice->sound_index;
	struct sound_halo2_playback *sound = sound_halo2_playback_get(sound_index);
	boolean looping = ((1 << sound->state) & SOUND_HALO2_LOOPING_STATE_MASK) != 0;
	real scale = looping ? looping_sounds_halo2_track_scale(sound_index) : sound->location.scale;
	real total_gain = sound_halo2_definition_gain(sound->definition_index,
		sound->location.gain + (sound->gain + output_gain + (looping ? looping_sounds_halo2_sound_gain(sound_index) : 0.0f)), scale);
	real pitch = sound_halo2_playback_pitch(sound, scale);

	if (!(sound->flags & (1 << _sound_playback_halo2_channel_initialized_bit)))
	{
		sound_halo2_channel_update(voice_index, total_gain + sound_halo2_permutation_gain(sound), pitch, spatialization);
		sound_halo2_voice_queue_chunk(voice_index, sound);
		sound->flags |= 1 << _sound_playback_halo2_channel_initialized_bit;
	}
	else
		sound_halo2_channel_update(voice_index, total_gain + sound_halo2_permutation_gain(sound), pitch, spatialization);
	if (voice->source == _sound_halo2_source_mcc_pcm)
	{
		/* (an MCC sound plays its permutation whole: a loop's next is
		chosen as the current one is given) */
		if (looping && sound->state != _sound_halo2_plays_loop_last_chunks && !sound->transition_pending_mcc &&
			voice->pcm_permutation != NONE && voice->pcm_position >= voice->pcm.frames)
			sound->transition_pending_mcc = looping_sounds_halo2_next_permutation(sound_index);
		sound_halo2_voice_feed_pcm(voice_index, sound);
		sound = sound_halo2_playback_get(sound_index);
		if (sound && sound->state == _sound_halo2_plays_loop_last_chunks && !sound->transition_pending_mcc)
			sound->flags |= 1 << _sound_playback_halo2_stop_requested_bit;
	}
	else
	{
		if (sound->flags & (1 << _sound_playback_halo2_stop_requested_bit))
			goto fed;
		if ((sound->flags & (1 << _sound_playback_halo2_transition_pending_bit)) &&
			voice->stream.chunk_count < SOUND_HALO2_STREAM_CHUNKS && sound_halo2_playback_request_chunk(sound))
		{
			if (sound_halo2_voice_queue_chunk(voice_index, sound))
				sound->flags &= ~(1 << _sound_playback_halo2_transition_pending_bit);
		}
		if (!(sound->flags & (1 << _sound_playback_halo2_transition_pending_bit)))
		{
			struct sound_permutation_halo2 *permutation;

			sound_halo2_playback_chunk(sound, &permutation);
			if (permutation && sound->chunk_index < permutation->chunk_count - 1)
			{
				sound->chunk_index++;
				sound_halo2_playback_request_chunk(sound);
				sound->flags |= 1 << _sound_playback_halo2_transition_pending_bit;
			}
			else if (looping && sound->state != _sound_halo2_plays_loop_last_chunks &&
				looping_sounds_halo2_next_permutation(sound_index))
			{
				sound = sound_halo2_playback_get(sound_index);
				if (sound)
				{
					sound_halo2_playback_request_chunk(sound);
					sound->flags |= 1 << _sound_playback_halo2_transition_pending_bit;
				}
			}
			else if ((sound = sound_halo2_playback_get(sound_index)) != NULL)
				sound->flags |= 1 << _sound_playback_halo2_stop_requested_bit;
		}
	}
fed:
	/* K sound_voices_update_output's streams fed (K sound_stream_update) */
	if (voice->source != _sound_halo2_source_mcc_pcm && voice->stream.stream)
		sound_halo2_stream_update(&voice->stream);
}

/* ---------- public code */

void sound_halo2_playbacks_reset(
	void)
{
	long i;

	memset(sound_halo2_system.sources, 0, sizeof(sound_halo2_system.sources));
	memset(sound_halo2_system.voices, 0, sizeof(sound_halo2_system.voices));
	for (i = 0; i < SOUND_HALO2_VOICE_COUNT; i++)
	{
		struct sound_halo2_voice *voice = &sound_halo2_system.voices[i];

		voice->sound_index = NONE;
		voice->pcm_permutation = NONE;
		/* K sound_system_initialize: 36 mono voices, 36 stereo, one WMA */
		voice->channel_type = i < SOUND_HALO2_MONO_VOICES ? _sound_channel_type_halo2_mono :
			i < SOUND_HALO2_MONO_VOICES + SOUND_HALO2_STEREO_VOICES ? _sound_channel_type_halo2_stereo : _sound_channel_type_halo2_wma;
	}
}

void sound_halo2_playbacks_stop_all(
	void)
{
	long i;

	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		struct sound_halo2_playback *sound = &sound_halo2_system.sources[i];

		if (sound->salt)
			sound_halo2_playback_stop(((long)(unsigned short)sound->salt << 16) | i, _sound_halo2_stop_group_dropped);
	}
	for (i = 0; i < SOUND_HALO2_VOICE_COUNT; i++)
	{
		if (sound_halo2_system.voices[i].stream.stream)
			sound_halo2_voice_free((short)i);
	}
}

/* K sound_playbacks_update @retail 0x128020: a finished sound stopped, a
start superseded by a later rate limit stage dropped, the listener lost
(a 2 s fade out) or found again (0.5 s in). (The sources' updates come with
the objects' sounds: a sound here keeps the place it started at) */
void sound_halo2_playbacks_update(
	void)
{
	long i;

	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		struct sound_halo2_playback *sound = &sound_halo2_system.sources[i];
		long sound_index = ((long)(unsigned short)sound->salt << 16) | i;
		struct sound_rate_limit_halo2 *limit;
		long listener_index;

		if (!sound->salt)
			continue;
		if ((sound->flags & (1 << _sound_playback_halo2_channel_initialized_bit)) &&
			(sound->flags & (1 << _sound_playback_halo2_stop_requested_bit)) &&
			sound->voice_index != NONE && sound_halo2_voice_stopped(&sound_halo2_system.voices[sound->voice_index]))
		{
			sound_halo2_playback_stop(sound_index, _sound_halo2_stop_finished);
			continue;
		}
		limit = sound_halo2_rate_limit_of(sound->definition_index);
		if (limit && sound->rate_limit_stage_index != NONE && sound->rate_limit_stage_index < limit->active_stage_index &&
			sound->start_time == limit->previous_check_time && sound->start_time < limit->end_time)
		{
			sound_halo2_playback_stop(sound_index, _sound_halo2_stop_later_rate_limit_stage);
			continue;
		}
		listener_index = sound_halo2_source_find_listener(&sound->location,
			sound_halo2_maximum_distance(&sound->location, sound->definition_index), NULL);
		if (listener_index == NONE)
		{
			if (!(sound->flags & (1 << _sound_playback_halo2_has_no_listener_bit)))
			{
				sound_halo2_playbacks_crossfade(_sound_halo2_fade_linear, NONE, sound_index, SOUND_HALO2_LISTENER_LOST_FADE_SECONDS);
				sound->flags |= 1 << _sound_playback_halo2_has_no_listener_bit;
			}
		}
		else
		{
			sound->listener_index = (char)listener_index;
			if (sound->flags & (1 << _sound_playback_halo2_has_no_listener_bit))
			{
				sound_halo2_playbacks_crossfade(_sound_halo2_fade_linear, sound_index, NONE, SOUND_HALO2_LISTENER_FOUND_FADE_SECONDS);
				sound->flags &= ~(1 << _sound_playback_halo2_has_no_listener_bit);
			}
		}
	}
}

/* K sound_playbacks_assign_voices @retail 0x1282d0: a sound that has
arrived and whose first chunk is in takes a voice (its previous sound
stopped) or stops; one still loading waits or stops as its class says,
leaving its permutation to play next */
void sound_halo2_playbacks_assign_voices(
	void)
{
	long i, playing = 0;

	for (i = 0; i < SOUND_HALO2_MAXIMUM_SOURCES; i++)
	{
		struct sound_halo2_playback *sound = &sound_halo2_system.sources[i];
		long sound_index = ((long)(unsigned short)sound->salt << 16) | i;

		if (!sound->salt || sound->start_time > sound_halo2_system.clock_milliseconds)
			continue;
		if (sound_halo2_playback_request_chunk(sound))
		{
			long reason;
			short voice_index = sound_halo2_voice_acquire(sound_index, &reason);

			if (voice_index == NONE)
			{
				sound_halo2_playback_stop(sound_index, _sound_halo2_stop_no_voice);
				continue;
			}
			if (sound_halo2_system.voices[voice_index].sound_index != sound_index)
			{
				struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];

				if (voice->sound_index != NONE)
					sound_halo2_playback_stop(voice->sound_index, reason);
				if (voice->stream.stream)
					sound_halo2_voice_free(voice_index);
				voice->sound_index = sound_index;
				sound->start_time = sound_halo2_system.clock_milliseconds;
				sound->voice_index = voice_index;
				if (!sound_halo2_voice_ensure_channel(voice_index))
				{
					sound_halo2_playback_stop(sound_index, _sound_halo2_stop_no_voice);
					continue;
				}
			}
		}
		else if (sound->voice_index == NONE)
		{
			struct sound_definition_halo2 *definition = sound_halo2_definition(sound->definition_index);
			struct sound_class_halo2 *sound_class = sound_halo2_class_of(sound->definition_index);
			short pending_mode = (sound->flags & (1 << _sound_playback_halo2_waits_for_chunk_bit)) ? _sound_halo2_class_pending_wait :
				sound_class ? sound_class->pending_mode : _sound_halo2_class_pending_wait;

			if (pending_mode == _sound_halo2_class_pending_stop)
			{
				struct sound_pitch_range_halo2 *range = definition ? sound_halo2_pitch_range(definition, sound->pitch_range_index) : NULL;

				if (range && !sound_halo2_uses_separate_history(definition) && range->pending_permutation == NONE)
					range->pending_permutation = sound->permutation_index;
				sound_halo2_playback_stop(sound_index, _sound_halo2_stop_data_missing);
			}
		}
	}
	for (i = 0; i < SOUND_HALO2_VOICE_COUNT; i++)
	{
		if (sound_halo2_system.voices[i].sound_index != NONE)
			playing++;
	}
	if (playing > sound_halo2_system.peak_voices)
		sound_halo2_system.peak_voices = playing;
}

/* K sound_voices_update_output @retail 0x1293f0: each voice's fade (a fade
out that reaches silence stops its sound), its outputs and the master
fade, then its feed */
void sound_halo2_voices_update_output(
	void)
{
	real master_gain = sound_halo2_gain_to_decibels(sound_halo2_system.master_fade);
	short voice_index;

	for (voice_index = 0; voice_index < sound_halo2_system.playback_voice_count; voice_index++)
	{
		struct sound_halo2_voice *voice = &sound_halo2_system.voices[voice_index];
		struct sound_halo2_playback *sound = sound_halo2_playback_get(voice->sound_index);
		struct sound_halo2_spatialization spatialization;
		real output_gain;

		if (voice->sound_index == NONE || voice->stream_paused)
			continue;
		if (!sound)
		{
			sound_halo2_voice_free(voice_index);
			continue;
		}
		output_gain = sound_halo2_playback_fade_gain(sound);
		if (output_gain + sound->location.gain <= SOUND_HALO2_SILENCE_DB &&
			(sound->flags & (1 << _sound_playback_halo2_fading_bit)) && sound->fade_start_time > sound->fade_end_time)
		{
			sound_halo2_playback_stop(voice->sound_index, _sound_halo2_stop_faded_out);
			continue;
		}
		if ((sound->flags & (1 << _sound_playback_halo2_fading_bit)) && sound->fade_end_time > sound->fade_start_time &&
			sound_halo2_system.clock_milliseconds >= sound->fade_end_time)
			sound->flags &= ~(1 << _sound_playback_halo2_fading_bit);
		if (!voice->stream.stream)
			continue;
		sound_halo2_voice_spatialize(voice_index, &output_gain, &spatialization);
		output_gain += master_gain;
		sound_halo2_voice_feed(voice_index, output_gain, &spatialization);
	}
}

/* K sound_class_fades_update @retail 0x221900
(sound_driver_voices_and_fades.cpp): each class's level toward its target,
in even steps of decibels */
void sound_halo2_class_fades_update(
	real delta)
{
	long i;

	if (!(delta > 0.0f))
		return;
	for (i = 0; i < SOUND_HALO2_CLASS_COUNT; i++)
	{
		struct sound_halo2_class_fade *fade = sound_halo2_class_fade(i);

		if (!fade)
			return;
		if (fade->time > delta)
		{
			fade->current = (fade->target - fade->current) * (delta / fade->time) + fade->current;
			fade->time -= delta;
		}
		else
		{
			fade->current = fade->target;
			fade->time = 0.0f;
		}
	}
}

/* K sound_set_ambience @retail 0x1272c0: the ambience that ducks the
classes; the previous one fades out, its timer kept if it returns */
void sound_halo2_set_ambience(
	long ambience_index)
{
	if (ambience_index == sound_halo2_system.ambience_index)
		return;
	if (ambience_index != NONE && ambience_index == sound_halo2_system.previous_ambience_index)
	{
		real time_away = sound_halo2_system.previous_ambience_time;

		sound_halo2_system.previous_ambience_index = sound_halo2_system.ambience_index;
		sound_halo2_system.previous_ambience_time = sound_halo2_system.ambience_time;
		sound_halo2_system.ambience_index = ambience_index;
		sound_halo2_system.ambience_time = time_away;
		return;
	}
	sound_halo2_system.previous_ambience_index = sound_halo2_system.ambience_index;
	sound_halo2_system.previous_ambience_time = 0.0f;
	sound_halo2_system.ambience_index = ambience_index;
	sound_halo2_system.ambience_time = 0.0f;
}

/* the class's fade now, for the tests */
real sound_halo2_class_fade_current(
	long class_index)
{
	struct sound_halo2_class_fade *fade = sound_halo2_class_fade(class_index);

	return fade ? fade->current : 0.0f;
}

/* K sound_definition_request_first_chunk @retail 0x125f10: the first
range's first permutation's first chunk asked of the cache */
void sound_halo2_request_first_chunk(
	long definition_index)
{
	struct sound_definition_halo2 *definition;
	struct sound_chunk_halo2 *chunk;

	if (definition_index == NONE || sound_mcc_halo2_active() || !sound_halo2_system_available())
		return;
	definition = sound_halo2_definition(definition_index);
	if (!sound_halo2_definition_is_packed(definition))
		return;
	chunk = sound_halo2_chunk(sound_halo2_permutation(sound_halo2_pitch_range(definition, 0), 0), 0);
	if (chunk)
		sound_cache_halo2_chunk_acquire_page(definition_index, chunk, _sound_cache_halo2_load_flag);
}

#endif
