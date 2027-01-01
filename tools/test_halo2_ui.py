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
