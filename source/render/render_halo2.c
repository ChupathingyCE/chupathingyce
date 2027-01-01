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

/* ---------- globals */

static struct
{
	boolean map_begun;
	struct fog_state_halo2 fog; /* K the view context's fog record */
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
	render_halo2_globals.map_begun = TRUE;
	return TRUE;
}

void render_halo2_map_end(
	void)
{
	if (!render_halo2_globals.map_begun)
		return;
	bitmaps_halo2_dispose_from_old_map();
	geometry_cache_halo2_dispose_from_old_map();
	shaders_halo2_dispose();
	visibility_halo2_dispose();
	fog_halo2_dispose();
	rasterizer_halo2_dispose();
	render_halo2_globals.map_begun = FALSE;
}

/* K render_draw_and_present_frame (render_frame_views.cpp): the views, then
the present. Here one view (K render_player_view, fullscreen_passes.cpp),
its lightmap stage only */
void render_halo2_frame(
	struct rasterizer_halo2_camera const *camera,
	struct render_halo2_frame_statistics *statistics)
{
	struct structure_render_halo2_statistics structure;

	memset(statistics, 0, sizeof(*statistics));
	if (render_halo2_globals.map_begun)
	{
		struct rasterizer_halo2_camera view = *camera;

		/* K visibility_build_for_camera: the view's query before its passes */
		visibility_halo2_camera_run(&view);
		shaders_halo2_camera_forward_set(view.forward);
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
		shaders_halo2_fog_set(&render_halo2_globals.fog);
		fog_halo2_set_shader_constants(&render_halo2_globals.fog, view.position, view.forward);
		memset(&structure, 0, sizeof(structure));
		/* (debug 2048: the sky alone) */
		if (!(shaders_halo2_debug() & 2048))
			structure_render_halo2_draw(view.position, &structure);
		/* K render_view_passes: the sky after the lightmap stage's modes,
		where the structure left the depth at its farthest */
		if (render_halo2_globals.fog.is_sky_visible)
			statistics->sky_parts = sky_halo2_draw(view.position, view.far_distance);
		/* K render_view_passes: then the fog layers and the fog mode */
		{
			struct structure_render_halo2_statistics fog_statistics;

			memset(&fog_statistics, 0, sizeof(fog_statistics));
			if (!getenv("HALO_H2_ENGINE_FOG_MODE") || getenv("HALO_H2_ENGINE_FOG_MODE")[0] != '0')
				structure_render_halo2_draw_mode(view.position, _render_mode_halo2_fog, &fog_statistics);
			statistics->fog_parts = fog_statistics.parts_drawn;
			if (shaders_halo2_debug() & 16384)
			{
				platform_log("halo2 engine: fog mode: %ld of %ld parts, %ld passes, %ld objects' parts",
					fog_statistics.parts_drawn, fog_statistics.parts, fog_statistics.passes_found, fog_statistics.object_parts);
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
