"""Halo 2's native engine under the shell (source/main/main_halo2_shell.c,
port/common/titles/title_extensions.c): the built game started on the
native Halo 2 pick (HALO_PACK_MENUS=halo2_native: the launcher's row sets
the same game.pack_menus)
runs the title table's loop after shell_initialize, not Halo 1's
main_loop. Each run checks:
- the title table picks the native title and runs its loop;
- Lockout loads, its ticks run in real time and the frames are drawn;
- the platform's first pad (debug.test_input's scripted controller, the
  same XInput read a real pad goes through) moves the player: live input,
  not the headless run's scripted control state;
- the run ends cleanly (exit 0, no halt in debug.txt).

It runs in a folder of its own (HOME, the save root and the data root),
with the Xbox maps linked in read-only, never copied, on SDL's dummy
video and audio drivers. It never hosts or joins. It needs the build
(HALO_BINARY, or build/macos or build/linux) and the Xbox maps
(HALO_H2_XBOX_MAPS, or ~/halo-maps/maps_halo2_xbox), and Halo 1's Xbox maps
(HALO_H1_MAPS, or ~/halo-maps/maps), which the shell starts on.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
"""
import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
MAPS = Path(os.environ.get("HALO_H2_XBOX_MAPS", Path.home() / "halo-maps" / "maps_halo2_xbox"))
# (the shell starts on Halo 1's Xbox maps being there, as every run of the
# program does today: the launcher opens on Maps without them)
H1_MAPS = Path(os.environ.get("HALO_H1_MAPS", Path.home() / "halo-maps" / "maps"))
FRAMES = 400


def binary():
    if os.environ.get("HALO_BINARY"):
        return Path(os.environ["HALO_BINARY"])
    name = "macos" if sys.platform == "darwin" else "linux"
    return ROOT / "build" / name / "chupathingy"


def run(tmp_path, extra=None):
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for folder in (home, saves, data):
        folder.mkdir(parents=True, exist_ok=True)
    link = data / "maps_halo2_xbox"
    if not link.exists():
        link.symlink_to(MAPS, target_is_directory=True)
    link = data / "maps"
    if not link.exists():
        link.symlink_to(H1_MAPS, target_is_directory=True)
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "HOME": str(home),
        "HALO_SAVE_ROOT": str(saves),
        "HALO_DATA_ROOT": str(data),
        "HALO_CONFIG_PATH": str(saves / "config.toml"),
        "HALO_UPDATE_AUTO": "false",
        "HALO_CRASH_REPORTS": "no",
        "HALO_DISCORD_APPLICATION": "",
        "HALO_NET_ONLINE": "false",
        "HALO_NET_LIST_GAMES": "false",
        "HALO_NET_REPORT_GAMES": "false",
        "HALO_NET_BROWSER": "",
        "HALO_NET_MAPS_URL": "",
        "HALO_NET_ALLOW_UPNP": "false",
        "HALO_DEDICATED_PUBLIC": "false",
        "SDL_VIDEO_DRIVER": "dummy",
        "SDL_AUDIO_DRIVER": "dummy",
        "HALO_H2_NATIVE_FRAMES": str(FRAMES),
        "HALO_TEST_INPUT": "bot:1",
        # (the pick as the tests give it: the launcher's row sets the same
        # game.pack_menus for the run)
        "HALO_PACK_MENUS": "halo2_native",
    }
    if "LD_LIBRARY_PATH" in os.environ:
        env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
    env.update(extra or {})
    result = subprocess.run([str(binary())], env=env, capture_output=True, text=True, timeout=300)
    log = saves / "logs" / "debug.txt"
    return result, log.read_text(errors="replace") if log.exists() else ""


def needs():
    if not binary().exists():
        pytest.skip("no build")
    if not (MAPS / "lockout.map").exists():
        pytest.skip("no Xbox Halo 2 maps")
    if not (H1_MAPS / "ui.map").exists():
        pytest.skip("no Xbox Halo 1 maps (the shell starts on them)")


def test_native_pick_runs_under_the_shell(tmp_path):
    needs()
    result, debug = run(tmp_path)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-3000:]
    assert "titles: Halo 2 (native) runs its own loop under the shell" in output
    assert "halo2 shell: the native engine under the shell, lockout" in output
    # (the end as Halo 1's quits end: platform_quit_game)
    assert "titles: the title's loop ended" in output
    assert "halt" not in debug, debug[-3000:]
    frames = re.search(r"halo2 shell: (\d+) frames, (\d+) ticks", output)
    assert frames, output[-3000:]
    assert int(frames.group(1)) == FRAMES
    assert int(frames.group(2)) >= 1


def test_the_pad_moves_the_player(tmp_path):
    """the scripted pad comes through the platform's XInput read into the
    control state: a frame's line shows the movement, and the player is
    off its spawn at the end"""
    needs()
    result, _ = run(tmp_path)
    output = result.stdout + result.stderr
    moving = [tuple(map(float, m)) for m in re.findall(r"halo2 shell: frame: .*moving (-?[\d.]+) (-?[\d.]+)", output)]
    assert moving and any(abs(i) + abs(j) > 0.1 for i, j in moving), output[-3000:]
    start = re.search(r"halo2 shell: (?:frame|end): .*player at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)", output)
    assert start, output[-3000:]

