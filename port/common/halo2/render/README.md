# Halo 2 renderer pieces

This folder holds the parts of Halo 2's renderer that Halo 1 has no counterpart for: the geometry cache, the shaders (material, template and pass tags), bitmaps as the texture cache loads them, and the structure's draw. They draw through the same Direct3D 8 device Halo 1 uses (our layer over bgfx, `port/linux/src/d3d8_gl.c`). Their vertex programs are the map's own NV2A microcode, the same as on the Xbox.

This is a kind-2 area (docs/halo2-engine.md): new in Halo 2, in its own folder. It's title-gated, so everything compiles only with `--halo2` (`HALO_HALO2`). The frame, the view and the device are kind 1 and sit beside Halo 1's files: `source/render/render_halo2.c` and `source/rasterizer/rasterizer_halo2.c`.

## What's here

| File | What | Kirk files (kirklandsig/halo2-decompiled 3768648) |
|---|---|---|
| `render_definitions_halo2.h` | the Xbox-layout records: geometry blocks and sections, clusters, materials, shader/template/pass tags, vertex shader tags, bitmaps | K/include/maps/structure_geometry.h, K/include/main/globals.h, K/include/rendering/geometry_cache.h, geometry_fixups.h, render_geometry.h, geometry_materials.h, shader_pass_records.h, bitmap_sequences.h |
| `geometry_cache_halo2.c` | a section's block read from the map and linked | K/src/rendering/geometry_fixups.cpp (fixup_group_apply @0x223c70), geometry_cache_memory.cpp, geometry_cache_blocks.cpp |
| `bitmaps_halo2.c` | a bitmap's pixels read, and the device's texture header built over them | K/src/rendering/texture_cache_bitmaps.cpp, texture_creation.cpp, bitmap_layout.cpp |
| `shaders_halo2.c` | a material's pass for a stage, its fixed values and textures, and the vertex program with its streams | K/src/rendering/render_device.cpp, shader_pass_parameters.cpp, render_filters_and_visibility.cpp |
| `vertex_layouts_halo2.inc` | the stream layout table | K/src/rendering/render_device.cpp g_vertex_stream_descriptor_table |
| `structure_render_halo2.c` | the structure's clusters drawn | K/src/rendering/render_queue.cpp |

Kirk's game code is the only source. Each file cites the functions it comes from.

## Interface

`halo2_render.h` is the one header other code includes.

## How it runs

- A run draws with `HALO_H2_ENGINE=<map>` and `HALO_H2_ENGINE_FRAMES=<n>`.
- `HALO_H2_ENGINE_CAMERA=<file>` gives the camera, in the debug camera's file format.
- The default look gives each material one flat color. `HALO_H2_ENGINE_LOOK=passes` draws the lightmap stage's passes with their own bitmaps and programs, after a depth pass. Until the offscreen stage is drawn, most walls are black.

## What isn't done yet

- The lightmaps. They are palette bitmaps on stage 3.
- The passes after the lightmap stage.
- Visibility (portals).
- Sky, objects and transparents.
- The page cache. Kirk's geometry and texture caches use the one in source/cache/page_cache_halo2.c.

## Tests

- `tools/test_halo2_render.py` checks the layout table and every Xbox map's bitmaps: each bitmap's format, where its pixels are and its size.
- The frame itself is checked against today's Halo 2 mode from the same camera: the Ark vs Native pairs.
