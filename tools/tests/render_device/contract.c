/*
CONTRACT.C

render_device.h's layouts, the same on every target a backend is built for
(tools/test_render_device.py builds this for several): a record or key a
backend writes on one is read alike on another, a list of pipeline keys
names the same fields everywhere, and nothing in them is a pointer.
*/

#include <stddef.h>
#include "rasterizer/render_device.h"

#ifdef RD_STUB_FUNCTIONS
#include "stub_backend.h"
#endif

#define RD_SIZE(type, bytes) _Static_assert(sizeof(type) == (bytes), #type "'s size")
#define RD_AT(type, field, at) _Static_assert(offsetof(type, field) == (at), #type "." #field "'s place")

RD_SIZE(rd_buffer, 4);
RD_SIZE(rd_texture, 4);
RD_SIZE(rd_target, 4);
RD_SIZE(rd_program, 4);
RD_SIZE(rd_pipeline, 4);
RD_SIZE(rd_layout, 4);

RD_SIZE(struct rd_vertex_element, 8);
RD_AT(struct rd_vertex_element, offset, 4);
RD_AT(struct rd_vertex_element, stride, 6);
RD_SIZE(struct rd_stream, 8);

RD_SIZE(struct rd_pipeline_key, 36);
RD_AT(struct rd_pipeline_key, layout, 4);
RD_AT(struct rd_pipeline_key, primitive, 8);
RD_AT(struct rd_pipeline_key, blend_source, 12);
RD_AT(struct rd_pipeline_key, alpha_source, 16);
RD_AT(struct rd_pipeline_key, depth_compare, 20);
RD_AT(struct rd_pipeline_key, stencil_operations, 24);
RD_AT(struct rd_pipeline_key, color_format, 32);

RD_SIZE(struct rd_sampler, 20);
RD_AT(struct rd_sampler, border, 12);
RD_AT(struct rd_sampler, lod_bias, 16);

RD_SIZE(struct rd_draw_record, 336);
RD_AT(struct rd_draw_record, depth_bias, 36);
RD_AT(struct rd_draw_record, streams, 44);
RD_AT(struct rd_draw_record, samplers, 172);
RD_AT(struct rd_draw_record, stream_count, 332);

/* (every enumeration fits the byte a key or record keeps it in) */
_Static_assert(NUMBER_OF_RD_FORMATS <= 256 && NUMBER_OF_RD_BLENDS <= 256 && NUMBER_OF_RD_PRIMITIVES <= 256 &&
	NUMBER_OF_RD_VERTEX_FORMATS <= 256, "an enumeration past a byte");

/* every call, so that a backend header missing one fails here */
void rd_contract_calls(void);
void rd_contract_calls(void)
{
	struct rd_pipeline_key key;
	struct rd_sampler sampler = { { 0 } };
	struct rd_stream stream = { { 0 }, 0 };
	struct rd_ring_space space;
	struct rd_vertex_element element = { 0 };
	rd_buffer buffer = { 0 };
	rd_target target = { 0 };
	uint16_t viewport[4] = { 0, 0, 640, 480 };
	uint32_t offset, samples;
	float vector[4] = { 0 };

	rd_pipeline_key_clear(&key);
	rd_frame_begin();
	(void)rd_frame_alloc(16, &offset);
	buffer = rd_buffer_make(_rd_buffer_ring, _rd_buffer_vertices, 64, NULL);
	(void)rd_ring_write(buffer, 16, &space);
	(void)rd_layout_make(&element, 1);
	rd_texture_level(rd_texture_make(_rd_texture_2d, _rd_format_dxt1, 4, 4, 1, 1), 0, 0, NULL, 0);
	target = rd_target_make(_rd_format_argb8, 640, 480, 1);
	(void)rd_target_texture(target);
	rd_pass_begin(target, target, viewport, 1, 0, 1.0f, 0);
	rd_set_program(key.program);
	rd_set_layout(key.layout);
	rd_set_blend(1, _rd_blend_source_alpha, _rd_blend_inverse_source_alpha, _rd_blend_add);
	rd_set_alpha_blend(_rd_blend_one, _rd_blend_zero, _rd_blend_add);
	rd_set_blend_constant(0);
	rd_set_color_write(RD_WRITE_ALL);
	rd_set_depth(1, 1, _rd_compare_less_equal);
	rd_set_depth_bias(0.0f, 0.0f);
	rd_set_stencil(0, _rd_compare_always, 0, 0xff, 0xff, _rd_stencil_keep, _rd_stencil_keep, _rd_stencil_keep);
	rd_set_cull(_rd_cull_none);
	rd_set_sampler(0, &sampler);
	rd_set_constants(0, vector, 1);
	rd_set_streams(&stream, 1);
	rd_set_indices(buffer, 0);
	rd_draw(_rd_primitive_triangles, 0, 3);
	rd_draw_indexed(_rd_primitive_triangle_strip, 0, 4, 0);
	rd_pipeline_prepare(&key);
	rd_query_begin(0);
	rd_query_end(0);
	(void)rd_query_result(0, &samples);
	rd_pass_end();
	rd_buffer_free(buffer);
	rd_target_free(target);
	rd_texture_free(sampler.texture);
	rd_frame_end(target);
}
