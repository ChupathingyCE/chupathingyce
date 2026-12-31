"""Android's exit (port/linux/src/sdl_platform.c, __wrap_exit): every exit()
of the game's library runs that library's own exit handlers, then _exit, and
no other library's.

exit() runs every library's handlers, newest first, while the process's
other threads still run. #3894 ended the process at a handler registered as
the game's library loads, which skipped the libraries loaded before it
(#3893) but not the handlers Android's libraries register after it: their
statics made on first use (libhwui, libaudioclient) and the graphics
driver's, loaded with the window. Those were still destroyed under hwui's
render thread and the audio thread, and quitting still ended in a crash
report (#4800).

The helper, taken from the source, is built here into a stand-in for the
game's library, linked with --wrap=exit as tools/android64_build.py links
libmain.so, beside a stand-in system library with two handlers: one
registered before the game's library loads, and one registered later, as
the game runs. Linux only (glibc's atexit, like bionic's, files a handler
under the library that registered it).

    python3 -m pytest tools/test_android_quit_exit.py
"""
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
SOURCE = (ROOT / "port" / "linux" / "src" / "sdl_platform.c").read_text(encoding="utf-8")
BUILD = (ROOT / "tools" / "android64_build.py").read_text(encoding="utf-8")


def helper():
	start = SOURCE.index("extern void __cxa_finalize(void *);")
	end = SOURCE.index("#endif", SOURCE.index("void __wrap_exit(int status)\n{", start))
	return SOURCE[start:end]


SYSTEM = r"""
#include <stdio.h>
#include <stdlib.h>

static void early_handler(void) { printf("early library handler\n"); fflush(stdout); }
static void late_handler(void) { printf("late library handler\n"); fflush(stdout); }

/* (a library loaded ahead of the game's) */
__attribute__((constructor)) static void system_load(void) { atexit(early_handler); }

/* (a static made on first use, after the game's library loaded) */
void system_first_use(void) { atexit(late_handler); }
"""

GAME = r"""
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

void system_first_use(void);

%s

static void game_handler(void) { printf("game handler\n"); }

void game_run(int status)
{
	system_first_use();
	atexit(game_handler);
	exit(status);
}
"""

MAIN = r"""
#include <stdlib.h>

void game_run(int status);

int main(int argc, char **argv)
{
	game_run(argc > 1 ? atoi(argv[1]) : 0);
	return 99;
}
"""


@pytest.fixture(scope="module")
def program(tmp_path_factory):
	cc = shutil.which("cc")
	if not cc:
		pytest.skip("no C compiler")
	if not sys.platform.startswith("linux"):
		pytest.skip("Linux only (its atexit files handlers by library, as bionic's does)")
	folder = tmp_path_factory.mktemp("android_quit")
	(folder / "system.c").write_text(SYSTEM, encoding="utf-8")
	(folder / "game.c").write_text(GAME % helper(), encoding="utf-8")
	(folder / "main.c").write_text(MAIN, encoding="utf-8")
	subprocess.run([cc, "-shared", "-fPIC", "-o", str(folder / "libsystem.so"), str(folder / "system.c")], check=True)
	subprocess.run([cc, "-shared", "-fPIC", "-Wl,--wrap=exit", "-o", str(folder / "libgame.so"), str(folder / "game.c"),
		f"-L{folder}", "-lsystem", f"-Wl,-rpath,{folder}"], check=True)
	subprocess.run([cc, "-o", str(folder / "quit"), str(folder / "main.c"), f"-L{folder}", "-lsystem", "-lgame",
		f"-Wl,-rpath,{folder}"], check=True)
	return folder / "quit"


def test_exit_runs_only_the_game_librarys_handlers(program):
	out = subprocess.run([str(program)], capture_output=True, text=True)
	assert out.returncode == 0
	assert "game handler" in out.stdout
	assert "early library handler" not in out.stdout
	# (the #4800 case: registered after the game's library loaded)
	assert "late library handler" not in out.stdout


def test_exit_keeps_its_status(program):
	out = subprocess.run([str(program), "3"], capture_output=True, text=True)
	assert out.returncode == 3
	assert "game handler" in out.stdout and "late library handler" not in out.stdout


def test_android_links_with_the_wrap():
	assert '"-Wl,--wrap=exit",' in BUILD
	assert re.search(r"#ifdef HALO_ANDROID\n/\* \(Android\) every exit\(\)", SOURCE)


def test_quit_paths_exit():
	assert "PLATFORM_EXIT_SUCCESS" not in SOURCE
	assert re.search(r'platform_log\("quit from the menus"\);\s*exit\(EXIT_SUCCESS\);', SOURCE)
	assert 'platform_release_window();\n\texit(EXIT_SUCCESS);' in SOURCE
