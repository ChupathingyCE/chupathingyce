/*
PARTICLES_HALO2.C

Halo 2's particles (particles_halo2.h): a system's locations, emitters and
particles, born from the emitters' shapes, aged and moved, changed by the
motion rules and ended, as Kirk runs them. The effects (effects_halo2.c)
make the systems and call the emission step; the frame's advance runs the
simulation (K effects_advance_frame, particle_systems_advance_roots).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): K/src/effects/
particle_emitter_update.cpp, particle_spawning.cpp,
particle_spawn_parameters.cpp, particle_location_emission.cpp,
particle_locations.cpp, particle_simulation.cpp, particle_properties.cpp,
particle_property_inputs.cpp, particle_motion_rules.cpp,
particle_emitter_placement.cpp, particle_emitter_transforms.cpp,
particle_death_and_bsp_shapes.cpp, particle_effects.cpp,
visual_effects_particle_interfaces.cpp and
particle_simulation_and_rendering.cpp; K/src/base/math/
matrix_products.cpp, vector_angle_and_perpendicular.cpp and
random_numbers.cpp.

Ours, where the engine has no piece yet (each marked where it is):
- Kirk's estimates of an inverse square root (rsqrtss) are exact square
  roots here;
- the distance fade's camera: the render's when a frame is drawn, else
  the first local player's eyes (K g_camera_observer_cameras);
- every cluster counts as seen (K g_visible_cluster_mask), as the
  effects' visibility does;
- the wind rule's level wind (K level_wind_sample_cell) is zero until the
  level's wind comes; its gust still turns the particles;

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "effects/effects_halo2.h"
#include "effects/particles_halo2.h"
#include "effects/material_effects_halo2.h"
#include "main/main_halo2.h"
#include "memory/data_halo2.h"
#include "objects/objects_halo2.h"
#include "cache/cache_files_halo2.h"
#include "sound/sound_halo2.h"
#include "game/players_halo2.h"
#include "units/units_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "items/random_unit_vectors_halo2.h"
#include "../../port/common/halo2/definitions/definitions_halo2.h"
#include "../../port/common/halo2/render/shader_animations_halo2.h"
#include "../../port/common/halo2/render/halo2_render.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K e_function_type's constant, and s_function_header's flags */
	PARTICLES_HALO2_FUNCTION_CONSTANT = 1,
	PARTICLES_HALO2_FUNCTION_TWO_RANGES_FLAG = 1,
	PARTICLES_HALO2_FUNCTION_OUTPUT_KIND_MASK = 0xF0,
	/* K k_particle_location_random_range */
	PARTICLES_HALO2_LOCATION_RANDOM_RANGE = 0xFF,
	/* K _periodic_curve_noise_smooth */
	PARTICLES_HALO2_NOISE_SMOOTH_CURVE = 10,
	/* K the motion rules' property counts */
	PARTICLES_HALO2_GRAVITY_PROPERTIES = 3,
	PARTICLES_HALO2_COLLISION_PROPERTIES = 2,
	PARTICLES_HALO2_WIND_PROPERTIES = 3,
	PARTICLES_HALO2_FLOCKING_PROPERTIES = 9,
	/* K k_square_root_exponent_bias (square_root_estimate.h) */
	PARTICLES_HALO2_SQUARE_ROOT_EXPONENT_BIAS = 0x1FC00000,
};

#define PARTICLES_HALO2_EPSILON 0.0001f /* K k_real_epsilon */
#define PARTICLES_HALO2_SEED_SCALE (1.0f / 65535.0f)
#define PARTICLES_HALO2_LOCATION_RANDOM_SCALE (1.0f / 255.0f)
#define PARTICLES_HALO2_RATE_INTERVALS_PER_SECOND 30.0f
#define PARTICLES_HALO2_SHORTEST_LIFETIME 0.01f
#define PARTICLES_HALO2_MINIMUM_SPEED 0.0001f
#define PARTICLES_HALO2_DEGREES_PER_TURN 360.0f
#define PARTICLES_HALO2_RADIANS_PER_TURN 6.2831855f
#define PARTICLES_HALO2_RADIANS_PER_DEGREE 0.017453292f
#define PARTICLES_HALO2_DISC_PROBE_HEIGHT 1.0f
#define PARTICLES_HALO2_DISTANCE_FROM_SURFACE 0.005f
#define PARTICLES_HALO2_LOCATION_INITIAL_RADIUS 0.5f
#define PARTICLES_HALO2_REST_SPEED_SQUARED 0.0625f
#define PARTICLES_HALO2_COLLISION_SWEEP_STEPS 12.0f
/* K g_particle_immediate_impact_fraction: the first sixth of the sweep */
#define PARTICLES_HALO2_IMMEDIATE_IMPACT_FRACTION (1.0f / 6.0f)
#define PARTICLES_HALO2_FLOOR_NORMAL_MINIMUM_Z 0.8f
#define PARTICLES_HALO2_MINIMUM_SPACING 0.1f
#define PARTICLES_HALO2_SPACING_STRENGTH_THRESHOLD 0.0001f
#define PARTICLES_HALO2_FLOCKING_PREVIOUS_WEIGHT 0.75f
#define PARTICLES_HALO2_FLOCKING_NEW_WEIGHT 0.25f
#define PARTICLES_HALO2_EFFECT_SPEED_THRESHOLD 0.5f
#define PARTICLES_HALO2_DEFAULT_GRAVITY 4.1712594f
#define PARTICLES_HALO2_OPAQUE_WHITE 0xFFFFFFFFUL
#define PARTICLES_HALO2_TINT_SCALE 0.5f

#define SOUND_HALO2_GROUP_TAG 0x736E6421UL /* 'snd!' */

/* ---------- structures */

/* K c_particle_tag_interface: what the particle code reads of a prt3 or a
PRTM */
struct particle_tag_halo2
{
	unsigned long flags;
	struct tag_reference_halo2 impact_effect;
	struct tag_reference_halo2 death_effect;
	struct tag_block_halo2 const *marker_names;
	struct tag_block_halo2 const *particle_systems;
	real maximum_size;
};

/* K s_particle_impact */
struct particle_impact_halo2
{
	short material_index;
	real_point3d position;
	real_vector3d direction;
	real_vector3d normal;
};

/* ---------- globals */

static struct
{
	boolean has_view;
	real_point3d camera_position;
	real_vector3d camera_forward;
	real_vector3d camera_up;
	real field_of_view_ratio;
	unsigned long frame_number; /* K g_render_frame_number */
	struct particles_halo2_statistics counts;
	boolean trace_on;
	boolean trace_read;
} particles_halo2_globals;

/* ---------- private code: records and random numbers */

struct particle_halo2 *particle_halo2_get(
	long index)
{
	return main_halo2_storage.particles ? data_halo2_datum_get(main_halo2_storage.particles, index) : NULL;
}

struct particle_emitter_halo2 *particle_emitter_halo2_get(
	long index)
{
	return main_halo2_storage.particle_emitters ? data_halo2_datum_get(main_halo2_storage.particle_emitters, index) : NULL;
}

struct particle_location_halo2 *particle_location_halo2_get(
	long index)
{
	return main_halo2_storage.particle_locations ? data_halo2_datum_get(main_halo2_storage.particle_locations, index) :
		NULL;
}

/* K g_random_seeds->local_seed */
static unsigned int *particles_halo2_local_seed(
	void)
{
	static unsigned int fallback;
	unsigned int *seeds = main_halo2_storage.random;

	return seeds ? &seeds[1] : &fallback;
}

/* K random_next_real */
static real particles_halo2_random_real(
	unsigned int *seed)
{
	return (real)main_halo2_random(seed) * PARTICLES_HALO2_SEED_SCALE;
}

/* K random_real_between */
static real particles_halo2_random_between(
	unsigned int *seed,
	real lower,
	real upper)
{
	return lower + (upper - lower) * particles_halo2_random_real(seed);
}

/* K random_index */
static short particles_halo2_random_index(
	unsigned int *seed,
	short range)
{
	return (short)((main_halo2_random(seed) * (unsigned int)range) >> 16);
}

/* K random_unit_vector (random_numbers.cpp) */
static void particles_halo2_random_unit_vector(
	unsigned int *seed,
	real_vector3d *result)
{
	short index = (short)((main_halo2_random(seed) * RANDOM_HALO2_UNIT_VECTOR_COUNT) >> 16);

	result->i = random_halo2_unit_vectors[index][0];
	result->j = random_halo2_unit_vectors[index][1];
	result->k = random_halo2_unit_vectors[index][2];
}

/* ---------- private code: vectors */

/* K matrix3x3_apply_to_vector @retail 0x143070 (its sums' order) */
static void rotation_halo2_apply(
	struct rotation_halo2 const *matrix,
	real_vector3d const *vector,
	real_vector3d *out)
{
	real_vector3d v = *vector;
	real i, j, k;

	i = matrix->up.i * v.k;
	i += matrix->left.i * v.j;
	i += matrix->forward.i * v.i;
	j = matrix->up.j * v.k;
	j += matrix->forward.j * v.i;
	j += matrix->left.j * v.j;
	k = matrix->up.k * v.k;
	k += matrix->forward.k * v.i;
	k += matrix->left.k * v.j;
	out->i = i;
	out->j = j;
	out->k = k;
}

/* K matrix3x3_concatenate (matrix_products.cpp): right's axes turned by
left's */
static void rotation_halo2_concatenate(
	struct rotation_halo2 const *right,
	struct rotation_halo2 const *left,
	struct rotation_halo2 *out)
{
	struct rotation_halo2 a = *right, b = *left;

	out->forward.i = a.forward.i * b.forward.i + a.left.i * b.forward.j + a.up.i * b.forward.k;
	out->forward.j = a.forward.j * b.forward.i + a.left.j * b.forward.j + a.up.j * b.forward.k;
	out->forward.k = a.forward.k * b.forward.i + a.left.k * b.forward.j + a.up.k * b.forward.k;
	out->left.i = a.forward.i * b.left.i + a.left.i * b.left.j + a.up.i * b.left.k;
	out->left.j = a.forward.j * b.left.i + a.left.j * b.left.j + a.up.j * b.left.k;
	out->left.k = a.forward.k * b.left.i + a.left.k * b.left.j + a.up.k * b.left.k;
	out->up.i = a.forward.i * b.up.i + a.left.i * b.up.j + a.up.i * b.up.k;
	out->up.j = a.forward.j * b.up.i + a.left.j * b.up.j + a.up.j * b.up.k;
	out->up.k = a.forward.k * b.up.i + a.left.k * b.up.j + a.up.k * b.up.k;
}

/* K matrix3x3_from_euler_angles (matrix_products.cpp), roll 0 */
static void rotation_halo2_from_yaw_pitch(
	real yaw,
	real pitch,
	struct rotation_halo2 *out)
{
	real cos_pitch = (real)cos(pitch), sin_pitch = (real)sin(pitch);
	real cos_yaw = (real)cos(yaw), sin_yaw = (real)sin(yaw);
	real cos_roll = 1.0f, sin_roll = 0.0f;

	out->forward.i = cos_yaw * cos_pitch;
	out->forward.j = sin_yaw * cos_pitch;
	out->forward.k = sin_pitch;
	out->left.i = 0.0f - cos_yaw * sin_roll * sin_pitch - sin_yaw * cos_roll;
	out->left.j = cos_yaw * cos_roll - sin_yaw * sin_roll * sin_pitch;
	out->left.k = cos_pitch * sin_roll;
	out->up.i = sin_yaw * sin_roll - cos_yaw * cos_roll * sin_pitch;
	out->up.j = 0.0f - sin_yaw * cos_roll * sin_pitch - cos_yaw * sin_roll;
	out->up.k = cos_pitch * cos_roll;
}

/* (ours: K's rsqrtss estimate, exact) */
static void particles_halo2_normalize_fast(
	real_vector3d *v)
{
	real squared = v->i * v->i + v->j * v->j + v->k * v->k;

	if (squared != 0.0f)
	{
		real inverse = 1.0f / (real)sqrt(squared);

		v->i *= inverse;
		v->j *= inverse;
		v->k *= inverse;
	}
}

/* K vector3f_normalize_or_default (polygon_clip_and_projection.cpp) */
static void particles_halo2_normalize_or_default(
	real_vector3d *vector,
	real_vector3d const *fallback)
{
	real length = (real)sqrt(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

	if (!(fabsf(length) < PARTICLES_HALO2_EPSILON))
	{
		real inverse = 1.0f / length;

		vector->i = vector->i * inverse;
		vector->j = inverse * vector->j;
		vector->k = inverse * vector->k;
	}
	else
	{
		*vector = *fallback;
	}
}

/* K vector3f_get_any_perpendicular @retail (vector_angle_and_perpendicular.cpp) */
static void particles_halo2_any_perpendicular(
	real_vector3d const *vector,
	real_vector3d *out)
{
	real abs_i = fabsf(vector->i), abs_j = fabsf(vector->j), abs_k = fabsf(vector->k);

	if (abs_j >= abs_i && abs_k >= abs_i)
	{
		out->i = 0.0f;
		out->j = vector->k;
		out->k = 0.0f - vector->j;
	}
	else if (abs_k >= abs_j)
	{
		out->i = 0.0f - vector->k;
		out->j = 0.0f;
		out->k = vector->i;
	}
	else
	{
		out->i = vector->j;
		out->j = 0.0f - vector->i;
		out->k = 0.0f;
	}
}

static void particles_halo2_cross(
	real_vector3d const *a,
	real_vector3d const *b,
	real_vector3d *out)
{
	real_vector3d r;

	r.i = a->j * b->k - a->k * b->j;
	r.j = a->k * b->i - a->i * b->k;
	r.k = a->i * b->j - a->j * b->i;
	*out = r;
}

/* K particle_estimate_distance (particle_motion_rules.cpp): a square root
from the float's bits */
static real particles_halo2_estimate_distance(
	real squared)
{
	long bits;
	real estimate;

	memcpy(&bits, &squared, sizeof(bits));
	bits = (bits >> 1) + PARTICLES_HALO2_SQUARE_ROOT_EXPONENT_BIAS;
	memcpy(&estimate, &bits, sizeof(estimate));
	return estimate;
}

/* ---------- private code: tags */

/* K particle_get_tag_interface @retail 0x137bd0 over
visual_effects_particle_interfaces.cpp: the prt3's or the PRTM's fields */
static boolean particle_tag_halo2_read(
	long tag_index,
	struct particle_tag_halo2 *tag)
{
	memset(tag, 0, sizeof(*tag));
	tag->impact_effect.index = NONE;
	tag->death_effect.index = NONE;
	if (tag_index == NONE)
		return FALSE;
	if (cache_files_halo2_tag_is_group(tag_index, PARTICLE_HALO2_GROUP_TAG))
	{
		struct particle_definition_halo2 const *particle = cache_files_halo2_tag_get(PARTICLE_HALO2_GROUP_TAG, tag_index);
		struct tag_function_header_halo2 const *header;

		if (!particle)
			return FALSE;
		tag->flags = particle->flags;
		tag->impact_effect = particle->impact_effect;
		tag->death_effect = particle->death_effect;
		tag->marker_names = &particle->marker_names;
		tag->particle_systems = &particle->particle_systems;
		/* K s_function_data::get_range_maximum of the size */
		header = particle->size.function_size > 0 && particle->size.function_address ?
			(struct tag_function_header_halo2 const *)xbox_pointer(particle->size.function_address) : NULL;
		if (header)
		{
			boolean scalar = !(header->flags & PARTICLES_HALO2_FUNCTION_OUTPUT_KIND_MASK);
			real minimum = scalar ? header->output.bounds.minimum : 0.0f;
			real maximum = scalar ? header->output.bounds.maximum : 1.0f;

			tag->maximum_size = minimum > maximum ? minimum : maximum;
		}
		return TRUE;
	}
	if (cache_files_halo2_tag_is_group(tag_index, PARTICLE_MODEL_HALO2_GROUP_TAG))
	{
		struct particle_model_definition_halo2 const *model =
			cache_files_halo2_tag_get(PARTICLE_MODEL_HALO2_GROUP_TAG, tag_index);

		if (!model)
			return FALSE;
		tag->flags = model->flags;
		tag->impact_effect = model->impact_effect;
		tag->death_effect = model->death_effect;
		tag->marker_names = &model->marker_names;
		tag->particle_systems = &model->particle_systems;
		tag->maximum_size = 1.0f;
		return TRUE;
	}
	return FALSE;
}

static boolean particle_tag_halo2_test(
	struct particle_tag_halo2 const *tag,
	long bit)
{
	return (tag->flags >> bit) & 1;
}

/* K s_function_data::get_range_maximum */
static real particle_property_halo2_range_maximum(
	struct particle_property_halo2 const *property)
{
	struct tag_function_header_halo2 const *header = property->function_size > 0 && property->function_address ?
		(struct tag_function_header_halo2 const *)xbox_pointer(property->function_address) : NULL;
	boolean scalar;
	real minimum, maximum;

	if (!header)
		return 0.0f;
	scalar = !(header->flags & PARTICLES_HALO2_FUNCTION_OUTPUT_KIND_MASK);
	minimum = scalar ? header->output.bounds.minimum : 0.0f;
	maximum = scalar ? header->output.bounds.maximum : 1.0f;
	return minimum > maximum ? minimum : maximum;
}

/* ---------- private code: properties and inputs */

static struct tag_function_data_halo2 const *particle_property_halo2_function(
	struct particle_property_halo2 const *property)
{
	return (struct tag_function_data_halo2 const *)&property->function_size;
}

static real particle_property_halo2_input(
	real const *values,
	short index)
{
	return index >= 0 && index < PARTICLE_INPUT_HALO2_COUNT ? values[index] : 0.0f;
}

/* K particle_evaluate_scalar_property @retail 0x246cd0 */
real particle_property_halo2_scalar(
	struct particle_property_halo2 const *property,
	real const *values)
{
	struct tag_function_data_halo2 const *function = particle_property_halo2_function(property);
	real result = tag_function_halo2_evaluate_fraction(function, particle_property_halo2_input(values, property->input_index),
		particle_property_halo2_input(values, property->range_index));

	result = tag_function_halo2_scale_to_bounds(function, result);
	if (property->modifier_index != NONE && property->modifier_index >= 0 &&
		property->modifier_index < PARTICLE_INPUT_HALO2_COUNT)
	{
		switch (property->modifier)
		{
		case _particle_modifier_halo2_add:
			result = values[property->modifier_index] + result;
			break;
		case _particle_modifier_halo2_multiply:
			result = values[property->modifier_index] * result;
			break;
		}
	}
	return result;
}

/* K particle_evaluate_color_property @retail 0x246d80 */
void particle_property_halo2_color(
	struct particle_property_halo2 const *property,
	real const *values,
	real *rgb)
{
	struct tag_function_data_halo2 const *function = particle_property_halo2_function(property);
	struct tag_function_header_halo2 const *header = function->size > 0 && function->address ?
		(struct tag_function_header_halo2 const *)xbox_pointer(function->address) : NULL;
	real range = header && (header->flags & PARTICLES_HALO2_FUNCTION_TWO_RANGES_FLAG) ?
		particle_property_halo2_input(values, property->range_index) : 0.0f;
	real input = header && header->type != PARTICLES_HALO2_FUNCTION_CONSTANT ?
		particle_property_halo2_input(values, property->input_index) : 0.0f;
	real result = tag_function_halo2_evaluate_fraction(function, input, range);

	if (property->modifier_index != NONE && property->modifier_index >= 0 &&
		property->modifier_index < PARTICLE_INPUT_HALO2_COUNT)
	{
		switch (property->modifier)
		{
		case _particle_modifier_halo2_add:
			result = values[property->modifier_index] + result;
			break;
		case _particle_modifier_halo2_multiply:
			result = values[property->modifier_index] * result;
			break;
		}
	}
	tag_function_halo2_color(function, result, rgb);
}

/* K particle_emitter_get_rate @retail 0x247100: per second */
static real particle_emitter_halo2_rate(
	struct particle_emitter_definition_halo2 const *definition,
	real const *values)
{
	return particle_property_halo2_scalar(&definition->rate, values) * PARTICLES_HALO2_RATE_INTERVALS_PER_SECOND;
}

static real particles_halo2_wrap_phase(
	real phase)
{
	real wrapped = phase - (real)(long)phase;

	if (wrapped < 0.0f)
		wrapped += 1.0f;
	return wrapped;
}

/* K particle_evaluate_input (particle_property_inputs.cpp, @retail 0x248df0) */
static real particle_input_halo2_evaluate(
	long input_index,
	struct particle_system_halo2 *system,
	struct particle_location_halo2 const *location,
	struct particle_halo2 const *particle)
{
	real result = 0.0f;

	switch (input_index)
	{
	case _particle_input_halo2_age:
		if (particle)
			result = particle->normalized_age;
		break;
	case _particle_input_halo2_system_age_at_birth:
		if (particle)
			result = particle->system_age_at_birth;
		break;
	case _particle_input_halo2_random_0:
	case _particle_input_halo2_random_1:
		if (particle)
			result = particle->random_seeds[input_index - _particle_input_halo2_random_0] * PARTICLES_HALO2_SEED_SCALE;
		break;
	case _particle_input_halo2_random_2:
	case _particle_input_halo2_random_3:
		if (particle)
			result = particle->random_seeds[input_index - (_particle_input_halo2_random_2 - 2)] * PARTICLES_HALO2_SEED_SCALE;
		break;
	case _particle_input_halo2_system_age:
		if (system)
			result = system->normalized_age;
		break;
	case _particle_input_halo2_system_random_0:
	case _particle_input_halo2_system_random_1:
		if (system)
			result = system->random[input_index - _particle_input_halo2_system_random_0];
		break;
	case _particle_input_halo2_distance_fade:
		if (location)
			result = location->distance_fade;
		break;
	case _particle_input_halo2_game_time:
	{
		struct main_halo2_game_time const *time = main_halo2_game_time();

		if (time)
			result = (real)time->game_time * time->seconds_per_tick;
		break;
	}
	case _particle_input_halo2_effect_scale_a:
	case _particle_input_halo2_effect_scale_b:
		if (system && system->effect_index != NONE)
		{
			struct effect_halo2 const *effect = effect_halo2_get(system->effect_index);

			if (effect)
				result = input_index == _particle_input_halo2_effect_scale_a ? effect->scale_a : effect->scale_b;
		}
		break;
	case _particle_input_halo2_rotation:
		if (particle)
			result = particles_halo2_wrap_phase(particle->rotation_phase);
		break;
	case _particle_input_halo2_rotation_along_view:
	case _particle_input_halo2_rotation_across_view:
		if (particle && location)
		{
			real_vector3d view, axis;

			view.i = particle->position.x - particles_halo2_globals.camera_position.x;
			view.j = particle->position.y - particles_halo2_globals.camera_position.y;
			view.k = particle->position.z - particles_halo2_globals.camera_position.z;
			particles_halo2_normalize_fast(&view);
			if (input_index == _particle_input_halo2_rotation_along_view)
			{
				axis = particles_halo2_globals.camera_forward;
				result = particles_halo2_wrap_phase((view.i * axis.i + view.j * axis.j + view.k * axis.k) *
					particle->rotation_phase);
			}
			else
			{
				particles_halo2_cross(&particles_halo2_globals.camera_up, &particles_halo2_globals.camera_forward, &axis);
				result = particles_halo2_wrap_phase((axis.k * view.k + axis.j * view.j + axis.i * view.i) *
					particle->rotation_phase);
			}
		}
		break;
	case _particle_input_halo2_location_random:
		if (location)
			result = location->random * PARTICLES_HALO2_LOCATION_RANDOM_SCALE;
		break;
	}
	return result;
}

/* K particle_evaluate_inputs @retail 0x173ba0: the inputs of the mask's
bits, lowest first */
static void particle_inputs_halo2_evaluate(
	unsigned long mask,
	struct particle_system_halo2 *system,
	struct particle_location_halo2 const *location,
	struct particle_halo2 const *particle,
	real *values)
{
	long index;

	for (index = 0; mask && index < PARTICLE_INPUT_HALO2_COUNT; index++)
	{
		if (mask & (1UL << index))
		{
			mask &= ~(1UL << index);
			values[index] = particle_input_halo2_evaluate(index, system, location, particle);
		}
	}
}

void particle_input_cache_halo2_clear(
	struct particle_input_cache_halo2 *cache)
{
	memset(cache->values, 0, sizeof(cache->values));
	cache->mask = 0;
	cache->system = NULL;
	cache->location = NULL;
	cache->particle = NULL;
}

/* K s_particle_input_cache::particle_inputs_ensure @retail 0x173c10 */
void particle_input_cache_halo2_ensure(
	struct particle_input_cache_halo2 *cache,
	unsigned long mask)
{
	particle_inputs_halo2_evaluate(~cache->mask & mask, cache->system, cache->location, cache->particle, cache->values);
	cache->mask |= mask;
}

/* the cache pointed at a particle: its inputs cleared if it changed */
static void particle_input_cache_halo2_set_particle(
	struct particle_input_cache_halo2 *cache,
	struct particle_halo2 *particle)
{
	if (particle != cache->particle)
	{
		cache->particle = particle;
		cache->mask &= ~(unsigned long)PARTICLE_INPUTS_HALO2_OF_PARTICLE;
	}
}

/* ---------- private code: definitions */

static struct particle_emitter_definition_halo2 *particle_system_halo2_emitter_definition(
	struct effect_particle_system_definition_halo2 const *definition,
	long index)
{
	return definition ? TAG_BLOCK_HALO2_GET(&definition->emitters, index, struct particle_emitter_definition_halo2) : NULL;
}

static boolean particle_system_halo2_flag(
	struct particle_system_halo2 const *system,
	long bit)
{
	return (system->flags >> bit) & 1;
}

static boolean particle_definition_halo2_flag(
	struct effect_particle_system_definition_halo2 const *definition,
	long bit)
{
	return (definition->flags >> bit) & 1;
}

/* ---------- private code: locations and emitters */

/* K particle_emitter_clear_particles @retail 0x2483b0 */
static void particle_emitter_halo2_clear_particles(
	struct particle_emitter_halo2 *emitter)
{
	long index = emitter->first_particle_index;

	while (index != NONE)
	{
		struct particle_halo2 *particle = particle_halo2_get(index);
		long next = particle ? particle->next_index : NONE;

		data_halo2_datum_delete(main_halo2_storage.particles, index);
		index = next;
	}
	emitter->particle_count = 0;
	emitter->first_particle_index = NONE;
}

/* K particle_location_link_emitter @retail 0x2483f0 and
particle_system_link_location @retail 0x248d90: at the end of a list of
records whose next index is at +0xC (locations) or +8 (emitters) */
static void particle_emitter_halo2_link(
	long emitter_index,
	long *first_index,
	long *last_index)
{
	struct particle_emitter_halo2 *emitter = particle_emitter_halo2_get(emitter_index);

	emitter->next_index = NONE;
	if (*first_index == NONE)
		*first_index = emitter_index;
	if (*last_index != NONE)
		particle_emitter_halo2_get(*last_index)->next_index = emitter_index;
	*last_index = emitter_index;
}

static void particle_location_halo2_link(
	long location_index,
	long *first_index,
	long *last_index)
{
	struct particle_location_halo2 *location = particle_location_halo2_get(location_index);

	location->next_index = NONE;
	if (*first_index == NONE)
		*first_index = location_index;
	if (*last_index != NONE)
		particle_location_halo2_get(*last_index)->next_index = location_index;
	*last_index = location_index;
}

/* K particle_location_create @retail 0x248620 */
static long particle_location_halo2_create(
	void)
{
	long index = main_halo2_storage.particle_locations ? data_halo2_datum_new(main_halo2_storage.particle_locations) : NONE;
	struct particle_location_halo2 *location;

	if (index == NONE || !(location = particle_location_halo2_get(index)))
		return NONE;
	location->first_emitter_index = NONE;
	location->last_emitter_index = NONE;
	location->next_index = NONE;
	location->position.x = location->position.y = location->position.z = 0.0f;
	location->bounds_center = location->position;
	location->bounds_radius = PARTICLES_HALO2_LOCATION_INITIAL_RADIUS;
	location->distance_fade = 1.0f;
	location->last_visible_frame = particles_halo2_globals.frame_number;
	location->random = (unsigned char)particles_halo2_random_index(particles_halo2_local_seed(),
		PARTICLES_HALO2_LOCATION_RANDOM_RANGE);
	return index;
}

/* K particle_location_delete @retail 0x2486e0 */
static void particle_location_halo2_delete(
	long location_index)
{
	struct particle_location_halo2 *location = particle_location_halo2_get(location_index);
	long index = location ? location->first_emitter_index : NONE;

	while (index != NONE)
	{
		struct particle_emitter_halo2 *emitter = particle_emitter_halo2_get(index);
		long next = emitter ? emitter->next_index : NONE;

		if (emitter)
			particle_emitter_halo2_clear_particles(emitter);
		data_halo2_datum_delete(main_halo2_storage.particle_emitters, index);
		index = next;
	}
	data_halo2_datum_delete(main_halo2_storage.particle_locations, location_index);
}

/* K particle_location_count_particles @retail 0x248d50 */
static long particle_location_halo2_count_particles(
	struct particle_location_halo2 const *location)
{
	long index = location->first_emitter_index;
	long count = 0;

	while (index != NONE)
	{
		struct particle_emitter_halo2 const *emitter = particle_emitter_halo2_get(index);

		if (!emitter)
			break;
		count += emitter->particle_count;
		index = emitter->next_index;
	}
	return count;
}

/* K particle_emitter_set_transform @retail 0x2477b0 */
static void particle_emitter_halo2_set_transform(
	struct particle_emitter_definition_halo2 const *definition,
	struct particle_emitter_halo2 *emitter,
	struct transform_halo2 const *source)
{
	real_vector3d offset, local;

	if (!source)
		return;
	emitter->rotation.forward = source->forward;
	emitter->rotation.left = source->left;
	emitter->rotation.up = source->up;
	emitter->position = source->position;
	local.i = definition->offset[0];
	local.j = definition->offset[1];
	local.k = definition->offset[2];
	rotation_halo2_apply(&emitter->rotation, &local, &offset);
	if (!(fabsf(definition->pitch_offset) < PARTICLES_HALO2_EPSILON) ||
		!(fabsf(definition->yaw_offset) < PARTICLES_HALO2_EPSILON))
	{
		struct rotation_halo2 turn;

		rotation_halo2_from_yaw_pitch(definition->yaw_offset, definition->pitch_offset, &turn);
		rotation_halo2_concatenate(&emitter->rotation, &turn, &emitter->rotation);
	}
	emitter->position.x += offset.i;
	emitter->position.y += offset.j;
	emitter->position.z += offset.k;
}

/* ---------- private code: births */

/* K particle_initialize_from_shape @retail 0x249170: the lifetime, spin,
place and direction in the emitter's frame, then the speed */
static void particle_halo2_initialize_from_shape(
	real const *inputs,
	struct particle_halo2 *particle,
	struct particle_emitter_definition_halo2 const *definition,
	struct particle_system_halo2 const *system)
{
	unsigned int *seed = particles_halo2_local_seed();
	real lifetime = particle_property_halo2_scalar(&definition->lifetime, inputs);
	real speed_squared;

	particle->inverse_lifetime = 1.0f / (lifetime > PARTICLES_HALO2_SHORTEST_LIFETIME ? lifetime :
		PARTICLES_HALO2_SHORTEST_LIFETIME);
	particle->rotation_rate = particle_property_halo2_scalar(&definition->rotation_rate, inputs) *
		(1.0f / PARTICLES_HALO2_DEGREES_PER_TURN);
	switch (definition->shape)
	{
	case _particle_emitter_shape_halo2_point:
	{
		real azimuth = particles_halo2_random_real(seed) * PARTICLES_HALO2_RADIANS_PER_TURN;
		real angle = particle_property_halo2_scalar(&definition->angle, inputs) * PARTICLES_HALO2_RADIANS_PER_DEGREE;
		real polar = particles_halo2_random_real(seed) * angle;
		real radial = (real)sin(polar);

		particle->position.x = particle->position.y = particle->position.z = 0.0f;
		particle->velocity.i = (real)cos(polar);
		particle->velocity.j = (real)sin(azimuth) * radial;
		particle->velocity.k = (real)cos(azimuth) * radial;
		break;
	}
	case _particle_emitter_shape_halo2_ring_outward:
	{
		real azimuth = particles_halo2_random_between(seed, 0.0f, PARTICLES_HALO2_RADIANS_PER_TURN);
		real radius = particle_property_halo2_scalar(&definition->radius, inputs);

		particle->velocity.i = 0.0f;
		particle->velocity.j = (real)sin(azimuth);
		particle->velocity.k = (real)cos(azimuth);
		particle->position.x = 0.0f;
		particle->position.y = particle->velocity.j * radius;
		particle->position.z = particle->velocity.k * radius;
		break;
	}
	case _particle_emitter_shape_halo2_sphere_outward:
	{
		real radius = particle_property_halo2_scalar(&definition->radius, inputs);

		particles_halo2_random_unit_vector(seed, &particle->velocity);
		particle->position.x = particle->velocity.i * radius;
		particle->position.y = particle->velocity.j * radius;
		particle->position.z = particle->velocity.k * radius;
		break;
	}
	case _particle_emitter_shape_halo2_sphere_inward:
	{
		real_vector3d direction;
		real radius;

		particles_halo2_random_unit_vector(seed, &direction);
		radius = particle_property_halo2_scalar(&definition->radius, inputs);
		particle->position.x = direction.i * radius;
		particle->position.y = direction.j * radius;
		particle->position.z = direction.k * radius;
		particle->velocity.i = -direction.i;
		particle->velocity.j = -direction.j;
		particle->velocity.k = -direction.k;
		break;
	}
	case _particle_emitter_shape_halo2_ring_cone:
	{
		real azimuth = particles_halo2_random_real(seed) * PARTICLES_HALO2_RADIANS_PER_TURN;
		real polar = particle_property_halo2_scalar(&definition->angle, inputs) * PARTICLES_HALO2_RADIANS_PER_DEGREE;
		real radius = particle_property_halo2_scalar(&definition->radius, inputs);
		real sine = (real)sin(azimuth), cosine = (real)cos(azimuth), radial;

		particle->position.x = 0.0f;
		particle->position.y = sine * radius;
		particle->position.z = cosine * radius;
		radial = (real)sin(polar);
		particle->velocity.i = (real)cos(polar);
		particle->velocity.j = sine * radial;
		particle->velocity.k = cosine * radial;
		break;
	}
	case _particle_emitter_shape_halo2_sphere_cone:
	{
		real azimuth = particles_halo2_random_real(seed) * PARTICLES_HALO2_RADIANS_PER_TURN;
		real angle = particle_property_halo2_scalar(&definition->angle, inputs) * PARTICLES_HALO2_RADIANS_PER_DEGREE;
		real polar = particles_halo2_random_real(seed) * angle;
		real radial = (real)sin(polar);
		real radius = particle_property_halo2_scalar(&definition->radius, inputs);
		real_vector3d direction;

		particle->velocity.i = (real)cos(polar);
		particle->velocity.j = (real)sin(azimuth) * radial;
		particle->velocity.k = (real)cos(azimuth) * radial;
		particles_halo2_random_unit_vector(seed, &direction);
		particle->position.x = direction.i * radius;
		particle->position.y = direction.j * radius;
		particle->position.z = direction.k * radius;
		break;
	}
	case _particle_emitter_shape_halo2_area_edge:
	{
		struct effect_halo2 const *effect = system->effect_index != NONE ? effect_halo2_get(system->effect_index) : NULL;
		real half_width = effect ? effect->spawn_half_width : 0.0f;
		real half_height = effect ? effect->spawn_half_height : 0.0f;
		real polar = particle_property_halo2_scalar(&definition->angle, inputs) * PARTICLES_HALO2_RADIANS_PER_DEGREE;
		boolean vertical_edge = (real)(long)(main_halo2_random(seed) & 1) == 0.0f;
		real sign;

		particle->position.x = 0.0f;
		particle->velocity.i = (real)cos(polar);
		main_halo2_random(seed);
		sign = ((unsigned char)(*seed >> 16) & 1) ? -1.0f : 1.0f;
		if (vertical_edge)
		{
			particle->position.y = half_width * sign;
			particle->position.z = particles_halo2_random_between(seed, -half_height, half_height);
			particle->velocity.j = (real)sin(polar) * sign;
			particle->velocity.k = 0.0f;
		}
		else
		{
			particle->position.y = particles_halo2_random_between(seed, -half_width, half_width);
			particle->position.z = half_height * sign;
			particle->velocity.j = 0.0f;
			particle->velocity.k = (real)sin(polar) * sign;
		}
		break;
	}
	case _particle_emitter_shape_halo2_area:
	{
		struct effect_halo2 const *effect = system->effect_index != NONE ? effect_halo2_get(system->effect_index) : NULL;
		real half_width = effect ? effect->spawn_half_width : 0.0f;
		real half_height = effect ? effect->spawn_half_height : 0.0f;
		real azimuth = particles_halo2_random_real(seed) * PARTICLES_HALO2_RADIANS_PER_TURN;
		real polar = particle_property_halo2_scalar(&definition->angle, inputs) * PARTICLES_HALO2_RADIANS_PER_DEGREE;
		real radial = (real)sin(polar);

		particle->position.x = 0.0f;
		particle->position.y = particles_halo2_random_between(seed, -half_width, half_width);
		particle->position.z = particles_halo2_random_between(seed, -half_height, half_height);
		particle->velocity.i = (real)cos(polar);
		particle->velocity.j = (real)sin(azimuth) * radial;
		particle->velocity.k = (real)cos(azimuth) * radial;
		break;
	}
	case _particle_emitter_shape_halo2_disc:
	{
		real azimuth = particles_halo2_random_real(seed) * PARTICLES_HALO2_RADIANS_PER_TURN;
		real radius = particle_property_halo2_scalar(&definition->radius, inputs);
		real distance = particles_halo2_random_real(seed) * radius;

		particle->position.x = 0.0f;
		particle->position.y = (real)sin(azimuth) * distance;
		particle->position.z = (real)cos(azimuth) * distance;
		particle->velocity.i = 0.0f;
		particle->velocity.j = 0.0f;
		particle->velocity.k = 1.0f;
		break;
	}
	case _particle_emitter_shape_halo2_line:
	default:
	{
		real azimuth = particles_halo2_random_real(seed) * PARTICLES_HALO2_RADIANS_PER_TURN;
		real angle = particle_property_halo2_scalar(&definition->angle, inputs) * PARTICLES_HALO2_RADIANS_PER_DEGREE;
		real polar = particles_halo2_random_real(seed) * angle;
		real radial = (real)sin(polar);
		real radius = particle_property_halo2_scalar(&definition->radius, inputs);

		particle->position.x = 0.0f;
		particle->position.y = particles_halo2_random_between(seed, -radius, radius);
		particle->velocity.i = (real)cos(polar);
		particle->velocity.j = (real)sin(azimuth) * radial;
		particle->velocity.k = (real)cos(azimuth) * radial;
		particle->position.z = 0.0f;
		break;
	}
	}
	speed_squared = particle->velocity.i * particle->velocity.i + particle->velocity.j * particle->velocity.j +
		particle->velocity.k * particle->velocity.k;
	if (speed_squared != 0.0f)
		particles_halo2_normalize_fast(&particle->velocity);
	{
		real speed = particle_property_halo2_scalar(&definition->speed, inputs);

		particle->velocity.i *= speed;
		particle->velocity.j *= speed;
		particle->velocity.k *= speed;
	}
}

/* K particle_initialize_at_point @retail 0x249aa0 */
static void particle_halo2_initialize_at_point(
	struct particle_emitter_definition_halo2 const *definition,
	struct particle_halo2 *particle,
	real_point3d const *position,
	real const *inputs,
	real_vector3d const *velocity)
{
	real lifetime = particle_property_halo2_scalar(&definition->lifetime, inputs);
	real speed_squared = velocity->i * velocity->i + velocity->j * velocity->j + velocity->k * velocity->k;

	particle->inverse_lifetime = 1.0f / (lifetime > PARTICLES_HALO2_SHORTEST_LIFETIME ? lifetime :
		PARTICLES_HALO2_SHORTEST_LIFETIME);
	particle->rotation_rate = particle_property_halo2_scalar(&definition->rotation_rate, inputs) *
		(1.0f / PARTICLES_HALO2_DEGREES_PER_TURN);
	particle->position = *position;
	particle->velocity = *velocity;
	if (speed_squared > PARTICLES_HALO2_MINIMUM_SPEED * PARTICLES_HALO2_MINIMUM_SPEED)
	{
		real scale = particle_property_halo2_scalar(&definition->speed, inputs) * (1.0f / (real)sqrt(speed_squared));

		particle->velocity.i = scale * particle->velocity.i;
		particle->velocity.j *= scale;
		particle->velocity.k *= scale;
	}
}

/* the four seeds a particle keeps, and the rest of a birth's start
(particle_spawning.cpp, both births) */
static struct particle_halo2 *particle_halo2_new_at_head(
	struct particle_emitter_halo2 *emitter,
	long *particle_index)
{
	unsigned int *seed = particles_halo2_local_seed();
	struct particle_halo2 *particle;
	long i;

	*particle_index = main_halo2_storage.particles ? data_halo2_datum_new(main_halo2_storage.particles) : NONE;
	if (*particle_index == NONE || !(particle = particle_halo2_get(*particle_index)))
	{
		particles_halo2_globals.counts.births_failed++;
		return NULL;
	}
	particle->next_index = emitter->first_particle_index;
	emitter->first_particle_index = *particle_index;
	particle->flags &= PARTICLE_HALO2_COLLISION_COUNTDOWN_MASK | PARTICLE_HALO2_CREATED_FLAG;
	particle->flags |= PARTICLE_HALO2_CREATED_FLAG;
	particle->flags = (unsigned short)((particle->flags & ~PARTICLE_HALO2_COLLISION_COUNTDOWN_MASK) |
		(((unsigned short)particles_halo2_random_index(seed, PARTICLE_HALO2_COLLISION_TEST_INTERVAL) & 7) <<
		PARTICLE_HALO2_COLLISION_COUNTDOWN_SHIFT));
	particle->normalized_age = 0.0f;
	for (i = 0; i < PARTICLE_HALO2_RANDOM_SEED_COUNT; i++)
		particle->random_seeds[i] = (unsigned short)(long)(particles_halo2_random_real(seed) * 65535.0f);
	particles_halo2_globals.counts.particles_born++;
	return particle;
}

/* K particle_emitter_spawn_at_point @retail 0x247fd0 and the child
systems of particle_emitter_spawn_from_shape @retail 0x247950: each
particle tag's systems, linked under the emitting system, each with the
particle's lifetime */
static void particle_halo2_create_children(
	struct particle_system_halo2 *emitting_system,
	struct effect_particle_system_definition_halo2 const *system_definition,
	long particle_index,
	struct particle_halo2 const *particle)
{
	struct particle_tag_halo2 tag;
	long child;

	if (!particle_tag_halo2_read(system_definition->particle_tag_index, &tag) || !tag.particle_systems)
		return;
	for (child = 0; child < tag.particle_systems->count; child++)
	{
		struct effect_particle_system_definition_halo2 const *child_definition =
			TAG_BLOCK_HALO2_GET(tag.particle_systems, child, struct effect_particle_system_definition_halo2);
		long child_index = child_definition ? particle_system_halo2_create(child_definition, emitting_system->effect_index,
			system_definition->particle_tag_index, (short)child, NONE) : NONE;
		struct particle_system_halo2 *child_system;

		if (child_index == NONE || !(child_system = particle_system_halo2_get(child_index)))
			continue;
		particle_system_halo2_link(child_index, &emitting_system->first_child_index, &emitting_system->last_child_index);
		child_system->parent = (unsigned long)xbox_address(emitting_system);
		child_system->parent_particle_index = particle_index;
		child_system->flags |= 1U << _particle_system_halo2_is_emitting_bit;
		child_system->normalized_age = 0.0f;
		{
			real lifetime = particle->inverse_lifetime > 0.0f ? 1.0f / particle->inverse_lifetime : 0.0f;

			child_system->inverse_lifetime = lifetime > 0.0f ? 1.0f / lifetime : 1.0f;
		}
		particles_halo2_globals.counts.child_systems_created++;
	}
}

/* K particle_emitter_spawn_from_shape @retail 0x247950 (both particle tags
have no birth effect) */
static void particle_emitter_halo2_spawn_from_shape(
	struct particle_system_halo2 *emitting_system,
	struct particle_emitter_definition_halo2 const *spawn_definition,
	unsigned long packed_color,
	real step_fraction,
	real step_time,
	real position_scale,
	struct particle_emitter_halo2 *emitter,
	struct particle_input_cache_halo2 *inputs)
{
	struct effect_particle_system_definition_halo2 *system_definition =
		particle_system_halo2_find_definition(emitting_system);
	struct effect_halo2 const *effect = emitting_system->effect_index != NONE ?
		effect_halo2_get(emitting_system->effect_index) : NULL;
	struct particle_halo2 *particle;
	long particle_index;

	if (effect && ((effect->flags >> _effect_halo2_is_hidden_bit) & 1))
		return;
	if (!system_definition || !(particle = particle_halo2_new_at_head(emitter, &particle_index)))
		return;
	particle->system_age_at_birth = emitting_system->normalized_age;
	particle_input_cache_halo2_set_particle(inputs, particle);
	particle_inputs_halo2_evaluate(~inputs->mask & PARTICLE_INPUTS_HALO2_OF_PARTICLE, inputs->system, inputs->location,
		inputs->particle, inputs->values);
	inputs->mask |= PARTICLE_INPUTS_HALO2_OF_PARTICLE;
	particle_halo2_initialize_from_shape(inputs->values, particle, spawn_definition, emitting_system);
	particle->position.x = position_scale * particle->position.x;
	particle->position.y = position_scale * particle->position.y;
	particle->position.z = position_scale * particle->position.z;
	particle->normalized_age += step_fraction * step_time * particle->inverse_lifetime;
	if (system_definition->coordinate_system == _particle_halo2_world_space)
	{
		static real_vector3d const zero = { { 0.0f, 0.0f, 0.0f } };
		real_vector3d const *effect_velocity = effect ? &effect->velocity : &zero;
		real previous_weight = 1.0f - step_fraction;
		real_point3d blend;
		real_vector3d offset;

		blend.x = emitter->position.x * step_fraction;
		blend.x += emitter->previous_position.x * previous_weight;
		blend.y = emitter->previous_position.y * previous_weight;
		blend.y += emitter->position.y * step_fraction;
		blend.z = emitter->previous_position.z * previous_weight;
		blend.z += emitter->position.z * step_fraction;
		offset.i = particle->position.x;
		offset.j = particle->position.y;
		offset.k = particle->position.z;
		rotation_halo2_apply(&emitter->rotation, &offset, &offset);
		particle->position.x = blend.x + offset.i;
		particle->position.y = blend.y + offset.j;
		particle->position.z = blend.z + offset.k;
		rotation_halo2_apply(&emitter->rotation, &particle->velocity, &particle->velocity);
		/* world space discs need a surface within a unit above */
		if (spawn_definition->shape == _particle_emitter_shape_halo2_disc)
		{
			real_point3d probe = particle->position;
			real_vector3d down = { { 0.0f, 0.0f, -PARTICLES_HALO2_DISC_PROBE_HEIGHT } };
			struct collision_halo2_result collision;

			probe.z += PARTICLES_HALO2_DISC_PROBE_HEIGHT;
			memset(&collision, 0, sizeof(collision));
			if (collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_MASK, &probe, &down, NONE, &collision))
			{
				particle->position.x = collision.point.x + collision.plane.n.i * PARTICLES_HALO2_DISTANCE_FROM_SURFACE;
				particle->position.y = collision.point.y + collision.plane.n.j * PARTICLES_HALO2_DISTANCE_FROM_SURFACE;
				particle->position.z = collision.point.z + collision.plane.n.k * PARTICLES_HALO2_DISTANCE_FROM_SURFACE;
				particle->flags |= PARTICLE_HALO2_AT_REST_FLAG | PARTICLE_HALO2_TOUCHES_SURFACE_FLAG;
				particle->velocity = collision.plane.n;
			}
			else
			{
				particle->flags |= PARTICLE_HALO2_DEAD_FLAG;
			}
		}
		if (particle_definition_halo2_flag(system_definition, _effect_particle_system_halo2_inherits_velocity_bit))
		{
			particle->velocity.i += effect_velocity->i;
			particle->velocity.j = effect_velocity->j + particle->velocity.j;
			particle->velocity.k = effect_velocity->k + particle->velocity.k;
		}
	}
	else
	{
		real remaining = (1.0f - step_fraction) * step_time;

		particle->position.x = particle->velocity.i * remaining + particle->position.x;
		particle->position.y = particle->velocity.j * remaining + particle->position.y;
		particle->position.z = particle->velocity.k * remaining + particle->position.z;
	}
	particle->color = packed_color;
	emitter->particle_count++;
	particle_halo2_create_children(emitting_system, system_definition, particle_index, particle);
}

/* K s_particle_emitter_datum::particle_emitter_update_emission @retail
0x247470: the emitter follows its source, then the births due */
static void particle_emitter_halo2_update_emission(
	struct particle_emitter_halo2 *emitter,
	real time_step,
	struct particle_system_halo2 *system,
	struct particle_emitter_definition_halo2 const *definition,
	struct particle_input_cache_halo2 *inputs,
	struct transform_halo2 const *source,
	unsigned long color)
{
	struct effect_particle_system_definition_halo2 *system_definition = particle_system_halo2_find_definition(system);
	real position_scale = 1.0f;

	emitter->previous_position = emitter->position;
	if (source)
	{
		real_vector3d offset, local;

		if (particle_system_halo2_flag(system, _particle_system_halo2_is_in_sky_bit))
			position_scale = source->scale;
		emitter->rotation.forward = source->forward;
		emitter->rotation.left = source->left;
		emitter->rotation.up = source->up;
		emitter->position = source->position;
		emitter->position.x *= position_scale;
		emitter->position.y *= position_scale;
		emitter->position.z *= position_scale;
		local.i = definition->offset[0];
		local.j = definition->offset[1];
		local.k = definition->offset[2];
		rotation_halo2_apply(&emitter->rotation, &local, &offset);
		if (!(fabsf(definition->pitch_offset - 0.0f) < PARTICLES_HALO2_EPSILON) ||
			!(fabsf(definition->yaw_offset - 0.0f) < PARTICLES_HALO2_EPSILON))
		{
			struct rotation_halo2 turn;

			rotation_halo2_from_yaw_pitch(definition->yaw_offset, definition->pitch_offset, &turn);
			rotation_halo2_concatenate(&emitter->rotation, &turn, &emitter->rotation);
		}
		emitter->position.x += offset.i;
		emitter->position.y += offset.j;
		emitter->position.z += offset.k;
	}
	/* K particle_definition_accrues_only_when_empty @retail 0x173b80 */
	if (!system_definition ||
		!particle_definition_halo2_flag(system_definition, _effect_particle_system_halo2_recycles_particles_bit) ||
		emitter->first_particle_index == NONE)
	{
		emitter->emission_accumulator += particle_emitter_halo2_rate(definition, inputs->values) * time_step;
	}
	if (emitter->emission_accumulator + PARTICLES_HALO2_EPSILON >= 1.0f)
	{
		real step_fraction, fraction_increment;

		if (particle_system_halo2_flag(system, _particle_system_halo2_has_previous_emission_bit) && system_definition &&
			particle_definition_halo2_flag(system_definition, _effect_particle_system_halo2_spreads_births_bit))
		{
			fraction_increment = 1.0f / emitter->emission_accumulator;
			step_fraction = 0.0f;
		}
		else
		{
			fraction_increment = 0.0f;
			step_fraction = 1.0f;
			time_step = 0.0f;
		}
		while (emitter->emission_accumulator + PARTICLES_HALO2_EPSILON >= 1.0f)
		{
			emitter->emission_accumulator -= 1.0f;
			particle_emitter_halo2_spawn_from_shape(system, definition, color, step_fraction, time_step, position_scale,
				emitter, inputs);
			step_fraction += fraction_increment;
		}
	}
}

/* K the camera's distance to a location (g_camera_observer_cameras' first
user's view; ours: particles_halo2_view_set's camera, else the first local
player's eyes); FALSE without a camera */
static boolean particles_halo2_camera(
	real_point3d *position,
	real *field_of_view_ratio)
{
	long player_index;

	if (particles_halo2_globals.has_view)
	{
		*position = particles_halo2_globals.camera_position;
		*field_of_view_ratio = particles_halo2_globals.field_of_view_ratio;
		return TRUE;
	}
	for (player_index = players_halo2_next_index(NONE); player_index != NONE;
		player_index = players_halo2_next_index(player_index))
	{
		struct player_halo2 const *player = player_halo2_get(player_index);

		if (player && player->user_index != NONE && player->unit_index != NONE && object_halo2_get(player->unit_index))
		{
			unit_halo2_eye_position(player->unit_index, position);
			*field_of_view_ratio = 1.0f;
			return TRUE;
		}
	}
	return FALSE;
}

/* K particle_location_update_emitters @retail 0x248970: the location's
fade by the camera's distance, then its emitters in definition order,
missing ones added */
static void particle_location_halo2_update_emitters(
	struct particle_location_halo2 *location,
	boolean for_first_person,
	real time_step,
	struct particle_system_halo2 *system,
	struct particle_input_cache_halo2 *inputs,
	struct transform_halo2 const *source)
{
	struct effect_particle_system_definition_halo2 *definition = particle_system_halo2_find_definition(system);
	long emitter_index = location->first_emitter_index;
	long emitter_definition_index;

	if (!definition)
		return;
	location->position = source->position;
	location->for_first_person = (unsigned char)for_first_person;
	if (!for_first_person)
	{
		real_point3d camera;
		real ratio;

		location->distance_fade = 0.0f;
		if (particles_halo2_camera(&camera, &ratio))
		{
			real dx = location->position.x - camera.x;
			real dy = location->position.y - camera.y;
			real dz = location->position.z - camera.z;
			real view_distance = (real)sqrt(dx * dx + dy * dy + dz * dz) * ratio;
			real fade = 0.0f;

			/* (K: 1 while a cutscene plays) */
			if (view_distance > definition->near_distance && definition->far_distance > view_distance)
			{
				if (definition->near_fade_range + definition->near_distance > view_distance)
					fade = (view_distance - definition->near_distance) * definition->near_fade_scale;
				else if (view_distance > definition->far_distance - definition->far_fade_range)
					fade = (definition->far_distance - view_distance) * definition->far_fade_scale;
				else
					fade = 1.0f;
			}
			if (particle_system_halo2_flag(system, _particle_system_halo2_is_in_sky_bit) && fade < 1.0f)
				fade = 1.0f;
			if (fade > location->distance_fade)
				location->distance_fade = fade;
		}
	}
	else
	{
		location->distance_fade = 1.0f;
	}
	inputs->values[_particle_input_halo2_distance_fade] = location->distance_fade;
	for (emitter_definition_index = 0; emitter_definition_index < definition->emitters.count; emitter_definition_index++)
	{
		struct particle_emitter_halo2 *emitter;

		if (emitter_index == NONE)
		{
			emitter_index = main_halo2_storage.particle_emitters ? data_halo2_datum_new(main_halo2_storage.particle_emitters) :
				NONE;
			if (emitter_index == NONE)
				break;
			emitter = particle_emitter_halo2_get(emitter_index);
			emitter->next_index = NONE;
			emitter->particle_count = 0;
			emitter->first_particle_index = NONE;
			emitter->emission_accumulator = 0.0f;
			particle_emitter_halo2_link(emitter_index, &location->first_emitter_index, &location->last_emitter_index);
		}
		emitter = particle_emitter_halo2_get(emitter_index);
		if (!emitter)
			break;
		particle_emitter_halo2_update_emission(emitter, time_step, system,
			particle_system_halo2_emitter_definition(definition, emitter_definition_index), inputs, source, system->color);
		emitter_index = emitter->next_index;
	}
}

/* ---------- private code: events of a particle */

/* K particle_get_effect_scale @retail 0x246eb0 */
static real particle_halo2_effect_scale(
	struct particle_halo2 const *particle)
{
	real scale = (real)sqrt(particle->velocity.i * particle->velocity.i + particle->velocity.j * particle->velocity.j +
		particle->velocity.k * particle->velocity.k) - PARTICLES_HALO2_EFFECT_SPEED_THRESHOLD;

	if (scale < 0.0f)
		return 0.0f;
	return scale > 1.0f ? 1.0f : scale;
}

/* K particle_trigger_effect @retail 0x246e60 with particle_spawn_effect
@retail 0x246fa0, particle_play_sound @retail 0x247000 and
particle_play_material_effects @retail 0x247070 */
static void particle_halo2_trigger_effect(
	struct particle_halo2 const *particle,
	long particle_tag_index,
	unsigned long group,
	long tag_index,
	struct particle_impact_halo2 const *impact)
{
	if (tag_index == NONE)
		return;
	switch (group)
	{
	case EFFECT_HALO2_GROUP_TAG:
	{
		/* K particle_build_effect_markers @retail 0x246f10 */
		static real_vector3d const up = { { 0.0f, 0.0f, 1.0f } };
		static real_vector3d const down = { { 0.0f, 0.0f, -1.0f } };
		real scale = particle_halo2_effect_scale(particle);

		if (impact)
		{
			effects_halo2_new_from_impact(&impact->position, &impact->direction, &impact->normal, tag_index, scale, scale, NULL,
				FALSE);
		}
		else
		{
			real_vector3d direction = particle->velocity;

			particles_halo2_normalize_or_default(&direction, &down);
			effects_halo2_new_from_impact(&particle->position, &direction, &up, tag_index, scale, scale, NULL, FALSE);
		}
		break;
	}
	case SOUND_HALO2_GROUP_TAG:
	{
		static real_vector3d const forward = { { 1.0f, 0.0f, 0.0f } };

		sound_halo2_play_at_position(tag_index, NONE, &particle->position, &forward, particle_halo2_effect_scale(particle));
		break;
	}
	case MATERIAL_EFFECTS_HALO2_GROUP_TAG:
		/* K particle_play_material_effects @retail 0x247070: a hit's
		response, always the smallest of the hits' sizes */
		if (impact)
		{
			struct particle_tag_halo2 tag;
			long variant = particle_tag_halo2_read(particle_tag_index, &tag) &&
				particle_tag_halo2_test(&tag, _particle_halo2_uses_first_material_variant_bit) ? 0 : NONE;

			material_effects_halo2_play(tag_index, NONE, _material_effect_halo2_impact_size_0, variant, impact->material_index,
				&impact->position, &impact->normal, &impact->direction, particle_halo2_effect_scale(particle));
		}
		break;
	}
}

/* K particle_on_death @retail 0x248340 */
static void particle_halo2_on_death(
	struct particle_system_halo2 *system,
	struct particle_halo2 *particle,
	struct particle_emitter_halo2 *emitter)
{
	struct effect_particle_system_definition_halo2 *definition = particle_system_halo2_find_definition(system);
	struct particle_tag_halo2 tag;

	if (definition && particle_tag_halo2_read(definition->particle_tag_index, &tag) && tag.death_effect.index != NONE)
	{
		particles_halo2_globals.counts.death_effects++;
		particle_halo2_trigger_effect(particle, definition->particle_tag_index, tag.death_effect.group_tag,
			tag.death_effect.index, NULL);
	}
	particle->next_index = NONE;
	emitter->particle_count--;
	particles_halo2_globals.counts.particles_died++;
}

/* ---------- private code: motion rules */

/* a rule's property (K reads the pointer with each kind's fixed count) */
static struct particle_property_halo2 const *particle_motion_rule_halo2_property(
	struct particle_motion_rule_halo2 const *rule,
	long index)
{
	struct particle_motion_parameter_halo2 const *parameter =
		TAG_BLOCK_HALO2_GET(&rule->properties, index, struct particle_motion_parameter_halo2);

	return parameter ? &parameter->property : NULL;
}

static real particle_motion_rule_halo2_value(
	struct particle_motion_rule_halo2 const *rule,
	long index,
	real const *values)
{
	struct particle_property_halo2 const *property = particle_motion_rule_halo2_property(rule, index);

	return property ? particle_property_halo2_scalar(property, values) : 0.0f;
}

/* the shared part of the rules: a cache for the system, the inputs every
particle shares, and the constant properties */
static void particle_motion_rule_halo2_begin(
	struct particle_motion_rule_halo2 const *rule,
	struct particle_system_halo2 *system,
	struct particle_input_cache_halo2 *cache,
	real *values,
	long count)
{
	unsigned long remaining = rule->constant_mask;
	unsigned long requested = rule->input_mask & PARTICLE_INPUTS_HALO2_SHARED;
	long i;

	particle_input_cache_halo2_clear(cache);
	cache->system = system;
	particle_inputs_halo2_evaluate(requested, cache->system, cache->location, cache->particle, cache->values);
	cache->mask |= requested;
	for (i = 0; i < count && remaining; i++)
	{
		if (remaining & (1UL << i))
		{
			values[i] = particle_motion_rule_halo2_value(rule, i, cache->values);
			remaining &= ~(1UL << i);
		}
	}
}

static void particle_motion_rule_halo2_particle_inputs(
	struct particle_motion_rule_halo2 const *rule,
	struct particle_input_cache_halo2 *cache,
	struct particle_halo2 *particle)
{
	unsigned long requested = rule->input_mask & PARTICLE_INPUTS_HALO2_OF_PARTICLE;

	particle_input_cache_halo2_set_particle(cache, particle);
	particle_inputs_halo2_evaluate(requested & ~cache->mask, cache->system, cache->location, cache->particle, cache->values);
	cache->mask |= requested;
}

static boolean particle_halo2_moves(
	struct particle_halo2 const *particle)
{
	return !((unsigned char)particle->flags & (PARTICLE_HALO2_DEAD_FLAG | PARTICLE_HALO2_AT_REST_FLAG)) &&
		particle->normalized_age <= 1.0f;
}

/* K particle_apply_gravity_and_drag @retail 0x2b8e10 */
static void particle_halo2_apply_gravity_and_drag(
	struct particle_motion_rule_halo2 const *rule,
	struct particle_system_halo2 *system,
	long first,
	real step_seconds)
{
	struct particle_input_cache_halo2 cache;
	real values[PARTICLES_HALO2_GRAVITY_PROPERTIES] = { 0.0f, 0.0f, 0.0f };
	float const *physics = main_halo2_storage.physics;
	real gravity = physics ? physics[0] : PARTICLES_HALO2_DEFAULT_GRAVITY;
	long next = first;

	particle_motion_rule_halo2_begin(rule, system, &cache, values, PARTICLES_HALO2_GRAVITY_PROPERTIES);
	while (next != NONE)
	{
		struct particle_halo2 *particle = particle_halo2_get(next);
		real linear, angular;
		long j;

		if (!particle)
			break;
		next = particle->next_index;
		if (!particle_halo2_moves(particle))
			continue;
		particle_motion_rule_halo2_particle_inputs(rule, &cache, particle);
		for (j = 0; j < PARTICLES_HALO2_GRAVITY_PROPERTIES; j++)
			if (!(rule->constant_mask & (1UL << j)))
				values[j] = particle_motion_rule_halo2_value(rule, j, cache.values);
		linear = values[1] * step_seconds;
		angular = values[2] * step_seconds;
		linear = linear < 0.0f ? 0.0f : (linear > 1.0f ? 1.0f : linear);
		angular = angular < 0.0f ? 0.0f : (angular > 1.0f ? 1.0f : angular);
		particle->velocity.k -= gravity * values[0] * step_seconds;
		particle->velocity.i *= 1.0f - linear;
		particle->velocity.j *= 1.0f - linear;
		particle->velocity.k *= 1.0f - linear;
		particle->rotation_rate *= 1.0f - angular;
	}
}

/* K particle_apply_wind @retail 0x2ba100 (ours: the level's wind is zero,
the gust's spin still runs) */
static void particle_halo2_apply_wind(
	struct particle_motion_rule_halo2 const *rule,
	struct particle_system_halo2 *system,
	long first,
	real step_seconds)
{
	struct particle_input_cache_halo2 cache;
	real values[PARTICLES_HALO2_WIND_PROPERTIES] = { 0.0f, 0.0f, 0.0f };
	struct main_halo2_game_time const *time = main_halo2_game_time();
	long next = first;

	particle_motion_rule_halo2_begin(rule, system, &cache, values, PARTICLES_HALO2_WIND_PROPERTIES);
	while (next != NONE)
	{
		struct particle_halo2 *particle = particle_halo2_get(next);
		real_vector3d wind = { { 0.0f, 0.0f, 0.0f } };
		real seconds, noise, amount, linear;
		long j;

		if (!particle)
			break;
		next = particle->next_index;
		if (!particle_halo2_moves(particle))
			continue;
		particle_motion_rule_halo2_particle_inputs(rule, &cache, particle);
		for (j = 0; j < PARTICLES_HALO2_WIND_PROPERTIES; j++)
			if (!(rule->constant_mask & (1UL << j)))
				values[j] = particle_motion_rule_halo2_value(rule, j, cache.values);
		/* K game_time_clock_tick_count() * device_tick_length() */
		seconds = time ? (real)time->game_time * time->seconds_per_tick : 0.0f;
		noise = curve_halo2_periodic(PARTICLES_HALO2_NOISE_SMOOTH_CURVE, seconds + values[1] * step_seconds);
		amount = (noise - 0.5f) * step_seconds;
		particle->rotation_rate += amount * values[2];
		linear = amount * values[0];
		particle->velocity.i += wind.i * linear;
		particle->velocity.j += wind.j * linear;
		particle->velocity.k += wind.k * linear;
	}
}

/* K particle_resolve_collisions @retail 0x2b9060: a sweep from a step
behind over twelve steps; a hit in its first sixth bounces the particle,
starts its impact effect once a contact, and can end it */
static void particle_halo2_resolve_collisions(
	struct particle_motion_rule_halo2 const *rule,
	struct particle_system_halo2 *system,
	long first,
	real step_seconds,
	unsigned long collision_mode)
{
	struct effect_particle_system_definition_halo2 *definition = particle_system_halo2_find_definition(system);
	struct particle_input_cache_halo2 cache;
	struct particle_tag_halo2 tag;
	real values[PARTICLES_HALO2_COLLISION_PROPERTIES] = { 0.0f, 0.0f };
	unsigned long remaining = rule->constant_mask;
	unsigned long hits_structure = collision_mode & (1UL << _particles_halo2_hit_structure_bit);
	unsigned long flags;
	long next = first, i;

	if (!definition || !particle_tag_halo2_read(definition->particle_tag_index, &tag))
		return;
	/* only constant properties are read (K: the bits cleared here stay
	cleared at a hit, so varying ones stay zero) */
	particle_input_cache_halo2_clear(&cache);
	cache.system = system;
	particle_inputs_halo2_evaluate(rule->input_mask & PARTICLE_INPUTS_HALO2_SHARED, cache.system, NULL, NULL, cache.values);
	cache.mask |= rule->input_mask & PARTICLE_INPUTS_HALO2_SHARED;
	for (i = 0; i < PARTICLES_HALO2_COLLISION_PROPERTIES && remaining; i++)
	{
		if (remaining & (1UL << i))
		{
			values[i] = particle_motion_rule_halo2_value(rule, i, cache.values);
			remaining &= ~(1UL << i);
		}
	}
	/* the query's flags (ours: no fog planes or objects in the trace yet) */
	flags = COLLISION_HALO2_ENTERING_SOLID_FLAG + (hits_structure != 0);
	if (hits_structure)
		flags |= COLLISION_HALO2_INSTANCES_FLAG;
	while (next != NONE)
	{
		struct particle_halo2 *particle = particle_halo2_get(next);
		unsigned short countdown;

		if (!particle)
			break;
		next = particle->next_index;
		if ((particle->flags & (PARTICLE_HALO2_DEAD_FLAG | PARTICLE_HALO2_AT_REST_FLAG)) || !(particle->normalized_age <= 1.0f))
			continue;
		countdown = (unsigned short)(particle->flags >> PARTICLE_HALO2_COLLISION_COUNTDOWN_SHIFT);
		if (countdown == 0)
		{
			struct collision_halo2_result collision;
			real_vector3d displacement, sweep;
			real_point3d start;

			particle_motion_rule_halo2_particle_inputs(rule, &cache, particle);
			if (!(collision_mode & (1UL << _particles_halo2_test_collision_bit)) && !hits_structure &&
				!(collision_mode & (1UL << _particles_halo2_hit_fog_planes_bit)) &&
				!(collision_mode & (1UL << _particles_halo2_hit_scenery_bit)))
			{
				particle->flags &= (unsigned short)~PARTICLE_HALO2_TOUCHES_SURFACE_FLAG;
				continue;
			}
			displacement.i = particle->velocity.i * step_seconds;
			displacement.j = particle->velocity.j * step_seconds;
			displacement.k = particle->velocity.k * step_seconds;
			sweep.i = displacement.i * PARTICLES_HALO2_COLLISION_SWEEP_STEPS;
			sweep.j = displacement.j * PARTICLES_HALO2_COLLISION_SWEEP_STEPS;
			sweep.k = displacement.k * PARTICLES_HALO2_COLLISION_SWEEP_STEPS;
			start.x = particle->position.x - displacement.i;
			start.y = particle->position.y - displacement.j;
			start.z = particle->position.z - displacement.k;
			memset(&collision, 0, sizeof(collision));
			if ((flags & COLLISION_HALO2_LEVEL_FLAG) && collision_halo2_trace_line(flags, &start, &sweep, NONE, &collision))
			{
				if (PARTICLES_HALO2_IMMEDIATE_IMPACT_FRACTION > collision.t)
				{
					real_vector3d const *normal = &collision.plane.n;
					real keep = 1.0f - values[0];
					real dot = particle->velocity.i * normal->i + particle->velocity.j * normal->j +
						particle->velocity.k * normal->k;
					real_vector3d perpendicular, tangent;
					struct particle_impact_halo2 impact;

					perpendicular.i = dot * normal->i;
					perpendicular.j = dot * normal->j;
					perpendicular.k = dot * normal->k;
					tangent.i = particle->velocity.i - perpendicular.i;
					tangent.j = particle->velocity.j - perpendicular.j;
					tangent.k = particle->velocity.k - perpendicular.k;
					particle->position.x = normal->i * PARTICLES_HALO2_DISTANCE_FROM_SURFACE + collision.point.x;
					particle->position.y = normal->j * PARTICLES_HALO2_DISTANCE_FROM_SURFACE + collision.point.y;
					particle->position.z = normal->k * PARTICLES_HALO2_DISTANCE_FROM_SURFACE + collision.point.z;
					/* K particle_impact_set @retail 0x2ba3e0 */
					{
						static real_vector3d const down = { { 0.0f, 0.0f, -1.0f } };

						impact.material_index = collision.material_type;
						impact.position = particle->position;
						impact.direction = particle->velocity;
						particles_halo2_normalize_or_default(&impact.direction, &down);
						impact.normal = *normal;
					}
					particle->velocity.i = tangent.i * keep - perpendicular.i * values[1];
					particle->velocity.j = tangent.j * keep - perpendicular.j * values[1];
					particle->velocity.k = tangent.k * keep - perpendicular.k * values[1];
					particle->rotation_rate *= keep;
					particles_halo2_globals.counts.collisions++;
					if (!(particle->flags & PARTICLE_HALO2_TOUCHES_SURFACE_FLAG))
					{
						if (definition->location_mode != _effect_location_halo2_first_person && tag.impact_effect.index != NONE)
						{
							particles_halo2_globals.counts.impact_effects++;
							particle_halo2_trigger_effect(particle, definition->particle_tag_index, tag.impact_effect.group_tag,
								tag.impact_effect.index, &impact);
						}
						particle->flags |= PARTICLE_HALO2_TOUCHES_SURFACE_FLAG;
					}
					if (normal->k > PARTICLES_HALO2_FLOOR_NORMAL_MINIMUM_Z)
						particle->flags |= PARTICLE_HALO2_ON_FLOOR_FLAG;
					else
						particle->flags &= (unsigned short)~PARTICLE_HALO2_ON_FLOOR_FLAG;
					if ((collision.type == _collision_halo2_hit_level || collision.type == _collision_halo2_hit_instance) &&
						particle_tag_halo2_test(&tag, _particle_halo2_dies_on_surface_bit))
					{
						particle->flags |= PARTICLE_HALO2_DEAD_FLAG;
					}
				}
				else
				{
					particle->flags &= PARTICLE_HALO2_FLAGS_MASK;
				}
			}
			else
			{
				particle->flags = (unsigned short)((particle->flags & (PARTICLE_HALO2_FLAGS_MASK &
					~PARTICLE_HALO2_TOUCHES_SURFACE_FLAG)) | (PARTICLE_HALO2_COLLISION_TEST_INTERVAL <<
					PARTICLE_HALO2_COLLISION_COUNTDOWN_SHIFT));
			}
		}
		else
		{
			particle->flags = (unsigned short)((particle->flags & PARTICLE_HALO2_FLAGS_MASK) |
				((countdown - 1) << PARTICLE_HALO2_COLLISION_COUNTDOWN_SHIFT));
		}
	}
}

/* K particle_find_nearest_neighbor @retail 0x2b9670 */
static struct particle_halo2 *particle_halo2_nearest_neighbor(
	struct particle_halo2 const *particle,
	long index)
{
	struct particle_halo2 *result = NULL;
	real closest = 0.0f;

	while (index != NONE)
	{
		struct particle_halo2 *other = particle_halo2_get(index);
		real dx, dy, dz, distance_squared;

		if (!other)
			break;
		index = other->next_index;
		if (other == particle)
			continue;
		dx = particle->position.x - other->position.x;
		dy = particle->position.y - other->position.y;
		dz = particle->position.z - other->position.z;
		distance_squared = dx * dx + dy * dy + dz * dz;
		if (distance_squared < closest || !result)
		{
			result = other;
			closest = distance_squared;
		}
	}
	return result;
}

/* K s_particle_motion_rule::particle_apply_flocking @retail 0x2b9b10 with
particle_add_spacing_force @retail 0x2b9750, particle_add_alignment_force
@retail 0x2b98b0 and particle_add_obstacle_avoidance @retail 0x2b9a00 */
static void particle_halo2_apply_flocking(
	struct particle_motion_rule_halo2 const *rule,
	struct particle_location_halo2 const *location,
	long first,
	real step_seconds,
	struct particle_system_halo2 *system)
{
	struct particle_input_cache_halo2 cache;
	long next = first;

	particle_input_cache_halo2_clear(&cache);
	cache.system = system;
	particle_inputs_halo2_evaluate(rule->input_mask & PARTICLE_INPUTS_HALO2_SHARED, cache.system, NULL, NULL, cache.values);
	cache.mask |= rule->input_mask & PARTICLE_INPUTS_HALO2_SHARED;
	while (next != NONE)
	{
		struct particle_halo2 *particle = particle_halo2_get(next);
		struct particle_halo2 *nearest;
		real minimum_speed, maximum_speed, maximum_change, attraction_strength, attraction_radius, squared;
		real_vector3d change = { { 0.0f, 0.0f, 0.0f } }, previous;

		if (!particle)
			break;
		particle_motion_rule_halo2_particle_inputs(rule, &cache, particle);
		next = particle->next_index;
		nearest = particle_halo2_nearest_neighbor(particle, first);
		minimum_speed = particle_motion_rule_halo2_value(rule, 6, cache.values);
		maximum_speed = particle_motion_rule_halo2_value(rule, 7, cache.values);
		maximum_change = particle_motion_rule_halo2_value(rule, 8, cache.values);
		if (nearest)
		{
			real radius = particle_motion_rule_halo2_value(rule, 0, cache.values);
			real strength = particle_motion_rule_halo2_value(rule, 1, cache.values);
			real alignment = particle_motion_rule_halo2_value(rule, 4, cache.values);

			if (!(fabsf(strength) < PARTICLES_HALO2_SPACING_STRENGTH_THRESHOLD))
			{
				real_vector3d delta;
				real bounded = radius > PARTICLES_HALO2_MINIMUM_SPACING ? radius : PARTICLES_HALO2_MINIMUM_SPACING;
				real ratio, scale;

				delta.i = particle->position.x - nearest->position.x;
				delta.j = particle->position.y - nearest->position.y;
				delta.k = particle->position.z - nearest->position.z;
				ratio = particles_halo2_estimate_distance(delta.i * delta.i + delta.j * delta.j + delta.k * delta.k) / bounded;
				delta.i = -delta.i;
				delta.j = -delta.j;
				delta.k = -delta.k;
				particles_halo2_normalize_fast(&delta);
				scale = ratio < 1.0f ? 0.0f - ratio * strength : strength;
				change.i += delta.i * scale;
				change.j += delta.j * scale;
				change.k += delta.k * scale;
			}
			{
				real_vector3d heading = particle->velocity, other = nearest->velocity;

				particles_halo2_normalize_fast(&heading);
				particles_halo2_normalize_fast(&other);
				change.i += (heading.i - other.i) * alignment;
				change.j += (heading.j - other.j) * alignment;
				change.k += (heading.k - other.k) * alignment;
			}
		}
		attraction_strength = particle_motion_rule_halo2_value(rule, 3, cache.values);
		attraction_radius = particle_motion_rule_halo2_value(rule, 2, cache.values);
		if (attraction_radius > 0.0f)
		{
			real_vector3d delta;
			real amount;

			delta.i = location->position.x - particle->position.x;
			delta.j = location->position.y - particle->position.y;
			delta.k = location->position.z - particle->position.z;
			amount = particles_halo2_estimate_distance(delta.i * delta.i + delta.j * delta.j + delta.k * delta.k) /
				attraction_radius * attraction_strength;
			particles_halo2_normalize_fast(&delta);
			change.i += delta.i * amount;
			change.j += delta.j * amount;
			change.k += delta.k * amount;
		}
		{
			real distance = particle_motion_rule_halo2_value(rule, 5, cache.values);
			real_vector3d direction = particle->velocity;
			struct collision_halo2_result collision;

			particles_halo2_normalize_fast(&direction);
			direction.i *= distance;
			direction.j *= distance;
			direction.k *= distance;
			memset(&collision, 0, sizeof(collision));
			if (collision_halo2_trace_line(COLLISION_HALO2_LEVEL_GEOMETRY_MASK, &particle->position, &direction, NONE,
				&collision))
			{
				change.i += collision.plane.n.i;
				change.j += collision.plane.n.j;
				change.k += collision.plane.n.k;
			}
		}
		change.i *= step_seconds;
		change.j *= step_seconds;
		change.k *= step_seconds;
		squared = change.k * change.k + change.j * change.j + change.i * change.i;
		if (particles_halo2_estimate_distance(squared) > maximum_change)
		{
			particles_halo2_normalize_fast(&change);
			change.i *= maximum_change;
			change.j *= maximum_change;
			change.k *= maximum_change;
		}
		previous.i = particle->velocity.i * PARTICLES_HALO2_FLOCKING_PREVIOUS_WEIGHT;
		previous.j = particle->velocity.j * PARTICLES_HALO2_FLOCKING_PREVIOUS_WEIGHT;
		previous.k = particle->velocity.k * PARTICLES_HALO2_FLOCKING_PREVIOUS_WEIGHT;
		particle->velocity.i = (particle->velocity.i + change.i) * PARTICLES_HALO2_FLOCKING_NEW_WEIGHT + previous.i;
		particle->velocity.j = (particle->velocity.j + change.j) * PARTICLES_HALO2_FLOCKING_NEW_WEIGHT + previous.j;
		particle->velocity.k = (particle->velocity.k + change.k) * PARTICLES_HALO2_FLOCKING_NEW_WEIGHT + previous.k;
		squared = particle->velocity.i * particle->velocity.i + particle->velocity.j * particle->velocity.j +
			particle->velocity.k * particle->velocity.k;
		if (squared > maximum_speed * maximum_speed)
		{
			particles_halo2_normalize_fast(&particle->velocity);
			particle->velocity.i *= maximum_speed;
			particle->velocity.j *= maximum_speed;
			particle->velocity.k *= maximum_speed;
		}
		else if (minimum_speed * minimum_speed > squared)
		{
			particles_halo2_normalize_fast(&particle->velocity);
			particle->velocity.i *= minimum_speed;
			particle->velocity.j *= minimum_speed;
			particle->velocity.k *= minimum_speed;
		}
	}
}

/* K particle_apply_motion_rules @retail 0x2ba3a0 with
particle_apply_motion_rule @retail 0x2b8da0 */
static void particle_halo2_apply_motion_rules(
	struct particle_motion_rules_halo2 const *rules,
	long first,
	struct particle_system_halo2 *system,
	struct particle_location_halo2 const *location,
	real step_seconds)
{
	long i;

	for (i = 0; i < rules->rules.count; i++)
	{
		struct particle_motion_rule_halo2 const *rule = TAG_BLOCK_HALO2_GET(&rules->rules, i, struct particle_motion_rule_halo2);

		if (!rule)
			break;
		switch (rule->kind)
		{
		case _particle_motion_rule_halo2_gravity_and_drag:
			particle_halo2_apply_gravity_and_drag(rule, system, first, step_seconds);
			break;
		case _particle_motion_rule_halo2_collisions:
			particle_halo2_resolve_collisions(rule, system, first, step_seconds, rules->collision_mode);
			break;
		case _particle_motion_rule_halo2_flocking:
			particle_halo2_apply_flocking(rule, location, first, step_seconds, system);
			break;
		case _particle_motion_rule_halo2_wind:
			particle_halo2_apply_wind(rule, system, first, step_seconds);
			break;
		}
	}
}

/* ---------- private code: the simulation */

struct particle_bounds_halo2
{
	real minimum_x, maximum_x, minimum_y, maximum_y, minimum_z, maximum_z;
};

/* K particle_emitter_update_particles @retail 0x247140 */
static void particle_emitter_halo2_update_particles(
	struct particle_emitter_halo2 *emitter,
	struct particle_system_halo2 *system,
	struct particle_location_halo2 *location,
	struct effect_particle_system_definition_halo2 const *definition,
	real dt,
	struct particle_bounds_halo2 *bounds,
	struct particle_emitter_definition_halo2 const *emitter_definition)
{
	struct particle_motion_rules_halo2 const *rules = emitter_definition && emitter_definition->motion_rules_index != NONE ?
		cache_files_halo2_tag_get(PARTICLE_PHYSICS_HALO2_GROUP_TAG, emitter_definition->motion_rules_index) : NULL;
	struct particle_tag_halo2 tag;
	struct particle_halo2 *previous = NULL;
	boolean expired = FALSE;
	long index;

	if (!particle_system_halo2_flag(system, _particle_system_halo2_simulates_particles_bit))
		return;
	particle_tag_halo2_read(definition->particle_tag_index, &tag);
	index = emitter->first_particle_index;
	while (index != NONE)
	{
		struct particle_halo2 *particle = particle_halo2_get(index);
		long next;

		if (!particle)
			break;
		next = particle->next_index;
		particle->normalized_age += particle->inverse_lifetime * dt;
		if (particle->normalized_age > 1.0f)
		{
			if (particle_system_halo2_flag(system, _particle_system_halo2_recycles_particles_bit) &&
				particle_system_halo2_flag(system, _particle_system_halo2_is_emitting_bit))
			{
				particle->normalized_age -= (real)(long)particle->normalized_age;
			}
			else if (particle_definition_halo2_flag(definition, _effect_particle_system_halo2_recycles_while_visible_bit) &&
				location->distance_fade > 0.0f)
			{
				particle->normalized_age -= (real)(long)particle->normalized_age;
			}
			else
			{
				particle->flags |= PARTICLE_HALO2_DEAD_FLAG;
				expired = TRUE;
			}
		}
		if (!(particle->flags & (PARTICLE_HALO2_DEAD_FLAG | PARTICLE_HALO2_AT_REST_FLAG)) && particle->normalized_age <= 1.0f)
		{
			if ((particle->flags & PARTICLE_HALO2_ON_FLOOR_FLAG) &&
				!(particle->velocity.i * particle->velocity.i + particle->velocity.j * particle->velocity.j +
				particle->velocity.k * particle->velocity.k > PARTICLES_HALO2_REST_SPEED_SQUARED))
			{
				particle->flags |= PARTICLE_HALO2_AT_REST_FLAG;
			}
			else
			{
				particle->position.x += particle->velocity.i * dt;
				particle->position.y += particle->velocity.j * dt;
				particle->position.z += particle->velocity.k * dt;
				particle->flags &= (unsigned short)~PARTICLE_HALO2_ON_FLOOR_FLAG;
				particle->rotation_phase += particle->rotation_rate * dt;
			}
		}
		else if ((particle->flags & PARTICLE_HALO2_AT_REST_FLAG) && particle_tag_halo2_test(&tag, _particle_halo2_dies_at_rest_bit))
		{
			particle->flags |= PARTICLE_HALO2_DEAD_FLAG;
		}
		if (!(particle->flags & PARTICLE_HALO2_DEAD_FLAG))
		{
			previous = particle;
			bounds->minimum_x = bounds->minimum_x > particle->position.x ? particle->position.x : bounds->minimum_x;
			bounds->minimum_y = bounds->minimum_y > particle->position.y ? particle->position.y : bounds->minimum_y;
			bounds->minimum_z = bounds->minimum_z > particle->position.z ? particle->position.z : bounds->minimum_z;
			bounds->maximum_x = bounds->maximum_x > particle->position.x ? bounds->maximum_x : particle->position.x;
			bounds->maximum_y = bounds->maximum_y > particle->position.y ? bounds->maximum_y : particle->position.y;
			bounds->maximum_z = bounds->maximum_z > particle->position.z ? bounds->maximum_z : particle->position.z;
		}
		else
		{
			particle_halo2_on_death(system, particle, emitter);
			data_halo2_datum_delete(main_halo2_storage.particles, index);
			if (previous)
				previous->next_index = next;
			else
				emitter->first_particle_index = next;
		}
		index = next;
	}
	if (rules && emitter->first_particle_index != NONE)
		particle_halo2_apply_motion_rules(rules, emitter->first_particle_index, system, location, dt);
	if (particle_definition_halo2_flag(definition, _effect_particle_system_halo2_stops_on_first_expiry_bit) && expired)
		system->flags &= (unsigned short)~(1U << _particle_system_halo2_simulates_particles_bit);
}

/* K s_effect_particle_system_definition::particle_location_update_particles
@retail 0x248750 */
static void particle_location_halo2_update_particles(
	struct effect_particle_system_definition_halo2 const *definition,
	struct particle_system_halo2 *system,
	real dt,
	struct particle_location_halo2 *location)
{
	struct particle_bounds_halo2 bounds;
	struct particle_tag_halo2 tag;
	real maximum_scale = 0.0f;
	real_vector3d half;
	long emitter_definition_index = 0;
	long index = location->first_emitter_index;

	bounds.minimum_x = bounds.maximum_x = location->position.x;
	bounds.minimum_y = bounds.maximum_y = location->position.y;
	bounds.minimum_z = bounds.maximum_z = location->position.z;
	while (index != NONE)
	{
		struct particle_emitter_halo2 *emitter = particle_emitter_halo2_get(index);
		struct particle_emitter_definition_halo2 const *emitter_definition =
			particle_system_halo2_emitter_definition(definition, emitter_definition_index);

		if (!emitter)
			break;
		if (emitter_definition)
		{
			real scale = particle_property_halo2_range_maximum(&emitter_definition->scale);

			if (scale > maximum_scale)
				maximum_scale = scale;
		}
		particle_emitter_halo2_update_particles(emitter, system, location, definition, dt, &bounds, emitter_definition);
		index = emitter->next_index;
		emitter_definition_index++;
	}
	if ((long)location->last_visible_frame + 1 < (long)particles_halo2_globals.frame_number &&
		!particle_system_halo2_flag(system, _particle_system_halo2_persists_offscreen_bit))
	{
		for (index = location->first_emitter_index; index != NONE;)
		{
			struct particle_emitter_halo2 *emitter = particle_emitter_halo2_get(index);

			if (!emitter)
				break;
			particle_emitter_halo2_clear_particles(emitter);
			index = emitter->next_index;
		}
	}
	location->bounds_center.x = (bounds.minimum_x + bounds.maximum_x) * 0.5f;
	location->bounds_center.y = (bounds.minimum_y + bounds.maximum_y) * 0.5f;
	location->bounds_center.z = (bounds.minimum_z + bounds.maximum_z) * 0.5f;
	half.i = bounds.maximum_x - location->bounds_center.x;
	half.j = bounds.maximum_y - location->bounds_center.y;
	half.k = bounds.maximum_z - location->bounds_center.z;
	particle_tag_halo2_read(definition->particle_tag_index, &tag);
	location->bounds_radius = tag.maximum_size * maximum_scale + (real)sqrt(half.i * half.i + half.j * half.j + half.k * half.k);
}

/* ---------- public code */

struct effect_particle_system_definition_halo2 *particle_system_halo2_find_definition(
	struct particle_system_halo2 const *system)
{
	if (!system || system->tag_index == NONE)
		return NULL;
	if (cache_files_halo2_tag_is_group(system->tag_index, EFFECT_HALO2_GROUP_TAG))
	{
		struct effect_definition_halo2 *effect = cache_files_halo2_tag_get(EFFECT_HALO2_GROUP_TAG, system->tag_index);
		struct effect_event_halo2 *event = effect ?
			TAG_BLOCK_HALO2_GET(&effect->events, system->event_index, struct effect_event_halo2) : NULL;

		return event ? TAG_BLOCK_HALO2_GET(&event->particle_systems, system->definition_index,
			struct effect_particle_system_definition_halo2) : NULL;
	}
	if (cache_files_halo2_tag_is_group(system->tag_index, PARTICLE_HALO2_GROUP_TAG) ||
		cache_files_halo2_tag_is_group(system->tag_index, PARTICLE_MODEL_HALO2_GROUP_TAG))
	{
		/* K: the parent's particle tag's systems (the parent's definition
		names the tag the system was made from) */
		struct particle_tag_halo2 tag;

		if (!particle_tag_halo2_read(system->tag_index, &tag) || !tag.particle_systems)
			return NULL;
		return TAG_BLOCK_HALO2_GET(tag.particle_systems, system->definition_index,
			struct effect_particle_system_definition_halo2);
	}
	/* (K: a breakable surface's, with the breakable surfaces) */
	return NULL;
}

void particle_system_halo2_emit_at_transform(
	struct particle_system_halo2 *system,
	struct particle_system_spawn_halo2 *spawn,
	struct transform_halo2 const *matrix,
	boolean for_first_person)
{
	struct particle_input_cache_halo2 cache;
	struct particle_location_halo2 *location;

	system->flags |= (1U << _particle_system_halo2_is_emitting_bit) | (1U << _particle_system_halo2_has_current_emission_bit);
	particle_input_cache_halo2_clear(&cache);
	if (spawn->location_index == NONE)
	{
		spawn->location_index = particle_location_halo2_create();
		if (spawn->location_index == NONE)
			return;
		particle_location_halo2_link(spawn->location_index, &system->first_location_index, &system->last_location_index);
		particle_location_halo2_get(spawn->location_index)->position = matrix->position;
	}
	system->normalized_age = (spawn->step_seconds + spawn->elapsed_seconds) * system->inverse_lifetime;
	location = particle_location_halo2_get(spawn->location_index);
	if (!location)
	{
		spawn->location_index = NONE;
		return;
	}
	cache.system = system;
	cache.location = location;
	particle_input_cache_halo2_ensure(&cache, PARTICLE_INPUTS_HALO2_ALL);
	particle_location_halo2_update_emitters(location, for_first_person, spawn->step_seconds, system, &cache, matrix);
	spawn->location_index = location->next_index;
}

void particle_location_halo2_move_emitters(
	long location_index,
	struct particle_system_halo2 *system,
	struct transform_halo2 const *matrix,
	boolean for_first_person)
{
	struct particle_location_halo2 *location = particle_location_halo2_get(location_index);
	struct effect_particle_system_definition_halo2 *definition = particle_system_halo2_find_definition(system);
	long index, definition_index = 0;

	if (!location || !definition)
		return;
	location->for_first_person = (unsigned char)for_first_person;
	for (index = location->first_emitter_index; index != NONE && definition_index < definition->emitters.count;
		definition_index++)
	{
		struct particle_emitter_halo2 *emitter = particle_emitter_halo2_get(index);

		if (!emitter)
			break;
		particle_emitter_halo2_set_transform(particle_system_halo2_emitter_definition(definition, definition_index), emitter,
			matrix);
		index = emitter->next_index;
	}
}

void particle_system_halo2_set_tint(
	struct particle_system_halo2 *system,
	unsigned long light_color,
	unsigned long surface_color)
{
	struct effect_particle_system_definition_halo2 *definition = particle_system_halo2_find_definition(system);
	struct particle_tag_halo2 tag;
	boolean uses_light, uses_surface;

	if (!definition || !particle_tag_halo2_read(definition->particle_tag_index, &tag))
		return;
	uses_light = particle_tag_halo2_test(&tag, _particle_halo2_uses_light_color_bit);
	uses_surface = particle_tag_halo2_test(&tag, _particle_halo2_uses_surface_color_bit);
	/* K unpack_color3f and pack_color3f (x8r8g8b8: alpha cleared) */
	if (uses_light || uses_surface)
	{
		real color[3];
		long i;

		for (i = 0; i < 3; i++)
		{
			real light = (real)((light_color >> (16 - 8 * i)) & 0xFF) * (1.0f / 255.0f);
			real surface = (real)((surface_color >> (16 - 8 * i)) & 0xFF) * (1.0f / 255.0f);

			color[i] = uses_light ? light * surface : surface * PARTICLES_HALO2_TINT_SCALE;
		}
		if (uses_light && !uses_surface)
			system->color = light_color;
		else
			system->color = fog_halo2_pack_color3f(color);
	}
}

void particle_system_halo2_clear_locations(
	struct particle_system_halo2 *system)
{
	long index = system->first_location_index;

	while (index != NONE)
	{
		struct particle_location_halo2 *location = particle_location_halo2_get(index);
		long next = location ? location->next_index : NONE;

		particle_location_halo2_delete(index);
		index = next;
	}
	system->first_location_index = NONE;
	system->last_location_index = NONE;
}

long particle_system_halo2_count_particles(
	struct particle_system_halo2 const *system)
{
	long index = system->first_location_index;
	long count = 0;

	while (index != NONE)
	{
		struct particle_location_halo2 const *location = particle_location_halo2_get(index);

		if (!location)
			break;
		count += particle_location_halo2_count_particles(location);
		index = location->next_index;
	}
	return count;
}

boolean particle_system_halo2_advance_tree(
	struct particle_system_halo2 *system,
	real dt)
{
	struct effect_particle_system_definition_halo2 *definition;
	struct particle_tag_halo2 tag;
	long index;

	if (system->flags & (1U << _particle_system_halo2_has_current_emission_bit))
		system->flags |= 1U << _particle_system_halo2_has_previous_emission_bit;
	else
		system->flags &= (unsigned short)~(1U << _particle_system_halo2_has_previous_emission_bit);
	system->flags &= (unsigned short)~(1U << _particle_system_halo2_has_current_emission_bit);
	/* (K: a system in a cluster not seen loses its particles unless it
	persists offscreen; ours: every cluster is seen) */
	definition = particle_system_halo2_find_definition(system);
	for (index = system->first_location_index; definition && index != NONE;)
	{
		struct particle_location_halo2 *location = particle_location_halo2_get(index);

		if (!location)
			break;
		particle_location_halo2_update_particles(definition, system, dt, location);
		index = location->next_index;
	}
	if (definition)
		particle_tag_halo2_read(definition->particle_tag_index, &tag);
	else
		particle_tag_halo2_read(NONE, &tag);
	for (index = system->first_child_index; index != NONE;)
	{
		struct particle_system_halo2 *child = particle_system_halo2_get(index);
		struct particle_halo2 const *particle;
		long next;

		if (!child)
			break;
		next = child->next_index;
		particle = particle_halo2_get(child->parent_particle_index);
		if (particle)
		{
			struct transform_halo2 matrix;
			struct particle_system_spawn_halo2 spawn;
			long marker = NONE;

			if (tag.marker_names && child->source_location_index != NONE && child->source_location_index >= 0 &&
				child->source_location_index < tag.marker_names->count)
			{
				long const *name = TAG_BLOCK_HALO2_GET(tag.marker_names, child->source_location_index, long);

				marker = name ? *name : NONE;
			}
			if (marker != NONE && marker == string_id_halo2_resolve(_halo2_marker_effect_up))
			{
				matrix.forward.i = 0.0f, matrix.forward.j = 0.0f, matrix.forward.k = 1.0f;
				matrix.up.i = 1.0f, matrix.up.j = 0.0f, matrix.up.k = 0.0f;
				matrix.left.i = 0.0f, matrix.left.j = 1.0f, matrix.left.k = 0.0f;
			}
			else if (marker != NONE && marker == string_id_halo2_resolve(_halo2_marker_effect_down))
			{
				matrix.forward.i = 0.0f, matrix.forward.j = 0.0f, matrix.forward.k = -1.0f;
				matrix.up.i = -1.0f, matrix.up.j = 0.0f, matrix.up.k = 0.0f;
				matrix.left.i = 0.0f, matrix.left.j = 1.0f, matrix.left.k = 0.0f;
			}
			else
			{
				real length;

				matrix.forward.i = particle->velocity.i * -1.0f;
				matrix.forward.j = particle->velocity.j * -1.0f;
				matrix.forward.k = particle->velocity.k * -1.0f;
				length = (real)sqrt(matrix.forward.i * matrix.forward.i + matrix.forward.j * matrix.forward.j +
					matrix.forward.k * matrix.forward.k);
				if (length >= PARTICLES_HALO2_EPSILON)
				{
					matrix.forward.i /= length;
					matrix.forward.j /= length;
					matrix.forward.k /= length;
				}
				particles_halo2_any_perpendicular(&matrix.forward, &matrix.up);
				particles_halo2_cross(&matrix.forward, &matrix.up, &matrix.left);
			}
			matrix.position = particle->position;
			matrix.scale = 1.0f;
			spawn.elapsed_seconds = particle->normalized_age / particle->inverse_lifetime - dt;
			spawn.step_seconds = dt;
			spawn.location_index = child->first_location_index;
			particle_system_halo2_set_tint(child, system->color, PARTICLES_HALO2_OPAQUE_WHITE);
			particle_system_halo2_emit_at_transform(child, &spawn, &matrix, FALSE);
		}
		if (!particle_system_halo2_advance_tree(child, dt))
		{
			particle_system_halo2_unlink(index, &system->first_child_index, &system->last_child_index);
			particle_system_halo2_destroy_tree(index);
		}
		index = next;
	}
	system->flags &= (unsigned short)~(1U << _particle_system_halo2_is_emitting_bit);
	return (particle_system_halo2_count_particles(system) > 0 &&
		particle_system_halo2_flag(system, _particle_system_halo2_simulates_particles_bit)) ||
		particle_system_halo2_flag(system, _particle_system_halo2_is_emitting_bit) || system->first_child_index != NONE ||
		particle_system_halo2_flag(system, _particle_system_halo2_has_previous_emission_bit);
}

void particles_halo2_view_set(
	real const *position,
	real const *forward,
	real const *up,
	real field_of_view_ratio)
{
	particles_halo2_globals.has_view = position != NULL;
	if (!position)
		return;
	particles_halo2_globals.camera_position.x = position[0];
	particles_halo2_globals.camera_position.y = position[1];
	particles_halo2_globals.camera_position.z = position[2];
	particles_halo2_globals.camera_forward.i = forward[0];
	particles_halo2_globals.camera_forward.j = forward[1];
	particles_halo2_globals.camera_forward.k = forward[2];
	particles_halo2_globals.camera_up.i = up[0];
	particles_halo2_globals.camera_up.j = up[1];
	particles_halo2_globals.camera_up.k = up[2];
	particles_halo2_globals.field_of_view_ratio = field_of_view_ratio;
}

boolean particles_halo2_camera_is_near_point(
	real_point3d const *point,
	real radius)
{
	real_point3d camera;
	real ratio, dx, dy, dz;

	/* K camera_observer_is_near_point with _camera_distance_unscaled (ours:
	the one camera of particles_halo2_camera) */
	if (!particles_halo2_camera(&camera, &ratio))
		return FALSE;
	dx = point->x - camera.x;
	dy = point->y - camera.y;
	dz = point->z - camera.z;
	return dx * dx + dy * dy + dz * dz < radius * radius;
}

/* ---------- public code: what the renderer reads (read-only hooks for
port/common/halo2/render/particle_render_halo2.c; nothing here changes the
simulation's records) */

/* K particle_get_distance_fade (particle_locations.cpp @retail 0x249bb0),
without the cutscene's 1 (no cutscene draws particles here yet) */
real particle_system_halo2_distance_fade(
	struct effect_particle_system_definition_halo2 const *definition,
	real distance)
{
	real result = 0.0f;

	if (distance > definition->near_distance && definition->far_distance > distance)
	{
		if (definition->near_fade_range + definition->near_distance > distance)
			result = (distance - definition->near_distance) * definition->near_fade_scale;
		else if (distance > definition->far_distance - definition->far_fade_range)
			result = (definition->far_distance - distance) * definition->far_fade_scale;
		else
			result = 1.0f;
	}
	return result;
}

/* K particle_location_visit_particles (particle_simulation_and_rendering.cpp
@retail 0x175610): each particle of the location with its world position
and velocity, its emitter's color (K color4f: alpha first, then red, green,
blue) and its scale. Ours: the sky's scale is 1 (K sky_get_scale for a
system in the sky) and first-person locations aren't turned by the camera
(K particle_get_draw_transform's first-person branch: no first-person view
yet) */
void particle_location_halo2_visit_particles(
	struct particle_input_cache_halo2 *cache,
	struct particle_system_halo2 *system,
	struct particle_location_halo2 *location,
	particle_halo2_draw_callback callback,
	void *context)
{
	struct effect_particle_system_definition_halo2 *definition = particle_system_halo2_find_definition(system);
	long emitter_index = location->first_emitter_index;
	long emitter_definition_index = 0;

	if (!definition)
		return;
	if (system != cache->system)
	{
		cache->system = system;
		cache->mask &= ~(unsigned long)PARTICLE_INPUTS_HALO2_OF_SYSTEM;
	}
	if (location != cache->location)
	{
		cache->location = location;
		cache->mask &= ~(unsigned long)PARTICLE_INPUTS_HALO2_OF_LOCATION;
	}
	while (emitter_index != NONE)
	{
		struct particle_emitter_halo2 *emitter = particle_emitter_halo2_get(emitter_index);
		struct particle_emitter_definition_halo2 *emitter_definition;
		long particle_index;

		if (!emitter)
			break;
		emitter_definition = particle_system_halo2_emitter_definition(definition, emitter_definition_index);
		particle_index = emitter->first_particle_index;
		if (particle_index != NONE && emitter_definition)
		{
			real scale = 1.0f;
			real sky_scale = 1.0f;
			real color[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			unsigned long emitter_mask = emitter_definition->input_mask;
			unsigned long shared = emitter_definition->shared_flags;
			unsigned long particle_mask = emitter_mask & PARTICLE_INPUTS_HALO2_OF_PARTICLE;

			particle_input_cache_halo2_ensure(cache, emitter_mask & PARTICLE_INPUTS_HALO2_SHARED);
			if ((shared >> _particle_emitter_halo2_alpha_is_shared_bit) & 1)
				color[0] = particle_property_halo2_scalar(&emitter_definition->alpha, cache->values);
			if ((shared >> _particle_emitter_halo2_color_is_shared_bit) & 1)
				particle_property_halo2_color(&emitter_definition->color, cache->values, color + 1);
			if ((shared >> _particle_emitter_halo2_scale_is_shared_bit) & 1)
				scale = particle_property_halo2_scalar(&emitter_definition->scale, cache->values) * sky_scale;
			while (particle_index != NONE)
			{
				struct particle_halo2 *particle = particle_halo2_get(particle_index);
				real_point3d position;
				real_vector3d velocity;

				if (!particle)
					break;
				position = particle->position;
				velocity = particle->velocity;
				particle_input_cache_halo2_set_particle(cache, particle);
				particle_input_cache_halo2_ensure(cache, particle_mask);
				particle_index = particle->next_index;
				if (!((shared >> _particle_emitter_halo2_alpha_is_shared_bit) & 1))
					color[0] = particle_property_halo2_scalar(&emitter_definition->alpha, cache->values);
				if (!((shared >> _particle_emitter_halo2_color_is_shared_bit) & 1))
					particle_property_halo2_color(&emitter_definition->color, cache->values, color + 1);
				if (!((shared >> _particle_emitter_halo2_scale_is_shared_bit) & 1))
					scale = particle_property_halo2_scalar(&emitter_definition->scale, cache->values) * sky_scale;
				if (definition->coordinate_system != _particle_halo2_world_space)
				{
					real_vector3d offset = { position.x, position.y, position.z };

					/* K: the position turned as an offset from the emitter, then
					moved; the velocity only turned */
					rotation_halo2_apply(&emitter->rotation, &offset, &offset);
					position.x = emitter->position.x + offset.i;
					position.y = emitter->position.y + offset.j;
					position.z = emitter->position.z + offset.k;
					rotation_halo2_apply(&emitter->rotation, &velocity, &velocity);
				}
				callback(particle, cache, &position, &velocity, scale, color, context);
			}
		}
		emitter_index = emitter->next_index;
		emitter_definition_index++;
	}
}

/* the next live particle system after index (NONE: the first), NONE after
the last */
long particle_systems_halo2_next_index(
	long index)
{
	return main_halo2_storage.particle_systems ? data_halo2_next_index(main_halo2_storage.particle_systems, index) : NONE;
}

void particles_halo2_frame_advance(
	void)
{
	particles_halo2_globals.frame_number++;
}

unsigned long particles_halo2_frame_number(
	void)
{
	return particles_halo2_globals.frame_number;
}

struct particles_halo2_statistics const *particles_halo2_statistics(
	void)
{
	struct particles_halo2_statistics *counts = &particles_halo2_globals.counts;

	counts->particles_live = main_halo2_storage.particles ? main_halo2_storage.particles->actual_count : 0;
	counts->emitters_live = main_halo2_storage.particle_emitters ? main_halo2_storage.particle_emitters->actual_count : 0;
	counts->locations_live = main_halo2_storage.particle_locations ? main_halo2_storage.particle_locations->actual_count : 0;
	return counts;
}

void particles_halo2_trace_tick(
	long tick)
{
	struct data_halo2_iterator iterator;
	struct particle_system_halo2 *system;

	if (!particles_halo2_globals.trace_read)
	{
		particles_halo2_globals.trace_on = getenv("HALO_H2_ENGINE_PARTICLE_TRACE") != NULL;
		particles_halo2_globals.trace_read = TRUE;
	}
	if (!particles_halo2_globals.trace_on || !main_halo2_storage.particle_systems)
		return;
	data_halo2_iterator_new(&iterator, main_halo2_storage.particle_systems);
	while ((system = data_halo2_iterator_next(&iterator)) != NULL)
	{
		struct effect_particle_system_definition_halo2 const *definition = particle_system_halo2_find_definition(system);
		struct particle_halo2 const *first = NULL;
		long count = particle_system_halo2_count_particles(system);
		long index;

		for (index = system->first_location_index; index != NONE && !first;)
		{
			struct particle_location_halo2 const *location = particle_location_halo2_get(index);
			long emitter_index;

			if (!location)
				break;
			for (emitter_index = location->first_emitter_index; emitter_index != NONE && !first;)
			{
				struct particle_emitter_halo2 const *emitter = particle_emitter_halo2_get(emitter_index);

				if (!emitter)
					break;
				first = emitter->first_particle_index != NONE ? particle_halo2_get(emitter->first_particle_index) : NULL;
				emitter_index = emitter->next_index;
			}
			index = location->next_index;
		}
		if (first)
		{
			platform_log("particles tick %ld system %ld %s%s count %ld first %.4f %.4f %.4f age %.4f", tick,
				iterator.datum_index & 0xFFFF, definition ? cache_files_halo2_tag_name(definition->particle_tag_index) : "?",
				system->parent_particle_index != NONE ? " (child)" : "", count, first->position.x, first->position.y,
				first->position.z, first->normalized_age);
		}
		else
		{
			platform_log("particles tick %ld system %ld %s%s count %ld", tick, iterator.datum_index & 0xFFFF,
				definition ? cache_files_halo2_tag_name(definition->particle_tag_index) : "?",
				system->parent_particle_index != NONE ? " (child)" : "", count);
		}
	}
}

#endif
