/*
DEVICES_HALO2.H

Halo 2's devices (kind 2, docs/halo2-engine.md): the machines (doors,
platforms, gears), controls and light fixtures of a level. Each follows a
power group and a position group, targets several devices can share; the
device's power and position move toward them each tick at its
definition's speeds, and its "position" and "power" animations show where
it is. A door opens when a unit comes near (the automatic doors) or when a
script or a control asks its group, and closes after its time open.

For other systems: device_halo2_get gives the device's state, the
device_group_halo2_* and device_halo2_* calls are Kirk's for scripts and
controls, and the types' callbacks are in object_types_halo2.c's table.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/objects/devices.cpp, device_position_snap.cpp,
machine_object_type.cpp, machine_door_automation.cpp, device_control.cpp,
scenario_light_fixtures.cpp, K/src/base/math/motion_smoothing.cpp
(real_approach_with_acceleration), K/src/scripts/hs_game_evaluators.cpp
[253-269]; each function cites its original.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __DEVICES_HALO2_H
#define __DEVICES_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "objects/objects_halo2.h"
#include "animations/animation_state_halo2.h"

/* ---------- constants */

enum
{
	/* K e_device_channel */
	_device_halo2_channel_position = 0,
	_device_halo2_channel_power,
	DEVICE_HALO2_CHANNEL_COUNT,

	/* K devices.cpp, devices.h: s_device flags */
	DEVICE_HALO2_FROM_PLACEMENT_FLAG = 0x1,
	DEVICE_HALO2_INOPERABLE_FLAG = 0x2,
	DEVICE_HALO2_MOVED_FLAG = 0x4,
	DEVICE_HALO2_SCRIPTED_POSITION_FLAG = 0x8,
	DEVICE_HALO2_SCRIPTED_POWER_FLAG = 0x10,
	DEVICE_HALO2_POSITION_MOTION_FINISHED_FLAG = 0x20,
	DEVICE_HALO2_POWER_MOTION_FINISHED_FLAG = 0x40,
	DEVICE_HALO2_FORCE_UPDATE_FLAG = 0x80,
	DEVICE_HALO2_CAN_MOVE_FLAG = 0x100,

	/* K s_device_group flags */
	DEVICE_GROUP_HALO2_SINGLE_CHANGE_FLAG = 0x1,
	DEVICE_GROUP_HALO2_CHANGED_FLAG = 0x2,
	DEVICE_GROUP_HALO2_PRIVATE_FLAG = 0x4,

	/* K machine_object_type.h, machine_object_type.cpp: s_machine flags */
	MACHINE_HALO2_NOT_AUTOMATIC_FLAG = 0x1,
	MACHINE_HALO2_NEVER_CLOSES_FLAG = 0x2,
	MACHINE_HALO2_ONE_SIDED_FLAG = 0x4,
	MACHINE_HALO2_ONE_SIDED_FOR_PLAYER_FLAG = 0x8,
	MACHINE_HALO2_LOCK_OVERRIDE_FLAG = 0x10,
	MACHINE_HALO2_OPEN_ON_MELEE_FLAG = 0x20,
	MACHINE_HALO2_CLEAR_KEYFRAMED_VELOCITIES_FLAG = 0x40,

	/* K s_machine_definition type */
	_machine_halo2_door = 0,
	_machine_halo2_platform,
	_machine_halo2_gear,

	DEVICE_HALO2_SIZE = 0x1CC,
	MACHINE_HALO2_SIZE = 0x1E0,
};

/* ---------- structures */

/* K s_device_motion: a script's motion, in fractions of the animation */
struct device_motion_halo2
{
	real position;
	real velocity;
	real start;
	real target;
	real acceleration_boundary;
	real deceleration_boundary;
	real cruise_velocity;
	real duration;
};

/* K s_device: the object, then the device's own state */
struct device_halo2
{
	struct object_halo2 object;
	unsigned long flags;               /* DEVICE_HALO2_*_FLAG */
	long power_group_index;
	real power;
	real power_velocity;
	long position_group_index;
	real position;
	real position_velocity;
	short delay_ticks;
	unsigned char unknown14a[2];
	struct device_motion_halo2 position_motion;
	struct device_motion_halo2 power_motion;
	struct animation_channel_halo2 channels[DEVICE_HALO2_CHANNEL_COUNT];
};

/* K s_machine: the device, then the machine's own */
struct machine_halo2
{
	struct device_halo2 device;
	unsigned long flags;               /* MACHINE_HALO2_*_FLAG */
	long door_open_ticks;              /* counts while the open door's close timer runs */
	short pathfinding_index;
	unsigned char unknown1d6[4];
	short first_portal_reference;
	short portal_reference_count;
	unsigned char unknown1de[2];
};

/* K s_device_group (devices.h) */
struct device_group_halo2
{
	short salt;
	unsigned short flags;              /* DEVICE_GROUP_HALO2_*_FLAG */
	real value;
	real initial_value;
};

/* ---------- prototypes/DEVICES_HALO2.C */

/* the device (machine, control, light fixture) of an object, or NULL; the
machine of a machine */
struct device_halo2 *device_halo2_get(long object_index);
struct machine_halo2 *machine_halo2_get(long object_index);
/* the machine's owner of sectors in a BSP as it starts (K
path_bind_objects_to_bsp, pathfinding_object_owners.cpp @retail 0x295e60) */
void machine_halo2_bind_to_bsp(long machine_index, short bsp_index);
struct device_group_halo2 *device_group_halo2_get(long group_index);

/* K device_groups_create_from_scenario (@retail 0x107a30), from
objects_halo2_system_begin_map (K device_groups_open_for_map) */
void device_groups_halo2_create_from_scenario(void);

/* the device types' callbacks (object_types_halo2.c): K
device_reset_on_creation (@retail 0x106510) with machine_new (@0x115190),
device_apply_scenario_placement (@0x1076e0) with machine_place
(@0x115020), control_place_from_scenario (@0x11b980),
light_fixture_place_from_scenario (@0x11bdc0), device_advance_tick
(@0x106790) with machine_tick (@0x1152e0), device_on_removal (@0x106780),
device_export_function (@0x106d70), device_adjust_node_orientations
(@0x107000) */
boolean device_halo2_create(long device_index, struct object_halo2_placement const *placement);
void device_halo2_place(long device_index, void const *placement_record);
boolean device_halo2_update(long device_index);
void device_halo2_remove(long device_index);
boolean device_halo2_query_function_value(long device_index, long name, real *value, boolean *active);
void device_halo2_adjust_node_orientations(long device_index, unsigned long const *node_mask, long node_count,
	struct animation_orientation_halo2 *orientations);

/* Kirk's device calls (devices.cpp, device_position_snap.cpp,
machine_door_automation.cpp, device_control.cpp) */
boolean device_group_halo2_request_value(long group_index, real value);
void device_group_halo2_snap_value(long group_index, real value);
void device_group_halo2_set_single_change(long group_index, boolean single_change);
void device_groups_halo2_reset(void);
boolean device_halo2_request_position(long device_index, real value);
void device_halo2_snap_position(long device_index, real value);
void device_halo2_switch_power(long device_index, real value);
void device_halo2_mark_moved(long object_index);
boolean device_halo2_can_be_operated(long device_index);
boolean device_halo2_change_power_animation(long device_index, long name);
boolean device_halo2_change_position_animation(long device_index, long name, real blend_seconds);
void device_halo2_position_motion_start(long device_index, real target, real duration, real ramp_up, real ramp_down,
	boolean keep_velocity);
void device_halo2_power_motion_start(long device_index, real target, real duration, real ramp_up, real ramp_down);
void machine_halo2_door_set_automatic_opening(long machine_index, boolean enabled);
void machine_halo2_door_set_automatic_closing(long machine_index, boolean enabled);
void device_halo2_touched_by_unit(long device_index, long unit_index);

/* (ours) HALO_H2_ENGINE_DEVICE_TRACE=<file>: each tick, every device that
changed: its groups, power, position, velocities, flags and the position
channel's frame; with HALO_H2_ENGINE_DEVICE_NODES, a door's node 1 too.
The lines' count and hash, and the counts for the log */
void devices_halo2_trace_open(void);
void devices_halo2_trace_tick(void);
unsigned long devices_halo2_trace_digest(long *lines);
void devices_halo2_trace_close(void);
void devices_halo2_describe(void (*print)(char const *format, ...));

#endif

#endif
