/*
UNIT_ANIMATION_HALO2.H

Halo 2's unit animation control (kind 2, docs/halo2-engine.md): what a
unit's base animation is asked to play each tick (the mode from its stance,
the set a biped's movement asks for), when it may change, the weapon's
animation names, and the tick that advances the base channels. The unit's
control block (K s_unit_animation_control, 0x124) is the Xbox's and lies at
the unit's animation_control_offset.

Not here yet, each labeled where Kirk calls it: overlays (aim, look, grip,
the action and flinch channels, the ride overlays), the 13 named poses and
lips, fades, hit reactions, unit actions' animation events and ends,
scripted animations, seats and boarding, the climb offsets and the pose.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/characters/unit_animation_control.cpp, unit_animation_access.cpp,
K/src/animation/unit_animation_layers.cpp; each function cites its
original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __UNIT_ANIMATION_HALO2_H
#define __UNIT_ANIMATION_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "animations/animation_state_halo2.h"

/* ---------- constants */

enum
{
	/* K s_unit_animation_control flags */
	UNIT_ANIMATION_HALO2_HAS_RIDE_OVERLAYS_FLAG = 0x2,
	UNIT_ANIMATION_HALO2_HOLDS_DEATH_POSE_FLAG = 0x4,
	UNIT_ANIMATION_HALO2_RELEASES_ON_END_FLAG = 0x100,
	/* K k_unit_overlay_channel_count, k_cached_pose_count, k_unit_ride_overlay_count, k_unit_fade_count */
	UNIT_ANIMATION_HALO2_OVERLAY_CHANNEL_COUNT = 3,
	UNIT_ANIMATION_HALO2_CACHED_POSE_COUNT = 7,
	UNIT_ANIMATION_HALO2_RIDE_OVERLAY_COUNT = 3,
	UNIT_ANIMATION_HALO2_FADE_COUNT = 5,
	/* K k_stance_preload_requests */
	UNIT_ANIMATION_HALO2_STANCE_PRELOAD_REQUESTS = 4,
	/* K s_unit_animation_control flags: a hit's blend plays (playing_impulse),
	the death's hit came from behind (_unit_hit_from_behind_bit) */
	UNIT_ANIMATION_HALO2_PLAYING_IMPULSE_FLAG = 0x1,
	UNIT_ANIMATION_HALO2_HIT_FROM_BEHIND_FLAG = 0x8,
	/* K's reactions to a hit (damage_report.h), in order; 4 is never chosen */
	_unit_animation_halo2_reaction_none = 0,
	_unit_animation_halo2_reaction_soft = 1,
	_unit_animation_halo2_reaction_hard = 2,
	_unit_animation_halo2_death_grounded = 3,
	_unit_animation_halo2_death_airborne = 5,
	_unit_animation_halo2_death_strong = 6,
	_unit_animation_halo2_death_over_threshold = 7,
	UNIT_ANIMATION_HALO2_REACTION_COUNT = 8,
	/* K s_unit_animation_control flags: a hit reaction plays on the flinch channel */
	UNIT_ANIMATION_HALO2_IS_PLAYING_HIT_REACTION_FLAG = 0x80,
	/* K's overlay channels, in order */
	_unit_animation_halo2_action_channel = 0,
	_unit_animation_halo2_secondary_action_channel,
	_unit_animation_halo2_flinch_channel,
	/* K unit_animation_play_name's overlay_weapon_choice */
	_unit_animation_halo2_action_default = 0, /* the current weapon class and type */
	_unit_animation_halo2_action_use_offhand_weapon = 1,
	_unit_animation_halo2_action_use_primary_weapon = 2, /* the first of two weapons, by its own class */
	_unit_animation_halo2_action_secondary = 3, /* the offhand weapon, on the second action channel */
	/* K s_unit_animation_control flags: the aim and look limits are set */
	UNIT_ANIMATION_HALO2_AIM_LIMITS_FLAG = 0x20,
	UNIT_ANIMATION_HALO2_LOOK_LIMITS_FLAG = 0x40,
	/* K s_unit_animation_control's cached poses, in order */
	_unit_animation_halo2_raised_aim = 0,
	_unit_animation_halo2_lowered_aim,
	_unit_animation_halo2_primary_dual,
	_unit_animation_halo2_secondary_dual,
	_unit_animation_halo2_primary_grip,
	_unit_animation_halo2_secondary_grip,
	_unit_animation_halo2_look,
	/* K unit_animation_control.h: the fades, in order */
	_unit_animation_halo2_fade_weapon_grip = 0,
	_unit_animation_halo2_fade_parent_hold,
	_unit_animation_halo2_fade_weapon_lowering,
	_unit_animation_halo2_fade_look,
	_unit_animation_halo2_fade_aim,
	/* K _aim_limit_*: right and down negative */
	_unit_animation_halo2_aim_limit_right = 0,
	_unit_animation_halo2_aim_limit_left,
	_unit_animation_halo2_aim_limit_down,
	_unit_animation_halo2_aim_limit_up
};

/* ---------- structures */

/* K s_unit_animation_control (unit_animation_access.h) */
struct unit_animation_control_halo2
{
	unsigned short flags; /* UNIT_ANIMATION_HALO2_*_FLAG */
	unsigned char periodic_frame_countdown;
	signed char stance_request_delay;
	real aim_angle_limits[4];
	real look_angle_limits[4];
	byte unknown24[4];
	long attached_object_index;
	long next_mode; /* NONE leaves the requested mode alone */
	byte periodic_layer[0x2C]; /* K s_unit_animation_periodic_layer */
	byte channel_blend[0x20]; /* K s_unit_animation_channel_blend */
	short first_eye_node_index;
	short second_eye_node_index;
	struct animation_blend_counter_halo2 fades[UNIT_ANIMATION_HALO2_FADE_COUNT];
	long saved_primary_weapon_class;
	long offhand_weapon_type;
	struct animation_channel_halo2 channels[UNIT_ANIMATION_HALO2_OVERLAY_CHANNEL_COUNT]; /* action, offhand, flinch */
	struct animation_in_graph_halo2 cached_animations[UNIT_ANIMATION_HALO2_CACHED_POSE_COUNT]; /* _unit_animation_halo2_raised_aim.. */
	struct animation_in_graph_halo2 ride_overlays[UNIT_ANIMATION_HALO2_RIDE_OVERLAY_COUNT];
};
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, attached_object_index, 0x28);
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, next_mode, 0x2C);
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, channel_blend, 0x5C);
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, fades, 0x80);
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, saved_primary_weapon_class, 0x94);
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, channels, 0x9C);
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, cached_animations, 0xFC);
HALO2_CHECK_OFFSET(struct unit_animation_control_halo2, ride_overlays, 0x118);
HALO2_CHECK_SIZE(struct unit_animation_control_halo2, 0x124);

/* what a unit's tick asks its base animation for (K's three-word
animation_request: the mode, the set, then the allow-idle and crouched
bytes); NONE or 0 asks for nothing */
struct unit_animation_request_halo2
{
	long mode;
	long set;
	boolean allow_idle;
	boolean crouched;
};

/* ---------- prototypes/UNIT_ANIMATION_HALO2.C */

/* the unit's control block, NULL without one */
struct unit_animation_control_halo2 *unit_animation_halo2_control(long unit_index);

/* K unit_animation_reset (unit_animation_control.cpp @retail 0x10f260) */
void unit_animation_halo2_reset(long unit_index);
/* K unit_animation_is_seat_entry (@retail 0xc7070), the entries' names in
K's table order (UNIT_ANIMATION_HALO2_SEAT_ENTRY_COUNT), and K
unit_animation_get_start_matrix (@retail 0x10f9b0) */
enum { UNIT_ANIMATION_HALO2_SEAT_ENTRY_COUNT = 5 };
boolean unit_animation_halo2_is_seat_entry(long unit_index);
long unit_animation_halo2_seat_entry_name(long index);
boolean unit_animation_halo2_get_start_matrix(long unit_index, long mode, long set, long lookup_flags,
	real_matrix4x3 *matrix, boolean use_default_weapon_class);
/* K unit_animation_get_current_names (unit_animation_layers.cpp @retail 0x10f630) */
boolean unit_animation_halo2_get_current_names(long unit_index, long *mode, long *set);
/* K unit_animation_mode_from_stance (@retail 0x10eef0): the mode the
unit's stance asks for (no_request: without counting a change) */
long unit_animation_halo2_mode_from_stance(long unit_index, boolean crouched, boolean no_request);
/* K unit_animation_base_change (@retail 0x10f430) */
boolean unit_animation_halo2_base_change(long unit_index, long mode, long weapon_class, long weapon_type, long set,
	real blend, boolean force, long flags);
/* K unit_animation_set_weapon (@retail 0x10fd40) */
boolean unit_animation_halo2_set_weapon(long unit_index, long weapon_type, long weapon_class, boolean primary);
/* K unit_animation_supports_weapon (@retail 0x10fcd0) */
boolean unit_animation_halo2_supports_weapon(long unit_index, long mode, long weapon_class, long weapon_type);
/* K unit_animation_advance_channels (@retail 0x111650): TRUE while any
animation runs */
boolean unit_animation_halo2_advance_channels(long unit_index, struct unit_animation_request_halo2 const *request);

/* K unit_animation_play_name (@retail 0x113e90): the named set as an
action overlay (overlay_weapon_choice picks the weapon and channel), else
as the base set; blend in seconds. TRUE if the overlay starts, the base
already has that set or the base change works; output gets the channel */
boolean unit_animation_halo2_play_name(long unit_index, long name, real blend, struct animation_channel_halo2 **output,
	long overlay_weapon_choice);

/* K unit_animation_play_hit_reaction (@retail 0x10ff40): the flinch or
death for a hit (type _unit_animation_halo2_reaction_*) from the side (K's
hit sides, animation_state_halo2.h) with the variant; TRUE if an indexed
clip starts or the base set is taken. played_indexed_animation is TRUE
only for an indexed clip; the found side and variant go to the outputs */
boolean unit_animation_halo2_play_hit_reaction(long unit_index, long type, short side, short variant,
	boolean *played_indexed_animation, short *side_out, short *variant_out);
/* K unit_is_playing_hit_reaction (unit_animation_access.cpp @retail 0x10f890) */
boolean unit_animation_halo2_is_playing_hit_reaction(long unit_index);
/* K unit_animation_get_elapsed_time (@retail 0x10f690) and
unit_animation_get_event_time (@retail 0x10f7f0): the base clip's place
(and length) in seconds; its first primary event's, -1 without one */
real unit_animation_halo2_get_elapsed_time(long unit_index, real *duration);
real unit_animation_halo2_get_event_time(long unit_index);

/* K unit_animation_find_overlays (@retail 0x113410): the aim, look, grip and
weapon poses for the unit's set and weapons. (The default overlay and the
ride overlays are not here: with the overlay channels) */
void unit_animation_halo2_find_overlays(long unit_index);
/* K unit_adjust_node_matrices (@retail 0x1130f0): the hand's reach for the
held weapon and the ride's markers, after the nodes are built */
void unit_animation_halo2_adjust_node_matrices(long unit_index, long node_count, real_matrix4x3 *nodes);
/* K unit_adjust_node_orientations (@retail 0x112070), the unit type's
callback: the action and flinch channels, the dual weapon poses, the aim
and look, and the grips over the pose. (The default overlay by the
sound's weight and the ride overlays are not here: with the lips and the
seats) */
void unit_animation_halo2_adjust_node_orientations(long unit_index, unsigned long const *node_mask, long node_count,
	struct animation_orientation_halo2 *orientations);

/* K unit_animation_blocks_new_action (unit_animation_control.cpp @retail
0x110ab0): a new action must wait for the base set or overlay playing
(a player can start early by the interrupt event or ready weapons) */
boolean unit_animation_halo2_blocks_new_action(long unit_index);
/* K unit_animation_is_playing_name (@retail 0x114040): either action
overlay's set, or the base set, is the name (the map's id) */
boolean unit_animation_halo2_is_playing_name(long unit_index, long name);
/* K unit_animation_has_action (unit_animation_access.cpp @retail 0x10f340):
the graph has a base clip of the set (the map's id) in the mode with the
unit's weapon */
boolean unit_animation_halo2_has_action(long unit_index, long mode, long set);
/* the test at the head of K actor_plan_grenade_throw (actor_grenade_preparation.cpp
@retail 0x255b10): a throw overlay for the stored names, or a throw action */
boolean unit_animation_halo2_has_throw_animation(long unit_index);
/* (ours) HALO_H2_ENGINE_ANIMATION_TRACE=<file>: a line per biped per tick
with its base channel (graph, clip, its name, frame, rate), the state's
mode and set, the slow stride's weight and the position; "end N lines hash
X" closes it */
void unit_animation_halo2_trace_open(void);
void unit_animation_halo2_trace_tick(void);
unsigned long unit_animation_halo2_trace_digest(long *lines);
void unit_animation_halo2_trace_close(void);

#endif

#endif
