"""Halo 2's menus, HUD and text (port/common/halo2/ui; the definitions in
port/common/halo2/definitions: ui_, hud_ and text_definitions_halo2.h).

The records: the definitions and the window reader are compiled as
tools/test_halo2_definitions.py compiles them (its stand-ins and its
harness's window), with a harness of the UI groups. Compiling checks every
record's Xbox size and offsets (the headers' checks). With HALO_H2_XBOX_MAPS
(the Xbox's Halo 2 maps), each of the twelve multiplayer maps and
mainmenu.map is loaded into the window, and every tag of these groups is
read through tag_get with the new records:
- the globals tag's interface tags (the HUD globals in slot 6, a shared
  globals tag for the map's kind) and its string tables (one a language);
- every screen (wgit), list skin (skin), interface globals (wigl), shared
  globals (wgtz), HUD layout (nhdt), HUD globals (hudg) and string list
  (unic);
- each tag is at least its record's size; every block in them lies wholly in
  the map's tag memory; every reference names no tag or one of its group;
- known fields: a shared globals tag's screens are screens, a pane's lists
  name skins the interface globals have, a text's font is a slot of the
  font table, a HUD widget's anchor and inputs are Kirk's, a string list's
  ranges lie in its language's table.
Skipped without the folder. Nothing is written to the map files."""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_definitions as definitions  # noqa: E402

ROOT = definitions.ROOT
MAPS = definitions.MAPS + ["mainmenu"]

# (the window and tag_get of test_halo2_definitions's harness, before its checks)
PRELUDE = definitions.HARNESS.split("/* which object type each group is")[0]

HARNESS = PRELUDE + r"""
static long counts[16];
enum { _screens, _skins, _ui_globals, _shared_globals, _layouts, _hud_globals, _string_lists, _panes, _widgets,
	_interface_tags, _string_tables, _count_kinds };
static char const *count_names[_count_kinds] = { "screens", "skins", "ui_globals", "shared_globals", "layouts",
	"hud_globals", "string_lists", "panes", "widgets", "interface_tags", "string_tables" };
static long skin_count = NONE;

#define GET(block, index, type) TAG_BLOCK_HALO2_GET((block), (index), type)

static void check_size(long tag_index, long size)
{
	CHECK("the tag holds its record", tag_size(tag_index) >= size);
}

static void check_string_tables(void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct string_table_halo2 const *tables =
		(struct string_table_halo2 const *)((char const *)globals + STRING_TABLES_HALO2_GLOBALS_OFFSET);
	long language;

	for (language = 0; language < NUMBER_OF_LANGUAGES_HALO2; language++)
	{
		struct string_table_halo2 const *table = &tables[language];

		counts[_string_tables]++;
		CHECK("a table's pointers are the game's (zero in the map)", !table->references && !table->data && !table->loaded);
		CHECK("a table's counts", table->count >= 0 && table->data_size >= 0);
		CHECK("a table's offsets lie in the file", table->references_offset >= 0 && table->data_offset >= table->references_offset);
	}
	CHECK("English has strings", tables[_language_halo2_english].count > 0);
}

static void check_string_list(long tag_index)
{
	struct unicode_string_list_halo2 *list = tag_get(UNICODE_STRING_LIST_HALO2_GROUP_TAG, tag_index);
	struct globals_halo2 *globals = globals_halo2_get();
	struct string_table_halo2 const *tables =
		(struct string_table_halo2 const *)((char const *)globals + STRING_TABLES_HALO2_GLOBALS_OFFSET);
	long language;

	counts[_string_lists]++;
	check_size(tag_index, sizeof(*list));
	for (language = 0; language < NUMBER_OF_LANGUAGES_HALO2; language++)
	{
		CHECK("a list's range lies in its language's table", list->languages[language].first >= 0 &&
			list->languages[language].count >= 0 &&
			list->languages[language].first + list->languages[language].count <= tables[language].count);
	}
}

static void check_ui_globals(long tag_index)
{
	struct ui_globals_definition_halo2 *ui = tag_get(UI_GLOBALS_HALO2_GROUP_TAG, tag_index);
	long k, j;

	counts[_ui_globals]++;
	check_size(tag_index, sizeof(*ui));
	BLOCK("dialog groups", &ui->dialog_groups, sizeof(struct dialog_group_halo2));
	for (k = 0; k < ui->dialog_groups.count; k++)
	{
		struct dialog_group_halo2 *group = GET(&ui->dialog_groups, k, struct dialog_group_halo2);

		check_reference("a dialog group's strings", &group->string_list);
		BLOCK("dialogs", &group->dialogs, sizeof(struct dialog_entry_halo2));
	}
	for (k = 0; k < UI_SOUND_COUNT_HALO2; k++)
		check_reference("an interface sound", &ui->sounds[k]);
	check_reference("the cursor", &ui->cursor_bitmap);
	check_reference("the shared strings", &ui->string_list);
	CHECK("the shared strings are a string list", ui->string_list.group_tag == UNICODE_STRING_LIST_HALO2_GROUP_TAG);
	BLOCK("animations", &ui->animations, sizeof(struct widget_animation_definition_halo2));
	for (k = 0; k < ui->animations.count; k++)
	{
		struct widget_animation_definition_halo2 *animation = GET(&ui->animations, k, struct widget_animation_definition_halo2);

		BLOCK("opening keys", &animation->opening.keyframes, sizeof(struct widget_animation_key_halo2));
		BLOCK("replacing keys", &animation->replacing.keyframes, sizeof(struct widget_animation_key_halo2));
		BLOCK("idle keys", &animation->idle_keyframes, sizeof(struct widget_animation_key_halo2));
	}
	BLOCK("widget sets", &ui->widget_sets, sizeof(struct widget_set_halo2));
	for (k = 0; k < ui->widget_sets.count; k++)
	{
		struct widget_set_halo2 *set = GET(&ui->widget_sets, k, struct widget_set_halo2);

		BLOCK("a set's models", &set->models, sizeof(struct model_block_halo2));
		BLOCK("a set's bitmaps", &set->bitmaps, sizeof(struct bitmap_block_halo2));
	}
	BLOCK("skins", &ui->skins, sizeof(struct tag_reference_halo2));
	skin_count = ui->skins.count;
	for (k = 0; k < ui->skins.count; k++)
	{
		struct tag_reference_halo2 *skin = GET(&ui->skins, k, struct tag_reference_halo2);

		check_reference("a skin", skin);
		CHECK("a skin is a list skin", skin->index == NONE || cache_files_halo2_tag_is_group(skin->index, LIST_SKIN_HALO2_GROUP_TAG));
	}
	BLOCK("ranges", &ui->ranges, sizeof(struct ui_globals_range_halo2));
	for (k = 0; k < UI_SCREEN_TITLE_SET_COUNT_HALO2; k++)
		CHECK("a title font is a slot of the font table", ui->title_fonts[k] >= 0 && ui->title_fonts[k] < FONT_TABLE_HALO2_SLOT_COUNT);
	for (k = 0; k < UI_SCREEN_TITLE_SET_COUNT_HALO2; k++)
	{
		struct ui_title_bounds_halo2 const *bounds = &ui->title_bounds[k];

		CHECK("a title's bounds", bounds->title.top >= bounds->title.bottom && bounds->title.right >= bounds->title.left);
		(void)j;
	}
	check_reference("the menu music", &ui->main_menu_music);
}

static void check_texts(struct tag_block_halo2 const *texts)
{
	long k;

	BLOCK("texts", texts, sizeof(struct text_block_halo2));
	for (k = 0; k < texts->count; k++)
	{
		struct text_block_halo2 *text = GET(texts, k, struct text_block_halo2);

		counts[_widgets]++;
		CHECK("a text's font is a slot of the font table", text->font >= 0 && text->font < FONT_TABLE_HALO2_SLOT_COUNT);
		CHECK("a text's color is a fraction", text->color[0] >= 0.0f && text->color[0] <= 1.0f);
	}
}

static void check_bitmaps(struct tag_block_halo2 const *bitmaps)
{
	long k;

	BLOCK("bitmaps", bitmaps, sizeof(struct bitmap_block_halo2));
	for (k = 0; k < bitmaps->count; k++)
	{
		struct bitmap_block_halo2 *bitmap = GET(bitmaps, k, struct bitmap_block_halo2);

		counts[_widgets]++;
		check_reference("a bitmap", &bitmap->bitmap);
		CHECK("a bitmap's tag is a bitmap", bitmap->bitmap.index == NONE || bitmap->bitmap.group_tag == 'bitm');
	}
}

static void check_emblems_and_grids(struct tag_block_halo2 const *emblems, struct tag_block_halo2 const *grids)
{
	long k;

	BLOCK("emblems", emblems, sizeof(struct emblem_block_halo2));
	for (k = 0; k < emblems->count; k++)
	{
		struct emblem_block_halo2 *emblem = GET(emblems, k, struct emblem_block_halo2);

		counts[_widgets]++;
		check_reference("an emblem's bitmap", &emblem->bitmap);
		check_reference("an emblem's shader", &emblem->shader);
	}
	BLOCK("grids", grids, sizeof(struct widget_grid_block_halo2));
	for (k = 0; k < grids->count; k++)
	{
		struct widget_grid_block_halo2 *grid = GET(grids, k, struct widget_grid_block_halo2);

		counts[_widgets]++;
		check_reference("a grid's group", &grid->group);
	}
}

static void check_screen(long tag_index)
{
	struct screen_definition_halo2 *screen = tag_get(SCREEN_DEFINITION_HALO2_GROUP_TAG, tag_index);
	long k, j;

	counts[_screens]++;
	check_size(tag_index, sizeof(*screen));
	check_reference("a screen's strings", &screen->string_list);
	BLOCK("panes", &screen->panes, sizeof(struct screen_pane_halo2));
	for (k = 0; k < screen->panes.count; k++)
	{
		struct screen_pane_halo2 *pane = GET(&screen->panes, k, struct screen_pane_halo2);

		counts[_panes]++;
		BLOCK("buttons", &pane->buttons, sizeof(struct button_block_halo2));
		for (j = 0; j < pane->buttons.count; j++)
		{
			struct button_block_halo2 *button = GET(&pane->buttons, j, struct button_block_halo2);

			counts[_widgets]++;
			check_reference("a button's bitmap", &button->bitmap);
			CHECK("a button's font is a slot of the font table", button->font >= 0 && button->font < FONT_TABLE_HALO2_SLOT_COUNT);
		}
		BLOCK("lists", &pane->lists, sizeof(struct list_definition_halo2));
		for (j = 0; j < pane->lists.count; j++)
		{
			struct list_definition_halo2 *list = GET(&pane->lists, j, struct list_definition_halo2);

			counts[_widgets]++;
			CHECK("a list's skin is one the interface globals have", list->skin_index >= 0 &&
				(skin_count == NONE || list->skin_index < skin_count));
			CHECK("a list's rows", list->item_count >= 0);
		}
		check_texts(&pane->texts);
		check_bitmaps(&pane->bitmaps);
		BLOCK("models", &pane->models, sizeof(struct model_block_halo2));
		for (j = 0; j < pane->models.count; j++)
		{
			struct model_block_halo2 *model = GET(&pane->models, j, struct model_block_halo2);

			counts[_widgets]++;
			BLOCK("a model's objects", &model->objects, UI_MODEL_NAME_CAPACITY_HALO2);
			BLOCK("a model's lights", &model->lights, UI_MODEL_NAME_CAPACITY_HALO2);
		}
		check_emblems_and_grids(&pane->emblems, &pane->widget_grids);
	}
	BLOCK("value blocks", &screen->value_blocks, sizeof(struct screen_value_block_halo2));
	for (k = 0; k < screen->value_blocks.count; k++)
		BLOCK("values", &GET(&screen->value_blocks, k, struct screen_value_block_halo2)->values, sizeof(long));
	BLOCK("a screen's textures", &screen->bitmaps, sizeof(struct tag_reference_halo2));
	for (k = 0; k < screen->bitmaps.count; k++)
		check_reference("a screen's texture", GET(&screen->bitmaps, k, struct tag_reference_halo2));
}

static void check_skin(long tag_index)
{
	struct list_skin_halo2 *skin = tag_get(LIST_SKIN_HALO2_GROUP_TAG, tag_index);
	long k;

	counts[_skins]++;
	check_size(tag_index, sizeof(*skin));
	check_reference("a skin's arrows", &skin->arrows);
	BLOCK("row animations", &skin->item_animations, sizeof(struct list_item_animation_halo2));
	for (k = 0; k < skin->item_animations.count; k++)
		BLOCK("row keys", &GET(&skin->item_animations, k, struct list_item_animation_halo2)->keyframes,
			sizeof(struct widget_animation_key_halo2));
	check_texts(&skin->texts);
	check_bitmaps(&skin->bitmaps);
	check_emblems_and_grids(&skin->emblems, &skin->widget_grids);
}

static void check_shared_globals(long tag_index)
{
	struct ui_shared_globals_halo2 *shared = tag_get(UI_SHARED_GLOBALS_HALO2_GROUP_TAG, tag_index);
	long k;

	counts[_shared_globals]++;
	check_size(tag_index, sizeof(*shared));
	check_reference("the interface globals", &shared->ui_definition);
	CHECK("the interface globals are wigl", shared->ui_definition.index != NONE &&
		cache_files_halo2_tag_is_group(shared->ui_definition.index, UI_GLOBALS_HALO2_GROUP_TAG));
	BLOCK("screens", &shared->screens, sizeof(struct tag_reference_halo2));
	CHECK("screens", shared->screens.count > 0);
	for (k = 0; k < shared->screens.count; k++)
	{
		struct tag_reference_halo2 *screen = GET(&shared->screens, k, struct tag_reference_halo2);

		check_reference("a screen", screen);
		CHECK("a screen is a wgit", screen->index != NONE &&
			cache_files_halo2_tag_is_group(screen->index, SCREEN_DEFINITION_HALO2_GROUP_TAG));
	}
	check_reference("the variant settings", &shared->game_variant_settings);
	check_reference("the variant strings", &shared->game_variant_strings);
}

static void check_hud_widget(struct hud_widget_halo2 const *widget)
{
	long k;

	counts[_widgets]++;
	for (k = 0; k < HUD_WIDGET_INPUT_COUNT_HALO2; k++)
		CHECK("a widget's input is Kirk's", widget->input_selectors[k] < 68);
	CHECK("a widget's anchor", widget->anchor <= _hud_anchor_halo2_center || widget->anchor < 16);
}

static void check_transforms(struct tag_block_halo2 const *transforms)
{
	long k;

	BLOCK("transforms", transforms, sizeof(struct hud_widget_transform_halo2));
	for (k = 0; k < transforms->count; k++)
	{
		struct hud_widget_transform_halo2 *transform = GET(transforms, k, struct hud_widget_transform_halo2);

		BLOCK("a scale's curve", &transform->scale_x.function, 1);
		BLOCK("a scale's curve", &transform->scale_y.function, 1);
		BLOCK("a rotation's curve", &transform->rotation.function, 1);
		BLOCK("an offset's curve", &transform->offset_x.function, 1);
		BLOCK("an offset's curve", &transform->offset_y.function, 1);
	}
}

static void check_layout(long tag_index)
{
	struct new_hud_definition_halo2 *layout = tag_get(NEW_HUD_DEFINITION_HALO2_GROUP_TAG, tag_index);
	long k;

	counts[_layouts]++;
	check_size(tag_index, sizeof(*layout));
	BLOCK("bitmap widgets", &layout->bitmap_widgets, sizeof(struct new_hud_bitmap_widget_halo2));
	for (k = 0; k < layout->bitmap_widgets.count; k++)
	{
		struct new_hud_bitmap_widget_halo2 *widget = GET(&layout->bitmap_widgets, k, struct new_hud_bitmap_widget_halo2);

		check_hud_widget(&widget->widget);
		check_reference("a widget's bitmap", &widget->bitmap);
		check_reference("a widget's shader", &widget->shader);
		CHECK("a widget's bitmap is a bitmap", widget->bitmap.index == NONE || widget->bitmap.group_tag == 'bitm');
		CHECK("a widget's shader is a shader", widget->shader.index == NONE || widget->shader.group_tag == 'shad');
		CHECK("a widget's colors", widget->color_source <= _hud_color_halo2_zones || widget->color_source == 0xFFFF);
		check_transforms(&widget->transform);
	}
	BLOCK("text widgets", &layout->text_widgets, sizeof(struct new_hud_text_widget_halo2));
	for (k = 0; k < layout->text_widgets.count; k++)
	{
		struct new_hud_text_widget_halo2 *widget = GET(&layout->text_widgets, k, struct new_hud_text_widget_halo2);

		check_hud_widget(&widget->widget);
		check_reference("a text's shader", &widget->shader);
		CHECK("a text's alignment", widget->alignment <= _hud_text_halo2_ends_at_anchor);
		CHECK("a text's fonts select a HUD font", widget->fonts[0] >= 0 && widget->fonts[0] <= 1);
		check_transforms(&widget->transform);
	}
	BLOCK("overlay widgets", &layout->overlay_widgets, sizeof(struct new_hud_overlay_widget_halo2));
	for (k = 0; k < layout->overlay_widgets.count; k++)
	{
		struct new_hud_overlay_widget_halo2 *widget = GET(&layout->overlay_widgets, k, struct new_hud_overlay_widget_halo2);

		check_hud_widget(&widget->widget);
		check_reference("an overlay's bitmap", &widget->bitmap);
		check_reference("an overlay's effect", &widget->full_screen_effect);
	}
}

static void check_hud_globals(long tag_index)
{
	struct hud_globals_definition_halo2 *hud = tag_get(HUD_GLOBALS_HALO2_GROUP_TAG, tag_index);
	long k;

	counts[_hud_globals]++;
	check_size(tag_index, sizeof(*hud));
	check_reference("the HUD strings", &hud->string_list);
	CHECK("the HUD strings are a string list", hud->string_list.group_tag == UNICODE_STRING_LIST_HALO2_GROUP_TAG &&
		hud->string_list.index != NONE);
	check_reference("the scripted waypoints", &hud->scripted_waypoint);
	BLOCK("warning icons", &hud->warning_icons, sizeof(struct hud_warning_icon_definition_halo2));
	for (k = 0; k < hud->warning_icons.count; k++)
	{
		struct hud_warning_icon_definition_halo2 *icon = GET(&hud->warning_icons, k, struct hud_warning_icon_definition_halo2);

		check_reference("a warning's bitmap", &icon->bitmap);
		check_reference("a warning's shader", &icon->shader);
	}
	CHECK("the message times", hud->display_time >= 0.0f && hud->fade_time >= 0.0f);
	check_reference("the prompt sound", &hud->prompt_sound);
	check_reference("the hint shader", &hud->hint_shader);
	check_reference("a hint panel", &hud->hint_panel.center);
}

static void check_interface_tags(void)
{
	struct globals_halo2 *globals = globals_halo2_get();
	struct ui_tag_references_halo2 *references;
	long k;

	BLOCK("interface tags", &globals->interface_tags, sizeof(struct ui_tag_references_halo2));
	CHECK("interface tags", globals->interface_tags.count >= 1);
	references = GET(&globals->interface_tags, 0, struct ui_tag_references_halo2);
	if (!references)
		return;
	counts[_interface_tags]++;
	for (k = 0; k < UI_INTERFACE_ASSET_COUNT_HALO2; k++)
		check_reference("an interface asset", &references->interface_assets[k]);
	CHECK("slot 6 is the HUD globals", references->interface_assets[_interface_tag_halo2_hud_globals].index != NONE &&
		cache_files_halo2_tag_is_group(references->interface_assets[_interface_tag_halo2_hud_globals].index, HUD_GLOBALS_HALO2_GROUP_TAG));
	check_reference("the main menu's globals", &references->main_menu_shared_globals);
	check_reference("the campaign's globals", &references->campaign_shared_globals);
	check_reference("multiplayer's globals", &references->multiplayer_shared_globals);
	CHECK("a shared globals tag", references->main_menu_shared_globals.index != NONE ||
		references->multiplayer_shared_globals.index != NONE || references->campaign_shared_globals.index != NONE);
}

int main(int argc, char **argv)
{
	char path[1024];
	long at, tag_index, k;
	void *reserved;

	if (argc != 3)
		return 2;
	reserved = mmap(NULL, 0x100000000ULL, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (reserved == MAP_FAILED)
		return 3;
	test_window_base = (unsigned long long)reserved;
	snprintf(path, sizeof(path), "%s%s.map", argv[1], argv[2]);
	if (!physical_memory_halo2_reserve() || !physical_memory_halo2_begin_nested_heap())
		return 6;
	if (!cache_files_halo2_load_map(path))
	{
		printf("the window reader can't load it: %s\n", cache_files_halo2_error());
		return 5;
	}
	current_tag = "matg";
	check_interface_tags();
	check_string_tables();
	current_tag = "wigl";
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, UI_GLOBALS_HALO2_GROUP_TAG)) != NONE;)
		check_ui_globals(tag_index);
	current_tag = "wgtz";
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, UI_SHARED_GLOBALS_HALO2_GROUP_TAG)) != NONE;)
		check_shared_globals(tag_index);
	current_tag = "wgit";
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, SCREEN_DEFINITION_HALO2_GROUP_TAG)) != NONE;)
		check_screen(tag_index);
	current_tag = "skin";
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, LIST_SKIN_HALO2_GROUP_TAG)) != NONE;)
		check_skin(tag_index);
	current_tag = "nhdt";
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, NEW_HUD_DEFINITION_HALO2_GROUP_TAG)) != NONE;)
		check_layout(tag_index);
	current_tag = "hudg";
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, HUD_GLOBALS_HALO2_GROUP_TAG)) != NONE;)
		check_hud_globals(tag_index);
	current_tag = "unic";
	for (at = 0; (tag_index = cache_files_halo2_tag_iterator_next(&at, UNICODE_STRING_LIST_HALO2_GROUP_TAG)) != NONE;)
		check_string_list(tag_index);
	cache_files_halo2_dispose_map();
	physical_memory_halo2_end_nested_heap();
	physical_memory_halo2_release();
	printf("ui");
	for (k = 0; k < _count_kinds; k++)
		printf(" %s %ld", count_names[k], counts[k]);
	printf(" blocks %ld fields %ld failures %d\n", checked_blocks, checked_fields, failures);
	return failures ? 1 : 0;
}
"""


@pytest.fixture(scope="module")
def binary(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    directory = tmp_path_factory.mktemp("halo2_ui")
    copy = directory / "lp64"
    rewrite = definitions.rewrite
    for path in sorted(definitions.DEFINITIONS.iterdir()):
        if path.suffix in (".c", ".h"):
            rewrite(path, copy / path.relative_to(ROOT))
    for path in sorted(definitions.HALO2.iterdir()):
        if path.suffix in (".h", ".inc"):
            rewrite(path, copy / path.relative_to(ROOT))
    for folder in (definitions.NATIVE, definitions.MCC):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h", ".inc"):
                rewrite(path, copy / path.relative_to(ROOT))
    for name in ("cache_files_halo2.c", "cache_files_halo2.h", "physical_memory_map_halo2.c", "physical_memory_map_halo2.h"):
        rewrite(definitions.CACHE / name, copy / "source/cache" / name)
    (copy / "port/third_party").symlink_to(ROOT / "port/third_party", target_is_directory=True)
    (directory / "cseries.h").write_text(definitions.CSERIES)
    (directory / "cseries_windows.h").write_text(definitions.CSERIES_WINDOWS)
    rewrite(Path("/dev/stdin"), directory / "tag_files/tag_groups.h", definitions.TAG_GROUPS)
    rewrite(Path("/dev/stdin"), directory / "math/real_math.h", definitions.REAL_MATH)
    harness = copy / "harness.c"
    rewrite(Path("/dev/stdin"), harness, HARNESS)
    sources = [harness, copy / "port/common/halo2/definitions/definitions_halo2.c",
               copy / "source/cache/cache_files_halo2.c", copy / "source/cache/physical_memory_map_halo2.c",
               copy / "port/common/native/game/native_tags.c", copy / "port/common/native/game/native_pages.c",
               copy / "port/common/halo2/mcc/halo2_mcc_map.c", copy / "port/common/halo2/mcc/halo2_mcc_layouts.c",
               *sorted(definitions.ZLIB.glob("*.c"))]
    out = directory / "harness"
    subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DZ_PREFIX", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory),
                    "-I", str(copy / "source"), "-I", str(copy / "port/common/halo2/definitions"),
                    "-I", str(copy / "port/common/native/game"), "-I", str(definitions.ZLIB),
                    "-o", str(out), *(str(s) for s in sources), "-lm", "-lpthread"], check=True)
    return out


def test_ui_definitions_compile(binary):
    """Every record's Xbox size and offsets hold (the checks are in the headers)."""
    assert binary.exists()


@pytest.mark.parametrize("name", MAPS)
def test_ui_definitions_on_a_map(binary, name):
    maps = os.environ.get("HALO_H2_XBOX_MAPS")
    if not maps:
        pytest.skip("HALO_H2_XBOX_MAPS is not set (a folder of Halo 2 Xbox maps)")
    maps = str(Path(maps).expanduser()) + "/"
    if not os.path.exists(maps + name + ".map"):
        pytest.skip(f"no {name}.map")
    result = subprocess.run([str(binary), maps, name], capture_output=True, text=True, timeout=600)
    assert result.returncode == 0, result.stdout + result.stderr
    line = [text for text in result.stdout.splitlines() if text.startswith("ui ")][0]
    words = line.split()
    values = dict(zip(words[1::2], words[2::2]))
    for group in ("screens", "skins", "ui_globals", "shared_globals", "hud_globals", "string_lists", "panes",
                  "interface_tags"):
        assert int(values[group]) > 0, group
    assert int(values["layouts"]) > 0 or name == "mainmenu"
    assert values["string_tables"] == "9"
    assert values["failures"] == "0"


# ---------- the fonts and text (port/common/halo2/ui: fonts_halo2.c, text_halo2.c)
#
# The fonts and the layout are compiled without the device, with a harness
# whose glyph callback draws each glyph's pixels into a picture, as the glyph
# cache's quads would. With HALO_H2_XBOX_MAPS (its fonts folder), strings are
# laid out and drawn headless; a reference here reads the font files on its
# own (header, character table, run-length pixels, kerning) and places the
# same glyphs: every glyph's place and size, the pen at the end, the measured
# bounds and every drawn pixel must agree.

UI = ROOT / "port/common/halo2/ui"

TEXT_HARNESS = r"""
#include "cseries.h"
#include "cseries_windows.h"
#include "math/real_math.h"
#include <stddef.h>
#include "tag_files/tag_groups.h"
#include "port/common/halo2/definitions/definitions_halo2.h"
#include "port/common/halo2/ui/halo2_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 160 };
static unsigned char picture[HEIGHT][WIDTH];
static unsigned short pixels[128 * 128];

/* the glyph's alpha into the picture, as the quad would draw it at scale 1 */
static void draw(void *context, long font, unsigned long character, unsigned long color, unsigned long shadow,
	real x, real y, real source_x, real source_y, real width, real height, real scale)
{
	struct font_character_header_halo2 const *header = fonts_halo2_character(font, character);
	long w, h, i, j;

	(void)context;
	(void)shadow;
	printf("glyph %lu %d %d %d %d %d %d %08lx\n", character, (int)x, (int)y, (int)source_x, (int)source_y, (int)width,
		(int)height, color);
	if (!header)
		return;
	w = header->width;
	h = header->height;
	if (!fonts_halo2_character_pixels(font, character, pixels, 128 * 128))
		return;
	for (j = 0; j < (long)height; j++)
	{
		for (i = 0; i < (long)width; i++)
		{
			long px = (long)x + i, py = (long)y + j;
			long sx = (long)source_x + i, sy = (long)source_y + j;
			unsigned a;

			if (px < 0 || py < 0 || px >= WIDTH || py >= HEIGHT || sx >= w || sy >= h)
				continue;
			a = pixels[sy * w + sx] >> 12;
			if (a * 17 > picture[py][px])
				picture[py][px] = (unsigned char)(a * 17);
		}
	}
}

int main(int argc, char **argv)
{
	/* fonts folder, slot, justification, flags, top left bottom right, string, picture */
	static unsigned short string[1024];
	static unsigned long characters[TEXT_HALO2_CHARACTER_CAPACITY];
	static real const color[4] = { 1.0f, 0.5f, 0.75f, 1.0f };
	struct short_rectangle_halo2 bounds, ink, cursor;
	short end[2];
	long slot, i;
	struct font_header_halo2 const *header;
	FILE *file;

	if (argc != 11)
		return 2;
	if (!fonts_halo2_initialize(argv[1]))
		return 3;
	slot = atol(argv[2]);
	header = fonts_halo2_header(slot);
	if (!header)
		return 4;
	printf("font %d %d %d %d %ld\n", header->ascending_height, header->descending_height, header->leading_height,
		header->horizontal_inset, header->kerning_pair_count);
	for (i = 0; argv[9][i] && i < 1023; i++)
		string[i] = (unsigned char)argv[9][i];
	string[i] = 0;
	bounds.top = (short)atol(argv[5]);
	bounds.left = (short)atol(argv[6]);
	bounds.bottom = (short)atol(argv[7]);
	bounds.right = (short)atol(argv[8]);
	text_halo2_style_reset();
	text_halo2_set_style(slot, 0, atol(argv[3]), (unsigned long)atol(argv[4]), color, NULL);
	text_halo2_decode(TEXT_HALO2_CHARACTER_CAPACITY, string, characters);
	text_halo2_layout_lines(draw, NULL, &bounds, end, NULL, 0, 1.0f, characters);
	printf("end %d %d\n", end[0], end[1]);
	text_halo2_measure_string(string, &bounds, &ink, &cursor, 1.0f);
	printf("ink %d %d %d %d cursor %d %d %d %d\n", ink.top, ink.left, ink.bottom, ink.right, cursor.top, cursor.left,
		cursor.bottom, cursor.right);
	file = fopen(argv[10], "wb");
	if (!file)
		return 5;
	fprintf(file, "P5\n%d %d\n255\n", WIDTH, HEIGHT);
	fwrite(picture, 1, sizeof(picture), file);
	fclose(file);
	fonts_halo2_dispose();
	return 0;
}
"""


class FontReference:
    """a Halo 2 font file read on its own: the header at 0x200, a long per
    character at 0x400 giving its header's place in 16-byte units from
    0x40400, the header (advance, pixel bytes, width, height, bearings,
    pixels' offset) and the run-length pixels"""

    def __init__(self, path: Path):
        import struct
        self.struct = struct
        self.data = path.read_bytes()
        version, self.ascent, self.descent, self.leading, self.inset = struct.unpack_from("<Ihhhh", self.data, 0x200)
        assert version == 0xF0000001
        count = self.pair_count = struct.unpack_from("<i", self.data, 0x220)[0]
        self.pairs = {}
        for i in range(count):
            first, second, offset = struct.unpack_from("<BBh", self.data, 0x224 + i * 4)
            self.pairs.setdefault((first, second), offset)
        self.first_characters = struct.unpack_from("<8I", self.data, 0x224 + 96 * 4)

    def character(self, code):
        units = self.struct.unpack_from("<I", self.data, 0x400 + code * 4)[0]
        at = (units + 0x4040) << 4
        advance, size, width, height, bearing_x, bearing_y, offset = self.struct.unpack_from("<hHhhhhI", self.data, at)
        return dict(advance=advance, size=max(1, min(size, 4096)), width=max(0, min(width, 128)),
                    height=max(0, min(height, 128)), bearing_x=bearing_x, bearing_y=bearing_y, offset=offset)

    def kerning(self, first, second):
        if not first or not second or first > 255 or second > 255:
            return 0
        if not self.first_characters[first >> 5] & (1 << (first & 31)):
            return 0
        return self.pairs.get((first, second), 0)

    def alphas(self, header):
        """the character's four-bit alphas, row by row"""
        data = self.data[header["offset"]:header["offset"] + header["size"]]
        out = []
        expand = lambda a: (a << 1) | (a & 1)  # noqa: E731
        i = 0
        while i < len(data):
            code = data[i]
            kind = code >> 6
            if kind == 3:
                out += [expand((code >> 3) & 7), expand(code & 7)]
                i += 1
            elif kind == 2:
                out.append(expand((code >> 3) & 7))
                run = [0, 4, 3, 2, 5, 4, 3, 2][code & 7]
                out += [15 if 1 <= (code & 7) <= 3 else 0] * run
                i += 1
            else:
                run = code & 63
                if run == 0 and kind == 0:
                    out.append((data[i + 1] << 8 | data[i + 2]) >> 12)
                    i += 3
                else:
                    out += [0 if kind == 0 else 15] * run
                    i += 1
        return out


def font_slot_file(fonts: Path, slot: int) -> Path:
    names = (fonts / "font_table.txt").read_text().split()
    return fonts / names[slot]


def reference_line(font: FontReference, text: str, left: int, top: int, right: int, justification: int):
    """one line of text (no wrapping) placed as K text_layout_lines does:
    the pen from the inset on the baseline, each glyph at the pen plus its
    bearing and kerning, the pen on by its advance, bearing and kerning"""
    glyphs = []
    width = 0.0
    fixed = []
    # K text_iterator_next: the character before counts for kerning only if
    # the token two steps back was a character too (none for the first two)
    for index, character in enumerate(text):
        code = ord(character)
        kerning = font.kerning(ord(text[index - 1]), code) if index >= 2 else 0
        fixed.append((code, font.character(code), kerning))
    for code, header, kerning in fixed:
        width = header["advance"] + header["bearing_x"] + kerning + width
    x = float(font.inset + left)
    if justification == 1:
        x = right - left + left - width - font.inset
    elif justification == 2:
        x = (right - left - width) * 0.5 + left
    baseline = float(font.ascent + top)
    for code, header, kerning in fixed:
        gx = x + header["bearing_x"] + kerning
        gy = baseline - header["bearing_y"]
        if code > 31 and header["width"] > 0 and header["height"] > 0:
            glyphs.append((code, int(gx), int(gy), header["width"], header["height"], header))
        x = header["advance"] + x + header["bearing_x"] + kerning
    return glyphs, (int(x), int(baseline))


@pytest.fixture(scope="module")
def text_binary(tmp_path_factory):
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        pytest.skip("no C compiler")
    directory = tmp_path_factory.mktemp("halo2_text")
    copy = directory / "lp64"
    rewrite = definitions.rewrite
    for folder in (definitions.DEFINITIONS, UI):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h"):
                rewrite(path, copy / path.relative_to(ROOT))
    for path in sorted(definitions.HALO2.iterdir()):
        if path.suffix in (".h", ".inc"):
            rewrite(path, copy / path.relative_to(ROOT))
    for folder in (definitions.NATIVE, definitions.MCC):
        for path in sorted(folder.iterdir()):
            if path.suffix in (".c", ".h", ".inc"):
                rewrite(path, copy / path.relative_to(ROOT))
    for name in ("cache_files_halo2.h", "physical_memory_map_halo2.h"):
        rewrite(definitions.CACHE / name, copy / "source/cache" / name)
    (directory / "cseries.h").write_text(definitions.CSERIES)
    (directory / "cseries_windows.h").write_text(definitions.CSERIES_WINDOWS)
    rewrite(Path("/dev/stdin"), directory / "tag_files/tag_groups.h", definitions.TAG_GROUPS)
    rewrite(Path("/dev/stdin"), directory / "math/real_math.h", definitions.REAL_MATH)
    harness = copy / "text_harness.c"
    rewrite(Path("/dev/stdin"), harness, TEXT_HARNESS)
    out = directory / "text_harness"
    subprocess.run([cc, "-std=gnu11", "-O1", "-w", "-DHALO_HALO2", "-DHALO_64BIT", "-I", str(directory), "-I", str(copy),
                    "-I", str(copy / "source"), "-I", str(copy / "port/common/halo2/definitions"),
                    "-I", str(copy / "port/common/native/game"),
                    "-o", str(out), str(harness), str(copy / "port/common/halo2/ui/fonts_halo2.c"),
                    str(copy / "port/common/halo2/ui/text_halo2.c"), "-lm"], check=True)
    return out


def fonts_folder() -> Path:
    maps = os.environ.get("HALO_H2_XBOX_MAPS")
    if not maps:
        pytest.skip("HALO_H2_XBOX_MAPS is not set (a folder of Halo 2 Xbox maps)")
    fonts = Path(maps).expanduser() / "fonts"
    if not (fonts / "font_table.txt").exists():
        pytest.skip("no fonts/font_table.txt")
    return fonts


def run_text(binary, fonts, slot, justification, flags, bounds, text, picture):
    result = subprocess.run([str(binary), str(fonts) + "/", str(slot), str(justification), str(flags), *map(str, bounds),
                             text, str(picture)], capture_output=True, text=True, timeout=120)
    assert result.returncode == 0, result.stdout + result.stderr
    lines = result.stdout.splitlines()
    glyphs = [tuple(int(w) if i < 7 else w for i, w in enumerate(line.split()[1:])) for line in lines
              if line.startswith("glyph ")]
    end = tuple(int(w) for w in [line for line in lines if line.startswith("end ")][0].split()[1:])
    ink = [line for line in lines if line.startswith("ink ")][0].split()
    font = [int(w) for w in [line for line in lines if line.startswith("font ")][0].split()[1:]]
    return glyphs, end, ink, font


def read_picture(path: Path):
    data = path.read_bytes()
    header_end = data.index(b"255\n") + 4
    width, height = map(int, data[3:header_end - 4].split())
    return width, height, data[header_end:]


# the strings the menus and the HUD draw first, each in its own slot's font
TEXT_CASES = [
    (2, 0, "PRESS START TO CONTINUE"),
    (4, 2, "Lockout"),
    (9, 1, "AVAILABLE GAMES: 12"),
    (0, 0, "fixedsys 0123456789 (~!@#$%^&*)"),
    (1, 2, "Slayer: AVAWA Tower, WAVY type"),
]


@pytest.mark.parametrize("slot,justification,text", TEXT_CASES)
def test_text_matches_the_font_files(text_binary, tmp_path, slot, justification, text):
    """every glyph's place and size, the pen at the end, the ink's bounds and
    every pixel drawn, against a reference that reads the font on its own"""
    fonts = fonts_folder()
    font = FontReference(font_slot_file(fonts, slot))
    bounds = (20, 10, 140, 630)  # top left bottom right
    picture = tmp_path / "text.pgm"
    glyphs, end, ink, header = run_text(text_binary, fonts, slot, justification, 0, bounds, text, picture)
    assert header == [font.ascent, font.descent, font.leading, font.inset, font.pair_count]
    expected, expected_end = reference_line(font, text, bounds[1], bounds[0], bounds[3], justification)
    assert [(g[0], g[1], g[2], g[5], g[6]) for g in glyphs] == [(e[0], e[1], e[2], e[3], e[4]) for e in expected]
    if justification == 0:
        assert end == expected_end
    # the ink: from the first glyph's left to one past the last's right
    if expected:
        assert int(ink[2]) == min(e[1] for e in expected)
        assert int(ink[1]) == min(e[2] for e in expected)
        assert int(ink[4]) == max(e[1] + e[3] + 1 for e in expected)
    # the pixels: the reference's alphas at the same places
    width, height, pixels = read_picture(picture)
    want = bytearray(width * height)
    for code, x, y, w, h, character in expected:
        alphas = font.alphas(character)
        assert len(alphas) >= w * h
        for j in range(h):
            for i in range(w):
                px, py = x + i, y + j
                if 0 <= px < width and 0 <= py < height:
                    want[py * width + px] = max(want[py * width + px], alphas[j * w + i] * 17)
    assert bytes(want) == pixels
    assert any(pixels), "nothing drawn"


def test_text_wraps_inside_its_bounds(text_binary, tmp_path):
    """a wrapped string: more than one line, every glyph inside the bounds'
    width, each line below the last by the font's line height"""
    fonts = fonts_folder()
    slot = 4
    font = FontReference(font_slot_file(fonts, slot))
    bounds = (0, 10, 160, 130)
    glyphs, end, ink, header = run_text(text_binary, fonts, slot, 0, 1, bounds,
                                        "Capture the flag of the other team and bring it home", tmp_path / "wrap.pgm")
    tops = sorted({g[2] + font.character(g[0])["bearing_y"] for g in glyphs})
    assert len(tops) > 1
    step = font.ascent + font.descent + font.leading
    assert all(b - a == step for a, b in zip(tops, tops[1:]))
    assert all(g[1] >= bounds[1] and g[1] + g[5] <= bounds[3] for g in glyphs)


# ---------- the main menu's screens in the game

# The game on mainmenu.map with its native frames (a window, so the device is
# there): the window manager opens the menu background (5) and Press Start
# (9); a scripted Start then opens the profile screen (10) in the submenu
# window, with the row for a new profile. The log lists each window's
# widgets and their text.


def game_binary() -> Path:
    if os.environ.get("HALO_BINARY"):
        return Path(os.environ["HALO_BINARY"])
    return ROOT / "build" / ("macos" if sys.platform == "darwin" else "linux") / "chupathingy"


def run_main_menu(tmp_path: Path, frames: int, log_frame: int, menu_input: str = "", map_name: str = "mainmenu",
                  extra: dict = None) -> str:
    maps = os.environ.get("HALO_H2_XBOX_MAPS")
    if not maps:
        pytest.skip("HALO_H2_XBOX_MAPS is not set (a folder of Halo 2 Xbox maps)")
    folder = Path(maps).expanduser()
    if not (folder / f"{map_name}.map").exists():
        pytest.skip(f"no {map_name}.map")
    if not game_binary().exists():
        pytest.skip("no built game")
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for place in (home, saves, data):
        place.mkdir()
    (data / "maps_halo2_xbox").symlink_to(folder, target_is_directory=True)
    # the shell wants Halo 1's maps before it starts a title (HALO_H1_MAPS, or ~/halo-maps/maps)
    halo1 = Path(os.environ.get("HALO_H1_MAPS", str(Path.home() / "halo-maps" / "maps"))).expanduser()
    if not halo1.is_dir():
        pytest.skip("no Halo 1 maps folder (HALO_H1_MAPS)")
    (data / "maps").symlink_to(halo1, target_is_directory=True)
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(home), "HALO_SAVE_ROOT": str(saves),
           "HALO_DATA_ROOT": str(data), "HALO_LOG_ROOT": str(saves / "logs"),
           "HALO_CONFIG_PATH": str(saves / "config.toml"), "HALO_UPDATE_AUTO": "false", "HALO_CRASH_REPORTS": "no",
           "HALO_DISCORD_APPLICATION": "", "HALO_NET_ONLINE": "false", "HALO_NET_LIST_GAMES": "false",
           "HALO_NET_REPORT_GAMES": "false", "HALO_NET_BROWSER": "", "HALO_NET_MAPS_URL": "",
           "HALO_NET_ALLOW_UPNP": "false", "HALO_MAP_REPOSITORIES": "http://127.0.0.1:9", "HALO_NO_AUDIO": "1",
           "HALO_WINDOW_SIZE": "960x540", "HALO_EXIT_AFTER": "600", "HALO_H2_ENGINE": map_name,
           "HALO_H2_ENGINE_TICKS": "1", "HALO_H2_ENGINE_FRAMES": str(frames), "HALO_H2_ENGINE_SHOT_FRAME": "-1",
           "HALO_H2_ENGINE_MENU_LOG": str(log_frame), "HALO_H2_ENGINE_MENU_INPUT": menu_input}
    env.update(extra or {})
    result = subprocess.run([str(game_binary())], env=env, capture_output=True, text=True, timeout=300)
    output = result.stdout + result.stderr
    if "nothing to draw with" in output:
        pytest.skip("no device for the native frames")
    assert "menus at frame" in output, output[-3000:]
    return output


def test_main_menu_opens_press_start(tmp_path):
    output = run_main_menu(tmp_path, 40, 30)
    assert "menus at frame 30: screen 9, submenu -1" in output
    assert "ui window 0: screen 5" in output and "ui window 1: screen 9" in output
    assert "text PRESS START TO CONTINUE" in output
    drawn = int(re.search(r"menus at frame 30: screen 9, submenu -1, (\d+) widgets drawn", output).group(1))
    assert drawn > 0


def test_start_opens_the_profile_screen(tmp_path):
    output = run_main_menu(tmp_path, 60, 50, "20:start")
    assert "menu press 2 at frame 20: taken" in output
    assert "menus at frame 50: screen 9, submenu 10" in output
    assert "ui window 2: screen 10" in output
    assert "text CHOOSE PROFILE" in output and "text Create New Profile" in output


def test_back_closes_the_profile_screen(tmp_path):
    output = run_main_menu(tmp_path, 110, 100, "20:start,50:b")
    assert "menu press 1 at frame 50: taken" in output
    assert "menus at frame 100: screen 9, submenu -1" in output


def test_a_new_profile_opens_the_main_menu(tmp_path):
    """A on the profile screen's new profile signs controller 0 in with the
    first free name (Kirk's keyboard is not here yet), the profile screen
    closes, and Press Start opens the main menu's five rows; down moves the
    focus, and System Link without a network stays on the main menu."""
    output = run_main_menu(tmp_path, 330, 250, "20:start,60:a,200:down,210:down,220:down,240:a")
    assert "halo2 engine: profile Halo0001 made and signed in on controller 0" in output
    assert "halo2 engine: screen 6 opens in window 1" in output
    assert "menus at frame 250: screen 6, submenu -1" in output
    for text in ("CAMPAIGN", "XBOX LIVE", "SPLIT SCREEN", "SYSTEM LINK", "SETTINGS"):
        assert "text " + text in output, text
    assert "halo2 engine: main menu: system link" in output
    assert "halo2 engine: main menu: System Link is unavailable (no network)" in output
    assert "screen 30 opens" not in output


def test_back_on_the_main_menu_signs_out(tmp_path):
    output = run_main_menu(tmp_path, 260, 250, "20:start,60:a,200:b")
    assert "halo2 engine: signed out" in output
    assert "halo2 engine: screen 9 opens in window 1 (a return)" in output
    assert "menus at frame 250: screen 9, submenu -1" in output


# On Lockout, once the player has spawned, every HUD widget drawn goes
# through its own shader's widget pass (the meters' fill and the colors come
# from the pass's animated values), none through the stand-in quad.


def test_hud_widgets_draw_through_their_shaders(tmp_path):
    output = run_main_menu(tmp_path, 40, 30, map_name="lockout", extra={"HALO_H2_ENGINE_TICKS_FIRST": "60"})
    match = re.search(r"hud at frame 30: (\d+) widgets drawn, bitmaps (\d+) through their shaders and (\d+) through "
                      r"the stand-in quad", output)
    assert match, output[-3000:]
    shaded, unshaded = int(match.group(2)), int(match.group(3))
    assert shaded > 0 and unshaded == 0
    # the score meter: the multiplayer globals' score layout (K
    # hud_player_status_build), drawn between the weapon's and the unit's
    # (K new_hud_status_draw), with Slayer's bars from the game engine
    score = re.search(r"hud score at frame 30: layout [0-9a-f]{8}, drawn in (\d+) frames, (\d+) widgets, lead shown at 1\.000",
                      output)
    assert score and int(score.group(1)) > 0 and int(score.group(2)) > 0, output[-3000:]
