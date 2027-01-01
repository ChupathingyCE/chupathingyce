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
