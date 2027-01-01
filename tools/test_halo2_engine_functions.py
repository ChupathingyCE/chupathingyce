"""Halo 2's object functions in the headless run (kind 2:
source/objects/object_functions_halo2.c, K object_find_named_value
@0xbab40, object_function_evaluate @0xba8c0, the types'
query_function_value).

HALO_H2_ENGINE_FUNCTION_TRACE writes a line per unit and weapon each tick:
barrel spin (the name a turret's firing overlay reads) as find_named_value
gives it, the weapon's barrel cycle, rounds and heat or the unit's
vitality, then each function of the object's definition, its output name
(the map's string id) with the value and whether it is on.

On Lockout the player fires the SMG for 30 ticks. A unit answers barrel
spin with its primary weapon's (K unit_get_function_value), the weapon
with its barrel cycle over 255 (K weapon_get_function_value). The needler's
and carbine's "ammo" is the identity of primary_ammunition, the loaded
rounds over the magazine's maximum; the plasma pistol's heat_always is
forced on (flag 4) at zero heat; the energy blade's blade_activate is its
transition curve at alive, 1; the bipeds' shield_hit and shield_down stay
off with full shields. MCC's string ids differ: on MCC's 01b (where no one
holds a weapon yet) the plasma pistols' heat, the bipeds' shield functions
and the elite's constant one go through them. Needs HALO_H2_XBOX_MAPS (and HALO_H2_MCC_MAPS for the MCC
run) and a built binary; skips without them.

SPDX-FileCopyrightText: 2027 The Chupathingy contributors
SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
SPDX-License-Identifier: GPL-3.0-or-later
"""

import os
import re
from pathlib import Path

import pytest

import test_halo2_engine_main as engine
import test_halo2_engine_objects as objects
from tag_diff import H2Mcc

MCC = os.environ.get("HALO_H2_MCC_MAPS")
FIRE = "30 1.5367 0 0 0 0x10000 1;60 1.5367 0 0 0 0 0"
TICKS = 90
TRACE_LOG = re.compile(r"halo2 functions: trace (\d+) lines, hash ([0-9a-f]{8})")
LINE = re.compile(r"(\d+) object (\d+) type (\d+) tag ([0-9a-f]+) barrel_spin (\S+) ([01]) (.*)")
FUNCTION = re.compile(r"([0-9a-f]+)=(\S+)/([01])")
# Kirk's numbers (the Xbox's string ids)
AMMO = 0x4000B93              # the tags' "ammo"
HEAT_ALWAYS = 0xB000C0E
BLADE_ACTIVATE = 0xE000B08
SHIELD_HIT = 0xA0012B4
SHIELD_DOWN = 0xB001456
PRIMARY_AMMUNITION = 0x1200056A


def run(tmp_path, name, extra=None, mcc=False):
    if not (engine.MAPS / "lockout.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    if mcc:
        if not MCC or not (Path(MCC) / "lockout.map").exists():
            pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
        link = tmp_path / "data" / "maps_halo2_mcc"
        link.parent.mkdir(parents=True, exist_ok=True)
        if not link.exists():
            link.symlink_to(Path(MCC), target_is_directory=True)
    trace = tmp_path / "functions.txt"
    env = {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_FUNCTION_TRACE": str(trace)}
    env.update(extra or {})
    result = engine.run(tmp_path, name, TICKS, env)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    rows = []
    for text in trace.read_text().splitlines():
        match = LINE.fullmatch(text)
        assert match, text
        tick, index, kind, tag, spin, on, rest = match.groups()
        words = rest.split()
        cycle = None
        if kind == "2":
            cycle = int(words[1])
        functions = [(int(n, 16), float(v), v_on == "1") for n, v, v_on in FUNCTION.findall(rest)]
        rows.append({"tick": int(tick), "index": int(index), "type": int(kind), "tag": int(tag, 16),
                     "spin": float(spin), "on": on == "1", "cycle": cycle,
                     "rounds": int(words[3]) if kind == "2" else None,
                     "shield": float(words[1]) if kind != "2" else None,
                     "recent": float(words[3]) if kind != "2" else None,
                     "body": float(words[5]) if kind != "2" else None, "functions": functions})
    count, digest = TRACE_LOG.search(output).groups()
    assert int(count) == len(rows)
    return rows, digest


def check_barrel_spin(rows):
    """the unit's barrel spin is its SMG's, the weapon's cycle over 255"""
    firing = [r for r in rows if r["type"] == 2 and r["cycle"]]
    assert firing, "no weapon's barrel turned"
    smg = firing[0]["index"]
    weapon = {r["tick"]: r for r in rows if r["index"] == smg}
    for row in weapon.values():
        assert row["spin"] == pytest.approx(round(row["cycle"] / 255.0, 6), abs=1e-6)
        assert row["on"] == (row["cycle"] > 0)
    bipeds = [r for r in rows if r["type"] == 0]
    assert bipeds and {r["tick"] for r in bipeds} == set(weapon)
    for row in bipeds:
        assert row["spin"] == weapon[row["tick"]]["spin"]
        assert row["on"] == weapon[row["tick"]]["on"]
    spins = [weapon[t]["cycle"] for t in sorted(weapon)]
    # it spins up while the trigger is held and back down after
    assert max(spins[:30]) > 100 and spins[-1] < max(spins)
    return weapon


def magazine_maximum(game_map, tag):
    address = game_map.tag(tag)
    count, magazines = game_map.block(address + 0x2C0)
    assert count > 0
    return game_map.u("h", magazines + 0xA)


def curve_type(game_map, tag, output):
    address = game_map.tag(tag)
    count, functions = game_map.block(address + 0x64)
    for i in range(count):
        entry = functions + i * 0x20
        if game_map.u("I", entry + 8) == output:
            return game_map.u("I", entry + 4), game_map.u("I", entry), game_map.u("B", game_map.u("I", entry + 0x18))
    return None


def test_functions_on_lockout(tmp_path):
    rows, _ = run(tmp_path, "lockout")
    check_barrel_spin(rows)
    game_map = objects.Map(engine.MAPS / "lockout.map")
    seen = set()
    for row in rows:
        for name, value, on in row["functions"]:
            if name == AMMO:
                assert curve_type(game_map, row["tag"], AMMO) == (PRIMARY_AMMUNITION, 0, 0)
                fraction = row["rounds"] / magazine_maximum(game_map, row["tag"])
                assert value == pytest.approx(min(1.0, fraction), abs=1e-6)
                assert on == (fraction > 0)
            elif name == HEAT_ALWAYS:
                assert (value, on) == (0.0, True)
            elif name == BLADE_ACTIVATE:
                assert (value, on) == (1.0, True)
            elif name in (SHIELD_HIT, SHIELD_DOWN):
                assert (value, on) == (0.0, False)
            else:
                continue
            seen.add(name)
    assert seen == {AMMO, HEAT_ALWAYS, BLADE_ACTIVATE, SHIELD_HIT, SHIELD_DOWN}


def test_functions_deterministic(tmp_path):
    first = run(tmp_path / "a", "lockout")
    second = run(tmp_path / "b", "lockout")
    assert first[1] == second[1]
    assert first[0] == second[0]


def test_functions_on_mcc(tmp_path):
    rows, _ = run(tmp_path, "d:\\maps_halo2_mcc\\01b_spacestation.map", {"HALO_H2_ENGINE_INPUT": ""}, mcc=True)
    game_map = H2Mcc(MCC, "01b_spacestation")
    seen = set()
    for row in rows:
        for name, value, on in row["functions"]:
            text = game_map.string(name)
            if text == "heat_always":
                assert (value, on) == (0.0, True)
            elif text == "shield_down":
                # shield_depleted (K 0xf0005ac, MCC's differs) gated by body_vitality
                depleted = 1.0 if row["shield"] == 0.0 else 0.0
                assert (value, on) == (depleted if row["body"] > 0 else 0.0, depleted > 0 and row["body"] > 0)
            elif text == "shield_hit":
                # the identity of current_shield_damage
                assert (value, on) == (min(1.0, row["recent"]), row["recent"] > 0)
            elif text == "elite_burnt":
                # the constant one (K 0x30005a6, MCC's differs)
                assert (value, on) == (1.0, True)
            else:
                continue
            seen.add(text)
    assert seen == {"heat_always", "shield_down", "shield_hit", "elite_burnt"}


FUNCTION_ANIMATIONS = re.compile(r"halo2 functions: (\d+) function animations sampled")
BARREL_SPIN = 0xB0005A9


def function_animations(game_map):
    """every graph's function animations: (graph tag, kind, value name)"""
    out = []
    for index, (group, address) in game_map.tags.items():
        if group != 0x6A6D6164 or not address:  # 'jmad'
            continue
        count, entries = game_map.block(address + 0x44)
        for i in range(count):
            entry = entries + i * 0x14
            out.append((index, game_map.u("h", entry + 0xA), game_map.u("I", entry + 0xC)))
    return out


def test_function_animations(tmp_path):
    """K object_apply_function_animations: Lockout's only function
    animations are the Warthog chaingun's and Spectre turret's "firing",
    its frame picked by barrel spin; both turrets are their vehicles'
    variant children (K object_create_variant_objects, not here), so no
    object the run makes has a graph with one and none is sampled"""
    game_map = objects.Map(engine.MAPS / "lockout.map")
    found = function_animations(game_map)
    assert len(found) == 2 and all(kind == 0 and name == BARREL_SPIN for _, kind, name in found)
    if not engine.binary().exists():
        pytest.skip("needs a built binary")
    result = engine.run(tmp_path, "lockout", 30, {"HALO_H2_ENGINE_INPUT": FIRE})
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    assert FUNCTION_ANIMATIONS.search(output).group(1) == "0"
