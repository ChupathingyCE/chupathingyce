/*
ANIMATION_STATE_HALO2.C

Halo 2's animation channels and states (animation_state_halo2.h). Each
function cites its original in Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, GPL-3.0-or-later).

What Kirk's does that isn't here yet, each with its system:
- the event callback (K object_play_animation_event: the clips' sounds and
  effects); frame events are still counted in triggered_events;
- resource requests (K resources_request, animation_touch): the animation
  cache reads a clip's data when its bytes are wanted.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "animations/animation_state_halo2.h"
#include "animations/animation_codecs_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <float.h>
#include <math.h>
#include <string.h>

/* ---------- constants */

/* K animation_state.cpp */
#define ANIMATION_STATE_HALO2_BASE_LEADS_BELOW 0.45f
#define ANIMATION_STATE_HALO2_SLOW_LEADS_ABOVE 0.55f
#define ANIMATION_STATE_HALO2_MOVEMENT_BLEND_FULL 0.9999f
#define ANIMATION_STATE_HALO2_MOVEMENT_BLEND_BIAS_SCALE 1.0002f
#define ANIMATION_STATE_HALO2_MOVEMENT_BLEND_KEPT 0.9f
#define ANIMATION_STATE_HALO2_MOVEMENT_BLEND_TAKEN 0.1f
#define ANIMATION_STATE_HALO2_NEARLY_FULL_RATE 0.9f

enum
{
	/* K animation_playback_sampling.cpp: k_channel_starts_late_flag to a two-tick delay */
	ANIMATION_CHANNEL_HALO2_START_DELAY_SHIFT = 14,
	ANIMATION_CHANNEL_HALO2_START_DELAY_TICKS = 2,
	/* K square_root_estimate.h k_square_root_exponent_bias */
	ANIMATION_HALO2_SQUARE_ROOT_EXPONENT_BIAS = 0x1FC00000
};

/* K g_animation_movement_blend_enabled and g_animation_transitions_enabled,
both true */
static boolean const animation_halo2_movement_blend_enabled = TRUE;
static boolean const animation_halo2_transitions_enabled = TRUE;

/* K animation_state.cpp k_transition_end_blend_seconds; the transition kinds
and k_transition_event_frame_window; animation_graph_lookups.h
_animation_event_first_transition */
#define ANIMATION_STATE_HALO2_TRANSITION_END_BLEND_SECONDS 0.267f
enum
{
	_animation_transition_halo2_without_event = 0,
	_animation_transition_halo2_on_first_event = 1,
	_animation_transition_halo2_on_fourth_event = 4,
	ANIMATION_TRANSITION_HALO2_EVENT_FRAME_WINDOW = 3,
	_animation_event_halo2_first_transition = 5
};

/* ---------- private code */

#define ANIMATION_HALO2_ID(name) string_id_halo2_resolve(_halo2##name)

static struct animation_in_graph_halo2 animation_state_halo2_none(
	void)
{
	struct animation_in_graph_halo2 none;

	none.graph_index = NONE;
	none.index = NONE;
	return none;
}

static boolean animation_in_graph_halo2_equal(
	struct animation_in_graph_halo2 a,
	struct animation_in_graph_halo2 b)
{
	return a.graph_index == b.graph_index && a.index == b.index;
}

static real animation_halo2_pin(
	real value,
	real lower,
	real upper)
{
	return value < lower ? lower : value > upper ? upper : value;
}

static real animation_halo2_seconds_per_tick(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time->seconds_per_tick : 1.0f / 30.0f;
}

static real animation_halo2_magnitude(
	real_vector3d const *vector)
{
	return (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);
}

/* K c_animation_channel_get_graph (@retail 0x1c6bb0): the clip's own or
inherited graph */
static struct animation_graph_halo2 *animation_channel_halo2_get_graph(
	struct animation_channel_halo2 const *channel)
{
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(channel->graph_tag_index);

	if (channel->animation_id.graph_index != NONE)
		return animation_graph_halo2_inherited(graph, channel->animation_id.graph_index);
	return graph;
}

/* K c_animation_channel_data_get (@retail 0x1c7380) */
static boolean animation_channel_halo2_data_get(
	struct animation_channel_halo2 const *channel,
	struct animation_data_halo2 *data)
{
	return animation_graph_halo2_codec_input(data, animation_graph_halo2_get(channel->graph_tag_index),
		channel->animation_id);
}

/* K c_animation_channel::set (@retail 0x1c6470) */
static boolean animation_channel_halo2_set(
	struct animation_channel_halo2 *channel,
	long graph_tag_index,
	unsigned short flags,
	struct animation_in_graph_halo2 animation_id,
	long set_id,
	signed char item_index,
	signed char animation_index,
	signed char source_kind)
{
	if (graph_tag_index == NONE || animation_id.index == NONE)
		return FALSE;
	channel->delay_ticks = 0;
	channel->status_flags = 0;
	channel->graph_tag_index = graph_tag_index;
	channel->animation_id = animation_id;
	channel->triggered_events = 0;
	channel->remaining_events = 0;
	channel->set_id = set_id;
	channel->item_index = item_index;
	channel->flags = flags;
	channel->animation_index = animation_index;
	channel->frame_position = 0.0f;
	channel->rate = 1.0f;
	channel->source_kind = source_kind;
	channel->delay_ticks = (unsigned char)((flags >> ANIMATION_CHANNEL_HALO2_START_DELAY_SHIFT) &
		ANIMATION_CHANNEL_HALO2_START_DELAY_TICKS);
	return TRUE;
}

/* K c_animation_channel::update_events (@retail 0x1c69b0) */
static void animation_channel_halo2_update_events(
	struct animation_channel_halo2 *channel)
{
	struct animation_halo2 *animation;
	real position, end, lower, upper;
	long i;

	channel->remaining_events = 0;
	if (channel->animation_id.index == NONE || !(animation = animation_channel_halo2_get_clip(channel)))
		return;
	position = channel->frame_position;
	end = channel->rate > 0.0f ? (real)animation->frame_count + 1.0f : 0.0f;
	lower = position > end ? end : position;
	upper = position > end ? position : end;
	for (i = 0; i < animation->events.count; i++)
	{
		struct animation_event_halo2 const *event = TAG_BLOCK_HALO2_GET(&animation->events, i, struct animation_event_halo2);
		real frame;

		if (!event || event->type < 0 || event->type >= 16)
			continue;
		frame = (real)event->frame;
		if (lower == channel->frame_position)
		{
			if (frame > lower && upper >= frame)
				channel->remaining_events |= (short)(1 << event->type);
		}
		else if (frame >= lower && upper > frame)
		{
			channel->remaining_events |= (short)(1 << event->type);
		}
	}
}

/* K animation_events_dispatch (@retail 0x1c7450), its frame events: their
types as bits, the lower frame counted and the higher not. (The sounds and
effects go to the callback, which comes with the object's events) */
static long animation_halo2_events_dispatch(
	struct animation_halo2 const *animation,
	unsigned long flags,
	real previous_frame,
	real next_frame)
{
	real lower = previous_frame > next_frame ? next_frame : previous_frame;
	real upper = previous_frame > next_frame ? previous_frame : next_frame;
	long events = 0, i;

	if (flags & ANIMATION_CHANNEL_HALO2_WITHOUT_FRAME_EVENTS_FLAG)
		return 0;
	for (i = 0; i < animation->events.count; i++)
	{
		struct animation_event_halo2 const *event = TAG_BLOCK_HALO2_GET(&animation->events, i, struct animation_event_halo2);
		real frame;

		if (!event || event->type < 0 || event->type >= 16)
			continue;
		frame = (real)event->frame;
		if (frame >= lower && upper > frame)
			events |= 1L << event->type;
	}
	return events;
}

/* K s_animation_state::variant_get (@retail 0x1cb3b0) */
static struct animation_in_graph_halo2 animation_state_halo2_variant_get(
	struct animation_state_halo2 const *state,
	struct animation_in_graph_halo2 animation_id)
{
	struct animation_graph_halo2 *graph;

	if (animation_id.index == NONE || !(graph = animation_graph_halo2_get(state->graph_tag_index)))
		return animation_id;
	return animation_graph_halo2_choose_variant(graph, animation_id,
		(state->flags & ANIMATION_STATE_HALO2_HAS_FIXED_SEED_FLAG) != 0);
}

/* K c_animation_channel_advance (@retail 0x1c66a0): toward a frame, the
end stopping or looping once; a loop to frame zero may pick another
variant */
static void animation_channel_halo2_advance(
	struct animation_channel_halo2 *channel,
	real frame,
	struct animation_state_halo2 const *state)
{
	struct animation_in_graph_halo2 animation_id = channel->animation_id;
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);
	real position = channel->frame_position;
	real playback_end, next_frame = frame;

	if (!animation)
		return;
	channel->triggered_events = 0;
	channel->remaining_events = 0;
	playback_end = (real)animation->frame_count - ANIMATION_HALO2_EPSILON;
	if (0.0f > next_frame)
		next_frame = 0.0f;
	channel->status_flags &= (unsigned char)~(ANIMATION_CHANNEL_HALO2_IS_ENDING_FLAG | ANIMATION_CHANNEL_HALO2_HAS_LOOPED_FLAG |
		ANIMATION_CHANNEL_HALO2_HAS_ENDED_FLAG);
	channel->triggered_events |= (short)animation_halo2_events_dispatch(animation, channel->flags, position, next_frame);
	if (next_frame >= playback_end)
	{
		channel->triggered_events |= (short)animation_halo2_events_dispatch(animation, channel->flags, position, FLT_MAX);
		if (channel->flags & ANIMATION_CHANNEL_HALO2_LOOPS_FLAG)
		{
			if ((channel->flags & ANIMATION_CHANNEL_HALO2_PICKS_VARIANT_ON_LOOP_FLAG) && animation->loop_frame_index == 0)
			{
				struct animation_in_graph_halo2 variant = animation_state_halo2_variant_get(state, channel->animation_id);
				struct animation_halo2 *variant_animation;

				channel->animation_id = variant;
				if (channel->flags & ANIMATION_CHANNEL_HALO2_RESETS_RATE_FLAG)
					channel->rate = 1.0f;
				animation_id = variant;
				variant_animation = animation_channel_halo2_get_clip(channel);
				if (variant_animation)
					animation = variant_animation;
			}
			/* the step past the end carried into the next loop */
			position = (real)animation->loop_frame_index;
			next_frame = next_frame - playback_end + position;
			channel->triggered_events |= (short)animation_halo2_events_dispatch(animation, channel->flags, position, next_frame);
			channel->status_flags |= ANIMATION_CHANNEL_HALO2_HAS_LOOPED_FLAG;
		}
		else
		{
			channel->status_flags |= ANIMATION_CHANNEL_HALO2_HAS_ENDED_FLAG;
			next_frame = (real)animation->frame_count - ANIMATION_HALO2_EPSILON;
		}
	}
	if (animation_in_graph_halo2_equal(animation_id, channel->animation_id))
		animation_channel_halo2_set_frame_position(channel, next_frame);
}

/* K c_animation_channel::update (@retail 0x1c68c0): a tick of playback */
static void animation_channel_halo2_update(
	struct animation_channel_halo2 *channel,
	struct animation_state_halo2 const *state)
{
	channel->triggered_events = 0;
	channel->remaining_events = 0;
	if (channel->delay_ticks > 0)
	{
		channel->delay_ticks--;
	}
	else if ((channel->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) &&
		!(channel->status_flags & ANIMATION_CHANNEL_HALO2_STANDS_STILL_MASK))
	{
		animation_channel_halo2_advance(channel,
			animation_halo2_seconds_per_tick() * channel->rate * ANIMATION_HALO2_FRAMES_PER_SECOND + channel->frame_position,
			state);
	}
}

/* K c_animation_channel::allows_blend_in (@retail 0x1c7300) and the inline
channel_allows_blend_out (animation_state.cpp) */
static boolean animation_channel_halo2_allows(
	struct animation_channel_halo2 const *channel,
	unsigned char disabled_flag)
{
	struct animation_halo2 *animation;

	if (!animation_channel_halo2_valid(channel) || !(animation = animation_channel_halo2_get_clip(channel)))
		return TRUE;
	return !(animation->playback_flags & disabled_flag);
}

/* K blend_fraction (animation_state.cpp) */
static real animation_state_halo2_blend_fraction(
	real blend)
{
	real fraction = animation_halo2_pin(blend + ANIMATION_HALO2_EPSILON, 0.0f, ANIMATION_STATE_HALO2_MOVEMENT_BLEND_FULL) *
		ANIMATION_STATE_HALO2_MOVEMENT_BLEND_BIAS_SCALE;

	return animation_halo2_pin(fraction, 0.0f, 1.0f);
}

/* K animation_find_next_event_frame (animation_graph_lookups.cpp): the frame
of the first event of the type after frame (NONE from the start), NONE */
static long animation_halo2_next_event_frame(
	struct animation_halo2 const *animation,
	long type,
	long frame)
{
	long i;

	for (i = 0; i < animation->events.count; i++)
	{
		struct animation_event_halo2 const *event = TAG_BLOCK_HALO2_GET(&animation->events, i, struct animation_event_halo2);

		if (event && event->type == type && event->frame > frame)
			return event->frame;
	}
	return NONE;
}

/* K s_animation_state::update_blend_flags (@retail 0x1cb680) */
static void animation_state_halo2_update_blend_flags(
	struct animation_state_halo2 *state)
{
	struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	unsigned long base_flags = base->flags;
	unsigned long slow_flags = slow->flags;

	if (!animation_halo2_movement_blend_enabled || !animation_channel_halo2_valid(slow) ||
		ANIMATION_STATE_HALO2_BASE_LEADS_BELOW > state->movement_blend)
	{
		state->flags &= (unsigned short)~ANIMATION_STATE_HALO2_SECOND_LEADS_FLAG;
		base_flags &= ~(unsigned long)ANIMATION_CHANNEL_HALO2_WITHOUT_EVENTS_MASK;
		slow_flags |= ANIMATION_CHANNEL_HALO2_WITHOUT_EVENTS_MASK;
	}
	else if (state->movement_blend > ANIMATION_STATE_HALO2_SLOW_LEADS_ABOVE)
	{
		state->flags |= ANIMATION_STATE_HALO2_SECOND_LEADS_FLAG;
		base_flags |= ANIMATION_CHANNEL_HALO2_WITHOUT_EVENTS_MASK;
		slow_flags &= ~(unsigned long)ANIMATION_CHANNEL_HALO2_WITHOUT_EVENTS_MASK;
	}
	else
	{
		return;
	}
	if (base->graph_tag_index != NONE && base->animation_id.index != NONE)
		base->flags = (unsigned short)base_flags;
	if (animation_channel_halo2_valid(slow))
		slow->flags = (unsigned short)slow_flags;
}

/* K s_animation_state::channel_start (@retail 0x1cb410) */
boolean animation_state_halo2_channel_start(
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel,
	struct animation_in_graph_halo2 animation_id,
	long set_id,
	signed char item_index,
	signed char animation_index,
	signed char source_kind,
	unsigned long channel_flags)
{
	if (state->graph_tag_index == NONE)
		return FALSE;
	if (channel_flags & ANIMATION_CHANNEL_HALO2_PICKS_VARIANT_FLAG)
		animation_id = animation_state_halo2_variant_get(state, animation_id);
	if (!animation_channel_halo2_set(channel, state->graph_tag_index, (unsigned short)channel_flags, animation_id, set_id,
		item_index, animation_index, source_kind))
	{
		return FALSE;
	}
	if (channel_flags & ANIMATION_CHANNEL_HALO2_REFRESH_FRAME_ON_START_FLAG)
		animation_channel_halo2_set_frame_position(channel, 0.0f);
	if (channel_flags & ANIMATION_CHANNEL_HALO2_RESETS_RATE_FLAG)
		channel->rate = 1.0f;
	return TRUE;
}

/* K g_animation_index_fallback_table and g_animation_side_fallback_table
(animation_state.cpp): the next hit variant, and the next side, to try
when the graph has no clip for the current one */
static short const animation_state_halo2_variant_fallback[ANIMATION_HALO2_HIT_VARIANT_COUNT] =
{
	2, 0, 1, 1, 3, 0, 5, 1, 7, 0, 9
};
static short const animation_state_halo2_side_fallback[ANIMATION_HALO2_HIT_SIDE_COUNT] =
{
	_animation_halo2_hit_positive_angle, _animation_halo2_hit_back, _animation_halo2_hit_front,
	_animation_halo2_hit_negative_angle
};

/* K s_animation_state::channel_play_indexed (@retail 0x1cbb50): for each
side (from the one asked), each variant in its fallback chain from the one
asked, the first clip the graph has in the set under the state's names; a
soft flinch starts late. The found side and variant are reported even if
the start fails */
boolean animation_state_halo2_channel_play_indexed(
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel,
	long set,
	short hit_side,
	short hit_variant,
	short *found_hit_side,
	short *found_hit_variant)
{
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(state->graph_tag_index);
	struct animation_in_graph_halo2 animation_id = animation_state_halo2_none();
	short const first_hit_side = hit_side;
	short const first_hit_variant = hit_variant;
	boolean searching = TRUE;
	long sides_tried = 0;

	if (hit_side < 0 || hit_side >= ANIMATION_HALO2_HIT_SIDE_COUNT || hit_variant < 0 ||
		hit_variant >= ANIMATION_HALO2_HIT_VARIANT_COUNT)
	{
		return FALSE;
	}
	while (searching && sides_tried < ANIMATION_HALO2_HIT_SIDE_COUNT)
	{
		long variants_tried = 0;

		sides_tried++;
		hit_variant = first_hit_variant;
		do
		{
			if (variants_tried >= ANIMATION_HALO2_HIT_VARIANT_COUNT)
				break;
			variants_tried++;
			animation_id = animation_graph_halo2_animation_find(graph, state->current.mode, state->current.weapon_class,
				state->current.weapon_type, set, hit_side, hit_variant, NULL, NULL, NULL);
			if (animation_id.index != NONE)
			{
				searching = FALSE;
				break;
			}
			hit_variant = animation_state_halo2_variant_fallback[hit_variant];
		} while (hit_variant != first_hit_variant);
		if (animation_id.index == NONE)
		{
			hit_side = animation_state_halo2_side_fallback[hit_side];
			if (hit_side == first_hit_side)
				return FALSE;
		}
	}
	if (animation_id.index != NONE)
	{
		unsigned long channel_flags = ANIMATION_CHANNEL_HALO2_USUAL_FLAGS;
		boolean result;

		if (set == ANIMATION_HALO2_ID(_animation_soft_flinch))
			channel_flags |= ANIMATION_CHANNEL_HALO2_STARTS_LATE_FLAG;
		result = animation_state_halo2_channel_start(state, channel, animation_id, set, (signed char)hit_side,
			(signed char)hit_variant, _animation_channel_halo2_source_indexed, channel_flags);
		if (found_hit_side)
			*found_hit_side = hit_side;
		if (found_hit_variant)
			*found_hit_variant = hit_variant;
		return result;
	}
	return FALSE;
}

/* K s_animation_state::play_indexed (@retail 0x1cbcb0): on the base
channel; a start clears the slow stride and the transition (K
secondary_channels_clear @retail 0x1ccc50) */
boolean animation_state_halo2_play_indexed(
	struct animation_state_halo2 *state,
	long set,
	short hit_side,
	short hit_variant,
	short *found_hit_side,
	short *found_hit_variant)
{
	boolean result = animation_state_halo2_channel_play_indexed(state, &state->channels[_animation_state_halo2_channel_base],
		set, hit_side, hit_variant, found_hit_side, found_hit_variant);

	if (result)
	{
		long i;

		for (i = _animation_state_halo2_channel_slow_movement; i < ANIMATION_STATE_HALO2_CHANNEL_COUNT; i++)
			animation_channel_halo2_clear(&state->channels[i]);
	}
	return result;
}

/* K c_animation_channel::get_event_time (@retail 0x1c6ee0) over K
animation_event_frame_get: the first primary event's frame in seconds, -1
without one */
real animation_channel_halo2_get_event_time(
	struct animation_channel_halo2 const *channel)
{
	struct animation_halo2 *animation = channel->animation_id.index != NONE ? animation_channel_halo2_get_clip(channel) : NULL;
	long i;

	if (!animation)
		return -1.0f;
	for (i = 0; i < animation->events.count; i++)
	{
		struct animation_event_halo2 const *event = TAG_BLOCK_HALO2_GET(&animation->events, i, struct animation_event_halo2);

		if (event && event->type == ANIMATION_HALO2_EVENT_PRIMARY)
			return event->frame == NONE ? -1.0f : (real)event->frame * (1.0f / ANIMATION_CHANNEL_HALO2_NORMAL_TICKS_PER_SECOND);
	}
	return -1.0f;
}

/* K graph_weapon_type_get (animation_graph_lookups.cpp), as K
animation_graph_find_weapon_type (@retail 0x1db120) gives it: the three
names exactly */
static boolean animation_graph_halo2_has_weapon_type(
	struct animation_graph_halo2 *graph,
	long mode,
	long weapon_class,
	long weapon_type)
{
	struct animation_graph_mode_halo2 *mode_entry, *class_entry;

	if (!graph)
		return FALSE;
	mode_entry = (struct animation_graph_mode_halo2 *)animation_halo2_sorted_find(&graph->modes, mode,
		(long)sizeof(struct animation_graph_mode_halo2));
	class_entry = mode_entry ? (struct animation_graph_mode_halo2 *)animation_halo2_sorted_find(&mode_entry->children,
		weapon_class, (long)sizeof(struct animation_graph_mode_halo2)) : NULL;
	return class_entry && animation_halo2_sorted_find(&class_entry->children, weapon_type,
		(long)sizeof(struct animation_weapon_type_halo2)) != NULL;
}

/* K movement_blend_set_get (animation_state.cpp, g_animation_blend_set_table):
the slower set for the same direction, NONE for an unpaired set */
static long animation_halo2_movement_blend_set_get(
	long set)
{
	if (set == ANIMATION_HALO2_ID(_animation_move_forward))
		return ANIMATION_HALO2_ID(_animation_move_forward_slow);
	if (set == ANIMATION_HALO2_ID(_animation_move_back))
		return ANIMATION_HALO2_ID(_animation_move_back_slow);
	if (set == ANIMATION_HALO2_ID(_animation_move_left))
		return ANIMATION_HALO2_ID(_animation_move_left_slow);
	if (set == ANIMATION_HALO2_ID(_animation_move_right))
		return ANIMATION_HALO2_ID(_animation_move_right_slow);
	return NONE;
}

/* K s_animation_state::movement_blend_lookup (@retail 0x1cccd0) */
static struct animation_in_graph_halo2 animation_state_halo2_movement_blend_lookup(
	struct animation_state_halo2 *state,
	long set,
	long mode,
	long weapon_class,
	long weapon_type,
	long *partner_set)
{
	struct animation_in_graph_halo2 animation_id = animation_state_halo2_none();
	long found_set = animation_halo2_movement_blend_set_get(set);

	*partner_set = NONE;
	if (animation_halo2_movement_blend_enabled && found_set != NONE)
	{
		struct animation_names_halo2 names, found;

		if (animation_state_halo2_animation_lookup(state, &names, &found, mode, weapon_class, weapon_type, found_set, 0,
			&animation_id))
		{
			*partner_set = found_set;
		}
		else
		{
			animation_id = animation_state_halo2_none();
		}
	}
	return animation_id;
}

/* K s_animation_state::transition_find (@retail 0x1ccda0): a transition to
the mode and set, index NONE none. An event on the base's current frame or
the next two comes first; with neither, a past matching event sets
wait_for_event */
static struct animation_in_graph_halo2 animation_state_halo2_transition_find(
	struct animation_state_halo2 *state,
	long mode,
	long set,
	boolean *wait_for_event)
{
	struct animation_in_graph_halo2 result = animation_state_halo2_none();
	struct animation_in_graph_halo2 transition, event_transition = animation_state_halo2_none();
	struct animation_graph_halo2 *graph;
	struct animation_halo2 *animation;
	long source_set = state->current.set;
	boolean matched_event = FALSE;

	*wait_for_event = FALSE;
	if (!animation_halo2_transitions_enabled || !(graph = animation_graph_halo2_get(state->graph_tag_index)))
		return result;
	/* the slow set is the source only above the upper weight */
	if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(&state->channels[_animation_state_halo2_channel_slow_movement]) &&
		animation_state_halo2_blend_fraction(state->movement_blend) > ANIMATION_STATE_HALO2_SLOW_LEADS_ABOVE)
	{
		long partner_set = animation_halo2_movement_blend_set_get(source_set);

		if (partner_set != NONE)
			source_set = partner_set;
	}
	transition = animation_graph_halo2_transition_find(graph, state->current.mode, state->current.weapon_class,
		state->current.weapon_type, source_set, NONE, NONE, mode, set, NONE, NONE, _animation_transition_halo2_without_event);
	/* event transitions use the current set and the base clip's frame */
	animation = animation_channel_halo2_get_clip(&state->channels[_animation_state_halo2_channel_base]);
	if (animation)
	{
		long frame = (long)state->channels[_animation_state_halo2_channel_base].frame_position;
		long kind;

		for (kind = _animation_transition_halo2_on_first_event; kind <= _animation_transition_halo2_on_fourth_event; kind++)
		{
			struct animation_in_graph_halo2 candidate = animation_graph_halo2_transition_find(graph, state->current.mode,
				state->current.weapon_class, state->current.weapon_type, state->current.set, NONE, NONE, mode, set, NONE, NONE,
				(signed char)kind);

			if (candidate.index != NONE)
			{
				long type = _animation_event_halo2_first_transition + kind - _animation_transition_halo2_on_first_event;
				long event_frame = animation_halo2_next_event_frame(animation, type, NONE);

				while (event_frame != NONE && event_transition.index == NONE)
				{
					long frames_since_event = frame - event_frame;

					matched_event = TRUE;
					if (frames_since_event < 1 && frames_since_event > -ANIMATION_TRANSITION_HALO2_EVENT_FRAME_WINDOW)
						event_transition = candidate;
					else
						event_frame = animation_halo2_next_event_frame(animation, type, event_frame);
				}
			}
		}
	}
	if (transition.index != NONE && event_transition.index == NONE)
		result = transition;
	else if (event_transition.index != NONE)
		result = event_transition;
	else
		*wait_for_event = matched_event;
	return result;
}

/* K s_animation_state::animation_transform_get (@retail 0x1cbec0): the root
at a time in seconds, the stored first frame near zero */
static void animation_state_halo2_transform_get(
	struct animation_state_halo2 const *state,
	struct animation_in_graph_halo2 animation_id,
	real seconds,
	struct animation_orientation_halo2 *transform)
{
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(state->graph_tag_index);
	real frame = seconds * ANIMATION_HALO2_FRAMES_PER_SECOND;
	struct animation_graph_inheritance_halo2 *inheritance = NULL;

	if (!graph)
		return;
	if (fabs(frame) < ANIMATION_HALO2_EPSILON && animation_graph_halo2_initial_transform(graph, animation_id, transform))
		return;
	if (animation_id.index != NONE && animation_id.graph_index != NONE)
		inheritance = animation_graph_halo2_resolve_node_mapping(graph, animation_id);
	animation_graph_halo2_sample_frame(graph, animation_id, 1, frame, 1.0f, inheritance, NULL, transform, TRUE);
}

/* K s_animation_state::animation_matrix_get (@retail 0x1cbf50): the root at
a time in seconds as a matrix, with a scale of 1 */
void animation_state_halo2_animation_matrix_get(
	struct animation_state_halo2 const *state,
	struct animation_in_graph_halo2 animation_id,
	real seconds,
	real_matrix4x3 *matrix)
{
	struct animation_orientation_halo2 transform;
	real rotation[4];

	memset(&transform, 0, sizeof(transform));
	transform.rotation.w = 1.0f;
	transform.scale = 1.0f;
	animation_state_halo2_transform_get(state, animation_id, seconds, &transform);
	rotation[0] = transform.rotation.i;
	rotation[1] = transform.rotation.j;
	rotation[2] = transform.rotation.k;
	rotation[3] = transform.rotation.w;
	object_halo2_matrix_from_orientation(matrix, rotation, &transform.position, 1.0f);
}

/* K s_animation_state::animation_velocity_get (@retail 0x1cbfd0): the root's
velocity in units a second at the rate, over the frame ending at seconds
(the first frame for earlier times) */
void animation_state_halo2_animation_velocity_get(
	struct animation_state_halo2 const *state,
	struct animation_in_graph_halo2 animation_id,
	real seconds,
	real rate,
	real_vector3d *velocity)
{
	struct animation_orientation_halo2 previous, current;
	real const frame = 1.0f / ANIMATION_HALO2_FRAMES_PER_SECOND;
	real scale;

	if (!(seconds > frame))
		seconds = frame;
	memset(&previous, 0, sizeof(previous));
	previous.rotation.w = 1.0f;
	previous.scale = 1.0f;
	current = previous;
	animation_state_halo2_transform_get(state, animation_id, seconds - frame, &previous);
	animation_state_halo2_transform_get(state, animation_id, seconds, &current);
	scale = rate * ANIMATION_HALO2_FRAMES_PER_SECOND;
	velocity->i = (current.position.x - previous.position.x) * scale;
	velocity->j = (current.position.y - previous.position.y) * scale;
	velocity->k = (current.position.z - previous.position.z) * scale;
}

/* K s_animation_state::transition_offset_compute (@retail 0x1ce010): the
root's gap from the transition's end to the base clip's start */
static void animation_state_halo2_transition_offset_compute(
	struct animation_state_halo2 *state)
{
	struct animation_channel_halo2 *transition = &state->channels[_animation_state_halo2_channel_transition];
	struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];

	state->transition_offset.i = 0.0f;
	state->transition_offset.j = 0.0f;
	state->transition_offset.k = 0.0f;
	state->transition_flags &= (unsigned short)~ANIMATION_STATE_HALO2_TRANSITION_HAS_OFFSET_FLAG;
	if (animation_channel_halo2_valid(transition) && animation_channel_halo2_valid(base) &&
		animation_channel_halo2_allows(transition, ANIMATION_HALO2_DISABLES_TRANSITION_OFFSET_FLAG))
	{
		struct animation_orientation_halo2 end, start;
		struct animation_halo2 *clip = animation_channel_halo2_get_clip(transition);
		/* K c_animation_channel::get_duration (@retail 0x1c6ec0) */
		real duration = clip ? (real)clip->frame_count * (1.0f / ANIMATION_HALO2_FRAMES_PER_SECOND) : 0.0f;

		memset(&end, 0, sizeof(end));
		end.rotation.w = 1.0f;
		end.scale = 1.0f;
		start = end;
		animation_state_halo2_transform_get(state, transition->animation_id, duration, &end);
		animation_state_halo2_transform_get(state, base->animation_id, 0.0f, &start);
		state->transition_offset.i = start.position.x - end.position.x;
		state->transition_offset.j = start.position.y - end.position.y;
		state->transition_offset.k = start.position.z - end.position.z;
		state->transition_flags |= ANIMATION_STATE_HALO2_TRANSITION_HAS_OFFSET_FLAG;
	}
}

/* K s_animation_state::translation_apply (@retail 0x1ce110): the root moved
across the gap by the transition's progress and the pose's weight */
static void animation_state_halo2_translation_apply(
	struct animation_state_halo2 const *state,
	struct animation_orientation_halo2 *root,
	real scale)
{
	struct animation_channel_halo2 const *transition = &state->channels[_animation_state_halo2_channel_transition];

	if ((state->transition_flags & ANIMATION_STATE_HALO2_TRANSITION_HAS_OFFSET_FLAG) && animation_channel_halo2_valid(transition))
	{
		real fraction = animation_channel_halo2_get_frame_ratio(transition) * scale;

		root->position.x = root->position.x + state->transition_offset.i * fraction;
		root->position.y = root->position.y + state->transition_offset.j * fraction;
		root->position.z = root->position.z + state->transition_offset.k * fraction;
	}
}

/* K animation_blend_seconds_remaining (animation_blend_counter.cpp @retail 0x1d9430) */
static real animation_blend_counter_halo2_seconds_remaining(
	struct animation_blend_counter_halo2 const *counter)
{
	long remaining;

	if (!counter->duration_ticks)
		return 0.0f;
	if (counter->blend_flags & ANIMATION_BLEND_COUNTER_HALO2_COUNTS_UP_FLAG)
		remaining = (signed char)counter->duration_ticks - (signed char)counter->progress_ticks;
	else
		remaining = (signed char)counter->progress_ticks;
	return (real)remaining * animation_halo2_seconds_per_tick();
}

/* K channel_unpause (animation_state.cpp) */
static void animation_channel_halo2_unpause(
	struct animation_channel_halo2 *channel)
{
	if (animation_channel_halo2_valid(channel) && (channel->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG))
		channel->status_flags &= (unsigned char)~ANIMATION_CHANNEL_HALO2_IS_PAUSED_FLAG;
}

/* ---------- public code */

boolean animation_channel_halo2_valid(
	struct animation_channel_halo2 const *channel)
{
	return channel->graph_tag_index != NONE && channel->animation_id.index != NONE;
}

boolean animation_channel_halo2_is_stopped(
	struct animation_channel_halo2 const *channel)
{
	return !((channel->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) &&
		!(channel->status_flags & ANIMATION_CHANNEL_HALO2_STANDS_STILL_MASK));
}

void animation_channel_halo2_reset(
	struct animation_channel_halo2 *channel)
{
	channel->graph_tag_index = NONE;
	channel->animation_id = animation_state_halo2_none();
	channel->frame_position = 0.0f;
	channel->delay_ticks = 0;
	channel->status_flags = 0;
	channel->flags = 0;
	channel->rate = 1.0f;
	channel->triggered_events = 0;
	channel->remaining_events = 0;
	channel->set_id = NONE;
	channel->source_kind = NONE;
	channel->item_index = NONE;
	channel->animation_index = NONE;
}

void animation_channel_halo2_clear(
	struct animation_channel_halo2 *channel)
{
	/* K clear stores the same fields as reset, in another order */
	animation_channel_halo2_reset(channel);
}

struct animation_halo2 *animation_channel_halo2_get_clip(
	struct animation_channel_halo2 const *channel)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;

	if (channel->animation_id.index == NONE)
		return NULL;
	animation_graph_halo2_resolve_clip(animation_graph_halo2_get(channel->graph_tag_index), channel->animation_id,
		&clip_graph, &animation);
	return animation;
}

void animation_channel_halo2_set_frame_position(
	struct animation_channel_halo2 *channel,
	real frame)
{
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);

	if (!animation)
		return;
	channel->frame_position = animation_halo2_pin(frame, 0.0f, (real)animation->frame_count - ANIMATION_HALO2_EPSILON);
	if ((channel->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) &&
		!(channel->status_flags & ANIMATION_CHANNEL_HALO2_STANDS_STILL_MASK))
	{
		if (animation_halo2_seconds_per_tick() * channel->rate * ANIMATION_HALO2_FRAMES_PER_SECOND + channel->frame_position >=
			(real)animation->frame_count - ANIMATION_HALO2_EPSILON)
		{
			channel->status_flags |= ANIMATION_CHANNEL_HALO2_IS_ENDING_FLAG;
		}
		else
		{
			channel->status_flags &= (unsigned char)~ANIMATION_CHANNEL_HALO2_IS_ENDING_FLAG;
		}
	}
	animation_channel_halo2_update_events(channel);
}

void animation_channel_halo2_set_frame_last(
	struct animation_channel_halo2 *channel)
{
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);
	real frame;

	if (!animation)
		return;
	frame = (real)(animation->frame_count - 1) + ANIMATION_HALO2_EPSILON;
	if (0.0f > frame)
		frame = 0.0f;
	channel->frame_position = frame;
	channel->status_flags |= ANIMATION_CHANNEL_HALO2_IS_AT_END_MASK;
	channel->delay_ticks = 0;
}

real animation_channel_halo2_get_frame_ratio(
	struct animation_channel_halo2 const *channel)
{
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);

	if (animation && animation->frame_count > 0)
		return animation_halo2_pin(channel->frame_position / (real)animation->frame_count, 0.0f, 1.0f);
	return 0.0f;
}

void animation_channel_halo2_movement_rate_get(
	struct animation_channel_halo2 const *channel,
	real_vector3d *velocity,
	real *turn_rate)
{
	velocity->i = velocity->j = velocity->k = 0.0f;
	*turn_rate = 0.0f;
	if (channel->animation_id.index != NONE)
	{
		struct animation_data_halo2 data;
		real_vector3d movement;
		real turn, scale = channel->rate * ANIMATION_HALO2_FRAMES_PER_SECOND;

		/* K c_animation_channel_movement_get (@retail 0x1c6dc0): zero
		without the clip's data */
		if (!animation_channel_halo2_data_get(channel, &data))
			return;
		animation_data_halo2_movement_get(&data, (long)channel->frame_position, &movement, &turn);
		velocity->i = movement.i * scale;
		velocity->j = movement.j * scale;
		velocity->k = movement.k * scale;
		*turn_rate = turn * scale;
	}
}

void animation_state_halo2_reset(
	struct animation_state_halo2 *state)
{
	long i;

	for (i = 0; i < ANIMATION_STATE_HALO2_CHANNEL_COUNT; i++)
		animation_channel_halo2_reset(&state->channels[i]);
	state->flags = 0;
	state->transition_flags = 0;
	state->graph_tag_index = NONE;
	state->pose_blend.duration_ticks = 0;
	state->pose_blend.progress_ticks = 0;
	state->pose_blend.blend_flags = 0;
	state->second_blend.duration_ticks = 0;
	state->second_blend.progress_ticks = 0;
	state->second_blend.blend_flags = 0;
	state->current.mode = NONE;
	state->current.set = NONE;
	state->current.weapon_class = NONE;
	state->current.weapon_type = NONE;
	state->movement_blend = 0.0f;
}

void animation_state_halo2_channels_clear_partial(
	struct animation_state_halo2 *state)
{
	long i;

	for (i = ANIMATION_STATE_HALO2_CHANNEL_COUNT - 1; i >= 0; i--)
	{
		struct animation_channel_halo2 *channel = &state->channels[i];

		channel->graph_tag_index = NONE;
		channel->animation_id = animation_state_halo2_none();
		channel->set_id = NONE;
		channel->delay_ticks = 0;
	}
}

void animation_state_halo2_channels_clear(
	struct animation_state_halo2 *state)
{
	long i;

	for (i = 0; i < ANIMATION_STATE_HALO2_CHANNEL_COUNT; i++)
		animation_channel_halo2_clear(&state->channels[i]);
}

boolean animation_state_halo2_initialize(
	struct animation_state_halo2 *state,
	long graph_tag_index,
	long model_tag_index,
	boolean use_fixed_seed)
{
	long i;

	if (model_tag_index != NONE)
	{
		/* K animation_graph_fits_model (scenery_animation.cpp:100): the
		graph's node count cut to a short against the model's */
		struct animation_graph_halo2 const *graph = animation_graph_halo2_get(graph_tag_index);
		struct model_definition_halo2 const *model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, model_tag_index);

		if (!graph || !model || (short)graph->nodes.count != model->nodes.count)
			return FALSE;
	}
	if (use_fixed_seed)
		state->flags |= ANIMATION_STATE_HALO2_HAS_FIXED_SEED_FLAG;
	else
		state->flags &= (unsigned short)~ANIMATION_STATE_HALO2_HAS_FIXED_SEED_FLAG;
	state->current.mode = NONE;
	state->current.set = NONE;
	state->current.weapon_class = NONE;
	state->current.weapon_type = NONE;
	state->graph_tag_index = graph_tag_index;
	for (i = 0; i < ANIMATION_STATE_HALO2_CHANNEL_COUNT; i++)
		animation_channel_halo2_clear(&state->channels[i]);
	{
		long const default_name = ANIMATION_HALO2_ID(_string_id_default);

		animation_state_halo2_animation_set(state, default_name, default_name, default_name, default_name,
			ANIMATION_SET_HALO2_IS_UNUSED_FLAG | ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG | ANIMATION_SET_HALO2_ACCEPTS_NAMES_FLAG |
			ANIMATION_SET_HALO2_CLEARS_FIRST_FLAG | ANIMATION_SET_HALO2_WITHOUT_MOVEMENT_BLEND_FLAG |
			ANIMATION_SET_HALO2_WITHOUT_TRANSITION_FLAG, ANIMATION_CHANNEL_HALO2_USUAL_FLAGS);
	}
	state->pose_blend.duration_ticks = 0;
	state->pose_blend.progress_ticks = 0;
	state->pose_blend.blend_flags = 0;
	state->pose_blend.curve_type = _animation_blend_halo2_smoothstep;
	state->second_blend.duration_ticks = 0;
	state->second_blend.progress_ticks = 0;
	state->second_blend.blend_flags = 0;
	state->transition_flags = 0;
	state->movement_blend = 0.0f;
	return TRUE;
}

void animation_state_halo2_names_resolve(
	struct animation_state_halo2 *state,
	struct animation_names_halo2 *names,
	long mode,
	long weapon_class,
	long weapon_type,
	long set)
{
	long const current = ANIMATION_HALO2_ID(_string_id_current);
	long const default_name = ANIMATION_HALO2_ID(_string_id_default);
	long const mode_default = ANIMATION_HALO2_ID(_animation_mode_default);
	long const idle = ANIMATION_HALO2_ID(_animation_idle);
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(state->graph_tag_index);
	long resolved_weapon_class;
	long const *entry;

	names->mode = mode;
	names->weapon_class = weapon_class;
	names->weapon_type = weapon_type;
	names->set = set;
	if (mode == current)
	{
		names->mode = state->current.mode;
		if (names->mode == NONE)
			names->mode = mode_default;
	}
	if (names->mode == default_name)
		names->mode = mode_default;
	if (weapon_class == current)
		names->weapon_class = state->current.weapon_class;
	if (names->weapon_class == default_name || names->weapon_class == NONE)
		names->weapon_class = ANIMATION_HALO2_ID(_animation_default_weapon_class);
	if (weapon_type == current)
		names->weapon_type = state->current.weapon_type;
	if (names->weapon_type == default_name || names->weapon_type == NONE)
		names->weapon_type = ANIMATION_HALO2_ID(_string_id_any);
	/* K s_graph_weapon_class_entry: the graph's class for a weapon type,
	unless the class asked for is dual */
	resolved_weapon_class = names->weapon_class;
	entry = graph ? (long const *)animation_halo2_sorted_find(&graph->weapons, names->weapon_type, 2 * (long)sizeof(long)) : NULL;
	if (entry && entry[1] != NONE && entry[1] != ANIMATION_HALO2_ID(_string_id_any) &&
		resolved_weapon_class != ANIMATION_HALO2_ID(_animation_dual_weapon_class))
	{
		resolved_weapon_class = entry[1];
	}
	names->weapon_class = resolved_weapon_class;
	if (set == current)
	{
		names->set = state->current.set;
		if (names->set == NONE)
			names->set = idle;
	}
	if (names->set == default_name)
		names->set = idle;
}

boolean animation_state_halo2_animation_lookup(
	struct animation_state_halo2 *state,
	struct animation_names_halo2 *names,
	struct animation_names_halo2 *found,
	long mode,
	long weapon_class,
	long weapon_type,
	long set,
	long lookup_flags,
	struct animation_in_graph_halo2 *result)
{
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(state->graph_tag_index);
	boolean success = FALSE;

	animation_state_halo2_names_resolve(state, names, mode, weapon_class, weapon_type, set);
	*found = *names;
	*result = animation_graph_halo2_animation_get(graph, names->mode, names->weapon_class, names->weapon_type, names->set,
		&found->mode, &found->weapon_class, &found->weapon_type);
	if (result->index != NONE)
	{
		success = TRUE;
	}
	else
	{
		long const any = ANIMATION_HALO2_ID(_string_id_any);

		if (lookup_flags & ANIMATION_SET_HALO2_TRIES_DEFAULT_SET_FLAG)
		{
			*result = animation_graph_halo2_animation_get(graph, names->mode, names->weapon_class, names->weapon_type,
				ANIMATION_HALO2_ID(_animation_idle), &found->mode, &found->weapon_class, &found->weapon_type);
			if (result->index != NONE)
			{
				found->set = ANIMATION_HALO2_ID(_animation_idle);
				success = TRUE;
			}
		}
		/* a match on the names alone, without a clip to play */
		if (result->index == NONE && (lookup_flags & ANIMATION_SET_HALO2_ACCEPTS_NAMES_FLAG))
		{
			if (animation_graph_halo2_has_weapon_type(graph, names->mode, names->weapon_class, names->weapon_type))
			{
				success = TRUE;
			}
			else if (animation_graph_halo2_has_weapon_type(graph, names->mode, names->weapon_class, any))
			{
				success = TRUE;
				found->weapon_type = any;
			}
			else if (animation_graph_halo2_has_weapon_type(graph, names->mode, any, names->weapon_type))
			{
				success = TRUE;
				found->weapon_class = any;
			}
			else if (animation_graph_halo2_has_weapon_type(graph, names->mode, any, any))
			{
				success = TRUE;
				found->weapon_class = any;
				found->weapon_type = any;
			}
			else if (animation_graph_halo2_has_weapon_type(graph, any, any, any))
			{
				success = TRUE;
				found->mode = any;
				found->weapon_class = any;
				found->weapon_type = any;
			}
		}
	}
	/* (K requests the found names' urgent resources here: the header's list) */
	return success;
}

struct animation_in_graph_halo2 animation_state_halo2_animation_get(
	struct animation_state_halo2 *state,
	long set,
	long weapon_class,
	long weapon_type)
{
	struct animation_names_halo2 names, found;
	struct animation_in_graph_halo2 result = animation_state_halo2_none();

	if (state->graph_tag_index != NONE)
	{
		animation_state_halo2_animation_lookup(state, &names, &found, ANIMATION_HALO2_ID(_string_id_current),
			weapon_class, weapon_type, set, 0, &result);
	}
	return result;
}

boolean animation_state_halo2_animation_set(
	struct animation_state_halo2 *state,
	long mode,
	long weapon_class,
	long weapon_type,
	long set,
	long state_flags,
	long channel_flags)
{
	struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct animation_channel_halo2 *transition = &state->channels[_animation_state_halo2_channel_transition];
	struct animation_names_halo2 names, found;
	struct animation_in_graph_halo2 animation_id;
	boolean result = FALSE, allows_blend_out;

	names.mode = mode;
	names.weapon_class = weapon_class;
	names.weapon_type = weapon_type;
	names.set = set;
	allows_blend_out = animation_channel_halo2_allows(base, ANIMATION_HALO2_DISABLES_BLEND_OUT_FLAG);
	if (state_flags & ANIMATION_SET_HALO2_CLEARS_FIRST_FLAG)
		animation_state_halo2_channels_clear(state);
	state->transition_flags &= (unsigned short)~ANIMATION_STATE_HALO2_TRANSITION_WAITS_FOR_EVENT_FLAG;
	if (animation_state_halo2_animation_lookup(state, &names, &found, mode, weapon_class, weapon_type, set, state_flags,
			&animation_id) &&
		animation_id.index != NONE && !(state_flags & ANIMATION_SET_HALO2_ONLY_LOOKS_UP_FLAG))
	{
		struct animation_in_graph_halo2 blend_id = animation_state_halo2_none();
		struct animation_in_graph_halo2 transition_id = animation_state_halo2_none();
		boolean wait_for_event = FALSE;
		real fraction = 0.0f;
		long partner_set = NONE;

		/* wait only if the caller allows it, the state isn't frozen and the
		base clip isn't stopped */
		if (!(state_flags & ANIMATION_SET_HALO2_WITHOUT_TRANSITION_FLAG))
		{
			transition_id = animation_state_halo2_transition_find(state, names.mode, names.set, &wait_for_event);
			wait_for_event &= !(state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG);
			wait_for_event &= (state_flags & ANIMATION_SET_HALO2_MAY_WAIT_FLAG) && animation_channel_halo2_valid(base) &&
				!animation_channel_halo2_is_stopped(base);
		}
		if (wait_for_event)
			state->transition_flags |= ANIMATION_STATE_HALO2_TRANSITION_WAITS_FOR_EVENT_FLAG;
		else
			state->transition_flags &= (unsigned short)~ANIMATION_STATE_HALO2_TRANSITION_WAITS_FOR_EVENT_FLAG;
		if (transition_id.index != NONE || !wait_for_event)
		{
			/* the old progress carried forward, or counted back from the end */
			if (((state_flags & ANIMATION_SET_HALO2_KEEPS_FRACTION_FLAG) || (state_flags & ANIMATION_SET_HALO2_REVERSES_FRACTION_FLAG)) &&
				animation_channel_halo2_valid(base))
			{
				struct animation_halo2 *old_animation = animation_channel_halo2_get_clip(base);
				real frame_count = old_animation ? (real)old_animation->frame_count - ANIMATION_HALO2_EPSILON : 0.0f;

				if (frame_count > 0.0f)
				{
					fraction = animation_halo2_pin(base->frame_position, 0.0f, frame_count) / frame_count;
					if (state_flags & ANIMATION_SET_HALO2_REVERSES_FRACTION_FLAG)
						fraction = 1.0f - fraction;
					fraction = animation_halo2_pin(fraction, 0.0f, 1.0f);
				}
			}
			if (!(state_flags & ANIMATION_SET_HALO2_WITHOUT_MOVEMENT_BLEND_FLAG))
			{
				blend_id = animation_state_halo2_movement_blend_lookup(state, names.set, names.mode, names.weapon_class,
					names.weapon_type, &partner_set);
			}
			animation_state_halo2_channels_clear(state);
			if (animation_state_halo2_channel_start(state, base, animation_id, found.set, NONE, NONE,
				_animation_channel_halo2_source_animation, (unsigned long)channel_flags))
			{
				boolean blend_allowed = animation_channel_halo2_allows(base, ANIMATION_HALO2_DISABLES_BLEND_IN_FLAG) && allows_blend_out;

				result = TRUE;
				/* a transition holds the base clip at its start until the handoff */
				if (transition_id.index != NONE && animation_state_halo2_channel_start(state, transition, transition_id, names.set, NONE,
					NONE, _animation_channel_halo2_source_transition, ANIMATION_CHANNEL_HALO2_PLAYS_FLAG |
					ANIMATION_CHANNEL_HALO2_REFRESH_FRAME_ON_START_FLAG | ANIMATION_CHANNEL_HALO2_PICKS_VARIANT_FLAG))
				{
					if (base->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG)
						base->status_flags |= ANIMATION_CHANNEL_HALO2_IS_PAUSED_FLAG;
					blend_allowed &= animation_channel_halo2_allows(transition, ANIMATION_HALO2_DISABLES_BLEND_IN_FLAG);
					if (blend_allowed)
						animation_state_halo2_transition_offset_compute(state);
				}
				/* without a transition, the saved fraction of the new clip */
				if (!animation_channel_halo2_valid(transition) &&
					((state_flags & ANIMATION_SET_HALO2_KEEPS_FRACTION_FLAG) || (state_flags & ANIMATION_SET_HALO2_REVERSES_FRACTION_FLAG)) &&
					fraction > 0.0f)
				{
					struct animation_halo2 *animation = animation_channel_halo2_get_clip(base);

					if (animation)
						animation_channel_halo2_set_frame_position(base, ((real)animation->frame_count - ANIMATION_HALO2_EPSILON) * fraction);
				}
				if (!blend_allowed)
					state->flags |= ANIMATION_STATE_HALO2_BLEND_FORBIDDEN_FLAG;
				else
					state->flags &= (unsigned short)~ANIMATION_STATE_HALO2_BLEND_FORBIDDEN_FLAG;
				/* the slow stride starts at no weight and sends no events */
				if (blend_id.index != NONE && animation_state_halo2_channel_start(state, slow, blend_id, partner_set, NONE, NONE,
					_animation_channel_halo2_source_animation,
					ANIMATION_CHANNEL_HALO2_INTERPOLATES_FLAG | ANIMATION_CHANNEL_HALO2_WITHOUT_EVENTS_MASK))
				{
					state->movement_blend = 0.0f;
				}
			}
		}
	}
	/* even a failed lookup takes the names with this flag; only a clip
	started unfreezes the state */
	if (!result)
	{
		if (state_flags & ANIMATION_SET_HALO2_ACCEPTS_NAMES_FLAG)
			result = TRUE;
	}
	else
	{
		state->flags &= (unsigned short)~ANIMATION_STATE_HALO2_IS_FROZEN_FLAG;
	}
	if (result)
	{
		boolean changed = state->current.mode != names.mode || state->current.weapon_class != names.weapon_class ||
			state->current.weapon_type != names.weapon_type;

		state->current = names;
		if (changed)
		{
			/* (K resources_request for the new names: the header's list) */
			if (!animation_channel_halo2_valid(transition))
			{
				animation_channel_halo2_unpause(transition);
				if (!animation_channel_halo2_valid(transition))
				{
					animation_channel_halo2_unpause(base);
					animation_channel_halo2_unpause(slow);
				}
			}
		}
	}
	return result;
}

boolean animation_state_halo2_update(
	struct animation_state_halo2 *state,
	long node_count,
	struct animation_orientation_halo2 *previous_orientations,
	struct animation_orientation_halo2 const *current_orientations)
{
	struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct animation_channel_halo2 *transition = &state->channels[_animation_state_halo2_channel_transition];
	boolean result = TRUE;
	long i;

	for (i = 0; result && i < ANIMATION_STATE_HALO2_CHANNEL_COUNT; i++)
	{
		struct animation_channel_halo2 *channel = &state->channels[i];

		if (!animation_channel_halo2_valid(channel))
			continue;
		/* K s_animation_state::channel_update (@retail 0x1cb5b0) */
		if (state->graph_tag_index != NONE)
		{
			if (!(state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG))
				animation_channel_halo2_update(channel, state);
		}
		else
		{
			result = FALSE;
		}
	}
	/* the transition's end blends the pose out of it, if it allows that,
	and releases the base clip */
	if (animation_channel_halo2_valid(transition) && (transition->status_flags & ANIMATION_CHANNEL_HALO2_IS_AT_END_MASK))
	{
		if (animation_channel_halo2_allows(transition, ANIMATION_HALO2_DISABLES_BLEND_OUT_FLAG))
		{
			animation_state_halo2_begin_pose_blend(state, ANIMATION_STATE_HALO2_TRANSITION_END_BLEND_SECONDS, node_count,
				previous_orientations, current_orientations);
		}
		animation_channel_halo2_clear(transition);
		if (animation_channel_halo2_valid(base) && (base->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG))
			base->status_flags &= (unsigned char)~ANIMATION_CHANNEL_HALO2_IS_PAUSED_FLAG;
	}
	/* the slow stride follows the base clip's fraction, even while frozen */
	animation_state_halo2_update_blend_flags(state);
	if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(slow))
	{
		struct animation_halo2 *animation = animation_channel_halo2_get_clip(base);
		struct animation_halo2 *slow_animation = animation_channel_halo2_get_clip(slow);
		real ratio = 0.0f;

		if (animation && animation->frame_count > 0)
			ratio = animation_halo2_pin(base->frame_position / (real)animation->frame_count, 0.0f, 1.0f);
		if (slow_animation)
			animation_channel_halo2_advance(slow, (real)slow_animation->frame_count * ratio, state);
	}
	return result;
}

struct animation_in_graph_halo2 animation_state_halo2_current_animation_get(
	struct animation_state_halo2 *state)
{
	struct animation_channel_halo2 *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct animation_channel_halo2 *transition = &state->channels[_animation_state_halo2_channel_transition];

	if (animation_halo2_transitions_enabled && animation_channel_halo2_valid(transition))
		return transition->animation_id;
	if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(slow) &&
		state->movement_blend >= ANIMATION_STATE_HALO2_MOVEMENT_BLEND_FULL)
	{
		return slow->animation_id;
	}
	if (animation_channel_halo2_valid(&state->channels[_animation_state_halo2_channel_base]))
		return state->channels[_animation_state_halo2_channel_base].animation_id;
	return animation_state_halo2_none();
}

void animation_state_halo2_movement_rate_get(
	struct animation_state_halo2 *state,
	long object_index,
	real_vector3d *velocity,
	real *turn_rate)
{
	struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct animation_channel_halo2 *transition = &state->channels[_animation_state_halo2_channel_transition];
	struct object_halo2 const *object = object_index == NONE ? NULL : object_halo2_get(object_index);

	velocity->i = velocity->j = velocity->k = 0.0f;
	*turn_rate = 0.0f;
	if (object && object->awake_ticks > 0)
		return;
	if (animation_halo2_transitions_enabled && animation_channel_halo2_valid(transition))
	{
		animation_channel_halo2_movement_rate_get(transition, velocity, turn_rate);
	}
	else if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(slow) &&
		state->movement_blend >= ANIMATION_STATE_HALO2_MOVEMENT_BLEND_FULL)
	{
		animation_channel_halo2_movement_rate_get(slow, velocity, turn_rate);
	}
	else if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(slow) &&
		!(ANIMATION_HALO2_EPSILON >= state->movement_blend) && !(state->movement_blend >= ANIMATION_STATE_HALO2_MOVEMENT_BLEND_FULL))
	{
		real fraction = animation_state_halo2_blend_fraction(state->movement_blend);
		real_vector3d slow_velocity, base_velocity;
		real slow_turn_rate, base_turn_rate;

		animation_channel_halo2_movement_rate_get(slow, &slow_velocity, &slow_turn_rate);
		animation_channel_halo2_movement_rate_get(base, &base_velocity, &base_turn_rate);
		velocity->i = (slow_velocity.i - base_velocity.i) * fraction + base_velocity.i;
		velocity->j = (slow_velocity.j - base_velocity.j) * fraction + base_velocity.j;
		velocity->k = (slow_velocity.k - base_velocity.k) * fraction + base_velocity.k;
		*turn_rate = (slow_turn_rate - base_turn_rate) * fraction + base_turn_rate;
	}
	else if (animation_channel_halo2_valid(base))
	{
		animation_channel_halo2_movement_rate_get(base, velocity, turn_rate);
	}
}

boolean animation_state_halo2_blend_by_speed(
	struct animation_state_halo2 *state,
	long object_index,
	real_vector3d const *velocity)
{
	struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct object_halo2 const *object = object_index == NONE ? NULL : object_halo2_get(object_index);
	struct animation_halo2 *animation, *slow_animation;
	struct animation_data_halo2 clip_data;
	real_vector3d movement;
	real average_turn, object_speed, base_speed, slow_speed, rate = 1.0f, slow_weight = 0.0f, speed_range;

	if ((object && object->awake_ticks > 0) || (state->transition_flags & ANIMATION_STATE_HALO2_TRANSITION_WAITS_FOR_EVENT_FLAG))
		return FALSE;
	/* both clips, and movement in the base clip */
	if (!animation_halo2_movement_blend_enabled || !animation_channel_halo2_valid(base) ||
		!(animation = animation_channel_halo2_get_clip(base)) || !animation->frame_info_type ||
		!animation_channel_halo2_valid(slow) || !(slow_animation = animation_channel_halo2_get_clip(slow)) ||
		slow_animation->frame_count <= 0 || !animation_channel_halo2_data_get(base, &clip_data))
	{
		state->movement_blend = 0.0f;
		return FALSE;
	}
	object_speed = animation_halo2_magnitude(velocity);
	animation_data_halo2_average_movement(&clip_data, &movement, &average_turn);
	base_speed = animation_halo2_magnitude(&movement) * ANIMATION_HALO2_FRAMES_PER_SECOND;
	if (!animation_channel_halo2_data_get(slow, &clip_data))
	{
		state->movement_blend = 0.0f;
		return FALSE;
	}
	animation_data_halo2_average_movement(&clip_data, &movement, &average_turn);
	slow_speed = animation_halo2_magnitude(&movement) * ANIMATION_HALO2_FRAMES_PER_SECOND;
	/* only a slower partner takes weight */
	speed_range = base_speed - slow_speed;
	if (speed_range > 0.0f)
	{
		real base_fraction = animation_halo2_pin((object_speed - slow_speed) / speed_range, 0.0f, 1.0f);
		real frame_count_ratio = (real)animation->frame_count / (real)slow_animation->frame_count;

		rate = (1.0f - frame_count_ratio) * base_fraction + frame_count_ratio;
		slow_weight = animation_halo2_pin(1.0f - base_fraction, 0.0f, 1.0f);
		rate = animation_halo2_pin(rate, 0.0f, 1.0f);
	}
	/* the weight smoothed over ticks, and near-normal playback at full rate */
	state->movement_blend = state->movement_blend * ANIMATION_STATE_HALO2_MOVEMENT_BLEND_KEPT +
		slow_weight * ANIMATION_STATE_HALO2_MOVEMENT_BLEND_TAKEN;
	if (rate > ANIMATION_STATE_HALO2_NEARLY_FULL_RATE)
		rate = 1.0f;
	base->rate = rate;
	return TRUE;
}

boolean animation_state_halo2_blend_by_input(
	struct animation_state_halo2 *state,
	long object_index,
	real_vector3d const *control)
{
	struct animation_channel_halo2 *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct object_halo2 const *object = object_index == NONE ? NULL : object_halo2_get(object_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	struct animation_halo2 *animation, *slow_animation;
	struct animation_data_halo2 channel_data;
	boolean is_blended = FALSE;

	if ((object && object->awake_ticks > 0) || (state->transition_flags & ANIMATION_STATE_HALO2_TRANSITION_WAITS_FOR_EVENT_FLAG))
		return FALSE;
	if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(base) &&
		(animation = animation_channel_halo2_get_clip(base)) != NULL && animation->frame_info_type &&
		animation_channel_halo2_valid(slow) && (slow_animation = animation_channel_halo2_get_clip(slow)) != NULL &&
		slow_animation->frame_count > 0 && animation_channel_halo2_data_get(base, &channel_data))
	{
		real_vector3d average_movement;
		real average_turn;
		real squared = control->i * control->i + control->j * control->j + control->k * control->k;

		animation_data_halo2_average_movement(&channel_data, &average_movement, &average_turn);
		if (squared > 0.0f)
		{
			/* K's square root estimate: the bits shifted right and the
			exponent's bias added back */
			union { real value; long bits; } estimate;
			real strength, velocity_scale;
			real_vector3d velocity;

			estimate.value = squared;
			estimate.bits = (estimate.bits >> 1) + ANIMATION_HALO2_SQUARE_ROOT_EXPONENT_BIAS;
			strength = animation_halo2_pin(estimate.value, 0.0f, 1.0f);
			/* (ticks per second stand in for the frame rate here, as in K) */
			velocity_scale = (real)(time ? time->ticks_per_second : 30) * strength;
			velocity.i = average_movement.i * velocity_scale;
			velocity.j = average_movement.j * velocity_scale;
			velocity.k = average_movement.k * velocity_scale;
			is_blended = animation_state_halo2_blend_by_speed(state, object_index, &velocity);
		}
	}
	if (!is_blended)
		state->movement_blend = 0.0f;
	return is_blended;
}

/* K c_animation_channel::sample (animation_playback_sampling.cpp @retail
0x1c6f60): the clip's pose where the mask and the channel's arm allow it.
(Kirk's asks the cache for the clip's variants during a start delay: ours
reads a clip when its bytes are wanted) */
void animation_channel_halo2_sample(
	struct animation_channel_halo2 const *channel,
	real weight,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *transforms)
{
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(channel->graph_tag_index);
	struct main_halo2_game_time const *time = main_halo2_game_time();
	unsigned long const *graph_mask = NULL, *mask = NULL;
	struct animation_graph_inheritance_halo2 *inheritance = NULL;
	boolean interpolate;

	if (!animation || !graph)
		return;
	if (channel->delay_ticks && animation->type != _animation_halo2_type_base)
		return;
	interpolate = (channel->flags & ANIMATION_CHANNEL_HALO2_INTERPOLATES_FLAG) != 0;
	if ((channel->flags & ANIMATION_CHANNEL_HALO2_PLAYS_FLAG) && channel->rate != 0.0f &&
		(channel->rate != 1.0f || (time ? time->ticks_per_second : 30) != ANIMATION_CHANNEL_HALO2_NORMAL_TICKS_PER_SECOND))
	{
		interpolate = TRUE;
	}
	if (channel->flags & ANIMATION_CHANNEL_HALO2_LEFT_ARM_ONLY_FLAG)
		graph_mask = graph->left_arm_node_mask;
	else if (channel->flags & ANIMATION_CHANNEL_HALO2_RIGHT_ARM_ONLY_FLAG)
		graph_mask = graph->right_arm_node_mask;
	if (graph_mask || node_mask)
		mask = animation_halo2_node_masks_combine(graph_mask, node_mask);
	if (channel->animation_id.index != NONE && channel->animation_id.graph_index != NONE)
		inheritance = animation_graph_halo2_resolve_node_mapping(graph, channel->animation_id);
	animation_graph_halo2_sample_frame(graph, channel->animation_id, node_count, channel->frame_position, weight,
		inheritance, mask, transforms, interpolate);
}

/* K c_animation_channel::sample_ratio (animation_playback_sampling.cpp
@retail 0x1c7200) through animation_sample_by_ratio
(animation_node_sampling.cpp @retail 0x27a060): the clip at a fraction
(0 to 1) of its length, interpolated, whatever the channel's frame */
void animation_channel_halo2_sample_ratio(
	struct animation_channel_halo2 const *channel,
	real ratio,
	real weight,
	long node_count,
	struct animation_orientation_halo2 *transforms,
	unsigned long const *node_mask)
{
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);
	struct animation_graph_halo2 *graph = animation_graph_halo2_get(channel->graph_tag_index);
	unsigned long const *graph_mask = NULL, *mask = NULL;
	struct animation_graph_inheritance_halo2 *inheritance = NULL;
	real last_frame, frame;

	if (!animation || !graph)
		return;
	if (channel->flags & ANIMATION_CHANNEL_HALO2_LEFT_ARM_ONLY_FLAG)
		graph_mask = graph->left_arm_node_mask;
	else if (channel->flags & ANIMATION_CHANNEL_HALO2_RIGHT_ARM_ONLY_FLAG)
		graph_mask = graph->right_arm_node_mask;
	if (graph_mask || node_mask)
		mask = animation_halo2_node_masks_combine(graph_mask, node_mask);
	if (channel->animation_id.index != NONE && channel->animation_id.graph_index != NONE)
		inheritance = animation_graph_halo2_resolve_node_mapping(graph, channel->animation_id);
	last_frame = (real)(animation->frame_count - 1) + ANIMATION_HALO2_EPSILON;
	frame = PIN(last_frame * ratio, 0.0f, last_frame);
	animation_graph_halo2_sample_frame(graph, channel->animation_id, node_count, frame, weight,
		inheritance, mask, transforms, TRUE);
}

/* K s_animation_state::sample (@retail 0x1cd590): the base clip, the slow
stride blended over it, or the slow stride alone. (Kirk's samples the
transition first when one plays: transitions don't start here, see the
header) */
void animation_state_halo2_sample(
	struct animation_state_halo2 const *state,
	real weight,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *transforms)
{
	struct animation_channel_halo2 const *base = &state->channels[_animation_state_halo2_channel_base];
	struct animation_channel_halo2 const *slow = &state->channels[_animation_state_halo2_channel_slow_movement];
	struct animation_channel_halo2 const *transition = &state->channels[_animation_state_halo2_channel_transition];

	if (animation_halo2_transitions_enabled && animation_channel_halo2_valid(transition))
	{
		animation_channel_halo2_sample(transition, weight, node_mask, node_count, transforms);
		/* only the root, the first transform, takes the offset */
		if (node_count > 0 && (!node_mask || (node_mask[0] & 1)))
			animation_state_halo2_translation_apply(state, transforms, weight);
	}
	else if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(slow) &&
		state->movement_blend >= ANIMATION_STATE_HALO2_MOVEMENT_BLEND_FULL)
	{
		animation_channel_halo2_sample(slow, weight, node_mask, node_count, transforms);
	}
	else if (animation_halo2_movement_blend_enabled && animation_channel_halo2_valid(slow) &&
		!(ANIMATION_HALO2_EPSILON >= state->movement_blend || state->movement_blend >= ANIMATION_STATE_HALO2_MOVEMENT_BLEND_FULL))
	{
		real fraction = animation_state_halo2_blend_fraction(state->movement_blend);

		animation_channel_halo2_sample(base, weight, node_mask, node_count, transforms);
		animation_channel_halo2_sample(slow, fraction * weight, node_mask, node_count, transforms);
	}
	else
	{
		animation_channel_halo2_sample(base, weight, node_mask, node_count, transforms);
	}
}

/* K c_animation_channel::sample_aiming (animation_playback_sampling.cpp
@retail 0x1c7100): the grid's pose for the yaw and pitch where the mask and
the channel's arm allow it; a clip without a grid leaves the pose alone */
void animation_channel_halo2_sample_aiming(
	struct animation_channel_halo2 const *channel,
	real yaw,
	real pitch,
	real weight,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *transforms)
{
	struct animation_graph_halo2 *graph;
	struct animation_blend_screen_halo2 const *screen;
	unsigned long const *graph_mask = NULL, *mask = NULL;
	struct animation_graph_inheritance_halo2 *inheritance = NULL;

	if (channel->animation_id.index == NONE || !(graph = animation_graph_halo2_get(channel->graph_tag_index)))
		return;
	if (!(screen = animation_graph_halo2_get_aiming_screen(graph, channel->animation_id)))
		return;
	if (channel->flags & ANIMATION_CHANNEL_HALO2_LEFT_ARM_ONLY_FLAG)
		graph_mask = graph->left_arm_node_mask;
	else if (channel->flags & ANIMATION_CHANNEL_HALO2_RIGHT_ARM_ONLY_FLAG)
		graph_mask = graph->right_arm_node_mask;
	if (graph_mask || node_mask)
		mask = animation_halo2_node_masks_combine(graph_mask, node_mask);
	if (channel->animation_id.graph_index != NONE)
		inheritance = animation_graph_halo2_resolve_node_mapping(graph, channel->animation_id);
	animation_halo2_sample_aiming_screen(screen, graph, channel->animation_id, node_count, yaw, pitch, weight, inheritance,
		mask, transforms);
}

/* K s_animation_state::channel_play (@retail 0x1cb490): no set or source
kept */
boolean animation_state_halo2_channel_play(
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel,
	struct animation_in_graph_halo2 animation_id,
	unsigned long channel_flags)
{
	return animation_state_halo2_channel_start(state, channel, animation_id, NONE, NONE, NONE, NONE, channel_flags);
}

/* K s_animation_state::overlay_play_for_class (@retail 0x1cb520) */
static boolean animation_state_halo2_overlay_play_for_class(
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel,
	unsigned long channel_flags,
	long weapon_class,
	long weapon_type,
	long set)
{
	long const current = ANIMATION_HALO2_ID(_string_id_current);
	struct animation_in_graph_halo2 animation_id;

	if (weapon_class == current || weapon_class == NONE)
		weapon_class = state->current.weapon_class;
	if (weapon_type == current || weapon_type == NONE)
		weapon_type = state->current.weapon_type;
	if (state->graph_tag_index == NONE)
		return FALSE;
	animation_id = animation_graph_halo2_overlay_get(animation_graph_halo2_get(state->graph_tag_index), state->current.mode,
		weapon_class, weapon_type, set, NULL, NULL, NULL);
	if (animation_id.index == NONE)
		return FALSE;
	return animation_state_halo2_channel_start(state, channel, animation_id, set, NONE, NONE,
		_animation_channel_halo2_source_overlay, channel_flags);
}

struct animation_in_graph_halo2 animation_state_halo2_overlay_or_animation_get(
	struct animation_state_halo2 *state,
	long weapon_class,
	long set,
	long weapon_type)
{
	long const current = ANIMATION_HALO2_ID(_string_id_current);
	struct animation_in_graph_halo2 animation_id = animation_state_halo2_none();

	if (weapon_class == current || weapon_class == NONE)
		weapon_class = state->current.weapon_class;
	if (weapon_type == current || weapon_type == NONE)
		weapon_type = state->current.weapon_type;
	/* K s_animation_state::overlay_find_for_class (@retail 0x1cb9d0): a
	channel of its own tries the start */
	if (state->graph_tag_index != NONE)
	{
		struct animation_channel_halo2 channel;

		animation_channel_halo2_reset(&channel);
		if (animation_state_halo2_overlay_play_for_class(state, &channel, 0, weapon_class, weapon_type, set))
			animation_id = channel.animation_id;
	}
	if (animation_id.index == NONE)
		animation_id = animation_state_halo2_animation_get(state, set, weapon_class, weapon_type);
	return animation_id;
}

boolean animation_state_halo2_overlay_play(
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel,
	unsigned long channel_flags,
	long set,
	long weapon_class,
	long weapon_type)
{
	return animation_state_halo2_overlay_play_for_class(state, channel, channel_flags, weapon_class, weapon_type, set);
}

boolean animation_state_halo2_channel_update(
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel)
{
	if (state->graph_tag_index == NONE || !animation_channel_halo2_valid(channel))
		return FALSE;
	if (!(state->flags & ANIMATION_STATE_HALO2_IS_FROZEN_FLAG))
		animation_channel_halo2_update(channel, state);
	return TRUE;
}

boolean animation_channel_halo2_allows_blend_in(
	struct animation_channel_halo2 const *channel)
{
	return animation_channel_halo2_allows(channel, ANIMATION_HALO2_DISABLES_BLEND_IN_FLAG);
}

boolean animation_channel_halo2_allows_blend_out(
	struct animation_channel_halo2 const *channel)
{
	return animation_channel_halo2_allows(channel, ANIMATION_HALO2_DISABLES_BLEND_OUT_FLAG);
}

/* ---------- public code: the blend counters (K animation_blend_counter.cpp) */

void animation_blend_counter_halo2_set(
	struct animation_blend_counter_halo2 *counter,
	boolean counts_up,
	real duration)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long tick_count;

	/* rounded as the Xbox's fistp rounds, to the nearest (even) */
	duration = (real)(time ? time->ticks_per_second : 30) * duration;
	tick_count = lrintf(duration);
	if (tick_count < 1)
		tick_count = 1;
	else if (tick_count > ANIMATION_BLEND_COUNTER_HALO2_TICK_LIMIT)
		tick_count = ANIMATION_BLEND_COUNTER_HALO2_TICK_LIMIT;
	tick_count--;
	if (tick_count > 0)
	{
		long progress_after;

		if (counter->duration_ticks)
		{
			boolean was_counting_up = (counter->blend_flags & ANIMATION_BLEND_COUNTER_HALO2_COUNTS_UP_FLAG) != 0;

			if ((counts_up != 0) == was_counting_up && tick_count == (signed char)counter->duration_ticks)
				return;
		}
		if (counter->duration_ticks)
		{
			/* the old fraction over one less than the new stored duration,
			truncated */
			real denominator = (real)(signed char)counter->duration_ticks;

			if (!(denominator > 1.0f))
				denominator = 1.0f;
			progress_after = (long)(((real)(signed char)counter->progress_ticks / denominator) * (real)(tick_count - 1));
		}
		else
		{
			progress_after = counts_up ? 1 : tick_count - 1;
		}
		counter->duration_ticks = (unsigned char)tick_count;
		counter->progress_ticks = (unsigned char)progress_after;
		counter->blend_flags = counts_up ? ANIMATION_BLEND_COUNTER_HALO2_COUNTS_UP_FLAG : 0;
	}
	else
	{
		counter->duration_ticks = 0;
		counter->progress_ticks = 0;
		counter->blend_flags = 0;
	}
}

boolean animation_blend_counter_halo2_advance(
	struct animation_blend_counter_halo2 *counter)
{
	signed char progress, duration;

	if (!counter->duration_ticks || (counter->blend_flags & ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG))
		return FALSE;
	/* Kirk's reads the ticks as signed bytes */
	progress = (signed char)counter->progress_ticks;
	duration = (signed char)counter->duration_ticks;
	if (counter->blend_flags & ANIMATION_BLEND_COUNTER_HALO2_COUNTS_UP_FLAG)
	{
		progress++;
		if (progress >= duration)
		{
			counter->blend_flags |= ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG;
			progress = duration;
		}
	}
	else
	{
		progress--;
		if (progress <= 0)
		{
			counter->blend_flags |= ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG;
			progress = 0;
		}
	}
	counter->progress_ticks = (unsigned char)progress;
	return TRUE;
}

real animation_blend_counter_halo2_get_weight(
	struct animation_blend_counter_halo2 const *counter)
{
	real result, count;

	if (!counter->duration_ticks)
		return 0.0f;
	count = (real)(signed char)counter->duration_ticks;
	if (!(count > 1.0f))
		count = 1.0f;
	result = (real)(signed char)counter->progress_ticks / count;
	switch (counter->curve_type)
	{
	case _animation_blend_halo2_smoothstep:
		/* K smoothstep (unit_animation_layers.cpp @retail 0x10e8e0) */
		result = animation_halo2_pin(result * result * 3.0f - result * result * result * 2.0f, 0.0f, 1.0f);
		break;
	case _animation_blend_halo2_quintic:
	{
		/* K animation_blend_quintic_curve (@retail 0x1d9670) */
		real cube = result * result * result;
		real fourth_power = cube * result;

		result = animation_halo2_pin(fourth_power * result * 6.0f - fourth_power * 15.0f + cube * 10.0f, 0.0f, 1.0f);
		break;
	}
	case _animation_blend_halo2_quadratic_out:
		result -= 1.0f;
		result = 1.0f - result * result;
		break;
	case _animation_blend_halo2_cubic_out:
		result = 1.0f - (1.0f - result) * (1.0f - result) * (1.0f - result);
		break;
	}
	return animation_halo2_pin(result, 0.0f, 1.0f);
}

boolean animation_state_halo2_begin_pose_blend(
	struct animation_state_halo2 *state,
	real seconds,
	long node_count,
	struct animation_orientation_halo2 *previous_orientations,
	struct animation_orientation_halo2 const *current_orientations)
{
	struct animation_blend_counter_halo2 *counter = &state->pose_blend;

	if (node_count <= 0 || seconds <= 0.0f || !previous_orientations || !current_orientations)
		return FALSE;
	if (counter->duration_ticks && !(counter->blend_flags & ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG) &&
		seconds < animation_blend_counter_halo2_seconds_remaining(counter))
	{
		return FALSE;
	}
	counter->duration_ticks = 0;
	counter->progress_ticks = 0;
	counter->blend_flags = 0;
	memcpy(previous_orientations, current_orientations, (size_t)node_count * sizeof(*previous_orientations));
	animation_blend_counter_halo2_set(counter, TRUE, seconds);
	return TRUE;
}

boolean animation_state_halo2_blend_counters_update(
	struct animation_state_halo2 *state)
{
	boolean result = animation_blend_counter_halo2_advance(&state->pose_blend);

	if (state->pose_blend.blend_flags & ANIMATION_BLEND_COUNTER_HALO2_HAS_FINISHED_FLAG)
	{
		state->pose_blend.duration_ticks = 0;
		state->pose_blend.progress_ticks = 0;
		state->pose_blend.blend_flags = 0;
	}
	/* nothing starts the second counter; it keeps its finished flag */
	result |= animation_blend_counter_halo2_advance(&state->second_blend);
	return result;
}

void animation_blend_halo2_node_orientations(
	struct animation_blend_counter_halo2 const *counter,
	long node_count,
	unsigned long const *node_mask,
	struct animation_orientation_halo2 const *previous,
	struct animation_orientation_halo2 *orientations)
{
	real blend;
	long node;

	if (!counter->duration_ticks)
		return;
	blend = animation_blend_counter_halo2_get_weight(counter);
	for (node = 0; node < node_count; node++, previous++, orientations++)
	{
		real dot, rotation_weight = blend, previous_weight = 1.0f - blend, length_squared;

		if (node_mask && !(node_mask[node >> 5] & (1UL << (node & 31))))
			continue;
		dot = orientations->rotation.i * previous->rotation.i + previous->rotation.j * orientations->rotation.j +
			previous->rotation.k * orientations->rotation.k + orientations->rotation.w * previous->rotation.w;
		/* the sign that takes the shorter way */
		if (0.0f > dot)
			rotation_weight = 0.0f - blend;
		orientations->rotation.i = previous->rotation.i * previous_weight + orientations->rotation.i * rotation_weight;
		orientations->rotation.j = orientations->rotation.j * rotation_weight + previous_weight * previous->rotation.j;
		orientations->rotation.k = orientations->rotation.k * rotation_weight + previous_weight * previous->rotation.k;
		orientations->rotation.w = previous->rotation.w * previous_weight + orientations->rotation.w * rotation_weight;
		length_squared = orientations->rotation.i * orientations->rotation.i + orientations->rotation.j * orientations->rotation.j +
			orientations->rotation.k * orientations->rotation.k + orientations->rotation.w * orientations->rotation.w;
		if (length_squared > 0.0f)
		{
			real inverse = (real)(1.0f / sqrt(length_squared));

			orientations->rotation.i *= inverse;
			orientations->rotation.j *= inverse;
			orientations->rotation.k *= inverse;
			orientations->rotation.w *= inverse;
		}
		else
		{
			orientations->rotation.i = 0.0f;
			orientations->rotation.j = 0.0f;
			orientations->rotation.k = 0.0f;
			orientations->rotation.w = 1.0f;
		}
		/* translation and scale by the blend itself */
		orientations->position.x = (orientations->position.x - previous->position.x) * blend + previous->position.x;
		orientations->position.y = (orientations->position.y - previous->position.y) * blend + previous->position.y;
		orientations->position.z = (orientations->position.z - previous->position.z) * blend + previous->position.z;
		orientations->scale = (orientations->scale - previous->scale) * blend + previous->scale;
	}
}

struct animation_state_halo2 *animation_state_halo2_get(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);

	if (!object || object->animation_state.offset == NONE || object->animation_state.size < (short)sizeof(struct animation_state_halo2))
		return NULL;
	return (struct animation_state_halo2 *)((unsigned char *)object + object->animation_state.offset);
}

/* (the devices' plays, devices_halo2.c) K s_animation_state::
channel_play_named (@retail 0x1cb4c0): the graph's clip of that name,
kept with the name as its set */
boolean animation_state_halo2_channel_play_named(
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel,
	long name,
	unsigned long channel_flags)
{
	struct animation_in_graph_halo2 animation_id;

	if (state->graph_tag_index == NONE)
		return FALSE;
	animation_id = animation_graph_halo2_animation_by_name(animation_graph_halo2_get(state->graph_tag_index), name);
	if (animation_id.index == NONE)
		return FALSE;
	return animation_state_halo2_channel_start(state, channel, animation_id, name, NONE, NONE,
		_animation_channel_halo2_source_animation, channel_flags);
}

/* K c_animation_channel::set_frame_ratio (@retail 0x1c6620) */
void animation_channel_halo2_set_frame_ratio(
	struct animation_channel_halo2 *channel,
	real ratio)
{
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);
	real last_frame, frame;

	if (!animation)
		return;
	last_frame = (real)(animation->frame_count - 1) + ANIMATION_HALO2_EPSILON;
	frame = last_frame * ratio;
	animation_channel_halo2_set_frame_position(channel, PIN(frame, 0.0f, last_frame));
}

/* K c_animation_channel::set_frame_ratio_and_advance (@retail 0x1c6920):
the frame events between counted (no callback, as the state's update) */
void animation_channel_halo2_set_frame_ratio_and_advance(
	struct animation_channel_halo2 *channel,
	real ratio,
	struct animation_state_halo2 const *state)
{
	struct animation_halo2 *animation = animation_channel_halo2_get_clip(channel);
	real last_frame, frame;

	if (!animation)
		return;
	channel->delay_ticks = 0;
	last_frame = (real)(animation->frame_count - 1) + ANIMATION_HALO2_EPSILON;
	frame = last_frame * ratio;
	animation_channel_halo2_advance(channel, PIN(frame, 0.0f, last_frame), state);
}

#endif
