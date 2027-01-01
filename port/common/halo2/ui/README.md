# Halo 2's interface

This folder holds Halo 2's interface: the fonts and text drawing, the HUD, and the menus' screens (the retail set). It draws through the same Direct3D 8 device the world uses (our layer over bgfx, `port/linux/src/d3d8_gl.c`), with Halo 2's own screen-quad vertex program, the same NV2A microcode as on the Xbox.

This is a kind-2 area (docs/halo2-engine.md): new in Halo 2, in its own folder. It's title-gated, so everything compiles only with `--halo2` (`HALO_HALO2`). The tag records are in `port/common/halo2/definitions`: `ui_definitions_halo2.h`, `hud_definitions_halo2.h` and `text_definitions_halo2.h`.

## What's here

| File | What | Kirk files (kirklandsig/halo2-decompiled 3768648) |
|---|---|---|
| `fonts_halo2.c` | the font table and files: headers, characters, run-length pixels, kerning | K/src/menus_and_screens/text/font_table_startup.cpp, font_loading.cpp, font_character_loading.cpp |
| `text_halo2.c` | the text style, escapes, line breaks, the lines and characters placed | K/src/menus_and_screens/text/text_layout.cpp, K/src/base/unicode_strings.cpp |
| `hud_halo2.c` | the HUD: the unit's and the held weapon's layouts, each widget's conditions, inputs, anchor in the safe area, bitmap and number; each bitmap drawn through its shader's widget pass with the widget's inputs and colors (meters, shield layers, flashing), and its mirrored copies | K/src/menus_and_screens/hud/new_hud_state_and_layouts.cpp, new_hud_bitmap_and_sound.cpp, new_hud_bitmap_drawing.cpp, new_hud_anchors.cpp, new_hud_widget_layout.cpp, interface_bitmap_quad.cpp, user_interface_hud_functions.cpp, K/src/rendering/render_device.cpp (vertex_shader_select_global), shader_pass_parameters.cpp (render_set_screen_bounds) |
| `screens_halo2.c` | the menus: the window manager's windows, the screens built from their definitions (pictures, labels, buttons, lists and rows, titles, shared sets), the widget animations, input and the lists' moves, the draw order and the opening fade; the screens from Press Start to the System Link lobby (profile, main menu, sign-in, squad browser, lobby) | K/src/menus_and_screens/window_manager.cpp, window_channels.cpp, ui_widgets.cpp, screen_widget_builder.cpp, screen_widget_core.cpp, widget_buttons_and_text.cpp, widget_groups.cpp, list_widget_navigation.cpp, ui_drawing_and_resources.cpp, ui_definition.cpp, start_prompt_screen.cpp, profile_mode_screen.cpp, profile_select_screen.cpp, screen_text_entry.cpp, main_menu.cpp, signin_screen.cpp, network_session_screens.cpp, session_lobby_screen.cpp, ui_list_navigation.cpp, settings_and_options_screens.cpp, K/src/players/player_slot_state.cpp, K/src/saves/saved_game_file_names.cpp |
| `levels_halo2.c` | the level catalog: the globals tag's multiplayer maps by map id, their scenario paths and names, the list in display order; ours: only the maps whose files are here (the Xbox set's folder, then MCC's) | K/src/maps/level_catalog.cpp, K/src/menus_and_screens/text/localized_definition_text.cpp |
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
- `HALO_H2_ENGINE_MENU_INPUT=<frame>:<button>,...` (debug) presses a button on controller 0 at that drawn frame: `a`, `b`, `start`, `back`, `up`, `down`, `left`, `right`. Start on Press Start opens the profile screen (10) in the submenu window; B goes back. `HALO_H2_ENGINE_MENU_LOG=<frame>` logs each window's screen and widgets at that frame. Each screen that opens is logged ("screen N opens in window W").
- The way to the lobby (Kirk's screens): A on the profile screen's new profile signs controller 0 in as Halo0001 (K's first free save name; the keyboard isn't here yet), the profile screen closes and Press Start opens the main menu (6): Campaign, Xbox Live, Split Screen, System Link, Settings. Up and down move the focus; B signs out, back to Press Start. System Link (with a network) opens its sign-in (30), where A goes on to the squad browser (13): Create New Game first, then the games the System Link search finds. Create New Game hosts a party, a game joins it, and either way the lobby (14) opens once the party is in it. B goes back a screen. The network part needs `HALO_H2_NET=menu` (port/common/halo2/net/README.md); without it System Link is unavailable.
- `HALO_H2_ENGINE_LOBBY_SHOTS=<frame>:<name>,...` (debug) saves shots of the menus at those frames while the session waits in the lobby, in debug.screenshot_directory.
- The first frames of a run draw no text: bgfx makes the quads' shaders in the background. A shot wants a frame after about the 20th.

- In a System Link session with `HALO_H2_NET_LOBBY=mainmenu` (net/README.md), the lobby's screen (14) opens in the menu window once the party is in its lobby (K session_lobby_update_screen). A on its START GAME button asks for the countdown; A or Start during the countdown asks for a second less; B stops it (the leader). Its player list fills the pane's widget groups, one player's name in each, in the party's order (K session_lobby_screen_update_player_list); each player's voice icon says they can't speak. The status line and the help at the foot follow the session: ready or waiting for the leader, loading the map, starting, a map that failed (pulsing). Outside a countdown, B leaves the party (K session_lobby_back_pressed, with no dialog yet) and the lobby goes back to the squad browser. The session's side is `port/common/halo2/net/network_lobby_halo2.h`.

- The lobby's default game: a lobby whose game isn't valid restores it at its next update (K session_lobby_screen_enter, session_lobby_repair_custom_game, session_lobby_restore_custom_game): the first multiplayer map that's here (lowest map id; Ivory Tower on the Xbox set) and Slayer's defaults (source/game/game_variants_halo2.c, K game_variant_initialize_defaults). The leader's machine sets them; the others show them. The lobby's caption shows the variant, and its map line the map (K parse_mapname). No saved preferences yet, so never the last map or variant.

- Game Setup: the lobby's GAME SETUP button opens squad settings (screen 23, K 0x17) in the submenu window. Its rows open the map list (206) or the game types (207); a game type opens its variants (208). The maps are the multiplayer levels that aren't downloaded content; the variants are the built-ins K game_variant_settings_add_presets (@0x149f88) makes from the globals when the main menu starts (39 on the Xbox main menu). Only the leader changes the map or the variant; the others see the change. B goes back. Lists with more records than rows scroll and wrap (K c_list_widget). The lobby shows the map's picture.

- Teams: in a team game each player's row takes its team's color (K widget_group_apply_item: the color icon in the team color, the name in its hue). X opens the team choice (or stops the countdown), left and right move it through the map's teams for the game type (K session_lobby_get_maximum_teams), and A or X confirms it and asks the host for that team. B cancels. While the choice is open the row says which team (K _text_choose_team_N). When the game switches between team and free-for-all, the choice resets (K reset_teams_on_game_change).

## What isn't done yet

- The lobby: a second player's sign-in, the countdown's sounds, no-team variants (K allows_no_team), the players' emblems, levels and colors (a row without a team keeps its definition's text color), the leave dialogs and the leader handing the party over (a leader who leaves ends it), saved preferences (the last map and variant).

- The menus off the way to the lobby: campaign, split screen, settings, Xbox Live; dialogs (sign-out, System Link unavailable, a full game), the virtual keyboard, the join status screen, the online menus. The sign-in's four player panes (K's widget item groups) and the browser's preview of the focused game (its players, game type and map) aren't filled yet. Saved profiles: the profile isn't written to the disk, and the list shows only the new profile's row. Only Game Setup's lists scroll past their rows.
- In the screens: the models (the background's 3D scene and its camera), emblems, nested widget grids (a group in a group), progress bars, the list's scroll arrows and its moves, the blur behind a submenu, the text tokens other than the map name (empty until the lobby has a map), variant name, build number, party leader, protocol and player count, the sounds. Saved profiles: the profile screen shows only the row for a new one.
- The HUD's widget transforms, overlays, motion tracker blips, score layout (and with it the player's, the rival's and the zones' colors: the player color is white), the shield's drain fade, the HUD's fade, and the target anchor. The text widgets draw in the quad material, not through their shaders.
- Vitality and rounds: the native objects have no vitality yet (a unit without any reads as full), and the numbers are the weapon definition's starting rounds.
- The table of the game's language (`font_table_<language>.txt`). English only.
- The safe area: the HUD's anchors sit in K's progressive-television margins (32 by 24 pixels of the 480-high screen); the menus' text without bounds gets the whole screen.

## Tests

- `tools/test_halo2_ui.py` reads every UI tag on the Xbox maps. It also runs the game on mainmenu.map (a window) and checks that Press Start opens over the background and that Start opens the profile screen with its new profile row; and on Lockout that every HUD bitmap drawn went through its own shader. It also signs a new profile in and checks the main menu's rows and moves, and that B there signs out. tools/test_halo2_net.py's test_the_menus_reach_the_lobby_and_a_second_machine_joins takes two lab machines from Press Start to the lobby through the menus, one hosting and one joining from its browser, and plays the game they start. It also lays out and draws strings headless, and checks each glyph's place and size, the pen, the ink bounds and every pixel against a Python reader of the font files.

## Build and test just this piece

```sh
HALO_H2_XBOX_MAPS=~/halo-maps/maps_halo2_xbox python3 -m pytest tools/test_halo2_ui.py
```
