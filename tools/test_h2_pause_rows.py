"""Halo 2's campaign pause menu (GAME PAUSED): the rows are Halo 2's own,
in its order: Continue, Revert to Last Checkpoint, Restart Level, Controller
Settings (MCC's files: Settings), Save and Quit. These are the five items of
c_pause_game_list in Kirk's Halo 2 decompilation (4efae55: pause_game.h,
e_pause_game_item; menu_screens.cpp, c_pause_game_list::bind_item_row at
0x231f6c), named by their string ids in the pause screen's string list
(port/linux/game/halo2/h2_menu_make.c, h2m_items).

The Field of View row this project added to the pause (44be1ee5f) is
left off unless HALO_H2_PAUSE_FIELD_OF_VIEW is set: FIELD OF VIEW is in the
Delta Guide (port/linux/src/settings_rows.c).

    python3 -m pytest tools/test_h2_pause_rows.py
"""
import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
MAKE = (ROOT / "port" / "linux" / "game" / "halo2" / "h2_menu_make.c").read_text(encoding="utf-8")
MENU = (ROOT / "port" / "linux" / "game" / "halo2" / "h2_menu.c").read_text(encoding="utf-8")
ROWS = (ROOT / "port" / "linux" / "src" / "settings_rows.c").read_text(encoding="utf-8")

RETAIL = ["continue", "revert_to_last_save", "restart_level", "controller_settings", "save_and_quit"]


def test_campaign_pause_rows_are_halo2s_in_its_order():
	rows = re.findall(r'\{ H2_MENU_SCREEN_SP_PAUSE, "([a-z_]+)", NULL \}', MAKE)
	assert rows == RETAIL


def test_field_of_view_row_only_when_asked():
	start = MENU.index("static void h2_menu_field_of_view_addition(struct h2_menu_file_screen *screen)")
	body = MENU[start:MENU.index("\n}\n", start)]
	assert "!h2_menu_pause_field_of_view_wanted()" in body


def test_field_of_view_stays_in_the_guide():
	assert re.search(r'\{ _in_guide[^}]*"FIELD OF VIEW", "display.field_of_view"', ROWS)


def wanted_function():
	start = MENU.index("static boolean h2_menu_pause_field_of_view_wanted(void)")
	return MENU[start:MENU.index("\n}\n", start) + 3]


PROGRAM = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int boolean;
%s
int main(void)
{
	printf("%%d\n", (int)h2_menu_pause_field_of_view_wanted());
	return 0;
}
"""


@pytest.fixture(scope="module")
def wanted(tmp_path_factory):
	cc = shutil.which("cc")
	if not cc:
		pytest.skip("no C compiler")
	folder = tmp_path_factory.mktemp("pause_rows")
	(folder / "wanted.c").write_text(PROGRAM % wanted_function(), encoding="utf-8")
	subprocess.run([cc, "-o", str(folder / "wanted"), str(folder / "wanted.c")], check=True)

	def run(value):
		env = {k: v for k, v in os.environ.items() if k != "HALO_H2_PAUSE_FIELD_OF_VIEW"}
		if value is not None:
			env["HALO_H2_PAUSE_FIELD_OF_VIEW"] = value
		out = subprocess.run([str(folder / "wanted")], check=True, capture_output=True, text=True, env=env)
		return out.stdout.strip() == "1"
	return run


@pytest.mark.parametrize("value, expected", [(None, False), ("", False), ("0", False), ("1", True)])
def test_field_of_view_setting(wanted, value, expected):
	assert wanted(value) is expected


def test_letterbox_bars_not_over_the_pause():
	# Halo 2 leaves the bars out while a screen is up (cutscene_draw.cpp:138,
	# cutscene_draw_overlay 0x13c780): never drawn over the pause's panel
	cinematics = (ROOT / "source" / "cutscene" / "cinematics.c").read_text(encoding="utf-8")
	start = cinematics.index("void cinematic_render(")
	head = cinematics[start:cinematics.index("{\n\t\tlong game_time;", start)]
	assert "!HALO2_PAUSE_SHOWN()" in head
	hooks = (ROOT / "port" / "linux" / "include" / "halo2_hooks.h").read_text(encoding="utf-8")
	assert "#define HALO2_PAUSE_SHOWN() 0" in hooks


def test_no_pause_during_a_cutscene():
	# window_manager_events.cpp:548 (0x149366): START opens the campaign pause
	# only if !cutscene_is_playing()
	start = MENU.index("boolean h2_menu_pause_open(void)\n{")
	body = MENU[start:MENU.index("\n}\n", start)]
	assert "if (cinematic_in_progress())\n\t\treturn FALSE;" in body
