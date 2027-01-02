/*
OBJECT_LIGHTING_HALO2.C

Halo 2's objects' light (halo2_render.h): rays from an object's center
find the level surface below it, the light baked into that surface is
sampled (its lightmap page and palette, or an instance's vertex colors),
with the surface's own color from its material's bitmap and the baked
light's direction, and the sample becomes the object's lighting record by
the lighting tag's entry for its kind (or Bungie's fixed numbers).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/object_lighting_cache.cpp (object_lighting_for_drawing
@retail 0x3db00), K/src/rendering/object_lighting_update.cpp
(object_render_state_update_lighting @retail 0x3dfe0: the first sample
taken at once), K/src/rendering/object_surface_lighting.cpp
(object_lighting_sample_environment @retail 0xd1850,
surface_lighting_trace_rays @retail 0xd2a50,
surface_lighting_sample_triangle @retail 0xd1e10,
lightmap_load_vertex_color_stream @retail 0xd35a0,
lightmap_get_triangle_mesh @retail 0xd1d70, lightmap_interpolate_uv
@retail 0xd2bf0, surface_interpolate_base_uv @retail 0xd2dc0,
surface_interpolate_light_direction @retail 0xd31c0,
lightmap_interpolate_vertex_color @retail 0xd3630, lightmap_sample_bitmap
@retail 0xd2f90, surface_sample_base_texture @retail 0xd30d0,
object_lighting_apply_parameters @retail 0xd37f0,
object_lighting_build_record @retail 0xd4080),
K/src/rendering/structures.cpp (lightmap_trace_triangle @retail 0x14af40,
structure_get_lightmap_triangle @retail 0x14ac60),
K/src/rendering/geometry_materials.cpp (geometry_part_skips_lightmap
@retail 0x13d9f0, geometry_material_get_bitmap @retail 0x13da30),
K/src/rendering/texture_creation.cpp (lightmap_palette_get_color @retail
0x15cd0), K/src/maps/resource_requests.cpp (geometry_part_list_find_index
@retail 0x16e1b0), K/src/maps/tag_function.cpp
(tag_function_evaluate_fraction @retail 0x13b390,
tag_function_scale_to_bounds @retail 0x13bb40),
K/src/base/math/quaternion_and_segment_math.cpp (point_is_on_triangle
@retail 0x11e800), K/src/effects/flexible_surface.cpp
(vector3f_limit_steepness @retail 0x117c80),
K/src/base/math/random_numbers.cpp (vector3d_apply_axis_rotation),
K/src/base/math/color_packing.cpp, color_conversion.cpp (pack_color3f,
unpack_color3f).

Not yet Kirk's:
- the rays meet the level and its instances only: objects with lightmap
  models (K render_model_get_lightmap_triangle, light transfer) aren't hit
  yet, and a flying object's sky sample (K object_lighting_sample_sky)
  isn't taken;
- the scripted light and the structure's baked records (K
  baked_lighting_entries; Lockout has none);
- the bounds center: until the objects set it (K
  object_update_bounding_sphere), the object's own matrix places the
  definition's offset;
- the drawing cache: each object's record is kept from its first sample
  (K samples again as it moves, and blends);
- the tag functions' transition and periodic curves (K curve_tables.cpp);
  an entry using one is logged and gives 0.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "tag_files/tag_groups.h"
#include "cache/cache_files_halo2.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include "objects/objects_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "../mcc/halo2_mcc.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

#define OBJECT_LIGHTING_HALO2_SKY_GRAY 0xFF555555UL /* K k_light_sample_sky_gray */
#define OBJECT_LIGHTING_HALO2_UNLIT_GRAY 0xFF404040UL /* K k_light_sample_unlit_gray */
#define OBJECT_LIGHTING_HALO2_START_FRACTION 0.001f /* K k_light_sample_start_fraction */
#define OBJECT_LIGHTING_HALO2_UV_BOUND 1000.0f /* K k_light_sample_uv_bound */
#define OBJECT_LIGHTING_HALO2_SHADOW_Z_LIMIT -0.75f /* K k_object_shadow_z_limit_before_normalization */
#define OBJECT_LIGHTING_HALO2_TAG_AMBIENT_SCALE 1.4f /* K k_object_tag_ambient_scale */
#define OBJECT_LIGHTING_HALO2_AMBIENT_LOSS_BASE 0.6f
#define OBJECT_LIGHTING_HALO2_AMBIENT_LOSS_CHANGE 0.1f
#define OBJECT_LIGHTING_HALO2_DARK_RESPONSE 0.7f
#define OBJECT_LIGHTING_HALO2_BRIGHT_RESPONSE 1.18f
#define OBJECT_LIGHTING_HALO2_DEFAULT_RESPONSE 0.75f
#define OBJECT_LIGHTING_HALO2_DIRECTIONAL_BASE 0.4f
#define OBJECT_LIGHTING_HALO2_DIRECTIONAL_CHANGE 0.05f
#define OBJECT_LIGHTING_HALO2_SECONDARY_SURFACE_LOWER 0.25f
#define OBJECT_LIGHTING_HALO2_SECONDARY_SURFACE_UPPER 0.75f
#define OBJECT_LIGHTING_HALO2_MINIMUM_LENGTH 0.0001f /* K k_minimum_normalizable_length */
#define OBJECT_LIGHTING_HALO2_EPSILON 0.0001f /* K k_real_epsilon */
#define OBJECT_LIGHTING_HALO2_TRACE_STEP 0.02f /* K k_lightmap_trace_step */
#define OBJECT_LIGHTING_HALO2_DEGREES 0.017453292f
#define OBJECT_LIGHTING_HALO2_FUNCTION_EPSILON 0.0001f /* K k_function_epsilon */

enum
{
	/* K k_light_sample_*_flag */
	OBJECT_LIGHTING_HALO2_SEVERAL_RAYS_FLAG = 1,
	OBJECT_LIGHTING_HALO2_WAITS_FOR_BITMAPS_FLAG = 2,
	/* K e_light_sample_result */
	_light_sample_halo2_taken = 0,
	_light_sample_halo2_not_loaded,
	_light_sample_halo2_without_surface,
	_light_sample_halo2_from_small_bitmap,
	/* K _object_takes_several_light_samples_bit, _object_definition_takes_several_light_samples_bit */
	OBJECT_LIGHTING_HALO2_OBJECT_SEVERAL_SAMPLES_BIT = 13,
	OBJECT_LIGHTING_HALO2_DEFINITION_SEVERAL_SAMPLES_BIT = 1,
	/* K k_lightmap_trace_limit */
	OBJECT_LIGHTING_HALO2_TRACE_LIMIT = 3,
	/* K k_first_baked_stream, k_base_texture_coordinate_stream */
	OBJECT_LIGHTING_HALO2_FIRST_BAKED_STREAM = 3,
	OBJECT_LIGHTING_HALO2_BASE_STREAM = 1,
	/* K e_vertex_layout (vertex_inputs.h) */
	_vertex_layout_halo2_texture_coordinates = 24,
	_vertex_layout_halo2_lightmap_coordinates = 30,
	_vertex_layout_halo2_packed_lightmap_coordinates = 31,
	_vertex_layout_halo2_packed_color = 47,
	_vertex_layout_halo2_packed_normal = 48,
	/* (ours) MCC's layouts for the same streams (shaders_halo2.c's
	shaders_mcc_halo2_layout): real2 texcoords, real2 lightmap texcoords,
	real3 baked light directions; MCC has no packed forms */
	OBJECT_LIGHTING_HALO2_MCC_TEXTURE_COORDINATES = 23,
	OBJECT_LIGHTING_HALO2_MCC_LIGHTMAP_COORDINATES = 29,
	OBJECT_LIGHTING_HALO2_MCC_LIGHT_DIRECTION = 47,
	/* K s_structure_bsp_tag */
	STRUCTURE_LIGHTING_HALO2_CHECKSUM_OFFSET = 0x8,
	STRUCTURE_LIGHTING_HALO2_LEAF_COUNT_OFFSET = 0x2C,
	STRUCTURE_LIGHTING_HALO2_LEAVES_OFFSET = 0x30,
	STRUCTURE_LIGHTING_HALO2_TRIANGLE_REFERENCES_OFFSET = 0x50,
	STRUCTURE_LIGHTING_HALO2_COLLISION_BSP_OFFSET = 0x18,
	STRUCTURE_LIGHTING_HALO2_INSTANCE_DEFINITION_SIZE = 0xC8,
	STRUCTURE_LIGHTING_HALO2_INSTANCE_SIZE = 0x58,
	/* K e_object_kind */
	_object_kind_halo2_biped = 0,
	_object_kind_halo2_vehicle = 1,
	_object_kind_halo2_weapon = 2,
	/* K tag_function_data.h */
	_function_halo2_identity = 0,
	_function_halo2_constant,
	_function_halo2_transition,
	_function_halo2_periodic,
	_function_halo2_linear,
	_function_halo2_linear_key,
	_function_halo2_multi_linear_key,
	_function_halo2_spline,
	_function_halo2_multi_spline,
	_function_halo2_exponent,
	_function_halo2_spline_with_input_power,
	FUNCTION_HALO2_TWO_RANGES_FLAG = 1,
	FUNCTION_HALO2_OUTPUT_KIND_MASK = 0xF0,
	/* (ours) the objects the record cache covers, by their absolute index */
	OBJECT_LIGHTING_HALO2_CACHE_SIZE = 2048,
	/* HALO_H2_ENGINE_DEBUG: each object's sample and record in the log */
	OBJECT_LIGHTING_HALO2_DEBUG = 8192,
};

/* ---------- structures */

/* K s_light_sample (object_drawing_state.h) */
struct light_sample_halo2
{
	real_vector3d direction;
	unsigned long surface_color;
	unsigned long light_color;
};

/* K s_structure_lightmap_triangle (structures.h) */
struct lightmap_triangle_halo2
{
	long cluster_index;
	long instance_index;
	long object_index;
	long part_index;
	long first_index;
	long triangle_index;
	real u;
	real v;
};

/* K s_structure_leaf, s_structure_triangle_reference (structure_geometry.h) */
struct structure_leaf_halo2
{
	short cluster_index;
	short triangle_count;
	long first_triangle;
};

struct structure_triangle_reference_halo2
{
	unsigned short first_index;
	unsigned short triangle_index;
	long node_index;
};

/* K s_tag_data, and the function header it points to (tag_function_data.h) */
struct tag_data_halo2
{
	long size;
	XPTR(unsigned char) address;
};

struct function_header_halo2
{
	unsigned char type;
	unsigned char flags;
	unsigned char curve_types[2];
	real minimum;
	real maximum;
	unsigned char colors_rest[8];
};

/* K s_lighting_parameters (object_surface_lighting.cpp) */
struct lighting_parameters_halo2
{
	unsigned long flags;
	real bias;
	real primary_lower[3];
	real primary_upper[3];
	real primary_steepness_limit;
	struct tag_data_halo2 primary_scale;
	real secondary_light_lower[3];
	real secondary_light_upper[3];
	real secondary_surface_lower[3];
	real secondary_surface_upper[3];
	real secondary_turn;
	struct tag_data_halo2 secondary_scale;
	real ambient_lower[3];
	real ambient_upper[3];
	struct tag_data_halo2 ambient_scale;
	struct tag_data_halo2 shadow_intensity_curve;
};
HALO2_CHECK_SIZE(struct lighting_parameters_halo2, 0x90);

/* ---------- globals */

static struct
{
	/* (ours) each object's record from its first sample, by absolute index */
	struct shader_lighting_halo2 records[OBJECT_LIGHTING_HALO2_CACHE_SIZE];
	long record_unique_ids[OBJECT_LIGHTING_HALO2_CACHE_SIZE];
	unsigned char has_record[OBJECT_LIGHTING_HALO2_CACHE_SIZE];
	long logged;
	long samples_taken;
	long samples_failed;
} object_lighting_halo2_globals;

/* K g_object_lighting_steepness_limit, g_object_lighting_fill_turn_degrees */
static real const object_lighting_halo2_steepness_limit = 15.0f;
static real const object_lighting_halo2_fill_turn_degrees = 5.0f;

/* K g_surface_lighting_ray_table, g_surface_lighting_default_ray */
static real_vector3d const object_lighting_halo2_rays[5] =
{
	{ -10.0f, 0.0f, 0.0f }, { 10.0f, 0.0f, 0.0f }, { 0.0f, -10.0f, 0.0f }, { 0.0f, 10.0f, 0.0f }, { 0.0f, 0.0f, -40.0f }
};
static real_vector3d const object_lighting_halo2_default_ray = { 0.0f, 0.0f, -10.0f };

/* ---------- private code: math */

static real object_lighting_halo2_pin(
	real value,
	real minimum,
	real maximum)
{
	return value < minimum ? minimum : value > maximum ? maximum : value;
}

static real object_lighting_halo2_length(
	real_vector3d const *vector)
{
	return (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);
}

/* K vector3f_normalize_get_length: the length, 0 (unchanged) if too short */
static real object_lighting_halo2_normalize(
	real_vector3d *vector)
{
	real length = object_lighting_halo2_length(vector);

	if (fabs(length) < OBJECT_LIGHTING_HALO2_MINIMUM_LENGTH)
		return 0.0f;
	vector->i /= length;
	vector->j /= length;
	vector->k /= length;
	return length;
}

/* K unpack_color3f: r g b of a packed color */
static void object_lighting_halo2_unpack(
	unsigned long pixel,
	real *color)
{
	color[0] = (real)((pixel >> 16) & 0xFF) / 255.0f;
	color[1] = (real)((pixel >> 8) & 0xFF) / 255.0f;
	color[2] = (real)(pixel & 0xFF) / 255.0f;
}

/* K pack_color3f: each channel times 255, rounded, its low 8 bits, no alpha */
static unsigned long object_lighting_halo2_pack(
	real const *color)
{
	unsigned long r = (unsigned long)lrintf(color[0] * 255.0f) & 0xFF;
	unsigned long g = (unsigned long)lrintf(color[1] * 255.0f) & 0xFF;
	unsigned long b = (unsigned long)lrintf(color[2] * 255.0f) & 0xFF;

	return (r << 16) | (g << 8) | b;
}

static void object_lighting_halo2_pin_color(
	real *color)
{
	long i;

	for (i = 0; i < 3; i++)
		color[i] = object_lighting_halo2_pin(color[i], 0.0f, 1.0f);
}

/* K vector3f_limit_steepness (@retail 0x117c80) */
static void object_lighting_halo2_limit_steepness(
	real_vector3d const *input,
	real_vector3d *output,
	real angle)
{
	real limit = (real)cos(angle);
	real horizontal_length;
	real horizontal;

	*output = *input;
	if ((real)fabs(input->k) > limit)
		output->k = input->k < 0.0f ? -limit : limit;
	horizontal_length = (real)sqrt(output->i * output->i + output->j * output->j);
	if ((fabs(output->i) < 0.01f && fabs(output->j) < 0.01f) || fabs(horizontal_length) < 0.0001f)
	{
		output->i = 1.0f;
		output->j = 0.0f;
	}
	else
	{
		output->i /= horizontal_length;
		output->j /= horizontal_length;
	}
	horizontal_length = (real)sqrt(output->i * output->i + output->j * output->j);
	if (!(fabs(horizontal_length) < 0.0001f))
	{
		output->i /= horizontal_length;
		output->j /= horizontal_length;
	}
	horizontal = (real)sqrt(1.0f - output->k * output->k);
	output->i *= horizontal;
	output->j *= horizontal;
}

/* K vector3d_apply_axis_rotation about the up axis */
static void object_lighting_halo2_turn_about_up(
	real *direction,
	real sine,
	real cosine)
{
	real dot = direction[2];
	real projection = dot * (1.0f - cosine);
	real cross_i = direction[1];
	real cross_j = -direction[0];
	real i = direction[0] * cosine - cross_i * sine;
	real j = direction[1] * cosine - cross_j * sine;
	real k = direction[2] * cosine + projection - 0.0f * sine;

	direction[0] = i;
	direction[1] = j;
	direction[2] = k;
}

/* ---------- private code: tag functions */

/* K tag_function_evaluate_fraction (@retail 0x13b390): the curves Bungie's
lighting tag can use; transition and periodic curves aren't read yet */
static real object_lighting_halo2_function_fraction(
	struct tag_data_halo2 const *function,
	real input,
	real range)
{
	struct function_header_halo2 const *header;
	real const *parameters;
	real result = 0.0f;
	boolean two = FALSE;

	if (!function->address || function->size <= 0)
		return 0.0f;
	header = xbox_pointer(function->address);
	parameters = (real const *)(header + 1);
	two = (header->flags & FUNCTION_HALO2_TWO_RANGES_FLAG) != 0;
	switch (header->type)
	{
	case _function_halo2_identity:
		result = input;
		break;
	case _function_halo2_constant:
		result = two ? range : 0.0f;
		break;
	case _function_halo2_linear:
		result = parameters[4] * input + parameters[5];
		if (two)
			result = (1.0f - range) * result + range * (parameters[6 + 4] * input + parameters[6 + 5]);
		break;
	case _function_halo2_linear_key:
	{
		long pass;
		real ranges[2] = { 0.0f, 0.0f };

		for (pass = 0; pass < (two ? 2 : 1); pass++)
		{
			real const *p = parameters + pass * 20;
			/* K s_function_linear_keys: points[4], starts[4], inverse_lengths[4], heights[4] */
			real a = object_lighting_halo2_pin((input - p[8 + 1]) * p[12 + 1], 0.0f, 1.0f);
			real b = object_lighting_halo2_pin((input - p[8 + 2]) * p[12 + 2], 0.0f, 1.0f);
			real c = object_lighting_halo2_pin((input - p[8 + 3]) * p[12 + 3], 0.0f, 1.0f);

			ranges[pass] = p[16 + 3] * c + p[16 + 2] * b + p[16 + 1] * a + p[16 + 0];
		}
		result = two ? (1.0f - range) * ranges[0] + range * ranges[1] : ranges[0];
		break;
	}
	case _function_halo2_exponent:
	{
		long pass;
		real ranges[2] = { 0.0f, 0.0f };

		for (pass = 0; pass < (two ? 2 : 1); pass++)
		{
			real const *p = parameters + pass * 3;
			real exponent = p[2];

			ranges[pass] = fabs(exponent) < OBJECT_LIGHTING_HALO2_FUNCTION_EPSILON ||
				(exponent < 0.0f && fabs(input) < OBJECT_LIGHTING_HALO2_FUNCTION_EPSILON) ?
				1.0f : (real)((p[1] - p[0]) * pow(input, exponent) + p[0]);
		}
		result = two ? (1.0f - range) * ranges[0] + range * ranges[1] : ranges[0];
		break;
	}
	case _function_halo2_spline:
	case _function_halo2_spline_with_input_power:
	{
		long pass;
		real ranges[2] = { 0.0f, 0.0f };
		real t = input;

		for (pass = 0; pass < (two ? 2 : 1); pass++)
		{
			real const *p = parameters + pass * 12;
			real const *coefficients = p + 8;
			real t2;
			real t3;

			if (header->type == _function_halo2_spline_with_input_power)
			{
				/* the input to the power of the first and last segments' lengths' ratio */
				real end = (p[4] - p[6]) * (p[4] - p[6]) + (p[5] - p[7]) * (p[5] - p[7]);

				if (end > OBJECT_LIGHTING_HALO2_FUNCTION_EPSILON)
				{
					real start = (p[0] - p[2]) * (p[0] - p[2]) + (p[1] - p[3]) * (p[1] - p[3]);

					if (fabs(start) < OBJECT_LIGHTING_HALO2_FUNCTION_EPSILON)
						t = 1.0f;
					else if (!(fabs(start - end) < OBJECT_LIGHTING_HALO2_FUNCTION_EPSILON))
						t = object_lighting_halo2_pin((real)pow(input, sqrt(start / end)), 0.0f, 1.0f);
				}
			}
			t2 = t * t;
			t3 = t2 * t;
			ranges[pass] = coefficients[1] * t2 + coefficients[2] * t + coefficients[0] * t3 + coefficients[3];
		}
		result = two ? (1.0f - range) * ranges[0] + range * ranges[1] : ranges[0];
		break;
	}
	default:
		if (object_lighting_halo2_globals.logged++ < 40)
			platform_log("halo2 render: object light: a function of type %d isn't read yet", (int)header->type);
		result = 0.0f;
		break;
	}
	return object_lighting_halo2_pin(result, 0.0f, 1.0f);
}

/* K lighting_function: the fraction (the second range where there is
one), scaled to the function's bounds (K tag_function_scale_to_bounds) */
static real object_lighting_halo2_function(
	struct tag_data_halo2 const *function,
	real input)
{
	struct function_header_halo2 const *header;
	real fraction = object_lighting_halo2_function_fraction(function, input, 1.0f);

	if (!function->address || function->size <= 0)
		return 0.0f;
	header = xbox_pointer(function->address);
	if (!(header->flags & FUNCTION_HALO2_OUTPUT_KIND_MASK))
		return (header->maximum - header->minimum) * object_lighting_halo2_pin(fraction, 0.0f, 1.0f) + header->minimum;
	return fraction;
}

/* ---------- private code: the level's surfaces */

static unsigned char const *object_lighting_halo2_structure(
	void)
{
	return cache_files_halo2_structure_bsp_data();
}

/* K structure_lightmap_available: the lightmap with a bitmap and the
loaded structure's checksum */
static struct level_lightmap_halo2 const *object_lighting_halo2_lightmap(
	void)
{
	struct lightmap_tag_halo2 const *tag = cache_files_halo2_structure_lightmap_data();
	unsigned char const *structure = object_lighting_halo2_structure();
	struct level_lightmap_halo2 const *lighting;

	if (!tag || tag->count <= 0 || !tag->lighting || !structure)
		return NULL;
	lighting = xbox_pointer(tag->lighting);
	if (lighting->bitmap_tag_index == NONE ||
		lighting->checksum != *(long const *)(structure + STRUCTURE_LIGHTING_HALO2_CHECKSUM_OFFSET))
	{
		return NULL;
	}
	return lighting;
}

static struct structure_bsp_render_halo2 const *object_lighting_halo2_render_structure(
	void)
{
	return (struct structure_bsp_render_halo2 const *)object_lighting_halo2_structure();
}

/* the instance's definition (NULL: none) */
static unsigned char const *object_lighting_halo2_instance(
	long instance_index,
	unsigned char const **definition)
{
	struct structure_bsp_render_halo2 const *structure = object_lighting_halo2_render_structure();
	unsigned char const *instance;
	short definition_index;

	*definition = NULL;
	if (!structure || instance_index < 0 || instance_index >= structure->instances.count || !structure->instances.address)
		return NULL;
	instance = (unsigned char const *)xbox_pointer(structure->instances.address) + instance_index * STRUCTURE_LIGHTING_HALO2_INSTANCE_SIZE;
	definition_index = *(short const *)(instance + 0x34);
	if (definition_index < 0 || definition_index >= structure->instance_definitions.count || !structure->instance_definitions.address)
		return NULL;
	*definition = (unsigned char const *)xbox_pointer(structure->instance_definitions.address) +
		definition_index * STRUCTURE_LIGHTING_HALO2_INSTANCE_DEFINITION_SIZE;
	return instance;
}

/* K lightmap_get_triangle_mesh (@retail 0xd1d70): the cluster's or
instance's geometry, read if needed */
static struct draw_geometry_halo2 const *object_lighting_halo2_triangle_mesh(
	struct lightmap_triangle_halo2 const *triangle)
{
	struct structure_bsp_render_halo2 const *structure = object_lighting_halo2_render_structure();
	struct structure_section_halo2 *section = NULL;

	if (!structure || triangle->object_index != NONE)
		return NULL;
	if (triangle->instance_index != NONE)
	{
		unsigned char const *definition;

		if (!object_lighting_halo2_instance(triangle->instance_index, &definition) || !definition)
			return NULL;
		section = (struct structure_section_halo2 *)definition;
	}
	else
	{
		if (triangle->cluster_index < 0 || triangle->cluster_index >= structure->clusters.count || !structure->clusters.address)
			return NULL;
		section = &((struct level_cluster_halo2 *)xbox_pointer(structure->clusters.address))[triangle->cluster_index].section;
	}
	if (!geometry_cache_halo2_block_acquire(&section->block) || !section->geometry)
		return NULL;
	return xbox_pointer(section->geometry);
}

static struct geometry_stream_halo2 const *object_lighting_halo2_stream(
	struct draw_geometry_halo2 const *geometry,
	long index)
{
	return (struct geometry_stream_halo2 const *)xbox_pointer(geometry->streams) + index;
}

/* the triangle's three corners (K s_triangle over the section's indices) */
static void object_lighting_halo2_corners(
	struct draw_geometry_halo2 const *geometry,
	long triangle_index,
	long *corners)
{
	unsigned short const *indices = (unsigned short const *)xbox_pointer(geometry->indices) + triangle_index * 3;

	corners[0] = indices[0];
	corners[1] = indices[1];
	corners[2] = indices[2];
}

static real object_lighting_halo2_dequantize16(
	short value)
{
	return ((real)value * 2.0f + 1.0f) * (1.0f / 65535.0f);
}

/* K lightmap_interpolate_uv (@retail 0xd2bf0) */
static void object_lighting_halo2_lightmap_uv(
	struct draw_geometry_halo2 const *geometry,
	long triangle_index,
	real u,
	real v,
	real *out_u,
	real *out_v)
{
	long i = OBJECT_LIGHTING_HALO2_FIRST_BAKED_STREAM;
	struct geometry_stream_halo2 const *found = NULL;
	boolean packed = FALSE;
	long corners[3];
	real a[2], b[2], c[2];
	boolean mcc = halo2_mcc_loaded();

	if (geometry->stream_count <= i)
		return;
	do
	{
		found = object_lighting_halo2_stream(geometry, i);
		if (found->format == (mcc ? OBJECT_LIGHTING_HALO2_MCC_LIGHTMAP_COORDINATES : _vertex_layout_halo2_lightmap_coordinates))
			break;
		if (!mcc && found->format == _vertex_layout_halo2_packed_lightmap_coordinates)
		{
			packed = TRUE;
			break;
		}
		i++;
	}
	while (i < geometry->stream_count);
	object_lighting_halo2_corners(geometry, triangle_index, corners);
	if (!packed)
	{
		real const *data = xbox_pointer(found->data);

		a[0] = data[corners[0] * 2], a[1] = data[corners[0] * 2 + 1];
		b[0] = data[corners[1] * 2], b[1] = data[corners[1] * 2 + 1];
		c[0] = data[corners[2] * 2], c[1] = data[corners[2] * 2 + 1];
	}
	else
	{
		short const *data = xbox_pointer(found->data);

		a[0] = object_lighting_halo2_dequantize16(data[corners[0] * 2]), a[1] = object_lighting_halo2_dequantize16(data[corners[0] * 2 + 1]);
		b[0] = object_lighting_halo2_dequantize16(data[corners[1] * 2]), b[1] = object_lighting_halo2_dequantize16(data[corners[1] * 2 + 1]);
		c[0] = object_lighting_halo2_dequantize16(data[corners[2] * 2]), c[1] = object_lighting_halo2_dequantize16(data[corners[2] * 2 + 1]);
	}
	*out_u = (c[0] - a[0]) * v + (b[0] - a[0]) * u + a[0];
	*out_v = (c[1] - a[1]) * v + (b[1] - a[1]) * u + a[1];
}

/* K surface_interpolate_base_uv (@retail 0xd2dc0) */
static void object_lighting_halo2_base_uv(
	struct draw_geometry_halo2 const *geometry,
	long triangle_index,
	real u,
	real v,
	real *out_u,
	real *out_v)
{
	struct geometry_stream_halo2 const *stream = object_lighting_halo2_stream(geometry, OBJECT_LIGHTING_HALO2_BASE_STREAM);
	unsigned char const *data = (unsigned char const *)xbox_pointer(stream->data) + stream->offset;
	long corners[3];
	real a[2], b[2], c[2];

	object_lighting_halo2_corners(geometry, triangle_index, corners);
	if (stream->format == (halo2_mcc_loaded() ? OBJECT_LIGHTING_HALO2_MCC_TEXTURE_COORDINATES : _vertex_layout_halo2_texture_coordinates))
	{
		real const *points = (real const *)data;

		a[0] = points[corners[0] * 2], a[1] = points[corners[0] * 2 + 1];
		b[0] = points[corners[1] * 2], b[1] = points[corners[1] * 2 + 1];
		c[0] = points[corners[2] * 2], c[1] = points[corners[2] * 2 + 1];
	}
	else
	{
		short const *points = (short const *)data;

		a[0] = object_lighting_halo2_dequantize16(points[corners[0] * 2]), a[1] = object_lighting_halo2_dequantize16(points[corners[0] * 2 + 1]);
		b[0] = object_lighting_halo2_dequantize16(points[corners[1] * 2]), b[1] = object_lighting_halo2_dequantize16(points[corners[1] * 2 + 1]);
		c[0] = object_lighting_halo2_dequantize16(points[corners[2] * 2]), c[1] = object_lighting_halo2_dequantize16(points[corners[2] * 2 + 1]);
	}
	*out_u = object_lighting_halo2_pin((c[0] - a[0]) * v + (b[0] - a[0]) * u + a[0], -OBJECT_LIGHTING_HALO2_UV_BOUND, OBJECT_LIGHTING_HALO2_UV_BOUND);
	*out_v = object_lighting_halo2_pin((c[1] - a[1]) * v + (b[1] - a[1]) * u + a[1], -OBJECT_LIGHTING_HALO2_UV_BOUND, OBJECT_LIGHTING_HALO2_UV_BOUND);
}

/* K unpack_normal: 11, 11 and 10 bits */
static void object_lighting_halo2_unpack_normal(
	unsigned long value,
	real *vector)
{
	vector[0] = ((real)(long)(int)(value << 21) * (1.0f / 1048576.0f) + 1.0f) * (1.0f / 2047.0f);
	value >>= 11;
	vector[1] = ((real)(long)(int)(value << 21) * (1.0f / 1048576.0f) + 1.0f) * (1.0f / 2047.0f);
	value >>= 11;
	vector[2] = ((real)(long)(int)(value << 22) * (1.0f / 2097152.0f) + 1.0f) * (1.0f / 1023.0f);
}

/* K surface_interpolate_light_direction (@retail 0xd31c0): the baked
light's direction, not normalized (its length: how directional) */
static boolean object_lighting_halo2_light_direction(
	struct draw_geometry_halo2 const *geometry,
	real u,
	real v,
	long triangle_index,
	real_vector3d *out)
{
	long i = OBJECT_LIGHTING_HALO2_FIRST_BAKED_STREAM;
	struct geometry_stream_halo2 const *found = NULL;
	unsigned long const *data;
	long corners[3];
	real a[3], b[3], c[3];

	if (geometry->stream_count <= i)
		return FALSE;
	do
	{
		found = object_lighting_halo2_stream(geometry, i);
		if (found->format == (halo2_mcc_loaded() ? OBJECT_LIGHTING_HALO2_MCC_LIGHT_DIRECTION : _vertex_layout_halo2_packed_normal))
			break;
		i++;
	}
	while (i < geometry->stream_count);
	object_lighting_halo2_corners(geometry, triangle_index, corners);
	data = xbox_pointer(found->data);
	if (halo2_mcc_loaded() && found->format == OBJECT_LIGHTING_HALO2_MCC_LIGHT_DIRECTION)
	{
		/* (ours) MCC's directions as real3s */
		real const *points = (real const *)data;
		long k;

		for (k = 0; k < 3; k++)
		{
			a[k] = points[corners[0] * 3 + k];
			b[k] = points[corners[1] * 3 + k];
			c[k] = points[corners[2] * 3 + k];
		}
	}
	else
	{
		object_lighting_halo2_unpack_normal(data[corners[0]], a);
		object_lighting_halo2_unpack_normal(data[corners[1]], b);
		object_lighting_halo2_unpack_normal(data[corners[2]], c);
	}
	out->i = (b[0] - a[0]) * u + (c[0] - a[0]) * v + a[0];
	out->j = (b[1] - a[1]) * u + (c[1] - a[1]) * v + a[1];
	out->k = (b[2] - a[2]) * u + (c[2] - a[2]) * v + a[2];
	return TRUE;
}

/* K lightmap_load_vertex_color_stream (@retail 0xd35a0) for an instance,
with K lightmap_interpolate_vertex_color (@retail 0xd3630) */
static boolean object_lighting_halo2_instance_vertex_color(
	struct level_lightmap_halo2 const *lightmap,
	long instance_index,
	struct draw_geometry_halo2 const *geometry,
	long triangle_index,
	real u,
	real v,
	real *out)
{
	struct lightmap_vertex_run_halo2 const *run;
	struct lightmap_vertex_resource_halo2 *resource;
	struct lightmap_vertex_streams_halo2 const *runtime;
	struct geometry_stream_halo2 const *stream;
	unsigned char const *data;
	long first_vertex;
	long corners[3];
	real a[3], b[3], c[3];
	long k;

	if (!lightmap->instance_runs || !lightmap->resources)
		return FALSE;
	run = (struct lightmap_vertex_run_halo2 const *)xbox_pointer(lightmap->instance_runs) + instance_index;
	if (run->resource_index >= (unsigned short)lightmap->resource_count || !run->first_vertices)
		return FALSE;
	resource = (struct lightmap_vertex_resource_halo2 *)xbox_pointer(lightmap->resources) + run->resource_index;
	if (!(resource->flags & LIGHTMAP_HALO2_HAS_VERTEX_COLORS_FLAG) || !geometry_cache_halo2_block_acquire(&resource->block) ||
		!resource->runtime)
	{
		return FALSE;
	}
	runtime = xbox_pointer(resource->runtime);
	if (runtime->count < 2 || !runtime->streams)
		return FALSE;
	/* stream 1 holds the colors, 0 the directions when present */
	stream = (struct geometry_stream_halo2 const *)xbox_pointer(runtime->streams) + 1;
	first_vertex = *(unsigned short const *)xbox_pointer(run->first_vertices);
	data = (unsigned char const *)xbox_pointer(stream->data) +
		first_vertex * (stream->format == VERTEX_LAYOUT_HALO2_COLOR ? 4 : 3);
	object_lighting_halo2_corners(geometry, triangle_index, corners);
	if (stream->format == VERTEX_LAYOUT_HALO2_COLOR)
	{
		object_lighting_halo2_unpack(((unsigned long const *)data)[corners[0]], a);
		object_lighting_halo2_unpack(((unsigned long const *)data)[corners[1]], b);
		object_lighting_halo2_unpack(((unsigned long const *)data)[corners[2]], c);
	}
	else
	{
		for (k = 0; k < 3; k++)
		{
			/* K s_rgb24: r g b bytes */
			a[k] = (real)data[corners[0] * 3 + k] / 255.0f;
			b[k] = (real)data[corners[1] * 3 + k] / 255.0f;
			c[k] = (real)data[corners[2] * 3 + k] / 255.0f;
		}
	}
	for (k = 0; k < 3; k++)
		out[k] = (c[k] - a[k]) * v + (b[k] - a[k]) * u + a[k];
	return TRUE;
}

/* K lightmap_sample_bitmap (@retail 0xd2f90) with K
lightmap_palette_get_color: full size, read at once */
static long object_lighting_halo2_sample_lightmap(
	struct level_lightmap_halo2 const *lightmap,
	short bitmap_index,
	long palette_index,
	real u,
	real v,
	real *out)
{
	unsigned long pixel;
	short format;

	if (bitmap_index == NONE || !bitmaps_halo2_sample_color(lightmap->bitmap_tag_index, bitmap_index, u, v, &pixel, &format))
	{
		out[0] = out[1] = out[2] = 0.0f;
		return _light_sample_halo2_not_loaded;
	}
	if (format == 18 /* K _bitmap_format_palette */)
	{
		/* K k_missing_palette_color: a bright red */
		if (palette_index >= 0 && palette_index < lightmap->palette_count && lightmap->palettes)
			pixel = ((unsigned long const *)xbox_pointer(lightmap->palettes + (unsigned long)palette_index * LIGHTMAP_HALO2_PALETTE_SIZE))[pixel & 0xFF];
		else
			pixel = 0xFFFF0000UL;
	}
	object_lighting_halo2_unpack(pixel, out);
	return _light_sample_halo2_taken;
}

/* K geometry_material_get_bitmap (@retail 0x13da30): the bitmap of the
shader's first index pair */
static long object_lighting_halo2_material_bitmap(
	short material_index)
{
	struct structure_bsp_render_halo2 const *structure = object_lighting_halo2_render_structure();
	struct material_shader_reference_halo2 const *material;
	struct material_shader_halo2 const *shader;
	struct material_shader_data_halo2 const *data;
	short index;

	if (!structure || material_index < 0 || material_index >= structure->materials.count || !structure->materials.address)
		return NONE;
	material = (struct material_shader_reference_halo2 const *)xbox_pointer(structure->materials.address) + material_index;
	if (material->shader_tag_index == NONE || !(shader = tag_get(0x73686164UL /* 'shad' */, material->shader_tag_index)) ||
		shader->data_count <= 0 || !shader->data)
	{
		return NONE;
	}
	data = xbox_pointer(shader->data);
	if (data->bitmap_index_table.count <= 0 || !data->bitmap_index_table.address)
		return NONE;
	index = *(short const *)xbox_pointer(data->bitmap_index_table.address);
	if (index == NONE || index < 0 || index >= data->bitmaps.count || !data->bitmaps.address)
		return NONE;
	return ((struct material_bitmap_halo2 const *)xbox_pointer(data->bitmaps.address))[index].bitmap_tag_index;
}

/* K surface_sample_base_texture (@retail 0xd30d0): the tag's first
bitmap, no palette */
static boolean object_lighting_halo2_sample_base(
	long bitmap_tag_index,
	real u,
	real v,
	real *out)
{
	unsigned long pixel;
	short format;

	if (bitmap_tag_index == NONE || !bitmaps_halo2_sample_color(bitmap_tag_index, 0, u, v, &pixel, &format))
	{
		out[0] = out[1] = out[2] = 0.0f;
		return FALSE;
	}
	object_lighting_halo2_unpack(pixel, out);
	return TRUE;
}

/* K surface_lighting_sample_triangle (@retail 0xd1e10), a level triangle */
static long object_lighting_halo2_sample_triangle(
	struct lightmap_triangle_halo2 const *triangle,
	struct light_sample_halo2 *sample,
	long flags,
	boolean hits_objects)
{
	struct structure_bsp_render_halo2 const *structure = object_lighting_halo2_render_structure();
	struct level_lightmap_halo2 const *lightmap = object_lighting_halo2_lightmap();
	struct draw_geometry_halo2 const *geometry;
	struct geometry_part_range_halo2 const *part;
	long result = _light_sample_halo2_without_surface;
	boolean per_vertex = FALSE;
	short bitmap_index = NONE;
	long palette_index = NONE;
	long bitmap_tag_index;
	real_vector3d direction = { 0.0f, 0.0f, 1.0f };
	real surface_color[3] = { 1.0f, 0.5f, 0.5f }; /* (K g_color_rgb_pink, overwritten) */
	real light_color[3] = { 1.0f, 1.0f, 0.0f }; /* (K g_color_rgb_yellow, overwritten) */
	real u = 0.0f, v = 0.0f, base_u = 0.0f, base_v = 0.0f;

	(void)flags;
	if (triangle->object_index != NONE || !lightmap || !structure ||
		!(geometry = object_lighting_halo2_triangle_mesh(triangle)) ||
		triangle->part_index < 0 || triangle->part_index >= geometry->part_count)
	{
		return result;
	}
	part = (struct geometry_part_range_halo2 const *)xbox_pointer(geometry->parts) + triangle->part_index;
	if (part->type == _geometry_part_halo2_without_lightmap || part->type == _geometry_part_halo2_not_drawn_without_lightmap)
	{
		/* a part without a lightmap counts as sampled */
		if (hits_objects)
		{
			sample->direction.i = 0.0f;
			sample->direction.j = 0.0f;
			sample->direction.k = -1.0f;
			sample->surface_color = OBJECT_LIGHTING_HALO2_UNLIT_GRAY;
			sample->light_color = OBJECT_LIGHTING_HALO2_UNLIT_GRAY;
		}
		return _light_sample_halo2_taken;
	}
	if (triangle->instance_index != NONE)
	{
		unsigned char const *definition;
		unsigned char const *instance = object_lighting_halo2_instance(triangle->instance_index, &definition);

		per_vertex = instance && *(short const *)(instance + 0x56) != 0;
		if (!per_vertex && lightmap->instance_bitmaps)
		{
			struct lightmap_bitmap_entry_halo2 const *entry =
				(struct lightmap_bitmap_entry_halo2 const *)xbox_pointer(lightmap->instance_bitmaps) + triangle->instance_index;

			bitmap_index = entry->bitmap_index;
			palette_index = (signed char)(entry->palette_index & 0xFF);
		}
	}
	else if (lightmap->cluster_bitmaps)
	{
		struct lightmap_bitmap_entry_halo2 const *entry =
			(struct lightmap_bitmap_entry_halo2 const *)xbox_pointer(lightmap->cluster_bitmaps) + triangle->cluster_index;

		bitmap_index = entry->bitmap_index;
		palette_index = (signed char)(entry->palette_index & 0xFF);
	}
	bitmap_tag_index = object_lighting_halo2_material_bitmap(part->material_index);
	if (!per_vertex)
	{
		object_lighting_halo2_lightmap_uv(geometry, triangle->triangle_index, triangle->u, triangle->v, &u, &v);
		result = object_lighting_halo2_sample_lightmap(lightmap, bitmap_index, palette_index, u, v, light_color);
	}
	else
	{
		result = object_lighting_halo2_instance_vertex_color(lightmap, triangle->instance_index, geometry,
			triangle->triangle_index, triangle->u, triangle->v, light_color) ? _light_sample_halo2_taken : _light_sample_halo2_not_loaded;
	}
	/* the surface's own color, from its material's bitmap, and the light's direction */
	object_lighting_halo2_base_uv(geometry, triangle->triangle_index, triangle->u, triangle->v, &base_u, &base_v);
	if (!object_lighting_halo2_sample_base(bitmap_tag_index, base_u, base_v, surface_color))
		surface_color[0] = surface_color[1] = surface_color[2] = 0.5f;
	object_lighting_halo2_light_direction(geometry, triangle->u, triangle->v, triangle->triangle_index, &direction);
	object_lighting_halo2_pin_color(surface_color);
	object_lighting_halo2_pin_color(light_color);
	sample->surface_color = object_lighting_halo2_pack(surface_color);
	sample->light_color = object_lighting_halo2_pack(light_color);
	sample->direction = direction;
	return result;
}

/* K point_is_on_triangle (@retail 0x11e800) */
static boolean object_lighting_halo2_point_on_triangle(
	real_point3d const *point,
	real_point3d const *a,
	real_point3d const *b,
	real_point3d const *c,
	real *weight_b,
	real *weight_c)
{
	static short const order[6][2] = { { 2, 1 }, { 1, 2 }, { 0, 2 }, { 2, 0 }, { 1, 0 }, { 0, 1 } };
	real to_point[3] = { point->x - a->x, point->y - a->y, point->z - a->z };
	real ab[3] = { b->x - a->x, b->y - a->y, b->z - a->z };
	real ac[3] = { c->x - a->x, c->y - a->y, c->z - a->z };
	real normal[3];
	real plane_dot;
	real normal_squared;
	short axis;
	short const *keep;
	real p2[2], ab2[2], ac2[2];
	real area_c, area_b, area;

	normal[0] = ab[1] * ac[2] - ab[2] * ac[1];
	normal[1] = ab[2] * ac[0] - ab[0] * ac[2];
	normal[2] = ab[0] * ac[1] - ab[1] * ac[0];
	plane_dot = normal[0] * to_point[0] + normal[1] * to_point[1] + normal[2] * to_point[2];
	normal_squared = normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2];
	if (!(plane_dot * plane_dot < normal_squared * OBJECT_LIGHTING_HALO2_EPSILON))
		return FALSE;
	axis = fabs(normal[2]) >= fabs(normal[1]) && fabs(normal[2]) >= fabs(normal[0]) ? 2 :
		fabs(normal[1]) >= fabs(normal[0]) ? 1 : 0;
	keep = order[axis * 2 + (normal[axis] > 0.0f ? 1 : 0)];
	ab2[0] = ab[keep[0]], ab2[1] = ab[keep[1]];
	p2[0] = to_point[keep[0]], p2[1] = to_point[keep[1]];
	area_c = ab2[0] * p2[1] - ab2[1] * p2[0];
	if (!(area_c > -OBJECT_LIGHTING_HALO2_EPSILON))
		return FALSE;
	ac2[0] = ac[keep[0]], ac2[1] = ac[keep[1]];
	area_b = p2[0] * ac2[1] - p2[1] * ac2[0];
	if (!(area_b > -OBJECT_LIGHTING_HALO2_EPSILON))
		return FALSE;
	area = ab2[0] * ac2[1] - ab2[1] * ac2[0];
	if (!(-OBJECT_LIGHTING_HALO2_EPSILON > area || area > OBJECT_LIGHTING_HALO2_EPSILON))
		return FALSE;
	if (!(area_b + area_c <= area + OBJECT_LIGHTING_HALO2_EPSILON))
		return FALSE;
	*weight_b = area_b / area;
	*weight_c = area_c / area;
	return TRUE;
}

/* K structure_get_lightmap_triangle (@retail 0x14ac60): the first visible
triangle in the hit leaf on the hit plane that holds the point */
static boolean object_lighting_halo2_structure_triangle(
	struct collision_halo2_result const *collision,
	struct lightmap_triangle_halo2 *triangle)
{
	unsigned char const *structure = object_lighting_halo2_structure();
	struct structure_bsp_render_halo2 const *render = object_lighting_halo2_render_structure();
	real_point3d point = collision->point;
	long plane_index = collision->plane_index & COLLISION_BSP_HALO2_PLANE_INDEX_MASK;
	struct structure_leaf_halo2 const *leaf = NULL;
	struct structure_triangle_reference_halo2 const *references = NULL;
	struct collision_bsp3d_node_halo2 const *nodes = NULL;
	struct structure_section_halo2 *section_record = NULL;
	struct draw_geometry_halo2 const *section;
	long reference_index;

	if (!structure || !render)
		return FALSE;
	if (collision->type == _collision_halo2_hit_level)
	{
		long leaf_count = *(long const *)(structure + STRUCTURE_LIGHTING_HALO2_LEAF_COUNT_OFFSET);
		struct collision_bsp_halo2 const *bsp = xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_LIGHTING_HALO2_COLLISION_BSP_OFFSET));

		if (collision->leaf_index < 0 || collision->leaf_index >= leaf_count)
			return FALSE;
		leaf = (struct structure_leaf_halo2 const *)xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_LIGHTING_HALO2_LEAVES_OFFSET)) +
			collision->leaf_index;
		if (leaf->cluster_index < 0 || leaf->cluster_index >= render->clusters.count)
			return FALSE;
		section_record = &((struct level_cluster_halo2 *)xbox_pointer(render->clusters.address))[leaf->cluster_index].section;
		references = xbox_pointer(*(unsigned long const *)(structure + STRUCTURE_LIGHTING_HALO2_TRIANGLE_REFERENCES_OFFSET));
		nodes = xbox_pointer(bsp->bsp3d_nodes.address);
	}
	else if (collision->type == _collision_halo2_hit_instance)
	{
		unsigned char const *definition;
		unsigned char const *instance = object_lighting_halo2_instance(collision->geometry_instance_index, &definition);
		real_matrix4x3 const *transform;
		struct collision_bsp_halo2 const *bsp;
		real x, y, z;

		if (!instance || !definition || *(long const *)(definition + 0xB8) == 0)
			return FALSE;
		leaf = (struct structure_leaf_halo2 const *)xbox_pointer(*(unsigned long const *)(definition + 0xBC)) + collision->leaf_index;
		/* K matrix4x3_unapply_point */
		transform = (real_matrix4x3 const *)instance;
		x = point.x - transform->position.x;
		y = point.y - transform->position.y;
		z = point.z - transform->position.z;
		if (transform->scale != 0.0f && transform->scale != 1.0f)
		{
			x /= transform->scale;
			y /= transform->scale;
			z /= transform->scale;
		}
		point.x = transform->forward.i * x + transform->forward.j * y + transform->forward.k * z;
		point.y = transform->left.i * x + transform->left.j * y + transform->left.k * z;
		point.z = transform->up.i * x + transform->up.j * y + transform->up.k * z;
		section_record = (struct structure_section_halo2 *)definition;
		references = xbox_pointer(*(unsigned long const *)(definition + 0xC4));
		bsp = (struct collision_bsp_halo2 const *)(definition + 0x70);
		nodes = xbox_pointer(bsp->bsp3d_nodes.address);
	}
	else
	{
		return FALSE;
	}
	if (!references || !nodes || !geometry_cache_halo2_block_acquire(&section_record->block) || !section_record->geometry)
		return FALSE;
	section = xbox_pointer(section_record->geometry);
	for (reference_index = leaf->first_triangle; reference_index < leaf->first_triangle + leaf->triangle_count; reference_index++)
	{
		struct structure_triangle_reference_halo2 const *reference = &references[reference_index];
		struct geometry_stream_halo2 const *stream = object_lighting_halo2_stream(section, 0);
		real_point3d const *vertices = (real_point3d const *)((unsigned char const *)xbox_pointer(stream->data) + stream->offset);
		unsigned short const *indices;
		real_point3d corners[3];
		long part;
		long part_index = NONE;
		long part_offset = 0;
		long k;
		boolean readable = TRUE;

		if (reference->node_index == NONE || nodes[reference->node_index].plane != plane_index)
			continue;
		indices = (unsigned short const *)xbox_pointer(section->indices) + reference->first_index;
		/* K geometry_part_list_find_index */
		for (part = 0; part < section->part_count; part++)
		{
			struct geometry_part_range_halo2 const *range = (struct geometry_part_range_halo2 const *)xbox_pointer(section->parts) + part;

			if (range->first <= reference->first_index && range->first + range->count > reference->first_index)
			{
				part_index = part;
				part_offset = reference->first_index - range->first;
				break;
			}
		}
		for (k = 0; k < 3; k++)
		{
			if (indices[k] >= stream->vertex_count)
				readable = FALSE;
			else
				corners[k] = vertices[indices[k]];
		}
		if (readable && object_lighting_halo2_point_on_triangle(&point, &corners[0], &corners[1], &corners[2], &triangle->u, &triangle->v))
		{
			triangle->first_index = part_offset;
			triangle->triangle_index = reference->triangle_index;
			triangle->part_index = part_index;
			triangle->cluster_index = leaf->cluster_index;
			triangle->instance_index = collision->geometry_instance_index;
			return TRUE;
		}
	}
	return FALSE;
}

/* K lightmap_trace_triangle (@retail 0x14af40): the visible triangle a
line meets; ours: the level and its instances (no objects yet) */
static boolean object_lighting_halo2_trace_triangle(
	boolean include_objects,
	real_point3d const *point,
	real_vector3d const *displacement,
	long ignore_object_index,
	struct lightmap_triangle_halo2 *triangle)
{
	struct collision_halo2_result collision;
	unsigned long flags = include_objects ? COLLISION_HALO2_LIGHTMAP_OBJECTS_MASK : COLLISION_HALO2_LIGHTMAP_SCENERY_MACHINES_MASK;
	real_point3d probe = *point;
	long two_sided_misses = 0;
	boolean result = FALSE;
	boolean retry;

	if (!object_lighting_halo2_lightmap())
		return FALSE;
	triangle->cluster_index = NONE;
	triangle->instance_index = NONE;
	triangle->object_index = NONE;
	do
	{
		retry = FALSE;
		if (!collision_halo2_trace_line(flags, &probe, displacement, ignore_object_index, &collision))
			break;
		result = object_lighting_halo2_structure_triangle(&collision, triangle);
		/* at most twice on past a two-sided surface without a triangle */
		if (!result && (collision.surface_flags & COLLISION_SURFACE_HALO2_TWO_SIDED_FLAG) &&
			++two_sided_misses < OBJECT_LIGHTING_HALO2_TRACE_LIMIT)
		{
			probe.x += displacement->i * OBJECT_LIGHTING_HALO2_TRACE_STEP;
			probe.y += displacement->j * OBJECT_LIGHTING_HALO2_TRACE_STEP;
			probe.z += displacement->k * OBJECT_LIGHTING_HALO2_TRACE_STEP;
			retry = TRUE;
		}
	}
	while (retry);
	return result;
}

/* K surface_lighting_trace_rays (@retail 0xd2a50) */
static long object_lighting_halo2_trace_rays(
	long flags,
	long object_index,
	boolean hits_objects,
	struct light_sample_halo2 *sample,
	real_point3d const *point)
{
	long result = _light_sample_halo2_without_surface;
	real_vector3d const *directions = (flags & OBJECT_LIGHTING_HALO2_SEVERAL_RAYS_FLAG) ?
		object_lighting_halo2_rays : &object_lighting_halo2_default_ray;
	long count = (flags & OBJECT_LIGHTING_HALO2_SEVERAL_RAYS_FLAG) ? 5 : 1;
	long i;

	if (!object_lighting_halo2_lightmap())
		return result;
	for (i = 0; i < count && result == _light_sample_halo2_without_surface; i++)
	{
		real_vector3d const *direction = &directions[i];
		struct lightmap_triangle_halo2 triangle;
		real_point3d start;

		/* a thousandth of the ray before the point, so a surface at it counts */
		start.x = point->x - direction->i * OBJECT_LIGHTING_HALO2_START_FRACTION;
		start.y = point->y - direction->j * OBJECT_LIGHTING_HALO2_START_FRACTION;
		start.z = point->z - direction->k * OBJECT_LIGHTING_HALO2_START_FRACTION;
		if (object_lighting_halo2_trace_triangle(hits_objects, &start, direction, object_index, &triangle))
			result = object_lighting_halo2_sample_triangle(&triangle, sample, flags, hits_objects);
	}
	return result;
}

static boolean object_lighting_halo2_sample_failed(
	long result)
{
	return result == _light_sample_halo2_not_loaded || result == _light_sample_halo2_without_surface ||
		result == _light_sample_halo2_from_small_bitmap;
}

/* the object's bounds center (K object_update_bounding_sphere @retail
0xbdef0: the definition's offset placed by the first node); while the
objects don't set it yet, the object's own matrix stands for the node */
static void object_lighting_halo2_bounds_center(
	struct object_halo2 const *object,
	struct object_definition_halo2 const *definition,
	real_point3d *center)
{
	real_vector3d left;
	real_point3d offset = definition->bounding_offset;
	real scale = object->scale > 0.0f ? object->scale : 1.0f;

	if (object->bounds_center.x != 0.0f || object->bounds_center.y != 0.0f || object->bounds_center.z != 0.0f ||
		object->bounds_radius != 0.0f)
	{
		*center = object->bounds_center;
		return;
	}
	/* left = up x forward */
	left.i = object->up.j * object->forward.k - object->up.k * object->forward.j;
	left.j = object->up.k * object->forward.i - object->up.i * object->forward.k;
	left.k = object->up.i * object->forward.j - object->up.j * object->forward.i;
	offset.x *= scale, offset.y *= scale, offset.z *= scale;
	center->x = object->up.i * offset.z + left.i * offset.y + object->forward.i * offset.x + object->position.x;
	center->y = object->up.j * offset.z + left.j * offset.y + object->forward.j * offset.x + object->position.y;
	center->z = object->up.k * offset.z + left.k * offset.y + object->forward.k * offset.x + object->position.z;
}

/* K object_lighting_sample_environment (@retail 0xd1850): 1 taken, 0
failed (ours: no sky sample for flying objects) */
static long object_lighting_halo2_sample_environment(
	long object_index,
	boolean hits_objects,
	struct light_sample_halo2 *sample)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	struct object_definition_halo2 const *definition;
	long flags = 0;
	long status;
	real_point3d center;

	if (!object_lighting_halo2_lightmap() || !object ||
		!(definition = tag_get(OBJECT_DEFINITION_HALO2_GROUP_TAG, object->definition_index)))
	{
		return 1;
	}
	if ((object->object_flags >> OBJECT_LIGHTING_HALO2_OBJECT_SEVERAL_SAMPLES_BIT) & 1)
		flags |= OBJECT_LIGHTING_HALO2_SEVERAL_RAYS_FLAG;
	if ((definition->flags >> OBJECT_LIGHTING_HALO2_DEFINITION_SEVERAL_SAMPLES_BIT) & 1)
		flags |= OBJECT_LIGHTING_HALO2_SEVERAL_RAYS_FLAG;
	object_lighting_halo2_bounds_center(object, definition, &center);
	status = object_lighting_halo2_trace_rays(flags, object_index, hits_objects, sample, &center);
	if (!object_lighting_halo2_sample_failed(status))
		return 1;
	if (flags & OBJECT_LIGHTING_HALO2_SEVERAL_RAYS_FLAG)
		object_lighting_halo2_trace_rays(flags & ~OBJECT_LIGHTING_HALO2_SEVERAL_RAYS_FLAG, object_index, hits_objects, sample, &center);
	return 0;
}

/* K object_lighting_apply_parameters (@retail 0xd37f0): the last entry
for every kind or this kind */
static boolean object_lighting_halo2_apply_parameters(
	long type,
	struct light_sample_halo2 const *sample,
	struct tag_block_halo2 const *entries,
	struct shader_lighting_halo2 *record,
	real const *surface_color,
	real const *light_color)
{
	struct lighting_parameters_halo2 const *parameters = NULL;
	real_vector3d unit;
	real_vector3d primary_direction;
	real adjusted[3];
	real limited_light[3];
	real limited_surface[3];
	real length;
	real square;
	real luminance;
	real fade;
	real adjusted_luminance;
	real scale;
	long i;

	for (i = 0; i < entries->count && entries->address; i++)
	{
		struct lighting_parameters_halo2 const *entry = (struct lighting_parameters_halo2 const *)xbox_pointer(entries->address) + i;

		if ((entry->flags & (1UL << (type + 1))) || (entry->flags & 1))
			parameters = entry;
	}
	if (!parameters)
		return FALSE;
	unit = sample->direction;
	length = object_lighting_halo2_length(&sample->direction);
	record->direction_length = length;
	object_lighting_halo2_normalize(&unit);
	for (i = 0; i < 3; i++)
	{
		adjusted[i] = light_color[i] + parameters->bias;
		record->primary_color[i] = object_lighting_halo2_pin(adjusted[i], parameters->primary_lower[i], parameters->primary_upper[i]);
	}
	object_lighting_halo2_limit_steepness(&unit, &primary_direction, parameters->primary_steepness_limit * OBJECT_LIGHTING_HALO2_DEGREES);
	record->primary_direction[0] = 0.0f - primary_direction.i;
	record->primary_direction[1] = 0.0f - primary_direction.j;
	record->primary_direction[2] = 0.0f - primary_direction.k;
	/* the more directional, the more of the secondary comes from the surface */
	square = length * length;
	for (i = 0; i < 3; i++)
	{
		limited_light[i] = object_lighting_halo2_pin(adjusted[i], parameters->secondary_light_lower[i], parameters->secondary_light_upper[i]);
		limited_surface[i] = object_lighting_halo2_pin(surface_color[i], parameters->secondary_surface_lower[i],
			parameters->secondary_surface_upper[i]);
		record->secondary_color[i] = record->primary_color[i] * (1.0f - square) + limited_surface[i] * limited_light[i] * square * 2.0f;
	}
	for (i = 0; i < 3; i++)
		record->secondary_direction[i] = 0.0f - record->primary_direction[i];
	object_lighting_halo2_turn_about_up(record->secondary_direction,
		(real)sin(parameters->secondary_turn * OBJECT_LIGHTING_HALO2_DEGREES), (real)cos(parameters->secondary_turn * OBJECT_LIGHTING_HALO2_DEGREES));
	for (i = 0; i < 3; i++)
		record->ambient_color[i] = object_lighting_halo2_pin(adjusted[i], parameters->ambient_lower[i], parameters->ambient_upper[i]);
	record->shadow_direction[0] = -unit.i;
	record->shadow_direction[1] = -unit.j;
	record->shadow_direction[2] = -unit.k;
	if (record->shadow_direction[2] > OBJECT_LIGHTING_HALO2_SHADOW_Z_LIMIT)
	{
		real_vector3d shadow;

		record->shadow_direction[2] = object_lighting_halo2_pin(record->shadow_direction[2], -1.0f, OBJECT_LIGHTING_HALO2_SHADOW_Z_LIMIT);
		shadow.i = record->shadow_direction[0], shadow.j = record->shadow_direction[1], shadow.k = record->shadow_direction[2];
		object_lighting_halo2_normalize(&shadow);
		record->shadow_direction[0] = shadow.i, record->shadow_direction[1] = shadow.j, record->shadow_direction[2] = shadow.k;
	}
	luminance = object_lighting_halo2_pin(2.0f * (0.11f * light_color[2] + 0.59f * light_color[1] + 0.3f * light_color[0]), 0.0f, 1.0f);
	record->shadow_intensity = object_lighting_halo2_function(&parameters->shadow_intensity_curve, luminance);
	/* the direction's length drives both lights; the ambient also the biased color */
	scale = object_lighting_halo2_function(&parameters->primary_scale, length);
	for (i = 0; i < 3; i++)
		record->primary_color[i] *= scale;
	scale = object_lighting_halo2_function(&parameters->secondary_scale, length);
	for (i = 0; i < 3; i++)
		record->secondary_color[i] *= scale;
	fade = 1.0f - (OBJECT_LIGHTING_HALO2_AMBIENT_LOSS_CHANGE * length + OBJECT_LIGHTING_HALO2_AMBIENT_LOSS_BASE);
	adjusted_luminance = 0.114f * adjusted[2] + 0.587f * adjusted[1] + 0.299f * adjusted[0];
	scale = object_lighting_halo2_function(&parameters->ambient_scale, adjusted_luminance) * fade * OBJECT_LIGHTING_HALO2_TAG_AMBIENT_SCALE;
	for (i = 0; i < 3; i++)
		record->ambient_color[i] *= scale;
	return TRUE;
}

/* K object_lighting_build_record (@retail 0xd4080): the scenario's
lighting tag, else the globals'; Bungie's fixed numbers without an entry */
static void object_lighting_halo2_build_record(
	long object_type,
	struct light_sample_halo2 const *sample,
	struct shader_lighting_halo2 *record)
{
	struct scenario_halo2 const *scenario = scenario_halo2_get();
	struct globals_halo2 const *globals = globals_halo2_get();
	real_vector3d unit = sample->direction;
	real length = object_lighting_halo2_length(&sample->direction);
	boolean brighter = object_type == _object_kind_halo2_biped || object_type == _object_kind_halo2_vehicle ||
		object_type == _object_kind_halo2_weapon;
	long tag_index = scenario && scenario->lighting_parameters_index != NONE ? scenario->lighting_parameters_index :
		globals ? globals->lighting_parameters_index : NONE;
	struct tag_block_halo2 const *entries = NULL;
	real surface_color[3];
	real light_color[3];
	long i;

	record->direction_length = object_lighting_halo2_normalize(&unit);
	object_lighting_halo2_unpack(sample->surface_color, surface_color);
	object_lighting_halo2_unpack(sample->light_color, light_color);
	if (tag_index != NONE)
		entries = tag_get(cache_files_halo2_tag_group(tag_index), tag_index);
	if (!entries || !object_lighting_halo2_apply_parameters(object_type, sample, entries, record, surface_color, light_color))
	{
		real_vector3d primary;
		real_vector3d shadow;
		real square = length * length;
		real limited[3];
		real brightness;
		real luminance;
		real response;
		real ambient_scale;
		real delta;

		for (i = 0; i < 3; i++)
			record->primary_color[i] = light_color[i];
		/* (K: the fallback's limit goes to cos as radians) */
		object_lighting_halo2_limit_steepness(&unit, &primary, object_lighting_halo2_steepness_limit);
		record->primary_direction[0] = 0.0f - primary.i;
		record->primary_direction[1] = 0.0f - primary.j;
		record->primary_direction[2] = 0.0f - primary.k;
		for (i = 0; i < 3; i++)
		{
			limited[i] = object_lighting_halo2_pin(surface_color[i], OBJECT_LIGHTING_HALO2_SECONDARY_SURFACE_LOWER,
				OBJECT_LIGHTING_HALO2_SECONDARY_SURFACE_UPPER);
			record->secondary_color[i] = object_lighting_halo2_pin(light_color[i] * limited[i] * 2.0f, 0.0f, 1.0f);
			record->secondary_color[i] = (1.0f - square) * record->primary_color[i] + record->secondary_color[i] * square;
			record->secondary_direction[i] = 0.0f - record->primary_direction[i];
		}
		object_lighting_halo2_turn_about_up(record->secondary_direction,
			(real)sin(object_lighting_halo2_fill_turn_degrees * OBJECT_LIGHTING_HALO2_DEGREES),
			(real)cos(object_lighting_halo2_fill_turn_degrees * OBJECT_LIGHTING_HALO2_DEGREES));
		for (i = 0; i < 3; i++)
			record->ambient_color[i] = light_color[i];
		shadow.i = -unit.i, shadow.j = -unit.j, shadow.k = -unit.k * 2.0f;
		object_lighting_halo2_normalize(&shadow);
		record->shadow_direction[0] = shadow.i, record->shadow_direction[1] = shadow.j, record->shadow_direction[2] = shadow.k;
		brightness = brighter ? OBJECT_LIGHTING_HALO2_BRIGHT_RESPONSE : OBJECT_LIGHTING_HALO2_DEFAULT_RESPONSE;
		luminance = 0.114f * light_color[2] + 0.587f * light_color[1] + 0.299f * light_color[0];
		response = (brightness - OBJECT_LIGHTING_HALO2_DARK_RESPONSE) * luminance + OBJECT_LIGHTING_HALO2_DARK_RESPONSE;
		ambient_scale = (1.0f - (OBJECT_LIGHTING_HALO2_AMBIENT_LOSS_CHANGE * length + OBJECT_LIGHTING_HALO2_AMBIENT_LOSS_BASE)) * response;
		delta = OBJECT_LIGHTING_HALO2_DIRECTIONAL_CHANGE * length;
		for (i = 0; i < 3; i++)
		{
			record->ambient_color[i] *= ambient_scale;
			record->primary_color[i] *= delta + OBJECT_LIGHTING_HALO2_DIRECTIONAL_BASE;
			record->secondary_color[i] *= OBJECT_LIGHTING_HALO2_DIRECTIONAL_BASE - delta;
		}
		record->shadow_intensity = 1.0f;
	}
	for (i = 0; i < 3; i++)
	{
		record->primary_color[i] = object_lighting_halo2_pin(record->primary_color[i], 0.0f, 1.0f);
		record->secondary_color[i] = object_lighting_halo2_pin(record->secondary_color[i], 0.0f, 1.0f);
		record->ambient_color[i] = object_lighting_halo2_pin(record->ambient_color[i], 0.0f, 1.0f);
	}
}

/* ---------- public code */

/* K object_lighting_for_drawing (@retail 0x3db00) with the drawing
cache's first sample (K object_render_state_update_lighting: hits_objects
on the first, taken at once); ours: an object keeps its first record */
void object_lighting_halo2_for_drawing(
	long object_index,
	struct shader_lighting_halo2 *record)
{
	struct object_halo2 const *object = object_halo2_get(object_index);
	long slot = object_index & 0xFFFF;
	struct light_sample_halo2 sample;

	if (!object)
	{
		shaders_halo2_lighting_default(record);
		return;
	}
	if (slot < OBJECT_LIGHTING_HALO2_CACHE_SIZE && object_lighting_halo2_globals.has_record[slot] &&
		object_lighting_halo2_globals.record_unique_ids[slot] == object_index)
	{
		*record = object_lighting_halo2_globals.records[slot];
		return;
	}
	/* K render_context_initialize's record until a sample is taken */
	shaders_halo2_lighting_default(record);
	memset(&sample, 0, sizeof(sample));
	if (!object_lighting_halo2_sample_environment(object_index, TRUE, &sample))
	{
		object_lighting_halo2_globals.samples_failed++;
		if ((shaders_halo2_debug() & OBJECT_LIGHTING_HALO2_DEBUG) && object_lighting_halo2_globals.logged++ < 200)
		{
			platform_log("halo2 render: object light: %08lx at %.2f %.2f %.2f: no sample", (unsigned long)object_index,
				object->position.x, object->position.y, object->position.z);
		}
		return;
	}
	object_lighting_halo2_globals.samples_taken++;
	object_lighting_halo2_build_record(object->object_type, &sample, record);
	if ((shaders_halo2_debug() & OBJECT_LIGHTING_HALO2_DEBUG) && object_lighting_halo2_globals.logged++ < 200)
	{
		platform_log("halo2 render: object light: %08lx type %d at %.2f %.2f %.2f: light %06lx surface %06lx direction %.2f %.2f %.2f; "
			"ambient %.3f %.3f %.3f primary %.3f %.3f %.3f secondary %.3f %.3f %.3f", (unsigned long)object_index,
			(int)object->object_type, object->position.x, object->position.y, object->position.z,
			sample.light_color & 0xFFFFFF, sample.surface_color & 0xFFFFFF, sample.direction.i, sample.direction.j,
			sample.direction.k, record->ambient_color[0], record->ambient_color[1], record->ambient_color[2],
			record->primary_color[0], record->primary_color[1], record->primary_color[2], record->secondary_color[0],
			record->secondary_color[1], record->secondary_color[2]);
	}
	if (slot < OBJECT_LIGHTING_HALO2_CACHE_SIZE)
	{
		object_lighting_halo2_globals.records[slot] = *record;
		object_lighting_halo2_globals.record_unique_ids[slot] = object_index;
		object_lighting_halo2_globals.has_record[slot] = TRUE;
	}
}

/* the map's objects forget their records */
void object_lighting_halo2_dispose(
	void)
{
	memset(&object_lighting_halo2_globals, 0, sizeof(object_lighting_halo2_globals));
}

void object_lighting_halo2_statistics(
	long *taken,
	long *failed)
{
	*taken = object_lighting_halo2_globals.samples_taken;
	*failed = object_lighting_halo2_globals.samples_failed;
}

#endif
