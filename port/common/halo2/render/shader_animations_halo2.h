/*
SHADER_ANIMATIONS_HALO2.H

Halo 2's tag functions and its shaders' animated values: the curves a
material animates its pixel colors, vertex values and render states with,
driven by the time or by a value the drawing context reads by name (an
object's function, the HUD's widget inputs). shaders_halo2_pass_apply
calls shader_animations_halo2_apply after the inputs' values.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors): tag_functions_halo2.c
and shader_animations_halo2.c name the Kirk files and functions.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifndef __SHADER_ANIMATIONS_HALO2_H
#define __SHADER_ANIMATIONS_HALO2_H
#pragma once

#ifdef HALO_HALO2

#include "render_definitions_halo2.h"

struct _D3DPixelShaderDef;

/* ---------- definitions */

/* K s_function_data (tag_function_data.h): a function's bytes, its header
first */
struct tag_function_data_halo2
{
	long size;
	XPTR(unsigned char) address;
};
HALO2_CHECK_SIZE(struct tag_function_data_halo2, 8);

/* K s_function_header: the type, the ranges' flag (bit 0) and the output
kind (the high four bits), the two ranges' curves, and the bounds of a
scalar function or the colors of a color one */
struct tag_function_header_halo2
{
	unsigned char type;
	unsigned char flags;
	unsigned char curve_types[2];
	union
	{
		struct
		{
			real minimum;
			real maximum;
		} bounds;
		unsigned long colors[4];
	} output;
};
HALO2_CHECK_SIZE(struct tag_function_header_halo2, 0x14);

/* K s_shader_animated_parameter (geometry_materials.h): a curve driven by
the value named input_name (0: the time over period seconds), its two
ranges blended by the value named range_name */
struct shader_animated_parameter_halo2
{
	long input_name;
	long range_name;
	real period;
	struct tag_function_data_halo2 function;
};
HALO2_CHECK_SIZE(struct shader_animated_parameter_halo2, 0x14);

/* K s_shader_curve_reference: a curve's parameter and, for a texture, the
value it drives */
struct shader_curve_reference_halo2
{
	short parameter_index;
	short texture_value;
};
HALO2_CHECK_SIZE(struct shader_curve_reference_halo2, 4);

/* K s_shader_animation_group: a detail group's stages */
#pragma pack(push, 2)
struct shader_animation_group_halo2
{
	unsigned long stage_mask;
	unsigned short stage_range;
};
#pragma pack(pop)
HALO2_CHECK_SIZE(struct shader_animation_group_halo2, 6);

/* K s_shader_animated_value_ranges: a variant's animated targets of each
kind */
struct shader_animated_value_ranges_halo2
{
	unsigned short texture_range;
	unsigned short render_state_range;
	unsigned short sampler_state_range;
	unsigned short pixel_color_range;
	unsigned short vertex_value_range;
};
HALO2_CHECK_SIZE(struct shader_animated_value_ranges_halo2, 0xA);

/* K s_shader_input_context (shader_input_state.h), the parts the passes
read: the object, the reader of its values by name (NULL: every name
gives 0) and its tints (K: the player colors for the HUD); and K
g_interface_draw_inputs' colors, which the HUD's vectors read (K
shader_external_vector_get: marker, secondary marker, primary, secondary
and tertiary bitmap colors, and vector 39), red, green and blue */
struct shader_input_context_halo2
{
	long object_index;
	real (*read_function_value)(long object_index, long name);
	unsigned long tints[4];
	long tint_count;
	real marker_color[3];
	real secondary_marker_color[3];
	real primary_bitmap_color[3];
	real secondary_bitmap_color[3];
	real tertiary_bitmap_color[3];
	real hud_vector_39[3];
};

/* what shaders_halo2_pass_apply hands the animations: the variant's pixel
program and vertex values as it built them */
struct shader_animation_pass_halo2
{
	struct shader_pass_contents_halo2 const *contents;
	struct shader_pass_variant_halo2 const *variant;
	long const *switches; /* the variant's 8 switches */
	unsigned char const *part_first_stages; /* NULL: a whole program */
	struct _D3DPixelShaderDef *program;
	float (*constants)[4]; /* 16 */
	unsigned long *constants_changed;
	/* (ours) NULL: the pixel colors go to the program by the Xbox's
	destinations; else each goes here (an MCC map's pass, whose
	destinations are MCC's constants) */
	void (*pixel_color)(void *context, unsigned short destination, unsigned char channels, unsigned long value);
	void *pixel_color_context;
	boolean pixel_colors_only; /* (debug, ours) no vertex values or states */
};

/* ---------- prototypes/SHADERS_HALO2.C */

/* K shader_inputs_set_context: the tints and named values of the next
passes (NULL: none) */
void shaders_halo2_input_context_set(struct shader_input_context_halo2 const *context);

/* ---------- prototypes/TAG_FUNCTIONS_HALO2.C */

/* K tag_function_evaluate_fraction: 0..1 */
real tag_function_halo2_evaluate_fraction(struct tag_function_data_halo2 const *function, real input, real range);
real tag_function_halo2_scale_to_bounds(struct tag_function_data_halo2 const *function, real fraction);
real tag_function_halo2_evaluate(struct tag_function_data_halo2 const *function, real input, real range);
/* K tag_function_get_packed_color: A8R8G8B8, white without data */
unsigned long tag_function_halo2_packed_color(struct tag_function_data_halo2 const *function, real fraction);
void tag_function_halo2_color(struct tag_function_data_halo2 const *function, real fraction, real *rgb);
/* K curve_evaluate_periodic: a periodic curve (K e_periodic_curve) at input
(the particles' wind gust reads the smooth noise) */
real curve_halo2_periodic(short curve, real input);

/* K curve_evaluate_transition: the input pinned to 0..1 (K e_transition_curve) */
real curve_halo2_transition(real value, short curve);

/* ---------- prototypes/SHADER_ANIMATIONS_HALO2.C */

/* the context the next passes read their named values from (NULL: none;
shaders_halo2_input_context_set sets it with the tints) */
void shader_animations_halo2_context_set(struct shader_input_context_halo2 const *context);
/* K g_frame_parameters.time: the seconds the time-driven curves read */
void shader_animations_halo2_time_set(real seconds);
/* K shader_pass_apply_animations (and the textures' part of K
shader_pass_animate_textures, not yet) */
void shader_animations_halo2_apply(struct material_shader_data_halo2 const *data, long group, long stage, long pass_index,
	long variant_index, struct shader_animation_pass_halo2 const *pass);

#endif

#endif
