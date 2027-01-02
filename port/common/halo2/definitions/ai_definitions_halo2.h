/*
AI_DEFINITIONS_HALO2.H

Halo 2's tag definitions (port/common/halo2/definitions/README.md): what the
AI reads from the map. The character tag ('char') and its blocks, the style
tag ('styl'), the AI's settings in the globals tag, and the scenario's AI
blocks: squads and their starting locations, squad groups, orders and the
zones of firing positions.

Kirk's notices:
	(K/include/ai/character_tag_accessors.h) The settings in a character tag
	and how actors and squads look them up. A character can inherit settings
	from a parent. The accessors check the parent when a block is empty or
	when a weapon, grenade or vehicle has no matching entry in the child.
	(K/include/ai/squads/scenario_squads.h) The scenario places squads at
	starting locations and gives them orders. Orders tell actors where to
	fight and which triggers change their orders or the areas they use.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/ai/character_tag_accessors.h, K/include/ai/squads/scenario_squads.h,
K/include/ai/squads/actor_styles.h, K/include/ai/ai_globals_definition.h,
K/include/ai/fighting_places/firing_position_ownership.h
(s_firing_position_definition_view), K/include/ai/actor_firing_update.h
(s_combat_ramp), K/include/ai/movement/path_point_positions.h
(s_path_node_position), K/include/main/globals.h (s_reference). Kirk's count
and pointer pairs are blocks here; his bit fields are bit numbers.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __AI_DEFINITIONS_HALO2_H
#define __AI_DEFINITIONS_HALO2_H
#pragma once

#include "tag_links_halo2.h"

/* ---------- constants */

#define CHARACTER_HALO2_GROUP_TAG 0x63686172UL /* 'char' */
#define STYLE_HALO2_GROUP_TAG 0x7374796CUL /* 'styl' */

enum
{
	/* K character_tag_accessors.h */
	_character_halo2_swarm_bit = 0,
	_character_halo2_flying_bit = 1,
	_character_halo2_try_offhand_bit = 2,
	CHARACTER_HALO2_STYLE_BLOCK_COUNT = 10,
	CHARACTER_HALO2_NOTICE_DURATION_COUNT = 3,
	CHARACTER_HALO2_FIRING_RAMP_COUNT = 3,
	/* the style blocks' order in the character (s_character_definition) */
	_character_halo2_style_swarm = 0,
	_character_halo2_style_wait,
	_character_halo2_style_crouch,
	_character_halo2_style_melee,
	_character_halo2_style_evasion,
	_character_halo2_style_cover,
	_character_halo2_style_retreat,
	_character_halo2_style_tracking,
	_character_halo2_style_search,
	_character_halo2_style_idle_animations,

	/* K actor_styles.h */
	AI_STYLE_HALO2_CHOICE_COUNT = 11,

	/* K scenario_squads.h: the starting location's flags (K actor_lifecycle.cpp
	k_start_unalerted_flag, squad_management.cpp k_preferred_location_flag,
	k_start_hidden_flag) */
	_squad_location_halo2_start_unalerted_bit = 0,
	_squad_location_halo2_preferred_bit = 3,
	_squad_location_halo2_start_hidden_bit = 4,
	/* the squad's flags */
	_squad_definition_halo2_start_blind_bit = 8,
	_squad_definition_halo2_start_deaf_bit = 9,
	_squad_definition_halo2_start_inactive_bit = 10,
	_squad_definition_halo2_spawn_at_start_bit = 12,
	_squad_definition_halo2_block_player_entry_bit = 13,
	/* the seat modes (K unit_seat_filters.h): 6 the vehicle alone, 7 the actor alone */
	SQUAD_LOCATION_HALO2_SPAWN_VEHICLE_ONLY = 6,
	SQUAD_LOCATION_HALO2_SPAWN_ACTOR_ONLY = 7,
	/* K squad_management.cpp k_preferred_location_priority */
	SQUAD_LOCATION_HALO2_PREFERRED_PRIORITY = 100,
	/* K globals.h k_maximum_clusters / 32 */
	AI_HALO2_CLUSTER_MASK_WORDS = 16,
	/* K ai_globals_definition.h */
	AI_GLOBALS_HALO2_JUMP_HEIGHT_COUNT = 6,
	AI_GLOBALS_HALO2_CLIMB_TYPE_COUNT = 3,
	AI_GLOBALS_HALO2_VAULT_TYPE_COUNT = 2,
};

/* ---------- structures: points and references */

/* K s_path_node_position (path_point_positions.h): a point, in world space
or on an object's node */
struct path_node_position_halo2
{
	real_point3d point;
	short binding_index; /* NONE for world coordinates */
	unsigned char unknown0e[2];
};
HALO2_CHECK_SIZE(struct path_node_position_halo2, 0x10);
HALO2_CHECK_OFFSET(struct path_node_position_halo2, binding_index, 0xC);

/* K s_reference (globals.h): an entry of a block, or of a type */
struct ai_reference_halo2
{
	short entry_index;
	short block_or_type; /* for firing positions, the high bit selects a dynamic set */
};
HALO2_CHECK_SIZE(struct ai_reference_halo2, 0x4);

/* ---------- structures: the character tag */

/* K s_character_block: a character block; an empty one inherits */
struct character_block_halo2
{
	long count;
	XPTR(void) address;
};
HALO2_CHECK_SIZE(struct character_block_halo2, 0x8);

/* K s_actor_creation_definition: the general settings */
struct character_general_halo2
{
	unsigned long flags; /* _character_halo2_*_bit */
	short type; /* the actor's class (K g_hs_actor_type_names: elite, jackal, grunt ... juggernaut) */
	unsigned char unknown06[2];
	real combat_strength;
};
HALO2_CHECK_SIZE(struct character_general_halo2, 0xC);
HALO2_CHECK_OFFSET(struct character_general_halo2, type, 0x4);
HALO2_CHECK_OFFSET(struct character_general_halo2, combat_strength, 0x8);

/* K s_character_vitality_settings. Legendary uses the high difficulty
limits and Heroic averages them with the base; with both high limits
nonpositive, both use the base. Times are seconds */
struct character_vitality_halo2
{
	unsigned char unknown00[4];
	real body_vitality;
	real shield_vitality;
	real high_difficulty_body_vitality;
	real high_difficulty_shield_vitality;
	real body_recharge_limit;
	real soft_shield_flinch_threshold;
	real soft_body_flinch_threshold;
	unsigned char unknown20[4];
	real hard_shield_flinch_threshold;
	real hard_body_flinch_threshold;
	unsigned char unknown2c[4];
	real recent_damage_delay;
	real recent_damage_fade_time;
	real lingering_damage_delay;
	real lingering_damage_fade_time;
	real body_stun_time;
	unsigned char unknown44[4];
	real shield_stun_time;
	unsigned char unknown4c[4];
	real impulse_threshold;
	real impulse_time_lower;
	real impulse_time_upper;
	real heavy_shield_damage_threshold;
	real heavy_body_damage_threshold;
	real unit_hazard_radius;
	real body_recharge_rate;
	real shield_recharge_rate;
};
HALO2_CHECK_SIZE(struct character_vitality_halo2, 0x70);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, body_vitality, 0x4);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, high_difficulty_shield_vitality, 0x10);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, hard_shield_flinch_threshold, 0x24);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, recent_damage_delay, 0x30);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, shield_stun_time, 0x48);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, impulse_threshold, 0x50);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, unit_hazard_radius, 0x64);
HALO2_CHECK_OFFSET(struct character_vitality_halo2, shield_recharge_rate, 0x6C);

/* K s_sight_range_settings: one entry of the perception block. Sight falls
from forward_range at near_angle to peripheral_range at far_angle; past
maximum_angle the range is zero. Radians and world units */
struct character_perception_halo2
{
	unsigned char flags;
	unsigned char unknown01[3];
	real forward_range;
	real near_angle;
	real far_angle;
	real maximum_angle;
	real peripheral_range;
	real hearing_range;
	unsigned char unknown1c[8];
	real notice_durations[CHARACTER_HALO2_NOTICE_DURATION_COUNT]; /* seconds; nonpositive is at once */
	real surprise_distance;
};
HALO2_CHECK_SIZE(struct character_perception_halo2, 0x34);
HALO2_CHECK_OFFSET(struct character_perception_halo2, forward_range, 0x4);
HALO2_CHECK_OFFSET(struct character_perception_halo2, hearing_range, 0x18);
HALO2_CHECK_OFFSET(struct character_perception_halo2, notice_durations, 0x24);
HALO2_CHECK_OFFSET(struct character_perception_halo2, surprise_distance, 0x30);

/* K s_actor_looking_properties (actor_aim_and_gaze.cpp): one entry of the
looking block. The limits of aim and gaze (yaw from the actor's facing,
pitch from the horizontal) and their cosines, how far an idle direction
may turn from the aim (right, left; idle and alert), and how long an idle
direction is held, in seconds. Radians */
struct character_looking_halo2
{
	real aiming_yaw;
	real aiming_pitch;
	real looking_yaw;
	real looking_pitch;
	real aiming_cosine;
	unsigned char unknown14[4];
	real looking_cosine;
	unsigned char unknown1c[4];
	real idle_yaw_limits[2];
	real alert_yaw_limits[2];
	struct real_bounds_halo2 idle_looking_time;
	struct real_bounds_halo2 idle_aiming_time;
	struct real_bounds_halo2 alert_idle_looking_time;
	struct real_bounds_halo2 alert_idle_aiming_time;
};
HALO2_CHECK_SIZE(struct character_looking_halo2, 0x50);
HALO2_CHECK_OFFSET(struct character_looking_halo2, idle_yaw_limits, 0x20);
HALO2_CHECK_OFFSET(struct character_looking_halo2, alert_yaw_limits, 0x28);
HALO2_CHECK_OFFSET(struct character_looking_halo2, idle_looking_time, 0x30);

/* K s_character_movement_view */
struct character_movement_halo2
{
	unsigned char flags;
	unsigned char unknown01[3];
	real radius;
	real arrival_radius;
	real dive_chance;
	short min_jump_priority;
	short max_jump_priority;
	short max_ignore_priority;
	short max_smash_priority;
	unsigned char unknown18[2];
	short jump_height_class;
	long marker_flags;
	real maximum_throttle_scale;
};
HALO2_CHECK_SIZE(struct character_movement_halo2, 0x24);
HALO2_CHECK_OFFSET(struct character_movement_halo2, arrival_radius, 0x8);
HALO2_CHECK_OFFSET(struct character_movement_halo2, jump_height_class, 0x1A);
HALO2_CHECK_OFFSET(struct character_movement_halo2, maximum_throttle_scale, 0x20);

/* K s_combat_ramp (actor_firing_update.h) */
struct character_combat_ramp_halo2
{
	real initial_blend;
	real final_blend;
	real seconds;
};
HALO2_CHECK_SIZE(struct character_combat_ramp_halo2, 0xC);

/* K s_character_tracking_settings (character_tag_accessors.h): one entry
of the character's tracking style block, how long a search lasts and how
the actor moves while it tracks */
struct character_tracking_halo2
{
	unsigned long flags; /* bit 0 crouch, bit 1 half throttle */
	real minimum_time;
	real maximum_time;
	real minimum_inspection_distance;
	real full_score_distance;
};
HALO2_CHECK_SIZE(struct character_tracking_halo2, 0x14);

/* K s_character_cover_thresholds (actor_behavior_cover_triggers.h): the
character's cover style block, when pressure sends the actor to cover
and when it comes out */
struct character_cover_halo2
{
	unsigned char unknown00[4];
	real minimum_seconds; /* a negative draw means cover with no end */
	real maximum_seconds;
	real health_limit;
	real shield_limit;
	real cooldown_time;
	real exit_shield_threshold;
	real minimum_pressure;
	real upper_pressure_limit;
	real low_pressure_chance; /* a second's chance at the minimum pressure */
	real high_pressure_chance; /* and at the upper limit */
	real proximity_distance;
	real minimum_visible_distance;
	real melee_range;
	real unreachable_pressure_limit;
	real enemy_strength_advantage;
};
HALO2_CHECK_SIZE(struct character_cover_halo2, 0x40);
HALO2_CHECK_OFFSET(struct character_cover_halo2, exit_shield_threshold, 0x18);
HALO2_CHECK_OFFSET(struct character_cover_halo2, proximity_distance, 0x2C);
HALO2_CHECK_OFFSET(struct character_cover_halo2, enemy_strength_advantage, 0x3C);

/* K s_character_weapon_settings: the character's ranges, aim and
ammunition for one weapon */
struct character_weapon_halo2
{
	unsigned long flags;
	unsigned char unknown04[4];
	long weapon_tag_index;
	real maximum_firing_range;
	real minimum_range;
	real default_minimum_range;
	real default_maximum_range;
	real scatter_distance;
	real target_marker_range;
	real first_override_minimum_range;
	real first_override_maximum_range;
	real second_override_minimum_range;
	real second_override_maximum_range;
	unsigned char unknown34[4];
	real aim_minimum_distance;
	real aim_maximum_distance;
	real aim_minimum_fraction;
	real aim_maximum_fraction;
	real initial_fire_delay_lower; /* seconds before the first burst, before the difficulty's change */
	real initial_fire_delay_upper;
	unsigned char unknown50[0x58 - 0x50];
	real death_fire_chance;
	real death_fire_duration;
	real_vector3d weapon_aim_offset;
	unsigned char unknown6c[0x78 - 0x6C];
	short special_mode;
	short special_type;
	real special_chance;
	real special_delay;
	real special_damage_scale;
	real special_projectile_error;
	real minimum_ammunition_fraction;
	real maximum_ammunition_fraction;
	short minimum_rounds;
	short maximum_rounds;
	struct character_combat_ramp_halo2 difficulty[CHARACTER_HALO2_FIRING_RAMP_COUNT];
	unsigned char unknownbc[0xC8 - 0xBC];
	long melee_damage_index;
};
HALO2_CHECK_SIZE(struct character_weapon_halo2, 0xCC);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, weapon_tag_index, 0x8);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, maximum_firing_range, 0xC);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, default_maximum_range, 0x18);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, second_override_maximum_range, 0x30);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, aim_minimum_distance, 0x38);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, initial_fire_delay_lower, 0x48);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, death_fire_chance, 0x58);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, weapon_aim_offset, 0x60);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, special_mode, 0x78);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, minimum_rounds, 0x94);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, difficulty, 0x98);
HALO2_CHECK_OFFSET(struct character_weapon_halo2, melee_damage_index, 0xC8);

/* K s_character_grenade_settings */
struct character_grenade_halo2
{
	unsigned char unknown00[4];
	short grenade_type;
	short throw_setting;
	unsigned char unknown08[0xC - 0x8];
	real enemy_radius;
	unsigned char unknown10[0x14 - 0x10];
	real throw_speed;
	real minimum_distance;
	real maximum_distance;
	real friend_radius;
	real infantry_throw_chance;
	real throw_cooldown_time;
	real probe_throw_chance;
	real vehicle_throw_chance;
	short minimum_count;
	short maximum_count;
	real discard_chance;
};
HALO2_CHECK_SIZE(struct character_grenade_halo2, 0x3C);
HALO2_CHECK_OFFSET(struct character_grenade_halo2, throw_setting, 0x6);
HALO2_CHECK_OFFSET(struct character_grenade_halo2, throw_speed, 0x14);
HALO2_CHECK_OFFSET(struct character_grenade_halo2, minimum_count, 0x34);
HALO2_CHECK_OFFSET(struct character_grenade_halo2, discard_chance, 0x38);

/* K s_actor_variant_entry */
struct character_variant_halo2
{
	long model_variant_override;
	short model_variant_index;
	short unknown06;
	long dialogue_name;
};
HALO2_CHECK_SIZE(struct character_variant_halo2, 0xC);

/* K s_character_definition: the character tag. Each block can come from
another parent */
struct character_definition_halo2
{
	unsigned char unknown00[8];
	long parent_index; /* the character it inherits from, or NONE */
	unsigned char unknown0c[0x10 - 0xC];
	long unit_definition_index;
	unsigned char unknown14[0x18 - 0x14];
	long creature_definition_index;
	unsigned char unknown1c[4];
	long style_tag_index;
	unsigned char unknown24[4];
	long substitute_character_index;
	struct tag_block_halo2 variants; /* character_variant_halo2 */
	struct character_block_halo2 general_settings; /* character_general_halo2 */
	struct character_block_halo2 vitality_settings; /* character_vitality_halo2 */
	struct character_block_halo2 substitution_chances;
	struct character_block_halo2 perception; /* character_perception_halo2 */
	struct character_block_halo2 looking_settings;
	struct character_block_halo2 movement_settings; /* character_movement_halo2 */
	/* picked by the style: swarm 0x28, wait 0x8, crouch 0x10, melee 0x40,
	evasion 0x14, cover 0x40, retreat 0x4C, tracking 0x14, search 0x24,
	idle animations 0xC bytes each (_character_halo2_style_*) */
	struct character_block_halo2 style_blocks[CHARACTER_HALO2_STYLE_BLOCK_COUNT];
	struct character_block_halo2 player_stare_delays;
	struct character_block_halo2 vehicle_settings;
	struct character_block_halo2 taunt_settings;
	struct character_block_halo2 weapons; /* character_weapon_halo2 */
	struct character_block_halo2 weapon_firing_patterns;
	struct character_block_halo2 grenades; /* character_grenade_halo2 */
	struct character_block_halo2 vehicle_entries;
};
HALO2_CHECK_OFFSET(struct character_definition_halo2, parent_index, 0x8);
HALO2_CHECK_OFFSET(struct character_definition_halo2, unit_definition_index, 0x10);
HALO2_CHECK_OFFSET(struct character_definition_halo2, creature_definition_index, 0x18);
HALO2_CHECK_OFFSET(struct character_definition_halo2, style_tag_index, 0x20);
HALO2_CHECK_OFFSET(struct character_definition_halo2, substitute_character_index, 0x28);
HALO2_CHECK_OFFSET(struct character_definition_halo2, variants, 0x2C);
HALO2_CHECK_OFFSET(struct character_definition_halo2, general_settings, 0x34);
HALO2_CHECK_OFFSET(struct character_definition_halo2, perception, 0x4C);
HALO2_CHECK_OFFSET(struct character_definition_halo2, movement_settings, 0x5C);
HALO2_CHECK_OFFSET(struct character_definition_halo2, style_blocks, 0x64);
HALO2_CHECK_OFFSET(struct character_definition_halo2, weapons, 0xCC);
HALO2_CHECK_OFFSET(struct character_definition_halo2, grenades, 0xDC);
HALO2_CHECK_SIZE(struct character_definition_halo2, 0xEC);

/* ---------- structures: the style tag */

/* K s_ai_style: picks entries of the character's style blocks and a weapon
range, and limits the behaviors and path links. Choices count from one;
zero uses the zero-based default_index */
struct ai_style_halo2
{
	unsigned char unknown00[0x20];
	short minimum_alertness_index;
	unsigned char unknown22[2];
	short default_index;
	unsigned char unknown26[0x28 - 0x26];
	/* crouch, evasion, cover, tracking, search, retreat, melee, wait, idle
	animation, weapon range, swarm */
	signed char block_indices[AI_STYLE_HALO2_CHOICE_COUNT];
	unsigned char unknown33[0x38 - 0x33];
	unsigned char allowed_behavior_bits[0x4C - 0x38];
	struct tag_block_halo2 path_link_masks; /* longs; only the first counts */
};
HALO2_CHECK_OFFSET(struct ai_style_halo2, minimum_alertness_index, 0x20);
HALO2_CHECK_OFFSET(struct ai_style_halo2, default_index, 0x24);
HALO2_CHECK_OFFSET(struct ai_style_halo2, block_indices, 0x28);
HALO2_CHECK_OFFSET(struct ai_style_halo2, allowed_behavior_bits, 0x38);
HALO2_CHECK_OFFSET(struct ai_style_halo2, path_link_masks, 0x4C);

/* ---------- structures: the globals tag's AI settings */

/* K s_ai_globals_definition */
struct ai_globals_definition_halo2
{
	real facing_enemy_threat;
	unsigned char unknown04[4];
	real off_axis_fire_threat;
	unsigned char unknown0c[4];
	real aimed_fire_threat;
	unsigned char unknown14[4];
	real point_blank_threat;
	unsigned char unknown1c[4];
	real recent_hit_threat;
	real heavy_shield_damage_threat;
	real light_body_damage_threat;
	real heavy_body_damage_threat;
	unsigned char unknown30[0x64 - 0x30];
	long dialogue_tag_index;
	long default_playback_label;
	unsigned char unknown6c[0x80 - 0x6C];
	real jump_speeds[AI_GLOBALS_HALO2_JUMP_HEIGHT_COUNT];
	real jump_heights[AI_GLOBALS_HALO2_JUMP_HEIGHT_COUNT];
	struct real_bounds_halo2 climb_height_bounds[AI_GLOBALS_HALO2_CLIMB_TYPE_COUNT];
	unsigned char unknownc8[0xE0 - 0xC8];
	struct real_bounds_halo2 vault_height_bounds[AI_GLOBALS_HALO2_VAULT_TYPE_COUNT];
	unsigned char unknownf0[0x120 - 0xF0];
	/* seconds: 0 out of sight when a target comes back, 1 out of sight on
	any tick, 2 an assault's length */
	struct tag_block_halo2 time_limits;
	unsigned char unknown128[0x158 - 0x128];
	real actor_threshold;
	real object_threshold;
	real player_combat_strength;
	real aggressive_pursuit_bonus;
};
HALO2_CHECK_SIZE(struct ai_globals_definition_halo2, 0x168);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, recent_hit_threat, 0x20);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, dialogue_tag_index, 0x64);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, jump_speeds, 0x80);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, climb_height_bounds, 0xB0);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, vault_height_bounds, 0xE0);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, time_limits, 0x120);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, actor_threshold, 0x158);
HALO2_CHECK_OFFSET(struct ai_globals_definition_halo2, aggressive_pursuit_bonus, 0x164);

/* ---------- structures: the scenario's squads */

/* K s_squad_starting_location: one place the squad can spawn; NONE for a
character, weapon or vehicle uses the squad's. Packed on two bytes */
#pragma pack(push, 2)
struct squad_starting_location_halo2
{
	long location_name; /* string id: scripts name actors and vehicles by it */
	struct path_node_position_halo2 position;
	real yaw; /* radians */
	real pitch;
	unsigned char flags; /* _squad_location_halo2_*_bit */
	unsigned char unknown1d[3];
	short character_type_index;
	short primary_weapon_index;
	short secondary_weapon_index;
	unsigned char unknown26[2];
	short vehicle_type_index;
	short vehicle_seat_mode;
	short grenade_type; /* one-based; zero takes the squad's */
	short creature_count;
	long variant; /* zero lets the character choose */
	long vehicle_variant;
	real movement_distance; /* a first move along the facing, if positive */
	short placement_index; /* the scenario's vehicle placement, or NONE */
	short movement_mode; /* 1 climbing, 2 takeoff */
	char command_script_name[32];
	short command_script_index;
	unsigned char unknown62[2];
};
#pragma pack(pop)
HALO2_CHECK_SIZE(struct squad_starting_location_halo2, 0x64);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, position, 0x4);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, yaw, 0x14);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, flags, 0x1C);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, character_type_index, 0x20);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, primary_weapon_index, 0x22);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, vehicle_type_index, 0x28);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, vehicle_seat_mode, 0x2A);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, grenade_type, 0x2C);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, variant, 0x30);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, movement_distance, 0x38);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, placement_index, 0x3C);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, movement_mode, 0x3E);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, command_script_name, 0x40);
HALO2_CHECK_OFFSET(struct squad_starting_location_halo2, command_script_index, 0x60);

/* K s_squad_placement_definition: a squad, its starting locations and their
defaults */
struct squad_definition_halo2
{
	char name[32];
	unsigned long flags; /* _squad_definition_halo2_*_bit */
	short team; /* zero lets the character choose */
	short parent; /* the squad group, or NONE */
	unsigned char unknown28[4];
	short normal_count; /* Easy and Normal; Heroic averages it with legendary_count */
	short legendary_count;
	short substitution_mode;
	unsigned char unknown32[2];
	short vehicle_type_index;
	short character_type_index;
	short starting_zone;
	unsigned char unknown3a[2];
	short primary_weapon_index;
	short secondary_weapon_index;
	short grenade_type; /* one-based; zero gives none */
	short order_index;
	long vehicle_variant;
	struct tag_block_halo2 starting_locations; /* squad_starting_location_halo2 */
	char command_script_name[32];
	short command_script_index;
	unsigned char unknown72[2];
};
HALO2_CHECK_SIZE(struct squad_definition_halo2, 0x74);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, flags, 0x20);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, team, 0x24);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, parent, 0x26);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, normal_count, 0x2C);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, substitution_mode, 0x30);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, vehicle_type_index, 0x34);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, character_type_index, 0x36);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, starting_zone, 0x38);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, primary_weapon_index, 0x3C);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, grenade_type, 0x40);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, order_index, 0x42);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, vehicle_variant, 0x44);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, starting_locations, 0x48);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, command_script_name, 0x50);
HALO2_CHECK_OFFSET(struct squad_definition_halo2, command_script_index, 0x70);

/* K s_squad_tree_group_definition */
struct squad_group_definition_halo2
{
	char name[32];
	short parent; /* or NONE */
	short order_index; /* or NONE */
};
HALO2_CHECK_SIZE(struct squad_group_definition_halo2, 0x24);
HALO2_CHECK_OFFSET(struct squad_group_definition_halo2, parent, 0x20);

/* K s_order_area_selection */
struct order_area_selection_halo2
{
	short type; /* 0 default, 1 search, 2 preferred */
	unsigned char unknown02[2];
	short zone_index;
	short entry_index;
};
HALO2_CHECK_SIZE(struct order_area_selection_halo2, 0x8);

/* K s_ai_order_trigger_reference */
struct order_trigger_reference_halo2
{
	unsigned long flags; /* bit 0 inverts */
	short trigger_index;
	short unknown06;
};
HALO2_CHECK_SIZE(struct order_trigger_reference_halo2, 0x8);

/* K s_ai_order_transition */
struct order_transition_halo2
{
	short next_order_index;
	short combine_mode; /* zero needs any trigger, the others all */
	real delay_seconds;
	short dialogue;
	short unknown0a;
	struct tag_block_halo2 triggers; /* order_trigger_reference_halo2 */
};
HALO2_CHECK_SIZE(struct order_transition_halo2, 0x14);
HALO2_CHECK_OFFSET(struct order_transition_halo2, triggers, 0xC);

/* K s_order_area_switch */
struct order_area_switch_halo2
{
	short combine_mode;
	short dialogue;
	struct tag_block_halo2 triggers;
};
HALO2_CHECK_SIZE(struct order_area_switch_halo2, 0xC);

/* K s_scenario_order: the squad's style, alertness and areas. Flags: bit 0
protects it from group orders, 1 keeps the squad awake, 4 targets a player,
5 borrows another squad's areas, 6 camouflage, 7 close in, 8 avoid vehicles */
struct scenario_order_halo2
{
	char name[32];
	short style_index; /* or NONE */
	unsigned char unknown22[2];
	unsigned long flags;
	short minimum_alertness; /* one-based; zero leaves it */
	unsigned char unknown2a[0x4C - 0x2A];
	short script_index;
	short area_squad_index;
	real area_reach;
	struct tag_block_halo2 areas; /* order_area_selection_halo2 */
	struct tag_block_halo2 alternate_areas;
	struct tag_block_halo2 switches; /* order_area_switch_halo2 */
	struct tag_block_halo2 path_link_masks;
	struct tag_block_halo2 transitions; /* order_transition_halo2 */
};
HALO2_CHECK_SIZE(struct scenario_order_halo2, 0x7C);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, style_index, 0x20);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, flags, 0x24);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, minimum_alertness, 0x28);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, script_index, 0x4C);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, areas, 0x54);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, alternate_areas, 0x5C);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, switches, 0x64);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, path_link_masks, 0x6C);
HALO2_CHECK_OFFSET(struct scenario_order_halo2, transitions, 0x74);

/* K s_firing_position_definition_view: a place to fight from */
struct firing_position_halo2
{
	real_point3d position;
	short binding_index;
	unsigned short flags;
	short area_index; /* NONE for dynamic positions */
	short cluster_index;
	long sector_index;
	real yaw;
	real pitch;
};
HALO2_CHECK_SIZE(struct firing_position_halo2, 0x20);
HALO2_CHECK_OFFSET(struct firing_position_halo2, flags, 0xE);
HALO2_CHECK_OFFSET(struct firing_position_halo2, area_index, 0x10);
HALO2_CHECK_OFFSET(struct firing_position_halo2, sector_index, 0x14);
HALO2_CHECK_OFFSET(struct firing_position_halo2, yaw, 0x18);

/* K s_firing_area: consecutive firing positions of a zone */
struct firing_area_halo2
{
	char name[32];
	unsigned long flags; /* bit 0 vehicles, bit 1 perches */
	struct path_node_position_halo2 center;
	real radius;
	short first;
	short count;
	unsigned long clusters[AI_HALO2_CLUSTER_MASK_WORDS];
	unsigned char unknown7c[4];
	struct tag_block_halo2 flight_links;
};
HALO2_CHECK_SIZE(struct firing_area_halo2, 0x88);
HALO2_CHECK_OFFSET(struct firing_area_halo2, center, 0x24);
HALO2_CHECK_OFFSET(struct firing_area_halo2, radius, 0x34);
HALO2_CHECK_OFFSET(struct firing_area_halo2, first, 0x38);
HALO2_CHECK_OFFSET(struct firing_area_halo2, clusters, 0x3C);
HALO2_CHECK_OFFSET(struct firing_area_halo2, flight_links, 0x80);

/* K s_scenario_firing_zone: the firing positions and areas of one
structure BSP */
struct firing_zone_halo2
{
	char name[32];
	unsigned char unknown20[4];
	short structure_index;
	unsigned char unknown26[2];
	struct tag_block_halo2 positions; /* firing_position_halo2 */
	struct tag_block_halo2 areas; /* firing_area_halo2 */
};
HALO2_CHECK_SIZE(struct firing_zone_halo2, 0x38);
HALO2_CHECK_OFFSET(struct firing_zone_halo2, structure_index, 0x24);
HALO2_CHECK_OFFSET(struct firing_zone_halo2, positions, 0x28);
HALO2_CHECK_OFFSET(struct firing_zone_halo2, areas, 0x30);

#endif
