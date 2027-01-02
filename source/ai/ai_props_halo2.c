/*
AI_PROPS_HALO2.C

What a Halo 2 actor keeps of the props it tracks (ai_halo2.h): a tracking
record for each enemy it notices, with its own observation of the prop
(frozen at the last sighting once sight is lost) and its view (the last
sighting, the direction and distance categories, the threat level, the
memory and the search); how a perceived prop is lost, remembered, found
again and forgotten; and the threat a tracked prop poses.

What is ours until Kirk's pieces come, each marked in the code: the hazards,
the player's gaze, the target and interest scores and the dialogue's
announcements. The props themselves are the clumps' (ai_clumps_halo2.c).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/ai/actor_props.cpp,
K/src/ai/prop_tracking_and_hazards.cpp and K/src/ai/actor_threat_assessment.cpp;
each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K props.h */
	AI_PROPS_HALO2_NO_PRIORITY = 0, /* K k_prop_no_priority */
	AI_PROPS_HALO2_HIGH_PRIORITY = 3, /* K k_prop_high_priority */
	/* K prop_tracking_and_hazards.cpp: the memory's decay a tick */
	AI_PROPS_HALO2_TARGET_MEMORY_DECAY = 0,
	AI_PROPS_HALO2_OTHER_MEMORY_DECAY = 1,
	AI_PROPS_HALO2_TARGET_MEMORY_DECAY_AFTER_SEARCH = 2,
	AI_PROPS_HALO2_OTHER_MEMORY_DECAY_AFTER_SEARCH = 3,
	/* K actor_threat_assessment.cpp k_maximum_prop_ticks */
	AI_PROPS_HALO2_MAXIMUM_PROP_TICKS = 0x7FFF,
	/* K e_prop_event (props.h) */
	_ai_props_halo2_event_fired = 1,
	/* K's speed, approach and distance categories (props.h) */
	_ai_props_halo2_speed_still = 0,
	_ai_props_halo2_speed_slow,
	_ai_props_halo2_speed_moderate,
	_ai_props_halo2_speed_fast,
	_ai_props_halo2_receding_fast = 0,
	_ai_props_halo2_receding_moderately,
	_ai_props_halo2_receding_slowly,
	_ai_props_halo2_little_radial_motion,
	_ai_props_halo2_approaching_slowly,
	_ai_props_halo2_approaching_moderately,
	_ai_props_halo2_approaching_fast,
	_ai_props_halo2_distance_immediate = 0,
	_ai_props_halo2_distance_close,
	_ai_props_halo2_distance_medium,
	_ai_props_halo2_distance_far,
	_ai_props_halo2_distance_distant,
	/* K actor_datum.h */
	_ai_props_halo2_behavior_class_mounted_weapon = 15,
};

/* K actor_props.cpp, prop_tracking_and_hazards.cpp */
#define AI_PROPS_HALO2_MEMORY_SECONDS 30.0f
#define AI_PROPS_HALO2_UNREACHABLE_TIMEOUT_SECONDS 5.0f
#define AI_PROPS_HALO2_SLOW_SPEED 0.1f
#define AI_PROPS_HALO2_MODERATE_SPEED 0.5f
#define AI_PROPS_HALO2_FAST_SPEED 1.0f
#define AI_PROPS_HALO2_APPROACH_SECONDS 0.2f
#define AI_PROPS_HALO2_CLOSE_DISTANCE 1.0f
#define AI_PROPS_HALO2_MEDIUM_DISTANCE 6.0f
#define AI_PROPS_HALO2_FAR_DISTANCE 10.0f
#define AI_PROPS_HALO2_DISTANT_DISTANCE 30.0f
#define AI_PROPS_HALO2_LOST_SIGHT_GRACE_SECONDS 0.33f
#define AI_PROPS_HALO2_LOST_SIGHT_GRACE_DISTANCE_SQUARED 1.0f
#define AI_PROPS_HALO2_POSITION_CHECK_SECONDS 1.5f
#define AI_PROPS_HALO2_SCATTER_POSITION_CHECK_SECONDS 10.0f
/* K actor_threat_assessment.cpp */
#define AI_PROPS_HALO2_POINT_BLANK_RANGE 1.0f
#define AI_PROPS_HALO2_NEARBY_THREAT_RANGE 12.0f
#define AI_PROPS_HALO2_RECENT_SIGHTING_SECONDS 1.0f
#define AI_PROPS_HALO2_RECENT_ATTACKER_SECONDS 1.5f
#define AI_PROPS_HALO2_DIRECT_FACING_COSINE 0.9925f
#define AI_PROPS_HALO2_CLOSE_FACING_COSINE 0.9063f
#define AI_PROPS_HALO2_DIRECT_FACING_DISTANCE 0.5f
#define AI_PROPS_HALO2_CLOSE_FACING_DISTANCE 1.5f
#define AI_PROPS_HALO2_COSINE_60_DEGREES 0.5f
#define AI_PROPS_HALO2_NO_FORWARD_INTERSECTION 3.402823466e+38F

/* ---------- private code */

static struct main_halo2_game_time *ai_props_halo2_time(void)
{
	return main_halo2_game_time();
}

static long ai_props_halo2_game_time(void)
{
	struct main_halo2_game_time *time = ai_props_halo2_time();

	return time ? time->game_time : 0;
}

static short ai_props_halo2_ticks_per_second(void)
{
	struct main_halo2_game_time *time = ai_props_halo2_time();

	return time && time->ticks_per_second > 0 ? time->ticks_per_second : 30;
}

static real ai_props_halo2_seconds_per_tick(void)
{
	struct main_halo2_game_time *time = ai_props_halo2_time();

	return time && time->seconds_per_tick > 0.0f ? time->seconds_per_tick : 1.0f / 30.0f;
}

/* K real_to_long */
static long ai_props_halo2_real_to_long(real value)
{
	return lrintf(value);
}

/* K g_ai_prop_types_table (actor_props.cpp): a type's sight priority
increment, sharing, observation and tracking */
struct ai_prop_type_halo2 const ai_prop_types_halo2[PROP_HALO2_TYPE_COUNT] =
{
	{ 0, 0, NONE, NONE, NONE },
	{ _prop_halo2_enemy, 5, _prop_halo2_individual_notice, _prop_halo2_private_observation, _prop_halo2_track_by_priority },
	{ _prop_halo2_ally, 2, _prop_halo2_individual_notice, _prop_halo2_observation_each_tick, _prop_halo2_optional_tracking },
	{ _prop_halo2_projectile, 5, _prop_halo2_individual_notice, _prop_halo2_observation_each_tick,
		_prop_halo2_optional_tracking },
	{ _prop_halo2_vehicle_without_actor, 1, _prop_halo2_share_on_notice, _prop_halo2_shared_observation,
		_prop_halo2_optional_tracking },
	{ _prop_halo2_body_timing, 1, _prop_halo2_share_on_notice, _prop_halo2_shared_observation, _prop_halo2_optional_tracking },
	{ _prop_halo2_enemy_body, 1, _prop_halo2_share_on_notice, _prop_halo2_shared_observation, _prop_halo2_optional_tracking },
	{ _prop_halo2_ally_body, 1, _prop_halo2_share_on_notice, _prop_halo2_shared_observation, _prop_halo2_optional_tracking },
	{ _prop_halo2_immediate_notice, 1, _prop_halo2_share_on_notice, _prop_halo2_shared_observation,
		_prop_halo2_optional_tracking },
};

/* K prop_observation_initialize (actor_props.cpp @retail 0x25c3e0) */
void ai_props_halo2_observation_initialize(
	struct ai_observation_halo2 *observation)
{
	observation->excluded_object_index = NONE;
	observation->drives_collision_hazard = FALSE;
	observation->has_combat_behavior = FALSE;
	observation->has_depleted_body = FALSE;
	observation->is_flying = FALSE;
	observation->is_engaged_in_combat = FALSE;
	observation->has_just_died = FALSE;
	observation->sample_ticks = NONE;
	observation->is_below_combat_stance = TRUE;
	observation->has_fired_recently = FALSE;
	observation->is_submerged = FALSE;
	observation->is_vehicle_gunner = FALSE;
	observation->vehicle_index = NONE;
	observation->has_target_priority_bonus = FALSE;
	observation->path_position.point.x = observation->path_position.point.y = observation->path_position.point.z = 0.0f;
	observation->path_position.binding_index = NONE;
	observation->sector_index = NONE;
	observation->is_path_location_valid = FALSE;
}

/* K prop_view_reset (actor_props.cpp, inline): both searches over */
static void ai_props_halo2_view_reset(
	struct ai_prop_view_halo2 *view)
{
	view->is_joint_search_complete = FALSE;
	view->is_search_complete = FALSE;
	view->has_search_failed = FALSE;
	view->search_mode = _prop_halo2_search_last_known_position;
	view->needs_search_restart = TRUE;
	view->needs_joint_search_restart = TRUE;
	view->is_last_position_checked = FALSE;
	view->position_check_ticks = 0;
	view->last_position_detection = _prop_halo2_detection_none;
}

/* K prop_view_initialize (actor_props.cpp @retail 0x25c440) */
static void ai_props_halo2_view_initialize(
	struct ai_prop_view_halo2 *view)
{
	view->last_seen_time = NONE;
	view->first_seen_time = NONE;
	view->unreachable_time = NONE;
	view->last_position_detection = _prop_halo2_detection_none;
	view->visibility = _prop_halo2_perception_blocked;
	view->last_position_visibility = _prop_halo2_perception_blocked;
	view->enemy_attention = 0.0f;
	view->weighted_damage_from_prop = 0.0f;
	view->unused_tracking_value = 0.0f;
	view->strength_advantage = 0.0f;
	view->has_remembered_position = FALSE;
	view->search_direction.i = view->search_direction.j = view->search_direction.k = 0.0f;
	view->contact_lost_time = NONE;
	view->is_approaching = FALSE;
	view->approach_ticks = 0;
	ai_props_halo2_view_reset(view);
}

static struct ai_prop_view_halo2 *ai_props_halo2_view_from_reference(
	struct ai_prop_reference_halo2 const *reference)
{
	struct ai_prop_tracking_halo2 *tracking = reference ? ai_props_halo2_tracking_get(reference->tracking_index) : NULL;

	return tracking ? &tracking->view : NULL;
}

/* K actor_on_prop_reference_removed (actor_unit_management.cpp @retail
0x1e2150), the uses this engine has: the target, the threats and a prop
goal. (The hazard, the surprise, the grenade target and the direction
overrides come with their systems) */
void ai_props_halo2_on_reference_removed(
	long actor_index,
	long prop_ref_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	if (!actor)
		return;
	if (actor->current_target_prop_ref_index == prop_ref_index)
		actor->current_target_prop_ref_index = NONE;
	if (actor->highest_threat_prop_ref_index == prop_ref_index)
		actor->highest_threat_prop_ref_index = NONE;
	if (actor->threat_prop_ref_index == prop_ref_index)
		actor->threat_prop_ref_index = NONE;
	if (actor->goal_type == _actor_halo2_goal_prop)
	{
		long goal_prop_ref_index;

		/* K goal_prop_ref_index shares goal_target's first bytes */
		memcpy(&goal_prop_ref_index, &actor->goal_target, sizeof(goal_prop_ref_index));
		if (goal_prop_ref_index == prop_ref_index)
		{
			actor->goal_type = _actor_halo2_goal_none;
			actor->target_object_index = NONE;
		}
	}
}

/* ---------- public code */

struct ai_prop_tracking_halo2 *ai_props_halo2_tracking_get(
	long tracking_index)
{
	if (tracking_index == NONE || !main_halo2_storage.trackings || !main_halo2_storage.trackings->valid)
		return NULL;
	return data_halo2_datum_get(main_halo2_storage.trackings, tracking_index);
}

struct ai_prop_view_halo2 *ai_props_halo2_view(
	long prop_ref_index)
{
	return ai_props_halo2_view_from_reference(ai_prop_reference_halo2_get(prop_ref_index));
}

struct ai_observation_halo2 *ai_props_halo2_tracked_observation(
	long prop_ref_index)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_prop_tracking_halo2 *tracking = reference ? ai_props_halo2_tracking_get(reference->tracking_index) : NULL;

	return tracking ? &tracking->observation : NULL;
}

/* K prop_search_reset (actor_props.cpp @retail 0x25c4e0). (The prop's
announcement flags come with the clumps' dialogue) */
void ai_props_halo2_search_reset(
	long prop_ref_index)
{
	struct ai_prop_view_halo2 *view = ai_props_halo2_view(prop_ref_index);

	if (view)
		ai_props_halo2_view_reset(view);
}

/* K prop_tracking_allocate (actor_props.cpp @retail 0x25c570): a free or
stale slot among the actor's eight, else the lowest priority below the
request (the oldest sample on a tie), its occupant forgotten */
long ai_props_halo2_tracking_allocate(
	long actor_index,
	long prop_ref_index,
	short priority)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	long tracking_index = NONE;
	short slot_index = NONE, lowest_priority = NONE, i;
	long oldest_sample_ticks = NONE;

	if (!actor)
		return NONE;
	for (i = 0; i < AI_HALO2_TRACKED_PROP_LIMIT; i++)
	{
		long *tracked_reference = &actor->tracked_prop_ref_indices[i];
		struct ai_prop_reference_halo2 *prop_ref;
		short tracked_priority;
		struct ai_observation_halo2 *observation;

		if (*tracked_reference == NONE)
		{
			slot_index = i;
			break;
		}
		prop_ref = ai_prop_reference_halo2_get(*tracked_reference);
		if (!prop_ref)
		{
			*tracked_reference = NONE;
			slot_index = i;
			break;
		}
		tracked_priority = prop_ref->tracking_priority;
		observation = ai_actors_halo2_observe(*tracked_reference);
		if (tracked_priority < priority &&
			(slot_index == NONE || tracked_priority < lowest_priority ||
			(tracked_priority == lowest_priority && observation && observation->sample_ticks < oldest_sample_ticks)))
		{
			slot_index = i;
			lowest_priority = tracked_priority;
			oldest_sample_ticks = observation ? observation->sample_ticks : NONE;
		}
	}
	if (slot_index != NONE)
	{
		long *tracked_reference = &actor->tracked_prop_ref_indices[slot_index];
		long old_index = *tracked_reference;

		if (old_index != NONE)
			ai_props_halo2_forget(old_index, ai_prop_reference_halo2_get(old_index)->actor_index);
		/* (K reclaims inactive records when the pool is full, K
		prop_tracking_reclaim_inactive: ours has room for every actor's
		eight) */
		tracking_index = main_halo2_storage.trackings ? data_halo2_datum_new(main_halo2_storage.trackings) : NONE;
		if (tracking_index != NONE)
		{
			struct ai_prop_tracking_halo2 *tracking = ai_props_halo2_tracking_get(tracking_index);

			ai_prop_reference_halo2_get(prop_ref_index)->tracking_index = tracking_index;
			*tracked_reference = prop_ref_index;
			ai_props_halo2_observation_initialize(&tracking->observation);
			ai_props_halo2_view_initialize(&tracking->view);
			ai_halo2_statistics()->trackings_allocated++;
		}
		else
			*tracked_reference = NONE;
	}
	return tracking_index;
}

/* K prop_tracking_release (actor_props.cpp @retail 0x25c780): the record
freed and the actor's slot emptied; an enemy (tracked by priority) is
unnoticed again */
void ai_props_halo2_tracking_release(
	long actor_index,
	long prop_ref_index)
{
	struct ai_prop_reference_halo2 *prop_ref = ai_prop_reference_halo2_get(prop_ref_index);
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	short i;

	if (!prop_ref)
		return;
	if (prop_ref->tracking_index != NONE && ai_props_halo2_tracking_get(prop_ref->tracking_index))
		data_halo2_datum_delete(main_halo2_storage.trackings, prop_ref->tracking_index);
	prop_ref->tracking_index = NONE;
	for (i = 0; actor && i < AI_HALO2_TRACKED_PROP_LIMIT; i++)
	{
		if (actor->tracked_prop_ref_indices[i] == prop_ref_index)
		{
			actor->tracked_prop_ref_indices[i] = NONE;
			break;
		}
	}
	if (ai_prop_types_halo2[prop_ref->type].tracking_mode == _prop_halo2_track_by_priority)
		prop_ref->state = _prop_halo2_unnoticed;
	else if (prop_ref->state >= _prop_halo2_remembered || prop_ref->state == _prop_halo2_just_lost)
		prop_ref->state = _prop_halo2_perceived;
}

/* K actor_forget_prop (actor_props.cpp @retail 0x25c820) */
void ai_props_halo2_forget(
	long prop_ref_index,
	long actor_index)
{
	struct ai_prop_reference_halo2 *prop_ref = ai_prop_reference_halo2_get(prop_ref_index);

	if (!prop_ref)
		return;
	if (prop_ref->tracking_index != NONE)
		ai_props_halo2_tracking_release(actor_index, prop_ref_index);
	prop_ref->state = _prop_halo2_unnoticed;
	prop_ref->notice_progress = 0.0f;
}

/* K actor_remember_prop (actor_props.cpp @retail 0x25c860): remembered; the
first time, the last known position kept, the search reset, thirty seconds
of memory and the direction to search in (from the last known position
toward where the object is now) */
void ai_props_halo2_remember(
	long prop_ref_index)
{
	struct ai_prop_reference_halo2 *prop_ref = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_observation_halo2 *observation = prop_ref ? ai_actors_halo2_observe(prop_ref_index) : NULL;
	struct ai_prop_view_halo2 *view = ai_props_halo2_view_from_reference(prop_ref);
	boolean already_remembered;

	if (!prop_ref)
		return;
	already_remembered = prop_ref->state >= _prop_halo2_remembered;
	prop_ref->state = _prop_halo2_remembered;
	if (view && !already_remembered && observation)
	{
		real_point3d const *last_known_position = &observation->position;

		ai_halo2_statistics()->props_remembered++;
		view->position_check_ticks = 0;
		view->has_remembered_position = TRUE;
		view->remembered_position = *last_known_position;
		view->last_position_detection = prop_ref->visual_detection_level;
		view->last_position_visibility = view->visibility;
		/* resetting the search clears the detection just copied, as K's */
		ai_props_halo2_search_reset(prop_ref_index);
		view->memory_remaining_ticks = (short)ai_props_halo2_real_to_long(ai_props_halo2_ticks_per_second() *
			AI_PROPS_HALO2_MEMORY_SECONDS);
		view->contact_lost_time = ai_props_halo2_game_time();
		view->is_approaching = FALSE;
		view->approach_ticks = 0;
		if (view->last_seen_time >= 0)
		{
			real_point3d origin;
			real length;

			object_halo2_world_position(prop_ref->object_index, &origin);
			view->search_direction.i = origin.x - last_known_position->x;
			view->search_direction.j = origin.y - last_known_position->y;
			view->search_direction.k = origin.z - last_known_position->z;
			length = (real)sqrt(view->search_direction.i * view->search_direction.i +
				view->search_direction.j * view->search_direction.j + view->search_direction.k * view->search_direction.k);
			if (length > 0.0f)
			{
				view->search_direction.i /= length;
				view->search_direction.j /= length;
				view->search_direction.k /= length;
			}
		}
		else
			view->search_direction.i = view->search_direction.j = view->search_direction.k = 0.0f;
	}
}

/* K prop_ref_can_be_remembered (actor_props.cpp @retail 0x25da40): a
tracked prop, unless its actor is a mounted weapon or a rider who isn't a
gunner; an untracked one only if it's a friendly player */
boolean ai_props_halo2_can_be_remembered(
	struct ai_prop_reference_halo2 const *prop_ref)
{
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_ref->prop_index);

	if (!prop)
		return FALSE;
	if (prop_ref->tracking_index != NONE)
	{
		struct actor_halo2 *actor = prop->actor_index != NONE ? actor_halo2_get(prop->actor_index) : NULL;

		if (actor && (actor->behavior_class == _ai_props_halo2_behavior_class_mounted_weapon ||
			(actor->is_passenger && !actor->is_gunner)))
			return FALSE;
		return TRUE;
	}
	return prop->is_player_controlled && !prop->is_hostile;
}

/* K prop_search_finish (actor_props.cpp @retail 0x25d420): the search
over, a failure if the place was unreachable. (The clump's lines for the
timeout, the places run out and the unreachable come with the dialogue) */
void ai_props_halo2_search_finish(
	long prop_ref_index,
	short reason,
	long actor_index)
{
	struct ai_prop_view_halo2 *view = ai_props_halo2_view(prop_ref_index);

	(void)actor_index;
	if (!view)
		return;
	if (!view->is_search_complete)
		ai_halo2_statistics()->searches_finished++;
	view->is_search_complete = TRUE;
	if (reason == _prop_halo2_search_unreachable)
		view->has_search_failed = TRUE;
}

/* K prop_classify_facing (actor_threat_assessment.cpp @retail 0x264260):
how directly the prop faces the actor, from the direction to it and its
facing */
short ai_props_halo2_classify_facing(
	real_vector3d const *direction,
	real_vector3d const *facing,
	real distance)
{
	real cosine = 0.0f - (direction->k * facing->k + direction->j * facing->j + direction->i * facing->i);
	real lateral;

	if (cosine <= 0.0f)
		lateral = AI_PROPS_HALO2_NO_FORWARD_INTERSECTION;
	else if (cosine >= 1.0f)
		lateral = 0.0f;
	else
		lateral = (real)(sqrt(1.0f - cosine * cosine) * distance);
	if (cosine > AI_PROPS_HALO2_DIRECT_FACING_COSINE || lateral < AI_PROPS_HALO2_DIRECT_FACING_DISTANCE)
		return _prop_halo2_facing_directly;
	if (cosine > AI_PROPS_HALO2_CLOSE_FACING_COSINE || lateral < AI_PROPS_HALO2_CLOSE_FACING_DISTANCE)
		return _prop_halo2_facing_closely;
	if (cosine > AI_PROPS_HALO2_COSINE_60_DEGREES)
		return _prop_halo2_facing_toward;
	if (cosine > 0.0f)
		return _prop_halo2_facing_sideways;
	return _prop_halo2_facing_away;
}

/* K prop_ref_update_tracking (prop_tracking_and_hazards.cpp @retail
0x264330), the parts this engine has: the type, the actor's own observation
refreshed while the prop is perceived or just lost (or detected, or when
forced), then the direction and distance from the known position, the
unreachable mark's timeout, and the speed, approach, distance and facing
categories. (The swarms' creature, the hazards, the player's gaze and the
target score come with their systems) */
void ai_props_halo2_update_tracking(
	long actor_index,
	long prop_ref_index,
	real_point3d const *origin,
	boolean force)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_prop_halo2 *prop = reference ? ai_prop_halo2_get(reference->prop_index) : NULL;
	struct object_halo2 *object = reference ? object_halo2_get(reference->object_index) : NULL;
	struct object_halo2_header const *header = reference ? object_halo2_header_get(reference->object_index) : NULL;
	struct ai_prop_tracking_halo2 *tracking;
	struct ai_prop_view_halo2 *view = NULL;
	struct ai_observation_halo2 *known_state;
	boolean can_refresh_observation = FALSE, is_unit;
	long time = ai_props_halo2_game_time();

	if (!actor || !actor->is_awake || !reference || !prop || !object || !header)
		return;
	is_unit = (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK) != 0;
	/* sampling goes on briefly after sight is lost; later it needs detection or a request */
	if ((reference->state >= _prop_halo2_perceived && reference->state <= _prop_halo2_just_lost) || force ||
		(reference->state >= _prop_halo2_perceived && reference->detection_level > _prop_halo2_detection_none))
		can_refresh_observation = TRUE;
	/* (the bodies' type comes with the dead: callers skip a dead unit) */
	if (reference->state >= _prop_halo2_perceived && reference->state <= _prop_halo2_just_lost)
		reference->type = prop->type;
	tracking = ai_props_halo2_tracking_get(reference->tracking_index);
	if (tracking)
	{
		view = &tracking->view;
		if (can_refresh_observation)
			ai_actors_halo2_sample_object(reference->object_index, &tracking->observation, reference->recent_event_type);
	}
	/* (an untracked prop's observation is the shared one, sampled each
	tick: K's _prop_observation_each_tick, ai_actors_halo2_observe) */
	known_state = ai_actors_halo2_observe(prop_ref_index);
	if (!known_state)
		return;
	if (view)
	{
		real_vector3d *direction = &view->direction_to_object;

		direction->i = known_state->position.x - origin->x;
		direction->j = known_state->position.y - origin->y;
		direction->k = known_state->position.z - origin->z;
		reference->distance = (real)sqrt(direction->i * direction->i + direction->j * direction->j + direction->k * direction->k);
		if (reference->distance > 0.0f)
		{
			direction->i /= reference->distance;
			direction->j /= reference->distance;
			direction->k /= reference->distance;
		}
		else
		{
			/* K g_real_math_forward3d */
			direction->i = 1.0f;
			direction->j = direction->k = 0.0f;
		}
		if (view->unreachable_time != NONE &&
			view->unreachable_time + ai_props_halo2_real_to_long((real)ai_props_halo2_ticks_per_second() *
				AI_PROPS_HALO2_UNREACHABLE_TIMEOUT_SECONDS) < time)
			view->unreachable_time = NONE; /* K prop_mark_unreachable(..., false), its score waits with the scores */
	}
	else
	{
		real x = known_state->position.x - origin->x;
		real y = known_state->position.y - origin->y;
		real z = known_state->position.z - origin->z;

		reference->distance = (real)sqrt(z * z + y * y + x * x);
	}
	if (view && can_refresh_observation)
	{
		real_vector3d const *direction = &view->direction_to_object;
		struct object_halo2 *root = object_halo2_get(object->parent_index != NONE ? object->parent_index : reference->object_index);
		real_vector3d velocity = root ? root->linear_velocity : object->linear_velocity;
		real speed = (real)sqrt(velocity.i * velocity.i + velocity.j * velocity.j + velocity.k * velocity.k);
		real approach;
		real_vector3d facing;

		if (speed < AI_PROPS_HALO2_SLOW_SPEED)
			view->speed_category = _ai_props_halo2_speed_still;
		else if (speed < AI_PROPS_HALO2_MODERATE_SPEED)
			view->speed_category = _ai_props_halo2_speed_slow;
		else if (speed < AI_PROPS_HALO2_FAST_SPEED)
			view->speed_category = _ai_props_halo2_speed_moderate;
		else
			view->speed_category = _ai_props_halo2_speed_fast;
		/* only sustained motion toward the actor counts as an approach */
		approach = 0.0f - (direction->k * velocity.k + direction->j * velocity.j + direction->i * velocity.i);
		if (approach < -AI_PROPS_HALO2_FAST_SPEED)
			view->approach_category = _ai_props_halo2_receding_fast;
		else if (approach < -AI_PROPS_HALO2_MODERATE_SPEED)
			view->approach_category = _ai_props_halo2_receding_moderately;
		else if (approach < -AI_PROPS_HALO2_SLOW_SPEED)
			view->approach_category = _ai_props_halo2_receding_slowly;
		else if (approach < AI_PROPS_HALO2_SLOW_SPEED)
			view->approach_category = _ai_props_halo2_little_radial_motion;
		else if (approach < AI_PROPS_HALO2_MODERATE_SPEED)
			view->approach_category = _ai_props_halo2_approaching_slowly;
		else if (approach < AI_PROPS_HALO2_FAST_SPEED)
			view->approach_category = _ai_props_halo2_approaching_moderately;
		else
			view->approach_category = _ai_props_halo2_approaching_fast;
		if ((signed char)view->approach_category < _ai_props_halo2_approaching_slowly)
		{
			view->is_approaching = FALSE;
			view->approach_ticks = 0;
		}
		else
		{
			++view->approach_ticks;
			if (view->approach_ticks >= ai_props_halo2_real_to_long((real)ai_props_halo2_ticks_per_second() *
				AI_PROPS_HALO2_APPROACH_SECONDS))
			{
				view->approach_ticks = ai_props_halo2_ticks_per_second();
				view->is_approaching = TRUE;
			}
		}
		if (reference->distance < AI_PROPS_HALO2_CLOSE_DISTANCE)
			view->distance_category = _ai_props_halo2_distance_immediate;
		else if (reference->distance < AI_PROPS_HALO2_MEDIUM_DISTANCE)
			view->distance_category = _ai_props_halo2_distance_close;
		else if (reference->distance < AI_PROPS_HALO2_FAR_DISTANCE)
			view->distance_category = _ai_props_halo2_distance_medium;
		else if (reference->distance < AI_PROPS_HALO2_DISTANT_DISTANCE)
			view->distance_category = _ai_props_halo2_distance_far;
		else
			view->distance_category = _ai_props_halo2_distance_distant;
		/* K unit_get_aim_direction for a unit, else the object's forward */
		if (is_unit && unit_halo2_get(reference->object_index))
			facing = unit_halo2_get(reference->object_index)->aim_direction;
		else
			facing = object->forward;
		view->facing_category = (signed char)ai_props_halo2_classify_facing(direction, &facing, reference->distance);
	}
}

/* K actor_notice_prop (actor_props.cpp @retail 0x25c230): perceived, with
the highest of the old, shared and given priorities; an enemy gets a
tracking record; on a first notice or a remembered prop found again, the
prop is sampled, and a type shared on notice makes the clump aware. (K's
reaction, actor_on_prop_noticed, is our combat alert in ai_actors_halo2.c;
its sighting record, K clump_record_enemy_sighting, comes with K
actor_on_prop_sighted and the dialogue) */
void ai_props_halo2_notice(
	long actor_index,
	long prop_ref_index,
	short priority,
	real_point3d const *origin)
{
	struct ai_prop_reference_halo2 *prop_ref = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_prop_halo2 *prop = prop_ref ? ai_prop_halo2_get(prop_ref->prop_index) : NULL;
	short highest;
	boolean was_perceived;

	if (!prop)
		return;
	prop_ref->type = prop->type;
	highest = prop->shared_priority > prop_ref->tracking_priority ? prop->shared_priority : prop_ref->tracking_priority;
	prop_ref->tracking_priority = priority > highest ? priority : highest;
	was_perceived = prop_ref->state >= _prop_halo2_perceived && prop_ref->state <= _prop_halo2_just_lost;
	prop_ref->state = _prop_halo2_perceived;
	if (ai_prop_types_halo2[prop_ref->type].tracking_mode == _prop_halo2_track_by_priority &&
		prop_ref->tracking_index == NONE)
		ai_props_halo2_tracking_allocate(actor_index, prop_ref_index, prop_ref->tracking_priority);
	if (!was_perceived)
	{
		struct ai_observation_halo2 *observation = ai_actors_halo2_observe(prop_ref_index);

		if (observation)
			observation->has_perception_update = 1;
		/* a type shared on notice: the clump's awareness and observation */
		if (prop->awareness_state <= _prop_halo2_unnoticed &&
			ai_prop_types_halo2[prop->type].awareness_sharing_mode == _prop_halo2_share_on_notice)
		{
			prop->awareness_state = _prop_halo2_perceived;
			ai_actors_halo2_sample_object(prop->object_index, &prop->observation, NONE);
		}
		ai_props_halo2_update_tracking(actor_index, prop_ref_index, origin, FALSE);
	}
}

/* K prop_ref_update_awareness (prop_tracking_and_hazards.cpp @retail
0x264b50), its end for a tracked prop: the last clear detection's time, and
the last sighting's ground point and time. (The target and interest
scores come with K actor_score_target and actor_score_prop_interest) */
void ai_props_halo2_record_awareness(
	long prop_ref_index)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_prop_view_halo2 *view = ai_props_halo2_view_from_reference(reference);
	struct ai_observation_halo2 *observation;
	long now = ai_props_halo2_game_time();

	if (!reference)
		return;
	if (view)
	{
		if (reference->detection_level >= _prop_halo2_detection_clear)
			view->last_detection_time = now;
		if (reference->visual_detection_level > _prop_halo2_detection_none)
		{
			long sector_index;

			ai_path_halo2_find_root_ground_point(reference->object_index, &sector_index, &view->last_seen_position);
			view->last_seen_time = now;
			if (view->first_seen_time == NONE)
				view->first_seen_time = now;
		}
	}
	observation = ai_actors_halo2_observe(prop_ref_index);
	if (observation)
		observation->has_perception_update = 1;
}

/* K prop_ref_tick_timers (actor_threat_assessment.cpp @retail 0x263670):
the event's timer, the body's depleted ticks, and for a tracked prop the
recent attack's age, the lost sight's grace and the ticks in view */
void ai_props_halo2_tick_timers(
	long prop_ref_index)
{
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_observation_halo2 *observation;
	struct ai_prop_view_halo2 *view;

	if (!node)
		return;
	if (node->event_remaining_ticks > 0)
	{
		--node->event_remaining_ticks;
		if (node->event_remaining_ticks == 0)
			node->recent_event_type = NONE;
	}
	observation = node->tracking_index != NONE ? ai_props_halo2_tracked_observation(prop_ref_index) : NULL;
	view = ai_props_halo2_view_from_reference(node);
	if (observation)
	{
		if (observation->has_depleted_body)
			++observation->depleted_body_ticks;
		else
			observation->depleted_body_ticks = 0;
	}
	if (view)
	{
		if (view->attacker_age_ticks != NONE)
		{
			++view->attacker_age_ticks;
			if ((real)view->attacker_age_ticks * ai_props_halo2_seconds_per_tick() >= AI_PROPS_HALO2_RECENT_ATTACKER_SECONDS)
			{
				view->is_recent_attacker = FALSE;
				view->attacker_age_ticks = NONE;
			}
		}
		if (view->lost_sight_grace_ticks > 0)
			--view->lost_sight_grace_ticks;
		if (node->visual_detection_level >= _prop_halo2_detection_faint)
		{
			if (view->visible_ticks < AI_PROPS_HALO2_MAXIMUM_PROP_TICKS)
				++view->visible_ticks;
		}
		else
			view->visible_ticks = 0;
	}
}

/* K actor_refresh_sight_and_memory (prop_tracking_and_hazards.cpp @retail
0x262ba0), each prop's memory after this tick's perception: a perceived
prop out of sight is just lost (a grace of a third of a second), then
remembered; a remembered prop's last known position is checked, it is
found again in sight, or it fades from memory (the current target only
once its search is over) and is forgotten. The target is sampled each tick.
(Ours: the notices and the found-again progress run on the actor's sight
checks, ai_actors_halo2.c, and the timers run before them,
ai_props_halo2_tick_timers) */
void ai_props_halo2_refresh_memory(
	long actor_index,
	real_point3d const *origin)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	long prop_ref_index;

	if (!actor)
		return;
	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(prop_ref_index);
		long next;
		short old_state;
		boolean use_sample = FALSE;

		if (!node)
			break;
		next = node->next_index;
		old_state = node->state;
		if (prop_ref_index == actor->current_target_prop_ref_index)
		{
			node->tracking_priority = AI_PROPS_HALO2_HIGH_PRIORITY;
			use_sample = TRUE;
		}
		switch (node->state)
		{
		case _prop_halo2_just_lost:
			/* a brief loss of sight need not send the actor searching */
			if (ai_props_halo2_can_be_remembered(node))
			{
				if (node->visual_detection_level > _prop_halo2_detection_none)
					ai_props_halo2_notice(actor_index, prop_ref_index, NONE, origin);
				else
				{
					struct ai_prop_view_halo2 *view = ai_props_halo2_view_from_reference(node);
					real_point3d position;

					object_halo2_world_position(node->object_index, &position);
					/* moving away from the last sample ends the grace early */
					if (view && view->lost_sight_grace_ticks)
					{
						struct ai_observation_halo2 *known = ai_actors_halo2_observe(prop_ref_index);
						real dx = known ? known->position.x - position.x : 0.0f;
						real dy = known ? known->position.y - position.y : 0.0f;

						if (dx * dx + dy * dy > AI_PROPS_HALO2_LOST_SIGHT_GRACE_DISTANCE_SQUARED)
							ai_props_halo2_remember(prop_ref_index);
					}
					else
						ai_props_halo2_remember(prop_ref_index);
				}
			}
			else
			{
				ai_props_halo2_on_reference_removed(actor_index, prop_ref_index);
				ai_props_halo2_forget(prop_ref_index, actor_index);
			}
			break;
		case _prop_halo2_perceived:
			/* (K prop_ref_can_test_perception: always for an actor's own
			enemies without the clumps) */
			if (!node->visual_detection_level)
			{
				if (ai_props_halo2_can_be_remembered(node))
				{
					struct ai_prop_view_halo2 *view = ai_props_halo2_view_from_reference(node);

					node->state = _prop_halo2_just_lost;
					if (view)
						view->lost_sight_grace_ticks = (short)ai_props_halo2_real_to_long(ai_props_halo2_ticks_per_second() *
							AI_PROPS_HALO2_LOST_SIGHT_GRACE_SECONDS);
				}
				else
					ai_props_halo2_forget(prop_ref_index, actor_index);
			}
			break;
		case _prop_halo2_remembered:
			if (ai_props_halo2_can_be_remembered(node))
			{
				struct ai_prop_view_halo2 *view = ai_props_halo2_view_from_reference(node);

				if (view && !view->is_last_position_checked)
				{
					/* with a scatter distance, the last position is checked longer */
					real check_seconds = AI_PROPS_HALO2_POSITION_CHECK_SECONDS;
					struct character_weapon_halo2 *properties = ai_actors_halo2_weapon_settings(actor);

					if (properties && properties->scatter_distance > 0.0f)
						check_seconds = AI_PROPS_HALO2_SCATTER_POSITION_CHECK_SECONDS;
					if (view->last_position_detection >= _prop_halo2_detection_clear)
					{
						view->position_check_ticks++;
						if (view->position_check_ticks * ai_props_halo2_seconds_per_tick() >= check_seconds)
							view->is_last_position_checked = TRUE;
					}
					else
						view->position_check_ticks = 0;
				}
				if (node->visual_detection_level > _prop_halo2_detection_none)
				{
					node->state = _prop_halo2_being_reacquired;
					node->notice_progress = 0.0f;
				}
				else if (view)
				{
					/* once the search ends the target fades, the others faster */
					view->memory_remaining_ticks -= prop_ref_index == actor->current_target_prop_ref_index ?
						(view->is_search_complete ? AI_PROPS_HALO2_TARGET_MEMORY_DECAY_AFTER_SEARCH : AI_PROPS_HALO2_TARGET_MEMORY_DECAY) :
						(view->is_search_complete ? AI_PROPS_HALO2_OTHER_MEMORY_DECAY_AFTER_SEARCH : AI_PROPS_HALO2_OTHER_MEMORY_DECAY);
					if (view->memory_remaining_ticks < 0)
					{
						ai_props_halo2_on_reference_removed(actor_index, prop_ref_index);
						ai_props_halo2_forget(prop_ref_index, actor_index);
					}
				}
			}
			else
			{
				ai_props_halo2_on_reference_removed(actor_index, prop_ref_index);
				ai_props_halo2_forget(prop_ref_index, actor_index);
			}
			break;
		case _prop_halo2_being_reacquired:
			/* losing sight again interrupts it (the progress runs on the
			sight checks) */
			if (!node->visual_detection_level)
			{
				ai_props_halo2_remember(prop_ref_index);
				node->notice_progress = 0.0f;
			}
			break;
		default:
			break;
		}
		(void)old_state; /* (K rescores the prop on a change: the scores come with K actor_score_target) */
		/* (ours: a dead unit isn't sampled; the bodies come with the dead) */
		if (use_sample && ai_actors_halo2_unit_is_alive(node->object_index))
			ai_props_halo2_update_tracking(actor_index, prop_ref_index, origin, FALSE);
		prop_ref_index = next;
	}
}

/* K actor_select_tracked_props (prop_tracking_and_hazards.cpp @retail
0x263210): the props the actor tracks, by their clump's shared
priorities. A tracked prop stays with a positive priority; a noticed
untracked one (even lost from sight) can come in at zero; the best eight
keep or get a tracking record, sampled from the actor's head, and the rest
are forgotten. (Ours: K reclaims sleeping actors' records when the pool is
full, prop_tracking_reclaim_inactive @retail 0x25db60: it has room for
every actor's eight here. K's qsort (with K prop_tracking_compare_priority
@retail 0x2631f0, higher first) leaves the order of equal priorities to
the Xbox's qsort; ours keeps them in the list's order) */
struct ai_props_halo2_tracking_candidate
{
	long prop_ref_index;
	short priority;
};

void ai_props_halo2_select_tracked_props(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_props_halo2_tracking_candidate candidates[AI_HALO2_CLUMP_PROP_LIMIT];
	short count = 0, active_count = 0, current = 0, i;
	long prop_ref_index;

	if (!actor)
		return;
	++object_search_marks_halo2.stamp;
	object_search_marks_halo2.active = TRUE;
	for (i = 0; i < AI_HALO2_TRACKED_PROP_LIMIT; i++)
	{
		long *tracked = &actor->tracked_prop_ref_indices[i];
		struct ai_prop_reference_halo2 *reference;

		if (*tracked == NONE)
			continue;
		reference = ai_prop_reference_halo2_get(*tracked);
		if (reference && reference->tracking_index != NONE)
		{
			long slot = reference->object_index & 0xFFFF;
			struct ai_prop_halo2 *prop = ai_prop_halo2_get(reference->prop_index);
			short priority = prop ? prop->shared_priority : _prop_halo2_no_priority;

			if (slot < AI_HALO2_OBJECT_CAPACITY)
				object_search_marks_halo2.marks[slot] = object_search_marks_halo2.stamp;
			reference->tracking_priority = priority;
			if (priority > _prop_halo2_no_priority &&
				ai_prop_types_halo2[reference->type].tracking_mode == _prop_halo2_track_by_priority &&
				count < AI_HALO2_CLUMP_PROP_LIMIT)
			{
				candidates[count].prop_ref_index = *tracked;
				candidates[count].priority = priority;
				count++;
			}
			else
				ai_props_halo2_tracking_release(actor_index, *tracked);
		}
		else
			*tracked = NONE;
	}
	/* the new candidates have no record yet */
	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (!reference)
			break;
		if (reference->state >= _prop_halo2_perceived)
		{
			long slot = reference->object_index & 0xFFFF;

			if (slot < AI_HALO2_OBJECT_CAPACITY && object_search_marks_halo2.marks[slot] != object_search_marks_halo2.stamp)
			{
				struct ai_prop_halo2 *prop = ai_prop_halo2_get(reference->prop_index);
				short priority = prop ? prop->shared_priority : _prop_halo2_no_priority;

				object_search_marks_halo2.marks[slot] = object_search_marks_halo2.stamp;
				reference->tracking_priority = priority;
				if (ai_prop_types_halo2[reference->type].tracking_mode == _prop_halo2_track_by_priority &&
					count < AI_HALO2_CLUMP_PROP_LIMIT)
				{
					candidates[count].prop_ref_index = prop_ref_index;
					candidates[count].priority = priority;
					count++;
				}
			}
		}
		prop_ref_index = reference->next_index;
	}
	object_search_marks_halo2.active = FALSE;
	if (count > AI_HALO2_TRACKED_PROP_LIMIT)
	{
		/* higher first (a stable insertion sort: see above) */
		for (i = 1; i < count; i++)
		{
			struct ai_props_halo2_tracking_candidate key = candidates[i];
			short j = i - 1;

			while (j >= 0 && candidates[j].priority < key.priority)
			{
				candidates[j + 1] = candidates[j];
				j--;
			}
			candidates[j + 1] = key;
		}
	}
	while (active_count < AI_HALO2_TRACKED_PROP_LIMIT && current < count)
	{
		long index = candidates[current].prop_ref_index;
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(index);

		if (reference->tracking_index == NONE)
		{
			reference->tracking_index = main_halo2_storage.trackings ? data_halo2_datum_new(main_halo2_storage.trackings) :
				NONE;
			if (reference->tracking_index != NONE)
			{
				struct ai_prop_tracking_halo2 *tracking = ai_props_halo2_tracking_get(reference->tracking_index);

				ai_props_halo2_observation_initialize(&tracking->observation);
				ai_props_halo2_view_initialize(&tracking->view);
				ai_halo2_statistics()->trackings_allocated++;
				/* (a swarm samples from its nearest creature: no swarms here) */
				ai_props_halo2_update_tracking(actor_index, index, &actor->head_position, FALSE);
			}
		}
		if (reference->tracking_index != NONE)
			actor->tracked_prop_ref_indices[active_count++] = index;
		current++;
	}
	for (; active_count < AI_HALO2_TRACKED_PROP_LIMIT; active_count++)
		actor->tracked_prop_ref_indices[active_count] = NONE;
	for (; current < count; current++)
	{
		long index = candidates[current].prop_ref_index;

		if (ai_prop_reference_halo2_get(index)->tracking_index != NONE)
			ai_props_halo2_forget(index, actor_index);
	}
	ai_halo2_statistics()->tracking_selections++;
}

/* K prop_update_threat_level (actor_threat_assessment.cpp @retail
0x267180): a living noticed enemy's threat, kept in its view; a recent
attacker is the worst; a perceived one by its range, facing and fire; a
remembered one by its search's progress */
short ai_props_halo2_update_threat_level(
	long prop_ref_index)
{
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_prop_view_halo2 *view = ai_props_halo2_view_from_reference(node);
	struct ai_observation_halo2 *observation;
	short result = _prop_halo2_threat_none;
	short state;

	if (!node)
		return _prop_halo2_threat_none;
	state = node->state;
	observation = ai_actors_halo2_observe(prop_ref_index);
	if (!state)
		result = _prop_halo2_threat_none;
	else if (node->type != _prop_halo2_enemy)
		result = _prop_halo2_threat_none;
	else if (!view)
		/* (K requires a noticed enemy to be tracked) */
		result = _prop_halo2_threat_none;
	else if (observation && observation->has_depleted_body)
		result = _prop_halo2_threat_dead;
	else if (view->is_recent_attacker)
		result = _prop_halo2_threat_recent_hit;
	else if (state >= _prop_halo2_perceived && state <= _prop_halo2_just_lost)
	{
		result = _prop_halo2_threat_perceived;
		if (node->visual_detection_level >= _prop_halo2_detection_faint)
		{
			if (node->distance < AI_PROPS_HALO2_POINT_BLANK_RANGE)
				result = _prop_halo2_threat_point_blank;
			else
			{
				if (node->distance < AI_PROPS_HALO2_NEARBY_THREAT_RANGE)
					result = _prop_halo2_threat_nearby;
				if (view->facing_category <= _prop_halo2_facing_toward)
				{
					result = _prop_halo2_threat_facing;
					if (observation && observation->has_fired_recently)
					{
						result = _prop_halo2_threat_off_axis_fire;
						if (view->facing_category <= _prop_halo2_facing_closely)
							result = _prop_halo2_threat_aimed_fire;
					}
				}
			}
		}
	}
	else if (state >= _prop_halo2_remembered)
	{
		/* an unchecked position can keep the higher rating for a second after the last sighting */
		if (view->is_search_complete)
			result = _prop_halo2_threat_search_complete;
		else if (view->is_last_position_checked)
			result = _prop_halo2_threat_position_checked;
		else if ((real)(ai_props_halo2_game_time() - view->last_seen_time) * ai_props_halo2_seconds_per_tick() <
			AI_PROPS_HALO2_RECENT_SIGHTING_SECONDS && view->threat_level >= _prop_halo2_threat_recently_seen)
			result = _prop_halo2_threat_recently_seen;
		else
			result = _prop_halo2_threat_remembered;
	}
	if (view)
		view->threat_level = result;
	return result;
}

/* K actor_get_target_threat_level (actor_threat_assessment.cpp @retail
0x2684f0) */
short ai_props_halo2_target_threat_level(
	struct actor_halo2 const *actor)
{
	struct ai_prop_view_halo2 *view = actor && actor->current_target_prop_ref_index != NONE ?
		ai_props_halo2_view(actor->current_target_prop_ref_index) : NULL;

	return view ? view->threat_level : _prop_halo2_threat_none;
}

#endif /* HALO_HALO2 */
