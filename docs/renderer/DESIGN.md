# A native renderer interface

This is the plan for the renderer's second stage: the game's rasterizer
(`source/rasterizer/xbox/`) talks to a small interface of our own instead of
the Xbox's Direct3D 8. On the desktop and Android, bgfx is behind it. Each
console gets its own backend later, through the same interface.

Status: design. Nothing here changes how the game looks.

## Why

Today every draw goes through an imitation of the Xbox's Direct3D 8
(`port/linux/src/d3d8_gl.c`, 8,300 lines, with `d3d8_bgfx.inl`, 8,400 more,
included at its end). The game writes render states one at a time, and the
layer reads the whole device back at each draw, guesses what changed, and
guesses how long each piece of data lives. Most of the bgfx problems we see
come from those guesses, not from bgfx:

- Vertex data has no lifetime. The layer keys a cache on the draw's
  addresses, so the moving geometry the game writes into its ring buffers
  makes a new GPU buffer per draw, thousands a second, up to bgfx's handle
  limit (#2322, likely part of #1367).
- Pipeline state is rebuilt per draw from the device's state, so every new
  combination costs a Vulkan or Metal pipeline in the middle of play (483 on
  one b30 run on an RX 9070 XT, 8.3 s in all).
- Every vertex is staged as sixteen float4s, 256 bytes, whatever the game
  laid out. This costs memory and CPU time, and it can't go near a console.
- The Xbox's memory has to be watched page by page for writes, so the layer
  can tell when to upload again.

The game itself knows all of this when it draws. The interface lets it say so.

## What stays fixed

- The default is the best look we can give. HDR, high-resolution targets,
  real anti-aliasing, better filtering and lighting, and room for
  higher-resolution assets are part of the design, not added on later. Making
  things that are already on screen look better can be on by default. New
  things on screen (effects that were never there) go behind a toggle.
- The retail look stays one setting away, and it is exact. Xbox content (the
  original Xbox maps, Stubbs, Halo CE+ Xbox) in the retail look draws as
  retail. The draw-hash gate and picture checks run in that look and prove
  it. Nothing imitates the Xbox's API or hardware to get there. The renderer
  is platform code, not content.
- Per-content looks are material choices. Custom Edition maps draw the way
  Halo PC draws them, and MCC content the way MCC does. Each is a shader or
  material variant chosen by the content's profile. None of them is an
  emulation layer.
- The simulation. The determinism replay (#554, `tools/test_determinism.py`)
  stays identical at every step. The renderer never feeds back into it.
- The original Xbox keeps the real Direct3D 8 on the NV2A, at zero cost (see
  "Backends").
- No new OpenGL features. Today's OpenGL path stays frozen as a fallback
  until bgfx's own OpenGL backend covers the older GPUs (#1803).

## The interface

One header, `source/rasterizer/render_device.h`, prefix `rd_`. It is C,
plain types only, no pointers into a backend's memory, and no host-pointer
sizes in anything that could cross a guest and host line (the Switch's
records), so handles are 32-bit numbers.

### Objects and lifetimes

| Object | Lifetime | Made | Notes |
| --- | --- | --- | --- |
| `rd_buffer` static | until freed | at map load (BSP, models, the game's own buffers) | uploaded once. The CPU copy may go once it is on the GPU |
| `rd_buffer` ring | the session | at start (the game's dynamic vertex and index buffers) | `rd_ring_write(ring, bytes)` gives space valid until the frame two on. Never cached, never watched |
| frame memory | one frame | `rd_frame_alloc(bytes)` | immediate-mode draws, generated indices, one-off quads |
| `rd_texture` | until freed | at load or on demand | texels as the content has them (DXT, linear ARGB), unswizzled above the line. A per-texture byte order |
| `rd_target` | until freed | by size and format | color (RGBA8, RGBA16F) or depth. Resolve and copy are explicit |
| `rd_program` | the session | from a shader key | see "Shaders and materials" |
| `rd_pipeline` | the session | from a pipeline key, ahead of time | see below |

Vertex formats are the game's own (float2-4, D3DCOLOR, short2/4 with and
without normalization, ubyte4n, the 11:11:10 normal), with a stride and a byte
order per stream: map data is little-endian as the cache file has it, and
data the CPU writes is in the processor's order. So the 360 and Wii U read
map data in place and nobody stages 256-byte vertices.

### State and pipelines

The game sets state with setters at the granularity it already uses, and a
draw draws with all of it. The setters exist so the original Xbox costs
nothing: there each one is the Direct3D 8 call it stands for, so the game
keeps setting state exactly as it does today (see `render_device.h` for the
full list):

    rd_set_blend(enabled, source, destination, operation); rd_set_alpha_blend(...);
    rd_set_depth(test, write, compare); rd_set_depth_bias(constant, slope);
    rd_set_stencil(...); rd_set_cull(cull); rd_set_color_write(channels);
    rd_set_program(program); rd_set_layout(layout); rd_set_sampler(stage, &sampler);
    rd_set_constants(first, vectors, count);
    rd_set_streams(streams, count); rd_set_indices(buffer, offset);
    rd_draw(primitive, first, count); rd_draw_indexed(primitive, first_index, count, base_vertex);

On a modern backend the setters only write a small state block with dirty
bits. At a draw, the block's pipeline part becomes an `rd_pipeline_key`: a
packed, fixed-size struct (blend, depth, stencil, cull, color mask,
primitive, vertex layout id, program id, target formats, samples; the
stencil reference, blend constant and depth bias go with each draw instead),
hashed once when it changes and looked up in the backend's table.
The same key type is used by every backend that builds pipelines (bgfx, and
later Xenos, GX2 and deko3d), so the shipped warm-up lists have one format:
for each map family (stock Xbox, Custom Edition, MCC, SPV3), the keys seen
in play, built at load under the loading screen. A key missing from the list
is built when it is first needed, logged, and added to the player's own
cache.

On the original Xbox the setters inline to the Direct3D 8 calls the game
makes today (`D3DDevice_SetRenderState` and its kin). Nothing is packed and
nothing is looked up there. The order of calls is the game's, so the
draw hash can't tell the two apart.

### Draws, passes and records

`rd_pass_begin(color, depth, viewport, clear...)` and `rd_pass_end` bracket
work for one set of targets, which is a bgfx view, an EDRAM tile pass on the
360, and a render pass on Vulkan. The game's frame is a fixed list of
passes: the world, the first-person view, the motion sensor, mirrors and
water, shadows, the screen effects, the HUD and the menus. The pass order is
the game's, as today.

A backend may record draws instead of submitting them at once. The record
(`rd_draw_record`) is what a backend that builds pipelines makes of the
setters' state at a draw. It's modeled on the Switch's `dk_commands.h`:
pipeline id, samplers, a constant block offset into frame memory, streams,
indices and counts. It is fixed-size and contains no pointers, which suits multithreaded submission
(#1802) and the Switch's guest-to-host handoff.

### Visibility tests

`rd_query_begin(slot)` / `rd_query_end(slot)` / `rd_query_result(slot,
&samples)`. Results arrive a frame or more later and are never waited for,
as now (lens flares, the Library's lights).

### HDR and post

The scene draws into an `rd_target` (RGBA8, or RGBA16F with display.hdr).
After the world passes, the backend runs a short, fixed chain: content
post-processing (OpenSauce's, only inside OpenSauce and SPV3 maps), the
game's own screen effects, then tone mapping and the HDR10 output,
anti-aliasing (MSAA resolve, FXAA or SMAA), the HUD and menus, the overlay,
and the present. Each stage reads one target and writes the next. The chain
is built by the backend from the settings at start and on a settings
change, never per frame. The original Xbox has none of these stages, except
the game's own screen effects, which stay as the game draws them.

### Two looks, one pipeline

The retail look and the best look aren't two renderers. They use the same
passes, the same draw calls from the game, the same pipeline keys and the
same backend. A look is a small, fixed set of choices the backend reads
when it builds things, never per draw:

| Choice | Retail look | Best look (default) |
| --- | --- | --- |
| Scene target | the game's size, RGBA8 | the display's size or above, RGBA16F |
| Anti-aliasing | none | MSAA, or SMAA/FXAA |
| Texture filtering | the game's filters | anisotropic, trilinear |
| Lighting | per vertex, as the game sets it | per pixel, the light effects |
| Assets | the map's | higher-resolution replacements where present |
| Post | the game's screen effects only | tone mapping and HDR output, then those effects |
| New effects (glow, shadows, AO) | off | off, each its own toggle |

Each choice changes how a target is made, which shader variant a key
picks (an option bit in the shader key, such as per-pixel lighting), or
which stages the post chain has. None of them changes what the game hands
over. So the draw hash, taken at the interface, is the same in both looks.
The picture differs only in the best look, where it is meant to. The gate
checks pictures in the retail look, pixel for pixel against the last build.


A `rd_program` comes from a shader key: the game's pass, the content's
profile (Xbox, Halo PC, MCC, OpenSauce) and the options (fog, per-pixel
lighting, HDR, alpha-to-coverage). During the migration, the key for an Xbox
pass is the NV2A vertex program and combiner state the game sets today. The
existing translators (`nv2a_vsh.c`, `nv2a_psh.c`) turn it into GLSL, and
each backend takes its own last step (SPIR-V to Metal, HLSL or GLSL for
bgfx; HLSL for the 360; CafeGLSL for the Wii U; UAM for the Switch). Later,
a pass by pass, an authored shader can replace the translated one, as long
as the picture checks prove it gives the same pixels on Xbox content. The
Halo PC and MCC variants live beside it as their own keys. The original Xbox
keeps its microcode as it is.

## Backends

The backend is chosen at compile time. There are no function pointers, no
virtual calls and no extra indirection per draw.

- `render_device.h` declares every call. If `RD_BACKEND_HEADER` is defined
  (by the build), it is included at the end, and it may define each call as
  `static inline`. Otherwise the calls are ordinary functions, linked from
  the one backend the build compiles.
- The desktop and Android builds compile `port/linux/src/rd_bgfx.c` (the
  bgfx backend). The frozen OpenGL path stays behind the Direct3D 8 front end
  (below) until it is retired, so it needs no `rd_` backend of its own.
- A console port's `build.py` (loaded by `configure.py --console-port`) adds
  its include folder and `-DRD_BACKEND_HEADER="<rd_xbox.h>"`, or adds its
  backend's sources.

| Platform | Backend | Where it lives |
| --- | --- | --- |
| Windows, Linux, macOS, FreeBSD, Android | bgfx (Vulkan, D3D11/12, Metal, bgfx's OpenGL) | main, `port/linux/src/rd_bgfx.c` |
| Original Xbox | `rd_xbox.h`: static inline functions onto the real Direct3D 8 | warthog-xbox |
| Xbox 360 | Xenos, direct (EDRAM targets, tiled textures, microcode cache) | warthog-360 |
| Wii U | GX2, direct | warthog-wiiu |
| Switch | deko3d (today's `host_dk.c`, its draw records) | warthog-switch, thelinkin3000's call |
| Legacy PC (JackT) | a software backend, if the per-pass shader keys suit it | his port |

The original Xbox's rules:
- Each call compiles to the Direct3D 8 call the game makes today, or to
  nothing. There's no per-frame allocation and no table and no copy, and it
  adds no memory against the 64 MB target (300 KB free at join).
- Ring buffers are the game's own dynamic Direct3D buffers, locked with
  NOOVERWRITE as now. Pipeline keys aren't built there.
- Gate: the Xbox build compiles at every step (`ninja xbox`, or the
  self-hosted SDK runner), its image and fixed memory do not grow (the boot
  heap lines in debug.txt), and its frame times do not drop on hardware
  before a moved file ships in a Warthog build.

The 360 and Wii U are big-endian and get no bgfx (`bx` refuses big-endian).
Their backends come later through the same header. Until then, every shared
change must keep compiling for them.

### Console code and the repositories

Main keeps the shared game, `render_device.h`, a contract test, and the
desktop and Android backends. Each console repository pins main as a
submodule and implements the interface in its own tree. This means fewer
console `#ifdef`s in main's renderer path.

- Interface changes: `render_device.h` carries `RD_INTERFACE_VERSION`. A
  backend states the version it implements
  (`_Static_assert(RD_INTERFACE_VERSION == 3, ...)` in its header or source).
  A console repo that bumps its submodule past a change fails to compile
  right away, at the line that names the change. The contract test
  (`tools/test_render_device.py`) compiles the header with a stub backend for
  little- and big-endian, 32- and 64-bit targets, and checks the record and key layouts'
  sizes and offsets. It runs on every pull request, with no SDK needed.
- Changes flow one way, from main into the console repos, as now.

What would move out of main later, once each console's backend exists
(nothing moves in this work):
- `port/linux/include/console_renderer.h` and `port/linux/src/d3d8_console.inl`
  (the 360's native renderer under the Direct3D 8 device) go to
  warthog-360, replaced by its `rd_` backend.
- The `HALO_CONSOLE_GPU_RESOURCE_HOOKS` parts of `d3d8_resources.c`
  (buffer renaming, busy resources) go to the consoles that use them.
- Console branches in `d3d8_gl.c` (82 console checks today) and
  `xbox_textures.c` go once the consoles no longer build the OpenGL path.
- In `source/rasterizer/xbox/`, the `HALO_XBOX_CONSOLE` and `HALO_CONSOLE`
  checks in eleven files (`rasterizer_xbox.c` has 18,
  `rasterizer_xbox_screen_effect.c` 13). The ones that pick a code path by
  platform become backend calls, and the ones about budgets become
  capability queries (`rd_caps`).

## Migration

### The Direct3D 8 front end, meanwhile

Until every calling file has moved, `d3d8_gl.c` stays the Direct3D 8 front
end the unmoved files call. Its device state is lowered at each draw into
`rd_` calls on the bgfx backend, just as `d3d8_bgfx.inl` reads it today. So
moved and unmoved files draw through the same backend in the same frame.
Lowering the D3D8 front end onto `rd_` is the first refactor (step 4b), with
no file moved yet.

The 31 files that call Direct3D 8, in the order they move. Leaf passes go
first so the pattern gets proved, the dynamic geometry next, then the
biggest passes, and resource creation last.

1. `rasterizer_xbox_text.c`, `rasterizer_xbox_hardware_bitmaps.c`,
   `rasterizer_xbox_plasma_energy.c`, `rasterizer_xbox_hardware_geometry.c`,
   `rasterizer_xbox_debug.c`, `rasterizer_xbox_profile.c`
2. `rasterizer_xbox_widgets.c`, `rasterizer_xbox_motion_sensor.c`,
   `interface/missing_maps_screen.c`,
   `interface/marketing_and_strategic_business_development.c`, `bink/bink_playback.c`
3. `rasterizer_xbox_draw_primitives.c`, `rasterizer_xbox_dynavobgeom.c`,
   `rasterizer_xbox_decals.c`, `rasterizer_xbox_detail_objects.c` (the
   rings: their buffers become `rd_` rings here)
4. `rasterizer_xbox_models.c`, `rasterizer_xbox_active_camouflage.c`,
   `rasterizer_xbox_shadows.c`, `models/models.c`
5. `rasterizer_xbox_environment.c`, `rasterizer_xbox_environment_fog.c`,
   `rasterizer_xbox_water.c`, `rasterizer_xbox_lights.c`
6. `rasterizer_xbox_transparent_geometry.c`, `rasterizer_xbox_screen_effect.c`
7. `rasterizer_xbox.c` (device start, frame, targets),
   `rasterizer_xbox_vertex_shaders_initialize.c`,
   `rasterizer_xbox_vertex_shaders_runtime.c`, `interface/progress_bar.c`
8. `cache/xbox_texture_cache.c`, `cache/cache_files_windows.c` (resources)

When the last file has moved, the Direct3D 8 front end and the memory watch
are no longer used on the desktop. They stay only as long as the frozen
OpenGL fallback needs them.

### Steps

| Step | What | Fixes |
| --- | --- | --- |
| 1 | This document | |
| 2 | Dynamic geometry streams per frame: the vertex cache keeps a range only after a second frame's draw, never keeps the game's dynamic buffers, and caps its count | #2322, part of #1367 |
| 3 | Pipeline keys built ahead of time from a shipped list per map family | the first-run hitches in #1367 |
| 4a | `render_device.h` and its contract test (nothing calls it yet) | |
| 4b | The bgfx backend under the Direct3D 8 front end: each draw becomes an `rd_` draw record, and the `rd_` draw hash is taken from it (no file moved) | |
| 4c... | One calling file per pull request, in the order above | |
| later | Native vertex layouts (no 256-byte staging), console backends, OpenGL retired | #1803, #1805 |

Steps 2 and 3 stay below the Direct3D 8 line. They change no game file
and no other platform.

## Gates, for every step

- The draw hash (`tools/draw_hash.py`, #1553), in the retail look, on b30
  and d40 at least, with `--repeat`. Below the Direct3D 8 line (steps 2, 3, 4a, 4b) the `stream` and
  `set` hashes must be identical. Once files move, the hash is taken at the
  `rd_` line too (an `rd_` draw hash, added in 4b). A moved file must give
  the same `rd_` hash as its unmoved self.
- Pictures in the retail look: bgfx before and after, pixel for pixel on Metal and on lavapipe
  (`debug.screenshot_every` under `debug.fixed_step`, or
  `tools/picture_check.py`). OpenGL unchanged.
- The determinism replay identical.
- Builds: macOS, Linux, Windows, Android in CI, `ninja xbox` for the
  original Xbox, the 360 and Wii U configure-and-compile for any shared file
  touched, and the contract test.
- Numbers, before and after, in the pull request: vertex buffer handles,
  buffers made and let go per minute, frame time (average, p99, frames of 50
  ms or more), pipelines made during play, and on the Xbox, frame time and
  free memory at join.

## Open questions

- JackT's software renderer: does a per-pass shader key suit it, or does
  it sit at `rasterizer.h` instead? Ask before step 4c moves the first file.
- The Switch's record layout: it's thelinkin3000's renderer, so he decides
  whether `host_dk.c` adopts the shared record.
- The 360's GPU-side stall (53-75 ms late in the hangar) has to be profiled
  before its backend is designed.
