/*
CONTRACT.C

render_device.h's contract, the same on every target a backend is built for
(tools/test_render_device.py builds this for several):

- the layouts: a record or key a backend writes on one is read alike on
  another, and a list of pipeline keys names the same fields everywhere;
- the values of every list and constant: a backend's tables stay right, and
  a value moved is a major version (RD_INTERFACE_MAJOR);
- every call, so that a backend missing one, or defining one in another
  form, fails here (the test checks that every declared call is used).

The descriptions that hold pointers (rd_texture_source, rd_program_source,
rd_ring_space) differ in size between 32- and 64-bit targets: never
recorded, only their fields before the pointers are pinned.
*/

#include <stddef.h>
#include "rasterizer/render_device.h"

#ifdef RD_STUB_FUNCTIONS
#include "stub_backend.h"
#endif

#define RD_CHECK(condition, what) _Static_assert(condition, what)
#define RD_LAYOUT_SIZE(type, bytes) RD_CHECK(sizeof(type) == (bytes), #type "'s size")
#define RD_AT(type, field, at) RD_CHECK(offsetof(type, field) == (at), #type "." #field "'s place")
#define RD_VALUE(name, value) RD_CHECK((name) == (value), #name "'s value")

/* ---------- versions */

RD_CHECK(RD_INTERFACE_MAJOR == 1, "the major version this contract is for");
RD_CHECK(RD_INTERFACE_MINOR == 0, "the minor version this contract is for");

/* ---------- layouts */

RD_LAYOUT_SIZE(rd_buffer, 4);
RD_LAYOUT_SIZE(rd_texture, 4);
RD_LAYOUT_SIZE(rd_target, 4);
RD_LAYOUT_SIZE(rd_program, 4);
RD_LAYOUT_SIZE(rd_pipeline, 4);
RD_LAYOUT_SIZE(rd_layout, 4);

RD_LAYOUT_SIZE(struct rd_capabilities, 28);
RD_AT(struct rd_capabilities, frame_memory, 24);

RD_LAYOUT_SIZE(struct rd_vertex_element, 8);
RD_AT(struct rd_vertex_element, offset, 4);
RD_LAYOUT_SIZE(struct rd_stream, 12);
RD_AT(struct rd_stream, stride, 8);
RD_AT(struct rd_stream, byte_order, 10);

RD_AT(struct rd_texture_source, format, 4);
RD_AT(struct rd_texture_source, pitch, 32);
RD_LAYOUT_SIZE(struct rd_target_description, 24);
RD_LAYOUT_SIZE(struct rd_pass_description, 48);
RD_AT(struct rd_pass_description, depth, 20);
RD_AT(struct rd_pass_description, color_load, 24);
RD_AT(struct rd_pass_description, depth_load, 32);
RD_AT(struct rd_pass_description, clear_color, 36);
RD_AT(struct rd_program_source, vertex_words, sizeof(void *) == 8 ? 8 : 4);

RD_LAYOUT_SIZE(struct rd_pipeline_key, 40);
RD_AT(struct rd_pipeline_key, layout, 4);
RD_AT(struct rd_pipeline_key, primitive, 8);
RD_AT(struct rd_pipeline_key, blend_source, 12);
RD_AT(struct rd_pipeline_key, line_width, 15);
RD_AT(struct rd_pipeline_key, alpha_source, 16);
RD_AT(struct rd_pipeline_key, front_face, 19);
RD_AT(struct rd_pipeline_key, depth_compare, 20);
RD_AT(struct rd_pipeline_key, stencil_operations, 24);
RD_AT(struct rd_pipeline_key, back_stencil_compare, 30);
RD_AT(struct rd_pipeline_key, color_format, 32);
RD_AT(struct rd_pipeline_key, depth_format, 36);
RD_AT(struct rd_pipeline_key, color_count, 38);

RD_LAYOUT_SIZE(struct rd_sampler, 24);
RD_AT(struct rd_sampler, border, 12);
RD_AT(struct rd_sampler, top_level, 20);
RD_LAYOUT_SIZE(struct rd_texture_stage, 44);

RD_LAYOUT_SIZE(struct rd_draw_record, 252);
RD_AT(struct rd_draw_record, indices, 4);
RD_AT(struct rd_draw_record, first_vertex_constant, 36);
RD_AT(struct rd_draw_record, stencil_reference, 48);
RD_AT(struct rd_draw_record, depth_bias, 68);
RD_AT(struct rd_draw_record, viewport, 76);
RD_AT(struct rd_draw_record, depth_range, 92);
RD_AT(struct rd_draw_record, pass, 100);
RD_AT(struct rd_draw_record, query_slot, 102);
RD_AT(struct rd_draw_record, stream_count, 104);
RD_AT(struct rd_draw_record, streams, 108);
RD_AT(struct rd_draw_record, samplers, 156);

/* ---------- values (every list's, and the constants') */

RD_VALUE(_rd_capability_two_sided_stencil_bit, 1 << 0);
RD_VALUE(_rd_capability_target_read_bit, 1 << 1);
RD_VALUE(_rd_capability_wide_targets_bit, 1 << 2);
RD_VALUE(_rd_capability_timers_bit, 1 << 3);
RD_VALUE(_rd_capability_compute_bit, 1 << 4);
RD_VALUE(_rd_capability_bc7_bit, 1 << 5);
RD_VALUE(_rd_buffer_static, 0);
RD_VALUE(_rd_buffer_ring, 1);
RD_VALUE(NUMBER_OF_RD_BUFFER_KINDS, 2);
RD_VALUE(_rd_buffer_vertices, 0);
RD_VALUE(_rd_buffer_indices16, 1);
RD_VALUE(NUMBER_OF_RD_BUFFER_USES, 2);
RD_VALUE(_rd_vertex_none, 0);
RD_VALUE(_rd_vertex_float1, 1);
RD_VALUE(_rd_vertex_float2, 2);
RD_VALUE(_rd_vertex_float3, 3);
RD_VALUE(_rd_vertex_float4, 4);
RD_VALUE(_rd_vertex_color, 5);
RD_VALUE(_rd_vertex_short2, 6);
RD_VALUE(_rd_vertex_short4, 7);
RD_VALUE(_rd_vertex_short2n, 8);
RD_VALUE(_rd_vertex_short4n, 9);
RD_VALUE(_rd_vertex_ubyte4n, 10);
RD_VALUE(_rd_vertex_normpacked3, 11);
RD_VALUE(NUMBER_OF_RD_VERTEX_FORMATS, 12);
RD_VALUE(_rd_texture_2d, 0);
RD_VALUE(_rd_texture_cube, 1);
RD_VALUE(_rd_texture_volume, 2);
RD_VALUE(NUMBER_OF_RD_TEXTURE_KINDS, 3);
RD_VALUE(_rd_texture_swizzled_bit, 1 << 0);
RD_VALUE(_rd_texture_linear_bit, 1 << 1);
RD_VALUE(_rd_texture_pc_layout_bit, 1 << 2);
RD_VALUE(_rd_texture_little_endian_bit, 1 << 3);
RD_VALUE(_rd_texture_pc_multipurpose_bit, 1 << 4);
RD_VALUE(_rd_texture_pc_meter_bit, 1 << 5);
RD_VALUE(_rd_texture_format_bc7, 18);
RD_VALUE(NUMBER_OF_RD_TEXTURE_FORMATS, 19);
RD_VALUE(_rd_target_none, 0);
RD_VALUE(_rd_target_argb8, 1);
RD_VALUE(_rd_target_rgba16f, 2);
RD_VALUE(_rd_target_depth24_stencil8, 3);
RD_VALUE(NUMBER_OF_RD_TARGET_FORMATS, 4);
RD_VALUE(_rd_target_readable_bit, 1 << 0);
RD_VALUE(_rd_target_shown_bit, 1 << 1);
RD_VALUE(_rd_load_keep, 0);
RD_VALUE(_rd_load_clear, 1);
RD_VALUE(_rd_load_any, 2);
RD_VALUE(_rd_store_keep, 0);
RD_VALUE(_rd_store_discard, 1);
RD_VALUE(_rd_output_sdr, 0);
RD_VALUE(_rd_output_hdr10, 1);
RD_VALUE(_rd_output_scrgb, 2);
RD_VALUE(_rd_compare_never, 0x200);
RD_VALUE(_rd_compare_less, 0x201);
RD_VALUE(_rd_compare_equal, 0x202);
RD_VALUE(_rd_compare_less_equal, 0x203);
RD_VALUE(_rd_compare_greater, 0x204);
RD_VALUE(_rd_compare_not_equal, 0x205);
RD_VALUE(_rd_compare_greater_equal, 0x206);
RD_VALUE(_rd_compare_always, 0x207);
RD_VALUE(_rd_blend_zero, 0);
RD_VALUE(_rd_blend_one, 1);
RD_VALUE(_rd_blend_source_color, 0x300);
RD_VALUE(_rd_blend_inverse_source_color, 0x301);
RD_VALUE(_rd_blend_source_alpha, 0x302);
RD_VALUE(_rd_blend_inverse_source_alpha, 0x303);
RD_VALUE(_rd_blend_destination_alpha, 0x304);
RD_VALUE(_rd_blend_inverse_destination_alpha, 0x305);
RD_VALUE(_rd_blend_destination_color, 0x306);
RD_VALUE(_rd_blend_inverse_destination_color, 0x307);
RD_VALUE(_rd_blend_source_alpha_saturate, 0x308);
RD_VALUE(_rd_blend_constant_color, 0x8001);
RD_VALUE(_rd_blend_inverse_constant_color, 0x8002);
RD_VALUE(_rd_blend_constant_alpha, 0x8003);
RD_VALUE(_rd_blend_inverse_constant_alpha, 0x8004);
RD_VALUE(_rd_blend_add, 0x8006);
RD_VALUE(_rd_blend_minimum, 0x8007);
RD_VALUE(_rd_blend_maximum, 0x8008);
RD_VALUE(_rd_blend_subtract, 0x800a);
RD_VALUE(_rd_blend_reverse_subtract, 0x800b);
RD_VALUE(_rd_stencil_zero, 0);
RD_VALUE(_rd_stencil_invert, 0x150a);
RD_VALUE(_rd_stencil_keep, 0x1e00);
RD_VALUE(_rd_stencil_replace, 0x1e01);
RD_VALUE(_rd_stencil_increment_saturate, 0x1e02);
RD_VALUE(_rd_stencil_decrement_saturate, 0x1e03);
RD_VALUE(_rd_stencil_increment, 0x8507);
RD_VALUE(_rd_stencil_decrement, 0x8508);
RD_VALUE(_rd_cull_none, 0);
RD_VALUE(_rd_cull_clockwise, 0x900);
RD_VALUE(_rd_cull_counterclockwise, 0x901);
RD_VALUE(_rd_fill_point, 0x1b00);
RD_VALUE(_rd_fill_wireframe, 0x1b01);
RD_VALUE(_rd_fill_solid, 0x1b02);
RD_VALUE(_rd_primitive_points, 1);
RD_VALUE(_rd_primitive_lines, 2);
RD_VALUE(_rd_primitive_line_strip, 4);
RD_VALUE(_rd_primitive_triangles, 5);
RD_VALUE(_rd_primitive_triangle_strip, 6);
RD_VALUE(_rd_primitive_triangle_fan, 7);
RD_VALUE(_rd_primitive_quads, 8);
RD_VALUE(_rd_pipeline_blend_bit, 1 << 0);
RD_VALUE(_rd_pipeline_depth_test_bit, 1 << 1);
RD_VALUE(_rd_pipeline_depth_write_bit, 1 << 2);
RD_VALUE(_rd_pipeline_stencil_bit, 1 << 3);
RD_VALUE(_rd_pipeline_two_sided_stencil_bit, 1 << 4);
RD_VALUE(_rd_pipeline_wireframe_bit, 1 << 5);
RD_VALUE(_rd_pipeline_alpha_to_coverage_bit, 1 << 6);
RD_VALUE(_rd_pipeline_depth_bias_bit, 1 << 7);
RD_VALUE(_rd_post_view_done, 0);
RD_VALUE(_rd_post_frame_done, 1);
RD_VALUE(NUMBER_OF_RD_POSTS, 2);

RD_VALUE(RD_INTERFACE_MAJOR, 1);
RD_VALUE(RD_INTERFACE_MINOR, 0);
RD_VALUE(RD_FRAMES_IN_FLIGHT, 2);
RD_VALUE(RD_LITTLE_ENDIAN, 1);
RD_VALUE(RD_FRAME_MEMORY, 0xffffffffu);
RD_VALUE(RD_VERTEX_STREAMS, 16);
RD_VALUE(RD_VERTEX_REGISTERS, 16);
RD_VALUE(RD_COLOR_TARGETS, 4);
RD_VALUE(RD_WRITE_ALL, 0xf);
RD_VALUE(RD_TEXTURE_STAGES, 4);
RD_VALUE(RD_RECORD_STREAMS, 4);

/* (each code fits the byte a key keeps it in, and the setters' values give
the codes the key's comments promise) */
RD_CHECK(NUMBER_OF_RD_TARGET_FORMATS <= 256 && NUMBER_OF_RD_VERTEX_FORMATS <= 256, "a list past a byte");

/* ---------- every call */

void rd_contract_calls(void);
void rd_contract_calls(void)
{
	struct rd_capabilities capabilities = { RD_SIZE(struct rd_capabilities) };
	struct rd_pipeline_key key;
	struct rd_sampler sampler = { { 0 } };
	struct rd_texture_stage texture_stage = { 0 };
	struct rd_stream stream = { { RD_FRAME_MEMORY }, 0, 32, RD_LITTLE_ENDIAN, 0 };
	struct rd_ring_space space;
	struct rd_vertex_element element = { 0, 0, _rd_vertex_float3, 0, 0, 0 };
	struct rd_texture_source texture_source = { RD_SIZE(struct rd_texture_source) };
	struct rd_target_description target_description = { RD_SIZE(struct rd_target_description), _rd_target_argb8,
		640, 480, 1, 0 };
	struct rd_pass_description pass = { RD_SIZE(struct rd_pass_description) };
	struct rd_program_source program_source = { RD_SIZE(struct rd_program_source) };
	rd_buffer buffer;
	rd_target target;
	rd_texture texture;
	rd_program program;
	uint16_t rectangle[4] = { 0, 0, 640, 480 }, at[2] = { 0, 0 };
	uint32_t offset, samples, microseconds, pixels[4];
	float vector[4] = { 0 };

	rd_capabilities_get(&capabilities);
	rd_pipeline_key_clear(&key);
	key.blend_source = rd_blend_code(_rd_blend_source_alpha);
	key.blend_operation = rd_blend_operation_code(_rd_blend_add);
	key.depth_compare = rd_compare_code(_rd_compare_less_equal);
	key.stencil_operations[0] = rd_stencil_code(_rd_stencil_keep);
	key.cull = rd_cull_code(_rd_cull_clockwise);
	key.primitive = rd_primitive_code(_rd_primitive_triangles);
	rd_frame_begin();
	(void)rd_frame_alloc(16, &offset);
	buffer = rd_buffer_make(_rd_buffer_ring, _rd_buffer_vertices, 64, NULL);
	rd_buffer_update(buffer, 0, 0, NULL);
	(void)rd_ring_write(buffer, 16, &space);
	(void)rd_layout_make(&element, 1);
	texture_source.format = 14;
	texture_source.layout = _rd_texture_swizzled_bit | _rd_texture_little_endian_bit;
	texture = rd_texture_register(&texture_source);
	rd_texture_written(texture, 0, 0, 0);
	target = rd_target_make(&target_description);
	(void)rd_target_texture(target);
	rd_target_resolve(target, rectangle);
	rd_target_copy(target, target, rectangle, at);
	rd_target_read(target, rectangle, 0);
	(void)rd_target_read_result(0, pixels, sizeof(pixels));
	program = rd_program_make(&program_source);
	pass.color[0] = target;
	pass.color_load[0] = _rd_load_clear;
	pass.depth_store = _rd_store_discard;
	rd_pass_begin(&pass);
	rd_clear(1, rectangle, 1, 0, 1.0f, 0);
	rd_set_viewport(0, 0, 640, 480, 0.0f, 1.0f);
	rd_set_scissor(0, rectangle);
	rd_set_program(program);
	rd_set_layout(key.layout);
	rd_set_blend(1, _rd_blend_source_alpha, _rd_blend_inverse_source_alpha, _rd_blend_add);
	rd_set_alpha_blend(_rd_blend_one, _rd_blend_zero, _rd_blend_add);
	rd_set_color_write(RD_WRITE_ALL);
	rd_set_depth(1, 1, _rd_compare_less_equal);
	rd_set_depth_bias(0);
	rd_set_stencil(0, _rd_compare_always, 0xff, 0xff, _rd_stencil_keep, _rd_stencil_keep, _rd_stencil_keep);
	rd_set_back_stencil(0, _rd_compare_always, _rd_stencil_keep, _rd_stencil_keep, _rd_stencil_keep);
	rd_set_cull(_rd_cull_none, _rd_cull_counterclockwise);
	rd_set_fill(_rd_fill_solid);
	rd_set_line_width(1.0f);
	rd_set_alpha_to_coverage(0);
	rd_set_stencil_reference(0);
	rd_set_blend_constant(0);
	rd_set_depth_bias_amounts(0.0f, 0.0f);
	rd_set_alpha_test(1, _rd_compare_greater, 0x7f);
	rd_set_fog(0, 0);
	rd_set_texture_factor(0);
	rd_set_pixel_constants(0, 0, 0);
	rd_set_final_constants(0, 0);
	rd_set_pixel_modes(0, 0, 0);
	sampler.texture = texture;
	rd_set_sampler(0, &sampler);
	rd_set_texture_stage(0, &texture_stage);
	rd_set_constants(-96, vector, 1);
	rd_set_streams(&stream, 1);
	rd_set_indices(buffer, 0, RD_LITTLE_ENDIAN);
	rd_marker_push("contract");
	rd_query_begin(0);
	rd_timer_begin(0);
	rd_draw(_rd_primitive_triangles, 0, 3);
	rd_draw_indexed(_rd_primitive_triangle_strip, 0, 4, 0);
	rd_timer_end(0);
	rd_query_end(0);
	rd_marker_pop();
	(void)rd_query_result(0, &samples);
	(void)rd_timer_result(0, &microseconds);
	rd_post(_rd_post_view_done, target);
	rd_pipeline_prepare(&key);
	rd_pass_end();
	rd_frame_end(target, _rd_output_sdr);
	rd_program_free(program);
	rd_buffer_free(buffer);
	rd_texture_free(texture);
	rd_target_free(target);
}
