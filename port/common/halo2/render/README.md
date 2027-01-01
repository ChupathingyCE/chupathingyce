# Halo 2 renderer pieces

This folder holds the parts of Halo 2's renderer that Halo 1 has no counterpart for: the geometry cache, the shaders (material, template and pass tags), bitmaps as the texture cache loads them, and the structure's draw. They draw through the same Direct3D 8 device Halo 1 uses (our layer over bgfx, `port/linux/src/d3d8_gl.c`). Their vertex programs are the map's own NV2A microcode, the same as on the Xbox.

This is a kind-2 area (docs/halo2-engine.md): new in Halo 2, in its own folder. It's title-gated, so everything compiles only with `--halo2` (`HALO_HALO2`). The ray traces for objects' light use `source/physics/collision_bsp_halo2.c` (K collision_bsp_trace_segment and collision_trace_line over the level and its instances). The frame, the view and the device are kind 1 and sit beside Halo 1's files: `source/render/render_halo2.c` and `source/rasterizer/rasterizer_halo2.c`.

## What's here

| File | What | Kirk files (kirklandsig/halo2-decompiled 3768648) |
|---|---|---|
| `render_definitions_halo2.h` | the Xbox-layout records: geometry blocks and sections, clusters, materials, shader/template/pass tags, vertex shader tags, bitmaps | K/include/maps/structure_geometry.h, K/include/main/globals.h, K/include/rendering/geometry_cache.h, geometry_fixups.h, render_geometry.h, geometry_materials.h, shader_pass_records.h, bitmap_sequences.h |
| `geometry_cache_halo2.c` | a section's block read from the map and linked | K/src/rendering/geometry_fixups.cpp (fixup_group_apply @0x223c70), geometry_cache_memory.cpp, geometry_cache_blocks.cpp |
| `bitmaps_halo2.c` | a bitmap's pixels read, and the device's texture header built over them | K/src/rendering/texture_cache_bitmaps.cpp, texture_creation.cpp, bitmap_layout.cpp |
| `shaders_halo2.c` | a material's pass for a stage, its fixed values and textures, and the vertex program with its streams | K/src/rendering/render_device.cpp, shader_pass_parameters.cpp, render_filters_and_visibility.cpp |
| `shader_animations_halo2.c` | the material's animated pixel colors, vertex values and render states for a pass, each curve driven by the time or by a value the drawing context reads by name (`shader_animations_halo2.h`; `shaders_halo2_input_context_set` sets the context) | K/src/rendering/shader_pass_parameters.cpp (shader_pass_apply_animations, shader_function_evaluate, shader_load_animated_pixel_colors, shader_load_animated_vertex_values, shader_apply_animated_render_states) |
| `tag_functions_halo2.c` | the tag functions: a curve's fraction, its value between its bounds, its color (with `curve_tables_halo2.inc`, the periodic and transition curves) | K/src/maps/tag_function.cpp, K/src/base/math/curve_tables.cpp |
| `vertex_layouts_halo2.inc` | the stream layout table | K/src/rendering/render_device.cpp g_vertex_stream_descriptor_table |
| `structure_render_halo2.c` | the structure's clusters drawn (those the camera's query found), then their instances, each placed by its transform with its lightmap page or baked vertex colors; in the transparent mode, the parts with a transparent stage queued at their position with their sort plane | K/src/rendering/render_queue.cpp (visible_part_draw_record, render_queue_add_visible_part), render_device.cpp (visible_entry_set_transform, visible_part_get_sort_info, transparent_plane_find), visibility_query.cpp (visibility_submit_instances) |
| `transparent_queue_halo2.c` | the transparent queue: items sorted by type, then by sort plane or farthest first (Kirk's quicksort, so ties and the planes' order come out as his), drawn after the transparent mode | K/src/rendering/render_device.cpp (transparent_queue_new_item, transparent_items_compare, transparent_queue_draw), K/src/base/array_sort.cpp (c_array_sorter::sort_2byte) |
| `visibility_halo2.c` | the camera's cluster and the clusters it sees through the portals | K/src/rendering/visibility_query.cpp, K/src/cameras/camera_observer_motion.cpp, K/src/base/math/polygon2d_geometry.cpp, polygon_clip_and_projection.cpp |
| `object_render_halo2.c` | the objects in the found clusters, each at its detail level, after the structure in each mode | K/src/rendering/visibility_query.cpp, render_lights_shadows_sky.cpp (object_choose_detail_level), render_visibility_lists.cpp, fullscreen_passes.cpp (render_context_initialize) |
| `object_lighting_halo2.c` | each object's light: rays from its center meet the level, the light baked there (lightmap page and palette, or an instance's vertex colors), the surface's color and the light's direction become its lighting record by the lighting tag | K/src/rendering/object_lighting_cache.cpp, object_surface_lighting.cpp, structures.cpp (lightmap_trace_triangle, structure_get_lightmap_triangle), K/src/maps/tag_function.cpp |
| `fog_halo2.c` | a view's fog: the clusters' fogs near the camera blended (the scenario's fog entries, or their skies along the view), the plane fog found and blended by the viewer's depth, the layers checked and the mode chosen; the background, far clip, gamma and bloom settings it gives; the fog's vertex shader rows and fog color | K/src/rendering/fog_view_state.cpp, fog_cluster_blending.cpp, scenario_fog_clusters.cpp, fog_ramp_blending.cpp, cluster_sky_fog.cpp, fog_plane_lookup.cpp, fog_state.cpp, fullscreen_passes.cpp (fog_set_shader_constants), K/src/maps/structure_cluster_portals.cpp, resource_requests.cpp |
| `fullscreen_passes_halo2.c` | the screen-quad layer (the globals' screen_filter vertex shader, the frame buffer, the quarter-size targets and the depth buffer as textures, the quad's corners and attributes), and what it draws: the fog's screen pass (the flat fog, the first layer's depth ramp) and the bloom (the 4-tap shrink past the threshold, the blur passes, the composite) | K/src/rendering/fullscreen_passes.cpp (screen_quad_draw, screen_quad_draw_textures, screen_quad_set_target_states, fog_layers_draw @0x25d50, fog_flat_begin @0x26520, fog_layers_begin @0x25e50, depth_ramp_set_pixel_shader @0x3a5c0, fog_layers_vertex @0x26710), render_filters_and_visibility.cpp (render_filter_bloom @0x214f0, render_filter_blur @0x211a0, blur_shader_set @0x20f30), render_lights_shadows_sky.cpp (screen_quad_get_vertex_attribute @0x34100), render_targets.cpp, render_device.cpp (vertex_shader_select_global_variant @0x1cbe0) |
| `render_model_halo2.c` | a render model drawn without an object (the sky) or placed by an object | K/src/rendering/render_device.cpp, render_lights_shadows_sky.cpp, K/src/objects/render_model_nodes_and_permutations.cpp |

Kirk's game code is the only source. Each file cites the functions it comes from.

## MCC's maps (cache version 13)

MCC's maps are read as MCC stores them (port/common/halo2/mcc/README.md); nothing is converted to the Xbox's. What differs for drawing, found on the 25 MCC multiplayer maps and 01b against the Xbox's twelve:

| Data | Xbox | MCC |
|---|---|---|
| a bitmap's element (bitm +0x44) | 0x74: data_locations 0x1C, block_indices 0x28, level_sizes 0x34 | 0xA8: the same fields 0x1C later (0x38, 0x44, 0x50); 0x1C holds the owner tag |
| its pixels | raw pages in the map (or shared.map, single_player_shared.map) | a textures.dat entry: chunk count, chunk sizes (negative: stored), zlib chunks of 0x40000; it inflates to exactly the tag's levels |
| its layout | swizzled, P8 bump maps and lightmaps | rows (PC layout), DXT1/3/5 blocks, a8r8g8b8 bump maps and lightmap pages (each page texel its palette's color), no swizzle flag |
| a pass (spas) | one definition (0x40), variants 0x134 with the combiner program | three definitions (0x58; the first used), variants 0x184: the Xbox's fields to 0x134 with the combiner program zeroed, then Direct3D 11 bytecode blobs (never read here) |
| render states | the Xbox device's | Direct3D 9's numbers and values |
| vertex shaders (vrtx) | NV2A microcode | Direct3D 11 bytecode (never read here) |
| geometry streams | compressed layouts (packed normals, fraction2 lightmap coordinates) | the same vertices uncompressed: real2 texcoords, 3 x real3 frames, real2 lightmap coordinates, real3 incident direction, in MCC's own layout numbers |

So on an MCC map the bitmaps and geometry are drawn as stored, and the vertex and pixel programs of a pass are ours, built from the pass's own bindings and values (see "What isn't done yet").

## Interface

`halo2_render.h` is the one header other code includes.

## How it runs

- A run draws with `HALO_H2_ENGINE=<map>` and `HALO_H2_ENGINE_FRAMES=<n>`.
- `HALO_H2_ENGINE_CAMERA=<file>` gives the camera, in the debug camera's file format.
- The default look draws the offscreen and lightmap stages' passes, with the materials' own bitmaps and programs (no lightmaps yet). `HALO_H2_ENGINE_LOOK=flat` gives each material one flat color.

## What isn't done yet

- MCC's maps (shaders_halo2.c, "MCC's maps"): the structure, its instances, objects and the sky draw through our own programs, made from each pass's bindings: the albedo by the pass's stage count, the lightmap, and the diffuse bump (lightmap * (1 + N.L - L.z), L MCC's incident direction). The instances' vertex-color variant and objects' dynamic-light variant have no bindings on MCC, so they draw with the bitmap variant's, lit by the instance's color stream or by the lighting record (ambient + primary and secondary colors by N.L in the tangent frame). A model's texture coordinates come out of the compression rows (MCC keeps the Xbox's packed -1..1 values as floats); a transparent pass places each stage by its own two rows, and the sky templates combine their layers as the Xbox's passes do (shaders_mcc_halo2_rule). The screen passes use our screen-filter program (the Xbox's: a pass-through), so the fog's layers pass draws on MCC too. MCC's bitmaps get a 64 MB texture cache (a desktop limit for MCC only; the Xbox's is Kirk's 20 MB). Not yet: the environment and self-illumination terms. The fog mode's passes aren't drawn on MCC yet (their vertex program, fog_planar, and combiner are MCC's bytecode; ours would be a per-template port of the Xbox's). On the Xbox they sample engine textures 14 and 15, the render globals' depth_lookup_bitmap (K texture_stage_bind_engine_texture), bound since S7k: that changed Lockout cam1 by 448714 pixels (mean 2.7, at most 62) and cam2 by 191326; Ascension cam3 is above its plane (0). MCC's Lockout has no specular shaders: composite_block_snow is tex_bump_detail_blend there (the Xbox's is tex_bump_detail_blend_specular_combined), so that difference is the data's. Debug: `HALO_H2_ENGINE_DEBUG_SHADER=<part of a shader's name>` logs that shader's passes (bindings, our sources, and on Xbox maps the combiner program and vertex shader); `HALO_H2_ENGINE_DEBUG` 32768 each MCC geometry's streams and the parts not drawn; `HALO_H2_ENGINE_MCC_SHOW=<stage>` one stage's texel alone.
- The lightmaps. They are palette bitmaps on stage 3.
- The passes after the lightmap stage, but the fog, water and transparent modes (drawn after the sky, in K render_view_passes' order). The sorted transparent queue (K transparent_queue_draw) isn't built yet.
- The bloom (K render_filter_bloom): its strength and threshold are worked out, but it isn't drawn. The gamma ramp is worked out, but our device has none to set (at gamma 1 the game sets none either).
- Fog: the screen pass (K fog_layers_draw) reads the depth buffer as a color texture, which our device doesn't give yet; the fog sheets; the scenario's interpolators for fog ramps.
- The textures' animations (frames, scales, offsets, rotation), the texture transforms a vertex value asks for, and the animated sampler states. Objects give their passes no context yet, so their named curves read 0; the time the curves read is the UI's clock until the frame keeps one.
- The passes after the lightmap stage.
- The passes after the lightmap stage, but the fog, water and transparent modes (drawn after the sky, in K render_view_passes' order). The transparent queue holds the structure's parts only: objects' transparent parts draw in the mode, and the queue's other items (effects, contrails, antennas, merged depth groups, first-person items) aren't made yet.
- The gamma ramp is worked out, but our device has none to set (at gamma 1 the game sets none either).
- Fog: the screen pass's lookup-bitmap path (two layers, or a ramp too steep); the fog sheets; the scenario's interpolators for fog ramps. The depth buffer as a color texture is bgfx only (xdk_d3d8.h's D3DCOMMON_PORT_DEPTH_AS_COLOR): on OpenGL, or with a single-sampled depth buffer, the layers pass isn't drawn.
- The view volumes a portal search builds (K frustum_build_from_camera), so a found cluster's parts aren't tested against them, and the machines' doors.
- Objects' light: the rays don't meet objects yet (K's lightmap-model hits, light transfer), no sky sample for flying objects, no scripted light or baked records, and an object keeps its first sample (K samples again as it moves). Their variants and baked vertex colors, and the transparent stage. Objects are drawn in the pose the node provider gives (source/objects/object_nodes_halo2.h), and their change colors are the passes' tints where the definition shows them. Only the tints and the object's index reach the passes' context so far.
- Instances: no view-volume test and no fade (an instance is drawn whole until K would fade it out fully).
- The page cache. Kirk's geometry and texture caches use the one in source/cache/page_cache_halo2.c.

## Device notes

- While the native renderer runs, rasterizer_halo2_initialize sets D3DDevice_PortScreenRowsFromViewport (xdk_d3d8.h). From then on, translated vertex programs undo the screen conversion with the viewport's own values instead of c[-38]/c[-37], which Halo 2's node matrices write over. They also keep the position where the program multiplies it by c[-86], not only at the reciprocal of w. Halo 1 never sets the flag.

## Tests

- `tools/test_halo2_render.py` checks the layout table and every Xbox map's bitmaps: each bitmap's format, where its pixels are and its size. It also checks the camera's visibility: from fixed cameras on Lockout and Ascension, the game's headless query (`HALO_H2_ENGINE_VISIBILITY_CAMERAS=<file>;<file>`) finds the same clusters as `tools/halo2_visibility_reference.py`, a separate walk of the portals in Python.
- `HALO_H2_ENGINE_VISIBILITY=0` draws every cluster, `HALO_H2_ENGINE_OBJECTS=0` no objects, `HALO_H2_ENGINE_INSTANCES=0` no instances and `HALO_H2_ENGINE_OBJECT_LIGHT=0` the objects with K's default record, `HALO_H2_ENGINE_FOG=0` no fog and `HALO_H2_ENGINE_FOG_MODE=0`, `HALO_H2_ENGINE_WATER_MODE=0` and `HALO_H2_ENGINE_TRANSPARENT=0` leave out those modes, to compare. `HALO_H2_ENGINE_DEBUG` 4096 logs each model part drawn, 8192 each object's light sample and record, 16384 the view's fog, the later modes' counts, the gamma, the bloom's settings and its screen quads. `HALO_H2_ENGINE_TRANSPARENT_QUEUE=0` draws the transparent parts in the mode, in the regular order, and 16384 also lists the first frame's queued items. `HALO_H2_ENGINE_DEBUG_PASS=<pass tag>` keeps the pass logs (4, 8 and 64) to one pass. `HALO_H2_ENGINE_FOG_PASS=0` leaves the fog's screen pass out, and `HALO_H2_ENGINE_FOG_FLAT="amount r g b"` (debug) draws the flat pass with that flat fog; `HALO_H2_ENGINE_BLOOM=0` leaves the bloom out; `HALO_H2_ENGINE_BLOOM_THRESHOLD=<t>` (debug, not Kirk's) draws it at another threshold, to see the passes at work.
- The frame itself is checked against today's Halo 2 mode from the same camera: the Ark vs Native pairs.
