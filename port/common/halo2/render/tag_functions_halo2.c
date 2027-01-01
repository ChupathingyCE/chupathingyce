/*
TAG_FUNCTIONS_HALO2.C

Halo 2's tag functions (shader_animations_halo2.h): the curves in the tags
that turn an input into a number or a color. A function is a block of
bytes: a header, then its type's parameters, once for each of its one or
two ranges; a caller blends between two ranges.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/maps/tag_function.cpp (tag_function_get_control_point @retail
0x13bec0, tag_function_evaluate_fraction @retail 0x13b390,
tag_function_scale_to_bounds @retail 0x13bb40, tag_function_evaluate
@retail 0x13bb90, tag_function_get_packed_color @retail 0x13bc00,
tag_function_get_color @retail 0x13be80),
K/src/base/math/curve_tables.cpp (curve_evaluate_periodic @retail
0x17c900, curve_evaluate_transition @retail 0x17ca10, and the tables in
curve_tables_halo2.inc).

(ours) K's square_root_ratio_approximate (an estimate of the inverse
square root) is a plain square root here, and K's MMX color blend
(pixel32_interpolate) is written out a channel at a time with its
rounding.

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

#include <math.h>

/* ---------- constants */

enum
{
	/* K e_periodic_curve and e_transition_curve (curve_tables.h) */
	_periodic_curve_halo2_one = 0,
	_periodic_curve_halo2_ramp = 6,
	_periodic_curve_halo2_ramp_variable = 7,
	NUMBER_OF_PERIODIC_CURVES_HALO2 = 12,
	_transition_curve_halo2_linear = 0,
	NUMBER_OF_TRANSITION_CURVES_HALO2 = 8,

	CURVE_HALO2_SAMPLE_COUNT = 1024,
	CURVE_HALO2_SAMPLE_MASK = 0x3FF,

	/* K e_function_type (tag_function_data.h) */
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
	NUMBER_OF_FUNCTION_HALO2_TYPES,

	/* K e_function_output */
	_function_output_halo2_scalar = 0,
	_function_output_halo2_color_constant,
	_function_output_halo2_color_2,
	_function_output_halo2_color_3,
	_function_output_halo2_color_4,

	FUNCTION_HALO2_HAS_TWO_RANGES_FLAG = 1,
	FUNCTION_HALO2_OUTPUT_KIND_MASK = 0xF0,
	FUNCTION_HALO2_OUTPUT_SHIFT = 4,

	/* K tag_function.cpp: the reals of each type a range */
	FUNCTION_HALO2_TRANSITION_PARAMETERS = 2,
	FUNCTION_HALO2_PERIODIC_PARAMETERS = 4,
	FUNCTION_HALO2_LINEAR_PARAMETERS = 6,
	FUNCTION_HALO2_KEY_PARAMETERS = 20,
	FUNCTION_HALO2_SPLINE_PARAMETERS = 12,
	FUNCTION_HALO2_EXPONENT_PARAMETERS = 3
};

#define CURVE_HALO2_PERIODIC_SAMPLES_PER_UNIT 36.57143f /* K k_periodic_samples_per_unit: 1024 / 28 */
#define CURVE_HALO2_RAMP_DROP_START 0.75f
#define CURVE_HALO2_RAMP_DROP_END 0.25f
#define CURVE_HALO2_TRANSITION_INDEX_BIAS 0.1f
#define FUNCTION_HALO2_EPSILON 0.0001f /* K k_function_epsilon */

#include "curve_tables_halo2.inc"

/* K g_tag_function_parameter_count_table */
static unsigned char const function_halo2_parameter_counts[NUMBER_OF_FUNCTION_HALO2_TYPES] =
{
	0, 1, FUNCTION_HALO2_TRANSITION_PARAMETERS, FUNCTION_HALO2_PERIODIC_PARAMETERS, FUNCTION_HALO2_LINEAR_PARAMETERS,
	FUNCTION_HALO2_KEY_PARAMETERS, 32, FUNCTION_HALO2_SPLINE_PARAMETERS, 4, FUNCTION_HALO2_EXPONENT_PARAMETERS,
	FUNCTION_HALO2_SPLINE_PARAMETERS
};

/* ---------- private code */

/* K real_to_long: the x87's rounding, to the nearest */
static long tag_functions_halo2_round(
	real value)
{
	return lrintf(value);
}

/* K curve_evaluate_periodic (@retail 0x17c900): the table read between its
samples; the two ramps wrap across their drop */
static real curve_halo2_evaluate_periodic(
	short curve,
	real input)
{
	unsigned char const *table;
	real scaled, fraction, first_sample, next_sample, result;
	long index;

	if (curve == _periodic_curve_halo2_one)
		return 1.0f;
	if (curve < 0 || curve >= NUMBER_OF_PERIODIC_CURVES_HALO2)
		return 0.0f;
	scaled = input * CURVE_HALO2_PERIODIC_SAMPLES_PER_UNIT;
	fraction = (real)fmod(scaled, 1.0f);
	scaled -= fraction;
	index = tag_functions_halo2_round(scaled) & CURVE_HALO2_SAMPLE_MASK;
	table = curve_periodic_halo2_samples[curve];
	first_sample = table[index] * (1.0f / 255.0f);
	next_sample = table[(index + 1) & CURVE_HALO2_SAMPLE_MASK] * (1.0f / 255.0f);
	if (curve == _periodic_curve_halo2_ramp || curve == _periodic_curve_halo2_ramp_variable)
	{
		if (first_sample > CURVE_HALO2_RAMP_DROP_START && CURVE_HALO2_RAMP_DROP_END > next_sample)
			next_sample += 1.0f;
		result = (1.0f - fraction) * first_sample + next_sample * fraction;
		if (result > 1.0f)
			result -= 1.0f;
		return result;
	}
	return (1.0f - fraction) * first_sample + next_sample * fraction;
}

/* K curve_evaluate_transition (@retail 0x17ca10): the input pinned to 0..1;
the index loses a bias of 0.1 and is rounded */
static real curve_halo2_evaluate_transition(
	real value,
	short curve)
{
	value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
	if (curve != _transition_curve_halo2_linear && curve > 0 && curve < NUMBER_OF_TRANSITION_CURVES_HALO2)
	{
		unsigned char const *table = curve_transition_halo2_samples[curve];
		real scaled = value * (real)(CURVE_HALO2_SAMPLE_COUNT - 1);
		real fraction = (real)fmod(scaled, 1.0f);
		short index = (short)tag_functions_halo2_round(scaled - CURVE_HALO2_TRANSITION_INDEX_BIAS);

		if (index < 0)
			index = 0;
		if (index >= CURVE_HALO2_SAMPLE_COUNT - 1)
		{
			value = table[CURVE_HALO2_SAMPLE_COUNT - 1] * (1.0f / 255.0f);
		}
		else
		{
			value = table[index] * (1.0f / 255.0f) * (1.0f - fraction) + table[index + 1] * (1.0f / 255.0f) * fraction;
		}
		value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
	}
	return value;
}

static struct tag_function_header_halo2 const *tag_functions_halo2_header(
	struct tag_function_data_halo2 const *function)
{
	if (!function || !function->address || function->size <= 0)
		return NULL;
	return (struct tag_function_header_halo2 const *)xbox_pointer(function->address);
}

static real tag_functions_halo2_blend(
	real first,
	real second,
	real fraction)
{
	return (1.0f - fraction) * first + second * fraction;
}

/* K tag_function_get_control_point (@retail 0x13bec0), for the two spline
types' points */
static real const *tag_functions_halo2_point(
	struct tag_function_header_halo2 const *header,
	long range_index,
	long point_index)
{
	return (real const *)(header + 1) + function_halo2_parameter_counts[header->type] * range_index + point_index * 2;
}

/* K: the spline with an input power raises the input to the ratio of its
first and last segments' lengths */
static real tag_functions_halo2_spline_input(
	struct tag_function_header_halo2 const *header,
	long range_index,
	real input,
	real t)
{
	real const *p0 = tag_functions_halo2_point(header, range_index, 0);
	real const *p1 = tag_functions_halo2_point(header, range_index, 1);
	real const *p2 = tag_functions_halo2_point(header, range_index, 2);
	real const *p3 = tag_functions_halo2_point(header, range_index, 3);
	real end_length_squared = (p2[0] - p3[0]) * (p2[0] - p3[0]) + (p2[1] - p3[1]) * (p2[1] - p3[1]);

	if (end_length_squared > FUNCTION_HALO2_EPSILON)
	{
		real start_length_squared = (p0[0] - p1[0]) * (p0[0] - p1[0]) + (p0[1] - p1[1]) * (p0[1] - p1[1]);

		if (fabs(start_length_squared) < FUNCTION_HALO2_EPSILON)
		{
			t = 1.0f;
		}
		else if (!(fabs(start_length_squared - end_length_squared) < FUNCTION_HALO2_EPSILON))
		{
			real adjusted = (real)pow(input, sqrt(start_length_squared / end_length_squared));
			t = adjusted < 0.0f ? 0.0f : adjusted > 1.0f ? 1.0f : adjusted;
		}
	}
	return t;
}

/* K s_function_linear_keys' segments: each one's start, 1 over its
length and its rise, and heights[0], the height at the start */
static real tag_functions_halo2_linear_key(
	real const *parameters,
	real input)
{
	real const *starts = parameters + 8;
	real const *inverse_lengths = parameters + 12;
	real const *heights = parameters + 16;
	real result = heights[0];
	long segment;

	for (segment = 3; segment >= 1; segment--)
	{
		real progress = (input - starts[segment]) * inverse_lengths[segment];
		progress = progress < 0.0f ? 0.0f : progress > 1.0f ? 1.0f : progress;
		result += heights[segment] * progress;
	}
	return result;
}

static real tag_functions_halo2_exponent(
	real const *parameters,
	real input)
{
	real exponent = parameters[2];

	if (fabs(exponent) < FUNCTION_HALO2_EPSILON || (0.0f > exponent && fabs(input) < FUNCTION_HALO2_EPSILON))
		return 1.0f;
	return (real)((parameters[1] - parameters[0]) * pow(input, exponent) + parameters[0]);
}

/* K pixel32_interpolate: each channel from first to second by the fraction
in 16384ths, rounded */
static unsigned long tag_functions_halo2_color_blend(
	real fraction,
	unsigned long second,
	unsigned long first)
{
	long scale = tag_functions_halo2_round(fraction * 16384.0f);
	unsigned long result = 0;
	long shift;

	for (shift = 0; shift < 32; shift += 8)
	{
		long a = (long)((first >> shift) & 0xFF);
		long b = (long)((second >> shift) & 0xFF);
		/* K: the difference times 8, the product's high half (twice the
		change), plus one, halved */
		long change = ((((b - a) * 8) * scale) >> 16) + 1;
		long channel = a + (change >> 1);

		channel = channel < 0 ? 0 : channel > 255 ? 255 : channel;
		result |= (unsigned long)channel << shift;
	}
	return result;
}

/* ---------- public code */

/* K tag_function_evaluate_fraction (@retail 0x13b390): the first range,
the second blended in by range where the function has one, pinned to 0..1
only after the blend */
real tag_function_halo2_evaluate_fraction(
	struct tag_function_data_halo2 const *function,
	real input,
	real range)
{
	struct tag_function_header_halo2 const *header = tag_functions_halo2_header(function);
	boolean two_ranges;
	real const *parameters;
	real result = 0.0f;

	if (!header)
		return 0.0f;
	two_ranges = (header->flags & FUNCTION_HALO2_HAS_TWO_RANGES_FLAG) != 0;
	parameters = (real const *)(header + 1);
	switch (header->type)
	{
	case _function_halo2_identity:
		result = input;
		break;
	case _function_halo2_constant:
		result = two_ranges ? range : 0.0f;
		break;
	case _function_halo2_transition:
		result = (parameters[1] - parameters[0]) * curve_halo2_evaluate_transition(input, header->curve_types[0]) + parameters[0];
		if (two_ranges)
		{
			real const *second = parameters + FUNCTION_HALO2_TRANSITION_PARAMETERS;
			result = tag_functions_halo2_blend(result,
				(second[1] - second[0]) * curve_halo2_evaluate_transition(input, header->curve_types[1]) + second[0], range);
		}
		break;
	case _function_halo2_exponent:
		result = tag_functions_halo2_exponent(parameters, input);
		if (two_ranges)
		{
			result = tag_functions_halo2_blend(result,
				tag_functions_halo2_exponent(parameters + FUNCTION_HALO2_EXPONENT_PARAMETERS, input), range);
		}
		break;
	case _function_halo2_periodic:
		result = (parameters[3] - parameters[2]) *
			curve_halo2_evaluate_periodic(header->curve_types[0], parameters[0] * input + parameters[1]) + parameters[2];
		if (two_ranges)
		{
			real const *second = parameters + FUNCTION_HALO2_PERIODIC_PARAMETERS;
			result = tag_functions_halo2_blend(result, (second[3] - second[2]) *
				curve_halo2_evaluate_periodic(header->curve_types[1], second[0] * input + second[1]) + second[2], range);
		}
		break;
	case _function_halo2_linear:
		result = parameters[4] * input + parameters[5];
		if (two_ranges)
		{
			real const *second = parameters + FUNCTION_HALO2_LINEAR_PARAMETERS;
			result = tag_functions_halo2_blend(result, second[4] * input + second[5], range);
		}
		break;
	case _function_halo2_linear_key:
		result = tag_functions_halo2_linear_key(parameters, input);
		if (two_ranges)
		{
			result = tag_functions_halo2_blend(result,
				tag_functions_halo2_linear_key(parameters + FUNCTION_HALO2_KEY_PARAMETERS, input), range);
		}
		break;
	case _function_halo2_spline:
	case _function_halo2_spline_with_input_power:
	{
		/* K s_function_spline: the cubic's coefficients after the four
		points, highest power first */
		real const *coefficients = parameters + 8;
		real t = input;
		real t2, t3;

		if (header->type == _function_halo2_spline_with_input_power)
			t = tag_functions_halo2_spline_input(header, 0, input, t);
		t2 = t * t;
		t3 = t2 * t;
		result = coefficients[1] * t2 + coefficients[2] * t + coefficients[0] * t3 + coefficients[3];
		if (two_ranges)
		{
			/* K: the second range keeps the first's t unless it has its own */
			coefficients += FUNCTION_HALO2_SPLINE_PARAMETERS;
			if (header->type == _function_halo2_spline_with_input_power)
			{
				t = tag_functions_halo2_spline_input(header, 1, input, t);
				t2 = t * t;
				t3 = t2 * t;
			}
			result = tag_functions_halo2_blend(result,
				coefficients[1] * t2 + coefficients[2] * t + coefficients[0] * t3 + coefficients[3], range);
		}
		break;
	}
	default:
		/* K: the multi-key and multi-spline types give 0 */
		break;
	}
	return result < 0.0f ? 0.0f : result > 1.0f ? 1.0f : result;
}

/* K tag_function_scale_to_bounds (@retail 0x13bb40): a scalar function's
fraction between its bounds; a color function's as it is */
real tag_function_halo2_scale_to_bounds(
	struct tag_function_data_halo2 const *function,
	real fraction)
{
	struct tag_function_header_halo2 const *header = tag_functions_halo2_header(function);

	if (header && !(header->flags & FUNCTION_HALO2_OUTPUT_KIND_MASK))
	{
		real t = fraction < 0.0f ? 0.0f : fraction > 1.0f ? 1.0f : fraction;
		return (header->output.bounds.maximum - header->output.bounds.minimum) * t + header->output.bounds.minimum;
	}
	return fraction;
}

/* K tag_function_evaluate (@retail 0x13bb90): 0 without data */
real tag_function_halo2_evaluate(
	struct tag_function_data_halo2 const *function,
	real input,
	real range)
{
	if (!tag_functions_halo2_header(function))
		return 0.0f;
	return tag_function_halo2_scale_to_bounds(function, tag_function_halo2_evaluate_fraction(function, input, range));
}

/* K tag_function_get_packed_color (@retail 0x13bc00): the fraction's color
in the function's stops (two: 0 and 3; three: 0, 1 and 3), a gray for a
scalar function, white without data; a constant gives its first color */
unsigned long tag_function_halo2_packed_color(
	struct tag_function_data_halo2 const *function,
	real fraction)
{
	struct tag_function_header_halo2 const *header = tag_functions_halo2_header(function);
	unsigned long const *colors;
	long output;
	long segment;

	if (!header)
		return 0xFFFFFFFFUL;
	colors = header->output.colors;
	output = header->flags >> FUNCTION_HALO2_OUTPUT_SHIFT;
	if (header->type == _function_halo2_constant && (!(header->flags & FUNCTION_HALO2_HAS_TWO_RANGES_FLAG) ||
		output <= _function_output_halo2_color_constant))
	{
		return colors[0];
	}
	fraction = fraction < 0.0f ? 0.0f : fraction > 1.0f ? 1.0f : fraction;
	switch (output)
	{
	case _function_output_halo2_scalar:
	{
		unsigned long intensity = (unsigned long)(tag_functions_halo2_round(fraction * 255.0f) & 0xFF);
		return 0xFF000000UL | (intensity << 16) | (intensity << 8) | intensity;
	}
	case _function_output_halo2_color_constant:
		return colors[0];
	case _function_output_halo2_color_2:
		return tag_functions_halo2_color_blend(fraction, colors[3], colors[0]);
	case _function_output_halo2_color_3:
		fraction *= 2.0f;
		segment = (long)floor(fraction);
		fraction -= (real)segment;
		if (segment >= 2)
			return tag_functions_halo2_color_blend(1.0f, colors[3], colors[1]);
		return segment == 0 ? tag_functions_halo2_color_blend(fraction, colors[1], colors[0]) :
			tag_functions_halo2_color_blend(fraction, colors[3], colors[1]);
	case _function_output_halo2_color_4:
		fraction *= 3.0f;
		segment = (long)floor(fraction);
		fraction -= (real)segment;
		if (segment >= 3)
		{
			fraction = 1.0f;
			segment = 2;
		}
		return tag_functions_halo2_color_blend(fraction, colors[segment + 1], colors[segment]);
	default:
		return 0xFFFFFFFFUL;
	}
}

/* K tag_function_get_color (@retail 0x13be80): white without data */
void tag_function_halo2_color(
	struct tag_function_data_halo2 const *function,
	real fraction,
	real *rgb)
{
	unsigned long color = tag_functions_halo2_header(function) ? tag_function_halo2_packed_color(function, fraction) :
		0xFFFFFFFFUL;

	rgb[0] = (real)((color >> 16) & 0xFF) / 255.0f;
	rgb[1] = (real)((color >> 8) & 0xFF) / 255.0f;
	rgb[2] = (real)(color & 0xFF) / 255.0f;
}

real curve_halo2_periodic(
	short curve,
	real input)
{
	return curve_halo2_evaluate_periodic(curve, input);
}

/* K curve_evaluate_transition (@retail 0x17ca10), for the object
functions' light switch (object_functions_halo2.c) */
real curve_halo2_transition(
	real value,
	short curve)
{
	return curve_halo2_evaluate_transition(value, curve);
}

#endif
