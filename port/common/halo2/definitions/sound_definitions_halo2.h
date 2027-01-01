/*
SOUND_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
sound tags. A sound tag ('snd!') is a small record of indices into the
map's one sound globals tag ('ugh!', Kirk's s_sound_globals), which holds
every sound's pitch ranges, permutations and chunks. The looping sounds
('lsnd') and the sound classes ('sncl') are here too.

Kirk's notice (K/include/sound/sound_definition_records.h):
	The records of a sound tag (s_sound_definition) and of the tables that
	all sound tags of a map share (s_sound_globals). Start with these two.
	The tag holds indices into the tables. Each sound tag selects pitch
	ranges from the map's sound globals. Each range offers variations called
	permutations. The sound cache loads a permutation one chunk at a time.
	Pitch is in cents. Raising it by 1200 cents doubles the playback rate.
	Gains are in decibels and distances are in world units.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/sound/sound_definition_records.h (the sound tag and the sound
globals), K/include/sound/sound_cache.h (s_sound_chunk),
K/include/sound/sound_class_definitions.h (the sound classes),
K/include/sound/looping_sounds.h (the looping sounds),
K/include/sound/sound_playback_lookup.h (the platform playback settings),
K/include/sound/sound_animation_data.h, and K/include/main/globals.h with
K/include/sound/sound_portal_paths.h (a structure's background sounds and
sound environments). Kirk's count and pointer pairs are
blocks here; his bit fields are bit numbers.

Ours, found on the twelve Xbox multiplayer maps (tools/test_halo2_sound.py
checks them on each): the looping sound's root ends at 0x2C; a track and
a detail sound (0x34 bytes, as Kirk's) begin with a string id, and a
detail names its sound with a tag reference at +4; a sound globals
element of the globals tag names the sound globals tag at +0x20; and a
chunk's location names its file in the top two bits as the Xbox's raw
pages do (K/src/maps/cache_file_reads.cpp cache_location_file_type).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SOUND_DEFINITIONS_HALO2_H
#define __SOUND_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define SOUND_HALO2_GROUP_TAG 0x736E6421UL          /* 'snd!' */
#define SOUND_GLOBALS_HALO2_GROUP_TAG 0x75676821UL  /* 'ugh!' */
#define LOOPING_SOUND_HALO2_GROUP_TAG 0x6C736E64UL  /* 'lsnd' */
#define SOUND_CLASSES_HALO2_GROUP_TAG 0x736E636CUL  /* 'sncl' */

enum
{
	/* K k_sound_class_count (sound_class_definitions.h) */
	SOUND_HALO2_CLASS_COUNT = 54,
	/* K e_sound_class */
	_sound_class_halo2_music = 32,
	_sound_class_halo2_cinematic_music = 38,

	/* K e_sound_sample_rate: sample_rate_index */
	_sound_sample_rate_halo2_22050 = 0,
	_sound_sample_rate_halo2_44100,
	_sound_sample_rate_halo2_32000,
	SOUND_HALO2_SAMPLE_RATE_COUNT,

	/* K e_sound_channel_type: the kind of voice the sound needs */
	_sound_channel_type_halo2_mono = 0,
	_sound_channel_type_halo2_stereo,
	_sound_channel_type_halo2_wma, /* a compressed stream (on the Xbox's maps, each permutation an ASF file) */
	SOUND_HALO2_CHANNEL_TYPE_COUNT,

	/* K e_sound_format: how the samples are packed. Only WMA streams can
	play without the packed format */
	_sound_format_halo2_packed = 1, /* Xbox ADPCM: 64 samples in 36 bytes, a channel */
	_sound_format_halo2_byte_samples = 4,

	/* the packed format's block, per channel */
	SOUND_HALO2_PACKED_BLOCK_BYTES = 36,
	SOUND_HALO2_PACKED_BLOCK_SAMPLES = 64,

	/* K k_sound_chunk_size_mask (sound_cache.h): a chunk's byte count */
	SOUND_HALO2_CHUNK_SIZE_MASK = 0x3FFFFFFF,
	/* a chunk's bit 31: a loop can go on to its next phase after it */
	_sound_chunk_halo2_transition_boundary_bit = 31,

	/* K k_cache_location_map_shift (cache_file_reads.cpp): a location's top
	two bits name the file, 0 the map itself, else 1 + K e_map_dependency */
	SOUND_HALO2_LOCATION_FILE_SHIFT = 30,
	SOUND_HALO2_LOCATION_OFFSET_MASK = 0x3FFFFFFF,
	_sound_location_halo2_map = 0,
	_sound_location_halo2_main_menu,
	_sound_location_halo2_shared,
	_sound_location_halo2_campaign_shared,
	SOUND_HALO2_LOCATION_FILE_COUNT,
};

/* K e_sound_definition_flag (flags of a sound tag) */
enum
{
	_sound_definition_halo2_stays_positioned_bit = 2, /* keeps its position on the local unit */
	_sound_definition_halo2_ambient_bit = 3, /* sets is_ambient on the location */
	_sound_definition_halo2_skips_collision_traces_bit = 5,
	_sound_definition_halo2_counts_voices_by_holder_bit = 6, /* for voice limits, weapons with one holder share a source */
	_sound_definition_halo2_has_language_ranges_bit = 7, /* menu ranges named by language */
	_sound_definition_halo2_ignores_class_output_bit = 8, /* skips the extra nonspatial output */
	_sound_definition_halo2_leaves_unit_still_bit = 9, /* skips unit animation curves */
	_sound_definition_halo2_class_minimum_distance_bit = 10, /* uses the class minimum */
	_sound_definition_halo2_class_maximum_distance_bit = 11, /* uses the class maximum */
	_sound_definition_halo2_no_cone_bit = 12, /* only source overrides can give it a cone */
	_sound_definition_halo2_overlaps_pitch_ranges_bit = 13, /* loop ranges can play together */
};

/* K e_sound_placement_flag: which spatialization settings override the usual placement */
enum
{
	_sound_placement_halo2_angle_bit = 0, /* at an angle around the listener */
	_sound_placement_halo2_voice_gain_bit,
	_sound_placement_halo2_nonspatial_gain_bit,
};

/* K s_sound_class_settings: flags (the first word) and behavior (the second) */
enum
{
	_sound_class_halo2_shares_object_voice_bit = 1, /* reuse a voice on the same object */
	_sound_class_halo2_extends_sound_end_times_bit = 2,
	_sound_class_halo2_stops_without_source_bit = 3,
};
enum
{
	_sound_class_halo2_plays_through_pause_bit = 0,
	_sound_class_halo2_uses_direct_speaker_bins_bit,
	_sound_class_halo2_ignores_obstruction_bit,
	_sound_class_halo2_uses_equal_front_levels_bit,
	_sound_class_halo2_behavior_unknown4_bit,
	_sound_class_halo2_uses_separate_history_bit, /* keep choices in the permutation history */
	_sound_class_halo2_skips_collision_traces_bit,
	_sound_class_halo2_adds_nonspatial_output_bit,
	_sound_class_halo2_behavior_unknown8_bit,
	_sound_class_halo2_uses_unity_send_gain_bit,
	_sound_class_halo2_fades_linearly_bit,
	_sound_class_halo2_stops_on_source_death_bit,
};

/* K e_sound_ambience: the states that can lower the classes' volume (ducking) */
enum
{
	_sound_ambience_halo2_cutscene = 0,
	_sound_ambience_halo2_ducking, /* a sound that asks for it, until ducking_end_time */
	SOUND_HALO2_AMBIENCE_COUNT,
};

/* K e_looping_sound_definition_flag */
enum
{
	_looping_sound_halo2_hard_to_see_bit = 0, /* poor visibility in clusters with this background sound */
	_looping_sound_halo2_plays_once_bit,
	_looping_sound_halo2_fades_others_bit,
	_looping_sound_halo2_stays_positioned_bit,
	_looping_sound_halo2_object_controller_bit,
	_looping_sound_halo2_synchronized_bit,
	_looping_sound_halo2_no_positional_buffer_bit,
	_looping_sound_halo2_shared_bit,
};

/* K e_looping_track_flag */
enum
{
	_looping_track_halo2_overlaps_start_bit = 0,
	_looping_track_halo2_overlaps_end_bit = 1,
	_looping_track_halo2_crossfades_alternate_bit = 2,
	_looping_track_halo2_overlaps_alternate_end_bit = 4,
};

/* K e_looping_detail_flag */
enum
{
	_looping_detail_halo2_not_with_alternate_bit = 0,
	_looping_detail_halo2_only_with_alternate_bit,
	_looping_detail_halo2_starts_at_once_bit, /* without the first random delay */
};

/* ---------- structures: the sound tag and the sound globals */

/* One sound tag ('snd!', K s_sound_definition). The class comes from the
sound class table. The playback, pitch range, rate limit and animation
indices refer to tables in the sound globals */
struct sound_definition_halo2
{
	word flags; /* _sound_definition_halo2_..._bit */
	char sound_class_index;
	byte sample_rate_index; /* _sound_sample_rate_halo2_... */
	byte type; /* _sound_channel_type_halo2_... */
	byte format; /* _sound_format_halo2_... */
	short playback_bounds_index;
	short pitch_range_base; /* first entry in pitch_ranges */
	char pitch_range_count;
	char playback_index; /* index into playback_parameters */
	char rate_limit_index; /* NONE skips the rate limit */
	char platform_playback_index; /* NONE if the tag has no default settings */
	short animation_data_index; /* NONE if there are no unit animation curves */
	long duration; /* milliseconds for the whole sound (its longest permutation) */
};
HALO2_CHECK_SIZE(struct sound_definition_halo2, 0x14);
HALO2_CHECK_OFFSET(struct sound_definition_halo2, playback_bounds_index, 0x6);
HALO2_CHECK_OFFSET(struct sound_definition_halo2, pitch_range_count, 0xA);
HALO2_CHECK_OFFSET(struct sound_definition_halo2, animation_data_index, 0xE);
HALO2_CHECK_OFFSET(struct sound_definition_halo2, duration, 0x10);

/* One run of permutations in the sound globals (K s_sound_pitch_range). The
class decides whether the game remembers choices here and in
used_permutation_bits or separately in the permutation history */
struct sound_pitch_range_halo2
{
	short name_index; /* index into names, e.g. the language of a menu sound */
	short bounds_index; /* index into pitch_bounds */
	char previous_permutation; /* last choice within this range, or NONE */
	char pending_permutation; /* the permutation to play next, or NONE */
	word history_bit_offset; /* first bit in the chosen table, 0xffff for no separate history */
	short first_permutation; /* index into permutations */
	short permutation_count;
};
HALO2_CHECK_SIZE(struct sound_pitch_range_halo2, 0xC);

/* One variation in the permutation table (K s_sound_permutation). Its
chunks are consecutive in the chunk table */
struct sound_permutation_halo2
{
	byte unknown00[2];
	word skip_chance; /* divide by 65535 for the base chance of rejecting a draw */
	char gain; /* added to the playing sound's gain */
	char animation_entry_index; /* index into the sound animation block's entries */
	word cooperative_duration_ms; /* cooperative play uses this instead of timing the samples */
	long byte_count; /* sample data across all chunks */
	short first_chunk;
	short chunk_count;
};
HALO2_CHECK_SIZE(struct sound_permutation_halo2, 0x10);
HALO2_CHECK_OFFSET(struct sound_permutation_halo2, byte_count, 0x8);

/* A piece of a sound's samples in a cache file (K s_sound_chunk). The
location's top two bits name the file (_sound_location_halo2_...), the low
30 its offset; size_flags' low 30 bits are the byte count. cache_index is
the sound cache's entry while the chunk is loaded, else NONE: the game
writes it, in tag memory, as the Xbox's does */
struct sound_chunk_halo2
{
	unsigned long file_offset;
	unsigned long size_flags;
	long cache_index;
};
HALO2_CHECK_SIZE(struct sound_chunk_halo2, 0xC);

#define SOUND_CHUNK_HALO2_SIZE(chunk) ((chunk)->size_flags & SOUND_HALO2_CHUNK_SIZE_MASK)

/* Overrides in the playback bounds for the sound's direction and two
outputs (K s_sound_spatialization_settings) */
struct sound_spatialization_settings_halo2
{
	byte flags; /* _sound_placement_halo2_..._bit */
	byte unknown01[3];
	real angle; /* radians around the listener */
	real voice_gain; /* positioned output */
	real nonspatial_gain; /* output without a position */
};
HALO2_CHECK_SIZE(struct sound_spatialization_settings_halo2, 0x10);

/* A pair of pitch limits, in cents (K s_short_bounds) */
struct short_bounds_halo2
{
	short lower;
	short upper;
};
HALO2_CHECK_SIZE(struct short_bounds_halo2, 0x4);

/* A sound tag uses these bounds for attenuation and for the random gain and
pitch at startup (K s_sound_playback_bounds). The three long gains hold the
bits of real values in decibels */
struct sound_playback_bounds_halo2
{
	real minimum_distance; /* full gain up to here */
	real maximum_distance; /* silent beyond here */
	real skip_fraction_scale; /* multiplies the chance of skipping a start */
	real pitch_scale_change_rate; /* maximum change per second of the scale that sets a loop's pitch, zero for immediate changes */
	long gain_base;
	long gain_variance; /* a random fraction of this is added to gain_base */
	struct short_bounds_halo2 pitch;
	real inner_cone_angle; /* radians from forward at full gain */
	real outer_cone_angle; /* radians from forward where outer_cone_gain takes effect */
	long outer_cone_gain;
	struct sound_spatialization_settings_halo2 spatialization;
};
HALO2_CHECK_SIZE(struct sound_playback_bounds_halo2, 0x38);
HALO2_CHECK_OFFSET(struct sound_playback_bounds_halo2, spatialization, 0x28);

/* The gain, pitch and skip chance that a sound's source controls through
its scale (K s_sound_playback_parameters). Scale zero selects the lower
values and scale one the upper values */
struct sound_playback_parameters_halo2
{
	real gain_lower;
	real gain_upper;
	struct short_bounds_halo2 pitch;
	real skip_fraction_lower;
	real skip_fraction_upper;
};
HALO2_CHECK_SIZE(struct sound_playback_parameters_halo2, 0x14);

/* A range matches pitches within its inner bounds (K s_sound_pitch_bounds).
Overlapping loop ranges fade from full gain at their inner bounds to silence
at their outer bounds */
struct sound_pitch_bounds_halo2
{
	short natural_pitch; /* pitch at the recorded sample rate */
	struct short_bounds_halo2 outer;
	struct short_bounds_halo2 inner;
};
HALO2_CHECK_SIZE(struct sound_pitch_bounds_halo2, 0xA);

/* One stage of a sound's rate limit (K s_sound_rate_limit_stage) */
struct sound_rate_limit_stage_halo2
{
	short pitch_range_index; /* NONE selects the first range */
	short count; /* at zero or less, the stage never passes an attempt on to the next one */
	real duration; /* seconds to block this stage and lower stages after a start */
	long threshold;
	long increment;
};
HALO2_CHECK_SIZE(struct sound_rate_limit_stage_halo2, 0x10);

/* K s_sound_rate_limit: a counter per stage, less one a millisecond */
struct sound_rate_limit_halo2
{
	struct tag_block_halo2 stages; /* sound_rate_limit_stage_halo2 */
	struct tag_block_halo2 counters; /* longs */
	long active_stage_index; /* blocks this stage and lower ones until end_time */
	long previous_check_time;
	long end_time;
};
HALO2_CHECK_SIZE(struct sound_rate_limit_halo2, 0x1C);

/* K s_sound_platform_playback_settings (the filters and oscillators before
the templates are Kirk's unknowns) */
struct sound_platform_playback_halo2
{
	byte unknown00[0x2C];
	struct tag_block_halo2 templates; /* K s_sound_impulse_template */
};
HALO2_CHECK_SIZE(struct sound_platform_playback_halo2, 0x34);

/* The map's shared tables, the sound globals tag ('ugh!', K
s_sound_globals). K sound_system_reset_for_map points the sound system at
it (the globals' sound_globals_tag_index) */
struct sound_globals_halo2
{
	struct tag_block_halo2 playback_bounds; /* sound_playback_bounds_halo2 */
	struct tag_block_halo2 playback_parameters; /* sound_playback_parameters_halo2 */
	struct tag_block_halo2 names; /* string ids */
	struct tag_block_halo2 pitch_bounds; /* sound_pitch_bounds_halo2 */
	struct tag_block_halo2 pitch_ranges; /* sound_pitch_range_halo2 */
	struct tag_block_halo2 permutations; /* sound_permutation_halo2 */
	struct tag_block_halo2 platform_playbacks; /* sound_platform_playback_halo2 */
	struct tag_block_halo2 used_permutation_bits; /* bytes: one bit per choice for ranges with a stored mask */
	struct tag_block_halo2 chunks; /* sound_chunk_halo2 */
	struct tag_block_halo2 rate_limits; /* sound_rate_limit_halo2 */
	struct tag_block_halo2 sound_animations; /* K s_sound_animation_block, loaded by the geometry cache */
};
HALO2_CHECK_SIZE(struct sound_globals_halo2, 0x58);
HALO2_CHECK_OFFSET(struct sound_globals_halo2, pitch_ranges.address, 0x24);
HALO2_CHECK_OFFSET(struct sound_globals_halo2, chunks.address, 0x44);
HALO2_CHECK_OFFSET(struct sound_globals_halo2, sound_animations.address, 0x54);

/* ---------- structures: the sound classes */

/* K s_sound_class_ducking: how far a class's level drops in decibels and
how long the drop lasts, in seconds */
struct sound_class_ducking_halo2
{
	real gain;
	real fade_in_time;
	real hold_time;
	real fade_out_time;
};
HALO2_CHECK_SIZE(struct sound_class_ducking_halo2, 0x10);

/* The playback rules for one sound class (K s_sound_class_settings) */
struct sound_class_halo2
{
	short definition_voice_limit;
	short source_voice_limit;
	/* minimum age in milliseconds before a new sound can take over a
	playing sound's voice */
	long preemption_time;
	word flags; /* _sound_class_halo2_shares_object_voice_bit... */
	word behavior; /* _sound_class_halo2_plays_through_pause_bit... */
	short priority;
	short pending_mode; /* K e_sound_class_pending_mode: 0 stop, 1 wait */
	real base_reverb_gain;
	real nonspatial_gain;
	real minimum_distance; /* both distances in world units */
	real maximum_distance;
	long gain_lower; /* real decibel values stored as bits */
	long gain_upper;
	struct sound_class_ducking_halo2 duckings[SOUND_HALO2_AMBIENCE_COUNT];
	real doppler_scale;
	char send_mode; /* K e_sound_class_send_mode: 0 direct, 1 split */
	byte unknown4d[3];
	real obstruction_attenuation_scale;
	real obstruction_rate; /* maximum change per second, no limit at zero or below */
	real occlusion_rate;
};
HALO2_CHECK_SIZE(struct sound_class_halo2, 0x5C);
HALO2_CHECK_OFFSET(struct sound_class_halo2, behavior, 0xA);
HALO2_CHECK_OFFSET(struct sound_class_halo2, pending_mode, 0xE);
HALO2_CHECK_OFFSET(struct sound_class_halo2, base_reverb_gain, 0x10);
HALO2_CHECK_OFFSET(struct sound_class_halo2, nonspatial_gain, 0x14);
HALO2_CHECK_OFFSET(struct sound_class_halo2, maximum_distance, 0x1C);
HALO2_CHECK_OFFSET(struct sound_class_halo2, duckings, 0x28);
HALO2_CHECK_OFFSET(struct sound_class_halo2, doppler_scale, 0x48);
HALO2_CHECK_OFFSET(struct sound_class_halo2, obstruction_attenuation_scale, 0x50);
HALO2_CHECK_OFFSET(struct sound_class_halo2, occlusion_rate, 0x58);

/* the sound classes tag ('sncl', K s_sound_classes_tag): one entry per class */
struct sound_classes_halo2
{
	struct tag_block_halo2 classes; /* sound_class_halo2, SOUND_HALO2_CLASS_COUNT of them */
};
HALO2_CHECK_SIZE(struct sound_classes_halo2, 0x8);

/* ---------- structures: the looping sounds */

/* K s_looping_detail_definition: an occasional sound at a random offset */
struct looping_detail_halo2
{
	long name; /* (ours) a string id: K unknown00 */
	struct tag_reference_halo2 sound; /* K sound_definition_index: the reference's index */
	real period_lower; /* random delay in seconds before a play attempt, including after a skip */
	real period_upper;
	byte unknown14[4];
	unsigned long flags; /* _looping_detail_halo2_..._bit */
	real yaw_lower; /* limits of the random offset: radians, then world units */
	real yaw_upper;
	real pitch_lower;
	real pitch_upper;
	real distance_lower;
	real distance_upper;
};
HALO2_CHECK_OFFSET(struct looping_detail_halo2, sound.index, 0x8);
HALO2_CHECK_OFFSET(struct looping_detail_halo2, flags, 0x18);
HALO2_CHECK_SIZE(struct looping_detail_halo2, 0x34);

/* K s_looping_track_definition. How a track passes from one sound to the
next: without a flag, the next sound follows on the same voice */
struct looping_track_halo2
{
	long name; /* (ours) a string id: K unknown00 */
	unsigned long flags; /* _looping_track_halo2_..._bit */
	long base_gain; /* decibels, stored as the bits of a real */
	real fade_in_duration; /* seconds, as are the durations below */
	real fade_out_duration;
	struct tag_reference_halo2 start_sound;
	struct tag_reference_halo2 loop_sound;
	struct tag_reference_halo2 end_sound;
	struct tag_reference_halo2 alternate_loop_sound;
	struct tag_reference_halo2 alternate_end_sound;
	/* the speakers (K e_sound_speaker_mode) */
	short speaker_mode;
	short unknown3e;
	struct tag_reference_halo2 alternate_start_sound;
	struct tag_reference_halo2 alternate_transition_sound;
	real crossfade_duration;
	real alternate_fade_out_duration;
};
HALO2_CHECK_OFFSET(struct looping_track_halo2, loop_sound.index, 0x20);
HALO2_CHECK_OFFSET(struct looping_track_halo2, speaker_mode, 0x3C);
HALO2_CHECK_SIZE(struct looping_track_halo2, 0x58);

/* A looping sound ('lsnd', K s_looping_sound_tag): repeating tracks with
occasional detail sounds */
struct looping_sound_halo2
{
	unsigned long flags; /* _looping_sound_halo2_..._bit */
	real duration; /* seconds for a detached loop */
	byte unknown08[4];
	real minimum_distance; /* world units, unless the source overrides them */
	real maximum_distance;
	struct tag_reference_halo2 continuous_damage_effect; /* (ours: a 'cdmg' reference on every map) */
	struct tag_block_halo2 tracks; /* looping_track_halo2 */
	struct tag_block_halo2 detail_sounds; /* looping_detail_halo2 */
};
HALO2_CHECK_OFFSET(struct looping_sound_halo2, tracks.count, 0x1C);
HALO2_CHECK_OFFSET(struct looping_sound_halo2, tracks.address, 0x20);
HALO2_CHECK_OFFSET(struct looping_sound_halo2, detail_sounds.address, 0x28);
HALO2_CHECK_SIZE(struct looping_sound_halo2, 0x2C);

/* ---------- structures: a structure's background sounds */

enum
{
	/* the structure BSP's background sounds block (K s_structure_bsp_tag
	background_sound_count, background_sounds at 0xD8), and its sound
	environments' (0xDC) */
	STRUCTURE_BSP_HALO2_BACKGROUND_SOUNDS_OFFSET = 0xD4,
	STRUCTURE_BSP_HALO2_SOUND_ENVIRONMENTS_OFFSET = 0xDC,
};

/* K e_background_sound_flag */
enum
{
	_background_sound_halo2_has_gains_bit = 0, /* otherwise all three gains start at 1 */
	_background_sound_halo2_portal_like_next_bit,
	_background_sound_halo2_outside_like_next_bit,
	_background_sound_halo2_follows_weather_bit,
};

/* A background sound of the level (K s_loop_path_sound): tag names its
loop, detail_tag a second loop (or NONE). A cluster names one by its sound
index. The gains are linear; range is the longest full path at which it is
heard; a fade_time within 0.0001 of zero stands for two seconds */
struct structure_background_sound_halo2
{
	byte unknown00[0x24];
	long tag; /* a looping sound */
	long unknown28;
	long detail_tag;
	byte unknown30[0x44 - 0x30];
	real range;
	unsigned long flags; /* _background_sound_halo2_..._bit */
	real inside;
	real portal;
	real outside;
	real fade_time;
	byte unknown5c[8];
};
HALO2_CHECK_OFFSET(struct structure_background_sound_halo2, tag, 0x24);
HALO2_CHECK_OFFSET(struct structure_background_sound_halo2, range, 0x44);
HALO2_CHECK_SIZE(struct structure_background_sound_halo2, 0x64);

/* A sound environment of the level (K s_listener_environment_definition):
tag names its reverb */
struct structure_sound_environment_halo2
{
	byte unknown00[0x24];
	long tag;
	real radius;
	real transition_time;
	byte unknown30[0x18];
};
HALO2_CHECK_OFFSET(struct structure_sound_environment_halo2, radius, 0x28);
HALO2_CHECK_SIZE(struct structure_sound_environment_halo2, 0x48);

#endif
