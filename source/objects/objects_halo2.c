/*
OBJECTS_HALO2.C

Halo 2's objects (objects_halo2.h). Each function cites its original in
Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "memory/data_halo2.h"
#include "memory/loop_allocator_halo2.h"
#include "objects/objects_halo2.h"
#include "saved games/game_state_halo2.h"

#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZEs) */
typedef char objects_halo2_header_size_check[sizeof(struct object_halo2_header) == OBJECTS_HALO2_HEADER_SIZE ? 1 : -1];
typedef char objects_halo2_light_globals_size_check[
	sizeof(struct objects_halo2_light_globals) == OBJECTS_HALO2_LIGHT_GLOBALS_SIZE ? 1 : -1];

/* ---------- globals */

struct objects_halo2_globals objects_halo2_globals;

/* ---------- private code */

/* K object_widgets_initialize (@retail 0xd4830): the widgets, then each
widget type's initialize in K g_object_widget_type_table's order: the
antennas (K antennas_pool_create @retail 0x115d10), the cloths (K
cloths_initialize @retail 0x116a10) and the liquids (K liquids_initialize
@retail 0xc3a40) */
static void objects_halo2_widgets_initialize(
	void)
{
	objects_halo2_globals.widgets = data_halo2_new("widget", OBJECTS_HALO2_WIDGET_CAPACITY, OBJECTS_HALO2_WIDGET_SIZE, 0);
	objects_halo2_globals.antennas = data_halo2_new("antenna", OBJECTS_HALO2_ANTENNA_CAPACITY, OBJECTS_HALO2_ANTENNA_SIZE, 0);
	objects_halo2_globals.cloths = data_halo2_new("cloth", OBJECTS_HALO2_CLOTH_CAPACITY, OBJECTS_HALO2_CLOTH_SIZE, 0);
	objects_halo2_globals.liquids = data_halo2_new("liquid", OBJECTS_HALO2_LIQUID_CAPACITY, OBJECTS_HALO2_LIQUID_SIZE, 0);
}

/* K object_type_list_link (@retail 0x1088e0): each object type's
initialize, once each, in the list's order. Of the 17 types only the
devices' takes anything (K device_groups_initialize @retail 0x106460); the
rest are empty or missing (K's type tables in scenery.cpp, bipeds.cpp,
vehicles.cpp, weapons.cpp, items.cpp, ...) */
static void objects_halo2_types_initialize(
	void)
{
	objects_halo2_globals.device_groups = data_halo2_new("device groups", OBJECTS_HALO2_DEVICE_GROUP_CAPACITY,
		OBJECTS_HALO2_DEVICE_GROUP_SIZE, 0);
}

/* K lights_pool_create (@retail 0xbffa0): the lights, their globals (cut
from the state in place: the same as a reserve of 0xC), and the lights'
partition if the lights fit */
static void objects_halo2_lights_initialize(
	void)
{
	objects_halo2_globals.lights = data_halo2_new("lights", OBJECTS_HALO2_LIGHT_CAPACITY, OBJECTS_HALO2_LIGHT_SIZE, 0);
	objects_halo2_globals.light_globals = game_state_halo2_reserve_block(NULL, NULL, OBJECTS_HALO2_LIGHT_GLOBALS_SIZE);
	if (objects_halo2_globals.light_globals)
		objects_halo2_globals.light_globals->is_rendering_enabled = TRUE;
	if (objects_halo2_globals.lights)
		cluster_partition_halo2_new(&objects_halo2_globals.light_partition, "light", 0);
}

/* ---------- public code */

/* K objects_system_create (@retail 0xb67c0) */
void objects_halo2_system_create(
	void)
{
	objects_halo2_widgets_initialize();
	objects_halo2_types_initialize();
	objects_halo2_lights_initialize();
	objects_halo2_globals.headers = data_halo2_new("object", OBJECTS_HALO2_CAPACITY, OBJECTS_HALO2_HEADER_SIZE, 0);
	objects_halo2_globals.memory = loop_allocator_halo2_new_in_game_state(OBJECTS_HALO2_MEMORY_BYTES, "objects");
	objects_halo2_globals.object_globals = game_state_halo2_reserve_block(NULL, NULL, OBJECTS_HALO2_GLOBALS_SIZE);
	if (objects_halo2_globals.object_globals)
		memset(objects_halo2_globals.object_globals, 0, OBJECTS_HALO2_GLOBALS_SIZE);
	objects_halo2_globals.indices_by_name = game_state_halo2_reserve_block(NULL, NULL, OBJECTS_HALO2_SCENARIO_NAME_COUNT * 4);
	cluster_partition_halo2_new(&objects_halo2_globals.colliding_partition, "collideable object",
		OBJECTS_HALO2_CLUSTER_RECORD_SIZE);
	cluster_partition_halo2_new(&objects_halo2_globals.noncolliding_partition, "noncollideable object",
		OBJECTS_HALO2_CLUSTER_RECORD_SIZE);
}

void objects_halo2_system_dispose(
	void)
{
	memset(&objects_halo2_globals, 0, sizeof(objects_halo2_globals));
}

#endif
