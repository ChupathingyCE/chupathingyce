/*
ANIMATION_CODECS_HALO2.C

Halo 2's pose sampling (animation_codecs_halo2.h). Each function cites its
original in Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit
3768648, GPL-3.0-or-later).

Kirk's samplers are sixty copies of one loop (sample_component in
K/src/animation/animation_node_sampling.cpp), one for each blend method,
node kind, mask and two-frame mix, written apart to match the original's
code. Here the loop is written once and takes those four as arguments; it
visits, decodes and applies in the same order. The settings and the decode
output are file globals, as Kirk's g_sampling_settings and
g_animation_decode_output are: sampling isn't reentrant.

The clip's bytes are read with memcpy: a map keeps them unaligned.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#ifdef HALO_HALO2

/* ---------- headers */

#include "cseries.h"
#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "animations/animation_codecs_halo2.h"

#include <math.h>
#include <string.h>

/* ---------- constants */

/* K animation_sampling.h k_animation_epsilon; animation_node_sampling.cpp
k_animation_nearly_one */
#define ANIMATION_CODECS_HALO2_EPSILON 0.0001f
#define ANIMATION_CODECS_HALO2_NEARLY_ONE 0.9999f

enum
{
	/* K e_animation_blend_method */
	_animation_blend_halo2_write = 0,
	_animation_blend_halo2_blend,
	_animation_blend_halo2_overlay,
	_animation_blend_halo2_weighted_overlay,
	_animation_blend_halo2_write_corrected,

	/* K e_animation_node_kind */
	_animation_nodes_halo2_own = 0,
	_animation_nodes_halo2_inherited,
	_animation_nodes_halo2_inherited_rotations,

	/* K e_animation_component */
	_animation_component_halo2_rotation = 0,
	_animation_component_halo2_translation,
	_animation_component_halo2_scale,

	/* K animation_node_sampling.cpp */
	ANIMATION_CODECS_HALO2_NODES_PER_FLAG_BYTE = 8,
	ANIMATION_CODECS_HALO2_ROOT_ONLY_COUNT = 1,

	/* K s_animation_frame_table (animation_channel_decoders.h) */
	ANIMATION_FRAME_TABLE_HALO2_TRANSLATION_OFFSET = 0xC,
	ANIMATION_FRAME_TABLE_HALO2_SCALE_OFFSET = 0x10,
	ANIMATION_FRAME_TABLE_HALO2_ROTATION_STRIDE = 0x14,
	ANIMATION_FRAME_TABLE_HALO2_TRANSLATION_STRIDE = 0x18,
	ANIMATION_FRAME_TABLE_HALO2_SCALE_STRIDE = 0x1C,
	ANIMATION_FRAME_TABLE_HALO2_ROTATIONS = 0x20,

	/* K s_animation_keyframe_table */
	ANIMATION_KEYFRAME_TABLE_HALO2_TRANSLATION_RUNS = 0xC,
	ANIMATION_KEYFRAME_TABLE_HALO2_SCALE_RUNS = 0x10,
	ANIMATION_KEYFRAME_TABLE_HALO2_ROTATION_FRAMES = 0x14,
	ANIMATION_KEYFRAME_TABLE_HALO2_TRANSLATION_FRAMES = 0x18,
	ANIMATION_KEYFRAME_TABLE_HALO2_SCALE_FRAMES = 0x1C,
	ANIMATION_KEYFRAME_TABLE_HALO2_ROTATION_KEYS = 0x20,
	ANIMATION_KEYFRAME_TABLE_HALO2_TRANSLATION_KEYS = 0x24,
	ANIMATION_KEYFRAME_TABLE_HALO2_SCALE_KEYS = 0x28,
	ANIMATION_KEYFRAME_TABLE_HALO2_ROTATION_RUNS = 0x30,

	/* K k_animation_key_run_count_bits */
	ANIMATION_KEY_RUN_HALO2_COUNT_BITS = 12,
	ANIMATION_KEY_RUN_HALO2_COUNT_MASK = (1 << 12) - 1,

	/* K s_object_space_parent_node's flag bits */
	ANIMATION_PARENT_HALO2_ROTATION_FLAG = 0x1,
	ANIMATION_PARENT_HALO2_TRANSLATION_FLAG = 0x2,
	ANIMATION_PARENT_HALO2_SCALE_FLAG = 0x4,

	ANIMATION_CODECS_HALO2_OBJECT_SPACE_PARENT_SIZE = 0x1C
};

/* K quaternion_and_segment_math.cpp k_zero_scale_inverse */
#define ANIMATION_CODECS_HALO2_ZERO_SCALE_INVERSE 10000.0f

typedef char animation_orientation_halo2_size_check[sizeof(struct animation_orientation_halo2) == 0x20 ? 1 : -1];
typedef char animation_object_space_parent_halo2_size_check[
	sizeof(struct animation_object_space_parent_halo2) == ANIMATION_CODECS_HALO2_OBJECT_SPACE_PARENT_SIZE ? 1 : -1];

/* ---------- structures */

typedef void (*animation_decoder_halo2)(void);

/* K s_animation_decoders */
struct animation_decoders_halo2
{
	animation_decoder_halo2 rotation;
	animation_decoder_halo2 translation;
	animation_decoder_halo2 scale;
};

/* K s_animation_codec (without the no-op callback every entry ends with) */
struct animation_codec_halo2
{
	char const *name;
	long storage; /* _animation_codec_halo2_* */
	long key_frame_number_size;
	struct animation_decoders_halo2 decoders[2]; /* whole frames, then between frames */
};

/* K s_animation_sampling_settings */
struct animation_sampling_halo2
{
	long blend_method;
	long node_kind;
	boolean uses_interpolating_decoders;
	long node_count;
	long destination_node_count;
	long frame_index;
	long next_frame_index;
	real frame_fraction;
	real blend_weight;
	struct animation_halo2 const *animation;
	struct animation_graph_inheritance_halo2 const *inheritance;
	unsigned long const *destination_node_mask;
	byte const *codec_data;
	struct animation_decoders_halo2 decoders;
	byte const *rotation_bit_flags;
	byte const *translation_bit_flags;
	byte const *scale_bit_flags;
	struct animation_orientation_halo2 *destination_transforms;
	boolean blend_frames;
	long blend_frame_index;
	long blend_next_frame_index;
	real blend_frame_fraction;
	real blend_fraction;
};

/* ---------- globals */

/* K g_sampling_settings, the channel indices and g_animation_decode_output */
static struct animation_sampling_halo2 animation_sampling_halo2;
static long animation_rotation_channel_halo2;
static long animation_translation_channel_halo2;
static long animation_scale_channel_halo2;
static struct animation_orientation_halo2 *animation_decode_output_halo2;

/* K g_animation_first_frame_output, g_animation_second_frame_output */
static struct animation_orientation_halo2 animation_first_frame_output_halo2;
static struct animation_orientation_halo2 animation_second_frame_output_halo2;

/* K g_animation_corrected_*_nodes, g_animation_parent_corrections,
g_animation_combined_node_mask */
static unsigned long animation_corrected_rotation_nodes_halo2[ANIMATION_HALO2_NODE_MASK_WORDS];
static unsigned long animation_corrected_translation_nodes_halo2[ANIMATION_HALO2_NODE_MASK_WORDS];
static unsigned long animation_corrected_scale_nodes_halo2[ANIMATION_HALO2_NODE_MASK_WORDS];
static struct animation_orientation_halo2 animation_parent_corrections_halo2[ANIMATION_HALO2_NODE_LIMIT + 1];
static unsigned long animation_combined_node_mask_halo2[ANIMATION_HALO2_NODE_MASK_WORDS];

/* ---------- private code: reading the clip */

/* K PIN over reals */
static real animation_codecs_halo2_pin_real(
	real value,
	real minimum,
	real maximum)
{
	return value < minimum ? minimum : (value > maximum ? maximum : value);
}

static long animation_codecs_halo2_long(
	long offset)
{
	long value;
	int raw;

	memcpy(&raw, animation_sampling_halo2.codec_data + offset, sizeof(raw));
	value = raw;
	return value;
}

static unsigned long animation_codecs_halo2_dword(
	long offset)
{
	unsigned int raw;

	memcpy(&raw, animation_sampling_halo2.codec_data + offset, sizeof(raw));
	return raw;
}

static real animation_codecs_halo2_real(
	long offset)
{
	real value;

	memcpy(&value, animation_sampling_halo2.codec_data + offset, sizeof(value));
	return value;
}

static void animation_codecs_halo2_vector(
	long offset,
	real_point3d *out)
{
	memcpy(out, animation_sampling_halo2.codec_data + offset, 3 * sizeof(real));
}

static void animation_codecs_halo2_quaternion(
	long offset,
	struct animation_quaternion_halo2 *out)
{
	memcpy(out, animation_sampling_halo2.codec_data + offset, sizeof(*out));
}

static long animation_codecs_halo2_frame_number(
	long offset,
	long size,
	long index)
{
	if (size == 1)
		return animation_sampling_halo2.codec_data[offset + index];
	else
	{
		unsigned short raw;

		memcpy(&raw, animation_sampling_halo2.codec_data + offset + 2 * index, sizeof(raw));
		return raw;
	}
}

/* K ESTIMATE_INVERSE_ROOTS_XMM0 (rsqrtps) scaled by: ours is exact (see the
header); a zero rotation stays zero */
static void animation_quaternion_halo2_normalize(
	struct animation_quaternion_halo2 *quaternion)
{
	real length_squared = quaternion->i * quaternion->i + quaternion->j * quaternion->j +
		quaternion->k * quaternion->k + quaternion->w * quaternion->w;
	real inverse = length_squared > 0.0f ? 1.0f / sqrtf(length_squared) : 0.0f;

	quaternion->i *= inverse;
	quaternion->j *= inverse;
	quaternion->k *= inverse;
	quaternion->w *= inverse;
}

static void animation_codecs_halo2_quantized(
	byte const *bytes,
	real out[4])
{
	short raw[4];

	memcpy(raw, bytes, sizeof(raw));
	out[0] = (real)raw[0];
	out[1] = (real)raw[1];
	out[2] = (real)raw[2];
	out[3] = (real)raw[3];
}

/* K QUANTIZED_ROTATION_LOAD (animation_channel_decoders.h) */
static void animation_codecs_halo2_quantized_load(
	long offset,
	struct animation_quaternion_halo2 *result)
{
	real a[4];

	animation_codecs_halo2_quantized(animation_sampling_halo2.codec_data + offset, a);
	result->i = a[0];
	result->j = a[1];
	result->k = a[2];
	result->w = a[3];
	animation_quaternion_halo2_normalize(result);
}

/* K QUANTIZED_ROTATION_BLEND: a * t0 + b * t1, normalized */
static void animation_codecs_halo2_quantized_blend(
	long a_offset,
	long b_offset,
	real t0,
	real t1,
	struct animation_quaternion_halo2 *result)
{
	real a[4], b[4];

	animation_codecs_halo2_quantized(animation_sampling_halo2.codec_data + a_offset, a);
	animation_codecs_halo2_quantized(animation_sampling_halo2.codec_data + b_offset, b);
	result->i = a[0] * t0 + b[0] * t1;
	result->j = a[1] * t0 + b[1] * t1;
	result->k = a[2] * t0 + b[2] * t1;
	result->w = a[3] * t0 + b[3] * t1;
	animation_quaternion_halo2_normalize(result);
}

/* K RECIPROCAL (rcpss): exact here */
static real animation_codecs_halo2_reciprocal(
	real x)
{
	return 1.0f / x;
}

/* ---------- private code: the decoders (animation_channel_decoders.cpp,
animation_keyframe_decoders.cpp, animation_uncompressed_decoders.cpp) */

/* K animation_codec_static_rotation_sample (@retail 0x28c470) */
static void animation_codec_halo2_static_rotation_sample(
	void)
{
	animation_codecs_halo2_quantized_load(ANIMATION_FRAME_TABLE_HALO2_ROTATIONS + 8 * animation_rotation_channel_halo2,
		&animation_decode_output_halo2->rotation);
}

/* K animation_codec_static_translation_sample (@retail 0x28c4e0) */
static void animation_codec_halo2_static_translation_sample(
	void)
{
	animation_codecs_halo2_vector(animation_translation_channel_halo2 * 12 +
		animation_codecs_halo2_long(ANIMATION_FRAME_TABLE_HALO2_TRANSLATION_OFFSET), &animation_decode_output_halo2->position);
}

/* K animation_codec_static_scale_sample (@retail 0x28c510) */
static void animation_codec_halo2_static_scale_sample(
	void)
{
	animation_decode_output_halo2->scale = animation_codecs_halo2_real(
		animation_codecs_halo2_long(ANIMATION_FRAME_TABLE_HALO2_SCALE_OFFSET) + 4 * animation_scale_channel_halo2);
}

static long animation_codecs_halo2_rotation_track(
	void)
{
	return ANIMATION_FRAME_TABLE_HALO2_ROTATIONS +
		animation_codecs_halo2_long(ANIMATION_FRAME_TABLE_HALO2_ROTATION_STRIDE) * animation_rotation_channel_halo2;
}

static long animation_codecs_halo2_translation_track(
	void)
{
	return animation_codecs_halo2_long(ANIMATION_FRAME_TABLE_HALO2_TRANSLATION_STRIDE) * animation_translation_channel_halo2 +
		animation_codecs_halo2_long(ANIMATION_FRAME_TABLE_HALO2_TRANSLATION_OFFSET);
}

static long animation_codecs_halo2_scale_track(
	void)
{
	return animation_codecs_halo2_long(ANIMATION_FRAME_TABLE_HALO2_SCALE_STRIDE) * animation_scale_channel_halo2 +
		animation_codecs_halo2_long(ANIMATION_FRAME_TABLE_HALO2_SCALE_OFFSET);
}

/* K animation_codec_uncompressed_rotation_sample (@retail 0x2c4d60) */
static void animation_codec_halo2_uncompressed_rotation_sample(
	void)
{
	animation_codecs_halo2_quaternion(animation_codecs_halo2_rotation_track() + 16 * animation_sampling_halo2.frame_index,
		&animation_decode_output_halo2->rotation);
}

/* K animation_codec_uncompressed_translation_sample (@retail 0x2c4da0) and
animation_codec_translation_sample (@retail 0x28c750): the same read */
static void animation_codec_halo2_translation_sample(
	void)
{
	animation_codecs_halo2_vector(animation_codecs_halo2_translation_track() + 12 * animation_sampling_halo2.frame_index,
		&animation_decode_output_halo2->position);
}

/* K animation_codec_uncompressed_scale_sample (@retail 0x2c4de0) */
static void animation_codec_halo2_uncompressed_scale_sample(
	void)
{
	animation_decode_output_halo2->scale = animation_codecs_halo2_real(animation_codecs_halo2_scale_track() +
		4 * animation_sampling_halo2.frame_index);
}

/* K animation_codec_blend_screen_rotation_interpolate (@retail 0x28c530) */
static void animation_codec_halo2_blend_screen_rotation_interpolate(
	void)
{
	long track = animation_codecs_halo2_rotation_track();
	real fraction = animation_sampling_halo2.frame_fraction;
	struct animation_quaternion_halo2 current, next, *result = &animation_decode_output_halo2->rotation;

	animation_codecs_halo2_quaternion(track + 16 * animation_sampling_halo2.frame_index, &current);
	animation_codecs_halo2_quaternion(track + 16 * animation_sampling_halo2.next_frame_index, &next);
	result->i = (next.i - current.i) * fraction + current.i;
	result->j = (next.j - current.j) * fraction + current.j;
	result->k = (next.k - current.k) * fraction + current.k;
	result->w = (next.w - current.w) * fraction + current.w;
	animation_quaternion_halo2_normalize(result);
}

/* K animation_codec_blend_screen_translation_interpolate (@retail 0x28c5d0)
and animation_codec_quantized_translation_interpolate (@retail 0x28c880):
the same blend */
static void animation_codec_halo2_translation_interpolate(
	void)
{
	long track = animation_codecs_halo2_translation_track();
	real fraction = animation_sampling_halo2.frame_fraction;
	real_point3d current, next, *result = &animation_decode_output_halo2->position;

	animation_codecs_halo2_vector(track + 12 * animation_sampling_halo2.frame_index, &current);
	animation_codecs_halo2_vector(track + 12 * animation_sampling_halo2.next_frame_index, &next);
	result->x = (next.x - current.x) * fraction + current.x;
	result->y = (next.y - current.y) * fraction + current.y;
	result->z = (next.z - current.z) * fraction + current.z;
}

/* K animation_codec_scale_interpolate (@retail 0x28c6b0) */
static void animation_codec_halo2_scale_interpolate(
	void)
{
	long track = animation_codecs_halo2_scale_track();
	real current = animation_codecs_halo2_real(track + 4 * animation_sampling_halo2.frame_index);
	real next = animation_codecs_halo2_real(track + 4 * animation_sampling_halo2.next_frame_index);

	animation_decode_output_halo2->scale = (next - current) * animation_sampling_halo2.frame_fraction + current;
}

/* K animation_codec_blend_screen_rotation_sample (@retail 0x28c710) */
static void animation_codec_halo2_blend_screen_rotation_sample(
	void)
{
	animation_codecs_halo2_quaternion(animation_codecs_halo2_rotation_track() + 16 * animation_sampling_halo2.frame_index,
		&animation_decode_output_halo2->rotation);
}

/* K animation_codec_quantized_rotation_interpolate (@retail 0x28c790) */
static void animation_codec_halo2_quantized_rotation_interpolate(
	void)
{
	long track = animation_codecs_halo2_rotation_track();
	real fraction = animation_sampling_halo2.frame_fraction;

	animation_codecs_halo2_quantized_blend(track + 8 * animation_sampling_halo2.frame_index,
		track + 8 * animation_sampling_halo2.next_frame_index, 1.0f - fraction, fraction,
		&animation_decode_output_halo2->rotation);
}

/* K animation_codec_quantized_rotation_sample (@retail 0x28c960) */
static void animation_codec_halo2_quantized_rotation_sample(
	void)
{
	animation_codecs_halo2_quantized_load(animation_codecs_halo2_rotation_track() + 8 * animation_sampling_halo2.frame_index,
		&animation_decode_output_halo2->rotation);
}

/* a keyframe channel's run: its first key and its key count (K
s_animation_keyframe_table's runs) */
struct animation_key_run_halo2
{
	long start;
	long count;
	long frames; /* the channel's frame numbers, from the table's start */
	long keys; /* its keys */
};

static void animation_codecs_halo2_key_run(
	long component,
	long frame_size,
	long key_size,
	struct animation_key_run_halo2 *run)
{
	unsigned long value;

	switch (component)
	{
	case _animation_component_halo2_rotation:
		value = animation_codecs_halo2_dword(ANIMATION_KEYFRAME_TABLE_HALO2_ROTATION_RUNS + 4 * animation_rotation_channel_halo2);
		run->frames = animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_ROTATION_FRAMES);
		run->keys = animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_ROTATION_KEYS);
		break;
	case _animation_component_halo2_translation:
		value = animation_codecs_halo2_dword(animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_TRANSLATION_RUNS) +
			4 * animation_translation_channel_halo2);
		run->frames = animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_TRANSLATION_FRAMES);
		run->keys = animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_TRANSLATION_KEYS);
		break;
	default:
		value = animation_codecs_halo2_dword(animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_SCALE_RUNS) +
			4 * animation_scale_channel_halo2);
		run->frames = animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_SCALE_FRAMES);
		run->keys = animation_codecs_halo2_long(ANIMATION_KEYFRAME_TABLE_HALO2_SCALE_KEYS);
		break;
	}
	run->start = (long)(value >> ANIMATION_KEY_RUN_HALO2_COUNT_BITS);
	run->count = (long)(value & ANIMATION_KEY_RUN_HALO2_COUNT_MASK);
	run->frames += run->start * frame_size;
	run->keys += run->start * key_size;
}

/* the keyframe decoders' search: the last key at or before the frame
(key 0 if none is) */
static long animation_codecs_halo2_key_search(
	struct animation_key_run_halo2 const *run,
	long frame_size)
{
	long low = 0, high = run->count;

	while (high > low + 1)
	{
		long middle = (low + high) >> 1;

		if ((unsigned long)animation_codecs_halo2_frame_number(run->frames, frame_size, middle) <=
			(unsigned long)animation_sampling_halo2.frame_index)
		{
			low = middle;
		}
		else
		{
			high = middle;
		}
	}
	return low;
}

/* K animation_codec_byte_keyframe_rotation_interpolate (@retail 0x28c9e0)
and animation_codec_word_keyframe_rotation_interpolate (@retail 0x28d180):
the last key before the frame blended toward the next by their distances
in frames (normalizing removes their scale); the last key holds */
static void animation_codec_halo2_keyframe_rotation_interpolate(
	long frame_size)
{
	struct animation_key_run_halo2 run;
	long low;

	animation_codecs_halo2_key_run(_animation_component_halo2_rotation, frame_size, 8, &run);
	low = animation_codecs_halo2_key_search(&run, frame_size);
	if (low + 1 < run.count)
	{
		real frame = (real)animation_sampling_halo2.frame_index + animation_sampling_halo2.frame_fraction;
		real current_weight = (real)animation_codecs_halo2_frame_number(run.frames, frame_size, low + 1) - frame;
		real next_weight = frame - (real)animation_codecs_halo2_frame_number(run.frames, frame_size, low);

		animation_codecs_halo2_quantized_blend(run.keys + 8 * low, run.keys + 8 * (low + 1), current_weight, next_weight,
			&animation_decode_output_halo2->rotation);
	}
	else
	{
		animation_codecs_halo2_quantized_load(run.keys + 8 * low, &animation_decode_output_halo2->rotation);
	}
}

/* K animation_codec_byte_keyframe_rotation_sample (@retail 0x28cdb0) and
animation_codec_word_keyframe_rotation_sample (@retail 0x28d560): a whole
frame. Kirk's reads the next key without an end check when the frame isn't
a key; past a channel's last key ours holds it (the Xbox would read the
next channel's key: the maps have no such frame, tools/test_halo2_animation.py) */
static void animation_codec_halo2_keyframe_rotation_sample(
	long frame_size)
{
	struct animation_key_run_halo2 run;
	long low, key_frame;

	animation_codecs_halo2_key_run(_animation_component_halo2_rotation, frame_size, 8, &run);
	low = animation_codecs_halo2_key_search(&run, frame_size);
	key_frame = animation_codecs_halo2_frame_number(run.frames, frame_size, low);
	if (animation_sampling_halo2.frame_index != key_frame && low + 1 < run.count)
	{
		real current_weight = (real)(animation_codecs_halo2_frame_number(run.frames, frame_size, low + 1) -
			animation_sampling_halo2.frame_index);
		real next_weight = (real)(animation_sampling_halo2.frame_index - key_frame);

		animation_codecs_halo2_quantized_blend(run.keys + 8 * low, run.keys + 8 * (low + 1), current_weight, next_weight,
			&animation_decode_output_halo2->rotation);
	}
	else
	{
		animation_codecs_halo2_quantized_load(run.keys + 8 * low, &animation_decode_output_halo2->rotation);
	}
}

/* K animation_codec_byte_keyframe_translation_interpolate (@retail 0x28cb70),
_word_ (@retail 0x28d320), and the whole-frame forms _byte_ (@retail
0x28cf40) and _word_ (@retail 0x28d6f0): the key at or before the frame
blended toward the next by the part of their interval elapsed; the last
key holds. A whole frame on a key takes it as it is */
static void animation_codec_halo2_keyframe_translation(
	long frame_size,
	boolean interpolate)
{
	struct animation_key_run_halo2 run;
	real_point3d *translation = &animation_decode_output_halo2->position;
	long low;

	animation_codecs_halo2_key_run(_animation_component_halo2_translation, frame_size, 12, &run);
	low = animation_codecs_halo2_key_search(&run, frame_size);
	animation_codecs_halo2_vector(run.keys + 12 * low, translation);
	if (low + 1 < run.count)
	{
		long key_frame = animation_codecs_halo2_frame_number(run.frames, frame_size, low);
		long next_key_frame = animation_codecs_halo2_frame_number(run.frames, frame_size, low + 1);
		real_point3d next;
		real offset, fraction;

		if (interpolate)
		{
			offset = (real)animation_sampling_halo2.frame_index + animation_sampling_halo2.frame_fraction;
			offset -= (real)key_frame;
		}
		else if (animation_sampling_halo2.frame_index != key_frame)
		{
			offset = (real)animation_sampling_halo2.frame_index - (real)key_frame;
		}
		else
		{
			return;
		}
		fraction = animation_codecs_halo2_reciprocal((real)(next_key_frame - key_frame)) * offset;
		animation_codecs_halo2_vector(run.keys + 12 * (low + 1), &next);
		translation->x = (next.x - translation->x) * fraction + translation->x;
		translation->y = (next.y - translation->y) * fraction + translation->y;
		translation->z = (next.z - translation->z) * fraction + translation->z;
	}
}

/* K animation_codec_byte_keyframe_scale_interpolate (@retail 0x28ccc0),
_word_ (@retail 0x28d470), _byte_keyframe_scale_sample (@retail 0x28d090)
and _word_ (@retail 0x28d840), with K animation_scale_interpolate */
static void animation_codec_halo2_keyframe_scale(
	long frame_size,
	boolean interpolate)
{
	struct animation_key_run_halo2 run;
	real *scale = &animation_decode_output_halo2->scale;
	long low;

	animation_codecs_halo2_key_run(_animation_component_halo2_scale, frame_size, 4, &run);
	low = animation_codecs_halo2_key_search(&run, frame_size);
	*scale = animation_codecs_halo2_real(run.keys + 4 * low);
	if (low + 1 < run.count)
	{
		long key_frame = animation_codecs_halo2_frame_number(run.frames, frame_size, low);
		long next_key_frame = animation_codecs_halo2_frame_number(run.frames, frame_size, low + 1);
		real offset, reciprocal, next;

		if (interpolate)
			offset = ((real)animation_sampling_halo2.frame_index + animation_sampling_halo2.frame_fraction) - (real)key_frame;
		else if (animation_sampling_halo2.frame_index != key_frame)
			offset = (real)animation_sampling_halo2.frame_index - (real)key_frame;
		else
			return;
		reciprocal = animation_codecs_halo2_reciprocal((real)(next_key_frame - key_frame));
		next = animation_codecs_halo2_real(run.keys + 4 * (low + 1));
		*scale = (next - *scale) * (reciprocal * offset) + *scale;
	}
}

static void animation_codec_halo2_byte_rotation_sample(void) { animation_codec_halo2_keyframe_rotation_sample(1); }
static void animation_codec_halo2_byte_translation_sample(void) { animation_codec_halo2_keyframe_translation(1, FALSE); }
static void animation_codec_halo2_byte_scale_sample(void) { animation_codec_halo2_keyframe_scale(1, FALSE); }
static void animation_codec_halo2_byte_rotation_interpolate(void) { animation_codec_halo2_keyframe_rotation_interpolate(1); }
static void animation_codec_halo2_byte_translation_interpolate(void) { animation_codec_halo2_keyframe_translation(1, TRUE); }
static void animation_codec_halo2_byte_scale_interpolate(void) { animation_codec_halo2_keyframe_scale(1, TRUE); }
static void animation_codec_halo2_word_rotation_sample(void) { animation_codec_halo2_keyframe_rotation_sample(2); }
static void animation_codec_halo2_word_translation_sample(void) { animation_codec_halo2_keyframe_translation(2, FALSE); }
static void animation_codec_halo2_word_scale_sample(void) { animation_codec_halo2_keyframe_scale(2, FALSE); }
static void animation_codec_halo2_word_rotation_interpolate(void) { animation_codec_halo2_keyframe_rotation_interpolate(2); }
static void animation_codec_halo2_word_translation_interpolate(void) { animation_codec_halo2_keyframe_translation(2, TRUE); }
static void animation_codec_halo2_word_scale_interpolate(void) { animation_codec_halo2_keyframe_scale(2, TRUE); }

/* K g_animation_codec_table (animation_node_sampling.cpp): the first byte of
a clip's static or animated block is its index. The reverse keyframe
codecs use the forward ones' decoders */
static struct animation_codec_halo2 const animation_codec_table_halo2[ANIMATION_HALO2_CODEC_COUNT] =
{
	{ "_no_compression_codec", _animation_codec_halo2_per_frame, 0, { { NULL, NULL, NULL }, { NULL, NULL, NULL } } },
	{ "_uncompressed_static_data_codec", _animation_codec_halo2_static, 0,
		{ { animation_codec_halo2_static_rotation_sample, animation_codec_halo2_static_translation_sample, animation_codec_halo2_static_scale_sample },
		  { animation_codec_halo2_static_rotation_sample, animation_codec_halo2_static_translation_sample, animation_codec_halo2_static_scale_sample } } },
	{ "_uncompressed_animated_data_codec", _animation_codec_halo2_per_frame, 0,
		{ { animation_codec_halo2_uncompressed_rotation_sample, animation_codec_halo2_translation_sample, animation_codec_halo2_uncompressed_scale_sample },
		  { animation_codec_halo2_uncompressed_rotation_sample, animation_codec_halo2_translation_sample, animation_codec_halo2_uncompressed_scale_sample } } },
	{ "_8byte_quantized_rotation_only_codec", _animation_codec_halo2_per_frame, 0,
		{ { animation_codec_halo2_quantized_rotation_sample, animation_codec_halo2_translation_sample, animation_codec_halo2_uncompressed_scale_sample },
		  { animation_codec_halo2_quantized_rotation_interpolate, animation_codec_halo2_translation_interpolate, animation_codec_halo2_scale_interpolate } } },
	{ "byte_keyframe_lightly_quantized", _animation_codec_halo2_keyframes, 1,
		{ { animation_codec_halo2_byte_rotation_sample, animation_codec_halo2_byte_translation_sample, animation_codec_halo2_byte_scale_sample },
		  { animation_codec_halo2_byte_rotation_interpolate, animation_codec_halo2_byte_translation_interpolate, animation_codec_halo2_byte_scale_interpolate } } },
	{ "word_keyframe_lightly_quantized", _animation_codec_halo2_keyframes, 2,
		{ { animation_codec_halo2_word_rotation_sample, animation_codec_halo2_word_translation_sample, animation_codec_halo2_word_scale_sample },
		  { animation_codec_halo2_word_rotation_interpolate, animation_codec_halo2_word_translation_interpolate, animation_codec_halo2_word_scale_interpolate } } },
	{ "reverse_byte_keyframe_lightly_quantized", _animation_codec_halo2_keyframes, 1,
		{ { animation_codec_halo2_byte_rotation_sample, animation_codec_halo2_byte_translation_sample, animation_codec_halo2_byte_scale_sample },
		  { animation_codec_halo2_byte_rotation_interpolate, animation_codec_halo2_byte_translation_interpolate, animation_codec_halo2_byte_scale_interpolate } } },
	{ "reverse_word_keyframe_lightly_quantized", _animation_codec_halo2_keyframes, 2,
		{ { animation_codec_halo2_word_rotation_sample, animation_codec_halo2_word_translation_sample, animation_codec_halo2_word_scale_sample },
		  { animation_codec_halo2_word_rotation_interpolate, animation_codec_halo2_word_translation_interpolate, animation_codec_halo2_word_scale_interpolate } } },
	{ "_blend_screen_codec", _animation_codec_halo2_per_frame, 0,
		{ { animation_codec_halo2_blend_screen_rotation_sample, animation_codec_halo2_translation_sample, animation_codec_halo2_uncompressed_scale_sample },
		  { animation_codec_halo2_blend_screen_rotation_interpolate, animation_codec_halo2_translation_interpolate, animation_codec_halo2_scale_interpolate } } },
};

/* ---------- private code: the quaternion math */

/* K quaternion_rotate_point (quaternion_and_segment_math.cpp) */
static void animation_quaternion_halo2_rotate_point(
	struct animation_quaternion_halo2 const *rotation,
	real_point3d const *point,
	real_point3d *out)
{
	real w_squared = rotation->w * rotation->w;
	real point_scale = w_squared * 2.0f - 1.0f;
	real dot = rotation->i * point->x + rotation->j * point->y + rotation->k * point->z;
	real double_dot = dot * 2.0f;
	real double_w = rotation->w * 2.0f;
	real cross_x = rotation->j * point->z - point->y * rotation->k;
	real cross_y = point->x * rotation->k - rotation->i * point->z;
	real cross_z = rotation->i * point->y - rotation->j * point->x;
	real_point3d result;

	result.x = cross_x * double_w + point->x * point_scale + rotation->i * double_dot;
	result.y = rotation->j * double_dot + cross_y * double_w + point_scale * point->y;
	result.z = point->z * point_scale + cross_z * double_w + double_dot * rotation->k;
	*out = result;
}

/* K quaternion_blend (animation_node_sampling.cpp): destination toward
source by fraction along the shorter arc, normalized */
static void animation_quaternion_halo2_blend(
	struct animation_quaternion_halo2 *destination,
	struct animation_quaternion_halo2 const *source,
	real fraction)
{
	struct animation_quaternion_halo2 target = *source;
	real dot = destination->i * target.i + destination->j * target.j + destination->k * target.k + destination->w * target.w;

	if (signbit(dot))
	{
		target.i = -target.i;
		target.j = -target.j;
		target.k = -target.k;
		target.w = -target.w;
	}
	destination->i = (target.i - destination->i) * fraction + destination->i;
	destination->j = (target.j - destination->j) * fraction + destination->j;
	destination->k = (target.k - destination->k) * fraction + destination->k;
	destination->w = (target.w - destination->w) * fraction + destination->w;
	animation_quaternion_halo2_normalize(destination);
}

/* ---------- private code: the sampler */

static boolean animation_codecs_halo2_mask_test(
	unsigned long const *mask,
	long index)
{
	return (mask[index >> 5] & (1UL << (index & 31))) != 0;
}

static void animation_codecs_halo2_mask_set(
	unsigned long *mask,
	long index,
	boolean value)
{
	if (value)
		mask[index >> 5] |= 1UL << (index & 31);
	else
		mask[index >> 5] &= ~(1UL << (index & 31));
}

/* K node_destination_get: the destination of a source node, FALSE for an
inherited node the map leaves out */
static boolean animation_codecs_halo2_node_destination(
	long node_kind,
	long node_index,
	long *destination_index)
{
	struct animation_graph_inheritance_halo2 const *inheritance = animation_sampling_halo2.inheritance;
	unsigned int const *flags;
	short const *mapping;

	if (node_kind == _animation_nodes_halo2_own)
	{
		*destination_index = node_index;
		return TRUE;
	}
	flags = TAG_BLOCK_HALO2_GET(&inheritance->node_map_flags, node_index >> 5, unsigned int const);
	if (flags && (*flags & (1U << (node_index & 31))))
	{
		mapping = TAG_BLOCK_HALO2_GET(&inheritance->node_map, node_index, short const);
		if (mapping && *mapping >= 0 && *mapping < animation_sampling_halo2.destination_node_count)
		{
			*destination_index = *mapping;
			return TRUE;
		}
	}
	return FALSE;
}

/* K component_decode */
static void animation_codecs_halo2_decode(
	long component)
{
	if (component == _animation_component_halo2_rotation)
		animation_sampling_halo2.decoders.rotation();
	else if (component == _animation_component_halo2_translation)
		animation_sampling_halo2.decoders.translation();
	else
		animation_sampling_halo2.decoders.scale();
}

/* K component_blend_frames */
static void animation_codecs_halo2_blend_frames(
	long component)
{
	struct animation_orientation_halo2 *first = &animation_first_frame_output_halo2;
	struct animation_orientation_halo2 const *second = &animation_second_frame_output_halo2;
	real fraction = animation_sampling_halo2.blend_fraction;

	if (component == _animation_component_halo2_rotation)
	{
		animation_quaternion_halo2_blend(&first->rotation, &second->rotation, fraction);
	}
	else if (component == _animation_component_halo2_translation)
	{
		first->position.x = (second->position.x - first->position.x) * fraction + first->position.x;
		first->position.y = (second->position.y - first->position.y) * fraction + first->position.y;
		first->position.z = (second->position.z - first->position.z) * fraction + first->position.z;
	}
	else
	{
		first->scale = (second->scale - first->scale) * fraction + first->scale;
	}
}

/* K root_offset_scale: the inherited root's height by the inheritance's
root_z_scale, in the first buffer */
static void animation_codecs_halo2_root_offset_scale(
	long node_kind,
	long component,
	long node_index)
{
	if (component == _animation_component_halo2_translation && node_kind != _animation_nodes_halo2_own && node_index == 0)
	{
		animation_first_frame_output_halo2.position.z =
			animation_sampling_halo2.inheritance->root_z_scale * animation_first_frame_output_halo2.position.z;
	}
}

/* K component_apply */
static void animation_codecs_halo2_apply(
	long blend_method,
	long component,
	struct animation_orientation_halo2 *destination,
	long node_index)
{
	struct animation_orientation_halo2 *first = &animation_first_frame_output_halo2;
	real weight = animation_sampling_halo2.blend_weight;

	switch (blend_method)
	{
	case _animation_blend_halo2_blend:
		/* the pose toward the sample */
		if (component == _animation_component_halo2_rotation)
		{
			animation_quaternion_halo2_blend(&destination->rotation, &first->rotation, weight);
		}
		else if (component == _animation_component_halo2_translation)
		{
			destination->position.x = (first->position.x - destination->position.x) * weight + destination->position.x;
			destination->position.y = (first->position.y - destination->position.y) * weight + destination->position.y;
			destination->position.z = (first->position.z - destination->position.z) * weight + destination->position.z;
		}
		else
		{
			destination->scale = (first->scale - destination->scale) * weight + destination->scale;
		}
		break;
	case _animation_blend_halo2_overlay:
		/* the whole change on top of the pose */
		if (component == _animation_component_halo2_rotation)
		{
			animation_quaternion_halo2_product(&destination->rotation, &first->rotation, &destination->rotation);
		}
		else if (component == _animation_component_halo2_translation)
		{
			destination->position.x = destination->position.x + first->position.x;
			destination->position.y = destination->position.y + first->position.y;
			destination->position.z = destination->position.z + first->position.z;
		}
		else
		{
			destination->scale = destination->scale * first->scale;
		}
		break;
	case _animation_blend_halo2_weighted_overlay:
		/* the change scaled by the weight first; the rotation from the
		identity (its w of the decoded w's sign), not normalized */
		if (component == _animation_component_halo2_rotation)
		{
			real identity_w = signbit(first->rotation.w) ? -1.0f : 1.0f;

			first->rotation.w -= identity_w;
			first->rotation.i *= weight;
			first->rotation.j *= weight;
			first->rotation.k *= weight;
			first->rotation.w *= weight;
			first->rotation.w += identity_w;
			animation_quaternion_halo2_product(&destination->rotation, &first->rotation, &destination->rotation);
		}
		else if (component == _animation_component_halo2_translation)
		{
			destination->position.x = weight * first->position.x + destination->position.x;
			destination->position.y = weight * first->position.y + destination->position.y;
			destination->position.z = weight * first->position.z + destination->position.z;
		}
		else
		{
			destination->scale = ((first->scale - 1.0f) * weight + 1.0f) * destination->scale;
		}
		break;
	case _animation_blend_halo2_write_corrected:
		/* only the parts the parent marks; the translation as the Xbox's:
		all three offsets go to x (K: "The original adds all three
		translation offsets to i") */
		if (component == _animation_component_halo2_rotation)
		{
			if (animation_codecs_halo2_mask_test(animation_corrected_rotation_nodes_halo2, node_index))
			{
				animation_quaternion_halo2_product(&animation_parent_corrections_halo2[node_index].rotation,
					&animation_decode_output_halo2->rotation, &animation_decode_output_halo2->rotation);
			}
		}
		else if (component == _animation_component_halo2_translation)
		{
			if (animation_codecs_halo2_mask_test(animation_corrected_translation_nodes_halo2, node_index))
			{
				struct animation_orientation_halo2 *current = animation_decode_output_halo2;
				real_point3d const *offset = &animation_parent_corrections_halo2[node_index].position;

				current->position.x = offset->x + current->position.x;
				current->position.x = offset->y + current->position.x;
				current->position.x = offset->z + current->position.x;
			}
		}
		else
		{
			if (animation_codecs_halo2_mask_test(animation_corrected_scale_nodes_halo2, node_index))
			{
				animation_decode_output_halo2->scale =
					animation_parent_corrections_halo2[node_index].scale * animation_decode_output_halo2->scale;
			}
		}
		break;
	}
}

/* K sample_component: one component of the nodes the flags select. A zero
flag byte skips eight nodes without using a channel; a set bit uses one
even where the node is left out (unmapped, or outside the mask) */
static void animation_codecs_halo2_sample_component(
	long blend_method,
	long node_kind,
	boolean use_destination_mask,
	boolean blend_frames,
	long component,
	long node_count)
{
	boolean in_place = blend_method == _animation_blend_halo2_write || blend_method == _animation_blend_halo2_write_corrected;
	struct animation_orientation_halo2 *destination = animation_sampling_halo2.destination_transforms;
	byte const *bit_flags = component == _animation_component_halo2_rotation ? animation_sampling_halo2.rotation_bit_flags :
		(component == _animation_component_halo2_translation ? animation_sampling_halo2.translation_bit_flags :
		animation_sampling_halo2.scale_bit_flags);
	long node_index;

	/* the decoder writes into the pose itself, or into a buffer to blend or
	lay over it */
	animation_decode_output_halo2 = in_place ? destination : &animation_first_frame_output_halo2;
	for (node_index = 0; node_index < node_count;)
	{
		long flags = *bit_flags++;

		if (flags == 0)
		{
			node_index += ANIMATION_CODECS_HALO2_NODES_PER_FLAG_BYTE;
			if (node_kind == _animation_nodes_halo2_own)
			{
				if (in_place)
					animation_decode_output_halo2 += ANIMATION_CODECS_HALO2_NODES_PER_FLAG_BYTE;
				else
					destination += ANIMATION_CODECS_HALO2_NODES_PER_FLAG_BYTE;
			}
		}
		else
		{
			long last = node_index + ANIMATION_CODECS_HALO2_NODES_PER_FLAG_BYTE > node_count ?
				node_count : node_index + ANIMATION_CODECS_HALO2_NODES_PER_FLAG_BYTE;

			for (; node_index < last; node_index++)
			{
				if (flags & 1)
				{
					long destination_index;

					if (animation_codecs_halo2_node_destination(node_kind, node_index, &destination_index) &&
						(!use_destination_mask ||
						animation_codecs_halo2_mask_test(animation_sampling_halo2.destination_node_mask, destination_index)))
					{
						long saved_frame_index = 0, saved_next_frame_index = 0;
						real saved_frame_fraction = 0.0f;

						if (node_kind != _animation_nodes_halo2_own)
						{
							destination = animation_sampling_halo2.destination_transforms + destination_index;
							if (in_place)
								animation_decode_output_halo2 = destination;
						}
						animation_codecs_halo2_decode(component);
						if (!blend_frames && !in_place)
							animation_codecs_halo2_root_offset_scale(node_kind, component, node_index);
						/* the second frame pair, mixed into the first buffer
						(a write never gets here: sample_clip_nodes blends
						two frames) */
						if (blend_frames)
						{
							saved_frame_index = animation_sampling_halo2.frame_index;
							saved_next_frame_index = animation_sampling_halo2.next_frame_index;
							saved_frame_fraction = animation_sampling_halo2.frame_fraction;
							animation_sampling_halo2.frame_index = animation_sampling_halo2.blend_frame_index;
							animation_sampling_halo2.next_frame_index = animation_sampling_halo2.blend_next_frame_index;
							animation_sampling_halo2.frame_fraction = animation_sampling_halo2.blend_frame_fraction;
							animation_decode_output_halo2 = &animation_second_frame_output_halo2;
							animation_codecs_halo2_decode(component);
							animation_codecs_halo2_blend_frames(component);
							if (blend_method != _animation_blend_halo2_write_corrected)
								animation_codecs_halo2_root_offset_scale(node_kind, component, node_index);
						}
						animation_codecs_halo2_apply(blend_method, component, destination,
							node_kind == _animation_nodes_halo2_own ? node_index : destination_index);
						if (blend_frames)
						{
							animation_sampling_halo2.frame_index = saved_frame_index;
							animation_sampling_halo2.next_frame_index = saved_next_frame_index;
							animation_sampling_halo2.frame_fraction = saved_frame_fraction;
							animation_decode_output_halo2 = &animation_first_frame_output_halo2;
						}
					}
					if (component == _animation_component_halo2_rotation)
						animation_rotation_channel_halo2++;
					else if (component == _animation_component_halo2_translation)
						animation_translation_channel_halo2++;
					else
						animation_scale_channel_halo2++;
				}
				if (node_kind == _animation_nodes_halo2_own)
				{
					if (in_place)
						animation_decode_output_halo2++;
					else
						destination++;
				}
				flags >>= 1;
			}
		}
	}
}

/* K animation_dispatch_node_sampler (@retail 0x279860) and its sixty
samplers (sample_all_components): rotations, then translations and
scales (only the root's for an inheritance of rotations) */
static void animation_codecs_halo2_dispatch(
	void)
{
	long blend_method = animation_sampling_halo2.blend_method;
	long node_kind = animation_sampling_halo2.node_kind;
	boolean use_destination_mask = animation_sampling_halo2.destination_node_mask != NULL;
	boolean blend_frames = animation_sampling_halo2.blend_frames;
	long node_count = animation_sampling_halo2.node_count;

	if (!animation_sampling_halo2.decoders.rotation)
		return; /* K's first codec has no decoders */
	animation_rotation_channel_halo2 = 0;
	animation_translation_channel_halo2 = 0;
	animation_scale_channel_halo2 = 0;
	animation_codecs_halo2_sample_component(blend_method, node_kind, use_destination_mask, blend_frames,
		_animation_component_halo2_rotation, node_count);
	if (node_kind == _animation_nodes_halo2_inherited_rotations && node_count > ANIMATION_CODECS_HALO2_ROOT_ONLY_COUNT)
		node_count = ANIMATION_CODECS_HALO2_ROOT_ONLY_COUNT;
	animation_codecs_halo2_sample_component(blend_method, node_kind, use_destination_mask, blend_frames,
		_animation_component_halo2_translation, node_count);
	animation_codecs_halo2_sample_component(blend_method, node_kind, use_destination_mask, blend_frames,
		_animation_component_halo2_scale, node_count);
}

/* K quantized_transform_decompress */
static void animation_codecs_halo2_decompress(
	struct animation_object_space_parent_halo2 const *entry,
	struct animation_orientation_halo2 *out)
{
	out->rotation.i = (real)entry->rotation[0];
	out->rotation.j = (real)entry->rotation[1];
	out->rotation.k = (real)entry->rotation[2];
	out->rotation.w = (real)entry->rotation[3];
	animation_quaternion_halo2_normalize(&out->rotation);
	out->position = entry->translation;
	out->scale = entry->scale;
}

/* K animation_prepare_parent_corrections (@retail 0x27a100): for the
children of each node the clip places in object space, the transform that
puts them where they'd be under the clip's parent; TRUE if any */
static boolean animation_codecs_halo2_prepare_parent_corrections(
	struct animation_graph_halo2 *graph,
	struct animation_halo2 const *animation,
	struct animation_graph_inheritance_halo2 const *inheritance,
	long node_count,
	struct animation_orientation_halo2 const *transforms)
{
	boolean result = FALSE;
	long i;

	if (!graph)
		return FALSE;
	for (i = 0; i < animation->object_space_parent_nodes.count; i++)
	{
		struct animation_object_space_parent_halo2 const *entry = TAG_BLOCK_HALO2_GET(&animation->object_space_parent_nodes,
			i, struct animation_object_space_parent_halo2 const);
		struct animation_graph_node_halo2 const *node;
		struct animation_orientation_halo2 parent, inverse, authored, correction;
		long node_index, parent_index, child_index;

		if (!entry)
			continue;
		node_index = entry->node_index;
		if (inheritance)
		{
			unsigned int const *flags = TAG_BLOCK_HALO2_GET(&inheritance->node_map_flags, node_index >> 5, unsigned int const);
			short const *mapping;

			if (node_index < 0 || !flags || !(*flags & (1U << (node_index & 31))))
				continue;
			mapping = TAG_BLOCK_HALO2_GET(&inheritance->node_map, node_index, short const);
			if (!mapping)
				continue;
			node_index = *mapping;
		}
		if (node_index < 0 || node_index >= node_count ||
			!(node = TAG_BLOCK_HALO2_GET(&graph->nodes, node_index, struct animation_graph_node_halo2 const)))
		{
			continue;
		}
		/* the parent's pose to the root */
		parent = transforms[node_index];
		for (parent_index = node->parent_index; parent_index != NONE;)
		{
			struct animation_graph_node_halo2 const *above = TAG_BLOCK_HALO2_GET(&graph->nodes, parent_index,
				struct animation_graph_node_halo2 const);

			if (!above || parent_index < 0 || parent_index >= node_count)
				break;
			animation_orientation_halo2_multiply(&transforms[parent_index], &parent, &parent);
			parent_index = above->parent_index;
		}
		animation_orientation_halo2_invert(&parent, &inverse);
		animation_codecs_halo2_decompress(entry, &authored);
		animation_orientation_halo2_multiply(&inverse, &correction, &authored);
		for (child_index = node->first_child_index; child_index >= 0;)
		{
			struct animation_graph_node_halo2 const *child = TAG_BLOCK_HALO2_GET(&graph->nodes, child_index,
				struct animation_graph_node_halo2 const);

			if (!child)
				break;
			if (child_index < node_count)
			{
				animation_parent_corrections_halo2[child_index] = correction;
				animation_codecs_halo2_mask_set(animation_corrected_rotation_nodes_halo2, child_index,
					(entry->flags & ANIMATION_PARENT_HALO2_ROTATION_FLAG) != 0);
				animation_codecs_halo2_mask_set(animation_corrected_translation_nodes_halo2, child_index,
					(entry->flags & ANIMATION_PARENT_HALO2_TRANSLATION_FLAG) != 0);
				animation_codecs_halo2_mask_set(animation_corrected_scale_nodes_halo2, child_index,
					(entry->flags & ANIMATION_PARENT_HALO2_SCALE_FLAG) != 0);
				result = TRUE;
			}
			child_index = child->next_sibling_index;
		}
	}
	return result;
}

/* K NODE_FLAGS_SIZE: a bit per node in whole dwords */
static long animation_codecs_halo2_node_flags_size(
	long node_count)
{
	return ((node_count + 31) >> 3) & ~3L;
}

static long animation_codecs_halo2_pin(
	long value,
	long low,
	long high)
{
	return value < low ? low : (value > high ? high : value);
}

/* ---------- public code */

char const *animation_codec_halo2_name(
	long codec)
{
	return codec >= 0 && codec < ANIMATION_HALO2_CODEC_COUNT ? animation_codec_table_halo2[codec].name : NULL;
}

long animation_codec_halo2_storage(
	long codec)
{
	return codec >= 0 && codec < ANIMATION_HALO2_CODEC_COUNT ? animation_codec_table_halo2[codec].storage : NONE;
}

/* K quaternion_product (vector_basis_and_quaternion.cpp @retail 0x11d820)
and quaternion_multiply (animation_node_sampling.cpp): left times right */
void animation_quaternion_halo2_product(
	struct animation_quaternion_halo2 const *left,
	struct animation_quaternion_halo2 const *right,
	struct animation_quaternion_halo2 *out)
{
	struct animation_quaternion_halo2 a = *left, b = *right;

	out->i = b.w * a.i + b.k * a.j + a.w * b.i - b.j * a.k;
	out->j = a.k * b.i + b.w * a.j + a.w * b.j - a.i * b.k;
	out->k = b.w * a.k + b.j * a.i + a.w * b.k - b.i * a.j;
	out->w = b.w * a.w - a.i * b.i - b.j * a.j - a.k * b.k;
}

/* K quaternion_transform_multiply (quaternion_and_segment_math.cpp @retail
0x11dbb0) */
void animation_orientation_halo2_multiply(
	struct animation_orientation_halo2 const *outer,
	struct animation_orientation_halo2 *out,
	struct animation_orientation_halo2 const *inner)
{
	struct animation_orientation_halo2 a = *outer, b = *inner;

	animation_quaternion_halo2_product(&a.rotation, &b.rotation, &out->rotation);
	animation_quaternion_halo2_rotate_point(&a.rotation, &b.position, &out->position);
	if (a.scale != 1.0f)
	{
		out->position.x = a.scale * out->position.x;
		out->position.y = a.scale * out->position.y;
		out->position.z = a.scale * out->position.z;
		out->scale = b.scale * a.scale;
	}
	else
	{
		out->scale = b.scale;
	}
	out->position.x = a.position.x + out->position.x;
	out->position.y = a.position.y + out->position.y;
	out->position.z = a.position.z + out->position.z;
}

/* K quaternion_transform_invert (@retail 0x11dd80): a scale of 0 inverts to
10000 */
void animation_orientation_halo2_invert(
	struct animation_orientation_halo2 const *in,
	struct animation_orientation_halo2 *out)
{
	struct animation_orientation_halo2 source = *in;
	real inverse_scale;

	out->rotation = source.rotation;
	out->rotation.w = out->rotation.w * -1.0f;
	animation_quaternion_halo2_rotate_point(&out->rotation, &source.position, &out->position);
	if (0.0f == source.scale)
		inverse_scale = ANIMATION_CODECS_HALO2_ZERO_SCALE_INVERSE;
	else if (1.0f == source.scale)
		inverse_scale = 1.0f;
	else
		inverse_scale = 1.0f / source.scale;
	out->position.x = inverse_scale * out->position.x;
	out->position.y = inverse_scale * out->position.y;
	out->position.z = inverse_scale * out->position.z;
	out->scale = inverse_scale;
	out->position.x = out->position.x * -1.0f;
	out->position.y = out->position.y * -1.0f;
	out->position.z = out->position.z * -1.0f;
}

/* K animation_graph_resolve_node_mapping (animation_graph_lookups.cpp
@retail 0x1daff0). (Kirk's requests the clip's variants from the cache
first: ours reads a clip when its bytes are wanted) */
struct animation_graph_inheritance_halo2 *animation_graph_halo2_resolve_node_mapping(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id)
{
	struct animation_graph_inheritance_halo2 *inheritance;

	if (!graph || animation_id.index == NONE || animation_id.graph_index < 0 ||
		animation_id.graph_index >= graph->inheritance.count)
	{
		return NULL;
	}
	inheritance = TAG_BLOCK_HALO2_GET(&graph->inheritance, animation_id.graph_index, struct animation_graph_inheritance_halo2);
	if (inheritance && inheritance->graph_tag_index != NONE && inheritance->node_map_flags.count > 0 &&
		inheritance->node_map.count > 0 && inheritance->node_map_flags.address && inheritance->node_map.address)
	{
		return inheritance;
	}
	return NULL;
}

/* K node_masks_combine (@retail 0x279d40) */
unsigned long const *animation_halo2_node_masks_combine(
	unsigned long const *mask,
	unsigned long const *other)
{
	unsigned long const *result = NULL;

	if (mask)
	{
		if (other && mask != other)
		{
			long i;

			for (i = 0; i < ANIMATION_HALO2_NODE_MASK_WORDS; i++)
				animation_combined_node_mask_halo2[i] = mask[i] & other[i];
			result = animation_combined_node_mask_halo2;
		}
		else
		{
			result = mask;
		}
	}
	else if (other)
	{
		result = other;
	}
	return result;
}

/* K animation_sample_clip_nodes (@retail 0x2798a0) */
void animation_halo2_sample_clip_nodes(
	struct animation_data_halo2 const *data,
	real frame,
	real weight,
	struct animation_graph_halo2 *graph,
	struct animation_halo2 const *animation,
	long node_count,
	struct animation_graph_inheritance_halo2 const *inheritance,
	unsigned long const *node_mask,
	struct animation_orientation_halo2 *transforms,
	boolean interpolate,
	boolean blend_frames,
	real blend_frame,
	real blend_fraction)
{
	struct animation_sampling_halo2 *settings = &animation_sampling_halo2;
	struct animation_data_sizes_halo2 const *sizes;
	long frame_index, last_frame, flags_size;
	boolean full_weight;

	if (!(weight > ANIMATION_CODECS_HALO2_EPSILON) || !data || !data->data || !data->sizes || !animation || !transforms)
		return;
	if (node_count > ANIMATION_HALO2_NODE_LIMIT)
		node_count = ANIMATION_HALO2_NODE_LIMIT;
	sizes = data->sizes;
	frame_index = (long)frame;
	last_frame = animation->frame_count - 1;

	/* one frame to begin with, and no parent corrections left over */
	memset(animation_corrected_rotation_nodes_halo2, 0, sizeof(animation_corrected_rotation_nodes_halo2));
	memset(animation_corrected_translation_nodes_halo2, 0, sizeof(animation_corrected_translation_nodes_halo2));
	memset(animation_corrected_scale_nodes_halo2, 0, sizeof(animation_corrected_scale_nodes_halo2));
	settings->node_count = node_count;
	settings->destination_node_count = node_count;
	frame_index = animation_codecs_halo2_pin(frame_index, 0, last_frame);
	settings->inheritance = inheritance;
	settings->destination_node_mask = node_mask;
	memset(&settings->decoders, 0, sizeof(settings->decoders));
	settings->frame_index = frame_index;
	settings->next_frame_index = frame_index;
	settings->frame_fraction = 0.0f;
	settings->blend_weight = 1.0f;
	settings->animation = animation;
	settings->codec_data = NULL;
	settings->rotation_bit_flags = NULL;
	settings->translation_bit_flags = NULL;
	settings->scale_bit_flags = NULL;
	settings->destination_transforms = transforms;
	settings->blend_frames = blend_frames;

	/* both frame pairs for a mix; near a whole frame one sample takes it */
	if (blend_frames)
	{
		long blend_frame_index = (long)blend_frame;

		settings->blend_frame_index = animation_codecs_halo2_pin(blend_frame_index, 0, last_frame);
		settings->blend_next_frame_index = animation_codecs_halo2_pin(blend_frame_index + 1, 0, last_frame);
		settings->blend_frame_fraction = blend_frame - (real)settings->blend_frame_index;
		settings->next_frame_index = animation_codecs_halo2_pin(settings->frame_index + 1, 0, last_frame);
		settings->frame_fraction = frame - (real)settings->frame_index;
		settings->blend_fraction = blend_fraction;
	}
	else if (interpolate)
	{
		if (frame_index != last_frame)
		{
			long next_frame_index = frame_index + 1;

			settings->next_frame_index = animation_codecs_halo2_pin(next_frame_index, 0, last_frame);
			settings->frame_fraction = frame - (real)frame_index;
			if (settings->frame_fraction < ANIMATION_CODECS_HALO2_EPSILON)
			{
				settings->frame_fraction = 0.0f;
				interpolate = FALSE;
			}
			else if (settings->frame_fraction > ANIMATION_CODECS_HALO2_NEARLY_ONE)
			{
				settings->frame_index = next_frame_index;
				settings->frame_fraction = 0.0f;
				interpolate = FALSE;
			}
		}
		else
		{
			interpolate = FALSE;
		}
	}

	/* an inherited clip has its own nodes and a map to ours */
	settings->node_kind = _animation_nodes_halo2_own;
	settings->node_count = animation->node_count;
	if (inheritance)
	{
		settings->node_kind = (inheritance->flags & ANIMATION_GRAPH_HALO2_INHERITS_ONLY_ROTATIONS_EXCEPT_ROOT_FLAG) ?
			_animation_nodes_halo2_inherited_rotations : _animation_nodes_halo2_inherited;
	}
	else if (settings->destination_node_count <= settings->node_count)
	{
		settings->node_count = settings->destination_node_count;
	}

	/* a base clip at full weight goes straight into the pose */
	settings->blend_method = _animation_blend_halo2_write;
	full_weight = weight > ANIMATION_CODECS_HALO2_NEARLY_ONE;
	if (animation->type == _animation_halo2_type_overlay)
	{
		settings->blend_method = full_weight ? _animation_blend_halo2_overlay : _animation_blend_halo2_weighted_overlay;
		settings->blend_weight = weight;
	}
	else if (!full_weight)
	{
		settings->blend_method = _animation_blend_halo2_blend;
		settings->blend_weight = weight;
	}
	/* Kirk's port fix (K PORT_SET_IF, "Two frames"): a mix of two samples
	blends at weight 1, where the Xbox's write left the mix unused */
	if (blend_frames && settings->blend_method == _animation_blend_halo2_write)
		settings->blend_method = _animation_blend_halo2_blend;

	/* the node flags follow the animated data: a bit vector each for
	rotations, translations and scales, the static data's, then the
	animated data's */
	flags_size = animation_codecs_halo2_node_flags_size(data->node_count);
	if (animation->type == _animation_halo2_type_base && sizes->static_data_size != 0)
	{
		byte const *flags = data->data + sizes->static_data_size + sizes->animated_data_size;

		settings->codec_data = data->data;
		if (settings->codec_data[0] < ANIMATION_HALO2_CODEC_COUNT)
			settings->decoders = animation_codec_table_halo2[settings->codec_data[0]].decoders[0];
		settings->rotation_bit_flags = flags;
		settings->translation_bit_flags = flags + flags_size;
		settings->scale_bit_flags = flags + flags_size * 2;
		settings->uses_interpolating_decoders = FALSE;
		animation_codecs_halo2_dispatch();
	}

	/* only a direct write corrects the animated channels under their parents */
	if (sizes->animated_data_size != 0)
	{
		byte const *flags = data->data + sizes->static_data_size + sizes->animated_data_size + sizes->static_node_flags_size;

		if (settings->blend_method == _animation_blend_halo2_write &&
			animation_codecs_halo2_prepare_parent_corrections(graph, animation, inheritance, node_count, transforms))
		{
			settings->blend_method = _animation_blend_halo2_write_corrected;
		}
		settings->codec_data = data->data + sizes->static_data_size;
		memset(&settings->decoders, 0, sizeof(settings->decoders));
		if (settings->codec_data[0] < ANIMATION_HALO2_CODEC_COUNT)
			settings->decoders = animation_codec_table_halo2[settings->codec_data[0]].decoders[interpolate ? 1 : 0];
		settings->rotation_bit_flags = flags;
		settings->translation_bit_flags = flags + flags_size;
		settings->scale_bit_flags = flags + flags_size * 2;
		settings->uses_interpolating_decoders = interpolate;
		animation_codecs_halo2_dispatch();
	}
}

/* K animation_graph_sample_frame (@retail 0x279d80). (Kirk's prefetches the
clip's first bytes into the processor's cache first) */
boolean animation_graph_halo2_sample_frame(
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id,
	long node_count,
	real frame,
	real weight,
	struct animation_graph_inheritance_halo2 const *inheritance,
	unsigned long const *node_mask,
	struct animation_orientation_halo2 *transforms,
	boolean interpolate)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;
	struct animation_data_halo2 data;

	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (!animation || !animation_graph_halo2_codec_input(&data, graph, animation_id))
		return FALSE;
	animation_halo2_sample_clip_nodes(&data, frame, weight, graph, animation, node_count, inheritance, node_mask, transforms,
		interpolate, FALSE, 0.0f, 0.0f);
	return TRUE;
}

/* K animation_sample_aiming_screen (@retail 0x279e40): the pose a grid of
frames gives a yaw (negative right) and pitch (negative down) in radians.
Each row is a pitch step, the lowest first; each column a yaw step, the
rightmost first. Columns interpolate; the two rows about the pitch mix,
or one row alone near it */
boolean animation_halo2_sample_aiming_screen(
	struct animation_blend_screen_halo2 const *screen,
	struct animation_graph_halo2 *graph,
	struct animation_in_graph_halo2 animation_id,
	long node_count,
	real yaw,
	real pitch,
	real weight,
	struct animation_graph_inheritance_halo2 const *inheritance,
	unsigned long const *node_mask,
	struct animation_orientation_halo2 *transforms)
{
	struct animation_graph_halo2 *clip_graph;
	struct animation_halo2 *animation;
	struct animation_data_halo2 data;
	long right_frame_count, left_frame_count, yaw_frame_count, down_frame_count, up_frame_count;
	real yaw_per_frame, yaw_frames, yaw_frame, pitch_per_frame, pitch_frames, pitch_frame;
	real lower_row, upper_row, lower_frame, upper_frame, fraction, rows;

	animation_graph_halo2_resolve_clip(graph, animation_id, &clip_graph, &animation);
	if (!screen || !animation || !animation_graph_halo2_codec_input(&data, graph, animation_id))
		return FALSE;
	left_frame_count = screen->left_frame_count;
	right_frame_count = screen->right_frame_count;
	yaw_frame_count = right_frame_count + left_frame_count + 1;
	up_frame_count = screen->up_frame_count;
	down_frame_count = screen->down_frame_count;

	/* from straight ahead, by each direction's own spacing */
	yaw_per_frame = yaw < 0.0f ? screen->right_yaw_per_frame : screen->left_yaw_per_frame;
	yaw_frames = yaw_per_frame < ANIMATION_CODECS_HALO2_EPSILON ? 0.0f : yaw / yaw_per_frame;
	yaw_frames = animation_codecs_halo2_pin_real(yaw_frames, (real)-right_frame_count, (real)left_frame_count);
	yaw_frame = (real)right_frame_count + yaw_frames;
	pitch_per_frame = pitch < 0.0f ? screen->down_pitch_per_frame : screen->up_pitch_per_frame;
	pitch_frames = pitch_per_frame < ANIMATION_CODECS_HALO2_EPSILON ? 0.0f : pitch / pitch_per_frame;
	pitch_frames = animation_codecs_halo2_pin_real(pitch_frames, (real)-down_frame_count, (real)up_frame_count);
	pitch_frame = (real)down_frame_count + pitch_frames;

	/* the same column in the rows about the pitch */
	rows = (real)(down_frame_count + up_frame_count);
	lower_row = animation_codecs_halo2_pin_real((real)floor(pitch_frame), 0.0f, rows);
	upper_row = animation_codecs_halo2_pin_real((real)ceil(pitch_frame), 0.0f, rows);
	lower_frame = (real)yaw_frame_count * lower_row + yaw_frame;
	upper_frame = (real)yaw_frame_count * upper_row + yaw_frame;
	fraction = pitch_frame - lower_row;
	if (fraction < ANIMATION_CODECS_HALO2_EPSILON)
	{
		animation_halo2_sample_clip_nodes(&data, lower_frame, weight, graph, animation, node_count, inheritance, node_mask,
			transforms, TRUE, FALSE, 0.0f, 0.0f);
	}
	else if (upper_row - pitch_frame < ANIMATION_CODECS_HALO2_EPSILON)
	{
		animation_halo2_sample_clip_nodes(&data, upper_frame, weight, graph, animation, node_count, inheritance, node_mask,
			transforms, TRUE, FALSE, 0.0f, 0.0f);
	}
	else
	{
		animation_halo2_sample_clip_nodes(&data, lower_frame, weight, graph, animation, node_count, inheritance, node_mask,
			transforms, TRUE, TRUE, upper_frame, fraction);
	}
	return TRUE;
}

#endif
