/*
AI_ACTORS_HALO2.C

Halo 2's actors each tick (ai_halo2.h): the update of every actor (K
actor_update_all), what it knows of its unit (K
actor_refresh_movement_state), what it sees (K actor_rate_visual_detection
and its sight ranges, the line of sight through the level's collision), its
target, the behavior stack's root and the behaviors it runs here (combat
with its ranged attack, the default with its rest), and the controls it
gives its unit. The encounter trace is ours.

What is ours until Kirk's pieces come (docs/halo2-engine.md "The AI"):
each actor keeps its own props (K shares them in a clump), only enemies
are tracked, the target is the nearest noticed enemy, the ranged attack
walks straight at its target until it is in range (K's firing positions,
paths and the rest of the behaviors wait), and a burst is a second of
fire with a second between (K's firing patterns wait).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/ai/actor_lifecycle.cpp (actor_update_all, actor_can_update,
actor_run_behavior_tick, actor_refresh_movement_state,
actor_apply_unit_controls), K/src/ai/actor_unit_management.cpp
(actor_take_control, actor_assign_allegiance, actor_on_ai_disabled,
actor_neutralize_unit_controls), K/src/ai/actor_threat_assessment.cpp
(actor_interpolate_sight_ranges, actor_get_directional_sight_ranges,
actor_rate_visual_detection), K/src/ai/behaviors/actor_behavior.cpp and
actor_behavior_combat.cpp (the root's children, the combat's priority and
start); each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "ai/ai_halo2.h"
#include "game/game_allegiances_halo2.h"
#include "items/projectiles_halo2.h"
#include "items/weapons_halo2.h"
#include "memory/data_halo2.h"
#include "main/main_halo2.h"
#include "objects/objects_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "units/units_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K actor_lifecycle.cpp */
	AI_ACTORS_HALO2_SIGHT_CHECKS_PER_TICK = 5,
	/* K e_behavior_priority */
	_ai_actors_halo2_priority_none = 0,
	_ai_actors_halo2_priority_low = 1,
	_ai_actors_halo2_priority_high = 3,
	/* K e_activity_mode used by combat_start */
	/* K e_perception_mode */
	_ai_actors_halo2_perception_full = 0,
	/* (ours) the burst and its pause in ticks at 30 a second, until the
	firing patterns */
	AI_ACTORS_HALO2_BURST_SECONDS_TIMES_TEN = 10,
	AI_ACTORS_HALO2_BURST_PAUSE_SECONDS_TIMES_TEN = 10,
	/* (ours) how many checks a remembered enemy is kept */
	AI_ACTORS_HALO2_REMEMBER_CHECKS = 150,
};

#define BIPED_HALO2_GROUP_TAG 0x62697064L /* 'bipd' */
/* K actor_threat_assessment.cpp */
#define AI_ACTORS_HALO2_SECONDARY_SIGHT_SCALE 0.7f
#define AI_ACTORS_HALO2_SECONDARY_ANGLE_SCALE 0.8f
#define AI_ACTORS_HALO2_PERIPHERAL_CLEAR_LIMIT 3.5f
#define AI_ACTORS_HALO2_SIGHT_UP_LIMIT 0.5235988f
#define AI_ACTORS_HALO2_QUARTER_PI 0.7853982f
#define AI_ACTORS_HALO2_CLOSE_DETECTION_SQUARED 36.0f
/* (ours) a unit's eyes without its head marker, and a range without weapon
settings */
#define AI_ACTORS_HALO2_DEFAULT_EYE_HEIGHT 0.6f
#define AI_ACTORS_HALO2_DEFAULT_FIRING_RANGE 12.0f
#define AI_ACTORS_HALO2_APPROACH_FRACTION 0.8f

/* ---------- globals */

/* port: a host path, as the render's camera file is read */
FILE *platform_host_fopen(char const *path, char const *mode);

static FILE *ai_actors_halo2_trace_file;
static unsigned long ai_actors_halo2_trace_hash;
static long ai_actors_halo2_trace_lines;

/* ---------- private code: small math */

static real ai_actors_halo2_dot(real_vector3d const *a, real_vector3d const *b)
{
	return a->i * b->i + a->j * b->j + a->k * b->k;
}

static real ai_actors_halo2_normalize(
	real_vector3d *v)
{
	real length = (real)sqrt(ai_actors_halo2_dot(v, v));

	if (length > 0.0f)
	{
		v->i /= length;
		v->j /= length;
		v->k /= length;
	}
	return length;
}

static void ai_actors_halo2_cross(real_vector3d const *a, real_vector3d const *b, real_vector3d *out)
{
	out->i = a->j * b->k - a->k * b->j;
	out->j = a->k * b->i - a->i * b->k;
	out->k = a->i * b->j - a->j * b->i;
}

static void ai_actors_halo2_vector_between(real_point3d const *from, real_point3d const *to, real_vector3d *out)
{
	out->i = to->x - from->x;
	out->j = to->y - from->y;
	out->k = to->z - from->z;
}

static unsigned int ai_actors_halo2_random(
	void)
{
	unsigned int *seeds = main_halo2_storage.random;

	if (!seeds)
		return 0;
	seeds[0] = seeds[0] * 1664525U + 1013904223U;
	return seeds[0] >> 16;
}

static struct ai_globals_halo2 *ai_actors_halo2_globals(void)
{
	return (struct ai_globals_halo2 *)main_halo2_storage.ai_globals;
}

static short ai_actors_halo2_ticks_per_second(void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time && time->ticks_per_second > 0 ? time->ticks_per_second : 30;
}

static long ai_actors_halo2_game_time(void)
{
	struct main_halo2_game_time *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

/* ---------- private code: the unit */

/* the unit's eyes: its position and its biped's standing camera height
(K uses the head marker: ours until the markers) */
static void ai_actors_halo2_unit_eye(
	long unit_index,
	real_point3d *eye)
{
	struct object_halo2 *object = object_halo2_get(unit_index);
	struct biped_definition_halo2 *biped;
	real height = AI_ACTORS_HALO2_DEFAULT_EYE_HEIGHT;

	if (!object)
		return;
	biped = tag_get(BIPED_HALO2_GROUP_TAG, object->definition_index);
	if (biped && biped->biped.standing_camera_height > 0.0f)
		height = biped->biped.standing_camera_height;
	eye->x = object->position.x + object->up.i * height;
	eye->y = object->position.y + object->up.j * height;
	eye->z = object->position.z + object->up.k * height;
}

/* the next unit after object_index in the objects' headers (NONE first),
or NONE */
static long ai_actors_halo2_next_unit(
	long object_index)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;

	if (!headers || !headers->valid)
		return NONE;
	while ((object_index = data_halo2_next_index(headers, object_index)) != NONE)
	{
		struct object_halo2_header *header = object_halo2_header_get(object_index);

		if (header && (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
			return object_index;
	}
	return NONE;
}

static boolean ai_actors_halo2_unit_alive(
	long unit_index)
{
	struct unit_halo2 *unit = unit_halo2_get(unit_index);

	return unit && unit->death_time == NONE;
}

static struct character_perception_halo2 *ai_actors_halo2_perception(
	struct actor_halo2 const *actor)
{
	return character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, perception),
		sizeof(struct character_perception_halo2), 0);
}

/* K actor_get_character_weapon_settings: the character's settings for the
unit's weapon, else its first */
static struct character_weapon_halo2 *ai_actors_halo2_weapon_settings(
	struct actor_halo2 const *actor)
{
	long weapon_index = actor->unit_index != NONE ? unit_halo2_current_weapon(actor->unit_index) : NONE;
	struct object_halo2 *weapon = weapon_index != NONE ? object_halo2_get(weapon_index) : NULL;
	struct character_weapon_halo2 *settings;
	long i;

	for (i = 0; i < 16; i++)
	{
		settings = character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, weapons),
			sizeof(struct character_weapon_halo2), i);
		if (!settings)
			break;
		if (weapon && settings->weapon_tag_index == weapon->definition_index)
			return settings;
	}
	return character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, weapons),
		sizeof(struct character_weapon_halo2), 0);
}

/* ---------- private code: props */

static long ai_actors_halo2_find_reference(
	struct actor_halo2 const *actor,
	long object_index)
{
	long prop_ref_index;

	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (!reference)
			break;
		if (reference->object_index == object_index)
			return prop_ref_index;
		prop_ref_index = reference->next_index;
	}
	return NONE;
}

/* a prop and the actor's reference to it, for an enemy's unit (K
prop_create and prop_ref_create, without the clump) */
static long ai_actors_halo2_create_reference(
	long actor_index,
	long object_index,
	short team)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	long prop_index = data_halo2_datum_new(main_halo2_storage.props);
	struct ai_prop_halo2 *prop = ai_prop_halo2_get(prop_index);
	long prop_ref_index;
	struct ai_prop_reference_halo2 *reference;
	struct unit_halo2 *unit = unit_halo2_get(object_index);

	if (!prop)
		return NONE;
	prop_ref_index = data_halo2_datum_new(main_halo2_storage.prop_refs);
	reference = ai_prop_reference_halo2_get(prop_ref_index);
	if (!reference)
	{
		data_halo2_datum_delete(main_halo2_storage.props, prop_index);
		return NONE;
	}
	prop->type = _prop_halo2_enemy;
	prop->object_index = object_index;
	prop->next_index = NONE;
	prop->first_ref_index = prop_ref_index;
	prop->actor_index = unit ? unit->actor_index : NONE;
	prop->team = team;
	prop->is_hostile = TRUE;
	prop->is_player_controlled = unit && unit->controlling_player != NONE;
	reference->actor_index = actor_index;
	reference->prop_index = prop_index;
	reference->notice_progress = 0.0f;
	reference->tracking_index = NONE;
	reference->type = _prop_halo2_enemy;
	reference->object_index = object_index;
	reference->state = _prop_halo2_unnoticed;
	reference->next_for_prop = NONE;
	reference->previous_for_prop = NONE;
	reference->previous_index = NONE;
	reference->next_index = actor->first_prop_ref_index;
	if (actor->first_prop_ref_index != NONE)
	{
		struct ai_prop_reference_halo2 *first = ai_prop_reference_halo2_get(actor->first_prop_ref_index);

		if (first)
			first->previous_index = prop_ref_index;
	}
	actor->first_prop_ref_index = prop_ref_index;
	return prop_ref_index;
}

/* K actor_interpolate_sight_ranges (@retail 0x263d70) */
static void ai_actors_halo2_interpolate_sight_ranges(
	struct character_perception_halo2 const *settings,
	real angle,
	real forward_range,
	real scale,
	real *secondary,
	real *primary)
{
	real primary_range = 0.0f, secondary_range = 0.0f;

	if (angle <= settings->maximum_angle)
	{
		real near_range = forward_range * scale;
		real far_range = settings->peripheral_range * scale;
		real near_secondary = near_range * AI_ACTORS_HALO2_SECONDARY_SIGHT_SCALE;
		real far_secondary = far_range * AI_ACTORS_HALO2_SECONDARY_SIGHT_SCALE;

		if (far_secondary > AI_ACTORS_HALO2_PERIPHERAL_CLEAR_LIMIT)
			far_secondary = AI_ACTORS_HALO2_PERIPHERAL_CLEAR_LIMIT;
		if (angle > settings->far_angle)
		{
			primary_range = far_range;
			secondary_range = far_secondary;
		}
		else
		{
			real near_angle = settings->near_angle;
			real secondary_angle = near_angle * AI_ACTORS_HALO2_SECONDARY_ANGLE_SCALE;
			real span;

			if (angle < near_angle)
				primary_range = near_range;
			else if ((span = settings->far_angle - near_angle) <= 0.0f)
				primary_range = far_range;
			else
			{
				real fraction = (angle - near_angle) / span;

				primary_range = (1.0f - fraction) * near_range + fraction * far_range;
			}
			if (angle < secondary_angle)
				secondary_range = near_secondary;
			else if ((span = settings->far_angle - secondary_angle) <= 0.0f)
				secondary_range = far_secondary;
			else
			{
				real fraction = (angle - secondary_angle) / span;

				secondary_range = (1.0f - fraction) * near_secondary + fraction * far_secondary;
			}
		}
	}
	*primary = primary_range;
	*secondary = secondary_range;
}

/* K actor_rate_visual_detection (@retail 0x263810), with full perception
and the target standing: 0 unseen, 1 faint, 2 clear, 3 clear and close.
(K's posture scale and a seated player's view come with the units' postures
and the vehicles) */
static short ai_actors_halo2_rate_visual_detection(
	struct actor_halo2 const *actor,
	real_point3d const *origin,
	real_point3d const *point)
{
	struct character_perception_halo2 *settings = ai_actors_halo2_perception(actor);
	real_vector3d delta, components;
	real distance_squared, range, vertical, secondary, primary;

	if (!settings)
		return _prop_halo2_detection_none;
	range = settings->forward_range;
	ai_actors_halo2_vector_between(origin, point, &delta);
	distance_squared = ai_actors_halo2_dot(&delta, &delta);
	if (range * range <= distance_squared)
		return _prop_halo2_detection_none;
	/* K actor_get_directional_sight_ranges (@retail 0x263740) */
	components.i = ai_actors_halo2_dot(&actor->look_direction, &delta);
	components.j = ai_actors_halo2_dot(&actor->look_left, &delta);
	components.k = ai_actors_halo2_dot(&actor->look_upward, &delta);
	vertical = (real)atan2(components.k, sqrt(components.i * components.i + components.j * components.j));
	if (vertical > AI_ACTORS_HALO2_SIGHT_UP_LIMIT || vertical < -AI_ACTORS_HALO2_QUARTER_PI)
		return _prop_halo2_detection_none;
	ai_actors_halo2_interpolate_sight_ranges(settings, (real)fabs(atan2(components.j, components.i)), range, 1.0f,
		&secondary, &primary);
	if (secondary * secondary > distance_squared)
		return distance_squared < AI_ACTORS_HALO2_CLOSE_DETECTION_SQUARED ? _prop_halo2_detection_high :
			_prop_halo2_detection_clear;
	if (primary * primary > distance_squared)
		return _prop_halo2_detection_faint;
	return _prop_halo2_detection_none;
}

/* the line of sight through the level's collision (K's sight checks also
test objects: the trace has none yet) */
static boolean ai_actors_halo2_line_of_sight(
	real_point3d const *from,
	real_point3d const *to,
	long ignore_object_index)
{
	struct collision_halo2_result result;
	real_vector3d vector;
	struct ai_halo2_statistics *counts = ai_halo2_statistics();

	ai_actors_halo2_vector_between(from, to, &vector);
	counts->sight_traces++;
	memset(&result, 0, sizeof(result));
	return !collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK, from, &vector,
		ignore_object_index, &result);
}

/* what the actor sees this check: each living unit of a hostile team in
its range rated and traced, its reference's notice advanced (K
actor_refresh_sight_and_memory, ours without the clump) */
static void ai_actors_halo2_refresh_sight(
	long actor_index,
	long check_interval_ticks)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct character_perception_halo2 *settings = ai_actors_halo2_perception(actor);
	struct ai_halo2_statistics *counts = ai_halo2_statistics();
	struct squad_halo2 *squad = actor->squad_index != NONE ? squad_halo2_get(actor->squad_index) : NULL;
	short ticks_per_second = ai_actors_halo2_ticks_per_second();
	long prop_ref_index;
	long object_index;
	boolean blind = actor->blind_flag || (squad && (squad->flags & 1));

	counts->sight_checks++;
	/* every reference starts unseen this check */
	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (!reference)
			break;
		reference->visual_detection_level = _prop_halo2_detection_none;
		prop_ref_index = reference->next_index;
	}
	for (object_index = NONE; (object_index = ai_actors_halo2_next_unit(object_index)) != NONE;)
	{
		struct unit_halo2 *unit = unit_halo2_get(object_index);
		real_point3d eye;
		short detection;

		if (!unit || object_index == actor->unit_index || !ai_actors_halo2_unit_alive(object_index))
			continue;
		if (!game_allegiances_halo2_team_hostile(actor->team, unit->team))
			continue;
		if (!settings || blind)
			continue;
		ai_actors_halo2_unit_eye(object_index, &eye);
		detection = ai_actors_halo2_rate_visual_detection(actor, &actor->head_position, &eye);
		if (detection != _prop_halo2_detection_none &&
			!ai_actors_halo2_line_of_sight(&actor->head_position, &eye, actor->unit_index))
			detection = _prop_halo2_detection_none;
		prop_ref_index = ai_actors_halo2_find_reference(actor, object_index);
		if (detection == _prop_halo2_detection_none)
			continue;
		if (prop_ref_index == NONE)
			prop_ref_index = ai_actors_halo2_create_reference(actor_index, object_index, unit->team);
		if (prop_ref_index != NONE)
		{
			struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
			real duration = settings->notice_durations[detection - 1];
			real_vector3d delta;

			reference->visual_detection_level = (signed char)detection;
			reference->detection_level = (signed char)detection;
			ai_actors_halo2_vector_between(&actor->head_position, &eye, &delta);
			reference->distance = (real)sqrt(ai_actors_halo2_dot(&delta, &delta));
			if (duration <= 0.0f)
				reference->notice_progress = 1.0f;
			else
				reference->notice_progress += (real)check_interval_ticks / (duration * ticks_per_second);
			if (reference->notice_progress >= 1.0f)
			{
				reference->notice_progress = 1.0f;
				if (reference->state != _prop_halo2_perceived)
				{
					if (reference->state == _prop_halo2_unnoticed)
						counts->notices++;
					reference->state = _prop_halo2_perceived;
				}
				reference->event_remaining_ticks = 0;
			}
		}
	}
	/* what it no longer sees it loses, then remembers for a while */
	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (!reference)
			break;
		if (reference->visual_detection_level == _prop_halo2_detection_none)
		{
			if (reference->state == _prop_halo2_perceived)
				reference->state = _prop_halo2_just_lost;
			else if (reference->state == _prop_halo2_just_lost)
				reference->state = _prop_halo2_remembered;
			else if (reference->state == _prop_halo2_remembered &&
				++reference->event_remaining_ticks > AI_ACTORS_HALO2_REMEMBER_CHECKS)
				reference->state = _prop_halo2_unnoticed;
			if (reference->state == _prop_halo2_unnoticed && reference->notice_progress > 0.0f)
				reference->notice_progress = 0.0f;
		}
		prop_ref_index = reference->next_index;
	}
}

/* the target: the nearest noticed living enemy (K
actor_assess_combat_situation scores them; ours takes the nearest) */
static void ai_actors_halo2_choose_target(
	struct actor_halo2 *actor)
{
	long prop_ref_index, best = NONE;
	real best_distance = 0.0f;
	short hostile = 0, detected = 0;

	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (!reference)
			break;
		if (reference->type == _prop_halo2_enemy && reference->state != _prop_halo2_unnoticed &&
			ai_actors_halo2_unit_alive(reference->object_index))
		{
			hostile++;
			if (reference->state == _prop_halo2_perceived)
				detected++;
			if (best == NONE || reference->distance < best_distance)
			{
				best = prop_ref_index;
				best_distance = reference->distance;
			}
		}
		prop_ref_index = reference->next_index;
	}
	actor->hostile_prop_count = (signed char)hostile;
	actor->detected_hostile_count = (signed char)detected;
	actor->current_target_prop_ref_index = best;
	actor->threat_level = best != NONE ? 1 : 0;
	if (best != NONE && actor->alert_state < _actor_halo2_alert_combat)
	{
		actor->alert_state = _actor_halo2_alert_combat;
		actor->has_reached_combat_alertness = TRUE;
	}
}

/* ---------- private code: behaviors */

/* K combat priority (actor_behavior_combat.cpp): high with an enemy for a
target */
static short ai_actors_halo2_combat_priority(
	struct actor_halo2 const *actor)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);

	return reference && reference->type == _prop_halo2_enemy ? _ai_actors_halo2_priority_high :
		_ai_actors_halo2_priority_none;
}

/* K actor_behavior_start_at_level: the behavior at the level, the deeper
levels emptied */
static void ai_actors_halo2_start_behavior(
	struct actor_halo2 *actor,
	short level,
	short type)
{
	long now = ai_actors_halo2_game_time();
	short i;

	for (i = level; i < AI_HALO2_SLOT_STACK_DEPTH; i++)
	{
		actor->slots[i].type = NONE;
		actor->slots[i].time = NONE;
		actor->slots[i].state = _slot_halo2_stopped;
		memset(actor->slots[i].local_variables, 0, sizeof(actor->slots[i].local_variables));
	}
	actor->slots[level].type = type;
	actor->slots[level].state = _slot_halo2_running;
	actor->slots[level].child_index = NONE;
	actor->slots[level].time = now;
	actor->deepest_slot_index = level;
	ai_halo2_statistics()->behavior_changes++;
}

/* K combat_start: alert, the firing delay begun from the weapon's
settings */
static void ai_actors_halo2_combat_start(
	struct actor_halo2 *actor)
{
	struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);
	real lower = 0.5f, upper = 1.0f, seconds;

	actor->activity_mode = _actor_halo2_activity_alert;
	if (weapon)
	{
		lower = weapon->initial_fire_delay_lower;
		upper = weapon->initial_fire_delay_upper;
	}
	seconds = lower + (upper - lower) * (real)ai_actors_halo2_random() / 65536.0f;
	actor->firing_state = _actor_halo2_firing_initial_delay;
	actor->firing_delay_ticks = (short)(seconds * ai_actors_halo2_ticks_per_second());
	actor->firing_state_ticks = 0;
}

/* K behavior_run_decision_step at the root (actor_behavior_choose_prioritized):
combat over the default */
static void ai_actors_halo2_decide(
	struct actor_halo2 *actor)
{
	short wanted = ai_actors_halo2_combat_priority(actor) > _ai_actors_halo2_priority_none ?
		_behavior_halo2_combat : _behavior_halo2_default;

	ai_halo2_statistics()->decisions++;
	if (actor->slots[0].type != _behavior_halo2_top)
		ai_actors_halo2_start_behavior(actor, 0, _behavior_halo2_top);
	if (actor->slots[1].type != wanted)
	{
		ai_actors_halo2_start_behavior(actor, 1, wanted);
		actor->slots[0].child_index = wanted;
		if (wanted == _behavior_halo2_combat)
		{
			ai_actors_halo2_combat_start(actor);
			ai_actors_halo2_start_behavior(actor, 2, _behavior_halo2_ranged_attack);
		}
		else
			ai_actors_halo2_start_behavior(actor, 2, _behavior_halo2_at_rest);
		actor->slots[1].child_index = actor->slots[2].type;
	}
}

/* the unit's forward and left, flat */
static void ai_actors_halo2_unit_axes(
	struct actor_halo2 const *actor,
	real_vector3d *forward,
	real_vector3d *left)
{
	real_vector3d up = { 0.0f, 0.0f, 1.0f };

	*forward = actor->forward;
	forward->k = 0.0f;
	if (ai_actors_halo2_normalize(forward) <= 0.0f)
	{
		forward->i = 1.0f;
		forward->j = 0.0f;
	}
	ai_actors_halo2_cross(&up, forward, left);
}

/* the ranged attack (K actor_behavior_ranged_attack and the firing
update): face and aim at the target's eyes, walk in while out of range,
fire bursts while it is seen */
static void ai_actors_halo2_ranged_attack(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);
	struct ai_halo2_statistics *counts = ai_halo2_statistics();
	short ticks_per_second = ai_actors_halo2_ticks_per_second();
	real_point3d eye;
	real_vector3d direction, flat, forward, left;
	real distance, range;

	if (!reference)
		return;
	ai_actors_halo2_unit_eye(reference->object_index, &eye);
	ai_actors_halo2_vector_between(&actor->head_position, &eye, &direction);
	distance = ai_actors_halo2_normalize(&direction);
	flat = direction;
	flat.k = 0.0f;
	if (ai_actors_halo2_normalize(&flat) <= 0.0f)
		flat = actor->forward;
	actor->target_type = _actor_halo2_target_prop;
	actor->target_prop_ref_index = actor->current_target_prop_ref_index;
	actor->target_ticks++;
	actor->output_facing = flat;
	actor->output_aiming = direction;
	actor->output_looking = direction;
	actor->output_point = eye;
	actor->aim_point = eye;
	actor->aiming_direction = direction;
	actor->looking_direction = direction;
	actor->output_aiming_mode = 1;
	/* walk in while out of range */
	range = weapon && weapon->maximum_firing_range > 0.0f ? weapon->maximum_firing_range :
		AI_ACTORS_HALO2_DEFAULT_FIRING_RANGE;
	actor->moving_flag = FALSE;
	if (distance > range * AI_ACTORS_HALO2_APPROACH_FRACTION)
	{
		ai_actors_halo2_unit_axes(actor, &forward, &left);
		actor->movement.i = ai_actors_halo2_dot(&flat, &forward);
		actor->movement.j = ai_actors_halo2_dot(&flat, &left);
		actor->movement.k = 0.0f;
		actor->moving_flag = TRUE;
	}
	/* fire while it is seen and in range */
	if (actor->firing_delay_ticks > 0)
		actor->firing_delay_ticks--;
	switch (actor->firing_state)
	{
	case _actor_halo2_firing_initial_delay:
	case _actor_halo2_firing_burst_delay:
		if (actor->firing_delay_ticks <= 0 && reference->state == _prop_halo2_perceived && distance <= range)
		{
			actor->firing_state = _actor_halo2_firing_burst;
			actor->firing_state_ticks = (short)(AI_ACTORS_HALO2_BURST_SECONDS_TIMES_TEN * ticks_per_second / 10);
			actor->burst_start_time = ai_actors_halo2_game_time();
			actor->burst_distance = distance;
		}
		break;
	case _actor_halo2_firing_burst:
		if (--actor->firing_state_ticks <= 0 || reference->state != _prop_halo2_perceived)
		{
			actor->firing_state = _actor_halo2_firing_burst_delay;
			actor->firing_delay_ticks = (short)(AI_ACTORS_HALO2_BURST_PAUSE_SECONDS_TIMES_TEN * ticks_per_second / 10);
		}
		else
		{
			actor->wants_to_fire = TRUE;
			actor->primary_weapon_trigger = 1.0f;
			actor->unit_action_requests |= 1UL << _unit_halo2_input_primary_trigger_bit;
			counts->shots_requested++;
		}
		break;
	default:
		actor->firing_state = _actor_halo2_firing_burst_delay;
		break;
	}
	(void)actor_index;
}

/* at rest (the default's child): facing where it faces, nothing held */
static void ai_actors_halo2_at_rest(
	struct actor_halo2 *actor)
{
	actor->target_type = _actor_halo2_target_none;
	actor->target_prop_ref_index = NONE;
	actor->output_facing = actor->reference_facing;
	actor->output_aiming = actor->reference_facing;
	actor->output_looking = actor->reference_facing;
	actor->output_aiming_mode = 0;
	actor->moving_flag = FALSE;
	actor->firing_state = _actor_halo2_firing_initial_delay;
}

/* K actor_apply_unit_controls (actor_lifecycle.cpp @retail 0x1e4390): the
actor's controls, unless a player controls the unit */
static void ai_actors_halo2_apply_unit_controls(
	struct actor_halo2 *actor)
{
	struct unit_halo2 *unit = unit_halo2_get(actor->unit_index);
	struct unit_halo2_control_input state;

	if (!unit || unit->controlling_player != NONE)
		return;
	unit_halo2_control_state_set_defaults(&state);
	state.stance_name = actor->animation_mode;
	state.buttons = actor->unit_action_requests;
	state.throttle = actor->movement;
	memcpy(&state.main_fire_pull, &actor->primary_weapon_trigger, sizeof(state.main_fire_pull));
	memcpy(&state.offhand_fire_pull, &actor->offhand_weapon_trigger, sizeof(state.offhand_fire_pull));
	state.aiming_mode = actor->output_aiming_mode;
	state.desired_heading = actor->output_facing;
	state.target_direction = actor->output_aiming;
	state.head_direction = actor->output_looking;
	state.eye_target_point = actor->output_point;
	if (actor->needs_reactivation)
	{
		unit_halo2_set_active(actor->unit_index, TRUE);
		actor->needs_reactivation = FALSE;
	}
	unit_halo2_apply_control_state(actor->unit_index, &state);
}

/* K actor_run_behavior_tick (actor_lifecycle.cpp @retail 0x1e34e0), the
parts that exist: sight on its check, the target, the per-tick clear, the
decision, the behavior and the controls */
static void ai_actors_halo2_run_behavior_tick(
	long actor_index,
	long check_interval_ticks)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);

	if (!actor || !actor->can_update || actor->is_swarm || actor->unit_index == NONE)
		return;
	if (actor->can_run_sight_check)
		ai_actors_halo2_refresh_sight(actor_index, check_interval_ticks);
	ai_actors_halo2_choose_target(actor);
	/* K clears from the aiming mode to the goal each tick */
	memset(&actor->aiming_mode, 0, offsetof(struct actor_halo2, goal_type) - offsetof(struct actor_halo2, aiming_mode));
	actor->requested_animation_mode = (unsigned long)NONE;
	actor->axis_override = NONE;
	/* K actor_reset_unit_controls */
	actor->unit_action_requests = 0;
	actor->movement.i = actor->movement.j = actor->movement.k = 0.0f;
	actor->primary_weapon_trigger = 0.0f;
	actor->offhand_weapon_trigger = 0.0f;
	actor->output_aiming_mode = 0;
	actor->animation_mode = NONE;
	ai_actors_halo2_decide(actor);
	switch (actor->slots[2].type)
	{
	case _behavior_halo2_ranged_attack:
		ai_actors_halo2_ranged_attack(actor_index, actor);
		break;
	default:
		ai_actors_halo2_at_rest(actor);
		break;
	}
	ai_actors_halo2_apply_unit_controls(actor);
}

/* ---------- public code */

/* K actor_take_control (actor_unit_management.cpp @retail 0x1e0d50) */
void ai_actors_halo2_take_control(
	long actor_index,
	long unit_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct unit_halo2 *unit = unit_halo2_get(unit_index);
	struct ai_globals_halo2 *globals = ai_actors_halo2_globals();

	if (!actor || !unit || unit->actor_index == actor_index)
		return;
	if (unit->actor_index != NONE)
		actor_halo2_release(unit->actor_index);
	actor->unit_index = unit_index;
	unit->actor_index = actor_index;
	unit_halo2_set_active(unit_index, TRUE);
	/* (ours) awake at once: the squads' activation comes with the orders */
	if (!actor->is_awake)
	{
		actor->is_awake = TRUE;
		if (globals)
			globals->awake_actor_count++;
	}
}

/* K actor_assign_allegiance (@retail 0x1e1150) */
void ai_actors_halo2_assign_allegiance(
	long actor_index,
	short team)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct unit_halo2 *unit;

	if (!actor)
		return;
	actor->team = team;
	unit = actor->unit_index != NONE ? unit_halo2_get(actor->unit_index) : NULL;
	if (unit)
		unit->team = team;
}

/* K actor_refresh_movement_state (actor_lifecycle.cpp @retail 0x1e3b60), the
parts that exist: the unit's position, eyes, location, velocity and facing,
its vitality, and its eyes' axes. (Vehicles and their seats, swarms, flight
and being under water come with them) */
void ai_actors_halo2_refresh_movement_state(
	long actor_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct unit_halo2 *unit;
	struct object_halo2 *object;
	real_vector3d up = { 0.0f, 0.0f, 1.0f };

	if (!actor || actor->is_swarm)
		return;
	unit = unit_halo2_get(actor->unit_index);
	if (!unit)
		return;
	object = &unit->object;
	actor->position = object->position;
	ai_actors_halo2_unit_eye(actor->unit_index, &actor->head_position);
	actor->object_forward = object->forward;
	actor->object_location.leaf_index = object->leaf_index;
	actor->object_location.cluster_index = object->cluster_index;
	actor->object_location.bsp_index = object->location_bsp_index;
	actor->velocity = object->linear_velocity;
	actor->vehicle_index = NONE;
	actor->weapon_holder_index = NONE;
	actor->is_driver = actor->is_passenger = actor->is_gunner = FALSE;
	actor->forward = object->forward;
	actor->aim_direction = unit->aim_direction;
	actor->look_direction = unit->look_direction;
	if (ai_actors_halo2_normalize(&actor->look_direction) <= 0.0f)
		actor->look_direction = object->forward;
	ai_actors_halo2_cross(&up, &actor->look_direction, &actor->look_left);
	if (ai_actors_halo2_normalize(&actor->look_left) <= 0.0f)
	{
		actor->look_left.i = 0.0f;
		actor->look_left.j = 1.0f;
		actor->look_left.k = 0.0f;
	}
	ai_actors_halo2_cross(&actor->look_direction, &actor->look_left, &actor->look_upward);
	actor->body_vitality = object->body_vitality;
	actor->shield_vitality = object->shield_vitality;
	if (actor->reference_facing.i == 1.0f && actor->reference_facing.j == 0.0f && actor->creation_time ==
		ai_actors_halo2_game_time())
		actor->reference_facing = object->forward;
}

/* K actor_update_all (actor_lifecycle.cpp @retail 0x1e2f50), the parts that
exist: five sight checks a tick from where the last left off, the deleted
released, the rest sampled, then every active actor's behavior */
void ai_actors_halo2_update_all(
	void)
{
	struct ai_globals_halo2 *globals = ai_actors_halo2_globals();
	struct data_halo2_array *actors = main_halo2_storage.actors;
	long index, last_index = 0, remaining = AI_ACTORS_HALO2_SIGHT_CHECKS_PER_TICK, awake = 0, interval;

	if (!globals || !globals->active || !actors || !actors->valid)
		return;
	globals->path_wait_threshold = globals->longest_path_wait;
	globals->searched_firing_positions = FALSE;
	globals->unused_update_flag = FALSE;
	globals->path_update_used = FALSE;
	globals->tracking_update_used = FALSE;
	globals->longest_path_wait = 0;
	globals->tracking_wait_threshold = globals->longest_tracking_wait;
	globals->longest_tracking_wait = 0;
	for (index = 0; index < actors->high_water_index; index++)
	{
		struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);

		if (actor && actor->is_awake)
		{
			actor->can_run_sight_check = FALSE;
			awake++;
		}
	}
	for (index = 0; index < actors->high_water_index && remaining > 0; index++)
	{
		struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);

		if (!actor || !actor->is_awake)
			continue;
		if ((short)index > globals->sight_check_cursor)
		{
			actor->can_run_sight_check = TRUE;
			remaining--;
		}
		last_index = index;
	}
	if (remaining > 0)
	{
		for (index = 0; index < actors->high_water_index && remaining > 0; index++)
		{
			struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);

			if (!actor || !actor->is_awake)
				continue;
			if ((short)index > globals->sight_check_cursor)
				break;
			last_index = index;
			actor->can_run_sight_check = TRUE;
			remaining--;
		}
		if (remaining > 0)
			last_index = NONE;
	}
	globals->sight_check_cursor = (short)last_index;
	/* how many ticks apart an actor's checks are (ours: the notice's clock) */
	interval = awake > 0 ? (awake + AI_ACTORS_HALO2_SIGHT_CHECKS_PER_TICK - 1) / AI_ACTORS_HALO2_SIGHT_CHECKS_PER_TICK : 1;
	for (index = 0; index < actors->high_water_index; index++)
	{
		struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);
		long actor_index;

		if (!actor || !actor->is_awake)
			continue;
		actor_index = data_halo2_index_to_datum_index(actors, index);
		/* (ours) a unit gone or dead takes its actor with it (K's unit death
		and deletion callbacks) */
		if (actor->pending_deletion || actor->unit_index == NONE || !ai_actors_halo2_unit_alive(actor->unit_index))
		{
			if (actor->is_awake && globals->awake_actor_count > 0)
				globals->awake_actor_count--;
			actor->is_awake = FALSE;
			actor_halo2_release(actor_index);
			continue;
		}
		actor->can_update = TRUE;
		if (actor->activity_mode > _actor_halo2_activity_inactive)
			ai_actors_halo2_refresh_movement_state(actor_index);
	}
	for (index = 0; index < actors->high_water_index; index++)
	{
		struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);

		if (actor && actor->is_awake && actor->activity_mode > _actor_halo2_activity_inactive)
			ai_actors_halo2_run_behavior_tick(data_halo2_index_to_datum_index(actors, index), interval);
	}
}

/* K actor_on_ai_disabled (@retail 0x1e3240) with K
actor_neutralize_unit_controls (@retail 0x1e31b0): still controls, and a
reactivation asked for */
void ai_actors_halo2_on_ai_disabled(
	void)
{
	struct data_halo2_array *actors = main_halo2_storage.actors;
	long index;

	if (!actors || !actors->valid)
		return;
	for (index = 0; index < actors->high_water_index; index++)
	{
		struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);
		struct unit_halo2 *unit;
		struct unit_halo2_control_input state;

		if (!actor || !actor->is_awake)
			continue;
		unit = unit_halo2_get(actor->unit_index);
		if (unit)
		{
			unit_halo2_control_state_set_defaults(&state);
			state.desired_heading = unit->object.forward;
			state.target_direction = unit->aim_direction;
			state.head_direction = unit->look_direction;
			unit_halo2_apply_control_state(actor->unit_index, &state);
			unit_halo2_set_active(actor->unit_index, FALSE);
		}
		actor->needs_reactivation = 1;
	}
}

/* ---------- public code: the encounter trace (ours) */

static void ai_actors_halo2_trace_hash_text(
	char const *text)
{
	for (; *text; text++)
	{
		ai_actors_halo2_trace_hash ^= (unsigned char)*text;
		ai_actors_halo2_trace_hash *= 16777619UL;
		ai_actors_halo2_trace_hash &= 0xFFFFFFFFUL;
	}
}

boolean ai_actors_halo2_trace_open(
	char const *path)
{
	ai_actors_halo2_trace_close();
	ai_actors_halo2_trace_hash = 2166136261UL;
	ai_actors_halo2_trace_lines = 0;
	if (path && *path)
		ai_actors_halo2_trace_file = platform_host_fopen(path, "w");
	return ai_actors_halo2_trace_file != NULL;
}

/* a line per awake actor: the tick, the actor, its squad and team, its
behaviors, its target's object and state, its alertness, firing state and
place */
static void ai_actors_halo2_trace_line(
	char const *line)
{
	ai_actors_halo2_trace_hash_text(line);
	ai_actors_halo2_trace_lines++;
	if (ai_actors_halo2_trace_file)
		fputs(line, ai_actors_halo2_trace_file);
}

void ai_actors_halo2_trace_tick(
	long game_time)
{
	struct data_halo2_array *actors = main_halo2_storage.actors;
	struct data_halo2_array *headers;
	long index, awake = 0;

	if (!actors || !actors->valid)
		return;
	for (index = 0; index < actors->high_water_index; index++)
	{
		struct actor_halo2 *actor = data_halo2_datum_get_absolute(actors, index);
		struct ai_prop_reference_halo2 *reference;
		struct unit_halo2 *unit;
		long weapon_index;
		short loaded, unloaded;
		char line[288];

		if (!actor || !actor->is_awake)
			continue;
		reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
		unit = actor->unit_index != NONE ? unit_halo2_get(actor->unit_index) : NULL;
		weapon_index = unit ? unit_halo2_current_weapon(actor->unit_index) : NONE;
		loaded = unloaded = -1;
		if (weapon_index != NONE)
			weapon_halo2_rounds(weapon_index, 0, &loaded, &unloaded);
		snprintf(line, sizeof(line), "%ld actor %ld squad %ld team %d behavior %d/%d/%d target %ld %d alert %d fire %d "
			"at %.3f %.3f %.3f weapon %ld rounds %d %d vitality %.3f %.3f\n", game_time, index,
			actor->squad_index == NONE ? -1L : (actor->squad_index & 0xFFFF), actor->team, actor->slots[0].type,
			actor->slots[1].type, actor->slots[2].type, reference ? (reference->object_index & 0xFFFF) : -1L,
			reference ? reference->state : -1, actor->alert_state, actor->firing_state, actor->position.x,
			actor->position.y, actor->position.z, weapon_index == NONE ? -1L : (weapon_index & 0xFFFF), loaded, unloaded,
			unit ? unit->object.body_vitality : 0.0f, unit ? unit->object.shield_vitality : 0.0f);
		ai_actors_halo2_trace_line(line);
		awake++;
	}
	if (!awake)
		return;
	/* the projectiles in flight, and the totals (K projectile objects) */
	headers = objects_halo2_globals.headers;
	for (index = headers && headers->valid ? data_halo2_next_index(headers, NONE) : NONE; index != NONE;
		index = data_halo2_next_index(headers, index))
	{
		struct object_halo2_header *header = object_halo2_header_get(index);
		struct object_halo2 *object;
		char line[192];

		if (!header || header->type != _object_halo2_projectile || !(object = object_halo2_get(index)))
			continue;
		snprintf(line, sizeof(line), "%ld projectile %ld at %.3f %.3f %.3f velocity %.3f %.3f %.3f\n", game_time,
			index & 0xFFFF, object->position.x, object->position.y, object->position.z, object->linear_velocity.i,
			object->linear_velocity.j, object->linear_velocity.k);
		ai_actors_halo2_trace_line(line);
	}
	{
		long shots, waiting, object_hits, level_hits;
		char line[128];

		projectiles_halo2_statistics(&shots, &waiting);
		projectiles_halo2_hit_counts(&object_hits, &level_hits);
		snprintf(line, sizeof(line), "%ld projectiles shots %ld hits %ld %ld\n", game_time, shots, object_hits, level_hits);
		ai_actors_halo2_trace_line(line);
	}
}

void ai_actors_halo2_trace_close(
	void)
{
	if (ai_actors_halo2_trace_file)
	{
		fprintf(ai_actors_halo2_trace_file, "end %ld lines hash %08lx\n", ai_actors_halo2_trace_lines,
			ai_actors_halo2_trace_hash);
		fclose(ai_actors_halo2_trace_file);
		ai_actors_halo2_trace_file = NULL;
	}
}

unsigned long ai_actors_halo2_trace_digest(
	long *lines)
{
	if (lines)
		*lines = ai_actors_halo2_trace_lines;
	return ai_actors_halo2_trace_hash;
}

#endif
