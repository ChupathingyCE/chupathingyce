# Halo 2's interface

This folder holds Halo 2's interface: the fonts and text drawing, the HUD, and the menus' screens (the retail set). It draws through the same Direct3D 8 device the world uses (our layer over bgfx, `port/linux/src/d3d8_gl.c`), with Halo 2's own screen-quad vertex program, the same NV2A microcode as on the Xbox.

This is a kind-2 area (docs/halo2-engine.md): new in Halo 2, in its own folder. It's title-gated, so everything compiles only with `--halo2` (`HALO_HALO2`). The tag records are in `port/common/halo2/definitions`: `ui_definitions_halo2.h`, `hud_definitions_halo2.h` and `text_definitions_halo2.h`.

## What's here

| File | What | Kirk files (kirklandsig/halo2-decompiled 3768648) |
|---|---|---|
| `fonts_halo2.c` | the font table and files: headers, characters, run-length pixels, kerning | K/src/menus_and_screens/text/font_table_startup.cpp, font_loading.cpp, font_character_loading.cpp |
| `text_halo2.c` | the text style, escapes, line breaks, the lines and characters placed | K/src/menus_and_screens/text/text_layout.cpp, K/src/base/unicode_strings.cpp |
| `hud_halo2.c` | the HUD: the unit's and the held weapon's layouts, each widget's conditions, inputs, anchor, bitmap and number | K/src/menus_and_screens/hud/new_hud_state_and_layouts.cpp, new_hud_bitmap_and_sound.cpp, new_hud_bitmap_drawing.cpp, new_hud_anchors.cpp, new_hud_widget_layout.cpp, interface_bitmap_quad.cpp |
| `interface_quads_halo2.c` | the glyph cache, the screen quads' material (vertex program and combiners), text and bitmaps drawn | K/src/rendering/render_device.cpp, K/src/menus_and_screens/hud/interface_bitmap_quad.cpp |
| `ui_halo2.c` | the interface at the map's start and at the frame | K/src/rendering/fullscreen_passes.cpp, render_single_views.cpp |

Kirk's game code is the only source. Each file cites the functions it comes from.

## Interface

`halo2_ui.h` is the one header other code includes. The frame calls three functions (`source/render/render_halo2.c`):

- `ui_halo2_map_begin` at the map's start.
- `ui_halo2_map_end` at its end.
- `ui_halo2_render` after the view, before the present.

## How it runs

- Halo 2's fonts are files, not tags. They are read from the fonts folder beside the Xbox set's maps (`maps_halo2_xbox/fonts/`, `font_table.txt` first).
- `HALO_H2_ENGINE_TEXT=<text>` (debug) draws a string in font 2 at the top left of each frame.
- The HUD needs a spawned player. The native frames run before the ticks, so `HALO_H2_ENGINE_TICKS_FIRST=<n>` runs n ticks first.
- The first frames of a run draw no text: bgfx makes the quads' shaders in the background. A shot wants a frame after about the 20th.

## What isn't done yet

- The menus' screens.
- The HUD widgets' own shaders: each bitmap draws whole with the quad material, so meters don't fill or flash, and there are no player colors.
- The HUD's widget transforms, overlays, motion tracker blips, score layout, fade, and the target anchor.
- Vitality and rounds: the native objects have no vitality yet (a unit without any reads as full), and the numbers are the weapon definition's starting rounds.
- The table of the game's language (`font_table_<language>.txt`). English only.
- The safe area: text without bounds and the HUD's anchors get the whole screen.

## Tests

- `tools/test_halo2_ui.py` reads every UI tag on the Xbox maps. It also lays out and draws strings headless, and checks each glyph's place and size, the pen, the ink bounds and every pixel against a Python reader of the font files.

## Build and test just this piece

```sh
HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox python3 -m pytest tools/test_halo2_ui.py
```
