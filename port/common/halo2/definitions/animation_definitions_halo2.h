/*
ANIMATION_DEFINITIONS_HALO2.H

Halo 2's model animation graphs ('jmad'): a skeleton's nodes, its clips
(each clip's frame count, movement format and the place of its data), and
the tree that finds a clip by mode, weapon class, weapon type and set, all
four string ids (string_ids_halo2.h). Kirk's notice
(K/include/animation/animation_graph_lookups.h):
	The graph groups animations by mode, weapon class and weapon type. A
	class contains types, and a weapon's definition names both. Each name
	can fall back to "any" (_string_id_any). set names a base animation, an
	overlay or a list of animations.

The records are the Xbox's. On MCC maps the graph and its clips are read
into Xbox-shaped copies (port/common/halo2/mcc/halo2_mcc_layouts.inc): MCC's
clips keep their data in the tag, so a copy has no resource and no first
frame (zero in the copy, which its flags and the graph's empty first frames
rule out), and MCC's graph has no
resources or first frames.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/include/animation/animation_graph_lookups.h (s_graph_tag, s_animation,
s_animation_data_sizes, s_animation_event, s_animation_sound_event,
s_graph_node, s_graph_entry, s_blend_screen, s_graph_inheritance,
s_graph_mode_entry, s_graph_weapon_type, s_graph_named_animation,
s_graph_set_entry, s_graph_transition_group, s_graph_transition,
s_graph_suspension_animation, s_graph_function_animation,
s_animation_first_frame, c_animation_in_graph),
K/include/animation/animation_cache.h (s_cache_resource) and
K/include/animation/animation_sampling.h (the node mask's words). Their
sizes are Kirk's element strides in animation_graph_lookups.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __ANIMATION_DEFINITIONS_HALO2_H
#define __ANIMATION_DEFINITIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "tag_links_halo2.h"

/* ---------- constants */

#define ANIMATION_GRAPH_HALO2_GROUP_TAG 0x6A6D6164UL /* 'jmad' */

enum
{
	/* K animation_sampling.h k_animation_node_mask_words */
	ANIMATION_HALO2_NODE_MASK_WORDS = 8,
	/* K animation_graph_lookups.h k_animation_is_in_resource_flag
	(s_animation.internal_flags) */
	ANIMATION_HALO2_IN_RESOURCE_FLAG = 0x10
};

/* K e_animation_movement (s_animation.frame_info_type): what each frame's
movement holds */
enum
{
	_animation_halo2_movement_none = 0,
	_animation_halo2_movement_xy,
	_animation_halo2_movement_xy_turn,
	_animation_halo2_movement_xyz_turn,
	NUMBER_OF_ANIMATION_HALO2_MOVEMENTS
};

/* ---------- structures */

/* a clip of a graph: NONE graph_index for the graph's own, otherwise an
inheritance's index (K c_animation_in_graph) */
struct animation_in_graph_halo2
{
	short graph_index;
	short index;
};
HALO2_CHECK_SIZE(struct animation_in_graph_halo2, 0x4);

/* K s_animation_event: something at a frame (a footstep); in a clip's
effect events the type is an index into the graph's effects */
struct animation_event_halo2
{
	short type;
	short frame;
};
HALO2_CHECK_SIZE(struct animation_event_halo2, 0x4);

/* K s_animation_sound_event */
struct animation_sound_event_halo2
{
	short sound; /* index in the graph's sounds, NONE none */
	short frame;
	long marker_name;
};
HALO2_CHECK_SIZE(struct animation_sound_event_halo2, 0x8);

/* K s_animation_data_sizes: the parts of a clip's data, in this order:
static data, animated data, static node flags, animated node flags,
movement, position keys */
struct animation_data_sizes_halo2
{
	signed char static_node_flags_size;
	signed char animated_node_flags_size;
	short movement_data_size;
	short position_data_size;
	short static_data_size;
	long additional_data_size;
	long animated_data_size;
};
HALO2_CHECK_SIZE(struct animation_data_sizes_halo2, 0x10);

/* K s_animation: one clip */
struct animation_halo2
{
	long name;
	byte unknown04[0xC];
	byte type; /* 0x10 K e_animation_type */
	signed char frame_info_type; /* _animation_halo2_movement_* */
	signed char blend_screen; /* index in blend_screens, NONE none */
	byte node_count;
	short frame_count; /* 0x14 */
	byte internal_flags; /* ANIMATION_HALO2_IN_RESOURCE_FLAG */
	byte unknown17;
	byte playback_flags; /* 0x18 */
	byte unknown19[3];
	real weight; /* 0x1c: a variant's cumulative threshold */
	byte unknown20[4];
	long resource_index; /* 0x24: the graph's resource, with the flag */
	long resource_offset; /* bytes into it */
	short first_frame_index; /* 0x2c NONE none */
	short loop_frame_index;
	short first_variant_index; /* 0x30 NONE on the first variant */
	short next_variant_index; /* NONE ends the list */
	long data_size; /* 0x34: the data in the tag (without the flag) */
	XPTR(byte) data;
	struct animation_data_sizes_halo2 sizes; /* 0x3c */
	struct tag_block_halo2 events; /* 0x4c animation_event_halo2 */
	struct tag_block_halo2 sound_events; /* 0x54 animation_sound_event_halo2 */
	struct tag_block_halo2 effect_events; /* 0x5c animation_event_halo2 */
	struct tag_block_halo2 object_space_parent_nodes; /* 0x64 */
};
HALO2_CHECK_OFFSET(struct animation_halo2, frame_count, 0x14);
HALO2_CHECK_OFFSET(struct animation_halo2, weight, 0x1C);
HALO2_CHECK_OFFSET(struct animation_halo2, resource_index, 0x24);
HALO2_CHECK_OFFSET(struct animation_halo2, first_frame_index, 0x2C);
HALO2_CHECK_OFFSET(struct animation_halo2, data_size, 0x34);
HALO2_CHECK_OFFSET(struct animation_halo2, sizes, 0x3C);
HALO2_CHECK_OFFSET(struct animation_halo2, events, 0x4C);
HALO2_CHECK_OFFSET(struct animation_halo2, object_space_parent_nodes, 0x64);
HALO2_CHECK_SIZE(struct animation_halo2, 0x6C);

/* K s_graph_node: a bone; NONE no link */
struct animation_graph_node_halo2
{
	long name;
	short next_sibling_index;
	short first_child_index;
	short parent_index;
	byte flags;
	byte joint_flags;
	byte unknown0c[0x14];
};
HALO2_CHECK_SIZE(struct animation_graph_node_halo2, 0x20);

/* K s_graph_entry: a sound or effect of the graph */
struct animation_graph_entry_halo2
{
	unsigned long group_tag;
	long tag_index;
	word flags;
	word unknown0a;
};
HALO2_CHECK_SIZE(struct animation_graph_entry_halo2, 0xC);

/* K s_blend_screen (s_aiming_screen): an aiming grid; radians per frame */
struct animation_blend_screen_halo2
{
	long name;
	real right_yaw_per_frame;
	real left_yaw_per_frame;
	short right_frame_count;
	short left_frame_count;
	real down_pitch_per_frame;
	real up_pitch_per_frame;
	short down_frame_count;
	short up_frame_count;
};
HALO2_CHECK_SIZE(struct animation_blend_screen_halo2, 0x1C);

/* K s_graph_inheritance: another graph whose clips this one uses */
struct animation_graph_inheritance_halo2
{
	unsigned long group_tag;
	long graph_tag_index;
	struct tag_block_halo2 node_map; /* short each: this graph's node */
	struct tag_block_halo2 node_map_flags; /* dword each */
	real root_z_scale;
	long flags;
};
HALO2_CHECK_SIZE(struct animation_graph_inheritance_halo2, 0x20);

/* K s_graph_mode_entry: a mode lists weapon classes, a class lists weapon
types, with the same record; the children are sorted by name */
struct animation_graph_mode_halo2
{
	long name;
	struct tag_block_halo2 children; /* modes: classes (this record); classes: animation_weapon_type_halo2 */
	struct tag_block_halo2 pairs; /* 8 bytes each */
};
HALO2_CHECK_SIZE(struct animation_graph_mode_halo2, 0x14);

/* K s_graph_named_animation */
struct animation_named_halo2
{
	long name;
	struct animation_in_graph_halo2 animation;
};
HALO2_CHECK_SIZE(struct animation_named_halo2, 0x8);

/* K s_graph_set_entry_item, s_graph_set_entry */
struct animation_set_item_halo2
{
	struct tag_block_halo2 animations; /* animation_in_graph_halo2 */
};
HALO2_CHECK_SIZE(struct animation_set_item_halo2, 0x8);

struct animation_set_halo2
{
	long name;
	struct tag_block_halo2 items; /* animation_set_item_halo2 */
};
HALO2_CHECK_SIZE(struct animation_set_halo2, 0xC);

/* K s_graph_transition */
struct animation_transition_halo2
{
	byte unknown00[4];
	long destination_mode;
	long destination_set;
	signed char event_kind;
	byte unknown0d;
	signed char destination_key_0;
	signed char destination_key_1;
	struct animation_in_graph_halo2 animation;
};
HALO2_CHECK_SIZE(struct animation_transition_halo2, 0x14);

/* K s_graph_transition_group: the transitions from a set */
struct animation_transition_group_halo2
{
	byte unknown00[4];
	long name;
	byte unknown08[2];
	signed char source_key_0;
	signed char source_key_1;
	struct tag_block_halo2 transitions; /* animation_transition_halo2 */
};
HALO2_CHECK_SIZE(struct animation_transition_group_halo2, 0x14);

/* K s_graph_weapon_type: its clips by name (sorted), overlays, sets and
transitions, with the resources they need */
struct animation_weapon_type_halo2
{
	long name;
	struct tag_block_halo2 named_animations; /* animation_named_halo2, sorted */
	struct tag_block_halo2 overlays; /* animation_named_halo2, sorted */
	struct tag_block_halo2 sets; /* animation_set_halo2, sorted */
	struct tag_block_halo2 transition_groups; /* animation_transition_group_halo2 */
	struct tag_block_halo2 urgent_resources; /* long each */
	struct tag_block_halo2 resources; /* long each */
};
HALO2_CHECK_OFFSET(struct animation_weapon_type_halo2, sets, 0x14);
HALO2_CHECK_SIZE(struct animation_weapon_type_halo2, 0x34);

/* K s_graph_suspension_animation */
struct animation_suspension_halo2
{
	long set_id;
	struct animation_in_graph_halo2 animation;
	long marker_name;
	real ray_offset;
	real extension_depth;
	real compression_depth;
	long damage_region_name;
	real damaged_ray_offset;
	real damaged_extension_depth;
	real damaged_compression_depth;
};
HALO2_CHECK_SIZE(struct animation_suspension_halo2, 0x28);

/* K s_graph_function_animation */
struct animation_function_halo2
{
	long name;
	struct animation_in_graph_halo2 animation;
	short unknown08;
	short kind; /* 0 a frame by the value, 1 over time weighted by it */
	long value_name;
	byte unknown10[4];
};
HALO2_CHECK_SIZE(struct animation_function_halo2, 0x14);

/* K s_animation_first_frame: a clip's saved root at its start */
struct animation_first_frame_halo2
{
	short rotation[4];
	real_point3d position;
	real scale;
};
HALO2_CHECK_SIZE(struct animation_first_frame_halo2, 0x18);

/* K s_cache_resource (animation_cache.h): a graph's block of clip data in
the map (Xbox) */
struct animation_resource_halo2
{
	long read_tag;
	long size;
	unsigned long location;
	long block_index;
	long streamed;
};
HALO2_CHECK_SIZE(struct animation_resource_halo2, 0x14);

/* 'jmad' (K s_graph_tag) */
struct animation_graph_halo2
{
	byte unknown00[0xC];
	struct tag_block_halo2 nodes; /* 0x0c animation_graph_node_halo2 */
	struct tag_block_halo2 sounds; /* 0x14 animation_graph_entry_halo2 */
	struct tag_block_halo2 effects; /* 0x1c animation_graph_entry_halo2 */
	struct tag_block_halo2 blend_screens; /* 0x24 animation_blend_screen_halo2 */
	struct tag_block_halo2 animations; /* 0x2c animation_halo2 */
	struct tag_block_halo2 modes; /* 0x34 animation_graph_mode_halo2, sorted */
	struct tag_block_halo2 suspension_animations; /* 0x3c */
	struct tag_block_halo2 function_animations; /* 0x44 */
	struct tag_block_halo2 inheritance; /* 0x4c */
	struct tag_block_halo2 weapons; /* 0x54: (weapon type, weapon class) pairs sorted by type */
	unsigned long left_arm_node_mask[ANIMATION_HALO2_NODE_MASK_WORDS]; /* 0x5c */
	unsigned long right_arm_node_mask[ANIMATION_HALO2_NODE_MASK_WORDS]; /* 0x7c */
	byte unknown9c[0xAC - 0x9C];
	struct tag_block_halo2 resources; /* 0xac animation_resource_halo2 (Xbox) */
	struct tag_block_halo2 first_frames; /* 0xb4 animation_first_frame_halo2 */
};
HALO2_CHECK_OFFSET(struct animation_graph_halo2, nodes, 0xC);
HALO2_CHECK_OFFSET(struct animation_graph_halo2, animations, 0x2C);
HALO2_CHECK_OFFSET(struct animation_graph_halo2, modes, 0x34);
HALO2_CHECK_OFFSET(struct animation_graph_halo2, inheritance, 0x4C);
HALO2_CHECK_OFFSET(struct animation_graph_halo2, weapons, 0x54);
HALO2_CHECK_OFFSET(struct animation_graph_halo2, left_arm_node_mask, 0x5C);
HALO2_CHECK_OFFSET(struct animation_graph_halo2, right_arm_node_mask, 0x7C);
HALO2_CHECK_OFFSET(struct animation_graph_halo2, resources, 0xAC);
HALO2_CHECK_SIZE(struct animation_graph_halo2, 0xBC);

#endif

#endif
