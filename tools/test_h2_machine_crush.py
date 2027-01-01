"""A Halo 2 machine that crushes a player kills them without halting (#4868).

A machine with an "apply collision damage scale" (Waterworks' crusher,
Triplicate's train, Terminal's trains) kills the units its moving collision
meets (port/linux/game/halo2/h2_machine_riders.c, machine_collision_damage).
Halo 2 credits that damage to the machine's own owner, which a level's
machine does not have (halo2-decompiled 3768648,
src/weapons/impact_damage_events.cpp:319, havok_collision_apply_transferred_damage
@retail 0x1da6d0; src/weapons/damage.cpp:643, object_get_damage_owner @retail
0xd66d0), so the kill is passed NONE for its player. player_get(NONE) halts
the game: damage_kill_object_for_player must take NONE as no one's kill,
and every caller that may hand it NONE must be one it takes.

The last test plays it: with a --halo2 build and the maps
(HALO_TEST_GAME, HALO_TEST_H2_MAPS - MCC's - and HALO_TEST_HALO_MAPS), a
player stood on Triplicate's track at x 20 y -5 is run over by the train and
dies with no halt. Skipped without them; everything is written in a
temporary folder.

SPDX-FileCopyrightText: 2026 The Chupathingy contributors
SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
"""

import os
import queue
import re
import subprocess
import tempfile
import threading
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
DAMAGE = ROOT / "source" / "objects" / "damage.c"
RIDERS = ROOT / "port" / "linux" / "game" / "halo2" / "h2_machine_riders.c"
GAME = os.environ.get("HALO_TEST_GAME", "")
H2_MAPS = os.environ.get("HALO_TEST_H2_MAPS", "")
HALO_MAPS = os.environ.get("HALO_TEST_HALO_MAPS", "")
need_game = pytest.mark.skipif(not (GAME and H2_MAPS and HALO_MAPS),
                               reason="HALO_TEST_GAME, HALO_TEST_H2_MAPS and HALO_TEST_HALO_MAPS not given")


def without_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: " " * len(m.group(0)), text, flags=re.S)
    return re.sub(r"//[^\n]*", lambda m: " " * len(m.group(0)), text)


def body_of(text, name):
    found = re.search(r"^[A-Za-z_][^;\n]*?\b" + name + r"\s*\(\s*\n[^;{]*?\)\s*\{.*?^\}", text, re.M | re.S)
    assert found, name
    return found.group(0)


def test_kill_for_player_takes_no_player():
    body = without_comments(body_of(DAMAGE.read_text(errors="replace"), "damage_kill_object_for_player"))
    gets = [m.start() for m in re.finditer(r"\bplayer_get\s*\(", body)]
    assert gets, "damage_kill_object_for_player no longer looks up its player"
    guard = re.search(r"if\s*\(\s*player_index\s*!=\s*NONE\s*\)\s*\{", body)
    assert guard, "damage_kill_object_for_player calls player_get without a NONE guard (#4868)"
    for at in gets:
        assert at > guard.end(), "a player_get before the NONE guard"
    # the kill itself is dealt whether or not there is a player
    cause = body.rfind("object_cause_damage")
    assert cause > guard.end()
    depth = body[guard.end():cause].count("{") - body[guard.end():cause].count("}")
    assert depth < 0, "object_cause_damage is inside the player guard: a machine's crush would kill no one"


def test_machine_crush_still_kills():
    text = without_comments(RIDERS.read_text(errors="replace"))
    body = body_of(text, "machine_collision_damage")
    assert re.search(r"\bdamage_kill_object_for_player\s*\(\s*iterator\.index\s*,\s*NONE\s*\)", body)


def test_no_unguarded_none_kill_elsewhere():
    """A literal NONE player given to a kill: only damage_kill_object_for_player
    takes it; network_damage_host_kill_for_player's callers each guard theirs."""
    for path in list((ROOT / "port").rglob("*.c")) + list((ROOT / "source").rglob("*.c")):
        if "host_fuzz" in path.parts:
            continue
        text = without_comments(path.read_text(errors="replace"))
        for m in re.finditer(r"\bnetwork_damage_host_kill_for_player\s*\([^;]*?,\s*NONE\s*\)\s*;", text):
            line = text.count("\n", 0, m.start()) + 1
            raise AssertionError(f"{path.relative_to(ROOT)}:{line}: a host kill for no player")


@need_game
def test_the_train_kills_without_a_halt():
    """the cow catcher's blast is left out (HALO_H2_NO_DAMAGE_PARTS), so the
    machine's own crush is what kills"""
    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        for part in ("home", "save", "logs", "shots", "data"):
            (folder / part).mkdir()
        (folder / "data" / "maps").symlink_to(Path(HALO_MAPS).expanduser().resolve())
        for set_name in ("maps_halo2", "maps_halo2_mcc"):
            (folder / "data" / set_name).symlink_to(Path(H2_MAPS).expanduser().resolve())
        env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(folder / "home"),
            "CFFIXED_USER_HOME": str(folder / "home"),
            "HALO_DATA_ROOT": str(folder / "data"), "HALO_SAVE_ROOT": str(folder / "save"),
            "HALO_LOG_ROOT": str(folder / "logs"), "HALO_SCREENSHOT_DIR": str(folder / "shots"),
            "HALO_NET_ONLINE": "false", "HALO_NET_BROWSER": "http://127.0.0.1:9",
            "HALO_MAP_REPOSITORIES": "http://127.0.0.1:9", "HALO_NET_MAPS_URL": "", "HALO_UPDATE_AUTO": "false",
            "HALO_DISCORD_APPLICATION": "", "HALO_NET_LIST_GAMES": "false", "HALO_NET_REPORT_GAMES": "false",
            "HALO_NET_REPORT_HOSTED": "false", "HALO_NET_REPORT_EVENTS": "false", "HALO_NET_ALLOW_UPNP": "false",
            "HALO_DEDICATED_PUBLIC": "false", "HALO_PACK_MENUS": "halo2", "HALO_LAUNCHER_MODE": "halo2",
            "HALO_NO_AUDIO": "1", "HALO_WINDOW_SIZE": "960x540", "HALO_FULLSCREEN": "false",
            "HALO_NETWORK_TEST": "local:triplicate:slayer", "HALO_H2_MACHINE_RIDE_LOG": "1",
            "HALO_H2_NO_DAMAGE_PARTS": "1", "HALO_TEST_COMMANDS": "L300:@goto 20 -5 5 0;L4000:@exit",
        }
        for display in ("DISPLAY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "XAUTHORITY"):
            if display in os.environ:
                env[display] = os.environ[display]
        process = subprocess.Popen([GAME, "--play"], env=env, cwd=name, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, text=True, errors="replace", bufsize=1)
        output = queue.Queue()
        threading.Thread(target=lambda: [output.put(line) for line in process.stdout] + [output.put(None)],
                         daemon=True).start()
        # (the trains come at their own times: up to 4000 ticks, and once one has
        # killed him 10 seconds more for the death - or the halt, after which
        # the game says nothing more)
        lines, line, deadline = [], None, time.monotonic() + 300
        try:
            while time.monotonic() < deadline:
                try:
                    line = output.get(timeout=1)
                except queue.Empty:
                    continue
                if line is None or "test command at tick 4000" in line or "died at" in line:
                    break
                lines.append(line)
                if "h2 machine damage:" in line:
                    deadline = min(deadline, time.monotonic() + 10)
        finally:
            if process.poll() is None:
                process.kill()
            process.wait()
        if line and "died at" in line:
            lines.append(line)
        debug = folder / "logs" / "debug.txt"
        text = "".join(lines) + (debug.read_text(errors="replace") if debug.exists() else "")
    assert "EXCEPTION halt" not in text, "the machine's kill halted the game (#4868)"
    assert re.search(r"h2 machine damage: \S+ \(\S*spartan\S*\) killed by \S+ \(\S*train\S*\)", text)
    assert re.search(r"players: player 0 died at ", text)
