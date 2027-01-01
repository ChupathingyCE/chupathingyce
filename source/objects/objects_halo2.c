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

/* the heads NONE and both directions' links valid and empty, as K's
begin_map does for each partition */
static void objects_halo2_partition_empty(
	struct cluster_partition_halo2 *partition)
{
	memset(partition->cluster_first_data_references, 0xFF, CLUSTER_PARTITION_HALO2_MAXIMUM_CLUSTERS * 4);
	data_halo2_make_valid(partition->cluster_references);
	data_halo2_make_valid(partition->data_references);
}

static void objects_halo2_partition_invalidate(
	struct cluster_partition_halo2 *partition)
{
	partition->cluster_references->valid = FALSE;
	partition->data_references->valid = FALSE;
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

/* K objects_system_begin_map (@retail 0xb69d0): the widgets and their
pools made valid and emptied (K object_widgets_on_map_load @retail 0xd4890),
the object types' map_begin (only the devices' does anything: K
device_groups_open_for_map @retail 0x1064e0; the scenario's groups come with
the scenario's definitions), the lights reset (K lights_reset @retail
0xc0040), then the objects, their names and both partitions emptied and the
globals' per-map values reset */
void objects_halo2_system_begin_map(
	void)
{
	struct objects_halo2_globals *globals = &objects_halo2_globals;
	unsigned char *state = globals->object_globals;

	if (!globals->headers || !state)
		return;
	data_halo2_make_valid(globals->widgets);
	data_halo2_make_valid(globals->antennas);
	data_halo2_make_valid(globals->cloths);
	data_halo2_make_valid(globals->liquids);
	data_halo2_make_valid(globals->device_groups);
	data_halo2_make_valid(globals->lights);
	globals->light_globals->is_rendering_enabled = TRUE;
	objects_halo2_partition_empty(&globals->light_partition);
	globals->light_globals->is_switched_on = FALSE;
	globals->light_globals->switch_start_time = 0;

	data_halo2_make_valid(globals->headers);
	memset(globals->indices_by_name, 0xFF, OBJECTS_HALO2_SCENARIO_NAME_COUNT * 4);
	objects_halo2_partition_empty(&globals->colliding_partition);
	objects_halo2_partition_empty(&globals->noncolliding_partition);

	/* K s_object_globals: updating, the garbage count and first, the two
	unread words, the last loud shot, the sound curves and final pose flags */
	state[0x3] = 0;
	*(short *)(state + 0x4) = 0;
	*(long *)(state + 0x8) = NONE;
	*(long *)(state + 0xC) = 0;
	*(long *)(state + 0x10) = 0;
	*(long *)(state + 0x14) = 0;
	state[0x81] = 0;
	state[0x80] = 0;
}

/* K objects_system_end_map (@retail 0xb6ab0): the widgets and types closed
(K object_widgets_on_map_unload @retail 0xd48d0, device_groups_close_with_map
@retail 0x106500), the lights and their links invalid, every object freed
(none yet: objects come with the definitions), then the objects' array and
both partitions invalid */
void objects_halo2_system_end_map(
	void)
{
	struct objects_halo2_globals *globals = &objects_halo2_globals;

	if (!globals->headers)
		return;
	globals->antennas->valid = FALSE;
	globals->cloths->valid = FALSE;
	globals->liquids->valid = FALSE;
	globals->widgets->valid = FALSE;
	globals->device_groups->valid = FALSE;
	globals->lights->valid = FALSE;
	objects_halo2_partition_invalidate(&globals->light_partition);
	globals->headers->valid = FALSE;
	objects_halo2_partition_invalidate(&globals->colliding_partition);
	objects_halo2_partition_invalidate(&globals->noncolliding_partition);
}

#endif
