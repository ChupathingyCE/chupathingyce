/*
HUD_MARKERS_HALO2.C

Halo 2's HUD markers (halo2_ui.h): the sign on the screen that shows where
a player, an objective or a goal is. The game types fill a marker
(source/game/game_engine_*_halo2.c, their draw_player_hud) and this file
projects it into the view and draws its pointer, its icons and their
border through the HUD globals' labels and images.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
GPL-3.0-or-later, by kirklandsig and contributors):
K/src/menus_and_screens/hud/hud_marker_projection.cpp (hud_marker_draw
@retail 0x24e59f), K/src/menus_and_screens/hud/hud_marker_pointer.cpp
(hud_marker_draw_pointer @retail 0x24e9c7),
K/src/menus_and_screens/hud/hud_marker_icons.cpp (hud_marker_draw_icons
@retail 0x24ecae), K/src/menus_and_screens/hud/hud_marker_border.cpp
(hud_marker_draw_border @retail 0x24f0fc),
K/src/menus_and_screens/hud/hud_marker_occlusion_check.cpp
(hud_marker_has_occlusion_variant @retail 0x24e554),
K/src/menus_and_screens/hud/player_hud_markers.cpp (player_marker_build
@retail 0x162550), K/src/menus_and_screens/hud/player_marker_color.cpp
(player_get_marker_color @retail 0x13927e),
K/src/menus_and_screens/hud/new_hud_player_style.cpp
(new_hud_is_alternate_style @retail 0x22acb4),
K/src/rendering/render_light_setup.cpp (render_project_point_to_screen
@retail 0x30710), K/src/game_rules/ctf_assault.cpp
(g_hud_marker_style_colors), K/src/main/globals.cpp (the opaque colors).

Ours (said so where it's done): the local user is 0; the view is the HUD's
480-high screen (hud_halo2.c) with the camera the frame drew; the player
marker's font height is K's default of 10 (the markers' fonts,
K g_font_index_table 5 and 6, aren't looked up yet); no voice chat, so
nobody speaks; the sight trace tests the level only (our traces have no
objects yet); the HUD's opacity is 1.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
*/

#include "cseries.h"

#ifdef HALO_HALO2

#include "math/real_math.h"
#include "tag_files/tag_groups.h"
#include "../definitions/definitions_halo2.h"
#include "../definitions/hud_definitions_halo2.h"
#include "../definitions/globals_definitions_halo2.h"
#include "../definitions/ui_definitions_halo2.h"
#include "../definitions/string_ids_halo2.h"
#include "../render/render_definitions_halo2.h"
#include "../render/halo2_render.h"
#include "cache/cache_files_halo2.h"
#include "objects/objects_halo2.h"
#include "objects/object_markers_halo2.h"
#include "game/players_halo2.h"
#include "game/game_engine_halo2.h"
#include "main/main_halo2.h"
#include "physics/collision_bsp_halo2.h"
#include "rasterizer/rasterizer_halo2.h"
#include "halo2_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

void platform_log(char const *format, ...);

/* ---------- constants */

#define HUD_MARKERS_HALO2_BITMAP_GROUP_TAG 0x6269746DUL /* 'bitm' */

/* K hud_marker_projection.cpp */
#define HUD_MARKERS_HALO2_MAXIMUM_LIFT_FRACTION 0.35f
#define HUD_MARKERS_HALO2_NEAR_PIXELS 24.0f
#define HUD_MARKERS_HALO2_FAR_PIXELS 16.0f
#define HUD_MARKERS_HALO2_SCALE_PER_PIXEL 0.03125f
#define HUD_MARKERS_HALO2_SCALE_PER_WORLD_UNIT 0.1f
/* K hud_marker_icons.h */
#define HUD_MARKERS_HALO2_ICON_SIZE 32.0f
#define HUD_MARKERS_HALO2_ICON_HALF_SIZE 16.0f
#define HUD_MARKERS_HALO2_ICON_HALF_DIAGONAL_SQUARED 512.0
#define HUD_MARKERS_HALO2_BORDER_PADDING 1.0f
/* K hud_marker_border.cpp */
#define HUD_MARKERS_HALO2_BORDER_THICKNESS 2.0f
/* K player_hud_markers.cpp */
#define HUD_MARKERS_HALO2_HEAD_LIFT 0.05f
#define HUD_MARKERS_HALO2_DEFAULT_FONT_HEIGHT 10
/* K new_hud_player_style.cpp: models 1 and 3 see the alternate style */
#define HUD_MARKERS_HALO2_FIRST_ALTERNATE_MODEL 1
#define HUD_MARKERS_HALO2_SECOND_ALTERNATE_MODEL 3

enum
{
	_quad_halo2_top_left = 0,
	_quad_halo2_top_right,
	_quad_halo2_bottom_right,
	_quad_halo2_bottom_left,
	NUMBER_OF_QUAD_HALO2_CORNERS
};

/* ---------- definitions */

/* K s_hud_marker_label_definition (hud_marker_icons.h): the pointer and the
border, with the same shader */
struct hud_marker_label_halo2
{
	unsigned long bitmap_group_tag;
	long bitmap_index;
	unsigned long shader_group_tag;
	long shader_index;
	short sequence_index;
	unsigned char unknown12[0x20 - 0x12];
	long border_bitmap; /* NONE: no border */
};
HALO2_CHECK_SIZE(struct hud_marker_label_halo2, 0x24);
HALO2_CHECK_OFFSET(struct hud_marker_label_halo2, shader_index, 0xC);
HALO2_CHECK_OFFSET(struct hud_marker_label_halo2, border_bitmap, 0x20);

/* K s_hud_marker_icon_definition */
struct hud_marker_image_halo2
{
	unsigned long bitmap_group_tag;
	long bitmap_index;
	unsigned long shader_group_tag;
	long shader_index;
	short sequence_index;
	short blocked_sequence;
	short edge_sequence;
	short unknown16;
};
HALO2_CHECK_SIZE(struct hud_marker_image_halo2, 0x18);
HALO2_CHECK_OFFSET(struct hud_marker_image_halo2, edge_sequence, 0x14);

/* K s_hud_marker_placement */
struct hud_marker_placement_halo2
{
	real forward_i;
	real forward_j;
	real position[2]; /* the pointer's tip, in the HUD's pixels */
	real extra_width_fraction;
	boolean is_at_edge;
	boolean is_blocked;
	boolean fading;
	real fade;
	real camera_distance;
	real scale;
};

/* K s_bitmap_sprite and s_bitmap_sequence (bitmap_sequences.h), as
hud_halo2.c reads them */
struct hud_markers_halo2_sprite
{
	short bitmap_index;
	unsigned char unknown02[0x6];
	real bounds[4]; /* x0, x1, y0, y1 */
	real pivot[2];
};
HALO2_CHECK_SIZE(struct hud_markers_halo2_sprite, 0x20);

struct hud_markers_halo2_sequence
{
	unsigned char unknown00[0x20];
	short first_bitmap;
	short bitmap_count;
	unsigned char unknown24[0x10];
	struct tag_block_halo2 sprites;
};
HALO2_CHECK_SIZE(struct hud_markers_halo2_sequence, 0x3C);

/* ---------- globals */

/* K globals.cpp's opaque colors, red, green and blue */
real_rgb_color const hud_marker_halo2_gray = { { 0.5f, 0.5f, 0.5f } };
real_rgb_color const hud_marker_halo2_red = { { 1.0f, 0.0f, 0.0f } };
real_rgb_color const hud_marker_halo2_blue = { { 0.0f, 0.0f, 1.0f } };
real_rgb_color const hud_marker_halo2_yellow = { { 1.0f, 1.0f, 0.0f } };
real_rgb_color const hud_marker_halo2_white = { { 1.0f, 1.0f, 1.0f } };
real_rgb_color const hud_marker_halo2_black = { { 0.0f, 0.0f, 0.0f } };

/* K g_hud_marker_style_colors (ctf_assault.cpp), without their alpha */
static real_rgb_color const hud_markers_halo2_style_colors[2] =
{
	{ { 0.45882353f, 0.7294118f, 1.0f } },
	{ { 0.80784315f, 0.56078434f, 0.87058824f } },
};

static struct
{
	long frame_count;
	boolean log;
} hud_markers_halo2;

/* ---------- private code */

/* K g_hud_tag_settings (hud_reset_for_map: the interface list's hud
globals), NULL without them */
static struct hud_globals_definition_halo2 const *hud_markers_halo2_settings(
	void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct ui_tag_references_halo2 const *references;

	if (!globals || globals->interface_tags.count <= 0)
		return NULL;
	references = TAG_BLOCK_HALO2_GET(&globals->interface_tags, 0, struct ui_tag_references_halo2 const);
	if (!references || references->interface_assets[_interface_tag_halo2_hud_globals].index == NONE)
		return NULL;
	return tag_get(HUD_GLOBALS_HALO2_GROUP_TAG, references->interface_assets[_interface_tag_halo2_hud_globals].index);
}

static struct hud_marker_label_halo2 const *hud_markers_halo2_label(
	long label_index)
{
	struct hud_globals_definition_halo2 const *settings = hud_markers_halo2_settings();

	if (!settings || label_index < 0 || label_index >= settings->labels.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&settings->labels, label_index, struct hud_marker_label_halo2 const);
}

static struct hud_marker_image_halo2 const *hud_markers_halo2_image(
	long image_index)
{
	struct hud_globals_definition_halo2 const *settings = hud_markers_halo2_settings();

	if (!settings || image_index < 0 || image_index >= settings->images.count)
		return NULL;
	return TAG_BLOCK_HALO2_GET(&settings->images, image_index, struct hud_marker_image_halo2 const);
}

static struct bitmap_tag_halo2 const *hud_markers_halo2_bitmap_tag(
	long tag_index)
{
	if (tag_index == NONE || !cache_files_halo2_tag_is_group(tag_index, HUD_MARKERS_HALO2_BITMAP_GROUP_TAG))
		return NULL;
	return (struct bitmap_tag_halo2 const *)cache_files_halo2_tag_get(HUD_MARKERS_HALO2_BITMAP_GROUP_TAG, tag_index);
}

/* the local player (K players_by_user[local_user]), NONE for none */
static long hud_markers_halo2_local_player(
	void)
{
	struct players_halo2_globals *globals = players_halo2_globals();
	long user = hud_markers_halo2_local_user();

	if (!globals || user < 0 || user >= PLAYERS_HALO2_LOCAL_LIMIT)
		return NONE;
	return globals->players_by_user[user];
}

/* K new_hud_is_alternate_style (new_hud_player_style.cpp @retail 0x22acb4) */
static boolean hud_markers_halo2_is_alternate_style(
	void)
{
	long player_index = hud_markers_halo2_local_player();
	struct player_halo2 const *player;

	if (player_index == NONE)
		return FALSE;
	player = player_halo2_get(player_index);
	return player && (player->settings.appearance.model == HUD_MARKERS_HALO2_FIRST_ALTERNATE_MODEL ||
		player->settings.appearance.model == HUD_MARKERS_HALO2_SECOND_ALTERNATE_MODEL);
}

static void hud_markers_halo2_inputs(
	struct hud_marker_draw_inputs_halo2 *inputs,
	real_rgb_color const *primary,
	real_rgb_color const *secondary,
	real opacity,
	real fill_fraction)
{
	memset(inputs, 0, sizeof(*inputs));
	memcpy(inputs->marker_color, primary->n, sizeof(inputs->marker_color));
	memcpy(inputs->secondary_marker_color, secondary->n, sizeof(inputs->secondary_marker_color));
	inputs->marker_input = 0.0f;
	inputs->marker_opacity = opacity;
	inputs->marker_fill_fraction = fill_fraction;
	inputs->player_index = NONE;
}

/* the sequence's first bitmap and its first sprite's bounds (K
hud_marker_draw_pointer's and hud_marker_draw_icons' lookup); NONE for none */
static long hud_markers_halo2_sequence_bitmap(
	struct bitmap_tag_halo2 const *tag,
	long sequence_index,
	real bounds[4],
	boolean *has_sprite)
{
	bounds[0] = 0.0f;
	bounds[1] = 1.0f;
	bounds[2] = 0.0f;
	bounds[3] = 1.0f;
	*has_sprite = FALSE;
	if (sequence_index >= 0 && sequence_index < tag->sequences.count)
	{
		struct hud_markers_halo2_sequence const *sequence =
			TAG_BLOCK_HALO2_GET(&tag->sequences, sequence_index, struct hud_markers_halo2_sequence const);

		if (!sequence)
			return NONE;
		if (sequence->sprites.count > 0)
		{
			struct hud_markers_halo2_sprite const *sprite =
				TAG_BLOCK_HALO2_GET(&sequence->sprites, 0, struct hud_markers_halo2_sprite const);

			if (sprite)
			{
				memcpy(bounds, sprite->bounds, 4 * sizeof(real));
				*has_sprite = TRUE;
			}
		}
		return sequence->first_bitmap;
	}
	if (sequence_index == 0 && tag->sequences.count == 0 && tag->bitmaps.count > 0)
		return 0;
	return NONE;
}

/* K hud_marker_draw_pointer (hud_marker_pointer.cpp @retail 0x24e9c7): the
pointer's scaled height in pixels, 0 without a bitmap; a transparent
pointer still keeps its height */
static real hud_markers_halo2_draw_pointer(
	struct hud_marker_halo2 const *marker,
	struct hud_marker_placement_halo2 const *placement)
{
	struct hud_marker_label_halo2 const *label = hud_markers_halo2_label(marker->label_index);
	struct bitmap_tag_halo2 const *tag;
	struct bitmap_element_halo2 const *bitmap;
	struct hud_marker_draw_inputs_halo2 inputs;
	real bounds[4], across[2], points[NUMBER_OF_QUAD_HALO2_CORNERS][2];
	real scale = placement->scale, width_multiplier, alpha;
	long first_bitmap, height, half_width;
	boolean has_sprite;

	if (!label || label->bitmap_index == NONE || label->shader_index == NONE)
		return 0.0f;
	tag = hud_markers_halo2_bitmap_tag(label->bitmap_index);
	if (!tag)
		return 0.0f;
	first_bitmap = hud_markers_halo2_sequence_bitmap(tag, label->sequence_index, bounds, &has_sprite);
	if (first_bitmap == NONE || !(bitmap = bitmaps_halo2_element(tag, first_bitmap)))
		return 0.0f;
	/* the size of the pointer and the direction across it; at the edge the
	width doubles */
	across[0] = -placement->forward_j;
	across[1] = placement->forward_i;
	width_multiplier = placement->extra_width_fraction + 1.0f;
	across[0] *= width_multiplier;
	across[1] *= width_multiplier;
	height = (long)((bounds[3] - bounds[2]) * bitmap->height * scale);
	half_width = (long)((bounds[1] - bounds[0]) * bitmap->width * scale) / 2;
	/* the bottom corners straddle the point at the tip; the top corners lie
	one pointer height back */
	points[_quad_halo2_top_left][0] = placement->position[0] - placement->forward_i * (real)height - (real)half_width * across[0];
	points[_quad_halo2_top_left][1] = placement->position[1] - placement->forward_j * (real)height - (real)half_width * across[1];
	points[_quad_halo2_top_right][0] = placement->position[0] - placement->forward_i * (real)height + (real)half_width * across[0];
	points[_quad_halo2_top_right][1] = placement->position[1] - placement->forward_j * (real)height + (real)half_width * across[1];
	points[_quad_halo2_bottom_right][0] = placement->position[0] + (real)half_width * across[0];
	points[_quad_halo2_bottom_right][1] = placement->position[1] + (real)half_width * across[1];
	points[_quad_halo2_bottom_left][0] = placement->position[0] - (real)half_width * across[0];
	points[_quad_halo2_bottom_left][1] = placement->position[1] - (real)half_width * across[1];
	/* K: a marker that never fades shows at the edge too; (ours) the HUD's
	opacity is 1 */
	if (marker->never_fades)
		alpha = marker->alpha;
	else if (!placement->is_at_edge)
		alpha = (1.0f - placement->fade) * marker->alpha;
	else
		alpha = 0.0f;
	hud_markers_halo2_inputs(&inputs, &marker->primary_color, &marker->secondary_color, alpha, marker->fill_fraction);
	hud_halo2_draw_marker_quad((real const (*)[2])points, bounds, label->bitmap_index, first_bitmap, label->shader_index,
		&inputs);
	return (real)height;
}

/* K hud_marker_draw_icons (hud_marker_icons.cpp @retail 0x24ecae): the
icons eligible for where the target is, drawn; their count for the border */
static long hud_markers_halo2_draw_icons(
	struct hud_marker_halo2 const *marker,
	struct hud_marker_placement_halo2 const *placement,
	real pointer_height)
{
	unsigned long eligible_icons = 0;
	long count = 0, submitted = 0, index;
	real center[2], center_distance;

	for (index = 0; index < marker->icon_count && index < HUD_MARKER_HALO2_ICON_CAPACITY; index++)
	{
		struct hud_marker_image_halo2 const *image = hud_markers_halo2_image(marker->icons[index].kind);

		if (image && image->bitmap_index != NONE && image->shader_index != NONE &&
			(!placement->is_at_edge || image->edge_sequence != NONE) &&
			(!placement->is_blocked || image->blocked_sequence != NONE) && image->sequence_index != NONE)
		{
			eligible_icons |= 1UL << index;
			count++;
		}
	}
	if (count == 0 || count > HUD_MARKER_HALO2_ICON_CAPACITY)
		return count;
	/* K: at the edge, half the diagonal clears the pointer at any angle;
	over a target, the icons leave room for the border's padding */
	if (placement->is_at_edge)
		center_distance = (real)(sqrt(HUD_MARKERS_HALO2_ICON_HALF_DIAGONAL_SQUARED) * placement->scale + pointer_height);
	else
		center_distance = placement->scale * HUD_MARKERS_HALO2_ICON_HALF_SIZE + pointer_height + HUD_MARKERS_HALO2_BORDER_PADDING;
	center[0] = placement->position[0] - placement->forward_i * center_distance;
	center[1] = placement->position[1] - placement->forward_j * center_distance;
	for (index = 0; index < marker->icon_count && index < HUD_MARKER_HALO2_ICON_CAPACITY; index++)
	{
		struct hud_marker_image_halo2 const *image;
		struct bitmap_tag_halo2 const *tag;
		struct bitmap_element_halo2 const *bitmap;
		struct hud_marker_draw_inputs_halo2 inputs;
		real bounds[4], pivot[2], origin[2], points[NUMBER_OF_QUAD_HALO2_CORNERS][2];
		real alpha = 1.0f;
		long sequence_index, bitmap_index, corner;
		boolean has_sprite;

		if (!(eligible_icons & (1UL << index)))
			continue;
		image = hud_markers_halo2_image(marker->icons[index].kind);
		tag = hud_markers_halo2_bitmap_tag(image->bitmap_index);
		if (!tag)
			continue;
		sequence_index = placement->is_at_edge ? image->edge_sequence :
			placement->is_blocked ? image->blocked_sequence : image->sequence_index;
		bitmap_index = hud_markers_halo2_sequence_bitmap(tag, sequence_index, bounds, &has_sprite);
		if (bitmap_index == NONE || !(bitmap = bitmaps_halo2_element(tag, bitmap_index)))
			continue;
		/* K: a sprite centers on its bounds; a whole bitmap on its
		registration point */
		if (has_sprite)
		{
			pivot[0] = (bounds[0] + bounds[1]) * 0.5f;
			pivot[1] = (bounds[2] + bounds[3]) * 0.5f;
		}
		else
		{
			pivot[0] = bitmap->width ? (real)bitmap->registration_point[0] / bitmap->width : 0.0f;
			pivot[1] = bitmap->height ? (real)bitmap->registration_point[1] / bitmap->height : 0.0f;
		}
		if (placement->fading && image->edge_sequence == NONE)
			alpha = 1.0f - placement->fade;
		/* K: two stand side by side over a target */
		if (!placement->is_at_edge && count != 1)
		{
			real side = submitted != 0 ? 0.5f : -0.5f;

			origin[0] = placement->scale * side * HUD_MARKERS_HALO2_ICON_SIZE + center[0];
			origin[1] = center[1];
		}
		else
		{
			origin[0] = center[0];
			origin[1] = center[1];
		}
		for (corner = 0; corner < NUMBER_OF_QUAD_HALO2_CORNERS; corner++)
		{
			boolean top = corner == _quad_halo2_top_left || corner == _quad_halo2_top_right;
			boolean right = corner == _quad_halo2_top_right || corner == _quad_halo2_bottom_right;
			real dy = top ? bounds[2] - pivot[1] : bounds[3] - pivot[1];
			real dx = right ? bounds[1] - pivot[0] : bounds[0] - pivot[0];

			points[corner][0] = origin[0] + (real)bitmap->width * placement->scale * dx;
			points[corner][1] = origin[1] + (real)bitmap->height * placement->scale * dy;
		}
		hud_markers_halo2_inputs(&inputs, &marker->icons[index].primary_color, &marker->icons[index].secondary_color,
			marker->alpha * alpha, 0.0f);
		/* K: the fill fraction keeps the last pointer's; the timer is the
		icon's, and K new_hud_set_colored_player picks the player */
		inputs.marker_fill_fraction = marker->fill_fraction;
		inputs.icon_timer_fraction = marker->icons[index].timer_fraction;
		inputs.player_index = marker->icons[index].player_index;
		hud_halo2_draw_marker_quad((real const (*)[2])points, bounds, image->bitmap_index, bitmap_index, image->shader_index,
			&inputs);
		submitted++;
	}
	return count;
}

/* one border piece (K hud_marker_draw_border's interface_render_textured_widget) */
static void hud_markers_halo2_border_piece(
	struct hud_marker_label_halo2 const *label,
	real const points[4][2],
	real const bounds[4],
	struct hud_marker_draw_inputs_halo2 const *inputs)
{
	hud_halo2_draw_marker_quad(points, bounds, label->border_bitmap, 0 /* K k_border_first_bitmap_index */,
		label->shader_index, inputs);
}

static void hud_markers_halo2_set_quad(
	real points[4][2],
	real x0, real y0, real x1, real y1, real x2, real y2, real x3, real y3)
{
	points[0][0] = x0; points[0][1] = y0;
	points[1][0] = x1; points[1][1] = y1;
	points[2][0] = x2; points[2][1] = y2;
	points[3][0] = x3; points[3][1] = y3;
}

/* K hud_marker_draw_border (hud_marker_border.cpp @retail 0x24f0fc): a
frame around an onscreen marker's icons with a gap for the pointer */
static void hud_markers_halo2_draw_border(
	struct hud_marker_halo2 const *marker,
	struct hud_marker_placement_halo2 const *placement,
	real pointer_height,
	long icon_count)
{
	struct hud_marker_label_halo2 const *label = hud_markers_halo2_label(marker->label_index);
	struct hud_marker_draw_inputs_halo2 inputs;
	real center[2], area[4], bounds[4], points[4][2];
	real thickness = HUD_MARKERS_HALO2_BORDER_THICKNESS, width, alpha, frame_bottom, gap_x;
	long corner;

	if (!label || !marker->has_border || label->bitmap_index == NONE || label->shader_index == NONE ||
		label->border_bitmap == NONE || placement->is_at_edge || icon_count == 0)
	{
		return;
	}
	center[0] = placement->position[0];
	center[1] = placement->position[1] - (placement->scale * HUD_MARKERS_HALO2_ICON_HALF_SIZE + pointer_height +
		HUD_MARKERS_HALO2_BORDER_PADDING);
	width = icon_count > 1 ? HUD_MARKERS_HALO2_ICON_SIZE : HUD_MARKERS_HALO2_ICON_HALF_SIZE;
	/* x0, x1, y0, y1 */
	area[0] = center[0] - (placement->scale * width + HUD_MARKERS_HALO2_BORDER_PADDING);
	area[1] = center[0] + (placement->scale * width + HUD_MARKERS_HALO2_BORDER_PADDING);
	area[2] = center[1] - (placement->scale * HUD_MARKERS_HALO2_ICON_HALF_SIZE + HUD_MARKERS_HALO2_BORDER_PADDING);
	area[3] = center[1] + (placement->scale * HUD_MARKERS_HALO2_ICON_HALF_SIZE + HUD_MARKERS_HALO2_BORDER_PADDING);
	if (marker->never_fades)
		alpha = marker->alpha;
	else
		alpha = (1.0f - placement->fade) * marker->alpha;
	hud_markers_halo2_inputs(&inputs, &marker->primary_color, &marker->secondary_color, alpha, marker->fill_fraction);
	/* K: the bitmap's top half gives the four corners */
	bounds[0] = 0.0f;
	bounds[1] = 1.0f;
	bounds[2] = 0.0f;
	bounds[3] = 0.5f;
	for (corner = 0; corner < 4; corner++)
	{
		boolean upper = corner < _quad_halo2_bottom_right;
		boolean right_side = corner == _quad_halo2_top_right || corner == _quad_halo2_bottom_right;
		real x = right_side ? area[1] : area[0];
		real y = upper ? area[2] : area[3];
		real outer_x = x + (right_side ? thickness : -thickness);
		real outer_y = y + (upper ? -thickness : thickness);

		hud_markers_halo2_set_quad(points, outer_x, outer_y, x, outer_y, x, y, outer_x, y);
		hud_markers_halo2_border_piece(label, (real const (*)[2])points, bounds, &inputs);
	}
	/* the bottom half gives the edges: top, right, left */
	bounds[2] = 0.5f;
	bounds[3] = 1.0f;
	hud_markers_halo2_set_quad(points, area[0], area[2] - thickness, area[1], area[2] - thickness, area[1], area[2], area[0],
		area[2]);
	hud_markers_halo2_border_piece(label, (real const (*)[2])points, bounds, &inputs);
	hud_markers_halo2_set_quad(points, area[1], area[2], area[1] + thickness, area[2], area[1] + thickness, area[3], area[1],
		area[3]);
	hud_markers_halo2_border_piece(label, (real const (*)[2])points, bounds, &inputs);
	hud_markers_halo2_set_quad(points, area[0], area[2], area[0] - thickness, area[2], area[0] - thickness, area[3], area[0],
		area[3]);
	hud_markers_halo2_border_piece(label, (real const (*)[2])points, bounds, &inputs);
	/* K: the bottom edge leaves a gap one scaled icon wide, less a pixel on
	the left */
	frame_bottom = area[3] + thickness;
	gap_x = center[0] - placement->scale * HUD_MARKERS_HALO2_ICON_HALF_SIZE + 1.0f;
	hud_markers_halo2_set_quad(points, area[0], frame_bottom, gap_x, frame_bottom, gap_x, area[3], area[0], area[3]);
	hud_markers_halo2_border_piece(label, (real const (*)[2])points, bounds, &inputs);
	gap_x = placement->scale * HUD_MARKERS_HALO2_ICON_HALF_SIZE + center[0];
	hud_markers_halo2_set_quad(points, area[1], frame_bottom, gap_x, frame_bottom, gap_x, area[3], area[1], area[3]);
	hud_markers_halo2_border_piece(label, (real const (*)[2])points, bounds, &inputs);
}

/* K hud_marker_has_occlusion_variant (hud_marker_occlusion_check.cpp
@retail 0x24e554): an icon whose blocked sequence differs */
static boolean hud_markers_halo2_has_occlusion_variant(
	struct hud_marker_halo2 const *marker)
{
	long index;

	for (index = 0; index < marker->icon_count && index < HUD_MARKER_HALO2_ICON_CAPACITY; index++)
	{
		struct hud_marker_image_halo2 const *image = hud_markers_halo2_image(marker->icons[index].kind);

		if (image && image->blocked_sequence != image->sequence_index)
			return TRUE;
	}
	return FALSE;
}

/* K marker_viewer_root (hud_marker_projection.cpp): the viewer's unit's
root object, NONE without one */
static long hud_markers_halo2_viewer_root(
	void)
{
	long player_index = hud_markers_halo2_local_player();
	struct player_halo2 const *player = player_index != NONE ? player_halo2_get(player_index) : NULL;

	long root;

	if (!player || player->unit_index == NONE)
		return NONE;
	/* K object_get_root: up the parents to the top */
	for (root = player->unit_index; object_halo2_get(root)->parent_index != NONE; root = object_halo2_get(root)->parent_index)
		;
	return root;
}

static void hud_markers_halo2_cross(
	real const *a,
	real const *b,
	real *out)
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static void hud_markers_halo2_normalize(
	real *v)
{
	real length = (real)sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 0.0f)
	{
		v[0] /= length;
		v[1] /= length;
		v[2] /= length;
	}
}

/* the camera's frame (right, up, backward), as rasterizer_halo2_view_begin
builds it (K view_compute_projection_matrices @retail 0x2fd90), and the
point in it */
static void hud_markers_halo2_camera_space(
	struct rasterizer_halo2_camera const *camera,
	real_point3d const *point,
	real *out)
{
	real right[3], up[3], backward[3], delta[3];

	hud_markers_halo2_cross(camera->forward, camera->up, right);
	hud_markers_halo2_cross(right, camera->forward, up);
	backward[0] = -camera->forward[0];
	backward[1] = -camera->forward[1];
	backward[2] = -camera->forward[2];
	hud_markers_halo2_normalize(right);
	hud_markers_halo2_normalize(up);
	hud_markers_halo2_normalize(backward);
	delta[0] = point->x - camera->position[0];
	delta[1] = point->y - camera->position[1];
	delta[2] = point->z - camera->position[2];
	out[0] = right[0] * delta[0] + right[1] * delta[1] + right[2] * delta[2];
	out[1] = up[0] * delta[0] + up[1] * delta[1] + up[2] * delta[2];
	out[2] = backward[0] * delta[0] + backward[1] * delta[1] + backward[2] * delta[2];
}

/* K render_project_point_to_screen (render_light_setup.cpp @retail
0x30710): a camera-space point to the view's pixels, TRUE inside it; a
point on or behind the eye gives (0, 0) and FALSE. The projection terms
are rasterizer_halo2_view_begin's (the view's field of view across its
width, no offset) */
static boolean hud_markers_halo2_project(
	struct rasterizer_halo2_camera const *camera,
	real width,
	real height,
	real const *point,
	real *out)
{
	real vertical_tangent = (real)tan(camera->horizontal_field_of_view * 0.5f) * (3.0f / 4.0f);
	real scale_y = vertical_tangent > 0.0f ? 1.0f / vertical_tangent : 1.0f;
	real scale_x = scale_y * height / width;
	boolean result = FALSE;

	if (point[2] < 0.0f)
	{
		real inverse_depth = -1.0f / point[2];

		out[0] = scale_x * point[0] * inverse_depth;
		out[1] = 0.0f - scale_y * point[1] * inverse_depth;
		if (out[0] >= -1.0f && out[0] <= 1.0f && out[1] >= -1.0f && out[1] <= 1.0f)
			result = TRUE;
		out[0] = (out[0] + 1.0f) * 0.5f * width;
		out[1] = (out[1] + 1.0f) * 0.5f * height;
	}
	else
	{
		out[0] = 0.0f;
		out[1] = 0.0f;
	}
	return result;
}

static void hud_markers_halo2_log_marker(
	struct hud_marker_halo2 const *marker,
	struct hud_marker_placement_halo2 const *placement)
{
	char icons[160];
	size_t used = 0;
	long index;

	icons[0] = 0;
	for (index = 0; index < marker->icon_count && index < HUD_MARKER_HALO2_ICON_CAPACITY; index++)
	{
		struct hud_marker_icon_halo2 const *icon = &marker->icons[index];

		used += (size_t)snprintf(icons + used, sizeof(icons) - used, " [kind %ld color %.2f %.2f %.2f timer %.3f player %ld]",
			icon->kind, icon->primary_color.red, icon->primary_color.green, icon->primary_color.blue, icon->timer_fraction,
			icon->player_index == NONE ? -1L : (icon->player_index & 0xFFFF));
		if (used >= sizeof(icons))
			break;
	}
	platform_log("halo2 hud marker: at %.2f %.2f %.2f, height %.2f lift %.2f, color %.2f %.2f %.2f / %.2f %.2f %.2f, "
		"alpha %.3f fill %.3f, never fades %d, border %d, icons %ld%s", marker->position.x, marker->position.y,
		marker->position.z, marker->base_height, marker->maximum_lift, marker->primary_color.red,
		marker->primary_color.green, marker->primary_color.blue, marker->secondary_color.red,
		marker->secondary_color.green, marker->secondary_color.blue, marker->alpha, marker->fill_fraction,
		marker->never_fades ? 1 : 0, marker->has_border ? 1 : 0, marker->icon_count, icons);
	if (placement)
	{
		platform_log("halo2 hud marker: on the screen at %.1f %.1f, %s%s, scale %.3f, distance %.2f",
			placement->position[0], placement->position[1], placement->is_at_edge ? "at the edge" : "in view",
			placement->is_blocked ? ", blocked" : "", placement->scale, placement->camera_distance);
	}
}

/* ---------- public code */

long hud_markers_halo2_local_user(
	void)
{
	return 0;
}

void hud_markers_halo2_local_color(
	real_rgb_color *color)
{
	*color = hud_markers_halo2_style_colors[hud_markers_halo2_is_alternate_style() ?
		_hud_marker_style_halo2_alternate : _hud_marker_style_halo2_default];
}

/* K player_marker_build (player_hud_markers.cpp @retail 0x162550): a
player's marker at the unit's head (its first node without a head
marker), or at the place of death while the death marker lasts */
boolean hud_markers_halo2_build_player(
	long player_index,
	struct hud_marker_halo2 *marker)
{
	struct player_halo2 const *player = player_halo2_get(player_index);
	struct game_engine_halo2_player_state const *info = game_engine_halo2_player_marker_state(player_index);
	boolean result = TRUE;

	if (!player || !info)
		return FALSE;
	/* K: one icon, shifted up a line of text (ours: K's default height) */
	marker->base_height = HUD_MARKERS_HALO2_HEAD_LIFT;
	marker->never_fades = FALSE;
	marker->has_border = FALSE;
	marker->label_index = HUD_MARKER_HALO2_LABEL_INDEX;
	marker->maximum_lift = 0.0f;
	marker->screen_height_offset = (real)HUD_MARKERS_HALO2_DEFAULT_FONT_HEIGHT;
	marker->ignored_object_index = player->unit_index;
	marker->alpha = 1.0f;
	marker->fill_fraction = 1.0f;
	marker->icon_count = 1;
	marker->icons[0].kind = _hud_marker_icon_halo2_player;
	marker->icons[0].primary_color = hud_marker_halo2_black;
	marker->icons[0].secondary_color = hud_marker_halo2_black;
	marker->icons[0].timer_fraction = 0.0f;
	marker->icons[0].player_index = player_index;
	if (player->unit_index != NONE)
	{
		struct object_marker_halo2 head;

		marker->never_fades = info->marker_activity != _hud_marker_activity_halo2_none;
		object_halo2_find_markers(player->unit_index, string_id_halo2_resolve(_halo2_marker_head), &head, 1);
		marker->position = head.matrix.position;
		/* K: the viewer's model picks the HUD style */
		hud_markers_halo2_local_color(&marker->primary_color);
		/* K: speech overrides the border's color (ours: no voice chat) */
		switch (info->marker_activity)
		{
		case _hud_marker_activity_halo2_none:
			hud_markers_halo2_local_color(&marker->secondary_color);
			break;
		case _hud_marker_activity_halo2_firing:
			marker->has_border = TRUE;
			marker->secondary_color = hud_marker_halo2_yellow;
			break;
		case _hud_marker_activity_halo2_white:
			marker->has_border = TRUE;
			marker->secondary_color = hud_marker_halo2_white;
			break;
		case _hud_marker_activity_halo2_lean_right:
			marker->has_border = TRUE;
			marker->secondary_color = hud_marker_halo2_blue;
			break;
		case _hud_marker_activity_halo2_lean_left:
			marker->has_border = TRUE;
			marker->secondary_color = hud_marker_halo2_gray;
			break;
		case _hud_marker_activity_halo2_damaged:
		default:
			marker->has_border = TRUE;
			marker->secondary_color = hud_marker_halo2_red;
			break;
		}
	}
	else if (info->has_death_marker && info->death_marker_duration_ticks)
	{
		/* K: the red fill shows how much of the respawn delay has gone */
		marker->position = info->death_position;
		marker->primary_color = hud_marker_halo2_red;
		marker->secondary_color = hud_marker_halo2_red;
		marker->fill_fraction = 1.0f - (real)info->death_marker_remaining_ticks / (real)info->death_marker_duration_ticks;
		marker->icons[0].kind = _hud_marker_icon_halo2_death;
		marker->icons[0].primary_color = hud_marker_halo2_red;
		marker->icons[0].secondary_color = hud_marker_halo2_red;
	}
	else
	{
		result = FALSE;
	}
	return result;
}

/* K hud_marker_draw (hud_marker_projection.cpp @retail 0x24e59f): the
lifted point projected into the view, or moved to the ellipse around the
view's center when it's outside; then the pointer, the icons and the
border. Headless (no view), the marker is only counted and logged */
void hud_markers_halo2_draw(
	struct hud_marker_halo2 const *marker)
{
	struct rasterizer_halo2_camera const *camera;
	struct hud_marker_placement_halo2 placement;
	real width, height, safe_area[4];
	real_point3d point;
	real distance, lift, marker_height, camera_point[3], offset[2], normalized[2];
	real half_width, half_height, half_extent_product, ellipse_x, ellipse_y, far_fraction, pointer_height;
	boolean projected_inside_view;
	long count;

	hud_markers_halo2.frame_count++;
	if (!hud_halo2_marker_view(&camera, &width, &height, safe_area))
	{
		if (hud_markers_halo2.log)
			hud_markers_halo2_log_marker(marker, NULL);
		return;
	}
	/* the point in the world, lifted above the target */
	point.x = marker->position.x - camera->position[0];
	point.y = marker->position.y - camera->position[1];
	point.z = marker->position.z - camera->position[2];
	distance = (real)sqrt(point.x * point.x + point.y * point.y + point.z * point.z);
	lift = marker->maximum_lift;
	if (lift > distance * HUD_MARKERS_HALO2_MAXIMUM_LIFT_FRACTION)
		lift = distance * HUD_MARKERS_HALO2_MAXIMUM_LIFT_FRACTION;
	marker_height = marker->base_height + lift;
	point = marker->position;
	point.z += marker_height;

	memset(&placement, 0, sizeof(placement));
	placement.camera_distance = distance;
	/* the point on the screen, as an offset from the view's center in
	halves of its size (the camera-space direction, normalized) */
	hud_markers_halo2_camera_space(camera, &point, camera_point);
	hud_markers_halo2_normalize(camera_point);
	projected_inside_view = hud_markers_halo2_project(camera, width, height, camera_point, offset);
	if (projected_inside_view)
	{
		normalized[0] = (offset[0] - width * 0.5f) / (width * 0.5f);
		normalized[1] = (offset[1] - height * 0.5f) / (height * 0.5f);
	}
	else
	{
		/* K: outside the view, the camera axes give the direction */
		normalized[0] = camera_point[0];
		normalized[1] = 0.0f - camera_point[1];
	}
	/* K: the edge's ellipse from the safe area's radii, the test multiplied
	through by both */
	half_width = (safe_area[2] - safe_area[0]) * 0.5f;
	half_height = (safe_area[3] - safe_area[1]) * 0.5f;
	half_extent_product = half_height * half_width;
	ellipse_x = half_height * normalized[0];
	ellipse_y = half_width * normalized[1];
	if (!projected_inside_view ||
		half_extent_product * half_extent_product <= ellipse_y * ellipse_y + ellipse_x * ellipse_x)
	{
		real scale = (real)sqrt((double)(half_extent_product * half_extent_product) /
			(ellipse_y * ellipse_y + ellipse_x * ellipse_x));
		real length;

		placement.extra_width_fraction = 1.0f;
		placement.is_at_edge = TRUE;
		offset[0] = scale * normalized[0];
		offset[1] = scale * normalized[1];
		length = (real)sqrt(offset[0] * offset[0] + offset[1] * offset[1]);
		placement.forward_i = length > 0.0f ? offset[0] / length : 0.0f;
		placement.forward_j = length > 0.0f ? offset[1] / length : 0.0f;
	}
	else
	{
		placement.forward_i = 0.0f;
		placement.forward_j = 1.0f;
		offset[0] = width * 0.5f * normalized[0];
		offset[1] = height * 0.5f * normalized[1];
		if (hud_markers_halo2_has_occlusion_variant(marker))
		{
			/* K k_collision_sight_line_mask (collision_flags.h); (ours) the
			trace tests the level, not yet objects */
			unsigned long flags = COLLISION_HALO2_LEVEL_GEOMETRY_MASK | COLLISION_HALO2_WITH_OBJECTS_FLAG |
				COLLISION_HALO2_SCENERY_FLAG | COLLISION_HALO2_MACHINE_FLAG | COLLISION_HALO2_SKIP_SHOT_PASS_THROUGH_FLAG |
				COLLISION_HALO2_SKIP_TWO_SIDED_FLAG | COLLISION_HALO2_ANY_HIT_FLAG;
			struct collision_halo2_result collision;
			real_point3d eye;
			real_vector3d vector;

			eye.x = camera->position[0];
			eye.y = camera->position[1];
			eye.z = camera->position[2];
			vector.i = point.x - eye.x;
			vector.j = point.y - eye.y;
			vector.k = point.z - eye.z;
			memset(&collision, 0, sizeof(collision));
			if (collision_halo2_trace_line(flags, &eye, &vector, hud_markers_halo2_viewer_root(), &collision))
				placement.is_blocked = TRUE;
		}
	}
	/* the point in the view's pixels, and the size there */
	placement.position[0] = offset[0] + width * 0.5f;
	placement.position[1] = offset[1] + height * 0.5f;
	far_fraction = placement.camera_distance * HUD_MARKERS_HALO2_SCALE_PER_WORLD_UNIT;
	far_fraction = far_fraction < 0.0f ? 0.0f : far_fraction > 1.0f ? 1.0f : far_fraction;
	placement.scale = (real)floor((1.0f - far_fraction) * HUD_MARKERS_HALO2_NEAR_PIXELS +
		far_fraction * HUD_MARKERS_HALO2_FAR_PIXELS + 0.5f) * HUD_MARKERS_HALO2_SCALE_PER_PIXEL;
	placement.position[1] -= marker->screen_height_offset;
	if (hud_markers_halo2.log)
		hud_markers_halo2_log_marker(marker, &placement);
	/* the pointer's height sets where the icons and their border go */
	pointer_height = hud_markers_halo2_draw_pointer(marker, &placement);
	count = hud_markers_halo2_draw_icons(marker, &placement, pointer_height);
	hud_markers_halo2_draw_border(marker, &placement, pointer_height, count);
}

void hud_markers_halo2_begin_frame(
	boolean log)
{
	hud_markers_halo2.frame_count = 0;
	hud_markers_halo2.log = log || main_halo2_debug_marker_log_active() || main_halo2_debug_marker_log_frame();
}

long hud_markers_halo2_frame_count(
	void)
{
	return hud_markers_halo2.frame_count;
}

#endif
