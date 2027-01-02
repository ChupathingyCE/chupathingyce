/*
WEAPONS_HALO2.H

Halo 2's weapons (kind 1, beside weapons.c): the weapon object after the
item, its type's callbacks (creation, the scenario's placement, the tick),
the holder's controls, and the pending shots. Halo 1's weapons.c is
untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/weapons/weapons.cpp, weapon_holder.cpp,
K/include/weapons/weapons.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __WEAPONS_HALO2_H
#define __WEAPONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "items/items_halo2.h"

/* ---------- constants */

enum
{
	WEAPON_HALO2_SIZE = 0x25C,
	WEAPON_HALO2_BARREL_SLOTS = 2,
	WEAPON_HALO2_TRIGGER_SLOTS = 2,
	WEAPON_HALO2_MAGAZINE_SLOTS = 2,

	/* K weapons.h s_weapon_control_flags: what the holder asks of the weapon */
	WEAPON_HALO2_CONTROL_SWITCH = 1 << 0,
	WEAPON_HALO2_CONTROL_PRIMARY = 1 << 1,
	WEAPON_HALO2_CONTROL_SECONDARY = 1 << 2,
	WEAPON_HALO2_CONTROL_REPLICATED_PRIMARY = 1 << 3,
	WEAPON_HALO2_CONTROL_REPLICATED_SECONDARY = 1 << 4,
	WEAPON_HALO2_CONTROL_BLOCK_FIRE = 1 << 5,
	WEAPON_HALO2_CONTROL_ZOOM = 1 << 6,
	WEAPON_HALO2_CONTROL_DRY_FIRE = 1 << 7,
	WEAPON_HALO2_CONTROL_THIRD = 1 << 8,

	/* K e_weapon_state, e_magazine_states, e_trigger_states, e_barrel_states */
	_weapon_halo2_state_idle = 0,
	_weapon_halo2_state_fire_0 = 1,
	_weapon_halo2_state_fire_1 = 2,
	_weapon_halo2_state_chamber_0 = 3,
	_weapon_halo2_state_chamber_1 = 4,
	_weapon_halo2_state_reload_0 = 5,
	_weapon_halo2_state_reload_1 = 6,
	_weapon_halo2_state_charged_0 = 7,
	_weapon_halo2_state_charged_1 = 8,
	_weapon_halo2_state_draw = 9,
	_weapon_halo2_state_stowing = 10,

	/* K weapons.cpp: the weapon's animation requests (0x80 is unnamed in
	K, tries the default set 0x2) and the chambering event (K
	_animation_event_primary) */
	WEAPON_HALO2_ANIMATION_FLAGS = 0x80 | 0x2,
	WEAPON_HALO2_CHAMBER_EVENT = 1 << 0,
	_weapon_halo2_magazine_idle = 0,
	_weapon_halo2_trigger_idle = 0,
	_weapon_halo2_barrel_idle = 0,
	_weapon_halo2_barrel_firing,
	_weapon_halo2_barrel_recovering,
	_weapon_halo2_barrel_late_recovery,

	/* K s_weapon status_flags */
	_weapon_halo2_pending_shot_bit = 0,
	_weapon_halo2_overheated_bit = 1,
	_weapon_halo2_started_recovery_bit = 2,
	_weapon_halo2_second_barrel_overheat_bit = 3,
	_weapon_halo2_switch_effect_handled_bit = 4,
	_weapon_halo2_draw_delay_elapsed_bit = 5,
	_weapon_halo2_objective_bit = 6,          /* K is_objective */
	_weapon_halo2_objective_has_carrier_bit = 7, /* K has_carrier (K k_objective_has_carrier) */

	/* K s_weapon_barrel flags */
	_weapon_halo2_barrel_fire_requested_bit = 0,
	_weapon_halo2_barrel_pending_shot_bit = 1,
	_weapon_halo2_barrel_disabled_bit = 2,
	_weapon_halo2_barrel_firing_permutation_bit = 3,
	_weapon_halo2_barrel_damaged_bit = 5,
	_weapon_halo2_barrel_dry_fired_bit = 6,
	_weapon_halo2_barrel_unreported_dry_fire_bit = 7,

	/* K s_weapon_trigger flags */
	_weapon_halo2_trigger_rearmed_bit = 0,
	_weapon_halo2_trigger_detected_press_bit = 3,
	_weapon_halo2_trigger_detected_hold_bit = 4,
	_weapon_halo2_trigger_requesting_fire_bit = 5,
	_weapon_halo2_trigger_replicated_charge_bit = 6,
	_weapon_halo2_trigger_forced_down_bit = 7,
};

/* ---------- structures */

/* K s_weapon_barrel (weapons.cpp) */
struct weapon_halo2_barrel
{
	signed char timer;               /* ticks since the last attempt, to 127 */
	signed char state;
	short ticks;                     /* left in this phase of recovery */
	unsigned short flags;            /* _weapon_halo2_barrel_*_bit */
	unsigned short burst_shot_count;
	unsigned short used_firing_effects;
	short firing_effect_index;
	short firing_effect_attempts_remaining;
	short shots_since_tracer;
	real firing_level;
	real shot_pulse;
	real shot_output;
	real spread_fraction;
	real kick_fraction;
	real shots_due;
	real recovery_tick_remainder;
	short extra_shots;
	unsigned char marker_counter;
	unsigned char unknown2f;
	long effect_index;
};

/* K s_weapon_trigger */
struct weapon_halo2_trigger
{
	signed char state;
	unsigned char unknown01;
	short timer;
	unsigned long flags;             /* _weapon_halo2_trigger_*_bit */
	long effect_index;
};

/* K s_weapon_magazine (weapons.h) */
struct weapon_halo2_magazine
{
	short state;
	short ticks;
	short reload_reference_ticks;
	short rounds_unloaded;
	short rounds_loaded;
	short rounds_fraction;
	short remaining_load_ticks;
	short initial_load_ticks;
};

/* K s_weapon: the item, then the weapon's own state */
struct weapon_halo2
{
	struct item_halo2 item;
	unsigned short status_flags;     /* _weapon_halo2_*_bit */
	short input_commands;            /* WEAPON_HALO2_CONTROL_* */
	unsigned char trigger_pull;      /* 0 to 255 */
	unsigned char previous_trigger_pull;
	unsigned char pull_baseline;
	signed char pull_direction;
	signed char trigger_hold_ticks;
	unsigned char barrel_cycle;
	unsigned char unknown176;
	signed char target_marker_index;
	long state;
	short state_ticks;
	short objective_index;
	real heat;
	real battery_used_fraction;
	real charged_output_fraction;
	real switch_value;
	real switch_target;
	long target_object_index;
	unsigned char unknown198[0x19E - 0x198];
	short draw_delay_ticks;
	unsigned char unknown1a0[2];
	short second_barrel_projectile_multiplier;
	struct weapon_halo2_barrel barrels[WEAPON_HALO2_BARREL_SLOTS];
	struct weapon_halo2_trigger triggers[WEAPON_HALO2_TRIGGER_SLOTS];
	struct weapon_halo2_magazine magazines[WEAPON_HALO2_MAGAZINE_SLOTS];
	long overheat_effect_index;
	long last_shot_time;
	long last_target_time;
	long animation_graph_index;
	long current_animation;
	real playback_time;
};

/* ---------- prototypes/WEAPONS_HALO2.C */

/* the weapon of a weapon object, or NULL */
struct weapon_halo2 *weapon_halo2_get(long object_index);

/* the weapon type's callbacks (object_types_halo2.c): K item_create and
weapon_initialize (@retail 0xfdad0), K weapon_place_from_scenario
(@retail 0xfda00), K weapon_tick (@retail 0xfdfb0) */
boolean weapon_halo2_create(long weapon_index, struct object_halo2_placement const *placement);
void weapon_halo2_place(long weapon_index, void const *placement_record);
boolean weapon_halo2_update(long weapon_index);

/* K weapon_set_control_input (@retail 0x100430): the holder's commands and
trigger pull (0 to 1) */
void weapon_halo2_set_control_input(long weapon_index, unsigned short commands, real trigger_pull);
/* K weapon_begin_draw (unit_actions.cpp @retail 0xfff40) */
void weapon_halo2_begin_draw(long weapon_index, boolean silent, boolean immediate);
/* K weapon_change_state_and_animation (@retail 0x1058b0): the state and its
clip on the weapon's own graph; FALSE if the current state won't give way */
boolean weapon_halo2_change_state_and_animation(long weapon_index, short state, boolean force);
/* K weapon_get_inventory_owner (weapon_holder.cpp @retail 0x101f20) and
weapon_find_operating_unit (@retail 0x101fb0) */
long weapon_halo2_inventory_owner(long weapon_index);
long weapon_halo2_operating_unit(long weapon_index);
/* K weapon_can_dual_wield: the tag allows a weapon in each hand */
boolean weapon_halo2_can_dual_wield(long weapon_index);
/* K weapon_has_ammunition (weapons.cpp @retail) */
boolean weapon_halo2_has_ammunition(long weapon_index);
/* the rounds of a magazine, loaded and in reserve (ours, for the tests and
scripts; K weapon_get_rounds) */
void weapon_halo2_rounds(long weapon_index, short magazine_index, short *loaded, short *unloaded);

/* K weapons_fire_pending_shots (@retail 0xfd910): every awake weapon's
queued shots, after the updates */
void weapons_halo2_fire_pending_shots(void);
/* the weapons at the end of a headless run, for the tests */
void weapons_halo2_describe(char const *when, void (*print)(char const *format, ...));
/* the headless run's target biped, distance ahead of the player (ours,
for the tests), and its vitality at the end */
void weapons_halo2_place_test_target(real distance);
void weapons_halo2_describe_test_target(char const *when, void (*print)(char const *format, ...));

#endif

#endif
