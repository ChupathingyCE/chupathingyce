#!/usr/bin/env python3
"""Video Setup's window sizes reach the display's own size (#1871).

sdl_platform.c's platform_window_sizes offered only the sizes that fit the
part of the display a taskbar or dock leaves (SDL_GetDisplayUsableBounds),
so a 2560x1440 display with a taskbar offered 1920x1080 as its largest 16:9
size, and never 2560x1440 or 3440x1440. It now offers the sizes up to the
display's whole size, and the display's own size where the table has not got
it.

This builds sdl_platform.c's platform_resolution_add, the table of sizes and
platform_window_sizes_fitting with no SDL, and checks the sizes offered on a
1080p, 1440p, 4K, 21:9 and 32:9 display, and on 2880x1800.
Needs clang (or cc) and Python 3 alone.

    python3 -m pytest tools/test_window_sizes.py
"""
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "port/linux/src/sdl_platform.c"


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


def table(source, name):
	start = source.index("static const short " + name)
	return source[start:source.index("};", start) + 2]


MAIN = r'''
int main(int argc, char **argv)
{
	long widths[64], heights[64];
	int count = platform_window_sizes_fitting(atol(argv[1]), atol(argv[2]), atol(argv[3]), atol(argv[4]),
		widths, heights, 64), index;

	(void)argc;
	for (index = 0; index < count; index++)
		printf("%ldx%ld\n", widths[index], heights[index]);
	return 0;
}
'''


def build(directory):
	source = SOURCE.read_text(encoding="utf-8")
	program = "\n".join([
		"#include <stdio.h>", "#include <stdlib.h>",
		table(source, "platform_window_sizes_offered"),
		function(source, "platform_resolution_add"),
		function(source, "platform_window_sizes_fitting"),
		MAIN])
	path = Path(directory) / "sizes.c"
	path.write_text(program, encoding="utf-8")
	compiler = shutil.which("clang") or shutil.which("cc")
	assert compiler, "needs clang or cc"
	binary = Path(directory) / "sizes"
	subprocess.run([compiler, "-std=c99", "-Wall", "-Werror", "-o", str(binary), str(path)], check=True)
	return binary


def offered(binary, display, setting=(1280, 960)):
	output = subprocess.run([str(binary), str(display[0]), str(display[1]), str(setting[0]), str(setting[1])],
		check=True, capture_output=True, text=True).stdout
	return output.split()


def test_window_sizes():
	with tempfile.TemporaryDirectory() as directory:
		binary = build(directory)
		sizes = offered(binary, (1920, 1080))
		assert "1920x1080" in sizes and "2560x1440" not in sizes and "640x480" in sizes
		# (a 1440p display: its own size and 3440x1440's need not fit on it, only below it)
		sizes = offered(binary, (2560, 1440))
		assert "2560x1440" in sizes and "1920x1440" in sizes and "2560x1080" in sizes
		assert "3440x1440" not in sizes and "3840x2160" not in sizes
		sizes = offered(binary, (3840, 2160))
		assert {"2560x1440", "3840x2160", "3440x1440", "3840x1600"} <= set(sizes)
		assert "5120x2160" not in sizes
		sizes = offered(binary, (3440, 1440))
		assert {"3440x1440", "2560x1440", "2560x1080"} <= set(sizes)
		# (a display whose size the table has not got: its own size, once)
		sizes = offered(binary, (5120, 1440))
		assert sizes.count("5120x1440") == 1 and "3440x1440" in sizes
		sizes = offered(binary, (2880, 1800))
		assert sizes.count("2880x1800") == 1 and "2560x1600" in sizes
		# (the one set is shown though it is too big; nothing twice)
		sizes = offered(binary, (1920, 1080), (2560, 1440))
		assert sizes[-1] == "2560x1440" and len(sizes) == len(set(sizes))
		# (no display known: the Xbox's own, and the one set)
		assert offered(binary, (0, 0), (1280, 960)) == ["640x480", "1280x960"]


def test_whole_display_not_usable_area():
	"""the sizes are measured against the display's bounds, not the part a
	taskbar leaves"""
	source = function(SOURCE.read_text(encoding="utf-8"), "platform_window_sizes")
	assert "SDL_GetDisplayBounds" in source and "SDL_GetDisplayUsableBounds" not in source


if __name__ == "__main__":
	test_window_sizes()
	test_whole_display_not_usable_area()
	print("ok")
