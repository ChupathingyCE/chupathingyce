"""Halo 2's devices in the headless run (kind 2: source/devices/devices_halo2.c,
K devices.cpp, machine_object_type.cpp, device_control.cpp).

HALO_H2_ENGINE_DEVICE_TRACE writes a line for each device whose state
changed that tick: its power and position with their velocities, each
group's index, value and flags, the device flags, the opening delay, the
position clip's frame and, for a machine, its flags, the door's open ticks
and the last unit that asked it to open; HALO_H2_ENGINE_DEVICE_NODES adds
the object's place and its node 1 in the world.

On MCC's 01b a crewman stands by a door of the station's interior. The
door (an automatic door, K machine_tick) looks for units every fourth tick,
asks its private position group for 1 (K device_group_request_value: the
group takes the changed flag), and moves there by its definition's speed
and acceleration (K device_advance_tick, real_approach_with_acceleration):
the velocity climbs in equal steps to a cap, falls on the way in, and
stops at exactly 1. While the unit stays near, every check puts the close
timer back to -3, so the door stays open. Its position clip's frame follows
the position and the door's node moves with it while the object stays put
(a machine's keyframed bodies follow the nodes; the object doesn't follow
them, K physlib_component_main_rigid_body_movable). Two runs give the
same trace.

On Zanzibar the scenario's one group (the gate, single change) and a
private power group per device and a private position group per device
without one are made (K device_apply_scenario_placement).

Needs HALO_H2_XBOX_MAPS and HALO_H2_MCC_MAPS and a built binary; skips
without them.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
"""

import os
import re
from pathlib import Path

import pytest

import test_halo2_engine_main as engine

MCC = os.environ.get("HALO_H2_MCC_MAPS")
TICKS = 150
TRACE_LOG = re.compile(r"halo2 devices: trace (\d+) lines, hash ([0-9a-f]{8})")
SUMMARY = re.compile(r"halo2 devices: (\d+) groups, (\d+) devices \((\d+) machines\), (\d+) requests, (\d+) opened by units")
LINE = re.compile(
    r"(\d+) object (\d+) type (\d+) tag ([0-9a-f]+) power (\S+) (\S+) group (-?\d+) (\S+) ([0-9a-f]+) "
    r"position (\S+) (\S+) group (-?\d+) (\S+) ([0-9a-f]+) flags ([0-9a-f]+) delay (-?\d+) frame (\S+)"
    r"(?: machine ([0-9a-f]+) open (-?\d+) by (-?\d+))?(?: at (\S+) (\S+) (\S+))?(?: node1 (\S+) (\S+) (\S+))?")

MACHINE = 7
CONTROL = 8
GROUP_PRIVATE = 4
GROUP_CHANGED = 2
GROUP_SINGLE_CHANGE = 1


def run(tmp_path, name, ticks, mcc=False):
    if not engine.binary().exists():
        pytest.skip("needs a built binary")
    if mcc:
        if not MCC or not (Path(MCC) / "01b_spacestation.map").exists():
            pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
        link = tmp_path / "data" / "maps_halo2_mcc"
        link.parent.mkdir(parents=True, exist_ok=True)
        if not link.exists():
            link.symlink_to(Path(MCC), target_is_directory=True)
    elif not (engine.MAPS / "zanzibar.map").exists():
        pytest.skip("needs the Xbox maps")
    trace = tmp_path / "devices.txt"
    env = {"HALO_H2_ENGINE_INPUT": "", "HALO_H2_ENGINE_DEVICE_TRACE": str(trace), "HALO_H2_ENGINE_DEVICE_NODES": "1"}
    result = engine.run(tmp_path, name, ticks, env)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    rows = []
    for text in trace.read_text().splitlines():
        match = LINE.fullmatch(text)
        assert match, text
        g = match.groups()
        rows.append({
            "tick": int(g[0]), "object": int(g[1]), "type": int(g[2]), "tag": int(g[3], 16),
            "power": float(g[4]), "power_velocity": float(g[5]), "power_group": int(g[6]),
            "power_value": float(g[7]), "power_flags": int(g[8], 16),
            "position": float(g[9]), "position_velocity": float(g[10]), "position_group": int(g[11]),
            "position_value": float(g[12]), "position_flags": int(g[13], 16),
            "flags": int(g[14], 16), "delay": int(g[15]), "frame": float(g[16]),
            "machine": int(g[17], 16) if g[17] else None, "open": int(g[18]) if g[18] else None,
            "by": int(g[19]) if g[19] else None,
            "at": tuple(float(v) for v in g[20:23]) if g[20] else None,
            "node1": tuple(float(v) for v in g[23:26]) if g[23] else None,
        })
    lines, digest = TRACE_LOG.search(output).groups()
    assert int(lines) == len(rows)
    summary = [int(v) for v in SUMMARY.search(output).groups()]
    return rows, digest, summary


def moving_door(rows):
    seen = {}
    for row in rows:
        if row["type"] == MACHINE:
            seen.setdefault(row["object"], set()).add(row["position"])
    moved = [index for index, positions in seen.items() if len(positions) > 1]
    assert moved, "no door moved"
    door = min(moved)
    return [row for row in rows if row["object"] == door]


def test_door_opens_on_mcc_01b(tmp_path):
    rows, _, summary = run(tmp_path, "d:\\maps_halo2_mcc\\01b_spacestation.map", TICKS, mcc=True)
    groups, devices, machines, requests, opened = summary
    assert devices > 100 and machines <= devices and groups >= devices
    assert opened >= 1 and requests >= opened
    door = moving_door(rows)
    first = door[0]
    # placed closed in a private group, forced to update once
    assert first["tick"] == 0 and first["position_flags"] & GROUP_PRIVATE
    # asked open by a unit: the group is at 1 with its changed flag. The
    # doors' checks are staggered over four ticks by the machine's index
    # (K machine_tick @retail 0x1152e0: (game_time + machine_index) & 3), so
    # the first request comes in one of the first four ticks; before it the
    # door is closed
    asked = next(i for i, row in enumerate(door) if row["position_value"] == 1.0)
    assert door[asked]["tick"] < 4 and all(row["position_value"] == 0.0 for row in door[:asked])
    assert all(row["position_value"] == 1.0 and row["position_flags"] & GROUP_CHANGED for row in door[asked:])
    assert door[-1]["by"] is not None and door[-1]["by"] >= 0
    # the motion: equal velocity steps up to a cap, slowing in, exactly 1 at rest
    velocities = [row["position_velocity"] for row in door if 0.0 < row["position"] < 1.0]
    steps = [round(b - a, 4) for a, b in zip(velocities, velocities[1:]) if b > a]
    cap = max(velocities)
    # (the last step up may stop short at the cap)
    assert len(steps) >= 3 and max(steps[:-1]) - min(steps[:-1]) < 0.0005 and steps[-1] <= steps[0] + 0.0005
    assert sum(1 for v in velocities if abs(v - cap) < 1e-5) >= 3
    assert velocities[-1] < cap
    positions = [row["position"] for row in door]
    assert positions == sorted(positions)
    reached = [row for row in door if row["position"] == 1.0]
    assert reached and reached[0]["position_velocity"] == 0.0
    # the clip follows: the frame rises with the position and holds at the end
    frames = [row["frame"] for row in door]
    assert frames == sorted(frames) and frames[-1] > frames[0]
    assert len({row["frame"] for row in reached}) == 1
    # the unit stays near: the close timer goes back to -3 every check
    opens = [row["open"] for row in reached[1:]]
    opens = opens[opens.index(-2):]
    assert len(opens) > 40 and min(opens) == -2 and max(opens) == 1
    # the door's node moves while the object stays put
    assert len({row["at"] for row in door}) == 1
    nodes = [row["node1"] for row in door]
    assert nodes[0] != nodes[-1]
    assert len({row["node1"] for row in reached}) == 1


def test_devices_deterministic(tmp_path):
    first_rows, first_digest, _ = run(tmp_path / "a", "d:\\maps_halo2_mcc\\01b_spacestation.map", TICKS, mcc=True)
    second_rows, second_digest, _ = run(tmp_path / "b", "d:\\maps_halo2_mcc\\01b_spacestation.map", TICKS, mcc=True)
    assert first_digest == second_digest
    assert first_rows == second_rows


def test_groups_on_zanzibar(tmp_path):
    rows, _, summary = run(tmp_path, "d:\\maps_halo2_xbox\\zanzibar.map", 30)
    groups, devices, machines, _, _ = summary
    # one scenario group (the gate); seven devices each with a private
    # power group; five of them with a private position group
    assert (groups, devices, machines) == (1 + 7 + 5, 7, 6)
    placed = [row for row in rows if row["tick"] == 0]
    assert len(placed) == 7
    gate = [row for row in placed if row["position_group"] == 0]
    assert len(gate) == 2 and {row["type"] for row in gate} == {MACHINE, CONTROL}
    for row in gate:
        assert row["position_value"] == 0.0 and row["position_flags"] == GROUP_SINGLE_CHANGE
    for row in placed:
        assert row["power_value"] == 1.0 and row["power_flags"] == GROUP_PRIVATE
