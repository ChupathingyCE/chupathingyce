/*
ANIMATION_STATE_HALO2.H

Halo 2's animation playback (kind 2, docs/halo2-engine.md): a channel plays
one clip at 30 frames a second times its rate, and an object's animation
state keeps three of them (the base clip, the slower stride blended with
it by speed, and the transition into the base clip) with the names its
clips were found by. Units and bipeds choose what plays
(unit_animation_halo2.c); the state advances it a tick at a time and reads
the movement each frame stores, which moves the bipeds without player
speeds.

The records are the Xbox's (K c_animation_channel 0x20, s_animation_state
0x90): the state lies in the object's animation state block (object+0x128
gives its offset), so saves keep Kirk's layout.

Names are the map's string ids; Kirk's constants are resolved
(string_id_halo2_resolve) before they are compared.

Not here yet, each labeled where Kirk calls it: transitions (K
transition_find, transition_offset_compute: the state plays as Kirk's does
with g_animation_transitions_enabled false), the pose blend's counters,
event callbacks (sounds and effects: frame events are still counted),
resource requests (the animation cache reads a clip when its bytes are
wanted), overlays, hit reactions. The pose is sampled (animation_state_halo2_sample) over
animation_codecs_halo2.c.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/animation/animation_playback_sampling.cpp, animation_state.cpp,
animation_movement_input.cpp, animation_channel_state.cpp,
animation_channel_status.cpp; each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __ANIMATION_STATE_HALO2_H
#define __ANIMATION_STATE_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "animations/animation_graph_halo2.h"

/* ---------- constants */

/* K animation_graph_lookups.h k_animation_frames_per_second, animation_sampling.h
k_animation_epsilon */
#define ANIMATION_HALO2_FRAMES_PER_SECOND 30.0f
#define ANIMATION_HALO2_EPSILON 0.0001f

enum
{
	/* K c_animation_channel.flags (animation_playback_sampling.h) */
	ANIMATION_CHANNEL_HALO2_PLAYS_FLAG = 0x1,
	ANIMATION_CHANNEL_HALO2_LOOPS_FLAG = 0x2,
	ANIMATION_CHANNEL_HALO2_REFRESH_FRAME_ON_START_FLAG = 0x4,
	ANIMATION_CHANNEL_HALO2_RESETS_RATE_FLAG = 0x8,
	ANIMATION_CHANNEL_HALO2_PICKS_VARIANT_FLAG = 0x10,
	ANIMATION_CHANNEL_HALO2_PICKS_VARIANT_ON_LOOP_FLAG = 0x20,
	ANIMATION_CHANNEL_HALO2_INTERPOLATES_FLAG = 0x40,
	ANIMATION_CHANNEL_HALO2_WITHOUT_FRAME_EVENTS_FLAG = 0x80,
	ANIMATION_CHANNEL_HALO2_WITHOUT_SOUNDS_FLAG = 0x100,
	ANIMATION_CHANNEL_HALO2_WITHOUT_EFFECTS_FLAG = 0x200,
	ANIMATION_CHANNEL_HALO2_SCRIPTED_FLAG = 0x4000,
	ANIMATION_CHANNEL_HALO2_STARTS_LATE_FLAG = 0x8000,
	ANIMATION_CHANNEL_HALO2_WITHOUT_EVENTS_MASK = 0x380,
	ANIMATION_CHANNEL_HALO2_RIGHT_ARM_ONLY_FLAG = 0x400,
	ANIMATION_CHANNEL_HALO2_LEFT_ARM_ONLY_FLAG = 0x800, /* over the right arm */
	/* K k_channel_normal_ticks_per_second */
	ANIMATION_CHANNEL_HALO2_NORMAL_TICKS_PER_SECOND = 30,
	/* K k_channel_usual_flags */
	ANIMATION_CHANNEL_HALO2_USUAL_FLAGS = 0x3F,

	/* K c_animation_channel.status_flags */
	ANIMATION_CHANNEL_HALO2_IS_PAUSED_FLAG = 0x1,
	ANIMATION_CHANNEL_HALO2_IS_ENDING_FLAG = 0x2,
	ANIMATION_CHANNEL_HALO2_HAS_LOOPED_FLAG = 0x4,
	ANIMATION_CHANNEL_HALO2_HAS_ENDED_FLAG = 0x8,
	ANIMATION_CHANNEL_HALO2_STANDS_STILL_MASK = 0x9,
	ANIMATION_CHANNEL_HALO2_IS_AT_END_MASK = 0xA,

	/* K e_channel_source_kind */
	_animation_channel_halo2_source_animation = 0,
	_animation_channel_halo2_source_overlay,
	_animation_channel_halo2_source_indexed,
	_animation_channel_halo2_source_transition,
	_animation_channel_halo2_source_suspension,
	_animation_channel_halo2_source_function,

	/* K k_hit_variant_count, k_hit_side_count (animation_state.cpp) */
	ANIMATION_HALO2_HIT_VARIANT_COUNT = 11,
	ANIMATION_HALO2_HIT_SIDE_COUNT = 4,
	/* K's hit sides (animation_state.h): a hit reaction's item in its set */
	_animation_halo2_hit_front = 0,
	_animation_halo2_hit_positive_angle,
	_animation_halo2_hit_negative_angle,
	_animation_halo2_hit_back,
	/* K _animation_event_primary (animation_graph_lookups.h) */
	ANIMATION_HALO2_EVENT_PRIMARY = 0,

	/* K the channels of an s_animation_state */
	_animation_state_halo2_channel_base = 0,
	_animation_state_halo2_channel_slow_movement,
	_animation_state_halo2_channel_transition,
	ANIMATION_STATE_HALO2_CHANNEL_COUNT,

	/* K s_animation_state.flags */
	ANIMATION_STATE_HALO2_IS_FROZEN_FLAG = 0x1,
	ANIMATION_STATE_HALO2_HAS_FIXED_SEED_FLAG = 0x2,
	ANIMATION_STATE_HALO2_BLEND_FORBIDDEN_FLAG = 0x10,
	ANIMATION_STATE_HALO2_SECOND_LEADS_FLAG = 0x20,

	/* K s_animation_state.transition_flags */
	ANIMATION_STATE_HALO2_TRANSITION_WAITS_FOR_EVENT_FLAG = 0x1,
	ANIMATION_STATE_HALO2_TRANSITION_HAS_OFFSET_FLAG = 0x2,

	/* K animation_lookup and animation_set's options */
	ANIMATION_SET_HALO2_IS_UNUSED_FLAG = 0x1,
	ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG = 0x2,
	ANIMATION_SET_HALO2_ACCEPTS_NAMES_FLAG = 0x4,
	ANIMATION_SET_HALO2_ONLY_LOOKS_UP_FLAG = 0x8,
	ANIMATION_SET_HALO2_CLEARS_FIRST_FLAG = 0x10,
	ANIMATION_SET_HALO2_KEEPS_FRACTION_FLAG = 0x20,
	ANIMATION_SET_HALO2_REVERSES_FRACTION_FLAG = 0x40,
	ANIMATION_SET_HALO2_WITHOUT_MOVEMENT_BLEND_FLAG = 0x100,
	ANIMATION_SET_HALO2_WITHOUT_TRANSITION_FLAG = 0x200,
	ANIMATION_SET_HALO2_MAY_WAIT_FLAG = 0x400,

	/* K e_animation_blend_curve */
	_animation_blend_halo2_linear = 0,
	_animation_blend_halo2_smoothstep,
	_animation_blend_halo2_quintic,
	_animation_blend_halo2_quadratic_out,
	_animation_blend_halo2_cubic_out,

	/* K s_blend_counter blend_flags (animation_state.h), k_blend_tick_limit */
	ANIMATION_BLEND_COUNTER_HALO2_COUNTS_UP_FLAG = 0x1,
	ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG = 0x2,
	ANIMATION_BLEND_COUNTER_HALO2_TICK_LIMIT = 0x7F,

	/* K s_animation.playback_flags bits */
	ANIMATION_HALO2_DISABLES_BLEND_IN_FLAG = 0x1,
	ANIMATION_HALO2_DISABLES_BLEND_OUT_FLAG = 0x2,
	ANIMATION_HALO2_DISABLES_TRANSITION_OFFSET_FLAG = 0x40
};

/* ---------- structures */

/* K c_animation_channel: one clip and its playback position */
struct animation_channel_halo2
{
	long graph_tag_index; /* NONE on an empty channel */
	struct animation_in_graph_halo2 animation_id;
	long set_id; /* the set or name the clip was found by, NONE */
	signed char item_index;
	signed char animation_index;
	short source_kind; /* _animation_channel_halo2_source_*, NONE */
	unsigned char delay_ticks;
	unsigned char status_flags; /* ANIMATION_CHANNEL_HALO2_IS_* */
	unsigned short flags; /* ANIMATION_CHANNEL_HALO2_*_FLAG */
	short triggered_events; /* the frame events of the last advance, (1 << type) */
	short remaining_events;
	real rate; /* 1 plays 30 frames a second */
	real frame_position;
};
HALO2_CHECK_OFFSET(struct animation_channel_halo2, delay_ticks, 0x10);
HALO2_CHECK_OFFSET(struct animation_channel_halo2, rate, 0x18);
HALO2_CHECK_SIZE(struct animation_channel_halo2, 0x20);

/* K s_animation_blend_counter */
struct animation_blend_counter_halo2
{
	unsigned char progress_ticks;
	unsigned char duration_ticks;
	unsigned char curve_type;
	unsigned char blend_flags;
};
HALO2_CHECK_SIZE(struct animation_blend_counter_halo2, 0x4);

/* K s_animation_names */
struct animation_names_halo2
{
	long mode;
	long weapon_class;
	long weapon_type;
	long set;
};
HALO2_CHECK_SIZE(struct animation_names_halo2, 0x10);

/* K s_animation_state: playback for one object */
struct animation_state_halo2
{
	struct animation_channel_halo2 channels[ANIMATION_STATE_HALO2_CHANNEL_COUNT];
	struct animation_blend_counter_halo2 second_blend;
	struct animation_blend_counter_halo2 pose_blend;
	long graph_tag_index; /* NONE after reset */
	unsigned short flags; /* ANIMATION_STATE_HALO2_*_FLAG */
	unsigned short transition_flags;
	struct animation_names_halo2 current; /* K stored_names: current_mode, _weapon_class, _weapon_type, _set */
	real movement_blend; /* the slow stride's weight */
	real_vector3d transition_offset;
};
HALO2_CHECK_OFFSET(struct animation_state_halo2, graph_tag_index, 0x68);
HALO2_CHECK_OFFSET(struct animation_state_halo2, current, 0x70);
HALO2_CHECK_OFFSET(struct animation_state_halo2, movement_blend, 0x80);
HALO2_CHECK_SIZE(struct animation_state_halo2, 0x90);

/* ---------- prototypes/ANIMATION_STATE_HALO2.C */

/* K animation_channel_has_animation (animation_channel_state.cpp): a graph and a clip */
boolean animation_channel_halo2_valid(struct animation_channel_halo2 const *channel);
/* K animation_channel_is_stopped (animation_channel_status.cpp) */
boolean animation_channel_halo2_is_stopped(struct animation_channel_halo2 const *channel);
/* K c_animation_channel::reset (@retail 0x1c6340) and clear (@retail 0x1c63f0) */
void animation_channel_halo2_reset(struct animation_channel_halo2 *channel);
void animation_channel_halo2_clear(struct animation_channel_halo2 *channel);
/* K c_animation_channel::animation_channel_get_clip (@retail 0x1c6440): the
clip's entry, NULL for an empty channel */
struct animation_halo2 *animation_channel_halo2_get_clip(struct animation_channel_halo2 const *channel);
/* K c_animation_channel::set_frame_position (@retail 0x1c6560), set_frame_last
(@retail 0x1c6500) */
void animation_channel_halo2_set_frame_position(struct animation_channel_halo2 *channel, real frame);
void animation_channel_halo2_set_frame_last(struct animation_channel_halo2 *channel);
/* K c_animation_channel::get_frame_ratio (@retail 0x1c6e30) */
real animation_channel_halo2_get_frame_ratio(struct animation_channel_halo2 const *channel);
/* K c_animation_channel::movement_rate_get (@retail 0x1c6d00): the current
whole frame's movement and turn, per second at the channel's rate */
void animation_channel_halo2_movement_rate_get(struct animation_channel_halo2 const *channel, real_vector3d *velocity,
	real *turn_rate);

/* K s_animation_state::reset (@retail 0x1cafc0) */
void animation_state_halo2_reset(struct animation_state_halo2 *state);
/* K s_animation_state::initialize (@retail 0x1cb0d0): FALSE (and nothing
set) if the graph's nodes aren't the model's (K scenery_animation.cpp
animation_graph_fits_model); model_tag_index NONE skips that test */
boolean animation_state_halo2_initialize(struct animation_state_halo2 *state, long graph_tag_index, long model_tag_index,
	boolean use_fixed_seed);
/* K s_animation_state::channels_clear_partial (@retail 0x1cb0a0), channels_clear (@retail 0x1ccba0) */
void animation_state_halo2_channels_clear_partial(struct animation_state_halo2 *state);
void animation_state_halo2_channels_clear(struct animation_state_halo2 *state);
/* K s_animation_state::names_resolve (@retail 0x1cc2f0) */
void animation_state_halo2_names_resolve(struct animation_state_halo2 *state, struct animation_names_halo2 *names,
	long mode, long weapon_class, long weapon_type, long set);
/* K s_animation_state::animation_matrix_get (@retail 0x1cbf50) and
animation_velocity_get (@retail 0x1cbfd0): the root's matrix at a time, and
its velocity over the frame ending then */
void animation_state_halo2_animation_matrix_get(struct animation_state_halo2 const *state,
	struct animation_in_graph_halo2 animation_id, real seconds, real_matrix4x3 *matrix);
void animation_state_halo2_animation_velocity_get(struct animation_state_halo2 const *state,
	struct animation_in_graph_halo2 animation_id, real seconds, real rate, real_vector3d *velocity);
/* K s_animation_state::animation_lookup (@retail 0x1cc3f0) */
boolean animation_state_halo2_animation_lookup(struct animation_state_halo2 *state, struct animation_names_halo2 *names,
	struct animation_names_halo2 *found, long mode, long weapon_class, long weapon_type, long set, long lookup_flags,
	struct animation_in_graph_halo2 *result);
/* K s_animation_state::animation_get (@retail 0x1cb970): a set's base clip in
the current mode */
struct animation_in_graph_halo2 animation_state_halo2_animation_get(struct animation_state_halo2 *state, long set,
	long weapon_class, long weapon_type);
/* K s_animation_state::animation_set (@retail 0x1cd070) */
boolean animation_state_halo2_animation_set(struct animation_state_halo2 *state, long mode, long weapon_class,
	long weapon_type, long set, long state_flags, long channel_flags);
/* K s_animation_state::update (@retail 0x1cb710), without the event
callback (frame events are still counted). A transition's end blends the
pose from the object's current orientations, saved to previous */
boolean animation_state_halo2_update(struct animation_state_halo2 *state, long node_count,
	struct animation_orientation_halo2 *previous_orientations,
	struct animation_orientation_halo2 const *current_orientations);
/* K animation_state_begin_pose_blend (@retail 0x1cb5f0): save the current
pose to blend from over the seconds; FALSE without nodes, for no time or
while a longer blend remains */
boolean animation_state_halo2_begin_pose_blend(struct animation_state_halo2 *state, real seconds, long node_count,
	struct animation_orientation_halo2 *previous_orientations,
	struct animation_orientation_halo2 const *current_orientations);
/* K s_animation_state::blend_counters_update (@retail 0x1cd4e0): advance
both counters; a finished pose blend resets */
boolean animation_state_halo2_blend_counters_update(struct animation_state_halo2 *state);
/* K s_animation_state::current_animation_get (@retail 0x1cd510) */
struct animation_in_graph_halo2 animation_state_halo2_current_animation_get(struct animation_state_halo2 *state);
/* K s_animation_state::movement_rate_get (@retail 0x1cd6c0): zero while the
object's awake_ticks count (object_index NONE skips that) */
void animation_state_halo2_movement_rate_get(struct animation_state_halo2 *state, long object_index,
	real_vector3d *velocity, real *turn_rate);
/* K animation_blend_by_speed (@retail 0x1cd8a0), animation_blend_by_input
(animation_movement_input.cpp @retail 0x1cdb00) */
boolean animation_state_halo2_blend_by_speed(struct animation_state_halo2 *state, long object_index,
	real_vector3d const *velocity);
boolean animation_state_halo2_blend_by_input(struct animation_state_halo2 *state, long object_index,
	real_vector3d const *control);

struct animation_orientation_halo2;

/* K c_animation_channel::sample (@retail 0x1c6f60) and
s_animation_state::sample (@retail 0x1cd590): the channel's or the
state's pose, by weight, onto transforms (animation_codecs_halo2.h) */
void animation_channel_halo2_sample(struct animation_channel_halo2 const *channel, real weight,
	unsigned long const *node_mask, long node_count, struct animation_orientation_halo2 *transforms);
void animation_state_halo2_sample(struct animation_state_halo2 const *state, real weight,
	unsigned long const *node_mask, long node_count, struct animation_orientation_halo2 *transforms);

/* K c_animation_channel::sample_aiming (@retail 0x1c7100): an aiming grid's
pose for a yaw (negative right) and pitch (negative down) in radians */
void animation_channel_halo2_sample_aiming(struct animation_channel_halo2 const *channel, real yaw, real pitch,
	real weight, unsigned long const *node_mask, long node_count, struct animation_orientation_halo2 *transforms);
/* K s_animation_state::channel_play (@retail 0x1cb490) */
boolean animation_state_halo2_channel_play(struct animation_state_halo2 *state, struct animation_channel_halo2 *channel,
	struct animation_in_graph_halo2 animation_id, unsigned long channel_flags);
/* K s_animation_state::overlay_play (animation_state.h, inline over
overlay_play_for_class @retail 0x1cb520): the set's overlay for the mode
and weapon (NONE or current names the state's) onto the channel */
/* K s_animation_state::channel_start (channel_start_out_of_line.h): the
clip on the channel, with how it was found (set, item and clip indices,
source kind, NONE unused) */
boolean animation_state_halo2_channel_start(struct animation_state_halo2 *state, struct animation_channel_halo2 *channel,
	struct animation_in_graph_halo2 animation_id, long set_id, signed char item_index, signed char animation_index,
	signed char source_kind, unsigned long channel_flags);
/* K s_animation_state::channel_play_indexed (@retail 0x1cbb50) and
play_indexed (@retail 0x1cbcb0): a hit reaction's clip of the set by side
and variant, with their fallbacks, onto the channel or the base channel;
the found side and variant to the outputs (each may be NULL) */
boolean animation_state_halo2_channel_play_indexed(struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel, long set, short hit_side, short hit_variant, short *found_hit_side,
	short *found_hit_variant);
boolean animation_state_halo2_play_indexed(struct animation_state_halo2 *state, long set, short hit_side,
	short hit_variant, short *found_hit_side, short *found_hit_variant);
/* K c_animation_channel::get_event_time (@retail 0x1c6ee0): seconds to the
clip's first primary event, -1 without one */
real animation_channel_halo2_get_event_time(struct animation_channel_halo2 const *channel);
boolean animation_state_halo2_overlay_play(struct animation_state_halo2 *state, struct animation_channel_halo2 *channel,
	unsigned long channel_flags, long set, long weapon_class, long weapon_type);
/* K s_animation_state::channel_update (@retail 0x1cb5b0): one tick of a
channel of the state's graph unless the state is frozen; FALSE without a
graph or clip */
boolean animation_state_halo2_channel_update(struct animation_state_halo2 *state, struct animation_channel_halo2 *channel);
/* K c_animation_channel::allows_blend_in (@retail 0x1c7300) and
channel_allows_blend_out: TRUE without a clip */
boolean animation_channel_halo2_allows_blend_in(struct animation_channel_halo2 const *channel);
boolean animation_channel_halo2_allows_blend_out(struct animation_channel_halo2 const *channel);
/* K s_animation_state::overlay_or_animation_get (@retail 0x1cbad0): the
set's overlay, else its base clip; NONE or current names the state's
weapon */
struct animation_in_graph_halo2 animation_state_halo2_overlay_or_animation_get(struct animation_state_halo2 *state,
	long weapon_class, long set, long weapon_type);

/* K animation_blend_counter_set (animation_blend_counter.cpp @retail
0x1d9240): seconds rounded to ticks (1 to 127, one less stored; one tick
or less disables it), a new blend one tick along, a changed one rescaled */
void animation_blend_counter_halo2_set(struct animation_blend_counter_halo2 *counter, boolean counts_up, real duration);
/* K animation_blend_counter_advance (@retail 0x1d9320): TRUE for a tick of
an enabled, unfinished blend */
boolean animation_blend_counter_halo2_advance(struct animation_blend_counter_halo2 *counter);
/* K animation_blend_get_weight (@retail 0x1d9370): 0 to 1 by the curve */
real animation_blend_counter_halo2_get_weight(struct animation_blend_counter_halo2 const *counter);
/* K animation_blend_node_orientations (@retail 0x1d9470): previous toward
orientations by the counter's weight, in place */
void animation_blend_halo2_node_orientations(struct animation_blend_counter_halo2 const *counter, long node_count,
	unsigned long const *node_mask, struct animation_orientation_halo2 const *previous,
	struct animation_orientation_halo2 *orientations);

/* (the devices', devices_halo2.c) K s_animation_state::channel_play_named
(@retail 0x1cb4c0) (overlay_play_for_class is declared above),
c_animation_channel::set_frame_ratio (@retail 0x1c6620) and
set_frame_ratio_and_advance (@retail 0x1c6920) */
boolean animation_state_halo2_channel_play_named(struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel, long name, unsigned long channel_flags);
void animation_channel_halo2_set_frame_ratio(struct animation_channel_halo2 *channel, real ratio);
/* K c_animation_channel::sample_ratio (@retail 0x1c7200) */
void animation_channel_halo2_sample_ratio(struct animation_channel_halo2 const *channel, real ratio, real weight,
	long node_count, struct animation_orientation_halo2 *transforms, unsigned long const *node_mask);
void animation_channel_halo2_set_frame_ratio_and_advance(struct animation_channel_halo2 *channel, real ratio,
	struct animation_state_halo2 const *state);

/* (ours) an object's animation state, NULL without one */
struct animation_state_halo2 *animation_state_halo2_get(long object_index);

#endif

#endif
