"""Halo 2's tag definitions (port/common/halo2/definitions; its README).

The definitions, the window reader (source/cache/cache_files_halo2.c) and
the native file layer it maps maps with are compiled as the 64-bit builds
compile them (tools/lp64_rewrite.py), with small stand-ins for the game's
headers, for tag_get (its Halo 2 branch, which is all tag_get does while a
Halo 2 map is loaded) and for the platform's window (xbox_memory.c), as
tools/test_halo2_engine_tags.py does.

Compiling checks every record's Xbox size and offsets (Kirk's checks, in
the headers). With HALO_H2_XBOX_MAPS (the Xbox's Halo 2 maps, version 8),
each of the twelve multiplayer maps the Xbox shipped with is loaded into
the window and every tag of these groups is read through tag_get with the
new records:
- globals (matg), scenario (scnr), object (obje: every object tag), item,
  unit, biped, vehicle (vehi), weapon, physics model (phmo), and each structure's collision
  BSP (sbsp +0x14);
- each tag is at least its record's size;
- every block in them, and in the records they lead to, lies wholly in the
  map's tag memory (its pointers stay in the window), and so does every
  lone pointer;
- known fields: the object type matches the tag's group, the scenario is a
  multiplayer map with the structures the reader found and players' starts,
  palettes name tags of their own group, a biped's stored cosine and sines
  are those of its slope angles, a vehicle's physics type, steering mode,
  gears (reverse first, negative) and points are in range, a weapon's triggers and barrels name
  barrels and magazines it has, a physics model's bodies name shapes it
  has, and a collision BSP's surfaces, edges and vertices name each other
  in range.
Skipped without the folder: no map is fetched from anywhere. Nothing is
written to the files."""
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
DEFINITIONS = ROOT / "port/common/halo2/definitions"
NATIVE = ROOT / "port/common/native/game"
CACHE = ROOT / "source/cache"
MCC = ROOT / "port/common/halo2/mcc"
ZLIB = ROOT / "port/third_party/zlib"
HALO2 = ROOT / "port/linux/game/halo2"
MAPS = ["ascension", "beavercreek", "burial_mounds", "coagulation", "colossus", "cyclotron", "foundation", "headlong",
        "lockout", "midship", "waterworks", "zanzibar"]

CSERIES = r"""
#ifndef STAND_IN_CSERIES
#define STAND_IN_CSERIES
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
typedef unsigned char byte;
typedef unsigned short word;
typedef float real;
typedef unsigned char boolean;
#define TRUE 1
#define FALSE 0
#define NONE -1
#define _stricmp strcasecmp
/* (the platform's window, as xbox_address.h has it in the 64-bit builds) */
extern unsigned long long test_window_base;
#define XPTR(type) unsigned int
#define XBOX_NULL 0
static __inline__ void *xbox_pointer(unsigned int address)
{
	return address ? (void *)(test_window_base + address) : (void *)0;
}
static __inline__ unsigned int xbox_address(void const *pointer)
{
	return pointer ? (unsigned int)((unsigned long long)pointer - test_window_base) : 0;
}
#endif
"""

CSERIES_WINDOWS = r"""
#define PAGE_READWRITE 0x04
void *XPhysicalAlloc(unsigned int size, unsigned int physical_address, unsigned int alignment, unsigned int protect);
void XPhysicalFree(void *address);
void XPhysicalProtect(void *address, unsigned int size, unsigned int protect);
"""

REAL_MATH = r"""
/* (the engine's math types the definitions use, laid out as
source/math/real_math.h has them) */
#ifndef STAND_IN_REAL_MATH
#define STAND_IN_REAL_MATH
union real_point3d { real n[3]; struct { real x, y, z; }; };
typedef union real_point3d real_point3d;
union real_vector2d { real n[2]; struct { real i; real j; }; };
typedef union real_vector2d real_vector2d;
union real_vector3d { real n[3]; struct { real i, j, k; }; };
typedef union real_vector3d real_vector3d;
struct real_matrix4x3
{
	real scale;
	union
	{
		real n[4][3];
		struct { real_vector3d forward; real_vector3d left; real_vector3d up; real_point3d position; };
	};
};
typedef struct real_matrix4x3 real_matrix4x3;
struct real_plane3d { real_vector3d n; real d; };
typedef struct real_plane3d real_plane3d;
union real_rgb_color { real n[3]; struct { real red, green, blue; }; };
typedef union real_rgb_color real_rgb_color;
#endif
"""

TAG_GROUPS = r"""
/* (tag_get: its Halo 2 branch, in the harness) */
void *tag_get(long group_tag, long tag_index);
"""

HARNESS = r"""
#include "cseries.h"
#include "cseries_windows.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "cache/cache_files_halo2.h"
#include "cache/physical_memory_map_halo2.h"
#include "definitions_halo2.h"
#include <sys/mman.h>
#include <unistd.h>

unsigned long long test_window_base;
static unsigned long block_size[16];
static void *block_at[16];

/* the window: 4 GB reserved; a placed block mapped read-write where asked */
void *XPhysicalAlloc(unsigned long size, unsigned long physical_address, unsigned long alignment, unsigned long protect)
{
	void *at = (void *)(test_window_base + 0x80000000ULL + physical_address);
	unsigned long long page = (unsigned long long)getpagesize();
	unsigned long long first = (unsigned long long)at & ~(page - 1);
	unsigned long long end = ((unsigned long long)at + size + page - 1) & ~(page - 1);
	int k;

	(void)alignment; (void)protect;
	if (mmap((void *)first, end - first, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0) !=
		(void *)first)
	{
		return NULL;
	}
	for (k = 0; k < 16 && block_at[k]; k++)
		;
	if (k < 16)
	{
		block_at[k] = at;
		block_size[k] = size;
	}
	return at;
}
void XPhysicalFree(void *address)
{
	int k;

	for (k = 0; k < 16; k++)
	{
		if (block_at[k] == address)
		{
			unsigned long long page = (unsigned long long)getpagesize();
			unsigned long long first = (unsigned long long)address & ~(page - 1);

			mmap((void *)first, ((unsigned long long)address + block_size[k] - first + page - 1) & ~(page - 1), PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED, -1, 0);
			block_at[k] = NULL;
		}
	}
}
/* (the MCC reader's window pages: an Xbox map takes none) */
void *halo2_mcc_memory_reserve(unsigned int address, unsigned int size) { (void)address; (void)size; return NULL; }
void halo2_mcc_memory_release(void *allocation, unsigned int size) { (void)allocation; (void)size; }
void XPhysicalProtect(void *address, unsigned int size, unsigned int protect) { (void)address; (void)size; (void)protect; }
void platform_log(char const *format, ...) { (void)format; }
unsigned long long vita_host_time_us(void) { return 0; }
void h2_build_heap_pressure_add(void (*release)(void)) { (void)release; }
void h2_build_heap_pressure_remove(void (*release)(void)) { (void)release; }

/* tag_get as cache_files.c has it while a Halo 2 map is loaded */
void *tag_get(long group_tag, long tag_index)
{
	return cache_files_halo2_loaded() ? cache_files_halo2_tag_get((unsigned long)group_tag, tag_index) : NULL;
}

static int failures;
static long checked_blocks, checked_fields;
static char const *current_tag = "";

#define CHECK(what, ok) do { checked_fields++; if (!(ok)) { failures++; if (failures < 40) printf("FAIL %s (%s)\n", what, current_tag); } } while (0)
/* a block of element_size-byte elements lies wholly in tag memory */
#define BLOCK(what, block, element_size) do { checked_blocks++; if (!tag_block_halo2_valid((block), (element_size))) { failures++; if (failures < 40) printf("FAIL block %s: %ld at 0x%08x (%s)\n", what, (long)(block)->count, (unsigned)(block)->address, current_tag); } } while (0)

static boolean in_tag_memory(unsigned int address)
{
	struct cache_file_halo2_header const *header = cache_files_halo2_header();

	return address >= CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS &&
		address < CACHE_FILE_HALO2_TAG_MEMORY_ADDRESS + (unsigned int)header->tag_memory_size;
}
#define POINTER(what, address) CHECK(what, !(address) || in_tag_memory(address))

static long tag_size(long tag_index)
{
	struct cache_file_halo2_tag_instance const *instance =
		cache_files_halo2_tag_instance(tag_index & HALO2_TAG_INDEX_MASK);

	return instance ? instance->size : 0;
}

/* a reference names no tag, or a tag of its group */
static void check_reference(char const *what, struct tag_reference_halo2 const *reference)
{
	CHECK(what, reference->index == NONE ||
		(cache_files_halo2_tag_group(reference->index) != (unsigned long)NONE &&
			(!reference->group_tag || reference->group_tag == (unsigned long)NONE ||
				cache_files_halo2_tag_is_group(reference->index, reference->group_tag))));
}

/* an index names no tag or a tag of group */
static void check_index(char const *what, long tag_index, unsigned long group)
{
	CHECK(what, tag_index == NONE || (tag_index != 0 && cache_files_halo2_tag_is_group(tag_index, group)));
}

/* which object type each group is (the object type table's order) */
static long object_type_of(unsigned long group)
{
	static unsigned long const groups[NUMBER_OF_OBJECT_TYPES_HALO2] = { 'bipd', 'vehi', 'weap', 'eqip', 'garb',
		'proj', 'scen', 'mach', 'ctrl', 'lifi', 'ssce', 'bloc', 'crea' };
	long k;

	for (k = 0; k < NUMBER_OF_OBJECT_TYPES_HALO2; k++)
	{
		if (groups[k] == group)
			return k;
	}
	return NONE;
}

static long globals_count, scenario_count, object_count, item_count, unit_count, biped_count, vehicle_count, weapon_count,
	physics_count, collision_count;

static void check_globals(void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	long k;

	current_tag = "globals";
	CHECK("the globals", globals != NULL);
	if (!globals)
		return;
	globals_count++;
	CHECK("its size", tag_size(cache_files_halo2_globals_index()) >= (long)sizeof(struct globals_halo2));
	BLOCK("sound globals", &globals->sound_globals, (long)sizeof(struct globals_sound_halo2));
	BLOCK("ai globals", &globals->ai_globals, 1);
	BLOCK("difficulty", &globals->difficulty, 1);
	BLOCK("grenades", &globals->grenades, 1);
	BLOCK("render settings", &globals->render_settings, 1);
	BLOCK("interface tags", &globals->interface_tags, 1);
	BLOCK("player representations", &globals->player_representations, 1);
	BLOCK("materials", &globals->materials, 1);
	BLOCK("player colors", &globals->player_colors, (long)sizeof(real_rgb_color));
	BLOCK("campaign paths", &globals->campaign_paths, 1);
	BLOCK("level definitions", &globals->level_definitions, 1);
	POINTER("physics effect", globals->physics_effect);
	POINTER("collision damage", globals->collision_damage);
	POINTER("damage table", globals->damage_table);
	POINTER("camera tracks", globals->camera_tracks);
	POINTER("player control", globals->player_control);
	POINTER("player information", globals->player_information);
	POINTER("falling damage", globals->falling_damage);
	CHECK("the multiplayer globals", cache_files_halo2_tag_is_group(globals->multiplayer_globals_tag_index, 'mulg'));
	CHECK("players' colors", globals->player_colors.count > 0);
	check_index("the default lighting", globals->lighting_parameters_index, 'gldf');
	for (k = 0; k < globals->player_colors.count; k++)
	{
		real_rgb_color const *color = TAG_BLOCK_HALO2_GET(&globals->player_colors, k, real_rgb_color);

		CHECK("a player color", color && color->red >= 0.0f && color->red <= 1.0f && color->green >= 0.0f &&
			color->green <= 1.0f && color->blue >= 0.0f && color->blue <= 1.0f);
	}
	if (globals->sound_globals.count > 0)
	{
		struct globals_sound_halo2 const *sound = TAG_BLOCK_HALO2_GET(&globals->sound_globals, 0, struct globals_sound_halo2);

		check_index("the sound classes", sound->sound_classes_tag_index, 'sncl');
	}
}

static void check_palette(char const *what, struct tag_block_halo2 const *palette, unsigned long group)
{
	long k;

	BLOCK(what, palette, (long)sizeof(struct scenario_palette_entry_halo2));
	for (k = 0; k < palette->count; k++)
	{
		struct scenario_palette_entry_halo2 const *entry = TAG_BLOCK_HALO2_GET(palette, k, struct scenario_palette_entry_halo2);

		check_index(what, entry ? entry->tag_index : 0, group);
	}
}

static void check_placements(char const *what, struct tag_block_halo2 const *placements, long size,
	struct tag_block_halo2 const *palette)
{
	long k;

	BLOCK(what, placements, size);
	for (k = 0; k < placements->count; k++)
	{
		struct scenario_object_placement_halo2 const *placement = tag_block_halo2_element(placements, k, size);

		CHECK(what, placement && (placement->palette_index == NONE ||
			(placement->palette_index >= 0 && placement->palette_index < palette->count)));
		CHECK(what, placement && isfinite(placement->position.x) && isfinite(placement->position.y) &&
			isfinite(placement->position.z));
	}
}

static void check_scenario(void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long k;

	current_tag = "scenario";
	CHECK("the scenario", scenario != NULL);
	if (!scenario)
		return;
	scenario_count++;
	CHECK("its size", tag_size(cache_files_halo2_scenario_index()) >= (long)sizeof(struct scenario_halo2));
	CHECK("a multiplayer map", scenario->type == _map_type_halo2_multiplayer);
	CHECK("the header's type", cache_files_halo2_header()->type == scenario->type);
	BLOCK("skies", &scenario->skies, (long)sizeof(struct tag_reference_halo2));
	for (k = 0; k < scenario->skies.count; k++)
		check_reference("a sky", TAG_BLOCK_HALO2_GET(&scenario->skies, k, struct tag_reference_halo2));
	BLOCK("object names", &scenario->object_names, 0x24);
	check_palette("scenery palette", &scenario->scenery_palette, 'scen');
	check_placements("scenery", &scenario->scenery_placements, (long)sizeof(struct scenario_scenery_placement_halo2),
		&scenario->scenery_palette);
	check_palette("biped palette", &scenario->biped_palette, 'bipd');
	check_placements("bipeds", &scenario->biped_placements, (long)sizeof(struct scenario_unit_placement_halo2),
		&scenario->biped_palette);
	check_palette("vehicle palette", &scenario->vehicle_palette, 'vehi');
	check_placements("vehicles", &scenario->vehicle_placements, (long)sizeof(struct scenario_unit_placement_halo2),
		&scenario->vehicle_palette);
	check_palette("equipment palette", &scenario->equipment_palette, 'eqip');
	BLOCK("equipment", &scenario->equipment_placements, 1);
	check_palette("weapon palette", &scenario->weapon_palette, 'weap');
	check_placements("weapons", &scenario->weapon_placements, (long)sizeof(struct scenario_weapon_placement_halo2),
		&scenario->weapon_palette);
	BLOCK("device groups", &scenario->device_groups, 0x28);
	check_palette("machine palette", &scenario->machine_palette, 'mach');
	check_placements("machines", &scenario->machine_placements, 0x48, &scenario->machine_palette);
	check_palette("control palette", &scenario->control_palette, 'ctrl');
	check_palette("light fixture palette", &scenario->light_fixture_palette, 'lifi');
	check_placements("light fixtures", &scenario->light_fixture_placements, 0x54, &scenario->light_fixture_palette);
	check_palette("sound scenery palette", &scenario->sound_scenery_palette, 'ssce');
	BLOCK("starting profiles", &scenario->starting_profiles, 1);
	BLOCK("starting locations", &scenario->starting_locations, (long)sizeof(struct scenario_starting_location_halo2));
	CHECK("players' starts", scenario->starting_locations.count > 0);
	for (k = 0; k < scenario->starting_locations.count; k++)
	{
		struct scenario_starting_location_halo2 const *start =
			TAG_BLOCK_HALO2_GET(&scenario->starting_locations, k, struct scenario_starting_location_halo2);

		CHECK("a start", start && isfinite(start->position.x) && isfinite(start->yaw));
	}
	BLOCK("trigger volumes", &scenario->trigger_volumes, 0x44);
	BLOCK("recorded animations", &scenario->recorded_animations, 0x34);
	BLOCK("markers", &scenario->markers, (long)sizeof(struct scenario_marker_halo2));
	BLOCK("netgame equipment", &scenario->netgame_equipment, (long)sizeof(struct scenario_netgame_equipment_halo2));
	for (k = 0; k < scenario->netgame_equipment.count; k++)
	{
		struct scenario_netgame_equipment_halo2 const *equipment =
			TAG_BLOCK_HALO2_GET(&scenario->netgame_equipment, k, struct scenario_netgame_equipment_halo2);

		CHECK("a netgame item", equipment && isfinite(equipment->position.x) &&
			(equipment->tag_index == NONE || cache_files_halo2_tag_is_group(equipment->tag_index, equipment->group_tag)));
	}
	BLOCK("starting weapon rules", &scenario->starting_weapon_rules, 1);
	BLOCK("bsp switch triggers", &scenario->bsp_switch_triggers, 0xE);
	POINTER("decal palette", scenario->decal_palette);
	BLOCK("squads", &scenario->squads, 1);
	BLOCK("zones", &scenario->zones, 0x38);
	BLOCK("characters", &scenario->characters, (long)sizeof(struct tag_reference_halo2));
	BLOCK("scripts", &scenario->scripts, 1);
	BLOCK("script globals", &scenario->globals, 1);
	BLOCK("structures", &scenario->structure_references, CACHE_FILE_HALO2_STRUCTURE_REFERENCE_SIZE);
	CHECK("the reader's structures", scenario->structure_references.count == cache_files_halo2_structure_count() &&
		scenario->structure_references.count > 0);
	POINTER("seat filters", scenario->seat_filters);
	BLOCK("kill volumes", &scenario->kill_volume_triggers, (long)sizeof(short));
	BLOCK("expression nodes", &scenario->expression_nodes, 1);
	BLOCK("orders", &scenario->orders, 0x7C);
	BLOCK("spawn settings", &scenario->spawn_settings, 1);
	check_palette("crate palette", &scenario->crate_palette, 'bloc');
	check_placements("crates", &scenario->crate_placements, 0x4C, &scenario->crate_palette);
	BLOCK("flocks", &scenario->flocks, 0x84);
	check_palette("creature palette", &scenario->creature_palette, 'crea');
	BLOCK("placement definitions", &scenario->placement_definitions, (long)sizeof(struct tag_reference_halo2));
	BLOCK("interpolators", &scenario->interpolators, 0x18);
	BLOCK("screen effects", &scenario->screen_effects, 0x24);
	check_index("the lighting", scenario->lighting_parameters_index, 'gldf');
}

static void check_object(long tag_index)
{
	struct object_definition_halo2 *object = tag_get('obje', tag_index);
	unsigned long group = cache_files_halo2_tag_group(tag_index);
	long k;

	current_tag = cache_files_halo2_tag_name(tag_index);
	CHECK("an object through tag_get", object != NULL);
	if (!object)
		return;
	object_count++;
	CHECK("its size", tag_size(tag_index) >= (long)sizeof(struct object_definition_halo2));
	CHECK("its type", object->object_type == object_type_of(group));
	check_reference("its model", &object->model);
	check_index("its model", object->model.index, 'hlmt');
	check_reference("its crate object", &object->crate_object);
	check_reference("its creation effect", &object->creation_effect);
	check_reference("its footsteps", &object->footstep_effects);
	BLOCK("ai properties", &object->ai_properties, (long)sizeof(struct object_ai_properties_halo2));
	BLOCK("functions", &object->functions, 0x20);
	BLOCK("attachments", &object->attachments, (long)sizeof(struct attachment_definition_halo2));
	for (k = 0; k < object->attachments.count; k++)
	{
		struct attachment_definition_halo2 const *attachment =
			TAG_BLOCK_HALO2_GET(&object->attachments, k, struct attachment_definition_halo2);

		CHECK("an attachment", attachment && (attachment->tag_index == NONE ||
			cache_files_halo2_tag_is_group(attachment->tag_index, attachment->group_tag)));
	}
	BLOCK("widgets", &object->widgets, (long)sizeof(struct tag_reference_halo2));
	BLOCK("old functions", &object->old_functions, 0x50);
	BLOCK("tint sets", &object->tint_sets, 0x10);
	BLOCK("preload list", &object->preload_list, 1);
	CHECK("its bounds", object->cull_radius >= 0.0f && isfinite(object->cull_radius));
}

static void check_item(long tag_index)
{
	struct item_definition_halo2 *item = tag_get('item', tag_index);

	current_tag = cache_files_halo2_tag_name(tag_index);
	CHECK("an item through tag_get", item != NULL);
	if (!item)
		return;
	item_count++;
	CHECK("its size", tag_size(tag_index) >= (long)sizeof(struct item_definition_halo2));
	CHECK("an item's type", item->object.object_type >= _object_type_halo2_weapon &&
		item->object.object_type <= _object_type_halo2_garbage);
	check_reference("its impact sound", &item->impact_sound);
	check_reference("its detonation damage", &item->detonation_damage);
	check_reference("its detonation effect", &item->detonation_effect);
	BLOCK("bitmaps", &item->bitmaps, 1);
	CHECK("its delay", item->delay_lower <= item->delay_upper || !item->delay_upper);
}

static void check_camera(char const *what, struct unit_camera_halo2 const *camera)
{
	long k;

	BLOCK(what, &camera->camera_tracks, (long)sizeof(struct tag_reference_halo2));
	for (k = 0; k < camera->camera_tracks.count; k++)
		check_reference(what, TAG_BLOCK_HALO2_GET(&camera->camera_tracks, k, struct tag_reference_halo2));
}

static void check_unit(long tag_index)
{
	struct unit_definition_halo2 *unit = tag_get('unit', tag_index);
	long k;

	current_tag = cache_files_halo2_tag_name(tag_index);
	CHECK("a unit through tag_get", unit != NULL);
	if (!unit)
		return;
	unit_count++;
	CHECK("its size", tag_size(tag_index) >= (long)sizeof(struct unit_definition_halo2));
	CHECK("a unit's type", unit->object.object_type == _object_type_halo2_biped ||
		unit->object.object_type == _object_type_halo2_vehicle);
	check_camera("its camera tracks", &unit->unit.camera_settings);
	check_reference("its melee damage", &unit->unit.melee_damage);
	check_reference("its boarding melee", &unit->unit.boarding_melee.boarding_melee_damage);
	BLOCK("postures", &unit->unit.postures, 1);
	BLOCK("new hud interfaces", &unit->unit.new_hud_interfaces, (long)sizeof(struct tag_reference_halo2));
	BLOCK("dialogue variants", &unit->unit.dialogue_variants, 1);
	BLOCK("powered seats", &unit->unit.powered_seats, 1);
	BLOCK("weapons", &unit->unit.weapons, (long)sizeof(struct tag_reference_halo2));
	for (k = 0; k < unit->unit.weapons.count; k++)
	{
		struct tag_reference_halo2 const *weapon = TAG_BLOCK_HALO2_GET(&unit->unit.weapons, k, struct tag_reference_halo2);

		check_index("a unit weapon", weapon ? weapon->index : 0, 'weap');
	}
	BLOCK("seats", &unit->unit.seats, (long)sizeof(struct unit_seat_definition_halo2));
	for (k = 0; k < unit->unit.seats.count; k++)
	{
		struct unit_seat_definition_halo2 const *seat = TAG_BLOCK_HALO2_GET(&unit->unit.seats, k, struct unit_seat_definition_halo2);

		CHECK("a seat", seat != NULL);
		if (!seat)
			continue;
		check_camera("a seat's camera tracks", &seat->camera_settings);
		BLOCK("a seat's hud", &seat->new_hud_interfaces, (long)sizeof(struct tag_reference_halo2));
		CHECK("a seat's boarding target", seat->boarding_target_seat == NONE ||
			(seat->boarding_target_seat >= 0 && seat->boarding_target_seat < unit->unit.seats.count));
	}
	CHECK("its grenade type", unit->unit.grenade_type >= 0 && unit->unit.grenade_type < 4);
}

static boolean close_to(real a, real b)
{
	return fabsf(a - b) < 0.001f;
}

static void check_biped(long tag_index)
{
	struct biped_definition_halo2 *biped = tag_get('bipd', tag_index);
	struct biped_physics_halo2 const *physics;

	current_tag = cache_files_halo2_tag_name(tag_index);
	CHECK("a biped through tag_get", biped != NULL);
	if (!biped)
		return;
	biped_count++;
	physics = &biped->biped.physics;
	CHECK("its size", tag_size(tag_index) >= (long)sizeof(struct biped_definition_halo2));
	CHECK("a biped's type", biped->object.object_type == _object_type_halo2_biped);
	BLOCK("dead spheres", &physics->dead_sphere_shapes, BIPED_PHYSICS_HALO2_SPHERE_SIZE);
	BLOCK("pills", &physics->pill_shapes, BIPED_PHYSICS_HALO2_PILL_SIZE);
	BLOCK("spheres", &physics->sphere_shapes, BIPED_PHYSICS_HALO2_SPHERE_SIZE);
	BLOCK("contact points", &biped->biped.contact_points, (long)sizeof(long));
	CHECK("its mass", physics->mass > 0.0f);
	CHECK("its heights", physics->height_standing > 0.0f && physics->height_crouching > 0.0f &&
		physics->height_crouching <= physics->height_standing);
	CHECK("its radius", physics->radius > 0.0f);
	CHECK("its slope's cosine", close_to(physics->ground_physics.cosine_maximum_slope_angle,
		cosf(physics->ground_physics.maximum_slope_angle)));
	CHECK("its slopes' sines", close_to(physics->ground_physics.negative_sine_downhill_falloff_angle,
		-sinf(physics->ground_physics.downhill_falloff_angle)) &&
		close_to(physics->ground_physics.sine_uphill_cutoff_angle, sinf(physics->ground_physics.uphill_cutoff_angle)));
	CHECK("its turning cosine", close_to(biped->biped.cosine_stationary_turning_threshold,
		cosf(biped->biped.stationary_turning_threshold)));
	CHECK("its jump", biped->biped.jump_velocity > 0.0f);
	CHECK("its camera heights", biped->biped.standing_camera_height > biped->biped.crouching_camera_height);
	check_reference("its death spawn", &biped->biped.death_spawn_character);
	if (physics->pill_shapes.count > 0)
	{
		struct physics_model_pill_halo2 const *pill = TAG_BLOCK_HALO2_GET(&physics->pill_shapes, 0, struct physics_model_pill_halo2);

		CHECK("its pill", pill && pill->radius > 0.0f && close_to(pill->radius, physics->radius));
	}
}

static void check_vehicle(long tag_index)
{
	struct vehicle_definition_halo2 *vehicle = tag_get(VEHICLE_DEFINITION_HALO2_GROUP_TAG, tag_index);
	struct vehicle_physics_definition_halo2 const *physics;
	long k;

	current_tag = cache_files_halo2_tag_name(tag_index);
	CHECK("a vehicle through tag_get", vehicle != NULL);
	if (!vehicle)
		return;
	vehicle_count++;
	physics = &vehicle->physics;
	CHECK("its size", tag_size(tag_index) >= (long)sizeof(struct vehicle_definition_halo2));
	CHECK("a vehicle's type", vehicle->object.object_type == _object_type_halo2_vehicle);
	CHECK("its physics type", vehicle->type == _vehicle_halo2_differential_drive ||
		vehicle->type == _vehicle_halo2_wheel_drive || vehicle->type == _vehicle_halo2_hover ||
		vehicle->type == _vehicle_halo2_skating || vehicle->type == _vehicle_halo2_flight ||
		vehicle->type == _vehicle_halo2_no_drive);
	CHECK("its steering mode", vehicle->steering_mode == _vehicle_halo2_steer_toward_heading ||
		vehicle->steering_mode == _vehicle_halo2_steer_direct);
	CHECK("its speeds", vehicle->speed.maximum >= 0.0f && vehicle->speed.negative_limit >= 0.0f &&
		vehicle->speed.acceleration >= 0.0f && vehicle->speed.deceleration >= 0.0f);
	CHECK("its steering limits (upper first)", vehicle->steering_angles.lower >= vehicle->steering_angles.upper);
	BLOCK("gears", &vehicle->gears, (long)sizeof(struct vehicle_gear_halo2));
	BLOCK("hover points", &physics->hover_points, (long)sizeof(struct hover_point_definition_halo2));
	BLOCK("friction points", &physics->friction_points, (long)sizeof(struct friction_point_definition_halo2));
	BLOCK("contact geometry", &physics->geometry, VEHICLE_CONTACT_GEOMETRY_HALO2_ELEMENT_SIZE);
	CHECK("its point counts", physics->hover_points.count <= VEHICLE_HALO2_HOVER_POINT_CAPACITY &&
		physics->friction_points.count <= VEHICLE_HALO2_CONTACT_CAPACITY);
	CHECK("wheels and tracks have gears", (vehicle->type != _vehicle_halo2_wheel_drive &&
		vehicle->type != _vehicle_halo2_differential_drive) || (vehicle->gears.count > 0 && physics->friction_points.count > 0));
	CHECK("skating has hover points", vehicle->type != _vehicle_halo2_skating || physics->hover_points.count > 0);
	check_index("its suspension sound", vehicle->suspension_sound_index, 'snd!');
	check_index("its engine wash", vehicle->engine_wash_effect_index, 'effe');
	for (k = 0; k < vehicle->gears.count; k++)
	{
		struct vehicle_gear_halo2 const *gear = TAG_BLOCK_HALO2_GET(&vehicle->gears, k, struct vehicle_gear_halo2);

		CHECK("a gear (reverse is negative)", gear && gear->gear_ratio != 0.0f && (k == 0 || gear->gear_ratio > 0.0f));
	}
	for (k = 0; k < physics->friction_points.count; k++)
	{
		struct friction_point_definition_halo2 const *point =
			TAG_BLOCK_HALO2_GET(&physics->friction_points, k, struct friction_point_definition_halo2);

		CHECK("a friction point", point && point->radius > 0.0f && point->mass_fraction >= 0.0f);
	}
	for (k = 0; k < physics->hover_points.count; k++)
	{
		struct hover_point_definition_halo2 const *point =
			TAG_BLOCK_HALO2_GET(&physics->hover_points, k, struct hover_point_definition_halo2);

		CHECK("a hover point", point && point->height > 0.0f && point->radius >= 0.0f);
	}
	for (k = 0; k < physics->geometry.count; k++)
	{
		struct vehicle_contact_geometry_halo2 const *geometry = tag_block_halo2_element(&physics->geometry, k,
			VEHICLE_CONTACT_GEOMETRY_HALO2_ELEMENT_SIZE);

		CHECK("a contact geometry", geometry && geometry->sphere_set_count >= 0 &&
			geometry->sphere_set_count <= VEHICLE_CONTACT_GEOMETRY_HALO2_CHILDREN);
		if (geometry && (geometry->flags & VEHICLE_CONTACT_GEOMETRY_HALO2_HAS_QUERY_BOUNDS))
			CHECK("its query bounds", geometry->bounds.x.lower <= geometry->bounds.x.upper &&
				geometry->bounds.z.lower <= geometry->bounds.z.upper);
	}
}

static void check_weapon(long tag_index)
{
	struct weapon_definition_halo2 *weapon = tag_get('weap', tag_index);
	long k;

	current_tag = cache_files_halo2_tag_name(tag_index);
	CHECK("a weapon through tag_get", weapon != NULL);
	if (!weapon)
		return;
	weapon_count++;
	CHECK("its size", tag_size(tag_index) >= (long)sizeof(struct weapon_definition_halo2));
	CHECK("a weapon's type", weapon->item.object.object_type == _object_type_halo2_weapon);
	BLOCK("player animations", &weapon->player_animations, (long)sizeof(struct weapon_player_animation_halo2));
	BLOCK("weapon preload", &weapon->preload_list, 1);
	BLOCK("magazines", &weapon->magazines, (long)sizeof(struct weapon_magazine_definition_halo2));
	BLOCK("triggers", &weapon->triggers, (long)sizeof(struct weapon_trigger_definition_halo2));
	BLOCK("barrels", &weapon->barrels, (long)sizeof(struct weapon_barrel_definition_halo2));
	for (k = 0; k < weapon->magazines.count; k++)
	{
		struct weapon_magazine_definition_halo2 const *magazine =
			TAG_BLOCK_HALO2_GET(&weapon->magazines, k, struct weapon_magazine_definition_halo2);

		CHECK("a magazine", magazine && magazine->rounds_loaded_maximum >= 0 && magazine->rounds_unloaded_maximum >= 0);
		if (magazine)
			BLOCK("conversions", &magazine->conversions, 1);
	}
	for (k = 0; k < weapon->triggers.count; k++)
	{
		struct weapon_trigger_definition_halo2 const *trigger =
			TAG_BLOCK_HALO2_GET(&weapon->triggers, k, struct weapon_trigger_definition_halo2);

		CHECK("a trigger", trigger != NULL);
		if (!trigger)
			continue;
		CHECK("its behavior", trigger->behavior >= 0 && trigger->behavior < NUMBER_OF_WEAPON_TRIGGER_BEHAVIORS_HALO2);
		CHECK("its first barrel", trigger->first_barrel_index == NONE ||
			(trigger->first_barrel_index >= 0 && trigger->first_barrel_index < weapon->barrels.count));
		CHECK("its second barrel", trigger->second_barrel_index == NONE ||
			(trigger->second_barrel_index >= 0 && trigger->second_barrel_index < weapon->barrels.count));
	}
	for (k = 0; k < weapon->barrels.count; k++)
	{
		struct weapon_barrel_definition_halo2 const *barrel =
			TAG_BLOCK_HALO2_GET(&weapon->barrels, k, struct weapon_barrel_definition_halo2);

		CHECK("a barrel", barrel != NULL);
		if (!barrel)
			continue;
		CHECK("its magazine", barrel->magazine_index == NONE ||
			(barrel->magazine_index >= 0 && barrel->magazine_index < weapon->magazines.count));
		CHECK("its rate", barrel->initial_shots_per_second >= 0.0f && barrel->final_shots_per_second >= 0.0f);
		CHECK("its spread", barrel->spread_minimum <= barrel->spread_maximum || !barrel->spread_maximum);
		check_index("its projectile", barrel->projectile_definition_index, 'proj');
		BLOCK("firing effects", &barrel->firing_effects, 1);
	}
	CHECK("its heat", weapon->overheat_recovery_threshold <= weapon->overheat_threshold ||
		!weapon->overheat_threshold);
}

static void check_physics_model(long tag_index)
{
	struct physics_model_halo2 *model = tag_get(PHYSICS_MODEL_HALO2_GROUP_TAG, tag_index);
	long k, j;

	current_tag = cache_files_halo2_tag_name(tag_index);
	CHECK("a physics model through tag_get", model != NULL);
	if (!model)
		return;
	physics_count++;
	CHECK("its size", tag_size(tag_index) >= (long)sizeof(struct physics_model_halo2));
	BLOCK("phantom types", &model->phantom_types, (long)sizeof(struct physics_model_phantom_type_halo2));
	BLOCK("node edges", &model->node_edges, (long)sizeof(struct physics_model_link_halo2));
	BLOCK("rigid bodies", &model->rigid_bodies, (long)sizeof(struct physics_model_rigid_body_halo2));
	BLOCK("materials", &model->materials, (long)sizeof(struct physics_model_material_halo2));
	BLOCK("spheres", &model->spheres, (long)sizeof(struct physics_model_sphere_halo2));
	BLOCK("multi spheres", &model->multi_spheres, PHYSICS_MODEL_MULTI_SPHERE_SIZE_HALO2);
	BLOCK("pills", &model->pills, (long)sizeof(struct physics_model_pill_halo2));
	BLOCK("boxes", &model->boxes, (long)sizeof(struct physics_model_box_halo2));
	BLOCK("triangles", &model->triangles, PHYSICS_MODEL_TRIANGLE_SIZE_HALO2);
	BLOCK("polyhedra", &model->polyhedra, (long)sizeof(struct physics_model_polyhedron_halo2));
	BLOCK("four vectors", &model->polyhedron_four_vectors, (long)sizeof(struct physics_model_polyhedron_four_vectors_halo2));
	BLOCK("plane equations", &model->polyhedron_plane_equations, (long)sizeof(struct physics_model_polyhedron_plane_halo2));
	BLOCK("lists", &model->lists, (long)sizeof(struct physics_model_list_halo2));
	BLOCK("list elements", &model->list_elements, (long)sizeof(struct physics_model_list_element_halo2));
	BLOCK("trees", &model->trees, (long)sizeof(struct physics_model_tree_halo2));
	POINTER("tree code", model->tree_code);
	BLOCK("hinges", &model->hinges, (long)sizeof(struct physics_model_hinge_halo2));
	BLOCK("ragdolls", &model->ragdolls, (long)sizeof(struct physics_model_ragdoll_halo2));
	BLOCK("regions", &model->regions, (long)sizeof(struct physics_model_region_halo2));
	BLOCK("nodes", &model->nodes, (long)sizeof(struct physics_model_node_halo2));
	BLOCK("limited hinges", &model->limited_hinges, (long)sizeof(struct physics_model_limited_hinge_halo2));
	BLOCK("ball and sockets", &model->ball_and_socket_joints, (long)sizeof(struct physics_model_ball_and_socket_halo2));
	BLOCK("stiff springs", &model->stiff_springs, (long)sizeof(struct physics_model_stiff_spring_halo2));
	BLOCK("prismatics", &model->prismatic_joints, (long)sizeof(struct physics_model_prismatic_halo2));
	BLOCK("phantoms", &model->phantoms, (long)sizeof(struct physics_model_phantom_halo2));
	for (k = 0; k < model->rigid_bodies.count; k++)
	{
		struct physics_model_rigid_body_halo2 const *body =
			TAG_BLOCK_HALO2_GET(&model->rigid_bodies, k, struct physics_model_rigid_body_halo2);
		long count = -1;

		CHECK("a body", body != NULL);
		if (!body)
			continue;
		switch (body->shape.type)
		{
		case _physics_model_shape_halo2_sphere: count = model->spheres.count; break;
		case _physics_model_shape_halo2_pill: count = model->pills.count; break;
		case _physics_model_shape_halo2_box: count = model->boxes.count; break;
		case _physics_model_shape_halo2_triangle: count = model->triangles.count; break;
		case _physics_model_shape_halo2_polyhedron: count = model->polyhedra.count; break;
		case _physics_model_shape_halo2_multi_sphere: count = model->multi_spheres.count; break;
		case _physics_model_shape_halo2_phantom: count = model->phantoms.count; break;
		case _physics_model_shape_halo2_list: count = model->lists.count; break;
		case _physics_model_shape_halo2_tree: count = model->trees.count; break;
		}
		CHECK("its shape", body->shape.index >= 0 && body->shape.index < count);
		CHECK("its node", body->node_index == NONE || (body->node_index >= 0 && body->node_index < model->nodes.count));
		CHECK("its motion", body->motion_type >= 0 && body->motion_type <= _physics_model_motion_halo2_fixed);
		CHECK("its mass", body->mass >= 0.0f && isfinite(body->mass));
		CHECK("its region", body->region >= 0 && body->region < model->regions.count);
	}
	for (k = 0; k < model->nodes.count; k++)
	{
		struct physics_model_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&model->nodes, k, struct physics_model_node_halo2);

		CHECK("a node", node && (node->parent == NONE || (node->parent >= 0 && node->parent < model->nodes.count)) &&
			(node->child == NONE || (node->child >= 0 && node->child < model->nodes.count)) &&
			(node->sibling == NONE || (node->sibling >= 0 && node->sibling < model->nodes.count)));
	}
	for (k = 0; k < model->regions.count; k++)
	{
		struct physics_model_region_halo2 const *region =
			TAG_BLOCK_HALO2_GET(&model->regions, k, struct physics_model_region_halo2);

		CHECK("a region", region != NULL);
		if (!region)
			continue;
		BLOCK("permutations", &region->permutations, (long)sizeof(struct physics_model_permutation_halo2));
		for (j = 0; j < region->permutations.count; j++)
		{
			struct physics_model_permutation_halo2 const *permutation =
				TAG_BLOCK_HALO2_GET(&region->permutations, j, struct physics_model_permutation_halo2);

			if (permutation)
				BLOCK("permutation bodies", &permutation->rigid_bodies, (long)sizeof(short));
		}
	}
	for (k = 0; k < model->node_edges.count; k++)
	{
		struct physics_model_link_halo2 const *link = TAG_BLOCK_HALO2_GET(&model->node_edges, k, struct physics_model_link_halo2);

		CHECK("a link", link != NULL);
		if (!link)
			continue;
		BLOCK("link constraints", &link->constraints, (long)sizeof(struct physics_model_link_constraint_halo2));
		for (j = 0; j < link->constraints.count; j++)
		{
			struct physics_model_link_constraint_halo2 const *constraint =
				TAG_BLOCK_HALO2_GET(&link->constraints, j, struct physics_model_link_constraint_halo2);

			CHECK("a link constraint", constraint && constraint->constraint.type >= 0 &&
				constraint->constraint.type < NUMBER_OF_PHYSICS_MODEL_CONSTRAINT_TYPES_HALO2);
		}
	}
	for (k = 0; k < model->materials.count; k++)
	{
		struct physics_model_material_halo2 const *material =
			TAG_BLOCK_HALO2_GET(&model->materials, k, struct physics_model_material_halo2);

		/* (read only for a phantom's material: others keep 0 or NONE) */
		CHECK("a material", material && (material->phantom_type_index == NONE || material->phantom_type_index == 0 ||
			(material->phantom_type_index > 0 && material->phantom_type_index < model->phantom_types.count)));
	}
	for (k = 0; k < model->spheres.count; k++)
	{
		struct physics_model_sphere_halo2 const *sphere = TAG_BLOCK_HALO2_GET(&model->spheres, k, struct physics_model_sphere_halo2);

		CHECK("a sphere", sphere && sphere->radius > 0.0f && (sphere->header.material_index == NONE ||
			(sphere->header.material_index >= 0 && sphere->header.material_index < model->materials.count)));
	}
	for (k = 0; k < model->pills.count; k++)
	{
		struct physics_model_pill_halo2 const *pill = TAG_BLOCK_HALO2_GET(&model->pills, k, struct physics_model_pill_halo2);

		CHECK("a pill", pill && pill->radius > 0.0f);
	}
	for (k = 0; k < model->lists.count; k++)
	{
		struct physics_model_list_halo2 const *list = TAG_BLOCK_HALO2_GET(&model->lists, k, struct physics_model_list_halo2);

		CHECK("a list", list && list->child_count > 0 &&
			list->child_count <= (long)(list->child_capacity & PHYSICS_MODEL_LIST_CAPACITY_MASK_HALO2));
		for (j = 0; list && j < list->child_count && j < PHYSICS_MODEL_LIST_INLINE_CHILDREN_HALO2 &&
			(list->child_capacity & PHYSICS_MODEL_LIST_CAPACITY_MASK_HALO2) <= PHYSICS_MODEL_LIST_INLINE_CHILDREN_HALO2; j++)
		{
			CHECK("a list's child", list->inline_children[j].shape.index >= 0);
		}
	}
	for (k = 0; k < model->phantoms.count; k++)
	{
		struct physics_model_phantom_halo2 const *phantom =
			TAG_BLOCK_HALO2_GET(&model->phantoms, k, struct physics_model_phantom_halo2);

		CHECK("a phantom", phantom && phantom->material_index >= 0 && phantom->material_index < model->materials.count);
	}
	for (k = 0; k < model->list_elements.count; k++)
	{
		struct physics_model_list_element_halo2 const *element =
			TAG_BLOCK_HALO2_GET(&model->list_elements, k, struct physics_model_list_element_halo2);

		CHECK("a list element", element && element->shape.index >= 0);
	}
}

static void check_collision_bsp(char const *what, struct collision_bsp_halo2 const *bsp)
{
	long k;

	collision_count++;
	BLOCK("bsp3d nodes", &bsp->bsp3d_nodes, (long)sizeof(struct collision_bsp3d_node_halo2));
	BLOCK("planes", &bsp->planes, (long)sizeof(struct collision_bsp_plane_halo2));
	BLOCK("leaves", &bsp->leaves, (long)sizeof(struct collision_bsp_leaf_halo2));
	BLOCK("bsp2d references", &bsp->bsp2d_references, (long)sizeof(struct collision_bsp2d_reference_halo2));
	BLOCK("bsp2d nodes", &bsp->bsp2d_nodes, (long)sizeof(struct collision_bsp2d_node_halo2));
	BLOCK("surfaces", &bsp->surfaces, (long)sizeof(struct collision_bsp_surface_halo2));
	BLOCK("edges", &bsp->edges, (long)sizeof(struct collision_bsp_edge_halo2));
	BLOCK("vertices", &bsp->vertices, (long)sizeof(struct collision_bsp_vertex_halo2));
	CHECK(what, bsp->surfaces.count > 0 && bsp->edges.count > 0 && bsp->vertices.count > 0);
	for (k = 0; k < bsp->surfaces.count; k++)
	{
		struct collision_bsp_surface_halo2 const *surface =
			TAG_BLOCK_HALO2_GET(&bsp->surfaces, k, struct collision_bsp_surface_halo2);

		CHECK("a surface", surface && (surface->plane_index & 0x7FFF) < bsp->planes.count &&
			surface->first_edge_index < bsp->edges.count);
	}
	for (k = 0; k < bsp->edges.count; k++)
	{
		struct collision_bsp_edge_halo2 const *edge = TAG_BLOCK_HALO2_GET(&bsp->edges, k, struct collision_bsp_edge_halo2);

		CHECK("an edge", edge && edge->endpoints[0] < bsp->vertices.count && edge->endpoints[1] < bsp->vertices.count &&
			edge->next_edge_indices[0] < bsp->edges.count && edge->next_edge_indices[1] < bsp->edges.count &&
			edge->forward_surface_index >= 0 && edge->forward_surface_index < bsp->surfaces.count &&
			edge->reverse_surface_index >= NONE && edge->reverse_surface_index < bsp->surfaces.count);
	}
	for (k = 0; k < bsp->vertices.count; k++)
	{
		struct collision_bsp_vertex_halo2 const *vertex =
			TAG_BLOCK_HALO2_GET(&bsp->vertices, k, struct collision_bsp_vertex_halo2);

		CHECK("a vertex", vertex && isfinite(vertex->position.x) && vertex->first_edge_index < bsp->edges.count);
	}
	for (k = 0; k < bsp->planes.count; k++)
	{
		struct collision_bsp_plane_halo2 const *plane = TAG_BLOCK_HALO2_GET(&bsp->planes, k, struct collision_bsp_plane_halo2);
		real length = plane ? sqrtf(plane->plane.n.i * plane->plane.n.i + plane->plane.n.j * plane->plane.n.j +
			plane->plane.n.k * plane->plane.n.k) : 0.0f;

		CHECK("a plane", plane && fabsf(length - 1.0f) < 0.01f);
	}
}

static void check_structures(void)
{
	struct scenario_halo2 *scenario = scenario_halo2_get();
	long s, k;

	for (s = 0; scenario && s < cache_files_halo2_structure_count(); s++)
	{
		struct cache_file_halo2_structure_reference const *reference =
			TAG_BLOCK_HALO2_GET(&scenario->structure_references, s, struct cache_file_halo2_structure_reference);
		unsigned char *structure;
		struct tag_block_halo2 block;

		current_tag = "a structure";
		CHECK("it loads", reference && cache_files_halo2_load_structure_bsp((short)s));
		if (!reference)
			continue;
		structure = tag_get(STRUCTURE_BSP_HALO2_GROUP_TAG, reference->bsp_tag_index);
		CHECK("its structure through tag_get", structure != NULL);
		if (!structure)
			continue;
		current_tag = cache_files_halo2_tag_name(reference->bsp_tag_index);
		memcpy(&block, structure + STRUCTURE_BSP_HALO2_COLLISION_BSP_OFFSET, sizeof(block));
		BLOCK("collision bsp", &block, (long)sizeof(struct collision_bsp_halo2));
		CHECK("one collision bsp", block.count == 1);
		for (k = 0; k < block.count; k++)
		{
			struct collision_bsp_halo2 const *bsp = TAG_BLOCK_HALO2_GET(&block, k, struct collision_bsp_halo2);

			if (bsp)
				check_collision_bsp("the level's collision", bsp);
		}
	}
	cache_files_halo2_unload_structure_bsp();
}

int main(int argc, char **argv)
{
	char path[1024];
	long at, tag_index;
	void *reserved;
	struct tag_block_halo2 empty = { 0, 0 };

	if (argc != 3)
		return 2;
	reserved = mmap(NULL, 0x100000000ULL, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (reserved == MAP_FAILED)
		return 3;
	test_window_base = (unsigned long long)reserved;
	CHECK("no map: no globals", globals_halo2_get() == NULL);
	snprintf(path, sizeof(path), "%s%s.map", argv[1], argv[2]);
	/* (Halo 2 runs: its memory reserved, and the map's stage begun, as
	K program_run and main_map_resources do) */
	if (!physical_memory_halo2_reserve() || !physical_memory_halo2_begin_nested_heap())
	{
		printf("Halo 2's memory can't be reserved\n");
		return 6;
	}
	CHECK("reserved, no map: no globals", globals_halo2_get() == NULL);
	if (!cache_files_halo2_load_map(path))
	{
		printf("the window reader can't load it: %s\n", cache_files_halo2_error());
		return 5;
	}
	CHECK("an empty block", tag_block_halo2_valid(&empty, 4) && !tag_block_halo2_element(&empty, 0, 4));
	check_globals();
	check_scenario();
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, 'obje')) != NONE;)
		check_object(tag_index);
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, 'item')) != NONE;)
		check_item(tag_index);
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, 'unit')) != NONE;)
		check_unit(tag_index);
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, 'bipd')) != NONE;)
		check_biped(tag_index);
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, VEHICLE_DEFINITION_HALO2_GROUP_TAG)) != NONE;)
		check_vehicle(tag_index);
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, 'weap')) != NONE;)
		check_weapon(tag_index);
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, PHYSICS_MODEL_HALO2_GROUP_TAG)) != NONE;)
		check_physics_model(tag_index);
	check_structures();
	cache_files_halo2_dispose_map();
	current_tag = "";
	CHECK("disposed: no scenario", scenario_halo2_get() == NULL);
	physical_memory_halo2_end_nested_heap();
	physical_memory_halo2_release();
	printf("definitions globals %ld scenario %ld objects %ld items %ld units %ld bipeds %ld vehicles %ld weapons %ld physics %ld "
		"collision %ld blocks %ld fields %ld failures %d\n", globals_count, scenario_count, object_count, item_count,
		unit_count, biped_count, vehicle_count, weapon_count, physics_count, collision_count, checked_blocks, checked_fields, failures);
	return failures ? 1 : 0;
}
"""


def rewrite(source: Path, out: Path, text: str = None) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    if text is None:
        subprocess.run([sys.executable, str(ROOT / "tools/lp64_rewrite.py"), "--output", str(out), str(source)], check=True)
    else:
        subprocess.run([sys.executable, str(ROOT / "tools/lp64_rewrite.py"), "--output", str(out), "/dev/stdin"],
                       input=text, text=True, check=True)


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    directory = tmp_path_factory.mktemp("halo2_definitions")
    copy = directory / "lp64"
    for path in sorted(DEFINITIONS.iterdir()):
        if path.suffix in (".c", ".h"):
            rewrite(path, copy / path.relative_to(ROOT))
    # (the MCC reader's includes from the Linux game's Halo 2 folder)
    for path in sorted(HALO2.iterdir()):
        if path.suffix in (".h", ".inc"):
            rewrite(path, copy / path.relative_to(ROOT))
    for folder in (NATIVE, MCC):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h", ".inc"):
                rewrite(path, copy / path.relative_to(ROOT))
    for name in ("cache_files_halo2.c", "cache_files_halo2.h", "physical_memory_map_halo2.c", "physical_memory_map_halo2.h"):
        rewrite(CACHE / name, copy / "source/cache" / name)
    (copy / "port/third_party").symlink_to(ROOT / "port/third_party", target_is_directory=True)
    (directory / "cseries.h").write_text(CSERIES)
    (directory / "cseries_windows.h").write_text(CSERIES_WINDOWS)
    rewrite(Path("/dev/stdin"), directory / "tag_files/tag_groups.h", TAG_GROUPS)
    rewrite(Path("/dev/stdin"), directory / "math/real_math.h", REAL_MATH)
    harness = copy / "harness.c"
    rewrite(Path("/dev/stdin"), harness, HARNESS)
    sources = [harness, copy / "port/common/halo2/definitions/definitions_halo2.c",
               copy / "source/cache/cache_files_halo2.c", copy / "source/cache/physical_memory_map_halo2.c",
               copy / "port/common/native/game/native_tags.c", copy / "port/common/native/game/native_pages.c",
               copy / "port/common/halo2/mcc/halo2_mcc_map.c", copy / "port/common/halo2/mcc/halo2_mcc_layouts.c",
               *sorted(ZLIB.glob("*.c"))]
    out = directory / "harness"
    subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DZ_PREFIX", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory),
                    "-I", str(copy / "source"), "-I", str(copy / "port/common/halo2/definitions"),
                    "-I", str(copy / "port/common/native/game"), "-I", str(ZLIB),
                    "-o", str(out), *(str(s) for s in sources), "-lm", "-lpthread"], check=True)
    return out


def test_definitions_compile(binary):
    """Every record's Xbox size and offsets hold (the checks are in the headers)."""
    assert binary.exists()


@pytest.mark.parametrize("name", MAPS)
def test_definitions_on_a_map(binary, name):
    maps = os.environ.get("HALO_H2_XBOX_MAPS")
    if not maps:
        pytest.skip("HALO_H2_XBOX_MAPS is not set (a folder of Halo 2 Xbox maps)")
    maps = str(Path(maps)) + "/"
    if not os.path.exists(maps + name + ".map"):
        pytest.skip(f"no {name}.map")
    result = subprocess.run([str(binary), maps, name], capture_output=True, text=True, timeout=600)
    assert result.returncode == 0, result.stdout + result.stderr
    line = [text for text in result.stdout.splitlines() if text.startswith("definitions ")][0]
    words = line.split()
    values = dict(zip(words[1::2], words[2::2]))
    assert values["globals"] == "1" and values["scenario"] == "1"
    for group in ("objects", "items", "units", "bipeds", "vehicles", "weapons", "physics", "collision"):
        assert int(values[group]) > 0, group
    assert values["failures"] == "0"
