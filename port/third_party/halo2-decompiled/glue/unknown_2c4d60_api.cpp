/* unknown_2c4d60_api.cpp: Project Ark's glue (not upstream code): upstream's
   src/unknown_2c4d60.cpp in one unit with the API wrapper of the animation
   codecs' channel decoders (h2d_api.h, M2). The decoders are upstream's
   (src/animation_channel_decoders.cpp, src/animation_keyframe_decoders.cpp and
   this unit); which decoder samples which codec's channel is upstream's codec
   table (src/unknown_279d80.cpp's g_47fb18, not vendored: that unit is the
   samplers'), its decoder columns written out here. The caller gives a codec
   block (the first byte its codec, as an animation's static or animated data)
   and the channel's place among the nodes its flags name, as the samplers'
   g_5044b4 / g_5044b8 / g_5044bc count them; the decoder runs on the
   sampling state (g_sampling_settings) set as the samplers set it. */

#include "unknown_2c4d60.cpp"
#include "h2d_glue.h"

void animation_codec_static_rotation_sample();
void animation_codec_static_translation_sample();
void animation_codec_static_scale_sample();
void animation_codec_blend_screen_rotation_interpolate();
void animation_codec_blend_screen_translation_interpolate();
void animation_codec_scale_interpolate();
void animation_codec_blend_screen_rotation_sample();
void animation_codec_translation_sample();
void animation_codec_quantized_rotation_interpolate();
void animation_codec_quantized_translation_interpolate();
void animation_codec_quantized_rotation_sample();
void animation_codec_byte_keyframe_rotation_interpolate();
void animation_codec_byte_keyframe_translation_interpolate();
void animation_codec_byte_keyframe_scale_interpolate();
void animation_codec_byte_keyframe_rotation_sample();
void animation_codec_byte_keyframe_translation_sample();
void animation_codec_byte_keyframe_scale_sample();
void animation_codec_word_keyframe_rotation_interpolate();
void animation_codec_word_keyframe_translation_interpolate();
void animation_codec_word_keyframe_scale_interpolate();
void animation_codec_word_keyframe_rotation_sample();
void animation_codec_word_keyframe_translation_sample();
void animation_codec_word_keyframe_scale_sample();

/* g_47fb18's decoder columns: [codec][sampler set: 0 a frame, 1 between two][channel] */
static void (*const h2d_codec_decoders[9][2][3])() =
{
	/* _no_compression_codec */
	{ { NULL, NULL, NULL }, { NULL, NULL, NULL } },
	/* _uncompressed_static_data_codec */
	{ { animation_codec_static_rotation_sample, animation_codec_static_translation_sample, animation_codec_static_scale_sample },
	  { animation_codec_static_rotation_sample, animation_codec_static_translation_sample, animation_codec_static_scale_sample } },
	/* _uncompressed_animated_data_codec */
	{ { function_2c4d60, function_2c4da0, function_2c4de0 }, { function_2c4d60, function_2c4da0, function_2c4de0 } },
	/* _8byte_quantized_rotation_only_codec */
	{ { animation_codec_quantized_rotation_sample, animation_codec_translation_sample, function_2c4de0 },
	  { animation_codec_quantized_rotation_interpolate, animation_codec_quantized_translation_interpolate, animation_codec_scale_interpolate } },
	/* byte_keyframe_lightly_quantized */
	{ { animation_codec_byte_keyframe_rotation_sample, animation_codec_byte_keyframe_translation_sample, animation_codec_byte_keyframe_scale_sample },
	  { animation_codec_byte_keyframe_rotation_interpolate, animation_codec_byte_keyframe_translation_interpolate, animation_codec_byte_keyframe_scale_interpolate } },
	/* word_keyframe_lightly_quantized */
	{ { animation_codec_word_keyframe_rotation_sample, animation_codec_word_keyframe_translation_sample, animation_codec_word_keyframe_scale_sample },
	  { animation_codec_word_keyframe_rotation_interpolate, animation_codec_word_keyframe_translation_interpolate, animation_codec_word_keyframe_scale_interpolate } },
	/* reverse_byte_keyframe_lightly_quantized */
	{ { animation_codec_byte_keyframe_rotation_sample, animation_codec_byte_keyframe_translation_sample, animation_codec_byte_keyframe_scale_sample },
	  { animation_codec_byte_keyframe_rotation_interpolate, animation_codec_byte_keyframe_translation_interpolate, animation_codec_byte_keyframe_scale_interpolate } },
	/* reverse_word_keyframe_lightly_quantized */
	{ { animation_codec_word_keyframe_rotation_sample, animation_codec_word_keyframe_translation_sample, animation_codec_word_keyframe_scale_sample },
	  { animation_codec_word_keyframe_rotation_interpolate, animation_codec_word_keyframe_translation_interpolate, animation_codec_word_keyframe_scale_interpolate } },
	/* _blend_screen_codec */
	{ { animation_codec_blend_screen_rotation_sample, animation_codec_translation_sample, function_2c4de0 },
	  { animation_codec_blend_screen_rotation_interpolate, animation_codec_blend_screen_translation_interpolate, animation_codec_scale_interpolate } },
};

/* 0x28c470..0x28d840, 0x2c4d60..0x2c4de0: one channel (0 rotation, 1
   translation, 2 scale) of the index-th node of that channel's flags, at frame
   (between frame and next_frame by fraction with interpolate), out: a
   rotation's i j k w, a translation's i j k, a scale's value */
extern "C" int h2d_animation_channel_sample(unsigned char const *codec_data, int interpolate, long frame, long next_frame,
	float fraction, long index, int channel, float out[4])
{
	static __declspec(align(16)) s_animation_output output;
	void (*decoder)();

	out[0] = out[1] = out[2] = out[3] = 0.0f;
	if (!codec_data || codec_data[0] >= 9 || channel < 0 || channel > 2)
		return H2D_NONE;
	decoder = h2d_codec_decoders[codec_data[0]][interpolate ? 1 : 0][channel];
	if (!decoder)
		return H2D_NONE;
	memset(&output, 0, sizeof(output));
	g_sampling_settings.field_30 = (s_animation_data *)codec_data;
	g_sampling_settings.frame_index = frame;
	g_sampling_settings.next_frame_index = next_frame;
	g_sampling_settings.frame_fraction = fraction;
	g_5044b4 = g_5044b8 = g_5044bc = index;
	g_5044c0 = &output;
	/* (not inside H2D_CALL: the decoders call nothing and read only the
	sampling state set here, so they need no tag window - the level's graphs
	are made before it opens) */
	decoder();
	if (channel == 0)
	{
		out[0] = output.rotation.i, out[1] = output.rotation.j, out[2] = output.rotation.k, out[3] = output.rotation.w;
	}
	else if (channel == 1)
	{
		out[0] = output.vector.i, out[1] = output.vector.j, out[2] = output.vector.k;
	}
	else
	{
		out[0] = output.scale;
	}
	return H2D_OK;
}
