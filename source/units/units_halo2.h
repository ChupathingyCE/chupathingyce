/*
UNITS_HALO2.H

Halo 2's units (kind 1, beside units.c): what bipeds and vehicles share in
the objects' memory (K s_unit_record), the controls a player or an actor
gives a unit each tick (K s_unit_control_input), and the unit's creation,
control, turning and inventory. Halo 1's units.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/include/characters/unit_record.h,
unit_control_input.h, unit_aim_target.h, unit_object_type.h;
K/src/characters/unit_object_type.cpp, units.cpp, unit_weapon_queries.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __UNITS_HALO2_H
#define __UNITS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"

/* ---------- constants */

enum
{
	/* K unit_object_type.h */
	UNIT_HALO2_WEAPON_SLOT_COUNT = 4,
	UNIT_HALO2_HAND_COUNT = 2,
	UNIT_HALO2_GRENADE_TYPE_COUNT = 2,
	UNIT_HALO2_DAMAGE_SOURCE_COUNT = 4,
	UNIT_HALO2_RECORD_SIZE = 0x348,
	UNIT_HALO2_CONTROL_INPUT_SIZE = 0x7C,
	UNIT_HALO2_AIM_TARGET_SIZE = 0x24,
};

/* K unit_object_type.cpp: the seat powers, the driver's then the gunner's
(the unit functions driver_power and gunner_power read them) */
enum
{
	_unit_halo2_driver_power = 0,
	_unit_halo2_gunner_power = 1,
	UNIT_HALO2_POWERED_SEAT_COUNT = 2,
};

/* K unit_object_type.cpp s_powered_seat: an element of the unit
definition's powered seats, the time its seat's power takes to rise or
fall */
struct unit_powered_seat_halo2
{
	real transition_seconds;
	unsigned char unknown04[4];
};

/* K unit_record.h state_flags */
enum
{
	_unit_halo2_active_bit = 0,
	_unit_halo2_controlled_bit = 1,
	/* K s_engine_unit_effect (game_engine_shared_rules.cpp): the power-up's
	camouflage, and its extension */
	_unit_halo2_active_camouflage_bit = 3,
	_unit_halo2_extended_camouflage_bit = 4,
	_unit_halo2_crouching_bit = 23,
	/* K unit_record.h: the ride too rough for actions, rough enough to
	unseat the rider; the ride smoothed more for one tick */
	_unit_halo2_ride_blocks_actions_bit = 25,
	_unit_halo2_ride_unseats_rider_bit = 26,
	_unit_halo2_smooth_acceleration_bit = 28,
	_unit_halo2_shows_on_motion_sensor_bit = 30,
};

/* K unit_object_type.h: the unit's input buttons a weapon reads
(the action's bits, player_control_gamepad_input.h) */
enum
{
	_unit_halo2_input_crouch_bit = 0,
	_unit_halo2_input_jump_bit = 1,
	_unit_halo2_input_primary_trigger_bit = 16,
	_unit_halo2_input_secondary_trigger_bit = 17,
	_unit_halo2_input_main_replicated_primary_bit = 18,
	_unit_halo2_input_main_replicated_secondary_bit = 19,
	_unit_halo2_input_main_switch_bit = 20,
	_unit_halo2_input_offhand_primary_bit = 21,
	_unit_halo2_input_offhand_secondary_bit = 22,
	_unit_halo2_input_offhand_replicated_primary_bit = 23,
	_unit_halo2_input_offhand_replicated_secondary_bit = 24,
	_unit_halo2_input_offhand_switch_bit = 25,
	_unit_halo2_input_reload_bit = 28,
	_unit_halo2_input_third_trigger_bit = 29,
	_unit_halo2_input_main_dry_fire_bit = 30,
	_unit_halo2_input_offhand_dry_fire_bit = 31,
};

/* K unit_object_type.h: how unit_give_weapon takes a weapon, and the
choices unit_get_weapon_pickup_options fills */
enum
{
	_unit_halo2_give_weapon_best = 0,
	_unit_halo2_give_weapon_best_immediate = 1,
	_unit_halo2_give_weapon_strip_inventory = 2,
	_unit_halo2_give_weapon_primary = 3,
	_unit_halo2_give_weapon_replace_primary = 4,
	_unit_halo2_give_weapon_offhand = 5,
	_unit_halo2_give_weapon_replace_offhand = 6,
	_unit_halo2_give_weapon_offhand_immediate = 7,

	_unit_halo2_pickup_add_primary = 0,
	_unit_halo2_pickup_add_offhand,
	_unit_halo2_pickup_replace_primary,
	_unit_halo2_pickup_replace_offhand,
	UNIT_HALO2_PICKUP_OPTION_COUNT,

	_unit_halo2_hand_primary = 0,
	_unit_halo2_hand_offhand = 1,
};

/* ---------- structures */

/* K s_unit_aim_target (unit_aim_target.h) */
struct unit_halo2_aim_target
{
	long object_index;
	long marker_index;
	long player_index;
	real_point3d point;
	unsigned short flags;
	unsigned char unknown1a[2];
	real primary_score;
	real secondary_score;
};

/* K s_unit_control_input: a unit's controls for one tick */
struct unit_halo2_control_input
{
	long stance_name;
	short aiming_mode;
	short weapon_set_identifier;
	signed char main_hand_slot;
	signed char offhand_slot;
	short grenade_index;
	short magnification_step;
	unsigned char unknown0e[2];
	unsigned long buttons;
	real_vector3d throttle;          /* forward, left, up */
	long main_fire_pull;             /* the bits of a real */
	long offhand_fire_pull;
	real_vector3d desired_heading;
	real_vector3d target_direction;
	real_vector3d head_direction;
	real_point3d eye_target_point;
	struct unit_halo2_aim_target aim_target;
};

/* K s_unit_damage_source */
struct unit_halo2_damage_source
{
	long time;
	real amount;
	long object_index;
	long player_index;
};

/* K s_unit_record: a biped's or vehicle's shared part */
struct unit_halo2
{
	struct object_halo2 object;
	long actor_index;
	long actor_slot_index;
	unsigned long state_flags;       /* _unit_halo2_*_bit */
	short team;
	short last_noise_priority;
	long controlling_player;
	long previous_player_index;
	long last_noise_time;
	unsigned long input_buttons;
	long stance_name;
	real_vector3d facing_goal;
	real_vector3d aim_goal;
	real_vector3d aim_direction;
	real_vector3d aim_angular_velocity;
	real_vector3d look_goal;
	real_vector3d look_direction;
	real_vector3d look_angular_velocity;
	real_point3d eye_target_point;
	real_vector3d throttle;
	signed char aiming_mode;
	unsigned char unknown1bd[3];
	long main_fire_pull;
	long offhand_fire_pull;
	struct unit_halo2_aim_target aim_target;
	long forced_button_ticks;
	long forced_buttons;
	unsigned char death_delay_ticks;
	signed char weapon_drop_ticks;
	signed char first_eye_node_index;
	signed char second_eye_node_index;
	unsigned char horizontal_aim_speed_fraction;
	unsigned char unknown1f9;
	unsigned char primary_fire_blend_ticks;
	unsigned char secondary_fire_blend_ticks;
	short parent_seat_index;
	unsigned char unknown1fe[0x208 - 0x1FE];
	real default_overlay_weight;
	unsigned char unknown20c[0x210 - 0x20C];
	short weapon_set_version;
	signed char primary_weapon_slot;
	signed char secondary_weapon_slot;
	short weapon_selection_version;
	signed char desired_primary_slot;
	signed char desired_secondary_slot;
	long weapon_object_indices[UNIT_HALO2_WEAPON_SLOT_COUNT];
	long last_weapon_ready_time[UNIT_HALO2_WEAPON_SLOT_COUNT];
	long equipment_index;
	signed char current_grenade_index;
	signed char next_grenade_index;
	signed char grenade_counts[UNIT_HALO2_GRENADE_TYPE_COUNT];
	signed char current_zoom_level;
	signed char desired_zoom_level;
	unsigned char unknown242;
	unsigned char aim_speed_fraction;
	long last_weapon_input_time;
	long driver_index;
	long gunner_index;
	long last_vehicle_index;
	long last_vehicle_interaction_time;
	signed char seat_impulse_ticks;
	unsigned char unknown259;
	short last_squad_index;
	real seat_power[UNIT_HALO2_POWERED_SEAT_COUNT];
	real flashlight_brightness;
	real flashlight_grace_time;
	real zoom_transition;
	real_point3d previous_ride_position;
	real_vector3d previous_ride_velocity;
	real_vector3d smoothed_ride_acceleration;
	real_vector3d local_ride_acceleration;
	long replicated_parent_index;
	short replicated_seat_index;
	unsigned char unknown2a6[2];
	long replicated_player_index;
	long replicated_actor_slot_index;
	real camouflage_strength;
	real extended_camouflage_fade;
	real camouflage_fade_rate;
	signed char camouflage_state;
	unsigned char unknown2bd;
	short camouflage_ticks;
	unsigned char unknown2c0[0x2C4 - 0x2C0];
	real crouch;
	unsigned short pending_damage_category;
	short damage_report_delay_ticks;
	real peak_recent_damage;
	long pending_attacker_index;
	long unused2d4;
	real wander_angle;
	real wander_turn_rate;
	long death_time;
	real stun_strength;
	short stun_ticks;
	short recent_enemy_kill_count;
	long last_enemy_kill_time;
	struct unit_halo2_damage_source damage_sources[UNIT_HALO2_DAMAGE_SOURCE_COUNT];
	unsigned char damage_codes[UNIT_HALO2_DAMAGE_SOURCE_COUNT];
	real boost_cycle_time;
	real boost_cooldown_time;
	short animation_control_size;
	short animation_control_offset;
	short dialogue_size;
	short dialogue_offset;
	short actions_size;
	short actions_offset;
};

/* K s_unit_actions (unit_request_ticks.h, 0x44 bytes): the unit's actions,
in its object memory (actions_offset) */
struct unit_actions_halo2
{
	long flags; /* UNIT_ACTIONS_HALO2_EXIT_HURRIED_FLAG */
	unsigned long active[2]; /* a bit for each request type (_unit_halo2_request_*) */
	char grenade_state;
	unsigned char grenade_is_only_shown;
	char grenade_elapsed_ticks;
	char grenade_release_ticks;
	long grenade_projectile_index; /* 0x10 */
	short grenade_type; /* 0x14 */
	char smash_direction;
	unsigned char unknown17;
	long smash_target_index; /* 0x18 */
	short smash_ticks;
	short revival_hold_ticks;
	real_vector3d leap_target;
	long melee_name; /* 0x2C */
	unsigned char suppress_melee_hit_damage;
	char melee_damage_scale;
	char melee_elapsed_ticks;
	char melee_damage_ticks;
	char melee_next_attack_ticks;
	char melee_duration_ticks;
	short pose_mode; /* 0x36, K e_unit_pose (0 none) */
	short squad_spawn_ticks;
	short squad_index;
	short squad_starting_location_index;
	short flinch_ticks;
	unsigned char weapon_deployment_attempted;
	unsigned char pad43;
};

/* K e_unit_request_type (unit_request_dispatch.h), the seat requests, and
unit_actions.cpp's k_exit_hurried */
enum
{
	_unit_halo2_request_vehicle_entry = 28,
	_unit_halo2_request_vehicle_exit = 29,
	UNIT_ACTIONS_HALO2_EXIT_HURRIED_FLAG = 1,
};

/* K e_unit_request_type's throw, and K e_grenade_throw_state
(unit_request_ticks.h): idle, waiting to make the grenade, in hand,
released (a failed creation counts as released) */
enum
{
	_unit_halo2_request_throw_grenade = 22,

	_unit_halo2_grenade_idle = 0,
	_unit_halo2_grenade_waiting,
	_unit_halo2_grenade_in_hand,
	_unit_halo2_grenade_released,
};

/* the throws so far (ours, for the log and the tests) */
struct unit_halo2_grenade_statistics
{
	long requests;
	long started;
	long created;
	long thrown;
	long refused_empty;
	long refused_animation;
	/* the last throw's game time, place and launch velocity */
	long last_throw_time;
	long last_throw_object_index;
	real_point3d last_throw_position;
	real_vector3d last_throw_velocity;
};

struct unit_action_grenade_halo2;

/* ---------- prototypes/UNITS_HALO2.C */

/* the unit of an object of a unit type, or NULL */
struct unit_halo2 *unit_halo2_get(long object_index);

/* K unit_control_state_set_defaults (@retail 0xc6ef0) */
void unit_halo2_control_state_set_defaults(struct unit_halo2_control_input *state);
/* K unit_apply_control_state (@retail 0xc6de0) */
void unit_halo2_apply_control_state(long unit_index, struct unit_halo2_control_input const *state);
/* K unit_set_active (units.cpp @retail 0xcbf60) */
void unit_halo2_set_active(long unit_index, boolean active);

/* K unit_on_create (unit_object_type.cpp): the unit's fields from its
placement and definition; FALSE refuses the object */
boolean unit_halo2_create(long unit_index, struct object_halo2_placement const *placement);
/* K unit_on_update (@retail, unit_object_type.cpp), the parts that exist:
the aim and look turned toward their goals, the controls reset for a unit
no one controls, the weapons' triggers; TRUE to stay awake */
boolean unit_halo2_update(long unit_index);

/* K unit_get_current_weapon: the main hand's weapon, or NONE */
long unit_halo2_current_weapon(long unit_index);

/* K unit_give_weapon (unit_object_type.cpp @retail 0xcd0c0): TRUE if the
unit takes the weapon in the mode (_unit_halo2_give_weapon_*) */
boolean unit_halo2_give_weapon(long unit_index, long weapon_index, short mode);
/* K unit_get_weapon_pickup_options (@retail 0xcd7b0): TRUE if a choice
survives, the choices in options (UNIT_HALO2_PICKUP_OPTION_COUNT) */
boolean unit_halo2_get_weapon_pickup_options(long unit_index, long weapon_index, boolean *options);
/* K unit_can_ready_weapon (@retail 0xcd6a0) */
boolean unit_halo2_can_ready_weapon(long unit_index, long mode_name, long weapon_index);
/* K unit_action_reset_weapon_animations (@retail 0xe8620) and
unit_action_stow_weapon (@retail 0xe8460) */
void unit_halo2_reset_weapon_animations(long unit_index, boolean primary);
void unit_halo2_stow_weapon(long unit_index, boolean primary);
/* K unit_strip_weapons (@retail) and unit_has_weapon_definition */
void unit_halo2_strip_weapons(long unit_index);
boolean unit_halo2_has_weapon_definition(long unit_index, long definition_index);
/* K unit_find_next_weapon_slot (@retail 0xcdeb0), direction 0 the most
recently ready */
short unit_halo2_find_next_weapon_slot(long unit_index, short slot, short direction);
/* K unit_on_weapon_state_changed (unit_object_type.cpp @retail 0xc9d00):
a held weapon that fires, chambers or charges asks for the unit's overlay
(and its gunner's) for that hand */
void unit_halo2_on_weapon_state_changed(long unit_index, long weapon_index, long weapon_state);
/* K unit_action_drop_weapon (unit_actions.cpp @retail 0xe8de0): the
hand's weapon stowed, taken from its slot and tossed (K
unit_remove_weapon_from_slot, unit_discard_object, unit_toss_object); TRUE
if the hand held one */
boolean unit_halo2_action_drop_weapon(long unit_index, long hand, boolean leave_hand_empty);
/* the drop request (K _unit_request_drop_weapon, made at once until the
unit's actions): the drop action with the next weapon picked */
boolean unit_halo2_drop_hand_weapon(long unit_index, long hand);
/* K unit_reset_ride_acceleration (@retail 0xd1000): the ride measured
again from rest */
void unit_halo2_reset_ride_acceleration(long unit_index);
/* K unit_action_draw_weapon (unit_actions.cpp @retail 0xe8720), the main
hand's desired weapon drawn at once if mode_name can ready it */
void unit_halo2_draw_weapon(long unit_index, long mode_name);
/* K object_move_to_clear_spot (unit_object_type.cpp @retail 0xc5460): the
object moved to a spot near position (NULL: its own) where its body fits,
TRUE if found (the place in result); a player leaving the root object
ignore_index also needs a clear line from it */
boolean object_halo2_move_to_clear_spot(long object_index, long ignore_index, real_point3d const *position,
	real_point3d *result, real minimum_radius, real radius, boolean allow_downward);
/* the unit's actions (K UNIT_ACTIONS_GET), NULL without them */
struct unit_actions_halo2 *unit_halo2_actions_get(long unit_index);
/* (vehicle_seats_halo2.c) K unit_action_vehicle_entry (unit_actions.cpp
@retail 0xea830) through K unit_request_dispatch (the unit and its parents
woken): the seat taken, its entry animation played unless skipped; TRUE if
the seat setup took */
boolean unit_halo2_request_vehicle_entry(long unit_index, long vehicle_index, short seat_index,
	boolean skips_entry_animation);
/* K unit_action_vehicle_exit (@retail 0xeab80) through K
unit_request_dispatch: the dismount started (its exit animation, the seat
opened); TRUE if the exit request became active */
boolean unit_halo2_request_vehicle_exit(long unit_index, boolean hurried);
/* K unit_action_advance_active_requests (@retail 0xe6830), for the seat
requests here: TRUE while one still updates */
boolean unit_halo2_action_advance_active_requests(long unit_index);
/* K unit_action_on_animation_end (@retail 0xe6b00), the seat entry and the
exit: the action whose base animation ended finished, and the mode and
set to follow it (K's string ids, resolved) */
void unit_halo2_action_on_animation_end(long unit_index, long animation_name, long *mode_name, long *action_name);
/* (vehicle_seats_halo2.c) K unit_request_by_type(_unit_request_vehicle_exit_immediate)
over K unit_request_dispatch (@retail 0xe6900): the unit and its parents
woken, then K unit_action_vehicle_exit_immediate (@retail 0xeaea0), which
is K unit_action_leave_vehicle_seat (@retail 0xea8e0) unhurried; always TRUE */
boolean unit_halo2_request_vehicle_exit_immediate(long unit_index);
void unit_halo2_action_leave_vehicle_seat(long unit_index, boolean hurried);
/* K unit_drop_weapon (unit_object_type.cpp @retail 0xce520): the weapon,
in one of the unit's slots, dropped (a hand's, or a stowed one) */
void unit_halo2_drop_weapon(long unit_index, long weapon_index, boolean select_next);
/* K unit_get_eye_position (unit_eye_position.cpp @retail 0xcafc0) and
unit_get_aim_origin (unit_object_type.cpp @retail 0xc8290) */
void unit_halo2_eye_position(long unit_index, real_point3d *position);
void unit_halo2_aim_origin(long unit_index, real_point3d *point, real_vector3d *aim, real_vector3d *velocity,
	real const *offsets, boolean project, boolean use_aim);

/* K unit_grenades_left_of_type (unit_object_type.cpp @retail 0xcdff0),
zero for NONE, and K unit_give_grenades (@retail 0xcccd0): the count
changed, the type selected, the new count */
short unit_halo2_grenades_left_of_type(long unit_index, short grenade_type);
short unit_halo2_give_grenades(long unit_index, short grenade_type, short delta);
/* the globals' grenade of a type, NULL for none */
struct unit_action_grenade_halo2 const *unit_halo2_grenade_definition(short grenade_type);
/* K unit_request_dispatch (@retail 0xe6900) of _unit_request_throw_grenade
to K unit_grenade_begin_throw (unit_actions.cpp @retail 0xe7fb0): TRUE if a
timed throw started; an immediate throw (origin and direction, or NULL for
the eyes and aim) lets go at once and gives FALSE */
boolean unit_halo2_request_throw_grenade(long unit_index, boolean immediate, real_point3d const *origin,
	real_vector3d const *direction);
/* K unit_action_advance_active_requests (@retail 0xe6830) for the throw:
K unit_action_throw_grenade_update (@retail 0xe8380), the request cleared
when it ends; TRUE while it updates */
boolean unit_halo2_advance_grenade_request(long unit_index);
/* K unit_action_get_grenade_state (unit_grenade_state.cpp @retail 0xe70e0) */
long unit_halo2_action_get_grenade_state(long unit_index);
/* the throws so far (ours) */
void unit_halo2_grenade_counts(struct unit_halo2_grenade_statistics *counts);

#endif

#endif
