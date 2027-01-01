# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Halo 2's animation state on objects in the headless run
(source/animations/animation_state_halo2.c,
source/units/unit_animation_halo2.c).

Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648) is the
map: an object with a graph gets its s_animation_state initialized at
creation (K object_creation.cpp), a biped's tick asks for its mode's idle or
the move set of its control's direction (K biped_apply_physics_movement,
biped_choose_movement_animation), the unit changes its base animation when
Kirk's lists allow it (K unit_animation_advance_channels) and the state
advances its channels each tick; a weapon drawn sets the state's weapon
names (K unit_animation_set_weapon).

HALO_H2_ENGINE_ANIMATION_TRACE writes a line per biped per tick: the base
channel's graph, clip and the clip's name, frame and rate, the state's mode
and set, the slow stride's clip and the movement blend, the position;
"end N lines hash X" closes it. The names are string ids, read here from the
map by tools/tag_diff.py. The checks:

- Lockout's player stands in combat:rifle:idle, its frame counting up, and
  walks a path in move_front, then move_right, then stands in idle again;
- MCC's 01b_spacestation (with HALO_H2_MCC_MAPS), with marines and
  Covenant placed on the atrium floor: every biped has a base clip from its
  own graph in the combat mode, the armed ones with their weapon's class;
- each trace is the same over two runs.

Needs HALO_H2_XBOX_MAPS (or ~/halo-maps/maps_halo2_xbox) and a built
binary; skips without them.
"""

import os
import re

import test_halo2_engine_ai as ai
import test_halo2_engine_main as engine
import test_halo2_engine_units as units

LINE = re.compile(r"(\d+) biped (\d+) graph (-?\d+) clip (-?\d+) (-?\d+) name ([0-9a-f]+) frame (\S+) rate (\S+) "
                  r"mode ([0-9a-f]+) set ([0-9a-f]+) slow (-?\d+) blend (\S+) at (\S+) (\S+) (\S+)")
END = re.compile(r"end (\d+) lines hash ([0-9a-f]{8})")
LOG = re.compile(r"halo2 animation: trace (\d+) lines, hash ([0-9a-f]{8})")


def trace(tmp_path, name, ticks, extra=None, mcc=False):
    path = tmp_path / "animation.txt"
    env = {"HALO_H2_ENGINE_ANIMATION_TRACE": str(path)}
    env.update(extra or {})
    output, _ = ai.run(tmp_path, name, ticks, env, mcc=mcc)
    lines = path.read_text().splitlines()
    end = END.fullmatch(lines[-1])
    assert end and int(end[1]) == len(lines) - 1
    assert LOG.search(output).groups() == end.groups()
    rows = []
    for line in lines[:-1]:
        match = LINE.fullmatch(line)
        assert match, line
        rows.append({"tick": int(match[1]), "biped": int(match[2]), "graph": int(match[3]),
                     "clip": (int(match[4]), int(match[5])), "name": int(match[6], 16), "frame": float(match[7]),
                     "rate": float(match[8]), "mode": int(match[9], 16), "set": int(match[10], 16),
                     "slow": int(match[11]), "at": tuple(float(v) for v in match.group(13, 14, 15))})
    return rows, end[2]


def twice(tmp_path, name, ticks, extra=None, mcc=False):
    runs = [trace(tmp_path / str(run), name, ticks, extra, mcc) for run in range(2)]
    assert runs[0] == runs[1]
    return runs[0][0]


def xbox_strings():
    from tag_diff import H2Xbox
    return H2Xbox(str(engine.MAPS), "lockout")


def test_lockout_player_idles(tmp_path):
    rows = twice(tmp_path, "lockout", 60)
    strings = xbox_strings()
    assert len(rows) == 60 and len({row["biped"] for row in rows}) == 1
    for row in rows:
        assert strings.string(row["name"]) == "combat:rifle:idle"
        assert (strings.string(row["mode"]), strings.string(row["set"])) == ("combat", "idle")
        assert row["clip"][1] >= 0 and row["rate"] == 1.0
    # the idle plays a frame a tick, looping
    frames = [row["frame"] for row in rows]
    assert frames[:5] == [1.0, 2.0, 3.0, 4.0, 5.0]


def test_lockout_player_walks(tmp_path):
    rows = twice(tmp_path, "lockout", 150, {"HALO_H2_ENGINE_INPUT": units.PATH})
    strings = xbox_strings()
    sets = []
    for row in rows:
        name = strings.string(row["set"])
        if not sets or sets[-1] != name:
            sets.append(name)
    # stand, forward (north, then east), the left stick's right, stand
    assert sets == ["idle", "move_front", "move_right", "idle"], sets
    walking = [row for row in rows if strings.string(row["set"]) == "move_front"]
    assert all(strings.string(row["name"]) == "combat:rifle:move_front" for row in walking)
    # the slow stride is looked up with the move, and the frames advance by
    # the blended rate
    assert all(row["slow"] >= 0 for row in walking)
    assert walking[-1]["frame"] != walking[0]["frame"]


def test_spacestation_bipeds_animate(tmp_path):
    if not ai.MCC:
        import pytest
        pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
    rows = twice(tmp_path, ai.SPACESTATION, 60, {"HALO_H2_ENGINE_AI_PLACE": ai.FIGHT}, mcc=True)
    from tag_diff import H2Mcc
    strings = H2Mcc(ai.MCC, "01b_spacestation")
    bipeds = {row["biped"] for row in rows}
    assert len(bipeds) >= 10
    classes = set()
    for row in rows:
        name = strings.string(row["name"])
        assert row["clip"][1] >= 0 and name.startswith("combat:"), (row, name)
        assert strings.string(row["mode"]) == "combat"
        classes.add(name.split(":")[1])
    # the placed squads' weapons give their classes
    assert {"pistol", "rifle"} <= classes, classes
    # the awake ones play: a frame a tick
    advancing = {row["biped"] for row in rows if row["tick"] == 59 and row["frame"] > 0.0}
    assert len(advancing) >= 5
