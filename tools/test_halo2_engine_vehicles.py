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

The powered seats (K unit_update_seats): the seated driver powers the
Warthog's driver seat up to 1, by the same step each tick; its gunner
seat stays unpowered, since its gunner is the driver.

The drive test (vehicle_drive_halo2.c, K vehicles.cpp vehicle_update_wheel_drive
@0xf1f80): seated, the player faces along the Warthog and holds full
throttle for 100 ticks; the Warthog moves more than two world units, the
same twice.

Getting in, driving and getting out (K unit_actions.cpp): held use by the
Warthog asks for the seat with its entry animation (K unit_action_vehicle_entry
@0xea830, unit_choose_seat_entry_animation @0xc7160), seated at the end of
the clip (K unit_action_on_animation_end @0xe6b00, finalize_seat_occupancy
@0xea6b0); after the first second, use asks to get out (K
player_perform_action_requests, K unit_action_vehicle_exit @0xeab80): the
exit animation plays, then the rider leaves with the clip's motion (K
unit_action_complete_dismount @0xeae60, exit_with_velocity @0xeac90), out
beside the still moving Warthog.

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
POWER = re.compile(r"halo2 engine: end: seat: unit [0-9a-f]{8} in vehicle [0-9a-f]{8} .*, power (\S+) (\S+)$", re.M)
PHYSICS = re.compile(r"halo2 engine: end: physics: .* hash ([0-9a-f]{8})")
VARIANT = re.compile(r"halo2 engine: end: variant: object ([0-9a-f]{8}) (\S+) variant (-?\d+) looks (\S+)")
VARIANT_CHILD = re.compile(r"halo2 engine: end: variant child: ([0-9a-f]{8}) of ([0-9a-f]{8}) node (-?\d+) at (\S+) (\S+) (\S+) "
                           r"forward (\S+) (\S+) (\S+) up (\S+) (\S+) (\S+) node matrix ((?:\S+ ){12}\S+)")
EXIT = re.compile(r"halo2 engine: (now|end): seat test: exit: unit ([0-9a-f]{8}) left vehicle ([0-9a-f]{8}) at (\S+) (\S+) (\S+), "
                  r"vehicle at (\S+) (\S+) (\S+) forward (\S+) (\S+), parent ([0-9a-f]{8}), overlaps (\d+), "
                  r"vehicle overlapped (\d)")
BIPED = re.compile(r"halo2 engine: end: player \S+'s biped: at (\S+) (\S+) (\S+), .*?, (grounded|airborne) ")
SEAT_ANIMATION = re.compile(r"halo2 engine: end: seat animation: unit ([0-9a-f]{8}) mode \S* set (\S+), elapsed (\S+), "
                            r"entry (\d), requests ([0-9a-f]{8}), (shown|hidden)")
WEAPONS = re.compile(r"halo2 engine: end: player \S+'s weapons: .*?, primary (-?\d+),")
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
    assert summary == ("8", "8", "6")
    kinds = sorted(row[1].rsplit("\\", 1)[-1] for row in rows)
    # each Warthog's default variant attaches its chaingun (K
    # object_create_variant_objects): a vehicle with no drive, a child
    # without bodies of its own (K takes its component out of the world)
    assert kinds == ["banshee", "banshee", "chaingun", "chaingun", "ghost", "ghost", "warthog", "warthog"]
    ids = {row[0]: row for row in rows}
    for row in rows:
        assert row[11] == "resting" and float(row[8]) > 0.9 and row[13] == "ffffffff", row
        if row[1].endswith("chaingun"):
            assert row[2] == "6" and row[10] == "-1" and ids[row[12]][1].endswith("\\warthog"), row
        else:
            assert int(row[10]) >= 0 and row[12] == "ffffffff", row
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


def test_warthog_driver_seat_powers_up(tmp_path):
    """The seat test's driver powers the Warthog's driver seat (K
    unit_update_seats @0xc5eb0, the powered seats): the power rises by the
    same step each tick from the seating to 1 and stays there, and the
    gunner's power stays 0, since the Warthog's gunner is its driver (K: the
    gunner's seat needs someone other than the driver)."""
    seat_test = {"HALO_H2_ENGINE_SEAT_TEST": "warthog"}
    placed = SEAT_TEST.search(run(tmp_path / "place", "coagulation", 100, seat_test))
    assert placed
    unit, vehicle, seat, yaw, vehicle_yaw = placed.groups()
    extra = dict(seat_test, HALO_H2_ENGINE_INPUT=f"110 {yaw} 0 0 0 0 0 0;10 {yaw} 0 0 0 0 0 2;20 {vehicle_yaw} 0 0 0 0 0 0")
    powers = {}
    for ticks in (125, 130, 135, 200):
        output = run(tmp_path / str(ticks), "coagulation", ticks, extra)
        found = POWER.findall(output)
        assert len(found) == 1, output[-3000:]
        powers[ticks] = tuple(float(v) for v in found[0])
    assert all(p[1] == 0.0 for p in powers.values()), powers
    assert 0.0 < powers[125][0] < powers[130][0] < powers[135][0] < 1.0, powers
    assert abs((powers[130][0] - powers[125][0]) - (powers[135][0] - powers[130][0])) < 1e-5, powers
    assert powers[200][0] == 1.0, powers


def test_rider_exits_outside_the_warthog(tmp_path):
    """Seated in a parked Warthog's driver seat, the player is asked to get
    out at tick 150 (the seat test's HALO_H2_ENGINE_SEAT_EXIT, the immediate
    exit request K's scripts and AI make: K unit_action_vehicle_exit_immediate
    @0xeaea0). K unit_action_leave_vehicle_seat @0xea8e0 detaches the rider,
    draws its stowed rifle and stands it up, then K
    biped_place_after_vehicle_exit @0xe0070 moves it with K
    object_move_to_clear_spot @0xc5460 over K
    physlib_component_find_clear_position @0x1d48f0 (the seam's
    clear-position queries, ours). At once and 70 ticks later the rider's
    body overlaps no part of the Warthog, it is beside it (more than half a
    world unit out to the side), not its child, holding its rifle, and it
    has come down to the ground. The same twice."""
    seat_test = {"HALO_H2_ENGINE_SEAT_TEST": "warthog"}
    placed = SEAT_TEST.search(run(tmp_path / "place", "coagulation", 100, seat_test))
    assert placed
    unit, vehicle, seat, yaw, vehicle_yaw = placed.groups()
    extra = dict(seat_test, HALO_H2_ENGINE_SEAT_EXIT="150",
                 HALO_H2_ENGINE_INPUT=f"110 {yaw} 0 0 0 0 0 0;10 {yaw} 0 0 0 0 0 2;20 {vehicle_yaw} 0 0 0 0 0 0")
    outputs = [run(tmp_path / str(k), "coagulation", 220, extra) for k in range(2)]
    exits = [[m.groups() for m in EXIT.finditer(output)] for output in outputs]
    assert exits[0] == exits[1]
    assert [row[0] for row in exits[0]] == ["now", "end"], outputs[0][-3000:]
    for when, rider, parent, x, y, z, vx, vy, vz, fi, fj, link, overlaps, overlapped in exits[0]:
        assert (rider, parent, link, overlapped) == (unit, vehicle, "ffffffff", "0"), (when, exits[0])
        # out to the Warthog's side: along its left axis (up cross forward, flat)
        length = (float(fi) ** 2 + float(fj) ** 2) ** 0.5
        side = abs((float(x) - float(vx)) * -float(fj) / length + (float(y) - float(vy)) * float(fi) / length)
        assert side > 0.5, (when, side)
    # seated, the rider stands at the seat; out, it fell to the ground beside it
    end = BIPED.search(outputs[0])
    assert end and end.group(4) == "grounded" and float(end.group(3)) < float(exits[0][0][5]) - 0.3, end
    assert WEAPONS.search(outputs[0]).group(1) == "0"  # the rifle drawn again
    assert not [m for m in SEAT.finditer(outputs[0]) if m.group(1) == unit]
    assert PHYSICS.search(outputs[0]).group(1) == PHYSICS.search(outputs[1]).group(1)


def test_warthog_chaingun_at_its_marker(tmp_path):
    """Each Warthog takes the variant its collection names (K
    object_set_variant @0xba540: "default", variant 0), and near the end of
    its creation (K object_dispatch_finish_creation @0x108b80, the base
    type's object_create_variant_objects @0xbe760) the variant's child, the
    chaingun, is made and attached by K object_attach_by_markers @0xb8ee0:
    the child's origin (its marker name is empty) on the Warthog's "turret"
    marker, linked to that marker's node. So the child's place on the node
    is the marker's own transform on it, read here from the render model's
    tag, and its world matrix is the node's matrix times that. Its regions'
    looks are the variant's (K render_model_choose_permutations @0x16d280).
    The same twice."""
    import struct as st
    import halo2_animation_reference as ref
    from tag_diff import H2Xbox
    from test_halo2_engine_animation import render_model_markers
    outputs = [run(tmp_path / str(k), "coagulation", 150) for k in range(2)]
    src = H2Xbox(str(engine.MAPS) + "/", "coagulation")
    names = {src.tag_name(i): i for i in range(len(src.groups))}

    def model_of(tag, group):
        """the object's model ('hlmt', its reference at 0x34) and that model's render model ('mode' at 0x4)"""
        s, address = src.tags[(group, tag)]
        model = src.tag_name(st.unpack_from("<I", s.read(address + 0x38, 4), 0)[0] & 0xFFFF)
        s, address = src.tags[("hlmt", model)]
        return model, src.tag_name(st.unpack_from("<I", s.read(address + 0x4, 4), 0)[0] & 0xFFFF)

    def variants(model):
        s, address = src.tags[("hlmt", model)]
        count, at = st.unpack_from("<iI", s.read(address + 0x50, 8), 0)
        out = []
        for v in range(count):
            data = s.read(at + 0x38 * v, 0x38)
            children_count, children_at = st.unpack_from("<iI", data, 0x1C)
            children = [st.unpack_from("<IIII", s.read(children_at + 0x10 * c, 0x10), 0) for c in range(children_count)]
            out.append((src.string(st.unpack_from("<I", data, 0)[0]),
                        [(src.string(p), src.string(m), src.tag_name(t & 0xFFFF)) for p, m, _, t in children]))
        return out

    # the variant the Warthog's vehicle collection names
    s, address = src.tags[("vehc", "multiplayer\\single_vehicles\\warthog")]
    count, at = st.unpack_from("<iI", s.read(address, 8), 0)
    assert count == 1
    wanted = src.string(st.unpack_from("<I", s.read(at + 0xC, 4), 0)[0])
    warthog = "objects\\vehicles\\warthog\\warthog"
    model, render = model_of(warthog, "vehi")
    table = variants(model)
    index = [name for name, _ in table].index(wanted)
    [(parent_marker, child_marker, child_tag)] = table[index][1]
    assert (wanted, parent_marker, child_marker) == ("default", "turret", "")
    [(node, translation, rotation)] = render_model_markers(src, render, parent_marker)
    rows = {m[1]: m.groups()[1:] for m in VARIANT.finditer(outputs[0])}
    children = [m.groups() for m in VARIANT_CHILD.finditer(outputs[0])]
    assert len(children) == 2
    for child in children:
        assert rows[child[1]][0] == warthog and rows[child[1]][1] == str(index)
        assert rows[child[0]][0] == child_tag and child_tag in names
        assert int(child[2]) == node
        place = ref.root_matrix([float.fromhex(v) for v in child[3:6]], [float.fromhex(v) for v in child[6:9]],
                                [float.fromhex(v) for v in child[9:12]])
        marker = ref.matrix([rotation, translation, 1.0])
        assert all(abs(h - w) <= 1e-4 for h, w in zip(place, marker)), (place, marker)
        # in the world: the Warthog's node times the marker
        node_matrix = [float.fromhex(v) for v in child[12].split()]
        world = ref.multiply(node_matrix, place)
        want = ref.multiply(node_matrix, marker)
        assert all(abs(h - w) <= 1e-4 for h, w in zip(world[1:], want[1:]))
        # the variant's looks: each region's entry's permutation (0 on both)
        assert set(rows[child[1]][2].split(",")) == {"0"} and rows[child[0]][2] == "0"
    # the same run twice
    assert [m.groups() for m in VARIANT_CHILD.finditer(outputs[1])] == children
    assert {m[1]: m.groups()[1:] for m in VARIANT.finditer(outputs[1])} == rows


def test_player_gets_in_drives_and_gets_out(tmp_path):
    """The player stood by a parked Warthog taps use (down and held, ten
    ticks): the seat is taken at once and the entry animation ("enter",
    one of K's seat entries) plays with the entry request active; at its end
    the request is done and the driver idles. Holding the throttle, the
    Warthog drives; a tap of use at full speed starts the exit animation
    while the Warthog still moves, and at the clip's end the rider is out:
    not seated, the Warthog without a driver, the rider standing more than
    half a world unit out to the Warthog's side (here on the Warthog's
    raised side: it coasts up a rock and tips as the rider leaves). The
    same twice."""
    seat_test = {"HALO_H2_ENGINE_SEAT_TEST": "warthog"}
    placed = SEAT_TEST.search(run(tmp_path / "place", "coagulation", 100, seat_test))
    assert placed
    unit, vehicle, seat, yaw, vehicle_yaw = placed.groups()
    # stand (110), tap use (120), wait (170), throttle (270), throttle and tap use (275), coast
    extra = dict(seat_test, HALO_H2_ENGINE_INPUT=f"110 {yaw} 0 0 0 0 0 0;10 {yaw} 0 0 0 0 0 3;50 {vehicle_yaw} 0 0 0 0 0 0;"
                 f"100 {vehicle_yaw} 0 1 0 0 0 0;5 {vehicle_yaw} 0 1 0 0 0 3;125 {vehicle_yaw} 0 0 0 0 0 0")

    def at(ticks, tag):
        output = run(tmp_path / tag, "coagulation", ticks, extra)
        rows = {row[0]: row for row in vehicles(output)[1]}
        return output, [m.groups() for m in SEAT_ANIMATION.finditer(output)], rows[vehicle]

    entering, animations, row = at(125, "entering")
    assert [m.group(1) for m in SEAT.finditer(entering)] == [unit]
    assert animations == [(unit, "enter", animations[0][2], "1", "10000000", "shown")], animations
    driving, animations, row = at(200, "driving")
    assert [(a[0], a[1], a[3], a[4]) for a in animations] == [(unit, "idle", "0", "00000000")], animations
    assert row[13] == unit
    leaving, animations, row = at(280, "leaving")
    assert [(a[0], a[1], a[4]) for a in animations] == [(unit, "exit", "20000000")], animations
    assert float(row[9]) > 3.0, row  # still moving as the rider gets out
    outputs = [run(tmp_path / f"out{k}", "coagulation", 400, extra) for k in range(2)]
    assert not [m for m in SEAT.finditer(outputs[0]) if m.group(1) == unit]
    rows = {row[0]: row for row in vehicles(outputs[0])[1]}
    end = BIPED.search(outputs[0])
    assert end and end.group(4) == "grounded", end
    vx, vy = float(rows[vehicle][3]), float(rows[vehicle][4])
    assert rows[vehicle][13] == "ffffffff"
    # out to the side of the Warthog (its forward is along the vehicle yaw)
    fi, fj = __import__("math").cos(float(vehicle_yaw)), __import__("math").sin(float(vehicle_yaw))
    side = abs((float(end.group(1)) - vx) * -fj + (float(end.group(2)) - vy) * fi)
    assert 0.5 < side < 4.0, side
    assert vehicles(outputs[1]) == vehicles(outputs[0])
    assert PHYSICS.search(outputs[0]).group(1) == PHYSICS.search(outputs[1]).group(1)


def test_seated_rider_drawn_with_its_vehicle(tmp_path):
    """A rider seated in the Warthog is drawn with it, its detail level
    picked by the vehicle's distance (K submit_object_with_children @retail 0x133ab0: only a
    root object is gathered from the clusters; an attachment copies its
    parent's request, its distance among it; object_render_halo2.c). The
    frame at tick 150 looks at the seated player from 4 units away
    (HALO_H2_ENGINE_OBJECT_TRACE)."""
    seat_test = {"HALO_H2_ENGINE_SEAT_TEST": "warthog"}
    placed = SEAT_TEST.search(run(tmp_path / "place", "coagulation", 100, seat_test))
    assert placed
    unit, vehicle, seat, yaw, vehicle_yaw = placed.groups()
    at = [float(v) for v in re.search(r"seat (\d+) at (\S+) (\S+) (\S+),", placed.group(0)).groups()[1:]]
    camera = tmp_path / "camera.txt"
    camera.write_text("%f %f %f\n1 0 0\n0 0 1\n1.22173\n" % (at[0] + 3.0, at[1] + 3.0, at[2] + 1.5))
    trace = tmp_path / "objects.txt"
    extra = dict(seat_test, HALO_H2_ENGINE_INPUT=f"110 {yaw} 0 0 0 0 0 0;40 {yaw} 0 0 0 0 0 2",
                 HALO_H2_ENGINE_FRAME_TICKS="150:ride", HALO_H2_ENGINE_FRAME_TICKS_FROM="149",
                 HALO_H2_ENGINE_CAMERA=str(camera), HALO_H2_ENGINE_CAMERA_LOOK_AT="0",
                 HALO_H2_ENGINE_OBJECT_TRACE=str(trace))
    output = run(tmp_path / "ride", "coagulation", 151, extra)
    seats = [match.groups() for match in SEAT.finditer(output)]
    assert seats and seats[0][:2] == (unit, vehicle), output[-2000:]
    lines = [line.split() for line in trace.read_text().splitlines()]
    last = max(int(words[0]) for words in lines)
    rows = {words[2]: words for words in lines if int(words[0]) == last}
    assert unit in rows and vehicle in rows, sorted(rows)
    assert rows[vehicle][11] == "drawn" and rows[unit][11] == "drawn", (rows[vehicle], rows[unit])
    # (the distance its detail level is picked by: "level L distance D";
    # the level itself is by each model's own distances)
    assert rows[unit][17] == rows[vehicle][17], (rows[vehicle], rows[unit])
