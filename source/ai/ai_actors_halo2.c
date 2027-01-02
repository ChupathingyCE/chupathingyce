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
are tracked, the target is the nearest noticed enemy, and a burst is a
second of fire with a second between (K's firing update and patterns
wait). The aim and gaze are K's (ai_looking_halo2.c), as are the firing
positions and the walk to them (ai_firing_positions_halo2.c,
ai_movement_halo2.c, ai_path_halo2.c).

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
#include "objects/object_markers_halo2.h"
#include "sound/sound_halo2.h"
#include "../../port/common/halo2/definitions/string_ids_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "units/units_halo2.h"
#include "game/players_halo2.h"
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
	_ai_actors_halo2_priority_minimum = 1, /* K k_actor_priority_minimum */
	_ai_actors_halo2_priority_high = 3,
	/* K e_activity_mode used by combat_start */
	/* K e_perception_mode, and K's _perception_full visibility */
	_ai_actors_halo2_perception_full = 0,
	/* (ours) the burst and its pause in ticks at 30 a second, until the
	firing patterns */
	AI_ACTORS_HALO2_BURST_SECONDS_TIMES_TEN = 10,
	AI_ACTORS_HALO2_BURST_PAUSE_SECONDS_TIMES_TEN = 10,
	/* K e_actor_aim_mode (actor_behavior.h), K e_actor_direction_type
	(actor_datum.h), K e_detection_level (props.h) */
	_ai_actors_halo2_aim_requested = 2,
	_ai_actors_halo2_aim_while_moving = 3,
	_ai_actors_halo2_aim_to_fire = 4,
	_ai_actors_halo2_direction_target = 2,
	_ai_actors_halo2_detection_faint = 1,
	_ai_actors_halo2_detection_clear = 2,
	/* K g_actor_behavior_result_continue and _none (slot_handler.h): a
	child's evaluate keeps it, ends it, or names the next type */
	_ai_actors_halo2_result_continue = -2,
	_ai_actors_halo2_result_none = NONE,
	/* K actor_behavior_hold_position.h */
	_ai_actors_halo2_hold_default_mode = 3,
	_ai_actors_halo2_hold_alert_flags = 2,
	/* K actor_behavior_choice.cpp: the state mask's seat bits, and K
	k_target_search_states (actor_behavior.h): alert states 2 to 9 on foot
	or driving */
	AI_ACTORS_HALO2_STATE_ON_FOOT_SHIFT = 10,
	AI_ACTORS_HALO2_STATE_DRIVER_SHIFT = 11,
	AI_ACTORS_HALO2_STATE_PASSENGER_SHIFT = 12,
	AI_ACTORS_HALO2_TARGET_SEARCH_STATES = 0xFFC,
	/* track target's index in K g_actor_behavior_target_search_child_table */
	AI_ACTORS_HALO2_SEARCH_CHILD_TRACK_TARGET = 2,
	/* K actor_behavior_track_target.cpp, path.h, character_tag_accessors.h, actor_datum.h */
	AI_ACTORS_HALO2_TRACKING_VEHICLE_EXCLUSION_LIMIT = 3,
	AI_ACTORS_HALO2_LAST_PATH_EXCLUSION_MASK = 32,
	AI_ACTORS_HALO2_TRACKING_CROUCH_FLAG = 1,
	AI_ACTORS_HALO2_TRACKING_HALF_THROTTLE_FLAG = 2,
	AI_ACTORS_HALO2_ALERT_FAST_NOTICE = 3,
	/* K _style_block_index_tracking and _cover (character_tag_accessors.cpp) */
	AI_ACTORS_HALO2_STYLE_BLOCK_INDEX_TRACKING = 3,
	AI_ACTORS_HALO2_STYLE_BLOCK_INDEX_COVER = 2,
	/* K k_cover_pressure_timer (actor_datum.h); the masks of K
	k_cover_pressure_states (alert 5 to 9 on foot), k_any_alert_on_foot_mask,
	k_alert_states_2_to_9 (the cover group, any seat) and
	k_cover_on_foot_or_driver_mask (taking cover) */
	AI_ACTORS_HALO2_COVER_PRESSURE_TIMER = 9,
	AI_ACTORS_HALO2_COVER_PRESSURE_STATES = 0x7E0,
	AI_ACTORS_HALO2_ANY_ALERT_ON_FOOT_STATES = 0x7FF,
	AI_ACTORS_HALO2_COVER_GROUP_STATES = 0x1FFC,
	AI_ACTORS_HALO2_TAKE_COVER_STATES = 0xFFC,
};
/* K actor_threat_assessment.cpp: k_default_heavy_damage,
k_negative_log_two, k_threat_rise_half_life_seconds */
#define AI_ACTORS_HALO2_DEFAULT_HEAVY_DAMAGE 0.25f
#define AI_ACTORS_HALO2_NEGATIVE_LOG_TWO -0.6931472f
#define AI_ACTORS_HALO2_THREAT_RISE_HALF_LIFE_SECONDS 0.25f
/* K actor_behavior_take_cover.cpp and actor_behavior_cover_triggers.cpp */
#define AI_ACTORS_HALO2_COVER_EXPOSURE_GRACE_SECONDS 0.5f
#define AI_ACTORS_HALO2_COVER_LINE_MINIMUM_SECONDS 1.0f
#define AI_ACTORS_HALO2_COVER_LINE_DELAY_SPAN 2.0f
#define AI_ACTORS_HALO2_COVER_LINE_MAXIMUM_SECONDS 3.0f
#define AI_ACTORS_HALO2_COVER_FIRE_AFTER_SIGHTING_SECONDS 1.0f
#define AI_ACTORS_HALO2_OUTMATCHED_ATTENTION_THRESHOLD 0.8f
/* K actor_behavior_track_target.cpp, actor_behavior_target_search.cpp and
actor_behavior.h */
#define AI_ACTORS_HALO2_SEARCH_TRACE_DISTANCE 1.8f
#define AI_ACTORS_HALO2_SEARCH_CLEARANCE 0.3f
#define AI_ACTORS_HALO2_SEARCH_DISTANCE_LIMIT_BEFORE_CLEARANCE 1.5f
#define AI_ACTORS_HALO2_TRACKING_ARRIVAL_RADIUS 0.7f
#define AI_ACTORS_HALO2_TRACKING_STOP_DISTANCE_SQUARED 1.0f
#define AI_ACTORS_HALO2_TRACKING_MINIMUM_AIM_SECONDS 3.0f
#define AI_ACTORS_HALO2_TRACKING_DURATION_SECONDS 3.0f
#define AI_ACTORS_HALO2_TRACKING_FOOT_RADIUS 3.0f
#define AI_ACTORS_HALO2_TRACKING_VEHICLE_RADIUS 6.0f
#define AI_ACTORS_HALO2_INVESTIGATION_FOOT_RADIUS 2.0f
#define AI_ACTORS_HALO2_INVESTIGATION_VEHICLE_RADIUS 5.0f
#define AI_ACTORS_HALO2_DEFAULT_INVESTIGATION_SECONDS 8.0f
#define AI_ACTORS_HALO2_MINIMUM_SEARCH_CALLOUT_SECONDS 2.0f
/* K actor_behavior_combat.cpp */
#define AI_ACTORS_HALO2_MOVEMENT_GOAL_RESET_SECONDS 0.2f
#define AI_ACTORS_HALO2_ATTACK_CALLOUT_MINIMUM_SECONDS 3.0f
#define AI_ACTORS_HALO2_ATTACK_CALLOUT_SPAN_SECONDS 7.0f
#define AI_ACTORS_HALO2_ATTACK_CALLOUT_MAXIMUM_SECONDS 10.0f
#define AI_ACTORS_HALO2_AIM_NEAR_GOAL_DISTANCE 2.0f

/* K actor_threat_assessment.cpp */
#define AI_ACTORS_HALO2_SECONDARY_SIGHT_SCALE 0.7f
#define AI_ACTORS_HALO2_SECONDARY_ANGLE_SCALE 0.8f
#define AI_ACTORS_HALO2_PERIPHERAL_CLEAR_LIMIT 3.5f
#define AI_ACTORS_HALO2_SIGHT_UP_LIMIT 0.5235988f
#define AI_ACTORS_HALO2_QUARTER_PI 0.7853982f
#define AI_ACTORS_HALO2_CLOSE_DETECTION_SQUARED 36.0f
/* K's sound types (actor_threat_assessment.cpp, ai_dialogue_requests.h):
0 silent, 1 dialogue, 2 full, 3 and 4 the quieter ones */
enum
{
	_ai_actors_halo2_sound_dialogue = 1,
	_ai_actors_halo2_sound_70_percent_hearing = 3,
	_ai_actors_halo2_sound_20_percent_hearing = 4,
};
/* K e_prop_event (props.h) and K _ai_stimulus_gunfire (ai_dialogue_requests.h) */
enum
{
	_ai_actors_halo2_prop_event_fired = 1,
	_ai_actors_halo2_prop_event_also_audible = 2,
	_ai_actors_halo2_stimulus_gunfire = 1,
};
/* K ai_event_dispatch.cpp: how far an event reaches, K k_stimulus_radius
and k_maximum_sound_path, and K k_clump_outer_radius (ai_clumps.h) */
#define AI_ACTORS_HALO2_STIMULUS_RADIUS 40.0f
#define AI_ACTORS_HALO2_MAXIMUM_SOUND_PATH 40.0f
#define AI_ACTORS_HALO2_CLUMP_OUTER_RADIUS 6.0f
/* K s_squad_datum is_deaf (squads.h: bit 1 of the flags, after is_blind) */
#define AI_ACTORS_HALO2_SQUAD_DEAF_FLAG 0x2
/* K actor_threat_assessment.cpp: the hearing range's scales */
#define AI_ACTORS_HALO2_SOUND_BEHIND_SCALE 0.8f
#define AI_ACTORS_HALO2_LOW_ACTIVITY_HEARING_SCALE 0.4f
#define AI_ACTORS_HALO2_INTERMEDIATE_HEARING_SCALE 0.7f
#define AI_ACTORS_HALO2_DIALOGUE_HEARING_SCALE 0.45f
#define AI_ACTORS_HALO2_SOUND_REDUCED_HEARING_SCALE 0.7f
#define AI_ACTORS_HALO2_SOUND_SHORT_HEARING_SCALE 0.2f
#define AI_ACTORS_HALO2_POOR_VISIBILITY_HEARING_SCALE 0.25f
#define AI_ACTORS_HALO2_RESTRICTED_HEARING_SCALE 0.7f
#define AI_ACTORS_HALO2_SOUND_PATH_SCALE 1.3333334f
/* (ours) a range without weapon settings */
#define AI_ACTORS_HALO2_DEFAULT_FIRING_RANGE 12.0f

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

/* a unit's sight point: its head marker, else its first node (K
actor_sample_object_motion @retail 0x1e3a00 for the actor's own unit and
prop_sample_object_motion @retail 0x2640c0 for what it sees: both
object_find_markers(_marker_head), which falls back to the first node) */
static void ai_actors_halo2_unit_eye(
	long unit_index,
	real_point3d *eye)
{
	struct object_marker_halo2 marker;

	if (!object_halo2_get(unit_index))
		return;
	object_halo2_find_markers(unit_index, string_id_halo2_resolve(_halo2_marker_head), &marker, 1);
	*eye = marker.matrix.position;
}

/* the outermost parent (K object_get_root_inlined): its location is the
object's for the AI */
static long ai_actors_halo2_root_object(
	long object_index)
{
	struct object_halo2 *object;

	while ((object = object_halo2_get(object_index)) != NULL && object->parent_index != NONE)
		object_index = object->parent_index;
	return object_index;
}

static short ai_actors_halo2_object_cluster(
	long object_index)
{
	struct object_halo2 *root = object_halo2_get(ai_actors_halo2_root_object(object_index));

	return root ? root->cluster_index : NONE;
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

boolean ai_actors_halo2_unit_is_alive(
	long unit_index)
{
	return ai_actors_halo2_unit_alive(unit_index);
}

/* K random_real_between on the deterministic seed */
static real ai_actors_halo2_random_between(real lower, real upper)
{
	real fraction = (real)main_halo2_random(main_halo2_deterministic_seed()) * (1.0f / 65535.0f);

	return lower + (upper - lower) * fraction;
}

/* the entry the actor's style picks of one of the character's (or its
nearest parent's) style blocks; an index past its end gives the first (K
actor_get_character_cover_settings, actor_get_character_tracking_settings,
character_tag_accessors.cpp) */
static void *ai_actors_halo2_style_settings(
	long actor_index,
	short character_block,
	short style_block_index,
	long size)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct ai_style_halo2 *style = ai_squads_halo2_actor_style(actor_index);
	long block_offset = offsetof(struct character_definition_halo2, style_blocks) +
		character_block * sizeof(struct character_block_halo2);
	short settings_index = 0;
	void *result;

	if (!actor)
		return NULL;
	if (style)
		settings_index = style->block_indices[style_block_index] ?
			(short)(style->block_indices[style_block_index] - 1) : style->default_index;
	result = character_halo2_block(actor->character_index, block_offset, size, settings_index);
	if (!result)
		result = character_halo2_block(actor->character_index, block_offset, size, 0);
	return result;
}

/* K actor_get_character_tracking_settings (character_tag_accessors.cpp
@retail 0x1e4db0) */
static struct character_tracking_halo2 *ai_actors_halo2_tracking_settings(
	long actor_index)
{
	return (struct character_tracking_halo2 *)ai_actors_halo2_style_settings(actor_index, _character_halo2_style_tracking,
		AI_ACTORS_HALO2_STYLE_BLOCK_INDEX_TRACKING, sizeof(struct character_tracking_halo2));
}

/* K actor_get_character_cover_settings (character_tag_accessors.cpp
@retail 0x1e4d10) */
static struct character_cover_halo2 *ai_actors_halo2_cover_settings(
	long actor_index)
{
	return (struct character_cover_halo2 *)ai_actors_halo2_style_settings(actor_index, _character_halo2_style_cover,
		AI_ACTORS_HALO2_STYLE_BLOCK_INDEX_COVER, sizeof(struct character_cover_halo2));
}

static struct character_perception_halo2 *ai_actors_halo2_perception(
	struct actor_halo2 const *actor)
{
	return character_halo2_block(actor->character_index, offsetof(struct character_definition_halo2, perception),
		sizeof(struct character_perception_halo2), 0);
}

/* K actor_get_character_weapon_settings: the character's settings for the
unit's weapon, else its first */
struct character_weapon_halo2 *ai_actors_halo2_weapon_settings(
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

/* K prop_sample_object_motion (actor_props.cpp @retail 0x2640c0) and the
parts of K prop_observation_update_from_object (@retail 0x25ccd0) that
exist: where the object is, how its root moves and where it is in the
structure, its head and its body, and whether it just fired (the event).
(The sector and the path position wait for K prop_update_path_location,
ai_path_halo2.c) */
void ai_actors_halo2_sample_object(
	long object_index,
	struct ai_observation_halo2 *state,
	short event_type)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_halo2 *root = object_halo2_get(ai_actors_halo2_root_object(object_index));
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!object || !root || !header)
		return;
	state->sample_ticks = ai_actors_halo2_game_time();
	state->has_fired_recently = event_type == _ai_actors_halo2_prop_event_fired;
	object_halo2_world_position(object_index, &state->position);
	state->velocity = root->linear_velocity;
	state->location.leaf_index = root->leaf_index;
	state->location.cluster_index = root->cluster_index;
	state->location.bsp_index = root->location_bsp_index;
	state->vehicle_index = NONE;
	state->excluded_object_index = NONE;
	if (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK)
	{
		struct object_marker_halo2 marker;

		ai_actors_halo2_unit_eye(object_index, &state->sight_point);
		object_halo2_find_markers(object_index, string_id_halo2_resolve(_halo2_marker_unit_body), &marker, 1);
		state->torso_marker_point = marker.matrix.position;
		if (object->parent_index != NONE)
			state->vehicle_index = object->parent_index;
	}
	else
	{
		state->sight_point = state->position;
		state->torso_marker_point = state->position;
	}
	state->sector_index = NONE;
	state->path_position.point = state->position;
	state->path_position.binding_index = NONE;
	state->is_path_location_valid = FALSE;
}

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

/* K clump_score_prop_candidate (ai_clumps.cpp @retail 0x269e60), its type
switch for a unit: a vehicle no actor drives is a vehicle without actor
(never an enemy, whatever its tag's team); a biped or a driven vehicle
takes its actor's team, else its player's, else its own, and is an enemy
if that team is hostile to the observer's (the clump's team, the actor's
here). Returns whether it is an enemy and gives the team. (The bodies'
types come with the dead: a dead unit is skipped by the callers) */
static boolean ai_actors_halo2_unit_is_enemy(
	struct actor_halo2 const *actor,
	long object_index,
	short *team_out)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct unit_halo2 *unit = unit_halo2_get(object_index);
	short team;

	if (!header || !unit)
		return FALSE;
	if (header->type == _object_halo2_vehicle && unit->actor_index == NONE)
		return FALSE;
	if (unit->actor_index != NONE && actor_halo2_get(unit->actor_index))
		team = actor_halo2_get(unit->actor_index)->team;
	else if (unit->controlling_player != NONE && player_halo2_get(unit->controlling_player))
		team = player_halo2_get(unit->controlling_player)->settings.team_index;
	else
		team = unit->team;
	if (team_out)
		*team_out = team;
	return team != actor->team && game_allegiances_halo2_team_hostile(team, actor->team);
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
	reference->recent_event_type = NONE;
	reference->event_remaining_ticks = 0;
	reference->remembered_checks = 0;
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

/* the line of sight through the level's collision, K ai_rate_line_of_sight
(ai_visibility_probes.cpp @retail 0x1c8df0) with the center probe, as K's
props of non-players use, and K k_collision_ai_sight_mask: both crossing
directions, shot-through surfaces skipped. (K's sight checks also test
objects and fog planes, and skip the trace between clusters that can't see
each other: the trace has no objects or fog yet, and the clusters' view
comes with the visibility) */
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
	return !collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_SKIP_SHOT_PASS_THROUGH_MASK |
		COLLISION_HALO2_LEAVING_SOLID_FLAG, from, &vector, ignore_object_index, &result);
}

/* K actor_rate_audibility (actor_threat_assessment.cpp @retail 0x263ed0):
0 unheard, 2 heard, 3 heard well (a sound type of 3 or more). The hearing
range shrinks behind the actor, at low or intermediate activity, for the
quieter types, in a hard-to-see cluster at either end and without a clear
view; both the straight line and the clusters' sound path (a third longer)
must fit in it, and sound must pass between the clusters */
static short ai_actors_halo2_rate_audibility(
	struct actor_halo2 const *actor,
	real_point3d const *point,
	short sound_cluster,
	short sound_type,
	boolean clear_view)
{
	struct character_perception_halo2 *settings = ai_actors_halo2_perception(actor);
	short listener_cluster = actor->object_location.cluster_index;
	real_vector3d delta;
	real range, distance_squared, distance, direct_distance;

	if (!settings || !sound_type || listener_cluster == NONE || sound_cluster == NONE)
		return _prop_halo2_detection_none;
	ai_actors_halo2_vector_between(&actor->head_position, point, &delta);
	range = settings->hearing_range;
	distance_squared = ai_actors_halo2_dot(&delta, &delta);
	if (ai_actors_halo2_dot(&actor->object_forward, &delta) < 0.0f)
		range *= AI_ACTORS_HALO2_SOUND_BEHIND_SCALE;
	if (actor->activity_mode == _actor_halo2_activity_intermediate)
		range *= AI_ACTORS_HALO2_INTERMEDIATE_HEARING_SCALE;
	else if (actor->activity_mode == _actor_halo2_activity_low)
		range *= AI_ACTORS_HALO2_LOW_ACTIVITY_HEARING_SCALE;
	if (sound_type == _ai_actors_halo2_sound_20_percent_hearing)
		range *= AI_ACTORS_HALO2_SOUND_SHORT_HEARING_SCALE;
	else if (sound_type == _ai_actors_halo2_sound_dialogue)
		range *= AI_ACTORS_HALO2_DIALOGUE_HEARING_SCALE;
	else if (sound_type == _ai_actors_halo2_sound_70_percent_hearing)
		range *= AI_ACTORS_HALO2_SOUND_REDUCED_HEARING_SCALE;
	if (sound_halo2_cluster_is_hard_to_see_in(listener_cluster) || sound_halo2_cluster_is_hard_to_see_in(sound_cluster))
		range *= AI_ACTORS_HALO2_POOR_VISIBILITY_HEARING_SCALE;
	if (!clear_view)
		range *= AI_ACTORS_HALO2_RESTRICTED_HEARING_SCALE;
	if (range * range <= distance_squared || sound_halo2_cluster_pair_is_blocked(sound_cluster, listener_cluster))
		return _prop_halo2_detection_none;
	distance = sound_halo2_cluster_pair_distance_loaded(sound_cluster, listener_cluster) * AI_ACTORS_HALO2_SOUND_PATH_SCALE;
	direct_distance = (real)sqrt(distance_squared);
	if (direct_distance > distance)
		distance = direct_distance;
	if (range <= distance)
		return _prop_halo2_detection_none;
	return sound_type >= _ai_actors_halo2_sound_70_percent_hearing ? _prop_halo2_detection_high : _prop_halo2_detection_clear;
}

/* K prop_rate_audibility (actor_props.cpp @retail 0x25cb60): a prop that
just fired (or has the also-audible event) is heard well; otherwise a unit is heard by its definition's constant sound volume, a rider
by its vehicle's. (Deaf squads hear nothing. K also silences an actor's
mounted weapon, which comes with the turrets; the same-noise skull with the
campaign modifiers) */
static short ai_actors_halo2_rate_prop_audibility(
	struct actor_halo2 const *actor,
	long object_index,
	short event_type,
	real_point3d const *sound_point,
	boolean clear_view)
{
	struct squad_halo2 *squad = actor->squad_index != NONE ? squad_halo2_get(actor->squad_index) : NULL;
	struct object_halo2 *source = object_halo2_get(object_index);
	struct unit_definition_halo2 *definition;
	struct object_halo2_header *header;

	if (squad && (squad->flags & AI_ACTORS_HALO2_SQUAD_DEAF_FLAG))
		return _prop_halo2_detection_none;
	if (event_type == _ai_actors_halo2_prop_event_fired || event_type == _ai_actors_halo2_prop_event_also_audible)
		return _prop_halo2_detection_high;
	if (source && source->parent_index != NONE)
	{
		header = object_halo2_header_get(source->parent_index);
		if (header && header->type == _object_halo2_vehicle)
			object_index = source->parent_index;
	}
	header = object_halo2_header_get(object_index);
	source = object_halo2_get(object_index);
	if (!header || !source || !(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
		return _prop_halo2_detection_none;
	definition = tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG, source->definition_index);
	if (!definition)
		return _prop_halo2_detection_none;
	return ai_actors_halo2_rate_audibility(actor, sound_point, ai_actors_halo2_object_cluster(object_index),
		definition->unit.constant_sound_volume, clear_view);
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
		reference->detection_level = _prop_halo2_detection_none;
		prop_ref_index = reference->next_index;
	}
	for (object_index = NONE; (object_index = ai_actors_halo2_next_unit(object_index)) != NONE;)
	{
		struct unit_halo2 *unit = unit_halo2_get(object_index);
		real_point3d eye;
		short detection, visual_detection;
		boolean clear_view;
		short team;

		if (!unit || object_index == actor->unit_index || !ai_actors_halo2_unit_alive(object_index))
			continue;
		if (!ai_actors_halo2_unit_is_enemy(actor, object_index, &team))
			continue;
		if (!settings)
			continue;
		ai_actors_halo2_unit_eye(object_index, &eye);
		/* K prop_refresh_perception (prop_tracking_and_hazards.cpp): the
		view first, then what is heard at the object's position, the
		strongest cue */
		{
			clear_view = ai_actors_halo2_line_of_sight(&actor->head_position, &eye, actor->unit_index);
			real_point3d sound_point;
			short audibility;

			object_halo2_world_position(object_index, &sound_point);
			/* K prop_rate_visibility: a blind actor or squad sees nothing */
			detection = clear_view && !blind ? ai_actors_halo2_rate_visual_detection(actor, &actor->head_position, &eye) :
				_prop_halo2_detection_none;
			prop_ref_index = ai_actors_halo2_find_reference(actor, object_index);
			audibility = ai_actors_halo2_rate_prop_audibility(actor, object_index,
				prop_ref_index != NONE ? ai_prop_reference_halo2_get(prop_ref_index)->recent_event_type : NONE,
				&sound_point, clear_view);
			visual_detection = detection;
			if (audibility > detection)
				detection = audibility;
		}
		prop_ref_index = ai_actors_halo2_find_reference(actor, object_index);
		/* K: even faint counts as clear once the actor has noticed it */
		if (prop_ref_index != NONE && detection == _prop_halo2_detection_faint &&
			ai_prop_reference_halo2_get(prop_ref_index)->state >= _prop_halo2_perceived)
			detection = _prop_halo2_detection_clear;
		if (detection == _prop_halo2_detection_none)
			continue;
		if (prop_ref_index == NONE)
			prop_ref_index = ai_actors_halo2_create_reference(actor_index, object_index, team);
		if (prop_ref_index != NONE)
		{
			struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
			struct ai_prop_view_halo2 *view = ai_props_halo2_view(prop_ref_index);
			real duration = settings->notice_durations[detection - 1];
			real_vector3d delta;

			reference->visual_detection_level = (signed char)visual_detection;
			reference->detection_level = (signed char)detection;
			/* K prop_ref_update_awareness: the view's visibility (ours:
			clear or blocked, K's levels come with its sight probes) */
			if (view)
				view->visibility = clear_view ? _ai_actors_halo2_perception_full : _prop_halo2_perception_blocked;
			if (reference->tracking_index == NONE)
			{
				ai_actors_halo2_vector_between(&actor->head_position, &eye, &delta);
				reference->distance = (real)sqrt(ai_actors_halo2_dot(&delta, &delta));
			}
			/* K actor_refresh_sight_and_memory: an unnoticed prop's notice
			and a remembered one found again (ours: on the sight checks,
			by the check's interval) */
			if (reference->state == _prop_halo2_unnoticed || reference->state == _prop_halo2_being_reacquired)
			{
				boolean first = reference->state == _prop_halo2_unnoticed;

				if (duration <= 0.0f)
					reference->notice_progress = 1.0f;
				else
					reference->notice_progress += (real)check_interval_ticks / (duration * ticks_per_second);
				if (reference->notice_progress >= 1.0f)
				{
					if (first)
						counts->notices++;
					ai_props_halo2_notice(actor_index, prop_ref_index, first ? 0 : NONE, &actor->head_position);
					if (first && reference->visual_detection_level < _prop_halo2_detection_faint &&
						ai_props_halo2_can_be_remembered(reference))
						ai_props_halo2_remember(prop_ref_index);
					reference->notice_progress = 1.0f;
				}
			}
			ai_props_halo2_record_awareness(prop_ref_index);
			/* K's sampled prop is tracked after its awareness */
			ai_props_halo2_update_tracking(actor_index, prop_ref_index, &actor->head_position, FALSE);
		}
	}
	/* K prop_ref_update_awareness for each tracked prop, seen or not: an
	unseen one's view is blocked, and a remembered prop's last known position
	is checked from here (ours: every tracked prop on the actor's sight
	check, K one prop a check) */
	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
		struct ai_prop_view_halo2 *view;

		if (!reference)
			break;
		view = ai_props_halo2_view(prop_ref_index);
		if (view && reference->detection_level == _prop_halo2_detection_none)
			view->visibility = _prop_halo2_perception_blocked;
		if (view && reference->state >= _prop_halo2_remembered)
		{
			struct ai_observation_halo2 *state = ai_actors_halo2_observe(prop_ref_index);

			if (!view->is_last_position_checked && state)
			{
				boolean last_clear = !blind &&
					ai_actors_halo2_line_of_sight(&actor->head_position, &state->sight_point, actor->unit_index);

				view->last_position_visibility = last_clear ? _ai_actors_halo2_perception_full :
					_prop_halo2_perception_blocked;
				view->last_position_detection = last_clear ?
					ai_actors_halo2_rate_visual_detection(actor, &actor->head_position, &state->sight_point) :
					_prop_halo2_detection_none;
			}
			else if (view->is_last_position_checked)
				view->last_position_detection = _prop_halo2_detection_high;
		}
		prop_ref_index = reference->next_index;
	}
}

/* the target: the nearest noticed living enemy (K
actor_assess_combat_situation @retail 0x266640 scores them; ours takes
the nearest), and K's threat pass: each noticed prop's threat level (K
prop_update_threat_level), the highest the actor's */
static void ai_actors_halo2_choose_target(
	struct actor_halo2 *actor)
{
	long prop_ref_index, best = NONE, most_threatening = NONE;
	real best_distance = 0.0f;
	short hostile = 0, detected = 0, highest_threat = _prop_halo2_threat_none;

	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (!reference)
			break;
		if (reference->type == _prop_halo2_enemy && reference->state != _prop_halo2_unnoticed &&
			ai_actors_halo2_unit_alive(reference->object_index))
		{
			short level = ai_props_halo2_update_threat_level(prop_ref_index);

			if (level > highest_threat)
			{
				highest_threat = level;
				most_threatening = prop_ref_index;
			}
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
	actor->threat_level = highest_threat;
	actor->highest_threat_prop_ref_index = most_threatening;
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
	long actor_index,
	struct actor_halo2 *actor)
{
	struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);
	real lower = 0.5f, upper = 1.0f, seconds;

	actor->activity_mode = _actor_halo2_activity_alert;
	ai_firing_positions_halo2_clear_history(actor_index);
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

/* K actor_behavior_ranged_attack_start (actor_behavior_combat.cpp
@retail 0x1aefc0) */
static void ai_actors_halo2_ranged_attack_start(
	struct actor_halo2 *actor,
	struct actor_firing_position_state_halo2 *state)
{
	unsigned int *seed = main_halo2_deterministic_seed();
	real fraction = (real)main_halo2_random(seed) * (1.0f / 65535.0f);
	real callout_seconds = AI_ACTORS_HALO2_ATTACK_CALLOUT_MINIMUM_SECONDS + AI_ACTORS_HALO2_ATTACK_CALLOUT_SPAN_SECONDS * fraction;
	short ticks_per_second = ai_actors_halo2_ticks_per_second();

	state->movement_goal_reset_ticks = (short)lrintf((real)ticks_per_second * AI_ACTORS_HALO2_MOVEMENT_GOAL_RESET_SECONDS);
	state->dialogue_delay_ticks = (short)lrintf((real)ticks_per_second * callout_seconds);
	state->has_failed_search = FALSE;
	state->needs_new_position = FALSE;
	state->cover_pose_type = 0;
	state->has_cover_goal = FALSE;
	state->was_pose_requested = FALSE;
	state->is_inside_minimum_range = FALSE;
	state->suppresses_crouch = !actor->is_crouching;
}

/* K actor_behavior_ranged_attack_tick (@retail 0x1afb30). (The callout's
dialogue and the cover's peek come with the dialogue and cover: the
dialogue timer runs and draws its next delay) */
static void ai_actors_halo2_ranged_attack_tick(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_firing_position_state_halo2 *state)
{
	if (state->movement_goal_reset_ticks > 0)
	{
		state->movement_goal_reset_ticks--;
		if (!state->movement_goal_reset_ticks && actor->reached_firing_position_flag && !actor->flying)
			ai_movement_halo2_reset_goal(actor_index);
	}
	state->dialogue_delay_ticks--;
	if (state->dialogue_delay_ticks <= 0)
	{
		real lower = AI_ACTORS_HALO2_ATTACK_CALLOUT_MINIMUM_SECONDS, upper = AI_ACTORS_HALO2_ATTACK_CALLOUT_MAXIMUM_SECONDS;
		real seconds = lower + (upper - lower) * (real)main_halo2_random(main_halo2_deterministic_seed()) * (1.0f / 65535.0f);

		state->dialogue_delay_ticks = (short)lrintf((real)ai_actors_halo2_ticks_per_second() * seconds);
	}
}

/* K actor_behavior_ranged_attack_control (@retail 0x1afcf0) */
static void ai_actors_halo2_ranged_attack_control(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_firing_position_state_halo2 *state)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);

	if (!reference)
		return;
	actor->aiming_mode = _ai_actors_halo2_aim_requested;
	actor->aiming_direction_type = _ai_actors_halo2_direction_target;
	actor->wants_weapon_raised = TRUE;
	if (reference->visual_detection_level >= _ai_actors_halo2_detection_faint)
	{
		actor->wants_to_fire = TRUE;
		actor->aiming_mode = _ai_actors_halo2_aim_to_fire;
	}
	else
	{
		if (!ai_movement_halo2_is_following_path(actor_index) ||
			AI_ACTORS_HALO2_AIM_NEAR_GOAL_DISTANCE > ai_movement_halo2_remaining_path_length(actor_index))
			actor->aiming_mode = _ai_actors_halo2_aim_to_fire;
		if (actor->flying)
			actor->can_flight_boost = TRUE;
	}
	if (actor->moving_flag)
		state->suppresses_crouch = FALSE;
	if (state->suppresses_crouch)
		actor->should_crouch_at_rest = FALSE;
}

/* K actor_can_fire (actor_unit_management.cpp @retail 0x1e2030): an active
weapon. (The melee weapons' flag and the units' combat restrictions come
with melee and the scripts) */
static boolean ai_actors_halo2_can_fire(
	struct actor_halo2 const *actor)
{
	return actor->unit_index != NONE && unit_halo2_current_weapon(actor->unit_index) != NONE;
}

/* K actor_behavior_ranged_attack_priority (actor_behavior_combat.cpp
@retail 0x1aef40): high with a perceived or just-lost target seen at least
faintly */
static short ai_actors_halo2_ranged_attack_priority(
	struct actor_halo2 const *actor)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);

	if (ai_actors_halo2_can_fire(actor) && reference && reference->state >= _prop_halo2_perceived &&
		reference->state <= _prop_halo2_just_lost && reference->visual_detection_level >= _ai_actors_halo2_detection_faint)
		return _ai_actors_halo2_priority_high;
	return _ai_actors_halo2_priority_none;
}

/* K actor_behavior_ranged_attack_evaluate (@retail 0x1af0a0): no target
ends it; an empty search before the first arrival proposes hold position
(its slot prepared in next); otherwise a target seen less than clearly
ends it unless the actor follows a path to its claimed position */
static short ai_actors_halo2_ranged_attack_evaluate(
	long actor_index,
	struct actor_halo2 const *actor,
	struct actor_firing_position_state_halo2 const *state,
	struct actor_hold_position_state_halo2 *next)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);

	if (!reference)
		return _ai_actors_halo2_result_none;
	if (state->has_failed_search)
	{
		memset(next, 0, sizeof(*next));
		next->position_mode = _ai_actors_halo2_hold_default_mode;
		next->preferred_position_flags = _ai_actors_halo2_hold_alert_flags;
		next->has_custom_settings = TRUE;
		next->ends_on_arrival = TRUE;
		next->needs_new_position = TRUE;
		return _behavior_halo2_hold_position;
	}
	if (reference->visual_detection_level < _ai_actors_halo2_detection_clear &&
		((actor->claimed_firing_position.entry_index == NONE && actor->claimed_firing_position.block_or_type == NONE) ||
		!ai_movement_halo2_is_following_path(actor_index) || state->needs_new_position))
		return _ai_actors_halo2_result_none;
	return _ai_actors_halo2_result_continue;
}

/* K actor_behavior_hold_position_start (actor_behavior_hold_position.cpp
@retail 0x1b1eb0): the claim saved, the movement reset */
static void ai_actors_halo2_hold_position_start(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_hold_position_state_halo2 *state)
{
	if (!state->has_custom_settings)
		state->position_mode = _ai_actors_halo2_hold_default_mode;
	state->reference = actor->claimed_firing_position;
	actor->uses_search_areas = FALSE;
	ai_movement_halo2_reset_goal(actor_index);
}

/* K actor_behavior_hold_position_evaluate (@retail 0x1b1f30) */
static short ai_actors_halo2_hold_position_evaluate(
	struct actor_halo2 const *actor,
	struct actor_hold_position_state_halo2 const *state)
{
	if (state->ends_on_arrival && actor->route_status == _actor_halo2_route_arrived)
		return _ai_actors_halo2_result_none;
	return _ai_actors_halo2_result_continue;
}

/* K actor_behavior_hold_position_control (@retail 0x1b21f0): a perceived
target is fired at; a remembered one recently seen, or whose search failed,
is aimed at with the weapon lowered */
static void ai_actors_halo2_hold_position_control(
	struct actor_halo2 *actor)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);

	if (actor->alert_state > _actor_halo2_alert_baseline && reference)
	{
		struct ai_prop_view_halo2 *view;

		if (reference->state >= _prop_halo2_perceived && reference->state <= _prop_halo2_just_lost)
		{
			actor->aiming_direction_type = _actor_halo2_direction_target;
			actor->wants_to_fire = TRUE;
			actor->aiming_mode = _ai_actors_halo2_aim_while_moving;
			return;
		}
		view = ai_props_halo2_view(actor->current_target_prop_ref_index);
		if (view)
		{
			if (view->threat_level >= _prop_halo2_threat_recently_seen)
			{
				actor->aiming_mode = _ai_actors_halo2_aim_requested;
				actor->aiming_direction_type = _actor_halo2_direction_target;
			}
			else if (view->is_search_complete && view->has_search_failed)
			{
				actor->aiming_mode = _ai_actors_halo2_aim_requested;
				actor->aiming_direction_type = _actor_halo2_direction_target;
			}
		}
		actor->allows_idle_animation = TRUE;
		actor->wants_weapon_lowered = TRUE;
		return;
	}
	actor->allows_idle_animation = TRUE;
	actor->wants_weapon_lowered = TRUE;
}

/* K actor_behavior_get_state_mask (actor_behavior_choice.cpp @retail
0x1a7ad0) against a handler's mask, and the squad's allowed types (K
actor_behavior_get_allowed_types @retail 0x1a7b30: the squad's style, else
all; the command scripts' and vehicles' styles come with them) */
static boolean ai_actors_halo2_behavior_eligible(
	struct actor_halo2 const *actor,
	short type,
	unsigned long handler_mask)
{
	long seat_shift = actor->is_passenger ? AI_ACTORS_HALO2_STATE_PASSENGER_SHIFT :
		actor->is_driver ? AI_ACTORS_HALO2_STATE_DRIVER_SHIFT : AI_ACTORS_HALO2_STATE_ON_FOOT_SHIFT;
	unsigned long state_mask = (1UL << (actor->alert_state & 0xFF)) | (1UL << seat_shift);
	struct squad_halo2 *squad = actor->squad_index != NONE ? squad_halo2_get(actor->squad_index) : NULL;

	if ((state_mask & handler_mask) != state_mask)
		return FALSE;
	if (squad && !((squad->enabled_types[type >> 5] >> (type & 31)) & 1))
		return FALSE;
	return TRUE;
}

/* K actor_behavior_track_target_priority (actor_behavior_track_target.cpp
@retail 0x1b2340): high with a tracked target remembered or being found
again */
static short ai_actors_halo2_track_target_priority(
	struct actor_halo2 const *actor)
{
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);

	if (actor->is_swarm || !node)
		return _ai_actors_halo2_priority_none;
	if (ai_props_halo2_view(actor->current_target_prop_ref_index) && node->state >= _prop_halo2_remembered)
		return _ai_actors_halo2_priority_high;
	return _ai_actors_halo2_priority_none;
}

/* K actor_behavior_track_target_start (@retail 0x1b23c0): the target has a
view and a squad position lies near the place to search, else the whole
search ends (a last known position) or this try does (an investigation
point). (The search's callouts come with the dialogue) */
static boolean ai_actors_halo2_track_target_start(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_track_target_state_halo2 *state)
{
	struct ai_observation_halo2 *target_observation = ai_actors_halo2_observe(actor->current_target_prop_ref_index);
	struct ai_prop_view_halo2 *view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	real duration;
	long ticks;

	if (!view || !target_observation)
		return FALSE;
	if (view->search_mode == _prop_halo2_search_last_known_position)
	{
		duration = AI_ACTORS_HALO2_TRACKING_DURATION_SECONDS;
		ai_path_halo2_prop_update_location(actor->current_target_prop_ref_index);
		if (target_observation->sector_index == NONE ||
			!ai_firing_positions_halo2_squad_has_nearby(actor_index, &target_observation->path_position,
				target_observation->sector_index, actor->vehicle_index != NONE ? AI_ACTORS_HALO2_TRACKING_VEHICLE_RADIUS :
				AI_ACTORS_HALO2_TRACKING_FOOT_RADIUS, 0.0f))
		{
			ai_props_halo2_search_finish(actor->current_target_prop_ref_index, _prop_halo2_search_unreachable, actor_index);
			return FALSE;
		}
	}
	else
	{
		struct character_tracking_halo2 *settings = ai_actors_halo2_tracking_settings(actor_index);

		duration = settings ? ai_actors_halo2_random_between(settings->minimum_time, settings->maximum_time) :
			AI_ACTORS_HALO2_DEFAULT_INVESTIGATION_SECONDS;
		if (!ai_firing_positions_halo2_squad_has_nearby(actor_index, &view->investigation_destination,
			view->investigation_sector_index, actor->vehicle_index == NONE ? AI_ACTORS_HALO2_INVESTIGATION_FOOT_RADIUS :
			AI_ACTORS_HALO2_INVESTIGATION_VEHICLE_RADIUS, 0.0f))
			return FALSE;
	}
	ticks = lrintf((real)ai_actors_halo2_ticks_per_second() * duration);
	/* as K's, the remaining ticks never count down */
	state->remaining_ticks = (short)ticks;
	state->duration_ticks = (short)ticks;
	state->unused_tracking_value = 0;
	state->is_finished = FALSE;
	state->unused_tracking_flag = FALSE;
	ai_movement_halo2_reset_goal(actor_index);
	ai_halo2_statistics()->track_targets_started++;
	return TRUE;
}

/* K actor_behavior_track_target_evaluate (@retail 0x1b2630): ends when the
move finishes or the target or its view is gone. (The lines for a checked
position come with the dialogue) */
static short ai_actors_halo2_track_target_evaluate(
	struct actor_halo2 const *actor,
	struct actor_track_target_state_halo2 const *state)
{
	if (state->is_finished)
		return _ai_actors_halo2_result_none;
	if (actor->current_target_prop_ref_index == NONE || !ai_props_halo2_view(actor->current_target_prop_ref_index))
		return _ai_actors_halo2_result_none;
	return _ai_actors_halo2_result_continue;
}

/* K actor_behavior_track_target_move (@retail 0x1b2770): to the last known
position and up to 1.2 past it along the search direction over the sectors,
else to the prop; a failed goal near the point, or after the route's
exclusions run out, ends the tracking (and an unreachable last known
position ends the search). (The investigation point's arrival test comes
with the sightings that set it: this engine's searches are all of a last
known position) */
static void ai_actors_halo2_track_target_move(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_track_target_state_halo2 *state)
{
	struct ai_prop_view_halo2 *view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	struct path_node_position_halo2 target;
	boolean result;

	if (actor->route_status == _actor_halo2_route_arrived)
	{
		state->is_finished = TRUE;
		return;
	}
	if (!actor->can_update_path || !view)
		return;
	state->is_finished = FALSE;
	if (view->search_mode == _prop_halo2_search_last_known_position)
	{
		real_vector3d *direction = &view->search_direction;
		struct ai_observation_halo2 *observation;
		real distance = 0.0f;
		long sector_index = NONE;
		boolean blocked = TRUE;

		ai_path_halo2_prop_update_location(actor->current_target_prop_ref_index);
		observation = ai_actors_halo2_observe(actor->current_target_prop_ref_index);
		if (!observation)
			return;
		if ((real)sqrt(direction->i * direction->i + direction->j * direction->j + direction->k * direction->k) > 0.0f)
			blocked = ai_path_halo2_trace_to_sector(observation->sector_index, &observation->path_position.point, direction,
				AI_ACTORS_HALO2_SEARCH_TRACE_DISTANCE, &distance, &sector_index);
		if ((real)sqrt(direction->i * direction->i + direction->j * direction->j + direction->k * direction->k) > 0.0f &&
			(!blocked || distance > AI_ACTORS_HALO2_SEARCH_CLEARANCE))
		{
			real_point3d const *origin = &observation->path_position.point;

			/* even a clear trace advances at most 1.2 */
			if (distance > AI_ACTORS_HALO2_SEARCH_DISTANCE_LIMIT_BEFORE_CLEARANCE)
				distance = AI_ACTORS_HALO2_SEARCH_DISTANCE_LIMIT_BEFORE_CLEARANCE;
			distance -= AI_ACTORS_HALO2_SEARCH_CLEARANCE;
			target.point.x = direction->i * distance + origin->x;
			target.point.y = direction->j * distance + origin->y;
			target.point.z = direction->k * distance + origin->z;
			target.binding_index = observation->path_position.binding_index;
			result = ai_movement_halo2_set_point_goal(actor_index, &target, sector_index, NONE, FALSE);
		}
		else
		{
			result = ai_movement_halo2_set_prop_goal(actor_index, actor->current_target_prop_ref_index,
				AI_ACTORS_HALO2_TRACKING_ARRIVAL_RADIUS, FALSE);
			target = observation->path_position;
		}
		actor->arrival_radius_override = AI_ACTORS_HALO2_TRACKING_ARRIVAL_RADIUS;
	}
	else
	{
		ai_movement_halo2_hold_position(actor_index);
		result = TRUE;
	}
	if (!result)
	{
		real_point3d point;
		real_vector3d offset;

		ai_path_halo2_world_position(&target, &point);
		ai_actors_halo2_vector_between(&actor->position, &point, &offset);
		if ((offset.j * offset.j + offset.k * offset.k) + offset.i * offset.i < AI_ACTORS_HALO2_TRACKING_STOP_DISTANCE_SQUARED)
		{
			ai_movement_halo2_hold_position(actor_index);
			state->is_finished = TRUE;
		}
		else if (actor->flying || actor->path_exclusion_mask >= (actor->vehicle_index == NONE ?
			AI_ACTORS_HALO2_LAST_PATH_EXCLUSION_MASK : AI_ACTORS_HALO2_TRACKING_VEHICLE_EXCLUSION_LIMIT))
		{
			if (view->search_mode == _prop_halo2_search_last_known_position)
				ai_props_halo2_search_finish(actor->current_target_prop_ref_index, _prop_halo2_search_unreachable,
					actor_index);
			state->is_finished = TRUE;
		}
	}
}

/* K actor_behavior_track_target_trail_aim (@retail 0x1b2bb0): the weapon
raised, the aim along the path while moving, else at the target; fire at a
target still rated recently seen; the character's crouch or half throttle */
static void ai_actors_halo2_track_target_control(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_track_target_state_halo2 const *state)
{
	struct ai_prop_view_halo2 *view;
	struct character_tracking_halo2 *settings;
	long minimum_aim_ticks;

	if (actor->current_target_prop_ref_index == NONE)
		return;
	view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	actor->wants_weapon_raised = TRUE;
	minimum_aim_ticks = lrintf((real)ai_actors_halo2_ticks_per_second() * AI_ACTORS_HALO2_TRACKING_MINIMUM_AIM_SECONDS);
	if (actor->moving_flag)
	{
		actor->aiming_mode = _ai_actors_halo2_aim_while_moving;
		actor->aiming_direction_type = _actor_halo2_direction_path;
	}
	/* as K's, remaining_ticks never counts down, so this always passes */
	else if (state->duration_ticks - state->remaining_ticks <
		(state->duration_ticks / 3 > minimum_aim_ticks ? state->duration_ticks / 3 : minimum_aim_ticks))
	{
		if (view)
		{
			if (view->search_mode == _prop_halo2_search_last_known_position)
			{
				actor->aiming_mode = _ai_actors_halo2_aim_while_moving;
				actor->aiming_direction_type = _actor_halo2_direction_target;
			}
			else
			{
				ai_path_halo2_world_position(&view->investigation_destination, &actor->aiming_target);
				actor->aiming_mode = _ai_actors_halo2_aim_while_moving;
				actor->aiming_direction_type = _actor_halo2_direction_point;
			}
		}
	}
	if (view && view->search_mode == _prop_halo2_search_last_known_position)
		actor->wants_to_fire = ai_props_halo2_target_threat_level(actor) >= _prop_halo2_threat_recently_seen;
	settings = ai_actors_halo2_tracking_settings(actor_index);
	if (settings)
	{
		if (settings->flags & AI_ACTORS_HALO2_TRACKING_CROUCH_FLAG)
		{
			actor->should_crouch_while_moving = TRUE;
			actor->should_crouch_at_rest = TRUE;
		}
		else if ((settings->flags & AI_ACTORS_HALO2_TRACKING_HALF_THROTTLE_FLAG) && view &&
			actor->alert_state <= AI_ACTORS_HALO2_ALERT_FAST_NOTICE)
			actor->uses_half_throttle = TRUE;
	}
}

/* K actor_behavior_target_search_priority (actor_behavior_target_search.cpp
@retail 0x1b5a20): high with a tracked target remembered or being found
again whose search isn't over */
static short ai_actors_halo2_target_search_priority(
	struct actor_halo2 const *actor)
{
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	struct ai_prop_view_halo2 *view = node ? ai_props_halo2_view(actor->current_target_prop_ref_index) : NULL;

	if (view && node->state >= _prop_halo2_remembered && !view->is_search_complete)
		return _ai_actors_halo2_priority_high;
	return _ai_actors_halo2_priority_none;
}

/* K actor_behavior_target_search_start (@retail 0x1b5c00): the search's
duration from the character's tracking settings. (The callout's delay is
drawn as K's; its line comes with the dialogue and the clumps) */
static void ai_actors_halo2_target_search_start(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_target_search_state_halo2 *state)
{
	real duration_seconds = AI_ACTORS_HALO2_DEFAULT_INVESTIGATION_SECONDS;
	struct character_tracking_halo2 *settings = ai_actors_halo2_tracking_settings(actor_index);
	struct ai_prop_view_halo2 *view;

	if (settings)
		duration_seconds = ai_actors_halo2_random_between(settings->minimum_time, settings->maximum_time);
	state->duration_ticks = (short)lrintf((real)ai_actors_halo2_ticks_per_second() * duration_seconds);
	state->start_time = ai_actors_halo2_game_time();
	state->unused_search_flag = FALSE;
	state->prop_ref_index = NONE;
	actor->searching_flag = TRUE;
	/* (K slot_type_enabled(_behavior_share_sightings): the sightings come
	with the joint behaviors) */
	actor->can_share_sightings = FALSE;
	state->callout_delay_ticks = NONE;
	actor->is_retreat_blocked = FALSE;
	view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	if (view && view->last_seen_time >= 0)
	{
		real draw = (real)main_halo2_random(main_halo2_deterministic_seed()) * (1.0f / 65535.0f);

		state->callout_delay_ticks = (short)lrintf((AI_ACTORS_HALO2_MINIMUM_SEARCH_CALLOUT_SECONDS + (draw + draw)) *
			ai_actors_halo2_ticks_per_second());
	}
	ai_halo2_statistics()->target_searches_started++;
}

/* K actor_behavior_target_search_stop (@retail 0x1b5dd0) */
static void ai_actors_halo2_target_search_stop(
	struct actor_halo2 *actor)
{
	actor->searching_flag = FALSE;
	actor->can_share_sightings = FALSE;
}

/* K actor_behavior_target_search_evaluate (@retail 0x1b5aa0): the search
goes on until its time runs out (or a child finishes it). (K then returns
to a firing position, _behavior_after_search, whose states are the alert
states 0 to 6 on foot, K k_after_search_states 0x47f: this engine's
fighters stay at the combat alert, 7, so the search ends; the callout comes
with the dialogue) */
static short ai_actors_halo2_target_search_evaluate(
	long actor_index,
	struct actor_halo2 const *actor,
	struct actor_target_search_state_halo2 const *state)
{
	struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	struct ai_prop_view_halo2 *view;

	if (!node || node->state < _prop_halo2_remembered)
		return _ai_actors_halo2_result_none;
	view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	if (view && !view->is_search_complete)
	{
		if (state->start_time + state->duration_ticks < ai_actors_halo2_game_time())
			ai_props_halo2_search_finish(actor->current_target_prop_ref_index, _prop_halo2_search_timeout, actor_index);
		else
			return _ai_actors_halo2_result_continue;
	}
	return _ai_actors_halo2_result_none;
}

/* the search's child at level 3 started (K actor_behavior_start_at_level) */
static boolean ai_actors_halo2_start_search_child(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct actor_track_target_state_halo2 *state;

	ai_actors_halo2_start_behavior(actor, 3, _behavior_halo2_track_target);
	state = (struct actor_track_target_state_halo2 *)actor->slots[3].local_variables;
	if (!ai_actors_halo2_track_target_start(actor_index, actor, state))
	{
		/* K: a refused start bars the behavior for this decision */
		actor->slots[3].type = NONE;
		actor->slots[3].state = _slot_halo2_failed;
		actor->deepest_slot_index = 2;
		return FALSE;
	}
	actor->slots[2].child_index = AI_ACTORS_HALO2_SEARCH_CHILD_TRACK_TARGET;
	return TRUE;
}

/* K actor_behavior_target_search_choose (@retail 0x1b5e00) through K
actor_behavior_choose_looping (actor_behavior_choice.cpp @retail 0x1a78a0)
over the children this engine has of g_actor_behavior_target_search_child_table:
track target (K's third; inspect, the support request, the shared sightings
and the area search come with their behaviors). A new target or a restart
starts the cycle over; when no child can run the search ends quietly */
static void ai_actors_halo2_target_search_choose(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct actor_target_search_state_halo2 *state = (struct actor_target_search_state_halo2 *)actor->slots[2].local_variables;
	struct ai_prop_view_halo2 *view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	short result = _ai_actors_halo2_result_none;

	if (!view || view->is_search_complete)
		return;
	if (state->prop_ref_index != actor->current_target_prop_ref_index)
	{
		state->prop_ref_index = actor->current_target_prop_ref_index;
		actor->slots[2].child_index = NONE;
	}
	if (view->needs_search_restart)
	{
		view->needs_search_restart = FALSE;
		actor->slots[2].child_index = NONE;
	}
	/* the running child speaks first */
	if (actor->slots[3].type == _behavior_halo2_track_target && actor->slots[2].child_index != NONE)
		result = ai_actors_halo2_track_target_evaluate(actor,
			(struct actor_track_target_state_halo2 const *)actor->slots[3].local_variables);
	if (result == _ai_actors_halo2_result_continue)
		return;
	/* the children after the current, then those before it: with only
	track target, it starts when the cycle is new */
	if (actor->slots[2].child_index == NONE &&
		ai_actors_halo2_behavior_eligible(actor, _behavior_halo2_track_target, AI_ACTORS_HALO2_TARGET_SEARCH_STATES) &&
		ai_actors_halo2_track_target_priority(actor) > _ai_actors_halo2_priority_none &&
		ai_actors_halo2_start_search_child(actor_index, actor))
		return;
	actor->slots[3].type = NONE;
	ai_props_halo2_search_finish(actor->current_target_prop_ref_index, _prop_halo2_search_finish_silently, actor_index);
}

/* K actor_update_threat_and_friendly_fire (actor_threat_assessment.cpp
@retail 0x267c50), its threat: the target's threat level felt through the
globals tag's AI settings, and the pressure (smoothed_threat) that rises
with a quarter second's half-life and falls with a second's. (Ours until
they come: the recent damage, which reads zero until the actors' damage
handling, and the friendly fire check after it) */
static void ai_actors_halo2_update_threat(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct ai_globals_definition_halo2 const *ai_globals = globals && globals->ai_globals.count > 0 ?
		tag_block_halo2_element(&globals->ai_globals, 0, sizeof(struct ai_globals_definition_halo2)) : NULL;
	short level = actor->threat_level;
	short ticks_per_second = ai_actors_halo2_ticks_per_second();
	real decay;

	(void)actor_index;
	actor->felt_threat = 0.0f;
	if (ai_globals)
	{
		if (level >= _prop_halo2_threat_recent_hit)
		{
			real body_threshold = AI_ACTORS_HALO2_DEFAULT_HEAVY_DAMAGE, shield_threshold = AI_ACTORS_HALO2_DEFAULT_HEAVY_DAMAGE;
			struct character_vitality_halo2 *settings = character_halo2_block(actor->character_index,
				offsetof(struct character_definition_halo2, vitality_settings), sizeof(struct character_vitality_halo2), 0);

			if (settings)
			{
				if (settings->heavy_body_damage_threshold > 0.0f)
					body_threshold = settings->heavy_body_damage_threshold;
				if (settings->heavy_shield_damage_threshold > 0.0f)
					shield_threshold = settings->heavy_shield_damage_threshold;
			}
			if (actor->recent_body_damage > body_threshold)
				actor->felt_threat = ai_globals->heavy_body_damage_threat;
			else if (actor->recent_body_damage > 0.0f)
				actor->felt_threat = ai_globals->light_body_damage_threat;
			else if (actor->recent_shield_damage > shield_threshold)
				actor->felt_threat = ai_globals->heavy_shield_damage_threat;
			else
				actor->felt_threat = ai_globals->recent_hit_threat;
		}
		else if (level >= _prop_halo2_threat_point_blank)
			actor->felt_threat = ai_globals->point_blank_threat;
		else if (level >= _prop_halo2_threat_aimed_fire)
			actor->felt_threat = ai_globals->aimed_fire_threat;
		else if (level >= _prop_halo2_threat_off_axis_fire)
			actor->felt_threat = ai_globals->off_axis_fire_threat;
		else if (level >= _prop_halo2_threat_facing)
			actor->felt_threat = ai_globals->facing_enemy_threat;
	}
	if (actor->felt_threat > actor->smoothed_threat)
		decay = expf(AI_ACTORS_HALO2_NEGATIVE_LOG_TWO /
			(real)lrintf((real)ticks_per_second * AI_ACTORS_HALO2_THREAT_RISE_HALF_LIFE_SECONDS));
	else
		decay = expf(AI_ACTORS_HALO2_NEGATIVE_LOG_TWO / (real)lrintf((real)ticks_per_second));
	actor->smoothed_threat += (actor->felt_threat - actor->smoothed_threat) * (1.0f - decay);
}

/* K ai_probability_per_tick (ai.cpp @retail 0x1c9ee0) */
static real ai_actors_halo2_probability_per_tick(
	real fraction)
{
	if (fraction < 0.0f)
		fraction = 0.0f;
	else if (fraction > 1.0f)
		fraction = 1.0f;
	return 1.0f - (real)pow(1.0f - fraction, main_halo2_game_time()->seconds_per_tick);
}

/* the cover group can start this decision (K BEHAVIOR_HANDLER_ENABLED,
actor_behavior_choice.cpp: not refused this decision, its mask and the
style) */
static boolean ai_actors_halo2_cover_group_enabled(
	struct actor_halo2 const *actor)
{
	return ai_actors_halo2_behavior_eligible(actor, _behavior_halo2_cover_group, AI_ACTORS_HALO2_COVER_GROUP_STATES);
}

/* K actor_behavior_cover_pressure_trigger (actor_behavior_cover_triggers.cpp
@retail 0x1b7210): by chance, with enough pressure, the body and shields
low enough, past the cooldown and no visible target too near; the chance
a second runs from the low to the high between the two pressures */
static short ai_actors_halo2_cover_pressure_trigger(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct character_cover_halo2 *character;
	struct ai_prop_reference_halo2 *node;
	long now = ai_actors_halo2_game_time();
	long last;

	if (actor->current_target_prop_ref_index == NONE || actor->is_pursuing_aggressively)
		return _ai_actors_halo2_result_none;
	character = ai_actors_halo2_cover_settings(actor_index);
	if (!character)
		return _ai_actors_halo2_result_none;
	last = actor->times[AI_ACTORS_HALO2_COVER_PRESSURE_TIMER];
	if (!((last == NONE || (real)(now - last) * main_halo2_game_time()->seconds_per_tick > character->cooldown_time) &&
		actor->smoothed_threat >= character->minimum_pressure &&
		character->health_limit >= actor->body_vitality &&
		character->shield_limit >= actor->shield_vitality))
		return _ai_actors_halo2_result_none;
	node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	if (node && character->minimum_visible_distance > node->distance &&
		node->visual_detection_level >= _prop_halo2_detection_faint)
		return _ai_actors_halo2_result_none;
	if (ai_actors_halo2_cover_group_enabled(actor))
	{
		real pressure_fraction;

		if (actor->smoothed_threat > character->upper_pressure_limit)
			pressure_fraction = 1.0f;
		else
		{
			real range = character->upper_pressure_limit - character->minimum_pressure;

			pressure_fraction = 0.0f;
			if (!(0.0f >= range))
				pressure_fraction = (actor->smoothed_threat - character->minimum_pressure) / range;
		}
		if (ai_actors_halo2_probability_per_tick(character->low_pressure_chance +
				(character->high_pressure_chance - character->low_pressure_chance) * pressure_fraction) >
			ai_actors_halo2_random_between(0.0f, 1.0f))
		{
			actor->times[AI_ACTORS_HALO2_COVER_PRESSURE_TIMER] = now;
			return _behavior_halo2_cover_group;
		}
	}
	return _ai_actors_halo2_result_none;
}

/* K actor_behavior_cover_outmatched_trigger (@retail 0x1b6ef0): a stronger
target paying attention. (Its attention and strength come with K
actor_assess_combat_situation's prop_update_enemy_attention and
prop_update_strength_advantage; until then they read zero) */
static short ai_actors_halo2_cover_outmatched_trigger(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct ai_prop_view_halo2 *view;
	struct character_cover_halo2 *character;

	if (actor->current_target_prop_ref_index == NONE || actor->is_pursuing_aggressively)
		return _ai_actors_halo2_result_none;
	view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	if (!view || !(view->enemy_attention >= AI_ACTORS_HALO2_OUTMATCHED_ATTENTION_THRESHOLD))
		return _ai_actors_halo2_result_none;
	character = ai_actors_halo2_cover_settings(actor_index);
	if (character && character->enemy_strength_advantage > 0.0f &&
		view->strength_advantage >= character->enemy_strength_advantage)
		return _behavior_halo2_cover_group;
	return _ai_actors_halo2_result_none;
}

/* K actor_behavior_cover_unreachable_trigger (@retail 0x1b6f80): a target
marked unreachable (K prop_is_marked_unreachable @retail 0x25d9b0) and
pressure at the character's limit */
static short ai_actors_halo2_cover_unreachable_trigger(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct character_cover_halo2 *character;
	struct ai_prop_view_halo2 *view;

	if (actor->current_target_prop_ref_index == NONE)
		return _ai_actors_halo2_result_none;
	character = ai_actors_halo2_cover_settings(actor_index);
	view = ai_props_halo2_view(actor->current_target_prop_ref_index);
	if (character && view && view->unreachable_time != NONE &&
		actor->smoothed_threat >= character->unreachable_pressure_limit)
		return _behavior_halo2_cover_group;
	return _ai_actors_halo2_result_none;
}

/* K actor_behavior_cover_proximity_trigger (@retail 0x1b70f0): a target
perceived or just lost inside the character's proximity distance */
static short ai_actors_halo2_cover_proximity_trigger(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct character_cover_halo2 *character;
	struct ai_prop_reference_halo2 *node;

	if (actor->current_target_prop_ref_index == NONE || actor->is_close_approach_enabled || actor->is_pursuing_aggressively)
		return _ai_actors_halo2_result_none;
	character = ai_actors_halo2_cover_settings(actor_index);
	node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	if (character && node && node->state >= _prop_halo2_perceived && node->state <= _prop_halo2_just_lost &&
		character->proximity_distance > node->distance)
		return _behavior_halo2_cover_group;
	return _ai_actors_halo2_result_none;
}

/* K actor_behavior_cover_group_start (@retail 0x1b7650): out of the
search, alert, the four remembered positions cleared */
static boolean ai_actors_halo2_cover_group_start(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_cover_group_state_halo2 *state)
{
	if (actor->is_pursuing_aggressively)
		return FALSE;
	actor->searching_flag = FALSE;
	actor->activity_mode = _actor_halo2_activity_alert;
	state->has_entered_cover_group = TRUE;
	ai_firing_positions_halo2_clear_history(actor_index);
	return TRUE;
}

/* K actor_behavior_cover_group_evaluate (@retail 0x1b75b0): on while the
target is an enemy; once ready to regroup, the regroup if it can run,
else the group ends. (The regroup, K actor_behavior_cover_regroup, comes
with the joint behaviors: ours, it never can) */
static short ai_actors_halo2_cover_group_evaluate(
	struct actor_halo2 const *actor,
	struct actor_cover_group_state_halo2 const *state)
{
	struct ai_prop_reference_halo2 *node;

	if (actor->current_target_prop_ref_index == NONE || actor->is_pursuing_aggressively)
		return _ai_actors_halo2_result_none;
	if (state->is_ready_to_regroup)
		return _ai_actors_halo2_result_none;
	node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	return node && node->type == _prop_halo2_enemy ? _ai_actors_halo2_result_continue : _ai_actors_halo2_result_none;
}

/* K actor_behavior_cover_priority (actor_behavior_take_cover.cpp @retail
0x1ac3f0) */
static short ai_actors_halo2_take_cover_priority(
	struct actor_halo2 const *actor)
{
	return actor->current_target_prop_ref_index != NONE && !actor->is_swarm ? _ai_actors_halo2_priority_high :
		_ai_actors_halo2_priority_none;
}

/* K actor_behavior_cover_start (@retail 0x1ac430): a fresh start draws the
time in cover (a negative draw: no end) and the call on the way */
static boolean ai_actors_halo2_take_cover_start(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_cover_state_halo2 *state)
{
	struct character_cover_halo2 *thresholds = ai_actors_halo2_cover_settings(actor_index);
	short ticks_per_second = ai_actors_halo2_ticks_per_second();

	(void)actor;
	if (!state->is_initialized)
	{
		real delay = thresholds ? ai_actors_halo2_random_between(thresholds->minimum_seconds, thresholds->maximum_seconds) : 0.0f;
		real random = ai_actors_halo2_random_between(0.0f, 1.0f);
		real line_delay = AI_ACTORS_HALO2_COVER_LINE_MINIMUM_SECONDS + AI_ACTORS_HALO2_COVER_LINE_DELAY_SPAN * random;

		state->needs_position = TRUE;
		state->is_ready_to_leave = FALSE;
		state->is_in_cover = FALSE;
		state->has_pose = FALSE;
		state->was_pose_accepted = FALSE;
		state->is_initialized = TRUE;
		state->exposure_grace_ticks = 0;
		state->has_requested_reload = FALSE;
		state->dialogue_delay_ticks = (short)lrintf((real)ticks_per_second * line_delay);
		state->has_facing = FALSE;
		ai_movement_halo2_reset_goal(actor_index);
		if (0.0f > delay)
			state->waits_indefinitely = TRUE;
		else
		{
			state->remaining_ticks = (short)lrintf((real)ticks_per_second * delay);
			state->waits_indefinitely = FALSE;
		}
	}
	state->should_keep_pose = FALSE;
	ai_halo2_statistics()->takes_cover_started++;
	return TRUE;
}

/* K actor_behavior_cover_evaluate (@retail 0x1ac570): on until ready to
leave; then taking cover is refused for this decision and, in cover with
a pose, a peek is offered. (The peek comes with the units' poses: ours,
there is no pose) */
static short ai_actors_halo2_take_cover_evaluate(
	struct actor_cover_state_halo2 *state)
{
	if (!state->is_ready_to_leave)
		return _ai_actors_halo2_result_continue;
	state->should_keep_pose = FALSE;
	return _ai_actors_halo2_result_none;
}

/* K actor_cover_is_exposed (@retail 0x1acd30). (The perch pose comes with
the units' poses) */
static boolean ai_actors_halo2_cover_is_exposed(
	struct actor_halo2 const *actor,
	struct ai_prop_reference_halo2 const *node)
{
	if (actor->threat_level >= _prop_halo2_threat_recent_hit)
		return TRUE;
	return node->visual_detection_level >= _prop_halo2_detection_faint;
}

/* K actor_behavior_cover_tick (@retail 0x1acfd0): in cover the actor is
ready to leave once the time is out and its shields are back (or when it
pursues aggressively); an unreachable target or no end keeps it there; no
target, and it is ready. (The calls come with the dialogue) */
static void ai_actors_halo2_take_cover_tick(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_cover_state_halo2 *state)
{
	struct character_cover_halo2 *thresholds = ai_actors_halo2_cover_settings(actor_index);

	if (actor->current_target_prop_ref_index == NONE)
	{
		state->is_ready_to_leave = TRUE;
		return;
	}
	if (state->exposure_grace_ticks > 0)
		state->exposure_grace_ticks--;
	if (state->is_in_cover)
	{
		real line_delay = ai_actors_halo2_random_between(AI_ACTORS_HALO2_COVER_LINE_MINIMUM_SECONDS,
			AI_ACTORS_HALO2_COVER_LINE_MAXIMUM_SECONDS);
		boolean was_ready = state->is_ready_to_leave;

		if (state->waits_indefinitely)
			state->is_ready_to_leave = FALSE;
		else
		{
			struct ai_prop_view_halo2 *view = ai_props_halo2_view(actor->current_target_prop_ref_index);
			short remaining = --state->remaining_ticks;

			if (view && view->unreachable_time != NONE)
				state->is_ready_to_leave = FALSE;
			else
				state->is_ready_to_leave = actor->is_pursuing_aggressively ||
					(thresholds && actor->shield_vitality >= thresholds->exit_shield_threshold && remaining <= 0);
		}
		if (state->is_ready_to_leave && !was_ready)
			ai_halo2_statistics()->cover_left++;
		state->dialogue_delay_ticks = (short)lrintf((real)ai_actors_halo2_ticks_per_second() * line_delay);
	}
	else if (state->dialogue_delay_ticks > 0)
		--state->dialogue_delay_ticks;
}

/* K actor_behavior_cover_move (@retail 0x1acda0): a new position when the
claim is gone or the cover is exposed after the grace; on arrival in
cover, the reload asked once; the search waits for the actor's turn to plan,
and on the way the claim is checked again (K firing_position_is_suitable).
(The recent attackers' flags and the calls come with the damage handling
and the dialogue) */
static boolean ai_actors_halo2_take_cover_move(
	long actor_index,
	struct actor_halo2 *actor,
	struct actor_cover_state_halo2 *state)
{
	struct ai_prop_reference_halo2 *node = NULL;
	struct ai_reference_halo2 none;

	if (actor->is_swarm || state->is_ready_to_leave)
		return FALSE;
	memset(&none, 0xFF, sizeof(none));
	if (actor->current_target_prop_ref_index != NONE)
		node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
	if (!memcmp(&actor->claimed_firing_position, &none, sizeof(none)) ||
		(state->is_in_cover && node && state->exposure_grace_ticks == 0 && ai_actors_halo2_cover_is_exposed(actor, node)))
	{
		if (state->is_in_cover)
			ai_halo2_statistics()->cover_exposed++;
		state->needs_position = TRUE;
		state->is_in_cover = FALSE;
	}
	if (!state->needs_position)
	{
		boolean has_arrived = actor->route_status == _actor_halo2_route_arrived;

		if (has_arrived)
		{
			if (!state->is_in_cover && (!state->has_pose || state->was_pose_accepted))
			{
				/* (the reload, K unit_request_by_type _unit_request_reload_0,
				comes with the units' requests) */
				if (!state->has_requested_reload)
					state->has_requested_reload = TRUE;
				state->is_in_cover = TRUE;
				ai_halo2_statistics()->cover_reached++;
			}
		}
		else
			state->is_in_cover = FALSE;
	}
	if (actor->can_update_path)
	{
		if (state->needs_position)
			return ai_firing_positions_halo2_find_cover(actor_index, state);
		if (ai_movement_halo2_is_following_path(actor_index) &&
			memcmp(&actor->claimed_firing_position, &none, sizeof(none)) &&
			!ai_firing_positions_halo2_claimed_cover_is_suitable(actor_index))
			state->needs_position = TRUE;
	}
	return TRUE;
}

/* K actor_behavior_cover_face_and_take (@retail 0x1ad130): on arrival the
pose, or without one a crouch at rest; the aim at the target, firing when
it is seen or was within a second, else at its last position or along the
cover's facing */
static void ai_actors_halo2_take_cover_control(
	struct actor_halo2 *actor,
	struct actor_cover_state_halo2 const *state)
{
	long now = ai_actors_halo2_game_time();

	if (actor->route_status == _actor_halo2_route_arrived && !state->has_pose)
		actor->should_crouch_at_rest = TRUE;
	if (actor->current_target_prop_ref_index != NONE)
	{
		struct ai_prop_reference_halo2 *node = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
		struct ai_prop_view_halo2 *view = ai_props_halo2_view(actor->current_target_prop_ref_index);

		actor->wants_weapon_raised = TRUE;
		if (view && node)
		{
			if (actor->route_status == _actor_halo2_route_arrived && state->has_facing && state->has_pose)
			{
				actor->aiming_mode = _ai_actors_halo2_aim_while_moving;
				actor->aiming_direction_type = _actor_halo2_direction_vector;
				memcpy(&actor->aiming_target, &state->facing, sizeof(state->facing));
				actor->requests_precise_facing = TRUE;
			}
			else if (node->visual_detection_level >= _prop_halo2_detection_faint ||
				AI_ACTORS_HALO2_COVER_FIRE_AFTER_SIGHTING_SECONDS >
					(real)(now - view->last_seen_time) * main_halo2_game_time()->seconds_per_tick)
			{
				actor->wants_to_fire = TRUE;
				actor->aiming_mode = _ai_actors_halo2_aim_to_fire;
				actor->aiming_direction_type = _actor_halo2_direction_target;
			}
			else if (!view->is_last_position_checked && view->last_position_visibility <= _ai_actors_halo2_perception_full)
			{
				actor->aiming_mode = _ai_actors_halo2_aim_while_moving;
				actor->aiming_direction_type = _actor_halo2_direction_target;
			}
			else if (actor->route_status == _actor_halo2_route_arrived && state->has_facing)
			{
				actor->aiming_mode = _ai_actors_halo2_aim_while_moving;
				actor->aiming_direction_type = _actor_halo2_direction_vector;
				memcpy(&actor->aiming_target, &state->facing, sizeof(state->facing));
			}
			else
			{
				actor->aiming_mode = _ai_actors_halo2_aim_requested;
				actor->aiming_direction_type = _actor_halo2_direction_target;
			}
		}
		else
		{
			actor->aiming_mode = _ai_actors_halo2_aim_requested;
			actor->aiming_direction_type = _actor_halo2_direction_target;
		}
	}
}

/* K actor_behavior_cover_stop (@retail 0x1ad400): the cooldown from now.
(The pose's exit and the dynamic firing points come with them) */
static void ai_actors_halo2_take_cover_stop(
	struct actor_halo2 *actor)
{
	actor->times[AI_ACTORS_HALO2_COVER_PRESSURE_TIMER] = ai_actors_halo2_game_time();
}

/* K actor_behavior_cover_group_choose (@retail 0x1b76d0) through K
actor_behavior_choose_prioritized over the children this engine has of
g_actor_behavior_cover_group_child_table: taking cover (the melee, the
crouch and evasion triggers and the vehicle children come with their
behaviors). With no child the group is ready to regroup and rests */
static void ai_actors_halo2_cover_group_choose(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct actor_cover_group_state_halo2 *group = (struct actor_cover_group_state_halo2 *)actor->slots[1].local_variables;
	short result = _ai_actors_halo2_result_none;

	if (actor->is_pursuing_aggressively)
		return;
	if (actor->slots[2].type == _behavior_halo2_take_cover)
	{
		struct actor_cover_state_halo2 *state = (struct actor_cover_state_halo2 *)actor->slots[2].local_variables;

		result = ai_actors_halo2_take_cover_evaluate(state);
		if (result == _ai_actors_halo2_result_continue)
			return;
		/* refused for this decision: the group finds no child */
		ai_actors_halo2_take_cover_stop(actor);
	}
	else if (actor->slots[2].type != _behavior_halo2_at_rest &&
		ai_actors_halo2_behavior_eligible(actor, _behavior_halo2_take_cover, AI_ACTORS_HALO2_TAKE_COVER_STATES) &&
		ai_actors_halo2_take_cover_priority(actor) > _ai_actors_halo2_priority_none)
	{
		ai_actors_halo2_start_behavior(actor, 2, _behavior_halo2_take_cover);
		actor->slots[1].child_index = _behavior_halo2_take_cover;
		ai_actors_halo2_take_cover_start(actor_index, actor, (struct actor_cover_state_halo2 *)actor->slots[2].local_variables);
		return;
	}
	if (actor->slots[2].type != _behavior_halo2_at_rest)
	{
		group->is_ready_to_regroup = TRUE;
		ai_actors_halo2_start_behavior(actor, 2, _behavior_halo2_at_rest);
		actor->slots[1].child_index = _behavior_halo2_at_rest;
	}
}

/* the combat child at level 2 started (K actor_behavior_start_at_level and
the child's start); a search replaced is stopped (K's stop) */
static void ai_actors_halo2_start_combat_child(
	long actor_index,
	struct actor_halo2 *actor,
	short type,
	struct actor_hold_position_state_halo2 const *prepared)
{
	struct ai_halo2_statistics *counts = ai_halo2_statistics();

	if (actor->slots[2].type == _behavior_halo2_target_search)
		ai_actors_halo2_target_search_stop(actor);
	ai_actors_halo2_start_behavior(actor, 2, type);
	actor->slots[1].child_index = type;
	if (type == _behavior_halo2_ranged_attack)
	{
		counts->ranged_attacks_started++;
		ai_actors_halo2_ranged_attack_start(actor,
			(struct actor_firing_position_state_halo2 *)actor->slots[2].local_variables);
	}
	else if (type == _behavior_halo2_target_search)
		ai_actors_halo2_target_search_start(actor_index, actor,
			(struct actor_target_search_state_halo2 *)actor->slots[2].local_variables);
	else
	{
		struct actor_hold_position_state_halo2 *state = (struct actor_hold_position_state_halo2 *)actor->slots[2].local_variables;

		counts->hold_positions_started++;
		if (prepared)
			*state = *prepared;
		ai_actors_halo2_hold_position_start(actor_index, actor, state);
	}
}

/* a combat child's priority, in K's table order (ours: the children this
engine has) */
static short ai_actors_halo2_combat_child_priority(
	struct actor_halo2 const *actor,
	short type)
{
	switch (type)
	{
	case _behavior_halo2_ranged_attack:
		return ai_actors_halo2_ranged_attack_priority(actor);
	case _behavior_halo2_target_search:
		return ai_actors_halo2_behavior_eligible(actor, _behavior_halo2_target_search, AI_ACTORS_HALO2_TARGET_SEARCH_STATES) ?
			ai_actors_halo2_target_search_priority(actor) : _ai_actors_halo2_priority_none;
	case _behavior_halo2_hold_position:
		/* K actor_behavior_priority_minimum */
		return _ai_actors_halo2_priority_minimum;
	default:
		return _ai_actors_halo2_priority_none;
	}
}

/* a combat trigger's answer (K actor_behavior_get_child_priority,
actor_behavior_choice.cpp: a trigger that fits the actor's state and
style names the behavior it would start, at high priority, if that
behavior can start): NONE for the children that aren't triggers. The
cover triggers' masks are K's: pressure alert 5 to 9 on foot, outmatched
and proximity any alert on foot, unreachable every state */
static short ai_actors_halo2_combat_trigger(
	long actor_index,
	struct actor_halo2 *actor,
	short type,
	short *out_type)
{
	unsigned long mask;
	short result;

	switch (type)
	{
	case _behavior_halo2_cover_pressure:
		mask = AI_ACTORS_HALO2_COVER_PRESSURE_STATES;
		break;
	case _behavior_halo2_cover_outmatched:
	case _behavior_halo2_cover_proximity:
		mask = AI_ACTORS_HALO2_ANY_ALERT_ON_FOOT_STATES;
		break;
	case _behavior_halo2_cover_unreachable:
		mask = 0xFFFFFFFFUL;
		break;
	default:
		return NONE;
	}
	if (!ai_actors_halo2_behavior_eligible(actor, type, mask))
		return _ai_actors_halo2_priority_none;
	switch (type)
	{
	case _behavior_halo2_cover_pressure:
		result = ai_actors_halo2_cover_pressure_trigger(actor_index, actor);
		break;
	case _behavior_halo2_cover_outmatched:
		result = ai_actors_halo2_cover_outmatched_trigger(actor_index, actor);
		break;
	case _behavior_halo2_cover_unreachable:
		result = ai_actors_halo2_cover_unreachable_trigger(actor_index, actor);
		break;
	default:
		result = ai_actors_halo2_cover_proximity_trigger(actor_index, actor);
		break;
	}
	if (result == _behavior_halo2_cover_group && ai_actors_halo2_cover_group_enabled(actor))
	{
		*out_type = result;
		return _ai_actors_halo2_priority_high;
	}
	return _ai_actors_halo2_priority_none;
}

/* the cover group started at level 1 in combat's place (K
actor_behavior_get_insert_level: its parent is the root), the search
replaced stopped */
static void ai_actors_halo2_start_cover_group(
	long actor_index,
	struct actor_halo2 *actor)
{
	/* K's start refuses an actor in aggressive pursuit before anything
	stops */
	if (actor->is_pursuing_aggressively)
		return;
	if (actor->slots[2].type == _behavior_halo2_target_search)
		ai_actors_halo2_target_search_stop(actor);
	ai_actors_halo2_start_behavior(actor, 1, _behavior_halo2_cover_group);
	actor->slots[0].child_index = _behavior_halo2_cover_group;
	ai_actors_halo2_cover_group_start(actor_index, actor, (struct actor_cover_group_state_halo2 *)actor->slots[1].local_variables);
	ai_halo2_statistics()->cover_groups_started++;
	ai_actors_halo2_cover_group_choose(actor_index, actor);
}

/* K actor_behavior_combat_choose (actor_behavior_combat.cpp @retail
0x1aec30) through K actor_behavior_choose_prioritized (actor_behavior_choice.cpp
@retail 0x1a79e0) and actor_behavior_choose_best_child, over the children
this engine has, in K's table order (g_actor_behavior_combat_child_table):
the ranged attack, the target search, then hold position. The running
child is asked first; a child before it takes over only with more than the
minimum priority; when the running child ends, the best child with any
priority starts (the first above the minimum, else the highest). (The
cover, grenade, melee, joint search and vehicle children come with their
behaviors) */
static void ai_actors_halo2_combat_choose(
	long actor_index,
	struct actor_halo2 *actor)
{
	static short const children[] = { _behavior_halo2_cover_pressure, _behavior_halo2_cover_outmatched,
		_behavior_halo2_cover_unreachable, _behavior_halo2_cover_proximity, _behavior_halo2_ranged_attack,
		_behavior_halo2_target_search, _behavior_halo2_hold_position };
	short running = actor->slots[2].type;
	short running_index = NONE, i, last, best_index = NONE, best_score = _ai_actors_halo2_priority_none;
	short best_type = NONE;
	short result = _ai_actors_halo2_result_none;
	struct actor_hold_position_state_halo2 prepared;
	boolean has_prepared = FALSE;

	for (i = 0; i < (short)NUMBEROF(children); i++)
		if (children[i] == running)
			running_index = i;
	if (running == _behavior_halo2_ranged_attack)
	{
		result = ai_actors_halo2_ranged_attack_evaluate(actor_index, actor,
			(struct actor_firing_position_state_halo2 const *)actor->slots[2].local_variables, &prepared);
		has_prepared = result == _behavior_halo2_hold_position;
	}
	else if (running == _behavior_halo2_target_search)
		result = ai_actors_halo2_target_search_evaluate(actor_index, actor,
			(struct actor_target_search_state_halo2 const *)actor->slots[2].local_variables);
	else if (running == _behavior_halo2_hold_position)
		result = ai_actors_halo2_hold_position_evaluate(actor,
			(struct actor_hold_position_state_halo2 const *)actor->slots[2].local_variables);
	if (result == _behavior_halo2_hold_position)
	{
		ai_actors_halo2_start_combat_child(actor_index, actor, _behavior_halo2_hold_position, has_prepared ? &prepared : NULL);
		return;
	}
	/* a running child is interrupted only by those before it */
	last = result == _ai_actors_halo2_result_continue && running_index != NONE ? running_index : (short)NUMBEROF(children);
	for (i = 0; i < last; i++)
	{
		short type = children[i];
		short score = ai_actors_halo2_combat_trigger(actor_index, actor, children[i], &type);

		if (score == NONE)
			score = ai_actors_halo2_combat_child_priority(actor, children[i]);
		if (score > best_score)
		{
			best_score = score;
			best_index = i;
			best_type = type;
			if (score > _ai_actors_halo2_priority_minimum)
				break;
		}
	}
	if ((result == _ai_actors_halo2_result_none && best_score > _ai_actors_halo2_priority_none) ||
		best_score > _ai_actors_halo2_priority_minimum)
	{
		if (result == _ai_actors_halo2_result_none && running != NONE && running != _behavior_halo2_at_rest)
			ai_halo2_statistics()->combat_children_ended++;
		if (best_type == _behavior_halo2_cover_group)
		{
			ai_halo2_statistics()->cover_triggers[best_index]++;
			ai_actors_halo2_start_cover_group(actor_index, actor);
		}
		else
			ai_actors_halo2_start_combat_child(actor_index, actor, children[best_index], NULL);
	}
}

/* K behavior_run_decision_step at the root (actor_behavior_choose_prioritized
over g_actor_behavior_root_child_table): the cover group while it runs (a
combat trigger starts it; its priority is zero), then combat over the
default; in combat its children (K actor_behavior_combat_choose), in the
cover group its (K actor_behavior_cover_group_choose) */
static void ai_actors_halo2_decide(
	long actor_index,
	struct actor_halo2 *actor)
{
	short wanted = ai_actors_halo2_combat_priority(actor) > _ai_actors_halo2_priority_none ?
		_behavior_halo2_combat : _behavior_halo2_default;

	ai_halo2_statistics()->decisions++;
	if (actor->slots[0].type != _behavior_halo2_top)
		ai_actors_halo2_start_behavior(actor, 0, _behavior_halo2_top);
	if (actor->slots[1].type == _behavior_halo2_cover_group)
	{
		if (ai_actors_halo2_cover_group_evaluate(actor,
				(struct actor_cover_group_state_halo2 const *)actor->slots[1].local_variables) ==
			_ai_actors_halo2_result_continue)
		{
			ai_actors_halo2_cover_group_choose(actor_index, actor);
			if (actor->slots[2].type == _behavior_halo2_take_cover &&
				!ai_actors_halo2_take_cover_move(actor_index, actor,
					(struct actor_cover_state_halo2 *)actor->slots[2].local_variables))
				ai_halo2_statistics()->cover_moves_refused++;
			return;
		}
		if (actor->slots[2].type == _behavior_halo2_take_cover)
			ai_actors_halo2_take_cover_stop(actor);
		/* the group over, the root chooses again */
		actor->slots[1].type = NONE;
	}
	if (actor->slots[1].type != wanted)
	{
		if (actor->slots[2].type == _behavior_halo2_target_search)
			ai_actors_halo2_target_search_stop(actor);
		ai_actors_halo2_start_behavior(actor, 1, wanted);
		actor->slots[0].child_index = wanted;
		if (wanted == _behavior_halo2_combat)
		{
			ai_actors_halo2_combat_start(actor_index, actor);
			actor->slots[2].type = NONE;
		}
		else
		{
			ai_actors_halo2_start_behavior(actor, 2, _behavior_halo2_at_rest);
			actor->slots[1].child_index = actor->slots[2].type;
		}
	}
	if (wanted == _behavior_halo2_combat)
		ai_actors_halo2_combat_choose(actor_index, actor);
	/* K's decision step asks the running action every tick (on_decision,
	its move): the ranged attack's is K actor_behavior_ranged_attack_move,
	hold position's K actor_behavior_hold_position_move. (Ours: a refusal
	fails the slot and the attack runs on) */
	if (actor->slots[2].type == _behavior_halo2_target_search)
		ai_actors_halo2_target_search_choose(actor_index, actor);
	if (actor->slots[2].type == _behavior_halo2_ranged_attack &&
		!ai_firing_positions_halo2_ranged_attack_move(actor_index,
			(struct actor_firing_position_state_halo2 *)actor->slots[2].local_variables))
		ai_halo2_statistics()->ranged_attack_refusals++;
	else if (actor->slots[2].type == _behavior_halo2_target_search && actor->slots[3].type == _behavior_halo2_track_target)
		ai_actors_halo2_track_target_move(actor_index, actor,
			(struct actor_track_target_state_halo2 *)actor->slots[3].local_variables);
	else if (actor->slots[2].type == _behavior_halo2_hold_position)
		ai_firing_positions_halo2_hold_position_move(actor_index,
			(struct actor_hold_position_state_halo2 *)actor->slots[2].local_variables);
}

/* (ours until the firing update and the firing patterns: K
actor_update_weapon_fire, actor_firing_update.cpp) the fire, after the
gaze as K's: the target taken when the behavior aims at it (the ranged
attack, hold position), the firing
direction the straight line from the aim origin to its body (K aims the
barrel at the prop's aim point), and bursts of a second with a second
between while it is seen and in range. As K's fire test, a burst needs
the aim (K actor->aiming) and the aim and gaze on the target (K
actor_is_aiming_at_target, actor_is_looking_at_target) */
static void ai_actors_halo2_update_weapon_fire(
	long actor_index,
	struct actor_halo2 *actor)
{
	struct ai_prop_reference_halo2 *reference;
	struct ai_observation_halo2 *state;
	struct character_weapon_halo2 *weapon = ai_actors_halo2_weapon_settings(actor);
	struct ai_halo2_statistics *counts = ai_halo2_statistics();
	short ticks_per_second = ai_actors_halo2_ticks_per_second();
	real_point3d origin;
	real_vector3d direction;
	real distance, range;
	boolean aimed;

	if (!(actor->aiming_mode >= _ai_actors_halo2_aim_requested && actor->aiming_direction_type == _actor_halo2_direction_target) ||
		!(reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index)) ||
		!(state = ai_actors_halo2_observe(actor->current_target_prop_ref_index)))
	{
		actor->target_type = _actor_halo2_target_none;
		actor->target_prop_ref_index = NONE;
		actor->firing_state = _actor_halo2_firing_initial_delay;
		return;
	}
	actor->target_type = _actor_halo2_target_prop;
	actor->target_prop_ref_index = actor->current_target_prop_ref_index;
	actor->target_ticks++;
	ai_looking_halo2_aim_origin(actor_index, &origin);
	ai_actors_halo2_vector_between(&origin, &state->torso_marker_point, &direction);
	distance = ai_actors_halo2_normalize(&direction);
	if (distance > 0.0f)
		actor->combat_direction = direction;
	actor->aim_point = state->torso_marker_point;
	range = weapon && weapon->maximum_firing_range > 0.0f ? weapon->maximum_firing_range :
		AI_ACTORS_HALO2_DEFAULT_FIRING_RANGE;
	aimed = actor->aiming && ai_looking_halo2_is_aiming_at_target(actor_index) &&
		ai_looking_halo2_is_looking_at_target(actor_index);
	if (actor->firing_delay_ticks > 0)
		actor->firing_delay_ticks--;
	switch (actor->firing_state)
	{
	case _actor_halo2_firing_initial_delay:
	case _actor_halo2_firing_burst_delay:
		if (actor->firing_delay_ticks <= 0 && aimed && reference->state == _prop_halo2_perceived && distance <= range)
		{
			actor->firing_state = _actor_halo2_firing_burst;
			actor->firing_state_ticks = (short)(AI_ACTORS_HALO2_BURST_SECONDS_TIMES_TEN * ticks_per_second / 10);
			actor->burst_start_time = ai_actors_halo2_game_time();
			actor->burst_distance = distance;
		}
		break;
	case _actor_halo2_firing_burst:
		if (--actor->firing_state_ticks <= 0 || !aimed || reference->state != _prop_halo2_perceived)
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

/* K prop_ref_tick_timers (actor_threat_assessment.cpp @retail 0x263670)
for each of the actor's props, first in K actor_refresh_sight_and_memory */
static void ai_actors_halo2_tick_reference_timers(
	struct actor_halo2 const *actor)
{
	long prop_ref_index;

	for (prop_ref_index = actor->first_prop_ref_index; prop_ref_index != NONE;)
	{
		struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);

		if (!reference)
			break;
		ai_props_halo2_tick_timers(prop_ref_index);
		prop_ref_index = reference->next_index;
	}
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
	ai_actors_halo2_tick_reference_timers(actor);
	if (actor->can_run_sight_check)
		ai_actors_halo2_refresh_sight(actor_index, check_interval_ticks);
	ai_props_halo2_refresh_memory(actor_index, &actor->head_position);
	ai_actors_halo2_choose_target(actor);
	ai_actors_halo2_update_threat(actor_index, actor);
	ai_movement_halo2_schedule_periodic_updates(actor_index);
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
	ai_actors_halo2_decide(actor_index, actor);
	switch (actor->slots[2].type)
	{
	case _behavior_halo2_ranged_attack:
	{
		struct actor_firing_position_state_halo2 *state =
			(struct actor_firing_position_state_halo2 *)actor->slots[2].local_variables;

		ai_actors_halo2_ranged_attack_tick(actor_index, actor, state);
		ai_actors_halo2_ranged_attack_control(actor_index, actor, state);
		break;
	}
	case _behavior_halo2_hold_position:
		ai_actors_halo2_hold_position_control(actor);
		break;
	case _behavior_halo2_take_cover:
	{
		struct actor_cover_state_halo2 *state = (struct actor_cover_state_halo2 *)actor->slots[2].local_variables;

		ai_actors_halo2_take_cover_tick(actor_index, actor, state);
		ai_actors_halo2_take_cover_control(actor, state);
		break;
	}
	case _behavior_halo2_target_search:
		if (actor->slots[3].type == _behavior_halo2_track_target)
			ai_actors_halo2_track_target_control(actor_index, actor,
				(struct actor_track_target_state_halo2 const *)actor->slots[3].local_variables);
		break;
	default:
		/* at rest (the default's child) asks for nothing: the gaze idles */
		break;
	}
	/* K: the path following, the movement, the gaze and the fire after the
	control */
	ai_movement_halo2_update_path_following(actor_index);
	ai_movement_halo2_update_movement(actor_index);
	ai_looking_halo2_update(actor_index);
	ai_actors_halo2_update_weapon_fire(actor_index, actor);
	ai_actors_halo2_apply_unit_controls(actor);
}

/* ---------- public code */

struct ai_observation_halo2 *ai_actors_halo2_observe(
	long prop_ref_index)
{
	struct ai_prop_reference_halo2 *reference = ai_prop_reference_halo2_get(prop_ref_index);
	struct ai_prop_halo2 *prop = reference ? ai_prop_halo2_get(reference->prop_index) : NULL;

	if (!prop || prop->object_index == NONE)
		return NULL;
	/* K prop_observation_get_from_ref: a tracked prop's is the actor's own,
	refreshed only while it is perceived (K prop_ref_update_tracking) */
	if (reference->tracking_index != NONE && ai_props_halo2_tracked_observation(prop_ref_index))
		return ai_props_halo2_tracked_observation(prop_ref_index);
	if (prop->observation.sample_ticks != ai_actors_halo2_game_time() || prop->observation.sample_ticks == 0)
		ai_actors_halo2_sample_object(prop->object_index, &prop->observation, reference->recent_event_type);
	return &prop->observation;
}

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
	/* K: the path location is found again when it can be */
	if (ai_path_halo2_actor_can_update_location(actor_index))
	{
		actor->path_location_sector_index = NONE;
		actor->has_cached_location = FALSE;
	}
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

/* K ai_event_actor_can_hear (ai_event_dispatch.cpp @retail 0x1fba10): an
awake actor other than the source, in a cluster the sound reaches (K
ai_event_get_audible_clusters @retail 0x1fb940: not blocked and under 40
units of path), that hears it at full view */
static boolean ai_actors_halo2_can_hear_event(
	long actor_index,
	long source_actor_index,
	short source_cluster,
	real_point3d const *point,
	short sound_type)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	short listener_cluster;

	if (!actor || actor_index == source_actor_index || !actor->is_awake)
		return FALSE;
	listener_cluster = actor->object_location.cluster_index;
	if (listener_cluster == NONE)
		return FALSE;
	if (source_cluster != NONE && (sound_halo2_cluster_pair_is_blocked(source_cluster, listener_cluster) ||
		sound_halo2_cluster_pair_distance_loaded(source_cluster, listener_cluster) >= AI_ACTORS_HALO2_MAXIMUM_SOUND_PATH))
		return FALSE;
	return ai_actors_halo2_rate_audibility(actor, point, source_cluster, sound_type, TRUE) >= _prop_halo2_detection_faint;
}

/* K ai_event_deliver_to_actor (@retail 0x1fbff0), the gunfire: the
shooter's reference heard well and its fired event for a second. (K's
actor_on_hearing_gunfire, the close approach's end, comes with the close
approach) */
static void ai_actors_halo2_hear_gunfire(
	long actor_index,
	long object_index)
{
	struct actor_halo2 *actor = actor_halo2_get(actor_index);
	struct squad_halo2 *squad = actor->squad_index != NONE ? squad_halo2_get(actor->squad_index) : NULL;
	struct unit_halo2 *unit = unit_halo2_get(object_index);
	struct ai_prop_reference_halo2 *reference;
	long prop_ref_index;

	if (!actor->is_awake || (squad && (squad->flags & AI_ACTORS_HALO2_SQUAD_DEAF_FLAG)))
		return;
	prop_ref_index = ai_actors_halo2_find_reference(actor, object_index);
	/* (ours, without the clump: K's clump holds a prop for each unit near
	it; a hostile shooter's is made here) */
	if (prop_ref_index == NONE && unit)
	{
		short team;

		if (ai_actors_halo2_unit_is_enemy(actor, object_index, &team))
			prop_ref_index = ai_actors_halo2_create_reference(actor_index, object_index, team);
	}
	if (prop_ref_index == NONE)
		return;
	reference = ai_prop_reference_halo2_get(prop_ref_index);
	reference->detection_level = _prop_halo2_detection_high;
	if (reference->recent_event_type == NONE || reference->recent_event_type <= _ai_actors_halo2_prop_event_fired)
	{
		reference->recent_event_type = _ai_actors_halo2_prop_event_fired;
		reference->event_remaining_ticks = ai_actors_halo2_ticks_per_second();
	}
}

/* K ai_event_dispatch (@retail 0x1fbe00) in its nearby-all mode with the
hearing test, for gunfire: every awake actor near the source that hears
it. (Ours without the clumps: K tests each clump's center against the
stimulus radius plus the clump's outer radius; here each actor's place) */
static void ai_actors_halo2_dispatch_gunfire(
	long source_actor_index,
	long source_object_index,
	short sound_type)
{
	struct data_halo2_array *actors = main_halo2_storage.actors;
	real_point3d position;
	short cluster = ai_actors_halo2_object_cluster(source_object_index);
	long index;

	if (!actors || !actors->valid)
		return;
	object_halo2_world_position(source_object_index, &position);
	for (index = data_halo2_next_index(actors, NONE); index != NONE; index = data_halo2_next_index(actors, index))
	{
		struct actor_halo2 *actor = actor_halo2_get(index);
		real_vector3d delta;

		if (!actor || !actor->is_awake)
			continue;
		ai_actors_halo2_vector_between(&position, &actor->position, &delta);
		if (ai_actors_halo2_dot(&delta, &delta) >= (AI_ACTORS_HALO2_STIMULUS_RADIUS + AI_ACTORS_HALO2_CLUMP_OUTER_RADIUS) *
			(AI_ACTORS_HALO2_STIMULUS_RADIUS + AI_ACTORS_HALO2_CLUMP_OUTER_RADIUS))
			continue;
		if (ai_actors_halo2_can_hear_event(index, source_actor_index, cluster, &position, sound_type))
			ai_actors_halo2_hear_gunfire(index, source_object_index);
	}
}

void ai_actors_halo2_report_weapon_noise(
	long unit_index,
	long priority,
	long loudness)
{
	struct ai_globals_halo2 *globals = ai_actors_halo2_globals();
	struct object_halo2_header *header;
	struct unit_halo2 *source;
	long current_time = ai_actors_halo2_game_time();

	if (!globals || !globals->active || unit_index == NONE || loudness <= 0)
		return;
	header = object_halo2_header_get(unit_index);
	source = unit_halo2_get(unit_index);
	if (!header || !source || !(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK))
		return;
	/* the same or a lower priority waits more than a second */
	if (priority <= source->last_noise_priority && current_time <= source->last_noise_time + ai_actors_halo2_ticks_per_second())
		return;
	source->last_noise_time = current_time;
	source->last_noise_priority = (short)priority;
	if (priority != _ai_actors_halo2_stimulus_gunfire)
		return; /* (the other stimuli come with their events) */
	if (header->type == _object_halo2_vehicle)
	{
		long rider_index;

		for (rider_index = source->object.first_child_index; rider_index != NONE;
			rider_index = object_halo2_get(rider_index)->next_sibling_index)
		{
			struct object_halo2_header *rider_header = object_halo2_header_get(rider_index);
			struct unit_halo2 *rider = unit_halo2_get(rider_index);

			if (rider_header && rider_header->type == _object_halo2_biped && rider)
				ai_actors_halo2_dispatch_gunfire(rider->actor_index, rider_index, (short)loudness);
		}
	}
	else if (header->type == _object_halo2_biped)
		ai_actors_halo2_dispatch_gunfire(source->actor_index, unit_index, (short)loudness);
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
		/* K actor_can_update (actor_lifecycle.cpp): a new tick's search */
		actor->has_attempted_path_search = FALSE;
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
		struct object_halo2_header const *target_header;
		struct unit_halo2 *unit;
		long weapon_index;
		short loaded, unloaded;
		struct ai_prop_view_halo2 *view;
		char line[600];

		if (!actor || !actor->is_awake)
			continue;
		reference = ai_prop_reference_halo2_get(actor->current_target_prop_ref_index);
		view = reference ? ai_props_halo2_view(actor->current_target_prop_ref_index) : NULL;
		target_header = reference ? object_halo2_header_get(reference->object_index) : NULL;
		unit = actor->unit_index != NONE ? unit_halo2_get(actor->unit_index) : NULL;
		weapon_index = unit ? unit_halo2_current_weapon(actor->unit_index) : NONE;
		loaded = unloaded = -1;
		if (weapon_index != NONE)
			weapon_halo2_rounds(weapon_index, 0, &loaded, &unloaded);
		snprintf(line, sizeof(line), "%ld actor %ld squad %ld team %d behavior %d/%d/%d target %ld %d alert %d fire %d "
			"at %.3f %.3f %.3f weapon %ld rounds %d %d vitality %g %g goal %d claim %d %d route %d to %.3f %.3f %.3f kind %d look %.3f %.3f %.3f facing %.3f %.3f "
			"threat %d search %d %d level3 %d\n",
			game_time, index,
			actor->squad_index == NONE ? -1L : (actor->squad_index & 0xFFFF), actor->team, actor->slots[0].type,
			actor->slots[1].type, actor->slots[2].type, reference ? (reference->object_index & 0xFFFF) : -1L,
			reference ? reference->state : -1, actor->alert_state, actor->firing_state, actor->position.x,
			actor->position.y, actor->position.z, weapon_index == NONE ? -1L : (weapon_index & 0xFFFF), loaded, unloaded,
			unit ? unit->object.body_vitality : 0.0f, unit ? unit->object.shield_vitality : 0.0f, actor->goal_type,
			actor->claimed_firing_position.block_or_type, actor->claimed_firing_position.entry_index, actor->route_status,
			actor->destination.point.x, actor->destination.point.y, actor->destination.point.z,
			target_header ? (int)target_header->type : -1, actor->look_direction.i, actor->look_direction.j,
			actor->look_direction.k, actor->forward.i, actor->forward.j, view ? view->threat_level : -1,
			view ? view->is_search_complete : -1, view ? view->has_search_failed : -1, actor->slots[3].type);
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
