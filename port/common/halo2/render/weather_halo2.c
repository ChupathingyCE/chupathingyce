/*
WEATHER_HALO2.C

The weather drawn (kind 2): the structure's weather palette, a weather for
each cluster that has one, and for each weather the view sees its wind
moved on and its particle volumes moved and drawn, points or lines in a box
before the camera (K weather_update_and_render, weather_particles_update,
weather_particles_render). A volume's particles live in a block the
geometry cache reads from the map (geometry_cache_halo2.c), and they are
the game's to change, as Kirk's are.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_lights_shadows_sky.cpp (weather_update_and_render
@retail 0x36b50, weather_initialize @retail 0x36ab0,
weather_definition_initialize @retail 0x39880, weather_particles_initialize
@retail 0x39a80, weather_perturb_wind @retail 0x4b3d0,
real_random_step_clamped @retail 0x36a40),
K/src/rendering/view_projection_and_weather.cpp (weather_particles_update
@retail 0x38450, weather_particles_render @retail 0x391f0,
sphere_plane_volume_contains_point @retail 0x38390),
K/src/rendering/render_filters_and_visibility.cpp (weather_particles_set_shader
@retail 0x39780, render_bsp_begin @retail 0x226a0),
K/include/rendering/weather_particles.h.

K/src/rendering/render_device.cpp (weather_layer_draw @retail 0x37a60,
drawn by fullscreen_passes_halo2.c), weather_fog_layers_initialize @retail
0x36f50 and weather_fog_layers_update @retail 0x37260
(render_lights_shadows_sky.cpp).

Ours (not Kirk's yet, and said so): the script's fade (K
weather_fade_update) isn't there, so the weather runs at full strength; one
view. A fog bank draws only where the device reads the depth as a color
texture (bgfx).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "cache/cache_files_halo2.h"
#include "../definitions/definitions_halo2.h"
#include "halo2_render.h"
#include "rasterizer/rasterizer_halo2.h"
#include "main/main_halo2.h"
#include "../definitions/effect_definitions_halo2.h"
#include "../definitions/collision_bsp_definitions_halo2.h"
#include "../mcc/halo2_mcc.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

enum
{
	/* K e_global_vertex_shader (render_globals_definition.h) */
	WEATHER_HALO2_GLOBAL_VERTEX_SHADER = 22,
	/* K view_projection_and_weather.cpp */
	WEATHER_HALO2_BITMAP_STAGE = 3,
	WEATHER_HALO2_COLOR_ATTRIBUTE = 1,
	WEATHER_HALO2_ALPHA_SHIFT = 24,
	WEATHER_HALO2_RGB_MASK = 0xFFFFFF,
	WEATHER_HALO2_NEARBY_VOLUME_LIMIT = 32 * 8, /* K k_nearby_weather_volume_limit, the PC's 256 */
	/* K pixel_shader_words.h */
	WEATHER_HALO2_COMBINER_VERTEX_COLOR = 4,
	WEATHER_HALO2_COMBINER_TEXTURE3 = 11,
	WEATHER_HALO2_COMBINER_TEMPORARY0 = 12,
	WEATHER_HALO2_COMBINER_ALPHA = 0x10,
	WEATHER_HALO2_COMBINER_SIGNED = 0xC0,
	WEATHER_HALO2_COMBINER_ONE = 0x20,
	WEATHER_HALO2_COMBINER_CLAMP_COLOR_SUM = 0x80,
	WEATHER_HALO2_COMBINER_CHOOSE_BY_HIGH_BIT = 0x100,
	WEATHER_HALO2_COMBINER_CONSTANTS_PER_STAGE = 0x11000,
};

#define WEATHER_HALO2_OUT_OF_REACH 32767.0f /* K k_weather_out_of_reach */
#define WEATHER_HALO2_INACTIVE_AGE -1.0f
#define WEATHER_HALO2_MINIMUM_SPEED_SQUARED 9.99999905104687e-09f
#define WEATHER_HALO2_FADE_RADIUS_SQUARED 0.040000003f
#define WEATHER_HALO2_INVERSE_FADE_RADIUS_SQUARED 24.999998f
#define WEATHER_HALO2_ALPHA_SCALE 256.0f
#define WEATHER_HALO2_POINT_SIZE_SCALE 16777215.0f /* K k_weather_point_size_scale */
#define WEATHER_HALO2_LEAST_INERTIA 0.0001f /* K k_weather_least_inertia */
#define WEATHER_HALO2_OPAQUE_WHITE 0xFFFFFFFFUL
#define WEATHER_HALO2_WIND_DIVISOR_THRESHOLD 0.0001f
#define WEATHER_HALO2_DEFAULT_MINIMUM_WIND_DIVISOR 0.1f
#define WEATHER_HALO2_DEFAULT_MAXIMUM_WIND_DIVISOR 0.8f
#define WEATHER_HALO2_EPSILON 0.0001f /* K k_real_epsilon */
#define WEATHER_HALO2_MINIMUM_LENGTH 0.0001f /* K k_real_math_minimum_length */
#define WEATHER_HALO2_RANDOM_SCALE (1.0f / 65535.0f) /* K k_random_word_maximum_real */
#define FULLSCREEN_HALO2_WEATHER_PIN(x, low, high) ((x) < (low) ? (low) : (x) > (high) ? (high) : (x))

/* ---------- globals */

static struct
{
	void const *structure; /* the structure the weather was begun for (K render_bsp_begin) */
	real update_time; /* K g_weather_update_time */
	real elapsed; /* K g_weather_elapsed_seconds */
	real fade_current; /* K g_weather_fade_current */
	struct weather_halo2_statistics statistics;
	boolean logged;
} weather_halo2_globals;

/* ---------- private code */

static void weather_halo2_fog_layers_initialize(struct weather_layers_halo2 *layers);

/* K g_random_seeds->local_seed */
static unsigned int *weather_halo2_local_seed(
	void)
{
	static unsigned int fallback;
	unsigned int *seeds = main_halo2_storage.random;

	return seeds ? &seeds[1] : &fallback;
}

/* K weather_random_unit_real */
static real weather_halo2_random(
	void)
{
	return (real)main_halo2_random(weather_halo2_local_seed()) * WEATHER_HALO2_RANDOM_SCALE;
}

/* K weather_sample_between_bounds, random_real_between */
static real weather_halo2_between(
	real lower,
	real upper)
{
	return lower + (upper - lower) * weather_halo2_random();
}

/* K real_random_step_clamped @retail 0x36a40 */
static real weather_halo2_step_clamped(
	real mean,
	real spread,
	real minimum,
	real maximum)
{
	real random = weather_halo2_random();
	real result = (random + random - 1.0f) * spread + mean;

	if (result < minimum)
		return minimum;
	if (result > maximum)
		result = maximum;
	return result;
}

static void *weather_halo2_tag(
	long tag_index)
{
	if (tag_index == NONE)
		return NULL;
	return cache_files_halo2_tag_get(cache_files_halo2_tag_group(tag_index), tag_index);
}

static struct structure_bsp_weather_halo2 const *weather_halo2_palette(
	struct structure_bsp_render_halo2 const *bsp)
{
	return (struct structure_bsp_weather_halo2 const *)((unsigned char const *)bsp + STRUCTURE_BSP_HALO2_WEATHER_OFFSET);
}

/* the volume's particle block, once its geometry is read (NULL: not yet) */
static struct weather_particle_block_halo2 *weather_halo2_block(
	struct weather_particle_volume_halo2 *volume)
{
	if (!geometry_cache_halo2_block_acquire((struct geometry_block_info_halo2 *)volume->geometry) ||
		volume->blocks.count <= 0)
	{
		return NULL;
	}
	/* (the block lies in the geometry cache, not the tags) */
	return xbox_pointer(volume->blocks.address);
}

/* K weather_particles_initialize @retail 0x39a80: without a block (not yet
read), initialized stays FALSE */
static void weather_halo2_particles_initialize(
	struct weather_particle_volume_halo2 *volume)
{
	volume->elapsed = 0.0f;
	volume->initialized = FALSE;
	if (volume->blocks.count > 0)
	{
		struct weather_particle_block_halo2 *block = xbox_pointer(volume->blocks.address);
		struct weather_particle_vertex_halo2 *vertices = block ? xbox_pointer(block->vertices) : NULL;
		struct weather_particle_motion_halo2 *motions = block ? xbox_pointer(block->particles) : NULL;
		long i;

		for (i = 0; vertices && motions && i < block->count; i++)
		{
			struct weather_particle_vertex_halo2 *entry = &vertices[i];
			struct weather_particle_motion_halo2 *motion = &motions[i];
			real length;
			real sample;

			entry->color = WEATHER_HALO2_OPAQUE_WHITE;
			if ((WEATHER_HALO2_WIND_DIVISOR_THRESHOLD > volume->minimum_wind_divisor &&
				WEATHER_HALO2_WIND_DIVISOR_THRESHOLD > volume->maximum_wind_divisor) ||
				volume->minimum_wind_divisor > volume->maximum_wind_divisor)
			{
				volume->minimum_wind_divisor = WEATHER_HALO2_DEFAULT_MINIMUM_WIND_DIVISOR;
				volume->maximum_wind_divisor = WEATHER_HALO2_DEFAULT_MAXIMUM_WIND_DIVISOR;
			}
			motion->wind_divisor = weather_halo2_between(volume->minimum_wind_divisor, volume->maximum_wind_divisor);
			motion->velocity[0] = weather_halo2_random() * volume->initial_velocity[0];
			motion->velocity[1] = weather_halo2_random() * volume->initial_velocity[1];
			motion->velocity[2] = weather_halo2_random() * volume->initial_velocity[2];
			length = (real)sqrt(motion->velocity[0] * motion->velocity[0] + motion->velocity[1] * motion->velocity[1] +
				motion->velocity[2] * motion->velocity[2]);
			if (!(fabs(length) < WEATHER_HALO2_MINIMUM_LENGTH))
			{
				motion->velocity[0] *= 1.0f / length;
				motion->velocity[1] *= 1.0f / length;
				motion->velocity[2] *= 1.0f / length;
			}
			entry->size = weather_halo2_random() * (volume->maximum_size - volume->minimum_size) + volume->minimum_size;
			motion->age = 0.0f;
			if (WEATHER_HALO2_MINIMUM_LENGTH > volume->width)
				volume->width = 1.0f;
			if (WEATHER_HALO2_MINIMUM_LENGTH > volume->height)
				volume->height = 1.0f;
			if (WEATHER_HALO2_MINIMUM_LENGTH > volume->depth)
				volume->depth = 1.0f;
			sample = weather_halo2_random();
			entry->position[0] = (sample + sample - 1.0f) * volume->depth;
			sample = weather_halo2_random();
			entry->position[1] = (sample + sample - 1.0f) * volume->width;
			sample = weather_halo2_random();
			entry->position[2] = (sample + sample - 1.0f) * volume->height;
			motion->jitter_x = weather_halo2_between(-1.0f, 1.0f);
			motion->jitter_y = weather_halo2_between(-1.0f, 1.0f);
			motion->jitter_z = weather_halo2_between(-1.0f, 1.0f);
		}
		volume->initialized = TRUE;
	}
	volume->unknown88 = 1.0f;
}

/* K weather_initialize @retail 0x36ab0 (render_bsp_begin): every weather of
the structure's palette reset, at full strength */
static void weather_halo2_initialize(
	struct structure_bsp_render_halo2 const *bsp)
{
	struct structure_bsp_weather_halo2 const *palette = weather_halo2_palette(bsp);
	long i;

	for (i = 0; i < palette->weathers.count; i++)
	{
		struct weather_palette_entry_halo2 const *entry =
			TAG_BLOCK_HALO2_GET(&palette->weathers, i, struct weather_palette_entry_halo2);
		struct weather_definition_halo2 *definition = entry ? weather_halo2_tag(entry->weather.index) : NULL;
		long j;

		/* K weather_definition_initialize @retail 0x39880: the fog banks,
		then the particle volumes */
		for (j = 0; definition && j < definition->fog_banks.count; j++)
		{
			struct weather_layers_halo2 *layers = TAG_BLOCK_HALO2_GET(&definition->fog_banks, j, struct weather_layers_halo2);

			if (layers)
				weather_halo2_fog_layers_initialize(layers);
		}
		for (j = 0; definition && j < definition->particle_volumes.count; j++)
		{
			struct weather_particle_volume_halo2 *volume =
				TAG_BLOCK_HALO2_GET(&definition->particle_volumes, j, struct weather_particle_volume_halo2);

			if (volume)
				weather_halo2_particles_initialize(volume);
		}
	}
	weather_halo2_globals.fade_current = 1.0f;
	weather_halo2_globals.update_time = 0.0f;
}

/* K weather_perturb_wind @retail 0x4b3d0 */
static void weather_halo2_perturb_wind(
	struct weather_wind_halo2 *state)
{
	real elapsed = weather_halo2_globals.elapsed;
	real speed;
	real length;
	long i;

	state->speed_fraction = weather_halo2_step_clamped(state->speed_fraction, state->speed_change_rate * elapsed, 0.0f, 1.0f);
	speed = (state->speed_maximum - state->speed_minimum) * state->speed_fraction + state->speed_minimum;
	for (i = 0; i < 3; i++)
		state->velocity[i] = state->direction[i] * speed;
	state->first_fraction = weather_halo2_step_clamped(state->first_fraction, state->direction_change_rate * elapsed, -1.0f, 1.0f);
	state->second_fraction = weather_halo2_step_clamped(state->second_fraction, state->direction_change_rate * elapsed, -1.0f,
		1.0f);
	state->magnitude_fraction = weather_halo2_step_clamped(state->magnitude_fraction, state->magnitude_change_rate * elapsed,
		0.0f, 1.0f);
	for (i = 0; i < 3; i++)
	{
		state->perturbation[i] = state->base_direction[i] + state->first_axis[i] * (state->first_fraction * state->direction_scale);
		state->perturbation[i] += state->second_axis[i] * (state->second_fraction * state->direction_scale);
	}
	/* K vector3f_normalize_get_length */
	length = (real)sqrt(state->perturbation[0] * state->perturbation[0] + state->perturbation[1] * state->perturbation[1] +
		state->perturbation[2] * state->perturbation[2]);
	if (!(fabs(length) < WEATHER_HALO2_MINIMUM_LENGTH))
	{
		for (i = 0; i < 3; i++)
			state->perturbation[i] *= 1.0f / length;
	}
	for (i = 0; i < 3; i++)
	{
		state->perturbation[i] *= state->magnitude * state->magnitude_fraction;
		state->velocity[i] += state->perturbation[i];
	}
	state->jitter_step = state->jitter_change_rate * elapsed;
}

/* K sphere_plane_volume_contains_point @retail 0x38390 */
static boolean weather_halo2_volume_contains(
	real const *point,
	struct sphere_plane_volume_halo2 const *volume)
{
	real dx = point[0] - volume->center[0];
	real dy = point[1] - volume->center[1];
	real dz = point[2] - volume->center[2];
	real distance_squared = dx * dx;
	long i;

	distance_squared += dz * dz;
	distance_squared += dy * dy;
	if (!(distance_squared < volume->radius * volume->radius))
		return FALSE;
	for (i = 0; i < volume->planes.count; i++)
	{
		real_plane3d const *plane = TAG_BLOCK_HALO2_GET(&volume->planes, i, real_plane3d);

		if (plane && point[0] * plane->n.i + plane->n.j * point[1] + plane->n.k * point[2] - plane->d > WEATHER_HALO2_EPSILON)
			return FALSE;
	}
	return TRUE;
}

/* the view's frame (K view_compute_projection_matrices): right, up and
backward, the columns of camera_to_world */
struct weather_halo2_frame
{
	real position[3];
	real axes[3][3];
};

static void weather_halo2_normalize(
	real *vector)
{
	real length = (real)sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);

	if (length >= WEATHER_HALO2_MINIMUM_LENGTH)
	{
		vector[0] /= length;
		vector[1] /= length;
		vector[2] /= length;
	}
}

static void weather_halo2_frame_build(
	struct rasterizer_halo2_camera const *view,
	struct weather_halo2_frame *frame)
{
	real const *forward = view->forward;
	real const *up = view->up;
	real *right = frame->axes[0];
	real *true_up = frame->axes[1];
	real *backward = frame->axes[2];

	memcpy(frame->position, view->position, sizeof(frame->position));
	right[0] = forward[1] * up[2] - forward[2] * up[1];
	right[1] = forward[2] * up[0] - forward[0] * up[2];
	right[2] = forward[0] * up[1] - forward[1] * up[0];
	true_up[0] = right[1] * forward[2] - right[2] * forward[1];
	true_up[1] = right[2] * forward[0] - right[0] * forward[2];
	true_up[2] = right[0] * forward[1] - right[1] * forward[0];
	backward[0] = -forward[0];
	backward[1] = -forward[1];
	backward[2] = -forward[2];
	weather_halo2_normalize(right);
	weather_halo2_normalize(true_up);
	weather_halo2_normalize(backward);
}

/* world_to_camera (the frame's inverse) */
static void weather_halo2_to_camera(
	struct weather_halo2_frame const *frame,
	real const *point,
	real *out)
{
	real delta[3];
	long i;

	delta[0] = point[0] - frame->position[0];
	delta[1] = point[1] - frame->position[1];
	delta[2] = point[2] - frame->position[2];
	for (i = 0; i < 3; i++)
		out[i] = frame->axes[i][0] * delta[0] + frame->axes[i][1] * delta[1] + frame->axes[i][2] * delta[2];
}

static void weather_halo2_to_world(
	struct weather_halo2_frame const *frame,
	real const *local,
	real *out)
{
	long i;

	for (i = 0; i < 3; i++)
	{
		out[i] = frame->axes[0][i] * local[0] + frame->axes[1][i] * local[1] + frame->axes[2][i] * local[2] +
			frame->position[i];
	}
}

/* K weather_fog_layers_initialize @retail 0x36f50: each view's layers
cleared (their drift kept), at full strength, their speed limits the first
velocities' lengths and their jitter random */
static void weather_halo2_fog_layers_initialize(
	struct weather_layers_halo2 *layers)
{
	long i;
	long k;

	for (i = 0; i < 4; i++)
	{
		struct weather_layer_view_halo2 *view = &layers->views[i];
		struct weather_layer_motion_halo2 *motion = &view->motion;

		memset(view->positions, 0, sizeof(view->positions));
		memset(motion->fades, 0, sizeof(motion->fades));
		memset(motion->unknown0c, 0, sizeof(motion->unknown0c));
		memset(motion->depths, 0, sizeof(motion->depths));
		memset(motion->camera, 0, sizeof(motion->camera));
		motion->gain = 1.0f;
		motion->weather_fade = 1.0f;
		motion->phase = 0.0f;
		for (k = 0; k < 3; k++)
		{
			real const *velocity = layers->velocities[k];

			motion->maximum_speeds[k] = (real)sqrt((real)(velocity[0] * velocity[0]) + (real)(velocity[1] * velocity[1]) +
				(real)(velocity[2] * velocity[2]));
		}
		for (k = 0; k < 3; k++)
		{
			motion->jitter[k][0] = weather_halo2_random() * 2.0f - 1.0f;
			motion->jitter[k][1] = weather_halo2_random() * 2.0f - 1.0f;
			motion->jitter[k][2] = weather_halo2_random() * 2.0f - 1.0f;
		}
	}
}

/* K weather_fog_layers_update @retail 0x37260, one view (K's view 0): the
three layers placed before the camera at their depths, cycling with the
camera's travel if the bank cycles, moved by the wind, their jitter and
gravity, and their drift kept in camera space */
static void weather_halo2_fog_layers_update(
	struct weather_layers_halo2 *layers,
	real step,
	struct weather_definition_halo2 const *definition,
	struct rasterizer_halo2_camera const *camera,
	struct weather_halo2_frame const *frame)
{
	struct weather_layer_view_halo2 *view = &layers->views[0];
	struct weather_layer_motion_halo2 *motion = &view->motion;
	boolean cycle = (layers->flags & 1) != 0;
	boolean reset_depth_fractions = (layers->flags & 2) != 0;
	boolean scale_by_view_radius = (layers->flags & 4) != 0;
	real previous[3];
	real moved[3];
	real travel;
	real range = layers->farthest - layers->nearest;
	long i;

	motion->weather_fade = weather_halo2_globals.fade_current;
	memcpy(previous, motion->camera, sizeof(previous));
	memcpy(motion->camera, camera->position, sizeof(motion->camera));
	for (i = 0; i < 3; i++)
		moved[i] = motion->camera[i] - previous[i];
	travel = camera->forward[0] * moved[0] + camera->forward[1] * moved[1] + camera->forward[2] * moved[2];
	if (reset_depth_fractions)
	{
		layers->initial_depth_fractions[0] = 0.25f;
		layers->initial_depth_fractions[1] = 0.5f;
		layers->initial_depth_fractions[2] = 0.75f;
	}
	if (cycle)
	{
		real phase = travel / range + motion->phase;

		phase -= (real)(long)phase;
		motion->phase = phase;
		if (phase < 0.0f)
			motion->phase = phase + 1.0f;
	}
	for (i = 0; i < 3; i++)
	{
		struct weather_wind_halo2 const *wind = &definition->wind;
		real *position = view->positions[i];
		real *jitter = motion->jitter[i];
		real *velocity = layers->velocities[i];
		real old[3];
		real center[3];
		real change[3];
		real advanced[3];
		real from[3];
		real to[3];
		real distance;
		real radius;
		real speed;
		long k;

		if (cycle)
		{
			real centered;

			if (motion->phase > layers->initial_depth_fractions[i])
				motion->depths[i] = layers->initial_depth_fractions[i] + 1.0f - motion->phase;
			else
				motion->depths[i] = layers->initial_depth_fractions[i] - motion->phase;
			distance = motion->depths[i] * range + layers->nearest;
			centered = motion->depths[i] * 2.0f - 1.0f;
			motion->fades[i] = (1.0f - centered * centered) * layers->strengths[i];
		}
		else
		{
			motion->depths[i] = layers->initial_depth_fractions[i];
			distance = motion->depths[i] * range + layers->nearest;
			motion->fades[i] = layers->strengths[i];
		}
		/* its place in the world, in the middle of the view */
		radius = (real)(tan(camera->horizontal_field_of_view * 0.5f) * distance);
		memcpy(old, position, sizeof(old));
		center[0] = 0.0f;
		center[1] = 0.0f;
		center[2] = 0.0f - distance;
		weather_halo2_to_world(frame, center, position);
		/* the wind, the jitter and gravity move the drift */
		jitter[2] = weather_halo2_step_clamped(jitter[2], wind->jitter_step, -1.0f, 1.0f);
		jitter[0] = weather_halo2_step_clamped(jitter[0], wind->jitter_step, -1.0f, 1.0f);
		jitter[1] = weather_halo2_step_clamped(jitter[1], wind->jitter_step, -1.0f, 1.0f);
		change[0] = wind->jitter_force[0] * jitter[0] + wind->velocity[0];
		change[1] = wind->jitter_force[1] * jitter[1] + wind->velocity[1];
		change[2] = wind->jitter_force[2] * jitter[2] + wind->velocity[2] - wind->gravity;
		if (layers->inertias[i] > WEATHER_HALO2_LEAST_INERTIA)
		{
			for (k = 0; k < 3; k++)
				change[k] *= 1.0f / layers->inertias[i];
		}
		for (k = 0; k < 3; k++)
			velocity[k] += change[k];
		speed = (real)sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2]);
		if (speed > motion->maximum_speeds[i])
		{
			weather_halo2_normalize(velocity);
			for (k = 0; k < 3; k++)
				velocity[k] *= motion->maximum_speeds[i];
		}
		motion->texture_scales[i] = scale_by_view_radius ? layers->texture_scales[i] * radius : layers->texture_scales[i];
		/* the drift: the new center less the old one moved on, in the
		camera's space, y reversed */
		for (k = 0; k < 3; k++)
			advanced[k] = old[k] + velocity[k] * step;
		weather_halo2_to_camera(frame, advanced, from);
		weather_halo2_to_camera(frame, position, to);
		from[1] = 0.0f - from[1];
		to[1] = 0.0f - to[1];
		motion->offsets[i][0] += to[0] - from[0];
		motion->offsets[i][1] += to[1] - from[1];
	}
}

/* K weather_layer_draw @retail 0x37a60 (render_device.cpp), one view: the
bank's three textures over the view, each by its strength, faded in by the
scene's depth (fullscreen_halo2_weather_layer_draw) */
static boolean weather_halo2_layer_draw(
	struct weather_layers_halo2 const *layers)
{
	struct weather_layer_motion_halo2 const *motion = &layers->views[0].motion;
	struct fullscreen_halo2_weather_layer layer;
	real gain = motion->weather_fade * motion->gain;
	long i;

	for (i = 0; i < 3; i++)
	{
		layer.bitmaps[i] = layers->textures[i].index;
		layer.extents[i] = motion->texture_scales[i];
		layer.offsets[i][0] = motion->offsets[i][0] * layers->texture_scales[i];
		layer.offsets[i][1] = motion->offsets[i][1] * layers->texture_scales[i];
		layer.strengths[i] = FULLSCREEN_HALO2_WEATHER_PIN(motion->fades[i] * gain, 0.0f, 1.0f);
		layer.final_color[i] = FULLSCREEN_HALO2_WEATHER_PIN(layers->final_color[i], 0.0f, 1.0f);
	}
	layer.use_texture_alpha = TRUE;
	layer.ramp_start = layers->ramp_start;
	layer.ramp_end = layers->ramp_end;
	return fullscreen_halo2_weather_layer_draw(&layer);
}

/* K weather_particles_update @retail 0x38450, one view: the live particles
moved, wrapped in the box before the camera and retired near it or in a dry
place; new ones started around the camera */
static void weather_halo2_particles_update(
	struct structure_bsp_weather_halo2 const *palette,
	struct weather_particle_volume_halo2 *volume,
	struct weather_definition_halo2 const *definition,
	struct weather_halo2_frame const *frame,
	real portal_distance)
{
	real width = volume->width;
	real height = volume->height;
	real depth = volume->depth;
	real fade = 1.0f;
	real elapsed = weather_halo2_globals.elapsed;
	struct weather_particle_block_halo2 *block;
	struct weather_particle_vertex_halo2 *vertices;
	struct weather_particle_motion_halo2 *motions;
	struct sphere_plane_volume_halo2 const *nearby[WEATHER_HALO2_NEARBY_VOLUME_LIMIT];
	long nearby_count = 0;
	long count;
	long limit;
	long active = 0;
	real radius;
	long i;
	long j;

	if (portal_distance > 0.0f)
	{
		if (definition->fade_distance > 0.0f)
		{
			fade = 1.0f - (portal_distance / definition->fade_distance < 1.0f ? portal_distance / definition->fade_distance :
				1.0f);
		}
		else
		{
			fade = 0.0f;
		}
	}
	volume->elapsed += elapsed;
	block = weather_halo2_block(volume);
	vertices = block ? xbox_pointer(block->vertices) : NULL;
	motions = block ? xbox_pointer(block->particles) : NULL;
	if (!vertices || !motions)
		return;
	/* (one local user: the whole block is this view's) */
	count = block->count;
	limit = (long)((real)count * weather_halo2_globals.fade_current);
	radius = width > height ? width : height;
	radius = radius > depth ? radius : depth;
	for (i = 0; i < palette->weather_exclusions.count; i++)
	{
		struct sphere_plane_volume_halo2 const *exclusion =
			TAG_BLOCK_HALO2_GET(&palette->weather_exclusions, i, struct sphere_plane_volume_halo2);
		real dx;
		real dy;
		real dz;
		real combined;

		if (!exclusion)
			break;
		dx = exclusion->center[0] - frame->position[0];
		dy = exclusion->center[1] - frame->position[1];
		dz = exclusion->center[2] - frame->position[2];
		combined = exclusion->radius + radius;
		if (dz * dz + dy * dy + dx * dx < combined * combined)
		{
			/* (K's PC form: past 256 nearby, it rains or snows in the rest) */
			if (nearby_count == WEATHER_HALO2_NEARBY_VOLUME_LIMIT)
				break;
			nearby[nearby_count++] = exclusion;
		}
	}
	for (j = 0; j < count; j++)
	{
		struct weather_particle_vertex_halo2 *vertex = &vertices[j];
		struct weather_particle_motion_halo2 *particle = &motions[j];

		if (particle->age >= 0.0f)
		{
			struct weather_wind_halo2 const *wind = &definition->wind;
			real drift = wind->jitter_step;
			real force[3];
			real acceleration[3];
			real speed_squared;
			real local[3];
			boolean inside = FALSE;
			long k;

			particle->age += elapsed;
			/* (K's order: z, x, y) */
			particle->jitter_z = particle->jitter_z + weather_halo2_between(-1.0f, 1.0f) * drift;
			particle->jitter_z = particle->jitter_z < -1.0f ? -1.0f : particle->jitter_z > 1.0f ? 1.0f : particle->jitter_z;
			particle->jitter_x = particle->jitter_x + weather_halo2_between(-1.0f, 1.0f) * drift;
			particle->jitter_x = particle->jitter_x < -1.0f ? -1.0f : particle->jitter_x > 1.0f ? 1.0f : particle->jitter_x;
			particle->jitter_y = particle->jitter_y + weather_halo2_between(-1.0f, 1.0f) * drift;
			particle->jitter_y = particle->jitter_y < -1.0f ? -1.0f : particle->jitter_y > 1.0f ? 1.0f : particle->jitter_y;
			force[0] = wind->jitter_force[0] * particle->jitter_x + wind->velocity[0];
			force[1] = wind->jitter_force[1] * particle->jitter_y + wind->velocity[1];
			force[2] = wind->jitter_force[2] * particle->jitter_z + wind->velocity[2];
			if (particle->wind_divisor > WEATHER_HALO2_EPSILON)
			{
				real inverse = 1.0f / particle->wind_divisor;

				for (k = 0; k < 3; k++)
					acceleration[k] = inverse * force[k];
			}
			else
			{
				real wind_divisor = weather_halo2_between(WEATHER_HALO2_DEFAULT_MINIMUM_WIND_DIVISOR,
					WEATHER_HALO2_DEFAULT_MAXIMUM_WIND_DIVISOR);
				real inverse = 1.0f / wind_divisor;

				particle->wind_divisor = wind_divisor;
				for (k = 0; k < 3; k++)
					acceleration[k] = inverse * force[k];
			}
			acceleration[2] -= wind->gravity;
			for (k = 0; k < 3; k++)
				particle->velocity[k] += acceleration[k] * elapsed;
			speed_squared = particle->velocity[0] * particle->velocity[0] + particle->velocity[1] * particle->velocity[1] +
				particle->velocity[2] * particle->velocity[2];
			if (speed_squared > volume->maximum_speed * volume->maximum_speed &&
				speed_squared > WEATHER_HALO2_MINIMUM_SPEED_SQUARED)
			{
				/* (K: the processor's estimate of 1 over the root) */
				real scale = (1.0f / (real)sqrt(speed_squared)) * volume->maximum_speed;

				for (k = 0; k < 3; k++)
					particle->velocity[k] *= scale;
			}
			for (k = 0; k < 3; k++)
				vertex->position[k] += particle->velocity[k] * elapsed;
			/* in camera space, x and y half a box across either way, z from
			-depth to 0 */
			weather_halo2_to_camera(frame, vertex->position, local);
			if (width > WEATHER_HALO2_EPSILON && height > WEATHER_HALO2_EPSILON && depth > WEATHER_HALO2_EPSILON)
			{
				boolean wrapped = FALSE;

				local[0] /= width;
				local[0] -= (real)(long)local[0];
				if (local[0] < -0.5f)
				{
					local[0] += 1.0f;
					wrapped = TRUE;
				}
				else if (local[0] > 0.5f)
				{
					local[0] -= 1.0f;
					wrapped = TRUE;
				}
				local[0] *= width;
				local[1] /= height;
				local[1] -= (real)(long)local[1];
				if (local[1] < -0.5f)
				{
					local[1] += 1.0f;
					wrapped = TRUE;
				}
				else if (local[1] > 0.5f)
				{
					local[1] -= 1.0f;
					wrapped = TRUE;
				}
				local[1] *= height;
				if (local[2] < 0.0f - depth)
					wrapped = TRUE;
				local[2] /= depth;
				local[2] -= (real)(long)local[2];
				if (local[2] > 0.0f)
				{
					local[2] -= 1.0f;
					wrapped = TRUE;
				}
				local[2] *= depth;
				if (!wrapped)
				{
					if (volume->type != _weather_particle_halo2_line)
					{
						real distance_squared = local[2] * local[2] + local[1] * local[1] + local[0] * local[0];

						if (WEATHER_HALO2_FADE_RADIUS_SQUARED > distance_squared)
						{
							real ratio = distance_squared * WEATHER_HALO2_INVERSE_FADE_RADIUS_SQUARED;

							vertex->color = ((unsigned long)(long)(ratio * fade * WEATHER_HALO2_ALPHA_SCALE) <<
								WEATHER_HALO2_ALPHA_SHIFT) | WEATHER_HALO2_RGB_MASK;
						}
					}
				}
				else
				{
					weather_halo2_to_world(frame, local, vertex->position);
				}
			}
			if (volume->exclusion > 0.0f)
			{
				real dx = frame->position[0] - vertex->position[0];
				real dy = frame->position[1] - vertex->position[1];
				real dz = frame->position[2] - vertex->position[2];

				if (dz * dz + dy * dy + dx * dx < volume->exclusion * volume->exclusion)
					inside = TRUE;
			}
			for (k = 0; !inside && k < nearby_count; k++)
			{
				if (weather_halo2_volume_contains(vertex->position, nearby[k]))
					inside = TRUE;
			}
			if (active <= limit && !inside)
				active++;
			else
				particle->age = WEATHER_HALO2_INACTIVE_AGE;
		}
		else if (active < limit)
		{
			/* a new one, hidden until its age is positive */
			vertex->color = WEATHER_HALO2_OPAQUE_WHITE;
			particle->wind_divisor = weather_halo2_random() * (volume->maximum_wind_divisor - volume->minimum_wind_divisor) +
				volume->minimum_wind_divisor;
			particle->velocity[0] = weather_halo2_random() * volume->initial_velocity[0];
			particle->velocity[1] = weather_halo2_random() * volume->initial_velocity[1];
			particle->velocity[2] = weather_halo2_random() * volume->initial_velocity[2];
			vertex->size = weather_halo2_random() * (volume->maximum_size - volume->minimum_size) + volume->minimum_size;
			particle->age = 0.0f;
			vertex->position[0] = weather_halo2_between(-1.0f, 1.0f) * depth + frame->position[0];
			vertex->position[1] = weather_halo2_between(-1.0f, 1.0f) * width + frame->position[1];
			vertex->position[2] = weather_halo2_between(-1.0f, 1.0f) * height + frame->position[2];
			particle->jitter_x = weather_halo2_between(-1.0f, 1.0f);
			particle->jitter_y = weather_halo2_between(-1.0f, 1.0f);
			particle->jitter_z = weather_halo2_between(-1.0f, 1.0f);
		}
	}
}

/* K weather_particles_set_shader @retail 0x39780: the vertex color times
texture 3's (points), or the vertex color alone (lines) */
static void weather_halo2_set_shader(
	boolean lines)
{
	D3DPIXELSHADERDEF definition;
	unsigned long color = WEATHER_HALO2_COMBINER_VERTEX_COLOR | WEATHER_HALO2_COMBINER_SIGNED;
	unsigned long alpha = WEATHER_HALO2_COMBINER_ALPHA;

	memset(&definition, 0, sizeof(definition));
	definition.PSCombinerCount = 1 | WEATHER_HALO2_COMBINER_CONSTANTS_PER_STAGE | WEATHER_HALO2_COMBINER_CHOOSE_BY_HIGH_BIT;
	definition.PSTextureModes = (unsigned long)!lines << 15;
	definition.PSAlphaOutputs[0] = WEATHER_HALO2_COMBINER_TEMPORARY0 << 4;
	definition.PSRGBOutputs[0] = WEATHER_HALO2_COMBINER_TEMPORARY0 << 4;
	if (!lines)
	{
		definition.PSRGBInputs[0] = PS_COMBINERINPUTS(color, WEATHER_HALO2_COMBINER_TEXTURE3 | WEATHER_HALO2_COMBINER_SIGNED, 0, 0);
		definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(color | alpha,
			WEATHER_HALO2_COMBINER_TEXTURE3 | WEATHER_HALO2_COMBINER_SIGNED | alpha, alpha, alpha);
	}
	else
	{
		definition.PSRGBInputs[0] = PS_COMBINERINPUTS(color, WEATHER_HALO2_COMBINER_ONE, 0, 0);
		definition.PSAlphaInputs[0] = PS_COMBINERINPUTS(color | alpha, WEATHER_HALO2_COMBINER_ONE | alpha, alpha, alpha);
	}
	definition.PSC0Mapping = 0xFFFFFFFFUL;
	definition.PSC1Mapping = 0xFFFFFFFFUL;
	definition.PSFinalCombinerInputsABCD = PS_COMBINERINPUTS(WEATHER_HALO2_COMBINER_TEMPORARY0, WEATHER_HALO2_COMBINER_ONE, 0, 0);
	definition.PSFinalCombinerInputsEFG = PS_COMBINERINPUTS(0, 0, WEATHER_HALO2_COMBINER_TEMPORARY0 | alpha,
		WEATHER_HALO2_COMBINER_CLAMP_COLOR_SUM);
	definition.PSFinalCombinerConstants = 0x1FF;
	D3DDevice_SetPixelShaderProgram(&definition);
}

static DWORD weather_halo2_float_bits(
	real value)
{
	DWORD bits;

	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

/* K weather_particles_render @retail 0x391f0, one view: the particles of
positive age as textured points, or lines (type 2) from where they were a
trail's length ago */
static void weather_halo2_particles_render(
	struct weather_particle_volume_halo2 *volume)
{
	boolean lines = volume->type == _weather_particle_halo2_line;
	struct weather_particle_block_halo2 *block = weather_halo2_block(volume);
	struct weather_particle_vertex_halo2 *vertices = block ? xbox_pointer(block->vertices) : NULL;
	struct weather_particle_motion_halo2 *motions = block ? xbox_pointer(block->particles) : NULL;
	DWORD first_alpha;
	DWORD second_alpha;
	real point_size_scale;
	long i;

	/* (MCC maps: the particles' program is our copy of the Xbox's, in
	shaders_halo2_global_vertex_shader_select; HALO_H2_ENGINE_MCC_WEATHER=0
	leaves them out there, to compare) */
	if (!vertices || !motions || (halo2_mcc_loaded() && getenv("HALO_H2_ENGINE_MCC_WEATHER") &&
		!strcmp(getenv("HALO_H2_ENGINE_MCC_WEATHER"), "0")))
	{
		weather_halo2_globals.statistics.volumes_missing++;
		return;
	}
	shaders_halo2_reset();
	if (!shaders_halo2_global_vertex_shader_select(WEATHER_HALO2_GLOBAL_VERTEX_SHADER, 0, 0, NULL))
	{
		weather_halo2_globals.statistics.volumes_missing++;
		return;
	}
	/* (K render_view_set_constants: the view's rows, which stay set from the
	view's start) */
	weather_halo2_set_shader(lines);
	if (!lines)
	{
		D3DDevice_SetRenderState(D3DRS_POINTSPRITEENABLE, TRUE);
		D3DDevice_SetRenderState(D3DRS_POINTSCALEENABLE, TRUE);
		D3DDevice_SetRenderState(D3DRS_POINTSCALE_A, weather_halo2_float_bits(0.0f));
		D3DDevice_SetRenderState(D3DRS_POINTSCALE_B, weather_halo2_float_bits(0.0f));
		D3DDevice_SetRenderState(D3DRS_POINTSCALE_C, weather_halo2_float_bits(1.0f));
	}
	first_alpha = (DWORD)(long)(volume->first_alpha * WEATHER_HALO2_ALPHA_SCALE) << WEATHER_HALO2_ALPHA_SHIFT;
	second_alpha = (DWORD)(long)(volume->second_alpha * WEATHER_HALO2_ALPHA_SCALE) << WEATHER_HALO2_ALPHA_SHIFT;
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ALPHAREF, 0);
	D3DDevice_SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ZENABLE, D3DZB_USEW);
	D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	if (!lines)
	{
		/* K texture_stage_bind_tag_bitmap(bitmap, 0, 3): (ours) clamped and
		filtered */
		D3DDevice_SetTexture(WEATHER_HALO2_BITMAP_STAGE, bitmaps_halo2_texture(volume->bitmap.index, 0));
		D3DDevice_SetTextureStageState(WEATHER_HALO2_BITMAP_STAGE, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
		D3DDevice_SetTextureStageState(WEATHER_HALO2_BITMAP_STAGE, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
		D3DDevice_SetTextureStageState(WEATHER_HALO2_BITMAP_STAGE, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState(WEATHER_HALO2_BITMAP_STAGE, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
		D3DDevice_SetTextureStageState(WEATHER_HALO2_BITMAP_STAGE, D3DTSS_MIPFILTER, D3DTEXF_LINEAR);
		D3DDevice_Begin(D3DPT_POINTLIST);
	}
	else
	{
		D3DDevice_SetRenderState(D3DRS_LINEWIDTH, weather_halo2_float_bits(volume->line_width));
		D3DDevice_Begin(D3DPT_LINELIST);
	}
	/* K passes the size times 2^24 - 1 (k_weather_point_size_scale) in the
	position's w, and the program divides it by the point's w, which K's
	projection rows scale by 2^24 - 1 over the far distance
	(render_projection_set_constants): the program's point size is the size
	times the far distance over the depth, in the Xbox's pixels (480 lines).
	(ours) our device takes it in the screen's pixels, so it goes in times
	the screen's pixels per Xbox pixel down its height. (Our reading: the
	NV2A's point scale, on with A and B 0 and C 1, adds nothing to the
	program's size; to check against a retail frame) */
	point_size_scale = WEATHER_HALO2_POINT_SIZE_SCALE * D3DDevice_PortScreenPixelScale();
	for (i = 0; i < block->count; i++)
	{
		struct weather_particle_vertex_halo2 const *vertex = &vertices[i];
		struct weather_particle_motion_halo2 const *particle = &motions[i];

		if (!(particle->age > 0.0f))
			continue;
		if (!lines)
		{
			D3DDevice_SetVertexDataColor(WEATHER_HALO2_COLOR_ATTRIBUTE, vertex->color);
			D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, vertex->position[0], vertex->position[1], vertex->position[2],
				vertex->size * point_size_scale);
		}
		else
		{
			real scale = weather_halo2_globals.elapsed;
			real start[3];
			long k;

			for (k = 0; k < 3; k++)
				start[k] = vertex->position[k] - (particle->velocity[k] * scale) * volume->trail_length;
			D3DDevice_SetVertexDataColor(WEATHER_HALO2_COLOR_ATTRIBUTE, (vertex->color & WEATHER_HALO2_RGB_MASK) | first_alpha);
			D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, start[0], start[1], start[2], 1.0f);
			D3DDevice_SetVertexDataColor(WEATHER_HALO2_COLOR_ATTRIBUTE, (vertex->color & WEATHER_HALO2_RGB_MASK) | second_alpha);
			D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, vertex->position[0], vertex->position[1], vertex->position[2], 1.0f);
		}
		weather_halo2_globals.statistics.particles++;
	}
	D3DDevice_End();
	D3DDevice_SetRenderState(D3DRS_POINTSPRITEENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_POINTSCALEENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	if (!lines)
		D3DDevice_SetTexture(WEATHER_HALO2_BITMAP_STAGE, NULL);
	shaders_halo2_reset();
	weather_halo2_globals.statistics.volumes_drawn++;
}

/* ---------- public code */

/* K weather_update_and_render @retail 0x36b50, one view */
void weather_halo2_update_and_render(
	struct rasterizer_halo2_camera const *view,
	struct visibility_halo2_result const *visibility,
	real time)
{
	struct structure_bsp_render_halo2 const *bsp = cache_files_halo2_structure_bsp_data();
	struct structure_bsp_weather_halo2 const *palette;
	struct collision_bsp_halo2 const *collision;
	struct level_cluster_halo2 const *camera_cluster;
	struct weather_halo2_frame frame;
	real distances[WEATHER_HALO2_PALETTE_LIMIT];
	boolean visible[WEATHER_HALO2_PALETTE_LIMIT];
	long i;

	memset(&weather_halo2_globals.statistics, 0, sizeof(weather_halo2_globals.statistics));
	if (!bsp || !visibility)
		return;
	/* K render_bsp_begin: the structure's weather reset when it loads */
	if (weather_halo2_globals.structure != bsp)
	{
		weather_halo2_initialize(bsp);
		weather_halo2_globals.structure = bsp;
	}
	/* K: view 0 times the update (the fade's with it) */
	if (weather_halo2_globals.update_time != 0.0f)
	{
		weather_halo2_globals.elapsed = time - weather_halo2_globals.update_time;
		if (weather_halo2_globals.elapsed < 0.0f)
			weather_halo2_globals.elapsed = 0.0f;
	}
	else
	{
		weather_halo2_globals.elapsed = 0.0f;
	}
	weather_halo2_globals.update_time = time;
	/* (debug, not Kirk's: HALO_H2_ENGINE_WEATHER_SECONDS=<seconds> counts
	that many as passed in a frame whose time stands still, as the headless
	frames' does, so that the weather there moves as it does in play) */
	{
		char const *seconds = getenv("HALO_H2_ENGINE_WEATHER_SECONDS");

		if (seconds && *seconds && weather_halo2_globals.elapsed == 0.0f)
			weather_halo2_globals.elapsed = (real)atof(seconds);
	}
	palette = weather_halo2_palette(bsp);
	if (palette->weathers.count <= 0 || visibility->camera_cluster == NONE)
		return;
	collision = TAG_BLOCK_HALO2_GET(&bsp->collision_bsp, 0, struct collision_bsp_halo2);
	camera_cluster = TAG_BLOCK_HALO2_GET(&bsp->clusters, visibility->camera_cluster, struct level_cluster_halo2);
	if (!camera_cluster)
		return;
	memset(visible, 0, sizeof(visible));
	for (i = 0; i < WEATHER_HALO2_PALETTE_LIMIT; i++)
		distances[i] = WEATHER_HALO2_OUT_OF_REACH;
	for (i = 0; i < visibility->cluster_count; i++)
	{
		long cluster_index = visibility->clusters[i];
		struct level_cluster_halo2 const *cluster = TAG_BLOCK_HALO2_GET(&bsp->clusters, cluster_index, struct level_cluster_halo2);
		struct weather_palette_entry_halo2 const *entry;
		real nearest = WEATHER_HALO2_OUT_OF_REACH;
		long j;

		if (!cluster || cluster->weather_index == NONE || cluster->weather_index < 0 ||
			cluster->weather_index >= WEATHER_HALO2_PALETTE_LIMIT)
		{
			continue;
		}
		entry = TAG_BLOCK_HALO2_GET(&palette->weathers, cluster->weather_index, struct weather_palette_entry_halo2);
		if (!entry || entry->weather.index == NONE)
			continue;
		visible[cluster->weather_index] = TRUE;
		if (cluster_index == visibility->camera_cluster)
		{
			distances[cluster->weather_index] = -1.0f;
			continue;
		}
		/* the portals that lead there straight from the viewer's cluster */
		for (j = 0; collision && j < camera_cluster->portal_indices.count; j++)
		{
			short const *portal_index = TAG_BLOCK_HALO2_GET(&camera_cluster->portal_indices, j, short);
			struct structure_portal_halo2 const *portal = portal_index && *portal_index != NONE ?
				TAG_BLOCK_HALO2_GET(&bsp->portals, *portal_index, struct structure_portal_halo2) : NULL;
			struct collision_bsp_plane_halo2 const *plane;
			real distance;

			if (!portal || (portal->back_cluster_index != cluster_index && portal->front_cluster_index != cluster_index))
				continue;
			plane = TAG_BLOCK_HALO2_GET(&collision->planes, portal->plane_index, struct collision_bsp_plane_halo2);
			if (!plane)
				continue;
			distance = 0.0f - (plane->plane.n.i * view->position[0] + plane->plane.n.j * view->position[1] +
				plane->plane.n.k * view->position[2] - plane->plane.d);
			if (0.0f > distance)
				distance = 0.0f - distance;
			if (nearest > distance)
				nearest = distance;
		}
		if (distances[cluster->weather_index] > nearest)
			distances[cluster->weather_index] = nearest;
	}
	weather_halo2_frame_build(view, &frame);
	for (i = 0; i < WEATHER_HALO2_PALETTE_LIMIT; i++)
	{
		struct weather_palette_entry_halo2 const *entry;
		struct weather_definition_halo2 *definition;
		long j;

		if (!visible[i])
			continue;
		entry = TAG_BLOCK_HALO2_GET(&palette->weathers, i, struct weather_palette_entry_halo2);
		definition = entry ? weather_halo2_tag(entry->weather.index) : NULL;
		if (!definition)
			continue;
		weather_halo2_globals.statistics.weathers++;
		weather_halo2_perturb_wind(&definition->wind);
		for (j = 0; j < definition->fog_banks.count; j++)
		{
			struct weather_layers_halo2 *layers = TAG_BLOCK_HALO2_GET(&definition->fog_banks, j, struct weather_layers_halo2);

			if (layers)
				weather_halo2_fog_layers_update(layers, weather_halo2_globals.elapsed, definition, view, &frame);
		}
		for (j = 0; j < definition->particle_volumes.count; j++)
		{
			struct weather_particle_volume_halo2 *volume =
				TAG_BLOCK_HALO2_GET(&definition->particle_volumes, j, struct weather_particle_volume_halo2);

			if (volume)
				weather_halo2_particles_update(palette, volume, definition, &frame, distances[i]);
		}
		for (j = 0; j < definition->fog_banks.count; j++)
		{
			struct weather_layers_halo2 *layers = TAG_BLOCK_HALO2_GET(&definition->fog_banks, j, struct weather_layers_halo2);

			if (layers && !weather_halo2_globals.logged)
			{
				platform_log("halo2 engine: weather: fog bank %ld: layers %.2f to %.2f ahead, fade by depth %.2f to %.2f, "
					"strengths %.2f %.2f %.2f, flags %lx, color %.2f %.2f %.2f", j, layers->nearest, layers->farthest,
					layers->ramp_start, layers->ramp_end, layers->strengths[0], layers->strengths[1], layers->strengths[2],
					layers->flags, layers->final_color[0], layers->final_color[1], layers->final_color[2]);
			}
			if (layers && weather_halo2_layer_draw(layers))
				weather_halo2_globals.statistics.fog_banks_drawn++;
			else
				weather_halo2_globals.statistics.fog_banks_skipped++;
		}
		for (j = 0; j < definition->particle_volumes.count; j++)
		{
			struct weather_particle_volume_halo2 *volume =
				TAG_BLOCK_HALO2_GET(&definition->particle_volumes, j, struct weather_particle_volume_halo2);

			if (volume)
				weather_halo2_particles_render(volume);
		}
	}
	if (!weather_halo2_globals.logged && weather_halo2_globals.statistics.weathers > 0)
	{
		weather_halo2_globals.logged = TRUE;
		platform_log("halo2 engine: weather: %ld seen, %ld volumes drawn (%ld not read), %ld fog banks drawn, %ld not",
			weather_halo2_globals.statistics.weathers, weather_halo2_globals.statistics.volumes_drawn,
			weather_halo2_globals.statistics.volumes_missing, weather_halo2_globals.statistics.fog_banks_drawn,
			weather_halo2_globals.statistics.fog_banks_skipped);
	}
}

struct weather_halo2_statistics const *weather_halo2_statistics(
	void)
{
	return &weather_halo2_globals.statistics;
}

void weather_halo2_dispose(
	void)
{
	memset(&weather_halo2_globals, 0, sizeof(weather_halo2_globals));
}

#endif
