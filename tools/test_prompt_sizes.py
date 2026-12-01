#!/usr/bin/env python3
"""Every screen's prompt buttons are drawn at one size (#1872).

The menus drew their prompts' buttons ("ENTER =SELECT") at 0.62 of the
height of the picture each stands for (menu_tags.c): ui.map's footers' are 26
units high, the virtual keyboard's 24, the Chupathingy menus' (Settings,
Video Setup, Profiles: chupathingy/prompts.xml) 22, so the same prompt was
three sizes, all smaller than Online Games', the lobby's and Profiles' bars'
(18). They are all ui_overlay.h's UI_PROMPT_BUTTON_SIZE now.

This checks that menu_tags.c's prompt drawing (pc_menu_button_key_cap, its
left edge, pc_menu_keyboard_prompt) sizes the button by
UI_PROMPT_BUTTON_SIZE and never by its bounds, and that the overlay screens'
prompt bars use the same size. Needs Python 3 alone.

    python3 -m pytest tools/test_prompt_sizes.py
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MENU_TAGS = ROOT / "port/linux/game/menu_tags.c"
OVERLAY_HEADER = ROOT / "port/linux/src/ui_overlay.h"
# the screens whose prompt bars (PROMPT_BUTTON) are the footers' size
BARS = ["port/linux/game/browser_screen.c", "port/linux/game/lobby_screen.c", "port/linux/game/profile_screen.c"]


def function(source, name):
	match = re.search(r"^(?:static )?[\w *]+\b" + name + r"\(\s*[^;{]*\)\s*\{", source, re.M)
	assert match, f"function not found: {name}"
	start = source.index("{", match.start())
	depth = 1
	end = start + 1
	while depth:
		depth += (source[end] == "{") - (source[end] == "}")
		end += 1
	return source[match.start():end]


def test_one_size_defined():
	header = OVERLAY_HEADER.read_text(encoding="utf-8")
	match = re.search(r"#define UI_PROMPT_BUTTON_SIZE ([0-9.]+)f", header)
	assert match and float(match.group(1)) > 0


def test_menus_prompts_not_sized_by_their_bounds():
	source = MENU_TAGS.read_text(encoding="utf-8")
	for name in ("pc_menu_button_key_cap", "pc_menu_button_key_cap_left", "pc_menu_keyboard_prompt",
			"pc_menu_keyboard_prompt_width"):
		body = re.sub(r"/\*.*?\*/", "", function(source, name), flags=re.S)
		# (each draws or measures a button, at the one size)
		assert "ui_overlay_button" in body, name
		assert "UI_PROMPT_BUTTON_SIZE" in body, name
		# (the bounds place it, centered on the line; its size, the second
		# argument, is never theirs)
		for call in re.findall(r"ui_overlay_button(?:_width)?\(([^;]*)\)", body):
			size = call.split(",")[1].strip().rstrip(")")
			assert size in ("size", "UI_PROMPT_BUTTON_SIZE"), f"{name}: a button sized {size}"
		assert not re.search(r"size\s*=\s*\(float\)\(y1 - y0\)", body), f"{name}: a size from its bounds"


def test_prompt_bars_same_size():
	for path in BARS:
		source = (ROOT / path).read_text(encoding="utf-8")
		match = re.search(r"^#define PROMPT_BUTTON (.+)$", source, re.M)
		assert match, path
		assert match.group(1).strip() == "UI_PROMPT_BUTTON_SIZE", f"{path}: PROMPT_BUTTON is {match.group(1)}"


if __name__ == "__main__":
	test_one_size_defined()
	test_menus_prompts_not_sized_by_their_bounds()
	test_prompt_bars_same_size()
	print("ok")
