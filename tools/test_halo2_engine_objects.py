# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Halo 2's engine places the map's objects (object_placement_halo2.c).

The headless run (HALO_H2_ENGINE) logs what it placed by type. This test
reads the same map file itself, with no engine code, and works out which
placements the Xbox makes into objects on a level with one section: the map
start's pass (K object_placement_spawn_map_objects) and the section's
(K object_placement_spawn_missing_bsp_objects), from Kirk's Halo 2 decomp
(kirklandsig/halo2-decompiled, commit 3768648, K/src/maps/
scenario_object_placement.cpp). Each type's count has to match and no
creation may fail.

The physics tests (physlib_halo2.c over the seam) run Lockout's crates:
placed at rest they start asleep and stay where the scenario put them; lifted
one world unit and woken (HALO_H2_ENGINE_WAKE, HALO_H2_ENGINE_LIFT) they fall
back under the game's gravity and settle on the level, asleep. Each run
hashes the same twice.

Lockout is the multiplayer case; the tutorial and the menu cover campaign
bipeds, machines and controls. Needs HALO_H2_XBOX_MAPS (or
~/halo-maps/maps_halo2_xbox) and a built binary; skips without them.
"""

import re
import struct

import pytest

import test_halo2_engine_main as engine

TAG_MEMORY = 0x80061000
NONE = -1
TYPES = ["biped", "vehicle", "weapon", "equipment", "garbage", "projectile", "scenery", "machine", "control",
         "light_fixture", "sound_scenery", "crate", "creature"]
# the scenario's placement and palette blocks and each placement's size
# (K's object type tables; definitions/scenario_definitions_halo2.h)
PLACEMENTS = {"biped": (0x60, 0x54), "vehicle": (0x70, 0x54), "weapon": (0x90, 0x54), "equipment": (0x80, 0x38),
              "scenery": (0x50, 0x5C), "machine": (0xA8, 0x48), "control": (0xB8, 0x44),
              "light_fixture": (0xC8, 0x54), "sound_scenery": (0xD8, 0x50), "crate": (0x328, 0x4C),
              "creature": (0x368, 0x34)}
# K k_object_persistent_placement_mask and the types that may change
# section without an origin (units, items, crates, creatures)
PERSISTENT = {"biped", "vehicle", "weapon", "equipment", "garbage", "machine", "control", "crate", "creature"}
TRANSITIONS = {"biped", "vehicle", "weapon", "equipment", "garbage", "crate", "creature"}
LOADED_SECTION = 0


class Map:
    """the map's tag memory as the Xbox lays it out at 0x80061000"""

    def __init__(self, path):
        data = path.read_bytes()
        offset, size, trailing, memory = struct.unpack_from("<4I", data, 0x10)
        self.memory = bytearray(memory)
        self.memory[:size] = data[offset:offset + size]
        self.memory[memory - trailing:] = data[offset + size:offset + size + trailing]
        instances, self.scenario_index = struct.unpack_from("<Ii", self.memory, 8)[0], \
            struct.unpack_from("<i", self.memory, 0xC)[0]
        count = struct.unpack_from("<i", self.memory, 0x18)[0]
        self.tags = {}
        for i in range(count):
            group, index, address, _ = struct.unpack_from("<IiIi", self.memory, instances - TAG_MEMORY + i * 0x10)
            self.tags[index & 0xFFFF] = (group, address)

    def u(self, fmt, address):
        return struct.unpack_from("<" + fmt, self.memory, address - TAG_MEMORY)[0]

    def tag(self, index):
        entry = self.tags.get(index & 0xFFFF) if index != NONE else None
        return entry[1] if entry and entry[1] else None

    def block(self, address):
        return self.u("i", address), self.u("I", address + 4)


def can_persist(game_map, kind, tag_index):
    """K object_placement_can_persist: by type, or scenery whose model has
    damage info"""
    if kind in PERSISTENT:
        return True
    if kind != "scenery":
        return False
    definition = game_map.tag(tag_index)
    model = game_map.tag(game_map.u("i", definition + 0x38)) if definition else None
    return bool(model) and game_map.block(model + 0x60)[0] > 0


def bsp_policy(record):
    """K object_placement_get_bsp_policy: 0 allows transitions, 1 keeps the
    origin, 2 uses the mask"""
    if record["bsp_policy"] == 0:
        if record["source"] == 0:
            return 1
        if record["source"] == 1:
            return 0 if record["origin"] == NONE or record["kind"] in TRANSITIONS else 1
        return NONE
    return {1: 0, 2: 2}.get(record["bsp_policy"], NONE)


def expected(game_map, multiplayer=False):
    """each type's objects the two passes make (a multiplayer map's in Slayer, the headless game type)"""
    scenario = game_map.tag(game_map.scenario_index)
    counts = {}
    names = set()
    for kind in TYPES:
        counts[kind] = 0
        if kind not in PLACEMENTS:
            continue
        offset, size = PLACEMENTS[kind]
        count, address = game_map.block(scenario + offset)
        _, palette = game_map.block(scenario + offset + 8)
        for i in range(count):
            at = address + i * size
            record = {"kind": kind, "palette": game_map.u("h", at), "name": game_map.u("h", at + 2),
                      "flags": game_map.u("I", at + 4), "mask": game_map.u("H", at + 0x26),
                      "origin": game_map.u("h", at + 0x2C), "source": game_map.u("b", at + 0x2F),
                      "bsp_policy": game_map.u("b", at + 0x30)}
            tag_index = game_map.u("i", palette + record["palette"] * 0x28 + 4) if record["palette"] != NONE else NONE
            automatic = not record["flags"] & 1
            persistent = record["name"] != NONE or (tag_index != NONE and can_persist(game_map, kind, tag_index))
            map_spawn = automatic and (persistent or bsp_policy(record) != 1)
            if record["bsp_policy"] != 2:
                here = record["origin"] in (NONE, LOADED_SECTION) or map_spawn
            else:
                here = bool(record["mask"] & (1 << LOADED_SECTION))
            section_spawn = automatic and not persistent and here
            creatable = record["palette"] != NONE and tag_index != NONE and not (record["flags"] >> 6) & 1
            if kind == "scenery" and multiplayer:
                # K object_placement_build_from_scenario: a multiplayer scenery's own game types (bit 1 Slayer, the
                # headless game type; 0 or all seven: every game type)
                flags = game_map.u("H", at + 0x5A)
                if flags not in (0, 0x7F) and not flags >> 1 & 1:
                    continue
            if not (map_spawn or section_spawn) or not creatable:
                continue
            if record["name"] != NONE:
                if record["name"] in names:
                    continue
                names.add(record["name"])
            counts[kind] += 1
    return counts


def placed(output):
    """the engine's line: "N objects placed, F failed: scenery 5 of 5, ..." """
    line = re.search(r"halo2 engine: (\d+) objects placed, (\d+) failed: (.*)", output)
    assert line, output[-2000:]
    counts = {kind: 0 for kind in TYPES}
    for kind, count in re.findall(r"(\w+) (\d+) of \d+", line.group(3)):
        counts[kind] = int(count)
    return int(line.group(1)), int(line.group(2)), counts


@pytest.mark.parametrize("name", ["lockout", "01a_tutorial", "mainmenu"])
def test_objects_placed(tmp_path, name):
    path = engine.MAPS / f"{name}.map"
    if not path.exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    result = engine.run(tmp_path, name, 30)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    total, failed, counts = placed(output)
    want = expected(Map(path), name == "lockout")
    assert failed == 0
    assert counts == want
    assert total == sum(want.values())
    if name == "lockout":
        # Lockout's own placements in Slayer: its sound scenery and crates.
        # Its 5 scenery are all objects\multi\flag_base\flag_base, the
        # bases of the objective games: K object_placement_build_from_scenario
        # (3768648 K/src/maps/scenario_object_placement.cpp @retail 0xd5060)
        # creates a multiplayer scenery with a mask other than 0 or 0x7F
        # only if the game type's bit is set (bit 0 CTF, 1 Slayer, 2
        # Oddball, 3 King, 4 Juggernaut, 5 Territories, 6 Assault). Three
        # have 0x61 (CTF, Territories, Assault) and two 0x20 (Territories):
        # none has Slayer's bit, so retail Slayer shows none of them.
        # Its weapons and vehicles come from the game engine's netgame
        # equipment, not the scenario's placements
        assert (counts["scenery"], counts["sound_scenery"], counts["crate"]) == (0, 4, 15)


def crates(output):
    """the crates' places at the start and the end, and the end's physics line"""
    places = {"start": {}, "end": {}}
    for when, index, x, y, z in re.findall(r"halo2 engine: (start|end): crate (\d+) at (\S+) (\S+) (\S+)", output):
        places[when][int(index)] = (float(x), float(y), float(z))
    line = re.search(r"halo2 engine: end: physics: (\d+) components, (\d+) bodies \((\d+) moving, (\d+) awake\), "
                     r"hash ([0-9a-f]+); crates: (\d+) of (\d+) resting", output)
    assert line, output[-2000:]
    return places, [int(v) for v in line.groups()[:4]] + [line.group(5)] + [int(v) for v in line.groups()[5:]]


def lockout_physics(tmp_path, extra):
    path = engine.MAPS / "lockout.map"
    if not path.exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    results = []
    for run in range(2):
        result = engine.run(tmp_path / str(run), "lockout", 300, extra)
        output = result.stdout + result.stderr
        assert result.returncode == 0, output[-2000:]
        results.append(crates(output))
    assert results[0][1][4] == results[1][1][4], "the same hash twice"
    return results[0]


def test_crates_at_rest(tmp_path):
    places, (components, bodies, moving, awake, _, resting, count) = lockout_physics(tmp_path, {})
    # 15 crates; one is only phantoms (volumes, which come later), 14 solid
    # bodies, asleep as placed; and the player's biped, whose one character
    # body walking keeps awake
    assert (components, bodies, moving, awake, resting, count) == (16, 15, 15, 1, 15, 15)
    assert places["start"] == places["end"]


def test_crates_settle(tmp_path):
    places, (components, bodies, moving, awake, _, resting, count) = lockout_physics(
        tmp_path, {"HALO_H2_ENGINE_WAKE": "1", "HALO_H2_ENGINE_LIFT": "1.0"})
    assert (bodies, awake, resting) == (15, 1, 15)
    back = 0
    for index, start in places["start"].items():
        end = places["end"][index]
        # never through the floor: nothing in Lockout falls more than a
        # ledge's height below where it stood
        assert end[2] > start[2] - 4.0, (index, start, end)
        if abs(end[2] - start[2]) < 0.05 and abs(end[0] - start[0]) < 0.1 and abs(end[1] - start[1]) < 0.1:
            back += 1
    # most fall back onto the spot they were placed on (a few roll off a ledge)
    assert back >= 11, back


def test_blast_pushes_crates(tmp_path):
    """A frag grenade's blast beside Lockout's three stacked crates (K
    damage_apply_in_radius, damage.cpp @retail 0xd6c80, through
    damage_apply_area_to_object and damage_apply_aftermath's impulse): each
    crate in reach is pushed away from it (K object_apply_impulse over
    physlib_object_apply_impulse) and comes to rest again; the rest don't
    move. HALO_H2_ENGINE_BLAST is ours, for the test"""
    blast = (-6.2, -3.2, -6.0)
    places, (components, bodies, moving, awake, _, resting, count) = lockout_physics(
        tmp_path, {"HALO_H2_ENGINE_BLAST": "100 %g %g %g objects\\weapons\\grenade\\frag_grenade\\damage_effects\\"
                   "frag_grenade_explosion" % blast})
    assert (bodies, resting, count) == (15, 15, 15)
    pushed = []
    for index, start in places["start"].items():
        end = places["end"][index]
        moved = sum((a - b) ** 2 for a, b in zip(start, end)) ** 0.5
        if moved < 1e-4:
            continue
        pushed.append(index)
        away = sum((e - s) * (s - b) for s, e, b in zip(start[:2], end[:2], blast[:2]))
        assert away > 0.0, (index, start, end)
    assert sorted(pushed) == [12, 13, 14], pushed


def test_type_callbacks(tmp_path):
    """the types' own creation and placement (object_types_halo2.c): Lockout's
    5 scenery enter the physics scenery map and, by their policies, skip being
    pathfinding obstacles; its 4 sound scenery have no shadow; the 14 crates
    whose bodies are all of level 1 or 2 skip damage traces. (In Territories:
    its 5 scenery, all flag bases, have Territories' bit (three also CTF's
    and Assault's) and none has Slayer's: K object_placement_build_from_scenario
    @retail 0xd5060)"""
    path = engine.MAPS / "lockout.map"
    if not path.exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    result = engine.run(tmp_path, "lockout", 1, {"HALO_H2_ENGINE_GAME_TYPE": "8"})
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    assert ("halo2 engine: start: types: 5 scenery mapped, 5 scenery not obstacles, "
            "4 sound scenery without shadows, 14 crates skip damage") in output


def items_and_player(tmp_path, name, ticks):
    path = engine.MAPS / (name + ".map")
    if not path.exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    result = engine.run(tmp_path, name, ticks)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    items = re.search(r"halo2 engine: end: items: (\d+) of (\d+) placements for the game type, (\d+) with objects \(([^)]*)\)",
                      output)
    player = re.search(r"halo2 engine: end: player 0 at start (\d+): (\w+) at (\S+) (\S+) (\S+)(.*)", output)
    assert items and player, output[-2000:]
    return items.groups(), player.groups()


def test_netgame_items_and_player(tmp_path):
    """the game type's netgame equipment made into objects once each
    placement's check comes round (game_engine_items_halo2.c, K
    game_engine_update_map_items): on Lockout's Slayer, 14 weapons and 16
    pieces of equipment (its two empty vehicle placements stay empty); and
    the one player's biped at a starting location, in the level"""
    (matching, placements, with_objects, by_type), player = items_and_player(tmp_path / "a", "lockout", 60)
    assert (matching, placements, with_objects) == ("32", "32", "30")
    assert by_type == "weapon 14, equipment 16"
    assert player[1] == "biped" and "(outside)" not in player[5]
    # the same start and the same items on another run
    again = items_and_player(tmp_path / "b", "lockout", 60)
    assert again == ((matching, placements, with_objects, by_type), player)


def test_items_wait_for_their_check(tmp_path):
    """each placement is checked once a second on its own tick: after one
    tick only the first placement has spawned"""
    (_, _, with_objects, _), _ = items_and_player(tmp_path, "lockout", 1)
    assert with_objects == "1"
