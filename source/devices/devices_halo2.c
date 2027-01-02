/*
DEVICES_HALO2.C

Halo 2's devices: the groups, power and position, the machines (doors,
platforms, gears), the controls and the light fixtures, the device
functions and the scripts' device functions. devices_halo2.h says what
they are.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors); each function cites
its original in K/src/objects/devices.cpp, device_position_snap.cpp,
machine_object_type.cpp, machine_door_automation.cpp, device_control.cpp,
scenario_light_fixtures.cpp, K/src/base/math/motion_smoothing.cpp and
K/src/scripts/hs_game_evaluators.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_nodes_halo2.h"
#include "objects/object_markers_halo2.h"
#include "devices/devices_halo2.h"
#include "animations/animation_state_halo2.h"
#include "animations/animation_graph_halo2.h"
#include "units/units_halo2.h"
#include "effects/effects_halo2.h"
#include "sound/sound_halo2.h"
#include "physics/physlib_halo2.h"
#include "cache/cache_files_halo2.h"
#include "hs/hs_runtime_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the host's file, for the trace (platform_host_files.c) */
FILE *platform_host_fopen(char const *path, char const *mode);

/* ---------- constants */

enum
{
	/* K devices.cpp */
	DEVICE_HALO2_PLACEMENT_INITIALLY_OPEN_FLAG = 0x1,
	DEVICE_HALO2_PLACEMENT_INITIALLY_UNPOWERED_FLAG = 0x2,
	DEVICE_HALO2_PLACEMENT_SINGLE_CHANGE_FLAG = 0x4,
	DEVICE_HALO2_PLACEMENT_COPIED_FLAG = 0x8,
	DEVICE_HALO2_PLACEMENT_INOPERABLE_FLAG = 0x10,
	DEVICE_HALO2_PLACEMENT_GROUP_FLAGS_SHIFT = 2,
	SCENARIO_DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG = 0x1,
	SCENARIO_DEVICE_GROUP_HALO2_SIZE = 0x28,
	DEVICE_DEFINITION_HALO2_POSITION_WRAPS_FLAG = 0x1,

	/* K machine_object_type.cpp */
	SCENARIO_MACHINE_HALO2_NOT_AUTOMATIC_FLAG = 0x1,
	SCENARIO_MACHINE_HALO2_ONE_SIDED_FLAG = 0x2,
	SCENARIO_MACHINE_HALO2_LOCK_OVERRIDE_FLAG = 0x4,
	SCENARIO_MACHINE_HALO2_OPEN_ON_MELEE_FLAG = 0x8,
	SCENARIO_MACHINE_HALO2_ONE_SIDED_FOR_PLAYER_FLAG = 0x10,
	SCENARIO_MACHINE_HALO2_DISABLE_AUTOMATIC_CLOSING_FLAG = 0x20,
	MACHINE_HALO2_DOOR_CHECK_TICK_MASK = 3,
	MACHINE_HALO2_MAXIMUM_NEARBY_UNITS = 16,
	MACHINE_HALO2_DOOR_OPEN_TICKS_START = -3,
	MACHINE_HALO2_DYNAMIC_LIGHTING_FLAG = 0x800,
	MACHINE_HALO2_STATIC_LIGHTING_FLAG = 0x1000,
	MACHINE_HALO2_STATIC_LIGHTING_SIDEWAYS_FLAG = 0x2000,
	MACHINE_DEFINITION_HALO2_USES_STATIC_LIGHTING_BIT = 2,
	VEHICLE_DEFINITION_HALO2_OPENS_AUTOMATIC_DOORS_BIT = 20,
	UNIT_DEFINITION_HALO2_EXCLUDES_AUTOMATIC_DOORS_BIT = 14,
	OBJECT_HALO2_HAS_PATHFINDING_BIT = 22,
	OBJECT_HALO2_SKIP_PATHFINDING_OBSTACLE_BIT = 23,

	/* K machine_pathfinding_policy.h */
	_machine_tag_halo2_pathfinding_obstacle = 0,
	_machine_tag_halo2_pathfinding_object,
	_machine_tag_halo2_pathfinding_skip_obstacle,
	_machine_halo2_pathfinding_skip_obstacle = 0,
	_machine_halo2_pathfinding_object,
	_machine_halo2_pathfinding_obstacle,
	_machine_halo2_pathfinding_default,

	/* K device_control.cpp */
	_control_halo2_toggle_switch = 0,
	_control_halo2_on_button,
	_control_halo2_off_button,
	_control_halo2_call_button,
	_control_halo2_trigger_touch = 0,
	SCENARIO_CONTROL_HALO2_USABLE_FROM_BOTH_SIDES_FLAG = 0x1,
	SCENARIO_CONTROL_HALO2_COPIED_TO_LIVE_FLAG = 0x10,
	CONTROL_HALO2_USABLE_FROM_BOTH_SIDES_FLAG = 0x1,
	CONTROL_HALO2_COPIED_FROM_PLACEMENT_FLAG = 0x2,

	EFFECT_HALO2_TAG = 0x65666665, /* 'effe' */
	SOUND_HALO2_TAG = 0x736E6421, /* 'snd!' */
};

#define DEVICE_HALO2_EPSILON 0.0001f           /* K k_real_epsilon */
#define DEVICE_HALO2_MOTION_EPSILON 0.000001f  /* K k_device_motion_epsilon */
#define DEVICE_HALO2_OPEN_FUNCTION_THRESHOLD 0.9f
#define CONTROL_HALO2_ON_THRESHOLD 0.5f
#define MACHINE_HALO2_LOCK_FLAGS (MACHINE_HALO2_NOT_AUTOMATIC_FLAG | MACHINE_HALO2_ONE_SIDED_FLAG | \
	MACHINE_HALO2_ONE_SIDED_FOR_PLAYER_FLAG)

/* ---------- structures */

/* K s_device_definition: the device tag after the object's */
struct device_definition_halo2
{
	struct object_definition_halo2 object;
	unsigned char flags_low;
	unsigned char unknown0bd[3];
	real power_speed;
	real power_acceleration;
	real position_speed;
	real position_acceleration;
	real depowered_position_speed;
	real depowered_position_acceleration;
	unsigned char unknown0d8[4];
	struct tag_reference_halo2 opening_effect;
	struct tag_reference_halo2 closing_effect;
	struct tag_reference_halo2 opened_effect;
	struct tag_reference_halo2 closed_effect;
	struct tag_reference_halo2 power_off_effect;
	struct tag_reference_halo2 power_on_effect;
	real delay_seconds;
	struct tag_reference_halo2 delay_effect;
};
HALO2_CHECK_OFFSET(struct device_definition_halo2, power_speed, 0xC0);
HALO2_CHECK_OFFSET(struct device_definition_halo2, opening_effect, 0xDC);
HALO2_CHECK_OFFSET(struct device_definition_halo2, delay_seconds, 0x10C);
HALO2_CHECK_OFFSET(struct device_definition_halo2, delay_effect, 0x110);

/* K s_machine_definition */
struct machine_definition_halo2
{
	struct device_definition_halo2 device;
	unsigned char unknown118[0x118 - sizeof(struct device_definition_halo2)];
	real automatic_activation_radius;
	short type;                      /* _machine_halo2_* */
	unsigned short flags;            /* MACHINE_DEFINITION_HALO2_*_BIT */
	real door_open_seconds;
	real obstruction_when_closed;
	real obstruction_when_open;
	unsigned char unknown12c[4];
	short pathfinding_policy;
};
HALO2_CHECK_OFFSET(struct machine_definition_halo2, automatic_activation_radius, 0x118);
HALO2_CHECK_OFFSET(struct machine_definition_halo2, door_open_seconds, 0x120);
HALO2_CHECK_OFFSET(struct machine_definition_halo2, pathfinding_policy, 0x130);

/* K s_control_definition_view */
struct control_definition_halo2
{
	struct device_definition_halo2 device;
	unsigned char unknown118[0x11C - sizeof(struct device_definition_halo2)];
	short type;                      /* _control_halo2_* */
	short trigger;
	real call_value;
	long prompt_string_id;
	struct tag_reference_halo2 on_effect;
	struct tag_reference_halo2 off_effect;
	struct tag_reference_halo2 deny_effect;
};
HALO2_CHECK_OFFSET(struct control_definition_halo2, type, 0x11C);
HALO2_CHECK_OFFSET(struct control_definition_halo2, on_effect, 0x128);
HALO2_CHECK_OFFSET(struct control_definition_halo2, deny_effect, 0x138);

/* K s_device_placement, s_scenario_machine_placement,
s_scenario_control_view, s_scenario_light_fixture_view */
struct device_placement_halo2
{
	unsigned char unknown00[0x34];
	short power_group_index;
	short position_group_index;
	unsigned long flags;             /* DEVICE_HALO2_PLACEMENT_*_FLAG */
};
HALO2_CHECK_SIZE(struct device_placement_halo2, 0x3C);

struct machine_placement_halo2
{
	struct device_placement_halo2 device;
	unsigned long flags;             /* SCENARIO_MACHINE_HALO2_*_FLAG */
	struct tag_block_halo2 bsp_entries;
};
HALO2_CHECK_SIZE(struct machine_placement_halo2, 0x48);

struct control_placement_halo2
{
	struct device_placement_halo2 device;
	unsigned long flags;
	short hud_override_string_list_index;
};

struct light_fixture_placement_halo2
{
	struct device_placement_halo2 device;
	real_rgb_color color;
	real intensity;
	real falloff_angle;
	real cutoff_angle;
};

/* K s_control_object_view, s_light_fixture_object_view */
struct control_halo2
{
	struct device_halo2 device;
	unsigned long flags;             /* CONTROL_HALO2_*_FLAG */
	short hud_override_index;
	unsigned char pad[2];
};

struct light_fixture_halo2
{
	struct device_halo2 device;
	real_rgb_color color;
	real intensity;
	real falloff_angle;
	real cutoff_angle;
};

typedef char devices_halo2_device_size_check[sizeof(struct device_halo2) == DEVICE_HALO2_SIZE ? 1 : -1];
typedef char devices_halo2_machine_size_check[sizeof(struct machine_halo2) == MACHINE_HALO2_SIZE ? 1 : -1];
typedef char devices_halo2_channels_check[offsetof(struct device_halo2, channels) == 0x18C ? 1 : -1];
typedef char devices_halo2_control_size_check[sizeof(struct control_halo2) == 0x1D4 ? 1 : -1];
typedef char devices_halo2_light_size_check[sizeof(struct light_fixture_halo2) == 0x1E4 ? 1 : -1];

/* ---------- globals */

static struct
{
	boolean on;
	FILE *file;
	unsigned long hash;
	long lines;
	/* what each object slot printed last (its id, then the values) */
	long last_id[OBJECTS_HALO2_CAPACITY];
	unsigned long last_hash[OBJECTS_HALO2_CAPACITY];
	/* the last unit that asked each door to open (NONE) */
	long opener[OBJECTS_HALO2_CAPACITY];
	boolean nodes;
} devices_halo2_trace;

static struct
{
	long group_requests;             /* accepted */
	long doors_opened_by_units;
	long effects_started;
	long sounds_started;
} devices_halo2_counts;

/* ---------- private code: access */

static struct data_halo2_array *device_groups_halo2_array(
	void)
{
	struct data_halo2_array *groups = objects_halo2_globals.device_groups;

	return groups && groups->valid ? groups : NULL;
}

struct device_group_halo2 *device_group_halo2_get(
	long group_index)
{
	struct data_halo2_array *groups = device_groups_halo2_array();

	/* K DEVICE_GROUP_GET reads the slot unchecked; NONE or a free slot
	gives NULL here */
	if (!groups || group_index == NONE)
		return NULL;
	return data_halo2_datum_get_absolute(groups, group_index & 0xFFFF);
}

struct device_halo2 *device_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || !(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_DEVICE_MASK))
		return NULL;
	return (struct device_halo2 *)object_halo2_get(object_index);
}

struct machine_halo2 *machine_halo2_get(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	if (!header || header->type != _object_halo2_machine)
		return NULL;
	return (struct machine_halo2 *)object_halo2_get(object_index);
}

static struct device_definition_halo2 const *device_halo2_definition(
	struct device_halo2 const *device)
{
	return tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, device->object.definition_index);
}

static real device_halo2_seconds_per_tick(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time->seconds_per_tick : 1.0f / 30.0f;
}

static long device_halo2_game_time(
	void)
{
	struct main_halo2_game_time const *time = main_halo2_game_time();

	return time ? time->game_time : 0;
}

static struct animation_state_halo2 *device_halo2_animation_state(
	struct device_halo2 *device)
{
	if (device->object.animation_state.offset == NONE)
		return NULL;
	return (struct animation_state_halo2 *)((unsigned char *)device + device->object.animation_state.offset);
}

/* K device_channel_valid */
static boolean device_halo2_channel_valid(
	struct animation_channel_halo2 const *channel)
{
	return channel->graph_tag_index != NONE && channel->animation_id.index != NONE;
}

static void device_halo2_motion_clear(
	struct device_motion_halo2 *motion)
{
	motion->position = 0.0f;
	motion->velocity = 0.0f;
	motion->start = 0.0f;
	motion->target = 0.0f;
	motion->cruise_velocity = 0.0f;
	motion->acceleration_boundary = 0.0f;
	motion->deceleration_boundary = 0.0f;
}

/* K real_approach_with_acceleration (motion_smoothing.cpp @retail
0x11eed0) */
static boolean device_halo2_real_approach_with_acceleration(
	real *position,
	real *velocity,
	real target,
	real time_step,
	real speed_limit,
	real acceleration_limit,
	boolean wrap,
	real lo,
	real hi)
{
	real initial_velocity = *velocity;
	real initial_position = *position;
	real speed_limit_squared = speed_limit * speed_limit;
	real distance = target - initial_position;
	real acceleration_margin, snap_distance;
	real next_velocity, next_position;
	boolean reached = FALSE;

	if (wrap)
	{
		real half_range = (hi - lo) * 0.5f;

		if (distance > half_range)
			distance -= half_range * 2.0f;
		else if (0.0f - half_range > distance)
			distance = half_range * 2.0f + distance;
	}
	acceleration_margin = time_step * time_step * acceleration_limit;
	snap_distance = time_step * speed_limit;
	if (!(acceleration_margin > snap_distance))
		snap_distance = acceleration_margin;
	if (snap_distance >= (real)fabs(distance - initial_velocity * time_step))
	{
		next_velocity = 0.0f;
		next_position = target;
		if (lo > next_position)
			next_position = lo;
		else if (next_position > hi)
			next_position = hi;
		reached = TRUE;
	}
	else
	{
		real desired_velocity = (real)fabs(distance) * acceleration_limit * 2.0f >= speed_limit_squared ? speed_limit :
			(real)sqrt(fabs(distance) * acceleration_limit * 2.0f);
		real accel, velocity_change;

		if (0.0f > distance)
			desired_velocity = 0.0f - desired_velocity;
		accel = (desired_velocity - initial_velocity) / time_step;
		if ((real)fabs(accel) > acceleration_limit)
		{
			long sign = accel != 0.0f ? (0.0f > accel ? -1 : 1) : 0;

			accel = (real)sign * acceleration_limit;
		}
		velocity_change = accel * time_step;
		next_velocity = velocity_change + initial_velocity;
		/* (K: the original adds the half change) */
		next_position = (velocity_change * 0.5f + next_velocity) * time_step + initial_position;
		if (wrap)
		{
			if (lo > next_position)
				next_position = hi - lo + next_position;
			else if (next_position > hi)
				next_position = next_position - (hi - lo);
		}
		if (lo > next_position)
			next_position = lo;
		else if (next_position > hi)
			next_position = hi;
	}
	*velocity = next_velocity;
	*position = next_position;
	return reached;
}

/* ---------- private code: effects */

/* K device_play_effect (@retail 0x107980): an effect at the device with
its position and power as the scales, or a sound at it (K
sound_play_on_node at node NONE: the object's place) */
static void device_halo2_play_effect(
	long object_index,
	long tag_index)
{
	struct device_halo2 *device = device_halo2_get(object_index);

	if (tag_index == NONE || !device)
		return;
	if (cache_files_halo2_tag_is_group(tag_index, EFFECT_HALO2_TAG))
	{
		struct effect_owner_halo2 owner;

		owner.object_index = device->object.owner_object_index;
		owner.player_index = device->object.credited_player_index;
		owner.team = device->object.owner_team;
		owner.pad = 0;
		effects_halo2_new_on_object(tag_index, &owner, object_index, device->position, device->power);
		devices_halo2_counts.effects_started++;
	}
	else if (cache_files_halo2_tag_is_group(tag_index, SOUND_HALO2_TAG))
	{
		real_point3d origin;
		real_vector3d forward = { { 1.0f, 0.0f, 0.0f } };

		object_halo2_world_position(object_index, &origin);
		sound_halo2_play_at_position(tag_index, object_index, &origin, &forward, 1.0f);
		devices_halo2_counts.sounds_started++;
	}
}

/* ---------- private code: animation */

/* K device_channel_play (inlined in device_play_position_animation
@retail 0x1086e0 and device_play_power_animation @retail 0x1087c0): the
clip of that name, else an overlay of that name for the current class */
static boolean device_halo2_channel_play(
	long name,
	long device_index,
	short channel_index)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct animation_state_halo2 *state;
	struct animation_channel_halo2 *channel;
	long const current = string_id_halo2_resolve(_halo2_string_id_current);
	boolean result;

	if (!device || !(state = device_halo2_animation_state(device)))
		return FALSE;
	channel = &device->channels[channel_index];
	result = animation_state_halo2_channel_play_named(state, channel, name, ANIMATION_CHANNEL_HALO2_INTERPOLATES_FLAG);
	if (!result)
		result = animation_state_halo2_overlay_play(state, channel, ANIMATION_CHANNEL_HALO2_INTERPOLATES_FLAG, name, current,
			current);
	object_halo2_wake(device_index);
	return result;
}

static boolean device_halo2_play_position_animation(
	long name,
	long device_index)
{
	return device_halo2_channel_play(name, device_index, _device_halo2_channel_position);
}

static boolean device_halo2_play_power_animation(
	long name,
	long device_index)
{
	return device_halo2_channel_play(name, device_index, _device_halo2_channel_power);
}

/* ---------- public code: groups */

/* K device_group_from_scenario_index (@retail 0x1070d0) */
static long device_group_halo2_from_scenario_index(
	short group_index)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct data_halo2_array *groups = device_groups_halo2_array();
	long count = scenario ? scenario->device_groups.count : 0;
	long pinned = group_index < 0 ? 0 : (group_index > count - 1 ? count - 1 : group_index);
	struct device_group_halo2 *group;
	long result;

	if (pinned != group_index || !groups)
		return NONE;
	result = data_halo2_index_to_datum_index(groups, group_index);
	group = device_group_halo2_get(result);
	if (!group || (group->flags & DEVICE_GROUP_HALO2_PRIVATE_FLAG))
		return NONE;
	return result;
}

/* K device_groups_create_from_scenario (@retail 0x107a30) */
void device_groups_halo2_create_from_scenario(
	void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct data_halo2_array *groups = device_groups_halo2_array();
	long i;

	if (!scenario || !groups)
		return;
	for (i = 0; i < scenario->device_groups.count; i++)
	{
		unsigned char const *scenario_group = tag_block_halo2_element(&scenario->device_groups, i,
			SCENARIO_DEVICE_GROUP_HALO2_SIZE);
		unsigned short flags = 0;
		real value;
		long group_index;

		if (!scenario_group)
			continue;
		if (scenario_group[0x24] & SCENARIO_DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG)
			flags = DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG;
		memcpy(&value, scenario_group + 0x20, sizeof(value));
		group_index = data_halo2_datum_new(groups);
		if (group_index != NONE)
		{
			struct device_group_halo2 *group = device_group_halo2_get(group_index);

			group->value = value;
			group->initial_value = value;
			group->flags = flags;
		}
	}
}

static long device_group_halo2_allocate(
	real value,
	unsigned short flags)
{
	struct data_halo2_array *groups = device_groups_halo2_array();
	long group_index = groups ? data_halo2_datum_new(groups) : NONE;

	if (group_index != NONE)
	{
		struct device_group_halo2 *group = device_group_halo2_get(group_index);

		group->value = value;
		group->initial_value = value;
		group->flags = flags;
	}
	return group_index;
}

/* K device_mark_moved (@retail 0x107520) */
void device_halo2_mark_moved(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 *object = object_halo2_get(object_index);
	long child;

	if (!header || !object)
		return;
	if (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_DEVICE_MASK)
	{
		((struct device_halo2 *)object)->flags |= DEVICE_HALO2_MOVED_FLAG;
		object_halo2_wake(object_index);
	}
	for (child = object->first_child_index; child != NONE; child = object_halo2_get(child)->next_sibling_index)
		device_halo2_mark_moved(child);
}

/* K device_group_snap_value (@retail 0x107430) */
void device_group_halo2_snap_value(
	long group_index,
	real value)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	struct device_group_halo2 *group = device_group_halo2_get(group_index);
	long index;

	if (group_index == NONE || !group || !headers)
		return;
	if (0.0f > value)
		value = 0.0f;
	else if (value > 1.0f)
		value = 1.0f;
	group->value = value;
	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		struct device_halo2 *device = device_halo2_get(index);

		if (!device)
			continue;
		if (device->power_group_index == group_index)
		{
			device_halo2_mark_moved(index);
			device->power = value;
			device->power_velocity = 0.0f;
			object_halo2_wake(index);
		}
		if (device->position_group_index == group_index)
		{
			device_halo2_mark_moved(index);
			device->position = value;
			device->position_velocity = 0.0f;
			object_halo2_wake(index);
		}
	}
}

/* K device_group_request_value (@retail 0x1071e0). (The host's mark of a
position group for the network comes with the simulation entities) */
boolean device_group_halo2_request_value(
	long group_index,
	real value)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	struct device_group_halo2 *group;
	long index;

	if (0.0f > value)
		value = 0.0f;
	else if (value > 1.0f)
		value = 1.0f;
	if (group_index == NONE || !(group = device_group_halo2_get(group_index)) || !headers)
		return FALSE;
	if (group->value == value ||
		((group->flags & DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG) && (group->flags & DEVICE_GROUP_HALO2_CHANGED_FLAG)))
	{
		return FALSE;
	}
	group->flags |= DEVICE_GROUP_HALO2_CHANGED_FLAG;
	group->value = value;
	devices_halo2_counts.group_requests++;
	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		struct device_halo2 *device = device_halo2_get(index);
		struct device_definition_halo2 const *definition;

		if (!device)
			continue;
		definition = device_halo2_definition(device);
		if (device->power_group_index == group_index)
		{
			if (definition)
				device_halo2_play_effect(index, value > 0.0f ? definition->power_on_effect.index : definition->power_off_effect.index);
			object_halo2_wake(index);
		}
		if (device->position_group_index == group_index)
			object_halo2_wake(index);
	}
	return TRUE;
}

/* K device_group_set_single_change (@retail 0x107630) */
void device_group_halo2_set_single_change(
	long group_index,
	boolean single_change)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	struct device_group_halo2 *group = device_group_halo2_get(group_index);
	long index;

	if (group_index == NONE || !group || !headers)
		return;
	if (single_change)
		group->flags |= DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG;
	else
		group->flags &= (unsigned short)~DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG;
	group->flags &= (unsigned short)~DEVICE_GROUP_HALO2_CHANGED_FLAG;
	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		struct device_halo2 *device = device_halo2_get(index);

		if (device && (device->power_group_index == group_index || device->position_group_index == group_index))
			object_halo2_wake(index);
	}
}

/* K device_groups_reset (@retail 0x1073c0) */
void device_groups_halo2_reset(
	void)
{
	struct data_halo2_array *groups = device_groups_halo2_array();
	long index;

	if (!groups)
		return;
	for (index = data_halo2_next_index(groups, NONE); index != NONE; index = data_halo2_next_index(groups, index))
	{
		struct device_group_halo2 *group = data_halo2_datum_get(groups, index);

		device_group_halo2_snap_value(index, group->initial_value);
		group->flags &= (unsigned short)~DEVICE_GROUP_HALO2_CHANGED_FLAG;
	}
}

/* ---------- public code: devices */

/* K device_request_position (@retail 0x107140) */
boolean device_halo2_request_position(
	long device_index,
	real value)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	boolean result = FALSE;

	if (!device)
		return FALSE;
	if (device->position_group_index != NONE)
		result = device_group_halo2_request_value(device->position_group_index, value);
	object_halo2_wake(device_index);
	return result;
}

/* K device_snap_position (device_position_snap.cpp @retail 0x107370) */
void device_halo2_snap_position(
	long device_index,
	real value)
{
	struct device_halo2 *device = device_halo2_get(device_index);

	if (!device)
		return;
	if (device->position_group_index != NONE)
		device_group_halo2_snap_value(device->position_group_index, value);
	device->flags |= DEVICE_HALO2_FORCE_UPDATE_FLAG;
	object_halo2_wake(device_index);
}

/* K device_switch_power (@retail 0x107190) */
void device_halo2_switch_power(
	long device_index,
	real value)
{
	struct device_halo2 *device = device_halo2_get(device_index);

	if (!device)
		return;
	device_halo2_mark_moved(device_index);
	device->power = value;
	object_halo2_wake(device_index);
	device_group_halo2_request_value(device->power_group_index, value);
}

/* K device_can_be_operated (@retail 0x107870) */
boolean device_halo2_can_be_operated(
	long device_index)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct device_group_halo2 *position_group, *power_group;
	boolean active = TRUE;

	if (!device || device->position_group_index == NONE)
		return FALSE;
	position_group = device_group_halo2_get(device->position_group_index);
	power_group = device_group_halo2_get(device->power_group_index);
	if (!position_group || !power_group)
		return FALSE;
	if ((position_group->flags & DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG) && (position_group->flags & DEVICE_GROUP_HALO2_CHANGED_FLAG))
		active = FALSE;
	if (device->flags & DEVICE_HALO2_INOPERABLE_FLAG)
		active = FALSE;
	return power_group->value != 1.0f ? FALSE : active;
}

/* K device_change_power_animation (@retail 0x108530) */
boolean device_halo2_change_power_animation(
	long device_index,
	long name)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	boolean result;

	if (!device || !device_halo2_animation_state(device))
		return FALSE;
	device_halo2_motion_clear(&device->power_motion);
	result = device_halo2_play_power_animation(name, device_index);
	if (!result)
		device_halo2_play_power_animation(string_id_halo2_resolve(_halo2_weapon_function_switch), device_index);
	object_halo2_wake(device_index);
	if (result)
		device->flags |= DEVICE_HALO2_SCRIPTED_POWER_FLAG;
	else
		device->flags &= ~DEVICE_HALO2_SCRIPTED_POWER_FLAG;
	return result;
}

/* K device_change_position_animation (@retail 0x107ed0). (K's carrying
of an unattached device to the old script's last root pose, with its
stored poses, and the speed the new clip inherits need the clips' root
matrices, which come with the root motion: here the device stays where it
is and the new motion starts at rest) */
boolean device_halo2_change_position_animation(
	long device_index,
	long name,
	real blend_seconds)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct device_definition_halo2 const *definition;
	struct model_definition_halo2 const *model;
	boolean result;

	if (!device || !(definition = device_halo2_definition(device)) || definition->object.model.index == NONE)
		return FALSE;
	model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->object.model.index);
	if (!model || model->render_model_index == NONE || !device_halo2_animation_state(device))
		return FALSE;
	device_halo2_motion_clear(&device->position_motion);
	device->position = 0.0f;
	device->position_velocity = 0.0f;
	if (blend_seconds > 0.0f && device->object.orientations.size > 0)
		object_halo2_blend_node_orientations(device_index, blend_seconds);
	result = device_halo2_play_position_animation(name, device_index);
	if (!result)
		device_halo2_play_position_animation(string_id_halo2_resolve(_halo2_device_string_position), device_index);
	object_halo2_wake(device_index);
	object_halo2_refresh_nodes(device_index);
	device->flags |= DEVICE_HALO2_MOVED_FLAG;
	if (result)
		device->flags |= DEVICE_HALO2_SCRIPTED_POSITION_FLAG;
	else
		device->flags &= ~DEVICE_HALO2_SCRIPTED_POSITION_FLAG;
	return result;
}

/* K device_motion_start (@retail 0x107ab0) */
static void device_halo2_motion_start(
	struct device_motion_halo2 *motion,
	real target,
	real duration,
	real ramp_up_time,
	real ramp_down_time,
	real final_velocity,
	real initial_velocity)
{
	real remaining, position, delta;

	duration = duration > 0.0f ? duration : 0.0f;
	ramp_up_time = ramp_up_time > 0.0f ? ramp_up_time : 0.0f;
	ramp_down_time = ramp_down_time > 0.0f ? ramp_down_time : 0.0f;
	ramp_up_time = ramp_up_time > duration ? duration : ramp_up_time;
	remaining = duration - ramp_up_time;
	ramp_down_time = remaining > ramp_down_time ? ramp_down_time : remaining;
	position = PIN(motion->position, 0.0f, 1.0f);
	target = PIN(target, 0.0f, 1.0f);
	delta = target - position;
	motion->position = target;
	motion->start = target;
	motion->target = target;
	motion->acceleration_boundary = 0.0f;
	motion->deceleration_boundary = 0.0f;
	motion->velocity = 0.0f;
	motion->cruise_velocity = 0.0f;
	motion->duration = duration;
	if (!(DEVICE_HALO2_EPSILON > (real)fabs(duration)) && !(DEVICE_HALO2_MOTION_EPSILON > (real)fabs(delta)))
	{
		real distance = (real)fabs(delta);
		real half_ramp_up_time = ramp_up_time * 0.5f;
		real half_ramp_down_time = ramp_down_time * 0.5f;
		real effective_cruise_time = duration - ramp_up_time - ramp_down_time + half_ramp_up_time + half_ramp_down_time;

		motion->position = position;
		motion->start = position;
		motion->target = target;
		motion->acceleration_boundary = 0.0f;
		motion->deceleration_boundary = distance;
		motion->velocity = initial_velocity;
		motion->cruise_velocity = 0.0f;
		if (effective_cruise_time != 0.0f)
		{
			motion->cruise_velocity = (delta - half_ramp_up_time * initial_velocity - half_ramp_down_time * final_velocity) /
				effective_cruise_time;
		}
		else
		{
			motion->cruise_velocity = delta / duration;
		}
		if (ramp_up_time > 0.0f)
		{
			real acceleration = (motion->cruise_velocity - initial_velocity) / ramp_up_time;

			if (acceleration != 0.0f)
			{
				motion->acceleration_boundary = (motion->cruise_velocity * motion->cruise_velocity -
					initial_velocity * initial_velocity) / (acceleration * 2.0f);
			}
		}
		if (ramp_down_time > 0.0f)
		{
			real deceleration = (final_velocity - motion->cruise_velocity) / ramp_down_time;

			if (deceleration != 0.0f)
			{
				motion->deceleration_boundary = distance - (final_velocity * final_velocity -
					motion->cruise_velocity * motion->cruise_velocity) / (deceleration * 2.0f);
			}
		}
	}
}

/* K device_position_motion_start (@retail 0x108600) */
void device_halo2_position_motion_start(
	long device_index,
	real target,
	real duration,
	real ramp_up,
	real ramp_down,
	boolean keep_velocity)
{
	struct device_halo2 *device = device_halo2_get(device_index);

	if (!device || !(device->flags & DEVICE_HALO2_SCRIPTED_POSITION_FLAG))
		return;
	device->flags &= ~DEVICE_HALO2_POSITION_MOTION_FINISHED_FLAG;
	device_halo2_motion_start(&device->position_motion, target, duration, ramp_up, ramp_down, 0.0f,
		keep_velocity ? device->position_motion.velocity : 0.0f);
	object_halo2_wake(device_index);
}

/* K device_power_motion_start (@retail 0x108670) */
void device_halo2_power_motion_start(
	long device_index,
	real target,
	real duration,
	real ramp_up,
	real ramp_down)
{
	struct device_halo2 *device = device_halo2_get(device_index);

	if (!device || !(device->flags & DEVICE_HALO2_SCRIPTED_POWER_FLAG))
		return;
	device->flags &= ~DEVICE_HALO2_POWER_MOTION_FINISHED_FLAG;
	device_halo2_motion_start(&device->power_motion, target, duration, ramp_up, ramp_down, 0.0f, 0.0f);
	object_halo2_wake(device_index);
}

/* K device_motion_sign */
static long device_halo2_motion_sign(
	real value)
{
	return value != 0.0f ? (value < 0.0f ? -1 : 1) : 0;
}

/* K device_motion_update (@retail 0x107cc0) */
static boolean device_halo2_motion_update(
	long device_index,
	struct device_motion_halo2 *motion,
	struct animation_state_halo2 *state,
	struct animation_channel_halo2 *channel,
	real fallback_position,
	real *out_position)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	boolean result = FALSE;
	real current = fallback_position;

	if (device_halo2_channel_valid(channel))
	{
		real remaining = motion->target - motion->position;
		real distance = (real)fabs(motion->position - motion->start);
		real absolute_remaining = (real)fabs(remaining);

		if (!(absolute_remaining < DEVICE_HALO2_MOTION_EPSILON))
		{
			real step = device_halo2_seconds_per_tick();

			if (distance < motion->acceleration_boundary)
			{
				distance = motion->acceleration_boundary - distance;
				if (!(fabs(distance) < DEVICE_HALO2_MOTION_EPSILON))
				{
					motion->velocity += (motion->cruise_velocity * motion->cruise_velocity - motion->velocity * motion->velocity) /
						(2.0f * distance) * step;
				}
			}
			else if (distance > motion->deceleration_boundary)
			{
				distance = absolute_remaining;
				if (!(fabs(distance) < DEVICE_HALO2_MOTION_EPSILON))
					motion->velocity += (0.0f - motion->velocity * motion->velocity / (2.0f * distance)) * step;
			}
			else
			{
				motion->velocity = motion->cruise_velocity;
			}
			motion->position += motion->velocity * step;
			if (device_halo2_motion_sign(motion->target - motion->position) != device_halo2_motion_sign(remaining))
			{
				motion->position = motion->target;
				result = TRUE;
			}
		}
		else
		{
			motion->position = motion->target;
			result = TRUE;
		}
		motion->position = PIN(motion->position, 0.0f, 1.0f);
		current = motion->position;
		if (state)
			animation_channel_halo2_set_frame_ratio_and_advance(channel, current, state);
		device->flags |= DEVICE_HALO2_MOVED_FLAG;
	}
	if (out_position)
		*out_position = current;
	return result;
}

/* ---------- private code: machines */

/* the object's bounds as K object_update_bounding_sphere (object_attachment.cpp
@retail 0xbdef0) makes them from the first node's matrix, the definition's
bounding offset and cull radius (the objects don't keep their bounds yet,
so the doors make them here; a crate's from its bodies are not needed) */
static boolean device_halo2_object_bounds(
	long object_index,
	real_point3d *center,
	real *radius)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition;
	real_matrix4x3 const *matrices;
	real_matrix4x3 world;
	real_matrix4x3 const *matrix;
	real_point3d offset;
	long count = 0;

	if (!object || !(definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index)))
		return FALSE;
	matrices = object_halo2_node_matrices_get(object_index, &count);
	if (matrices && count > 0)
	{
		matrix = &matrices[0];
	}
	else
	{
		object_halo2_world_matrix(object_index, &world);
		matrix = &world;
	}
	offset = definition->bounding_offset;
	if (matrix->scale != 1.0f)
	{
		offset.x *= matrix->scale;
		offset.y *= matrix->scale;
		offset.z *= matrix->scale;
	}
	center->x = matrix->up.i * offset.z + matrix->left.i * offset.y + matrix->forward.i * offset.x + matrix->position.x;
	center->y = matrix->up.j * offset.z + matrix->left.j * offset.y + matrix->forward.j * offset.x + matrix->position.y;
	center->z = matrix->up.k * offset.z + matrix->left.k * offset.y + matrix->forward.k * offset.x + matrix->position.z;
	*radius = object->scale * definition->cull_radius;
	return TRUE;
}

/* K objects_search_by_radius (object_transforms.cpp @retail 0xbb050) for
the doors: the units whose bounds touch the sphere, up to the most. K
walks the clusters the sphere floods to in the colliding partition; the
partitions' links aren't kept yet, so this walks the units in the world
(in clusters) in the objects' order */
static long device_halo2_units_by_radius(
	real_point3d const *position,
	real radius,
	long *objects,
	long maximum_count)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	long count = 0;
	long index;

	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);
		real_point3d center;
		real unit_radius, combined, dx, dy, dz;

		if (!(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_UNIT_MASK) || !(header->flags & OBJECT_HALO2_HEADER_IN_CLUSTERS))
			continue;
		if (!device_halo2_object_bounds(index, &center, &unit_radius))
			continue;
		combined = unit_radius + radius;
		dx = center.x - position->x;
		dy = center.y - position->y;
		dz = center.z - position->z;
		if (dz * dz + dy * dy + dx * dx <= combined * combined)
		{
			if (count >= maximum_count)
				break;
			objects[count++] = index;
		}
	}
	return count;
}

/* K machine_tick (machine_object_type.cpp @retail 0x1152e0). (The
phantoms, which push with the machine's power, come with them in the
physics library; the portals' open bits and sound obstruction come with
the structure's portals; a local game is never a distributed client) */
static boolean machine_halo2_tick(
	long machine_index)
{
	struct machine_halo2 *machine = machine_halo2_get(machine_index);
	struct machine_definition_halo2 const *definition;
	struct animation_state_halo2 *state = NULL;
	struct animation_channel_halo2 *channel;
	boolean animated = FALSE, keep_awake = FALSE, moved;
	real seconds_per_tick = device_halo2_seconds_per_tick();
	long parent_index;

	if (!machine || !(definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, machine->device.object.definition_index)))
		return FALSE;
	channel = &machine->device.channels[_device_halo2_channel_position];
	if (machine->device.object.animation_state.offset != NONE && device_halo2_channel_valid(channel))
	{
		state = device_halo2_animation_state(&machine->device);
		animated = TRUE;
	}
	/* the gear turns with its power; each cycle of the animation is 0 to 1 */
	if (definition->type == _machine_halo2_gear)
	{
		real velocity;

		if (animated)
			animation_channel_halo2_set_frame_ratio(channel, machine->device.position);
		machine->device.position_velocity = 0.0f;
		velocity = (1.0f - machine->device.power) * definition->device.depowered_position_speed +
			definition->device.position_speed * machine->device.power;
		if (fabs(velocity) > DEVICE_HALO2_EPSILON)
		{
			machine->device.position += seconds_per_tick * velocity;
			if (machine->device.position >= 1.0f)
			{
				machine->device.position -= 1.0f;
				if (animated)
				{
					animation_channel_halo2_set_frame_ratio_and_advance(channel, 1.0f, state);
					animation_channel_halo2_set_frame_ratio(channel, 0.0f);
				}
			}
			/* (K marks the position for the network here: with the
			simulation entities) */
			device_halo2_mark_moved(machine_index);
			if (animated)
				animation_channel_halo2_set_frame_ratio_and_advance(channel, machine->device.position, state);
			if (machine->device.position_group_index != NONE)
			{
				struct device_group_halo2 *group = device_group_halo2_get(machine->device.position_group_index);

				if (group)
					group->value = machine->device.position;
			}
			keep_awake = TRUE;
		}
	}
	/* an automatic door stays awake and looks for units every fourth tick */
	if (!(machine->flags & MACHINE_HALO2_NOT_AUTOMATIC_FLAG) && definition->type == _machine_halo2_door)
	{
		keep_awake = TRUE;
		if (!((device_halo2_game_time() + machine_index) & MACHINE_HALO2_DOOR_CHECK_TICK_MASK))
		{
			boolean unit_requests_opening = FALSE;
			long object_indices[MACHINE_HALO2_MAXIMUM_NEARBY_UNITS];
			real_point3d bounds_center;
			real bounds_radius, radius;
			long object_count = 0, i;

			if (device_halo2_object_bounds(machine_index, &bounds_center, &bounds_radius))
			{
				radius = DEVICE_HALO2_EPSILON > definition->automatic_activation_radius ? bounds_radius :
					definition->automatic_activation_radius;
				object_count = device_halo2_units_by_radius(&bounds_center, radius, object_indices,
					MACHINE_HALO2_MAXIMUM_NEARBY_UNITS);
			}
			for (i = 0; i < object_count; i++)
			{
				struct object_halo2_header const *header = object_halo2_header_get(object_indices[i]);
				struct unit_halo2 const *unit = (struct unit_halo2 const *)object_halo2_get(object_indices[i]);
				struct unit_definition_halo2 const *unit_tag = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG,
					unit->object.definition_index);
				boolean can_open = TRUE;

				if (!unit_tag)
					continue;
				if (header->type == _object_halo2_vehicle &&
					!((((struct vehicle_definition_halo2 const *)unit_tag)->flags >> VEHICLE_DEFINITION_HALO2_OPENS_AUTOMATIC_DOORS_BIT) & 1))
				{
					can_open = FALSE;
				}
				else if ((unit->object.vitality_flags >> _object_halo2_body_depleted_bit) & 1)
				{
					continue;
				}
				if (((unit_tag->unit.flags >> UNIT_DEFINITION_HALO2_EXCLUDES_AUTOMATIC_DOORS_BIT) & 1) || !can_open)
					continue;
				/* a closed one-sided door turns away units in front of its marker */
				if ((machine->flags & MACHINE_HALO2_ONE_SIDED_FLAG) ||
					((machine->flags & MACHINE_HALO2_ONE_SIDED_FOR_PLAYER_FLAG) && unit->controlling_player != NONE))
				{
					if (machine->device.position == 0.0f)
					{
						struct object_marker_halo2 marker;
						real_point3d unit_center;
						real unit_radius;
						real_vector3d direction;

						if (object_halo2_find_markers(machine_index, string_id_halo2_resolve(_halo2_marker_machine_one_sided),
							&marker, 1) <= 0)
						{
							real_matrix4x3 world;

							object_halo2_world_matrix(machine_index, &world);
							marker.matrix.position = bounds_center;
							marker.matrix.forward = world.forward;
						}
						if (!device_halo2_object_bounds(object_indices[i], &unit_center, &unit_radius))
							unit_center = unit->object.position;
						direction.i = unit_center.x - marker.matrix.position.x;
						direction.j = unit_center.y - marker.matrix.position.y;
						direction.k = unit_center.z - marker.matrix.position.z;
						if (direction.j * marker.matrix.forward.j + direction.k * marker.matrix.forward.k +
							direction.i * marker.matrix.forward.i > 0.0f)
						{
							continue;
						}
					}
				}
				unit_requests_opening = TRUE;
				if ((machine_index & 0xFFFF) < OBJECTS_HALO2_CAPACITY)
					devices_halo2_trace.opener[machine_index & 0xFFFF] = object_indices[i];
			}
			if (unit_requests_opening)
			{
				if (machine->device.position_group_index != NONE &&
					device_group_halo2_request_value(machine->device.position_group_index, 1.0f))
				{
					devices_halo2_counts.doors_opened_by_units++;
				}
				machine->door_open_ticks = MACHINE_HALO2_DOOR_OPEN_TICKS_START;
			}
		}
	}
	/* the close timer runs while the door is fully open */
	if (definition->type == _machine_halo2_door)
	{
		if (machine->device.position == 1.0f && !(machine->flags & MACHINE_HALO2_NEVER_CLOSES_FLAG))
		{
			if ((real)++machine->door_open_ticks * seconds_per_tick > definition->door_open_seconds &&
				machine->device.position_group_index != NONE)
			{
				device_group_halo2_request_value(machine->device.position_group_index, 0.0f);
			}
			keep_awake = TRUE;
		}
		else
		{
			machine->door_open_ticks = 0;
		}
	}
	/* a machine that moved rebuilds its pose, then its keyframed bodies follow */
	moved = (machine->device.flags & DEVICE_HALO2_MOVED_FLAG) != 0;
	if (moved)
	{
		keep_awake = TRUE;
		object_halo2_refresh_nodes(machine_index);
		machine->device.flags &= ~DEVICE_HALO2_MOVED_FLAG;
	}
	for (parent_index = machine->device.object.parent_index; !moved && parent_index != NONE; )
	{
		struct object_halo2_header const *header = object_halo2_header_get(parent_index);

		if (!header)
			break;
		if (header->flags & OBJECT_HALO2_HEADER_LATE_UPDATE)
			moved = TRUE;
		parent_index = object_halo2_get(parent_index)->parent_index;
	}
	if (moved)
	{
		if (physlib_halo2_machine_keyframe_bodies(machine_index, FALSE))
			machine->flags |= MACHINE_HALO2_CLEAR_KEYFRAMED_VELOCITIES_FLAG;
		keep_awake = TRUE;
		/* K object_request_late_update (object_memory_and_update.cpp
		@retail 0xbba20): the root, when active, wakes and updates late */
		{
			long root = machine_index;
			struct object_halo2_header *header;

			while (object_halo2_get(root)->parent_index != NONE)
				root = object_halo2_get(root)->parent_index;
			header = object_halo2_header_get(root);
			if (header->flags & OBJECT_HALO2_HEADER_ACTIVE)
			{
				object_halo2_wake(root);
				header->flags |= OBJECT_HALO2_HEADER_LATE_UPDATE;
			}
		}
	}
	else if (machine->flags & MACHINE_HALO2_CLEAR_KEYFRAMED_VELOCITIES_FLAG)
	{
		/* K machine_clear_keyframed_velocities (@retail 0x115c70) */
		physlib_halo2_machine_clear_keyframed_velocities(machine_index);
		machine->flags &= ~MACHINE_HALO2_CLEAR_KEYFRAMED_VELOCITIES_FLAG;
	}
	return keep_awake;
}

/* K device_advance_tick (@retail 0x106790) */
static boolean device_halo2_advance_tick(
	long device_index)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct device_definition_halo2 const *definition;
	struct animation_state_halo2 *state;
	struct animation_channel_halo2 *position_channel, *power_channel;
	real seconds_per_tick = device_halo2_seconds_per_tick();
	boolean result = FALSE;

	if (!device || !(definition = device_halo2_definition(device)))
		return FALSE;
	state = device_halo2_animation_state(device);
	position_channel = &device->channels[_device_halo2_channel_position];
	power_channel = &device->channels[_device_halo2_channel_power];
	device->flags &= ~DEVICE_HALO2_CAN_MOVE_FLAG;
	if (device->flags & DEVICE_HALO2_SCRIPTED_POSITION_FLAG)
	{
		if (!(device->flags & DEVICE_HALO2_POSITION_MOTION_FINISHED_FLAG))
		{
			real previous = device->position;
			real position;
			boolean finished = device_halo2_motion_update(device_index, &device->position_motion, state, position_channel,
				previous, &position);

			device->position = position;
			device->position_velocity = (position - previous) / seconds_per_tick;
			if (finished)
				device->flags |= DEVICE_HALO2_POSITION_MOTION_FINISHED_FLAG;
			else
				device->flags &= ~DEVICE_HALO2_POSITION_MOTION_FINISHED_FLAG;
			device_halo2_mark_moved(device_index);
			result = TRUE;
		}
	}
	else if (device->position_group_index != NONE)
	{
		struct device_group_halo2 *group = device_group_halo2_get(device->position_group_index);

		if (!group || (group->value == device->position && device->position_velocity == 0.0f &&
			!(device->flags & DEVICE_HALO2_FORCE_UPDATE_FLAG)))
		{
			device->delay_ticks = 0;
		}
		else
		{
			real acceleration, speed;
			boolean was_opening;

			if (state && device_halo2_channel_valid(position_channel))
				animation_channel_halo2_set_frame_ratio(position_channel, device->position);
			acceleration = definition->position_acceleration * device->power;
			acceleration += definition->depowered_position_acceleration * (1.0f - device->power);
			speed = definition->position_speed * device->power;
			speed += definition->depowered_position_speed * (1.0f - device->power);
			was_opening = device->position_velocity > 0.0f;
			if (acceleration > 0.0f && speed > 0.0f)
				device->flags |= DEVICE_HALO2_CAN_MOVE_FLAG;
			else
				device->flags &= ~DEVICE_HALO2_CAN_MOVE_FLAG;
			/* the opening delay, waited out at position zero */
			if (!((real)device->delay_ticks * seconds_per_tick >= definition->delay_seconds) &&
				device->position == 0.0f && !(device->position > group->value))
			{
				++device->delay_ticks;
				if (device->delay_ticks == 1)
					device_halo2_play_effect(device_index, definition->delay_effect.index);
			}
			else
			{
				real previous_velocity = device->position_velocity;
				real previous = device->position;
				boolean reached;

				if (fabs(previous_velocity) > speed)
					device->position_velocity = was_opening ? speed : 0.0f - speed;
				reached = device_halo2_real_approach_with_acceleration(&device->position, &device->position_velocity,
					group->value, seconds_per_tick, speed, acceleration,
					(definition->flags_low & DEVICE_DEFINITION_HALO2_POSITION_WRAPS_FLAG) != 0, 0.0f, 1.0f);
				if (reached)
				{
					device_halo2_play_effect(device_index, was_opening ? definition->opened_effect.index :
						definition->closed_effect.index);
				}
				else if (device->position_velocity != 0.0f && device->position_velocity * previous_velocity <= 0.0f)
				{
					device_halo2_play_effect(device_index, device->position_velocity > previous_velocity ?
						definition->opening_effect.index : definition->closing_effect.index);
				}
				if (previous != device->position || (device->flags & DEVICE_HALO2_FORCE_UPDATE_FLAG))
				{
					device_halo2_mark_moved(device_index);
					if (state && device_halo2_channel_valid(position_channel))
						animation_channel_halo2_set_frame_ratio_and_advance(position_channel, device->position, state);
				}
			}
			result = TRUE;
		}
	}
	if (device->flags & DEVICE_HALO2_SCRIPTED_POWER_FLAG)
	{
		if (!(device->flags & DEVICE_HALO2_POWER_MOTION_FINISHED_FLAG))
		{
			boolean finished = device_halo2_motion_update(device_index, &device->power_motion, state, power_channel, 0.0f, NULL);

			if (finished)
				device->flags |= DEVICE_HALO2_POWER_MOTION_FINISHED_FLAG;
			else
				device->flags &= ~DEVICE_HALO2_POWER_MOTION_FINISHED_FLAG;
			device_halo2_mark_moved(device_index);
			result = TRUE;
		}
	}
	else if (!(device->flags & DEVICE_HALO2_SCRIPTED_POSITION_FLAG) && device->power_group_index != NONE)
	{
		struct device_group_halo2 *group = device_group_halo2_get(device->power_group_index);

		if (group && (group->value != device->power || device->power_velocity != 0.0f))
		{
			real previous = device->power;

			if (state && animation_channel_halo2_valid(power_channel))
				animation_channel_halo2_set_frame_ratio(power_channel, device->power);
			device_halo2_real_approach_with_acceleration(&device->power, &device->power_velocity, group->value, seconds_per_tick,
				definition->power_speed, definition->power_acceleration, FALSE, 0.0f, 1.0f);
			if (previous != device->power)
			{
				device_halo2_mark_moved(device_index);
				if (state && animation_channel_halo2_valid(power_channel))
					animation_channel_halo2_set_frame_ratio_and_advance(power_channel, device->power, state);
			}
			result = TRUE;
		}
	}
	/* a forced update runs to the end of the awake count; a machine's
	keyframed bodies snap to their nodes */
	if (((device->flags & DEVICE_HALO2_SCRIPTED_POSITION_FLAG) || device->position_group_index != NONE) &&
		(device->flags & DEVICE_HALO2_FORCE_UPDATE_FLAG))
	{
		if (object_halo2_header_get(device_index)->type == _object_halo2_machine)
		{
			object_halo2_refresh_nodes(device_index);
			physlib_halo2_machine_keyframe_bodies(device_index, TRUE);
			((struct machine_halo2 *)device)->flags &= ~MACHINE_HALO2_CLEAR_KEYFRAMED_VELOCITIES_FLAG;
		}
		if (device->object.awake_ticks <= 0)
			device->flags &= ~DEVICE_HALO2_FORCE_UPDATE_FLAG;
		return TRUE;
	}
	return result;
}

/* ---------- public code: the types' callbacks */

/* K device_reset_on_creation (@retail 0x106510), then for a machine K
machine_new (machine_object_type.cpp @retail 0x115190) */
boolean device_halo2_create(
	long device_index,
	struct object_halo2_placement const *placement)
{
	struct device_halo2 *device = device_halo2_get(device_index);

	(void)placement;
	if (!device)
		return FALSE;
	device->position_group_index = NONE;
	device->power_group_index = NONE;
	animation_channel_halo2_reset(&device->channels[_device_halo2_channel_position]);
	animation_channel_halo2_reset(&device->channels[_device_halo2_channel_power]);
	device_halo2_motion_clear(&device->position_motion);
	device_halo2_motion_clear(&device->power_motion);
	if (object_halo2_header_get(device_index)->type == _object_halo2_machine)
	{
		struct machine_halo2 *machine = (struct machine_halo2 *)device;
		struct machine_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG,
			device->object.definition_index);
		boolean static_lighting = definition && ((definition->flags >> MACHINE_DEFINITION_HALO2_USES_STATIC_LIGHTING_BIT) & 1);

		machine->device.object.object_flags |= MACHINE_HALO2_DYNAMIC_LIGHTING_FLAG;
		if (static_lighting)
			machine->device.object.object_flags |= MACHINE_HALO2_STATIC_LIGHTING_FLAG | MACHINE_HALO2_STATIC_LIGHTING_SIDEWAYS_FLAG;
		else
			machine->device.object.object_flags &= ~(MACHINE_HALO2_STATIC_LIGHTING_FLAG | MACHINE_HALO2_STATIC_LIGHTING_SIDEWAYS_FLAG);
		machine->first_portal_reference = NONE;
		machine->portal_reference_count = 0;
	}
	return TRUE;
}

/* the owner of sectors a machine is in one BSP, and whether paths go
around it (K path_bind_objects_to_bsp, pathfinding_object_owners.cpp
@retail 0x295e60, the machines' part; K machine_place does the same for
the loaded BSP). A skip flag set before survives */
static void machine_halo2_bind_pathfinding_owner(
	struct machine_halo2 *machine,
	struct machine_placement_halo2 const *placement,
	short bsp_index)
{
	struct machine_definition_halo2 const *definition;
	short policy = _machine_halo2_pathfinding_default;
	unsigned long *object_flags = &machine->device.object.object_flags;

	machine->pathfinding_index = NONE;
	*object_flags &= ~(1UL << OBJECT_HALO2_HAS_PATHFINDING_BIT);
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, machine->device.object.definition_index);
	if (definition)
	{
		switch (definition->pathfinding_policy)
		{
		case _machine_tag_halo2_pathfinding_obstacle:
			policy = _machine_halo2_pathfinding_obstacle;
			break;
		case _machine_tag_halo2_pathfinding_object:
			policy = _machine_halo2_pathfinding_object;
			break;
		case _machine_tag_halo2_pathfinding_skip_obstacle:
			policy = _machine_halo2_pathfinding_skip_obstacle;
			break;
		default:
			policy = _machine_halo2_pathfinding_default;
			break;
		}
	}
	switch (policy)
	{
	case _machine_halo2_pathfinding_object:
		if (bsp_index >= 0 && bsp_index < placement->bsp_entries.count)
		{
			short const *entry = tag_block_halo2_element(&placement->bsp_entries, bsp_index, 4);

			if (entry)
			{
				machine->pathfinding_index = entry[1];
				if (entry[1] != NONE)
					*object_flags |= 1UL << OBJECT_HALO2_HAS_PATHFINDING_BIT;
			}
		}
		/* (on to skipping the obstacle, as K) */
	case _machine_halo2_pathfinding_skip_obstacle:
	case _machine_halo2_pathfinding_default:
		*object_flags |= 1UL << OBJECT_HALO2_SKIP_PATHFINDING_OBSTACLE_BIT;
		break;
	default:
		break;
	}
}

/* K machine_place (machine_object_type.cpp @retail 0x115020). (Binding
the machine's own pathfinding sectors to its nodes, K
path_bind_object_nodes, comes with the pathfinding; the cluster record is
refreshed when objects enter the partitions) */
static void machine_halo2_place(
	long machine_index,
	struct machine_placement_halo2 const *placement)
{
	struct machine_halo2 *machine = machine_halo2_get(machine_index);
	short loaded = cache_files_halo2_loaded_structure_index();
	unsigned long *object_flags;

	if (!machine)
		return;
	object_flags = &machine->device.object.object_flags;
	if (placement->flags & SCENARIO_MACHINE_HALO2_NOT_AUTOMATIC_FLAG)
		machine->flags |= MACHINE_HALO2_NOT_AUTOMATIC_FLAG;
	if (placement->flags & SCENARIO_MACHINE_HALO2_DISABLE_AUTOMATIC_CLOSING_FLAG)
		machine->flags |= MACHINE_HALO2_NEVER_CLOSES_FLAG;
	if (placement->flags & SCENARIO_MACHINE_HALO2_ONE_SIDED_FLAG)
		machine->flags |= MACHINE_HALO2_ONE_SIDED_FLAG;
	if (placement->flags & SCENARIO_MACHINE_HALO2_ONE_SIDED_FOR_PLAYER_FLAG)
		machine->flags |= MACHINE_HALO2_ONE_SIDED_FOR_PLAYER_FLAG;
	if (placement->flags & SCENARIO_MACHINE_HALO2_LOCK_OVERRIDE_FLAG)
		machine->flags |= MACHINE_HALO2_LOCK_OVERRIDE_FLAG;
	if (placement->flags & SCENARIO_MACHINE_HALO2_OPEN_ON_MELEE_FLAG)
		machine->flags |= MACHINE_HALO2_OPEN_ON_MELEE_FLAG;
	*object_flags &= ~(1UL << OBJECT_HALO2_SKIP_PATHFINDING_OBSTACLE_BIT);
	machine_halo2_bind_pathfinding_owner(machine, placement, loaded);
}

void machine_halo2_bind_to_bsp(
	long machine_index,
	short bsp_index)
{
	struct machine_halo2 *machine = machine_halo2_get(machine_index);
	struct scenario_halo2 *scenario = scenario_halo2_get();
	struct machine_placement_halo2 const *placement = NULL;

	if (!machine)
		return;
	/* (ours) the object's placement by its index, where K looks it up by
	its identifier (scenario_find_placed_object) */
	if (scenario && machine->device.object.scenario_placement_index != NONE)
		placement = TAG_BLOCK_HALO2_GET(&scenario->machine_placements, machine->device.object.scenario_placement_index,
			struct machine_placement_halo2);
	if (placement)
		machine_halo2_bind_pathfinding_owner(machine, placement, bsp_index);
	else
	{
		machine->pathfinding_index = NONE;
		machine->device.object.object_flags &= ~(1UL << OBJECT_HALO2_HAS_PATHFINDING_BIT);
	}
}

/* K device_apply_scenario_placement (@retail 0x1076e0), then the type's:
K machine_place, control_place_from_scenario (device_control.cpp @retail
0x11b980), light_fixture_place_from_scenario (scenario_light_fixtures.cpp
@retail 0x11bdc0) */
void device_halo2_place(
	long device_index,
	void const *placement_record)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct device_placement_halo2 const *placement = placement_record;
	struct device_group_halo2 *group;

	if (!device || !placement)
		return;
	if (placement->power_group_index == NONE)
	{
		device->power_group_index = device_group_halo2_allocate(
			(placement->flags & DEVICE_HALO2_PLACEMENT_INITIALLY_UNPOWERED_FLAG) ? 0.0f : 1.0f, DEVICE_GROUP_HALO2_PRIVATE_FLAG);
	}
	else
	{
		device->power_group_index = device_group_halo2_from_scenario_index(placement->power_group_index);
	}
	if (placement->position_group_index == NONE)
	{
		unsigned short flags = (unsigned short)(((placement->flags & DEVICE_HALO2_PLACEMENT_SINGLE_CHANGE_FLAG) |
			(DEVICE_GROUP_HALO2_PRIVATE_FLAG << DEVICE_HALO2_PLACEMENT_GROUP_FLAGS_SHIFT)) >> DEVICE_HALO2_PLACEMENT_GROUP_FLAGS_SHIFT);

		device->position_group_index = device_group_halo2_allocate(
			(placement->flags & DEVICE_HALO2_PLACEMENT_INITIALLY_OPEN_FLAG) ? 1.0f : 0.0f, flags);
	}
	else
	{
		device->position_group_index = device_group_halo2_from_scenario_index(placement->position_group_index);
	}
	/* (K reads both groups unchecked; a missing one leaves the value) */
	if ((group = device_group_halo2_get(device->power_group_index)) != NULL)
		device->power = group->value;
	if ((group = device_group_halo2_get(device->position_group_index)) != NULL)
		device->position = group->value;
	if (placement->flags & DEVICE_HALO2_PLACEMENT_COPIED_FLAG)
		device->flags |= DEVICE_HALO2_FROM_PLACEMENT_FLAG;
	if (placement->flags & DEVICE_HALO2_PLACEMENT_INOPERABLE_FLAG)
		device->flags |= DEVICE_HALO2_INOPERABLE_FLAG;
	device_halo2_play_position_animation(string_id_halo2_resolve(_halo2_device_string_position), device_index);
	device_halo2_play_power_animation(string_id_halo2_resolve(_halo2_weapon_function_switch), device_index);
	device->flags |= DEVICE_HALO2_FORCE_UPDATE_FLAG;

	switch (object_halo2_header_get(device_index)->type)
	{
	case _object_halo2_machine:
		machine_halo2_place(device_index, placement_record);
		break;
	case _object_halo2_control:
	{
		struct control_halo2 *control = (struct control_halo2 *)device;
		struct control_placement_halo2 const *control_placement = placement_record;

		if (control_placement->flags & SCENARIO_CONTROL_HALO2_USABLE_FROM_BOTH_SIDES_FLAG)
			control->flags |= CONTROL_HALO2_USABLE_FROM_BOTH_SIDES_FLAG;
		if (control_placement->flags & SCENARIO_CONTROL_HALO2_COPIED_TO_LIVE_FLAG)
			control->flags |= CONTROL_HALO2_COPIED_FROM_PLACEMENT_FLAG;
		control->hud_override_index = (short)(control_placement->hud_override_string_list_index - 1);
		break;
	}
	case _object_halo2_light_fixture:
	{
		struct light_fixture_halo2 *fixture = (struct light_fixture_halo2 *)device;
		struct light_fixture_placement_halo2 const *fixture_placement = placement_record;

		fixture->color = fixture_placement->color;
		fixture->intensity = fixture_placement->intensity;
		fixture->falloff_angle = fixture_placement->falloff_angle;
		fixture->cutoff_angle = fixture_placement->cutoff_angle;
		break;
	}
	default:
		break;
	}
}

/* K device_advance_tick, then for a machine K machine_tick */
boolean device_halo2_update(
	long device_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(device_index);
	boolean result;

	if (!header)
		return FALSE;
	result = device_halo2_advance_tick(device_index);
	if (header->type == _object_halo2_machine && machine_halo2_tick(device_index))
		result = TRUE;
	return result;
}

/* K device_on_removal (@retail 0x106780): K device_release_groups
(@retail 0x106680), the private groups freed */
void device_halo2_remove(
	long device_index)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct data_halo2_array *groups = device_groups_halo2_array();
	struct device_group_halo2 *group;

	if (!device)
		return;
	if (groups && (group = device_group_halo2_get(device->power_group_index)) != NULL &&
		(group->flags & DEVICE_GROUP_HALO2_PRIVATE_FLAG))
	{
		data_halo2_datum_delete(groups, device->power_group_index);
	}
	device->power_group_index = NONE;
	if (groups && (group = device_group_halo2_get(device->position_group_index)) != NULL &&
		(group->flags & DEVICE_GROUP_HALO2_PRIVATE_FLAG))
	{
		data_halo2_datum_delete(groups, device->position_group_index);
	}
	device->position_group_index = NONE;
	device_halo2_motion_clear(&device->position_motion);
	device_halo2_motion_clear(&device->power_motion);
}

/* K device_export_function (@retail 0x106d70). (A machine's own query,
K machine_query_function_value @retail 0x11bd60, answers the phantoms'
names only: with the phantoms) */
boolean device_halo2_query_function_value(
	long device_index,
	long name,
	real *value,
	boolean *active)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct device_definition_halo2 const *definition;
	real function_value = 0.0f;
	long kirk_name = string_id_halo2_to_kirk(name);

	if (!device || !(definition = device_halo2_definition(device)))
		return FALSE;
	if (kirk_name == _halo2_device_function_delay_fraction)
	{
		if (definition->delay_seconds > 0.0f)
			function_value = device_halo2_seconds_per_tick() / definition->delay_seconds * (real)device->delay_ticks;
	}
	else if (kirk_name == _halo2_weapon_function_switch)
	{
		function_value = device->power;
	}
	else if (kirk_name == _halo2_device_function_at_or_below_open_threshold)
	{
		function_value = (real)(device->position <= DEVICE_HALO2_OPEN_FUNCTION_THRESHOLD);
	}
	else if (kirk_name == _halo2_device_function_locked)
	{
		if (device->power == 0.0f)
			function_value = 1.0f;
		if (object_halo2_header_get(device_index)->type == _object_halo2_machine && device->position_group_index != NONE)
		{
			struct device_group_halo2 const *group = device_group_halo2_get(device->position_group_index);
			unsigned long machine_flags = ((struct machine_halo2 const *)device)->flags;

			if (machine_flags & MACHINE_HALO2_LOCK_FLAGS)
				function_value = 1.0f;
			if (group && (group->flags & DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG) && (group->flags & DEVICE_GROUP_HALO2_CHANGED_FLAG))
				function_value = 1.0f;
			if (device->position == 1.0f || (machine_flags & MACHINE_HALO2_LOCK_OVERRIDE_FLAG))
				function_value = 0.0f;
		}
	}
	else if (kirk_name == _halo2_device_string_position)
	{
		function_value = device->position;
	}
	else if (kirk_name == _halo2_device_function_power_speed_ratio)
	{
		if (device->power_velocity != 0.0f)
		{
			function_value = 0.0f;
			if (definition->power_speed != 0.0f)
				function_value = (real)fabs(device->power_velocity) / definition->power_speed;
		}
	}
	else if (kirk_name == _halo2_device_function_position_speed_ratio)
	{
		if (device->position_velocity != 0.0f)
		{
			function_value = 0.0f;
			if (device->flags & DEVICE_HALO2_SCRIPTED_POSITION_FLAG)
			{
				if (!(device->flags & DEVICE_HALO2_POSITION_MOTION_FINISHED_FLAG) &&
					!(DEVICE_HALO2_EPSILON > fabs(device->position_motion.cruise_velocity)))
				{
					function_value = (real)fabs(device->position_velocity) / (real)fabs(device->position_motion.cruise_velocity);
				}
			}
			else if (!(DEVICE_HALO2_EPSILON > fabs(definition->position_speed)))
			{
				function_value = (real)fabs(device->position_velocity) / definition->position_speed;
			}
		}
	}
	else
	{
		return FALSE;
	}
	function_value = PIN(function_value, 0.0f, 1.0f);
	*value = function_value;
	*active = function_value > 0.0f;
	return TRUE;
}

/* K device_adjust_node_orientations (@retail 0x107000): the position
clip, then the power clip over it, each at full weight */
void device_halo2_adjust_node_orientations(
	long device_index,
	unsigned long const *node_mask,
	long node_count,
	struct animation_orientation_halo2 *orientations)
{
	struct device_halo2 *device = device_halo2_get(device_index);
	struct device_definition_halo2 const *definition;
	struct model_definition_halo2 const *model;

	if (!device || !(definition = device_halo2_definition(device)) || definition->object.model.index == NONE)
		return;
	model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->object.model.index);
	if (!model || model->render_model_index == NONE || device->object.animation_state.offset == NONE)
		return;
	if (device_halo2_channel_valid(&device->channels[_device_halo2_channel_position]))
		animation_channel_halo2_sample(&device->channels[_device_halo2_channel_position], 1.0f, node_mask, node_count, orientations);
	if (device_halo2_channel_valid(&device->channels[_device_halo2_channel_power]))
		animation_channel_halo2_sample(&device->channels[_device_halo2_channel_power], 1.0f, node_mask, node_count, orientations);
}

/* ---------- public code: doors and controls */

/* K machine_door_set_automatic_opening (machine_door_automation.cpp
@retail 0x107590) */
void machine_halo2_door_set_automatic_opening(
	long machine_index,
	boolean enabled)
{
	struct machine_halo2 *machine = machine_halo2_get(machine_index);

	if (!machine)
		return;
	if (!enabled)
		machine->flags |= MACHINE_HALO2_NOT_AUTOMATIC_FLAG;
	else
		machine->flags &= ~MACHINE_HALO2_NOT_AUTOMATIC_FLAG;
	object_halo2_wake(machine_index);
}

/* K machine_door_set_automatic_closing (@retail 0x1075e0) */
void machine_halo2_door_set_automatic_closing(
	long machine_index,
	boolean enabled)
{
	struct machine_halo2 *machine = machine_halo2_get(machine_index);

	if (!machine)
		return;
	if (!enabled)
		machine->flags |= MACHINE_HALO2_NEVER_CLOSES_FLAG;
	else
		machine->flags &= ~MACHINE_HALO2_NEVER_CLOSES_FLAG;
	object_halo2_wake(machine_index);
}

/* K control_activate (device_control.cpp @retail 0x11ba50) */
static void control_halo2_activate(
	long control_index)
{
	struct control_halo2 *control = (struct control_halo2 *)device_halo2_get(control_index);
	struct control_definition_halo2 const *definition;
	struct device_group_halo2 const *group;
	real desired_value;

	if (!control || control->device.position_group_index == NONE ||
		!(group = device_group_halo2_get(control->device.position_group_index)) ||
		!(definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, control->device.object.definition_index)))
	{
		return;
	}
	switch (definition->type)
	{
	case _control_halo2_toggle_switch:
		desired_value = group->value > CONTROL_HALO2_ON_THRESHOLD ? 0.0f : 1.0f;
		break;
	case _control_halo2_on_button:
		desired_value = 1.0f;
		break;
	case _control_halo2_off_button:
		desired_value = 0.0f;
		break;
	case _control_halo2_call_button:
		desired_value = definition->call_value;
		break;
	default:
		return;
	}
	if (device_group_halo2_request_value(control->device.position_group_index, desired_value))
		device_halo2_play_effect(control_index, desired_value > CONTROL_HALO2_ON_THRESHOLD ? definition->on_effect.index :
			definition->off_effect.index);
	else
		device_halo2_play_effect(control_index, definition->deny_effect.index);
}

/* K device_touched_by_unit (@retail 0x107840) with
control_touched_by_unit (@retail 0x11b9d0) */
void device_halo2_touched_by_unit(
	long device_index,
	long unit_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(device_index);
	struct control_definition_halo2 const *definition;

	(void)unit_index;
	if (!header || header->type != _object_halo2_control)
		return;
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object_halo2_get(device_index)->definition_index);
	if (definition && definition->trigger == _control_halo2_trigger_touch)
		control_halo2_activate(device_index);
}

/* ---------- the scripts' functions (K hs_game_evaluators.cpp [253-269]) */

/* [253] K hs_machine_override_lock_output (@retail 0x2a46b0) */
static void hs_halo2_machine_override_lock_output(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct machine_halo2 *machine = arguments[0].long_integer != NONE ? machine_halo2_get(arguments[0].long_integer) : NULL;

		if (machine)
		{
			if (arguments[1].boolean)
				machine->flags |= MACHINE_HALO2_LOCK_OVERRIDE_FLAG;
			else
				machine->flags &= ~MACHINE_HALO2_LOCK_OVERRIDE_FLAG;
		}
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [254] K hs_device_change_power (@retail 0x2a4730) */
static void hs_halo2_device_change_power(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		device_halo2_switch_power(arguments[0].long_integer, arguments[1].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [255] K hs_evaluate_device_power (@retail 0x2a4780) */
static void hs_halo2_evaluate_device_power(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;
		struct device_halo2 const *device = device_halo2_get(arguments[0].long_integer);

		result.real = device ? device->power : 0.0f;
		hs_halo2_thread_return_value(thread_index, result.bits);
	}
}

/* [256] K hs_device_request_position (@retail 0x2a47f0) */
static void hs_halo2_device_request_position(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;

		result.bits = 0;
		result.boolean = (unsigned char)device_halo2_request_position(arguments[0].long_integer, arguments[1].real);
		hs_halo2_thread_return_value(thread_index, result.bits);
	}
}

/* [257] K hs_evaluate_device_position (@retail 0x2a4850) */
static void hs_halo2_evaluate_device_position(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;
		struct device_halo2 const *device = device_halo2_get(arguments[0].long_integer);

		result.real = device ? device->position : 0.0f;
		hs_halo2_thread_return_value(thread_index, result.bits);
	}
}

/* [258] K hs_device_snap_position (@retail 0x2a48c0) */
static void hs_halo2_device_snap_position(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		device_halo2_snap_position(arguments[0].long_integer, arguments[1].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [259] K hs_evaluate_device_group_value (@retail 0x2a4910) */
static void hs_halo2_evaluate_device_group_value(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;
		struct device_group_halo2 const *group = device_group_halo2_get(arguments[0].long_integer);

		result.real = group ? group->value : 0.0f;
		hs_halo2_thread_return_value(thread_index, result.bits);
	}
}

/* [260] K hs_device_group_request_value (@retail 0x2a4970): the device
argument unread */
static void hs_halo2_device_group_request_value(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;

		result.bits = 0;
		result.boolean = (unsigned char)device_group_halo2_request_value(arguments[1].long_integer, arguments[2].real);
		hs_halo2_thread_return_value(thread_index, result.bits);
	}
}

/* [261] K hs_device_group_snap (@retail 0x2a49d0) */
static void hs_halo2_device_group_snap(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		device_group_halo2_snap_value(arguments[0].long_integer, arguments[1].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [262] K hs_machine_set_one_sided (@retail 0x2a4a20) */
static void hs_halo2_machine_set_one_sided(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		struct machine_halo2 *machine = machine_halo2_get(arguments[0].long_integer);

		if (machine)
		{
			if (arguments[1].boolean)
				machine->flags |= MACHINE_HALO2_ONE_SIDED_FLAG;
			else
				machine->flags &= ~MACHINE_HALO2_ONE_SIDED_FLAG;
		}
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [263] K hs_door_enable_auto_open (@retail 0x2a4aa0) */
static void hs_halo2_door_enable_auto_open(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		machine_halo2_door_set_automatic_opening(arguments[0].long_integer, arguments[1].boolean);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [264] K hs_door_enable_auto_close (@retail 0x2a4af0) */
static void hs_halo2_door_enable_auto_close(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		machine_halo2_door_set_automatic_closing(arguments[0].long_integer, arguments[1].boolean);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [265] K hs_device_group_limit_changes (@retail 0x2a4b40) */
static void hs_halo2_device_group_limit_changes(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		device_group_halo2_set_single_change(arguments[0].long_integer, arguments[1].boolean);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [266] K hs_device_select_position_animation (@retail 0x2a4b90) */
static void hs_halo2_device_select_position_animation(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;

		result.bits = 0;
		result.boolean = (unsigned char)device_halo2_change_position_animation(arguments[0].long_integer,
			arguments[1].long_integer, arguments[2].real);
		hs_halo2_thread_return_value(thread_index, result.bits);
	}
}

/* [267] K hs_device_select_power_animation (@retail 0x2a4bf0) */
static void hs_halo2_device_select_power_animation(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		union hs_halo2_value result;

		result.bits = 0;
		result.boolean = (unsigned char)device_halo2_change_power_animation(arguments[0].long_integer, arguments[1].long_integer);
		hs_halo2_thread_return_value(thread_index, result.bits);
	}
}

/* [268] K hs_device_animate_position (@retail 0x2a4c50) */
static void hs_halo2_device_animate_position(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		device_halo2_position_motion_start(arguments[0].long_integer, arguments[1].real, arguments[2].real, arguments[3].real,
			arguments[4].real, arguments[5].boolean);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

/* [269] K hs_device_animate_power (@retail 0x2a4cb0) */
static void hs_halo2_device_animate_power(
	short function_index,
	long thread_index,
	boolean initialize)
{
	union hs_halo2_value *arguments = hs_halo2_arguments(function_index, thread_index, initialize);

	if (arguments)
	{
		device_halo2_power_motion_start(arguments[0].long_integer, arguments[1].real, arguments[2].real, arguments[3].real,
			arguments[4].real);
		hs_halo2_thread_return_value(thread_index, 0);
	}
}

struct hs_halo2_evaluator_name const hs_halo2_device_evaluators[] =
{
	{ "hs_machine_override_lock_output", hs_halo2_machine_override_lock_output },
	{ "hs_device_change_power", hs_halo2_device_change_power },
	{ "hs_evaluate_device_power", hs_halo2_evaluate_device_power },
	{ "hs_device_request_position", hs_halo2_device_request_position },
	{ "hs_evaluate_device_position", hs_halo2_evaluate_device_position },
	{ "hs_device_snap_position", hs_halo2_device_snap_position },
	{ "hs_evaluate_device_group_value", hs_halo2_evaluate_device_group_value },
	{ "hs_device_group_request_value", hs_halo2_device_group_request_value },
	{ "hs_device_group_snap", hs_halo2_device_group_snap },
	{ "hs_machine_set_one_sided", hs_halo2_machine_set_one_sided },
	{ "hs_door_enable_auto_open", hs_halo2_door_enable_auto_open },
	{ "hs_door_enable_auto_close", hs_halo2_door_enable_auto_close },
	{ "hs_device_group_limit_changes", hs_halo2_device_group_limit_changes },
	{ "hs_device_select_position_animation", hs_halo2_device_select_position_animation },
	{ "hs_device_select_power_animation", hs_halo2_device_select_power_animation },
	{ "hs_device_animate_position", hs_halo2_device_animate_position },
	{ "hs_device_animate_power", hs_halo2_device_animate_power },
};
long const hs_halo2_device_evaluator_count = (long)NUMBEROF(hs_halo2_device_evaluators);

/* ---------- the trace (ours) */

static void devices_halo2_trace_line(
	char const *line)
{
	char const *text;

	for (text = line; *text; text++)
	{
		devices_halo2_trace.hash ^= (unsigned char)*text;
		devices_halo2_trace.hash = (devices_halo2_trace.hash * 16777619UL) & 0xFFFFFFFFUL;
	}
	devices_halo2_trace.lines++;
	if (devices_halo2_trace.file)
		fputs(line, devices_halo2_trace.file);
}

void devices_halo2_trace_open(
	void)
{
	char const *path = getenv("HALO_H2_ENGINE_DEVICE_TRACE");

	devices_halo2_trace_close();
	memset(&devices_halo2_counts, 0, sizeof(devices_halo2_counts));
	devices_halo2_trace.hash = 2166136261UL;
	devices_halo2_trace.lines = 0;
	memset(devices_halo2_trace.last_id, 0xFF, sizeof(devices_halo2_trace.last_id));
	memset(devices_halo2_trace.opener, 0xFF, sizeof(devices_halo2_trace.opener));
	devices_halo2_trace.on = path && *path;
	devices_halo2_trace.nodes = getenv("HALO_H2_ENGINE_DEVICE_NODES") != NULL;
	if (devices_halo2_trace.on)
		devices_halo2_trace.file = platform_host_fopen(path, "w");
}

/* a line for each device whose state changed since its last line: its
groups' values and flags, power, position, their velocities, the flags,
the delay, the position channel's frame and, for a machine, its flags and
open ticks (and with the nodes on, its node 1's place in the world) */
void devices_halo2_trace_tick(
	void)
{
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	long game_time = device_halo2_game_time();
	long index;

	if (!devices_halo2_trace.on || !headers || !headers->valid)
		return;
	for (index = data_halo2_next_index(headers, NONE); index != NONE; index = data_halo2_next_index(headers, index))
	{
		struct device_halo2 const *device = device_halo2_get(index);
		struct device_group_halo2 const *power_group, *position_group;
		struct object_halo2_header const *header;
		unsigned long hash = 2166136261UL;
		char line[512];
		char const *text;
		int used;
		long slot = index & 0xFFFF;

		if (!device || slot >= OBJECTS_HALO2_CAPACITY)
			continue;
		header = object_halo2_header_get(index);
		power_group = device_group_halo2_get(device->power_group_index);
		position_group = device_group_halo2_get(device->position_group_index);
		used = snprintf(line, sizeof(line), "object %ld type %d tag %lx power %.6f %.6f group %ld %.6f %x position %.6f %.6f group %ld %.6f %x"
			" flags %lx delay %d frame %.4f", slot, (int)header->type, (unsigned long)(device->object.definition_index & 0xFFFF),
			device->power, device->power_velocity, device->power_group_index == NONE ? -1L : (device->power_group_index & 0xFFFF),
			power_group ? power_group->value : -1.0f, power_group ? (unsigned)power_group->flags : 0u, device->position,
			device->position_velocity, device->position_group_index == NONE ? -1L : (device->position_group_index & 0xFFFF),
			position_group ? position_group->value : -1.0f, position_group ? (unsigned)position_group->flags : 0u,
			(unsigned long)device->flags, (int)device->delay_ticks,
			device_halo2_channel_valid(&device->channels[_device_halo2_channel_position]) ?
				device->channels[_device_halo2_channel_position].frame_position : -1.0f);
		if (header->type == _object_halo2_machine && used > 0 && used < (int)sizeof(line))
		{
			struct machine_halo2 const *machine = (struct machine_halo2 const *)device;

			long opener = devices_halo2_trace.opener[slot];

			used += snprintf(line + used, sizeof(line) - (size_t)used, " machine %lx open %ld by %ld", (unsigned long)machine->flags,
				machine->door_open_ticks, opener == NONE ? -1L : (opener & 0xFFFF));
		}
		if (devices_halo2_trace.nodes && used > 0 && used < (int)sizeof(line))
		{
			long count = 0;
			real_matrix4x3 const *matrices = object_halo2_node_matrices_get(index, &count);

			used += snprintf(line + used, sizeof(line) - (size_t)used, " at %.4f %.4f %.4f", device->object.position.x,
				device->object.position.y, device->object.position.z);
			if (matrices && count > 1 && used < (int)sizeof(line))
			{
				used += snprintf(line + used, sizeof(line) - (size_t)used, " node1 %.4f %.4f %.4f", matrices[1].position.x,
					matrices[1].position.y, matrices[1].position.z);
			}
		}
		for (text = line; *text; text++)
		{
			hash ^= (unsigned char)*text;
			hash = (hash * 16777619UL) & 0xFFFFFFFFUL;
		}
		if (devices_halo2_trace.last_id[slot] == index && devices_halo2_trace.last_hash[slot] == hash)
			continue;
		devices_halo2_trace.last_id[slot] = index;
		devices_halo2_trace.last_hash[slot] = hash;
		{
			char out[600];

			snprintf(out, sizeof(out), "%ld %s\n", game_time, line);
			devices_halo2_trace_line(out);
		}
	}
}

unsigned long devices_halo2_trace_digest(
	long *lines)
{
	if (lines)
		*lines = devices_halo2_trace.lines;
	return devices_halo2_trace.hash;
}

void devices_halo2_trace_close(
	void)
{
	if (devices_halo2_trace.file)
		fclose(devices_halo2_trace.file);
	devices_halo2_trace.file = NULL;
	devices_halo2_trace.on = FALSE;
}

void devices_halo2_describe(
	void (*print)(char const *format, ...))
{
	struct data_halo2_array *groups = device_groups_halo2_array();
	struct data_halo2_array *headers = objects_halo2_globals.headers;
	long devices = 0, machines = 0, index;

	for (index = headers ? data_halo2_next_index(headers, NONE) : NONE; index != NONE; index = data_halo2_next_index(headers, index))
	{
		if (device_halo2_get(index))
		{
			devices++;
			if (object_halo2_header_get(index)->type == _object_halo2_machine)
				machines++;
		}
	}
	print("halo2 devices: %ld groups, %ld devices (%ld machines), %ld requests, %ld opened by units, %ld effects, %ld sounds",
		groups ? groups->actual_count : 0L, devices, machines, devices_halo2_counts.group_requests,
		devices_halo2_counts.doors_opened_by_units, devices_halo2_counts.effects_started, devices_halo2_counts.sounds_started);
}

#endif
