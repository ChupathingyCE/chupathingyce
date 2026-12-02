# SPDX-FileCopyrightText: 2026 BirchWoodGod
# SPDX-FileCopyrightText: 2026 The Chupathingy contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ragdolls (port/linux/game/ragdolls.c, display.ragdolls) and Jolt Physics
(port/third_party/jolt, port/linux/game/physics_jolt.cpp), with a build and
the stock maps (HALO_DETERMINISM_BINARY, HALO_DETERMINISM_MAPS, as
tools/test_determinism.py; the maps runner's nightly): Blood Gulch with two
split screen players, the second killed every four seconds
(debug.network_test_kill): a game recorded with ragdolls off replays tick
for tick with them on (and ragdolls are made), and one recorded on replays
with them off.
"""
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))


def test_ragdolls_on_and_off_replay_alike(tmp_path):
    """the same game, ragdolls off and on: identical tick for tick"""
    import pytest
    import test_determinism as determinism

    binary = os.environ.get("HALO_DETERMINISM_BINARY")
    maps = os.environ.get("HALO_DETERMINISM_MAPS")
    if not binary or not maps or not os.path.exists(binary) or \
            not os.path.exists(os.path.join(maps, f"{determinism.DEFAULT_MAP}.map")):
        pytest.skip("no build or maps (HALO_DETERMINISM_BINARY, HALO_DETERMINISM_MAPS)")
    work = str(tmp_path)
    # (two split screen players, the host killing the second every four
    # seconds on the game's clock: deaths for ragdolls to be made of)
    deaths = {"HALO_NETWORK_TEST_KILL": "4"}
    off = {"HALO_RAGDOLLS": "false", **deaths}
    on = {"HALO_RAGDOLLS": "true", "HALO_RAGDOLLS_DEBUG": "1", **deaths}
    ticks = determinism.DEFAULT_TICKS
    game_map = determinism.DEFAULT_MAP
    players = 2
    inputs_off = os.path.join(work, "off.bin")
    inputs_on = os.path.join(work, "on.bin")
    runs = {
        "record-off": determinism.play(binary, maps, work, "record-off", "record", inputs_off, game_map, ticks, 1, players,
                                       extra_env=off),
        "replay-on": determinism.play(binary, maps, work, "replay-on", "replay", inputs_off, game_map, ticks, 1, players,
                                      extra_env=on),
        "record-on": determinism.play(binary, maps, work, "record-on", "record", inputs_on, game_map, ticks, 1, players,
                                      extra_env=on),
        "replay-off": determinism.play(binary, maps, work, "replay-off", "replay", inputs_on, game_map, ticks, 1, players,
                                       extra_env=off),
    }
    hashes = {name: determinism.read_hashes(path) for name, path in runs.items()}
    with open(os.path.join(work, "replay-on", "out.log"), errors="replace") as output:
        assert re.search(r"ragdolls: \S+ \(\S+\) started", output.read()), "no ragdoll was made"
    problems = determinism.compare("record-off", hashes["record-off"], "replay-on", hashes["replay-on"])
    problems += determinism.compare("record-on", hashes["record-on"], "replay-off", hashes["replay-off"])
    assert not problems, "\n".join(problems)
