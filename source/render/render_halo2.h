/*
RENDER_HALO2.H

Halo 2's frame (docs/halo2-engine.md): render's Halo 2 branch, beside Halo
1's render.c. A frame is views, each drawn in passes; the pieces Halo 1 has
none of are in port/common/halo2/render (halo2_render.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_frame_views.cpp, K/src/rendering/fullscreen_passes.cpp,
K/src/rendering/render_lights_shadows_sky.cpp.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __RENDER_HALO2_H
#define __RENDER_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "rasterizer/rasterizer_halo2.h"

/* ---------- structures */

/* what a frame drew, for the logs and tests */
struct render_halo2_frame_statistics
{
	long clusters;
	long clusters_linked;
	long parts;
	long parts_drawn;
	long triangles;
	long passes_found;
	long passes_missing;
	long passes_textured;
	long bitmap_reads;
	long bitmap_bytes;
	long bitmap_failures;
	long programs;
	long program_failures;
	long geometry_reads;
	long geometry_bytes;
	long geometry_evictions;
	long sky_parts;
	long fog_parts; /* parts drawn in the fog mode */
	long transparent_parts; /* parts drawn in the transparent mode */
	long water_parts; /* parts drawn in the water mode */
	long illum_parts; /* parts drawn in the last mode before the lights (self-illumination) */
	real gamma; /* K frame_apply_parameters' gamma */
	real bloom_strength; /* K screen_effects_draw's, for render_filter_bloom */
	real bloom_threshold;
	long bloom_quads; /* the screen quads the bloom drew (0: none) */
	long fog_quads; /* the screen quads the fog's screen pass drew (0: none) */
	long transparent_items; /* the transparent queue's items drawn */
	long particle_locations; /* the particles' locations queued */
	long weather_particles; /* the weather's particles drawn */
	long objects;
	long objects_drawn;
	long object_parts;
	long first_person_models; /* the view unit's first-person models (K g_first_person_render_models) */
	long first_person_parts; /* their parts drawn in the lightmap mode */
};

/* ---------- prototypes/RENDER_HALO2.C */

/* K render_map_begin / render_map_end (the render row of the subsystem
table): the device, and the geometry cache in the map's stage */
boolean render_halo2_map_begin(void);
void render_halo2_map_end(void);
/* (ours) the local user whose first-person view the frames draw (K
g_render_view_storage.view_context.local_user), NONE for none */
void render_halo2_first_person_user_set(long user_index);
/* K render_draw_and_present_frame: one view from the camera, presented */
void render_halo2_frame(struct rasterizer_halo2_camera const *camera, struct render_halo2_frame_statistics *statistics);
/* (ours) a camera as the debug camera's file keeps it (position, forward,
up, field of view: the debug_camera_save format), the view the whole
screen; FALSE if the file can't be read */
boolean render_halo2_camera_load(char const *path, struct rasterizer_halo2_camera *camera);
/* a camera at a place looking along forward, the whole screen */
void render_halo2_camera_default(struct rasterizer_halo2_camera *camera);

#endif

#endif
