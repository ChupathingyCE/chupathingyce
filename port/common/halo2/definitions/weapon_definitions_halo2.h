/*
WEAPON_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
weapon tag ('weap') and its magazines, triggers and barrels.

Kirk's notice (K/include/weapons/weapon_definition.h):
	The tag of a weapon, its record in the map, which all copies of the
	weapon share. It describes how the weapon handles, fires, reloads, heats
	up and runs out of charge. Start at s_weapon_definition near the end of
	this file. Its arrays lead to the records above it. A trigger selects a
	barrel, and the barrel selects the magazine that supplies its rounds, or
	NONE. This view covers the first 0x308 bytes. At 0x308
	s_first_person_weapon_definition in first_person_users.cpp adds
	first_person_offset. For the starting rounds of a single weapon see
	s_scenario_weapon_view in weapons.cpp.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/weapons/weapon_definition.h. Kirk's view starts with the object
type and the model index, the two item fields its readers use; here the
record starts with the whole item (object_definitions_halo2.h), whose size
(0x12c) his view reserves. Count and pointer pairs are blocks (their address
an XPTR); bit fields Kirk names are bit numbers (_..._bit).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __WEAPON_DEFINITIONS_HALO2_H
#define __WEAPON_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"
#include "object_definitions_halo2.h"

/* ---------- constants */

#define WEAPON_DEFINITION_HALO2_GROUP_TAG 0x77656170UL /* 'weap' */

enum
{
	WEAPON_AIM_OFFSET_COUNT_HALO2 = 3
};

/* the flags of a magazine */
enum
{
	_weapon_magazine_halo2_discard_loaded_bit = 0, /* a reload throws away the rounds that are still loaded */
	_weapon_magazine_halo2_chamber_after_shot_bit = 1 /* wait to chamber if rounds remain after firing */
};

/* How a trigger reads the pull. An automatic trigger requests shots while
held if its barrel can fire. A once-per-pull trigger rearms when released or
when trigger input is blocked. An early local release requests the first
barrel. A full local charge requests the second on release only if there is
no release delay. Replicated charges end without either request. A player's
lock-on trigger requests the first barrel without a recent target or on
release while locking on. Release with a lock requests the second barrel.
Release after losing the target cancels the shot. Without a player, an idle
lock-on trigger requests the second barrel at once */
enum
{
	_weapon_trigger_halo2_automatic = 0,
	_weapon_trigger_halo2_once_per_pull,
	_weapon_trigger_halo2_press_and_hold,
	_weapon_trigger_halo2_charge,
	_weapon_trigger_halo2_zoom_select,
	_weapon_trigger_halo2_lock_on,
	NUMBER_OF_WEAPON_TRIGGER_BEHAVIORS_HALO2
};

/* What a press or a hold does on a press-and-hold trigger. Fire uses
first_barrel_index for a press and second_barrel_index for a hold. Reversed
swaps the two */
enum
{
	_weapon_trigger_action_halo2_fire = 0,
	_weapon_trigger_action_halo2_charge,
	_weapon_trigger_action_halo2_track,
	_weapon_trigger_action_halo2_fire_reversed
};

/* What a fully charged local trigger does at zero on its timer
(charge_expired_action). Any other value does nothing */
enum
{
	_weapon_charge_expired_halo2_detonate = 1,
	_weapon_charge_expired_halo2_fire = 2
};

/* a flag of a trigger: after a press the same pull no longer counts as a hold */
enum
{
	_weapon_trigger_halo2_press_blocks_hold_bit = 0
};

/* the strikes of a melee box */
enum
{
	_weapon_melee_halo2_first = 0,
	_weapon_melee_halo2_second,
	_weapon_melee_halo2_third,
	_weapon_melee_halo2_lunge,
	NUMBER_OF_WEAPON_MELEE_ENTRIES_HALO2
};

/* How the projectiles of a barrel reach other machines in distributed play
(projectile_mode). With these two values each machine creates its own, from
the player's controls alone or also from a shot event. With any other value
the host creates them and sends them out */
enum
{
	_weapon_projectile_halo2_local = 1,
	_weapon_projectile_halo2_local_with_event = 2
};

/* a spread_mode of a barrel. It turns projectiles in steps of
projectile_spacing. An even projectile count shifts the offsets by half a
step. Some offsets repeat */
enum
{
	_weapon_spread_halo2_fan = 1
};

/* weapon_barrel_definition_halo2.flags */
enum
{
	_weapon_barrel_halo2_tracks_aim_target_bit = 0, /* lets projectiles track an eligible player aim target */
	_weapon_barrel_halo2_randomizes_firing_effects_bit, /* the next entry of firing_effects is drawn by lot */
	_weapon_barrel_halo2_allows_partial_shots_bit, /* fires with fewer loaded rounds than rounds_per_shot */
	/* the shot considers up to 64 muzzle markers, named positions on the
	model. It tries each one, or one in turn with cycles_markers. An AI
	character can skip a muzzle */
	_weapon_barrel_halo2_considers_all_markers_bit,
	/* shot_pulse rises with the chambering animation and not with the shot */
	_weapon_barrel_halo2_pulses_on_chambering_bit,
	_weapon_barrel_halo2_no_random_spread_when_zoomed_bit, /* projectile_spacing still applies */
	/* the shot goes where the muzzle points and not where the unit aims */
	_weapon_barrel_halo2_uses_marker_aim_bit,
	/* the projectiles of a muzzle all take the random turn of the first */
	_weapon_barrel_halo2_shares_random_direction_bit,
	/* an AI character aims from the average place of the muzzles */
	_weapon_barrel_halo2_aims_from_average_bit,
	/* this and the next hold the barrel back while the other one is busy */
	_weapon_barrel_halo2_waits_for_burst_end_bit,
	_weapon_barrel_halo2_waits_for_recovery_end_bit,
	_weapon_barrel_halo2_keeps_fire_request_bit, /* a request made in late recovery outlasts the recovery */
	_weapon_barrel_halo2_cycles_markers_bit,
	/* uses the stored target as a player fallback and limits AI targets to
	vehicles and seated bipeds */
	_weapon_barrel_halo2_tracks_stored_target_bit
};

/* weapon_definition_halo2.flags */
enum
{
	/* the holder normally drops it when it cannot stay in hand */
	_weapon_definition_halo2_cannot_be_stowed_bit = 3,
	/* it does not count toward the weapons a player may carry */
	_weapon_definition_halo2_exempt_from_weapon_limit_bit = 4,
	_weapon_definition_halo2_aim_assist_requires_zoom_bit = 5,
	/* a character throws none while this is in the main hand */
	_weapon_definition_halo2_prevents_grenade_throwing_bit = 6,
	_weapon_definition_halo2_blocks_melee_bit = 9,
	/* it requests a detonation countdown when parentless and in a level cluster */
	_weapon_definition_halo2_detonates_when_loose_bit = 10,
	/* an empty battery blocks fire except with a magazine and unlimited ammunition */
	_weapon_definition_halo2_stops_when_depleted_bit = 11,
	/* blocks the regular grenade request. A boarding seat can still request a throw */
	_weapon_definition_halo2_blocks_grenade_input_bit = 12,
	/* outside a seat, the primary weapon's melee_damage_index overrides the
	unit's melee area damage */
	_weapon_definition_halo2_override_melee_damage_bit = 15,
	_weapon_definition_halo2_blocks_unit_zoom_bit = 16,
	/* repeated barrel 0 shots keep the first-person firing animation going */
	_weapon_definition_halo2_holds_firing_animation_bit = 17,
	_weapon_definition_halo2_prevents_sprinting_bit = 18,
	_weapon_definition_halo2_blocks_fire_while_boosting_bit = 19, /* for the weapon of a vehicle */
	_weapon_definition_halo2_prevents_driver_seat_bit = 20,
	_weapon_definition_halo2_prevents_gunner_seat_bit = 21,
	_weapon_definition_halo2_can_dual_wield_bit = 22,
	_weapon_definition_halo2_is_offhand_only_bit = 23,
	_weapon_definition_halo2_is_melee_weapon_bit = 24,
	/* the barrels refuse a request if the parent's body is depleted */
	_weapon_definition_halo2_blocks_on_parent_death_bit = 25,
	/* certain melee kills in campaign use the battery. Shots do not */
	_weapon_definition_halo2_drains_on_kill_bit = 26,
	/* see weapon_barrel_definition_halo2 */
	_weapon_definition_halo2_uses_dual_wield_spread_bit = 27,
	/* the fire button can request a plain melee attack */
	_weapon_definition_halo2_has_alternate_melee_input_bit = 28,
	/* a unit with a controlling player cannot ready it */
	_weapon_definition_halo2_exclude_players_bit = 29
};

/* ---------- structures */

/* the model of the weapon and the graph (tag) of its animations in the
first-person view of one kind of character (K s_weapon_player_animation) */
struct weapon_player_animation_halo2
{
	byte unknown00[4];
	long render_model_index;
	byte unknown08[4];
	long animation_graph_index;
};
HALO2_CHECK_SIZE(struct weapon_player_animation_halo2, 0x10);
HALO2_CHECK_OFFSET(struct weapon_player_animation_halo2, animation_graph_index, 0xC);

/* One barrel of a weapon. It controls the rate of fire, the rounds a shot
costs and the projectiles a shot creates. The spread, a random angle between
the aim and the shot, and the damage have a normal and an alternate setting
for a weapon in each hand. A shot blends the two. The alternate one weighs
most just after the other hand fires, and unit_weapon_get_barrel_blend gives
its weight, which is 1 without a unit. With uses_dual_wield_spread the weight
is 1 while two weapons are held and 0 otherwise. An alternate spread limit of
zero stands for the normal limit. A nonzero spread from the
computer-controlled character that fires replaces the blend
(K s_weapon_barrel_definition) */
struct weapon_barrel_definition_halo2
{
	unsigned long flags; /* _weapon_barrel_halo2_*_bit */
	/* The rate goes from the first to the second as the barrel's firing level
	goes from 0 to 1. The level rises while the barrel is firing and falls
	while it is not */
	real initial_shots_per_second;
	real final_shots_per_second;
	byte unknown0c[8];
	/* a positive value scales how fast this barrel moves barrel_cycle on, an
	input of the heads-up display that both barrels share */
	real barrel_cycle_scale;
	/* The model takes its firing appearance when an active barrel's firing
	level rises above this, and its normal one when an inactive barrel's falls
	below. Zero turns this off */
	real firing_permutation_threshold;
	short minimum_burst; /* shots between two recoveries. Zero sets no limit */
	short maximum_burst;
	real recovery_time; /* seconds after a burst in which the barrel cannot fire */
	/* last share of that time (0 to 1), when a trigger can already request a shot */
	real late_recovery_fraction;
	short magazine_index;
	/* A barrel that fires more than once per tick requests as many again for
	each extra shot. If the magazine covers one full shot but not all of them,
	the extra shots wait */
	short rounds_per_shot;
	/* fewest loaded rounds with which the barrel fires, also with allows_partial_shots */
	short rounds_minimum;
	/* projectiles between tracers above zero firing level. At zero all are tracers */
	short tracer_interval;
	long muzzle_marker_name; /* zero or NONE selects the default muzzle for this barrel */
	short projectile_mode; /* _weapon_projectile_halo2_* */
	/* Loudness of a shot for the AI, zero for none. K ai_weapon_noise.h tells
	how far 1 to 4 carry. 2 also counts as a loud shot */
	short firing_noise;
	byte unknown38[8];
	/* A damaged muzzle turns the shot aside by a random angle between these
	two. They are in degrees. All other angles of this record are in radians */
	real damaged_deflection_minimum;
	real damaged_deflection_maximum;
	byte unknown48[8];
	/* The alternate setting. Each field has a normal one of the same name
	below, except that the damage normally has a scale of 1 */
	real alternate_spread_rise;
	real alternate_spread_decay;
	real alternate_minimum_angle;
	real alternate_spread_minimum;
	real alternate_spread_maximum;
	real alternate_damage_scale;
	short spread_mode; /* _weapon_spread_halo2_fan, or any other value for no fan */
	short projectile_count; /* for one shot of one muzzle */
	real projectile_spacing; /* radians per step of the fan offset */
	/* The random turn ranges from the blended minimum angle to the spread.
	Zoom can suppress it, and projectiles can share one turn. The spread goes
	from its minimum to its maximum as the barrel fires */
	real minimum_angle;
	real spread_minimum;
	real spread_maximum;
	/* world units by which the start of a player's shot moves forward, left
	and up, as seen along the aim */
	real aim_offsets[WEAPON_AIM_OFFSET_COUNT_HALO2];
	/* one of K damage.h's _damage_ names, for the damage of area_damage_index */
	byte damage_reporting_type;
	byte unknown89[0x90 - 0x89];
	long projectile_definition_index;
	byte unknown94[4];
	long area_damage_index;
	/* Positive values raise shot_pulse and shot_output, two inputs of the
	model, to 1 at each accepted shot. Each then falls at its own rate.
	pulses_on_chambering moves the pulse to the chambering animation */
	real shot_pulse_setting;
	real shot_output_setting;
	/* What each accepted attempt adds to the heat and takes from the battery,
	once even if the battery fails. With drains_on_kill in the weapon's flags,
	certain melee kills in campaign use the battery and shots do not. Only
	player-held weapons spend rounds or charge. Unlimited ammunition prevents
	battery drain */
	real heat_per_shot;
	real battery_cost_per_shot;
	byte unknownac[4];
	/* Radians of pitch added once per accepted attempt to a local player's
	view. The kick goes from the first to the second as the barrel fires,
	along the curve that kick_transition selects */
	real kick_minimum;
	real kick_maximum;
	byte unknownb8[8];
	short kick_transition; /* K _transition_curve_* in curve_tables.h */
	byte unknownc2[2];
	/* Changes per second of the values from 0 to 1 that a barrel keeps, such
	as its firing level. Those with a rise grow while it fires and decay while
	it does not. Kick stops decaying when spread reaches zero. shot_output and
	shot_pulse decay all the time */
	real kick_rise;
	real kick_decay;
	real shot_output_decay;
	real shot_pulse_decay;
	real firing_level_rise;
	real firing_level_decay;
	real spread_rise;
	real spread_decay;
	struct tag_block_halo2 firing_effects; /* K s_weapon_firing_effect */
};
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, barrel_cycle_scale, 0x14);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, firing_permutation_threshold, 0x18);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, magazine_index, 0x28);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, tracer_interval, 0x2E);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, projectile_mode, 0x34);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, firing_noise, 0x36);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, damaged_deflection_minimum, 0x40);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, damaged_deflection_maximum, 0x44);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, alternate_spread_rise, 0x50);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, alternate_spread_decay, 0x54);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, alternate_minimum_angle, 0x58);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, alternate_spread_minimum, 0x5C);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, alternate_spread_maximum, 0x60);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, alternate_damage_scale, 0x64);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, spread_mode, 0x68);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, projectile_count, 0x6A);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, projectile_spacing, 0x6C);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, minimum_angle, 0x70);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, spread_minimum, 0x74);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, spread_maximum, 0x78);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, aim_offsets, 0x7C);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, damage_reporting_type, 0x88);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, projectile_definition_index, 0x90);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, area_damage_index, 0x98);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, shot_output_setting, 0xA0);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, heat_per_shot, 0xA4);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, kick_minimum, 0xB0);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, kick_maximum, 0xB4);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, kick_transition, 0xC0);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, kick_rise, 0xC4);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, kick_decay, 0xC8);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, shot_output_decay, 0xCC);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, shot_pulse_decay, 0xD0);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, firing_level_rise, 0xD4);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, firing_level_decay, 0xD8);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, spread_rise, 0xDC);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, spread_decay, 0xE0);
HALO2_CHECK_OFFSET(struct weapon_barrel_definition_halo2, firing_effects.address, 0xE8);
HALO2_CHECK_SIZE(struct weapon_barrel_definition_halo2, 0xEC);

/* How much a magazine holds and how it refills. A new weapon loads as many of
initial_rounds as fit. The remaining rounds go into reserve up to its capacity
(K s_weapon_magazine_definition) */
struct weapon_magazine_definition_halo2
{
	byte flags; /* _weapon_magazine_halo2_*_bit */
	byte unknown01[0x4 - 0x1];
	short recharge_rounds_per_second;
	short initial_rounds;
	/* positive if unit_get_weapon_pickup_options looks here to see whether the weapon is empty */
	short pickup_check;
	short rounds_loaded_maximum;
	short rounds_unloaded_maximum; /* reserve capacity, separate from loaded rounds */
	byte unknown0e[0x14 - 0xE];
	short rounds_reloaded; /* maximum transfer at a load event */
	byte unknown16[0x18 - 0x16];
	real chambering_time; /* seconds */
	byte unknown1c[0x38 - 0x1C];
	long reloading_effect;
	byte unknown3c[0x48 - 0x3C];
	long chambering_effect_index;
	byte unknown4c[0x54 - 0x4C];
	/* other pickup definitions that supply this magazine (K s_ammo_conversion_entry) */
	struct tag_block_halo2 conversions;
};
HALO2_CHECK_OFFSET(struct weapon_magazine_definition_halo2, recharge_rounds_per_second, 0x4);
HALO2_CHECK_OFFSET(struct weapon_magazine_definition_halo2, initial_rounds, 0x6);
HALO2_CHECK_OFFSET(struct weapon_magazine_definition_halo2, pickup_check, 0x8);
HALO2_CHECK_OFFSET(struct weapon_magazine_definition_halo2, rounds_loaded_maximum, 0xA);
HALO2_CHECK_OFFSET(struct weapon_magazine_definition_halo2, rounds_unloaded_maximum, 0xC);
HALO2_CHECK_SIZE(struct weapon_magazine_definition_halo2, 0x5C);

/* One trigger in the weapon tag. Times are in seconds. A barrel index of NONE
selects no barrel. A zoom-select trigger uses the first barrel without zoom
and the second while zoomed (K s_weapon_trigger_definition) */
struct weapon_trigger_definition_halo2
{
	byte flags; /* _weapon_trigger_halo2_press_blocks_hold_bit */
	byte unknown01[3];
	/* the button that works it: 0 primary, 1 secondary, 2 third (K _weapon_input_ in weapons.cpp) */
	short input_index;
	short behavior; /* _weapon_trigger_halo2_* */
	short first_barrel_index; /* automatic and once-per-pull triggers use this barrel */
	short second_barrel_index; /* a charged shot requests this barrel only without a release delay */
	/* 1 sends a fire request only if the first barrel uses
	_weapon_projectile_halo2_local. 2 reports whether the trigger is charging
	or fully charged */
	short replication_mode;
	byte unknown0e[2];
	real hold_detection_time;
	/* a hold needs this rise, as a fraction of full pull, or a pull from 250/255 up */
	real hold_pull_threshold;
	short hold_action; /* _weapon_trigger_action_halo2_* */
	short press_action;
	real charge_build_time; /* time to full charge */
	real charged_hold_time; /* initial hold timer at full charge, in seconds */
	short charge_expired_action; /* _weapon_charge_expired_halo2_*, or any other value for none */
	byte unknown26[0x28 - 0x26];
	real charge_output_scale; /* scales the model's charge input during buildup and at full charge */
	/* positive values start timed release. The trigger stays there even at zero ticks */
	real release_time;
	byte unknown30[0x34 - 0x30];
	long effect_tag_index; /* effect started when charging begins */
	byte unknown38[0x40 - 0x38];
};
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, input_index, 0x4);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, behavior, 0x6);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, first_barrel_index, 0x8);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, second_barrel_index, 0xA);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, replication_mode, 0xC);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, hold_action, 0x18);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, press_action, 0x1A);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, charge_expired_action, 0x24);
HALO2_CHECK_OFFSET(struct weapon_trigger_definition_halo2, charge_output_scale, 0x28);
HALO2_CHECK_SIZE(struct weapon_trigger_definition_halo2, 0x40);

/* one strike of the weapon: the damage to the target and the response for the
striker (K s_unit_melee_entry) */
struct weapon_melee_entry_halo2
{
	struct tag_reference_halo2 damage;
	struct tag_reference_halo2 response;
};
HALO2_CHECK_SIZE(struct weapon_melee_entry_halo2, 0x10);

/* the volume a melee attack reaches and its strikes, one entry for each
_weapon_melee_halo2_* (K s_unit_melee_box). The weapon's zoom_level_count
lies in the unused bytes after damage_reporting_type */
struct weapon_melee_box_halo2
{
	real width;
	real height;
	real depth;
	struct weapon_melee_entry_halo2 entries[NUMBER_OF_WEAPON_MELEE_ENTRIES_HALO2];
	byte damage_reporting_type;
	byte unknown4d[1];
};
HALO2_CHECK_OFFSET(struct weapon_melee_box_halo2, damage_reporting_type, 0x4C);
HALO2_CHECK_SIZE(struct weapon_melee_box_halo2, 0x50);

/* The settings that all copies of a weapon share ('weap';
K s_weapon_definition). The weapon object keeps the current heat, charge and
rounds. The members for an effect, a sound, damage, a model or another
definition hold the index of its tag, or NONE */
struct weapon_definition_halo2
{
	struct item_definition_halo2 item; /* 0x00 */
	unsigned long flags; /* 0x12c, _weapon_definition_halo2_*_bit */
	byte unknown130[0x138 - 0x130];
	/* Seconds before the model can show a charged battery as ready after a
	normal draw. How soon it can fire depends on the draw animation. An
	immediate draw leaves the battery timer alone */
	real draw_delay;
	byte unknown13c[0x144 - 0x13C];
	long draw_effect;
	byte unknown148[0x150 - 0x148];
	real overheat_recovery_threshold; /* cool below this heat to recover */
	real overheat_threshold;
	real detonation_heat_threshold;
	real detonation_probability; /* chance per attempt above detonation_heat_threshold */
	real cooling_rate; /* base heat loss per second. Charged output pauses cooling */
	real heat_output_scale; /* heat contribution to the model function */
	real overheated_cooling_rate; /* positive values replace cooling_rate while overheated */
	byte unknown16c[0x170 - 0x16C];
	long overheat_effect;
	byte unknown174[0x180 - 0x174];
	long detonation_effect;
	byte unknown184[0x190 - 0x184];
	long melee_damage_index;
	byte unknown194[0x198 - 0x194];
	long melee_self_damage_index;
	byte unknown19c[0x1B0 - 0x19C];
	/* zoom_level_count (in Kirk's view a union with the box's unused bytes)
	follows damage_reporting_type */
	struct weapon_melee_box_halo2 melee;
	real zoom_magnification_minimum;
	real zoom_magnification_maximum;
	/* The aim assist, for a view without zoom. Angles are in radians and
	distances in world units. aim_assist_get_weapon_limits reads it */
	real shot_angle; /* how far from the aim and how far away a target can bend a shot */
	real shot_range;
	real turn_angle; /* the same for a target that helps to turn the player's view */
	real turn_range;
	/* seated aim limit before zoom. Both weapons contribute the larger of this and shot_angle */
	real outer_angle;
	byte unknown21c[0x238 - 0x21C];
	real combat_strength; /* added to the wielder's strength when AI compares threats */
	byte unknown23c[0x248 - 0x23C];
	long switch_on_effect;
	byte unknown24c[4];
	long switch_off_effect;
	real battery_cooling_penalty; /* positive fraction of cooling lost at full depletion */
	real battery_delay_scale; /* positive values slow repeat fire as the battery drains */
	real battery_failure_threshold; /* depletion above which shots can fail (0 < threshold < 1) */
	real battery_failure_probability; /* failure chance at full depletion */
	byte unknown264[4];
	long ammunition_pickup_sound;
	byte unknown26c[0x270 - 0x26C];
	long zoom_in_sound;
	byte unknown274[0x278 - 0x274];
	long zoom_out_sound;
	real camouflage_weakening; /* requested reduction in a player's camouflage per accepted attempt */
	real camouflage_limit; /* fastest fade of that camouflage after a shot, per second. Zero means 0.25 */
	long hand_marker_name;
	long animation_weapon_class;
	long animation_weapon_type;
	short objective_type; /* zero for ordinary weapons, see K weapon_objective_type.h */
	/* 1 allows staged reloads, 2 blends the ammo display during a reload, 3
	follows the second barrel's firing animation with the overheated
	animation. The heat threshold still determines whether the weapon
	overheats. The K _weapon_style_* values are in weapons.h */
	short weapon_behavior_style;
	/* K _weapon_tracking_lock_on (1) or _weapon_tracking_homing (2) in
	aim_assist.cpp, zero for none */
	short tracking_mode;
	byte unknown296[0x2A8 - 0x296];
	/* First-person models use campaign representation indices even in
	multiplayer. Resource requests and holder animations use the
	representation index in the player's settings */
	struct tag_block_halo2 player_animations; /* weapon_player_animation_halo2 */
	byte unknown2b0[4];
	long hud_layout_index;
	struct tag_block_halo2 preload_list;
	struct tag_block_halo2 magazines; /* weapon_magazine_definition_halo2 */
	struct tag_block_halo2 triggers; /* weapon_trigger_definition_halo2 */
	struct tag_block_halo2 barrels; /* weapon_barrel_definition_halo2 */
	real switch_on_rate; /* change in switch value per second */
	real switch_off_rate; /* change in switch value per second */
	real movement_sway_acceleration;
	real movement_sway_speed;
	real look_sway_acceleration;
	real look_sway_speed;
	byte unknown2f0[4];
	/* object that stands in the weapon's place once a character sets it up, or NONE */
	long deployed_definition_index;
	byte unknown2f8[0x2FC - 0x2F8];
	long depletion_effect;
	byte unknown300[4];
	long depleted_definition_index; /* replacement tag on depletion, or NONE */
};
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, item.object.model.index, 0x38);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, flags, 0x12C);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, draw_delay, 0x138);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, draw_effect, 0x144);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, overheat_recovery_threshold, 0x150);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, overheat_threshold, 0x154);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, detonation_heat_threshold, 0x158);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, detonation_probability, 0x15C);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, cooling_rate, 0x160);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, heat_output_scale, 0x164);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, overheated_cooling_rate, 0x168);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, overheat_effect, 0x170);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, detonation_effect, 0x180);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, melee_damage_index, 0x190);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, melee_self_damage_index, 0x198);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, melee, 0x1B0);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, melee.unknown4d, 0x1FD);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, zoom_magnification_minimum, 0x200);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, shot_angle, 0x208);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, outer_angle, 0x218);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, combat_strength, 0x238);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, switch_on_effect, 0x248);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, switch_off_effect, 0x250);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, battery_cooling_penalty, 0x254);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, battery_delay_scale, 0x258);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, battery_failure_threshold, 0x25C);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, battery_failure_probability, 0x260);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, ammunition_pickup_sound, 0x268);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, zoom_in_sound, 0x270);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, zoom_out_sound, 0x278);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, camouflage_weakening, 0x27C);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, camouflage_limit, 0x280);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, hand_marker_name, 0x284);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, animation_weapon_class, 0x288);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, animation_weapon_type, 0x28C);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, objective_type, 0x290);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, weapon_behavior_style, 0x292);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, player_animations, 0x2A8);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, hud_layout_index, 0x2B4);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, magazines.count, 0x2C0);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, triggers.address, 0x2CC);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, barrels.address, 0x2D4);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, switch_on_rate, 0x2D8);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, switch_off_rate, 0x2DC);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, deployed_definition_index, 0x2F4);
HALO2_CHECK_OFFSET(struct weapon_definition_halo2, depleted_definition_index, 0x304);
HALO2_CHECK_SIZE(struct weapon_definition_halo2, 0x308);

/* the weapon's zoom levels, in the melee box's unused bytes (K
s_weapon_definition zoom_level_count at 0x1fe) */
#define WEAPON_DEFINITION_HALO2_ZOOM_LEVEL_COUNT_OFFSET 0x1FE

#endif
