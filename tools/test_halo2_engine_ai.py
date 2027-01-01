# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Halo 2's AI in the headless run (source/ai/ai_*_halo2.c).

Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
K/src/ai) is the map: the scenario's squads are placed (K squad_spawn,
ai_place), each actor gets its unit as a biped, and each tick the actors
look and listen (K actor_perception: sight from the head marker through
the level's collision, the units' constant sounds and heard gunfire), pick
a target and run the behavior root (idle, combat, the ranged attack). The
squads' units take their characters' model variants (K
actor_choose_character_variant), else the model's default.

HALO_H2_ENGINE_AI_PLACE places squads by name ("name[:team],...", the team
an override to make an encounter where the map has none), and
HALO_H2_ENGINE_AI_TRACE writes a line per awake actor per tick: the
actor, its squad and team, its behavior stack, target, alertness, fire
state, position, weapon, rounds and vitality; then each projectile in
flight and the shot and hit totals; ending with "end N lines hash X".
"ally=A-B" in the list makes the alliance a script's ai_allegiance would. The checks:

- 01a_tutorial's squads load and its startup script's ai_place spawns one;
- the trace is the same over two runs (fixed seed and input);
- on MCC's 01b_spacestation (with HALO_H2_MCC_MAPS) marines and Covenant
  on the atrium floor, armed from their characters, notice each other (the
  atrium's low walls block most sight lines, so the Covenant first hear the
  marines' shots), go to combat and fire S5e's weapons; the trace has the projectiles in
  flight and the shot and hit counts each tick, the same over two runs;
- no actor is traced with its unit's body at zero: a unit that dies is let
  go by its actor (K unit_on_death);
- with a Covenant squad out of range on the back balcony, an actor in the
  ranged attack walks in: its biped moves by its move animation's frame
  movement (K character_physics_initialize_movement_input), the same over
  two runs.

Needs HALO_H2_XBOX_MAPS (or ~/halo-maps/maps_halo2_xbox) and a built
binary; skips without them.
"""

import os
import re
from pathlib import Path

import pytest

import test_halo2_engine_main as engine

STATE = re.compile(r"halo2 ai: active, enabled, (\d+) squads, (\d+) actors \((\d+) awake\), (\d+) props")
COUNTS = re.compile(r"halo2 ai: (\d+) squads spawned, (\d+) actors created \((\d+) failed\), (\d+) weapons given, "
                    r"(\d+) sight checks \((\d+) traces\), (\d+) noticed, (\d+) decisions, (\d+) behavior changes, "
                    r"(\d+) shots")
TRACE_LOG = re.compile(r"halo2 ai: trace (\d+) lines, hash ([0-9a-f]{8})")
LINE = re.compile(r"(\d+) actor (\d+) squad (\d+) team (-?\d+) behavior (-?\d+)/(-?\d+)/(-?\d+) target (-?\d+) (-?\d+) "
                  r"alert (\d+) fire (\d+) at (\S+) (\S+) (\S+) weapon (-?\d+) rounds (-?\d+) (-?\d+) "
                  r"vitality (\S+) (\S+)")
PROJECTILE = re.compile(r"(\d+) projectile (\d+) at (\S+) (\S+) (\S+) velocity (\S+) (\S+) (\S+)")
SHOTS = re.compile(r"(\d+) projectiles shots (\d+) hits (\d+) (\d+)")
END = re.compile(r"end (\d+) lines hash ([0-9a-f]{8})")
# K ai_behavior ids: _behavior_top, combat, ranged_attack, default
TOP, COMBAT, RANGED, DEFAULT = 1, 0xE, 0xF, 0x68
# K k_actor_combat_alertness
COMBAT_ALERT = 7
MCC = os.environ.get("HALO_H2_MCC_MAPS")
SPACESTATION = "d:\\maps_halo2_mcc\\01b_spacestation.map"
# the player's team and the humans allied (the level's scripts do it after
# the opening cutscene), then marines and Covenant on the atrium's floor
FIGHT = "ally=1-2,atr2_hum_floor_mar,atr2_cov_floor_elt,atr2_cov_floor_grt"
# the marines, the elite behind the left stairs and the grunts on the back
# balcony: a grunt is out of range of the marines and walks in
WALK = "ally=1-2,atr2_hum_floor_mar,atr2_cov_lstair_rear_elt,atr2_cov_bbalcony_grt"


def run(tmp_path, name, ticks, extra=None, mcc=False):
    if not (engine.MAPS / "01a_tutorial.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    if mcc:
        if not MCC or not (Path(MCC) / "01b_spacestation.map").exists():
            pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
        link = tmp_path / "data" / "maps_halo2_mcc"
        link.parent.mkdir(parents=True, exist_ok=True)
        if not link.exists():
            link.symlink_to(Path(MCC), target_is_directory=True)
    trace = tmp_path / "trace.txt"
    env = {"HALO_H2_ENGINE_AI_TRACE": str(trace)}
    env.update(extra or {})
    result = engine.run(tmp_path, name, ticks, env)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    lines = trace.read_text().splitlines() if trace.exists() else []
    return output, lines


def check_trace(output, lines, ticks):
    count, digest = TRACE_LOG.search(output).groups()
    assert lines, "no trace file"
    end = END.fullmatch(lines[-1])
    assert end and end.groups() == (count, digest)
    assert len(lines) - 1 == int(count)
    rows, projectiles, shots = [], [], []
    for line in lines[:-1]:
        match = LINE.fullmatch(line) or PROJECTILE.fullmatch(line) or SHOTS.fullmatch(line)
        assert match, line
        (rows if match.re is LINE else projectiles if match.re is PROJECTILE else shots).append(match.groups())
    # the ticks in order, each under the run's count, every position real
    times = [int(row[0]) for row in rows]
    assert times == sorted(times) and times[-1] < ticks
    assert all(abs(float(value)) < 5000.0 for row in rows for value in row[11:14])
    # the behavior root is always the top
    assert all(int(row[4]) == TOP for row in rows)
    # a shots line closes each tick with awake actors
    assert len(shots) == len(set(times))
    return rows, projectiles, shots


def test_tutorial_squads(tmp_path):
    output, lines = run(tmp_path / "a", "01a_tutorial", 300)
    squads, actors, awake, _ = map(int, STATE.search(output).groups())
    spawned, created, failed = map(int, COUNTS.search(output).groups()[:3])
    # 01a's six squads; its startup script places one marine (ai_place)
    assert squads == 6
    assert (spawned, created, failed) == (1, 1, 0) and actors == awake == 1
    assert "stub ai_spawn " not in output and "stub ai_get_unit" not in output
    rows, projectiles, _ = check_trace(output, lines, 300)
    assert not projectiles
    # a friendly alone: idle, not alert, no target
    assert {(int(row[5]), int(row[6]), int(row[7])) for row in rows} == {(DEFAULT, 2, -1)}
    again, lines_again = run(tmp_path / "b", "01a_tutorial", 300)
    assert lines_again == lines


def test_tutorial_placed_encounter_is_stable(tmp_path):
    # two squads set against each other (atr1_mar as the Covenant's team)
    extra = {"HALO_H2_ENGINE_AI_PLACE": "atr1_mar:3,mid_mar"}
    output, lines = run(tmp_path / "a", "01a_tutorial", 600, extra)
    assert "halo2 ai: placed 2 squads from HALO_H2_ENGINE_AI_PLACE" in output
    counts = list(map(int, COUNTS.search(output).groups()))
    # the two squads and the script's marine; sight traced through the level
    assert counts[0] == 3 and counts[1] >= 3 and counts[2] == 0
    assert counts[5] > 0
    rows, _, _ = check_trace(output, lines, 600)
    assert {int(row[3]) for row in rows} == {2, 3}
    _, lines_again = run(tmp_path / "b", "01a_tutorial", 600, extra)
    assert lines_again == lines


def test_spacestation_fight(tmp_path):
    output, lines = run(tmp_path / "a", SPACESTATION, 600, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    squads = int(STATE.search(output).group(1))
    counts = list(map(int, COUNTS.search(output).groups()))
    assert squads == 117
    assert "halo2 ai: alliances: 1-2" in output
    # three squads, each actor armed from its character (K
    # actor_initialize_unit_loadout); they see each other and shoot
    assert counts[0] == 3 and counts[2] == 0 and counts[3] == counts[1]
    assert counts[6] > 0 and counts[9] > 0
    rows, projectiles, shots = check_trace(output, lines, 600)
    assert all(int(row[14]) != -1 for row in rows)
    # a unit whose body reaches zero dies, and its actor lets go of it (K
    # unit_on_death @retail 0xcaa60: actor_remove_and_adjust_drops): no
    # actor acts through a dead body
    assert all(float(row[17]) > 0.0 for row in rows)
    last = [row for row in rows if int(row[0]) == int(rows[-1][0])]
    fighting = [row for row in last if int(row[5]) == COMBAT and int(row[6]) == RANGED]
    assert fighting and all(int(row[9]) == COMBAT_ALERT and int(row[7]) != -1 for row in fighting)
    assert {int(row[3]) for row in fighting} == {2, 3}
    # projectiles from S5e's weapons fly and hit (K weapons don't spend an
    # actor's rounds: the magazines stay full)
    assert projectiles and int(shots[-1][1]) > 0
    assert int(shots[-1][2]) + int(shots[-1][3]) > 0
    _, lines_again = run(tmp_path / "b", SPACESTATION, 600, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    assert lines_again == lines


def test_spacestation_actor_walks(tmp_path):
    # a biped without player speeds moves by its base animation: the
    # ranged attack's throttle asks for move_front, whose frames carry it
    runs = [run(tmp_path / name, SPACESTATION, 300, {"HALO_H2_ENGINE_AI_PLACE": WALK}, mcc=True) for name in "ab"]
    assert runs[0][1] == runs[1][1]
    output, lines = runs[0]
    rows, _, _ = check_trace(output, lines, 300)
    tracks = {}
    for row in rows:
        tracks.setdefault(int(row[1]), []).append((int(row[5]), int(row[6]), float(row[11]), float(row[12])))
    walked = []
    for actor, track in tracks.items():
        first, last = track[0], track[-1]
        distance = ((last[2] - first[2]) ** 2 + (last[3] - first[3]) ** 2) ** 0.5
        if distance > 1.0:
            walked.append(actor)
            # it walked in the ranged attack, each tick's step no longer
            # than a run's
            assert any(behavior == (COMBAT, RANGED) for behavior in ((t[0], t[1]) for t in track))
            steps = [((b[2] - a[2]) ** 2 + (b[3] - a[3]) ** 2) ** 0.5 for a, b in zip(track, track[1:])]
            assert max(steps) < 0.5
    assert walked, tracks


BIPED = re.compile(r"end: player [0-9a-f]{8}'s biped: at (\S+) (\S+) (\S+),")


def test_spacestation_bipeds_have_bodies(tmp_path):
    # MCC's biped pills are 0x70 (the Xbox's 0x50): read at MCC's offsets,
    # every living biped gets its character body, and the player walks
    output, _ = run(tmp_path, SPACESTATION, 300, {"HALO_H2_ENGINE_INPUT": "300 0 0 1 0"}, mcc=True)
    start = BIPED.search(output)
    assert start
    x, y, _ = map(float, start.groups())
    # the player's start on 01b is 60.49 -9.18; forward for ten seconds
    assert ((x - 60.49) ** 2 + (y + 9.18) ** 2) ** 0.5 > 5.0
