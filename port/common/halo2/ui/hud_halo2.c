/*
HUD_HALO2.C

Halo 2's HUD over the player's view (halo2_ui.h): the local player's
unit layout and its weapon's layout, each widget drawn while its
conditions hold, its bitmap at its anchor and its numbers in the HUD font.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/hud/new_hud_state_and_layouts.cpp
(new_hud_build_condition_masks @retail 0x13a050, new_hud_widget_get_inputs
@retail 0x13ad48, new_hud_widget_conditions_met @retail 0x13ac87,
new_hud_layout_draw @retail 0x13a532),
K/src/menus_and_screens/hud/new_hud_bitmap_and_sound.cpp
(new_hud_get_widget_bitmap @retail 0x22ae21),
K/src/menus_and_screens/hud/new_hud_bitmap_drawing.cpp
(new_hud_draw_bitmap_widget @retail 0x22aff1),
K/src/menus_and_screens/hud/new_hud_anchors.cpp
(new_hud_get_anchor_position @retail 0x1396c7),
K/src/menus_and_screens/hud/new_hud_widget_layout.cpp
(new_hud_prepare_widget_text @retail 0x22a871, new_hud_font_from_selector
@retail 0x22a85b),
K/src/menus_and_screens/hud/interface_bitmap_quad.cpp
(interface_render_textured_widget @retail 0x22a664),
K/src/menus_and_screens/hud/user_interface_hud_functions.cpp
(new_hud_function_evaluate @retail 0x22ace7,
new_hud_function_context_initialize @retail 0x22a648),
K/src/players/player_lifecycle.cpp (player_appearance_get_function_value
@retail 0x14ccf0), K/src/rendering/render_device.cpp
(vertex_shader_select_global @retail 0x1cc30, render_device_initialize
@retail 0x12560), K/src/rendering/shader_pass_parameters.cpp
(render_set_screen_bounds @retail 0x16a30).

Each bitmap widget draws through its own shader's widget pass, with the
widget's inputs and colors in the HUD's shader context (the pass's
animated colors fill the meters and flash them), in a 480-high screen
scaled to the view, inside K's safe area.

Not yet (README.md): the widget transforms, overlays, the motion tracker's
blips, the appearance's palette for the player's and rival's colors, the shield's
drain fade, the HUD's fade, the text widgets' shaders (they draw in the
quad material), and the weapon's rounds (the native weapon has no magazine
state yet: the numbers are the definition's starting rounds).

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
#include "../render/render_definitions_halo2.h"
#include "../render/halo2_render.h"
#include "../render/shader_animations_halo2.h"
#include "../mcc/halo2_mcc.h"
#include "cache/cache_files_halo2.h"
#include "objects/objects_halo2.h"
#include "units/units_halo2.h"
#include "game/players_halo2.h"
#include "game/game_engine_halo2.h"
#include "main/main_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include "halo2_ui.h"
#include <xdk_d3d8.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- constants */

/* K k_hud_first_font, k_hud_second_font: the font table's slots a text
widget's selector 0 and 1 name (handel_gothic-11's slot 2 and conduit-12's
slot 1; K font_table.txt) */
#define HUD_HALO2_FIRST_FONT 2
#define HUD_HALO2_SECOND_FONT 1

/* the bitmap group (as bitmaps_halo2.c names it) */
#define HUD_HALO2_BITMAP_GROUP_TAG 0x6269746DUL /* 'bitm' */
/* K s_multiplayer_globals (multiplayer_starting_weapons.h): the data
block at +0x8, its element 0x568 bytes, the score layout's tag at +0x544 */
#define HUD_HALO2_MULTIPLAYER_GLOBALS_GROUP_TAG 0x6D756C67UL /* 'mulg' */
#define HUD_HALO2_MULTIPLAYER_DATA_OFFSET 0x8
#define HUD_HALO2_MULTIPLAYER_DATA_SIZE 0x568
#define HUD_HALO2_SCORE_LAYOUT_OFFSET 0x544
/* K k_hud_lead_per_second (new_hud_state_and_layouts.cpp) */
#define HUD_HALO2_LEAD_PER_SECOND 2.0f

/* K _hud_function_widget_input_0 (string_handles.h), the first of four */
#define HUD_HALO2_WIDGET_INPUT_0_STRING 0x0A0005CFL

/* K string_handles.h: the other names new_hud_function_evaluate answers */
#define HUD_HALO2_FUNCTION_ALTERNATE_STYLE 0x090005CEL
#define HUD_HALO2_FUNCTION_MARKER_OPACITY 0x0C0005CBL
#define HUD_HALO2_FUNCTION_ICON_TIMER_FRACTION 0x0C0005CCL
#define HUD_HALO2_FUNCTION_MARKER_INPUT 0x0D0005CAL
#define HUD_HALO2_FUNCTION_MARKER_FILL_FRACTION 0x0E0005CDL
#define HUD_HALO2_FUNCTION_LEVEL_RANGE_FRACTION 0x11000600L
#define HUD_HALO2_FUNCTION_APPEARANCE_ONE 0x0D0005FFL
#define HUD_HALO2_FUNCTION_EMBLEM_FOREGROUND 0x170005FAL
#define HUD_HALO2_FUNCTION_EMBLEM_BACKGROUND 0x170005FBL
#define HUD_HALO2_FUNCTION_APPEARANCE_BIT_0_CLEAR 0x180005FCL
#define HUD_HALO2_FUNCTION_APPEARANCE_BIT_1_SIGN 0x1D0005FDL
#define HUD_HALO2_FUNCTION_APPEARANCE_BIT_2_SIGN 0x1D0005FEL

/* the names above are the Xbox's string ids (K string_handles.h); an MCC map
numbers the same names differently, so a name read from the map's tags is
turned back into the Xbox id it stands for (string_id_halo2_resolve gives
each Xbox id's number in the loaded map) before it is compared */
static long const hud_halo2_xbox_names[] =
{
	_halo2_hud_function_widget_input_0,
	_halo2_hud_function_widget_input_1,
	_halo2_hud_function_widget_input_2,
	_halo2_hud_function_widget_input_3,
	_halo2_hud_function_alternate_style,
	_halo2_hud_function_marker_opacity,
	_halo2_hud_function_icon_timer_fraction,
	_halo2_hud_function_marker_input,
	_halo2_hud_function_marker_fill_fraction,
	_halo2_hud_function_level_range_fraction,
	_halo2_hud_function_appearance_one,
	_halo2_hud_function_emblem_foreground,
	_halo2_hud_function_emblem_background,
	_halo2_hud_function_appearance_bit_0_clear,
	_halo2_hud_function_appearance_bit_1_sign,
	_halo2_hud_function_appearance_bit_2_sign,
};

static long hud_halo2_name_as_xbox(
	long name)
{
	size_t i;

	for (i = 0; i < sizeof(hud_halo2_xbox_names) / sizeof(hud_halo2_xbox_names[0]); i++)
	{
		if (name == string_id_halo2_resolve(hud_halo2_xbox_names[i]))
			return hud_halo2_xbox_names[i];
	}
	return name;
}

/* K interface_draw_inputs.h: the widgets' shader pass (group, stage, pass
and variant), and K _global_vertex_shader_bitmap_quad, the render globals'
vertex shader they draw with */
#define HUD_HALO2_WIDGET_SHADER_GROUP 0
#define HUD_HALO2_WIDGET_SHADER_STAGE 1
#define HUD_HALO2_WIDGET_SHADER_PASS 0
#define HUD_HALO2_WIDGET_SHADER_VARIANT 0
#define HUD_HALO2_BITMAP_QUAD_VERTEX_SHADER 20
/* K interface_render_textured_widget sends the screen position at depth
and w k_maximum_depth (16777215); (ours) our device clips that far plane
exactly, and the HUD draws without depth, so a depth of 0 and w of 1 */
#define HUD_HALO2_SCREEN_DEPTH 0.0f
#define HUD_HALO2_SCREEN_W 1.0f

/* K vertex_inputs.h: the registers of vertices sent one at a time */
#define HUD_HALO2_VERTEX_POSITION 0
#define HUD_HALO2_VERTEX_TEXTURE_COORDINATES 3
#define HUD_HALO2_VERTEX_COLOR 9

/* K k_vertex_instruction_limit */
#define HUD_HALO2_VERTEX_PROGRAM_MAXIMUM_INSTRUCTIONS 136

/* K new_hud_bitmap_drawing.cpp: five shield layers, the first layer's two
colors in each style, the other layers' colors, and the count of widths an
extended image grows by */
#define HUD_HALO2_SHIELD_LAYER_COUNT 5
#define HUD_HALO2_SHIELD_COLOR 0x0055AAUL
#define HUD_HALO2_SHIELD_SECOND_COLOR 0x0078F0UL
#define HUD_HALO2_EXTENDED_IMAGE_COUNT 10.0f

/* K render_device_initialize (@retail 0x12560): the safe area's margins on
a progressive television, in pixels of the 640 by 480 screen (K
render_set_screen_bounds @retail 0x16a30) */
#define HUD_HALO2_SAFE_MARGIN_X 32.0f
#define HUD_HALO2_SAFE_MARGIN_Y 24.0f
#define HUD_HALO2_SCREEN_HEIGHT 480.0f /* K g_render_screen_base_height */

enum
{
	/* K e_hud_weapon_role */
	_hud_weapon_halo2_none = NONE,
	_hud_weapon_halo2_primary = 0,
	_hud_weapon_halo2_secondary,
	_hud_weapon_halo2_stowed,
	_hud_weapon_halo2_vehicle
};

/* ---------- definitions */

/* K s_bitmap_sprite (bitmap_sequences.h): a part of one of the tag's
bitmaps */
struct bitmap_sprite_halo2
{
	short bitmap_index;
	byte unknown02[0x6];
	real bounds[4]; /* x0, x1, y0, y1, in parts of the bitmap */
	real pivot[2];
};
HALO2_CHECK_SIZE(struct bitmap_sprite_halo2, 0x20);

/* K s_bitmap_sequence (bitmap_sequences.h): a numbered group of frames,
whole bitmaps from first_bitmap or sprites */
struct bitmap_sequence_halo2
{
	byte unknown00[0x20];
	short first_bitmap;
	short bitmap_count;
	byte unknown24[0x10];
	struct tag_block_halo2 sprites; /* bitmap_sprite_halo2 */
};
HALO2_CHECK_OFFSET(struct bitmap_sequence_halo2, first_bitmap, 0x20);
HALO2_CHECK_OFFSET(struct bitmap_sequence_halo2, sprites, 0x34);
HALO2_CHECK_SIZE(struct bitmap_sequence_halo2, 0x3C);

/* the parts of K s_hud_weapon_record the widgets read */
struct hud_weapon_halo2
{
	long definition_index;
	long layout_index;
	short loaded_round_count;
	short reserve_round_count;
	short magazine_capacity;
	short reserve_capacity;
	real battery_used_fraction;
};

/* the parts of K s_hud_player_status the widgets read */
struct hud_status_halo2
{
	long unit_index;
	long unit_layout_index;
	real shield_vitality;
	real body_vitality;
	short selected_grenade_type;
	short grenade_counts[2];
	boolean has_shields;
	boolean has_motion_sensor;
	boolean has_weapon;
	struct hud_weapon_halo2 primary_weapon;
	/* K s_hud_player_status's score display (hud_player_status_build from
	game_engine_build_score_display); score_layout_index NONE: none */
	boolean game_engine_active;
	boolean updates_score_lead;
	long score_layout_index;
	boolean teams;
	boolean leading;
	boolean timer;
	boolean has_rival;
	boolean show_charge;
	real charge_fraction;
	real score_fraction;
	real rival_score_fraction;
	long player_index;
	long rival_index;
	real_rgb_color color;
	real_rgb_color rival_color;
	unsigned short score_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	unsigned short rival_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	unsigned short timer_text[GAME_ENGINE_HALO2_HUD_SCORE_TEXT_CAPACITY];
	unsigned short variant_name[GAME_ENGINE_HALO2_HUD_VARIANT_NAME_CAPACITY];
	long zone_count;
	unsigned long zone_colors[GAME_ENGINE_HALO2_HUD_ZONE_CAPACITY];
	real zone_progress[GAME_ENGINE_HALO2_HUD_ZONE_CAPACITY];
};

/* ---------- globals */

static struct
{
	long width;
	long height;
	/* (ours) the HUD's screen: 480 high, as wide as the view's shape, then
	scaled to the view (K draws on the 640 by 480 screen) */
	real scale;
	real safe_area[4]; /* left, top, right, bottom */
	long widgets_drawn;
	long widgets_waiting;
	long widgets_shaded;
	long widgets_unshaded;
	/* the widgets' vertex program (K vertex_shader_select_global) */
	DWORD vertex_shader;
	long vertex_shader_tag;
	boolean vertex_shader_failed;
	/* K g_interface_draw_inputs: the widget's four inputs and colors */
	real widget_inputs[HUD_WIDGET_INPUT_COUNT_HALO2];
	struct shader_input_context_halo2 context;
	/* K s_new_hud_user::shown_lead: the lead indicator's place, zero to one */
	real shown_lead;
	long score_layouts_drawn;
	long score_layout_index;
	long score_widgets_drawn;
	/* K g_interface_draw_inputs' marker values (hud_halo2_draw_marker_quad) */
	real marker_input;
	real marker_opacity;
	real icon_timer_fraction;
	real marker_fill_fraction;
	/* the view the markers project into, and whether a frame is drawing */
	struct rasterizer_halo2_camera camera;
	boolean has_camera;
	boolean drawing;
} hud_halo2_globals;

/* ---------- private code */

static boolean hud_halo2_tag_is(
	long tag_index,
	unsigned long group_tag)
{
	return tag_index != NONE && cache_files_halo2_tag_is_group(tag_index, group_tag);
}

/* (ours) the local player's status, as far as the native game keeps it
(K hud_player_status_build) */
/* K hud_player_status_build's score part (hud_player_status.cpp): the
multiplayer globals' score layout (s_multiplayer_globals_data +0x544) and
the bars from game_engine_build_score_display */
static void hud_halo2_status_build_score(
	struct hud_status_halo2 *status,
	long player_index)
{
	struct game_engine_halo2_score_display display;
	struct globals_halo2 *globals = globals_halo2_get();
	unsigned char const *multiplayer;
	unsigned char const *data;
	long best;

	if (!game_engine_halo2_is_active())
		return;
	status->game_engine_active = TRUE;
	if (!game_engine_halo2_build_score_display(player_index, &display))
		return;
	status->updates_score_lead = TRUE;
	multiplayer = globals && globals->multiplayer_globals_tag_index != NONE ?
		cache_files_halo2_tag_get(HUD_HALO2_MULTIPLAYER_GLOBALS_GROUP_TAG, globals->multiplayer_globals_tag_index) : NULL;
	data = multiplayer ? tag_block_halo2_element((struct tag_block_halo2 const *)(multiplayer + HUD_HALO2_MULTIPLAYER_DATA_OFFSET),
		0, HUD_HALO2_MULTIPLAYER_DATA_SIZE) : NULL;
	if (data)
	{
		long layout_index;

		memcpy(&layout_index, data + HUD_HALO2_SCORE_LAYOUT_OFFSET, sizeof(layout_index));
		if (hud_halo2_tag_is(layout_index, NEW_HUD_DEFINITION_HALO2_GROUP_TAG))
			status->score_layout_index = layout_index;
	}
	status->timer = display.timer;
	memcpy(status->timer_text, display.timer_text, sizeof(status->timer_text));
	status->teams = display.teams;
	status->leading = display.leading;
	status->has_rival = display.rival;
	status->show_charge = display.charge;
	status->charge_fraction = display.charge_fraction;
	status->zone_count = display.zone_count;
	memcpy(status->zone_colors, display.zone_colors, sizeof(status->zone_colors));
	memcpy(status->zone_progress, display.zone_progress, sizeof(status->zone_progress));
	memcpy(status->variant_name, display.name, sizeof(status->variant_name));
	status->color = display.color;
	status->player_index = display.player_index;
	memcpy(status->score_text, display.score_text, sizeof(status->score_text));
	/* K: with no limit, both bars use the higher score as their scale, at least one */
	best = display.score > display.rival_score ? display.score : display.rival_score;
	best = best > 1 ? best : 1;
	status->score_fraction = !display.limit ? (real)display.score / (real)(display.score > best ? display.score : best) :
		(real)display.score / (real)display.limit;
	if (display.rival)
	{
		status->rival_color = display.rival_color;
		status->rival_index = display.rival_index;
		memcpy(status->rival_text, display.rival_text, sizeof(status->rival_text));
		status->rival_score_fraction = !display.limit ? (real)display.rival_score / (real)best :
			(real)display.rival_score / (real)display.limit;
	}
}

static boolean hud_halo2_status_build(
	struct hud_status_halo2 *status)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	struct player_control_halo2_globals *control = player_control_halo2_globals();
	struct object_halo2 *object;
	struct unit_halo2 *unit;
	struct unit_definition_halo2 const *unit_definition;
	struct tag_reference_halo2 const *layout;
	long weapon_index;

	memset(status, 0, sizeof(*status));
	status->unit_index = NONE;
	status->unit_layout_index = NONE;
	status->primary_weapon.layout_index = NONE;
	status->selected_grenade_type = NONE;
	status->score_layout_index = NONE;
	status->player_index = NONE;
	status->rival_index = NONE;
	/* the first local user's player (K players_by_user), else its control's
	unit */
	if (globals && globals->players_by_user[0] != NONE)
	{
		struct player_halo2 *player = player_halo2_get(globals->players_by_user[0]);
		if (player)
			status->unit_index = player->unit_index;
		hud_halo2_status_build_score(status, globals->players_by_user[0]);
	}
	if (status->unit_index == NONE && control)
		status->unit_index = control->entries[0].unit_index;
	if (status->unit_index == NONE)
		return FALSE;
	object = object_halo2_get(status->unit_index);
	unit = unit_halo2_get(status->unit_index);
	if (!object || !unit)
		return FALSE;
	unit_definition = (struct unit_definition_halo2 const *)cache_files_halo2_tag_get(UNIT_DEFINITION_HALO2_GROUP_TAG,
		object->definition_index);
	if (!unit_definition)
		return FALSE;
	/* K: the seat's layout first, else the unit's first */
	layout = TAG_BLOCK_HALO2_GET(&unit_definition->unit.new_hud_interfaces, 0, struct tag_reference_halo2 const);
	if (layout && hud_halo2_tag_is(layout->index, NEW_HUD_DEFINITION_HALO2_GROUP_TAG))
		status->unit_layout_index = layout->index;
	status->shield_vitality = object->shield_vitality;
	status->body_vitality = object->body_vitality;
	status->has_shields = object->maximum_shield_vitality > 0.0f;
	/* (ours) the native objects don't take their vitality yet (objects_halo2.c
	object_halo2_new): a unit with none reads as a full shield and body */
	if (object->maximum_shield_vitality <= 0.0f && object->maximum_body_vitality <= 0.0f)
	{
		status->shield_vitality = 1.0f;
		status->body_vitality = 1.0f;
		status->has_shields = TRUE;
	}
	/* (ours) every multiplayer biped has the motion sensor */
	status->has_motion_sensor = TRUE;
	status->selected_grenade_type = unit->current_grenade_index;
	status->grenade_counts[0] = unit->grenade_counts[0];
	status->grenade_counts[1] = unit->grenade_counts[1];

	weapon_index = unit_halo2_current_weapon(status->unit_index);
	if (weapon_index != NONE)
	{
		struct object_halo2 *weapon = object_halo2_get(weapon_index);
		struct weapon_definition_halo2 const *definition = weapon ?
			(struct weapon_definition_halo2 const *)cache_files_halo2_tag_get(WEAPON_DEFINITION_HALO2_GROUP_TAG,
				weapon->definition_index) : NULL;
		if (definition)
		{
			struct weapon_magazine_definition_halo2 const *magazine =
				TAG_BLOCK_HALO2_GET(&definition->magazines, 0, struct weapon_magazine_definition_halo2 const);
			status->has_weapon = TRUE;
			status->primary_weapon.definition_index = weapon->definition_index;
			if (hud_halo2_tag_is(definition->hud_layout_index, NEW_HUD_DEFINITION_HALO2_GROUP_TAG))
				status->primary_weapon.layout_index = definition->hud_layout_index;
			if (magazine)
			{
				/* (ours) the starting rounds: no magazine state yet */
				status->primary_weapon.magazine_capacity = magazine->rounds_loaded_maximum;
				status->primary_weapon.reserve_capacity = magazine->rounds_unloaded_maximum;
				status->primary_weapon.loaded_round_count = magazine->rounds_loaded_maximum;
				status->primary_weapon.reserve_round_count =
					(short)(magazine->initial_rounds - magazine->rounds_loaded_maximum);
				if (status->primary_weapon.reserve_round_count < 0)
					status->primary_weapon.reserve_round_count = 0;
			}
		}
	}
	return TRUE;
}

/* (debug) HALO_H2_ENGINE_HUD="shield=<fraction>,body=<fraction>,loaded=<rounds>,
reserve=<rounds>": the status the widgets show, in place of the unit's and
its weapon's (the native objects take no damage and fire no rounds yet) */
static void hud_halo2_debug_status(
	struct hud_status_halo2 *status)
{
	char const *text = getenv("HALO_H2_ENGINE_HUD");

	while (text && *text)
	{
		char const *value = strchr(text, '=');

		if (!value)
			break;
		value++;
		if (!strncmp(text, "shield=", 7))
			status->shield_vitality = (real)atof(value);
		else if (!strncmp(text, "body=", 5))
			status->body_vitality = (real)atof(value);
		else if (!strncmp(text, "loaded=", 7))
			status->primary_weapon.loaded_round_count = (short)atoi(value);
		else if (!strncmp(text, "reserve=", 8))
			status->primary_weapon.reserve_round_count = (short)atoi(value);
		text = strchr(value, ',');
		if (text)
			text++;
	}
}

/* K new_hud_build_condition_masks (@retail 0x13a050) */
static void hud_halo2_build_condition_masks(
	struct hud_status_halo2 const *status,
	long weapon_role,
	struct hud_weapon_halo2 const **weapon_out,
	unsigned short masks[NUMBER_OF_HUD_CONDITION_MASKS_HALO2])
{
	struct hud_weapon_halo2 const *weapon = weapon_role == _hud_weapon_halo2_primary ? &status->primary_weapon : NULL;
	unsigned short unit_conditions = FLAG(_hud_unit_halo2_always_bit);
	unsigned short weapon_conditions = 0;
	unsigned short game_conditions = 0;

	if (status->selected_grenade_type == NONE)
		unit_conditions |= FLAG(_hud_unit_halo2_no_grenade_type_bit);
	if (status->selected_grenade_type == 0)
		unit_conditions |= FLAG(_hud_unit_halo2_first_grenade_type_bit);
	if (status->selected_grenade_type == 1)
		unit_conditions |= FLAG(_hud_unit_halo2_second_grenade_type_bit);
	if (status->has_weapon)
		unit_conditions |= FLAG(_hud_unit_halo2_holds_one_weapon_bit);
	/* (ours) no zoom yet */
	unit_conditions |= FLAG(_hud_unit_halo2_not_zoomed_bit);
	if (status->has_motion_sensor)
		unit_conditions |= FLAG(_hud_unit_halo2_has_motion_sensor_bit);
	if (status->has_shields)
		unit_conditions |= FLAG(_hud_unit_halo2_has_shields_bit);

	if (weapon_role == _hud_weapon_halo2_primary)
		weapon_conditions |= FLAG(_hud_weapon_halo2_is_primary_bit);
	if (weapon)
	{
		if (weapon->magazine_capacity && !weapon->loaded_round_count && weapon->reserve_capacity &&
			!weapon->reserve_round_count)
		{
			weapon_conditions |= FLAG(_hud_weapon_halo2_depleted_bit);
		}
		if (weapon->battery_used_fraction >= 1.0f)
			weapon_conditions |= FLAG(_hud_weapon_halo2_depleted_bit);
	}

	/* K: the game's kind and what the score display shows; (ours) the
	cooperative and talker bits wait for co-op and voice */
	if (!status->game_engine_active)
	{
		/* (ours) a multiplayer game without a game type: no teams, timer or rival */
		game_conditions |= FLAG(_hud_game_halo2_free_for_all_bit);
		game_conditions |= FLAG(_hud_game_halo2_not_leading_bit);
		game_conditions |= FLAG(_hud_game_halo2_no_timer_bit);
		game_conditions |= FLAG(_hud_game_halo2_no_rival_bit);
	}
	else
	{
		game_conditions |= status->teams ? FLAG(_hud_game_halo2_teams_bit) : FLAG(_hud_game_halo2_free_for_all_bit);
		game_conditions |= status->leading ? FLAG(_hud_game_halo2_leading_bit) : FLAG(_hud_game_halo2_not_leading_bit);
		game_conditions |= status->timer ? FLAG(_hud_game_halo2_has_timer_bit) : FLAG(_hud_game_halo2_no_timer_bit);
		game_conditions |= status->has_rival ? FLAG(_hud_game_halo2_has_rival_bit) : FLAG(_hud_game_halo2_no_rival_bit);
		if (status->show_charge)
			game_conditions |= FLAG(_hud_game_halo2_shows_charge_bit);
	}

	*weapon_out = weapon;
	masks[_hud_conditions_halo2_unit] = unit_conditions;
	masks[_hud_conditions_halo2_target] = 0;
	masks[_hud_conditions_halo2_weapon] = weapon_conditions;
	masks[_hud_conditions_halo2_game] = game_conditions;
}

/* K new_hud_widget_conditions_met (@retail 0x13ac87) */
static boolean hud_halo2_widget_conditions_met(
	struct hud_condition_masks_halo2 const *conditions,
	unsigned short const masks[NUMBER_OF_HUD_CONDITION_MASKS_HALO2],
	struct hud_weapon_halo2 const *weapon)
{
	unsigned short wanted[NUMBER_OF_HUD_CONDITION_MASKS_HALO2];
	long i;

	memcpy(wanted, masks, sizeof(wanted));
	if (weapon)
	{
		unsigned short *bits = &wanted[_hud_conditions_halo2_weapon];
		if ((real)conditions->battery_used_limit > weapon->battery_used_fraction)
			*bits |= FLAG(_hud_weapon_halo2_battery_used_below_limit_bit);
		else
			*bits &= ~FLAG(_hud_weapon_halo2_battery_used_below_limit_bit);
		if (weapon->loaded_round_count < conditions->loaded_round_limit)
			*bits |= FLAG(_hud_weapon_halo2_loaded_below_limit_bit);
		else
			*bits &= ~FLAG(_hud_weapon_halo2_loaded_below_limit_bit);
		if (weapon->reserve_round_count < conditions->reserve_round_limit)
			*bits |= FLAG(_hud_weapon_halo2_reserve_below_limit_bit);
		else
			*bits &= ~FLAG(_hud_weapon_halo2_reserve_below_limit_bit);
	}
	for (i = 0; i < NUMBER_OF_HUD_CONDITION_MASKS_HALO2; i++)
	{
		if (conditions->required[i] & wanted[i])
			break;
	}
	if (i == NUMBER_OF_HUD_CONDITION_MASKS_HALO2)
		return FALSE;
	for (i = 0; i < NUMBER_OF_HUD_CONDITION_MASKS_HALO2; i++)
	{
		if (conditions->excluded[i] & wanted[i])
			return FALSE;
	}
	return TRUE;
}

/* K new_hud_widget_get_inputs (@retail 0x13ad48), the inputs the native
game has */
static void hud_halo2_widget_get_inputs(
	unsigned char const *selectors,
	real *values,
	struct hud_status_halo2 const *status,
	struct hud_weapon_halo2 const *weapon)
{
	long i;

	for (i = 0; i < HUD_WIDGET_INPUT_COUNT_HALO2; i++)
	{
		real value = 0.0f;
		switch (selectors[i])
		{
		case _hud_input_halo2_one:
		case _hud_input_halo2_opacity:
			value = 1.0f;
			break;
		case _hud_input_halo2_shield:
			value = status->shield_vitality;
			break;
		case _hud_input_halo2_body:
			value = status->body_vitality;
			break;
		case _hud_input_halo2_no_selected_grenades:
			value = status->selected_grenade_type == NONE ||
				status->grenade_counts[status->selected_grenade_type & 1] == 0 ? 1.0f : 0.0f;
			break;
		case _hud_input_halo2_first_grenade_count:
			value = status->grenade_counts[0];
			break;
		case _hud_input_halo2_second_grenade_count:
			value = status->grenade_counts[1];
			break;
		case _hud_input_halo2_loaded_rounds:
			value = weapon ? weapon->loaded_round_count : 0.0f;
			break;
		case _hud_input_halo2_battery_percent:
			value = weapon ? 100.0f - weapon->battery_used_fraction * 100.0f : 0.0f;
			break;
		case _hud_input_halo2_reserve_rounds:
			value = weapon ? weapon->reserve_round_count : 0.0f;
			break;
		case _hud_input_halo2_loaded_fraction:
			value = weapon && weapon->magazine_capacity ?
				(real)weapon->loaded_round_count / weapon->magazine_capacity : 0.0f;
			break;
		case _hud_input_halo2_battery_fraction:
			value = weapon ? 1.0f - weapon->battery_used_fraction : 0.0f;
			break;
		/* K: the scores from the status, the lead as it's shown */
		case _hud_input_halo2_score_fraction:
			value = status->score_fraction;
			break;
		case _hud_input_halo2_rival_score_fraction:
			value = status->rival_score_fraction;
			break;
		case _hud_input_halo2_shown_lead:
			value = hud_halo2_globals.shown_lead;
			break;
		case _hud_input_halo2_charge_fraction:
			value = status->charge_fraction;
			break;
		}
		values[i] = value;
	}
}

/* K new_hud_get_anchor_position (@retail 0x1396c7): a corner of the safe
area or its middle; (ours) the center doesn't follow the camera's shift
yet, and a target's marker is off the screen */
static void hud_halo2_anchor_position(
	long anchor,
	real *x,
	real *y)
{
	real const *safe_area = hud_halo2_globals.safe_area;

	switch (anchor)
	{
	case _hud_anchor_halo2_top_right:
		*x = safe_area[2];
		*y = safe_area[1];
		break;
	case _hud_anchor_halo2_top_left:
		*x = safe_area[0];
		*y = safe_area[1];
		break;
	case _hud_anchor_halo2_bottom_left:
		*x = safe_area[0];
		*y = safe_area[3];
		break;
	case _hud_anchor_halo2_bottom_right:
		*x = safe_area[2];
		*y = safe_area[3];
		break;
	case _hud_anchor_halo2_center:
		/* K: the middle in whole pixels */
		*x = (real)(((long)safe_area[0] + (long)safe_area[2]) / 2);
		*y = (real)(((long)safe_area[1] + (long)safe_area[3]) / 2);
		break;
	default:
		/* K: a target's marker; none without one */
		*x = *y = 10000.0f;
		break;
	}
}

/* K new_hud_function_evaluate (@retail 0x22ace7): what a widget's shader
asks for by name. (ours) The local user's style is the first one, the
marker's values are the last marker draw's (K g_interface_draw_inputs), and
the appearance is a blank one (K player_appearance_get_function_value
@retail 0x14ccf0); the other names give 1 */
static real hud_halo2_function_value(
	long object_index,
	long name)
{
	(void)object_index;
	name = hud_halo2_name_as_xbox(name);
	if (name >= HUD_HALO2_WIDGET_INPUT_0_STRING && name < HUD_HALO2_WIDGET_INPUT_0_STRING + HUD_WIDGET_INPUT_COUNT_HALO2)
		return hud_halo2_globals.widget_inputs[name - HUD_HALO2_WIDGET_INPUT_0_STRING];
	switch (name)
	{
	case HUD_HALO2_FUNCTION_ALTERNATE_STYLE:
		return 0.0f;
	case HUD_HALO2_FUNCTION_MARKER_OPACITY:
		return hud_halo2_globals.marker_opacity;
	case HUD_HALO2_FUNCTION_ICON_TIMER_FRACTION:
		return hud_halo2_globals.icon_timer_fraction;
	case HUD_HALO2_FUNCTION_MARKER_INPUT:
		return hud_halo2_globals.marker_input;
	case HUD_HALO2_FUNCTION_MARKER_FILL_FRACTION:
		return hud_halo2_globals.marker_fill_fraction;
	case HUD_HALO2_FUNCTION_LEVEL_RANGE_FRACTION:
		/* K: no level range (NONE) over 64 */
		return -1.0f / 64.0f;
	case HUD_HALO2_FUNCTION_APPEARANCE_ONE:
	case HUD_HALO2_FUNCTION_APPEARANCE_BIT_0_CLEAR:
		return 1.0f;
	case HUD_HALO2_FUNCTION_EMBLEM_FOREGROUND:
	case HUD_HALO2_FUNCTION_EMBLEM_BACKGROUND:
		return 0.0f;
	case HUD_HALO2_FUNCTION_APPEARANCE_BIT_1_SIGN:
	case HUD_HALO2_FUNCTION_APPEARANCE_BIT_2_SIGN:
		return -1.0f;
	default:
		return 1.0f;
	}
}

static void hud_halo2_unpack_color(
	unsigned long color,
	real *rgb)
{
	rgb[0] = (real)((color >> 16) & 0xFF) / 255.0f;
	rgb[1] = (real)((color >> 8) & 0xFF) / 255.0f;
	rgb[2] = (real)(color & 0xFF) / 255.0f;
}

/* K vertex_shader_select_global (render_device.cpp @retail 0x1cc30): the
render globals' bitmap quad program, its entry 0, made once a map with
the registers of vertices sent one at a time (K
interface_render_textured_widget's position, texture coordinates and
color) */
static DWORD hud_halo2_vertex_shader(
	void)
{
	struct globals_halo2 *globals;
	unsigned char const *render_globals;
	struct tag_block_halo2 const *slots;
	struct tag_reference_halo2 const *slot;
	struct vertex_shader_tag_halo2 const *definition;
	struct vertex_shader_entry_halo2 const *entry;
	unsigned long const *program;
	DWORD function[1 + 4 * HUD_HALO2_VERTEX_PROGRAM_MAXIMUM_INSTRUCTIONS];
	DWORD declaration[5];
	long instructions;

	if (hud_halo2_globals.vertex_shader || hud_halo2_globals.vertex_shader_failed)
		return hud_halo2_globals.vertex_shader;
	hud_halo2_globals.vertex_shader_failed = TRUE;
	/* K s_render_globals_definition: vertex_shaders at 0x58 */
	globals = globals_halo2_get();
	slot = NULL;
	if (halo2_mcc_loaded())
	{
		/* (ours) MCC's screen program is its bytecode: ours in its place */
		instructions = shaders_mcc_halo2_screen_quad_program(function);
	}
	else
	{
		render_globals = globals ? TAG_BLOCK_HALO2_GET(&globals->render_settings, 0, unsigned char const) : NULL;
		if (!render_globals)
			return 0;
		slots = (struct tag_block_halo2 const *)(render_globals + 0x58);
		slot = TAG_BLOCK_HALO2_GET(slots, HUD_HALO2_BITMAP_QUAD_VERTEX_SHADER, struct tag_reference_halo2 const);
		if (!slot || slot->index == NONE)
			return 0;
		definition = (struct vertex_shader_tag_halo2 const *)cache_files_halo2_tag_get(0x76727478UL /* 'vrtx' */, slot->index);
		entry = definition ? TAG_BLOCK_HALO2_GET((struct tag_block_halo2 const *)&definition->entry_count, 0,
			struct vertex_shader_entry_halo2 const) : NULL;
		if (!entry || !entry->program)
			return 0;
		/* K vertex_shader_get_program: 16 bytes an instruction; our device
		takes the Xbox's program header in front */
		program = xbox_pointer(entry->program);
		instructions = entry->byte_count >> 4;
		if (instructions <= 0 || instructions > HUD_HALO2_VERTEX_PROGRAM_MAXIMUM_INSTRUCTIONS)
			return 0;
		if ((long)(program[0] >> 16) == instructions && (entry->byte_count & 15) == 4)
		{
			memcpy(function, program, (size_t)(1 + 4 * instructions) * sizeof(DWORD));
		}
		else
		{
			function[0] = ((DWORD)instructions << 16) | 0x2078;
			memcpy(function + 1, program, (size_t)(4 * instructions) * sizeof(DWORD));
		}
	}
	declaration[0] = (1UL << D3DVSD_TOKENTYPESHIFT) | 0;
	declaration[1] = (2UL << D3DVSD_TOKENTYPESHIFT) | ((DWORD)D3DVSDT_FLOAT4 << D3DVSD_DATATYPESHIFT) | HUD_HALO2_VERTEX_POSITION;
	declaration[2] = (2UL << D3DVSD_TOKENTYPESHIFT) | ((DWORD)D3DVSDT_FLOAT2 << D3DVSD_DATATYPESHIFT) |
		HUD_HALO2_VERTEX_TEXTURE_COORDINATES;
	declaration[3] = (2UL << D3DVSD_TOKENTYPESHIFT) | ((DWORD)D3DVSDT_D3DCOLOR << D3DVSD_DATATYPESHIFT) | HUD_HALO2_VERTEX_COLOR;
	declaration[4] = D3DVSD_END();
	if (D3DDevice_CreateVertexShader(declaration, function, &hud_halo2_globals.vertex_shader, 0) < 0)
		hud_halo2_globals.vertex_shader = 0;
	hud_halo2_globals.vertex_shader_tag = slot ? slot->index : NONE;
	hud_halo2_globals.vertex_shader_failed = hud_halo2_globals.vertex_shader == 0;
	return hud_halo2_globals.vertex_shader;
}

/* K interface_render_textured_widget (interface_bitmap_quad.cpp @retail
0x22a664): the bitmap's region over the quad through the widget's shader,
its pass for widgets with the HUD's context, and the bitmap quad vertex
program; nothing until the texture is there. FALSE if the pass can't be
drawn (the caller draws the quad material instead) */
static boolean hud_halo2_render_textured_widget(
	real const corners[4][2],
	real const coordinates[4][2],
	long bitmap_tag_index,
	long bitmap_index,
	long shader_tag_index,
	struct D3DBaseTexture *texture)
{
	struct shader_pass_variant_halo2 const *variant = NULL;
	DWORD vertex_shader = hud_halo2_vertex_shader();
	real scale = hud_halo2_globals.scale;
	long i;

	(void)bitmap_tag_index;
	(void)bitmap_index;
	if (!vertex_shader)
		return FALSE;
	/* K: the shader reads the bitmap as the interface bitmap, and the
	widget's inputs and colors through the HUD's context */
	shaders_halo2_engine_texture_set(16 /* K _engine_texture_interface_bitmap */, texture);
	/* (ours) K interface_render_textured_widget sets no states of its own:
	it draws in the screen's (no depth test, the color without alpha), which
	the pass's own states then change; ours come after the world's draws, so
	they're set here as interface_quad_set_material (@retail 0x35b90) sets
	them */
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, 0x00010101UL /* K k_color_write_rgb */);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ZENABLE, 0);
	D3DDevice_SetRenderState(D3DRS_ZBIAS, 0);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
	shaders_halo2_input_context_set(&hud_halo2_globals.context);
	if (!shaders_halo2_pass_apply(shader_tag_index, HUD_HALO2_WIDGET_SHADER_GROUP, HUD_HALO2_WIDGET_SHADER_STAGE,
		HUD_HALO2_WIDGET_SHADER_PASS, HUD_HALO2_WIDGET_SHADER_VARIANT, &variant))
	{
		shaders_halo2_input_context_set(NULL);
		shaders_halo2_reset();
		return FALSE;
	}
	interface_quads_halo2_set_screen_transform();
	D3DDevice_SetVertexShader(vertex_shader);
	D3DDevice_Begin(D3DPT_TRIANGLEFAN);
	D3DDevice_SetVertexDataColor(HUD_HALO2_VERTEX_COLOR, 0xFFFFFFFFUL);
	for (i = 0; i < 4; i++)
	{
		D3DDevice_SetVertexData2f(HUD_HALO2_VERTEX_TEXTURE_COORDINATES, coordinates[i][0], coordinates[i][1]);
		D3DDevice_SetVertexData4f(D3DVSDE_VERTEX, corners[i][0] * scale, corners[i][1] * scale, HUD_HALO2_SCREEN_DEPTH,
			HUD_HALO2_SCREEN_W);
	}
	D3DDevice_End();
	shaders_halo2_input_context_set(NULL);
	/* (ours) the pass's closing states, so the quads after it start clean */
	shaders_halo2_reset();
	return TRUE;
}

/* K new_hud_get_widget_bitmap (@retail 0x22ae21), the full-screen size */
static long hud_halo2_widget_bitmap(
	struct new_hud_bitmap_widget_halo2 const *widget,
	long *width,
	long *height,
	real bounds[4])
{
	struct bitmap_tag_halo2 const *tag;
	long sequence_index = widget->sequences[0];

	if (widget->shader.index == NONE || !hud_halo2_tag_is(widget->bitmap.index, HUD_HALO2_BITMAP_GROUP_TAG))
		return NONE;
	tag = (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(HUD_HALO2_BITMAP_GROUP_TAG, widget->bitmap.index);
	if (!tag)
		return NONE;
	bounds[0] = bounds[2] = 0.0f;
	bounds[1] = bounds[3] = 1.0f;
	if (sequence_index >= 0 && sequence_index < tag->sequences.count)
	{
		struct bitmap_sequence_halo2 const *sequence =
			TAG_BLOCK_HALO2_GET(&tag->sequences, sequence_index, struct bitmap_sequence_halo2 const);
		struct bitmap_element_halo2 const *bitmap;
		if (!sequence)
			return NONE;
		if (sequence->sprites.count > 0)
		{
			struct bitmap_sprite_halo2 const *sprite =
				TAG_BLOCK_HALO2_GET(&sequence->sprites, 0, struct bitmap_sprite_halo2 const);
			bitmap = sprite ? bitmaps_halo2_element(tag, sprite->bitmap_index) : NULL;
			if (!bitmap)
				return NONE;
			*width = bitmap->width;
			*height = bitmap->height;
			memcpy(bounds, sprite->bounds, 4 * sizeof(real));
			return sprite->bitmap_index;
		}
		if (sequence->bitmap_count > 0)
		{
			bitmap = bitmaps_halo2_element(tag, sequence->first_bitmap);
			if (!bitmap)
				return NONE;
			*width = bitmap->width;
			*height = bitmap->height;
			return sequence->first_bitmap;
		}
		return NONE;
	}
	if (sequence_index == 0 && tag->sequences.count == 0 && tag->bitmaps.count > 0)
	{
		struct bitmap_element_halo2 const *bitmap =
			bitmaps_halo2_element(tag, 0);
		if (!bitmap)
			return NONE;
		*width = bitmap->width;
		*height = bitmap->height;
		return 0;
	}
	return NONE;
}

/* one draw of a widget's quad: through its shader, else (ours) the quad
material in the bitmap's own colors */
static void hud_halo2_draw_widget_quad(
	struct new_hud_bitmap_widget_halo2 const *widget,
	real const corners[4][2],
	real const coordinates[4][2],
	long bitmap_index,
	struct D3DBaseTexture *texture)
{
	if (!hud_halo2_render_textured_widget(corners, coordinates, widget->bitmap.index, bitmap_index, widget->shader.index,
		texture))
	{
		real scaled[4][2];
		long i;

		for (i = 0; i < 4; i++)
		{
			scaled[i][0] = corners[i][0] * hud_halo2_globals.scale;
			scaled[i][1] = corners[i][1] * hud_halo2_globals.scale;
		}
		interface_quads_halo2_draw_bitmap(texture, (real const (*)[2])scaled, coordinates, 0xFFFFFFFF);
		hud_halo2_globals.widgets_unshaded++;
	}
	else
	{
		hud_halo2_globals.widgets_shaded++;
	}
	hud_halo2_globals.widgets_drawn++;
}

/* K new_hud_draw_bitmap_widget (new_hud_bitmap_drawing.cpp @retail
0x22aff1): the pivot at the anchor, moved by the full-screen offset; the
shader's colors from the widget's color source; a shield drawn a layer at
a time; then the image and its mirrored copies. (ours) The widget
transforms, the rival's and the zones' colors wait for the game's
score display; the player color is white until players have one */
static void hud_halo2_draw_bitmap_widget(
	struct new_hud_bitmap_widget_halo2 const *widget,
	struct hud_status_halo2 const *status,
	real const *inputs)
{
	static real const white[3] = { 1.0f, 1.0f, 1.0f };
	struct bitmap_element_halo2 const *bitmap;
	struct bitmap_tag_halo2 const *tag;
	struct D3DBaseTexture *texture;
	struct shader_input_context_halo2 *context = &hud_halo2_globals.context;
	real bounds[4]; /* x0, x1, y0, y1 */
	real corners[4][2];
	real drawn[4][2];
	real coordinates[4][2];
	real origin_x, origin_y, pivot_x, pivot_y;
	real texture_width, texture_height;
	real quad_width, quad_height;
	long width = 0, height = 0;
	long bitmap_index = hud_halo2_widget_bitmap(widget, &width, &height, bounds);
	unsigned short flags = widget->widget.flags;
	boolean skip_standard_draw = FALSE;
	long i;

	if (bitmap_index == NONE)
		return;
	hud_halo2_anchor_position(widget->widget.anchor, &origin_x, &origin_y);
	origin_x += widget->full_x;
	origin_y += widget->full_y;
	pivot_x = bounds[0] + (bounds[1] - bounds[0]) * widget->full_pivot[0];
	pivot_y = bounds[2] + (bounds[3] - bounds[2]) * widget->full_pivot[1];
	/* K g_interface_draw_inputs.packed_widget_inputs */
	memcpy(hud_halo2_globals.widget_inputs, inputs, sizeof(hud_halo2_globals.widget_inputs));
	/* the four corners, in whole pixels from the pivot */
	for (i = 0; i < 4; i++)
	{
		boolean at_bottom = i > 1;
		boolean at_right = i == 1 || i == 2;
		real offset_y = at_bottom ? (real)ceil((bounds[3] - pivot_y) * height) :
			(real)-floor((pivot_y - bounds[2]) * height);
		real offset_x = at_right ? (real)ceil((bounds[1] - pivot_x) * width) :
			(real)-floor((pivot_x - bounds[0]) * width);
		corners[i][0] = origin_x + offset_x;
		corners[i][1] = origin_y + offset_y;
	}
	if (flags & FLAG(_hud_bitmap_halo2_flip_horizontal_bit))
	{
		real x0 = bounds[0];
		bounds[0] = bounds[1];
		bounds[1] = x0;
	}
	if (flags & FLAG(_hud_bitmap_halo2_flip_vertical_bit))
	{
		real y0 = bounds[2];
		bounds[2] = bounds[3];
		bounds[3] = y0;
	}
	/* K bitmap_predict_texture: nothing until the texture is there */
	tag = (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(HUD_HALO2_BITMAP_GROUP_TAG, widget->bitmap.index);
	bitmap = tag ? bitmaps_halo2_element(tag, bitmap_index) : NULL;
	if (!bitmap)
		return;
	texture = bitmaps_halo2_texture(widget->bitmap.index, bitmap_index);
	if (!texture)
	{
		hud_halo2_globals.widgets_waiting++;
		return;
	}
	/* K: only a linear bitmap takes its coordinates in pixels */
	texture_width = (bitmap->flags & BITMAP_HALO2_LINEAR_FLAG) ? (real)bitmap->width : 1.0f;
	texture_height = (bitmap->flags & BITMAP_HALO2_LINEAR_FLAG) ? (real)bitmap->height : 1.0f;

	switch (widget->color_source)
	{
	case _hud_color_halo2_player_appearance:
	case _hud_color_halo2_player:
		/* K: the score display's colors; (ours) white without one, and the
		appearance's palette (K new_hud_set_colored_player) isn't set yet */
		if (status->score_layout_index != NONE)
		{
			memcpy(context->primary_bitmap_color, status->color.n, sizeof(status->color.n));
			if (widget->color_source == _hud_color_halo2_player)
				memcpy(context->secondary_bitmap_color, status->color.n, sizeof(status->color.n));
		}
		else
		{
			memcpy(context->primary_bitmap_color, white, sizeof(white));
			if (widget->color_source == _hud_color_halo2_player)
				memcpy(context->secondary_bitmap_color, white, sizeof(white));
		}
		break;
	case _hud_color_halo2_rival_appearance:
	case _hud_color_halo2_rival:
		memcpy(context->primary_bitmap_color, status->rival_color.n, sizeof(status->rival_color.n));
		if (widget->color_source == _hud_color_halo2_rival)
			memcpy(context->secondary_bitmap_color, status->rival_color.n, sizeof(status->rival_color.n));
		break;
	case _hud_color_halo2_shield_layers:
	{
		/* K: the layers of an overcharge are red, green, yellow and violet;
		the first takes the style's colors. (ours) The shown shield is the
		shield: no drain fade yet */
		static unsigned long const layer_colors[HUD_HALO2_SHIELD_LAYER_COUNT] =
		{
			0, 0xFF0000UL, 0x00FF00UL, 0xFFFF00UL, 0x7F00FFUL
		};
		long layer;

		skip_standard_draw = TRUE;
		coordinates[0][0] = coordinates[3][0] = bounds[0] * texture_width;
		coordinates[1][0] = coordinates[2][0] = bounds[1] * texture_width;
		coordinates[0][1] = coordinates[1][1] = bounds[2] * texture_height;
		coordinates[2][1] = coordinates[3][1] = bounds[3] * texture_height;
		for (layer = 0; layer < HUD_HALO2_SHIELD_LAYER_COUNT; layer++)
		{
			real shield_fraction = status->shield_vitality - (real)layer;

			shield_fraction = shield_fraction < 0.0f ? 0.0f : shield_fraction > 1.0f ? 1.0f : shield_fraction;
			if (shield_fraction <= 0.0f)
				break;
			hud_halo2_globals.widget_inputs[0] = shield_fraction;
			hud_halo2_globals.widget_inputs[1] = shield_fraction;
			memcpy(context->primary_bitmap_color, white, sizeof(white));
			if (layer == 0)
			{
				hud_halo2_unpack_color(HUD_HALO2_SHIELD_COLOR, context->secondary_bitmap_color);
				hud_halo2_unpack_color(HUD_HALO2_SHIELD_SECOND_COLOR, context->tertiary_bitmap_color);
			}
			else
			{
				hud_halo2_unpack_color(layer_colors[layer], context->secondary_bitmap_color);
				hud_halo2_unpack_color(layer_colors[layer], context->tertiary_bitmap_color);
			}
			hud_halo2_draw_widget_quad(widget, (real const (*)[2])corners, (real const (*)[2])coordinates, bitmap_index,
				texture);
		}
		break;
	}
	case _hud_color_halo2_zones:
	{
		/* K: a row of the image centered on it, a territory each, each in
		its bar's color (black second) with its progress as input 0 */
		long zone;

		skip_standard_draw = TRUE;
		if (status->zone_count <= 0)
			break;
		coordinates[0][0] = coordinates[3][0] = bounds[0] * texture_width;
		coordinates[1][0] = coordinates[2][0] = bounds[1] * texture_width;
		coordinates[0][1] = coordinates[1][1] = bounds[2] * texture_height;
		coordinates[2][1] = coordinates[3][1] = bounds[3] * texture_height;
		memcpy(drawn, corners, sizeof(drawn));
		for (i = 0; i < 4; i++)
			drawn[i][0] -= (real)(status->zone_count - 1) * ((real)(width + 1) * 0.5f);
		context->secondary_bitmap_color[0] = context->secondary_bitmap_color[1] = context->secondary_bitmap_color[2] = 0.0f;
		for (zone = 0; zone < status->zone_count; zone++)
		{
			hud_halo2_unpack_color(status->zone_colors[zone], context->primary_bitmap_color);
			hud_halo2_globals.widget_inputs[0] = status->zone_progress[zone];
			hud_halo2_draw_widget_quad(widget, (real const (*)[2])drawn, (real const (*)[2])coordinates, bitmap_index,
				texture);
			for (i = 0; i < 4; i++)
				drawn[i][0] += (real)(width + 1);
		}
		break;
	}
	default:
		break;
	}

	/* K: an extended image grows to the left and upwards */
	if (flags & FLAG(_hud_bitmap_halo2_extend_bit))
	{
		real extended_width = corners[1][0] - corners[0][0];
		real extended_height = corners[2][1] - corners[1][1];

		for (i = 0; i < 4; i++)
		{
			if (i != 1 && i != 2)
				corners[i][0] -= extended_width * HUD_HALO2_EXTENDED_IMAGE_COUNT;
			if (i <= 1)
				corners[i][1] -= extended_height * HUD_HALO2_EXTENDED_IMAGE_COUNT;
		}
		bounds[0] -= (bounds[1] - bounds[0]) * HUD_HALO2_EXTENDED_IMAGE_COUNT;
		bounds[2] -= (bounds[3] - bounds[2]) * HUD_HALO2_EXTENDED_IMAGE_COUNT;
	}
	if (skip_standard_draw)
		return;
	coordinates[0][0] = coordinates[3][0] = bounds[0] * texture_width;
	coordinates[1][0] = coordinates[2][0] = bounds[1] * texture_width;
	coordinates[0][1] = coordinates[1][1] = bounds[2] * texture_height;
	coordinates[2][1] = coordinates[3][1] = bounds[3] * texture_height;
	hud_halo2_draw_widget_quad(widget, (real const (*)[2])corners, (real const (*)[2])coordinates, bitmap_index, texture);
	/* K: the mirrored copies to the right, below and in the opposite
	corner */
	quad_width = corners[1][0] - corners[0][0];
	quad_height = corners[2][1] - corners[1][1];
	if (flags & FLAG(_hud_bitmap_halo2_mirror_right_bit))
	{
		memcpy(drawn, corners, sizeof(drawn));
		drawn[0][0] += quad_width * 2.0f;
		drawn[3][0] += quad_width * 2.0f;
		hud_halo2_draw_widget_quad(widget, (real const (*)[2])drawn, (real const (*)[2])coordinates, bitmap_index, texture);
	}
	if (flags & FLAG(_hud_bitmap_halo2_mirror_below_bit))
	{
		memcpy(drawn, corners, sizeof(drawn));
		drawn[0][1] += quad_height * 2.0f;
		drawn[1][1] += quad_height * 2.0f;
		hud_halo2_draw_widget_quad(widget, (real const (*)[2])drawn, (real const (*)[2])coordinates, bitmap_index, texture);
	}
	if ((flags & FLAG(_hud_bitmap_halo2_mirror_right_bit)) && (flags & FLAG(_hud_bitmap_halo2_mirror_below_bit)))
	{
		memcpy(drawn, corners, sizeof(drawn));
		drawn[0][0] += quad_width * 2.0f;
		drawn[3][0] += quad_width * 2.0f;
		drawn[0][1] += quad_height * 2.0f;
		drawn[1][1] += quad_height * 2.0f;
		hud_halo2_draw_widget_quad(widget, (real const (*)[2])drawn, (real const (*)[2])coordinates, bitmap_index, texture);
	}
}

/* K new_hud_prepare_widget_text (@retail 0x22a871) and
new_hud_draw_text_widget (@retail 0x22aa16): a number widget's value, in
the HUD font at its anchor; (ours) a message widget waits for the HUD's
strings */
static void hud_halo2_draw_text_widget(
	struct new_hud_text_widget_halo2 const *widget,
	real const *inputs)
{
	unsigned short text[8];
	char digits[8];
	struct short_rectangle_halo2 bounds;
	real x, y;
	long value;
	long name;
	long font;
	long i;
	short justification;


	if (!widget->text || widget->shader.index == NONE ||
		!(widget->widget.flags & FLAG(_hud_text_halo2_shows_number_bit)))
	{
		return;
	}
	/* K new_hud_function_evaluate (@retail 0x22ace7): the string ids
	_hud_function_widget_input_0..3 (K string_handles.h) read the inputs;
	(ours) the others show nothing yet */
	name = hud_halo2_name_as_xbox(widget->text);
	if (name < HUD_HALO2_WIDGET_INPUT_0_STRING ||
		name >= HUD_HALO2_WIDGET_INPUT_0_STRING + HUD_WIDGET_INPUT_COUNT_HALO2)
	{
		return;
	}
	value = (long)inputs[name - HUD_HALO2_WIDGET_INPUT_0_STRING];
	if (widget->widget.flags & FLAG(_hud_text_halo2_two_digits_bit))
	{
		value = value < 0 ? 0 : value > 99 ? 99 : value;
		sprintf(digits, "%02ld", value);
	}
	else if (widget->widget.flags & FLAG(_hud_text_halo2_three_digits_bit))
	{
		value = value < 0 ? 0 : value > 999 ? 999 : value;
		sprintf(digits, "%03ld", value);
	}
	else
	{
		sprintf(digits, "%ld", value);
	}
	for (i = 0; digits[i] && i < (long)NUMBEROF(text) - 1; i++)
		text[i] = (unsigned short)digits[i];
	text[i] = 0;
	font = widget->fonts[0] == 0 ? HUD_HALO2_FIRST_FONT : widget->fonts[0] == 1 ? HUD_HALO2_SECOND_FONT : NONE;
	if (font == NONE)
		return;
	hud_halo2_anchor_position(widget->widget.anchor, &x, &y);
	x += widget->full_x;
	y += widget->full_y;
	switch (widget->alignment)
	{
	case _hud_text_halo2_centered_on_anchor:
		justification = _text_justification_halo2_center;
		bounds.left = (short)(x - 200.0f);
		bounds.right = (short)(x + 200.0f);
		break;
	case _hud_text_halo2_ends_at_anchor:
		justification = _text_justification_halo2_right;
		bounds.left = (short)(x - 400.0f);
		bounds.right = (short)x;
		break;
	default:
		justification = _text_justification_halo2_left;
		bounds.left = (short)x;
		bounds.right = (short)(x + 400.0f);
		break;
	}
	bounds.top = (short)y;
	bounds.bottom = (short)(y + 64.0f);
	/* (ours) in the view's pixels */
	bounds.left = (short)(bounds.left * hud_halo2_globals.scale);
	bounds.right = (short)(bounds.right * hud_halo2_globals.scale);
	bounds.top = (short)(bounds.top * hud_halo2_globals.scale);
	bounds.bottom = (short)(bounds.bottom * hud_halo2_globals.scale);
	text_halo2_style_reset();
	text_halo2_set_font(font);
	text_halo2_style()->justification = justification;
	interface_quads_halo2_draw_string(&bounds, text, NULL, NULL, 0, hud_halo2_globals.scale, NULL);
	hud_halo2_globals.widgets_drawn++;
}

/* K new_hud_layout_draw (@retail 0x13a532): the bitmaps, then the texts */
static void hud_halo2_layout_draw(
	long layout_index,
	struct hud_status_halo2 const *status,
	long weapon_role)
{
	struct new_hud_definition_halo2 const *layout;
	struct hud_weapon_halo2 const *weapon;
	unsigned short masks[NUMBER_OF_HUD_CONDITION_MASKS_HALO2];
	real inputs[HUD_WIDGET_INPUT_COUNT_HALO2];
	long i;

	if (layout_index == NONE)
		return;
	layout = (struct new_hud_definition_halo2 const *)cache_files_halo2_tag_get(NEW_HUD_DEFINITION_HALO2_GROUP_TAG,
		layout_index);
	if (!layout)
		return;
	hud_halo2_build_condition_masks(status, weapon_role, &weapon, masks);
	for (i = 0; i < layout->bitmap_widgets.count; i++)
	{
		struct new_hud_bitmap_widget_halo2 const *widget =
			TAG_BLOCK_HALO2_GET(&layout->bitmap_widgets, i, struct new_hud_bitmap_widget_halo2 const);
		if (!widget || !hud_halo2_widget_conditions_met(&widget->widget.conditions, masks, weapon))
			continue;
		hud_halo2_widget_get_inputs(widget->widget.input_selectors, inputs, status, weapon);
		hud_halo2_draw_bitmap_widget(widget, status, inputs);
	}
	for (i = 0; i < layout->text_widgets.count; i++)
	{
		struct new_hud_text_widget_halo2 const *widget =
			TAG_BLOCK_HALO2_GET(&layout->text_widgets, i, struct new_hud_text_widget_halo2 const);
		if (!widget || !hud_halo2_widget_conditions_met(&widget->widget.conditions, masks, weapon))
			continue;
		hud_halo2_widget_get_inputs(widget->widget.input_selectors, inputs, status, weapon);
		hud_halo2_draw_text_widget(widget, inputs);
	}
}

/* ---------- public code */

/* K new_hud_status_draw (@retail 0x1394b9): the weapon's layout, then the
unit's */
void hud_halo2_render(
	long width,
	long height)
{
	struct hud_status_halo2 status;

	hud_halo2_globals.width = width;
	hud_halo2_globals.height = height;
	hud_halo2_globals.widgets_drawn = 0;
	hud_halo2_globals.widgets_waiting = 0;
	hud_halo2_globals.widgets_shaded = 0;
	hud_halo2_globals.widgets_unshaded = 0;
	/* (ours) the HUD's screen is 480 pixels high and as wide as the view's
	shape, scaled to the view; K render_set_screen_bounds: the safe area
	inside the margins */
	hud_halo2_globals.scale = height > 0 ? (real)height / HUD_HALO2_SCREEN_HEIGHT : 1.0f;
	hud_halo2_globals.safe_area[0] = HUD_HALO2_SAFE_MARGIN_X;
	hud_halo2_globals.safe_area[1] = HUD_HALO2_SAFE_MARGIN_Y;
	hud_halo2_globals.safe_area[2] = (real)floor((real)width / hud_halo2_globals.scale) - HUD_HALO2_SAFE_MARGIN_X;
	hud_halo2_globals.safe_area[3] = HUD_HALO2_SCREEN_HEIGHT - HUD_HALO2_SAFE_MARGIN_Y;
	/* K new_hud_function_context_initialize (@retail 0x22a648): the HUD's
	context belongs to no object and reads its values by name */
	memset(&hud_halo2_globals.context, 0, sizeof(hud_halo2_globals.context));
	hud_halo2_globals.context.object_index = NONE;
	hud_halo2_globals.context.read_function_value = hud_halo2_function_value;
	/* K hud_draw_for_current_player: the messages (hud_draw_player_messages)
	before the new HUD (new_hud_render_current_view) */
	hud_messages_halo2_render(0, hud_halo2_globals.scale, hud_halo2_globals.safe_area);
	if (!hud_halo2_status_build(&status))
		return;
	hud_halo2_debug_status(&status);
	/* K new_hud_update_user: the lead indicator moves two a second toward
	the lead; (ours) a step for each frame drawn (the runs draw a frame a
	tick) */
	if (status.updates_score_lead)
	{
		struct main_halo2_game_time *game_time = main_halo2_game_time();
		real target = status.leading ? 1.0f : 0.0f;
		real step = HUD_HALO2_LEAD_PER_SECOND / (real)(game_time && game_time->ticks_per_second > 0 ?
			game_time->ticks_per_second : 30);

		if (target > hud_halo2_globals.shown_lead)
			hud_halo2_globals.shown_lead = hud_halo2_globals.shown_lead + step > 1.0f ? 1.0f : hud_halo2_globals.shown_lead + step;
		else if (target < hud_halo2_globals.shown_lead)
			hud_halo2_globals.shown_lead = hud_halo2_globals.shown_lead - step > 0.0f ? hud_halo2_globals.shown_lead - step : 0.0f;
	}
	/* K new_hud_status_draw: the weapon's layout, the score's, the unit's */
	hud_halo2_layout_draw(status.primary_weapon.layout_index, &status, _hud_weapon_halo2_primary);
	{
		long drawn = hud_halo2_globals.widgets_drawn;

		hud_halo2_layout_draw(status.score_layout_index, &status, _hud_weapon_halo2_none);
		hud_halo2_globals.score_layout_index = status.score_layout_index;
		hud_halo2_globals.score_widgets_drawn = hud_halo2_globals.widgets_drawn - drawn;
		if (status.score_layout_index != NONE)
			hud_halo2_globals.score_layouts_drawn++;
	}
	hud_halo2_layout_draw(status.unit_layout_index, &status, _hud_weapon_halo2_none);
	/* K new_hud_render_current_view: after the layouts (and the motion
	sensor, not yet), the game type's marks (K
	game_engine_render_hud_for_player @retail 0x15ea50) */
	hud_halo2_globals.drawing = TRUE;
	hud_markers_halo2_begin_frame(FALSE);
	game_engine_halo2_render_hud_for_player(hud_markers_halo2_local_user());
	hud_halo2_globals.drawing = FALSE;
}

void hud_halo2_camera_set(
	struct rasterizer_halo2_camera const *camera)
{
	hud_halo2_globals.has_camera = camera != NULL;
	if (camera)
		hud_halo2_globals.camera = *camera;
}

struct rasterizer_halo2_camera const *hud_halo2_camera_get(
	void)
{
	return hud_halo2_globals.has_camera ? &hud_halo2_globals.camera : NULL;
}

boolean hud_halo2_marker_view(
	struct rasterizer_halo2_camera const **camera,
	real *width,
	real *height,
	real safe_area[4])
{
	if (!hud_halo2_globals.drawing || !hud_halo2_globals.has_camera || hud_halo2_globals.scale <= 0.0f)
		return FALSE;
	*camera = &hud_halo2_globals.camera;
	*width = (real)floor((real)hud_halo2_globals.width / hud_halo2_globals.scale);
	*height = HUD_HALO2_SCREEN_HEIGHT;
	memcpy(safe_area, hud_halo2_globals.safe_area, 4 * sizeof(real));
	return TRUE;
}

/* K interface_render_textured_widget (@retail 0x22a664) for a marker's
pointer, icon or border piece, with K g_interface_draw_inputs' marker
values. (ours) The player's colors for an icon with a player (K
new_hud_set_colored_player) aren't set yet: the HUD's are white */
boolean hud_halo2_draw_marker_quad(
	real const corners[4][2],
	real const bounds[4],
	long bitmap_tag_index,
	long bitmap_index,
	long shader_tag_index,
	struct hud_marker_draw_inputs_halo2 const *inputs)
{
	struct shader_input_context_halo2 *context = &hud_halo2_globals.context;
	struct bitmap_tag_halo2 const *tag;
	struct bitmap_element_halo2 const *bitmap;
	struct D3DBaseTexture *texture;
	real coordinates[4][2];
	real texture_width, texture_height;
	boolean drawn;

	if (!hud_halo2_globals.drawing || !hud_halo2_tag_is(bitmap_tag_index, HUD_HALO2_BITMAP_GROUP_TAG))
		return FALSE;
	tag = (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(HUD_HALO2_BITMAP_GROUP_TAG, bitmap_tag_index);
	bitmap = tag ? bitmaps_halo2_element(tag, bitmap_index) : NULL;
	if (!bitmap)
		return FALSE;
	/* K bitmap_predict_texture: nothing until the texture is there */
	texture = bitmaps_halo2_texture(bitmap_tag_index, bitmap_index);
	if (!texture)
	{
		hud_halo2_globals.widgets_waiting++;
		return FALSE;
	}
	texture_width = (bitmap->flags & BITMAP_HALO2_LINEAR_FLAG) ? (real)bitmap->width : 1.0f;
	texture_height = (bitmap->flags & BITMAP_HALO2_LINEAR_FLAG) ? (real)bitmap->height : 1.0f;
	coordinates[0][0] = coordinates[3][0] = bounds[0] * texture_width;
	coordinates[1][0] = coordinates[2][0] = bounds[1] * texture_width;
	coordinates[0][1] = coordinates[1][1] = bounds[2] * texture_height;
	coordinates[2][1] = coordinates[3][1] = bounds[3] * texture_height;
	memcpy(context->marker_color, inputs->marker_color, sizeof(context->marker_color));
	memcpy(context->secondary_marker_color, inputs->secondary_marker_color, sizeof(context->secondary_marker_color));
	hud_halo2_globals.marker_input = inputs->marker_input;
	hud_halo2_globals.marker_opacity = inputs->marker_opacity;
	hud_halo2_globals.icon_timer_fraction = inputs->icon_timer_fraction;
	hud_halo2_globals.marker_fill_fraction = inputs->marker_fill_fraction;
	drawn = hud_halo2_render_textured_widget(corners, (real const (*)[2])coordinates, bitmap_tag_index, bitmap_index,
		shader_tag_index, texture);
	if (drawn)
		hud_halo2_globals.widgets_shaded++;
	else
		hud_halo2_globals.widgets_unshaded++;
	hud_halo2_globals.widgets_drawn++;
	return drawn;
}

void hud_halo2_dispose(
	void)
{
	if (hud_halo2_globals.vertex_shader)
		D3DDevice_DeleteVertexShader(hud_halo2_globals.vertex_shader);
	hud_halo2_globals.vertex_shader = 0;
	hud_halo2_globals.vertex_shader_tag = NONE;
	hud_halo2_globals.vertex_shader_failed = FALSE;
	hud_halo2_globals.has_camera = FALSE;
}

void hud_halo2_statistics(
	long *widgets_drawn,
	long *widgets_waiting,
	long *widgets_shaded,
	long *widgets_unshaded)
{
	if (widgets_drawn)
		*widgets_drawn = hud_halo2_globals.widgets_drawn;
	if (widgets_waiting)
		*widgets_waiting = hud_halo2_globals.widgets_waiting;
	if (widgets_shaded)
		*widgets_shaded = hud_halo2_globals.widgets_shaded;
	if (widgets_unshaded)
		*widgets_unshaded = hud_halo2_globals.widgets_unshaded;
}

void hud_halo2_score_statistics(
	long *layout_index,
	long *frames,
	long *widgets_drawn,
	real *shown_lead)
{
	if (layout_index)
		*layout_index = hud_halo2_globals.score_layout_index;
	if (frames)
		*frames = hud_halo2_globals.score_layouts_drawn;
	if (widgets_drawn)
		*widgets_drawn = hud_halo2_globals.score_widgets_drawn;
	if (shown_lead)
		*shown_lead = hud_halo2_globals.shown_lead;
}

#endif
