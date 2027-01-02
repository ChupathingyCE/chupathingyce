/*
SHADER_ANIMATIONS_HALO2.C

Halo 2's shaders' animated values (shader_animations_halo2.h): after a
pass has taken its fixed values and its inputs, the material's curves for
this detail group, stage, pass and variant write pixel colors, vertex
values and render states. A curve reads its input by name from the
drawing context (the HUD's widget inputs, an object's functions), or the
time over its period.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/rendering/shader_pass_parameters.cpp (shader_pass_apply @retail
0x16b90, the order; shader_function_evaluate @retail 0x1b230,
shader_animated_parameter_evaluate @retail 0x1b580,
shader_load_animated_pixel_colors @retail 0x176a0,
shader_load_animated_vertex_values @retail 0x17960,
shader_apply_animated_render_states @retail 0x17b60,
shader_pass_apply_animations @retail 0x17420),
K/include/rendering/geometry_materials.h (the material's animation
records), K/include/rendering/packed_shader_alpha.h.

Not yet Kirk's: the textures' animations (K shader_pass_animate_textures:
frames, scales, offsets and rotation) and the texture transforms a vertex
value can ask for, and the animated sampler states (K
shader_apply_animated_sampler_states); each is skipped.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "../definitions/definitions_halo2.h"
#include "shader_animations_halo2.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <string.h>

/* ---------- constants */

enum
{
	/* K e_shader_input_type */
	_shader_input_halo2_scalar = 1,

	/* K e_shader_state_value_type */
	_shader_state_value_halo2_alpha = 0,
	_shader_state_value_halo2_real,
	_shader_state_value_halo2_integer,

	SHADER_ANIMATIONS_HALO2_RGB_MASK = 0x00FFFFFF,
	SHADER_ANIMATIONS_HALO2_ALPHA_MASK = (long)0xFF000000
};

#define SHADER_ANIMATIONS_HALO2_TURN 6.2831855f

/* K g_shader_render_state_parameter_table: the states a curve can set */
static struct
{
	D3DRENDERSTATETYPE state;
	long value_type;
} const shader_animations_halo2_render_states[7] =
{
	{ D3DRS_BLENDCOLOR, _shader_state_value_halo2_alpha },
	{ D3DRS_BLENDCOLOR, _shader_state_value_halo2_alpha },
	{ D3DRS_ALPHAREF, _shader_state_value_halo2_integer },
	{ D3DRS_POLYGONOFFSETZSLOPESCALE, _shader_state_value_halo2_real },
	{ D3DRS_POLYGONOFFSETZOFFSET, _shader_state_value_halo2_real },
	{ D3DRS_LINEWIDTH, _shader_state_value_halo2_real },
	{ D3DRS_FOGCOLOR, _shader_state_value_halo2_alpha }
};

/* K g_shader_color_channel_mask_table */
static unsigned long const shader_animations_halo2_channel_masks[8] =
{
	0x00FF0000UL, 0x0000FF00UL, 0x000000FFUL, 0xFF000000UL, 0x00FFFFFFUL, 0x00FF0000UL, 0x0000FF00UL, 0x000000FFUL
};

/* ---------- globals */

static struct
{
	struct shader_input_context_halo2 context;
	boolean has_context;
	real time;
} shader_animations_halo2_globals;

/* ---------- private code */

static real shader_animations_halo2_pin(
	real value)
{
	return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static struct tag_function_header_halo2 const *shader_animations_halo2_header(
	struct tag_function_data_halo2 const *function)
{
	if (!function->address || function->size <= 0)
		return NULL;
	return (struct tag_function_header_halo2 const *)xbox_pointer(function->address);
}

/* K shader_function_evaluate (@retail 0x1b230): the input and the range's
blend from the context by name; no name: the time over the period (only a
periodic curve keeps the whole cycles) */
static real shader_animations_halo2_function(
	struct shader_animated_parameter_halo2 const *parameter)
{
	struct tag_function_header_halo2 const *header = shader_animations_halo2_header(&parameter->function);
	real input = 0.0f;
	real range_blend = 0.0f;

	if (shader_animations_halo2_globals.has_context && shader_animations_halo2_globals.context.read_function_value)
	{
		struct shader_input_context_halo2 const *context = &shader_animations_halo2_globals.context;

		input = context->read_function_value(context->object_index, parameter->input_name);
		range_blend = context->read_function_value(context->object_index, parameter->range_name);
	}
	if (!parameter->input_name)
	{
		input = parameter->period != 0.0f ? shader_animations_halo2_globals.time / parameter->period : 0.0f;
		/* K e_function_type: 3 is periodic */
		if (!header || header->type != 3)
			input = (real)fmod(input, 1.0);
	}
	return tag_function_halo2_evaluate_fraction(&parameter->function, input, range_blend);
}

/* K shader_curve_remap: a scalar curve's fraction pinned and between its
bounds; a color curve's as it is */
static real shader_animations_halo2_remap(
	struct tag_function_data_halo2 const *function,
	real value)
{
	struct tag_function_header_halo2 const *header = shader_animations_halo2_header(function);

	if (header && !(header->flags & 0xF0))
		return (header->output.bounds.maximum - header->output.bounds.minimum) * shader_animations_halo2_pin(value) +
			header->output.bounds.minimum;
	return value;
}

/* K: a color curve's RGB at the fraction, white without data */
static void shader_animations_halo2_curve_color(
	struct tag_function_data_halo2 const *function,
	real fraction,
	real *out)
{
	tag_function_halo2_color(function, fraction, out);
}

/* K shader_animated_parameter_evaluate (@retail 0x1b580): a scalar in
out[component], changed by the wave; a color in RGB */
static void shader_animations_halo2_parameter_evaluate(
	struct shader_animated_parameter_halo2 const *parameter,
	long component,
	long wave,
	real *out)
{
	real fraction = shader_animations_halo2_function(parameter);

	if (component != _shader_value_halo2_color)
	{
		real value = shader_animations_halo2_remap(&parameter->function, fraction);

		switch (wave)
		{
		case _shader_wave_halo2_inverted:
			value = 1.0f - value;
			break;
		case _shader_wave_halo2_cosine:
			value = shader_animations_halo2_pin(((real)cos(value * SHADER_ANIMATIONS_HALO2_TURN) + 1.0f) * 0.5f);
			break;
		case _shader_wave_halo2_inverted_cosine:
			value = shader_animations_halo2_pin(0.5f - (real)cos(value * SHADER_ANIMATIONS_HALO2_TURN) * 0.5f);
			break;
		case _shader_wave_halo2_sine:
			value = shader_animations_halo2_pin(((real)sin(value * SHADER_ANIMATIONS_HALO2_TURN) + 1.0f) * 0.5f);
			break;
		case _shader_wave_halo2_inverted_sine:
			value = shader_animations_halo2_pin(0.5f - (real)sin(value * SHADER_ANIMATIONS_HALO2_TURN) * 0.5f);
			break;
		default:
			break;
		}
		if (component >= 0 && component < 4)
			out[component] = value;
	}
	else
	{
		shader_animations_halo2_curve_color(&parameter->function, fraction, out);
	}
}

/* the first curve of a target's range of curves: its parameter */
static struct shader_animated_parameter_halo2 const *shader_animations_halo2_target_parameter(
	struct material_shader_data_halo2 const *data,
	long curve_range_index)
{
	unsigned short const *curve_range = TAG_BLOCK_HALO2_GET(&data->curve_ranges, curve_range_index, unsigned short const);
	struct shader_curve_reference_halo2 const *curve;

	if (!curve_range)
		return NULL;
	curve = TAG_BLOCK_HALO2_GET(&data->curves, SHADER_RANGE_HALO2_FIRST(*curve_range), struct shader_curve_reference_halo2 const);
	if (!curve)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&data->animated_parameters, curve->parameter_index,
		struct shader_animated_parameter_halo2 const);
}

/* K: a part's constant applies when the part has no switch or its switch
picked the constant's block */
static boolean shader_animations_halo2_part_selected(
	struct shader_animation_pass_halo2 const *pass,
	unsigned short destination)
{
	struct shader_combiner_part_halo2 const *part;

	if (!pass->part_first_stages || !SHADER_RANGE_HALO2_COUNT(pass->variant->combiner_part_range))
		return TRUE;
	part = TAG_BLOCK_HALO2_GET(&pass->contents->combiner_parts,
		SHADER_RANGE_HALO2_FIRST(pass->variant->combiner_part_range) + (destination & 7), struct shader_combiner_part_halo2 const);
	if (!part)
		return FALSE;
	return part->switch_index == NONE || part->switch_index < 0 || part->switch_index >= 8 ||
		((destination >> 3) & 7) == pass->switches[part->switch_index];
}

/* K shader_load_animated_pixel_colors (@retail 0x176a0): each target's
first curve into one channel or the RGB of a pixel constant, pinned to
0..1; in a program from parts, a regular stage counts from its part's
first */
static void shader_animations_halo2_pixel_colors(
	struct material_shader_data_halo2 const *data,
	unsigned short range,
	struct shader_animation_pass_halo2 const *pass)
{
	long i;

	for (i = 0; i < (long)SHADER_RANGE_HALO2_COUNT(range); i++)
	{
		struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&data->animated_targets,
			SHADER_RANGE_HALO2_FIRST(range) + i, struct shader_value_target_halo2 const);
		struct shader_animated_parameter_halo2 const *parameter;
		real values[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		unsigned long value;
		unsigned long mask;
		unsigned long *out;
		long j;

		if (!target || !(parameter = shader_animations_halo2_target_parameter(data, target->source)))
			continue;
		shader_animations_halo2_parameter_evaluate(parameter, target->channels & 7, (target->channels >> 3) & 7, values);
		for (j = 0; j < 4; j++)
			values[j] = shader_animations_halo2_pin(values[j]);
		/* K pack_color4f: rounded, alpha on top */
		value = ((unsigned long)lrintf(values[3] * 255.0f) << 24) | ((unsigned long)lrintf(values[0] * 255.0f) << 16) |
			((unsigned long)lrintf(values[1] * 255.0f) << 8) | (unsigned long)lrintf(values[2] * 255.0f);
		if (pass->pixel_color)
		{
			/* (ours) an MCC target says no channel: the curve's color in
			the RGB and its value (with the target's wave) in the alpha,
			for the template's table to pick from */
			real rgb[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

			shader_animations_halo2_parameter_evaluate(parameter, _shader_value_halo2_color, 0, rgb);
			shader_animations_halo2_parameter_evaluate(parameter, 3, (target->channels >> 3) & 7, rgb);
			for (j = 0; j < 4; j++)
				rgb[j] = shader_animations_halo2_pin(rgb[j]);
			value = ((unsigned long)lrintf(rgb[3] * 255.0f) << 24) | ((unsigned long)lrintf(rgb[0] * 255.0f) << 16) |
				((unsigned long)lrintf(rgb[1] * 255.0f) << 8) | (unsigned long)lrintf(rgb[2] * 255.0f);
			pass->pixel_color(pass->pixel_color_context, target->destination, target->channels, value);
			continue;
		}
		if (!shader_animations_halo2_part_selected(pass, target->destination))
			continue;
		mask = shader_animations_halo2_channel_masks[target->channels & 7];
		if ((target->destination & SHADER_PIXEL_CONSTANT_HALO2_STAGE_MASK) != SHADER_PIXEL_CONSTANT_HALO2_FINAL_STAGE)
		{
			long pixel_stage = (target->destination >> SHADER_PIXEL_CONSTANT_HALO2_STAGE_SHIFT) &
				SHADER_PIXEL_CONSTANT_HALO2_STAGE_INDEX_MASK;

			if (pass->part_first_stages && SHADER_RANGE_HALO2_COUNT(pass->variant->combiner_part_range))
				pixel_stage += pass->part_first_stages[target->destination & 7];
			if (pixel_stage >= 8)
				continue;
			out = (target->destination & SHADER_PIXEL_CONSTANT_HALO2_SECOND_FLAG) ?
				&pass->program->PSConstant1[pixel_stage] : &pass->program->PSConstant0[pixel_stage];
		}
		else
		{
			out = (target->destination & SHADER_PIXEL_CONSTANT_HALO2_SECOND_FLAG) ?
				&pass->program->PSFinalCombinerConstant1 : &pass->program->PSFinalCombinerConstant0;
		}
		*out = (*out & ~mask) | (value & mask);
	}
}

/* K shader_load_animated_vertex_values (@retail 0x17960): x, y, z, w and
color from the target's first curve, into a vertex attribute or constant;
(ours) the texture transforms wait for the textures' animations */
static void shader_animations_halo2_vertex_values(
	struct material_shader_data_halo2 const *data,
	unsigned short range,
	struct shader_animation_pass_halo2 const *pass)
{
	long i;

	for (i = 0; i < (long)SHADER_RANGE_HALO2_COUNT(range); i++)
	{
		struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&data->animated_targets,
			SHADER_RANGE_HALO2_FIRST(range) + i, struct shader_value_target_halo2 const);
		struct shader_animated_parameter_halo2 const *parameter;
		long slot, component;
		boolean constant;
		float *out;
		real fraction;

		if (!target || !(parameter = shader_animations_halo2_target_parameter(data, target->source)))
			continue;
		slot = target->destination & SHADER_VERTEX_VALUE_HALO2_INDEX_MASK;
		constant = ((target->destination >> SHADER_VERTEX_VALUE_HALO2_CONSTANT_BIT) & 1) != 0;
		component = (target->destination >> SHADER_VERTEX_VALUE_HALO2_COMPONENT_SHIFT) &
			SHADER_VERTEX_VALUE_HALO2_COMPONENT_MASK;
		if (component > _shader_value_halo2_color)
			continue;
		out = pass->constants[slot];
		fraction = shader_animations_halo2_function(parameter);
		if (component != _shader_value_halo2_color)
		{
			out[component] = shader_animations_halo2_remap(&parameter->function, fraction);
		}
		else
		{
			real rgb[3];

			shader_animations_halo2_curve_color(&parameter->function, fraction, rgb);
			out[0] = rgb[0];
			out[1] = rgb[1];
			out[2] = rgb[2];
		}
		if (constant)
			*pass->constants_changed |= 1UL << slot;
		else
			D3DDevice_SetVertexData4f((INT)slot, out[0], out[1], out[2], out[3]);
	}
}

/* K shader_apply_animated_render_states (@retail 0x17b60): a scalar
curve's value as the state's alpha byte, real or rounded integer; a color
curve's RGB under the state's alpha */
static void shader_animations_halo2_apply_render_states(
	struct material_shader_data_halo2 const *data,
	unsigned short range)
{
	long i;

	for (i = 0; i < (long)SHADER_RANGE_HALO2_COUNT(range); i++)
	{
		struct shader_value_target_halo2 const *target = TAG_BLOCK_HALO2_GET(&data->animated_targets,
			SHADER_RANGE_HALO2_FIRST(range) + i, struct shader_value_target_halo2 const);
		struct shader_animated_parameter_halo2 const *parameter;
		long row, type;
		DWORD previous = 0;
		real value;

		if (!target || !(parameter = shader_animations_halo2_target_parameter(data, target->source)))
			continue;
		/* K s_shader_value_target: the row and the input type share the
		destination */
		row = target->destination & 0xFF;
		type = (target->destination >> 8) & 0xFF;
		if (row >= (long)NUMBEROF(shader_animations_halo2_render_states))
			continue;
		value = shader_animations_halo2_function(parameter);
		if (type == _shader_input_halo2_scalar)
		{
			value = shader_animations_halo2_remap(&parameter->function, value);
			switch (shader_animations_halo2_render_states[row].value_type)
			{
			case _shader_state_value_halo2_alpha:
			{
				/* K packed_shader_alpha: the opacity rounded into the top byte */
				DWORD alpha = (DWORD)lrintf(value * 255.0f) << 24;

				D3DDevice_GetRenderState(shader_animations_halo2_render_states[row].state, &previous);
				D3DDevice_SetRenderState(shader_animations_halo2_render_states[row].state,
					alpha ^ ((previous ^ alpha) & SHADER_ANIMATIONS_HALO2_RGB_MASK));
				break;
			}
			case _shader_state_value_halo2_real:
			{
				DWORD bits;

				memcpy(&bits, &value, sizeof(bits));
				D3DDevice_SetRenderState(shader_animations_halo2_render_states[row].state, bits);
				break;
			}
			default:
				D3DDevice_SetRenderState(shader_animations_halo2_render_states[row].state, (DWORD)lrintf(value));
				break;
			}
		}
		else
		{
			unsigned long color = tag_function_halo2_packed_color(&parameter->function, value);

			D3DDevice_GetRenderState(shader_animations_halo2_render_states[row].state, &previous);
			D3DDevice_SetRenderState(shader_animations_halo2_render_states[row].state,
				(previous & SHADER_ANIMATIONS_HALO2_ALPHA_MASK) | (color & SHADER_ANIMATIONS_HALO2_RGB_MASK));
		}
	}
}

/* ---------- public code */

void shader_animations_halo2_context_set(
	struct shader_input_context_halo2 const *context)
{
	shader_animations_halo2_globals.has_context = context != NULL;
	if (context)
		shader_animations_halo2_globals.context = *context;
}

void shader_animations_halo2_time_set(
	real seconds)
{
	shader_animations_halo2_globals.time = seconds;
}

/* K shader_pass_apply_animations (@retail 0x17420): the group has to name
the stage, and the stage, the pass and the variant each to lie in their
range; then the variant's pixel colors, vertex values and render states */
void shader_animations_halo2_apply(
	struct material_shader_data_halo2 const *data,
	long group,
	long stage,
	long pass_index,
	long variant_index,
	struct shader_animation_pass_halo2 const *pass)
{
	struct shader_animation_group_halo2 const *group_entry;
	struct shader_animated_value_ranges_halo2 const *ranges;
	unsigned short const *stage_range;
	unsigned short const *pass_range;

	if (!data || !pass || group < 0 || group >= data->animation_groups.count || stage < 0 || stage >= 32)
		return;
	group_entry = TAG_BLOCK_HALO2_GET(&data->animation_groups, group, struct shader_animation_group_halo2 const);
	if (!group_entry || !(group_entry->stage_mask & (1UL << stage)) ||
		stage >= (long)SHADER_RANGE_HALO2_COUNT(group_entry->stage_range))
	{
		return;
	}
	stage_range = TAG_BLOCK_HALO2_GET(&data->animation_stages, SHADER_RANGE_HALO2_FIRST(group_entry->stage_range) + stage,
		unsigned short const);
	if (!stage_range || pass_index >= (long)SHADER_RANGE_HALO2_COUNT(*stage_range))
		return;
	pass_range = TAG_BLOCK_HALO2_GET(&data->animation_passes, SHADER_RANGE_HALO2_FIRST(*stage_range) + pass_index,
		unsigned short const);
	if (!pass_range || variant_index >= (long)SHADER_RANGE_HALO2_COUNT(*pass_range))
		return;
	ranges = TAG_BLOCK_HALO2_GET(&data->animation_variants, SHADER_RANGE_HALO2_FIRST(*pass_range) + variant_index,
		struct shader_animated_value_ranges_halo2 const);
	if (!ranges)
		return;
	shader_animations_halo2_pixel_colors(data, ranges->pixel_color_range, pass);
	if (pass->pixel_colors_only)
		return;
	shader_animations_halo2_vertex_values(data, ranges->vertex_value_range, pass);
	shader_animations_halo2_apply_render_states(data, ranges->render_state_range);
}

#endif
