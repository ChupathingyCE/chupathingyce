/*
OBJECT_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): the
object ('obje'), item ('item'), unit ('unit'), biped ('bipd') and creature
('crea') tags, and the records their blocks lead to.

Kirk's notice (K/include/objects/object_tag_definitions.h):
	Defines the tags (records of the map's game data) for objects, items,
	units, bipeds and creatures. Start at s_object_definition for the fields
	common to every object. Item, unit and creature tags start with those
	fields. Biped tags start with the complete unit tag. See
	s_unit_definition and s_biped_definition for the complete records and
	their member types for the fields each adds. Offsets with a plus sign
	are relative to the enclosing record.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/objects/object_tag_definitions.h (every record but those below),
K/include/objects/object_kinds.h (the object types),
K/include/objects/object_attachment.h (s_attachment_definition) and
K/include/characters/units.h (s_unit_seat_acceleration,
s_unit_definition_camera, s_unit_seat_definition). The records keep the
Xbox's layout and Kirk's checks; a block's address is an XPTR. Bit fields
Kirk names are bit numbers here (_..._bit), as Halo 1's flags are.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECT_DEFINITIONS_HALO2_H
#define __OBJECT_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define OBJECT_DEFINITION_HALO2_GROUP_TAG 0x6F626A65UL /* 'obje' */
#define ITEM_DEFINITION_HALO2_GROUP_TAG 0x6974656DUL /* 'item' */
#define UNIT_DEFINITION_HALO2_GROUP_TAG 0x756E6974UL /* 'unit' */
#define BIPED_DEFINITION_HALO2_GROUP_TAG 0x62697064UL /* 'bipd' */
#define CREATURE_DEFINITION_HALO2_GROUP_TAG 0x63726561UL /* 'crea' */

/* The object types, in the order of the object type table. A type's bit in a
mask is 1 << type (K/include/objects/object_kinds.h e_object_kind) */
enum object_type_halo2
{
	_object_type_halo2_biped = 0,
	_object_type_halo2_vehicle,
	_object_type_halo2_weapon,
	_object_type_halo2_equipment,
	_object_type_halo2_garbage,
	_object_type_halo2_projectile,
	_object_type_halo2_scenery,
	_object_type_halo2_machine,
	_object_type_halo2_control,
	_object_type_halo2_light_fixture,
	_object_type_halo2_sound_scenery,
	_object_type_halo2_crate,
	_object_type_halo2_creature,
	NUMBER_OF_OBJECT_TYPES_HALO2
};

enum
{
	SPAWNED_ACTOR_COUNT_BOUNDS_HALO2 = 2
};

/* object_definition_halo2.flags. Bit 1 takes several light samples, 3
excludes the object from path obstacles and 4 uses the parent's markers.
Bit 9 scales attachments with the object. Bit 12 uses the dynamic light
sphere to select map clusters */
enum
{
	_object_definition_halo2_carries_objects_bit = 6, /* can carry other objects */
	_object_definition_halo2_rotates_riders_bit = 7, /* riders can turn with the platform */
	/* in large matches its effects create no objects */
	_object_definition_halo2_use_light_sphere_bit = 12, /* the light sphere places it in clusters (K object_attachment.cpp) */
	_object_definition_halo2_suppresses_effect_objects_bit = 13
};

/* object_definition_halo2.runtime_flags: the renderer uses the object's change
colors when this bit is set */
enum
{
	_object_definition_halo2_shows_change_colors_bit = 0
};

/* object_ai_properties_halo2.flags_low: bit 0 allows shooting a blocker, bit
1 marks it destructible, bit 2 allows cover */
enum
{
	_object_ai_properties_halo2_allows_cover_bit = 2
};

/* ---------- structures: objects */

/* Actors check the first AI entry of the object tag before shooting a blocker
or jumping over it (K s_object_ai_properties) */
struct object_ai_properties_halo2
{
	byte flags_low;
	byte unknown01[3]; /* the obstacle properties read the first two bytes of the record as a word */
	long dialogue_kind_name;
	byte unknown08[4];
	/* An actor compares this with the priorities it can ignore, smash or jump
	over. Zero uses the physics component's maximum body level */
	short obstacle_priority;
	short size; /* Positive values select a jump height class */
};
HALO2_CHECK_SIZE(struct object_ai_properties_halo2, 0x10);
HALO2_CHECK_OFFSET(struct object_ai_properties_halo2, dialogue_kind_name, 0x4);
HALO2_CHECK_OFFSET(struct object_ai_properties_halo2, obstacle_priority, 0xC);
HALO2_CHECK_OFFSET(struct object_ai_properties_halo2, size, 0xE);

/* one of the object's attachments (K/include/objects/object_attachment.h
s_attachment_definition) */
struct attachment_definition_halo2
{
	unsigned long group_tag; /* tag group selects the attachment kind */
	long tag_index; /* NONE leaves the slot empty */
	long marker_name; /* string ID on the model */
	word tint_index; /* object tint for a light, effect or contrail */
	byte unknown0e[2];
	long function_name; /* light color blend, sound or contrail scale, or first effect scale */
	long second_function_name; /* second effect scale */
};
HALO2_CHECK_SIZE(struct attachment_definition_halo2, 0x18);
HALO2_CHECK_OFFSET(struct attachment_definition_halo2, marker_name, 0x8);
HALO2_CHECK_OFFSET(struct attachment_definition_halo2, tint_index, 0xC);
HALO2_CHECK_OFFSET(struct attachment_definition_halo2, function_name, 0x10);
HALO2_CHECK_OFFSET(struct attachment_definition_halo2, second_function_name, 0x14);

/* Every object tag starts with the 0xbc bytes of the object definition
('obje'; K s_object_definition) */
struct object_definition_halo2
{
	short object_type; /* 0x00, an object_type_halo2 */
	word flags; /* 0x02, _object_definition_halo2_*_bit */
	real cull_radius; /* 0x04, world units */
	real_point3d bounding_offset; /* 0x08 */
	real acceleration_scale; /* 0x14 */
	/* 0x18, own shadow: 0 bipeds and vehicles only, 2 always, others none */
	short lightmap_shadow_mode;
	byte impact_sound_size; /* 0x1a, size class 0 to 2 for impact sounds and effects */
	byte pad_1b[1];
	unsigned long runtime_flags; /* 0x1c */
	real dynamic_light_sphere_radius; /* 0x20 */
	real_point3d dynamic_light_sphere_offset; /* 0x24 */
	long default_model_variant; /* 0x30 */
	struct tag_reference_halo2 model; /* 0x34, 'hlmt' */
	struct tag_reference_halo2 crate_object; /* 0x3c */
	struct tag_reference_halo2 modifier_shader; /* 0x44 */
	struct tag_reference_halo2 creation_effect; /* 0x4c */
	struct tag_reference_halo2 footstep_effects; /* 0x54, 'foot' */
	struct tag_block_halo2 ai_properties; /* 0x5c, object_ai_properties_halo2 */
	/* 0x64, K s_object_function_definition (object_regions.h), 0x20 bytes each */
	struct tag_block_halo2 functions;
	real apply_collision_damage_scale; /* 0x6c */
	struct real_bounds_halo2 transferred_force_bounds; /* 0x70 */
	struct real_bounds_halo2 transferred_damage_scale; /* 0x78 */
	struct real_bounds_halo2 contact_impulse_bounds; /* 0x80 */
	struct real_bounds_halo2 contact_damage_scale; /* 0x88 */
	short hud_text_message_index; /* 0x90 */
	byte pad_92[2];
	struct tag_block_halo2 attachments; /* 0x94, attachment_definition_halo2 */
	struct tag_block_halo2 widgets; /* 0x9c, tag references */
	struct tag_block_halo2 old_functions; /* 0xa4, 0x50-byte elements */
	struct tag_block_halo2 tint_sets; /* 0xac, K s_tint_set (object_base_type.cpp), 0x10 bytes each */
	struct tag_block_halo2 preload_list; /* 0xb4, K s_predicted_resource */
};
HALO2_CHECK_OFFSET(struct object_definition_halo2, object_type, 0x0);
HALO2_CHECK_OFFSET(struct object_definition_halo2, flags, 0x2);
HALO2_CHECK_OFFSET(struct object_definition_halo2, acceleration_scale, 0x14);
HALO2_CHECK_OFFSET(struct object_definition_halo2, impact_sound_size, 0x1A);
HALO2_CHECK_OFFSET(struct object_definition_halo2, runtime_flags, 0x1C);
HALO2_CHECK_OFFSET(struct object_definition_halo2, model.index, 0x38);
HALO2_CHECK_OFFSET(struct object_definition_halo2, creation_effect.index, 0x50);
HALO2_CHECK_OFFSET(struct object_definition_halo2, footstep_effects.index, 0x58);
HALO2_CHECK_OFFSET(struct object_definition_halo2, attachments.count, 0x94);
HALO2_CHECK_OFFSET(struct object_definition_halo2, attachments.address, 0x98);
HALO2_CHECK_OFFSET(struct object_definition_halo2, preload_list, 0xB4);
HALO2_CHECK_SIZE(struct object_definition_halo2, 0xBC);

/* ---------- structures: items */

/* item_definition_halo2.flags: bits 0 and 2 are named in K items.cpp */
enum
{
	_item_definition_halo2_detonates_on_impulse_bit = 1
};

/* Weapon, equipment and garbage tags start with this item tag ('item';
K s_item_definition) */
struct item_definition_halo2
{
	struct object_definition_halo2 object;
	unsigned long flags; /* 0xbc, _item_definition_halo2_*_bit */
	byte unknown0c0[4];
	real scale_multiplayer;
	real scale;
	/* The first five prompts offer a weapon to the main hand, to the second
	hand or to either. The last two prompts offer a spare weapon or a trade
	with an ally */
	long pickup_prompt;
	long swap_prompt;
	long pickup_or_second_hand_prompt;
	long swap_or_second_hand_prompt;
	long second_hand_prompt;
	/* Pickup messages. The last two follow the number of items or rounds
	picked up. Further pickups can add to that number while the matching
	message is active and its count has not expired */
	long message;
	long singular_message;
	long plural_message;
	long switch_prompt;
	long trade_prompt;
	byte unknown0f4[0xFC - 0xF4];
	struct tag_reference_halo2 impact_sound;
	struct tag_block_halo2 bitmaps;
	struct tag_reference_halo2 detonation_damage;
	/* The countdown to detonation lasts a random number of seconds between these */
	real delay_lower;
	real delay_upper;
	struct tag_reference_halo2 countdown_effect;
	struct tag_reference_halo2 detonation_effect;
};
HALO2_CHECK_OFFSET(struct item_definition_halo2, flags, 0xBC);
HALO2_CHECK_OFFSET(struct item_definition_halo2, scale_multiplayer, 0xC4);
HALO2_CHECK_OFFSET(struct item_definition_halo2, scale, 0xC8);
HALO2_CHECK_OFFSET(struct item_definition_halo2, message, 0xE0);
HALO2_CHECK_OFFSET(struct item_definition_halo2, trade_prompt, 0xF0);
HALO2_CHECK_OFFSET(struct item_definition_halo2, impact_sound.index, 0x100);
HALO2_CHECK_OFFSET(struct item_definition_halo2, bitmaps, 0x104);
HALO2_CHECK_OFFSET(struct item_definition_halo2, detonation_damage.index, 0x110);
HALO2_CHECK_OFFSET(struct item_definition_halo2, delay_lower, 0x114);
HALO2_CHECK_OFFSET(struct item_definition_halo2, delay_upper, 0x118);
HALO2_CHECK_OFFSET(struct item_definition_halo2, countdown_effect.index, 0x120);
HALO2_CHECK_OFFSET(struct item_definition_halo2, detonation_effect.index, 0x128);
HALO2_CHECK_SIZE(struct item_definition_halo2, 0x12C);

/* ---------- structures: units */

/* How a rough ride affects the rider. The seat scales rider acceleration
along forward, left and up. Above action_limit on any axis, the rider cannot
start actions such as a reload. Above attach_limit on any axis, the game
requests immediate exit except on distributed clients. A nonpositive limit
disables that test (K/include/characters/units.h s_unit_seat_acceleration) */
struct unit_seat_acceleration_halo2
{
	real_vector3d axis_scale;
	real action_limit;
	real attach_limit;
};
HALO2_CHECK_OFFSET(struct unit_seat_acceleration_halo2, action_limit, 0xC);
HALO2_CHECK_OFFSET(struct unit_seat_acceleration_halo2, attach_limit, 0x10);
HALO2_CHECK_SIZE(struct unit_seat_acceleration_halo2, 0x14);

/* A unit or one of its seats supplies the camera markers and pitch limits
(K/include/characters/units.h s_unit_definition_camera) */
struct unit_camera_halo2
{
	long camera_marker_name;
	long camera_submerged_marker_name;
	real pitch_auto_level; /* target pitch in radians */
	/* radians; two zeroes leave the default limits in place */
	struct real_bounds_halo2 vertical_aim_bounds;
	struct tag_block_halo2 camera_tracks; /* tag references */
};
HALO2_CHECK_SIZE(struct unit_camera_halo2, 0x1C);

/* unit_seat_definition_halo2.flags: what the rider of a seat can control, who
may take the seat and which camera it uses (K s_seat_definition_flags) */
enum
{
	_unit_seat_halo2_hides_rider_bit = 0,
	_unit_seat_halo2_can_steer_bit = 2,
	_unit_seat_halo2_controls_weapon_bit = 3,
	/* selects the following camera. A driver looks from the vehicle's center of mass */
	_unit_seat_halo2_uses_third_person_camera_bit = 4,
	_unit_seat_halo2_allows_weapons_bit = 5, /* the rider may use personal weapons */
	/* switches to the following camera during entry and exit */
	_unit_seat_halo2_uses_transition_camera_bit = 6,
	_unit_seat_halo2_uses_camera_marker_bit = 7,
	_unit_seat_halo2_requires_driver_bit = 9,
	_unit_seat_halo2_is_boarding_seat_bit = 11,
	_unit_seat_halo2_interrupts_fire_on_acceleration_bit = 12,
	/* when boarding ends, the boarder tries to take boarding_target_seat instead of leaving */
	_unit_seat_halo2_takes_target_seat_bit = 13,
	/* a boarding seat without a target seat needs an enemy aboard */
	_unit_seat_halo2_requires_enemy_bit = 14,
	_unit_seat_halo2_opens_and_closes_bit = 15,
	_unit_seat_halo2_excludes_players_bit = 16,
	_unit_seat_halo2_excludes_nonplayers_bit = 17,
	_unit_seat_halo2_player_gunner_bit = 18, /* a player in this seat can serve as gunner */
	_unit_seat_halo2_hides_rider_by_region_bit = 19
};

/* One seat in the unit definition. Its label names the animation mode a rider
needs unless the rider is a vehicle (K/include/characters/units.h
s_unit_seat_definition) */
struct unit_seat_definition_halo2
{
	unsigned long flags; /* _unit_seat_halo2_*_bit */
	long label;
	long marker_name;
	long entry_marker_name;
	long grenade_marker_name;
	long grenade_message;
	long boarding_message;
	real flinch_weight;
	/* seconds upside down before forced exit. A nonpositive value uses 0.55 seconds */
	real inverted_exit_delay;
	struct unit_seat_acceleration_halo2 acceleration;
	real combat_strength;
	short squad_seat_type; /* K e_squad_seat_type */
	short boarding_target_seat; /* seat to board, or NONE for no specific target */
	byte unknown40[4];
	/* These rates are in degrees per second at full stick deflection. The
	seated unit's parent supplies the speed used to blend each pair. The
	player's setting applies on an axis unless at least one rate on that axis
	is positive */
	real blend_yaw_lower;
	real blend_yaw_upper;
	real blend_pitch_lower;
	real blend_pitch_upper;
	/* Speeds in world units per second. The blend fraction runs from 0 to 1
	between them, starting at 0 if the upper speed is no greater than the
	lower. A nonzero blend_power raises the fraction to that power */
	real blend_speed_lower;
	real blend_speed_upper;
	real blend_power;
	struct unit_camera_halo2 camera_settings;
	struct tag_block_halo2 new_hud_interfaces; /* HUD layout tag references for this seat */
	long entry_message;
	/* radians from the seat marker's heading. Two zeroes leave yaw unrestricted */
	real minimum_yaw;
	real maximum_yaw;
	byte unknown90[0x98 - 0x90];
	/* the rider's eyes must be strictly closer than this many world units to an entry marker */
	real entry_distance;
	/* radians between the marker's forward axis and the direction to the rider's eyes */
	real maximum_approach_angle;
	/* radians between the rider's aim and the direction from the eyes to the marker */
	real maximum_aim_angle;
	real maximum_relative_speed; /* world units per second */
	byte unknowna8[4];
	long affected_part_index; /* damage region controlling rider visibility, or NONE */
};
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, marker_name, 0x8);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, entry_marker_name, 0xC);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, grenade_marker_name, 0x10);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, grenade_message, 0x14);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, boarding_message, 0x18);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, flinch_weight, 0x1C);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, inverted_exit_delay, 0x20);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, acceleration, 0x24);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, combat_strength, 0x38);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, squad_seat_type, 0x3C);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, boarding_target_seat, 0x3E);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, camera_settings, 0x60);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, new_hud_interfaces, 0x7C);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, entry_message, 0x84);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, minimum_yaw, 0x88);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, maximum_yaw, 0x8C);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, entry_distance, 0x98);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, maximum_approach_angle, 0x9C);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, maximum_aim_angle, 0xA0);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, maximum_relative_speed, 0xA4);
HALO2_CHECK_OFFSET(struct unit_seat_definition_halo2, affected_part_index, 0xAC);
HALO2_CHECK_SIZE(struct unit_seat_definition_halo2, 0xB0);

/* The unit tag supplies damage effects for boarding a vehicle and for melee
attacks (K s_unit_boarding_melee) */
struct unit_boarding_melee_halo2
{
	struct tag_reference_halo2 boarding_melee_damage; /* +0x00 */
	struct tag_reference_halo2 boarding_melee_response; /* +0x08 */
	struct tag_reference_halo2 landing_melee_damage; /* +0x10 */
	struct tag_reference_halo2 flurry_melee_damage; /* +0x18 */
	struct tag_reference_halo2 obstacle_smash_damage; /* +0x20 */
};
HALO2_CHECK_SIZE(struct unit_boarding_melee_halo2, 0x28);

/* Unit boost multiplies speed at peak power. Rise, peak, fall and cooldown
times are in seconds (K s_unit_boost) */
struct unit_boost_halo2
{
	real boost_peak_power; /* +0x00 */
	real boost_rise_time; /* +0x04 */
	real boost_peak_time; /* +0x08 */
	real boost_fall_time; /* +0x0c */
	real dead_time; /* +0x10, cooldown after a full boost */
};
HALO2_CHECK_SIZE(struct unit_boost_halo2, 0x14);

/* The unit animation layers use these weights to blend mouth movement in and
out (K s_unit_definition_lipsync) */
struct unit_lipsync_halo2
{
	real attack_weight; /* +0x00 */
	real decay_weight; /* +0x04 */
};
HALO2_CHECK_SIZE(struct unit_lipsync_halo2, 0x8);

/* unit_struct_definition_halo2.flags: bits named in K unit_object_type.cpp
and bipeds.cpp */
enum
{
	_unit_definition_halo2_hides_attached_items_bit = 5,
	/* K _unit_skip_control_update_bit */
	_unit_definition_halo2_skip_control_update_bit = 11,
	/* a unit without an actor takes its parent unit as its gunner
	(K/include/characters/unit_object_type.h _unit_parent_is_gunner_bit) */
	_unit_definition_halo2_parent_is_gunner_bit = 26
};

/* The unit fields follow the common object definition
(K s_unit_struct_definition) */
struct unit_struct_definition_halo2
{
	unsigned long flags; /* 0xbc, _unit_definition_halo2_*_bit */
	short default_team; /* 0xc0 */
	short constant_sound_volume; /* 0xc2 */
	struct tag_reference_halo2 integrated_light_toggle; /* 0xc4 */
	real camera_view_angle; /* 0xcc, radians */
	real camera_stiffness; /* 0xd0 */
	struct unit_camera_halo2 camera_settings; /* 0xd4 */
	struct unit_seat_acceleration_halo2 acceleration; /* 0xf0 */
	/* A ping is a flinch from damage. Body damage above the hard threshold
	gives a hard flinch. Body or shield damage above the soft threshold gives a
	soft one. A character's own thresholds replace these. Once a flinch has
	played for longer than its interrupt time, in seconds, another can start
	over it */
	real soft_ping_threshold; /* 0x104 */
	real soft_ping_interrupt_time; /* 0x108 */
	real hard_ping_threshold; /* 0x10c */
	real hard_ping_interrupt_time; /* 0x110 */
	real hard_death_threshold; /* 0x114 */
	real feign_death_threshold; /* 0x118 */
	real feign_death_time; /* 0x11c */
	real distance_of_evade_anim; /* 0x120 */
	real distance_of_dive_anim; /* 0x124 */
	real stunned_movement_threshold; /* 0x128 */
	real feign_death_chance; /* 0x12c */
	real feign_repeat_chance; /* 0x130 */
	struct tag_reference_halo2 spawned_turret_character; /* 0x134 */
	short spawned_actor_count[SPAWNED_ACTOR_COUNT_BOUNDS_HALO2]; /* 0x13c, lower and upper */
	real spawned_velocity; /* 0x140 */
	real aiming_velocity_maximum; /* 0x144 */
	real aiming_acceleration_maximum; /* 0x148 */
	real casual_aiming_modifier; /* 0x14c */
	real looking_velocity_maximum; /* 0x150 */
	real looking_acceleration_maximum; /* 0x154 */
	long right_hand_marker_name; /* 0x158 */
	long left_hand_marker_name; /* 0x15c */
	/* 0x160, on the weapon. Zero, NONE or a missing marker selects the
	weapon's own hand marker */
	long preferred_gun_marker_name;
	struct tag_reference_halo2 melee_damage; /* 0x164 */
	struct unit_boarding_melee_halo2 boarding_melee; /* 0x16c */
	short motion_sensor_blip_size; /* 0x194 */
	byte pad_196[2];
	struct tag_block_halo2 postures; /* 0x198 */
	struct tag_block_halo2 new_hud_interfaces; /* 0x1a0, tag references */
	struct tag_block_halo2 dialogue_variants; /* 0x1a8 */
	real grenade_velocity; /* 0x1b0 */
	short grenade_type; /* 0x1b4 */
	short grenade_count; /* 0x1b6 */
	struct tag_block_halo2 powered_seats; /* 0x1b8 */
	struct tag_block_halo2 weapons; /* 0x1c0, tag references */
	struct tag_block_halo2 seats; /* 0x1c8, unit_seat_definition_halo2 */
	struct unit_boost_halo2 boost; /* 0x1d0 */
	struct unit_lipsync_halo2 lipsync; /* 0x1e4 */
};

/* Vehicle and biped tags both start with this unit tag ('unit';
K s_unit_definition) */
struct unit_definition_halo2
{
	struct object_definition_halo2 object; /* 0x00 */
	struct unit_struct_definition_halo2 unit; /* 0xbc */
};
HALO2_CHECK_SIZE(struct unit_struct_definition_halo2, 0x1EC - 0xBC);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.flags, 0xBC);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.default_team, 0xC0);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.acceleration, 0xF0);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.soft_ping_threshold, 0x104);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.hard_ping_threshold, 0x10C);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.hard_death_threshold, 0x114);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.right_hand_marker_name, 0x158);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.left_hand_marker_name, 0x15C);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.preferred_gun_marker_name, 0x160);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.melee_damage.index, 0x168);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boarding_melee.boarding_melee_damage.index, 0x170);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boarding_melee.landing_melee_damage.index, 0x180);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boarding_melee.flurry_melee_damage.index, 0x188);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.new_hud_interfaces, 0x1A0);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.powered_seats.count, 0x1B8);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.powered_seats.address, 0x1BC);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.weapons.count, 0x1C0);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.weapons.address, 0x1C4);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.seats.count, 0x1C8);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.seats.address, 0x1CC);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boost.boost_peak_power, 0x1D0);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boost.boost_rise_time, 0x1D4);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boost.boost_peak_time, 0x1D8);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boost.boost_fall_time, 0x1DC);
HALO2_CHECK_OFFSET(struct unit_definition_halo2, unit.boost.dead_time, 0x1E0);
HALO2_CHECK_SIZE(struct unit_definition_halo2, 0x1EC);

/* ---------- structures: bipeds */

/* The biped tag sets the flags and distance for target lock. Bit 0 of flags
lets a weapon lock on. Bit 1 lets a charged shot home on the biped while it
has shields, bit 2 at any time (K s_biped_definition_lock_on) */
struct biped_lock_on_halo2
{
	unsigned long flags; /* +0x00 */
	real lock_on_distance; /* +0x04 */
};
HALO2_CHECK_SIZE(struct biped_lock_on_halo2, 0x8);

/* Slope limits for movement on the ground, and the speed scales for going
downhill and uphill. The last five fields store the cosine of the maximum
slope and the sines of the four slope thresholds. The downhill sines are
negated (K s_biped_movement_ground) */
struct biped_ground_physics_halo2
{
	real maximum_slope_angle; /* +0x00 */
	real downhill_falloff_angle; /* +0x04 */
	real downhill_cutoff_angle; /* +0x08 */
	real uphill_falloff_angle; /* +0x0c */
	real uphill_cutoff_angle; /* +0x10 */
	real downhill_velocity_scale; /* +0x14 */
	real uphill_velocity_scale; /* +0x18 */
	real cosine_maximum_slope_angle; /* +0x1c */
	real negative_sine_downhill_falloff_angle; /* +0x20 */
	real negative_sine_downhill_cutoff_angle; /* +0x24 */
	real sine_uphill_falloff_angle; /* +0x28 */
	real sine_uphill_cutoff_angle; /* +0x2c */
};
HALO2_CHECK_SIZE(struct biped_ground_physics_halo2, 0x30);

/* Flight limits for banking, turning and moving. Linear speeds are in world
units per second (K s_biped_movement_flying) */
struct biped_flying_physics_halo2
{
	real bank_angle; /* +0x00 */
	real bank_apply_time; /* +0x04 */
	real bank_decay_time; /* +0x08 */
	real pitch_ratio; /* +0x0c */
	real max_velocity; /* +0x10 */
	real max_sidestep_velocity; /* +0x14 */
	real acceleration; /* +0x18 */
	real deceleration; /* +0x1c */
	real angular_velocity_maximum; /* +0x20 */
	real angular_acceleration_maximum; /* +0x24 */
	real crouch_velocity_modifier; /* +0x28 */
};
HALO2_CHECK_SIZE(struct biped_flying_physics_halo2, 0x2C);
HALO2_CHECK_OFFSET(struct biped_flying_physics_halo2, max_velocity, 0x10);
HALO2_CHECK_OFFSET(struct biped_flying_physics_halo2, max_sidestep_velocity, 0x14);
HALO2_CHECK_OFFSET(struct biped_flying_physics_halo2, acceleration, 0x18);
HALO2_CHECK_OFFSET(struct biped_flying_physics_halo2, deceleration, 0x1C);
HALO2_CHECK_OFFSET(struct biped_flying_physics_halo2, crouch_velocity_modifier, 0x28);

/* The shape and movement settings of a biped or creature. The biped tag
stores them at offset 0x264, the creature tag at 0xd4. The bits of flags are
0 centered shape, 1 sphere, 2 walking speeds from the player settings, 3
follows surfaces and 4 flies. Bit 5 also moves the object immediately by one
tick of velocity (K s_biped_movement) */
struct biped_physics_halo2
{
	unsigned long flags; /* +0x00 */
	real height_standing; /* +0x04 */
	real height_crouching; /* +0x08 */
	real radius; /* +0x0c */
	real mass; /* +0x10 */
	long living_material_name; /* +0x14 */
	long dead_material_name; /* +0x18 */
	short living_global_material_index; /* +0x1c */
	short dead_global_material_index; /* +0x1e */
	/* +0x20, K s_physics_transformed_sphere, 0x80 bytes each */
	struct tag_block_halo2 dead_sphere_shapes;
	struct tag_block_halo2 pill_shapes; /* +0x28, K s_physics_capsule_element, 0x50 bytes each */
	struct tag_block_halo2 sphere_shapes; /* +0x30, K s_physics_transformed_sphere, 0x80 bytes each */
	struct biped_ground_physics_halo2 ground_physics; /* +0x38 */
	struct biped_flying_physics_halo2 flying_physics; /* +0x68 */
};
HALO2_CHECK_SIZE(struct biped_physics_halo2, 0x94);
HALO2_CHECK_OFFSET(struct biped_physics_halo2, flags, 0x0);
HALO2_CHECK_OFFSET(struct biped_physics_halo2, radius, 0xC);
HALO2_CHECK_OFFSET(struct biped_physics_halo2, dead_sphere_shapes, 0x20);
HALO2_CHECK_OFFSET(struct biped_physics_halo2, flying_physics, 0x68);

enum
{
	BIPED_PHYSICS_HALO2_SPHERE_SIZE = 0x80,
	BIPED_PHYSICS_HALO2_PILL_SIZE = 0x50
};

/* The biped fields follow the unit definition (K s_biped_struct_definition) */
struct biped_struct_definition_halo2
{
	real moving_turning_speed; /* 0x1ec, radians per second */
	unsigned long flags; /* 0x1f0, most bits are K _biped_definition_*_bit in bipeds.cpp */
	real stationary_turning_threshold; /* 0x1f4 */
	real jump_velocity; /* 0x1f8, world units per second */
	real maximum_soft_landing_time; /* 0x1fc, seconds */
	real maximum_hard_landing_time; /* 0x200, seconds */
	real minimum_soft_landing_velocity; /* 0x204, world units per second */
	real minimum_hard_landing_velocity; /* 0x208, world units per second */
	real maximum_hard_landing_velocity; /* 0x20c, world units per second */
	real death_hard_landing_velocity; /* 0x210 */
	real stun_recovery_time; /* 0x214, seconds */
	real standing_camera_height; /* 0x218 */
	real crouching_camera_height; /* 0x21c */
	real crouch_transition_time; /* 0x220 */
	real camera_interpolation_start; /* 0x224, downward pitch in radians */
	real camera_interpolation_end; /* 0x228, full camera offset here, disabled if <= start */
	real camera_forward_movement_scale; /* 0x22c */
	real camera_side_movement_scale; /* 0x230 */
	real camera_vertical_movement_scale; /* 0x234 */
	real camera_exclusion_distance; /* 0x238 */
	real autoaim_width; /* 0x23c */
	struct biped_lock_on_halo2 lock_on_data; /* 0x240 */
	short physics_control_node_index; /* 0x248 */
	byte pad_24a[2];
	real cosine_stationary_turning_threshold; /* 0x24c */
	real crouch_transition_velocity; /* 0x250, crouch fraction per second */
	short pelvis_node_index; /* 0x254, NONE without a pelvis node */
	short head_node_index; /* 0x256, NONE without a head node */
	real headshot_acceleration_scale; /* 0x258 */
	struct tag_reference_halo2 area_damage_effect; /* 0x25c */
	struct biped_physics_halo2 physics; /* 0x264 */
	struct tag_block_halo2 contact_points; /* 0x2f8, marker names (longs) */
	struct tag_reference_halo2 reanimation_character; /* 0x300 */
	struct tag_reference_halo2 death_spawn_character; /* 0x308 */
	word death_spawn_count; /* 0x310 */
	byte pad_312[2];
};

/* A complete biped tag, including the object and unit fields shared with
vehicles ('bipd'; K s_biped_definition) */
struct biped_definition_halo2
{
	struct object_definition_halo2 object; /* 0x00 */
	struct unit_struct_definition_halo2 unit; /* 0xbc */
	struct biped_struct_definition_halo2 biped; /* 0x1ec */
};
HALO2_CHECK_SIZE(struct biped_struct_definition_halo2, 0x314 - 0x1EC);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, unit.flags, 0xBC);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.moving_turning_speed, 0x1EC);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.flags, 0x1F0);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.jump_velocity, 0x1F8);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.maximum_soft_landing_time, 0x1FC);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.maximum_hard_landing_time, 0x200);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.minimum_soft_landing_velocity, 0x204);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.minimum_hard_landing_velocity, 0x208);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.maximum_hard_landing_velocity, 0x20C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.stun_recovery_time, 0x214);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.standing_camera_height, 0x218);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.crouching_camera_height, 0x21C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.camera_interpolation_start, 0x224);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.camera_interpolation_end, 0x228);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.camera_forward_movement_scale, 0x22C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.camera_side_movement_scale, 0x230);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.camera_vertical_movement_scale, 0x234);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.camera_exclusion_distance, 0x238);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.autoaim_width, 0x23C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.cosine_stationary_turning_threshold, 0x24C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.crouch_transition_velocity, 0x250);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.pelvis_node_index, 0x254);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.head_node_index, 0x256);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.headshot_acceleration_scale, 0x258);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.flags, 0x264);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.height_standing, 0x268);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.height_crouching, 0x26C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.radius, 0x270);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.mass, 0x274);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.dead_sphere_shapes.address, 0x288);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.pill_shapes.count, 0x28C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.pill_shapes.address, 0x290);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.sphere_shapes.address, 0x298);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.physics.flying_physics, 0x2CC);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.contact_points.count, 0x2F8);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.contact_points.address, 0x2FC);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.death_spawn_character.index, 0x30C);
HALO2_CHECK_OFFSET(struct biped_definition_halo2, biped.death_spawn_count, 0x310);
HALO2_CHECK_SIZE(struct biped_definition_halo2, 0x314);

/* ---------- structures: creatures */

/* Creatures have their own steering, attack effects and death delay after the
common object fields. In flags, bit 1 exposes the creature to area damage that
is meant for creatures only. Bit 4 destroys it when it hits a live shield.
Bit 5 makes it try to attach to the biped it strikes unless the shield kills
it ('crea'; K s_creature_definition) */
struct creature_definition_halo2
{
	struct object_definition_halo2 object;
	unsigned long flags;
	short team;
	byte unknownc2[2];
	/* turn rate in radians per second. Zero with zero acceleration faces the target at once */
	real max_turn_rate;
	real acceleration; /* angular acceleration in radians per second squared */
	real speed_scale; /* scales both turn limit and acceleration in scaled speed mode */
	byte unknownd0[4];
	struct biped_physics_halo2 physics;
	byte unknown168[4];
	/* the damage effect of a hit, and of the repeated damage while attached */
	long damage_effect_index;
	byte unknown170[4];
	/* the damage effect against a live shield. NONE keeps damage_effect_index */
	long shield_damage_effect_index;
	/* Lethal damage starts a destruction countdown if either bound is
	positive. The delay is a random number of seconds between the two bounds */
	real minimum_death_time;
	real maximum_death_time;
};
HALO2_CHECK_SIZE(struct creature_definition_halo2, 0x180);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, flags, 0xBC);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, team, 0xC0);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, max_turn_rate, 0xC4);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, acceleration, 0xC8);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, speed_scale, 0xCC);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, physics.flags, 0xD4);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, physics.flying_physics, 0x13C);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, damage_effect_index, 0x16C);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, shield_damage_effect_index, 0x174);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, minimum_death_time, 0x178);
HALO2_CHECK_OFFSET(struct creature_definition_halo2, maximum_death_time, 0x17C);

#endif
