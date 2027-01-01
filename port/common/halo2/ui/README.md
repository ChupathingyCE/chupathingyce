# Halo 2's interface

This folder holds Halo 2's interface: the fonts and text drawing, the HUD, and the menus' screens (the retail set). It draws through the same Direct3D 8 device the world uses (our layer over bgfx, `port/linux/src/d3d8_gl.c`), with Halo 2's own screen-quad vertex program, the same NV2A microcode as on the Xbox.

This is a kind-2 area (docs/halo2-engine.md): new in Halo 2, in its own folder. It's title-gated, so everything compiles only with `--halo2` (`HALO_HALO2`). The tag records are in `port/common/halo2/definitions`: `ui_definitions_halo2.h`, `hud_definitions_halo2.h` and `text_definitions_halo2.h`.

## What's here

| File | What | Kirk files (kirklandsig/halo2-decompiled 3768648) |
|---|---|---|
| `fonts_halo2.c` | the font table and files: headers, characters, run-length pixels, kerning | K/src/menus_and_screens/text/font_table_startup.cpp, font_loading.cpp, font_character_loading.cpp |
| `text_halo2.c` | the text style, escapes, line breaks, the lines and characters placed | K/src/menus_and_screens/text/text_layout.cpp, K/src/base/unicode_strings.cpp |
| `hud_halo2.c` | the HUD: the unit's and the held weapon's layouts, each widget's conditions, inputs, anchor in the safe area, bitmap and number; each bitmap drawn through its shader's widget pass with the widget's inputs and colors (meters, shield layers, flashing), and its mirrored copies | K/src/menus_and_screens/hud/new_hud_state_and_layouts.cpp, new_hud_bitmap_and_sound.cpp, new_hud_bitmap_drawing.cpp, new_hud_anchors.cpp, new_hud_widget_layout.cpp, interface_bitmap_quad.cpp, user_interface_hud_functions.cpp, K/src/rendering/render_device.cpp (vertex_shader_select_global), shader_pass_parameters.cpp (render_set_screen_bounds) |
| `screens_halo2.c` | the menus: the window manager's windows, the screens built from their definitions (pictures, labels, buttons, lists and rows, titles, shared sets), the widget animations, input, the draw order and the opening fade | K/src/menus_and_screens/window_manager.cpp, window_channels.cpp, ui_widgets.cpp, screen_widget_builder.cpp, screen_widget_core.cpp, widget_buttons_and_text.cpp, widget_groups.cpp, list_widget_navigation.cpp, ui_drawing_and_resources.cpp, ui_definition.cpp, start_prompt_screen.cpp, profile_mode_screen.cpp, settings_and_options_screens.cpp |
| `strings_halo2.c` | the globals tag's string table of the language, and a string list's text by string id | K/src/menus_and_screens/text/localized_string_tables.cpp |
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
- On mainmenu.map the window manager opens the menu background (screen 5) and Press Start (screen 9), after the 3 seconds of black and the 1 second fade K's window manager starts a map with. A shot wants a frame after about the 130th (the menus' clock runs 33 ms a drawn frame).
- `HALO_H2_ENGINE_HUD="shield=<fraction>,body=<fraction>,loaded=<rounds>,reserve=<rounds>"` (debug) shows that status in the HUD, since the native objects take no damage and fire no rounds yet. At `HALO_H2_ENGINE_MENU_LOG`'s frame the log also counts the HUD's widgets and how many bitmaps went through their shaders.
- `HALO_H2_ENGINE_MENU_INPUT=<frame>:<button>,...` (debug) presses a button on controller 0 at that drawn frame: `a`, `b`, `start`, `back`, `up`, `down`, `left`, `right`. Start on Press Start opens the profile screen (10) in the submenu window; B goes back. `HALO_H2_ENGINE_MENU_LOG=<frame>` logs each window's screen and widgets at that frame.
- The first frames of a run draw no text: bgfx makes the quads' shaders in the background. A shot wants a frame after about the 20th.

- In a System Link session with `HALO_H2_NET_LOBBY=mainmenu` (net/README.md), the lobby's screen (14) opens in the menu window once the party is in its lobby (K session_lobby_update_screen). A on its START GAME button asks for the countdown; A or Start during the countdown asks for a second less; B stops it (the leader). The session's side is `port/common/halo2/net/network_lobby_halo2.h`.

## What isn't done yet

- The lobby: the path to it (the main menu's list, System Link, the squad browser and Create New Game), the player list and its teams, Game Setup's screen (GAME SETUP only stops the countdown), leaving from B, a second player's sign-in, the countdown's sounds, and the status and help texts that follow the session.

- The menus beyond Press Start and the profile screen: each screen's own code (the main menu's list and the rest), dialogs, the keyboard, the online menus.
- In the screens: the models (the background's 3D scene and its camera), emblems, widget grids, progress bars, the list's scroll arrows and its moves, the blur behind a submenu, the text tokens other than the build number, the sounds. Saved profiles: the profile screen shows only the row for a new one.
- The HUD's widget transforms, overlays, motion tracker blips, score layout (and with it the player's, the rival's and the zones' colors: the player color is white), the shield's drain fade, the HUD's fade, and the target anchor. The text widgets draw in the quad material, not through their shaders.
- Vitality and rounds: the native objects have no vitality yet (a unit without any reads as full), and the numbers are the weapon definition's starting rounds.
- The table of the game's language (`font_table_<language>.txt`). English only.
- The safe area: the HUD's anchors sit in K's progressive-television margins (32 by 24 pixels of the 480-high screen); the menus' text without bounds gets the whole screen.

## Tests

- `tools/test_halo2_ui.py` reads every UI tag on the Xbox maps. It also runs the game on mainmenu.map (a window) and checks that Press Start opens over the background and that Start opens the profile screen with its new profile row; and on Lockout that every HUD bitmap drawn went through its own shader. It also lays out and draws strings headless, and checks each glyph's place and size, the pen, the ink bounds and every pixel against a Python reader of the font files.

## Build and test just this piece

```sh
HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox python3 -m pytest tools/test_halo2_ui.py
```
