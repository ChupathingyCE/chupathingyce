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
    # in free for all a side of its own, its roster index (K
    # session_player_table_build_entry @0x6e910); connected (bit 0) and its
    # first spawn done
    assert int(index, 16) & 0xFFFF == 0
    assert (user, controller, team) == (0, 0, 0)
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


BIPED = re.compile(r"end: player ([0-9a-f]{8})'s biped: at (\S+) (\S+) (\S+), velocity (\S+) (\S+) (\S+), "
                   r"forward (\S+) (\S+), mode (\d+), (airborne|grounded) (\d+), ground (\S+) (\S+) (\S+)")
PHYSICS = re.compile(r"end: physics: (\d+) components, (\d+) bodies \((\d+) moving, (\d+) awake\), hash ([0-9a-f]+)")
# the start's floor: start 37 stands 0.19 above it
LOCKOUT_FLOOR = -10.4
# a walk: stand, down the ramp to the north, east along the lower floor,
# back west, stand
PATH = "30 0 0 0 0;45 1.5708 0 1 0;30 0 0 1 0;20 0 0 0 -1;25 3.1416 0 0 0"


def biped(output):
    values = BIPED.search(output).groups()
    return {"at": tuple(float(v) for v in values[1:4]), "velocity": tuple(float(v) for v in values[4:7]),
            "forward": (float(values[7]), float(values[8])), "mode": int(values[9]),
            "grounded": values[10] == "grounded", "airborne_ticks": int(values[11]),
            "ground": tuple(float(v) for v in values[12:15])}


def player_settings():
    """the globals' player settings (K s_physics_movement_settings at
    player_information): forward, backward, sideways, acceleration"""
    import struct
    from test_halo2_engine_objects import Map
    game_map = Map(engine.MAPS / "lockout.map")
    globals_tag = next(address for group, address in game_map.tags.values() if group == 0x6D617467)
    settings = game_map.u("I", globals_tag + 0x134)
    return [game_map.u("f", settings + offset) for offset in (0x2C, 0x30, 0x34, 0x38)]


def test_biped_stands(tmp_path):
    # no input: the biped settles on the floor under the start and stays
    output = lockout(tmp_path, 60)
    state = biped(output)
    assert state["mode"] == 1 and state["grounded"]
    assert math.isclose(state["at"][2], LOCKOUT_FLOOR, abs_tol=0.02)
    assert all(abs(v) < 1e-3 for v in state["velocity"])
    assert state["ground"] == (0.0, 0.0, 1.0)


def test_biped_speed_from_the_globals(tmp_path):
    # from standing, north at full throttle (the open way: down the ramp):
    # the speed grows by the settings' acceleration each tick up to their
    # forward speed, along the ground (K character_physics_set_walking_input,
    # compute_walking_velocity)
    forward, _, _, acceleration = player_settings()
    for ticks in (3, 20):
        # (the start stands 0.19 above the floor: the first second settles)
        output = lockout(tmp_path / str(ticks), 30 + ticks,
                         {"HALO_H2_ENGINE_INPUT": f"30 1.5708 0 0 0;{ticks} 1.5708 0 1 0"})
        state = biped(output)
        speed = math.sqrt(sum(v * v for v in state["velocity"]))
        want = min(forward, acceleration * ticks / 30.0)
        assert math.isclose(speed, want, abs_tol=2e-3), (ticks, state, forward, acceleration)
        assert abs(state["velocity"][0]) < 1e-3 and state["velocity"][1] > 0.0
        assert state["grounded"]


def test_biped_walks_a_path(tmp_path):
    runs = []
    for run in range(2):
        output = lockout(tmp_path / str(run), 150, {"HALO_H2_ENGINE_INPUT": PATH})
        runs.append((biped(output), PHYSICS.search(output).group(5), PLAYERS.search(output).group(4)))
    state = runs[0][0]
    # the same walk twice: the same place and the same physics and players
    assert runs[0] == runs[1]
    start = [float(v) for v in START.search(output).groups()[1:]]
    # it went somewhere (north down the ramp), stands on the ground at the
    # end, and never fell through the floor: the lower floor is a ramp's
    # height below the start's
    assert state["at"][1] > 2.0
    assert state["grounded"] and state["mode"] == 1
    assert state["at"][2] > LOCKOUT_FLOOR - 2.5
    assert math.isclose(start[2], state["at"][2], abs_tol=1e-6)
    # facing the last line's yaw
    assert math.isclose(state["forward"][0], -1.0, abs_tol=1e-3)


GRENADES = re.compile(r"halo2 grenades: (\d+) requests, (\d+) started, (\d+) created, (\d+) thrown, refused (\d+) empty "
                      r"(\d+) animation; projectiles: (\d+) bounces, (\d+) fuses, (\d+) detonations \((\d+) effects\), "
                      r"(\d+) blasts")
THROWN = re.compile(r"halo2 grenades: last thrown \(object [0-9a-f]{8}\) at game time (\d+) from (\S+) (\S+) (\S+) at "
                    r"(\S+) (\S+) (\S+); last detonation at game time (\d+) at (\S+) (\S+) (\S+)")
INVENTORY = re.compile(r"end: player \S+'s weapons: .*, grenades (\d+) (\d+)")
# the multiplayer Master Chief's unit grenade velocity (K unit_action_release_grenade: a player's
# throw leaves along the aim at the unit's grenade_velocity)
CHIEF_GRENADE_SPEED = 10.0


@pytest.mark.parametrize("name", ["lockout", "coagulation"])
def test_player_throws_a_grenade(tmp_path, name):
    """The grenade button asks the unit for a throw (K player_perform_action_requests:
    _unit_request_throw_grenade); the unit plays the throw, makes the grenade in its hand on the
    second tick and lets it go at the release event (K unit_action_throw_grenade_update, @retail
    0xe8380), taking one of its two starting frags. The frag leaves along the aim at the unit's
    grenade speed, bounces (K projectile material responses), starts its fuse on the floor and
    detonates: its effect and its blast (K projectile_trigger_explosion @retail 0xfc330). The same
    over two runs, on two Xbox maps."""
    if not (engine.MAPS / f"{name}.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    yaw, pitch = (1.5708 if name == "lockout" else 0.0), 0.3
    script = f"30 {yaw} 0 0 0;1 {yaw} {pitch} 0 0 0x4000000;209 {yaw} {pitch} 0 0"
    runs = []
    for run in range(2):
        result = engine.run(tmp_path / str(run), name, 240, {"HALO_H2_ENGINE_INPUT": script})
        output = result.stdout + result.stderr
        assert result.returncode == 0, output[-2000:]
        runs.append(output)
    counts = [int(v) for v in GRENADES.search(runs[0]).groups()]
    requests, started, created, thrown, empty, animation, bounces, fuses, detonations, effects, blasts = counts
    # a button held for one tick: one request, one throw
    assert (requests, started, created, thrown, empty, animation) == (1, 1, 1, 1, 0, 0), counts
    assert bounces >= 1 and fuses == 1 and detonations == 1 and effects == 1 and blasts == 1, counts
    assert INVENTORY.search(runs[0]).groups() == ("1", "0")
    thrown_line = [float(v) for v in THROWN.search(runs[0]).groups()]
    velocity = thrown_line[4:7]
    speed = math.sqrt(sum(v * v for v in velocity))
    assert math.isclose(speed, CHIEF_GRENADE_SPEED, abs_tol=1e-3), thrown_line
    assert math.isclose(velocity[2] / speed, math.sin(pitch), abs_tol=1e-3), thrown_line
    assert math.isclose(math.atan2(velocity[1], velocity[0]), yaw, abs_tol=1e-3), thrown_line
    # released before it went off, and it went off where it came down
    assert thrown_line[0] < thrown_line[7]
    # the same twice
    assert GRENADES.search(runs[1]).groups() == GRENADES.search(runs[0]).groups()
    assert THROWN.search(runs[1]).groups() == THROWN.search(runs[0]).groups()
