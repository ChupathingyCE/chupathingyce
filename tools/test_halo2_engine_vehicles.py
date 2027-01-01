# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Halo 2's vehicles (source/units/vehicles_halo2.c), headless.

Coagulation's vehicles come from its netgame equipment's vehicle
collections (game_engine_items_halo2.c), made about a second in. Each is a
vehicle object with its physics model's bodies on the seam
(physlib_halo2.c); it falls onto the level and comes to rest. The test reads
the end of the run's "vehicles:" lines: every vehicle has a body and rests,
the human and Covenant ground vehicles stand upright, and two runs agree on
every vehicle's line and on the physics hash.

From Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648):
K/src/vehicles/vehicles.cpp (vehicle_create @0xeeb80, vehicle_on_simulation_tick
@0xefde0), K/src/physics/physlib_component_query_volumes.cpp
(physlib_component_build_vehicle_bodies @0x1d56f0).

The seat test (vehicle_seats_halo2.c, HALO_H2_ENGINE_SEAT_TEST): once a
Warthog rests, the player's biped is stood by its driver's entry marker and
the run logs the yaw that faces it. A second run holds use at that yaw:
the player's unit takes the driver's seat (K player_interaction.cpp
player_evaluate_vehicle_interaction, K unit_object_type.cpp
unit_find_best_seat @0xc8bb0, K unit_actions.cpp unit_action_attach_to_seat
@0xea1f0): its parent is the Warthog, it is in the Warthog's children,
it sits in seat 0 and the Warthog's driver is that unit, the same twice.

Needs HALO_H2_XBOX_MAPS (or ~/halo-maps/maps_halo2_xbox) and a built binary;
skips without them. MCC (HALO_H2_MCC_MAPS): 03a_oldmombasa's placed vehicles
read as vehicles of their types.
"""

import os
import re
from pathlib import Path

import pytest

import test_halo2_engine_main as engine

VEHICLES = re.compile(r"halo2 engine: end: vehicles: (\d+) \((\d+) resting, (\d+) with bodies\)")
VEHICLE = re.compile(r"halo2 engine: end: vehicle ([0-9a-f]{8}): (\S+) type (-?\d+) at (\S+) (\S+) (\S+) "
                     r"up (\S+) (\S+) (\S+), speed (\S+), body (-?\d+), (\w+), parent ([0-9a-f]{8}), "
                     r"driver ([0-9a-f]{8}), gear (-?\d+), engine (\S+)")
SEAT_TEST = re.compile(r"halo2 engine: seat test: player ([0-9a-f]{8}) by vehicle ([0-9a-f]{8}) seat (\d+) "
                       r"at \S+ \S+ \S+, yaw (\S+), vehicle yaw (\S+)")
SEAT = re.compile(r"halo2 engine: end: seat: unit ([0-9a-f]{8}) in vehicle ([0-9a-f]{8}) seat (-?\d+) "
                  r"\(driver ([0-9a-f]{8}), gunner ([0-9a-f]{8})\), (\w+), player ([0-9a-f]{8})")
PHYSICS = re.compile(r"halo2 engine: end: physics: .* hash ([0-9a-f]{8})")
MCC = os.environ.get("HALO_H2_MCC_MAPS")


def run(tmp_path, name, ticks, extra=None):
    if not (engine.MAPS / "coagulation.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    result = engine.run(tmp_path, name, ticks, extra)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    return output


def vehicles(output):
    summary = VEHICLES.search(output)
    assert summary, output[-2000:]
    rows = [match.groups() for match in VEHICLE.finditer(output)]
    assert len(rows) == int(summary.group(1))
    return summary.groups(), rows


def test_vehicles_rest(tmp_path):
    outputs = [run(tmp_path / str(k), "coagulation", 150) for k in range(2)]
    summary, rows = vehicles(outputs[0])
    assert summary == ("6", "6", "6")
    kinds = sorted(row[1].rsplit("\\", 1)[-1] for row in rows)
    assert kinds == ["banshee", "banshee", "ghost", "ghost", "warthog", "warthog"]
    for row in rows:
        assert int(row[10]) >= 0 and row[11] == "resting", row
        assert float(row[8]) > 0.9, row
        assert row[12] == "ffffffff" and row[13] == "ffffffff", row
    # the same run twice: every vehicle's line and the physics hash
    assert vehicles(outputs[1]) == (summary, rows)
    assert PHYSICS.search(outputs[0]).group(1) == PHYSICS.search(outputs[1]).group(1)


def test_mcc_vehicles(tmp_path):
    if not MCC or not (Path(MCC) / "03a_oldmombasa.map").exists():
        pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
    link = tmp_path / "data" / "maps_halo2_mcc"
    link.parent.mkdir(parents=True, exist_ok=True)
    link.symlink_to(Path(MCC), target_is_directory=True)
    summary, rows = vehicles(run(tmp_path, "d:\\maps_halo2_mcc\\03a_oldmombasa.map", 60))
    assert int(summary[0]) > 0
    assert all(row[2] == "6" for row in rows)  # the level's turrets: no drive


def test_player_enters_driver_seat(tmp_path):
    seat_test = {"HALO_H2_ENGINE_SEAT_TEST": "warthog"}
    placed = SEAT_TEST.search(run(tmp_path / "place", "coagulation", 100, seat_test))
    assert placed, "the seat test stood no player by a Warthog"
    unit, vehicle, seat, yaw, vehicle_yaw = placed.groups()
    assert seat == "0"
    # stand there, then hold use (the interaction flags' use held bit) facing the entry marker
    extra = dict(seat_test, HALO_H2_ENGINE_INPUT=f"110 {yaw} 0 0 0 0 0 0;40 {yaw} 0 0 0 0 0 2")
    outputs = [run(tmp_path / str(k), "coagulation", 150, extra) for k in range(2)]
    seats = [[match.groups() for match in SEAT.finditer(output)] for output in outputs]
    assert len(seats[0]) == 1, outputs[0][-2000:]
    rider, parent, seat_index, driver, gunner, linked, player = seats[0][0]
    assert (rider, parent, seat_index, driver) == (unit, vehicle, "0", unit)
    assert linked == "linked" and player != "ffffffff"
    rows = {row[0]: row for row in vehicles(outputs[0])[1]}
    assert rows[vehicle][13] == unit  # the vehicle's line names its driver
    # the same run twice
    assert seats[1] == seats[0]
    assert vehicles(outputs[1]) == vehicles(outputs[0])
    assert PHYSICS.search(outputs[0]).group(1) == PHYSICS.search(outputs[1]).group(1)


@pytest.mark.xfail(reason="the Warthog's wheel markers sit above the ground its hull rests on, so no friction point "
                          "touches (the render model's node 0 stands 0.42 above the body's origin); see PROGRESS-S5g",
                   strict=True)
def test_throttle_drives_warthog(tmp_path):
    seat_test = {"HALO_H2_ENGINE_SEAT_TEST": "warthog"}
    placed = SEAT_TEST.search(run(tmp_path / "place", "coagulation", 100, seat_test))
    assert placed
    unit, vehicle, seat, yaw, vehicle_yaw = placed.groups()
    # get in, face along the Warthog, then full throttle for 100 ticks
    extra = dict(seat_test, HALO_H2_ENGINE_INPUT=f"110 {yaw} 0 0 0 0 0 0;10 {yaw} 0 0 0 0 0 2;"
                                                 f"20 {vehicle_yaw} 0 0 0 0 0 0;100 {vehicle_yaw} 0 1 0 0 0 0")
    outputs = [run(tmp_path / str(k), "coagulation", 240, extra) for k in range(2)]
    start = {row[0]: row for row in vehicles(run(tmp_path / "rest", "coagulation", 100))[1]}[vehicle]
    end = {row[0]: row for row in vehicles(outputs[0])[1]}[vehicle]
    moved = ((float(end[3]) - float(start[3])) ** 2 + (float(end[4]) - float(start[4])) ** 2) ** 0.5
    assert moved > 2.0, (start, end)
    assert vehicles(outputs[1]) == vehicles(outputs[0])
