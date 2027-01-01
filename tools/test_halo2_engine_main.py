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
import zlib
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


def run(tmp_path, name, ticks, extra=None):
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
    env.update(extra or {})
    return subprocess.run([str(binary())], env=env, capture_output=True, text=True, timeout=300)


def rounded(size):
    """a game-state block's size as the allocator takes it (K
    game_state_reserve_block: up to 4 bytes)"""
    return (size + 3) & ~3


def data_array(maximum_count, size, alignment_bits=0):
    """K data_new: the 0x4C header, the records, a bit each, the alignment"""
    return rounded(0x4C + maximum_count * size + ((maximum_count + 31) >> 5) * 4 + (1 << alignment_bits) - 1)


def blocks():
    """the game state's blocks so far, in the Xbox's order (K
    game_subsystem_callbacks.cpp), as (size, video): every size goes into
    the checksum in this order"""
    cpu = []
    video = []
    order = []

    def take(*sizes):
        for size in sizes:
            order.append((rounded(size), False))

    def take_video(size):
        order.append((rounded(size), True))

    def partition(payload):
        link = 0xC + payload
        take(512 * 4, data_array(0x800, link, 5 if link == 32 else 0), data_array(0x800, 0xC))

    take(0x1288, 4, 0x1200)              # the header, the allocator, the game's globals
    take(8)                              # 3: random
    take(0x24)                           # 17: game time
    take(0xE4)                           # 18: allegiance
    take(data_array(16, 0x21C), 0x130)   # 19: players and their globals
    take(0x264, 0x6C8, 0xC9C)            # 20-22: player control, hints, the match
    take(0x1C)                           # 25: physics
    # 27: objects (K objects_system_create): the widgets and their types'
    # pools (antenna, cloth, liquid), the device groups, the lights, their
    # globals and partition, the objects' array, memory (0x100000 and the
    # loop allocator's 0x50), globals and names, then the two partitions
    take(data_array(0x40, 0xC), data_array(12, 0x2BC), data_array(8, 0x1258), data_array(64, 0x110))
    take(data_array(0x400, 0xC))
    take(data_array(350, 0x110), 0xC)
    partition(0)
    take(data_array(0x800, 0xC), 0x100000 + 0x50, 0x84, 0x280 * 4)
    partition(0x14)
    partition(0x14)
    take(32 * 0xE8 + 32 * 4 + 4 + 1)     # 28: the carrier list
    take(0x304)                          # 29: interpolated values
    take(0x24)                           # 30: kill volumes
    take(0x3FC, 0x34, 0x24)              # 31: timed effects, bloom settings and overrides
    take(data_array(256, 0x100), 0x18)   # 32: cached render states, the weather's fade
    take(0x4201)                         # 34: breakable surfaces
    take(4, 0x78)                        # 35: camera
    take((1 + 4) * 4)                    # 36: camera observers
    # 37: decals, their globals, the vertex buffer (video), the cache's table
    take(data_array(1024, 0x40), 0x3C2C)
    take_video(0x500 << 6)
    take(0x74 + 0x4C + 1024 * 0x18 + 32 * 4)
    take(data_array(256, 0x48), data_array(1024, 0x38))  # 39: contrails
    # 40: effects, their locations, then the particles' four pools
    take(data_array(0x100, 0x190), data_array(0x200, 0x3C))
    take(data_array(0x80, 0x54), data_array(0x400, 0x40), data_array(0x100, 0x4C), data_array(0x100, 0x34))
    take(54 * 0x10)                      # 43: sound class fades
    take(0x1880)                         # 45: sound permutation history
    take(data_array(1024, 0x18), 0x244)  # 46: object looping sounds, their globals
    take(2 * 0x14)                       # 47: sound effect tracks
    take(4 * 0x88 + 0xC)                 # 48: rumble
    take(0x30 + 4 * 0xA0)                # 49: camera effects
    # 51: the HUD's flags and state, waypoints, motion sensor, new HUD, the
    # first-person users and their poses (aligned to 16), mission objectives
    take(3, 0x13A8, 4 * 4 * 0xC, 0xBC8, 0x1E4, 4 * 0x20CC, 4 * 2 * 2 * 64 * 32 + 16, 5 * 4)
    take(0x24)                           # 53: cutscene
    # 54: scripts: object lists and their references, threads, globals
    take(data_array(0x30, 0xC), data_array(0x80, 0xC), data_array(0x140, 0x418), data_array(0xC00, 8))
    take(data_array(1, 0xA0))            # 55: recorded animations
    take(4)                              # 57: object placement
    # 58: AI (K ai_allocate_game_state)
    take(0x374, 2 * 0x1C)
    take(data_array(0x100, 0x888), 100 * 0x10, 0x3C + 0x400 * 4 + 0x100 * (4 + 0xC))
    take(data_array(32, 0x34), 5 * 0x50)
    take(data_array(0x100, 0xC4), data_array(0x400, 0x3C), data_array(0x64, 0x124))
    take(data_array(335, 0x98), data_array(100, 0x38))
    take(0x20, data_array(20, 0x50), data_array(20, 0xBC), data_array(15, 0x484))
    take(data_array(0x28, 0xD4), data_array(10, 0x8C))
    take(2 * 0x7DC, data_array(15, 0x54), 0x10, data_array(10, 0x28), 0x24)
    take(4, 2000 * 4)                    # 59: the physics word, the scenery map
    take(512 // 8)                       # 63: machine portals
    take(0x204)                          # 64: interpolators
    take(4)                              # 66: the checkpoint sequence
    return order


def bytes_taken():
    return sum(size for size, video in blocks() if not video)


def video_bytes_taken():
    return sum(size for size, video in blocks() if video)


def checksum():
    """K crc32_add_bytes over each block's size, from -1 and not inverted"""
    data = b"".join(size.to_bytes(4, "little") for size, video in blocks())
    return ~zlib.crc32(data, 0) & 0xFFFFFFFF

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
    assert re.search(r"game state at 82d47000, the game's globals at 82d4828c, checksum [0-9a-f]{8}, (\d+) bytes taken, (\d+) of video", text), text
    taken = int(re.search(r"(\d+) bytes taken", text).group(1))
    assert taken == bytes_taken(), text
    video = int(re.search(r"(\d+) of video", text).group(1))
    assert video == video_bytes_taken(), text
    assert f"checksum {checksum():08x}," in text, text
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
