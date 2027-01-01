"""Halo 2's players and units in the headless run (kind 1:
source/game/players_halo2.c, source/units/units_halo2.c).

The run adds the lobby's one local player to the game's options (K
game_add_players_from_options), which spawns at a Lockout start with the
globals' multiplayer model; HALO_H2_ENGINE_INPUT scripts its controls, a
line or a ';' per held input: "ticks yaw pitch forward left [buttons]
[fire]". The end of the run logs the player's record, its unit and its
control state. Needs HALO_H2_XBOX_MAPS (or ~/halo-maps/maps_halo2_xbox)
and a built binary; skips without them.
"""

import math
import re

import pytest

import test_halo2_engine_main as engine

PLAYERS = re.compile(r"end: players: (\d+) in the game, (\d+) local, machine (-?\d+), hash ([0-9a-f]{8})")
PLAYER = re.compile(r"end: player ([0-9a-f]{8}): user (-?\d+), controller (-?\d+), team (-?\d+), "
                    r"colors (-?\d+) (-?\d+) (-?\d+) (-?\d+), flags ([0-9a-f]{8}), spawns (\d+), unit ([0-9a-f]{8})")
UNIT = re.compile(r"end: player ([0-9a-f]{8})'s unit: controlled by ([0-9a-f]{8}), team (-?\d+), state ([0-9a-f]{8}), "
                  r"facing (\S+) (\S+) (\S+), throttle (\S+) (\S+)")
CONTROL = re.compile(r"end: player ([0-9a-f]{8})'s control: unit ([0-9a-f]{8}), yaw (\S+), pitch (\S+), "
                     r"pitch limits (\S+) (\S+)")
START = re.compile(r"end: player 0 at start (\d+): biped at (\S+) (\S+) (\S+)")
# K player_control_view.cpp k_view_pitch_limit (85.5 degrees)
PITCH_LIMIT = math.radians(85.5)


def lockout(tmp_path, ticks, extra=None):
    path = engine.MAPS / "lockout.map"
    if not path.exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    result = engine.run(tmp_path, "lockout", ticks, extra)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    return output


def test_player_record(tmp_path):
    output = lockout(tmp_path, 30)
    count, local, machine, _ = PLAYERS.search(output).groups()
    # one player, local, on machine 0 (K players_set_local_machine)
    assert (int(count), int(local), int(machine)) == (1, 1, 0)
    player = PLAYER.search(output).groups()
    index, user, controller, team = player[0], int(player[1]), int(player[2]), int(player[3])
    # slot 0 of the players' array (its salt in the top half), user 0 and
    # controller 0 (K player_set_local_user, player_update_controller_binding),
    # no team in free for all; connected (bit 0) and its first spawn done
    assert int(index, 16) & 0xFFFF == 0
    assert (user, controller, team) == (0, 0, -1)
    assert int(player[8], 16) & 1
    assert int(player[9]) == 1
    # the player's unit is the spawned biped, controlled by the player and
    # active (K player_set_unit, unit_set_active)
    unit = UNIT.search(output).groups()
    assert unit[0] == index and unit[1] == index
    assert int(unit[3], 16) & 3 == 3
    control = CONTROL.search(output).groups()
    assert control[1] == player[10]
    assert math.isclose(float(control[5]), PITCH_LIMIT, abs_tol=1e-4)
    assert math.isclose(float(control[4]), -PITCH_LIMIT, abs_tol=1e-4)


def test_scripted_input(tmp_path):
    output = lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": "30 0.5 0 1 0;30 1.0 0.2 0 1"})
    unit = UNIT.search(output).groups()
    control = CONTROL.search(output).groups()
    # the last line holds: the control state's yaw and pitch, and the unit's
    # facing goal the level part of the aim, its throttle the movement
    assert (float(control[2]), float(control[3])) == (1.0, 0.2)
    facing = [float(value) for value in unit[4:7]]
    assert math.isclose(facing[0], math.cos(1.0), abs_tol=1e-4)
    assert math.isclose(facing[1], math.sin(1.0), abs_tol=1e-4)
    assert facing[2] == 0.0
    assert (float(unit[7]), float(unit[8])) == (0.0, 1.0)


def test_same_twice(tmp_path):
    hashes = []
    for run in range(2):
        output = lockout(tmp_path / str(run), 60, {"HALO_H2_ENGINE_INPUT": "20 0.3 0 1 0;40 -0.7 -0.1 0.5 -0.5"})
        hashes.append((PLAYERS.search(output).group(4), START.search(output).groups()))
    assert hashes[0] == hashes[1]
