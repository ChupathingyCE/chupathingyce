/*
OBJECTS_HALO2.H

Halo 2's objects (kind 1, beside objects.c): the object system's row of
the subsystem table (main_halo2.c, row 27) and what it takes of the game
state, in the Xbox's order: the widgets and each widget type's pool, the
object types' own storage, the lights, the objects' array and memory, the
object globals, the scenario names' objects, and the two cluster
partitions. Halo 1's objects.c is untouched.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later): K/src/objects/object_lifecycle.cpp,
K/src/objects/object_type_linking.cpp, K/src/objects/devices.cpp,
K/src/effects/object_widgets.cpp, K/src/effects/flexible_chain.cpp,
K/src/effects/cloth_pool.cpp, K/src/effects/liquids.cpp,
K/src/rendering/dynamic_lights.cpp, K/include/objects/object_base_type.h,
K/include/objects/object_datum.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __OBJECTS_HALO2_H
#define __OBJECTS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "structures/cluster_partitions_halo2.h"

/* ---------- constants */

enum
{
	/* K object_lifecycle.h, object_lifecycle.cpp, object_base_type.h */
	OBJECTS_HALO2_CAPACITY = 0x800,
	OBJECTS_HALO2_MEMORY_BYTES = 0x100000,
	OBJECTS_HALO2_SCENARIO_NAME_COUNT = 0x280,
	OBJECTS_HALO2_HEADER_SIZE = 0xC,
	OBJECTS_HALO2_GLOBALS_SIZE = 0x84,
	OBJECTS_HALO2_CLUSTER_RECORD_SIZE = 0x14,

	/* K object_widgets.cpp, flexible_chain.cpp, cloth_pool.cpp, liquids.cpp */
	OBJECTS_HALO2_WIDGET_CAPACITY = 0x40,
	OBJECTS_HALO2_WIDGET_SIZE = 0xC,
	OBJECTS_HALO2_ANTENNA_CAPACITY = 12,
	OBJECTS_HALO2_ANTENNA_SIZE = 0x2BC,
	OBJECTS_HALO2_CLOTH_CAPACITY = 8,
	OBJECTS_HALO2_CLOTH_SIZE = 0x1258,
	OBJECTS_HALO2_LIQUID_CAPACITY = 64,
	OBJECTS_HALO2_LIQUID_SIZE = 0x110,

	/* K devices.cpp, devices.h */
	OBJECTS_HALO2_DEVICE_GROUP_CAPACITY = 0x400,
	OBJECTS_HALO2_DEVICE_GROUP_SIZE = 0xC,

	/* K dynamic_lights.cpp, light_datum.h, hs_game_evaluators.h */
	OBJECTS_HALO2_LIGHT_CAPACITY = 350,
	OBJECTS_HALO2_LIGHT_SIZE = 0x110,
	OBJECTS_HALO2_LIGHT_GLOBALS_SIZE = 0xC,
};

/* ---------- structures */

/* K s_object_header_datum */
struct object_halo2_header
{
	short identifier;
	unsigned char flags;
	unsigned char type;          /* the object type (K e_object_kind) */
	short cluster_index;         /* NONE until placed */
	short size;                  /* bytes with the extra blocks and alignment */
	XPTR(void) object;
};

/* K s_light_globals */
struct objects_halo2_light_globals
{
	unsigned char is_switched_on;
	unsigned char pad01[3];
	long switch_start_time;
	unsigned char is_rendering_enabled;
	unsigned char pad09[3];
};

/* what the row keeps: the Xbox's globals of the same names (K
g_object_widgets, g_antennas, g_cloths, g_liquids, g_device_groups,
g_lights, g_light_globals, g_object_headers, g_object_memory,
g_object_globals, g_object_indices_by_name, the partitions) */
struct objects_halo2_globals
{
	struct data_halo2_array *widgets;
	struct data_halo2_array *antennas;
	struct data_halo2_array *cloths;
	struct data_halo2_array *liquids;
	struct data_halo2_array *device_groups;
	struct data_halo2_array *lights;
	struct objects_halo2_light_globals *light_globals;
	struct cluster_partition_halo2 light_partition;
	struct data_halo2_array *headers;
	struct loop_allocator_halo2 *memory;
	unsigned char *object_globals;
	long *indices_by_name;
	struct cluster_partition_halo2 colliding_partition;
	struct cluster_partition_halo2 noncolliding_partition;
};

extern struct objects_halo2_globals objects_halo2_globals;

/* ---------- prototypes/OBJECTS_HALO2.C */

/* K objects_system_create (@retail 0xb67c0) */
void objects_halo2_system_create(void);
/* K objects_system_shut_down: the pointers dropped (the memory is the
game state's) */
void objects_halo2_system_dispose(void);
/* K objects_system_begin_map (@retail 0xb69d0) and end_map (@retail 0xb6ab0) */
void objects_halo2_system_begin_map(void);
void objects_halo2_system_end_map(void);

#endif

#endif
