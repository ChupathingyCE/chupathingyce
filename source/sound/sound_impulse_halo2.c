/*
SOUND_IMPULSE_HALO2.C

Halo 2's sounds that play once for the scripts (the 16 impulse slots, each
keeping its sound's permutation and the tick it started), the permutation
history of the classes that keep one (with the replay timers the campaign
counts down), and the classes' fades by name. Each function cites its
original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later, by kirklandsig and contributors):
K/src/sound/object_looping_sound_playback.cpp, sound_impulse_playback.cpp,
sound_play_requests.cpp, sound_source_callbacks.cpp, sound_permutations.cpp,
sound_permutation_timing.cpp, sound_permutation_history.cpp,
sound_driver_voices_and_fades.cpp, object_looping_sound_lifecycle.cpp.

The impulse slots live where K keeps them, in the looping sounds' globals
of the game state (K s_looping_sound_globals); the class fades in theirs.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "cache/cache_files_halo2.h"
#include "sound/sound_tags_halo2.h"
#include "sound/sound_halo2.h"
#include "sound/sound_mcc_halo2.h"
#include "sound/sound_halo2_private.h"
#include "sound/sound_wma_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K k_sound_permutation_history_size (sound_permutation_history.cpp) */
	SOUND_HALO2_PERMUTATION_HISTORY_SIZE = 0x1880,
	/* K k_sound_cooldown_bit_count (sound_permutations.h) */
	SOUND_HALO2_COOLDOWN_BITS = 5,
	/* K k_default_filter_cutoff_hz (sound_driver_voices_and_fades.h) */
	SOUND_HALO2_DEFAULT_FILTER_CUTOFF = 8000,
	/* K k_ticks_past_sound_end (sound_play_requests.cpp) */
	SOUND_HALO2_TICKS_PAST_SOUND_END = 10,
	/* K s_sound_class_fade's ignores_ducking */
	SOUND_HALO2_CLASS_IGNORES_DUCKING = 0x1,
};

/* K k_sound_cooldown_step_seconds */
#define SOUND_HALO2_COOLDOWN_STEP_SECONDS 56.25f
/* K k_object_script_frames_per_second */
#define SOUND_HALO2_SCRIPT_FRAMES_PER_SECOND 30.0f
#define SOUND_HALO2_SECONDS_PER_MILLISECOND 0.001f
/* K k_map_fade_in_seconds (object_looping_sound_lifecycle.cpp) */
#define SOUND_HALO2_MAP_FADE_IN_SECONDS 2.0f

/* ---------- structures */

/* K s_sound_permutation_choice */
struct sound_halo2_permutation_choice
{
	signed char pitch_range_index;
	signed char permutation_index;
};

/* K s_impulse_sound_slot (globals.h) */
struct sound_halo2_impulse_slot
{
	long tag_index;
	long start_time; /* the tick it was taken */
	long unit_or_sound_index;
	struct sound_halo2_permutation_choice permutation;
	unsigned char tracks_unit_animation;
	unsigned char unknown0f;
};

/* K s_looping_sound_globals (globals.h) */
struct sound_halo2_looping_globals
{
	long indices[SOUND_HALO2_LISTENER_COUNT * 2];
	long latest_sound_end_time;
	long ducking_end_time;
	unsigned short portal_obstructions[0x80];
	struct sound_halo2_impulse_slot slots[SOUND_HALO2_IMPULSE_SLOT_COUNT];
	real gains[4];
	long filter_frequency;
	real filter_gain;
	unsigned char allows_cutscene_loop_details;
	unsigned char skip_environment_refresh;
	unsigned char unknown242[2];
};

/* K s_sound_class_fade */
struct sound_halo2_impulse_class_fade
{
	real target;
	real current;
	real time;
	unsigned long flags;
};

/* ---------- globals */

/* K g_sound_permutation_history: its own memory, not the game state's
room (sound_permutation_history_initialize @retail 0x20aee0) */
static unsigned char sound_halo2_permutation_history[SOUND_HALO2_PERMUTATION_HISTORY_SIZE];

/* K g_sound_driver_category_labels_table: the classes' names */
static char const *const sound_halo2_class_names[SOUND_HALO2_CLASS_COUNT] =
{
	"projectile_impact", "projectile_detonation", "projectile_flyby", "",
	"weapon_fire", "weapon_ready", "weapon_reload", "weapon_empty",
	"weapon_charge", "weapon_overheat", "weapon_idle", "weapon_melee",
	"weapon_animation", "object_impacts", "particle_impacts", "",
	"", "", "unit_footsteps", "unit_dialog",
	"unit_animation", "", "vehicle_collision", "vehicle_engine",
	"vehicle_animation", "", "device_door", "",
	"device_machinery", "device_stationary", "", "",
	"music", "ambient_nature", "ambient_machinery", "",
	"huge_ass", "object_looping", "cinematic_music", "",
	"", "", "", "",
	"", "cortana_mission", "cortana_cinematic", "mission_dialog",
	"cinematic_dialog", "scripted_cinematic_foley", "game_event", "ui",
	"test", "multilingual_test",
};

/* ---------- private code */

static struct sound_halo2_looping_globals *sound_halo2_looping_globals(
	void)
{
	return (struct sound_halo2_looping_globals *)main_halo2_storage.looping_sound_globals;
}

static struct sound_halo2_impulse_class_fade *sound_halo2_impulse_class_fade(
	long class_index)
{
	struct sound_halo2_impulse_class_fade *fades = (struct sound_halo2_impulse_class_fade *)main_halo2_storage.sound_class_fades;

	return fades ? &fades[class_index] : NULL;
}

static boolean sound_halo2_history_test(
	long bit)
{
	return bit >= 0 && bit < SOUND_HALO2_PERMUTATION_HISTORY_SIZE * 8 &&
		(sound_halo2_permutation_history[bit >> 3] & (1 << (bit & 7))) != 0;
}

static void sound_halo2_history_set(
	long bit,
	boolean value)
{
	if (bit < 0 || bit >= SOUND_HALO2_PERMUTATION_HISTORY_SIZE * 8)
		return;
	if (value)
		sound_halo2_permutation_history[bit >> 3] |= (unsigned char)(1 << (bit & 7));
	else
		sound_halo2_permutation_history[bit >> 3] &= (unsigned char)~(1 << (bit & 7));
}

/* K bit_count_for_index_range: the bits an index below count needs, at
least one */
static long sound_halo2_bits_for_count(
	long count)
{
	long bits = 1;

	while ((1L << bits) < count)
		bits++;
	return bits;
}

/* K sound_permutation_history_bit_offset @retail 0x219430: the range's
first bit in the history, NONE if its class keeps none */
static long sound_halo2_history_bit_offset(
	struct sound_definition_halo2 const *definition,
	struct sound_pitch_range_halo2 const *range)
{
	struct sound_class_halo2 *sound_class = sound_halo2_class(definition->sound_class_index);

	if (!sound_class || !(sound_class->behavior & (1 << _sound_class_halo2_uses_separate_history_bit)))
		return NONE;
	return range->history_bit_offset == 0xFFFF ? NONE : range->history_bit_offset;
}

/* K sound_choose_permutation @retail 0x20b140 (sound_permutations.cpp): a
sound with one range gets its next permutation, by the history if its
class keeps one (the campaign's rare sounds skull mirrors skip chances:
with the skulls), else a plain draw; any other sound leaves playback to
choose */
static void sound_halo2_choose_permutation(
	long definition_index,
	struct sound_halo2_permutation_choice *choice)
{
	struct sound_definition_halo2 *definition = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(definition_index);
	struct sound_pitch_range_halo2 *range;
	long count, bit_index;

	choice->pitch_range_index = NONE;
	choice->permutation_index = NONE;
	if (!definition || definition->pitch_range_count != 1 || !(range = sound_halo2_pitch_range(definition, 0)))
		return;
	count = range->permutation_count;
	bit_index = sound_halo2_history_bit_offset(definition, range);
	if (count == 1)
		choice->permutation_index = 0;
	else if (bit_index != NONE)
	{
		unsigned long used_mask = 0, previous = 0;
		long previous_bits = sound_halo2_bits_for_count(count);
		long i;

		for (i = 0; i < count && i < 32; i++)
		{
			if (sound_halo2_history_test(bit_index + i))
				used_mask |= 1UL << i;
		}
		for (i = 0; i < previous_bits; i++)
		{
			if (sound_halo2_history_test(bit_index + count + i))
				previous |= 1UL << i;
		}
		choice->permutation_index = (signed char)sound_halo2_choose_unused_permutation(definition, 0, count, &used_mask,
			(short)previous, &sound_halo2_system.seed, NULL, FALSE);
		for (i = 0; i < previous_bits; i++)
			sound_halo2_history_set(bit_index + count + i, (choice->permutation_index & (1 << i)) != 0);
		for (i = 0; i < count && i < 32; i++)
			sound_halo2_history_set(bit_index + i, (used_mask & (1UL << i)) != 0);
	}
	else
		choice->permutation_index = (signed char)(sound_halo2_random_next(&sound_halo2_system.seed) * (unsigned long)count >> 16);
	choice->pitch_range_index = 0;
}

/* K sound_definition_permutation_duration @retail 0x218ca0 with
sound_permutation_duration @retail 0x218b80 (sound_permutation_timing.cpp):
the permutation's time in milliseconds at its lowest pitch, the natural
pitch cancelling out as K's */
static real sound_halo2_permutation_duration(
	long definition_index,
	long pitch_range_index,
	long permutation_index)
{
	struct sound_definition_halo2 *definition = sound_halo2_definition(definition_index);
	struct sound_globals_halo2 *globals = sound_halo2_globals();
	struct sound_pitch_range_halo2 *range = sound_halo2_pitch_range(definition, pitch_range_index);
	struct sound_permutation_halo2 *permutation = sound_halo2_permutation(range, permutation_index);
	struct sound_playback_bounds_halo2 *bounds;
	struct sound_playback_parameters_halo2 *parameters;
	long rate, pitch;

	if (!definition || !globals || !permutation || !(rate = sound_halo2_sample_rate(definition->sample_rate_index)))
		return 0.0f;
	bounds = TAG_BLOCK_HALO2_GET(&globals->playback_bounds, definition->playback_bounds_index, struct sound_playback_bounds_halo2);
	parameters = TAG_BLOCK_HALO2_GET(&globals->playback_parameters, definition->playback_index, struct sound_playback_parameters_halo2);
	pitch = (bounds ? (bounds->pitch.lower > bounds->pitch.upper ? bounds->pitch.upper : bounds->pitch.lower) : 0) +
		(parameters ? (parameters->pitch.lower > parameters->pitch.upper ? parameters->pitch.upper : parameters->pitch.lower) : 0);
	return (real)(definition->type == _sound_channel_type_halo2_wma ? sound_wma_halo2_tag_frames(definition, permutation) :
		sound_halo2_permutation_frames(definition, permutation)) * 1000.0f / (real)rate /
		(real)exp((real)pitch * 0.00057762265f);
}

/* K sound_permutation_choice_duration @retail 0x20b3c0: seconds of the
chosen permutation, or of the whole sound without a choice. (A cooperative
campaign's permutation durations come with the cooperative players) */
static real sound_halo2_choice_duration(
	long definition_index,
	struct sound_halo2_permutation_choice const *choice)
{
	real duration = 0.0f;

	if (definition_index == NONE)
		return 0.0f;
	if (sound_mcc_halo2_active())
	{
		struct sound_mcc_halo2_sound sound;

		return sound_mcc_halo2_sound(definition_index, &sound) ? (real)sound.maximum_play_ms * SOUND_HALO2_SECONDS_PER_MILLISECOND : 0.0f;
	}
	if (choice->permutation_index != NONE && choice->pitch_range_index != NONE)
		duration = sound_halo2_permutation_duration(definition_index, choice->pitch_range_index, choice->permutation_index);
	else
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(definition_index);

		duration = definition ? (real)definition->duration : 0.0f;
	}
	return duration * SOUND_HALO2_SECONDS_PER_MILLISECOND;
}

/* K real_to_long: rounded to the nearest */
static long sound_halo2_real_to_long(
	real value)
{
	return (long)floor(value + 0.5f);
}

/* K sound_impulse_slot_find */
static long sound_halo2_impulse_slot_find(
	long tag_index)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	long i;

	if (!globals)
		return NONE;
	for (i = 0; i < SOUND_HALO2_IMPULSE_SLOT_COUNT; i++)
	{
		if (globals->slots[i].tag_index == tag_index)
			return i;
	}
	return NONE;
}

/* K sound_impulse_slot_acquire @retail 0x189ee0: the tag's slot (its
sound faded), else the first free or finished one; its permutation chosen,
its tick recorded */
static long sound_halo2_impulse_slot_acquire(
	long tag_index)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	struct main_halo2_game_time *game_time = main_halo2_game_time();
	long slot_index = NONE, free_index = NONE, i;

	if (!globals || !game_time)
		return NONE;
	for (i = 0; i < SOUND_HALO2_IMPULSE_SLOT_COUNT; i++)
	{
		struct sound_halo2_impulse_slot *slot = &globals->slots[i];

		if (slot->tag_index == tag_index)
		{
			if (!slot->tracks_unit_animation)
				sound_halo2_playback_fade_out(slot->unit_or_sound_index);
			slot_index = i;
		}
		else if (free_index == NONE)
		{
			if (slot->tag_index == NONE)
				free_index = i;
			else
			{
				real duration = sound_halo2_choice_duration(slot->tag_index, &slot->permutation);
				long ticks = sound_halo2_real_to_long((real)game_time->ticks_per_second * duration);

				if (slot->start_time + ticks <= game_time->game_time)
					free_index = i;
			}
		}
	}
	if (slot_index == NONE)
	{
		if (free_index == NONE)
			return NONE;
		slot_index = free_index;
	}
	{
		struct sound_halo2_impulse_slot *slot = &globals->slots[slot_index];

		sound_halo2_choose_permutation(tag_index, &slot->permutation);
		slot->start_time = game_time->game_time;
		slot->tag_index = tag_index;
		slot->tracks_unit_animation = FALSE;
	}
	return slot_index;
}

/* K sound_play_request @retail 0x189fe0 (sound_play_requests.cpp), the
parts here: the positional flag, the class's extra plain output, the
chosen variant, and a class that shares its object's voice and extends
the sound end times moving latest_sound_end_time (and the ducking's end, a
plain or forced sound's) */
static long sound_halo2_play_request(
	long tag_index,
	struct sound_halo2_play_state *state)
{
	struct sound_definition_halo2 *definition = sound_mcc_halo2_active() ? NULL : sound_halo2_definition(tag_index);
	struct sound_class_halo2 *sound_class = definition ? sound_halo2_class(definition->sound_class_index) : NULL;
	long result;

	state->sound_flags = state->location.spatialization ? (_sound_halo2_flag_common | _sound_halo2_flag_positional) :
		_sound_halo2_flag_common;
	if (sound_class && (sound_class->behavior & (1 << _sound_class_halo2_adds_nonspatial_output_bit)) &&
		!(definition->flags & (1 << _sound_definition_halo2_ignores_class_output_bit)))
		state->location.flags |= 1 << _sound_location_halo2_adds_nonspatial_output_bit;
	result = sound_halo2_playback_start(tag_index, state, NULL);
	if (result != NONE && sound_class && (sound_class->flags & (1 << _sound_class_halo2_shares_object_voice_bit)) &&
		(sound_class->flags & (1 << _sound_class_halo2_extends_sound_end_times_bit)))
	{
		struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
		struct main_halo2_game_time *game_time = main_halo2_game_time();

		if (globals && game_time)
		{
			long end_time = game_time->game_time + sound_halo2_real_to_long((real)game_time->ticks_per_second *
				((real)definition->duration * SOUND_HALO2_SECONDS_PER_MILLISECOND)) + SOUND_HALO2_TICKS_PAST_SOUND_END;

			if (end_time > globals->latest_sound_end_time)
				globals->latest_sound_end_time = end_time;
			if ((state->location.flags & (1 << _sound_location_halo2_forces_audibility_bit)) ||
				(state->location.flags & (1 << _sound_location_halo2_adds_nonspatial_output_bit)) || !state->location.spatialization)
			{
				if (end_time > globals->ducking_end_time)
					globals->ducking_end_time = end_time;
			}
		}
	}
	return result;
}

static void sound_halo2_play_state_clear(
	struct sound_halo2_play_state *state,
	long spatialization,
	real scale,
	struct sound_halo2_permutation_choice const *variant)
{
	memset(state, 0, sizeof(*state));
	state->location.distance_mode = _sound_halo2_distance_from_point;
	state->location.spatialization = (char)spatialization;
	state->location.scale = scale;
	state->location.gain = 0.0f;
	state->location.leaf_index = NONE;
	state->location.cluster_index = NONE;
	state->object_index = NONE;
	state->impulse_slot = NONE;
	if (variant && variant->permutation_index != NONE && variant->pitch_range_index != NONE)
	{
		state->flags |= _sound_halo2_play_state_has_permutation_flag;
		state->pitch_range_index = variant->pitch_range_index;
		state->permutation_index = variant->permutation_index;
	}
}

/* ---------- public code */

/* K object_looping_sounds_initialize_for_new_map @retail 0x188870, with
sound_classes_fade_in_map @retail 0x188d60 (a multiplayer map's classes in
from silence over two seconds), sound_class_fades_begin_map @retail
0x2218a0 and sound_permutation_history_reset @retail 0x20af90 */
void sound_halo2_impulses_reset_for_map(
	void)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	struct main_halo2_current_game *game = main_halo2_current_game();
	long i;

	memset(sound_halo2_permutation_history, 0, sizeof(sound_halo2_permutation_history));
	for (i = 0; i < SOUND_HALO2_CLASS_COUNT; i++)
	{
		struct sound_halo2_impulse_class_fade *fade = sound_halo2_impulse_class_fade(i);

		if (!fade)
			break;
		fade->current = 0.0f;
		fade->target = 0.0f;
		fade->time = 0.0f;
	}
	if (globals)
	{
		memset(globals->indices, 0xFF, sizeof(globals->indices));
		globals->latest_sound_end_time = 0;
		globals->ducking_end_time = 0;
		memset(globals->portal_obstructions, 0, sizeof(globals->portal_obstructions));
		memset(globals->slots, 0xFF, sizeof(globals->slots));
		for (i = 0; i < 4; i++)
			globals->gains[i] = 1.0f;
		globals->filter_frequency = SOUND_HALO2_DEFAULT_FILTER_CUTOFF;
		globals->filter_gain = 0.0f;
	}
	/* (K's test is the game engine's: a multiplayer map plays one) */
	if (game && game->options.game_mode == _main_halo2_game_mode_multiplayer)
	{
		sound_halo2_classes_fade_by_name("", SOUND_HALO2_SILENCE_DB, 0.0f);
		sound_halo2_classes_fade_by_name("", 0.0f, SOUND_HALO2_MAP_FADE_IN_SECONDS);
	}
}

/* K sound_impulse_slot_play_permutation @retail 0x189cd0
(sound_impulse_playback.cpp): the slot's permutation played, without a
place when there is no object and the tag asks no angle; on the object
otherwise. (An object's head marker comes with the markers: its bounds'
center here; the tag's angle placement comes with the listener-relative
sounds, so such a sound plays without a place) */
void sound_halo2_impulse_play(
	long definition_index,
	long object_index,
	real scale,
	real first_decibels,
	real second_decibels,
	long label)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	struct sound_halo2_play_state state;
	struct sound_halo2_impulse_slot *slot;
	long slot_index, sound_index;

	(void)first_decibels;
	(void)second_decibels;
	/* (the label's platform playback settings come with the effects) */
	(void)label;
	if (definition_index == NONE || !globals)
		return;
	slot_index = sound_halo2_impulse_slot_acquire(definition_index);
	if (slot_index == NONE)
	{
		sound_halo2_system.impulses_failed++;
		return;
	}
	slot = &globals->slots[slot_index];
	if (scale < 0.0f)
		scale = 0.0f;
	else if (scale > 1.0f)
		scale = 1.0f;
	if (object_index == NONE || !object_halo2_header_get(object_index))
	{
		sound_halo2_play_state_clear(&state, _sound_halo2_spatialization_none, scale, &slot->permutation);
		state.location.flags = 1 << _sound_location_halo2_unread_bit;
	}
	else
	{
		struct object_halo2 *object = object_halo2_get(object_index);

		sound_halo2_play_state_clear(&state, _sound_halo2_spatialization_in_world, scale, &slot->permutation);
		state.flags |= _sound_halo2_play_state_has_object_flag;
		state.object_index = object_index;
		if (object)
		{
			state.location.position = object->bounds_center;
			state.location.forward = object->forward;
			state.location.velocity = object->linear_velocity;
			object_halo2_location_for_point(&state.location.position, &state.location.leaf_index, &state.location.cluster_index);
		}
	}
	state.impulse_slot = slot_index;
	sound_index = sound_halo2_play_request(definition_index, &state);
	slot->unit_or_sound_index = sound_index;
	if (sound_index != NONE)
		sound_halo2_system.impulses_played++;
	else
		sound_halo2_system.impulses_failed++;
}

/* K sound_play_at_position @retail 0x1895f0 (sound_play_requests.cpp): a
sound at a fixed place in the world, no object; and K sound_play_on_node
@retail 0x189060 as far as ours goes (the effects' parts,
effects_halo2.c): the object is kept but the sound stays at the node's
point as the part made it (ours: no sound source follows a node yet) */
long sound_halo2_play_at_position(
	long definition_index,
	long object_index,
	real_point3d const *position,
	real_vector3d const *forward,
	real scale)
{
	struct sound_halo2_play_state state;
	long sound_index;

	if (definition_index == NONE || !position)
		return NONE;
	sound_halo2_play_state_clear(&state, _sound_halo2_spatialization_in_world, scale, NULL);
	state.location.position = *position;
	if (forward)
		state.location.forward = *forward;
	object_halo2_location_for_point(&state.location.position, &state.location.leaf_index, &state.location.cluster_index);
	if (object_index != NONE && object_halo2_header_get(object_index))
	{
		state.flags |= _sound_halo2_play_state_has_object_flag;
		state.object_index = object_index;
	}
	sound_index = sound_halo2_play_request(definition_index, &state);
	return sound_index;
}

/* K sound_play_nonspatial @retail 0x1896c0 and sound_play_queued_event
@retail 0x189710 (sound_play_requests.cpp): a sound with no place in the
world; a queued event's is told to the events' queue when it stops (K
g_sound_source_event_callback_table) */
long sound_halo2_play_nonspatial(
	long definition_index,
	real scale,
	boolean queued_event)
{
	struct sound_halo2_play_state state;

	if (definition_index == NONE)
		return NONE;
	sound_halo2_play_state_clear(&state, _sound_halo2_spatialization_none, scale, NULL);
	state.event_queue = queued_event;
	return sound_halo2_play_request(definition_index, &state);
}

/* K sound_impulse_slot_release_on_completion @retail 0x18c910 */
void sound_halo2_impulse_sound_stopped(
	long sound_index)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	long i;

	if (!globals)
		return;
	for (i = 0; i < SOUND_HALO2_IMPULSE_SLOT_COUNT; i++)
	{
		struct sound_halo2_impulse_slot *slot = &globals->slots[i];

		if (slot->unit_or_sound_index == sound_index)
		{
			slot->tag_index = NONE;
			slot->unit_or_sound_index = NONE;
			return;
		}
	}
}

/* K sound_impulse_get_remaining_ticks @retail 0x18a2f0 */
long sound_halo2_impulse_remaining_ticks(
	long definition_index,
	long duration_in_thirtieths)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	struct main_halo2_game_time *game_time = main_halo2_game_time();
	long index, ticks, remaining;

	if (definition_index == NONE || !globals || !game_time || (index = sound_halo2_impulse_slot_find(definition_index)) == NONE)
		return 0;
	ticks = sound_halo2_real_to_long((real)duration_in_thirtieths * (1.0f / SOUND_HALO2_SCRIPT_FRAMES_PER_SECOND) *
		(real)game_time->ticks_per_second);
	remaining = globals->slots[index].start_time - game_time->game_time + ticks;
	return remaining > 0 ? remaining : 0;
}

/* K sound_impulse_tag_time_left @retail 0x18a1c0: thirtieths of a second
by the whole tag's duration */
long sound_halo2_impulse_tag_time_left(
	long definition_index)
{
	struct main_halo2_game_time *game_time = main_halo2_game_time();
	struct sound_definition_halo2 *definition = sound_halo2_definition(definition_index);
	real duration;
	long ticks;

	if (!game_time || !definition)
		return 0;
	duration = sound_mcc_halo2_active() ? 0.0f : (real)definition->duration * SOUND_HALO2_SECONDS_PER_MILLISECOND;
	if (sound_mcc_halo2_active())
	{
		struct sound_mcc_halo2_sound sound;

		if (sound_mcc_halo2_sound(definition_index, &sound))
			duration = (real)sound.maximum_play_ms * SOUND_HALO2_SECONDS_PER_MILLISECOND;
	}
	ticks = sound_halo2_impulse_remaining_ticks(definition_index, sound_halo2_real_to_long(duration * SOUND_HALO2_SCRIPT_FRAMES_PER_SECOND));
	return sound_halo2_real_to_long((real)ticks * game_time->seconds_per_tick * SOUND_HALO2_SCRIPT_FRAMES_PER_SECOND);
}

/* K sound_impulse_permutation_time_left @retail 0x18a240 */
long sound_halo2_impulse_permutation_time_left(
	long definition_index)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	struct main_halo2_game_time *game_time = main_halo2_game_time();
	real remaining = 0.0f;
	long index;

	if (definition_index != NONE && globals && game_time && (index = sound_halo2_impulse_slot_find(definition_index)) != NONE)
	{
		struct sound_halo2_impulse_slot *slot = &globals->slots[index];
		long ticks = sound_halo2_real_to_long((real)game_time->ticks_per_second * sound_halo2_choice_duration(definition_index,
			&slot->permutation));

		remaining = (real)(slot->start_time - game_time->game_time + ticks) * game_time->seconds_per_tick;
		if (remaining < 0.0f)
			remaining = 0.0f;
	}
	return sound_halo2_real_to_long(remaining * SOUND_HALO2_SCRIPT_FRAMES_PER_SECOND);
}

/* K sound_impulse_slot_fade_and_release @retail 0x18a380 */
void sound_halo2_impulse_fade_and_release(
	long definition_index)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	long index;

	if (definition_index == NONE || !globals || (index = sound_halo2_impulse_slot_find(definition_index)) == NONE)
		return;
	sound_halo2_playback_fade_out(globals->slots[index].unit_or_sound_index);
	globals->slots[index].unit_or_sound_index = NONE;
	globals->slots[index].start_time = NONE;
	globals->slots[index].tag_index = NONE;
}

/* K sound_update_cooldowns @retail 0x20b660: in a campaign, every 56.25 s
of ticks, each running replay timer of the sounds whose class keeps a
history less one */
void sound_halo2_update_cooldowns(
	void)
{
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct main_halo2_game_time *game_time = main_halo2_game_time();
	long period, absolute_index = 0, tag_index;

	if (!game || !game_time || game->options.game_mode != _main_halo2_game_mode_campaign_level || sound_mcc_halo2_active())
		return;
	period = sound_halo2_real_to_long(game_time->ticks_per_second * SOUND_HALO2_COOLDOWN_STEP_SECONDS);
	if ((short)period == 0 || game_time->game_time % (short)period != 0)
		return;
	sound_halo2_system.cooldown_steps++;
	while ((tag_index = cache_files_halo2_tag_iterator_next(&absolute_index, SOUND_HALO2_GROUP_TAG)) != NONE)
	{
		struct sound_definition_halo2 *definition = sound_halo2_definition(tag_index);
		struct sound_pitch_range_halo2 *range;
		long bit_index, timer_start, i;
		short timer = 0;

		if (!definition || definition->pitch_range_count != 1 || !(range = sound_halo2_pitch_range(definition, 0)))
			continue;
		bit_index = sound_halo2_history_bit_offset(definition, range);
		if (bit_index == NONE)
			continue;
		timer_start = bit_index + range->permutation_count + sound_halo2_bits_for_count(range->permutation_count);
		for (i = 0; i < SOUND_HALO2_COOLDOWN_BITS; i++)
		{
			if (sound_halo2_history_test(timer_start + i))
				timer |= (short)(1 << i);
		}
		if (timer > 0)
			timer--;
		for (i = 0; i < SOUND_HALO2_COOLDOWN_BITS; i++)
			sound_halo2_history_set(timer_start + i, (timer & (1 << i)) != 0);
	}
}

/* K sound_classes_fade_by_name @retail 0x221980: the named classes whose
names hold the text (empty: all of them) to a level from -64 to 0 dB over
the time, at once for none */
void sound_halo2_classes_fade_by_name(
	char const *name,
	real target_decibels,
	real seconds)
{
	long i;

	if (!name)
		return;
	for (i = 0; i < SOUND_HALO2_CLASS_COUNT; i++)
	{
		struct sound_halo2_impulse_class_fade *fade = sound_halo2_impulse_class_fade(i);

		if (!fade)
			return;
		if (*sound_halo2_class_names[i] && strstr(sound_halo2_class_names[i], name))
		{
			real target = sound_halo2_decibels_pin(target_decibels);

			fade->target = target;
			fade->time = seconds < 0.0f ? 0.0f : seconds;
			if (seconds == 0.0f)
				fade->current = target;
		}
	}
}

/* K sound_classes_set_ducking @retail 0x221a20 */
void sound_halo2_classes_set_ducking(
	char const *name,
	boolean enable_ducking)
{
	long i;

	if (!name)
		return;
	for (i = 0; i < SOUND_HALO2_CLASS_COUNT; i++)
	{
		struct sound_halo2_impulse_class_fade *fade = sound_halo2_impulse_class_fade(i);

		if (!fade)
			return;
		if (*sound_halo2_class_names[i] && strstr(sound_halo2_class_names[i], name))
		{
			if (enable_ducking)
				fade->flags &= ~SOUND_HALO2_CLASS_IGNORES_DUCKING;
			else
				fade->flags |= SOUND_HALO2_CLASS_IGNORES_DUCKING;
		}
	}
}

/* K game_looping_sounds_update @retail 0x18c060's ambience (the part of
the impulses' globals it reads): a cutscene ducks, else a sound that asked
for it until ducking_end_time */
long sound_halo2_impulses_ambience(
	void)
{
	struct sound_halo2_looping_globals *globals = sound_halo2_looping_globals();
	struct main_halo2_game_time *game_time = main_halo2_game_time();

	if (globals && game_time && globals->ducking_end_time > game_time->game_time)
		return _sound_ambience_halo2_ducking;
	return NONE;
}

#endif
