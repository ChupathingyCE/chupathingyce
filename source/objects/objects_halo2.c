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
#include "objects/object_nodes_halo2.h"
#include "ai/ai_halo2.h"
#include "objects/objects_halo2.h"
#include "animations/animation_state_halo2.h"
#include "saved games/game_state_halo2.h"
#include "main/main_halo2.h"
#include "cache/cache_files_halo2.h"
#include "tag_files/tag_groups.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/physics/physics_halo2.h"
#include "physics/physlib_halo2.h"
#include "objects/object_types_halo2.h"
#include "objects/object_variants_halo2.h"
#include "items/weapons_halo2.h"
#include "objects/damage_halo2.h"
#include "objects/object_markers_halo2.h"
#include "items/items_halo2.h"
#include "objects/object_functions_halo2.h"
#include "devices/devices_halo2.h"
#include "physics/collision_objects_halo2.h"
#include "structures/cluster_partition_insertion_halo2.h"
#include "structures/structure_cluster_portals_halo2.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---------- constants */

/* (K's CHECK_SIZEs) */
typedef char objects_halo2_header_size_check[sizeof(struct object_halo2_header) == OBJECTS_HALO2_HEADER_SIZE ? 1 : -1];
typedef char objects_halo2_datum_size_check[sizeof(struct object_halo2) == OBJECT_HALO2_DATUM_SIZE ? 1 : -1];
typedef char objects_halo2_position_check[offsetof(struct object_halo2, position) == 0x64 ? 1 : -1];
typedef char objects_halo2_unique_id_check[offsetof(struct object_halo2, unique_id) == 0xA4 ? 1 : -1];
typedef char objects_halo2_physics_check[offsetof(struct object_halo2, physics_component_index) == 0xB4 ? 1 : -1];
typedef char objects_halo2_smoothing_check[offsetof(struct object_halo2, smoothing_flags) == 0xD8 ? 1 : -1];
typedef char objects_halo2_blocks_check[offsetof(struct object_halo2, previous_orientations) == 0x10C ? 1 : -1];
typedef char objects_halo2_animation_check[offsetof(struct object_halo2, animation_state) == 0x128 ? 1 : -1];
typedef char objects_halo2_light_globals_size_check[
	sizeof(struct objects_halo2_light_globals) == OBJECTS_HALO2_LIGHT_GLOBALS_SIZE ? 1 : -1];

enum
{
	/* K object_creation.cpp */
	OBJECT_HALO2_INITIAL_AWAKE_TICKS = 6,
	OBJECT_HALO2_DAMAGE_TIMER_UNSET = 0xFF,
	OBJECT_HALO2_ORIENTATION_ALIGNMENT_BITS = 4,
	OBJECT_HALO2_DEVICE_KEEPS_ORIENTATIONS = 4,
	/* K's element sizes: s_object_attachment_slot, s_object_region_state,
	color3f x 2 per tint set, transform4x3f, the region permutation bytes
	(two bytes and an 8-byte choice), s_animation_node_orientation,
	s_animation_state */
	OBJECT_HALO2_ATTACHMENT_SIZE = 8,
	OBJECT_HALO2_REGION_STATE_SIZE = 8,
	OBJECT_HALO2_TINT_SET_SIZE = 2 * 0xC,
	OBJECT_HALO2_NODE_MATRIX_SIZE = 0x34,
	OBJECT_HALO2_REGION_PERMUTATION_SIZE = 2 + 8,
	OBJECT_HALO2_ORIENTATION_SIZE = 0x20,
	OBJECT_HALO2_ANIMATION_STATE_SIZE = 0x90,
	/* K k_physlib_component_maximum_count */
	OBJECT_HALO2_PHYSICS_COMPONENT_LIMIT = 512,
	/* K placement flags */
	_object_halo2_placement_mirrored_bit = 0,
	_object_halo2_placement_at_rest_bit = 3,
};

#define OBJECT_HALO2_PHYSICS_MASK (OBJECT_HALO2_UNIT_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_machine) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_crate) | OBJECT_HALO2_TYPE_BIT(_object_halo2_creature))
/* K k_object_skip_orientations_mask */
#define OBJECT_HALO2_SKIP_ORIENTATIONS_MASK (OBJECT_HALO2_TYPE_BIT(_object_halo2_projectile) | \
	OBJECT_HALO2_TYPE_BIT(_object_halo2_scenery) | OBJECT_HALO2_DEVICE_MASK | OBJECT_HALO2_TYPE_BIT(_object_halo2_sound_scenery))

/* the fields of the loaded section (sbsp) that locating an object reads
(K globals.h s_structure_bsp_tag, s_structure_leaf) */
struct objects_halo2_structure_view
{
	unsigned char unknown00[0x18];
	XPTR(struct collision_bsp_halo2) bsp;
	unsigned char unknown1c[0x2C - 0x1C];
	long leaf_count;
	XPTR(void) leaves;               /* 8 bytes each: the cluster first */
	unsigned char unknown34[0x9C - 0x34];
	long cluster_count;
};
typedef char objects_halo2_structure_leaves_check[offsetof(struct objects_halo2_structure_view, leaves) == 0x30 ? 1 : -1];
typedef char objects_halo2_structure_clusters_check[offsetof(struct objects_halo2_structure_view, cluster_count) == 0x9C ? 1 : -1];

enum
{
	/* K structure_geometry.h */
	OBJECTS_HALO2_BSP3D_CHILD_IS_LEAF = 0x800000,
	OBJECTS_HALO2_BSP3D_LEAF_INDEX_MASK = 0x7FFFFF,
	OBJECTS_HALO2_STRUCTURE_LEAF_SIZE = 8,
	/* K s_object_globals::structure_loaded (object_base_type.h) */
	OBJECTS_HALO2_STRUCTURE_LOADED_OFFSET = 0,
};

/* each type's datum size (K's type tables: sizeof s_biped, s_vehicle, ...) */
static short const objects_halo2_datum_sizes[OBJECT_HALO2_TYPE_COUNT] =
{
	0x464, 0x428, 0x25C, 0x184, 0x170, 0x1AC, 0x13C, 0x1E0, 0x1D4, 0x1E4, 0x148, 0x130, 0x208
};

/* K k_cluster_move_threshold (object_attachment.cpp): how far the bounding
sphere moves before the clusters are looked up anew */
#define OBJECTS_HALO2_CLUSTER_MOVE_THRESHOLD 0.1f

/* ---------- globals */

struct objects_halo2_search_marks objects_halo2_search_marks;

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

struct object_halo2_header *object_halo2_header_get(
	long object_index)
{
	if (!objects_halo2_globals.headers)
		return NULL;
	return data_halo2_datum_get(objects_halo2_globals.headers, object_index);
}

struct object_halo2 *object_halo2_get(
	long object_index)
{
	struct object_halo2_header *header = object_index == NONE ? NULL : object_halo2_header_get(object_index);

	return header ? xbox_pointer(header->object) : NULL;
}

/* K object_allocate (@retail 0xbc280) */
long object_halo2_allocate(
	short size)
{
	long index = data_halo2_datum_new(objects_halo2_globals.headers);
	struct object_halo2_header *header;

	if (index == NONE)
		return NONE;
	header = data_halo2_datum_get(objects_halo2_globals.headers, index);
	if (!loop_allocator_halo2_allocate(objects_halo2_globals.memory, &header->object, size))
	{
		data_halo2_datum_delete(objects_halo2_globals.headers, index);
		return NONE;
	}
	header->size = size;
	memset(xbox_pointer(header->object), 0, size);
	return index;
}

/* K object_free (@retail 0xbc300) */
void object_halo2_free(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);

	if (!header)
		return;
	header->flags = 0;
	if (header->object)
	{
		loop_allocator_halo2_free(objects_halo2_globals.memory, &header->object);
		header->object = 0;
	}
	data_halo2_datum_delete(objects_halo2_globals.headers, object_index);
}

/* K object_memory_append (@retail 0xbc380) */
boolean object_halo2_memory_append(
	long object_index,
	long block_offset,
	short size,
	long alignment_bits)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	struct object_halo2_block *block;
	long mask = (1L << alignment_bits) - 1;
	long extra = size + mask;
	short old_size;

	if (!header)
		return FALSE;
	if (size == 0)
	{
		block = (struct object_halo2_block *)((unsigned char *)xbox_pointer(header->object) + block_offset);
		block->offset = NONE;
		block->size = 0;
		return TRUE;
	}
	if (!loop_allocator_halo2_reallocate(objects_halo2_globals.memory, &header->object, header->size + extra))
		return FALSE;
	old_size = header->size;
	header->size += (short)extra;
	block = (struct object_halo2_block *)((unsigned char *)xbox_pointer(header->object) + block_offset);
	block->offset = (short)((old_size + mask) & ~mask);
	block->size = size;
	memset((unsigned char *)xbox_pointer(header->object) + old_size, 0, extra);
	return TRUE;
}

/* K object_placement_set_defaults (@retail 0xb7930) with no creator and no
owner */
void object_halo2_placement_set_defaults(
	struct object_halo2_placement *placement,
	long tag_index)
{
	memset(placement, 0, sizeof(*placement));
	placement->tag_index = tag_index;
	placement->forward.i = 1.0f;
	placement->up.k = 1.0f;
	placement->scale = 1.0f;
	placement->owner_team = NONE;
	placement->owner_player_index = NONE;
	placement->owner_object_index = NONE;
	placement->type = NONE;
	placement->source = NONE;
	placement->origin_bsp_index = NONE;
	placement->unique_id = NONE;
	placement->scenario_placement_index = NONE;
}

/* K physlib_object_type_can_have_component (physlib_world.cpp @retail
0x1c3930): units, machines, crates and creatures need room among the
physics components. Before the level's physics starts (no world in the seam)
the Xbox counts the objects against 512 (row 59's word) */
static boolean objects_halo2_physics_has_room(
	long type)
{
	long *count = (long *)main_halo2_storage.physics_word;

	if (!(OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_PHYSICS_MASK))
		return TRUE;
	if (!halo2_physics_world_exists())
		return !count || *count < OBJECT_HALO2_PHYSICS_COMPONENT_LIMIT;
	/* (the component pool comes with the objects' physics) */
	return TRUE;
}

/* ---------- the change colors (K object_base_type.cpp, object_regions.cpp) */

/* K s_tint_choice (object_base_type.cpp): a range a tint may be picked from;
a required model variant of 0 allows every variant */
struct object_halo2_tint_choice
{
	real weight;
	real_rgb_color lower;
	real_rgb_color upper;
	long required_model_variant;
};
typedef char object_halo2_tint_choice_size_check[sizeof(struct object_halo2_tint_choice) == 0x20 ? 1 : -1];

/* K s_tint_set: one change color's ranges and the functions that change it */
struct object_halo2_tint_set
{
	struct tag_block_halo2 choices; /* object_halo2_tint_choice */
	struct tag_block_halo2 functions; /* K s_tint_function, 0x28 bytes each */
};
typedef char object_halo2_tint_set_size_check[sizeof(struct object_halo2_tint_set) == 0x10 ? 1 : -1];

/* K red_green_blue_to_hue (color_conversion.cpp @retail 0x1318d0): hue,
saturation and value, each 0 to 1 */
static void object_halo2_rgb_to_hsv(
	real_rgb_color const *rgb,
	real hsv[3])
{
	real max_value = rgb->red > rgb->green ? rgb->red : rgb->green;
	real min_value = rgb->red < rgb->green ? rgb->red : rgb->green;
	real delta;

	max_value = max_value > rgb->blue ? max_value : rgb->blue;
	min_value = min_value < rgb->blue ? min_value : rgb->blue;
	delta = max_value - min_value;
	hsv[2] = max_value;
	hsv[1] = max_value == 0.0f ? 0.0f : delta / max_value;
	if (hsv[1] == 0.0f)
	{
		hsv[0] = 0.0f;
		return;
	}
	if (rgb->red == max_value)
		hsv[0] = (rgb->green - rgb->blue) / delta;
	else if (rgb->green == max_value)
		hsv[0] = (rgb->blue - rgb->red) / delta + 2.0f;
	else
		hsv[0] = (rgb->red - rgb->green) / delta + 4.0f;
	hsv[0] *= 1.0f / 6.0f;
	if (hsv[0] < 0.0f)
		hsv[0] += 1.0f;
}

/* K hue_to_red_green_blue (color_conversion.cpp @retail 0x131a00) */
static void object_halo2_hsv_to_rgb(
	real const hsv[3],
	real_rgb_color *rgb)
{
	real scaled_hue = hsv[0] * 6.0f;
	long sector;
	real fraction, minimum, falling, rising;

	if (hsv[1] == 0.0f)
	{
		rgb->red = rgb->green = rgb->blue = hsv[2];
		return;
	}
	sector = (long)scaled_hue;
	if ((real)sector > scaled_hue)
		sector--;
	fraction = scaled_hue - (real)sector;
	minimum = (1.0f - hsv[1]) * hsv[2];
	falling = (1.0f - hsv[1] * fraction) * hsv[2];
	rising = (1.0f - (1.0f - fraction) * hsv[1]) * hsv[2];
	switch (sector)
	{
	case 0: rgb->red = hsv[2]; rgb->green = rising; rgb->blue = minimum; break;
	case 1: rgb->red = falling; rgb->green = hsv[2]; rgb->blue = minimum; break;
	case 2: rgb->red = minimum; rgb->green = hsv[2]; rgb->blue = rising; break;
	case 3: rgb->red = minimum; rgb->green = falling; rgb->blue = hsv[2]; break;
	case 4: rgb->red = rising; rgb->green = minimum; rgb->blue = hsv[2]; break;
	case 5: rgb->red = hsv[2]; rgb->green = minimum; rgb->blue = falling; break;
	default: break; /* K has no sector for a hue of 1 */
	}
}

/* K color_interpolate (color_interpolation.cpp @retail 0x131c20) by hue
(flag bit 0), the short way round unless bit 1 */
static void object_halo2_color_interpolate_hsv(
	real_rgb_color *result,
	real_rgb_color const *start_color,
	real_rgb_color const *end_color,
	unsigned long flags,
	real fraction)
{
	real start_weight = 1.0f - fraction;
	real start[3], end[3], blended[3];

	object_halo2_rgb_to_hsv(start_color, start);
	object_halo2_rgb_to_hsv(end_color, end);
	if ((fabs(start[0] - end[0]) > 0.5f) != (boolean)((flags >> 1) & 1))
	{
		if (end[0] > start[0])
			start[0] += 1.0f;
		else
			end[0] += 1.0f;
	}
	blended[0] = start[0] * start_weight + end[0] * fraction;
	if (blended[0] > 1.0f)
		blended[0] -= 1.0f;
	blended[1] = start[1] * start_weight + end[1] * fraction;
	blended[2] = start[2] * start_weight + end[2] * fraction;
	object_halo2_hsv_to_rgb(blended, result);
}

/* the object's change colors: count base colors, then count current ones */
static real_rgb_color *object_halo2_change_colors(
	struct object_halo2 *object,
	long *count)
{
	*count = (long)((unsigned short)object->change_colors.size / sizeof(real_rgb_color)) / 2;
	return (real_rgb_color *)((unsigned char *)object + object->change_colors.offset);
}

/* K object_choose_tint_colors (object_base_type.cpp @retail 0xbe240): the
colors the mask selects from colors; each other one a weighted choice among
the ranges its model variant allows and a blend within it, both by the
object's position and the color's index (white without ranges); clamped,
and the current colors start at them. (K object_render_state_update_colors
refreshes render's cache: our render reads the current colors each frame) */
void object_halo2_choose_tint_colors(
	long object_index,
	unsigned long color_mask,
	real_rgb_color const *colors)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index);
	long count, i;
	real_rgb_color *output = object_halo2_change_colors(object, &count);

	for (i = 0; i < count; i++)
	{
		struct object_halo2_tint_set const *entry = TAG_BLOCK_HALO2_GET(&definition->tint_sets, i, struct object_halo2_tint_set);

		if (color_mask & (1UL << i))
		{
			output[i] = colors[i];
		}
		else
		{
			output[i].red = output[i].green = output[i].blue = 1.0f;
			if (entry && entry->choices.count > 0)
			{
				long choice_count = entry->choices.count, last = NONE, variant_name = 0, j;
				unsigned long eligible = 0;
				real total_weight = 0.0f, index = (real)i;
				real selection = (real)fmod(fabs((object->position.z * 744.12415f + object->position.x * 315.89313f +
					index * 431.12894f) + object->position.y * 587.12946f), 1.0f);
				real blend = (real)fmod(fabs(index * 0.71211f + object->position.y), 1.0f);

				if (object->variant_index != NONE && definition->model.index != NONE)
				{
					struct model_definition_halo2 const *model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
					long const *variant = model ? tag_block_halo2_element(&model->variants, object->variant_index, 0x38) : NULL;

					if (variant)
						variant_name = *variant;
				}
				for (j = 0; j < choice_count; j++)
				{
					struct object_halo2_tint_choice const *choice = TAG_BLOCK_HALO2_GET(&entry->choices, j,
						struct object_halo2_tint_choice);

					if (choice && (!choice->required_model_variant || choice->required_model_variant == variant_name))
					{
						last = j;
						total_weight += choice->weight;
						eligible |= 1UL << j;
					}
				}
				/* the last eligible choice takes the sum's rounding */
				if (eligible && total_weight > 0.0f)
				{
					real cumulative = 0.0f, target = selection * total_weight;

					for (j = 0; j < choice_count; j++)
					{
						struct object_halo2_tint_choice const *choice = TAG_BLOCK_HALO2_GET(&entry->choices, j,
							struct object_halo2_tint_choice);

						if (eligible & (1UL << j))
						{
							cumulative += choice->weight;
							if (j == last || cumulative >= target)
							{
								object_halo2_color_interpolate_hsv(&output[i], &choice->lower, &choice->upper, 1, blend);
								break;
							}
						}
					}
				}
			}
		}
		output[i].red = output[i].red < 0.0f ? 0.0f : output[i].red > 1.0f ? 1.0f : output[i].red;
		output[i].green = output[i].green < 0.0f ? 0.0f : output[i].green > 1.0f ? 1.0f : output[i].green;
		output[i].blue = output[i].blue < 0.0f ? 0.0f : output[i].blue > 1.0f ? 1.0f : output[i].blue;
		output[i + count] = output[i];
	}
}

/* K object_change_color_store (object_regions.cpp @retail 0xbacc0): the base
and current color; FALSE for an index the object has no color for. (K
also refreshes render's cached colors, object_render_state_update_colors:
our render reads the current colors each frame) */
boolean object_halo2_change_color_store(
	long object_index,
	long tint_index,
	real_rgb_color const *color)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	real_rgb_color *colors;
	long count;

	if (!object)
		return FALSE;
	colors = object_halo2_change_colors(object, &count);
	if (tint_index < 0 || tint_index >= count)
		return FALSE;
	colors[tint_index] = *color;
	colors[tint_index + count] = *color;
	return TRUE;
}

/* K object_get_tint_color (object_regions.cpp @retail 0xbad50): the current
color; FALSE for an index the object has no color for */
boolean object_halo2_get_tint_color(
	long object_index,
	long tint_index,
	real_rgb_color *color)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	real_rgb_color *colors;
	long count;

	if (!object)
		return FALSE;
	colors = object_halo2_change_colors(object, &count);
	if (tint_index < 0 || tint_index >= count)
		return FALSE;
	*color = colors[count + tint_index];
	return TRUE;
}

/* K object_new_from_placement (@retail 0xb7b40). What is here: the
object's memory and its blocks sized as the Xbox sizes them, its identity,
its transform and its starting values. Still to come, each with its system
(named where K calls them): the types' adjust_placement and create
callbacks (object_dispatch_adjust_placement, object_dispatch_create), the
variants, permutations, tints and vitality, the bounds and the
clusters, the physics bodies (object_physics_add_to_world over the seam),
widgets and attachments, the creation effect and the carrier list */
long object_halo2_new(
	struct object_halo2_placement *placement)
{
	struct object_definition_halo2 const *definition;
	struct model_definition_halo2 const *model = NULL;
	struct object_halo2_header *header;
	struct object_halo2 *object;
	long result, type;
	long node_count = 1, region_count = 1, damage_region_count = 0;
	boolean has_animation_state = FALSE, needs_orientations = FALSE;
	struct main_halo2_game_time *time = main_halo2_game_time();

	if (placement->tag_index == NONE)
		return NONE;
	definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, placement->tag_index);
	if (!definition)
		return NONE;
	type = definition->object_type;
	if (type < 0 || type >= OBJECT_HALO2_TYPE_COUNT)
		return NONE;
	if (definition->model.index != NONE)
		model = tag_get(MODEL_DEFINITION_HALO2_GROUP_TAG, definition->model.index);
	result = object_halo2_allocate(objects_halo2_datum_sizes[type]);
	if (result == NONE)
		return NONE;
	header = object_halo2_header_get(result);
	object = xbox_pointer(header->object);

	header->flags |= OBJECT_HALO2_HEADER_DEFERRED;
	header->type = (unsigned char)type;
	object->definition_index = placement->tag_index;
	if (placement->source == NONE)
	{
		long *last_identifier = (long *)(objects_halo2_globals.object_globals + 0x18);

		*last_identifier += 1;
		object->object_type = (unsigned char)type;
		object->placement_source = _object_halo2_source_created_in_game;
		object->origin_bsp_index = NONE;
		object->unique_id = *last_identifier;
		object->scenario_placement_index = NONE;
		object->bsp_index = (unsigned char)cache_files_halo2_loaded_structure_index();
	}
	else
	{
		object->unique_id = placement->unique_id;
		object->origin_bsp_index = placement->origin_bsp_index;
		object->object_type = (unsigned char)placement->type;
		object->placement_source = (unsigned char)placement->source;
		object->scenario_placement_index = placement->scenario_placement_index;
		object->bsp_index = (unsigned char)object->origin_bsp_index;
	}

	object->position = placement->position;
	object->forward = placement->forward;
	object->up = placement->up;
	object->linear_velocity = placement->linear_velocity;
	object->angular_velocity = placement->angular_velocity;
	object->scale = placement->scale;
	if (placement->flags & (1UL << _object_halo2_placement_mirrored_bit))
		object->object_flags |= 1UL << _object_halo2_mirrored_bit;
	if (model && model->collision_model_index != NONE)
		object->object_flags |= 1UL << _object_halo2_collidable_bit;

	header->cluster_index = NONE;
	object->leaf_index = NONE;
	object->cluster_index = NONE;
	object->location_bsp_index = cache_files_halo2_loaded_structure_index();
	object->cluster_partition_index = NONE;
	object->bsp_policy = (unsigned char)placement->bsp_policy;
	object->parent_index = NONE;
	object->next_sibling_index = NONE;
	object->first_child_index = NONE;
	object->name_index = NONE;
	object->map_item_index = NONE;
	object->shield_damage_ticks = OBJECT_HALO2_DAMAGE_TIMER_UNSET;
	object->body_damage_ticks = OBJECT_HALO2_DAMAGE_TIMER_UNSET;
	if (definition->flags & 1)
		object->object_flags |= 1UL << _object_halo2_shadow_disabled_bit;
	object->owner_team = placement->owner_team;
	object->credited_player_index = placement->owner_player_index;
	object->owner_object_index = placement->owner_object_index;
	object->variant_index = NONE;
	object->lighting_cache_index = NONE;
	object->baked_lighting_index = NONE;
	object->rigid_body_flags = 0;
	if (placement->flags & (1UL << _object_halo2_placement_at_rest_bit))
		object->rigid_body_flags |= 1U << _object_halo2_physics_at_rest_bit;
	object->physics_component_index = NONE;
	object->replication_entity_index = NONE;
	object->smoothing_flags = 0;
	object->broken_constraint_mask = placement->broken_constraint_mask;
	object->loosened_constraint_mask = placement->loosened_constraint_mask;
	object->widget_head = NONE;
	object->awake_ticks = !(OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_TYPE_BIT(_object_halo2_machine)) && time &&
		time->game_time >= OBJECT_HALO2_INITIAL_AWAKE_TICKS ? OBJECT_HALO2_INITIAL_AWAKE_TICKS : 0;

	/* room for at least one node and one region, even without a model */
	if (model)
	{
		struct model_damage_info_halo2 const *damage = TAG_BLOCK_HALO2_GET(&model->damage_info, 0,
			struct model_damage_info_halo2);

		if (model->nodes.count >= 1)
			node_count = model->nodes.count;
		if (model->regions.count >= 1)
			region_count = model->regions.count;
		if (damage)
			damage_region_count = damage->regions.count;
		if (model->animation_graph_index != NONE)
		{
			/* K object_creation.cpp:238: a trial state tests the graph
			against the model before the pose is allocated */
			struct animation_state_halo2 trial_state;

			animation_state_halo2_reset(&trial_state);
			if (animation_state_halo2_initialize(&trial_state, model->animation_graph_index, definition->model.index, TRUE))
			{
				has_animation_state = TRUE;
				needs_orientations = !(OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_SKIP_ORIENTATIONS_MASK);
				if ((OBJECT_HALO2_TYPE_BIT(type) & OBJECT_HALO2_DEVICE_MASK) &&
					(((unsigned char const *)definition)[sizeof(*definition)] & OBJECT_HALO2_DEVICE_KEEPS_ORIENTATIONS))
				{
					needs_orientations = TRUE;
				}
			}
			animation_state_halo2_channels_clear_partial(&trial_state);
		}
	}

	/* the blocks in the Xbox's order: appending can move the object */
	if (!object_halo2_memory_append(result, offsetof(struct object_halo2, attachments),
			(short)((unsigned short)definition->attachments.count * OBJECT_HALO2_ATTACHMENT_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, region_states),
			(short)(damage_region_count * OBJECT_HALO2_REGION_STATE_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, change_colors),
			(short)((unsigned short)definition->tint_sets.count * OBJECT_HALO2_TINT_SET_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, node_matrices),
			(short)(node_count * OBJECT_HALO2_NODE_MATRIX_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, region_permutations),
			(short)(region_count * OBJECT_HALO2_REGION_PERMUTATION_SIZE), 0) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, orientations),
			(short)(needs_orientations ? node_count * OBJECT_HALO2_ORIENTATION_SIZE : 0), OBJECT_HALO2_ORIENTATION_ALIGNMENT_BITS) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, previous_orientations),
			(short)(needs_orientations ? node_count * OBJECT_HALO2_ORIENTATION_SIZE : 0), OBJECT_HALO2_ORIENTATION_ALIGNMENT_BITS) ||
		!object_halo2_memory_append(result, offsetof(struct object_halo2, animation_state),
			(short)(has_animation_state ? OBJECT_HALO2_ANIMATION_STATE_SIZE : 0), 0) ||
		!objects_halo2_physics_has_room(type))
	{
		object_halo2_free(result);
		return NONE;
	}
	object = object_halo2_get(result);
	/* K object_creation.cpp:283: the state initialized after the blocks
	moved the object */
	if (has_animation_state)
	{
		struct animation_state_halo2 *state = (struct animation_state_halo2 *)((unsigned char *)object + object->animation_state.offset);

		animation_state_halo2_reset(state);
		if (animation_state_halo2_initialize(state, model->animation_graph_index, definition->model.index, TRUE))
			object->object_flags |= 1UL << _object_halo2_animation_initialized_bit;
		else
			object->object_flags &= ~(1UL << _object_halo2_animation_initialized_bit);
	}
	else
		object->awake_ticks = 0;
	if (definition->attachments.count > 0)
	{
		memset((unsigned char *)object + object->attachments.offset, 0xFF,
			(object->attachments.size / OBJECT_HALO2_ATTACHMENT_SIZE) * OBJECT_HALO2_ATTACHMENT_SIZE);
	}
	/* the type's own creation; a type that refuses deletes the object */
	if (!object_halo2_dispatch_create(result, placement))
	{
		object_halo2_free(result);
		return NONE;
	}
	/* K object_creation.cpp:308: the variant (K object_set_variant
	@retail 0xba540), the regions' looks (K object_choose_permutations
	@retail 0xba590), the tint colors, then object_set_vitality_limits,
	before the bounds. (object_update_tint_colors' functions come with the
	object functions) */
	object_halo2_set_variant(result, placement->model_variant_override);
	object_halo2_choose_permutations(result, placement->hidden_region_mask);
	object_halo2_choose_tint_colors(result, (unsigned long)placement->tint_mask, placement->tint_colors);
	damage_halo2_set_vitality_limits(result);
	object = object_halo2_get(result);
	object->emblem_settings = placement->emblem_settings;
	if (animation_state_halo2_get(result))
		object_halo2_cancel_pose_blend(result);
	/* K object_refresh_nodes_and_bounds: the nodes (the bounds come with their system) */
	object_halo2_refresh_nodes(result);
	object = object_halo2_get(result);
	/* K object_physics_add_to_world (object_transforms.cpp @retail 0xb8890):
	the flag, and the component's bodies if it has one; then, with a
	section loaded, the object joins its clusters (K object_reconnect_to_map) */
	object->rigid_body_flags |= 1U << _object_halo2_physics_active_bit;
	if (objects_halo2_globals.object_globals[OBJECTS_HALO2_STRUCTURE_LOADED_OFFSET])
		object_halo2_add_to_clusters(result);
	/* K object_creation.cpp:328: the finished pose adjusted (K
	object_adjust_node_matrices) before the wake */
	object_halo2_adjust_node_matrices(result);
	object_halo2_wake(result);
	/* K object_creation.cpp:334: the types finish the object in the
	world (K object_dispatch_finish_creation @retail 0x108b80: the
	variant's children). (The widgets and attachments before it, and the
	creation effect after it, come with their systems) */
	object_halo2_dispatch_finish_creation(result);
	return result;
}

/* the loaded section's tag (K g_loaded_level_section), or NULL */
static struct objects_halo2_structure_view const *objects_halo2_structure(
	void)
{
	short loaded = cache_files_halo2_loaded_structure_index();
	unsigned char const *scenario;
	long count;
	XPTR(void) first;

	if (loaded == NONE || cache_files_halo2_scenario_index() == NONE)
		return NULL;
	scenario = cache_files_halo2_tag_get(SCENARIO_HALO2_GROUP_TAG, cache_files_halo2_scenario_index());
	if (!scenario)
		return NULL;
	memcpy(&count, scenario + CACHE_FILE_HALO2_SCENARIO_STRUCTURES_OFFSET, sizeof(count));
	memcpy(&first, scenario + CACHE_FILE_HALO2_SCENARIO_STRUCTURES_OFFSET + 4, sizeof(first));
	if (loaded >= count || !first)
		return NULL;
	return cache_files_halo2_tag_get(STRUCTURE_BSP_HALO2_GROUP_TAG,
		((struct cache_file_halo2_structure_reference const *)xbox_pointer(first))[loaded].bsp_tag_index);
}

struct collision_bsp_halo2 const *objects_halo2_structure_collision_bsp(
	void)
{
	struct objects_halo2_structure_view const *structure = objects_halo2_structure();

	return structure && structure->bsp ? xbox_pointer(structure->bsp) : NULL;
}

long objects_halo2_structure_cluster_count(
	void)
{
	struct objects_halo2_structure_view const *structure = objects_halo2_structure();

	return structure ? structure->cluster_count : 0;
}

/* K bsp3d_find_leaf (structure_cluster_portals.cpp): down the tree by the
planes' sides to a leaf; each child is 24 bits, signed, after the plane */
long object_halo2_bsp3d_find_leaf(
	struct collision_bsp_halo2 const *bsp,
	real_point3d const *point)
{
	long node_index = 0;

	do
	{
		struct collision_bsp3d_node_halo2 const *node = TAG_BLOCK_HALO2_GET(&bsp->bsp3d_nodes,
			node_index & OBJECTS_HALO2_BSP3D_LEAF_INDEX_MASK, struct collision_bsp3d_node_halo2);
		struct collision_bsp_plane_halo2 const *plane;
		unsigned char const *child;
		real distance;

		if (!node)
			return NONE;
		plane = TAG_BLOCK_HALO2_GET(&bsp->planes, node->plane, struct collision_bsp_plane_halo2);
		if (!plane)
			return NONE;
		distance = plane->plane.n.k * point->z + plane->plane.n.j * point->y + plane->plane.n.i * point->x - plane->plane.d;
		child = node->children + (distance >= 0.0f ? 3 : 0);
		node_index = (long)((unsigned long)child[0] | ((unsigned long)child[1] << 8) | ((unsigned long)child[2] << 16));
		if (node_index & 0x800000L)
			node_index |= ~0xFFFFFFL;
	}
	while (!(node_index & OBJECTS_HALO2_BSP3D_CHILD_IS_LEAF));
	return node_index == NONE ? NONE : node_index & OBJECTS_HALO2_BSP3D_LEAF_INDEX_MASK;
}

/* K location_find_for_position (structure_location.cpp) */
void object_halo2_location_for_point(
	real_point3d const *point,
	long *leaf_index,
	short *cluster_index)
{
	struct objects_halo2_structure_view const *structure = objects_halo2_structure();
	struct collision_bsp_halo2 const *bsp = structure && structure->bsp ? xbox_pointer(structure->bsp) : NULL;
	long leaf = bsp ? object_halo2_bsp3d_find_leaf(bsp, point) : NONE;

	*leaf_index = leaf;
	*cluster_index = NONE;
	if (leaf != NONE && leaf < structure->leaf_count && structure->leaves)
		*cluster_index = *(short const *)((unsigned char const *)xbox_pointer(structure->leaves) + leaf * OBJECTS_HALO2_STRUCTURE_LEAF_SIZE);
}

/* whether the object's cluster is in mask (K object_is_in_clusters walks
every cluster of the object's partition links; until objects enter the
partitions, its own cluster stands for them) */
static boolean objects_halo2_in_clusters(
	long object_index,
	unsigned long const *mask)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);

	return header && header->cluster_index != NONE && mask && ((mask[header->cluster_index >> 5] >> (header->cluster_index & 31)) & 1);
}

/* K object_make_active (object_attachment.cpp @retail 0xb72a0): a root
object with a cluster; a unit, machine, crate or creature tells physics */
void object_halo2_make_active(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	struct object_halo2 *object = object_halo2_get(object_index);

	if (!header || (header->flags & OBJECT_HALO2_HEADER_ACTIVE) || header->cluster_index == NONE || object->parent_index != NONE)
		return;
	header->flags |= OBJECT_HALO2_HEADER_ACTIVE;
	if (OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_PHYSICS_MASK)
		physlib_halo2_object_on_activation(object_index);
}

/* K object_make_inactive (@retail 0xb7300) */
void object_halo2_make_inactive(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);

	if (header && (header->flags & OBJECT_HALO2_HEADER_ACTIVE))
		header->flags &= ~OBJECT_HALO2_HEADER_ACTIVE;
}

/* K object_add_to_clusters (object_attachment.cpp @retail 0xb8600): the
location (the bounding sphere's centre first, then the origin if the centre
is outside the level), the header's cluster, the links in the partition
(every cluster with the all-clusters bit, the partition taking the first
256), the activity; a newly placed object gets its physics. (A supplied
location, the attached lights and a client copy's deletion come with their
systems: no caller here supplies one) */
void object_halo2_add_to_clusters(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	struct object_halo2 *object = object_halo2_get(object_index);
	struct main_halo2_current_game *game = main_halo2_current_game();
	struct object_halo2_cluster_record record;
	struct cluster_partition_halo2 *partition;
	unsigned long cluster_bits[STRUCTURE_HALO2_MAXIMUM_CLUSTERS / 32];
	unsigned long *bits = NULL;
	boolean unplaced;
	boolean overflow;
	long leaf_index;
	short cluster_index;

	if (!header || !object)
		return;
	unplaced = header->cluster_index == NONE;
	object_halo2_location_for_point(&object->world_bounding_sphere_center, &leaf_index, &cluster_index);
	if (cluster_index == NONE)
		object_halo2_location_for_point(&object->position, &leaf_index, &cluster_index);
	if (cluster_index != NONE)
	{
		object->leaf_index = leaf_index;
		object->cluster_index = cluster_index;
		object->location_bsp_index = cache_files_halo2_loaded_structure_index();
		header->cluster_index = cluster_index;
		object->object_flags &= ~(1UL << _object_halo2_outside_structure_bit);
	}
	else
	{
		object->object_flags |= 1UL << _object_halo2_outside_structure_bit;
	}
	/* a full mask selects every cluster, a bit each, in whole words */
	if ((object->object_flags >> _object_halo2_all_clusters_bit) & 1)
	{
		long word_count = (structure_halo2_cluster_count() + 31) >> 5;

		memset(cluster_bits, 0xFF, word_count * sizeof(unsigned long));
		bits = cluster_bits;
	}
	object_halo2_build_cluster_record(object_index, &record);
	partition = ((object->object_flags >> _object_halo2_collidable_bit) & 1) ?
		&objects_halo2_globals.colliding_partition : &objects_halo2_globals.noncolliding_partition;
	cluster_partition_halo2_add(bits, partition, object_index, &object->cluster_partition_index,
		&object->world_bounding_sphere_center, object->world_bounding_sphere_radius, object->cluster_index,
		sizeof(record), &record, &overflow);
	object->object_flags |= 1UL << _object_halo2_in_clusters_bit;
	header->flags |= OBJECT_HALO2_HEADER_IN_CLUSTERS;
	if (game && objects_halo2_in_clusters(object_index, game->active_clusters))
		object_halo2_make_active(object_index);
	else
		object_halo2_make_inactive(object_index);
	if (unplaced && header->cluster_index != NONE)
		physlib_halo2_object_attach(object_index);
}

/* K object_remove_from_clusters (object_attachment.cpp @retail 0xb87b0):
out of its partition's clusters; the header keeps its cluster, so a root
can become active again. (The attached lights come with them) */
void object_halo2_remove_from_clusters(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	struct object_halo2 *object = object_halo2_get(object_index);
	struct cluster_partition_halo2 *partition;

	if (!header || !object)
		return;
	partition = ((object->object_flags >> _object_halo2_collidable_bit) & 1) ?
		&objects_halo2_globals.colliding_partition : &objects_halo2_globals.noncolliding_partition;
	cluster_partition_halo2_remove(partition, object_index, &object->cluster_partition_index);
	object->object_flags &= ~(1UL << _object_halo2_in_clusters_bit);
	header->flags &= ~OBJECT_HALO2_HEADER_IN_CLUSTERS;
}

/* K object_build_cluster_record (object_transforms.cpp @retail 0xb88e0) */
void object_halo2_build_cluster_record(
	long object_index,
	struct object_halo2_cluster_record *record)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	unsigned short flags = 0;

	if ((object->object_flags >> _object_halo2_collidable_bit) & 1)
		flags = collision_halo2_object_flags(object_index);
	record->type = (short)(signed char)object->object_type;
	record->flags = flags;
	record->center = object->world_bounding_sphere_center;
	record->radius = object->world_bounding_sphere_radius;
}

/* K object_refresh_cluster_record (object_transforms.cpp @retail 0xb8b70) */
void object_halo2_refresh_cluster_record(
	long object_index)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 const *object = object_halo2_get(object_index);

	if (header && object && (header->flags & OBJECT_HALO2_HEADER_IN_CLUSTERS) &&
		((object->object_flags >> _object_halo2_collidable_bit) & 1))
	{
		struct object_halo2_cluster_record record;

		object_halo2_build_cluster_record(object_index, &record);
		cluster_partition_halo2_update_payload(&objects_halo2_globals.colliding_partition, object->cluster_partition_index,
			object_index, sizeof(record), &record);
	}
}

/* K object_cluster_walk_next (object_transforms.cpp): the link's object
and its record, the walk moved on; NONE at the end, the record untouched */
static long object_halo2_cluster_walk_next(
	struct data_halo2_array *pool,
	struct object_halo2_cluster_iterator *iterator,
	struct object_halo2_cluster_record const **record)
{
	struct cluster_partition_halo2_reference *link;

	if (iterator->next == NONE)
		return NONE;
	link = cluster_partition_halo2_datum(pool, iterator->next);
	*record = (struct object_halo2_cluster_record const *)(link + 1);
	iterator->next = link->next_reference_index;
	return link->data_index;
}

/* K cluster_first_collidable_object (@retail 0xb8940) */
long object_halo2_cluster_first_collidable(
	long cluster_index,
	struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator)
{
	iterator->next = objects_halo2_globals.colliding_partition.cluster_first_data_references[(short)cluster_index];
	return object_halo2_cluster_walk_next(objects_halo2_globals.colliding_partition.data_references, iterator, record);
}

/* K cluster_next_collidable_object (@retail 0xb89b0) */
long object_halo2_cluster_next_collidable(
	struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator)
{
	return object_halo2_cluster_walk_next(objects_halo2_globals.colliding_partition.data_references, iterator, record);
}

/* K cluster_first_noncollidable_object (@retail 0xb8a10) */
long object_halo2_cluster_first_noncollidable(
	long cluster_index,
	struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator)
{
	iterator->next = objects_halo2_globals.noncolliding_partition.cluster_first_data_references[(short)cluster_index];
	return object_halo2_cluster_walk_next(objects_halo2_globals.noncolliding_partition.data_references, iterator, record);
}

/* K object_cluster_walk_next over the noncolliding partition (K
objects_search_by_radius inlines it) */
long object_halo2_cluster_next_noncollidable(
	struct object_halo2_cluster_record const **record,
	struct object_halo2_cluster_iterator *iterator)
{
	return object_halo2_cluster_walk_next(objects_halo2_globals.noncolliding_partition.data_references, iterator, record);
}

/* K object_cluster_walk_begin (object_cluster_walk.cpp @retail 0xb8a80):
only the root is in clusters, in one of the two partitions */
short object_halo2_cluster_walk_begin(
	long object_index,
	struct object_halo2_link_iterator *iterator)
{
	long root_index = NONE;
	struct object_halo2 const *object;

	while (object_index != NONE)
	{
		root_index = object_index;
		object_index = object_halo2_get(object_index)->parent_index;
	}
	object = object_halo2_get(root_index);
	iterator->owner = ((object->object_flags >> _object_halo2_collidable_bit) & 1) ?
		&objects_halo2_globals.colliding_partition : &objects_halo2_globals.noncolliding_partition;
	iterator->index = object->cluster_partition_index;
	return object_halo2_cluster_walk_advance(iterator);
}

/* K object_cluster_walk_advance (object_transforms.cpp @retail 0xb8b20) */
short object_halo2_cluster_walk_advance(
	struct object_halo2_link_iterator *iterator)
{
	struct cluster_partition_halo2_reference *entry;

	if (iterator->index == NONE)
		return NONE;
	entry = cluster_partition_halo2_datum(iterator->owner->cluster_references, iterator->index);
	iterator->index = entry->next_reference_index;
	return (short)entry->data_index;
}

/* K objects_search_by_radius (object_transforms.cpp @retail 0xbb050). The
search stamp keeps an object from being tested twice; an object's centre
can lie outside the search sphere */
short objects_halo2_search_by_radius(
	long partition_mask,
	unsigned long type_mask,
	short location_cluster_index,
	real_point3d const *position,
	real radius,
	long *objects,
	short maximum_count)
{
	short clusters[STRUCTURE_HALO2_MAXIMUM_CLUSTERS];
	short cluster_count = 0;
	short count = 0;
	short i;

	if (!type_mask)
		type_mask = 0xFFFFFFFFUL;
	if (!partition_mask)
		partition_mask = NONE;
	if (location_cluster_index != NONE)
	{
		if (radius > 0.0f)
		{
			structure_halo2_cluster_marks.current_cluster_stamp++;
			structure_halo2_cluster_marks.is_cluster_walk_active = TRUE;
			cluster_count = structure_halo2_flood_from_sphere(location_cluster_index, position, radius,
				STRUCTURE_HALO2_MAXIMUM_CLUSTERS, clusters);
			structure_halo2_cluster_marks.is_cluster_walk_active = FALSE;
		}
		else
		{
			cluster_count = 1;
			clusters[0] = location_cluster_index;
		}
	}
	if (cluster_count > STRUCTURE_HALO2_MAXIMUM_CLUSTERS)
		cluster_count = STRUCTURE_HALO2_MAXIMUM_CLUSTERS;
	objects_halo2_search_marks.stamp++;
	objects_halo2_search_marks.active = TRUE;
	for (i = 0; i < cluster_count; i++)
	{
		long pass;

		/* the collidable objects, then those that can't collide */
		for (pass = 0; pass < 2; pass++)
		{
			struct object_halo2_cluster_record const *record = NULL;
			struct object_halo2_cluster_iterator iterator;
			long object_index;

			if (!(partition_mask & (pass == 0 ? OBJECTS_HALO2_SEARCH_COLLIDABLE_FLAG : OBJECTS_HALO2_SEARCH_NONCOLLIDABLE_FLAG)))
				continue;
			for (object_index = pass == 0 ? object_halo2_cluster_first_collidable(clusters[i], &record, &iterator) :
					object_halo2_cluster_first_noncollidable(clusters[i], &record, &iterator);
				object_index != NONE;
				object_index = pass == 0 ? object_halo2_cluster_next_collidable(&record, &iterator) :
					object_halo2_cluster_next_noncollidable(&record, &iterator))
			{
				long slot = object_index & 0xFFFF;
				real combined, dx, dy, dz;

				/* the walks read the type's low byte */
				if (!(type_mask & (1UL << (unsigned char)record->type)))
					continue;
				if (objects_halo2_search_marks.marks[slot] == objects_halo2_search_marks.stamp)
					continue;
				objects_halo2_search_marks.marks[slot] = objects_halo2_search_marks.stamp;
				combined = record->radius + radius;
				dx = record->center.x - position->x;
				dy = record->center.y - position->y;
				dz = record->center.z - position->z;
				if (dz * dz + dy * dy + dx * dx <= combined * combined)
				{
					if (count >= maximum_count)
					{
						objects_halo2_search_marks.active = FALSE;
						return count;
					}
					objects[count++] = object_index;
				}
			}
		}
	}
	objects_halo2_search_marks.active = FALSE;
	return count;
}

/* K object_update_bounding_sphere (object_attachment.cpp @retail 0xbdef0).
(Ours: a crate's bounds come from its first node as any object's; K takes
its bodies' combined boxes, physlib_component_bounding_sphere_get @retail
0x1d44f0, which the physics seam has no query for yet) */
boolean object_halo2_update_bounding_sphere(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition =
		object ? tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index) : NULL;
	boolean in_clusters;
	real_matrix4x3 const *matrices;
	real_matrix4x3 world;
	real_matrix4x3 const *matrix;
	real_point3d offset, center;
	real radius;
	long count = 0;
	boolean moved = TRUE;

	if (!definition)
		return FALSE;
	in_clusters = (object->object_flags >> _object_halo2_in_clusters_bit) & 1;
	/* the definition's offset through the first node */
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
	object->bounds_center.x = matrix->up.i * offset.z + matrix->left.i * offset.y + matrix->forward.i * offset.x + matrix->position.x;
	object->bounds_center.y = matrix->up.j * offset.z + matrix->left.j * offset.y + matrix->forward.j * offset.x + matrix->position.y;
	object->bounds_center.z = matrix->up.k * offset.z + matrix->left.k * offset.y + matrix->forward.k * offset.x + matrix->position.z;
	object->bounds_radius = object->scale * definition->cull_radius;
	/* without a light sphere of its own, lights use the bounds */
	if (definition->dynamic_light_sphere_radius > 0.0f)
	{
		object->dynamic_light_sphere_center.x = object->bounds_center.x + definition->dynamic_light_sphere_offset.x;
		object->dynamic_light_sphere_center.y = object->bounds_center.y + definition->dynamic_light_sphere_offset.y;
		object->dynamic_light_sphere_center.z = object->bounds_center.z + definition->dynamic_light_sphere_offset.z;
		object->dynamic_light_sphere_radius = object->scale * definition->dynamic_light_sphere_radius;
	}
	else
	{
		object->dynamic_light_sphere_center = object->bounds_center;
		object->dynamic_light_sphere_radius = object->bounds_radius;
	}
	/* the sphere the clusters go by */
	if ((definition->flags >> _object_definition_halo2_use_light_sphere_bit) & 1)
	{
		center = object->dynamic_light_sphere_center;
		radius = object->dynamic_light_sphere_radius;
	}
	else
	{
		center = object->bounds_center;
		radius = object->bounds_radius;
	}
	/* small shifts with the same radius keep the clusters */
	if (in_clusters)
	{
		real_vector3d delta;

		delta.i = center.x - object->world_bounding_sphere_center.x;
		delta.j = center.y - object->world_bounding_sphere_center.y;
		delta.k = center.z - object->world_bounding_sphere_center.z;
		moved = (delta.k * delta.k + delta.i * delta.i) + delta.j * delta.j >
				OBJECTS_HALO2_CLUSTER_MOVE_THRESHOLD * OBJECTS_HALO2_CLUSTER_MOVE_THRESHOLD ||
			object->world_bounding_sphere_radius != radius;
	}
	if (!moved)
		return FALSE;
	if (in_clusters)
		object_halo2_remove_from_clusters(object_index);
	object = object_halo2_get(object_index);
	object->world_bounding_sphere_center = center;
	object->world_bounding_sphere_radius = radius;
	if (in_clusters)
		object_halo2_add_to_clusters(object_index);
	return TRUE;
}

/* K object_link_to_parent_node (object_attachment.cpp @retail 0xb93b0) at
the parent's first node: refused for a child with a parent or a sibling,
or one that would be its own ancestor; back in the world if it was out of
it, then inactive, out of its clusters and out of physics, at the head of
the parent's children, woken with the parent. (Markers and node matrices
come with the animations: the child sits at its parent's origin) */
void object_halo2_attach(
	long parent_index,
	long child_index)
{
	struct object_halo2_header *header = object_halo2_header_get(child_index);
	struct object_halo2 *child = object_halo2_get(child_index);
	struct object_halo2 *parent = object_halo2_get(parent_index);
	long ancestor;

	if (!header || !child || !parent || child->parent_index != NONE || child->next_sibling_index != NONE)
		return;
	for (ancestor = parent_index; ancestor != NONE; ancestor = object_halo2_get(ancestor)->parent_index)
	{
		if (ancestor == child_index)
			return;
	}
	child->object_flags &= ~(1UL << _object_halo2_removed_from_world_bit);
	/* K: the root supplies the clusters; the child inactive first */
	object_halo2_make_inactive(child_index);
	if ((child->object_flags >> _object_halo2_in_clusters_bit) & 1)
		object_halo2_remove_from_clusters(child_index);
	/* K object_physics_remove_from_world: the component stays the child's */
	physlib_halo2_object_remove_from_world(child_index);
	child->parent_index = parent_index;
	child->attached_node_index = 0;
	child->next_sibling_index = parent->first_child_index;
	parent->first_child_index = child_index;
	header->flags |= OBJECT_HALO2_HEADER_HAS_PARENT;
	child->leaf_index = NONE;
	child->cluster_index = NONE;
	child->position.x = child->position.y = child->position.z = 0.0f;
	child->forward.i = 1.0f;
	child->forward.j = child->forward.k = 0.0f;
	child->up.i = child->up.j = 0.0f;
	child->up.k = 1.0f;
	child->linear_velocity.i = child->linear_velocity.j = child->linear_velocity.k = 0.0f;
	child->angular_velocity = child->linear_velocity;
	object_halo2_wake(parent_index);
	object_halo2_wake(child_index);
}

/* K object_fix_orientation_vectors (object_attachment.cpp @retail 0xb91d0):
forward and up made perpendicular unit vectors; a forward too short takes
the object's own, an up with nothing perpendicular to forward is built
from it (K vector3f_get_up_for_forward, vector_angle_and_perpendicular.cpp
@retail 0x11d090) */
static void object_halo2_fix_orientation_vectors(
	long object_index,
	real_vector3d *forward,
	real_vector3d *up)
{
	real_vector3d left;

	cross_product3d(forward, up, &left);
	cross_product3d(&left, forward, up);
	if (normalize3d(forward) > 0.0f)
	{
		if (!(normalize3d(up) > 0.0f))
		{
			real_vector3d right;
			real length;

			right.i = forward->j;
			right.j = 0.0f - forward->i;
			right.k = 0.0f;
			length = normalize3d(&right);
			if (length == 0.0f)
			{
				right.i = 1.0f;
				right.j = right.k = 0.0f;
			}
			cross_product3d(&right, forward, up);
		}
	}
	else
	{
		struct object_halo2 const *object = object_halo2_get(object_index);

		*forward = object->forward;
		*up = object->up;
	}
}

/* K object_set_placement (object_set_placement.cpp @retail 0xb7430), as
the attach calls it (update on, physics on, no force, the partition
renewed): out of its clusters, the position (a root's within the world's
+-32768), the axes, the nodes refreshed, back in its clusters. (The bodies'
sync, K physlib_object_sync_body_placement, and the network's changed
flags come with their systems: an attached child has no bodies in the
world) */
static boolean object_halo2_set_placement(
	long object_index,
	real_point3d const *position,
	real_vector3d const *forward,
	real_vector3d const *up)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	boolean in_clusters = (object->object_flags >> _object_halo2_in_clusters_bit) & 1;
	boolean result = TRUE;

	if (in_clusters)
		object_halo2_remove_from_clusters(object_index);
	if (position)
	{
		if (object->parent_index == NONE &&
			!(position->x >= -32768.0f && 32768.0f >= position->x && position->y >= -32768.0f && 32768.0f >= position->y &&
				position->z >= -32768.0f && 32768.0f >= position->z))
		{
			result = FALSE;
		}
		else
		{
			object->position = *position;
		}
	}
	if (forward)
	{
		object->forward = *forward;
		object->up = *up;
	}
	object_halo2_refresh_nodes(object_index);
	if (in_clusters)
		object_halo2_add_to_clusters(object_index);
	return result;
}

/* K object_set_position_and_axes (object_transforms.cpp @retail 0xb75a0):
the object moved and turned (a NULL point keeps the place, a NULL forward
both axes), through K object_set_placement; a place outside the world
asks for the object's deletion, and the object and its parents wake. (The
types' adjust_move callbacks, K object_dispatch_adjust_move, come with
the devices, the one type here with one. The bodies follow the move, K
object_set_placement's physics.
A distributed client's replicated objects come with the simulation: here
every machine runs the game) */
void object_halo2_set_position_and_axes(
	long object_index,
	real_point3d const *point,
	real_vector3d const *forward,
	real_vector3d const *up)
{
	real_point3d saved_point;
	real_vector3d saved_forward, saved_up;

	if (!object_halo2_get(object_index))
		return;
	if (point)
		saved_point = *point;
	if (forward)
	{
		saved_forward = *forward;
		saved_up = *up;
	}
	if (!object_halo2_set_placement(object_index, point ? &saved_point : NULL, forward ? &saved_forward : NULL,
			forward ? &saved_up : NULL))
	{
		object_halo2_request_deletion(object_index);
	}
	/* K object_set_placement's physics: the bodies follow
	(K physlib_object_sync_body_placement) */
	physlib_halo2_object_sync_body_placement(object_index, point == NULL, FALSE);
	object_halo2_wake(object_index);
}

/* K object_reset_for_teleport (object_attachment.cpp @retail 0xb73b0):
stopped (K object_change_velocities_and_wake with zero velocities, @retail
0xb77d0, which wakes nothing at zero), out of rest and woken, its physics
taken away and made again at its place. (K's physics memory pressure
calls have nothing to relieve here; K object_dispatch_physics_detached's
biped and vehicle callbacks come with them) */
void object_halo2_reset_for_teleport(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);

	if (!object)
		return;
	object->linear_velocity.i = object->linear_velocity.j = object->linear_velocity.k = 0.0f;
	object->angular_velocity.i = object->angular_velocity.j = object->angular_velocity.k = 0.0f;
	object_halo2_set_physics_at_rest(object_index, FALSE);
	physlib_halo2_object_detach(object_index);
	physlib_halo2_object_attach(object_index);
}

/* K object_move_by_marker (object_attachment.cpp @retail 0xb92d0): the
object turned and moved so its marker lies on the target */
void object_halo2_move_by_marker(
	long object_index,
	struct object_marker_halo2 const *marker,
	real_matrix4x3 const *target)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	real_matrix4x3 local, inverse, relative;
	real_vector3d forward, up;

	matrix4x3_from_point_and_vectors(&local, &object->position, &object->forward, &object->up);
	/* the marker relative to the object, undone at the target */
	matrix4x3_inverse(&local, &inverse);
	matrix4x3_multiply(&inverse, &marker->matrix, &relative);
	matrix4x3_inverse(&relative, &inverse);
	matrix4x3_multiply(target, &inverse, &local);
	forward = local.forward;
	up = local.up;
	object_halo2_fix_orientation_vectors(object_index, &forward, &up);
	object_halo2_set_placement(object_index, &local.position, &forward, &up);
}

/* K object_link_to_parent_node (object_attachment.cpp @retail 0xb93b0):
the child on the parent's node, keeping its pose in the world. Refused for
a child with a parent or a sibling, an item another unit carries, or one
that would be its own ancestor. Back in the world if it was out of it,
inactive, out of its clusters and out of physics, at the head of the
parent's children, its place and axes now relative to the node, at rest,
its nodes refreshed, the root active if its cluster is, parent and child
awake. (The attached lights, the late update's hand-over and the physics
of the child's subtree, K physlib_object_attach_recursive, come with their
systems) */
void object_halo2_link_to_parent_node(
	long parent_index,
	long child_index,
	short node_index)
{
	struct object_halo2_header *header = object_halo2_header_get(child_index);
	struct object_halo2 *child = object_halo2_get(child_index);
	struct object_halo2 *parent = object_halo2_get(parent_index);
	struct item_halo2 const *item;
	real_matrix4x3 const *matrices;
	real_matrix4x3 inverse;
	real_point3d position;
	real_vector3d forward, up;
	long ancestor, count = 0, root;

	if (!header || !child || !parent)
		return;
	if (child->parent_index != NONE || child->next_sibling_index != NONE)
		return;
	item = item_halo2_get(child_index);
	if (item && ((item->item.flags >> _item_halo2_carried_bit) & 1) && item->item.unit_index != parent_index)
		return;
	for (ancestor = parent_index; ancestor != NONE; ancestor = object_halo2_get(ancestor)->parent_index)
	{
		if (ancestor == child_index)
			return;
	}
	if ((child->object_flags >> _object_halo2_removed_from_world_bit) & 1)
	{
		child->object_flags &= ~(1UL << _object_halo2_removed_from_world_bit);
		if (!((child->object_flags >> _object_halo2_in_clusters_bit) & 1) &&
			objects_halo2_globals.object_globals[OBJECTS_HALO2_STRUCTURE_LOADED_OFFSET])
		{
			object_halo2_add_to_clusters(child_index);
		}
	}
	object_halo2_make_inactive(child_index);
	if ((child->object_flags >> _object_halo2_in_clusters_bit) & 1)
		object_halo2_remove_from_clusters(child_index);
	if (((child->rigid_body_flags >> _object_halo2_physics_active_bit) & 1) &&
		!(OBJECT_HALO2_TYPE_BIT(header->type) & OBJECT_HALO2_TYPE_BIT(_object_halo2_machine)))
	{
		/* K object_physics_remove_from_world (@retail 0xb8840): out of the
		world, the component kept */
		physlib_halo2_object_remove_from_world(child_index);
	}
	matrices = object_halo2_node_matrices_get(parent_index, &count);
	child->parent_index = parent_index;
	child->attached_node_index = (signed char)node_index;
	child->next_sibling_index = parent->first_child_index;
	parent->first_child_index = child_index;
	header->flags |= OBJECT_HALO2_HEADER_HAS_PARENT;
	child->leaf_index = NONE;
	child->cluster_index = NONE;
	child->location_bsp_index = cache_files_halo2_loaded_structure_index();
	/* the world pose relative to the chosen node */
	if (matrices && node_index >= 0 && node_index < count)
	{
		matrix4x3_inverse(&matrices[node_index], &inverse);
		matrix4x3_transform_point(&inverse, &child->position, &position);
		matrix4x3_transform_vector(&inverse, &child->forward, &forward);
		matrix4x3_transform_vector(&inverse, &child->up, &up);
		object_halo2_fix_orientation_vectors(child_index, &forward, &up);
		object_halo2_set_placement(child_index, &position, &forward, &up);
	}
	object_halo2_set_physics_at_rest(child_index, TRUE);
	object_halo2_refresh_nodes(child_index);
	/* an active root's cluster makes it active */
	for (root = child_index; object_halo2_get(root)->parent_index != NONE; root = object_halo2_get(root)->parent_index)
		;
	{
		struct object_halo2_header const *root_header = object_halo2_header_get(root);
		struct main_halo2_current_game *game = main_halo2_current_game();

		if (!(root_header->flags & OBJECT_HALO2_HEADER_ACTIVE) && root_header->cluster_index != NONE && game &&
			objects_halo2_in_clusters(root, game->active_clusters))
		{
			object_halo2_make_active(root);
		}
	}
	object_halo2_wake(parent_index);
	object_halo2_wake(child_index);
}

/* K object_attach_by_markers (object_attachment.cpp @retail 0xb8ee0): the
child moved so its marker (its origin for a name of zero or NONE) lies on
the parent's, then linked to the parent marker's node. A failed link
leaves the child moved, inactive and out of its clusters, as K's. (The
parent's markers are found on the parent itself: K object_get_marker_source
comes with the markers' parent sources) */
void object_halo2_attach_by_markers(
	long parent_index,
	long parent_marker_name,
	long child_index,
	long child_marker_name)
{
	struct object_halo2 *child = object_halo2_get(child_index);
	struct object_marker_halo2 parent_marker, attachment_marker;

	if (!child || !object_halo2_get(parent_index))
		return;
	object_halo2_make_inactive(child_index);
	if ((child->object_flags >> _object_halo2_in_clusters_bit) & 1)
		object_halo2_remove_from_clusters(child_index);
	object_halo2_find_markers(parent_index, parent_marker_name, &parent_marker, 1);
	object_halo2_find_markers(child_index, child_marker_name, &attachment_marker, 1);
	if (child_marker_name != NONE && child_marker_name != 0)
	{
		object_halo2_move_by_marker(child_index, &attachment_marker, &parent_marker.matrix);
	}
	else
	{
		real_matrix4x3 inverse;
		real_point3d position;
		real_vector3d forward, up;

		matrix4x3_inverse(&attachment_marker.node_matrix, &inverse);
		matrix4x3_transform_point(&inverse, &parent_marker.matrix.position, &position);
		matrix4x3_transform_vector(&inverse, &parent_marker.matrix.forward, &forward);
		matrix4x3_transform_vector(&inverse, &parent_marker.matrix.up, &up);
		object_halo2_fix_orientation_vectors(child_index, &forward, &up);
		object_halo2_set_placement(child_index, &position, &forward, &up);
	}
	object_halo2_link_to_parent_node(parent_index, child_index, parent_marker.node_index);
}

/* K object_unlink_from_parent (@retail 0xb9890) */
static void object_halo2_unlink_from_parent(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	struct object_halo2 *object = object_halo2_get(object_index);
	long *link;

	if (!object || object->parent_index == NONE)
		return;
	for (link = &object_halo2_get(object->parent_index)->first_child_index; *link != NONE;
		link = &object_halo2_get(*link)->next_sibling_index)
	{
		if (*link == object_index)
		{
			*link = object->next_sibling_index;
			break;
		}
	}
	object->next_sibling_index = NONE;
	header->flags &= ~OBJECT_HALO2_HEADER_HAS_PARENT;
	object->parent_index = NONE;
	object->attached_node_index = NONE;
}

/* K object_detach_from_parent (object_attachment.cpp @retail 0xb9a90): at
its place in the world (its parent node's matrix times its place), back in
its clusters and physics, with the parent's velocities, active and awake.
(K's axes go through object_set_position_and_axes' callbacks; here they are
normalized) */
void object_halo2_detach(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	struct object_halo2 const *parent;
	real_point3d position;

	real_matrix4x3 const *matrices;
	long count = 0;

	if (!object || object->parent_index == NONE)
		return;
	parent = object_halo2_get(object->parent_index);
	matrices = object_halo2_node_matrices_get(object->parent_index, &count);
	if (matrices && object->attached_node_index >= 0 && object->attached_node_index < count)
	{
		/* K object_place_relative_to_matrix (@retail, object_attachment.cpp):
		the node's matrix times the child's place and axes */
		real_matrix4x3 const *node = &matrices[object->attached_node_index];
		real_vector3d forward, up;

		matrix4x3_transform_point(node, &object->position, &position);
		matrix4x3_transform_vector(node, &object->forward, &forward);
		matrix4x3_transform_vector(node, &object->up, &up);
		normalize3d(&forward);
		normalize3d(&up);
		object->forward = forward;
		object->up = up;
	}
	else
	{
		/* a parent without node matrices: its place and axes (ours) */
		object_halo2_world_position(object->parent_index, &position);
		object->forward = parent->forward;
		object->up = parent->up;
	}
	object->linear_velocity = parent->linear_velocity;
	object->angular_velocity = parent->angular_velocity;
	object_halo2_unlink_from_parent(object_index);
	object->position = position;
	object->rigid_body_flags |= 1U << _object_halo2_physics_active_bit;
	if (objects_halo2_globals.object_globals[OBJECTS_HALO2_STRUCTURE_LOADED_OFFSET])
		object_halo2_add_to_clusters(object_index);
	/* K object_physics_add_to_world, a machine's excepted (K's
	skips_physics_on_detach is not here): a component kept out of the
	world gets its bodies back */
	if (!(OBJECT_HALO2_TYPE_BIT(object_halo2_header_get(object_index)->type) & OBJECT_HALO2_TYPE_BIT(_object_halo2_machine)))
		physlib_halo2_object_add_to_world(object_index);
	object_halo2_make_active(object_index);
	object_halo2_wake(object_index);
	object->object_flags &= ~(1UL << _object_halo2_variant_child_bit);
}

/* K object_request_deletion (object_deletion.cpp @retail 0xb8540): marked
for the end of the tick, its scripts' named values cleared. (The lights,
scenario name, map item, garbage and carrier lists and the network entity
come with them) */
void object_halo2_request_deletion(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);

	if (header)
	{
		header->flags |= OBJECT_HALO2_HEADER_PENDING_DELETION;
		object_halo2_interpolated_values_clear_all(object_index);
	}
}

/* K object_get_world_position (simulation_entity_create.cpp @retail
0xb9dd0): a root's position; an attached object's through its parent's
node (the parent's node matrices; a parent without them gives the root's
position, as before the nodes came) */
void object_halo2_world_position(
	long object_index,
	real_point3d *position)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	real_matrix4x3 const *matrices;
	long count = 0;

	if (!object)
		return;
	if (object->parent_index == NONE)
	{
		*position = object->position;
		return;
	}
	matrices = object_halo2_node_matrices_get(object->parent_index, &count);
	if (matrices && object->attached_node_index >= 0 && object->attached_node_index < count)
	{
		matrix4x3_transform_point(&matrices[object->attached_node_index], &object->position, position);
		return;
	}
	while (object && object->parent_index != NONE)
		object = object_halo2_get(object->parent_index);
	if (object)
		*position = object->position;
}

/* K object_get_root_location (object_queries.cpp @retail 0xba300) */
short object_halo2_root_cluster_index(
	long object_index)
{
	long root_index = NONE;

	while (object_index != NONE)
	{
		root_index = object_index;
		object_index = object_halo2_get(object_index)->parent_index;
	}
	return root_index != NONE ? object_halo2_get(root_index)->cluster_index : NONE;
}

/* K object_free_with_children (object_attachment.cpp @retail 0xb8460):
unlinked and out of the world, its children first, its physics, then the
type's removal and the free. (Widgets, attachments and the type's remove
callbacks come with them) */
static void object_halo2_free_with_children(
	long object_index,
	boolean detach)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	long child;

	if (!object)
		return;
	/* K object_prepare_for_freeing (object_attachment.cpp @retail 0xb83b0)
	tells the AI (the deletion callbacks, game_engine_shared_rules.cpp),
	the object before its children (ours: here, as the marked object is
	freed at the tick's end) */
	ai_halo2_on_object_deleted(object_index);
	if (detach)
	{
		if (object->parent_index != NONE)
			object_halo2_unlink_from_parent(object_index);
		object_halo2_make_inactive(object_index);
		if ((object->object_flags >> _object_halo2_in_clusters_bit) & 1)
			object_halo2_remove_from_clusters(object_index);
	}
	child = object->first_child_index;
	while (child != NONE)
	{
		long next = object_halo2_get(child)->next_sibling_index;

		object_halo2_free_with_children(child, FALSE);
		child = next;
	}
	object = object_halo2_get(object_index);
	if (object->physics_component_index != NONE)
		physlib_halo2_object_detach(object_index);
	object_halo2_dispatch_remove(object_index);
	object_halo2_free(object_index);
}

/* K objects_enter_structure_bsp (@retail 0xb6bb0): root objects still in
the world join the new section's clusters */
void objects_halo2_enter_structure_bsp(
	void)
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	objects_halo2_globals.object_globals[OBJECTS_HALO2_STRUCTURE_LOADED_OFFSET] = 1;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2 *object = object_halo2_get(index);

		if (object && object->parent_index == NONE)
			object_halo2_add_to_clusters(index);
	}
}

/* K objects_leave_structure_bsp (object_attachment.cpp @retail 0xb6c50):
every object inactive and out of the section's clusters */
void objects_halo2_leave_structure_bsp(
	void)
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header *header = object_halo2_header_get(index);
		struct object_halo2 *object = object_halo2_get(index);

		object_halo2_make_inactive(index);
		if ((object->object_flags >> _object_halo2_in_clusters_bit) & 1)
			object_halo2_remove_from_clusters(index);
		header->cluster_index = NONE;
		object->leaf_index = NONE;
		object->cluster_index = NONE;
	}
	objects_halo2_globals.object_globals[OBJECTS_HALO2_STRUCTURE_LOADED_OFFSET] = 0;
}

/* K object_set_physics_at_rest (object_attachment.cpp @retail 0xb9b90):
units, machines, crates and creatures with active physics and a component
leave rest to their bodies; a wake request wakes those bodies (K
physlib_component_rigid_bodies_activate) and the object with its parents.
(The host's note for the simulation comes with the simulation) */
void object_halo2_set_physics_at_rest(
	long object_index,
	boolean at_rest)
{
	struct object_halo2_header const *header = object_halo2_header_get(object_index);
	struct object_halo2 *object = object_halo2_get(object_index);
	unsigned long const with_bodies = (1UL << _object_halo2_biped) | (1UL << _object_halo2_vehicle) |
		(1UL << _object_halo2_machine) | (1UL << _object_halo2_crate) | (1UL << _object_halo2_creature);

	if (((1UL << header->type) & with_bodies) && ((object->rigid_body_flags >> _object_halo2_physics_active_bit) & 1) &&
		object->physics_component_index != NONE)
	{
		if (!at_rest)
			physlib_halo2_component_rigid_bodies_activate(object->physics_component_index);
	}
	else if (at_rest)
	{
		object->rigid_body_flags |= 1U << _object_halo2_physics_at_rest_bit;
	}
	if (!at_rest)
	{
		object->rigid_body_flags &= ~(1U << _object_halo2_physics_at_rest_bit);
		object_halo2_wake(object_index);
	}
}

/* K object_apply_impulse (object_transforms.cpp @retail 0xb7880): the push
to the bodies of the object's root (K physlib_object_apply_impulse); a hit
on the main body takes its owner off rest, wakes it and its parents, asks
for its late update and keeps both velocities */
void object_halo2_apply_impulse(
	long object_index,
	long node_index,
	real_point3d const *point,
	real_vector3d const *velocity_change,
	real_vector3d const *spin)
{
	long owner_index = NONE;
	real_vector3d linear, angular;

	if (physlib_halo2_object_apply_impulse(object_index, node_index, point, velocity_change, spin, &owner_index,
		&linear, &angular))
	{
		struct object_halo2 *owner = object_halo2_get(owner_index);

		if (!owner)
			return;
		owner->rigid_body_flags &= ~(1u << _object_halo2_physics_at_rest_bit);
		object_halo2_wake(owner_index);
		object_halo2_request_late_update(owner_index);
		owner->linear_velocity = linear;
		owner->angular_velocity = angular;
	}
}

/* K object_request_late_update (object_memory_and_update.cpp @retail
0xbba20): the root (the topmost parent, or the object) woken and, if
active, given the update after physics, which reaches its children. (K's
walk that wakes attached units comes with them) */
void object_halo2_request_late_update(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);

	if (!header)
		return;
	if (header->flags & OBJECT_HALO2_HEADER_HAS_PARENT)
	{
		while (object_halo2_get(object_index)->parent_index != NONE)
			object_index = object_halo2_get(object_index)->parent_index;
		header = object_halo2_header_get(object_index);
	}
	if (header->flags & OBJECT_HALO2_HEADER_ACTIVE)
	{
		object_halo2_wake(object_index);
		header->flags |= OBJECT_HALO2_HEADER_LATE_UPDATE;
	}
}

/* K object_wake_with_parents (simulation_entity_create.cpp) */
void object_halo2_wake(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);

	if (!header || (header->flags & OBJECT_HALO2_HEADER_AWAKE))
		return;
	while (object_index != NONE && (header = object_halo2_header_get(object_index)) != NULL)
	{
		header->flags |= OBJECT_HALO2_HEADER_AWAKE;
		object_index = object_halo2_get(object_index)->parent_index;
	}
}

/* K object_tick_before_physics (object_memory_and_update.cpp @retail
0xbc470), the parts that exist: the late update dropped, the animation's
blend counters, the type's update (K object_dispatch_update, with the
types), the children, the awake ticks and the sleep. (Smoothing, timers and
tints come with their systems; the seam adds gravity in its step) */
static boolean object_halo2_tick_before_physics(
	long object_index)
{
	struct object_halo2_header *header = object_halo2_header_get(object_index);
	struct object_halo2 *object;
	boolean keep_awake = FALSE;
	long child;

	if (!(header->flags & OBJECT_HALO2_HEADER_AWAKE))
		return FALSE;
	object = object_halo2_get(object_index);
	header->flags &= ~OBJECT_HALO2_HEADER_LATE_UPDATE;
	/* the blends advance only with an animation graph */
	{
		struct animation_state_halo2 *state = animation_state_halo2_get(object_index);

		if (state && state->graph_tag_index != NONE)
			keep_awake = animation_state_halo2_blend_counters_update(state);
	}
	keep_awake |= object_halo2_dispatch_update(object_index);
	for (child = object->first_child_index; child != NONE; child = object_halo2_get(child)->next_sibling_index)
		keep_awake |= object_halo2_tick_before_physics(child);
	object = object_halo2_get(object_index);
	if (object->awake_ticks > 0)
	{
		object->awake_ticks--;
		keep_awake = TRUE;
	}
	else if (!keep_awake && !(header->flags & OBJECT_HALO2_HEADER_LATE_UPDATE))
	{
		header->flags &= ~OBJECT_HALO2_HEADER_AWAKE;
	}
	return keep_awake;
}

/* K objects_run_tick_updates (object_lifecycle.cpp @retail 0xb6f10): active,
awake objects not deferred. (The carrier list's pass comes with it) */
void objects_halo2_run_tick_updates(
	void)
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	objects_halo2_globals.object_globals[3] = 1;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);

		if ((header->flags & OBJECT_HALO2_HEADER_ACTIVE) && (header->flags & OBJECT_HALO2_HEADER_AWAKE) &&
			!(header->flags & OBJECT_HALO2_HEADER_DEFERRED))
		{
			object_halo2_tick_before_physics(index);
		}
	}
	objects_halo2_globals.object_globals[3] = 0;
}

/* K object_update_after_physics (object_memory_and_update.cpp @retail
0xbc820), the parts that exist: the motion from the bodies, the nodes, the
bounds, then the children */
static void object_halo2_update_after_physics(
	long object_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);
	long child;

	if (object->physics_component_index != NONE)
		physlib_halo2_copy_physics_motion(object_index);
	/* the nodes from the pose; a machine's come from its bodies (K), not here yet */
	if (!(OBJECT_HALO2_TYPE_BIT(object_halo2_header_get(object_index)->type) & OBJECT_HALO2_TYPE_BIT(_object_halo2_machine)))
		object_halo2_nodes_build_from_pose(object_index);
	/* K: the bounds (which can renew the clusters; the attached lights'
	relink comes with them) */
	object_halo2_update_bounding_sphere(object_index);
	object = object_halo2_get(object_index);
	for (child = object->first_child_index; child != NONE; child = object_halo2_get(child)->next_sibling_index)
		object_halo2_update_after_physics(child);
	/* K: after the children, the types adjust the built matrices */
	object_halo2_adjust_node_matrices(object_index);
}

/* K objects_update_after_physics (object_lifecycle.cpp) */
void objects_halo2_update_after_physics(
	void)
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	objects_halo2_globals.object_globals[3] = 1;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);

		if ((header->flags & OBJECT_HALO2_HEADER_LATE_UPDATE) && !(header->flags & OBJECT_HALO2_HEADER_DEFERRED))
			object_halo2_update_after_physics(index);
	}
	weapons_halo2_fire_pending_shots();
	objects_halo2_globals.object_globals[3] = 0;
}

/* K objects_finish_tick (@retail 0xb7150): the deferred objects' first
updates, the pending shots, the objects marked for deletion freed. (The
garbage collection comes with it) */
void objects_halo2_finish_tick(
	void)
{
	long index;

	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	objects_halo2_globals.object_globals[3] = 1;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header *header = object_halo2_header_get(index);

		if ((header->flags & OBJECT_HALO2_HEADER_DEFERRED) && (header->flags & OBJECT_HALO2_HEADER_ACTIVE) &&
			(header->flags & OBJECT_HALO2_HEADER_AWAKE) && !(header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION))
		{
			header->flags &= ~OBJECT_HALO2_HEADER_DEFERRED;
			object_halo2_tick_before_physics(index);
			if (header->flags & OBJECT_HALO2_HEADER_LATE_UPDATE)
				object_halo2_update_after_physics(index);
		}
	}
	/* the pending shots fire while the objects marked for deletion still
	exist; then those are freed with their children */
	weapons_halo2_fire_pending_shots();
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header const *header = object_halo2_header_get(index);

		if (header->flags & OBJECT_HALO2_HEADER_PENDING_DELETION)
			object_halo2_free_with_children(index, TRUE);
	}
	objects_halo2_globals.object_globals[3] = 0;
}

/* K objects_update_active_clusters (@retail 0xb6df0). (Deletion on
deactivation and the physics islands' cluster marks come with those
systems) */
void objects_halo2_update_active_clusters(
	unsigned long const *old_mask,
	unsigned long const *new_mask,
	long cluster_count)
{
	long index;

	(void)old_mask;
	(void)cluster_count;
	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	for (index = data_halo2_next_index(objects_halo2_globals.headers, NONE); index != NONE;
		index = data_halo2_next_index(objects_halo2_globals.headers, index))
	{
		struct object_halo2_header *header = object_halo2_header_get(index);
		struct object_halo2 *object = object_halo2_get(index);
		boolean active;

		if (!(header->flags & OBJECT_HALO2_HEADER_IN_CLUSTERS))
			continue;
		active = objects_halo2_in_clusters(index, new_mask);
		if ((header->flags & OBJECT_HALO2_HEADER_ACTIVE) && !active &&
			!((object->object_flags >> _object_halo2_always_active_bit) & 1))
		{
			object_halo2_make_inactive(index);
		}
		else if (!(header->flags & OBJECT_HALO2_HEADER_ACTIVE) && active)
		{
			object_halo2_make_active(index);
		}
	}
}

/* K object_claim_scenario_name (object_memory_and_update.cpp) */
void object_halo2_claim_scenario_name(
	long object_index,
	short name_index)
{
	struct object_halo2 *object = object_halo2_get(object_index);

	if (!object || name_index < 0 || name_index >= OBJECTS_HALO2_SCENARIO_NAME_COUNT)
		return;
	if (objects_halo2_globals.indices_by_name[name_index] == NONE)
	{
		objects_halo2_globals.indices_by_name[name_index] = object_index;
		object->name_index = name_index;
	}
}

void objects_halo2_count_by_type(
	long counts[OBJECT_HALO2_TYPE_COUNT])
{
	struct data_halo2_iterator iterator;
	struct object_halo2_header *header;

	memset(counts, 0, OBJECT_HALO2_TYPE_COUNT * sizeof(*counts));
	if (!objects_halo2_globals.headers || !objects_halo2_globals.headers->valid)
		return;
	data_halo2_iterator_new(&iterator, objects_halo2_globals.headers);
	while ((header = data_halo2_iterator_next(&iterator)) != NULL)
	{
		if (header->type < OBJECT_HALO2_TYPE_COUNT)
			counts[header->type]++;
	}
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
	device_groups_halo2_create_from_scenario();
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
@retail 0x106500), the lights and their links invalid, every object freed, then the objects' array and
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
	if (globals->headers->valid)
	{
		long index;

		for (index = data_halo2_next_index(globals->headers, NONE); index != NONE;
			index = data_halo2_next_index(globals->headers, index))
		{
			physlib_halo2_object_detach(index);
			object_halo2_free(index);
		}
	}
	globals->headers->valid = FALSE;
	objects_halo2_partition_invalidate(&globals->colliding_partition);
	objects_halo2_partition_invalidate(&globals->noncolliding_partition);
}

#endif
