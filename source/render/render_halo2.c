/*
RENDER_HALO2.C

Halo 2's frame (render_halo2.h). Each function cites its original in Kirk's
Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later).

So far a frame is one view and one pass: the structure's clusters in the
lightmap stage (K render_view_passes, render_lights_shadows_sky.cpp, draws
the stages in its order; the ones after the lightmap come with their
slices). The camera is given (ours: a file in the debug camera's format, or
a default); the player's view comes with the players and the director.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "render/render_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include "../../port/common/halo2/render/halo2_render.h"
#include "../../port/common/halo2/render/shader_animations_halo2.h"
#include "../../port/common/halo2/ui/halo2_ui.h"
#include "main/main_halo2.h"
#include <xdk_d3d8.h>
#include "game/game_engine_halo2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

/* (ours) the clip distances until the camera's come (K g_render_near_depth,
the scenario's far clip) */
#define RENDER_HALO2_NEAR_DISTANCE 0.0625f
#define RENDER_HALO2_FAR_DISTANCE 1024.0f
/* (ours) a 70-degree view across, the debug camera's default */
#define RENDER_HALO2_FIELD_OF_VIEW 1.2217305f
/* (ours) the clear until the sky and fog are drawn */
#define RENDER_HALO2_CLEAR_COLOR 0xFF303848UL

/* K s_bloom_settings (render_device.cpp): the fades of the game (0) and of
cutscenes (1) in main_halo2_storage's block */
enum
{
	RENDER_HALO2_BLOOM_ENTRY_SIZE = 0x18,
	RENDER_HALO2_BLOOM_TIMES = 4,
	RENDER_HALO2_BLOOM_STRENGTHS = 0xC,
	RENDER_HALO2_BLOOM_ADJUSTMENTS = 0x14,
	/* K s_timed_effect_globals::screen_gamma */
	RENDER_HALO2_TIMED_SCREEN_GAMMA = 0x3F8,
};
/* K screen_effects_draw's numbers (render_device.cpp) */
#define RENDER_HALO2_DEFAULT_BLOOM_THRESHOLD 0.9f
#define RENDER_HALO2_MINIMUM_BLOOM_FADE 0.0001f

/* ---------- globals */

static struct
{
	boolean map_begun;
	struct fog_state_halo2 fog; /* K the view context's fog record */
	real current_gamma; /* K g_render_current_gamma */
	real time; /* K g_frame_parameters.time: the frame's g_render_time */
	/* K g_render_time (object_render_cache.cpp): the game's seconds since the
	map began, added each frame (K game_loop_frame_update @retail 0x137ed0,
	only while the simulation runs), and the game time it last added */
	double render_time;
	long render_game_time;
} render_halo2_globals;

/* ---------- private code */

/* (ours) HALO_H2_ENGINE_FOG=0 draws without fog, to compare */
static boolean render_halo2_fog_enabled(
	void)
{
	static long enabled = -1;

	if (enabled < 0)
	{
		char const *value = getenv("HALO_H2_ENGINE_FOG");

		enabled = !(value && value[0] == '0');
	}
	return enabled != 0;
}

static void render_halo2_camera_screen(
	struct rasterizer_halo2_camera *camera)
{
	long width, height;

	rasterizer_halo2_screen_size(&width, &height);
	camera->left = 0;
	camera->top = 0;
	camera->right = (short)width;
	camera->bottom = (short)height;
	camera->near_distance = RENDER_HALO2_NEAR_DISTANCE;
	camera->far_distance = RENDER_HALO2_FAR_DISTANCE;
}

/* ---------- public code */

/* K render_map_begin (the render row, K game_subsystem_callbacks.cpp): the
device and the geometry cache's memory for the map (K
geometry_cache_memory_initialize) */
boolean render_halo2_map_begin(
	void)
{
	render_halo2_map_end();
	if (!rasterizer_halo2_initialize())
		return FALSE;
	if (!geometry_cache_halo2_initialize_for_new_map())
	{
		rasterizer_halo2_dispose();
		return FALSE;
	}
	/* K texture_cache_initialize_for_new_map: the pages left (none: the
	structure draws untextured) */
	bitmaps_halo2_initialize_for_new_map();
	ui_halo2_map_begin();
	/* K render_map_begin (render_device.cpp @retail 0x22590): both fades
	end at a base strength and adjustment of 0.5 */
	if (main_halo2_storage.bloom_settings)
	{
		unsigned char *settings = main_halo2_storage.bloom_settings;
		real half = 0.5f;
		long entry;

		memset(settings, 0, 4);
		for (entry = 0; entry < 2; entry++)
		{
			memcpy(settings + entry * RENDER_HALO2_BLOOM_ENTRY_SIZE + RENDER_HALO2_BLOOM_STRENGTHS + 4, &half, sizeof(half));
			memcpy(settings + entry * RENDER_HALO2_BLOOM_ENTRY_SIZE + RENDER_HALO2_BLOOM_ADJUSTMENTS + 4, &half, sizeof(half));
		}
	}
	render_halo2_globals.current_gamma = 1.0f;
	/* K render_reset_for_map (@retail 0x2b540): the clock from 0 */
	render_halo2_globals.time = 0.0f;
	render_halo2_globals.render_time = 0.0;
	/* (the game time counts from 0 at the map's start, K
	game_time_globals_initialize; ticks run before the first frame add their
	seconds to it, as K's next frame update does) */
	render_halo2_globals.render_game_time = 0;
	render_halo2_globals.map_begun = TRUE;
	return TRUE;
}

void render_halo2_map_end(
	void)
{
	if (!render_halo2_globals.map_begun)
		return;
	ui_halo2_map_end();
	bitmaps_halo2_dispose_from_old_map();
	geometry_cache_halo2_dispose_from_old_map();
	shaders_halo2_dispose();
	visibility_halo2_dispose();
	fog_halo2_dispose();
	particle_render_halo2_dispose();
	weather_halo2_dispose();
	fullscreen_halo2_dispose();
	rasterizer_halo2_dispose();
	render_halo2_globals.map_begun = FALSE;
}

static real render_halo2_bloom_value(
	unsigned char const *settings,
	long offset)
{
	real value;

	memcpy(&value, settings + offset, sizeof(value));
	return value;
}

/* K bloom_get_current_settings (render_device.cpp @retail 0x137a0): the
bloom's base strength and adjustment, along the game's or the cutscene's
fade */
static void render_halo2_bloom_current_settings(
	real now,
	real *strength,
	real *adjustment)
{
	unsigned char const *settings = main_halo2_storage.bloom_settings;
	long entry;
	real times[2], strengths[2], adjustments[2];
	long i;

	*strength = 0.0f;
	*adjustment = 0.0f;
	if (!settings)
		return;
	entry = 4 + (settings[0] ? RENDER_HALO2_BLOOM_ENTRY_SIZE : 0);
	for (i = 0; i < 2; i++)
	{
		times[i] = render_halo2_bloom_value(settings, entry + RENDER_HALO2_BLOOM_TIMES - 4 + i * 4);
		strengths[i] = render_halo2_bloom_value(settings, entry + RENDER_HALO2_BLOOM_STRENGTHS - 4 + i * 4);
		adjustments[i] = render_halo2_bloom_value(settings, entry + RENDER_HALO2_BLOOM_ADJUSTMENTS - 4 + i * 4);
	}
	if (now <= times[0])
	{
		*strength = strengths[0];
		*adjustment = adjustments[0];
	}
	else if (!(now > times[1]) && times[1] - times[0] > RENDER_HALO2_MINIMUM_BLOOM_FADE)
	{
		real fraction = (now - times[0]) / (times[1] - times[0]);

		*strength = (strengths[1] - strengths[0]) * fraction + strengths[0];
		*adjustment = (adjustments[1] - adjustments[0]) * fraction + adjustments[0];
	}
	else
	{
		*strength = strengths[1];
		*adjustment = adjustments[1];
	}
}

/* K frame_apply_parameters' gamma (render_device.cpp @retail 0x12a50): the
timed effects' screen gamma, drawn toward the fog's gamma by its weight
for one full-screen view; the ramp set only when it changes (from 1) */
static void render_halo2_gamma_apply(
	struct rasterizer_halo2_camera const *camera)
{
	long width, height;
	real gamma = 1.0f;
	real fog_weight, fog_gamma;

	if (main_halo2_storage.timed_effects)
		memcpy(&gamma, (unsigned char const *)main_halo2_storage.timed_effects + RENDER_HALO2_TIMED_SCREEN_GAMMA, sizeof(gamma));
	fog_halo2_gamma_get(&fog_weight, &fog_gamma);
	rasterizer_halo2_screen_size(&width, &height);
	if (fog_weight > 0.0f && camera->left == 0 && camera->top == 0 && camera->right == width && camera->bottom == height)
	{
		real weight = fog_weight > 1.0f ? 1.0f : fog_weight;

		gamma += (fog_gamma - gamma) * weight;
	}
	if (gamma < 0.1f)
		gamma = 1.0f;
	if (render_halo2_globals.current_gamma != gamma)
	{
		rasterizer_halo2_gamma_set(gamma);
		render_halo2_globals.current_gamma = gamma;
	}
}

/* K screen_effects_draw's bloom (render_device.cpp @retail 0x13870): the
strength and threshold it gives render_filter_bloom, the fog's bloom
drawn in by its gamma weight (fullscreen_passes_halo2.c draws it) */
static void render_halo2_bloom_settings(
	real *strength,
	real *threshold)
{
	real adjustment;

	*threshold = RENDER_HALO2_DEFAULT_BLOOM_THRESHOLD;
	render_halo2_bloom_current_settings(render_halo2_globals.time, strength, &adjustment);
	if (*strength > 0.0f)
	{
		real scaled = (adjustment + 1.0f) * *strength * 0.5f;

		*strength = scaled < 0.0f ? 0.0f : scaled > 1.0f ? 1.0f : scaled;
		if (render_halo2_globals.fog.gamma_weight > 0.0f)
		{
			*threshold = (render_halo2_globals.fog.brightness_threshold - *threshold) * render_halo2_globals.fog.gamma_weight + *threshold;
			*strength = (render_halo2_globals.fog.bloom_strength - *strength) * render_halo2_globals.fog.gamma_weight + *strength;
		}
	}
}

/* K game_loop_frame_update (game_loop.cpp @retail 0x137ed0): the game's
seconds since the last frame added to g_render_time (ours: the ticks run
since, each its seconds_per_tick), then K draw_all_views (@retail 0x2b5d0)
sets the frame's time from it */
static void render_halo2_time_update(
	void)
{
	struct main_halo2_game_time const *game_time = main_halo2_game_time();

	if (game_time)
	{
		long ticks = game_time->game_time - render_halo2_globals.render_game_time;

		if (ticks > 0)
			render_halo2_globals.render_time += (double)((real)ticks * game_time->seconds_per_tick);
		render_halo2_globals.render_game_time = game_time->game_time;
	}
	render_halo2_globals.time = (real)render_halo2_globals.render_time;
	/* K draw_all_views (@retail 0x2b5d0): g_frame_parameters.time, which the
	shaders' time-driven curves read (shader_function_evaluate @retail
	0x1b230), is g_render_time for the frame the world and the HUD draw in */
	shader_animations_halo2_time_set(render_halo2_globals.time);
}

/* a stage on unless its variable is 0 (to compare) */
static boolean render_halo2_stage_enabled(
	char const *name)
{
	char const *value = getenv(name);

	return !value || value[0] != '0';
}

/* K render_draw_and_present_frame (render_frame_views.cpp): the views, then
the present. Here one view (K render_player_view, fullscreen_passes.cpp),
its lightmap stage only */
static long render_halo2_first_person_user = NONE;

void render_halo2_first_person_user_set(
	long user_index)
{
	render_halo2_first_person_user = user_index;
}

/* K render_view_passes: the first-person models after the view's
transparent queue (K first_person_geometry_draw: the modes up to the
lights, then K transparent_queue_draw_and_empty; ours: a depth pass of
ours first as the structure's, and no lights yet); HALO_H2_ENGINE_FIRST_PERSON_MODELS=0 leaves
them out, to compare */
static void render_halo2_first_person_draw(
	struct rasterizer_halo2_camera const *view,
	struct render_halo2_frame_statistics *statistics)
{
	if (!object_render_halo2_first_person_model_count() || !render_halo2_stage_enabled("HALO_H2_ENGINE_FIRST_PERSON_MODELS"))
		return;
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, 0);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	object_render_halo2_first_person_draw(_render_mode_halo2_lightmap, TRUE);
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_ALL);
	/* the offscreen mode into its target again (the lightmap mode's
	object passes read it at their own pixels) */
	if (rasterizer_halo2_offscreen_begin())
	{
		object_render_halo2_first_person_draw(_render_mode_halo2_offscreen, FALSE);
		rasterizer_halo2_offscreen_end();
		shaders_halo2_engine_texture_set(_engine_texture_halo2_offscreen, rasterizer_halo2_offscreen_texture());
		shaders_halo2_engine_texture_set(_engine_texture_halo2_offscreen_with_size, rasterizer_halo2_offscreen_texture());
	}
	statistics->first_person_parts = object_render_halo2_first_person_draw(_render_mode_halo2_lightmap, FALSE);
	if (render_halo2_stage_enabled("HALO_H2_ENGINE_ILLUM_MODE"))
		object_render_halo2_first_person_draw(_render_mode_halo2_last_before_lights, FALSE);
	transparent_queue_halo2_begin(view->position, shaders_halo2_camera_forward_get());
	object_render_halo2_first_person_draw(_render_mode_halo2_transparent, FALSE);
	transparent_queue_halo2_draw();
	shaders_halo2_reset();
}

void render_halo2_frame(
	struct rasterizer_halo2_camera const *camera,
	struct render_halo2_frame_statistics *statistics)
{
	struct structure_render_halo2_statistics structure;

	memset(statistics, 0, sizeof(*statistics));
	if (render_halo2_globals.map_begun)
	{
		struct rasterizer_halo2_camera view = *camera;

		render_halo2_time_update();
		/* K visibility_build_for_camera: the view's query before its passes */
		visibility_halo2_camera_run(&view);
		shaders_halo2_camera_forward_set(view.forward);
		object_render_halo2_first_person_update(render_halo2_first_person_user, &view);
		statistics->first_person_models = object_render_halo2_first_person_model_count();
		/* K render_player_view: the camera's sky, then the view's fog
		(fog_state_compute_for_view), the sky's clear color as its
		background */
		{
			real clear_color[3];
			boolean has_clear_color = FALSE;
			boolean has_sky = sky_halo2_view_sky(clear_color, &has_clear_color);

			fog_halo2_compute_for_view(visibility_halo2_camera_result()->camera_cluster, &render_halo2_globals.fog,
				view.position, view.forward, has_sky, render_halo2_fog_enabled());
			if (has_clear_color)
				memcpy(render_halo2_globals.fog.background_color, clear_color, sizeof(clear_color));
			/* K: fog can bring the far distance nearer */
			if (render_halo2_globals.fog.has_far_clip && view.far_distance > render_halo2_globals.fog.far_clip_distance &&
				render_halo2_globals.fog.far_clip_distance > view.near_distance)
			{
				view.far_distance = render_halo2_globals.fog.far_clip_distance;
			}
		}
		/* K render_world_view: the saved frame's clear color is the fog's
		background; view_stack_activate_frame sets the fog's constants */
		rasterizer_halo2_frame_begin(0xFF000000UL | fog_halo2_pack_color3f(render_halo2_globals.fog.background_color));
		rasterizer_halo2_view_begin(&view);
		fullscreen_halo2_view_set(&view);
		shaders_halo2_fog_set(&render_halo2_globals.fog);
		fog_halo2_set_shader_constants(&render_halo2_globals.fog, view.position, view.forward);
		memset(&structure, 0, sizeof(structure));
		/* (debug 2048: the sky alone) */
		if (!(shaders_halo2_debug() & 2048))
			structure_render_halo2_draw(view.position, &structure);
		/* K render_view_passes: the last mode before the lights, the
		self-illumination (HALO_H2_ENGINE_ILLUM_MODE=0 leaves it out, to
		compare); no lights are drawn yet, so it follows the lightmap mode */
		if (!(shaders_halo2_debug() & 2048) && render_halo2_stage_enabled("HALO_H2_ENGINE_ILLUM_MODE"))
		{
			struct structure_render_halo2_statistics illum;

			memset(&illum, 0, sizeof(illum));
			structure_render_halo2_draw_mode(view.position, _render_mode_halo2_last_before_lights, &illum);
			statistics->illum_parts = illum.parts_drawn;
			if (shaders_halo2_debug() & 16384)
			{
				platform_log("halo2 engine: last mode before the lights: %ld of %ld parts, %ld passes, %ld objects' parts",
					illum.parts_drawn, illum.parts, illum.passes_found, illum.object_parts);
			}
		}
		/* K render_view_passes: the sky after the lightmap stage's modes,
		where the structure left the depth at its farthest */
		if (render_halo2_globals.fog.is_sky_visible)
			statistics->sky_parts = sky_halo2_draw(view.position, view.far_distance);
		/* K render_view_passes: then the fog layers and the fog mode */
		{
			struct structure_render_halo2_statistics fog_statistics;

			/* K fog_layers_draw (HALO_H2_ENGINE_FOG_PASS=0 leaves it out, to
			compare) */
			if (render_halo2_stage_enabled("HALO_H2_ENGINE_FOG_PASS"))
			{
				struct fog_state_halo2 pass_fog = render_halo2_globals.fog;
				/* (debug, not Kirk's: HALO_H2_ENGINE_FOG_FLAT="amount red
				green blue" draws the flat pass with that flat fog, to see it
				on maps whose fog has none) */
				char const *flat = getenv("HALO_H2_ENGINE_FOG_FLAT");

				if (flat && *flat && sscanf(flat, "%f %f %f %f", &pass_fog.flat_amount, &pass_fog.flat_color[0],
					&pass_fog.flat_color[1], &pass_fog.flat_color[2]) == 4)
				{
					pass_fog.fog_mode = _fog_mode_halo2_flat;
					pass_fog.draws_layers_with_plane = FALSE;
				}
				statistics->fog_quads = fullscreen_halo2_fog_layers_draw(&pass_fog);
			}
			if (shaders_halo2_debug() & 16384)
				platform_log("halo2 engine: fog screen pass: %ld screen quads", statistics->fog_quads);
			memset(&fog_statistics, 0, sizeof(fog_statistics));
			if (render_halo2_stage_enabled("HALO_H2_ENGINE_FOG_MODE"))
				structure_render_halo2_draw_mode(view.position, _render_mode_halo2_fog, &fog_statistics);
			statistics->fog_parts = fog_statistics.parts_drawn;
			if (shaders_halo2_debug() & 16384)
			{
				platform_log("halo2 engine: fog mode: %ld of %ld parts, %ld passes, %ld objects' parts",
					fog_statistics.parts_drawn, fog_statistics.parts, fog_statistics.passes_found, fog_statistics.object_parts);
			}
		}
		/* K render_view_passes: the water mode, then the transparent mode
		(before the sorted transparent queue) */
		{
			struct structure_render_halo2_statistics later;

			memset(&later, 0, sizeof(later));
			if (render_halo2_stage_enabled("HALO_H2_ENGINE_WATER_MODE"))
				structure_render_halo2_draw_mode(view.position, _render_mode_halo2_water, &later);
			statistics->water_parts = later.parts_drawn;
			if (shaders_halo2_debug() & 16384)
			{
				platform_log("halo2 engine: water mode: %ld of %ld parts, %ld passes, %ld objects' parts",
					later.parts_drawn, later.parts, later.passes_found, later.object_parts);
			}
			memset(&later, 0, sizeof(later));
			/* the transparent mode fills the transparent queue (K
			render_queue_add_visible_part), drawn after it (K
			transparent_queue_draw; HALO_H2_ENGINE_TRANSPARENT_QUEUE=0 draws
			its parts in the mode, in the regular order, to compare) */
			transparent_queue_halo2_begin(view.position, shaders_halo2_camera_forward_get());
			/* K render_view_passes: the weather before the transparent mode
			(HALO_H2_ENGINE_WEATHER=0 leaves it out, to compare) */
			if (render_halo2_stage_enabled("HALO_H2_ENGINE_WEATHER"))
			{
				weather_halo2_update_and_render(&view, visibility_halo2_camera_result(), render_halo2_globals.time);
				statistics->weather_particles = weather_halo2_statistics()->particles;
			}
			if (render_halo2_stage_enabled("HALO_H2_ENGINE_TRANSPARENT"))
				structure_render_halo2_draw_mode(view.position, _render_mode_halo2_transparent, &later);
			statistics->transparent_parts = later.parts_drawn;
			/* K render_view_passes: the game type's marks in the world (the
			hill and bomb site rings) into the transparent queue, after the
			transparent mode (K game_engine_render_world_for_player) */
			hud_halo2_camera_set(&view);
			game_engine_halo2_render_world_for_player();
			/* K render_queues_build's particle_systems_queue_for_view: the
			particles' locations into the same queue
			(HALO_H2_ENGINE_PARTICLES=0 leaves them out, to compare) */
			particle_render_halo2_view_begin(&view, &render_halo2_globals.fog);
			if (render_halo2_stage_enabled("HALO_H2_ENGINE_PARTICLES"))
				statistics->particle_locations = particle_render_halo2_queue_for_view();
			statistics->transparent_items = transparent_queue_halo2_draw();
			shaders_halo2_reset();
			render_halo2_first_person_draw(&view, statistics);
			if (shaders_halo2_debug() & 16384)
			{
				long queued, dropped;

				transparent_queue_halo2_statistics(&queued, &dropped);
				platform_log("halo2 engine: transparent mode: %ld of %ld parts, %ld passes, %ld objects' parts; "
					"transparent queue: %ld items drawn of %ld (%ld dropped)",
					later.parts_drawn, later.parts, later.passes_found, later.object_parts, statistics->transparent_items,
					queued, dropped);
				platform_log("halo2 engine: particles: %ld locations queued, %ld drawn, %ld sprites; %ld passes missing, %ld models "
					"and %ld other stages not drawn", statistics->particle_locations, particle_render_halo2_statistics()->locations_drawn,
					particle_render_halo2_statistics()->sprites, particle_render_halo2_statistics()->passes_missing,
					particle_render_halo2_statistics()->models_skipped, particle_render_halo2_statistics()->material_skipped);
				platform_log("halo2 engine: weather: %ld seen, %ld volumes drawn (%ld not read), %ld particles, %ld fog banks drawn, "
					"%ld not", weather_halo2_statistics()->weathers, weather_halo2_statistics()->volumes_drawn,
					weather_halo2_statistics()->volumes_missing, weather_halo2_statistics()->particles,
					weather_halo2_statistics()->fog_banks_drawn, weather_halo2_statistics()->fog_banks_skipped);
			}
		}
		/* K frame_apply_parameters' gamma, and screen_effects_draw's bloom */
		render_halo2_gamma_apply(&view);
		{
			real bloom_strength, bloom_threshold;

			render_halo2_bloom_settings(&bloom_strength, &bloom_threshold);
			statistics->bloom_strength = bloom_strength;
			statistics->bloom_threshold = bloom_threshold;
			statistics->gamma = render_halo2_globals.current_gamma;
			/* K screen_effects_draw: the bloom over the finished view
			(HALO_H2_ENGINE_BLOOM=0 leaves it out, to compare) */
			if (render_halo2_stage_enabled("HALO_H2_ENGINE_BLOOM"))
			{
				long before = fullscreen_halo2_draw_count();
				/* (debug: HALO_H2_ENGINE_BLOOM_THRESHOLD draws it at another
				threshold, to see the passes at work; not Kirk's) */
				char const *debug_threshold = getenv("HALO_H2_ENGINE_BLOOM_THRESHOLD");

				if (debug_threshold && *debug_threshold)
					bloom_threshold = (real)atof(debug_threshold);
				fullscreen_halo2_bloom_draw(bloom_strength, bloom_threshold);
				statistics->bloom_quads = fullscreen_halo2_draw_count() - before;
			}
			if (shaders_halo2_debug() & 16384)
			{
				platform_log("halo2 engine: gamma %.3f, bloom strength %.3f threshold %.3f, %ld screen quads",
					render_halo2_globals.current_gamma, bloom_strength, bloom_threshold, statistics->bloom_quads);
			}
		}
		statistics->clusters = structure.clusters;
		statistics->clusters_linked = structure.clusters_linked;
		statistics->parts = structure.parts;
		statistics->parts_drawn = structure.parts_drawn;
		statistics->triangles = structure.triangles;
		statistics->passes_found = structure.passes_found;
		statistics->passes_missing = structure.passes_missing;
		statistics->passes_textured = structure.passes_textured;
		statistics->objects = structure.objects;
		statistics->objects_drawn = structure.objects_drawn;
		statistics->object_parts = structure.object_parts;
		bitmaps_halo2_statistics(&statistics->bitmap_reads, &statistics->bitmap_bytes, &statistics->bitmap_failures);
		shaders_halo2_statistics(&statistics->programs, &statistics->program_failures);
		geometry_cache_halo2_statistics(&statistics->geometry_reads, &statistics->geometry_bytes,
			&statistics->geometry_evictions);
		/* K physical_memory_new_frame, for each page cache once a frame */
		geometry_cache_halo2_new_frame();
		bitmaps_halo2_new_frame();
		/* K render_player_view: the HUD and the screens over the view */
		ui_halo2_render(camera->right - camera->left, camera->bottom - camera->top);
	}
	else
	{
		rasterizer_halo2_frame_begin(RENDER_HALO2_CLEAR_COLOR);
	}
	rasterizer_halo2_frame_end();
}

FILE *platform_host_fopen(char const *path, char const *mode);

boolean render_halo2_camera_load(
	char const *path,
	struct rasterizer_halo2_camera *camera)
{
	/* (a host path, not the Xbox's: the platform layer's fopen would
	translate it into the data root) */
	FILE *file = platform_host_fopen(path, "r");
	boolean read;

	if (!file)
		return FALSE;
	render_halo2_camera_screen(camera);
	read = fscanf(file, "%f %f %f %f %f %f %f %f %f %f", &camera->position[0], &camera->position[1], &camera->position[2],
		&camera->forward[0], &camera->forward[1], &camera->forward[2], &camera->up[0], &camera->up[1], &camera->up[2],
		&camera->horizontal_field_of_view) == 10;
	fclose(file);
	return read;
}

void render_halo2_camera_default(
	struct rasterizer_halo2_camera *camera)
{
	static real const position[3] = { -8.99f, 1.03f, -9.58f };
	static real const forward[3] = { 0.696f, 0.718f, 0.0f };
	static real const up[3] = { 0.0f, 0.0f, 1.0f };

	render_halo2_camera_screen(camera);
	memcpy(camera->position, position, sizeof(position));
	memcpy(camera->forward, forward, sizeof(forward));
	memcpy(camera->up, up, sizeof(up));
	camera->horizontal_field_of_view = RENDER_HALO2_FIELD_OF_VIEW;
}

#endif
