"""Halo 2's native engine run headless (source/main/main_halo2.c;
docs/halo2-engine.md): the built game started with HALO_H2_ENGINE naming
an Xbox map. Each run:
- switches titles: Halo 1's physical memory goes back, Halo 2's range is
  reserved, and Halo 1's is taken again at the end;
- starts the program in the Xbox's order, with the game state at
  0x82D47000 and the game's globals first in it;
- loads the map in its own stage, with tags at 0x80061000 and the starting
  section loaded, the mode following the map's type;
- runs the ticks at 30 a second and counts every one.

It runs in a folder of its own (HOME, the save root and the data root),
with the Xbox maps linked in read-only, never copied. It never hosts or
joins. It needs the build (HALO_BINARY, or build/macos or build/linux) and
the Xbox maps (HALO_H2_XBOX_MAPS, or ~/halo-maps/maps_halo2_xbox)."""
import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
MAPS = Path(os.environ.get("HALO_H2_XBOX_MAPS", Path.home() / "halo-maps" / "maps_halo2_xbox"))
# (a multiplayer map, a campaign level and the menu: each mode)
CASES = [("lockout", 2, "scenarios\\multi\\lockout\\lockout"),
         ("01a_tutorial", 1, "scenarios\\solo\\01a_tutorial\\01a_tutorial"),
         ("mainmenu", 3, "scenarios\\ui\\mainmenu\\mainmenu")]
TICKS = 900


def binary():
    if os.environ.get("HALO_BINARY"):
        return Path(os.environ["HALO_BINARY"])
    name = "macos" if sys.platform == "darwin" else "linux"
    return ROOT / "build" / name / "chupathingy"


def run(tmp_path, name, ticks):
    home, saves, data = tmp_path / "home", tmp_path / "saves", tmp_path / "data"
    for folder in (home, saves, data):
        folder.mkdir(parents=True, exist_ok=True)
    link = data / "maps_halo2_xbox"
    if not link.exists():
        link.symlink_to(MAPS, target_is_directory=True)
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
        "HALO_H2_ENGINE": name,
        "HALO_H2_ENGINE_TICKS": str(ticks),
    }
    if "LD_LIBRARY_PATH" in os.environ:
        env["LD_LIBRARY_PATH"] = os.environ["LD_LIBRARY_PATH"]
    return subprocess.run([str(binary())], env=env, capture_output=True, text=True, timeout=300)


@pytest.mark.parametrize("name,mode,scenario", CASES)
def test_engine_run(tmp_path, name, mode, scenario):
    if not binary().exists():
        pytest.skip(f"no build at {binary()}")
    if not (MAPS / f"{name}.map").exists():
        pytest.skip(f"no {name}.map in {MAPS}")
    result = run(tmp_path, name, TICKS)
    lines = [line for line in (result.stdout + result.stderr).splitlines() if "halo2 engine:" in line]
    text = "\n".join(lines)
    assert result.returncode == 0, text or result.stderr[-2000:]
    assert "FAILED" not in text, text
    assert re.search(r"game state at 82d47000, the game's globals at 82d4828c, checksum [0-9a-f]{8}, (\d+) bytes taken", text), text
    # (the rows filled so far, in the Xbox's order: the header 0x1288, the
    # allocator 4, the game's globals 0x1200, random 8 (row 3), game time
    # 0x24 (17), allegiance 0xE4 (18), players 0x2210 and 0x130 (19), player
    # control 0x264 (20), hints 0x6C8 (21), the match 0xC9C (22), physics
    # 0x1C (25))
    taken = int(re.search(r"(\d+) bytes taken", text).group(1))
    assert taken == 0x1288 + 4 + 0x1200 + 8 + 0xE4 + 0x2210 + 0x130 + 0x264 + 0x6C8 + 0xC9C + 0x24 + 0x1C, text
    loaded = re.search(rf"{re.escape(name)} loaded \((.*)\), mode (\d+), (\d+) tags, section 0 of (\d+), tags at 80061000",
                       text)
    assert loaded, text
    assert loaded.group(1) == scenario and int(loaded.group(2)) == mode and int(loaded.group(3)) > 0, text
    assert f"ran {TICKS} ticks at 30 a second, game time {TICKS}" in text, text
    assert "done, Halo 1's memory taken again" in text, text


def test_missing_map(tmp_path):
    if not binary().exists():
        pytest.skip(f"no build at {binary()}")
    result = run(tmp_path, "no_such_map", 1)
    text = result.stdout + result.stderr
    assert result.returncode == 1
    assert "halo2 engine: FAILED: the map doesn't load" in text, text[-2000:]
