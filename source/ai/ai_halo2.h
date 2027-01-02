/*
AI_HALO2.H

Halo 2's AI (kind 3, beside Halo 1's source/ai, which is untouched): the
AI's records in the game state (its globals, the campaign players' AI
records, the actors, props and their references, the squads and squad
groups), its row of the subsystem table (main_halo2.c), the tick (K
ai_run_tick) and the pieces the rest of the engine calls: the squads' spawns
(ai_squads_halo2.c), the actors' updates (ai_actors_halo2.c) and the
encounter trace. docs/halo2-engine.md "The AI" says what is Kirk's and what
waits.

Kirk's notice (K/src/ai/README.md):
	An actor makes decisions. It controls a unit (a character's body or a
	vehicle) or leads a swarm of creatures. Nearby actors on one team form
	a clump and share knowledge. A prop is the clump's record of an object
	or swarm. Each actor's reference to the prop records how much that
	actor has noticed.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/include/ai/actor_datum.h
(s_actor_view), K/include/ai/squads/squads.h (s_squad_datum,
s_squad_group_datum), K/include/ai/props.h (s_ai_prop, s_prop_ref,
s_actor_object_observation), K/include/main/globals.h (s_ai_globals,
s_ai_player), K/include/ai/behaviors/actor_behavior_slots.h (s_slot,
s_behavior_request, s_joint_invitation), K/include/ai/ai_team_sides.h;
K/src/ai/ai.cpp, ai_tick.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __AI_HALO2_H
#define __AI_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "cseries.h"
#include "math/real_math.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

/* ---------- constants */

enum
{
	/* K ai.cpp, actor_datum.h, squads.h, props.h */
	AI_HALO2_MAXIMUM_ACTORS = 0x100,
	AI_HALO2_MAXIMUM_SQUADS = 335,
	AI_HALO2_MAXIMUM_SQUAD_GROUPS = 100,
	AI_HALO2_MAXIMUM_PROPS = 0x100,
	AI_HALO2_MAXIMUM_PROP_REFERENCES = 0x400,
	AI_HALO2_MAXIMUM_TRACKINGS = 0x64,
	AI_HALO2_PLAYER_COUNT = 2, /* the Xbox's campaign players (K k_original_ai_player_slot_count) */
	AI_HALO2_SLOT_STACK_DEPTH = 4,
	AI_HALO2_SLOT_LOCAL_BYTES = 0x34,
	AI_HALO2_JOINT_INVITATION_COUNT = 4,
	AI_HALO2_SLOT_REQUEST_COUNT = 3,
	AI_HALO2_CHILD_TIMER_COUNT = 14,
	AI_HALO2_TRACKED_PROP_LIMIT = 8,
	AI_HALO2_FIRING_POSITION_HISTORY_COUNT = 4,
	AI_HALO2_ACTOR_PATH_STEP_COUNT = 4, /* K k_actor_path_step_count */
	AI_HALO2_SQUAD_TARGET_AREA_COUNT = 10,
	AI_HALO2_BEHAVIOR_TYPE_WORDS = 5, /* K s_squad_datum::enabled_types, 0x84-0x98 */
	AI_HALO2_CHARACTER_TYPE_COUNT = 20,

	/* the records' sizes */
	AI_HALO2_GLOBALS_SIZE = 0x374,
	AI_HALO2_PLAYER_SIZE = 0x1C,
	AI_HALO2_ACTOR_SIZE = 0x888,
	AI_HALO2_SQUAD_SIZE = 0x98,
	AI_HALO2_SQUAD_GROUP_SIZE = 0x38,
	AI_HALO2_PROP_SIZE = 0xC4,
	AI_HALO2_PROP_REFERENCE_SIZE = 0x3C,
	AI_HALO2_TRACKING_SIZE = 0x124,
	AI_HALO2_CLUMP_SIZE = 0x50,
	AI_HALO2_MAXIMUM_CLUMPS = 20, /* K ai.cpp's "clump" pool */
	AI_HALO2_CLUMP_PROP_LIMIT = 50, /* K k_clump_prop_limit (props.h) */
	AI_HALO2_OBJECT_CAPACITY = 0x800, /* K k_object_capacity */

	/* K actor_path_movement.h: goal_type and route_status */
	_actor_halo2_goal_none = 0,
	_actor_halo2_goal_hold_position,
	_actor_halo2_goal_point,
	_actor_halo2_goal_direct_point,
	_actor_halo2_goal_firing_position,
	_actor_halo2_goal_direct_firing_position,
	_actor_halo2_goal_perch,
	_actor_halo2_goal_prop,
	_actor_halo2_route_none = 0,
	_actor_halo2_route_following,
	_actor_halo2_route_arrived,
	_actor_halo2_route_failed,
	_actor_halo2_route_incomplete,

	/* K ai_team_sides.h */
	_ai_halo2_team_default = 0,
	_ai_halo2_team_player = 1,
	_ai_halo2_team_human = 2,
	_ai_halo2_team_covenant = 3,
	_ai_halo2_team_flood = 4,
	_ai_halo2_team_sentinel = 5,
	_ai_halo2_team_heretic = 6,
	_ai_halo2_team_prophet = 7,

	/* K actor_datum.h: s_actor_view::activity_mode */
	_actor_halo2_activity_inactive = 0,
	_actor_halo2_activity_low,
	_actor_halo2_activity_default_stance,
	_actor_halo2_activity_intermediate,
	_actor_halo2_activity_alert,
	_actor_halo2_activity_retreat,

	/* s_actor_view::alert_state */
	_actor_halo2_alert_inactive = 0,
	_actor_halo2_alert_baseline = 1,
	_actor_halo2_alert_combat = 7, /* K k_actor_combat_alertness */

	/* s_actor_view::firing_state */
	_actor_halo2_firing_idle = 0,
	_actor_halo2_firing_initial_delay,
	_actor_halo2_firing_burst,
	_actor_halo2_firing_burst_delay,
	_actor_halo2_firing_primary_only,

	/* s_actor_view::target_type */
	_actor_halo2_target_none = 0,
	_actor_halo2_target_prop,
	_actor_halo2_target_point,

	/* the direction types (K _actor_direction_) */
	_actor_halo2_direction_path = 0,
	_actor_halo2_direction_prop,
	_actor_halo2_direction_target,
	_actor_halo2_direction_point,
	_actor_halo2_direction_vector,
	_actor_halo2_direction_hazard,
	_actor_halo2_direction_object,

	/* K props.h: s_prop_ref::type */
	_prop_halo2_none = 0,
	_prop_halo2_enemy = 1,
	_prop_halo2_ally = 2,
	_prop_halo2_projectile = 3,
	_prop_halo2_vehicle_without_actor = 4,
	_prop_halo2_body_timing = 5,
	_prop_halo2_enemy_body = 6,
	_prop_halo2_ally_body = 7,
	_prop_halo2_immediate_notice = 8,
	PROP_HALO2_TYPE_COUNT,
	/* K props.h: the shared priorities */
	_prop_halo2_no_priority = 0,
	_prop_halo2_default_priority = 1,
	_prop_halo2_high_priority = 3,
	/* K g_ai_prop_types_table's modes (props.h, actor_props.cpp) */
	_prop_halo2_share_immediately = 0,
	_prop_halo2_share_on_notice,
	_prop_halo2_individual_notice,
	_prop_halo2_shared_observation = 0,
	_prop_halo2_observation_each_tick,
	_prop_halo2_private_observation,
	_prop_halo2_optional_tracking = 0,
	_prop_halo2_track_by_priority = 2,
	/* K e_clump_phase, e_clump_side_losses (ai_clumps.h) */
	_ai_clump_halo2_idle = 0,
	_ai_clump_halo2_postcombat,
	_ai_clump_halo2_alert,
	_ai_clump_halo2_combat,
	AI_CLUMP_HALO2_STATE_COUNT,
	_ai_clump_halo2_moderate_losses = 0,
	_ai_clump_halo2_light_losses,
	_ai_clump_halo2_heavy_losses,
	/* K ai_team_sides.h */
	AI_HALO2_PLAYER_TEAM = 1,
	_ai_halo2_side_player = 0,
	_ai_halo2_side_other,
	/* s_prop_ref::state */
	_prop_halo2_unnoticed = 0,
	_prop_halo2_perceived,
	_prop_halo2_just_lost,
	_prop_halo2_remembered,
	_prop_halo2_being_reacquired,
	/* the detection levels */
	_prop_halo2_detection_none = 0,
	_prop_halo2_detection_faint,
	_prop_halo2_detection_clear,
	_prop_halo2_detection_high,
	/* K e_perception_visibility: a blocked view */
	_prop_halo2_perception_blocked = 4,
	/* K e_search_mode, e_search_finish_reason (props.h) */
	_prop_halo2_search_last_known_position = 0,
	_prop_halo2_search_investigation_point,
	_prop_halo2_search_finish_silently = 0,
	_prop_halo2_search_timeout,
	_prop_halo2_search_exhausted,
	_prop_halo2_search_unreachable,
	/* K e_prop_threat_level (actor_threat_assessment.h) */
	_prop_halo2_threat_none = 0,
	_prop_halo2_threat_dead,
	_prop_halo2_threat_search_complete,
	_prop_halo2_threat_position_checked,
	_prop_halo2_threat_remembered,
	_prop_halo2_threat_recently_seen,
	_prop_halo2_threat_perceived,
	_prop_halo2_threat_nearby,
	_prop_halo2_threat_facing,
	_prop_halo2_threat_off_axis_fire,
	_prop_halo2_threat_aimed_fire,
	_prop_halo2_threat_point_blank,
	_prop_halo2_threat_recent_hit,
	/* K's facing categories (prop_classify_facing) */
	_prop_halo2_facing_directly = 0,
	_prop_halo2_facing_closely,
	_prop_halo2_facing_toward,
	_prop_halo2_facing_sideways,
	_prop_halo2_facing_away,

	/* K actor_behavior.h: the behavior types this engine runs (the rest
	wait, docs/halo2-engine.md) */
	_behavior_halo2_top = 0x1,
	_behavior_halo2_at_rest = 0x2,
	_behavior_halo2_hold_position = 0x5,
	_behavior_halo2_combat = 0xE,
	_behavior_halo2_ranged_attack = 0xF,
	_behavior_halo2_infantry_grenade = 0x13,
	_behavior_halo2_target_search = 0x22,
	_behavior_halo2_track_target = 0x24,
	_behavior_halo2_after_search = 0x27,
	_behavior_halo2_cover_group = 0x2A,
	_behavior_halo2_take_cover = 0x2B,
	_behavior_halo2_cover_pressure = 0x30,
	_behavior_halo2_cover_proximity = 0x33,
	_behavior_halo2_cover_unreachable = 0x34,
	_behavior_halo2_cover_outmatched = 0x35,
	_behavior_halo2_default = 0x68, /* K _behavior_default */
	/* s_slot::state */
	_slot_halo2_running = 0,
	_slot_halo2_stopped,
	_slot_halo2_failed,

	/* K squads.h: s_squad_datum::flags */
	_squad_halo2_orders_initialized_bit = 2,
	_squad_halo2_saw_player_bit = 3,
	_squad_halo2_in_combat_bit = 4,
	_squad_halo2_own_order_bit = 6,
	_squad_halo2_active_bit = 7,
	_squad_halo2_update_statistics_bit = 8,
	_squad_halo2_always_active_bit = 9,

	/* K ai_script_commands.h: an AI index's kind in its top two bits */
	_ai_index_halo2_squad = 0,
	_ai_index_halo2_squad_group,
	_ai_index_halo2_actor,
	_ai_index_halo2_starting_location,
	AI_INDEX_HALO2_TYPE_SHIFT = 30,
	AI_INDEX_HALO2_VALUE_MASK = 0xFFFF,
	AI_INDEX_HALO2_LOCATION_SQUAD_MASK = 0x3FFF,
};

/* K k_ai_index_none: starting location 999 of squad 999 */
#define AI_INDEX_HALO2_NONE ((long)0xC3E703E7UL)

/* ---------- structures */

/* K s_location (object_queries.h): a leaf and its cluster */
struct ai_location_halo2
{
	long leaf_index;
	short cluster_index;
	short bsp_index;
};

/* K s_actor_point_entry (path_point_positions.h): one step of an actor's
route */
struct actor_path_entry_halo2
{
	short type; /* NONE for walking and flight, else the link's type */
	short unused_step_value;
	long sector_index; /* NONE for a flight step */
	short link_index;
	unsigned char unknown0a[2];
	struct path_node_position_halo2 point;
};
HALO2_CHECK_SIZE(struct actor_path_entry_halo2, 0x1C);

/* K s_actor_firing_position_state (actor_firing_position_selection.h): the
ranged attack's local variables in its slot */
struct actor_firing_position_state_halo2
{
	short position_change_ticks; /* five seconds when the position changes; nothing reads it */
	short dialogue_delay_ticks;
	short movement_goal_reset_ticks;
	unsigned char has_failed_search;
	unsigned char needs_new_position;
	unsigned char is_inside_minimum_range;
	unsigned char suppresses_crouch;
	unsigned char has_cover_goal;
	unsigned char was_pose_requested;
	struct path_node_position_halo2 point;
	real_vector3d cover_facing;
	signed char cover_pose_type;
	unsigned char unknown29[3];
};
HALO2_CHECK_OFFSET(struct actor_firing_position_state_halo2, point, 0xC);
HALO2_CHECK_OFFSET(struct actor_firing_position_state_halo2, cover_pose_type, 0x28);
HALO2_CHECK_SIZE(struct actor_firing_position_state_halo2, 0x2C);

/* K s_hold_position_state (actor_behavior_hold_position.h): hold
position's local variables in its slot. Combat can supply the search
settings (has_custom_settings); reference is the saved claim to try when
the search finds no path */
struct actor_hold_position_state_halo2
{
	unsigned char needs_new_position;
	unsigned char has_custom_settings;
	short preferred_position_flags;
	short position_mode; /* K _hold_position_swarm_mode 1, _default_mode 3 */
	unsigned char ends_on_arrival;
	unsigned char unknown07;
	struct ai_reference_halo2 reference;
	unsigned char unknown0c[AI_HALO2_SLOT_LOCAL_BYTES - 0xC];
};
HALO2_CHECK_OFFSET(struct actor_hold_position_state_halo2, preferred_position_flags, 0x2);
HALO2_CHECK_OFFSET(struct actor_hold_position_state_halo2, ends_on_arrival, 0x6);
HALO2_CHECK_OFFSET(struct actor_hold_position_state_halo2, reference, 0x8);
HALO2_CHECK_SIZE(struct actor_hold_position_state_halo2, AI_HALO2_SLOT_LOCAL_BYTES);

/* K s_target_search_slot (actor_behavior.h), after the slot's header: the
search group's timers */
struct actor_target_search_state_halo2
{
	unsigned char unused_search_flag;
	unsigned char unknown0d;
	short duration_ticks;
	short callout_delay_ticks; /* from the start, NONE without a sighting */
	unsigned char unknown12[2];
	long start_time;
	long prop_ref_index;
	unsigned char unknown1c[AI_HALO2_SLOT_LOCAL_BYTES - 0x10];
};
HALO2_CHECK_OFFSET(struct actor_target_search_state_halo2, start_time, 0x8);
HALO2_CHECK_OFFSET(struct actor_target_search_state_halo2, prop_ref_index, 0xC);
HALO2_CHECK_SIZE(struct actor_target_search_state_halo2, AI_HALO2_SLOT_LOCAL_BYTES);

/* K s_target_tracking_state (actor_behavior_track_target.cpp) */
struct actor_track_target_state_halo2
{
	unsigned char is_finished;
	unsigned char unused_tracking_flag;
	unsigned char unused_before_tracking_value[6];
	short unused_tracking_value;
	short remaining_ticks;
	short duration_ticks;
	unsigned char unused_slot_tail[AI_HALO2_SLOT_LOCAL_BYTES - 0xE];
};
HALO2_CHECK_OFFSET(struct actor_track_target_state_halo2, remaining_ticks, 0xA);
HALO2_CHECK_SIZE(struct actor_track_target_state_halo2, AI_HALO2_SLOT_LOCAL_BYTES);

/* K s_actor_cover_state (actor_behavior_take_cover.h): taking cover's
state, which K's peek shares */
struct actor_cover_state_halo2
{
	unsigned char is_initialized;
	unsigned char needs_position;
	short remaining_ticks;
	unsigned char is_in_cover;
	unsigned char unknown05;
	unsigned char is_ready_to_leave;
	unsigned char has_facing;
	real_vector3d facing;
	short dialogue_delay_ticks;
	short exposure_grace_ticks;
	unsigned char waits_indefinitely;
	unsigned char has_pose;
	unsigned char unknown1a[2];
	struct path_node_position_halo2 point;
	signed char pose_type; /* K e_cover_side */
	unsigned char should_keep_pose;
	unsigned char was_pose_accepted;
	unsigned char has_requested_reload;
	unsigned char unknown30[AI_HALO2_SLOT_LOCAL_BYTES - 0x30];
};
HALO2_CHECK_OFFSET(struct actor_cover_state_halo2, is_in_cover, 0x4);
HALO2_CHECK_OFFSET(struct actor_cover_state_halo2, point, 0x1C);
HALO2_CHECK_OFFSET(struct actor_cover_state_halo2, pose_type, 0x2C);
HALO2_CHECK_SIZE(struct actor_cover_state_halo2, AI_HALO2_SLOT_LOCAL_BYTES);

/* K s_cover_group_slot (actor_behavior_cover_triggers.cpp) after the
slot's header */
struct actor_cover_group_state_halo2
{
	unsigned char has_entered_cover_group;
	unsigned char is_ready_to_regroup;
	unsigned char unknown02[AI_HALO2_SLOT_LOCAL_BYTES - 0x2];
};
HALO2_CHECK_SIZE(struct actor_cover_group_state_halo2, AI_HALO2_SLOT_LOCAL_BYTES);

/* K s_slot: one level of the actor's behavior stack */
struct actor_slot_halo2
{
	short type; /* _behavior_halo2_*, or NONE */
	short state; /* _slot_halo2_* */
	short child_index;
	unsigned char unknown6[2];
	long time; /* the tick it began, NONE if never used */
	unsigned char local_variables[AI_HALO2_SLOT_LOCAL_BYTES];
};

/* K s_joint_invitation */
struct actor_joint_invitation_halo2
{
	short type;
	short participant_index;
	long joint_index;
	long expiration_time;
};

/* K s_behavior_request */
struct actor_behavior_request_halo2
{
	short type;
	short insertion_mode;
	short group_type;
	short reference_behavior_type;
	short remaining_ticks;
	short priority;
};

/* K s_actor_direction_specification (actor_aim_and_gaze.cpp): a direction
type (_actor_halo2_direction_*) and its index, point or vector. The actor's
aim, gaze, override and idle directions are laid out this way from their
type fields */
struct ai_direction_halo2
{
	short type;
	short unused;
	union
	{
		long index;
		real_point3d point;
		real_vector3d vector;
	} target;
};
HALO2_CHECK_SIZE(struct ai_direction_halo2, 0x10);

/* K s_actor_view: one entry of the actors' array. The fields this engine
names are Kirk's at his offsets; the others keep their place as bytes */
struct actor_halo2
{
	short salt;
	unsigned char unknown002[2];
	short behavior_class;
	unsigned char can_update;
	unsigned char is_swarm;
	unsigned char needs_reactivation;
	unsigned char is_awake;
	unsigned char is_unassigned;
	unsigned char unassigned_actor_flag;
	unsigned char is_cleanup_eligible;
	unsigned char pending_deletion;
	unsigned char unknown00e[2];
	long deactivation_time;
	long last_active_cluster_time;
	long unit_index;
	long swarm_index;
	long next_actor_index; /* the next in the squad or the unassigned list */
	short team;
	unsigned char unknown026[2];
	long return_squad_index;
	short reassignment_ticks;
	unsigned char unknown02e[2];
	long squad_index;
	long intended_squad_index;
	long starting_location_name;
	unsigned char is_awaiting_squad;
	unsigned char unknown03d;
	short bsp_index;
	unsigned char can_update_path;
	unsigned char unknown041;
	short path_update_ticks;
	unsigned char is_tracking_update_due;
	unsigned char unknown045;
	short tracking_update_ticks;
	unsigned char can_run_sight_check;
	unsigned char unknown049[3];
	long creation_time;
	short sight_check_threshold;
	unsigned char unknown052[2];
	long character_index;
	long first_prop_ref_index;
	long tracked_prop_ref_indices[AI_HALO2_TRACKED_PROP_LIMIT]; /* K's tracking slots (actor_select_tracked_props) */
	long clump_index;
	long next_clump_actor_index;
	short activity_mode; /* _actor_halo2_activity_* */
	short alert_state;
	long alert_decay_ticks;
	unsigned char has_reached_combat_alertness;
	unsigned char unknown08d[3];
	struct actor_slot_halo2 slots[AI_HALO2_SLOT_STACK_DEPTH];
	short deepest_slot_index;
	unsigned char unknown192[2];
	struct actor_joint_invitation_halo2 joint_invitations[AI_HALO2_JOINT_INVITATION_COUNT];
	struct actor_behavior_request_halo2 behavior_requests[AI_HALO2_SLOT_REQUEST_COUNT];
	long times[AI_HALO2_CHILD_TIMER_COUNT];
	unsigned char searching_flag; /* K is_searching */
	unsigned char can_share_sightings;
	unsigned char is_retreat_blocked;
	unsigned char is_close_approach_enabled;
	unsigned char avoids_vehicles;
	unsigned char is_pursuing_aggressively;
	unsigned char has_handled_pursuit_action;
	unsigned char reached_firing_position_flag;
	unsigned char blind_flag;
	unsigned char flying;
	unsigned char deployable_weapon_flag;
	unsigned char unknown22b;
	real_point3d head_position;
	real_point3d position;
	real_vector3d object_forward;
	struct ai_location_halo2 object_location;
	real_vector3d velocity;
	unsigned char is_airborne;
	unsigned char is_submerged;
	unsigned char is_driver;
	unsigned char is_passenger;
	unsigned char is_gunner;
	unsigned char in_boarding_seat;
	unsigned char unknown26a[2];
	long vehicle_index;
	short steering_mode;
	unsigned char unknown272[2];
	long weapon_holder_index;
	unsigned char has_cached_location;
	unsigned char unknown279[3];
	struct path_node_position_halo2 path_location_point;
	long path_location_sector_index;
	real_vector3d forward;
	real_vector3d aim_direction;
	real_vector3d look_direction;
	real_vector3d look_left;
	real_vector3d look_upward;
	real combat_strength;
	real body_vitality;
	real shield_vitality;
	real recent_body_damage;
	real recent_shield_damage;
	unsigned char has_cached_player_weight;
	unsigned char unknown2e1[3];
	real cached_player_weight;
	long last_vehicle_index;
	short last_seat_index;
	short vehicle_memory_ticks;
	unsigned char was_vehicle_overturned;
	unsigned char unknown2f1;
	short seat_reentry_delay_ticks;
	short vehicle_exit_delay_ticks;
	unsigned char unknown2f6[2];
	long vehicle_crouch_start_time;
	long last_casualty_time;
	long transition_object_index;
	short transition_memory_ticks;
	short combat_inactivity_ticks;
	long last_damage_callout_time;
	unsigned char watched_by_player;
	unsigned char unknown30d;
	short player_gaze_ticks;
	short watching_player_index;
	unsigned char unknown312[2];
	unsigned long postcombat_regroup_flags;
	real damage_since_taunt;
	short attention_player_slot;
	short player_attention_ticks;
	short player_attention_loss_ticks;
	unsigned char unknown322[2];
	signed char hostile_prop_count;
	signed char detected_hostile_count;
	signed char close_ally_count;
	signed char nearby_ally_count;
	short threat_level;
	unsigned char unknown32a[2];
	long highest_threat_prop_ref_index;
	unsigned char unknown330[8];
	long current_target_prop_ref_index; /* NONE without a target */
	long target_marker;
	unsigned char has_checked_target_marker;
	unsigned char unknown341[3];
	long threat_prop_ref_index;
	long sight_blocker_index;
	unsigned char threat_detection_flags[4];
	long lost_contact_ticks;
	unsigned char reduces_target_bonus;
	unsigned char unknown355[0x358 - 0x355];
	unsigned char hazard_bytes[0x3D4 - 0x358]; /* the hazard and the surprise (K 0x358-0x3d4) */
	real felt_threat;
	real smoothed_threat;
	unsigned char firing_line_flags[4];
	short firing_line_crouch_ticks;
	short firing_line_pause_ticks;
	unsigned char can_cross_broken_surfaces[4];
	long last_vehicle_charge_time;
	unsigned char unknown3ec[4];
	unsigned char can_reuse_firing_position;
	unsigned char has_evaded;
	unsigned char uses_search_areas;
	unsigned char unknown3f3;
	long dynamic_firing_points_index;
	long dynamic_firing_set_owner_index;
	short dynamic_firing_set_failed_update_ticks;
	short position_history_index;
	unsigned char firing_position_history[AI_HALO2_FIRING_POSITION_HISTORY_COUNT][6]; /* K s_reference_entry */
	struct ai_reference_halo2 claimed_firing_position;
	/* each behavior tick clears from here to goal_type (K actor_run_behavior_tick) */
	short aiming_mode;
	unsigned char unknown41e[2];
	short aiming_direction_type;
	unsigned char unknown422[2];
	real_point3d aiming_target; /* K u_actor_target: a point, a vector or an index */
	short looking_mode;
	unsigned char unknown432[2];
	short looking_direction_type;
	unsigned char unknown436[2];
	real_point3d looking_target;
	short unused_look_parameter;
	unsigned char unknown446[2];
	unsigned char unused_retreat_flag;
	unsigned char should_crouch_at_rest;
	unsigned char should_crouch_while_moving;
	unsigned char animation_mode_flags[2];
	unsigned char requests_precise_facing;
	unsigned char unknown44e[2];
	unsigned long requested_animation_mode;
	short axis_override;
	unsigned char has_direct_movement;
	unsigned char unknown457;
	real_vector3d direct_movement_vector;
	unsigned char movement_request_bytes[0x478 - 0x464]; /* jumps (K 0x464-0x478) */
	unsigned char ignores_obstacles;
	unsigned char unknown479[3];
	real turn_scale;
	unsigned char should_stop_moving;
	unsigned char should_weave;
	unsigned char can_flight_boost;
	unsigned char uses_half_throttle;
	unsigned char allows_idle_animation;
	unsigned char allows_moving_idle_animation;
	unsigned char unknown486[2];
	unsigned char wants_to_fire;
	unsigned char firing_override_flags[3];
	unsigned char has_point_target;
	unsigned char unknown48d[3];
	real_point3d requested_target_point;
	short target_binding_index;
	unsigned char unknown49e[2];
	unsigned char ignores_visibility;
	unsigned char wants_weapon_lowered;
	unsigned char wants_weapon_raised;
	unsigned char unknown4a3;
	unsigned char swarm_order_bytes[0x4AC - 0x4A4];
	/* the movement goal survives the clear */
	short goal_type; /* K _goal_ (actor_path_movement.h); 0 none */
	unsigned char can_pass_through;
	unsigned char unknown4af;
	real pass_through_speed;
	real speed_scale;
	struct path_node_position_halo2 goal_target;
	long goal_sector_index;
	real arrival_radius_override;
	real prop_radius;
	unsigned char has_pass_direction;
	unsigned char has_facing_override;
	unsigned char unknown4d6[2];
	real_vector3d goal_facing;
	long target_object_index;
	unsigned char is_cover_goal;
	unsigned char unknown4e9[3];
	struct path_node_position_halo2 destination;
	long destination_sector_index;
	real destination_radius;
	short route_status;
	unsigned char has_attempted_path_search;
	unsigned char unknown507;
	short path_failure_count;
	unsigned char unknown50a[2];
	/* the route: its end, where it starts, and up to four steps */
	unsigned char has_valid_path;
	unsigned char unknown50d[3];
	struct path_node_position_halo2 path_destination;
	long path_destination_sector_index;
	real path_destination_gap;
	struct path_node_position_halo2 path_start;
	unsigned char is_path_complete;
	signed char path_count;
	signed char path_index;
	unsigned char unknown53b;
	struct actor_path_entry_halo2 path[AI_HALO2_ACTOR_PATH_STEP_COUNT];
	long blocking_object_index;
	short obstacle_action;
	unsigned char is_goal_obstructed[2];
	short path_exclusion_mask;
	short saved_link_count;
	unsigned char saved_link_targets[0x5D0 - 0x5B8];
	unsigned char moving_flag;
	unsigned char movement_aiming_valid;
	unsigned char reached_waypoint_flag;
	unsigned char is_steering_blocked;
	unsigned char is_crouching;
	unsigned char unknown5d5;
	short movement_axis;
	unsigned char stuck_flag;
	unsigned char unknown5d9;
	short stuck_ticks;
	real_point3d stuck_reference_position;
	short isolated_search_count;
	unsigned char unknown5ea[2];
	real_vector3d path_direction;
	real_vector3d movement_aiming_direction;
	unsigned char turning_in_place_flag;
	unsigned char movement_override_flag;
	unsigned char movement_override_data[0x61E - 0x606];
	short movement_pause_ticks;
	short fire_inhibit_ticks;
	unsigned char has_jump_velocity;
	unsigned char unknown623;
	real jump_bytes[4];
	long perch_expiration_time;
	struct path_node_position_halo2 perch_target;
	real_vector3d perch_normal;
	unsigned char vehicle_turn[0x684 - 0x654]; /* flying and driving (K 0x654-0x684) */
	short override_priority;
	short override_ticks;
	short override_direction_type;
	unsigned char unknown68a[2];
	long override_target_index;
	unsigned char override_vector_tail[8];
	long idle_aiming_timer;
	long idle_looking_timer;
	short idle_aiming_direction_type;
	unsigned char unknown6a2[2];
	long idle_aiming_target_index;
	unsigned char idle_aiming_vector_tail[8];
	short idle_looking_direction_type;
	unsigned char unknown6b2[2];
	long idle_looking_target_index;
	unsigned char idle_looking_vector_tail[8];
	unsigned char can_play_idle_animation;
	unsigned char unknown6c1[3];
	long idle_animation_timer;
	long pending_animation;
	unsigned char requires_facing_alignment;
	unsigned char unknown6cd;
	short dialogue_animation_ticks;
	unsigned char is_weapon_lowered;
	unsigned char can_turn_freely;
	unsigned char requires_precise_facing;
	unsigned char unknown6d3;
	real_vector3d reference_facing;
	real_vector3d aiming_direction;
	real_vector3d looking_direction;
	unsigned char aiming;
	unsigned char unknown6f9;
	short weave_ticks;
	short weapon_flags;
	short firing_state; /* _actor_halo2_firing_* */
	short firing_state_ticks;
	short firing_delay_ticks;
	short shot_delay;
	short blocked_ticks;
	unsigned char special_cooldown_bytes[2];
	short remaining_vehicle_charge_attempts;
	unsigned char special_fire_flags[4];
	real firing_pattern_blend;
	unsigned char moved_during_burst_flag;
	unsigned char unknown715[3];
	long burst_start_time;
	real burst_distance;
	short short_impact_count;
	short target_type; /* _actor_halo2_target_* */
	long target_prop_ref_index;
	unsigned char point_target_tail[0xC];
	long target_ticks;
	unsigned char target_tracking_data[0x758 - 0x738];
	real_vector3d combat_direction;
	real aim_distance;
	unsigned char burst_aim_data[0x79C - 0x768];
	real_point3d aim_point;
	unsigned char ballistic_arc_flag;
	unsigned char unknown7a9[3];
	real projectile_speed;
	real_vector3d launch_direction;
	real projectile_error;
	real outgoing_damage_scale;
	short grenade_attempt_ticks;
	unsigned char uses_high_throw_arc;
	unsigned char unknown7c7;
	long last_throw_time;
	unsigned char tracks_target_flag;
	unsigned char unknown7cd[3];
	struct path_node_position_halo2 planned_destination;
	long grenade_target_prop_ref_index;
	long grenade_target_vehicle_index;
	real_vector3d throw_direction;
	real throw_speed;
	long last_jump_attempt_time;
	long animation_mode;
	long unused_control_value;
	unsigned char unknown804[8];
	short output_aiming_mode;
	unsigned char unknown80e[2];
	unsigned long unit_action_requests; /* the unit's buttons: crouch 0, jump 1, triggers 16 and 17 */
	real_vector3d movement; /* the throttle */
	real primary_weapon_trigger;
	real offhand_weapon_trigger;
	real_vector3d output_facing;
	real_vector3d output_aiming;
	real_vector3d output_looking;
	real_point3d output_point;
	long first_command_script_index;
	long active_command_script_index;
	unsigned char unknown860[4];
	unsigned char order[0x24]; /* K s_cs_state */
};
HALO2_CHECK_SIZE(struct actor_slot_halo2, 0x40);
HALO2_CHECK_OFFSET(struct actor_halo2, behavior_class, 0x4);
HALO2_CHECK_OFFSET(struct actor_halo2, is_awake, 0x9);
HALO2_CHECK_OFFSET(struct actor_halo2, pending_deletion, 0xD);
HALO2_CHECK_OFFSET(struct actor_halo2, unit_index, 0x18);
HALO2_CHECK_OFFSET(struct actor_halo2, team, 0x24);
HALO2_CHECK_OFFSET(struct actor_halo2, squad_index, 0x30);
HALO2_CHECK_OFFSET(struct actor_halo2, bsp_index, 0x3E);
HALO2_CHECK_OFFSET(struct actor_halo2, can_run_sight_check, 0x48);
HALO2_CHECK_OFFSET(struct actor_halo2, character_index, 0x54);
HALO2_CHECK_OFFSET(struct actor_halo2, first_prop_ref_index, 0x58);
HALO2_CHECK_OFFSET(struct actor_halo2, clump_index, 0x7C);
HALO2_CHECK_OFFSET(struct actor_halo2, activity_mode, 0x84);
HALO2_CHECK_OFFSET(struct actor_halo2, alert_state, 0x86);
HALO2_CHECK_OFFSET(struct actor_halo2, slots, 0x90);
HALO2_CHECK_OFFSET(struct actor_halo2, deepest_slot_index, 0x190);
HALO2_CHECK_OFFSET(struct actor_halo2, joint_invitations, 0x194);
HALO2_CHECK_OFFSET(struct actor_halo2, behavior_requests, 0x1C4);
HALO2_CHECK_OFFSET(struct actor_halo2, times, 0x1E8);
HALO2_CHECK_OFFSET(struct actor_halo2, blind_flag, 0x228);
HALO2_CHECK_OFFSET(struct actor_halo2, head_position, 0x22C);
HALO2_CHECK_OFFSET(struct actor_halo2, position, 0x238);
HALO2_CHECK_OFFSET(struct actor_halo2, object_location, 0x250);
HALO2_CHECK_OFFSET(struct actor_halo2, vehicle_index, 0x26C);
HALO2_CHECK_OFFSET(struct actor_halo2, weapon_holder_index, 0x274);
HALO2_CHECK_OFFSET(struct actor_halo2, path_location_sector_index, 0x28C);
HALO2_CHECK_OFFSET(struct actor_halo2, forward, 0x290);
HALO2_CHECK_OFFSET(struct actor_halo2, look_left, 0x2B4);
HALO2_CHECK_OFFSET(struct actor_halo2, combat_strength, 0x2CC);
HALO2_CHECK_OFFSET(struct actor_halo2, last_vehicle_index, 0x2E8);
HALO2_CHECK_OFFSET(struct actor_halo2, vehicle_crouch_start_time, 0x2F8);
HALO2_CHECK_OFFSET(struct actor_halo2, damage_since_taunt, 0x318);
HALO2_CHECK_OFFSET(struct actor_halo2, hostile_prop_count, 0x324);
HALO2_CHECK_OFFSET(struct actor_halo2, threat_level, 0x328);
HALO2_CHECK_OFFSET(struct actor_halo2, current_target_prop_ref_index, 0x338);
HALO2_CHECK_OFFSET(struct actor_halo2, lost_contact_ticks, 0x350);
HALO2_CHECK_OFFSET(struct actor_halo2, felt_threat, 0x3D4);
HALO2_CHECK_OFFSET(struct actor_halo2, last_vehicle_charge_time, 0x3E8);
HALO2_CHECK_OFFSET(struct actor_halo2, can_reuse_firing_position, 0x3F0);
HALO2_CHECK_OFFSET(struct actor_halo2, dynamic_firing_points_index, 0x3F4);
HALO2_CHECK_OFFSET(struct actor_halo2, firing_position_history, 0x400);
HALO2_CHECK_OFFSET(struct actor_halo2, claimed_firing_position, 0x418);
HALO2_CHECK_OFFSET(struct actor_halo2, aiming_mode, 0x41C);
HALO2_CHECK_OFFSET(struct actor_halo2, unused_look_parameter, 0x444);
HALO2_CHECK_OFFSET(struct actor_halo2, requested_animation_mode, 0x450);
HALO2_CHECK_OFFSET(struct actor_halo2, axis_override, 0x454);
HALO2_CHECK_OFFSET(struct actor_halo2, wants_to_fire, 0x488);
HALO2_CHECK_OFFSET(struct actor_halo2, target_binding_index, 0x49C);
HALO2_CHECK_OFFSET(struct actor_halo2, goal_type, 0x4AC);
HALO2_CHECK_OFFSET(struct actor_halo2, goal_target, 0x4B8);
HALO2_CHECK_OFFSET(struct actor_halo2, goal_facing, 0x4D8);
HALO2_CHECK_OFFSET(struct actor_halo2, destination, 0x4EC);
HALO2_CHECK_OFFSET(struct actor_halo2, destination_radius, 0x500);
HALO2_CHECK_OFFSET(struct actor_halo2, has_attempted_path_search, 0x506);
HALO2_CHECK_OFFSET(struct actor_halo2, has_valid_path, 0x50C);
HALO2_CHECK_OFFSET(struct actor_halo2, path_failure_count, 0x508);
HALO2_CHECK_OFFSET(struct actor_halo2, path_destination, 0x510);
HALO2_CHECK_OFFSET(struct actor_halo2, path_start, 0x528);
HALO2_CHECK_OFFSET(struct actor_halo2, is_path_complete, 0x538);
HALO2_CHECK_OFFSET(struct actor_halo2, path_count, 0x539);
HALO2_CHECK_OFFSET(struct actor_halo2, path, 0x53C);
HALO2_CHECK_OFFSET(struct actor_halo2, should_stop_moving, 0x480);
HALO2_CHECK_OFFSET(struct actor_halo2, uses_half_throttle, 0x483);
HALO2_CHECK_OFFSET(struct actor_halo2, blocking_object_index, 0x5AC);
HALO2_CHECK_OFFSET(struct actor_halo2, path_exclusion_mask, 0x5B4);
HALO2_CHECK_OFFSET(struct actor_halo2, moving_flag, 0x5D0);
HALO2_CHECK_OFFSET(struct actor_halo2, stuck_ticks, 0x5DA);
HALO2_CHECK_OFFSET(struct actor_halo2, path_direction, 0x5EC);
HALO2_CHECK_OFFSET(struct actor_halo2, turning_in_place_flag, 0x604);
HALO2_CHECK_OFFSET(struct actor_halo2, movement_pause_ticks, 0x61E);
HALO2_CHECK_OFFSET(struct actor_halo2, perch_expiration_time, 0x634);
HALO2_CHECK_OFFSET(struct actor_halo2, vehicle_turn, 0x654);
HALO2_CHECK_OFFSET(struct actor_halo2, override_priority, 0x684);
HALO2_CHECK_OFFSET(struct actor_halo2, idle_aiming_direction_type, 0x6A0);
HALO2_CHECK_OFFSET(struct actor_halo2, idle_looking_target_index, 0x6B4);
HALO2_CHECK_OFFSET(struct actor_halo2, idle_animation_timer, 0x6C4);
HALO2_CHECK_OFFSET(struct actor_halo2, is_weapon_lowered, 0x6D0);
HALO2_CHECK_OFFSET(struct actor_halo2, reference_facing, 0x6D4);
HALO2_CHECK_OFFSET(struct actor_halo2, aiming, 0x6F8);
HALO2_CHECK_OFFSET(struct actor_halo2, firing_state, 0x6FE);
HALO2_CHECK_OFFSET(struct actor_halo2, firing_pattern_blend, 0x710);
HALO2_CHECK_OFFSET(struct actor_halo2, burst_start_time, 0x718);
HALO2_CHECK_OFFSET(struct actor_halo2, target_type, 0x722);
HALO2_CHECK_OFFSET(struct actor_halo2, target_prop_ref_index, 0x724);
HALO2_CHECK_OFFSET(struct actor_halo2, target_ticks, 0x734);
HALO2_CHECK_OFFSET(struct actor_halo2, combat_direction, 0x758);
HALO2_CHECK_OFFSET(struct actor_halo2, aim_point, 0x79C);
HALO2_CHECK_OFFSET(struct actor_halo2, projectile_speed, 0x7AC);
HALO2_CHECK_OFFSET(struct actor_halo2, grenade_attempt_ticks, 0x7C4);
HALO2_CHECK_OFFSET(struct actor_halo2, last_throw_time, 0x7C8);
HALO2_CHECK_OFFSET(struct actor_halo2, planned_destination, 0x7D0);
HALO2_CHECK_OFFSET(struct actor_halo2, throw_speed, 0x7F4);
HALO2_CHECK_OFFSET(struct actor_halo2, animation_mode, 0x7FC);
HALO2_CHECK_OFFSET(struct actor_halo2, output_aiming_mode, 0x80C);
HALO2_CHECK_OFFSET(struct actor_halo2, unit_action_requests, 0x810);
HALO2_CHECK_OFFSET(struct actor_halo2, primary_weapon_trigger, 0x820);
HALO2_CHECK_OFFSET(struct actor_halo2, output_facing, 0x828);
HALO2_CHECK_OFFSET(struct actor_halo2, output_point, 0x84C);
HALO2_CHECK_OFFSET(struct actor_halo2, first_command_script_index, 0x858);
HALO2_CHECK_OFFSET(struct actor_halo2, order, 0x864);
HALO2_CHECK_SIZE(struct actor_halo2, AI_HALO2_ACTOR_SIZE);

/* K s_squad_datum: a squad's members, order and counts */
struct squad_halo2
{
	short salt;
	unsigned short flags; /* bit 0 blind, 1 deaf, then _squad_halo2_*_bit */
	real substitution_balance;
	short actor_count;
	short unit_count;
	short swarm_creature_count;
	unsigned char unknown0e[2];
	real average_vitality;
	unsigned char unknown14[2];
	short combatant_count;
	real_point3d position; /* the sum of its actors' positions times unit_count */
	short spawn_count;
	signed char maximum_alertness;
	unsigned char unknown27;
	short suspension_delay_ticks;
	short order_index;
	long order_start_time;
	signed char target_area_count;
	unsigned char unknown31;
	struct ai_reference_halo2 target_areas[AI_HALO2_SQUAD_TARGET_AREA_COUNT];
	unsigned char unknown5a[2];
	long target_area_update_time;
	unsigned char uses_alternate_areas;
	unsigned char unknown61;
	short pending_order_index;
	short order_delay_ticks;
	short dialogue_type;
	long first_actor_index;
	long parent_group_index;
	long first_vehicle_index;
	short next_squad_index;
	signed char team;
	unsigned char unknown77;
	long activation_time;
	short inactive_ticks;
	short bsp_index;
	long target_object_index;
	unsigned long enabled_types[AI_HALO2_BEHAVIOR_TYPE_WORDS];
};
HALO2_CHECK_OFFSET(struct squad_halo2, actor_count, 0x8);
HALO2_CHECK_OFFSET(struct squad_halo2, position, 0x18);
HALO2_CHECK_OFFSET(struct squad_halo2, spawn_count, 0x24);
HALO2_CHECK_OFFSET(struct squad_halo2, order_index, 0x2A);
HALO2_CHECK_OFFSET(struct squad_halo2, target_areas, 0x32);
HALO2_CHECK_OFFSET(struct squad_halo2, target_area_update_time, 0x5C);
HALO2_CHECK_OFFSET(struct squad_halo2, first_actor_index, 0x68);
HALO2_CHECK_OFFSET(struct squad_halo2, next_squad_index, 0x74);
HALO2_CHECK_OFFSET(struct squad_halo2, team, 0x76);
HALO2_CHECK_OFFSET(struct squad_halo2, activation_time, 0x78);
HALO2_CHECK_OFFSET(struct squad_halo2, bsp_index, 0x7E);
HALO2_CHECK_OFFSET(struct squad_halo2, enabled_types, 0x84);
HALO2_CHECK_SIZE(struct squad_halo2, AI_HALO2_SQUAD_SIZE);

/* K s_squad_group_datum */
struct squad_group_halo2
{
	short salt;
	unsigned char unknown02[2];
	long first_child_index;
	long first_squad_index;
	long next_sibling_index;
	long parent_index;
	short order_index;
	unsigned char has_own_order;
	unsigned char unknown17;
	long order_start_time;
	short pending_order_index;
	short order_delay_ticks;
	short dialogue_type;
	unsigned char active;
	unsigned char orders_initialized;
	short unit_count;
	short actor_count;
	unsigned char in_combat;
	unsigned char unknown29;
	short initial_count;
	short combatant_count;
	unsigned char unknown2e[2];
	real average_vitality;
	short maximum_alertness;
	unsigned char unknown36[2];
};
HALO2_CHECK_OFFSET(struct squad_group_halo2, order_index, 0x14);
HALO2_CHECK_OFFSET(struct squad_group_halo2, active, 0x22);
HALO2_CHECK_OFFSET(struct squad_group_halo2, unit_count, 0x24);
HALO2_CHECK_OFFSET(struct squad_group_halo2, average_vitality, 0x30);
HALO2_CHECK_SIZE(struct squad_group_halo2, AI_HALO2_SQUAD_GROUP_SIZE);

/* K s_actor_object_observation: a snapshot of an object */
struct ai_observation_halo2
{
	long sample_ticks;
	real_point3d position;
	real_point3d torso_marker_point;
	real_vector3d velocity;
	struct ai_location_halo2 location;
	real_point3d sight_point;
	long vehicle_index;
	long excluded_object_index;
	long sector_index;
	struct path_node_position_halo2 path_position;
	unsigned char is_path_location_valid;
	unsigned char unknown59[3];
	short depleted_body_ticks;
	unsigned char has_depleted_body;
	unsigned char has_just_died;
	unsigned char is_below_combat_stance;
	unsigned char is_engaged_in_combat;
	unsigned char has_combat_behavior;
	unsigned char has_fired_recently;
	unsigned char is_flying;
	unsigned char is_vehicle_gunner;
	unsigned char drives_collision_hazard;
	unsigned char has_target_priority_bonus;
	unsigned char has_perception_update;
	unsigned char is_submerged;
	unsigned char unknown6a[2];
};
HALO2_CHECK_OFFSET(struct ai_observation_halo2, location, 0x28);
HALO2_CHECK_OFFSET(struct ai_observation_halo2, sight_point, 0x30);
HALO2_CHECK_OFFSET(struct ai_observation_halo2, path_position, 0x48);
HALO2_CHECK_OFFSET(struct ai_observation_halo2, has_depleted_body, 0x5E);
HALO2_CHECK_OFFSET(struct ai_observation_halo2, has_fired_recently, 0x63);
HALO2_CHECK_SIZE(struct ai_observation_halo2, 0x6C);

/* K s_prop_tracking_view (props.h): what one actor keeps of a prop it
tracks, its sightings, memory and search */
struct ai_prop_view_halo2
{
	short threat_level; /* K e_prop_threat_level, _prop_halo2_threat_* */
	short auditory_detection_level;
	short event_detection_level;
	short visibility;
	short visible_ticks;
	unsigned char unknown0a[2];
	long last_detection_time;
	long last_seen_time;
	long first_seen_time;
	struct path_node_position_halo2 last_seen_position;
	short attacker_age_ticks;
	unsigned char is_recent_attacker;
	unsigned char unknown2b;
	real_vector3d direction_to_object;
	signed char distance_category;
	signed char facing_category;
	signed char speed_category;
	unsigned char approach_category;
	real target_score;
	real interest;
	unsigned char unknown44[8];
	unsigned char has_search_failed;
	unsigned char unknown4d[3];
	long unreachable_time;
	real enemy_attention;
	real weighted_damage_from_prop;
	real unused_tracking_value;
	real strength_advantage;
	unsigned char is_approaching;
	unsigned char unknown65;
	short approach_ticks;
	unsigned char is_joint_search_complete;
	unsigned char is_search_complete;
	unsigned char unknown6a[2];
	unsigned char needs_search_restart;
	unsigned char needs_joint_search_restart;
	unsigned char unknown6e[2];
	short search_mode; /* _prop_halo2_search_* */
	short investigation_cluster_index;
	long investigation_sector_index;
	struct path_node_position_halo2 investigation_destination;
	unsigned char is_last_position_checked;
	unsigned char unknown89;
	short last_position_detection;
	short last_position_visibility;
	short memory_remaining_ticks;
	short position_check_ticks;
	unsigned char unknown92[2];
	real_vector3d search_direction;
	short lost_sight_grace_ticks;
	unsigned char has_remembered_position;
	unsigned char unknowna3;
	real_point3d remembered_position;
	long contact_lost_time;
};
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, last_seen_position, 0x18);
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, attacker_age_ticks, 0x28);
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, direction_to_object, 0x2C);
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, target_score, 0x3C);
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, enemy_attention, 0x54);
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, investigation_cluster_index, 0x72);
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, investigation_destination, 0x78);
HALO2_CHECK_OFFSET(struct ai_prop_view_halo2, search_direction, 0x94);
HALO2_CHECK_SIZE(struct ai_prop_view_halo2, 0xB4);

/* K s_prop_tracking: one of the 100 tracking records, an actor's own
observation of a prop and its view */
struct ai_prop_tracking_halo2
{
	short salt;
	unsigned char unknown02[2];
	struct ai_observation_halo2 observation;
	struct ai_prop_view_halo2 view;
};
HALO2_CHECK_OFFSET(struct ai_prop_tracking_halo2, observation, 0x4);
HALO2_CHECK_OFFSET(struct ai_prop_tracking_halo2, view, 0x70);
HALO2_CHECK_SIZE(struct ai_prop_tracking_halo2, AI_HALO2_TRACKING_SIZE);

/* K s_ai_prop: a clump's shared record of one object (ai_clumps_halo2.c) */
struct ai_prop_halo2
{
	short salt;
	short type;
	short awareness_state;
	unsigned char unknown06[2];
	long object_index;
	short shared_priority;
	unsigned char unknown0e[2];
	long priority_override_end_time;
	long next_index;
	long first_ref_index;
	long actor_index; /* the actor controlling the object, or NONE */
	short team;
	unsigned char is_swarm;
	unsigned char is_hostile;
	unsigned char has_been_friendly;
	unsigned char is_player_controlled;
	unsigned char is_ignored;
	unsigned char unknown27;
	real damage_from_clump;
	real damage_to_clump;
	unsigned char was_enemy_seen;
	unsigned char was_gaze_acknowledged;
	unsigned char was_search_start_announced;
	unsigned char was_report_announced;
	unsigned char was_search_outcome_announced;
	unsigned char was_attacker_callout_requested;
	unsigned char is_body_claimed;
	unsigned char unknown37;
	long last_attack_callout_time;
	unsigned char is_allegiance_announcement_pending;
	unsigned char unknown3d;
	struct ai_reference_halo2 history[5];
	signed char history_index;
	signed char history_count;
	struct ai_reference_halo2 current_area;
	struct ai_observation_halo2 observation;
};
HALO2_CHECK_OFFSET(struct ai_prop_halo2, object_index, 0x8);
HALO2_CHECK_OFFSET(struct ai_prop_halo2, first_ref_index, 0x18);
HALO2_CHECK_OFFSET(struct ai_prop_halo2, team, 0x20);
HALO2_CHECK_OFFSET(struct ai_prop_halo2, damage_from_clump, 0x28);
HALO2_CHECK_OFFSET(struct ai_prop_halo2, last_attack_callout_time, 0x38);
HALO2_CHECK_OFFSET(struct ai_prop_halo2, observation, 0x58);
HALO2_CHECK_SIZE(struct ai_prop_halo2, AI_HALO2_PROP_SIZE);

/* K s_prop_type_entry: how a prop type is noticed, observed and tracked
(g_ai_prop_types_table, actor_props.cpp) */
struct ai_prop_type_halo2
{
	short type;
	short sight_priority_increment;
	short awareness_sharing_mode;
	short observation_mode;
	short tracking_mode;
};

/* K s_clump (ai_clumps.h): nearby actors of a team, who share their props
(ai_clumps_halo2.c) */
struct ai_clump_halo2
{
	short salt;
	unsigned char unknown02[2];
	real_point3d center;
	short member_count;
	short team;
	long first_prop; /* the head in the props, or NONE */
	long first_actor_index; /* the head in the actors, or NONE */
	unsigned char active;
	unsigned char unknown1d;
	short update_wait_count;
	long active_time;
	short minimum_prop_priority;
	short state; /* _ai_clump_halo2_idle ... */
	long state_time;
	real prop_priority_range;
	unsigned char has_seen_enemy;
	unsigned char unknown31[3];
	long last_enemy_sighting_time;
	long last_player_contact_time;
	unsigned char has_marked_actors;
	unsigned char unknown3d;
	short casualty_count;
	long last_grenade_throw_time;
	unsigned char unknown44[8];
	long last_provocation_time;
};
HALO2_CHECK_OFFSET(struct ai_clump_halo2, member_count, 0x10);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, team, 0x12);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, first_actor_index, 0x18);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, active, 0x1C);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, update_wait_count, 0x1E);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, state, 0x26);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, prop_priority_range, 0x2C);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, has_seen_enemy, 0x30);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, last_enemy_sighting_time, 0x34);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, last_player_contact_time, 0x38);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, has_marked_actors, 0x3C);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, casualty_count, 0x3E);
HALO2_CHECK_OFFSET(struct ai_clump_halo2, last_provocation_time, 0x4C);
HALO2_CHECK_SIZE(struct ai_clump_halo2, AI_HALO2_CLUMP_SIZE);

/* K s_prop_ref: one actor's reference to a prop */
struct ai_prop_reference_halo2
{
	short salt;
	unsigned char unknown02[2];
	long actor_index;
	long prop_index;
	short sight_check_priority;
	short remembered_checks; /* (ours, in K's unused bytes) the checks since it was last seen or heard */
	real notice_progress; /* reaching 1 notices */
	long tracking_index;
	short type; /* _prop_halo2_enemy, _ally ... */
	short tracking_priority;
	short recent_event_type;
	short event_remaining_ticks;
	long object_index;
	short state; /* _prop_halo2_unnoticed ... */
	signed char detection_level;
	signed char visual_detection_level;
	real distance;
	long next_index;
	long previous_index;
	long next_for_prop;
	long previous_for_prop;
};
HALO2_CHECK_OFFSET(struct ai_prop_reference_halo2, notice_progress, 0x10);
HALO2_CHECK_OFFSET(struct ai_prop_reference_halo2, type, 0x18);
HALO2_CHECK_OFFSET(struct ai_prop_reference_halo2, object_index, 0x20);
HALO2_CHECK_OFFSET(struct ai_prop_reference_halo2, state, 0x24);
HALO2_CHECK_OFFSET(struct ai_prop_reference_halo2, distance, 0x28);
HALO2_CHECK_OFFSET(struct ai_prop_reference_halo2, previous_for_prop, 0x38);
HALO2_CHECK_SIZE(struct ai_prop_reference_halo2, AI_HALO2_PROP_REFERENCE_SIZE);

/* K s_ai_globals: the AI's state in the saved game */
struct ai_globals_halo2
{
	unsigned char enabled;
	unsigned char active;
	unsigned char was_enabled;
	unsigned char searched_firing_positions;
	unsigned char unused_update_flag;
	unsigned char unknown05;
	short path_wait_threshold;
	short longest_path_wait;
	unsigned char path_update_used;
	unsigned char unknown0b;
	short tracking_wait_threshold;
	short longest_tracking_wait;
	unsigned char tracking_update_used;
	unsigned char unknown11[3];
	long first_unassigned_actor_index;
	long maximum_clump_wait_count;
	real substitution_balance;
	unsigned char vocalizations_enabled;
	unsigned char unknown21;
	short vocalization_silence_ticks;
	long unused_index_pairs[6]; /* K s_ai_index_pair a, b, c: NONE at map start */
	short projectile_history_head;
	short projectile_history_tail;
	unsigned char projectile_history_events[32 * 0x18];
	unsigned char grenades_enabled;
	unsigned char unit_list_storage[0x364 - 0x341];
	long last_spawn_selection;
	short sight_check_cursor;
	short awake_actor_count;
	long last_player_shot_time;
	long next_prop_reclaim_time;
};
HALO2_CHECK_OFFSET(struct ai_globals_halo2, first_unassigned_actor_index, 0x14);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, maximum_clump_wait_count, 0x18);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, vocalization_silence_ticks, 0x22);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, projectile_history_head, 0x3C);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, projectile_history_events, 0x40);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, grenades_enabled, 0x340);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, last_spawn_selection, 0x364);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, sight_check_cursor, 0x368);
HALO2_CHECK_OFFSET(struct ai_globals_halo2, awake_actor_count, 0x36A);
HALO2_CHECK_SIZE(struct ai_globals_halo2, AI_HALO2_GLOBALS_SIZE);

/* K s_ai_player: a campaign player's AI record */
struct ai_player_halo2
{
	long player_index; /* NONE in an unused slot */
	long reserved_vehicle_index;
	short reserved_seat_index;
	short seat_reservation_ticks;
	long last_shot_time;
	long last_nonhostile_seat_hit_time;
	long last_nonhostile_seat_hit_parent_index;
	unsigned char previous_airborne_ticks;
	unsigned char overturn_line_requested;
	unsigned char unknown1a[2];
};
HALO2_CHECK_SIZE(struct ai_player_halo2, AI_HALO2_PLAYER_SIZE);

/* (ours) what the AI did that another system waits for, for the log */
struct ai_halo2_statistics
{
	long squads_spawned;
	long actors_created;
	long actors_failed; /* no unit, no cluster, or no room */
	long vehicles_waiting; /* vehicle spawns: vehicles come with S5's vehicles */
	long swarms_waiting;
	long weapons_given;
	long weapons_waiting; /* loadouts that wait on the weapons */
	long sight_checks;
	long sight_traces;
	long notices;
	long shots_requested;
	long decisions;
	long behavior_changes;
	long ranged_attack_refusals;
	long firing_positions_claimed; /* claims of a position (not NONE) */
	long paths_planned;
	long path_failures;
	long path_searches; /* K path_search_run calls, and how many reached the goal */
	long path_searches_found;
	long path_search_nodes; /* the nodes they opened */
	long path_routes; /* routes finalized, and their steps */
	long path_route_steps;
	long path_routes_incomplete;
	long cover_edge_checks; /* candidates marked for cover traced toward the target */
	long cover_edges_found; /* candidates with a usable cover corner (K firing_position_score_cover_edges) */
	long cover_triggers[4]; /* the combat triggers that sent an actor to cover: pressure, outmatched, unreachable, proximity */
	long cover_groups_started;
	long takes_cover_started;
	long cover_searches; /* K actor_find_and_enter_cover */
	long cover_positions_claimed;
	long cover_reached; /* is_in_cover set on arrival */
	long cover_left; /* ready to leave: the time out and the shields back */
	long cover_exposed; /* a new position sought from cover (K actor_cover_is_exposed) */
	long cover_moves_refused; /* K actor_behavior_cover_move said no: no position found or none claimed */
	long routes_replanned; /* incomplete routes planned again (K actor_update_path_following) */
	long routes_end_before_replan; /* incomplete routes whose last step came first (K actor_path_advance) */
	long routes_replanned_arrived; /* a replanned way's end: arrival, a new goal, its actor gone, or still going */
	long routes_replanned_new_goal;
	long routes_replanned_actor_gone;
	long routes_pending_new_goal; /* an incomplete route given up before its replan */
	long routes_pending_actor_gone;
	long routes_open;
	long ranged_attacks_started; /* the combat's children started (K's chooser) */
	long hold_positions_started;
	long combat_children_ended; /* a running child's evaluate gave NONE */
	long trackings_allocated; /* K prop_tracking_allocate, and the props remembered (K actor_remember_prop) */
	long props_remembered;
	long target_searches_started; /* K's search group, its tracking child, and the searches finished */
	long track_targets_started;
	long searches_finished;
	long after_searches_started;
	long clumps_created; /* K clump_create, clump_release_group */
	long clumps_released;
	long clump_regroups; /* K clump_regroup_all, and the slices' prop updates */
	long clump_updates;
	long clump_merges; /* K clump_merge_knowledge */
	long clump_props_shared; /* K clump_share_object_with_members, clump_release_prop */
	long clump_props_released;
	long clump_references_created;
	long clump_enemy_sightings; /* K clump_record_enemy_sighting's first sightings */
	long clump_state_changes[4]; /* entries into idle, postcombat, alert and combat */
	long tracking_selections; /* K actor_select_tracked_props */
	/* the grenades (ai_grenades_halo2.c) */
	long grenades_given; /* K actor_initialize_unit_loadout's grenades */
	long grenade_trigger_rolls; /* K actor_behavior_infantry_grenade_trigger's draws */
	long grenade_plans; /* K actor_plan_grenade_throw */
	long grenade_friends_near;
	long grenade_trajectories_failed;
	long grenade_paths_blocked;
	long grenade_path_traces;
	long grenade_friendly_fire_blocks;
	long grenade_throws_planned; /* K actor_prepare_grenade_throw's saves */
	long grenade_throws_requested; /* accepted by the unit */
	long grenade_releases; /* K actor_get_grenade_launch_velocity */
};

/* ---------- prototypes/AI_HALO2.C */

/* the records are main_halo2_storage's (main_halo2.h): ai_globals,
ai_players, actors, props, prop_refs, squads, squad_groups ... */

/* the row (main_halo2.c, "ai_allocate_game_state"): K ai_allocate_game_state
(@retail 0x1c7790), K ai_reset_map_state (@retail 0x1c79e0), K
ai_dispose_from_old_map (@retail 0x1c7b20) */
void ai_halo2_allocate_game_state(void);
void ai_halo2_map_begin(void);
void ai_halo2_map_end(void);

/* K ai_run_tick (@retail 0x1c83c0) */
void ai_halo2_run_tick(void);

/* the records, by their index with its salt (NULL if free) */
struct actor_halo2 *actor_halo2_get(long actor_index);
struct squad_halo2 *squad_halo2_get(long squad_index);
struct ai_prop_reference_halo2 *ai_prop_reference_halo2_get(long prop_ref_index);
struct ai_prop_halo2 *ai_prop_halo2_get(long prop_index);

/* K actor_create (@retail 0x1dfb90) */
long actor_halo2_create(long character_index);
/* K actor_release_and_unlink, the parts that exist */
void actor_halo2_release(long actor_index);

/* the character's first nonempty block up its parents (K
character_general_settings_get and the others), or NULL */
void *character_halo2_block(long character_index, long block_offset, long element_size, long index);
struct character_general_halo2 *character_halo2_general_settings(long character_index);

/* the statistics, and the AI's state in the log ("halo2 ai:" lines) */
struct ai_halo2_statistics *ai_halo2_statistics(void);
void ai_halo2_log_state(void (*log_line)(char const *format, ...));

/* ---------- prototypes/AI_VEHICLE_EVENTS_HALO2.C */

/* K ai_player_vehicle_exited (@retail 0x1bbcc0) and ai_actor_vehicle_exited
(@retail 0x1bba70) */
void ai_halo2_player_vehicle_exited(long player_index, long vehicle_index, long seat_index);
void ai_halo2_actor_vehicle_exited(long actor_index, long vehicle_index, long seat_index);

/* ---------- prototypes/AI_SQUADS_HALO2.C */

/* K squad_load_scenario_definitions (@retail 0x200b30) */
void ai_squads_halo2_load_scenario(void);
/* K squad_spawn_on_map_start (@retail 0x200d80) */
void ai_squads_halo2_spawn_on_map_start(void);
/* K squad_spawn (@retail 0x201520) */
void ai_squads_halo2_spawn(short actor_count, long squad_index, short location_index, boolean collect_garbage);
/* K squad_add_actor (@retail 0x203d70) and squad_remove_actor */
void ai_squads_halo2_add_actor(long actor_index, short squad_index, boolean keep_team);
void ai_squads_halo2_remove_actor(long actor_index);
/* K actor_add_to_unassigned_list / actor_remove_from_unassigned_list */
void ai_squads_halo2_add_unassigned(long actor_index);
void ai_squads_halo2_remove_unassigned(long actor_index);
/* K squad_update_all (@retail), the parts that exist */
void ai_squads_halo2_update_all(void);
/* K ai_spawn_selection (ai_script_commands.cpp @retail 0x273480) */
void ai_squads_halo2_spawn_selection(long ai_index);
/* (ours) HALO_H2_ENGINE_AI_PLACE: squads by name, "name[:team],...";
how many were placed */
long ai_squads_halo2_place_from_text(char const *text);
/* ---------- prototypes/AI_SCRIPTS_HALO2.C */

/* K ai_create_team_alliance: the alliance the scripts' ai_allegiance makes
(with the player's team: incidents and their decay by difficulty) */
void ai_scripts_halo2_create_team_alliance(short team_a, short team_b);

/* (ours) HALO_H2_ENGINE_AI_SQUADS=1: the scenario's squads in the log */
void ai_squads_halo2_describe(void (*log_line)(char const *format, ...));
/* the squad and group definitions (NULL out of range) */
struct squad_definition_halo2 *ai_squads_halo2_definition(long squad_index);
/* K squad_get_order_definition (squad_management.cpp @retail) and K
actor_find_style (actor_styles.cpp @retail 0x272a00), or NULL */
struct scenario_order_halo2 *ai_squads_halo2_order(struct squad_halo2 const *squad);
struct ai_style_halo2 *ai_squads_halo2_actor_style(long actor_index);
/* K actor_get_character_crouch_settings (character_tag_accessors.cpp
@retail 0x1e4be0): the style's entry, or NULL */
unsigned long const *ai_squads_halo2_crouch_settings(long actor_index);

/* ---------- prototypes/AI_FIRING_POSITIONS_HALO2.C */

/* K ai_reset_map_state's hash_table_initialize (fixed_hash_table.cpp
@retail 0x13e210) of the owners' table, after its header is written (K
fixed_hash_table_allocate @retail 0x13e1a0) */
void ai_firing_positions_halo2_initialize(void);
/* K firing_position_resolve_reference (@retail 0x262b40): the position, or
NULL */
struct firing_position_halo2 *ai_firing_positions_halo2_resolve(struct ai_reference_halo2 reference);
/* K actor_claim_firing_position (@retail 0x2628f0) and
actor_remember_firing_position (@retail 0x262800) */
void ai_firing_positions_halo2_claim(long actor_index, struct ai_reference_halo2 reference);
void ai_firing_positions_halo2_remember(long actor_index, struct ai_reference_halo2 reference, boolean is_marked);
/* K squad_has_firing_position (@retail 0x262590) */
boolean ai_firing_positions_halo2_squad_has(long actor_index, struct ai_reference_halo2 reference, boolean exclude_default_areas);
/* K actor_choose_firing_position (actor_firing_position_selection.cpp
@retail 0x1af160) */
boolean ai_firing_positions_halo2_choose(long actor_index, struct actor_firing_position_state_halo2 *state);
/* K actor_behavior_ranged_attack_move (actor_firing_position_update.cpp
@retail 0x1af810) */
boolean ai_firing_positions_halo2_ranged_attack_move(long actor_index, struct actor_firing_position_state_halo2 *state);
/* K actor_lookup_engagement_limits (actor_behavior_combat.cpp @retail
0x1af530) */
boolean ai_firing_positions_halo2_engagement_limits(long actor_index, real *minimum_range, real *maximum_range);
/* K actor_behavior_hold_position_move (actor_behavior_hold_position.cpp
@retail 0x1b1f70) */
boolean ai_firing_positions_halo2_hold_position_move(long actor_index, struct actor_hold_position_state_halo2 *state);
/* the history's four references emptied (K actor_behavior_combat_start
and firing_position_select_best_candidate) */
void ai_firing_positions_halo2_clear_history(long actor_index);
/* (ours) the searches so far, for the log and the tests */
long ai_firing_positions_halo2_search_count(void);
/* K actor_predict_aim_origin (actor_unit_management.cpp @retail 0x1e3b00):
where a unit would aim from standing at reference (mode 1: standing, 2:
crouching, K aim_origin_modes.h); other objects give their bounds center */
void ai_firing_positions_halo2_actor_predict_aim_origin(long object_index, short mode, real_point3d const *reference,
	real_point3d *position);

/* K squad_has_nearby_firing_position (firing_position_search.cpp @retail
0x2601f0): a squad position strictly inside the radius of the point (a
positive path distance also needs a shorter route from it) */
/* K actor_find_and_enter_cover (actor_behavior_take_cover.cpp @retail
0x1acb50) with K actor_move_to_cover_position (@retail 0x1ac9e0) */
boolean ai_firing_positions_halo2_find_cover(long actor_index, struct actor_cover_state_halo2 *state);
/* K firing_position_is_suitable (firing_position_search.cpp @retail
0x2613d0) for the claimed position with the cover request, as K
actor_behavior_cover_move asks on the way */
boolean ai_firing_positions_halo2_claimed_cover_is_suitable(long actor_index);
boolean ai_firing_positions_halo2_squad_has_nearby(long actor_index, struct path_node_position_halo2 const *point,
	long sector_index, real radius, real path_distance);

/* ---------- prototypes/AI_PROPS_HALO2.C */

/* the tracking records (K tracking_get), a prop's view and its actor's own
observation (NULL when it isn't tracked) */
struct ai_prop_tracking_halo2 *ai_props_halo2_tracking_get(long tracking_index);
struct ai_prop_view_halo2 *ai_props_halo2_view(long prop_ref_index);
struct ai_observation_halo2 *ai_props_halo2_tracked_observation(long prop_ref_index);
/* K prop_observation_initialize (@retail 0x25c3e0) and
actor_on_prop_reference_removed (actor_unit_management.cpp @retail
0x1e2150) */
void ai_props_halo2_observation_initialize(struct ai_observation_halo2 *observation);
void ai_props_halo2_on_reference_removed(long actor_index, long prop_ref_index);
/* K prop_search_reset (@retail 0x25c4e0), prop_tracking_allocate
(@retail 0x25c570), prop_tracking_release (@retail 0x25c780),
actor_forget_prop (@retail 0x25c820), actor_remember_prop (@retail
0x25c860), prop_ref_can_be_remembered (@retail 0x25da40) and
prop_search_finish (@retail 0x25d420), actor_props.cpp */
void ai_props_halo2_search_reset(long prop_ref_index);
long ai_props_halo2_tracking_allocate(long actor_index, long prop_ref_index, short priority);
void ai_props_halo2_tracking_release(long actor_index, long prop_ref_index);
void ai_props_halo2_forget(long prop_ref_index, long actor_index);
void ai_props_halo2_remember(long prop_ref_index);
boolean ai_props_halo2_can_be_remembered(struct ai_prop_reference_halo2 const *prop_ref);
void ai_props_halo2_search_finish(long prop_ref_index, short reason, long actor_index);
/* K actor_notice_prop (@retail 0x25c230) */
void ai_props_halo2_notice(long actor_index, long prop_ref_index, short priority, real_point3d const *origin);
/* K prop_classify_facing (@retail 0x264260) */
short ai_props_halo2_classify_facing(real_vector3d const *direction, real_vector3d const *facing, real distance);
/* K prop_ref_update_tracking (@retail 0x264330), from the actor's eye */
void ai_props_halo2_update_tracking(long actor_index, long prop_ref_index, real_point3d const *origin, boolean force);
/* K prop_ref_update_awareness (@retail 0x264b50): the view's sightings */
void ai_props_halo2_record_awareness(long prop_ref_index);
/* K prop_ref_tick_timers (@retail 0x263670) */
void ai_props_halo2_tick_timers(long prop_ref_index);
/* K actor_refresh_sight_and_memory (@retail 0x262ba0): each prop's memory */
void ai_props_halo2_refresh_memory(long actor_index, real_point3d const *origin);
/* K actor_select_tracked_props (@retail 0x263210) */
void ai_props_halo2_select_tracked_props(long actor_index);
/* K prop_update_threat_level (@retail 0x267180) and
actor_get_target_threat_level (@retail 0x2684f0) */
short ai_props_halo2_update_threat_level(long prop_ref_index);
short ai_props_halo2_target_threat_level(struct actor_halo2 const *actor);

/* K g_ai_prop_types_table (actor_props.cpp), by prop type */
extern struct ai_prop_type_halo2 const ai_prop_types_halo2[PROP_HALO2_TYPE_COUNT];

/* ---------- prototypes/AI_CLUMPS_HALO2.C */

/* K s_object_search_marks (object_search_marks.h): a search's visited
objects, a mark per object slot matching the stamp */
struct object_search_marks_halo2
{
	unsigned char active;
	long stamp;
	long marks[AI_HALO2_OBJECT_CAPACITY];
};
extern struct object_search_marks_halo2 object_search_marks_halo2;

struct ai_clump_halo2 *ai_clump_halo2_get(long clump_index);
/* K ai_team_get_side (ai_team_sides.cpp @retail 0x20f040) */
short ai_halo2_team_get_side(short team);
/* K clump_update_all (ai_clumps.cpp @retail 0x268510), clump_regroup_all
(@retail 0x268840) */
void ai_clumps_halo2_update_all(void);
void ai_clumps_halo2_regroup_all(void);
/* K clump_find_object_prop (@retail 0x26b230) */
long ai_clumps_halo2_find_object_prop(long clump_index, long object_index);
/* K clump_evaluate_alertness (@retail 0x26b290), clump_wake (@retail
0x268810), clump_record_player_contact (@retail 0x268c60),
clump_record_grenade_throw (@retail 0x26b770) */
void ai_clumps_halo2_evaluate_alertness(long clump_index);
void ai_clumps_halo2_wake(long clump_index);
void ai_clumps_halo2_record_player_contact(long clump_index);
void ai_clumps_halo2_record_grenade_throw(long clump_index);
/* K clump_can_announce_search (@retail 0x26ba60),
clump_can_announce_reacquisition (@retail 0x26ba40) */
boolean ai_clumps_halo2_can_announce_search(long prop_index, long actor_index, long clump_index);
boolean ai_clumps_halo2_can_announce_reacquisition(long clump_index, long actor_index, long prop_index);
/* K clump_detach_member (@retail 0x2694d0), clump_enroll_member (@retail
0x269250) */
void ai_clumps_halo2_detach_member(long clump_index, long actor_index);
void ai_clumps_halo2_enroll_member(long clump_index, long actor_index);
/* K clump_record_enemy_sighting (@retail 0x26b7a0) */
void ai_clumps_halo2_record_enemy_sighting(long prop_index, long clump_index, boolean immediate, boolean *is_enemy,
	boolean *first_enemy, boolean *should_announce);
/* K clump_classify_side_losses (@retail 0x26bc60) */
short ai_clumps_halo2_classify_side_losses(long clump_index);
/* K clump_ensure_actor_prop_reference (@retail 0x26ace0) */
long ai_clumps_halo2_ensure_actor_prop_reference(long object_index, long actor_index, short priority);
/* K clump_on_object_deleted (@retail 0x26ae30) */
void ai_clumps_halo2_on_object_deleted(long object_index);
/* K ai_on_object_deleted (ai_object_deletion.cpp @retail 0x1c9f30), the
parts that exist: the clumps and the tracking records' vehicles */
void ai_halo2_on_object_deleted(long object_index);

/* ---------- the path search's types (K path.h) */

enum
{
	AI_PATH_HALO2_SEARCH_MAXIMUM_NODES = 1024, /* K k_path_search_maximum_nodes */
	AI_PATH_HALO2_SAVED_LINK_COUNT = 3, /* K k_path_saved_link_count */
};

/* K s_path_settings: what links and obstacles one search may use */
struct ai_path_halo2_settings
{
	long flags; /* bit n allows links of type n */
	long marker_flags;
	long jump_type_mask;
	unsigned char skips_jump_mask_overlap_test;
	unsigned char unknown0d;
	short max_ignore_priority;
	short max_smash_priority;
	short min_jump_priority;
	short max_jump_priority;
	unsigned char unknown16[2];
	long transition_object_index;
};

/* K s_path_source: where a search starts and what it costs */
struct ai_path_halo2_source
{
	real radius;
	unsigned char can_cross_broken_surfaces;
	unsigned char unknown05[3];
	long object_index;
	long ignored_object_index;
	unsigned char has_point;
	unsigned char unknown11[3];
	struct path_node_position_halo2 point;
	long start_sector_index;
	unsigned char repeller_valid;
	unsigned char unknown29[3];
	real_point3d repeller_point;
	long repeller_object_index;
	real repeller_radius;
	real repeller_weight;
	unsigned char avoids_repeller;
	unsigned char distance_limit_valid;
	unsigned char unknown46[2];
	real distance_limit;
	real link_penalty;
};

/* K s_path_link_target: an edge (type NONE) or a special link */
struct ai_path_halo2_link_target
{
	short type;
	short unknown02;
	long index;
};

/* K s_path_link_exclusions, as the actor keeps it at path_exclusion_mask */
struct ai_path_halo2_link_exclusions
{
	short exclusion_mask;
	short saved_link_count;
	struct ai_path_halo2_link_target saved_links[AI_PATH_HALO2_SAVED_LINK_COUNT];
};

/* (ours) the search state, in a scratch buffer as Kirk's */
struct ai_path_halo2_search;

/* ---------- prototypes/AI_GRENADES_HALO2.C */

struct character_grenade_halo2;

/* K actor_get_grenade_launch_velocity (actor_targeting.cpp @retail
0x1ff360): the unit's release asks for the launch; the target object, or
NONE */
long ai_halo2_actor_grenade_launch_velocity(long actor_index, real_point3d const *release_origin, real_vector3d *velocity);
/* the grenade attempt at the head of K actor_update_weapon_fire
(actor_firing_update.cpp): while the attempt's second lasts, the throw
planned again and asked of the unit; TRUE when the unit took it (the
weapon doesn't fire this tick) */
boolean ai_halo2_actor_update_grenade_attempt(long actor_index);
/* K actor_behavior_infantry_grenade_trigger (actor_behavior_rally.cpp
@retail 0x1ae680): combat's _behavior_infantry_grenade child, which only
plans; it never starts */
short ai_halo2_actor_infantry_grenade_trigger(long actor_index);
/* K character_grenade_settings_get (character_tag_accessors.cpp @retail
0x1e53e0) */
struct character_grenade_halo2 *ai_halo2_character_grenade_settings(long character_index, short grenade_type);

/* ---------- prototypes/AI_PATH_HALO2.C */

/* K path_point_get_world_position (@retail 0x210850) */
void ai_path_halo2_world_position(struct path_node_position_halo2 const *point, real_point3d *out);
long ai_path_halo2_sector_count(void);
/* K ai_scratch_buffer_get: one of two searches, or NULL; give it back */
struct ai_path_halo2_search *ai_path_halo2_scratch_get(void);
void ai_path_halo2_scratch_release(struct ai_path_halo2_search *search);
short ai_path_halo2_search_node_count(struct ai_path_halo2_search const *search);
/* K path_source_initialize, path_source_assign_origin (@retail 0x270590),
path_source_set_repeller (@retail 0x2705c0) */
void ai_path_halo2_source_initialize(struct ai_path_halo2_source *source, real radius, boolean can_cross_broken_surfaces,
	long object_index, real link_penalty);
void ai_path_halo2_source_assign_origin(struct ai_path_halo2_source *source, struct path_node_position_halo2 const *point,
	long sector_index);
void ai_path_halo2_source_set_repeller(struct ai_path_halo2_source *source, real_point3d const *point, real radius,
	long object_index, real weight, boolean avoids_repeller);
/* K path_search_initialize (@retail 0x271300), path_set_destination
(@retail 0x2713c0), path_search_run (@retail 0x2715a0) */
void ai_path_halo2_search_initialize(struct ai_path_halo2_search *state, struct ai_path_halo2_link_exclusions const *link_exclusions,
	struct ai_path_halo2_settings const *settings, struct ai_path_halo2_source const *source);
void ai_path_halo2_set_destination(struct ai_path_halo2_search *state, struct path_node_position_halo2 const *point,
	long sector_index, real radius);
boolean ai_path_halo2_search_run(struct ai_path_halo2_search *state);
struct ai_path_halo2_link_exclusions const *ai_path_halo2_search_exclusions(struct ai_path_halo2_search const *state);
/* K path_estimate_distance (@retail 0x270750) */
boolean ai_path_halo2_estimate_distance(struct ai_path_halo2_search *state, long sector_index,
	struct path_node_position_halo2 const *target, real *distance, real *repeller_distance, real_vector3d *direction);
/* K path_finalize_actor_route (@retail 0x270930) */
boolean ai_path_halo2_finalize_actor_route(long actor_index, struct ai_path_halo2_search *state);
/* K actor_update_path_location (@retail 0x26c180), actor_can_update_path_location
(@retail 0x26c120), path_get_target_location (@retail 0x26c240),
prop_update_path_location (@retail 0x26c2d0) */
void ai_path_halo2_update_actor_location(long actor_index);
boolean ai_path_halo2_actor_can_update_location(long actor_index);
void ai_path_halo2_target_location(long object_index, struct ai_observation_halo2 *observation);
void ai_path_halo2_prop_update_location(long prop_ref_index);
/* K actor_build_path_settings (@retail 0x1f9240), actor_initialize_path_source
(@retail 0x1f90f0) */
void ai_path_halo2_build_settings(long actor_index, struct ai_path_halo2_settings *settings);
void ai_path_halo2_initialize_actor_source(long actor_index, struct ai_path_halo2_source *source);
/* K path_bind_objects_to_bsp (@retail 0x295e60), path_rebuild_node_bindings
(@retail 0x210280); (ours) the bound count */
void ai_path_halo2_bind_objects_to_bsp(short bsp_index);
/* K path_point_vector_between (@retail 0x210be0), K path_node_vector_to_world
(@retail 0x2105b0) and path_node_vector_from_world (@retail 0x210770) */
void ai_path_halo2_points_vector(struct path_node_position_halo2 const *first,
	struct path_node_position_halo2 const *second, real_vector3d *out);
boolean ai_path_halo2_node_vector(short binding_index, real_vector3d const *in, boolean to_world, real_vector3d *out);
/* K path_trace_sectors (@retail 0x26c590) from a sector with no target
sector and no exclusions: whether the way is blocked, and how far it got */
boolean ai_path_halo2_trace_along_sectors(long sector_index, real_point3d const *origin, real_vector3d const *direction,
	real distance, real *distance_out);
/* the same, with the sector where the trace ended (K s_path_trace_result
sector_index) */
boolean ai_path_halo2_trace_to_sector(long sector_index, real_point3d const *origin, real_vector3d const *direction,
	real distance, real *distance_out, long *sector_out);
/* the cover edge behind a firing position: K firing_position_score_cover_edges'
trace (@retail 0x25e430) and K firing_position_find_cover_corner
(@retail 0x29d7b0). The position, point and normal are in the binding's
coordinates, the direction in the world's; the side is K e_cover_side */
boolean ai_path_halo2_find_cover_corner(long sector_index, short binding_index, real_point3d const *position,
	real_vector3d const *direction, real_point3d *point, real_vector3d *normal, short *side);
/* K path_find_root_ground_point (ai_path_locations.cpp @retail 0x26bfa0) */
void ai_path_halo2_find_root_ground_point(long object_index, long *sector_out, struct path_node_position_halo2 *location);
void ai_path_halo2_rebuild_node_bindings(void);
long ai_path_halo2_binding_count(void);

/* ---------- prototypes/AI_LOOKING_HALO2.C */

/* K actor_resolve_direction (actor_aim_and_gaze.cpp @retail 0x2967b0) */
boolean ai_looking_halo2_resolve_direction(long actor_index, struct ai_direction_halo2 const *specification, boolean aiming,
	real_vector3d *direction, boolean *has_target_point, real_point3d *aim_position);
/* K actor_update_movement_aim (@retail 0x296580) */
void ai_looking_halo2_update_movement_aim(long actor_index);
/* K actor_update_looking (@retail 0x298370) */
void ai_looking_halo2_update(long actor_index);
/* K actor_is_aiming_at_target (@retail 0x298b60), actor_is_looking_at_target
(@retail 0x298bc0) */
boolean ai_looking_halo2_is_aiming_at_target(long actor_index);
boolean ai_looking_halo2_is_looking_at_target(long actor_index);
/* K actor_get_aim_origin (@retail 0x1fc710) */
void ai_looking_halo2_aim_origin(long actor_index, real_point3d *position);

/* ---------- prototypes/AI_MOVEMENT_HALO2.C */

/* K actor_set_firing_position_goal (actor_movement_goals.cpp @retail 0x1f46f0) */
boolean ai_movement_halo2_set_firing_position_goal(long actor_index, short goal_type, struct ai_reference_halo2 reference,
	struct ai_path_halo2_search *search, boolean can_pass_through);
/* K actor_hold_position, actor_reset_movement_goal (@retail 0x1f86a0),
actor_is_following_path (@retail 0x1f8660),
actor_get_remaining_path_length (@retail 0x1f8940), actor_get_arrival_radius
(actor_lifecycle.cpp) */
boolean ai_movement_halo2_hold_position(long actor_index);
/* (ours) the routes' log: a route finalized, complete or not; an actor gone;
the ways still open at the end */
void ai_movement_halo2_note_route(long actor_index, boolean complete);
void ai_movement_halo2_forget_routes(long actor_index);
void ai_movement_halo2_count_open_routes(void);
/* K actor_set_point_goal (actor_movement_goals.cpp @retail 0x1f4460) and
actor_set_prop_goal (@retail 0x1f4810) */
boolean ai_movement_halo2_set_point_goal(long actor_index, struct path_node_position_halo2 const *point, long sector_index,
	long target_object_index, boolean can_pass_through);
boolean ai_movement_halo2_set_prop_goal(long actor_index, long prop_ref_index, real goal_radius, boolean can_pass_through);
void ai_movement_halo2_reset_goal(long actor_index);
boolean ai_movement_halo2_is_following_path(long actor_index);
real ai_movement_halo2_remaining_path_length(long actor_index);
real ai_movement_halo2_arrival_radius(long actor_index);
/* K actor_update_path_following (actor_path_following.cpp @retail 0x1f3190)
and actor_update_movement (actor_movement.cpp @retail 0x1f38c0) */
void ai_movement_halo2_update_path_following(long actor_index);
void ai_movement_halo2_update_movement(long actor_index);
/* K actor_schedule_periodic_updates (actor_lifecycle.cpp @retail 0x1e3790) */
void ai_movement_halo2_schedule_periodic_updates(long actor_index);

/* ---------- prototypes/AI_ACTORS_HALO2.C */

/* the character's settings for the unit's weapon (K
actor_get_current_weapon_settings), or NULL */
struct character_weapon_halo2 *ai_actors_halo2_weapon_settings(struct actor_halo2 const *actor);
/* K prop_observation_update_from_object (actor_props.cpp @retail 0x25ccd0),
the parts that exist, for the prop of a reference */
struct ai_observation_halo2 *ai_actors_halo2_observe(long prop_ref_index);
/* K prop_observation_update_from_object's parts (the event: whether it just fired) */
void ai_actors_halo2_sample_object(long object_index, struct ai_observation_halo2 *state, short event_type);
/* a unit alive (not dead, not gone) */
boolean ai_actors_halo2_unit_is_alive(long unit_index);


/* K actor_update_all (@retail 0x1e2f50) */
void ai_actors_halo2_update_all(void);
/* K actor_take_control, actor_assign_allegiance, actor_refresh_movement_state:
the actor's unit */
void ai_actors_halo2_take_control(long actor_index, long unit_index);
/* K ai_report_weapon_noise (ai_weapon_noise.cpp @retail 0x1ca130), from K
unit_report_weapon_noise (object_lifecycle.cpp @retail 0xbfc30): a unit's
shot heard by the actors around it (the riders of a vehicle report its
noise) */
void ai_actors_halo2_report_weapon_noise(long unit_index, long priority, long loudness);
void ai_actors_halo2_assign_allegiance(long actor_index, short team);
void ai_actors_halo2_refresh_movement_state(long actor_index);
/* K actor_on_ai_disabled (actor_unit_management.cpp) */
void ai_actors_halo2_on_ai_disabled(void);
/* (ours) the encounter trace: HALO_H2_ENGINE_AI_TRACE names a file that
gets a line per awake actor per tick (its behavior, target and place) */
boolean ai_actors_halo2_trace_open(char const *path);
void ai_actors_halo2_trace_tick(long game_time);
void ai_actors_halo2_trace_close(void);
/* the trace's lines so far and their hash (FNV-1a), traced to a file or not */
unsigned long ai_actors_halo2_trace_digest(long *lines);

#endif

#endif
