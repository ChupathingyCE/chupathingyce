/*
RASTERIZER_HALO2.H

Halo 2's device (docs/halo2-engine.md): the rasterizer's Halo 2 branch.
Halo 2 draws through the same Direct3D 8 device Halo 1 does (ours, over
bgfx: port/linux/src/d3d8_gl.c), so this is Kirk's device setup and the
constants his vertex programs read, beside Halo 1's rasterizer.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/render_device.cpp, K/src/rendering/view_projection_and_weather.cpp,
K/include/rendering/vertex_inputs.h.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __RASTERIZER_HALO2_H
#define __RASTERIZER_HALO2_H
#pragma once

#ifdef HALO_HALO2

/* ---------- constants */

/* K e_vertex_constant: the rows the renderer writes */
enum
{
	RASTERIZER_HALO2_CONSTANT_VIEW = -96, /* 12 rows, the projection first */
	/* K k_fog_first_register, k_fog_register_count (fullscreen_passes.cpp) */
	RASTERIZER_HALO2_CONSTANT_FOG = -84,
	RASTERIZER_HALO2_FOG_REGISTER_COUNT = 6,
	RASTERIZER_HALO2_CONSTANT_COMPRESSION = 74, /* 3 rows */
};

/* ---------- structures */

/* a view's camera as the renderer takes it (K s_view_camera_fields, the
parts used so far) */
struct rasterizer_halo2_camera
{
	real position[3];
	real forward[3];
	real up[3];
	real horizontal_field_of_view; /* radians, across a 4:3 screen (the observer's field_of_view) */
	real near_distance;
	real far_distance;
	short left, top, right, bottom; /* the view's pixels */
};

/* ---------- prototypes/RASTERIZER_HALO2.C */

/* K render_device_initialize: the device (the shell's, made at start) with
the Xbox's first states; FALSE without one */
boolean rasterizer_halo2_initialize(void);
void rasterizer_halo2_dispose(void);
/* the screen's size the device draws at (the Xbox's 480 lines) */
void rasterizer_halo2_screen_size(long *width, long *height);
/* K frame_apply_parameters' gamma ramp */
void rasterizer_halo2_gamma_set(real gamma);
/* a frame begun (the back buffer and depth cleared to color) and ended
(presented) */
void rasterizer_halo2_frame_begin(unsigned long clear_color);
void rasterizer_halo2_frame_end(void);
/* K view_compute_projection_matrices with render_view_set_constants: the
view's viewport and its 12 rows of constants */
void rasterizer_halo2_view_begin(struct rasterizer_halo2_camera const *camera);
/* the view's pixels per world unit one unit ahead, up the screen (K
s_view_projection_matrices::screen_scale_y) */
real rasterizer_halo2_screen_scale_y(void);
/* K g_frame_buffer_depth_surface: the back buffer's depth */
struct D3DSurface *rasterizer_halo2_frame_buffer_depth(void);
/* K the offscreen mode's target: drawn into between begin and end, then
read by later passes (K _engine_texture_offscreen) */
boolean rasterizer_halo2_offscreen_begin(void);
void rasterizer_halo2_offscreen_end(void);
struct D3DBaseTexture *rasterizer_halo2_offscreen_texture(void);
/* K vertex_compression_set_constants (@retail 0x1cdd0), bounds NULL for none */
void rasterizer_halo2_compression_set(real const *bounds, long flags);
/* (ours) the view's depth range, for K's depth clip clamp (0 and 1: the
view's own) */
void rasterizer_halo2_depth_range_set(real minimum, real maximum);

#endif

#endif
