/*
SCREENS_HALO2.C

Halo 2's menu screens, the retail set (halo2_ui.h): the window manager, its
windows and their screens, the widgets a screen builds from its definition
in the interface tags (pictures, labels, buttons, lists and their rows),
their animations, input and drawing. A screen's code supplies its buttons
or list; the definition supplies the text and the artwork (K
menus_and_screens/README.md).

On the main menu map the window manager opens the menu background (screen
5) and Press Start (screen 9). Pressing A or Start on it opens the profile
screen (10) in the submenu window, as K's press start screen does with
nobody signed in; its new profile signs the controller in, and Press Start
opens the main menu (6). System Link there opens its sign-in (30), then the
squad browser (13), whose first row hosts a new party and the others join
the games the System Link search found. Once a System Link party is in its
lobby, the lobby's screen (14) opens in the menu window; its Start button
asks the session for the countdown (network_lobby_halo2.h).

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/window_manager.cpp (window_manager_update @retail
0x1479c3, window_manager_render @retail 0x147af1,
window_manager_open_initial_screen @retail 0x1483c3,
window_manager_focused_screen_id @retail 0x147f4f,
ui_definition_find_screen_tag @retail 0x148098,
window_manager_update_depth_range @retail 0x147f1e),
K/src/menus_and_screens/window_channels.cpp (c_channel_window::update
@retail 0x234ebc, render @retail 0x234f8c, set_next @retail 0x23519d, the
menu background window @retail 0x234ccd and 0x234dd1,
channel_window_dispatch_event @retail 0x23515d,
channel_window_can_accept_input @retail 0x235246,
screen_collect_visible_widgets @retail 0x23566a,
screen_compare_widget_depth @retail 0x2356d8, channel_window_draw_screen
@retail 0x2353a5), K/src/menus_and_screens/ui_widgets.cpp
(c_ui_widget::update @retail 0x22e3cd, build_animation @retail 0x22e65e,
set_animation @retail 0x22e89c, start_animation @retail 0x22e957,
can_render @retail 0x22e3b4, widget_project_bounds @retail 0x22ea81,
widget_text_draw @retail 0x22cd48, c_label_widget_base::render @retail
0x2538f5), K/src/menus_and_screens/screen_widget_builder.cpp (c_ui_screen::build
@retail 0x22f8df, screen_build_current_pane @retail 0x22f6ca,
screen_build_pane_widgets @retail 0x22fc08, screen_add_widget_set @retail
0x22facd, screen_initialize_title @retail 0x22fda6,
screen_initialize_subtitle @retail 0x22ff53),
K/src/menus_and_screens/screen_widget_core.cpp (screen_get_string @retail
0x230134, screen_has_underlying_window @retail 0x23029a, screen_get_fade @retail 0x230374, c_screen_with_menu::load),
K/src/menus_and_screens/widget_buttons_and_text.cpp
(widget_text_apply_definition @retail 0x253765,
widget_button_apply_definition @retail 0x253cff, c_menu_push_button::render
@retail 0x253ea8, on_event @retail 0x2540e8),
K/src/menus_and_screens/widget_groups.cpp (c_ui_image::c_ui_image,
widget_group_build_children, widget_group_add_text, widget_get_child_bounds
@retail 0x2bafa4), K/src/menus_and_screens/settings_and_options_screens.cpp
(c_ui_image::render @retail 0x2b0540, bitmap_widget_draw_bitmap @retail
0x2b0565, the menu background screen @retail 0x2b7289),
K/src/menus_and_screens/list_widget_navigation.cpp (list_layout_items
@retail 0x24bc12), K/src/menus_and_screens/ui_drawing_and_resources.cpp
(ui_project_point @retail 0x2360c3, ui_project_rectangle @retail 0x23618e,
ui_draw_sprite @retail 0x235e5e, ui_draw_scrolling_bitmap @retail 0x235f31,
ui_definition_get_string @retail 0x23620d), K/src/menus_and_screens/ui_definition.cpp
(ui_shared_globals_get @retail 0x1482e8, ui_definition_get @retail 0x148350,
ui_definition_get_skin @retail 0x14837a),
K/src/menus_and_screens/ui_definition_lookups.cpp
(ui_definition_get_subtitle_text), K/src/menus_and_screens/start_prompt_screen.cpp
(the press start screen @retail 0x22f11e to 0x22f3b5),
K/src/menus_and_screens/profile_mode_screen.cpp and profile_select_screen.cpp
(the profile screen and its new profile row, bind_item_row @retail
0x24a09b), K/src/players/player_slot_state.cpp
(player_slot_open_profile_screen @retail 0x1905bf),
K/src/menus_and_screens/session_lobby_screen.cpp (c_session_lobby_screen::load
@retail 0x24fc53), K/src/menus_and_screens/network_session_screens.cpp
(c_session_lobby_screen::on_event @retail 0x250b1e, handle_lobby_choice
@retail 0x250fb3, update_countdown @retail 0x250a8b,
session_lobby_start_countdown @retail 0x25106c),
K/src/menus_and_screens/session_lobby.cpp (session_lobby_update_screen
@retail 0x199b08, session_lobby_sync_menu, the browser's search @retail
0x199b33 to 0x199c47), K/src/menus_and_screens/main_menu.cpp (the main
menu @retail 0x14756a, c_main_menu_list @retail 0x230738, bind_item_row
@retail 0x2307c8, handle_item @retail 0x230827,
main_menu_list_choose_system_link @retail 0x230a64, on_loaded @retail
0x230b32, on_event @retail 0x230c2b), K/src/menus_and_screens/signin_screen.cpp
(c_4way_signin_screen @retail 0x252433 to 0x252ad7),
K/src/menus_and_screens/network_session_screens.cpp (the squad browser
@retail 0x252b72 to 0x2536a6), K/src/menus_and_screens/ui_list_navigation.cpp
(c_ui_item_list::on_event @retail 0x24c024),
K/src/menus_and_screens/list_widget_navigation.cpp (list_move_selection
@retail 0x24c1c5), K/src/menus_and_screens/start_prompt_screen.cpp
(c_press_start_screen::update_tree @retail 0x22f28c),
K/src/menus_and_screens/profile_select_screen.cpp
(profile_list_on_selection @retail 0x24a30e), K/src/menus_and_screens/screen_text_entry.cpp
(finish_profile_create_to_sign_in @retail 0x2385d6),
K/src/saves/saved_game_file_names.cpp (saved_game_find_free_name @retail
0x215f40), K/src/network/session_lobby_hosting.cpp
(session_lobby_host_new_game @retail 0x199df9).

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "tag_files/tag_groups.h"
#include "../definitions/definitions_halo2.h"
#include "../net/network_lobby_halo2.h"
#include "../render/render_definitions_halo2.h"
#include "../render/halo2_render.h"
#include "cache/cache_files_halo2.h"
#include "game/game_variants_halo2.h"
#include "game/players_halo2.h"
#include "halo2_ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

#define SCREENS_HALO2_BITMAP_GROUP_TAG 0x6269746DUL /* 'bitm' */
#define SCREENS_HALO2_SKIN_GROUP_TAG LIST_SKIN_HALO2_GROUP_TAG

enum
{
	/* K e_ui_widget_type (screen_widgets.h) */
	_ui_widget_halo2_screen = 0,
	_ui_widget_halo2_list,
	_ui_widget_halo2_list_row,
	_ui_widget_halo2_button,
	_ui_widget_halo2_tab_bar = 5,
	_ui_widget_halo2_label,
	_ui_widget_halo2_model,
	_ui_widget_halo2_image,
	_ui_widget_halo2_emblem,
	_ui_widget_halo2_group,

	/* K e_widget_animation_kind */
	_widget_animation_halo2_open = 0,
	_widget_animation_halo2_open_on_return,
	_widget_animation_halo2_close_on_return,
	_widget_animation_halo2_close,
	_widget_animation_halo2_idle,

	/* K s_ui_transition_state::kind_flags */
	_animation_halo2_opening_bit = 0,
	_animation_halo2_closing_bit,
	_animation_halo2_idle_bit,
	_animation_halo2_paused_bit,

	/* K e_animation_loop */
	_animation_loop_halo2_none = 0,
	_animation_loop_halo2_repeat,
	_animation_loop_halo2_back_once,
	_animation_loop_halo2_back_and_forth,

	/* K the idle playback of s_widget_animation_definition */
	_idle_playback_halo2_once = 0,
	_idle_playback_halo2_back_and_forth,
	_idle_playback_halo2_repeat,
	_idle_playback_halo2_once_3,

	/* K e_list_row_animation */
	_list_item_halo2_gets_focus = 0,
	_list_item_halo2_loses_focus,
	_list_item_halo2_without_focus,

	/* K c_ui_text_base::flags */
	UI_TEXT_HALO2_PULSES_FLAG = 1 << 0,
	UI_TEXT_HALO2_UPPER_CASE_FLAG = 1 << 1,
	UI_TEXT_HALO2_NO_SHADOW_FLAG = 1 << 2,

	/* K e_menu_background state */
	_menu_background_halo2_hidden = 0,
	_menu_background_halo2_fades_out,
	_menu_background_halo2_fades_in,
	_menu_background_halo2_shown,

	/* (ours) which screen's code a screen runs */
	_screen_kind_halo2_plain = 0,
	_screen_kind_halo2_background,
	_screen_kind_halo2_press_start,
	_screen_kind_halo2_profile_mode,
	_screen_kind_halo2_lobby,
	_screen_kind_halo2_main_menu,
	_screen_kind_halo2_signin,
	_screen_kind_halo2_squad_browser,
	_screen_kind_halo2_squad_settings,
	_screen_kind_halo2_custom_game_maps,
	_screen_kind_halo2_game_types,
	_screen_kind_halo2_variants,

	/* K network_session_screens.cpp: the lobby's two buttons */
	UI_LOBBY_BUTTON_START_HALO2 = 0,
	UI_LOBBY_BUTTON_SETTINGS_HALO2 = 1,
	/* K session_lobby_screen.h and network_session_screens.cpp: the
	lobby's labels and images by their places among the screen's (the
	title and subtitle first), in the custom game's pane */
	UI_LOBBY_LABEL_HELP_HALO2 = 1,
	UI_LOBBY_LABEL_STATUS_HALO2 = 2,
	UI_LOBBY_FIRST_SLOT_NAME_LABEL_HALO2 = 13,
	UI_LOBBY_FIRST_SLOT_TEAM_LABEL_HALO2 = 29,
	UI_LOBBY_FIRST_SLOT_IMAGE_HALO2 = 5,
	UI_LOBBY_FIRST_SLOT_VOICE_IMAGE_HALO2 = 21,
	UI_LOBBY_LABEL_WAIT_FOR_LEADER_HALO2 = 45,
	UI_LOBBY_LABEL_LAST_RESULTS_HALO2 = 47,
	UI_LOBBY_LABEL_ALONE_HALO2 = 48,
	/* K session_lobby_screen.h: the game type's title and the variant's caption */
	UI_LOBBY_LABEL_GAME_TYPE_HALO2 = 3,
	UI_LOBBY_LABEL_VARIANT_HALO2 = 4,
	UI_LOBBY_LABEL_MAP_LINE_HALO2 = 5, /* (ours) the definition's "on" the map */
	UI_LOBBY_IMAGE_MAP_HALO2 = 2, /* K _lobby_image_map */
	/* K network_session_screens.cpp _text_choose_team_0 (the seven after
	it follow) and settings_menu_rows.h _text_no_team */
	UI_TEXT_CHOOSE_TEAM_0_HALO2 = 0x0500020E,
	UI_TEXT_NO_TEAM_HALO2 = 0x090001C6,
	/* K network_session_screens.cpp _text_variant_name: the variant on the map */
	UI_TEXT_LOBBY_VARIANT_NAME_HALO2 = 0x0F0001DF,
	UI_LOBBY_SLOT_COUNT_HALO2 = 16, /* K MAXIMUM_PLAYERS_PER_SESSION */
	UI_VOICE_ICON_CANNOT_SPEAK_HALO2 = 2, /* K _voice_icon_cannot_speak */
	/* K item groups: the first 16 a screen fills (widget_populate_item_groups) */
	UI_ITEM_GROUP_LIMIT_HALO2 = 16,
	/* K e_widget_grid_order */
	UI_GRID_BY_COLUMNS_HALO2 = 1,

	/* K screen_ids.h */
	_screen_halo2_profile_mode = 0xA,
	_screen_halo2_level_select = 0xB,
	_screen_halo2_find_party = 0xD,
	_screen_halo2_lobby = 0xE,
	_screen_halo2_options_menu = 0x13,
	_screen_halo2_party_options = 0x17,
	_screen_halo2_maps_for_squad = 0xCE,
	_screen_halo2_variant_engines_for_squad = 0xCF,
	_screen_halo2_variants_for_squad = 0xD0,
	_screen_halo2_signin = 0x1E,
	_screen_halo2_xbox_live_menu = 0xBA,

	/* K the windows the menus draw in, back to front (window_manager_render) */
	_ui_window_halo2_background = 0,
	_ui_window_halo2_menu,
	_ui_window_halo2_submenu,
	NUMBER_OF_UI_WINDOWS_HALO2,

	/* (ours) the pools: K's user interface heap holds as many as fit */
	UI_WIDGET_HALO2_LIMIT = 512,
	UI_SCREEN_HALO2_LIMIT = 8,
	/* K k_ui_text_capacity */
	UI_TEXT_HALO2_CAPACITY = 0x100,
	/* K k_drawn_widget_limit */
	UI_DRAWN_WIDGET_HALO2_LIMIT = 256,
	/* K k_ui_default_label_font, k_interface_default_font */
	UI_DEFAULT_LABEL_FONT_HALO2 = 1,
	UI_INTERFACE_DEFAULT_FONT_HALO2 = 0,
	/* K k_default_cursor_character, k_default_typing_delay (ui_widgets.cpp) */
	UI_DEFAULT_TYPING_DELAY_HALO2 = 30,
	/* K screen_widget_builder.cpp */
	UI_FRONT_LAYER_HALO2 = 0x7FFF,
	UI_SCREEN_LABEL_HALF_WIDTH_HALO2 = 100,
	UI_DEFAULT_TITLE_TOP_HALO2 = 100,
	UI_DEFAULT_TITLE_BOTTOM_HALO2 = 80,
	UI_DEFAULT_SUBTITLE_TOP_HALO2 = -100,
	UI_DEFAULT_SUBTITLE_BOTTOM_HALO2 = -120,
	/* K ui_get_split_screen_offset: the Xbox's screen */
	UI_HALF_SCREEN_WIDTH_HALO2 = 320,
	UI_HALF_SCREEN_HEIGHT_HALO2 = 240,
	/* K k_menu_background_transition_milliseconds */
	UI_MENU_BACKGROUND_TRANSITION_HALO2 = 250,
	/* K window_manager_render: black, then a fade, after the map loads */
	UI_OPENING_BLACK_END_HALO2 = 3000,
	UI_OPENING_FADE_END_HALO2 = 4000,
	/* K k_profile_mode_row_count */
	UI_PROFILE_MODE_ROW_COUNT_HALO2 = 4,
	/* (ours) the rows a list lays out at most */
	UI_LIST_ROW_LIMIT_HALO2 = 16,
	/* (ours) the most records a screen's list holds past its rows (K's
	pools: the maps' high water mark, the variants' k_listed_variant_limit) */
	UI_LIST_RECORD_LIMIT_HALO2 = 128,

	/* K squad_settings_screen.cpp e_squad_setting: what each row changes */
	_squad_setting_halo2_map = 0,
	_squad_setting_halo2_game_type = 1,
	_squad_setting_halo2_level = 2,
	_squad_setting_halo2_difficulty = 3,
	_squad_setting_halo2_variant_rules = 4,
	_squad_setting_halo2_switch_to_campaign = 6,
	_squad_setting_halo2_switch_to_custom_game = 7,
	_squad_setting_halo2_switch_to_matchmaking = 8,
	_squad_setting_halo2_playlist = 9,
	UI_SQUAD_SETTING_COUNT_HALO2 = 9, /* K k_squad_setting_count */
	UI_SQUAD_VISIBLE_SETTING_COUNT_HALO2 = 7, /* K k_visible_squad_setting_count */
	/* K squad_settings_screen.cpp: the screen's texts and picture */
	UI_SQUAD_LABEL_BUTTONS_HALO2 = 1,
	UI_SQUAD_LABEL_NAME_HALO2 = 2,
	UI_SQUAD_LABEL_DESCRIPTION_HALO2 = 3,
	UI_SQUAD_LABEL_LINE_HALO2 = 4,
	UI_SQUAD_IMAGE_PICTURE_HALO2 = 4,
	UI_SQUAD_PICTURE_VARIANT_RULES_HALO2 = 2, /* K _squad_picture_variant_rules */
	UI_SQUAD_PICTURE_CAMPAIGN_HALO2 = 7, /* K _squad_picture_campaign */
	UI_TEXT_SQUAD_BUTTONS_NETWORKED_HALO2 = 0x0A0005F8,
	/* K custom game maps screen: the focused map's picture and description */
	UI_MAPS_IMAGE_PICTURE_HALO2 = 1,
	UI_MAPS_LABEL_DESCRIPTION_HALO2 = 2,
	/* K settings_menu_rows.h: the game type rows' codes (the icons' frames) */
	_game_type_row_halo2_slayer = 0,
	_game_type_row_halo2_king_of_the_hill = 1,
	_game_type_row_halo2_oddball = 3,
	_game_type_row_halo2_juggernaut = 4,
	_game_type_row_halo2_capture_the_flag = 6,
	_game_type_row_halo2_assault = 7,
	_game_type_row_halo2_territories = 8,
	UI_GAME_TYPE_ROW_COUNT_HALO2 = 7,
	/* K variant_selection_screens.cpp: the variant screen's labels and images */
	UI_VARIANT_LABEL_GAME_TYPE_DESCRIPTION_HALO2 = 2,
	UI_VARIANT_LABEL_NAME_HALO2 = 3,
	UI_VARIANT_LABEL_DESCRIPTION_HALO2 = 4,
	UI_VARIANT_LABEL_GAME_TYPE_NAME_HALO2 = 5,
	UI_VARIANT_LABEL_BUILTIN_HALO2 = 6,
	UI_VARIANT_IMAGE_HIDDEN_HALO2 = 2,
	UI_VARIANT_IMAGE_GAME_TYPE_HALO2 = 4,
	UI_VARIANT_ROW_ICON_HALO2 = 2,
	UI_TEXT_NONE_HALO2 = 0x0400021C, /* K settings_menu_rows.h _text_none */
	/* K e_main_menu_row (main_menu.cpp) and its labels (settings_menu_rows.h, main_menu.cpp) */
	_main_menu_row_campaign_halo2 = 0,
	_main_menu_row_xbox_live_halo2,
	_main_menu_row_split_screen_halo2,
	_main_menu_row_system_link_halo2,
	_main_menu_row_settings_halo2,
	UI_MAIN_MENU_ROW_COUNT_HALO2,
	UI_TEXT_CAMPAIGN_HALO2 = 0x800010B,
	UI_TEXT_XBOX_LIVE_HALO2 = 0x9000283,
	UI_TEXT_SPLIT_SCREEN_HALO2 = 0xB000284,
	UI_TEXT_SYSTEM_LINK_HALO2 = 0xA000285,
	UI_TEXT_SETTINGS_HALO2 = 0x8000286,
	/* K network_session_screens.cpp: the browser's five rows, its labels and texts */
	UI_BROWSER_ROW_COUNT_HALO2 = 5,
	UI_BROWSER_ROW_NAME_LABEL_HALO2 = 0,
	UI_BROWSER_ROW_STATE_LABEL_HALO2 = 1,
	UI_TEXT_BROWSER_CREATE_SQUAD_HALO2 = 0xF000236,
	/* (ours) the browser row's record for creating a squad (K s_network_squad_datum::create) */
	UI_BROWSER_CREATE_DATUM_HALO2 = 0x10000,
	/* K k_session_description_maximum_players */
	UI_SESSION_MAXIMUM_PLAYERS_HALO2 = 16,
	/* K k_player_slot_count, and (ours) a profile's name (K k_profile_name_capacity) */
	UI_PLAYER_SLOT_COUNT_HALO2 = 4,
	UI_PROFILE_NAME_CAPACITY_HALO2 = 16,
	/* K profile_select_screen.cpp _text_new_profile */
	UI_TEXT_NEW_PROFILE_HALO2 = 0x12000195,
	/* K user_interface_text_parser.h e_text_token */
	UI_TEXT_TOKEN_MAP_NAME_HALO2 = 0xE408,
	UI_TEXT_TOKEN_VARIANT_NAME_HALO2 = 0xE40A,
	UI_TEXT_TOKEN_BUILD_NUMBER_HALO2 = 0xE415,
	UI_TEXT_TOKEN_PARTY_LEADER_HALO2 = 0xE416,
	UI_TEXT_TOKEN_MULTIPLAYER_PROTOCOL_HALO2 = 0xE41F,
	UI_TEXT_TOKEN_GAME_PLAYER_COUNT_HALO2 = 0xE425,
	/* K parse_active_multiplayer_protocol: System Link's custom game */
	UI_TEXT_PROTOCOL_SYSTEM_LINK_CUSTOM_GAME_HALO2 = 0x120005C3,
	/* K parse_game_player_count: the counts shown, up to 16 */
	UI_SHOWN_PLAYER_LIMIT_HALO2 = 16,
	/* K ui_definition_lookups.cpp k_ui_subtitle_count */
	UI_SUBTITLE_COUNT_HALO2 = 25,
	/* K widget_groups.cpp e_widget_role: what a group's picture or text shows of its item */
	UI_WIDGET_ROLE_ITEM_TEXT_HALO2 = 0x0B000698,
	UI_WIDGET_ROLE_PLACEHOLDER_HALO2 = 0x0E00069B,
	UI_WIDGET_ROLE_COLOR_ICON_HALO2 = 0x1400069A,
	UI_WIDGET_ROLE_RANGE_ICON_HALO2 = 0x0900069C,
	/* K session_lobby_screen.cpp: the lobby's help at its foot */
	UI_TEXT_LOBBY_HELP_LEADER_HALO2 = 0x26000216,
	UI_TEXT_LOBBY_HELP_LEADER_WITH_TEAMS_HALO2 = 0x25000217,
	UI_TEXT_LOBBY_HELP_MEMBER_HALO2 = 0x1E000218,
	UI_TEXT_LOBBY_HELP_MEMBER_WITH_TEAMS_HALO2 = 0x1D000219,
	UI_TEXT_LOBBY_HELP_MEMBER_STARTING_HALO2 = 0x2000021A,
	UI_TEXT_LOBBY_HELP_LEADER_STARTING_HALO2 = 0x2700021B,
	/* K session_lobby_screen.cpp and session_lobby.cpp: the lobby's status */
	UI_TEXT_LOBBY_WAITING_FOR_LEADER_HALO2 = 0x100001ED,
	UI_TEXT_LOBBY_STARTING_FOR_LEADER_HALO2 = 0x200001F0,
	UI_TEXT_LOBBY_STARTING_FOR_MEMBER_HALO2 = 0x2B00020B,
	UI_TEXT_LOBBY_LOADING_MAP_HALO2 = 0x0A000208,
	UI_TEXT_LOBBY_NO_PARTY_HALO2 = 0x0A0001E3,
	UI_TEXT_LOBBY_NOT_IN_LOBBY_HALO2 = 0x0B0001E4,
	UI_TEXT_LOBBY_MAP_FAILED_ELSEWHERE_HALO2 = 0x11000209,
	UI_TEXT_LOBBY_MAP_FAILED_HERE_HALO2 = 0x190007BB,
	UI_TEXT_LOBBY_READY_HALO2 = 0x240001EF
};

/* K c_squad_browser_list::bind_item_row (@retail 0x252c6a): the state label
by K e_session_manager_state (none, pre-game, matchmaking, start, in game,
post-game; the match states share them) and privacy (public, invite only,
closed) */
static long const screens_halo2_squad_state_texts[6][3] =
{
	{ 0x9000238, 0xB00023F, 0xB000246 },
	{ 0x9000239, 0xB000240, 0xB000247 },
	{ 0x1000023A, 0x12000241, 0x12000248 },
	{ 0x1200023C, 0x14000243, 0x1400024A },
	{ 0xB00023D, 0xD000244, 0xD00024B },
	{ 0xD00023E, 0xF000245, 0xF00024C },
};

#define UI_SCREEN_LABEL_GRAY_HALO2 0.7f
#define UI_TEXT_PULSE_RADIANS_PER_MILLISECOND_HALO2 0.003f
#define UI_WIDGET_DEPTH_TOLERANCE_HALO2 0.001f
#define UI_DEFAULT_CURSOR_CHARACTER_HALO2 0x5F /* '_' */

/* ---------- structures */

/* K s_ui_transition_state */
struct ui_animation_halo2
{
	long type;
	struct widget_animation_key_halo2 const *keyframes;
	short keyframe_count;
	short keyframe_index;
	short direction;
	unsigned short kind_flags;
	long delay;
	long loop_mode;
	unsigned long start_time;
	unsigned long last_step_time;
	long cycle_time;
	real offset[3];
	real opacity;
};

/* K c_ui_text_base */
struct ui_text_halo2
{
	unsigned short characters[UI_TEXT_HALO2_CAPACITY];
	long font;
	real color[3];
	short flags; /* UI_TEXT_HALO2_..._FLAG */
	long style;
	long justification;
	unsigned long draw_flags;
	real scale;
	short cursor;
	short length;
	unsigned long cursor_update_time;
};

struct ui_screen_halo2;

/* K c_ui_widget and the kinds built on it, as one record */
struct ui_widget_halo2
{
	boolean in_use;
	short type; /* _ui_widget_halo2_... */
	short layer;
	short definition_index;
	short animation_index;
	long animation_delay_time;
	boolean is_drawable;
	boolean is_visible;
	struct widget_bounds_halo2 bounds;
	real color[3];
	struct ui_animation_halo2 animation;
	struct ui_widget_halo2 *parent;
	struct ui_widget_halo2 *child;
	struct ui_widget_halo2 *next;
	struct ui_screen_halo2 *screen; /* the screen at the root */
	/* labels and buttons */
	struct ui_text_halo2 text;
	short button_index;
	/* pictures (K c_ui_image) */
	struct bitmap_block_halo2 const *bitmap;
	short frame_index;
	real scroll_offset[2];
	unsigned long previous_frame_time;
	unsigned long image_start_time;
	/* lists (K c_ui_item_list) and rows (K c_ui_list_entry) */
	struct list_definition_halo2 const *list;
	long datum_index;
	boolean can_wrap_focus;
	/* K bitmap_widget_set_bitmap: a bitmap tag in place of the definition's
	(its first image), NONE for the definition's own */
	long bitmap_override;
};

/* K c_ui_screen */
struct ui_screen_halo2
{
	boolean in_use;
	long kind; /* _screen_kind_halo2_... */
	long screen_id;
	long window; /* _ui_window_halo2_... */
	long tag_index;
	short current_pane_index;
	boolean ignores_underlying_windows;
	unsigned short user_flags;
	struct ui_widget_halo2 *root;
	struct ui_widget_halo2 *title;
	struct ui_widget_halo2 *subtitle;
	struct ui_widget_halo2 *button; /* press start's */
	struct ui_widget_halo2 *list; /* the profile screen's, the main menu's, the browser's */
	struct ui_widget_halo2 *settings_button; /* the lobby's (its start button is button) */
	long countdown_seconds; /* the lobby's (K c_session_lobby_screen::countdown_seconds) */
	/* (ours) what the lobby last showed, for the log: its players (their names' sum), status and help */
	long lobby_shown_players;
	long lobby_status_text;
	long lobby_help_text;
	unsigned long lobby_shown_game; /* the game's caption (a sum of its text), for the log */
	/* the lobby's team choice of the machine's one player (K c_session_lobby_screen::teams[controller]) and
	whether the last update's game had teams (K was_team_game) */
	boolean team_selector_open;
	short team_choice;
	boolean was_team_game;
	boolean has_requested_search; /* the browser's (K c_network_squad_browser_screen::has_requested_search) */
	boolean settings_invalid; /* the lobby's (K c_session_lobby_screen::settings_invalid) */
	/* the list's records in order, for lists with more than their rows (K
	the list's record pool); none for the others */
	long records[UI_LIST_RECORD_LIMIT_HALO2];
	long record_count;
	long game_type; /* the variant list's (K c_custom_game_profile_screen::game_type, a saved type) */
	long shown_focus; /* (ours) the focused record last logged */
};

/* K c_channel_window */
struct ui_window_halo2
{
	struct ui_screen_halo2 *current;
	struct ui_screen_halo2 *next;
	struct ui_screen_halo2 *previous;
	struct ui_widget_halo2 *focus;
	boolean next_is_return;
	/* the menu background window (K c_menu_background_window) */
	long state;
	struct widget_animation_key_halo2 transition_keys[2];
};

/* K s_screen_sort_entry */
struct ui_sort_entry_halo2
{
	struct ui_widget_halo2 *widget;
	real depth;
	short layer;
};

/* ---------- globals */

static struct
{
	boolean active;
	boolean main_menu;
	unsigned long time_ms; /* K g_window_manager_time_ms */
	unsigned long opening_fade_start_time;
	real depth_range[3]; /* near, reference, far */
	struct ui_window_halo2 windows[NUMBER_OF_UI_WINDOWS_HALO2];
	struct ui_widget_halo2 widgets[UI_WIDGET_HALO2_LIMIT];
	struct ui_screen_halo2 screens[UI_SCREEN_HALO2_LIMIT];
	struct ui_screen_halo2 *removed[UI_SCREEN_HALO2_LIMIT];
	/* the Xbox's 640 by 480 window scaled to the view (ours) */
	long width;
	long height;
	real scale;
	real offset_x;
	real offset_y;
	long widgets_drawn;
	long widgets_waiting;
	long screens_opened;
	/* (ours) K g_player_slots, the sign-in alone: each controller's profile */
	struct
	{
		boolean signed_in;
		unsigned short name[UI_PROFILE_NAME_CAPACITY_HALO2];
	} player_slots[UI_PLAYER_SLOT_COUNT_HALO2];
} screens_halo2_globals;

/* ---------- private code: the interface tags */

/* K ui_shared_globals_get (@retail 0x1482e8): the main menu's, the
campaign's or multiplayer's shared globals by the map's type */
static struct ui_shared_globals_halo2 const *screens_halo2_shared_globals(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct cache_file_halo2_header const *header = cache_files_halo2_header();
	struct ui_tag_references_halo2 const *references;
	long tag_index;

	if (!globals || !header || globals->interface_tags.count <= 0)
		return NULL;
	references = TAG_BLOCK_HALO2_GET(&globals->interface_tags, 0, struct ui_tag_references_halo2 const);
	if (!references)
		return NULL;
	switch (header->type)
	{
	case _map_type_halo2_campaign:
		tag_index = references->campaign_shared_globals.index;
		break;
	case _map_type_halo2_multiplayer:
		tag_index = references->multiplayer_shared_globals.index;
		break;
	case _map_type_halo2_main_menu:
		tag_index = references->main_menu_shared_globals.index;
		break;
	default:
		tag_index = NONE;
		break;
	}
	return tag_index == NONE ? NULL :
		(struct ui_shared_globals_halo2 const *)cache_files_halo2_tag_get(UI_SHARED_GLOBALS_HALO2_GROUP_TAG, tag_index);
}

/* K ui_definition_get (@retail 0x148350) */
static struct ui_globals_definition_halo2 const *screens_halo2_ui_globals(
	void)
{
	struct ui_shared_globals_halo2 const *shared = screens_halo2_shared_globals();

	if (!shared || shared->ui_definition.index == NONE)
		return NULL;
	return (struct ui_globals_definition_halo2 const *)cache_files_halo2_tag_get(UI_GLOBALS_HALO2_GROUP_TAG,
		shared->ui_definition.index);
}

/* K ui_definition_get_skin (@retail 0x14837a) */
static struct list_skin_halo2 const *screens_halo2_skin(
	short index)
{
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();
	struct tag_reference_halo2 const *skin;

	if (!globals || index < 0 || index >= globals->skins.count)
		return NULL;
	skin = TAG_BLOCK_HALO2_GET(&globals->skins, index, struct tag_reference_halo2 const);
	if (!skin || skin->index == NONE)
		return NULL;
	return (struct list_skin_halo2 const *)cache_files_halo2_tag_get(SCREENS_HALO2_SKIN_GROUP_TAG, skin->index);
}

/* K ui_definition_find_screen_tag (@retail 0x148098) */
static long screens_halo2_find_screen_tag(
	long screen_id)
{
	struct ui_shared_globals_halo2 const *shared = screens_halo2_shared_globals();
	long i;

	if (!shared)
		return NONE;
	for (i = 0; i < shared->screens.count; i++)
	{
		struct tag_reference_halo2 const *reference =
			TAG_BLOCK_HALO2_GET(&shared->screens, i, struct tag_reference_halo2 const);
		struct screen_definition_halo2 const *definition;

		if (!reference || reference->index == NONE)
			continue;
		definition = (struct screen_definition_halo2 const *)cache_files_halo2_tag_get(SCREEN_DEFINITION_HALO2_GROUP_TAG,
			reference->index);
		if (definition && definition->screen_id == screen_id)
			return reference->index;
	}
	return NONE;
}

static struct screen_definition_halo2 const *screens_halo2_definition(
	struct ui_screen_halo2 const *screen)
{
	if (!screen || screen->tag_index == NONE)
		return NULL;
	return (struct screen_definition_halo2 const *)cache_files_halo2_tag_get(SCREEN_DEFINITION_HALO2_GROUP_TAG,
		screen->tag_index);
}

static struct screen_pane_halo2 const *screens_halo2_pane(
	struct ui_screen_halo2 const *screen,
	short pane_index)
{
	struct screen_definition_halo2 const *definition = screens_halo2_definition(screen);

	if (!definition || pane_index < 0 || pane_index >= definition->panes.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&definition->panes, pane_index, struct screen_pane_halo2 const);
}

/* K c_widget::screen_get_string (@retail 0x230134) */
static void screens_halo2_screen_get_string(
	struct ui_screen_halo2 const *screen,
	long string_handle,
	unsigned short *buffer)
{
	struct screen_definition_halo2 const *definition = screens_halo2_definition(screen);

	buffer[0] = 0;
	if (string_handle != NONE && definition)
		strings_halo2_copy(definition->string_list.index, string_handle, buffer);
}

/* K ui_definition_get_subtitle_text: the subtitle's string id by its
number, in the interface globals' strings */
static void screens_halo2_subtitle_text(
	long subtitle_type,
	unsigned short *buffer)
{
	static long const string_ids[UI_SUBTITLE_COUNT_HALO2] =
	{
		NONE, 0x0F0006CE, 0x110006CF, 0x100006D0, 0x130006D1, 0x110006D2, 0x0E0006D3, 0x180006D4, 0x090006D5,
		0x080006D6, 0x1A0006D7, 0x180006D8, 0x080006D9, 0x080006DA, 0x230006DB, 0x250006DC, 0x240006DD, 0x1C0006DE,
		NONE, NONE, NONE, NONE, NONE, NONE, NONE
	};
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();

	buffer[0] = 0;
	if (globals && subtitle_type > 0 && subtitle_type < UI_SUBTITLE_COUNT_HALO2 && string_ids[subtitle_type] != NONE)
		strings_halo2_copy(globals->string_list.index, string_ids[subtitle_type], buffer);
}

static struct bitmap_element_halo2 const *screens_halo2_bitmap_element(
	long tag_index,
	long bitmap_index)
{
	struct bitmap_tag_halo2 const *tag;

	if (tag_index == NONE || !cache_files_halo2_tag_is_group(tag_index, SCREENS_HALO2_BITMAP_GROUP_TAG))
		return NULL;
	tag = (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(SCREENS_HALO2_BITMAP_GROUP_TAG, tag_index);
	if (!tag || bitmap_index < 0 || bitmap_index >= tag->bitmaps.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&tag->bitmaps, bitmap_index, struct bitmap_element_halo2 const);
}

static long screens_halo2_bitmap_count(
	long tag_index)
{
	struct bitmap_tag_halo2 const *tag;

	if (tag_index == NONE || !cache_files_halo2_tag_is_group(tag_index, SCREENS_HALO2_BITMAP_GROUP_TAG))
		return 0;
	tag = (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(SCREENS_HALO2_BITMAP_GROUP_TAG, tag_index);
	return tag ? tag->bitmaps.count : 0;
}

/* ---------- private code: text */

static void screens_halo2_text_set(
	struct ui_text_halo2 *text,
	unsigned short const *string)
{
	long i;

	for (i = 0; string && string[i] && i < UI_TEXT_HALO2_CAPACITY - 1; i++)
		text->characters[i] = string[i];
	text->characters[i] = 0;
	/* K c_ui_text_base::update_length: a typed-out text starts again */
	text->length = (short)i;
	if (text->cursor != NONE)
		text->cursor = 0;
}

/* K c_ui_text_base::c_ui_text_base and setup (@retail 0x22cd0a) */
static void screens_halo2_text_setup(
	struct ui_text_halo2 *text,
	unsigned short const *string,
	long font,
	real const *color,
	short flags,
	long justification)
{
	text->cursor = NONE;
	screens_halo2_text_set(text, string);
	text->font = font;
	memcpy(text->color, color, sizeof(text->color));
	text->flags = flags;
	text->style = NONE;
	text->justification = justification;
}

/* K user_interface_text_parser.cpp's last shown values: a token without a
value now shows the one before (K g_parse_last_*) */
static struct
{
	unsigned short map_name[NETWORK_HALO2_LOBBY_NAME_LENGTH];
	unsigned short variant_name[NETWORK_HALO2_LOBBY_NAME_LENGTH];
	unsigned short leader_name[NETWORK_HALO2_LOBBY_NAME_LENGTH];
	long protocol_name_id;
	long player_count;
} screens_halo2_parse_last;

static void screens_halo2_ui_string(
	long string_id,
	unsigned short *buffer)
{
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();

	buffer[0] = 0;
	if (globals && string_id)
		strings_halo2_copy(globals->string_list.index, string_id, buffer);
}

/* one token's text (K g_ui_text_substitutions_table's procedures); false
for a character that is no token of ours */
static boolean screens_halo2_parse_token(
	unsigned short token,
	unsigned short *buffer)
{
	/* K parse_game_player_count: the numbers 0 to 16 as the interface's strings */
	static long const numbers[UI_SHOWN_PLAYER_LIMIT_HALO2 + 1] =
	{
		0x100030A, 0x100030B, 0x100030C, 0x100030D, 0x100030E, 0x100030F, 0x1000310, 0x1000311, 0x1000312,
		0x1000313, 0x2000314, 0x2000315, 0x2000316, 0x2000317, 0x2000318, 0x2000319, 0x200031A
	};
	unsigned short name[NETWORK_HALO2_LOBBY_NAME_LENGTH];
	long count;

	buffer[0] = 0;
	switch (token)
	{
	case UI_TEXT_TOKEN_BUILD_NUMBER_HALO2:
		/* K: expands to nothing */
		return TRUE;
	case UI_TEXT_TOKEN_MAP_NAME_HALO2:
		/* K parse_mapname (@retail 0x22d5a7): the session's map by the map
		list, else the menus' campaign level, else the last name. (Ours: no
		campaign levels yet) */
	{
		int32_t campaign_id, map_id;

		if (network_halo2_lobby_get_map(&campaign_id, &map_id, NULL) && campaign_id == NONE)
		{
			unsigned short const *level_name = levels_halo2_multiplayer_name(levels_halo2_find_multiplayer(map_id));

			if (level_name)
			{
				long i;

				for (i = 0; i < NETWORK_HALO2_LOBBY_NAME_LENGTH - 1 && level_name[i]; i++)
					screens_halo2_parse_last.map_name[i] = level_name[i];
				screens_halo2_parse_last.map_name[i] = 0;
			}
		}
		memcpy(buffer, screens_halo2_parse_last.map_name, sizeof(screens_halo2_parse_last.map_name));
		return TRUE;
	}
	case UI_TEXT_TOKEN_VARIANT_NAME_HALO2:
		/* K parse_variant (@retail 0x22d503): the session's variant's name */
		if (network_halo2_lobby_get_variant_name(name))
			memcpy(screens_halo2_parse_last.variant_name, name, sizeof(name));
		memcpy(buffer, screens_halo2_parse_last.variant_name, sizeof(screens_halo2_parse_last.variant_name));
		return TRUE;
	case UI_TEXT_TOKEN_PARTY_LEADER_HALO2:
		/* K parse_leader (@retail 0x22d82f) */
		if (network_halo2_lobby_get_leader_name(name))
			memcpy(screens_halo2_parse_last.leader_name, name, sizeof(name));
		memcpy(buffer, screens_halo2_parse_last.leader_name, sizeof(screens_halo2_parse_last.leader_name));
		return TRUE;
	case UI_TEXT_TOKEN_MULTIPLAYER_PROTOCOL_HALO2:
		/* K parse_active_multiplayer_protocol (@retail 0x22d93b): the
		lobby's mode; (ours) a party is always System Link's custom game */
		if (network_halo2_lobby_menu_state() != _network_halo2_session_menu_none)
			screens_halo2_parse_last.protocol_name_id = UI_TEXT_PROTOCOL_SYSTEM_LINK_CUSTOM_GAME_HALO2;
		screens_halo2_ui_string(screens_halo2_parse_last.protocol_name_id, buffer);
		return TRUE;
	case UI_TEXT_TOKEN_GAME_PLAYER_COUNT_HALO2:
		/* K parse_game_player_count (@retail 0x22dad1): the party's players
		(ours: no match count apart from it), up to 16; none keeps the last */
		count = network_halo2_lobby_player_count();
		if (count > UI_SHOWN_PLAYER_LIMIT_HALO2)
			count = UI_SHOWN_PLAYER_LIMIT_HALO2;
		if (count > 0)
			screens_halo2_parse_last.player_count = count;
		screens_halo2_ui_string(numbers[screens_halo2_parse_last.player_count], buffer);
		return TRUE;
	}
	return FALSE;
}

/* K parse_text_substitutions (user_interface_text_parser.cpp @retail
0x22d2ee): the tokens in the private use range replaced by their text in
place, within the text's room; (ours) the map name, variant name, build
number, party leader, protocol and player count so far, the others are
left for the font to draw */
static void screens_halo2_parse_text_substitutions(
	unsigned short *string)
{
	unsigned short source[UI_TEXT_HALO2_CAPACITY];
	unsigned short replacement[UI_TEXT_HALO2_CAPACITY];
	long read, write = 0;

	for (read = 0; read < UI_TEXT_HALO2_CAPACITY - 1 && string[read]; read++)
		source[read] = string[read];
	source[read] = 0;
	for (read = 0; source[read] && write < UI_TEXT_HALO2_CAPACITY - 1; read++)
	{
		long i;

		if (!screens_halo2_parse_token(source[read], replacement))
		{
			string[write++] = source[read];
			continue;
		}
		for (i = 0; replacement[i] && write < UI_TEXT_HALO2_CAPACITY - 1; i++)
			string[write++] = replacement[i];
	}
	string[write] = 0;
}

/* (ours) K unicode_string_upper, for the Basic Latin and Latin-1 letters */
static void screens_halo2_string_upper(
	unsigned short *string)
{
	for (; *string; string++)
	{
		if ((*string >= 'a' && *string <= 'z') || (*string >= 0xE0 && *string <= 0xFE && *string != 0xF7))
			*string = (unsigned short)(*string - 0x20);
	}
}

/* ---------- private code: widgets */

static struct ui_widget_halo2 *screens_halo2_widget_new(
	short type,
	struct ui_screen_halo2 *screen)
{
	static real const white[3] = { 1.0f, 1.0f, 1.0f };
	long i;

	for (i = 0; i < UI_WIDGET_HALO2_LIMIT; i++)
	{
		struct ui_widget_halo2 *widget = &screens_halo2_globals.widgets[i];

		if (widget->in_use)
			continue;
		/* K c_ui_widget::c_ui_widget (@retail 0x22e27b): visible and white,
		with zero bounds and no animation */
		memset(widget, 0, sizeof(*widget));
		widget->in_use = TRUE;
		widget->type = type;
		widget->screen = screen;
		widget->is_drawable = TRUE;
		widget->is_visible = TRUE;
		widget->definition_index = NONE;
		widget->animation_index = NONE;
		widget->datum_index = NONE;
		widget->bitmap_override = NONE;
		widget->animation.opacity = 1.0f;
		widget->animation.direction = 1;
		memcpy(widget->color, white, sizeof(white));
		/* K c_ui_text_base::c_ui_text_base */
		widget->text.font = UI_INTERFACE_DEFAULT_FONT_HALO2;
		widget->text.style = NONE;
		widget->text.cursor = NONE;
		widget->text.draw_flags = TEXT_HALO2_WRAPS_FLAG;
		widget->text.justification = _text_justification_halo2_center;
		widget->text.scale = 1.0f;
		memcpy(widget->text.color, white, sizeof(white));
		return widget;
	}
	return NULL;
}

/* K c_ui_widget::add_child (@retail 0x22eb18): the last child */
static void screens_halo2_add_child(
	struct ui_widget_halo2 *parent,
	struct ui_widget_halo2 *widget)
{
	struct ui_widget_halo2 **link = &parent->child;

	while (*link)
		link = &(*link)->next;
	*link = widget;
	widget->parent = parent;
	widget->next = NULL;
}

static void screens_halo2_widget_free_tree(
	struct ui_widget_halo2 *widget)
{
	while (widget)
	{
		struct ui_widget_halo2 *next = widget->next;

		screens_halo2_widget_free_tree(widget->child);
		widget->in_use = FALSE;
		widget = next;
	}
}

/* K c_ui_widget::set_animation (@retail 0x22e89c) */
static void screens_halo2_set_animation(
	struct ui_widget_halo2 *widget,
	struct ui_animation_halo2 const *transition)
{
	struct ui_animation_halo2 *animation = &widget->animation;

	*animation = *transition;
	animation->direction = transition->direction >= 0 ? 1 : -1;
	animation->start_time = screens_halo2_globals.time_ms;
	animation->last_step_time = (unsigned long)transition->delay + screens_halo2_globals.time_ms;
	animation->offset[0] = animation->offset[1] = animation->offset[2] = 0.0f;
	animation->opacity = 1.0f;
}

static boolean screens_halo2_has_focus_in_subtree(
	struct ui_widget_halo2 const *widget);

/* K c_ui_widget::build_animation (@retail 0x22e65e) */
static void screens_halo2_build_animation(
	struct ui_widget_halo2 *widget,
	struct ui_animation_halo2 *animation,
	short index,
	long kind)
{
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();

	memset(animation, 0, sizeof(*animation));
	animation->type = kind;
	animation->direction = 1;
	animation->opacity = 1.0f;
	if (!globals)
		return;
	/* only opening animations wait for the widget's intro delay */
	if (kind > _widget_animation_halo2_open_on_return)
	{
		animation->kind_flags = (unsigned short)((kind > _widget_animation_halo2_close) * (1 << _animation_halo2_closing_bit) +
			(1 << _animation_halo2_closing_bit));
	}
	else
	{
		animation->kind_flags = 1 << _animation_halo2_opening_bit;
		animation->delay = widget->animation_delay_time;
	}
	animation->loop_mode = _animation_loop_halo2_none;
	if (widget->screen && widget->screen->kind == _screen_kind_halo2_background)
	{
		/* the background and its children fade as its window says (K
		c_menu_background_window::get_transition @retail 0x234d9e) */
		struct ui_window_halo2 *window = &screens_halo2_globals.windows[_ui_window_halo2_background];

		if (index != NONE)
		{
			animation->cycle_time = UI_MENU_BACKGROUND_TRANSITION_HALO2;
			animation->keyframe_count = 2;
			animation->keyframes = window->transition_keys;
		}
		animation->last_step_time = screens_halo2_globals.time_ms;
	}
	else if (widget->type == _ui_widget_halo2_list_row && kind == _widget_animation_halo2_idle)
	{
		/* a row has the animation of its list's skin */
		struct list_skin_halo2 const *skin = widget->parent && widget->parent->list ?
			screens_halo2_skin(widget->parent->list->skin_index) : NULL;
		long row_animation = screens_halo2_has_focus_in_subtree(widget) ? _list_item_halo2_gets_focus :
			_list_item_halo2_without_focus;
		struct list_item_animation_halo2 const *item = skin && row_animation < skin->item_animations.count ?
			TAG_BLOCK_HALO2_GET(&skin->item_animations, row_animation, struct list_item_animation_halo2 const) : NULL;

		if (item)
		{
			animation->keyframes = TAG_BLOCK_HALO2_GET(&item->keyframes, 0, struct widget_animation_key_halo2 const);
			animation->keyframe_count = (short)item->keyframes.count;
			animation->cycle_time = item->playback_time;
		}
	}
	else if (index >= 0 && index < globals->animations.count)
	{
		struct widget_animation_definition_halo2 const *definition =
			TAG_BLOCK_HALO2_GET(&globals->animations, index, struct widget_animation_definition_halo2 const);
		struct widget_animation_keys_halo2 const *keys = NULL;

		if (!definition)
			return;
		switch (kind)
		{
		case _widget_animation_halo2_open:
			keys = &definition->opening;
			animation->direction = 1;
			break;
		case _widget_animation_halo2_open_on_return:
			keys = &definition->replacing;
			animation->direction = -1;
			break;
		case _widget_animation_halo2_close_on_return:
			keys = &definition->opening;
			animation->direction = -1;
			break;
		case _widget_animation_halo2_close:
			keys = &definition->replacing;
			animation->direction = 1;
			break;
		case _widget_animation_halo2_idle:
			animation->keyframes = TAG_BLOCK_HALO2_GET(&definition->idle_keyframes, 0,
				struct widget_animation_key_halo2 const);
			animation->keyframe_count = (short)definition->idle_keyframes.count;
			switch (definition->idle_playback)
			{
			case _idle_playback_halo2_back_and_forth:
				animation->loop_mode = _animation_loop_halo2_back_and_forth;
				break;
			case _idle_playback_halo2_repeat:
				animation->loop_mode = _animation_loop_halo2_repeat;
				break;
			default:
				animation->loop_mode = _animation_loop_halo2_none;
				break;
			}
			animation->cycle_time = definition->idle_playback_time;
			break;
		}
		if (keys)
		{
			animation->keyframes = TAG_BLOCK_HALO2_GET(&keys->keyframes, 0, struct widget_animation_key_halo2 const);
			animation->keyframe_count = (short)keys->keyframes.count;
			animation->cycle_time = keys->playback_time;
			if (animation->direction < 0)
				animation->keyframe_index = animation->keyframe_count > 0 ? (short)(animation->keyframe_count - 1) : 0;
		}
	}
}

/* K c_ui_widget::start_animation (@retail 0x22e957) */
static void screens_halo2_start_animation(
	struct ui_widget_halo2 *widget,
	long kind)
{
	struct ui_animation_halo2 animation;
	struct ui_widget_halo2 *child;

	screens_halo2_build_animation(widget, &animation, widget->animation_index, kind);
	if (widget->type == _ui_widget_halo2_list_row)
	{
		/* K set_subtree_animation: a row shares its keyframes with everything in it */
		struct ui_widget_halo2 *stack[64];
		long count = 0;

		screens_halo2_set_animation(widget, &animation);
		for (child = widget->child; child && count < 64; child = child->next)
			stack[count++] = child;
		while (count > 0)
		{
			struct ui_widget_halo2 *item = stack[--count];

			screens_halo2_set_animation(item, &animation);
			for (child = item->child; child && count < 64; child = child->next)
				stack[count++] = child;
		}
		return;
	}
	screens_halo2_set_animation(widget, &animation);
	for (child = widget->child; child; child = child->next)
		screens_halo2_start_animation(child, kind);
}

static void screens_halo2_pause_animation_tree(
	struct ui_widget_halo2 *widget)
{
	struct ui_widget_halo2 *child;

	widget->animation.kind_flags |= 1 << _animation_halo2_paused_bit;
	for (child = widget->child; child; child = child->next)
		screens_halo2_pause_animation_tree(child);
}

static void screens_halo2_queue_removal(
	struct ui_screen_halo2 *screen);

/* K c_ui_widget::update (@retail 0x22e3cd): the keyframes stepped to the
time, the offset and opacity between two of them; a closing screen queues
its removal at the end, an opening one goes idle */
static void screens_halo2_widget_update(
	struct ui_widget_halo2 *widget,
	unsigned long time)
{
	struct ui_animation_halo2 *animation = &widget->animation;
	unsigned short flags = animation->kind_flags;
	boolean is_screen = widget->type == _ui_widget_halo2_screen;
	boolean start_idle = FALSE;
	boolean remove_screen = FALSE;

	if (animation->keyframe_count > 0 && animation->cycle_time > 0 && animation->keyframes &&
		animation->last_step_time <= screens_halo2_globals.time_ms)
	{
		long frame_time = animation->keyframe_count > 1 ? animation->cycle_time / (animation->keyframe_count - 1) :
			animation->cycle_time;
		unsigned long next_time;
		long elapsed;

		if (frame_time <= 0)
			frame_time = 1;
		next_time = animation->last_step_time + (unsigned long)frame_time;
		elapsed = (long)(time - animation->last_step_time);
		while (time >= next_time)
		{
			short frame = (short)(animation->keyframe_index + animation->direction);

			remove_screen = FALSE;
			if (frame < 0 || frame == animation->keyframe_count)
			{
				remove_screen = (flags & (1 << _animation_halo2_closing_bit)) && is_screen;
				if (remove_screen)
					break;
				start_idle = is_screen &&
					((flags & (1 << _animation_halo2_opening_bit)) || (flags & (1 << _animation_halo2_closing_bit)));
				switch (animation->loop_mode)
				{
				case _animation_loop_halo2_repeat:
					frame = frame < 0 ? (short)(animation->keyframe_count - 1) : 0;
					break;
				case _animation_loop_halo2_none:
					frame = animation->keyframe_index;
					break;
				default:
					animation->direction = (short)-animation->direction;
					frame = animation->keyframe_index;
					break;
				}
				if (start_idle)
					break;
			}
			if (!(flags & (1 << _animation_halo2_paused_bit)))
				animation->keyframe_index = frame;
			next_time += (unsigned long)frame_time;
			animation->last_step_time = time;
			elapsed -= frame_time;
		}
		if (!remove_screen)
		{
			short next = (short)(animation->keyframe_index + animation->direction);
			struct widget_animation_key_halo2 const *from;
			struct widget_animation_key_halo2 const *to;
			real t;
			long i;

			if (next < 0 || next == animation->keyframe_count)
			{
				switch (animation->loop_mode)
				{
				case _animation_loop_halo2_none:
					next = animation->keyframe_index;
					break;
				case _animation_loop_halo2_repeat:
					if (next < 0)
					{
						animation->keyframe_index = (short)(animation->keyframe_count - 1);
						next = (short)(animation->keyframe_index - 1);
					}
					else
					{
						animation->keyframe_index = 0;
						next = 1;
					}
					break;
				case _animation_loop_halo2_back_once:
					if (next < 0)
					{
						next = animation->keyframe_index;
						break;
					}
					/* fall through */
				default:
					animation->direction = (short)-animation->direction;
					next = (short)(animation->keyframe_index + animation->direction);
					break;
				}
			}
			if (next < 0 || next >= animation->keyframe_count)
				next = animation->keyframe_index;
			if (elapsed < 1)
				elapsed = 1;
			t = (real)elapsed / (real)frame_time;
			from = &animation->keyframes[animation->keyframe_index];
			to = &animation->keyframes[next];
			for (i = 0; i < 3; i++)
				animation->offset[i] = from->offset[i] + (to->offset[i] - from->offset[i]) * t;
			animation->opacity = from->opacity + (to->opacity - from->opacity) * t;
		}
	}
	else
	{
		remove_screen = (flags & (1 << _animation_halo2_closing_bit)) && is_screen;
		start_idle = is_screen && ((flags & (1 << _animation_halo2_opening_bit)) ||
			(flags & (1 << _animation_halo2_closing_bit)));
	}
	/* only a screen at the root of the tree queues itself for removal */
	if (remove_screen && widget->parent)
		remove_screen = FALSE;
	if (remove_screen)
		screens_halo2_queue_removal(widget->screen);
	else if (start_idle)
		screens_halo2_start_animation(widget, _widget_animation_halo2_idle);
}

/* K c_ui_image::update_tree (settings_and_options_screens.cpp @retail
0x2b0328): the frame by the definition's rate, the size of the frame shown,
and the scroll offsets, each wrapping between 0 and 1; (ours) the progress
bars' fill waits */
static void screens_halo2_image_update(
	struct ui_widget_halo2 *widget)
{
	struct bitmap_block_halo2 const *block = widget->bitmap;
	unsigned long now = screens_halo2_globals.time_ms;
	unsigned long frame_duration;
	real seconds;
	long i;

	if (block && !(block->flags & FLAG(_bitmap_block_halo2_progress_bar_bit)) && block->bitmap.index != NONE)
	{
		struct bitmap_element_halo2 const *shown;
		long count = screens_halo2_bitmap_count(block->bitmap.index);

		frame_duration = block->frames_per_second >= 0.001f ? (unsigned long)(1000.0f / block->frames_per_second) : 0;
		if (frame_duration > 0 && count > 0)
			widget->frame_index = (short)(((now - widget->image_start_time) / frame_duration) % (unsigned long)count);
		shown = screens_halo2_bitmap_element(block->bitmap.index, widget->frame_index);
		if (shown)
		{
			widget->bounds.right = (short)(widget->bounds.left + shown->width);
			widget->bounds.bottom = (short)(widget->bounds.top - shown->height);
		}
	}
	if (block)
	{
		seconds = widget->previous_frame_time > 0 ? (real)(now - widget->previous_frame_time) * 0.001f : 0.0f;
		widget->scroll_offset[0] += block->scroll_speed_x * seconds;
		widget->scroll_offset[1] += block->scroll_speed_y * seconds;
		for (i = 0; i < 2; i++)
		{
			while (widget->scroll_offset[i] > 1.0f)
				widget->scroll_offset[i] -= 1.0f;
			while (widget->scroll_offset[i] < 0.0f)
				widget->scroll_offset[i] += 1.0f;
		}
	}
	widget->previous_frame_time = now;
}

/* K c_ui_widget::update_tree (@retail 0x22e391) */
static void screens_halo2_update_tree(
	struct ui_widget_halo2 *widget)
{
	struct ui_widget_halo2 *child;

	screens_halo2_widget_update(widget, screens_halo2_globals.time_ms);
	for (child = widget->child; child; child = child->next)
		screens_halo2_update_tree(child);
	if (widget->type == _ui_widget_halo2_image)
		screens_halo2_image_update(widget);
}

/* K c_ui_widget::can_render (@retail 0x22e3b4) */
static boolean screens_halo2_can_render(
	struct ui_widget_halo2 const *widget)
{
	return widget->is_drawable && widget->is_visible && widget->animation.last_step_time <= screens_halo2_globals.time_ms;
}

/* K c_ui_widget::get_bounds (@retail 0x22e9c6) */
static void screens_halo2_get_bounds(
	struct ui_widget_halo2 const *widget,
	struct widget_bounds_halo2 *bounds)
{
	short x = (short)widget->animation.offset[0];
	short y = (short)widget->animation.offset[1];

	*bounds = widget->bounds;
	bounds->left = (short)(bounds->left + x);
	bounds->right = (short)(bounds->right + x);
	bounds->top = (short)(bounds->top + y);
	bounds->bottom = (short)(bounds->bottom + y);
}

/* K widget_get_child_bounds (@retail 0x2bafa4), images and emblems that
their definitions leave out excluded */
static void screens_halo2_child_bounds(
	struct ui_widget_halo2 const *widget,
	struct widget_bounds_halo2 *bounds)
{
	struct ui_widget_halo2 const *child;

	bounds->left = 0x7FFF;
	bounds->right = -0x8000;
	bounds->top = -0x8000;
	bounds->bottom = 0x7FFF;
	for (child = widget->child; child; child = child->next)
	{
		struct widget_bounds_halo2 child_bounds;

		if (child->type == _ui_widget_halo2_image && child->bitmap &&
			(child->bitmap->flags & FLAG(_bitmap_block_halo2_excluded_from_bounds_bit)))
		{
			continue;
		}
		screens_halo2_get_bounds(child, &child_bounds);
		if (child_bounds.left < bounds->left)
			bounds->left = child_bounds.left;
		if (child_bounds.right > bounds->right)
			bounds->right = child_bounds.right;
		if (child_bounds.top > bounds->top)
			bounds->top = child_bounds.top;
		if (child_bounds.bottom < bounds->bottom)
			bounds->bottom = child_bounds.bottom;
	}
	if ((short)(bounds->right - bounds->left) < 0 || (short)(bounds->top - bounds->bottom) < 0)
	{
		bounds->top = 0;
		bounds->left = 0;
	}
}

static boolean screens_halo2_has_focus_in_subtree(
	struct ui_widget_halo2 const *widget)
{
	struct ui_widget_halo2 const *focus;

	if (!widget->screen)
		return FALSE;
	for (focus = screens_halo2_globals.windows[widget->screen->window].focus; focus; focus = focus->parent)
	{
		if (focus == widget)
			return TRUE;
	}
	return FALSE;
}

/* K c_ui_image::c_ui_image (widget_groups.cpp): a picture at its
definition's top left, the size of its bitmap's first image */
static struct ui_widget_halo2 *screens_halo2_add_bitmap(
	struct ui_widget_halo2 *parent,
	struct bitmap_block_halo2 const *definition)
{
	struct ui_widget_halo2 *widget = screens_halo2_widget_new(_ui_widget_halo2_image, parent->screen);
	struct bitmap_element_halo2 const *first;

	if (!widget)
		return NULL;
	widget->bitmap = definition;
	widget->image_start_time = screens_halo2_globals.time_ms;
	widget->animation_index = (short)(definition->animation_index - 1);
	first = screens_halo2_bitmap_element(definition->bitmap.index, 0);
	if (definition->flags & FLAG(_bitmap_block_halo2_progress_bar_bit))
	{
		widget->bounds.left = widget->bounds.right = definition->x;
		widget->bounds.top = definition->y;
		widget->bounds.bottom = definition->progress_bottom;
	}
	else if (first)
	{
		widget->bounds.top = definition->y;
		widget->bounds.left = definition->x;
		widget->bounds.right = (short)(definition->x + first->width);
		widget->bounds.bottom = (short)(definition->y - first->height);
	}
	if (definition->frame_index >= 0 && definition->frame_index < screens_halo2_bitmap_count(definition->bitmap.index))
		widget->frame_index = definition->frame_index;
	widget->layer = definition->layer;
	screens_halo2_add_child(parent, widget);
	return widget;
}

/* K widget_text_apply_definition (@retail 0x253765) */
static void screens_halo2_text_apply_definition(
	struct ui_widget_halo2 *widget,
	short definition_index,
	struct text_block_halo2 const *definition)
{
	unsigned short buffer[UI_TEXT_HALO2_CAPACITY];
	long justification;
	long font;
	short flags = 0;
	real color[3];

	widget->definition_index = definition_index;
	widget->animation_delay_time = definition->intro_delay;
	if (definition->flags & FLAG(_text_block_halo2_align_left_bit))
		justification = _text_justification_halo2_left;
	else if (definition->flags & FLAG(_text_block_halo2_align_right_bit))
		justification = _text_justification_halo2_right;
	else
		justification = _text_justification_halo2_center;
	if (definition->flags & FLAG(_text_block_halo2_pulses_bit))
		flags = UI_TEXT_HALO2_PULSES_FLAG;
	widget->animation_index = (short)(definition->animation_index - 1);
	widget->layer = definition->layer;
	font = (definition->flags & FLAG(_text_block_halo2_typed_out_bit)) ? UI_DEFAULT_LABEL_FONT_HALO2 : definition->font;
	color[0] = definition->color[1];
	color[1] = definition->color[2];
	color[2] = definition->color[3];
	screens_halo2_screen_get_string(widget->screen, definition->string_handle, buffer);
	widget->bounds = definition->bounds;
	screens_halo2_text_setup(&widget->text, buffer, font, color, flags, justification);
	if (definition->flags & FLAG(_text_block_halo2_typed_out_bit))
	{
		struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();

		widget->text.flags |= UI_TEXT_HALO2_NO_SHADOW_FLAG;
		if (globals)
			widget->text.scale = globals->typewriter_text_scale;
		widget->text.cursor = 0;
	}
}

/* K widget_text_set_style (@retail 0x2538a6) */
static void screens_halo2_text_set_style(
	struct ui_widget_halo2 *widget,
	short animation_index,
	short font,
	unsigned long flags,
	real const *argb,
	struct widget_bounds_halo2 const *bounds)
{
	struct text_block_halo2 definition;

	memset(&definition, 0, sizeof(definition));
	definition.flags = flags;
	definition.animation_index = animation_index;
	memcpy(definition.color, argb, sizeof(definition.color));
	definition.string_handle = NONE;
	definition.font = font;
	definition.bounds = *bounds;
	screens_halo2_text_apply_definition(widget, NONE, &definition);
}

/* K screen_add_text_widget (@retail 0x22f9bf) */
static struct ui_widget_halo2 *screens_halo2_add_text(
	struct ui_widget_halo2 *parent,
	short definition_index,
	struct text_block_halo2 const *definition)
{
	struct ui_widget_halo2 *widget = screens_halo2_widget_new(_ui_widget_halo2_label, parent->screen);

	if (!widget)
		return NULL;
	screens_halo2_add_child(parent, widget);
	screens_halo2_text_apply_definition(widget, definition_index, definition);
	return widget;
}

/* K widget_button_apply_definition (@retail 0x253cff): the button's entry
in the first pane */
static void screens_halo2_button_apply_definition(
	struct ui_widget_halo2 *button)
{
	static real const white[3] = { 1.0f, 1.0f, 1.0f };
	struct screen_pane_halo2 const *pane = screens_halo2_pane(button->screen, 0);
	struct button_block_halo2 const *definition = pane && button->button_index >= 0 &&
		button->button_index < pane->buttons.count ?
		TAG_BLOCK_HALO2_GET(&pane->buttons, button->button_index, struct button_block_halo2 const) : NULL;
	unsigned short buffer[UI_TEXT_HALO2_CAPACITY];
	long justification = _text_justification_halo2_center;
	long font = UI_DEFAULT_LABEL_FONT_HALO2;
	short flags = 0;
	real const *color = white;

	buffer[0] = 0;
	if (definition)
	{
		if (definition->flags & FLAG(_text_block_halo2_align_left_bit))
			justification = _text_justification_halo2_left;
		else if (definition->flags & FLAG(_text_block_halo2_align_right_bit))
			justification = _text_justification_halo2_right;
		if (definition->flags & FLAG(_text_block_halo2_pulses_bit))
			flags = UI_TEXT_HALO2_PULSES_FLAG;
		button->bounds = definition->bounds;
		button->animation_index = (short)(definition->animation_index - 1);
		button->animation_delay_time = definition->intro_delay;
		button->layer = definition->layer;
		screens_halo2_screen_get_string(button->screen, definition->string_handle, buffer);
		color = definition->color;
		font = definition->font;
		button->definition_index = button->button_index;
	}
	screens_halo2_text_setup(&button->text, buffer, font, color, flags, justification);
}

/* K widget_group_build_children (widget_groups.cpp) for a list's row: the
skin's pictures and texts from the row's top left */
static void screens_halo2_row_build_children(
	struct ui_widget_halo2 *row,
	struct list_skin_halo2 const *skin,
	short x,
	short y)
{
	long i;

	for (i = 0; i < skin->bitmaps.count; i++)
	{
		struct bitmap_block_halo2 const *definition =
			TAG_BLOCK_HALO2_GET(&skin->bitmaps, i, struct bitmap_block_halo2 const);
		struct ui_widget_halo2 *bitmap = definition ? screens_halo2_add_bitmap(row, definition) : NULL;

		if (bitmap)
		{
			struct widget_bounds_halo2 bounds;
			short height;

			screens_halo2_get_bounds(bitmap, &bounds);
			height = (short)(bounds.bottom - bounds.top >= 0 ? bounds.bottom - bounds.top : bounds.top - bounds.bottom);
			bounds.top = (short)(bounds.top + height + y);
			bounds.bottom = (short)(bounds.bottom + height + y);
			bounds.left = (short)(bounds.left + x);
			bounds.right = (short)(bounds.right + x);
			bitmap->bounds = bounds;
			bitmap->definition_index = (short)i;
		}
	}
	for (i = 0; i < skin->texts.count; i++)
	{
		struct text_block_halo2 const *definition = TAG_BLOCK_HALO2_GET(&skin->texts, i, struct text_block_halo2 const);
		struct ui_widget_halo2 *text = definition ? screens_halo2_add_text(row, (short)i, definition) : NULL;

		if (text)
		{
			/* K widget_group_add_text: the text starts empty */
			text->text.characters[0] = 0;
			text->text.length = 0;
			text->bounds.top = (short)(text->bounds.top + y);
			text->bounds.bottom = (short)(text->bounds.bottom + y);
			text->bounds.left = (short)(text->bounds.left + x);
			text->bounds.right = (short)(text->bounds.right + x);
		}
	}
}

/* K list_layout_items (@retail 0x24bc12): the rows' contents, each below
the one before */
static void screens_halo2_list_layout_items(
	struct ui_widget_halo2 *list)
{
	struct list_definition_halo2 const *definition = list->list;
	struct list_skin_halo2 const *skin;
	struct ui_widget_halo2 *item = list->child;
	short x, y, width = 0, height = 0;
	long i;

	list->can_wrap_focus = definition && (definition->flags & 1);
	list->animation_index = definition ? (short)(definition->animation_index - 1) : 0;
	list->animation_delay_time = definition ? definition->intro_delay : 0;
	if (!definition)
		return;
	skin = screens_halo2_skin(definition->skin_index);
	x = definition->x;
	y = definition->y;
	for (i = 0; i < definition->item_count && item; i++)
	{
		struct widget_bounds_halo2 extents;

		if (skin)
			screens_halo2_row_build_children(item, skin, x, y);
		item->animation_index = list->animation_index;
		item->animation_delay_time = list->animation_delay_time;
		screens_halo2_child_bounds(item, &extents);
		height = (short)(extents.top - extents.bottom);
		y = (short)(y - height);
		width = (short)(extents.right - extents.left);
		item = item->next;
	}
	list->bounds.left = x;
	list->bounds.right = (short)(x + width);
	list->bounds.top = y;
	list->bounds.bottom = (short)(i * height + y);
}

/* K c_widget_group::place (@retail 0x2afdbc) with screen_add_widget_group
(@retail 0x22fa7d): one cell of a grid, a group that builds its
definition's pictures and texts at the cell's place and starts hidden (K
c_widget_group::initialize @retail 0x2afea0) until an item fills it. The
definition has a list skin's layout (K s_widget_group_definition). (Ours:
the group's emblems and nested grids wait, and its bounds stay empty) */
static struct ui_widget_halo2 *screens_halo2_add_widget_group(
	struct ui_widget_halo2 *parent,
	long cell_index,
	struct widget_grid_block_halo2 const *grid)
{
	struct ui_widget_halo2 *group = screens_halo2_widget_new(_ui_widget_halo2_group, parent->screen);
	struct list_skin_halo2 const *definition;
	long rows, columns, row, column;

	if (!group)
		return NULL;
	screens_halo2_add_child(parent, group);
	group->datum_index = cell_index;
	group->is_visible = FALSE;
	definition = grid->group.index != NONE ?
		(struct list_skin_halo2 const *)cache_files_halo2_tag_get(grid->group.group_tag, grid->group.index) : NULL;
	if (!definition)
		return group;
	rows = grid->rows > 1 ? grid->rows : 1;
	columns = grid->columns > 1 ? grid->columns : 1;
	if (grid->order == UI_GRID_BY_COLUMNS_HALO2)
	{
		column = cell_index / rows;
		row = cell_index % rows;
	}
	else
	{
		row = cell_index / columns;
		column = cell_index % columns;
	}
	if (column < columns && row < rows)
		screens_halo2_row_build_children(group, definition, (short)(grid->x + grid->x_step * column),
			(short)(grid->y + grid->y_step * row));
	return group;
}

/* K screen_build_pane_widgets (@retail 0x22fc08): the pane's pictures, its
grids of groups, then its labels; (ours) emblems and models wait */
static void screens_halo2_build_pane_widgets(
	struct ui_screen_halo2 *screen)
{
	struct screen_pane_halo2 const *pane = screens_halo2_pane(screen, screen->current_pane_index);
	long i;

	if (!pane)
		return;
	for (i = 0; i < pane->bitmaps.count; i++)
	{
		struct bitmap_block_halo2 const *definition = TAG_BLOCK_HALO2_GET(&pane->bitmaps, i, struct bitmap_block_halo2 const);
		struct ui_widget_halo2 *bitmap = definition ? screens_halo2_add_bitmap(screen->root, definition) : NULL;

		if (bitmap)
			bitmap->definition_index = (short)i;
	}
	/* each cell its own group; all of a grid's keep the grid's index */
	for (i = 0; i < pane->widget_grids.count; i++)
	{
		struct widget_grid_block_halo2 const *grid =
			TAG_BLOCK_HALO2_GET(&pane->widget_grids, i, struct widget_grid_block_halo2 const);
		long cell;

		for (cell = 0; grid && cell < grid->count; cell++)
		{
			struct ui_widget_halo2 *group = screens_halo2_add_widget_group(screen->root, cell, grid);

			if (group)
				group->definition_index = (short)i;
		}
	}
	for (i = 0; i < pane->texts.count; i++)
	{
		struct text_block_halo2 const *definition = TAG_BLOCK_HALO2_GET(&pane->texts, i, struct text_block_halo2 const);

		if (definition)
			screens_halo2_add_text(screen->root, (short)i, definition);
	}
}

/* K screen_add_widget_set (@retail 0x22facd): the shared set's pictures,
numbered 0, -1, -2 */
static void screens_halo2_add_widget_set(
	struct ui_screen_halo2 *screen,
	short set_index)
{
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();
	struct widget_set_halo2 const *set;
	long i;

	if (!globals || set_index < 0 || set_index >= 32 || set_index >= globals->widget_sets.count)
		return;
	set = TAG_BLOCK_HALO2_GET(&globals->widget_sets, set_index, struct widget_set_halo2 const);
	if (!set)
		return;
	for (i = 0; i < set->bitmaps.count; i++)
	{
		struct bitmap_block_halo2 const *definition = TAG_BLOCK_HALO2_GET(&set->bitmaps, i, struct bitmap_block_halo2 const);
		struct ui_widget_halo2 *bitmap = definition ? screens_halo2_add_bitmap(screen->root, definition) : NULL;

		if (bitmap)
			bitmap->definition_index = (short)-i;
	}
}

/* K screen_initialize_title (@retail 0x22fda6) and screen_initialize_subtitle
(@retail 0x22ff53) */
static void screens_halo2_initialize_titles(
	struct ui_screen_halo2 *screen)
{
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();
	struct screen_definition_halo2 const *definition = screens_halo2_definition(screen);
	struct screen_pane_halo2 const *first_pane = screens_halo2_pane(screen, 0);
	short animation_index = first_pane ? (short)(first_pane->animation_index - 1) : NONE;
	unsigned short text[UI_TEXT_HALO2_CAPACITY];
	real color[4] = { 1.0f, UI_SCREEN_LABEL_GRAY_HALO2, UI_SCREEN_LABEL_GRAY_HALO2, UI_SCREEN_LABEL_GRAY_HALO2 };
	long set = 0;
	struct widget_bounds_halo2 bounds;

	if (definition)
	{
		if (definition->flags & FLAG(_screen_definition_halo2_title_set_3_bit))
			set = 3;
		else if (definition->flags & FLAG(_screen_definition_halo2_title_set_2_bit))
			set = 2;
		else if (definition->flags & FLAG(_screen_definition_halo2_title_set_1_bit))
			set = 1;
	}
	/* the title, unless the screen hides it */
	if (!definition || !(definition->flags & FLAG(_screen_definition_halo2_no_title_bit)))
	{
		long font = UI_DEFAULT_LABEL_FONT_HALO2;

		screen->title = screens_halo2_widget_new(_ui_widget_halo2_label, screen);
		if (screen->title)
		{
			bounds.left = -UI_SCREEN_LABEL_HALF_WIDTH_HALO2;
			bounds.right = UI_SCREEN_LABEL_HALF_WIDTH_HALO2;
			bounds.top = UI_DEFAULT_TITLE_TOP_HALO2;
			bounds.bottom = UI_DEFAULT_TITLE_BOTTOM_HALO2;
			text[0] = 0;
			screens_halo2_add_child(screen->root, screen->title);
			if (globals)
			{
				memcpy(color, globals->title_color, sizeof(color));
				if (definition)
				{
					font = globals->title_fonts[set];
					bounds = globals->title_bounds[set].title;
					screens_halo2_screen_get_string(screen, definition->title_string_id, text);
				}
			}
			screens_halo2_text_set_style(screen->title, animation_index, (short)font,
				FLAG(_text_block_halo2_align_left_bit), color, &bounds);
			screen->title->text.flags |= UI_TEXT_HALO2_UPPER_CASE_FLAG;
			screens_halo2_text_set(&screen->title->text, text);
			screen->title->layer = UI_FRONT_LAYER_HALO2;
		}
	}
	/* the subtitle */
	screen->subtitle = screens_halo2_widget_new(_ui_widget_halo2_label, screen);
	if (screen->subtitle)
	{
		color[0] = 1.0f;
		color[1] = color[2] = color[3] = UI_SCREEN_LABEL_GRAY_HALO2;
		bounds.left = -UI_SCREEN_LABEL_HALF_WIDTH_HALO2;
		bounds.right = UI_SCREEN_LABEL_HALF_WIDTH_HALO2;
		bounds.top = UI_DEFAULT_SUBTITLE_TOP_HALO2;
		bounds.bottom = UI_DEFAULT_SUBTITLE_BOTTOM_HALO2;
		text[0] = 0;
		screens_halo2_add_child(screen->root, screen->subtitle);
		if (globals)
		{
			memcpy(color, globals->title_color, sizeof(color));
			if (definition)
			{
				memcpy(color, definition->subtitle_color, sizeof(color));
				bounds = globals->title_bounds[set].subtitle;
				screens_halo2_subtitle_text(definition->subtitle_type, text);
			}
		}
		screens_halo2_text_set_style(screen->subtitle, animation_index, UI_DEFAULT_LABEL_FONT_HALO2,
			FLAG(_text_block_halo2_align_right_bit), color, &bounds);
		screens_halo2_text_set(&screen->subtitle->text, text);
		screen->subtitle->layer = UI_FRONT_LAYER_HALO2;
	}
}

/* K c_ui_screen::build (@retail 0x22f8df) with screen_build_current_pane
(@retail 0x22f6ca): the titles, the code's buttons or list attached to the
first pane, the pane's artwork and text, the shared set */
static void screens_halo2_build(
	struct ui_screen_halo2 *screen,
	struct ui_widget_halo2 *const *buttons,
	long button_count,
	struct ui_widget_halo2 *list)
{
	struct screen_definition_halo2 const *definition = screens_halo2_definition(screen);
	struct screen_pane_halo2 const *pane;

	screens_halo2_initialize_titles(screen);
	if (!definition)
		return;
	screen->ignores_underlying_windows =
		(definition->flags & FLAG(_screen_definition_halo2_ignores_underlying_windows_bit)) != 0;
	if (definition->panes.count <= 0)
		return;
	if (definition->panes.count == 1 || (definition->flags & FLAG(_screen_definition_halo2_dynamic_panes_bit)))
	{
		screen->current_pane_index = 0;
		pane = screens_halo2_pane(screen, 0);
		if (pane)
		{
			screen->root->animation_index = (short)(pane->animation_index - 1);
			if (button_count > 0 && pane->buttons.count > 0)
			{
				long i;

				/* K screen_build_current_pane: the layout's buttons the pane defines */
				for (i = 0; i < button_count && i < pane->buttons.count; i++)
				{
					if (!buttons[i])
						continue;
					screens_halo2_add_child(screen->root, buttons[i]);
					screens_halo2_button_apply_definition(buttons[i]);
				}
			}
			else if (list)
			{
				list->list = pane->lists.count > 0 ?
					TAG_BLOCK_HALO2_GET(&pane->lists, 0, struct list_definition_halo2 const) : NULL;
				screens_halo2_add_child(screen->root, list);
				screens_halo2_list_layout_items(list);
			}
			screens_halo2_build_pane_widgets(screen);
		}
	}
	screens_halo2_add_widget_set(screen, (short)(definition->widget_set - 1));
}

/* ---------- private code: screens and windows */

static struct ui_screen_halo2 *screens_halo2_screen_new(
	long kind,
	long screen_id,
	long window,
	unsigned short user_flags)
{
	long i;

	for (i = 0; i < UI_SCREEN_HALO2_LIMIT; i++)
	{
		struct ui_screen_halo2 *screen = &screens_halo2_globals.screens[i];

		if (screen->in_use)
			continue;
		memset(screen, 0, sizeof(*screen));
		screen->in_use = TRUE;
		screen->kind = kind;
		screen->screen_id = screen_id;
		screen->window = window;
		screen->user_flags = user_flags;
		screen->tag_index = screens_halo2_find_screen_tag(screen_id);
		screen->root = screens_halo2_widget_new(_ui_widget_halo2_screen, screen);
		if (!screen->root)
		{
			screen->in_use = FALSE;
			return NULL;
		}
		return screen;
	}
	return NULL;
}

static void screens_halo2_screen_free(
	struct ui_screen_halo2 *screen)
{
	long i;

	if (!screen || !screen->in_use)
		return;
	/* K c_network_squad_browser_screen::dispose (@retail 0x253319): the
	browser's share of the search closed */
	if (screen->kind == _screen_kind_halo2_squad_browser && screen->has_requested_search)
	{
		network_halo2_lobby_search_close();
		screen->has_requested_search = FALSE;
	}
	for (i = 0; i < NUMBER_OF_UI_WINDOWS_HALO2; i++)
	{
		struct ui_window_halo2 *window = &screens_halo2_globals.windows[i];

		if (window->current == screen)
			window->current = NULL;
		if (window->next == screen)
			window->next = NULL;
		if (window->previous == screen)
			window->previous = NULL;
		if (window->focus && window->focus->screen == screen)
			window->focus = NULL;
	}
	screens_halo2_widget_free_tree(screen->root);
	screen->in_use = FALSE;
}

/* K window_manager_queue_screen_removal */
static void screens_halo2_queue_removal(
	struct ui_screen_halo2 *screen)
{
	long i;

	for (i = 0; i < UI_SCREEN_HALO2_LIMIT; i++)
	{
		if (screens_halo2_globals.removed[i] == screen)
			return;
	}
	for (i = 0; i < UI_SCREEN_HALO2_LIMIT; i++)
	{
		if (!screens_halo2_globals.removed[i])
		{
			screens_halo2_globals.removed[i] = screen;
			return;
		}
	}
}

/* K c_channel_window::set_next (@retail 0x23519d) */
static void screens_halo2_set_next(
	struct ui_screen_halo2 *screen,
	boolean is_return)
{
	struct ui_window_halo2 *window = &screens_halo2_globals.windows[screen->window];

	if (window->next && window->next != screen)
		screens_halo2_screen_free(window->next);
	window->next = screen;
	window->next_is_return = is_return;
	screens_halo2_globals.screens_opened++;
}

/* K c_ui_widget::set_focus with the window's focus (channel_window_set_focus
@retail 0x23536a) */
static void screens_halo2_set_focus(
	struct ui_widget_halo2 *widget)
{
	screens_halo2_globals.windows[widget->screen->window].focus = widget;
}

/* ---------- private code: lists (K c_ui_item_list) */

/* K c_ui_widget::find_child (@retail 0x22edb8), not recursive, for a
label: the one with this index among the children that are labels */
static struct ui_widget_halo2 *screens_halo2_find_label(
	struct ui_widget_halo2 *widget,
	short index)
{
	struct ui_widget_halo2 *child;

	for (child = widget ? widget->child : NULL; child; child = child->next)
	{
		if (child->type == _ui_widget_halo2_label && index-- == 0)
			return child;
	}
	return NULL;
}

/* K c_ui_item_list::get_list_definition (@retail 0x24bbf3): the first
pane's list */
static struct list_definition_halo2 const *screens_halo2_list_definition(
	struct ui_screen_halo2 *screen)
{
	struct screen_pane_halo2 const *pane = screens_halo2_pane(screen, 0);

	return pane && pane->lists.count > 0 ? TAG_BLOCK_HALO2_GET(&pane->lists, 0, struct list_definition_halo2 const) : NULL;
}

/* K c_ui_item_list and its rows (K c_ui_list_entry), each without a
record: row_count of them, or (NONE) as many as the definition lays out
(K list_layout_items @retail 0x24bc12) */
static struct ui_widget_halo2 *screens_halo2_list_new(
	struct ui_screen_halo2 *screen,
	long row_count)
{
	struct list_definition_halo2 const *definition = screens_halo2_list_definition(screen);
	struct ui_widget_halo2 *list = screens_halo2_widget_new(_ui_widget_halo2_list, screen);
	long i;

	if (!list)
		return NULL;
	if (row_count == NONE)
		row_count = definition ? definition->item_count : 0;
	if (row_count > UI_LIST_ROW_LIMIT_HALO2)
		row_count = UI_LIST_ROW_LIMIT_HALO2;
	for (i = 0; i < row_count; i++)
	{
		struct ui_widget_halo2 *row = screens_halo2_widget_new(_ui_widget_halo2_list_row, screen);

		if (!row)
			break;
		screens_halo2_add_child(list, row);
	}
	return list;
}

static struct ui_widget_halo2 *screens_halo2_list_row(
	struct ui_widget_halo2 *list,
	long index)
{
	struct ui_widget_halo2 *row = list ? list->child : NULL;

	for (; row && index > 0; index--)
		row = row->next;
	return row;
}

/* a row's label from the screen's strings (K c_label_widget_base::widget_text_set_from_screen @retail 0x253b1a) */
static void screens_halo2_row_set_label_from_screen(
	struct ui_widget_halo2 *row,
	short label_index,
	long string_handle)
{
	struct ui_widget_halo2 *text = screens_halo2_find_label(row, label_index);
	unsigned short buffer[UI_TEXT_HALO2_CAPACITY];

	if (!text)
		return;
	screens_halo2_screen_get_string(row->screen, string_handle, buffer);
	screens_halo2_text_set(&text->text, buffer);
}

/* a row's label from a text (K c_ui_text_base::set_text) */
static void screens_halo2_row_set_label_text(
	struct ui_widget_halo2 *row,
	short label_index,
	unsigned short const *string)
{
	struct ui_widget_halo2 *text = screens_halo2_find_label(row, label_index);

	if (text && string)
		screens_halo2_text_set(&text->text, string);
}

static boolean screens_halo2_squad_get(
	long index,
	struct network_halo2_lobby_squad *squad);
static struct ui_widget_halo2 *screens_halo2_find_child(
	struct ui_widget_halo2 *widget,
	short type,
	long index);

/* K c_squad_setting_list::bind_item_row (@retail 0x2bb74f): the
setting's name by its code (list_item_set_table_text) */
static long screens_halo2_squad_setting_text(
	long setting)
{
	static long const texts[UI_SQUAD_SETTING_COUNT_HALO2][2] =
	{
		{ _squad_setting_halo2_map, 0x0A0005D3 },
		{ _squad_setting_halo2_game_type, 0x0E0005D4 },
		{ _squad_setting_halo2_level, 0x0C0005D5 },
		{ _squad_setting_halo2_difficulty, 0x110005D6 },
		{ _squad_setting_halo2_variant_rules, 0x0D00042A },
		{ _squad_setting_halo2_switch_to_campaign, 0x0E0005DB },
		{ _squad_setting_halo2_switch_to_custom_game, 0x120005DD },
		{ _squad_setting_halo2_switch_to_matchmaking, 0x130005DC },
		{ _squad_setting_halo2_playlist, 0x0D0005D8 },
	};
	long i;

	for (i = 0; i < UI_SQUAD_SETTING_COUNT_HALO2; i++)
	{
		if (texts[i][0] == setting)
			return texts[i][1];
	}
	return NONE;
}

/* K c_game_engine_variant_category_list::bind_item_row (@retail
0x2c5823): the game type's name by the row's code, and (ours, for the
variant list) the code's saved type */
static long screens_halo2_game_type_text(
	long code,
	long *file_type)
{
	static long const texts[UI_GAME_TYPE_ROW_COUNT_HALO2][3] =
	{
		{ _game_type_row_halo2_slayer, 0x0600010F, _saved_game_type_halo2_slayer },
		{ _game_type_row_halo2_king_of_the_hill, 0x04000237, _saved_game_type_halo2_king_of_the_hill },
		{ _game_type_row_halo2_oddball, 0x07000110, _saved_game_type_halo2_oddball },
		{ _game_type_row_halo2_juggernaut, 0x0A000113, _saved_game_type_halo2_juggernaut },
		{ _game_type_row_halo2_capture_the_flag, 0x03000439, _saved_game_type_halo2_capture_the_flag },
		{ _game_type_row_halo2_assault, 0x0700010E, _saved_game_type_halo2_assault },
		{ _game_type_row_halo2_territories, 0x0B000115, _saved_game_type_halo2_territories },
	};
	long i;

	for (i = 0; i < UI_GAME_TYPE_ROW_COUNT_HALO2; i++)
	{
		if (texts[i][0] == code)
		{
			if (file_type)
				*file_type = texts[i][2];
			return texts[i][1];
		}
	}
	/* K: any other code reads as Territories */
	if (file_type)
		*file_type = _saved_game_type_halo2_territories;
	return NONE;
}

/* K c_main_menu_list::bind_item_row (@retail 0x2307c8),
c_squad_browser_list::bind_item_row (@retail 0x252c6a),
c_squad_setting_list::bind_item_row, c_custom_game_maps_list::bind_item_row
(@retail 0x2c9ac4), c_game_engine_variant_category_list::bind_item_row and
c_saved_variant_menu::bind_item_row (@retail 0x2c9ff4): each row's labels
from its record; (ours) a row without a record shows nothing */
static void screens_halo2_list_bind_rows(
	struct ui_screen_halo2 *screen)
{
	static long const main_menu_texts[UI_MAIN_MENU_ROW_COUNT_HALO2] =
	{
		UI_TEXT_CAMPAIGN_HALO2, UI_TEXT_XBOX_LIVE_HALO2, UI_TEXT_SPLIT_SCREEN_HALO2, UI_TEXT_SYSTEM_LINK_HALO2,
		UI_TEXT_SETTINGS_HALO2
	};
	struct ui_widget_halo2 *row;

	for (row = screen->list ? screen->list->child : NULL; row; row = row->next)
	{
		struct ui_widget_halo2 *child;

		row->is_visible = row->datum_index != NONE;
		for (child = row->child; child; child = child->next)
		{
			if (child->type == _ui_widget_halo2_label)
			{
				child->text.characters[0] = 0;
				child->text.length = 0;
			}
		}
		if (row->datum_index == NONE)
			continue;
		switch (screen->kind)
		{
		case _screen_kind_halo2_main_menu:
			if (row->datum_index >= 0 && row->datum_index < UI_MAIN_MENU_ROW_COUNT_HALO2)
				screens_halo2_row_set_label_from_screen(row, 0, main_menu_texts[row->datum_index]);
			break;
		case _screen_kind_halo2_squad_browser:
			if (row->datum_index == UI_BROWSER_CREATE_DATUM_HALO2)
				screens_halo2_row_set_label_from_screen(row, UI_BROWSER_ROW_NAME_LABEL_HALO2, UI_TEXT_BROWSER_CREATE_SQUAD_HALO2);
			else
			{
				struct network_halo2_lobby_squad squad;

				if (screens_halo2_squad_get(row->datum_index, &squad))
				{
					long state = squad.state;

					screens_halo2_row_set_label_text(row, UI_BROWSER_ROW_NAME_LABEL_HALO2, squad.name);
					/* the match states (6 to 8) read as their party's */
					if (state >= 6 && state <= 8)
						state = state - 3;
					if (state >= 0 && state < 6 && squad.privacy >= 0 && squad.privacy < 3)
						screens_halo2_row_set_label_from_screen(row, UI_BROWSER_ROW_STATE_LABEL_HALO2,
							screens_halo2_squad_state_texts[state][squad.privacy]);
				}
			}
			break;
		case _screen_kind_halo2_squad_settings:
			screens_halo2_row_set_label_from_screen(row, 0, screens_halo2_squad_setting_text(row->datum_index));
			break;
		case _screen_kind_halo2_custom_game_maps:
			screens_halo2_row_set_label_text(row, 0,
				levels_halo2_multiplayer_name(levels_halo2_find_multiplayer(row->datum_index)));
			break;
		case _screen_kind_halo2_game_types:
			screens_halo2_row_set_label_from_screen(row, 0, screens_halo2_game_type_text(row->datum_index, NULL));
			break;
		case _screen_kind_halo2_variants:
		{
			struct game_variant_halo2 const *variant = game_variant_halo2_builtin_get(row->datum_index);
			struct ui_widget_halo2 *icon = screens_halo2_find_child(row, _ui_widget_halo2_image, UI_VARIANT_ROW_ICON_HALO2);

			if (variant)
				screens_halo2_row_set_label_text(row, 0, variant->name);
			if (icon)
				icon->is_visible = FALSE;
			break;
		}
		}
	}
}

/* K the squad browser's description of a search result */
static boolean screens_halo2_squad_get(
	long index,
	struct network_halo2_lobby_squad *squad)
{
	return index >= 0 && index != UI_BROWSER_CREATE_DATUM_HALO2 && network_halo2_lobby_search_get((int32_t)index, squad);
}

/* (ours) the next or previous row, for the list's moves */
static struct ui_widget_halo2 *screens_halo2_row_previous(
	struct ui_widget_halo2 *row)
{
	struct ui_widget_halo2 *previous = NULL, *each;

	for (each = row->parent ? row->parent->child : NULL; each && each != row; each = each->next)
		previous = each;
	return each ? previous : NULL;
}

static void screens_halo2_set_focus(
	struct ui_widget_halo2 *widget);

/* (ours) a record's place in its screen's list, NONE if it isn't there */
static long screens_halo2_list_record_position(
	struct ui_screen_halo2 const *screen,
	long datum)
{
	long i;

	if (datum == NONE)
		return NONE;
	for (i = 0; i < screen->record_count; i++)
	{
		if (screen->records[i] == datum)
			return i;
	}
	return NONE;
}

/* K list_assign_initial_records (@retail 0x24c0c4): the rows take the
records in order, the rows past them none */
static void screens_halo2_list_assign_initial_records(
	struct ui_screen_halo2 *screen)
{
	struct ui_widget_halo2 *row;
	long i;

	for (i = 0, row = screen->list ? screen->list->child : NULL; row; row = row->next, i++)
		row->datum_index = i < screen->record_count ? screen->records[i] : NONE;
}

/* K list_move_selection (@retail 0x24c1c5): the next or previous row; a
row without a record blocks the move, and the list's ends wrap when its
definition lets focus wrap. A list with records past its rows scrolls them
under the focused row at the rows' ends, and wraps to its first or last
records. The rows' focus animations follow (K list_notify_focus @retail
0x24c610). (Ours: a list without records, whose rows are all it has,
wraps at its last row; the move's sound waits for the menus' sounds; no
scroll arrows) */
static void screens_halo2_list_move_selection(
	struct ui_widget_halo2 *list,
	struct ui_widget_halo2 *focused,
	long step)
{
	struct ui_screen_halo2 *screen = list->screen;
	struct ui_widget_halo2 *target = NULL, *row;
	boolean records_moved = FALSE;

	if (!focused || focused->parent != list)
		return;
	if (step >= 0)
	{
		struct ui_widget_halo2 *next = focused->next;

		if (next)
		{
			if (next->datum_index != NONE)
				target = next;
			else if (list->can_wrap_focus && list->child && list->child->datum_index != NONE)
				target = list->child;
		}
		else if (screen->record_count > 0)
		{
			long position = screens_halo2_list_record_position(screen, focused->datum_index);

			if (position != NONE && position + 1 >= screen->record_count)
			{
				if (list->can_wrap_focus && list->child)
				{
					target = list->child;
					screens_halo2_list_assign_initial_records(screen);
					records_moved = TRUE;
				}
			}
			else if (position != NONE)
			{
				/* the records scroll up under the focus */
				for (row = list->child; row; row = row->next)
				{
					long at = screens_halo2_list_record_position(screen, row->datum_index);

					row->datum_index = at != NONE && at + 1 < screen->record_count ? screen->records[at + 1] : NONE;
				}
				records_moved = TRUE;
			}
		}
		else if (list->can_wrap_focus && list->child && list->child->datum_index != NONE)
			target = list->child;
	}
	else
	{
		struct ui_widget_halo2 *previous = screens_halo2_row_previous(focused);

		if (previous)
		{
			if (previous->datum_index != NONE)
				target = previous;
		}
		else if (screen->record_count > 0)
		{
			long position = screens_halo2_list_record_position(screen, focused->datum_index);

			if (position == 0 && list->can_wrap_focus)
			{
				/* the focus on the last filled row, the records filled backward from the last */
				long filled = 0, datum_position = screen->record_count - 1;

				for (row = list->child; row; row = row->next)
				{
					if (row->datum_index != NONE)
						filled++;
				}
				if (filled > 0)
				{
					target = screens_halo2_list_row(list, filled - 1);
					for (row = target; row && datum_position >= 0; row = screens_halo2_row_previous(row))
						row->datum_index = screen->records[datum_position--];
					records_moved = TRUE;
				}
			}
			else if (position != NONE && position > 0)
			{
				/* the records scroll down under the focus */
				for (row = list->child; row; row = row->next)
				{
					long at = screens_halo2_list_record_position(screen, row->datum_index);

					row->datum_index = at != NONE && at > 0 ? screen->records[at - 1] : NONE;
				}
				records_moved = TRUE;
			}
		}
		else if (list->can_wrap_focus)
		{
			for (row = list->child; row; row = row->next)
			{
				if (row->datum_index != NONE)
					target = row;
			}
		}
	}
	if (records_moved)
		screens_halo2_list_bind_rows(screen);
	if (!target || target == focused)
	{
		if (records_moved)
			screens_halo2_start_animation(focused, _widget_animation_halo2_idle);
		return;
	}
	screens_halo2_set_focus(target);
	screens_halo2_start_animation(focused, _widget_animation_halo2_idle);
	screens_halo2_start_animation(target, _widget_animation_halo2_idle);
}

/* the focused row of a screen's list, or NULL */
static struct ui_widget_halo2 *screens_halo2_list_focused_row(
	struct ui_screen_halo2 *screen)
{
	struct ui_widget_halo2 *focus = screens_halo2_globals.windows[screen->window].focus;

	return focus && screen->list && focus->parent == screen->list ? focus : NULL;
}

/* K network_squad_browser_rebuild_items (@retail 0x252ed8): the row for
creating a squad first, then the results that replied, this machine's own
left out; when the records change, the rows take them again in order and
the focus keeps its place */
static void screens_halo2_browser_rebuild_items(
	struct ui_screen_halo2 *screen)
{
	long records[UI_SESSION_MAXIMUM_PLAYERS_HALO2 + 1];
	long count = 0, i, focused_index = 0;
	int32_t index;
	boolean changed = FALSE;
	struct ui_widget_halo2 *row, *focused;

	if (!screen->list)
		return;
	records[count++] = UI_BROWSER_CREATE_DATUM_HALO2;
	for (index = network_halo2_lobby_search_next(NONE); index != NONE && count < (long)NUMBEROF(records);
		index = network_halo2_lobby_search_next(index))
	{
		struct network_halo2_lobby_squad squad;

		if (network_halo2_lobby_search_get(index, &squad) && !squad.own)
			records[count++] = index;
	}
	focused = screens_halo2_list_focused_row(screen);
	for (i = 0, row = screen->list->child; row; row = row->next, i++)
	{
		long datum = i < count ? records[i] : NONE;

		if (row == focused)
			focused_index = i;
		if (row->datum_index != datum)
			changed = TRUE;
		row->datum_index = datum;
	}
	if (!changed)
		return;
	screens_halo2_list_bind_rows(screen);
	if (focused_index >= count)
		focused_index = count - 1;
	row = screens_halo2_list_row(screen->list, focused_index);
	if (row && row != focused)
	{
		screens_halo2_set_focus(row);
		screens_halo2_start_animation(row, _widget_animation_halo2_idle);
		if (focused)
			screens_halo2_start_animation(focused, _widget_animation_halo2_idle);
	}
}

static boolean screens_halo2_session_lobby_has_valid_game(void);
static boolean screens_halo2_session_lobby_get_map(long *campaign_id, long *map_id);
static void screens_halo2_game_setup_load(struct ui_screen_halo2 *screen);

/* the screen's own load (K c_press_start_screen::load @retail 0x22f1f7,
c_menu_background_screen::load @retail 0x2b7289, c_screen_with_menu::load,
the profile list's rows) */
static void screens_halo2_screen_load(
	struct ui_screen_halo2 *screen)
{
	switch (screen->kind)
	{
	case _screen_kind_halo2_background:
		screens_halo2_build(screen, NULL, 0, NULL);
		screens_halo2_start_animation(screen->root, _widget_animation_halo2_idle);
		screens_halo2_pause_animation_tree(screen->root);
		break;
	case _screen_kind_halo2_press_start:
		/* K c_press_start_screen::load: everyone signed out */
		memset(screens_halo2_globals.player_slots, 0, sizeof(screens_halo2_globals.player_slots));
		screen->button = screens_halo2_widget_new(_ui_widget_halo2_button, screen);
		if (screen->button)
		{
			screen->button->button_index = 0;
			screen->button->text.draw_flags = TEXT_HALO2_WRAPS_FLAG;
		}
		screens_halo2_build(screen, &screen->button, 1, NULL);
		if (screen->button && screen->button->parent == screen->root)
			screens_halo2_set_focus(screen->button);
		break;
	case _screen_kind_halo2_profile_mode:
	{
		long i;

		/* K c_profile_mode_list: four rows; (ours) no saved profiles yet, so
		the list's one record is the row for a new profile */
		screen->list = screens_halo2_widget_new(_ui_widget_halo2_list, screen);
		if (!screen->list)
			break;
		for (i = 0; i < UI_PROFILE_MODE_ROW_COUNT_HALO2; i++)
		{
			struct ui_widget_halo2 *row = screens_halo2_widget_new(_ui_widget_halo2_list_row, screen);

			if (row)
			{
				row->datum_index = i == 0 ? 0 : NONE;
				screens_halo2_add_child(screen->list, row);
			}
		}
		screens_halo2_build(screen, NULL, 0, screen->list);
		for (i = 0; screen->list->child && i < UI_PROFILE_MODE_ROW_COUNT_HALO2; i++)
		{
			struct ui_widget_halo2 *row = screen->list->child;
			long k;

			for (k = 0; k < i && row; k++)
				row = row->next;
			if (!row)
				break;
			/* (ours) a row without a record shows nothing */
			row->is_visible = row->datum_index != NONE;
			if (row->datum_index != NONE)
			{
				/* K bind_item_row (@retail 0x24a09b): the new profile row's text */
				struct ui_widget_halo2 *text;

				for (text = row->child; text && text->type != _ui_widget_halo2_label; text = text->next);
				if (text)
				{
					unsigned short buffer[UI_TEXT_HALO2_CAPACITY];

					screens_halo2_screen_get_string(screen, UI_TEXT_NEW_PROFILE_HALO2, buffer);
					screens_halo2_text_set(&text->text, buffer);
					text->is_visible = TRUE;
				}
			}
		}
		/* K c_ui_item_list::initialize: focus on the first row */
		if (screen->list->child)
			screens_halo2_set_focus(screen->list->child);
		break;
	}
	case _screen_kind_halo2_lobby:
	{
		/* K c_session_lobby_screen::load (@retail 0x24fc53): the Start and
		Settings buttons, Start with the focus. (Ours: no entry checks of the
		game's settings, session_lobby_screen_enter; no panes but the first,
		the custom game's) */
		struct ui_widget_halo2 *buttons[2];

		screen->button = screens_halo2_widget_new(_ui_widget_halo2_button, screen);
		screen->settings_button = screens_halo2_widget_new(_ui_widget_halo2_button, screen);
		if (screen->button)
			screen->button->button_index = UI_LOBBY_BUTTON_START_HALO2;
		if (screen->settings_button)
			screen->settings_button->button_index = UI_LOBBY_BUTTON_SETTINGS_HALO2;
		buttons[0] = screen->button;
		buttons[1] = screen->settings_button;
		screen->countdown_seconds = NONE;
		screen->lobby_shown_players = NONE;
		screen->lobby_status_text = NONE;
		screen->lobby_help_text = NONE;
		screens_halo2_build(screen, buttons, 2, NULL);
		if (screen->button && screen->button->parent == screen->root)
			screens_halo2_set_focus(screen->button);
		/* K session_lobby_screen_enter (@retail 0x24fbea): outside
		matchmaking, a game that isn't valid is repaired at the next update */
		if (!screens_halo2_session_lobby_has_valid_game())
			screen->settings_invalid = TRUE;
		break;
	}
	case _screen_kind_halo2_main_menu:
	{
		/* K c_main_menu_screen (@retail 0x14756a) with its list of five
		records (K c_main_menu_list @retail 0x230738), and on_loaded (@retail
		0x230b32): the signed-in players' screen. (Ours: no saved preferences,
		so the first row has the focus where K restores the last choice) */
		struct ui_widget_halo2 *row;
		long i;

		screen->list = screens_halo2_list_new(screen, NONE);
		if (!screen->list)
			break;
		for (i = 0, row = screen->list->child; row; row = row->next, i++)
			row->datum_index = i < UI_MAIN_MENU_ROW_COUNT_HALO2 ? i : NONE;
		screens_halo2_build(screen, NULL, 0, screen->list);
		screens_halo2_list_bind_rows(screen);
		if (screen->list->child)
			screens_halo2_set_focus(screen->list->child);
		break;
	}
	case _screen_kind_halo2_squad_settings:
	case _screen_kind_halo2_custom_game_maps:
	case _screen_kind_halo2_game_types:
	case _screen_kind_halo2_variants:
		screens_halo2_game_setup_load(screen);
		break;
	case _screen_kind_halo2_signin:
		/* K c_4way_signin_screen::load (@retail 0x2524f8): one pane, no
		buttons or list */
		screens_halo2_build(screen, NULL, 0, NULL);
		break;
	case _screen_kind_halo2_squad_browser:
		/* K c_network_squad_browser_screen (@retail 0x253221) with its five
		rows (K c_squad_browser_list @retail 0x252b72), and on_loaded (@retail
		0x25329b): the search asked for once, the list's records from it */
		screen->list = screens_halo2_list_new(screen, UI_BROWSER_ROW_COUNT_HALO2);
		if (!screen->list)
			break;
		screens_halo2_build(screen, NULL, 0, screen->list);
		if (!screen->has_requested_search)
		{
			network_halo2_lobby_search_open();
			screen->has_requested_search = TRUE;
		}
		screens_halo2_browser_rebuild_items(screen);
		if (screen->list->child)
			screens_halo2_set_focus(screen->list->child);
		break;
	default:
		screens_halo2_build(screen, NULL, 0, NULL);
		break;
	}
}

/* K c_channel_window::update (@retail 0x234ebc) */
static void screens_halo2_window_update(
	struct ui_window_halo2 *window)
{
	if (window->next)
	{
		boolean is_returning = window->next_is_return;
		struct ui_screen_halo2 *next = window->next;

		screens_halo2_set_focus(next->root);
		screens_halo2_screen_load(next);
		platform_log("halo2 engine: screen %ld opens in window %ld%s", next->screen_id, (long)(window - screens_halo2_globals.windows),
			is_returning ? " (a return)" : "");
		screens_halo2_start_animation(next->root, is_returning ? _widget_animation_halo2_open_on_return :
			_widget_animation_halo2_open);
		if (window->current)
		{
			if (window->previous)
				screens_halo2_screen_free(window->previous);
			if (window->current)
			{
				window->previous = window->current;
				screens_halo2_start_animation(window->current->root, is_returning ?
					_widget_animation_halo2_close_on_return : _widget_animation_halo2_close);
			}
		}
		window->current = next;
		window->next = NULL;
		if (!window->focus || window->focus->screen != next)
			screens_halo2_set_focus(next->root);
	}
	if (window->current)
		screens_halo2_update_tree(window->current->root);
	if (window->previous)
		screens_halo2_update_tree(window->previous->root);
}

static boolean screens_halo2_window_in_use(
	long window)
{
	return screens_halo2_globals.windows[window].current || screens_halo2_globals.windows[window].next;
}

/* K window_manager_focused_screen_id (@retail 0x147f4f): the menu window's */
static long screens_halo2_focused_screen_id(
	void)
{
	struct ui_widget_halo2 const *focus = screens_halo2_globals.windows[_ui_window_halo2_menu].focus;

	return focus && focus->screen ? focus->screen->screen_id : NONE;
}

/* K channel_window_load_menu_background (@retail 0x234dd1): the background
current at once, without an opening animation, on the main menu only */
static void screens_halo2_load_menu_background(
	struct ui_window_halo2 *window)
{
	struct ui_screen_halo2 *screen;

	if (!screens_halo2_globals.main_menu)
		return;
	screen = screens_halo2_screen_new(_screen_kind_halo2_background, _screen_halo2_menu_background,
		_ui_window_halo2_background, 0);
	if (!screen)
		return;
	window->current = screen;
	screens_halo2_screen_load(screen);
}

/* K c_menu_background_window::update (@retail 0x234ccd): shown, hidden or
faded by the screen with focus in the menu window */
static void screens_halo2_background_update(
	void)
{
	struct ui_window_halo2 *window = &screens_halo2_globals.windows[_ui_window_halo2_background];

	if (screens_halo2_globals.main_menu && !window->current)
		screens_halo2_load_menu_background(window);
	if (window->current)
	{
		long new_state;

		switch (screens_halo2_focused_screen_id())
		{
		case NONE:
		case _screen_halo2_title:
			new_state = _menu_background_halo2_hidden;
			break;
		case _screen_halo2_top_menu:
			new_state = _menu_background_halo2_fades_out;
			break;
		case _screen_halo2_level_select:
		case _screen_halo2_options_menu:
		case _screen_halo2_signin:
		case _screen_halo2_xbox_live_menu:
			new_state = _menu_background_halo2_fades_in;
			break;
		default:
			new_state = _menu_background_halo2_shown;
			break;
		}
		if (window->state != new_state)
		{
			real start = 0.0f, target = 0.0f;

			switch (new_state)
			{
			case _menu_background_halo2_fades_out:
				if (window->state >= _menu_background_halo2_fades_out)
					start = 1.0f;
				break;
			case _menu_background_halo2_fades_in:
				if (window->state >= _menu_background_halo2_fades_in)
					start = 1.0f;
				target = 1.0f;
				break;
			case _menu_background_halo2_shown:
				start = target = 1.0f;
				break;
			}
			window->transition_keys[0].opacity = start;
			window->transition_keys[1].opacity = target;
			screens_halo2_start_animation(window->current->root, _widget_animation_halo2_idle);
			window->state = new_state;
		}
	}
	screens_halo2_window_update(window);
}

/* K press_start_screen_open (@retail 0x22f11e), as
window_manager_open_initial_screen (@retail 0x1483c3) opens it with nobody
signed in */
static void screens_halo2_open_initial_screen(
	void)
{
	struct ui_screen_halo2 *screen = screens_halo2_screen_new(_screen_kind_halo2_press_start, _screen_halo2_title,
		_ui_window_halo2_menu, 0xFFFF);

	if (screen)
		screens_halo2_set_next(screen, FALSE);
}

/* K c_press_start_screen::handle_start (@retail 0x22f3b5) with nobody signed
in and room to save: press_start_sign_in, player_slot_open_profile_screen
(@retail 0x1905bf) and window_manager_open_submenu_screen with the
profile screen (K profile_mode_screen_load @retail 0x18f42d); (ours) no
network, so the local sign-in */
static void screens_halo2_press_start_handle_start(
	long controller_index)
{
	struct ui_screen_halo2 *screen;

	if (screens_halo2_window_in_use(_ui_window_halo2_submenu))
		return;
	screen = screens_halo2_screen_new(_screen_kind_halo2_profile_mode, _screen_halo2_profile_mode,
		_ui_window_halo2_submenu, (unsigned short)(1 << controller_index));
	if (screen)
		screens_halo2_set_next(screen, FALSE);
}

/* K channel_window_can_accept_input (@retail 0x235246) */
static boolean screens_halo2_window_can_accept_input(
	struct ui_window_halo2 const *window)
{
	struct ui_screen_halo2 const *root = window->focus ? window->focus->screen : NULL;

	return root && root == window->current &&
		!(root->root->animation.kind_flags & ((1 << _animation_halo2_closing_bit) | (1 << _animation_halo2_opening_bit)));
}

/* ---------- private code: the way to the lobby (main menu, System Link
sign-in, the squad browser) */

/* K screen_parameters_initialize and its load: a new screen queued in the
window (K c_ui_screen::screen_queue_in_window) */
static struct ui_screen_halo2 *screens_halo2_open_screen(
	long kind,
	long screen_id,
	long window,
	unsigned short user_flags,
	boolean is_return)
{
	struct ui_screen_halo2 *screen = screens_halo2_screen_new(kind, screen_id, window, user_flags);

	if (screen)
		screens_halo2_set_next(screen, is_return);
	return screen;
}

/* K player_slots_signed_in_mask */
static unsigned short screens_halo2_signed_in_mask(
	void)
{
	unsigned short mask = 0;
	long i;

	for (i = 0; i < UI_PLAYER_SLOT_COUNT_HALO2; i++)
	{
		if (screens_halo2_globals.player_slots[i].signed_in)
			mask = (unsigned short)(mask | (1 << i));
	}
	return mask;
}

/* K player_slot_count_active */
static long screens_halo2_count_active(
	void)
{
	long i, count = 0;

	for (i = 0; i < UI_PLAYER_SLOT_COUNT_HALO2; i++)
		count += screens_halo2_globals.player_slots[i].signed_in != FALSE;
	return count;
}

/* K window_manager_go_back: the screen closes back to what is under it */
static void screens_halo2_go_back(
	struct ui_screen_halo2 *screen)
{
	struct ui_window_halo2 *window = &screens_halo2_globals.windows[screen->window];

	if (!(screen->root->animation.kind_flags & (1 << _animation_halo2_closing_bit)))
		screens_halo2_start_animation(screen->root, _widget_animation_halo2_close_on_return);
	window->focus = NULL;
}

/* K c_profile_selection_list_base::profile_list_on_selection (@retail
0x24a30e) on the new profile's row: profile_list_prompt_new_name (@retail
0x24a2e7) and profile_edit_prompt_new_name (@retail 0x148c3e) name it
with the first free save name (K saved_game_find_free_name @retail
0x215f40: Halo0001 on), the keyboard's Done (K
finish_profile_create_to_sign_in @retail 0x2385d6) makes it and signs the
controller in with it (K player_slot_sign_in_profile @retail 0x19060a and
s_player_slot_profile::sign_in @retail 0x24b664, a local sign-in), and
the profile screen goes back. (Ours: the virtual keyboard (screen 0xa7)
is not here yet, so the free name stands as it is; the profile is not
saved to the disk yet, so each run's is Halo0001; the account picker K
opens for the first player when the network runs is Xbox Live's, not
here) */
static void screens_halo2_profile_create_and_sign_in(
	struct ui_screen_halo2 *screen,
	long controller_index)
{
	static char const free_name[] = "Halo0001";
	unsigned short *name;
	long i;

	if (controller_index < 0 || controller_index >= UI_PLAYER_SLOT_COUNT_HALO2)
		return;
	name = screens_halo2_globals.player_slots[controller_index].name;
	for (i = 0; free_name[i] && i < UI_PROFILE_NAME_CAPACITY_HALO2 - 1; i++)
		name[i] = (unsigned short)free_name[i];
	name[i] = 0;
	screens_halo2_globals.player_slots[controller_index].signed_in = TRUE;
	/* K session_lobby_set_names: the machine's player and its party take the profile's name */
	network_halo2_lobby_set_local_name(name);
	platform_log("halo2 engine: profile %s made and signed in on controller %ld", free_name, controller_index);
	screens_halo2_go_back(screen);
}

/* K c_press_start_screen::update_tree (@retail 0x22f28c): once the
submenu window is empty and the screen is still, the first signed-in
player's main menu opens. (Ours: the skip sound waits for the menus'
sounds) */
static void screens_halo2_press_start_update(
	struct ui_screen_halo2 *screen)
{
	struct ui_window_halo2 *window = &screens_halo2_globals.windows[screen->window];
	long i;

	if (window->next || screens_halo2_window_in_use(_ui_window_halo2_submenu) ||
		(screen->root->animation.kind_flags & ((1 << _animation_halo2_opening_bit) | (1 << _animation_halo2_closing_bit))))
		return;
	for (i = 0; i < UI_PLAYER_SLOT_COUNT_HALO2; i++)
	{
		if (screens_halo2_globals.player_slots[i].signed_in)
		{
			screens_halo2_open_screen(_screen_kind_halo2_main_menu, _screen_halo2_top_menu, _ui_window_halo2_menu,
				(unsigned short)(1 << i), FALSE);
			return;
		}
	}
}

/* K c_main_menu_list::handle_item (@retail 0x230827): System Link opens
its sign-in (K main_menu_list_choose_system_link @retail 0x230a64: no
Xbox Live logon here, and the network up); without the network K's
dialog says System Link is unavailable. (Ours: the dialogs, campaign,
split screen, Xbox Live and settings are not here yet) */
static void screens_halo2_main_menu_handle_item(
	long datum_index,
	long controller_index)
{
	static char const *const names[UI_MAIN_MENU_ROW_COUNT_HALO2] =
	{
		"campaign", "xbox live", "split screen", "system link", "settings"
	};

	if (datum_index < 0 || datum_index >= UI_MAIN_MENU_ROW_COUNT_HALO2)
		return;
	platform_log("halo2 engine: main menu: %s", names[datum_index]);
	if (datum_index != _main_menu_row_system_link_halo2)
	{
		platform_log("halo2 engine: main menu: %s is not here yet", names[datum_index]);
		return;
	}
	if (!network_halo2_lobby_network_available())
	{
		platform_log("halo2 engine: main menu: System Link is unavailable (no network)");
		return;
	}
	/* K signin_screen_load_system_link (@retail 0x252433) in the menu window; the sign-in takes any controller
	(K c_4way_signin_screen::update_tree @retail 0x252554) */
	screens_halo2_open_screen(_screen_kind_halo2_signin, _screen_halo2_signin, _ui_window_halo2_menu, 0xFFFF, FALSE);
	(void)controller_index;
}

/* K main_menu_screen_sign_out_done (@retail 0x230c7d) after B on the main
menu (K c_main_menu_screen::on_event @retail 0x230c2b): the initial
screen again, Press Start with nobody signed in. (Ours: K asks first, in
the sign-out dialog, which is not here yet) */
static void screens_halo2_sign_out_all(
	void)
{
	memset(screens_halo2_globals.player_slots, 0, sizeof(screens_halo2_globals.player_slots));
	platform_log("halo2 engine: signed out");
	screens_halo2_open_screen(_screen_kind_halo2_press_start, _screen_halo2_title, _ui_window_halo2_menu, 0xFFFF, TRUE);
}

static void screens_halo2_press_start_handle_start(
	long controller_index);

/* K c_4way_signin_screen::on_event (@retail 0x252ad7) in System Link's
mode: a signed-in player's A or Start goes on to the squad browser and B
or Back, the last player's, back to the main menu (K
signin_screen_continue_pressed @retail 0x25286d); another controller's A
or Start opens its profile screen (K signin_screen_join_pressed @retail
0x252a67). Every press is taken. (Ours: K returns to the main menu in the
window's history, ours opens it again as a return; a second player's
sign-out and its dialogs are not here yet) */
static boolean screens_halo2_signin_on_event(
	struct ui_screen_halo2 *screen,
	long button,
	long controller_index)
{
	if (controller_index < 0 || controller_index >= UI_PLAYER_SLOT_COUNT_HALO2)
		return TRUE;
	if (screens_halo2_globals.player_slots[controller_index].signed_in)
	{
		if (button == _ui_halo2_button_a || button == _ui_halo2_button_start)
		{
			/* K network_squad_browser_screen_load_system_link (@retail 0x253185) */
			screens_halo2_open_screen(_screen_kind_halo2_squad_browser, _screen_halo2_find_party, _ui_window_halo2_menu,
				screens_halo2_signed_in_mask(), FALSE);
		}
		else if ((button == _ui_halo2_button_b || button == _ui_halo2_button_back) && screens_halo2_count_active() == 1)
		{
			screens_halo2_open_screen(_screen_kind_halo2_main_menu, _screen_halo2_top_menu, _ui_window_halo2_menu,
				screens_halo2_signed_in_mask(), TRUE);
		}
		return TRUE;
	}
	if (button == _ui_halo2_button_a || button == _ui_halo2_button_start)
		screens_halo2_press_start_handle_start(controller_index);
	(void)screen;
	return TRUE;
}

/* K c_squad_browser_list::handle_item (@retail 0x2530ec): the first row
hosts a new party (K session_lobby_host_new_game @retail 0x199df9 and
session_lobby_initialize_game with a custom game); a squad's row joins it
(K session_search_menu_join @retail 0x199c47) unless it is full. (Ours:
K's full-game dialog, the join status screen and the error sound are not
here yet) */
static void screens_halo2_browser_handle_item(
	long datum_index)
{
	struct network_halo2_lobby_squad squad;

	if (datum_index == NONE)
		return;
	if (datum_index == UI_BROWSER_CREATE_DATUM_HALO2)
	{
		platform_log("halo2 engine: browser: create a new game");
		if (!network_halo2_lobby_host_new_game())
			platform_log("halo2 engine: browser: the new game could not be hosted");
		return;
	}
	if (!screens_halo2_squad_get(datum_index, &squad))
		return;
	if (squad.player_count >= UI_SESSION_MAXIMUM_PLAYERS_HALO2)
	{
		platform_log("halo2 engine: browser: that game is full");
		return;
	}
	platform_log("halo2 engine: browser: join %ld (%ld players)", datum_index, (long)squad.player_count);
	if (!network_halo2_lobby_search_join((int32_t)datum_index))
		platform_log("halo2 engine: browser: the join could not start");
}

/* K c_network_squad_browser_screen::on_event (@retail 0x2536a6): B or Back
returns to the System Link sign-in (K's fallback, the sign-in opened again
as a return) */
static boolean screens_halo2_browser_on_event(
	struct ui_screen_halo2 *screen,
	long button)
{
	if (button == _ui_halo2_button_b || button == _ui_halo2_button_back)
	{
		screens_halo2_open_screen(_screen_kind_halo2_signin, _screen_halo2_signin, screen->window, 0xFFFF, TRUE);
		return TRUE;
	}
	return FALSE;
}

/* K c_ui_item_list::on_event (@retail 0x24c024): up and down move the
focus, A and Start choose the focused row (its record to the list's
handler) */
static void screens_halo2_game_setup_handle_item(struct ui_screen_halo2 *screen, long datum_index, long controller_index);

static boolean screens_halo2_list_on_event(
	struct ui_widget_halo2 *row,
	long button,
	long controller_index)
{
	struct ui_screen_halo2 *screen = row->screen;

	switch (button)
	{
	case _ui_halo2_button_up:
		screens_halo2_list_move_selection(screen->list, row, -1);
		return TRUE;
	case _ui_halo2_button_down:
		screens_halo2_list_move_selection(screen->list, row, 1);
		return TRUE;
	case _ui_halo2_button_a:
	case _ui_halo2_button_start:
		switch (screen->kind)
		{
		case _screen_kind_halo2_profile_mode:
			/* the new profile's row (ours: the only record) */
			if (row->datum_index == 0)
				screens_halo2_profile_create_and_sign_in(screen, controller_index);
			break;
		case _screen_kind_halo2_main_menu:
			screens_halo2_main_menu_handle_item(row->datum_index, controller_index);
			break;
		case _screen_kind_halo2_squad_browser:
			screens_halo2_browser_handle_item(row->datum_index);
			break;
		case _screen_kind_halo2_squad_settings:
		case _screen_kind_halo2_custom_game_maps:
		case _screen_kind_halo2_game_types:
		case _screen_kind_halo2_variants:
			screens_halo2_game_setup_handle_item(screen, row->datum_index, controller_index);
			break;
		}
		return TRUE;
	}
	return FALSE;
}

/* K session_lobby_stop_or_restart_countdown (network_session_screens.cpp):
the leader asks to stop, another player for ten seconds more */
static void screens_halo2_lobby_stop_or_restart_countdown(
	void)
{
	network_halo2_lobby_interrupt_countdown(NETWORK_HALO2_COUNTDOWN_RESTART_SECONDS);
}

/* K c_session_lobby_screen::handle_lobby_choice (@retail 0x250fb3): the
leader's Start asks for the countdown when the party is ready; Settings
asks to stop it and opens the squad settings (Game Setup) in the submenu
window. (Ours: controller 0 is the machine's signed-in player) */
static void screens_halo2_lobby_handle_choice(
	long button_index)
{
	if (!network_halo2_lobby_is_leader() || !network_halo2_lobby_local_is_lobby_leader())
		return;
	switch (button_index)
	{
	case UI_LOBBY_BUTTON_START_HALO2:
		if (network_halo2_lobby_status() == _network_halo2_lobby_status_ready)
		{
			/* K session_lobby_start_countdown (@retail 0x25106c); (ours) the error sound waits for the menus' sounds */
			boolean made = network_halo2_lobby_start_countdown() != 0;

			platform_log("halo2 engine: lobby start: %s", made ? "the countdown asked for" : "refused");
		}
		break;
	case UI_LOBBY_BUTTON_SETTINGS_HALO2:
		/* K squad_settings_screen_load in the submenu window. (Ours: no
		leader's editing mark, session_leader_set_editing, yet) */
		screens_halo2_lobby_stop_or_restart_countdown();
		if (screens_halo2_open_screen(_screen_kind_halo2_squad_settings, _screen_halo2_party_options, _ui_window_halo2_submenu,
			(unsigned short)(1 << 0), FALSE))
			platform_log("halo2 engine: game setup opens");
		break;
	}
}

/* K session_lobby_back_pressed (@retail 0x2511b6) for the machine's one
signed-in player, not a guest: alone, it leaves (K
session_lobby_remove_controller @retail 0x251242 and
session_lobby_begin_leave); with other machines, the leader's
confirmation (K session_lobby_leader_ask_to_leave @retail 0x2512f8, then
session_lobby_leader_leave_confirmed @retail 0x251345) or a member's (K
session_lobby_ask_to_leave @retail 0x251284, then
session_lobby_leave_confirmed @retail 0x25132e) leaves after asking to
stop the countdown. (Ours: the dialogs are not here yet, so the choice
stands confirmed; K's leader hands the party to the first other player,
and the session has no handing over yet, so the party ends; the leave
task's screen waits) */
static void screens_halo2_lobby_back_pressed(
	void)
{
	long machine_count = network_halo2_lobby_machine_count();

	if (machine_count > 1)
	{
		platform_log("halo2 engine: lobby: leave (%s, %ld machines)",
			network_halo2_lobby_is_leader() ? "the leader" : "a member", machine_count);
		screens_halo2_lobby_stop_or_restart_countdown();
	}
	else
		platform_log("halo2 engine: lobby: leave (alone)");
	network_halo2_lobby_leave();
}

/* K session_lobby_get_maximum_teams (@retail 0x251139): the map's most
teams for the game type when more than one, else one */
static long screens_halo2_lobby_maximum_teams(
	void)
{
	struct game_variant_halo2 variant;
	long campaign_id, map_id;
	struct multiplayer_level_halo2 const *level;

	if (!screens_halo2_session_lobby_has_valid_game() || !network_halo2_lobby_get_variant(&variant) ||
		!screens_halo2_session_lobby_get_map(&campaign_id, &map_id))
		return 1;
	level = levels_halo2_find_multiplayer(map_id);
	if (level && variant.engine_type >= GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG &&
		variant.engine_type <= GAME_ENGINE_HALO2_TYPE_ASSAULT && level->maximum_teams[variant.engine_type] > 1)
		return level->maximum_teams[variant.engine_type];
	return 1;
}

/* K session_lobby_is_team_game (@retail 0x251364): a custom game whose
variant has teams (a System Link party's game is a custom game) */
static boolean screens_halo2_lobby_is_team_game(
	void)
{
	struct game_variant_halo2 variant;

	return network_halo2_lobby_get_variant(&variant) && game_variant_halo2_has_teams(&variant);
}

/* K c_session_lobby_screen::set_team_choice_open (@retail 0x250cda): in a
team game, opening copies the player's team (none without a party
player); closing keeps the choice as the slot's team and sends it */
static void screens_halo2_lobby_set_team_choice_open(
	struct ui_screen_halo2 *screen,
	boolean open)
{
	if (open)
	{
		if (screens_halo2_lobby_is_team_game())
		{
			long count = network_halo2_lobby_player_count(), i;

			screen->team_selector_open = FALSE;
			screen->team_choice = NONE;
			for (i = 0; i < count; i++)
			{
				int32_t team = NONE;
				int is_local = 0;

				if (network_halo2_lobby_get_player((int32_t)i, NULL, &team, &is_local) && is_local)
				{
					screen->team_choice = (short)team;
					screen->team_selector_open = TRUE;
					break;
				}
			}
			platform_log("halo2 engine: lobby: the team choice %s at %d", screen->team_selector_open ? "opens" : "stays closed",
				(int)screen->team_choice);
		}
	}
	else
	{
		screen->team_selector_open = FALSE;
		if (screens_halo2_lobby_is_team_game())
			network_halo2_lobby_set_local_team(screen->team_choice);
	}
}

/* K c_session_lobby_screen::change_team (@retail 0x250d5c): the choice
moves and wraps at the map's team limit. (Ours: no variant lets a player
go without a team yet, K allows_no_team, so the first team is the least) */
static void screens_halo2_lobby_change_team(
	struct ui_screen_halo2 *screen,
	long delta)
{
	long value = screen->team_choice + delta;
	long count = screens_halo2_lobby_maximum_teams();

	if (!screen->team_selector_open)
		return;
	if (value < 0)
		value = count - 1;
	else if (value >= count)
		value = 0;
	screen->team_choice = (short)value;
	platform_log("halo2 engine: lobby: the team choice moves to %ld", value);
}

/* K c_session_lobby_screen::reset_teams_on_game_change (@retail 0x250f3a):
when team selection comes or goes, the choice is the slot's team within the
team count (eight, or the variant's limit) and the selector closes (which
sends it in a team game) */
static void screens_halo2_lobby_reset_teams_on_game_change(
	struct ui_screen_halo2 *screen)
{
	boolean team_game = screens_halo2_lobby_is_team_game();

	if (screen->was_team_game != team_game)
	{
		struct game_variant_halo2 variant;
		long team_count = 1;
		int32_t team = network_halo2_lobby_local_team();

		if (network_halo2_lobby_get_variant(&variant) && game_variant_halo2_has_teams(&variant))
			team_count = variant.team_limit ? variant.team_limit : GAME_VARIANT_HALO2_TEAM_LIMIT;
		screen->team_choice = (short)(team % team_count);
		screens_halo2_lobby_set_team_choice_open(screen, FALSE);
	}
	screen->was_team_game = team_game;
}

/* K c_session_lobby_screen::on_event (@retail 0x250b1e), then the base
screen's for the focused button (K c_menu_push_button::on_event @retail
0x2540e8: A chooses it). A or Start during the countdown asks for a second
less; B or Back: the leader stops a countdown, or the player leaves.
(Ours: no team selector, no results; the party's free slots and a second
player's sign-in wait for the player slots) */
static boolean screens_halo2_lobby_on_event(
	struct ui_widget_halo2 *focus,
	long button)
{
	struct ui_screen_halo2 *screen = focus ? focus->screen : NULL;

	if (network_halo2_lobby_menu_state() == _network_halo2_session_menu_none)
		return TRUE;
	/* K: left and right change an open team choice; A, Start or X confirm
	it; B or Back cancel it (no team, nothing sent) */
	if (screen && screen->team_selector_open)
	{
		switch (button)
		{
		case _ui_halo2_button_left:
			screens_halo2_lobby_change_team(screen, -1);
			return TRUE;
		case _ui_halo2_button_right:
			screens_halo2_lobby_change_team(screen, 1);
			return TRUE;
		case _ui_halo2_button_a:
		case _ui_halo2_button_start:
		case _ui_halo2_button_x:
			screens_halo2_lobby_set_team_choice_open(screen, FALSE);
			return TRUE;
		case _ui_halo2_button_b:
		case _ui_halo2_button_back:
			screen->team_selector_open = FALSE;
			screen->team_choice = NONE;
			return TRUE;
		}
	}
	if (screen && button == _ui_halo2_button_x)
	{
		/* K: X stops or delays the countdown, else opens the team choice */
		if (network_halo2_lobby_is_counting_down_starting_or_playing() &&
			network_halo2_lobby_interrupt_countdown(NETWORK_HALO2_COUNTDOWN_RESTART_SECONDS))
			return TRUE;
		screens_halo2_lobby_set_team_choice_open(screen, TRUE);
		return TRUE;
	}
	switch (button)
	{
	case _ui_halo2_button_a:
	case _ui_halo2_button_start:
		if (network_halo2_lobby_is_counting_down_starting_or_playing())
		{
			if (network_halo2_lobby_start_countdown())
				platform_log("halo2 engine: lobby start: a second less asked for");
		}
		break;
	case _ui_halo2_button_b:
	case _ui_halo2_button_back:
		if (network_halo2_lobby_is_leader() && network_halo2_lobby_is_counting_down_starting_or_playing())
			screens_halo2_lobby_stop_or_restart_countdown();
		else
			screens_halo2_lobby_back_pressed();
		return TRUE;
	}
	/* the base screen: the focused button (K c_menu_push_button::on_event
	@retail 0x2540e8): A chooses it, down or right moves the focus to the
	next sibling that can take it, up or left to the previous, wrapping.
	(Ours: no navigation block flags, no move sound yet) */
	if (button == _ui_halo2_button_a && focus && focus->type == _ui_widget_halo2_button)
	{
		screens_halo2_lobby_handle_choice(focus->button_index);
		return TRUE;
	}
	if (focus && focus->type == _ui_widget_halo2_button && focus->parent &&
		(button == _ui_halo2_button_up || button == _ui_halo2_button_down ||
		button == _ui_halo2_button_left || button == _ui_halo2_button_right))
	{
		boolean forward = button == _ui_halo2_button_down || button == _ui_halo2_button_right;
		struct ui_widget_halo2 *buttons[UI_ITEM_GROUP_LIMIT_HALO2], *child;
		long count = 0, at = NONE, i;

		for (child = focus->parent->child; child && count < UI_ITEM_GROUP_LIMIT_HALO2; child = child->next)
		{
			if (child->type != _ui_widget_halo2_button || !(child->is_visible || child == focus))
				continue;
			if (child == focus)
				at = count;
			buttons[count++] = child;
		}
		if (at != NONE && count > 1)
		{
			i = forward ? (at + 1) % count : (at + count - 1) % count;
			screens_halo2_set_focus(buttons[i]);
			screens_halo2_start_animation(focus, _widget_animation_halo2_idle);
			screens_halo2_start_animation(buttons[i], _widget_animation_halo2_idle);
		}
		return TRUE;
	}
	return button == _ui_halo2_button_start;
}

/* K c_ui_widget::find_child (@retail 0x22edb8), not recursive: the child
with this index among the children of this type */
static struct ui_widget_halo2 *screens_halo2_find_child(
	struct ui_widget_halo2 *widget,
	short type,
	long index)
{
	struct ui_widget_halo2 *child;

	if (index < 0)
		return NULL;
	for (child = widget ? widget->child : NULL; child; child = child->next)
	{
		if (child->type == type && index-- == 0)
			return child;
	}
	return NULL;
}

/* K widget_group_apply_item (@retail 0x2afeae) for an item with a text
and nothing else: the item text shows it; the placeholder, the color icon
(no appearance and no team) and the range icon (no range) hide. (Ours:
without the player's appearance the text keeps its definition's color,
where K takes the hue of the appearance's first color, and the team's
color waits for the multiplayer globals' team colors) */
/* K red_green_blue_to_hue (color_conversion.cpp @retail 0x1318d0) */
static void screens_halo2_rgb_to_hsv(
	real_rgb_color const *rgb,
	real hsv[3])
{
	real max_value = rgb->red > rgb->green ? rgb->red : rgb->green;
	real min_value = rgb->red < rgb->green ? rgb->red : rgb->green;
	real delta;

	max_value = max_value > rgb->blue ? max_value : rgb->blue;
	min_value = min_value < rgb->blue ? min_value : rgb->blue;
	delta = max_value - min_value;
	hsv[2] = max_value;
	hsv[1] = max_value == 0.0f ? 0.0f : delta / max_value;
	if (hsv[1] == 0.0f)
	{
		hsv[0] = 0.0f;
		return;
	}
	if (rgb->red == max_value)
		hsv[0] = (rgb->green - rgb->blue) / delta;
	else if (rgb->green == max_value)
		hsv[0] = (rgb->blue - rgb->red) / delta + 2.0f;
	else
		hsv[0] = (rgb->red - rgb->green) / delta + 4.0f;
	hsv[0] *= 1.0f / 6.0f;
	if (hsv[0] < 0.0f)
		hsv[0] += 1.0f;
}

/* K hue_to_red_green_blue (color_conversion.cpp @retail 0x131a00) */
static void screens_halo2_hsv_to_rgb(
	real const hsv[3],
	real rgb[3])
{
	real scaled_hue = hsv[0] * 6.0f;
	long sector;
	real fraction, minimum, falling, rising;

	if (hsv[1] == 0.0f)
	{
		rgb[0] = rgb[1] = rgb[2] = hsv[2];
		return;
	}
	sector = (long)scaled_hue;
	if ((real)sector > scaled_hue)
		sector--;
	fraction = scaled_hue - (real)sector;
	minimum = (1.0f - hsv[1]) * hsv[2];
	falling = (1.0f - hsv[1] * fraction) * hsv[2];
	rising = (1.0f - (1.0f - fraction) * hsv[1]) * hsv[2];
	switch (sector)
	{
	case 0: rgb[0] = hsv[2], rgb[1] = rising, rgb[2] = minimum; break;
	case 1: rgb[0] = falling, rgb[1] = hsv[2], rgb[2] = minimum; break;
	case 2: rgb[0] = minimum, rgb[1] = hsv[2], rgb[2] = rising; break;
	case 3: rgb[0] = minimum, rgb[1] = falling, rgb[2] = hsv[2]; break;
	case 4: rgb[0] = rising, rgb[1] = minimum, rgb[2] = hsv[2]; break;
	default: rgb[0] = hsv[2], rgb[1] = minimum, rgb[2] = falling; break;
	}
}

/* K s_widget_item, the parts the lobby's list sets (ours) */
struct ui_group_item_halo2
{
	unsigned short const *text;
	long text_id; /* a screen string in place of the text, NONE for none */
	boolean has_team;
	short team_index; /* NONE: no team, the default colors */
};

/* K widget_group_apply_item (@retail 0x2afeae) for an item with a text, and
(with a team) the team's color: the color icon shows it, and the item text
takes its hue at the item text's saturation and brightness. (Ours: without
the player's appearance an item without a team keeps its text's definition
color, where K takes the hue of the appearance's first color; the emblem
waits) */
static void screens_halo2_group_apply_item(
	struct ui_widget_halo2 *group,
	struct ui_group_item_halo2 const *item)
{
	unsigned short const *text = item->text;
	real_rgb_color first = { { 1.0f, 1.0f, 1.0f } };
	boolean colored = item->has_team && item->team_index != NONE;
	struct widget_grid_block_halo2 const *grid = NULL;
	struct list_skin_halo2 const *definition = NULL;
	struct screen_pane_halo2 const *pane = screens_halo2_pane(group->screen, group->screen->current_pane_index);
	struct ui_widget_halo2 *child;

	if (pane && group->definition_index >= 0 && group->definition_index < pane->widget_grids.count)
		grid = TAG_BLOCK_HALO2_GET(&pane->widget_grids, group->definition_index, struct widget_grid_block_halo2 const);
	if (grid && grid->group.index != NONE)
		definition = (struct list_skin_halo2 const *)cache_files_halo2_tag_get(grid->group.group_tag, grid->group.index);
	if (!definition)
		return;
	/* K: an item without an appearance has white colors, the first the team's */
	if (colored)
		player_halo2_team_color(item->team_index, &first);
	for (child = group->child; child; child = child->next)
	{
		long role;

		if (child->definition_index == NONE)
			continue;
		switch (child->type)
		{
		case _ui_widget_halo2_image:
		{
			struct bitmap_block_halo2 const *bitmap =
				TAG_BLOCK_HALO2_GET(&definition->bitmaps, child->definition_index, struct bitmap_block_halo2 const);

			role = bitmap ? bitmap->role : NONE;
			if (role == UI_WIDGET_ROLE_COLOR_ICON_HALO2 && colored)
			{
				/* K: the first color icon frame (no access level) */
				child->color[0] = first.red, child->color[1] = first.green, child->color[2] = first.blue;
				child->frame_index = 0;
				child->is_visible = TRUE;
			}
			else if (role == UI_WIDGET_ROLE_COLOR_ICON_HALO2 || role == UI_WIDGET_ROLE_RANGE_ICON_HALO2 ||
				role == UI_WIDGET_ROLE_PLACEHOLDER_HALO2)
				child->is_visible = FALSE;
			break;
		}
		case _ui_widget_halo2_label:
		{
			struct text_block_halo2 const *label =
				TAG_BLOCK_HALO2_GET(&definition->texts, child->definition_index, struct text_block_halo2 const);

			role = label ? label->string_handle : NONE;
			if (role == UI_WIDGET_ROLE_PLACEHOLDER_HALO2)
				child->is_visible = FALSE;
			else if (role == UI_WIDGET_ROLE_ITEM_TEXT_HALO2)
			{
				if (item->text_id != NONE)
				{
					unsigned short buffer[UI_TEXT_HALO2_CAPACITY];

					screens_halo2_screen_get_string(group->screen, item->text_id, buffer);
					screens_halo2_text_set(&child->text, buffer);
				}
				else
					screens_halo2_text_set(&child->text, text);
				if (colored)
				{
					/* K k_item_text_saturation, k_item_text_brightness */
					real hsv[3];

					screens_halo2_rgb_to_hsv(&first, hsv);
					hsv[1] = 0.20833333f;
					hsv[2] = 0.7916667f;
					screens_halo2_hsv_to_rgb(hsv, child->color);
				}
				child->is_visible = TRUE;
			}
			break;
		}
		}
	}
}

/* K widget_populate_item_groups (@retail 0x22f042): item i in the
widget's group i, shown; the rest of the first 16 hidden */
static void screens_halo2_populate_item_groups(
	struct ui_widget_halo2 *widget,
	struct ui_group_item_halo2 const *items,
	long count)
{
	long i;

	for (i = 0; i < count; i++)
	{
		struct ui_widget_halo2 *group = screens_halo2_find_child(widget, _ui_widget_halo2_group, i);

		if (group)
		{
			screens_halo2_group_apply_item(group, &items[i]);
			group->is_visible = TRUE;
		}
	}
	for (i = count; i < UI_ITEM_GROUP_LIMIT_HALO2; i++)
	{
		struct ui_widget_halo2 *group = screens_halo2_find_child(widget, _ui_widget_halo2_group, i);

		if (group)
			group->is_visible = FALSE;
	}
}

static void screens_halo2_set_child_visible(
	struct ui_widget_halo2 *widget,
	short type,
	long index,
	boolean visible)
{
	struct ui_widget_halo2 *child = screens_halo2_find_child(widget, type, index);

	if (child)
		child->is_visible = visible;
}

/* K session_lobby_screen_update_player_list (@retail 0x25042d) in the
custom game's pane: each player of the party in the roster's order, its
name in its group; of a slot's own widgets only the voice icon shows, and
a slot without a player shows none. (Ours: the party's players as the
session lists them, without K's sort by team, which waits for the
variant's team rules; no appearance, level or access level yet; no voice,
so the icon says the player cannot speak) */
static void screens_halo2_lobby_update_player_list(
	struct ui_screen_halo2 *screen)
{
	unsigned short names[UI_LOBBY_SLOT_COUNT_HALO2][NETWORK_HALO2_LOBBY_NAME_LENGTH];
	struct ui_group_item_halo2 items[UI_LOBBY_SLOT_COUNT_HALO2];
	short teams[UI_LOBBY_SLOT_COUNT_HALO2];
	long count = network_halo2_lobby_menu_state() != _network_halo2_session_menu_none ?
		network_halo2_lobby_player_count() : 0;
	long shown = 0;
	unsigned long signature;
	struct game_variant_halo2 variant;
	boolean team_game = network_halo2_lobby_get_variant(&variant) && game_variant_halo2_has_teams(&variant);
	long i;

	if (count > UI_LOBBY_SLOT_COUNT_HALO2)
		count = UI_LOBBY_SLOT_COUNT_HALO2;
	for (i = 0; i < count; i++)
	{
		int32_t team = NONE;
		int is_local = 0;

		if (!network_halo2_lobby_get_player((int32_t)i, names[shown], &team, &is_local))
			continue;
		/* K session_lobby_screen_update_player_list (@retail 0x25042d): a
		team game's players with their teams (NONE: the default colors), and
		the team this machine's player is choosing with its name */
		items[shown].text = names[shown];
		items[shown].text_id = NONE;
		items[shown].has_team = FALSE;
		items[shown].team_index = NONE;
		if (team_game && ((team >= 0 && team < GAME_VARIANT_HALO2_TEAM_LIMIT) || team == NONE))
		{
			items[shown].has_team = TRUE;
			items[shown].team_index = (short)team;
		}
		if (is_local && screen->team_selector_open)
		{
			short choice = screen->team_choice;

			items[shown].has_team = TRUE;
			items[shown].team_index = choice;
			items[shown].text_id = choice == NONE ? UI_TEXT_NO_TEAM_HALO2 :
				choice >= 0 && choice < GAME_VARIANT_HALO2_TEAM_LIMIT ? UI_TEXT_CHOOSE_TEAM_0_HALO2 + choice : NONE;
		}
		teams[shown] = items[shown].has_team ? items[shown].team_index : (short)-2;
		shown++;
	}
	screens_halo2_populate_item_groups(screen->root, items, shown);
	for (i = 0; i < UI_LOBBY_SLOT_COUNT_HALO2; i++)
	{
		struct ui_widget_halo2 *voice;

		screens_halo2_set_child_visible(screen->root, _ui_widget_halo2_label, UI_LOBBY_FIRST_SLOT_TEAM_LABEL_HALO2 + i, FALSE);
		screens_halo2_set_child_visible(screen->root, _ui_widget_halo2_label, UI_LOBBY_FIRST_SLOT_NAME_LABEL_HALO2 + i, FALSE);
		screens_halo2_set_child_visible(screen->root, _ui_widget_halo2_image, UI_LOBBY_FIRST_SLOT_IMAGE_HALO2 + i, FALSE);
		voice = screens_halo2_find_child(screen->root, _ui_widget_halo2_image, UI_LOBBY_FIRST_SLOT_VOICE_IMAGE_HALO2 + i);
		if (!voice)
			continue;
		voice->is_visible = i < shown;
		/* K bitmap_widget_set_frame: a frame the bitmap has */
		if (i < shown && voice->bitmap &&
			UI_VOICE_ICON_CANNOT_SPEAK_HALO2 < screens_halo2_bitmap_count(voice->bitmap->bitmap.index))
			voice->frame_index = UI_VOICE_ICON_CANNOT_SPEAK_HALO2;
	}
	/* (ours) the log's line when the players or their names change */
	signature = (unsigned long)shown;
	for (i = 0; i < shown; i++)
	{
		long c;

		for (c = 0; c < NETWORK_HALO2_LOBBY_NAME_LENGTH && names[i][c]; c++)
			signature = signature * 31UL + names[i][c];
		signature = signature * 31UL + (unsigned long)(teams[i] + 3);
	}
	signature &= 0x7FFFFFFFUL;
	if ((long)signature != screen->lobby_shown_players)
	{
		char line[512];
		long length = snprintf(line, sizeof(line), "halo2 engine: the lobby lists %ld player%s", shown, shown == 1 ? "" : "s");

		for (i = 0; i < shown && length < (long)sizeof(line) - 40; i++)
		{
			long c;

			length += snprintf(line + length, sizeof(line) - (size_t)length, "%s", i ? ", " : ": ");
			for (c = 0; names[i][c] && c < NETWORK_HALO2_LOBBY_NAME_LENGTH && length < (long)sizeof(line) - 2; c++)
				line[length++] = names[i][c] >= 0x20 && names[i][c] < 0x7F ? (char)names[i][c] : '?';
			line[length] = 0;
			/* (a team game's team) */
			if (teams[i] != -2 && length < (long)sizeof(line) - 16)
				length += snprintf(line + length, sizeof(line) - (size_t)length, " (team %d)", (int)teams[i]);
		}
		platform_log("%s", line);
		screen->lobby_shown_players = (long)signature;
	}
}

/* a screen's label from the screen's strings, logged when it changes */
static void screens_halo2_lobby_set_label(
	struct ui_screen_halo2 *screen,
	short label_index,
	long string_handle,
	long *shown,
	char const *what)
{
	struct ui_widget_halo2 *text = screens_halo2_find_label(screen->root, label_index);
	unsigned short buffer[UI_TEXT_HALO2_CAPACITY];

	if (!text)
		return;
	screens_halo2_screen_get_string(screen, string_handle, buffer);
	screens_halo2_text_set(&text->text, buffer);
	if (string_handle != *shown)
	{
		char line[160];
		long length = snprintf(line, sizeof(line), "halo2 engine: the lobby's %s: ", what);
		long c;

		for (c = 0; buffer[c] && length < (long)sizeof(line) - 2; c++)
			line[length++] = buffer[c] >= 0x20 && buffer[c] < 0x7F ? (char)buffer[c] : '?';
		line[length] = 0;
		platform_log("%s", line);
		*shown = string_handle;
	}
}

/* K session_lobby_screen_update_help_text (@retail 0x24ff61): the prompt
at the lobby's foot, the leader's or a member's, for the countdown or
before it. (Ours: no team game yet, so never the prompts with teams) */
static void screens_halo2_lobby_update_help_text(
	struct ui_screen_halo2 *screen,
	boolean leads_party)
{
	long string_handle;

	if (network_halo2_lobby_is_counting_down_starting_or_playing())
		string_handle = leads_party ? UI_TEXT_LOBBY_HELP_LEADER_STARTING_HALO2 : UI_TEXT_LOBBY_HELP_MEMBER_STARTING_HALO2;
	else
		string_handle = leads_party ? UI_TEXT_LOBBY_HELP_LEADER_HALO2 : UI_TEXT_LOBBY_HELP_MEMBER_HALO2;
	screens_halo2_lobby_set_label(screen, UI_LOBBY_LABEL_HELP_HALO2, string_handle, &screen->lobby_help_text, "help");
}

/* K session_lobby_screen_update_status_text (@retail 0x24ffc9) with
session_lobby_status_string (@retail 0x19a50f) and
session_lobby_status_is_pulsing (@retail 0x251188): what the lobby waits
for, pulsing for the failures. (Ours: no player delays the start yet, no
squad settings screen for the leader to be in, and no team limits, which
the session never reports) */
static void screens_halo2_lobby_update_status_text(
	struct ui_screen_halo2 *screen,
	boolean leads_party)
{
	struct ui_widget_halo2 *text = screens_halo2_find_label(screen->root, UI_LOBBY_LABEL_STATUS_HALO2);
	long status = network_halo2_lobby_status();
	long string_handle;

	switch (status)
	{
	case _network_halo2_lobby_status_counting_down:
		string_handle = leads_party ? UI_TEXT_LOBBY_STARTING_FOR_LEADER_HALO2 : UI_TEXT_LOBBY_STARTING_FOR_MEMBER_HALO2;
		break;
	case _network_halo2_lobby_status_waiting_for_leader:
		string_handle = UI_TEXT_LOBBY_WAITING_FOR_LEADER_HALO2;
		break;
	case _network_halo2_lobby_status_no_party:
		string_handle = UI_TEXT_LOBBY_NO_PARTY_HALO2;
		break;
	case _network_halo2_lobby_status_not_in_lobby:
		string_handle = UI_TEXT_LOBBY_NOT_IN_LOBBY_HALO2;
		break;
	case _network_halo2_lobby_status_map_failed_elsewhere:
		string_handle = UI_TEXT_LOBBY_MAP_FAILED_ELSEWHERE_HALO2;
		break;
	case _network_halo2_lobby_status_map_failed_here:
		string_handle = UI_TEXT_LOBBY_MAP_FAILED_HERE_HALO2;
		break;
	case _network_halo2_lobby_status_loading_map:
		string_handle = UI_TEXT_LOBBY_LOADING_MAP_HALO2;
		break;
	case _network_halo2_lobby_status_ready:
		string_handle = UI_TEXT_LOBBY_READY_HALO2;
		break;
	default:
		string_handle = 0;
		break;
	}
	screens_halo2_lobby_set_label(screen, UI_LOBBY_LABEL_STATUS_HALO2, string_handle, &screen->lobby_status_text, "status");
	if (text)
	{
		if (status == _network_halo2_lobby_status_map_failed_elsewhere || status == _network_halo2_lobby_status_map_failed_here ||
			status == _network_halo2_lobby_status_wrong_players_or_teams)
			text->text.flags |= UI_TEXT_HALO2_PULSES_FLAG;
		else
			text->text.flags &= ~UI_TEXT_HALO2_PULSES_FLAG;
	}
}

/* K session_lobby_screen_update_variant_info (@retail 0x2501c0), the
custom game's pane: with a variant, the game type's title shows and the
caption is the variant on the map (the screen's text, its tokens filled
when it draws). (Ours: the game type's icon and the five settings' lines
wait for the variant settings' texts; the caption logged when it changes) */
static void screens_halo2_lobby_update_variant_info(
	struct ui_screen_halo2 *screen,
	struct game_variant_halo2 const *variant)
{
	struct ui_widget_halo2 *title = screens_halo2_find_label(screen->root, UI_LOBBY_LABEL_GAME_TYPE_HALO2);
	struct ui_widget_halo2 *caption = screens_halo2_find_label(screen->root, UI_LOBBY_LABEL_VARIANT_HALO2);
	unsigned short buffer[UI_TEXT_HALO2_CAPACITY];
	unsigned long sum = 0;
	long c;

	if (!variant)
		return;
	if (title)
		title->is_visible = TRUE;
	if (!caption)
		return;
	screens_halo2_screen_get_string(screen, UI_TEXT_LOBBY_VARIANT_NAME_HALO2, buffer);
	screens_halo2_text_set(&caption->text, buffer);
	screens_halo2_parse_text_substitutions(buffer);
	/* (ours, for the log: the definition's map line after it, "on" the map) */
	{
		struct ui_widget_halo2 *map_line = screens_halo2_find_label(screen->root, UI_LOBBY_LABEL_MAP_LINE_HALO2);
		long length;

		for (length = 0; buffer[length]; length++);
		if (map_line && length < UI_TEXT_HALO2_CAPACITY - 2)
		{
			unsigned short line[UI_TEXT_HALO2_CAPACITY];

			memcpy(line, map_line->text.characters, sizeof(line));
			line[UI_TEXT_HALO2_CAPACITY - 1] = 0;
			screens_halo2_parse_text_substitutions(line);
			buffer[length++] = ' ';
			for (c = 0; line[c] && length < UI_TEXT_HALO2_CAPACITY - 1; c++)
				buffer[length++] = line[c];
			buffer[length] = 0;
		}
	}
	for (c = 0; buffer[c]; c++)
		sum = sum * 31 + buffer[c];
	if (sum != screen->lobby_shown_game)
	{
		char line[160];
		long length = snprintf(line, sizeof(line), "halo2 engine: the lobby's game: ");

		for (c = 0; buffer[c] && length < (long)sizeof(line) - 2; c++)
			line[length++] = buffer[c] >= 0x20 && buffer[c] < 0x7F ? (char)buffer[c] : '?';
		line[length] = 0;
		platform_log("%s", line);
		screen->lobby_shown_game = sum;
	}
}

/* K session_lobby_screen_update_map_image (@retail 0x250332), a custom
game's: the session map's picture; no map or entry leaves it as it is */
static void screens_halo2_lobby_update_map_image(
	struct ui_screen_halo2 *screen)
{
	struct multiplayer_level_halo2 const *level;
	struct ui_widget_halo2 *picture;
	long campaign_id, map_id;

	if (!screens_halo2_session_lobby_get_map(&campaign_id, &map_id) || campaign_id != NONE)
		return;
	level = levels_halo2_find_multiplayer(map_id);
	picture = screens_halo2_find_child(screen->root, _ui_widget_halo2_image, UI_LOBBY_IMAGE_MAP_HALO2);
	if (level && picture)
		picture->bitmap_override = level->picture.index;
}

/* K session_lobby_get_map (@retail 0x19a84e) */
static boolean screens_halo2_session_lobby_get_map(
	long *campaign_id,
	long *map_id)
{
	int32_t campaign, map;

	if (!network_halo2_lobby_get_map(&campaign, &map, NULL))
		return FALSE;
	*campaign_id = campaign;
	*map_id = map;
	return TRUE;
}

/* K session_lobby_has_valid_game (@retail 0x2510e1): a map and a variant
with a campaign or a game type from 1 to 9 */
static boolean screens_halo2_session_lobby_has_valid_game(
	void)
{
	struct game_variant_halo2 variant;
	long campaign_id, map_id;

	if (!screens_halo2_session_lobby_get_map(&campaign_id, &map_id) || !network_halo2_lobby_get_variant(&variant))
		return FALSE;
	if (campaign_id != NONE)
		return TRUE;
	return variant.engine_type >= GAME_ENGINE_HALO2_TYPE_CAPTURE_THE_FLAG && variant.engine_type <= GAME_ENGINE_HALO2_TYPE_ASSAULT;
}

/* K session_lobby_set_map (@retail 0x19a6f2): the leader asks for the
map by its scenario path. (Ours: no saved preferences, so the map isn't
kept as the last one) */
static boolean screens_halo2_session_lobby_set_map(
	long campaign_id,
	long map_id)
{
	char const *path = levels_halo2_scenario_path(campaign_id, map_id);

	return path && network_halo2_lobby_set_map((int32_t)campaign_id, (int32_t)map_id, path);
}

/* K session_lobby_set_variant (@retail 0x19a728): the leader asks for a
valid variant (or none). (Ours: no campaign difficulty to clear, no saved
preferences for its name) */
static boolean screens_halo2_session_lobby_set_variant(
	struct game_variant_halo2 const *variant)
{
	if (variant && variant->engine_type != GAME_ENGINE_HALO2_TYPE_INACTIVE && !game_variant_halo2_is_valid(variant))
		return FALSE;
	return network_halo2_lobby_set_variant(variant) != 0;
}

/* K session_lobby_restore_custom_game (@retail 0x19a864): the last map
and variant, else the first multiplayer map and Slayer's defaults. (Ours:
no saved preferences, so always the first map and Slayer) */
static void screens_halo2_session_lobby_restore_custom_game(
	void)
{
	struct game_variant_halo2 variant;
	long map_id = NONE;

	if (map_id == NONE || !screens_halo2_session_lobby_set_map(NONE, map_id))
	{
		map_id = levels_halo2_first_multiplayer_map();
		screens_halo2_session_lobby_set_map(NONE, map_id);
	}
	game_variant_halo2_initialize_defaults(&variant, _game_variant_defaults_halo2_slayer);
	screens_halo2_session_lobby_set_variant(&variant);
}

/* K session_lobby_repair_custom_game (@retail 0x251121): a custom game's
lobby restores its game; always true. (Ours: a System Link party is always
a custom game's) */
static boolean screens_halo2_session_lobby_repair_custom_game(
	void)
{
	screens_halo2_session_lobby_restore_custom_game();
	return TRUE;
}

/* K c_session_lobby_screen::update_tree (@retail 0x24fd74) with
update_countdown (@retail 0x250a8b): the count the lobby shows, the
leader stopping the timer when the lobby can't start, then the help, the
status and the player list. (Ours: the count logged where K plays the
countdown sound; one pane, the custom game's; the variant's, map's and
privacy's texts wait) */
static void screens_halo2_lobby_update(
	struct ui_screen_halo2 *screen)
{
	boolean leads_party = network_halo2_lobby_is_leader() != 0;
	long status;

	/* K c_session_lobby_screen::update_tree (@retail 0x24fd74): settings the
	lobby found invalid are repaired first */
	if (screen->settings_invalid && screens_halo2_session_lobby_repair_custom_game())
		screen->settings_invalid = FALSE;
	/* K update_tree: the team choices follow the game */
	screens_halo2_lobby_reset_teams_on_game_change(screen);

	if (network_halo2_lobby_is_counting_down_starting_or_playing())
	{
		long previous = screen->countdown_seconds;

		screen->countdown_seconds = network_halo2_lobby_countdown_seconds();
		if (screen->countdown_seconds != previous)
			platform_log("halo2 engine: lobby shows %ld", screen->countdown_seconds);
	}
	else
		screen->countdown_seconds = NONE;
	if (network_halo2_lobby_is_leader())
	{
		status = network_halo2_lobby_status();
		if (status != _network_halo2_lobby_status_loading_map && (status <= _network_halo2_lobby_status_waiting_for_leader ||
			status > _network_halo2_lobby_status_counting_down))
			screens_halo2_lobby_stop_or_restart_countdown();
	}
	if (network_halo2_lobby_menu_state() != _network_halo2_session_menu_none)
	{
		/* K session_lobby_screen_update_leader_buttons (@retail 0x250dae):
		the leader sees Start and Settings, the others the leader's name.
		(Ours: the focus stays where it is when the leader changes) */
		if (screen->button)
			screen->button->is_visible = leads_party;
		if (screen->settings_button)
			screen->settings_button->is_visible = leads_party;
		screens_halo2_set_child_visible(screen->root, _ui_widget_halo2_label, UI_LOBBY_LABEL_WAIT_FOR_LEADER_HALO2,
			!leads_party);
		screens_halo2_lobby_update_help_text(screen, leads_party);
		screens_halo2_lobby_update_status_text(screen, leads_party);
		/* K session_lobby_screen_update_variant_info (@retail 0x2501c0):
		the prior stats' prompt only with saved results, none yet; K
		c_session_lobby_screen::update_alone_hint_text (@retail 0x2508a8):
		the hint only on Xbox Live, never System Link */
		screens_halo2_set_child_visible(screen->root, _ui_widget_halo2_label, UI_LOBBY_LABEL_LAST_RESULTS_HALO2, FALSE);
		screens_halo2_set_child_visible(screen->root, _ui_widget_halo2_label, UI_LOBBY_LABEL_ALONE_HALO2, FALSE);
		{
			struct game_variant_halo2 variant;

			/* K update_tree: an inactive engine is no variant */
			if (network_halo2_lobby_get_variant(&variant) && variant.engine_type != GAME_ENGINE_HALO2_TYPE_INACTIVE)
				screens_halo2_lobby_update_variant_info(screen, &variant);
		}
		screens_halo2_lobby_update_map_image(screen);
	}
	screens_halo2_lobby_update_player_list(screen);
}

/* ---------- private code: Game Setup (the squad settings, the maps, the
game types and the variants, in the submenu window) */

/* (ours, for the logs) a line with a text in ASCII */
static void screens_halo2_log_text(
	char const *prefix,
	unsigned short const *text)
{
	char line[192];
	long length = snprintf(line, sizeof(line), "%s", prefix);
	long c;

	for (c = 0; text && text[c] && length < (long)sizeof(line) - 2; c++)
		line[length++] = text[c] >= 0x20 && text[c] < 0x7F ? (char)text[c] : '?';
	line[length] = 0;
	platform_log("%s", line);
}

/* K c_label_widget_base::widget_text_set_from_screen on one of the
screen's own labels */
static void screens_halo2_screen_label_from_screen(
	struct ui_screen_halo2 *screen,
	short label_index,
	long string_handle)
{
	struct ui_widget_halo2 *text = screens_halo2_find_label(screen->root, label_index);
	unsigned short buffer[UI_TEXT_HALO2_CAPACITY];

	if (!text)
		return;
	buffer[0] = 0;
	if (string_handle && string_handle != NONE)
		screens_halo2_screen_get_string(screen, string_handle, buffer);
	screens_halo2_text_set(&text->text, buffer);
}

static void screens_halo2_screen_label_text(
	struct ui_screen_halo2 *screen,
	short label_index,
	unsigned short const *string)
{
	struct ui_widget_halo2 *text = screens_halo2_find_label(screen->root, label_index);
	static unsigned short const empty[1] = { 0 };

	if (text)
		screens_halo2_text_set(&text->text, string ? string : empty);
}

/* K string_get_number_handle (string_id_numbers.cpp): the string id of
a number from 0 to 100, its digit count in the top byte over 0x30A plus
the number (the table's rule), NONE past it */
static long screens_halo2_number_handle(
	long number)
{
	if (number < 0 || number > GAME_VARIANT_HALO2_LAST_PRESET_TEXT_INDEX)
		return NONE;
	return ((number < 10 ? 1L : number < 100 ? 2L : 3L) << 24) | (0x30A + number);
}

/* K c_custom_game_profile_screen::update_tree's game type texts and
icon frame by saved type (race and headhunter as juggernaut) */
static void screens_halo2_game_type_info(
	long file_type,
	long *name,
	long *description,
	long *frame)
{
	switch (file_type)
	{
	case _saved_game_type_halo2_assault:
		*name = 0x110001D8, *description = 0x180001CE, *frame = _game_type_row_halo2_assault;
		break;
	case _saved_game_type_halo2_capture_the_flag:
		*name = 0x1A0001D7, *description = 0x210001CD, *frame = _game_type_row_halo2_capture_the_flag;
		break;
	case _saved_game_type_halo2_slayer:
		*name = 0x100001D1, *description = 0x170001C7, *frame = _game_type_row_halo2_slayer;
		break;
	case _saved_game_type_halo2_oddball:
		*name = 0x110001D4, *description = 0x180001CA, *frame = _game_type_row_halo2_oddball;
		break;
	case _saved_game_type_halo2_king_of_the_hill:
		*name = 0x1A0001D2, *description = 0x210001C8, *frame = _game_type_row_halo2_king_of_the_hill;
		break;
	case _saved_game_type_halo2_territories:
		*name = 0x150001D9, *description = 0x1C0001CF, *frame = _game_type_row_halo2_territories;
		break;
	default:
		*name = 0x140001D5, *description = 0x1B0001CB, *frame = _game_type_row_halo2_juggernaut;
		break;
	}
}

/* K c_screen_with_menu::load with each list's records: K
c_squad_setting_list (@retail 0x2bb4d2, a System Link custom game's four
settings, seven rows), c_custom_game_maps_list (@retail 0x2c9928),
c_game_engine_variant_category_list (@retail 0x2c55f8, no online play so
all seven) and c_saved_variant_menu::fill (@retail 0x2ca0d9); the focus on
the first row (K fill_and_select_first). Then K c_squad_settings_screen::
load (@retail 0x2bbb6d): the buttons' help, X for privacy as the lobby is
networked. (Ours: no saved preferences, so no last map, game type or
variant to focus; no saved variants, so the built-ins alone; a downloaded
map needs the campaign finished, which no saved profile has yet, so those
are left out) */
static void screens_halo2_game_setup_load(
	struct ui_screen_halo2 *screen)
{
	long row_count = NONE;
	long i;

	screen->record_count = 0;
	screen->shown_focus = NONE - 1;
	switch (screen->kind)
	{
	case _screen_kind_halo2_squad_settings:
		screen->records[screen->record_count++] = _squad_setting_halo2_map;
		screen->records[screen->record_count++] = _squad_setting_halo2_game_type;
		screen->records[screen->record_count++] = _squad_setting_halo2_variant_rules;
		screen->records[screen->record_count++] = _squad_setting_halo2_switch_to_campaign;
		row_count = UI_SQUAD_VISIBLE_SETTING_COUNT_HALO2;
		break;
	case _screen_kind_halo2_custom_game_maps:
	{
		long map_ids[UI_LIST_RECORD_LIMIT_HALO2];
		long count = levels_halo2_build_multiplayer_list(map_ids, UI_LIST_RECORD_LIMIT_HALO2);

		for (i = 0; i < count; i++)
		{
			struct multiplayer_level_halo2 const *level = levels_halo2_find_multiplayer(map_ids[i]);

			if (level && !(level->flags & LEVEL_HALO2_IS_DOWNLOADED_FLAG))
				screen->records[screen->record_count++] = map_ids[i];
		}
		break;
	}
	case _screen_kind_halo2_game_types:
	{
		static long const codes[UI_GAME_TYPE_ROW_COUNT_HALO2] =
		{
			_game_type_row_halo2_slayer, _game_type_row_halo2_king_of_the_hill, _game_type_row_halo2_oddball,
			_game_type_row_halo2_juggernaut, _game_type_row_halo2_capture_the_flag, _game_type_row_halo2_assault,
			_game_type_row_halo2_territories
		};

		for (i = 0; i < UI_GAME_TYPE_ROW_COUNT_HALO2; i++)
			screen->records[screen->record_count++] = codes[i];
		break;
	}
	case _screen_kind_halo2_variants:
		screen->record_count = game_variant_halo2_builtins_by_type(screen->game_type, screen->records,
			UI_LIST_RECORD_LIMIT_HALO2);
		break;
	}
	screen->list = screens_halo2_list_new(screen, row_count);
	if (!screen->list)
		return;
	screens_halo2_build(screen, NULL, 0, screen->list);
	screens_halo2_list_assign_initial_records(screen);
	screens_halo2_list_bind_rows(screen);
	if (screen->list->child)
		screens_halo2_set_focus(screen->list->child);
	if (screen->kind == _screen_kind_halo2_squad_settings)
		screens_halo2_screen_label_from_screen(screen, UI_SQUAD_LABEL_BUTTONS_HALO2, UI_TEXT_SQUAD_BUTTONS_NETWORKED_HALO2);
	/* (ours, for the logs) the records */
	{
		char line[512];
		long length = snprintf(line, sizeof(line), "halo2 engine: game setup screen %ld lists %ld:", screen->screen_id,
			screen->record_count);

		for (i = 0; i < screen->record_count && length < (long)sizeof(line) - 48; i++)
		{
			unsigned short const *name = NULL;
			long c;

			if (screen->kind == _screen_kind_halo2_custom_game_maps)
				name = levels_halo2_multiplayer_name(levels_halo2_find_multiplayer(screen->records[i]));
			else if (screen->kind == _screen_kind_halo2_variants && game_variant_halo2_builtin_get(screen->records[i]))
				name = game_variant_halo2_builtin_get(screen->records[i])->name;
			length += snprintf(line + length, sizeof(line) - (size_t)length, "%s ", i ? "," : "");
			if (name)
			{
				for (c = 0; name[c] && length < (long)sizeof(line) - 2; c++)
					line[length++] = name[c] >= 0x20 && name[c] < 0x7F ? (char)name[c] : '?';
				line[length] = 0;
			}
			else
				length += snprintf(line + length, sizeof(line) - (size_t)length, "%ld", screen->records[i]);
		}
		platform_log("%s", line);
	}
}

/* each frame: K c_squad_settings_screen::update_tree (@retail 0x2bbbf6),
c_custom_game_maps_screen::update_tree (@retail 0x2c9b7c) and
c_custom_game_profile_screen::update_tree (@retail 0x2cad45) with
update_variant_info (@retail 0x2caf0f): the focused record's texts and
picture. (Ours: the game type's icon on the squad settings, a frame of the
screen's own bitmaps, waits) */
static void screens_halo2_game_setup_update(
	struct ui_screen_halo2 *screen)
{
	struct ui_widget_halo2 *row = screens_halo2_list_focused_row(screen);
	long datum = row ? row->datum_index : NONE;

	switch (screen->kind)
	{
	case _screen_kind_halo2_squad_settings:
	{
		struct ui_widget_halo2 *picture = screens_halo2_find_child(screen->root, _ui_widget_halo2_image,
			UI_SQUAD_IMAGE_PICTURE_HALO2);
		long name = 0, description = 0, line = 0, frame = 0;
		long campaign_id, map_id;

		if (picture)
			picture->bitmap_override = NONE;
		switch (datum)
		{
		case _squad_setting_halo2_map:
			name = 0x0F0005E0, description = 0x0B0005EC, line = 0x030005F4;
			if (picture && screens_halo2_session_lobby_get_map(&campaign_id, &map_id))
			{
				struct multiplayer_level_halo2 const *level = levels_halo2_find_multiplayer(map_id);

				if (level && level->picture.index != NONE)
					picture->bitmap_override = level->picture.index;
			}
			break;
		case _squad_setting_halo2_game_type:
			name = 0x130005E1, description = 0x0F0005ED, line = 0x0700055D;
			break;
		case _squad_setting_halo2_variant_rules:
			name = 0x120005DF, description = 0x0F0005ED, line = 0x0700055D, frame = UI_SQUAD_PICTURE_VARIANT_RULES_HALO2;
			break;
		case _squad_setting_halo2_switch_to_campaign:
			name = 0x130005E8, description = 0x0E0005DB, frame = UI_SQUAD_PICTURE_CAMPAIGN_HALO2;
			break;
		}
		screens_halo2_screen_label_from_screen(screen, UI_SQUAD_LABEL_NAME_HALO2, name);
		screens_halo2_screen_label_from_screen(screen, UI_SQUAD_LABEL_DESCRIPTION_HALO2, description);
		screens_halo2_screen_label_from_screen(screen, UI_SQUAD_LABEL_LINE_HALO2, line);
		if (picture && picture->bitmap && frame < screens_halo2_bitmap_count(picture->bitmap->bitmap.index))
			picture->frame_index = (short)frame;
		break;
	}
	case _screen_kind_halo2_custom_game_maps:
	{
		struct multiplayer_level_halo2 const *level = levels_halo2_find_multiplayer(datum);
		struct ui_widget_halo2 *picture = screens_halo2_find_child(screen->root, _ui_widget_halo2_image,
			UI_MAPS_IMAGE_PICTURE_HALO2);

		if (level)
		{
			if (picture)
				picture->bitmap_override = level->picture.index;
			screens_halo2_screen_label_text(screen, UI_MAPS_LABEL_DESCRIPTION_HALO2, levels_halo2_multiplayer_description(level));
		}
		break;
	}
	case _screen_kind_halo2_variants:
	{
		struct game_variant_halo2 const *variant = game_variant_halo2_builtin_get(datum);
		struct ui_widget_halo2 *type_image = screens_halo2_find_child(screen->root, _ui_widget_halo2_image,
			UI_VARIANT_IMAGE_GAME_TYPE_HALO2);
		struct ui_widget_halo2 *hidden = screens_halo2_find_child(screen->root, _ui_widget_halo2_image,
			UI_VARIANT_IMAGE_HIDDEN_HALO2);
		struct ui_widget_halo2 *builtin = screens_halo2_find_label(screen->root, UI_VARIANT_LABEL_BUILTIN_HALO2);
		long name, description, frame;

		screens_halo2_game_type_info(screen->game_type, &name, &description, &frame);
		screens_halo2_screen_label_from_screen(screen, UI_VARIANT_LABEL_GAME_TYPE_DESCRIPTION_HALO2, description);
		screens_halo2_screen_label_from_screen(screen, UI_VARIANT_LABEL_GAME_TYPE_NAME_HALO2, name);
		if (type_image)
		{
			type_image->is_visible = TRUE;
			if (type_image->bitmap && frame < screens_halo2_bitmap_count(type_image->bitmap->bitmap.index))
				type_image->frame_index = (short)frame;
		}
		if (variant)
		{
			long text = screens_halo2_number_handle(variant->preset_text_index);

			/* the built-ins' mark */
			if (builtin)
				builtin->is_visible = TRUE;
			if (hidden)
				hidden->is_visible = FALSE;
			screens_halo2_screen_label_text(screen, UI_VARIANT_LABEL_NAME_HALO2, variant->name);
			screens_halo2_screen_label_from_screen(screen, UI_VARIANT_LABEL_DESCRIPTION_HALO2,
				text != NONE ? text : UI_TEXT_NONE_HALO2);
		}
		break;
	}
	case _screen_kind_halo2_game_types:
		/* K c_variant_game_engine_type_screen: no update of its own */
		break;
	default:
		return;
	}
	/* (ours, for the logs) the focus's moves */
	if (datum != screen->shown_focus)
	{
		char prefix[96];
		unsigned short const *name = NULL;
		struct ui_widget_halo2 *label = row ? screens_halo2_find_label(row, 0) : NULL;

		if (label)
			name = label->text.characters;
		snprintf(prefix, sizeof(prefix), "halo2 engine: game setup screen %ld focus: ", screen->screen_id);
		screens_halo2_log_text(prefix, name);
		screen->shown_focus = datum;
	}
}

/* K the lists' handle_item: c_squad_setting_list (@retail 0x2bb801) opens
the maps (K squad_settings_open_maps @retail 0x2bb8ac) or the game types
(K squad_settings_open_game_types @retail 0x2bb8df) in the submenu
window; c_custom_game_maps_list (@retail 0x2c9b17) asks for the map and
closes; c_game_engine_variant_category_list (@retail 0x2c5897) opens the
type's variants for the squad (K variant_<type>_screen_load_squad, a
submenu); c_saved_variant_menu (@retail 0x2ca284) asks for the variant
and closes. (Ours: the variant rules' pages and the campaign aren't here
yet) */
static void screens_halo2_game_setup_handle_item(
	struct ui_screen_halo2 *screen,
	long datum_index,
	long controller_index)
{
	unsigned short user_flags = (unsigned short)(1 << controller_index);

	if (datum_index == NONE)
		return;
	switch (screen->kind)
	{
	case _screen_kind_halo2_squad_settings:
		switch (datum_index)
		{
		case _squad_setting_halo2_map:
			screens_halo2_open_screen(_screen_kind_halo2_custom_game_maps, _screen_halo2_maps_for_squad,
				_ui_window_halo2_submenu, user_flags, FALSE);
			break;
		case _squad_setting_halo2_game_type:
			screens_halo2_open_screen(_screen_kind_halo2_game_types, _screen_halo2_variant_engines_for_squad,
				_ui_window_halo2_submenu, user_flags, FALSE);
			break;
		default:
			platform_log("halo2 engine: game setup: setting %ld is not here yet", datum_index);
			break;
		}
		break;
	case _screen_kind_halo2_custom_game_maps:
	{
		boolean made = screens_halo2_session_lobby_set_map(NONE, datum_index);

		platform_log("halo2 engine: game setup: map %ld %s", datum_index, made ? "asked for" : "refused");
		if (!(screen->root->animation.kind_flags & (1 << _animation_halo2_closing_bit)))
			screens_halo2_start_animation(screen->root, _widget_animation_halo2_close);
		screens_halo2_globals.windows[screen->window].focus = NULL;
		break;
	}
	case _screen_kind_halo2_game_types:
	{
		long file_type;
		struct ui_screen_halo2 *variants;

		screens_halo2_game_type_text(datum_index, &file_type);
		variants = screens_halo2_open_screen(_screen_kind_halo2_variants, _screen_halo2_variants_for_squad,
			_ui_window_halo2_submenu, user_flags, FALSE);
		if (variants)
			variants->game_type = file_type;
		break;
	}
	case _screen_kind_halo2_variants:
	{
		struct game_variant_halo2 const *variant = game_variant_halo2_builtin_get(datum_index);
		boolean made = variant && screens_halo2_session_lobby_set_variant(variant);

		if (variant)
			screens_halo2_log_text(made ? "halo2 engine: game setup: variant asked for: " :
				"halo2 engine: game setup: variant refused: ", variant->name);
		screens_halo2_start_animation(screen->root, _widget_animation_halo2_close);
		screens_halo2_globals.windows[screen->window].focus = NULL;
		break;
	}
	}
}

/* K session_lobby_update_screen (@retail 0x199b08) and
session_lobby_sync_menu, the lobby's part: a party in its lobby opens the
lobby's screen in the menu window for every controller, from any menu
outside the lobby and the game; once the party is gone, a System Link
lobby goes back to the squad browser (K show_system_link_browser, the
browser opened to start over, where K first looks for it in the menus'
history). (Ours: the session's one local player counts as a local
player; no history, so the browser always opens anew) */
static void screens_halo2_session_lobby_update_screen(
	void)
{
	struct ui_window_halo2 *window = &screens_halo2_globals.windows[_ui_window_halo2_menu];
	long focused = window->next ? window->next->screen_id : screens_halo2_focused_screen_id();

	if (network_halo2_lobby_menu_state() == _network_halo2_session_menu_lobby && focused != _screen_halo2_lobby)
	{
		struct ui_screen_halo2 *screen = screens_halo2_screen_new(_screen_kind_halo2_lobby, _screen_halo2_lobby,
			_ui_window_halo2_menu, 0xFFFF);

		if (screen)
		{
			screens_halo2_set_next(screen, FALSE);
			platform_log("halo2 engine: the lobby opens");
		}
	}
	else if (network_halo2_lobby_menu_state() == _network_halo2_session_menu_none && !window->next &&
		window->current && window->current->kind == _screen_kind_halo2_lobby)
	{
		if (screens_halo2_open_screen(_screen_kind_halo2_squad_browser, _screen_halo2_find_party, _ui_window_halo2_menu,
			screens_halo2_signed_in_mask(), FALSE))
			platform_log("halo2 engine: no party: the lobby goes back to the squad browser");
	}
	if (window->current && window->current->kind == _screen_kind_halo2_lobby)
		screens_halo2_lobby_update(window->current);
}

/* K c_widget::on_event: the focused widget, then its parents (K
c_menu_push_button::on_event, c_press_start_screen::on_event,
c_ui_screen::on_event) */
static boolean screens_halo2_widget_on_event(
	struct ui_widget_halo2 *widget,
	long button,
	long controller_index)
{
	if (widget && widget->screen->kind == _screen_kind_halo2_lobby)
		return (widget->screen->user_flags & (1 << controller_index)) && screens_halo2_lobby_on_event(widget, button);
	for (; widget; widget = widget->parent)
	{
		if (!(widget->screen->user_flags & (1 << controller_index)))
			continue;
		if (widget->type == _ui_widget_halo2_list_row && widget->parent && widget->parent == widget->screen->list &&
			screens_halo2_list_on_event(widget, button, controller_index))
			return TRUE;
		if (widget->type == _ui_widget_halo2_screen && widget->screen->kind == _screen_kind_halo2_signin)
			return screens_halo2_signin_on_event(widget->screen, button, controller_index);
		if (widget->type == _ui_widget_halo2_screen && widget->screen->kind == _screen_kind_halo2_squad_browser &&
			screens_halo2_browser_on_event(widget->screen, button))
			return TRUE;
		if (widget->type == _ui_widget_halo2_screen && widget->screen->kind == _screen_kind_halo2_main_menu &&
			(button == _ui_halo2_button_b || button == _ui_halo2_button_back))
		{
			screens_halo2_sign_out_all();
			return TRUE;
		}
		if (widget->type == _ui_widget_halo2_button && widget->screen->kind == _screen_kind_halo2_press_start &&
			(button == _ui_halo2_button_a || button == _ui_halo2_button_start))
		{
			screens_halo2_press_start_handle_start(controller_index);
			return TRUE;
		}
		/* K c_ui_screen::on_event: B or Back goes back (K window_manager_go_back),
		in the submenu window the screen's close */
		if (widget->type == _ui_widget_halo2_screen && (button == _ui_halo2_button_b || button == _ui_halo2_button_back) &&
			(widget->screen->kind == _screen_kind_halo2_squad_settings ||
			widget->screen->kind == _screen_kind_halo2_custom_game_maps ||
			widget->screen->kind == _screen_kind_halo2_game_types || widget->screen->kind == _screen_kind_halo2_variants))
		{
			platform_log("halo2 engine: game setup: back");
			screens_halo2_go_back(widget->screen);
			return TRUE;
		}
		if (widget->type == _ui_widget_halo2_screen && (button == _ui_halo2_button_b || button == _ui_halo2_button_back) &&
			widget->screen->kind == _screen_kind_halo2_profile_mode)
		{
			/* K window_manager_go_back: the submenu closes back to Press Start */
			struct ui_window_halo2 *window = &screens_halo2_globals.windows[widget->screen->window];

			if (!(widget->animation.kind_flags & (1 << _animation_halo2_closing_bit)))
				screens_halo2_start_animation(widget, _widget_animation_halo2_close_on_return);
			window->focus = NULL;
			return TRUE;
		}
	}
	return FALSE;
}

/* ---------- private code: drawing */

/* K ui_project_point (@retail 0x2360c3) into the Xbox's 640 by 480 window,
then (ours) that window scaled to the view's height and centered */
static void screens_halo2_project_point(
	real *x,
	real *y,
	real *z)
{
	real reference_depth = screens_halo2_globals.depth_range[1];
	real scale;

	if (fabs(reference_depth) < 1e-6f)
		reference_depth = 1.0f;
	*z += reference_depth;
	if (*z >= 0.0f)
		*z = *z > 1.0f ? *z : 1.0f;
	else
		*z = -1.0f < *z ? -1.0f : *z;
	scale = 1.0f / ((1.0f / reference_depth) * *z);
	*x = *x * scale + (real)UI_HALF_SCREEN_WIDTH_HALO2;
	*y = (real)UI_HALF_SCREEN_HEIGHT_HALO2 - *y * scale;
	*z -= reference_depth;
	*x = *x * screens_halo2_globals.scale + screens_halo2_globals.offset_x;
	*y = *y * screens_halo2_globals.scale + screens_halo2_globals.offset_y;
}

/* K widget_project_bounds (@retail 0x22ea81) with ui_project_rectangle
(@retail 0x23618e) */
static void screens_halo2_project_bounds(
	struct ui_widget_halo2 const *widget,
	real rectangle[4])
{
	real z0 = widget->animation.offset[2], z1 = widget->animation.offset[2];

	rectangle[0] = widget->bounds.left + widget->animation.offset[0];
	rectangle[1] = widget->bounds.top + widget->animation.offset[1];
	rectangle[2] = widget->bounds.right + widget->animation.offset[0];
	rectangle[3] = widget->bounds.bottom + widget->animation.offset[1];
	screens_halo2_project_point(&rectangle[0], &rectangle[1], &z0);
	screens_halo2_project_point(&rectangle[2], &rectangle[3], &z1);
}

/* K ui_draw_textured_rectangle (@retail 0x23675a): the quad once the texture
is there */
static void screens_halo2_draw_textured_rectangle(
	long tag_index,
	long bitmap_index,
	real const texture[4], /* left, top, right, bottom */
	unsigned long color,
	long mode,
	real const bounds[4]) /* x0, y0, x1, y1 */
{
	struct D3DBaseTexture *handle = bitmaps_halo2_texture(tag_index, bitmap_index);
	real corners[4][2];
	real coordinates[4][2];
	long i;

	if (!handle)
	{
		screens_halo2_globals.widgets_waiting++;
		return;
	}
	corners[0][0] = bounds[0];
	corners[0][1] = bounds[1];
	corners[1][0] = bounds[2];
	corners[1][1] = bounds[1];
	corners[2][0] = bounds[2];
	corners[2][1] = bounds[3];
	corners[3][0] = bounds[0];
	corners[3][1] = bounds[3];
	for (i = 0; i < 4; i++)
	{
		coordinates[i][0] = i % 3 ? texture[2] : texture[0];
		coordinates[i][1] = i > 1 ? texture[3] : texture[1];
	}
	interface_quads_halo2_set_blend_mode(mode);
	interface_quads_halo2_draw_bitmap(handle, (real const (*)[2])corners, (real const (*)[2])coordinates, color);
	interface_quads_halo2_set_blend_mode(_interface_blend_halo2_alpha);
	screens_halo2_globals.widgets_drawn++;
}

/* K ui_draw_sprite (@retail 0x235e5e), the whole image clamped to its edges */
static void screens_halo2_draw_sprite(
	long tag_index,
	long bitmap_index,
	struct bitmap_element_halo2 const *element,
	real const from[4],
	real const to[4],
	unsigned long color,
	long mode)
{
	real width = element->width > 1 ? (real)element->width : 1.0f;
	real height = element->height > 1 ? (real)element->height : 1.0f;
	real texture[4];

	texture[0] = 0.0f;
	texture[1] = 0.0f;
	texture[2] = (from[2] - from[0]) / width;
	texture[3] = (from[3] - from[1]) / height;
	if (texture[2] > 1.0f)
		texture[2] = 1.0f;
	if (texture[3] > 1.0f)
		texture[3] = 1.0f;
	if (element->flags & BITMAP_HALO2_LINEAR_FLAG)
	{
		texture[2] *= (real)element->width;
		texture[3] *= (real)element->height;
	}
	screens_halo2_draw_textured_rectangle(tag_index, bitmap_index, texture, color, mode, to);
}

/* K ui_draw_scrolling_bitmap (@retail 0x235f31): four pieces that meet at
split */
static void screens_halo2_draw_scrolling_bitmap(
	long tag_index,
	long bitmap_index,
	struct bitmap_element_halo2 const *element,
	real const destination[4],
	real const split[2],
	unsigned long color,
	long mode)
{
	long i;

	for (i = 0; i < 4; i++)
	{
		real bounds[4], texture[4];
		real middle_x = (destination[2] - destination[0]) * split[0] + destination[0];
		real middle_y = (destination[3] - destination[1]) * split[1] + destination[1];
		boolean right = (i & 1) != 0;
		boolean bottom = (i & 2) != 0;

		bounds[0] = right ? middle_x : destination[0];
		bounds[2] = right ? destination[2] : middle_x;
		bounds[1] = bottom ? middle_y : destination[1];
		bounds[3] = bottom ? destination[3] : middle_y;
		texture[0] = right ? 0.0f : 1.0f - split[0];
		texture[2] = right ? 1.0f - split[0] : 1.0f;
		texture[1] = bottom ? 0.0f : 1.0f - split[1];
		texture[3] = bottom ? 1.0f - split[1] : 1.0f;
		if (bounds[2] - bounds[0] >= 1.0f && bounds[3] - bounds[1] >= 1.0f)
		{
			if (element->flags & BITMAP_HALO2_LINEAR_FLAG)
			{
				texture[0] *= (real)element->width;
				texture[2] *= (real)element->width;
				texture[1] *= (real)element->height;
				texture[3] *= (real)element->height;
			}
			screens_halo2_draw_textured_rectangle(tag_index, bitmap_index, texture, color, mode, bounds);
		}
	}
}

static unsigned long screens_halo2_pack_color(
	real alpha,
	real const *rgb)
{
	real channels[4];
	unsigned long color = 0;
	long i;

	channels[0] = alpha;
	channels[1] = rgb[0];
	channels[2] = rgb[1];
	channels[3] = rgb[2];
	for (i = 0; i < 4; i++)
	{
		real value = channels[i] * 255.0f;
		long byte_value = (long)floor(value + 0.5f);

		byte_value = byte_value < 0 ? 0 : byte_value > 255 ? 255 : byte_value;
		color = (color << 8) | (unsigned long)byte_value;
	}
	return color;
}

/* K c_ui_image::render (@retail 0x2b0540) and bitmap_widget_draw_bitmap
(@retail 0x2b0565); (ours) progress bars wait */
static void screens_halo2_image_render(
	struct ui_widget_halo2 const *widget)
{
	struct bitmap_block_halo2 const *definition = widget->bitmap;
	struct bitmap_element_halo2 const *element;
	real source[4], rectangle[4];
	unsigned long color;
	long mode, bitmap_index;
	short frame_index;

	if (!definition || (definition->flags & FLAG(_bitmap_block_halo2_progress_bar_bit)))
		return;
	/* K bitmap_widget_set_bitmap: a bitmap set in place of the definition's draws its first image */
	bitmap_index = widget->bitmap_override != NONE ? widget->bitmap_override : definition->bitmap.index;
	frame_index = widget->bitmap_override != NONE ? 0 : widget->frame_index;
	if (bitmap_index == NONE)
		return;
	element = screens_halo2_bitmap_element(bitmap_index, frame_index);
	if (!element)
		element = screens_halo2_bitmap_element(bitmap_index, 0);
	if (!element)
		return;
	color = screens_halo2_pack_color(widget->animation.opacity, widget->color);
	source[0] = source[1] = 0.0f;
	source[2] = (real)element->width;
	source[3] = (real)element->height;
	screens_halo2_project_bounds(widget, rectangle);
	/* K: draw mode 1 multiplies, every other mode blends by alpha */
	mode = definition->draw_mode == 1 ? _interface_blend_halo2_multiply : _interface_blend_halo2_alpha;
	if (definition->scroll_speed_x == 0.0f && definition->scroll_speed_y == 0.0f)
		screens_halo2_draw_sprite(bitmap_index, frame_index, element, source, rectangle, color, mode);
	else
		screens_halo2_draw_scrolling_bitmap(bitmap_index, frame_index, element, rectangle,
			widget->scroll_offset, color, mode);
}

/* K widget_text_draw (@retail 0x22cd48): the text in its box, typed out,
pulsing and in capitals as its flags say */
static void screens_halo2_text_draw(
	struct ui_text_halo2 *text,
	struct widget_bounds_halo2 const *bounds,
	real depth,
	real alpha)
{
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();
	unsigned short buffer[UI_TEXT_HALO2_CAPACITY];
	struct short_rectangle_halo2 projected;
	real x0, y0, z0, x1, y1, z1;
	real color[4], shadow[4];
	real scale;
	long i;

	if (!text->characters[0] || bounds->right == bounds->left || bounds->bottom == bounds->top)
		return;
	for (i = 0; text->characters[i] && i < UI_TEXT_HALO2_CAPACITY - 1; i++)
		buffer[i] = text->characters[i];
	buffer[i] = 0;
	if (text->cursor >= 0)
	{
		unsigned short cursor_character = globals ? globals->cursor_character : UI_DEFAULT_CURSOR_CHARACTER_HALO2;
		long cursor = text->cursor <= UI_TEXT_HALO2_CAPACITY - 2 ? text->cursor : UI_TEXT_HALO2_CAPACITY - 2;

		buffer[cursor] = cursor_character;
		buffer[cursor + 1] = 0;
		text->cursor = (short)cursor;
		if (!text->cursor_update_time)
		{
			text->cursor_update_time = screens_halo2_globals.time_ms;
		}
		else if (screens_halo2_globals.time_ms - text->cursor_update_time >=
			(unsigned long)(globals ? globals->typing_delay : UI_DEFAULT_TYPING_DELAY_HALO2))
		{
			text->cursor_update_time = screens_halo2_globals.time_ms;
			text->cursor = (short)(cursor + 1);
			if (text->cursor == text->length)
				text->cursor = NONE;
		}
	}
	screens_halo2_parse_text_substitutions(buffer);
	if (text->flags & UI_TEXT_HALO2_PULSES_FLAG)
		alpha *= (real)((cos((double)screens_halo2_globals.time_ms * UI_TEXT_PULSE_RADIANS_PER_MILLISECOND_HALO2) + 1.0) * 0.5);
	if (text->flags & UI_TEXT_HALO2_UPPER_CASE_FLAG)
		screens_halo2_string_upper(buffer);
	color[0] = alpha;
	memcpy(color + 1, text->color, 3 * sizeof(real));
	shadow[0] = (text->flags & UI_TEXT_HALO2_NO_SHADOW_FLAG) ? 0.0f : alpha;
	shadow[1] = shadow[2] = shadow[3] = 0.0f;
	text_halo2_set_style(text->font, text->style, text->justification, text->draw_flags, color, shadow);
	x0 = bounds->left;
	y0 = bounds->top;
	z0 = depth;
	x1 = bounds->right;
	y1 = bounds->bottom;
	z1 = depth;
	screens_halo2_project_point(&x0, &y0, &z0);
	screens_halo2_project_point(&x1, &y1, &z1);
	projected.left = (short)x0;
	projected.top = (short)y0;
	projected.right = (short)x1;
	projected.bottom = (short)y1;
	text_halo2_set_tab_stops(NULL, 0);
	scale = (x1 - x0) * text->scale / (real)(bounds->right - bounds->left);
	interface_quads_halo2_draw_string(&projected, buffer, &projected, NULL, 0, scale, NULL);
	screens_halo2_globals.widgets_drawn++;
}

/* K c_label_widget_base::render (@retail 0x2538f5) and
c_menu_push_button::render (@retail 0x253ea8): the text tinted by the
widget's color; (ours) a button's picture waits */
static void screens_halo2_label_render(
	struct ui_widget_halo2 *widget)
{
	struct widget_bounds_halo2 bounds;
	real saved[3];
	long i;

	screens_halo2_get_bounds(widget, &bounds);
	memcpy(saved, widget->text.color, sizeof(saved));
	for (i = 0; i < 3; i++)
		widget->text.color[i] = saved[i] * widget->color[i];
	screens_halo2_text_draw(&widget->text, &bounds, widget->animation.offset[2], widget->animation.opacity);
	memcpy(widget->text.color, saved, sizeof(saved));
}

/* K screen_collect_visible_widgets (@retail 0x23566a) */
static void screens_halo2_collect_visible(
	struct ui_widget_halo2 *widget,
	struct ui_sort_entry_halo2 *entries,
	long *count)
{
	struct ui_widget_halo2 *child;

	if (!screens_halo2_can_render(widget))
		return;
	for (child = widget->child; child; child = child->next)
		screens_halo2_collect_visible(child, entries, count);
	if (*count < UI_DRAWN_WIDGET_HALO2_LIMIT)
	{
		entries[*count].widget = widget;
		entries[*count].depth = widget->animation.offset[2];
		entries[*count].layer = widget->layer;
		(*count)++;
	}
}

/* K screen_compare_widget_depth (@retail 0x2356d8): far to near, then the
lower layer, then the higher type */
static int screens_halo2_compare_depth(
	void const *first,
	void const *second)
{
	struct ui_sort_entry_halo2 const *left = (struct ui_sort_entry_halo2 const *)first;
	struct ui_sort_entry_halo2 const *right = (struct ui_sort_entry_halo2 const *)second;
	real difference = left->depth - right->depth;

	if ((difference >= 0.0f ? difference : -difference) <= UI_WIDGET_DEPTH_TOLERANCE_HALO2)
	{
		if (left->layer != right->layer)
			return left->layer > right->layer ? 1 : -1;
		if (left->widget->type != right->widget->type)
			return left->widget->type < right->widget->type ? 1 : -1;
		/* (ours) the tree's order for a stable sort */
		return left->widget < right->widget ? -1 : left->widget > right->widget ? 1 : 0;
	}
	return right->depth > left->depth ? 1 : -1;
}

/* K channel_window_draw_screen (@retail 0x2353a5) */
static void screens_halo2_draw_screen(
	struct ui_screen_halo2 *screen)
{
	struct ui_sort_entry_halo2 entries[UI_DRAWN_WIDGET_HALO2_LIMIT];
	real nearest = screens_halo2_globals.depth_range[0] - screens_halo2_globals.depth_range[1];
	real farthest = screens_halo2_globals.depth_range[2] - screens_halo2_globals.depth_range[1];
	long count = 0;
	long i;

	screens_halo2_collect_visible(screen->root, entries, &count);
	if (count > 0)
		qsort(entries, (size_t)count, sizeof(entries[0]), screens_halo2_compare_depth);
	for (i = 0; i < count; i++)
	{
		struct ui_widget_halo2 *widget = entries[i].widget;

		if (entries[i].depth < nearest || entries[i].depth > farthest)
			continue;
		switch (widget->type)
		{
		case _ui_widget_halo2_image:
			screens_halo2_image_render(widget);
			break;
		case _ui_widget_halo2_label:
		case _ui_widget_halo2_button:
			screens_halo2_label_render(widget);
			break;
		}
	}
}

/* K screen_has_underlying_window: a submenu over the menu window */
static boolean screens_halo2_has_underlying_window(
	struct ui_screen_halo2 const *screen)
{
	if (screen->ignores_underlying_windows)
		return FALSE;
	return screen->window == _ui_window_halo2_submenu && screens_halo2_window_in_use(_ui_window_halo2_menu);
}

/* K screen_get_fade (@retail 0x230374) */
static real screens_halo2_screen_fade(
	struct ui_screen_halo2 const *screen)
{
	struct ui_animation_halo2 const *animation = &screen->root->animation;
	unsigned long elapsed = screens_halo2_globals.time_ms - animation->start_time;

	if (animation->kind_flags & (1 << _animation_halo2_opening_bit))
		return elapsed && animation->cycle_time > 0 ? (real)elapsed / (real)animation->cycle_time : 0.0f;
	if (animation->kind_flags & (1 << _animation_halo2_closing_bit))
		return elapsed && animation->cycle_time > 0 ? 1.0f - (real)elapsed / (real)animation->cycle_time : 1.0f;
	return 1.0f;
}

/* K window_fill_background: the whole view */
static void screens_halo2_fill_view(
	unsigned long color)
{
	real corners[4][2];

	corners[0][0] = corners[3][0] = 0.0f;
	corners[1][0] = corners[2][0] = (real)screens_halo2_globals.width;
	corners[0][1] = corners[1][1] = 0.0f;
	corners[2][1] = corners[3][1] = (real)screens_halo2_globals.height;
	interface_quads_halo2_fill(corners, color);
}

/* K c_channel_window::render (@retail 0x234f8c): the tint behind screens over
another window, then the previous, current and next screens; (ours) the
blur (K render_filter_blur) waits */
static void screens_halo2_window_render(
	struct ui_window_halo2 *window)
{
	struct ui_globals_definition_halo2 const *globals = screens_halo2_ui_globals();
	boolean tint = FALSE;
	real fade = 0.0f;

	if (window->previous && screens_halo2_has_underlying_window(window->previous))
	{
		fade += screens_halo2_screen_fade(window->previous);
		tint = TRUE;
	}
	if (window->current && screens_halo2_has_underlying_window(window->current))
	{
		fade += screens_halo2_screen_fade(window->current);
		tint = TRUE;
	}
	fade = fade < 0.0f ? 0.0f : fade > 1.0f ? 1.0f : fade;
	if (tint)
	{
		unsigned long color = globals ? screens_halo2_pack_color(globals->tint[0] * fade, globals->tint + 1) :
			((unsigned long)(fade * 191.25f) << 24) | 0x0F;

		screens_halo2_fill_view(color);
	}
	if (window->previous)
		screens_halo2_draw_screen(window->previous);
	if (window->current)
		screens_halo2_draw_screen(window->current);
	if (window->next)
		screens_halo2_draw_screen(window->next);
}

/* ---------- public code */

/* at the map's start (K window_manager_initialize, the background window's
prepare_for_map, and the opening fade's clock) */
void screens_halo2_map_begin(
	void)
{
	struct cache_file_halo2_header const *header = cache_files_halo2_header();

	screens_halo2_map_end();
	screens_halo2_globals.main_menu = header && header->type == _map_type_halo2_main_menu;
	screens_halo2_globals.active = screens_halo2_shared_globals() != NULL;
	screens_halo2_globals.opening_fade_start_time = screens_halo2_globals.time_ms;
	if (screens_halo2_globals.active)
		screens_halo2_load_menu_background(&screens_halo2_globals.windows[_ui_window_halo2_background]);
	/* K window_manager_initialize_for_map (@retail 0x14784e) on the main
	menu: saved_game_initialize_for_menu's built-ins reset, then
	game_variant_settings_add_presets with the shared globals' settings tag */
	if (screens_halo2_globals.active && screens_halo2_globals.main_menu)
	{
		struct ui_shared_globals_halo2 const *shared = screens_halo2_shared_globals();
		void const *settings = shared && shared->game_variant_settings.index != NONE ?
			cache_files_halo2_tag_get(shared->game_variant_settings.group_tag, shared->game_variant_settings.index) : NULL;
		long type, count = 0;

		game_variant_halo2_add_presets(settings);
		for (type = SAVED_GAME_TYPE_HALO2_FIRST_VARIANT; type <= SAVED_GAME_TYPE_HALO2_LAST_VARIANT; type++)
		{
			long indices[GAME_VARIANT_HALO2_BUILTIN_LIMIT];

			count += game_variant_halo2_builtins_by_type(type, indices, GAME_VARIANT_HALO2_BUILTIN_LIMIT);
		}
		platform_log("halo2 engine: %ld built-in variants", count);
	}
}

void screens_halo2_map_end(
	void)
{
	long i;

	for (i = 0; i < UI_SCREEN_HALO2_LIMIT; i++)
		screens_halo2_screen_free(&screens_halo2_globals.screens[i]);
	memset(&screens_halo2_globals, 0, sizeof(screens_halo2_globals));
}

/* K window_manager_update (@retail 0x1479c3): the clock, the screens queued
for removal, the windows, and Press Start again on the main menu */
void screens_halo2_update(
	long elapsed_ms)
{
	struct ui_globals_definition_halo2 const *globals;
	long i;

	if (!screens_halo2_globals.active)
		return;
	screens_halo2_globals.time_ms += (unsigned long)(elapsed_ms > 0 ? elapsed_ms : 0);
	/* K window_manager_update_depth_range (@retail 0x147f1e) */
	globals = screens_halo2_ui_globals();
	if (globals)
		memcpy(screens_halo2_globals.depth_range, globals->depth_range, sizeof(screens_halo2_globals.depth_range));
	for (i = 0; i < UI_SCREEN_HALO2_LIMIT; i++)
	{
		if (screens_halo2_globals.removed[i])
		{
			screens_halo2_screen_free(screens_halo2_globals.removed[i]);
			screens_halo2_globals.removed[i] = NULL;
		}
	}
	screens_halo2_background_update();
	screens_halo2_window_update(&screens_halo2_globals.windows[_ui_window_halo2_menu]);
	screens_halo2_window_update(&screens_halo2_globals.windows[_ui_window_halo2_submenu]);
	if (screens_halo2_globals.main_menu && !screens_halo2_window_in_use(_ui_window_halo2_menu))
		screens_halo2_open_initial_screen();
	/* the screens' own updates (K c_press_start_screen::update_tree, c_squad_browser_list::update_tree) */
	{
		struct ui_screen_halo2 *current = screens_halo2_globals.windows[_ui_window_halo2_menu].current;

		if (current && current->kind == _screen_kind_halo2_press_start)
			screens_halo2_press_start_update(current);
		else if (current && current->kind == _screen_kind_halo2_squad_browser)
			screens_halo2_browser_rebuild_items(current);
		current = screens_halo2_globals.windows[_ui_window_halo2_submenu].current;
		if (current)
			screens_halo2_game_setup_update(current);
	}
	if (screens_halo2_globals.main_menu)
		screens_halo2_session_lobby_update_screen();
}

/* K window_manager_dispatch_controller_event: a press offered to the
submenu window first, then the menu window (K
channel_window_dispatch_event @retail 0x23515d) */
boolean screens_halo2_button_pressed(
	long button,
	long controller_index)
{
	static long const order[] = { _ui_window_halo2_submenu, _ui_window_halo2_menu };
	long i;

	if (!screens_halo2_globals.active)
		return FALSE;
	for (i = 0; i < (long)NUMBEROF(order); i++)
	{
		struct ui_window_halo2 *window = &screens_halo2_globals.windows[order[i]];

		if (!screens_halo2_window_in_use(order[i]))
			continue;
		if (!screens_halo2_window_can_accept_input(window))
			return TRUE;
		if (window->focus && screens_halo2_widget_on_event(window->focus, button, controller_index))
			return TRUE;
	}
	return FALSE;
}

/* K window_manager_render (@retail 0x147af1) for the shared windows, back to
front, then the opening fade from black */
void screens_halo2_render(
	long width,
	long height)
{
	unsigned long elapsed;
	long i;

	screens_halo2_globals.widgets_drawn = 0;
	screens_halo2_globals.widgets_waiting = 0;
	if (!screens_halo2_globals.active || width <= 0 || height <= 0)
		return;
	screens_halo2_globals.width = width;
	screens_halo2_globals.height = height;
	screens_halo2_globals.scale = (real)height / (real)(2 * UI_HALF_SCREEN_HEIGHT_HALO2);
	screens_halo2_globals.offset_x = ((real)width - (real)(2 * UI_HALF_SCREEN_WIDTH_HALO2) * screens_halo2_globals.scale) * 0.5f;
	screens_halo2_globals.offset_y = 0.0f;
	for (i = 0; i < NUMBER_OF_UI_WINDOWS_HALO2; i++)
		screens_halo2_window_render(&screens_halo2_globals.windows[i]);
	if (screens_halo2_globals.main_menu)
	{
		unsigned long color = 0;

		elapsed = screens_halo2_globals.time_ms - screens_halo2_globals.opening_fade_start_time;
		if (elapsed <= UI_OPENING_BLACK_END_HALO2)
		{
			color = 0xFF000000UL;
		}
		else if (elapsed <= UI_OPENING_FADE_END_HALO2)
		{
			real fade = (1.0f - (real)(elapsed - UI_OPENING_BLACK_END_HALO2) * 0.001f) * 255.0f;

			color = (unsigned long)(long)fade << 24;
		}
		if (color)
			screens_halo2_fill_view(color);
	}
}

void screens_halo2_statistics(
	long *screen_id_menu,
	long *screen_id_submenu,
	long *widgets_drawn,
	long *widgets_waiting)
{
	struct ui_window_halo2 const *menu = &screens_halo2_globals.windows[_ui_window_halo2_menu];
	struct ui_window_halo2 const *submenu = &screens_halo2_globals.windows[_ui_window_halo2_submenu];

	if (screen_id_menu)
		*screen_id_menu = menu->current ? menu->current->screen_id : NONE;
	if (screen_id_submenu)
		*screen_id_submenu = submenu->current ? submenu->current->screen_id : NONE;
	if (widgets_drawn)
		*widgets_drawn = screens_halo2_globals.widgets_drawn;
	if (widgets_waiting)
		*widgets_waiting = screens_halo2_globals.widgets_waiting;
}

/* (ours, for the logs) each drawn screen's widgets: type, bounds and text */
void screens_halo2_log_tree(
	void (*log_line)(char const *line))
{
	long w;

	for (w = 0; w < NUMBER_OF_UI_WINDOWS_HALO2; w++)
	{
		struct ui_screen_halo2 const *screen = screens_halo2_globals.windows[w].current;
		struct ui_widget_halo2 const *stack[UI_WIDGET_HALO2_LIMIT];
		long count = 0;
		char line[256];

		if (!screen)
			continue;
		snprintf(line, sizeof(line), "halo2 engine: ui window %ld: screen %ld (tag %08lx)", w, screen->screen_id,
			(unsigned long)screen->tag_index);
		log_line(line);
		stack[count++] = screen->root;
		while (count > 0)
		{
			struct ui_widget_halo2 const *widget = stack[--count];
			struct ui_widget_halo2 const *child;
			char text[96];
			long i, length = 0;

			for (i = 0; widget->text.characters[i] && length < (long)sizeof(text) - 8; i++)
			{
				unsigned short character = widget->text.characters[i];

				if (character >= 0x20 && character < 0x7F)
					text[length++] = (char)character;
				else
					length += snprintf(text + length, sizeof(text) - (size_t)length, "<%04x>", character);
			}
			text[length] = 0;
			snprintf(line, sizeof(line), "halo2 engine: ui  type %d layer %d bounds %d %d %d %d opacity %.2f%s%s%s",
				widget->type, widget->layer, widget->bounds.top, widget->bounds.left, widget->bounds.bottom,
				widget->bounds.right, widget->animation.opacity, widget->is_visible ? "" : " hidden", i ? " text " : "", text);
			log_line(line);
			for (child = widget->child; child && count < UI_WIDGET_HALO2_LIMIT; child = child->next)
				stack[count++] = child;
		}
	}
}

#endif
