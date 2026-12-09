/*
MENU_PICTURES.C

The pictures of the Chupathingy menus' screens drawn on the overlay
(menu_screens.c and the screens in its table): a bitmap of the game's by its
tag's name, ui.map's (the alert box, the list items, the Halo logo) or the
menus' own (menu_tags.c's, from port/assets/menus: the titles, the redraws),
drawn as the overlay's art (ui_overlay_art). The menus' own are drawn from
their PNGs, so they are as sharp as the window; ui.map's at their own size.

A picture is decoded the first time it is drawn and kept by the overlay
under a key of its own; a map loaded (other tags) or the titles' font
changed lets them all go.
*/

#include "halo_console_features.h"
#include "halo_port_features.h"

#ifdef HALO_GUIDE

#include "cseries.h"
#include "bitmaps/bitmap_group.h"
#include "cache/texture_cache.h"
#include "tag_files/tag_groups.h"
#include "../src/ui_overlay.h"
#include "halo_menu_screens.h"

int hud_hires_title_font_cyborg(void);

enum
{
	MAXIMUM_PICTURES = 192,
};

static struct
{
	short count;
	/* (the titles' font when they were decoded) */
	int cyborg;
	struct
	{
		long tag;
		short index;
		/* (another map's bitmap at the same tag index: they all go) */
		void const *bitmap;
	} pictures[MAXIMUM_PICTURES];
} menu_pictures;

static struct bitmap_data *picture_bitmap(
	char const *name,
	short index)
{
	long tag = tag_loaded(BITMAP_GROUP_TAG, name);
	struct bitmap_group *group;

	if (tag == NONE || index < 0)
		return NULL;
	group = bitmap_group_get(tag);
	if (!group || index >= group->bitmaps.count)
		return NULL;
	return TAG_BLOCK_GET_ELEMENT(&group->bitmaps, index, struct bitmap_data);
}

static void forget(
	void)
{
	menu_pictures.count = 0;
	ui_overlay_art_forget();
}

/* the overlay's key for the picture (0: none left) */
static int picture_key(
	long tag,
	short index,
	void const *bitmap)
{
	short picture;
	int cyborg = hud_hires_title_font_cyborg();

	if (cyborg != menu_pictures.cyborg)
	{
		menu_pictures.cyborg = cyborg;
		forget();
	}
	for (picture = 0; picture < menu_pictures.count; picture++)
	{
		if (menu_pictures.pictures[picture].tag == tag && menu_pictures.pictures[picture].index == index)
		{
			if (menu_pictures.pictures[picture].bitmap == bitmap)
				return picture + 1;
			forget();
			break;
		}
	}
	if (menu_pictures.count >= MAXIMUM_PICTURES)
		forget();
	picture = menu_pictures.count++;
	menu_pictures.pictures[picture].tag = tag;
	menu_pictures.pictures[picture].index = index;
	menu_pictures.pictures[picture].bitmap = bitmap;
	return picture + 1;
}

boolean menu_picture_part(
	char const *name,
	short index,
	float u0,
	float v0,
	float u1,
	float v1,
	float x,
	float y,
	float width,
	float height,
	unsigned int color)
{
	struct bitmap_data *bitmap = picture_bitmap(name, index);
	void *texture;
	int key;

	if (!bitmap)
		return FALSE;
	key = picture_key(tag_loaded(BITMAP_GROUP_TAG, name), index, bitmap);
	/* (known to the overlay: no texture needed) */
	texture = ui_overlay_art_known(key) ? NULL : _texture_cache_bitmap_get_hardware_format(bitmap, FALSE, TRUE);
	if (!ui_overlay_art_known(key) && !texture)
		return FALSE;
	if (width <= 0.0f)
		width = (float)bitmap->width * (u1 - u0);
	if (height <= 0.0f)
		height = (float)bitmap->height * (v1 - v0);
	return ui_overlay_art_texture(key, texture, u0, v0, u1, v1, x, y, width, height, color) != 0;
}

boolean menu_picture(
	char const *name,
	short index,
	float x,
	float y,
	float width,
	float height,
	unsigned int color)
{
	return menu_picture_part(name, index, 0.0f, 0.0f, 1.0f, 1.0f, x, y, width, height, color);
}

boolean menu_picture_size(
	char const *name,
	short index,
	short *width,
	short *height)
{
	struct bitmap_data *bitmap = picture_bitmap(name, index);

	if (!bitmap)
		return FALSE;
	*width = bitmap->width;
	*height = bitmap->height;
	return TRUE;
}

#endif
