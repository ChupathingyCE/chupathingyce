"""Halo 2's weapons in the headless run (kind 1: source/items/items_halo2.c,
source/items/weapons_halo2.c, the weapon parts of source/units/units_halo2.c,
the pickups in source/game/players_halo2.c, the starting equipment in
source/game/game_engine_items_halo2.c).

On Lockout the one starting weapon rule gives every game type the SMG
(K unit_give_starting_weapons): 180 rounds at creation, 60 loaded. Held,
it is a child of the unit (K weapon_find_operating_unit walks the parent).
Its barrel fires 15 rounds a second, so at 30 ticks a second a shot every
other tick, the first at once (K weapon_barrel_shot_is_due). Holding switch
next to Lockout's placed SMG takes it as the offhand (K
player_perform_action_requests, unit_get_weapon_pickup_options); holding
use there doesn't, a second SMG as the primary needs a partner. Needs
HALO_H2_XBOX_MAPS and a built binary; skips without them.
"""

import math
import re
import struct

import test_halo2_engine_main as engine
import test_halo2_engine_objects as objects
import test_halo2_engine_units as units

WEAPONS = re.compile(r"end: player ([0-9a-f]{8})'s weapons: ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}), "
                     r"primary (-?\d+), desired (-?\d+), offhand (-?\d+), grenades (\d+) (\d+)")
WEAPON = re.compile(r"end: player [0-9a-f]{8}'s weapon (\d+): ([0-9a-f]{8}) tag ([0-9a-f]{8}), parent ([0-9a-f]{8}), "
                    r"rounds (-?\d+) (-?\d+)")
COUNTS = re.compile(r"end: weapons: (\d+) \((\d+) held, (\d+) loose\); shots (\d+), waiting (\d+); "
                    r"hits (\d+) on objects, (\d+) on the level")
# from the start, along the ramp to the lower floor, then to the placed SMG
WALK = "20 1.4468 0 0 0;180 1.4468 0 1 0;25 -2.337 0 1 0 0 0 {flags};10 -2.337 0 0 0 0 0 {flags}"
NONE = "ffffffff"


def weapons(output):
    return WEAPONS.search(output).groups(), {int(m[0]): m[1:] for m in WEAPON.findall(output)}


def test_starting_weapon(tmp_path):
    output = units.lockout(tmp_path, 60)
    slots, carried = weapons(output)
    unit = units.PLAYER.search(output).groups()[10]
    # the SMG in slot 0, drawn, nothing in the offhand; two grenades of the
    # first kind (K game_engine_give_starting_equipment)
    assert slots[1] != NONE and slots[2:5] == (NONE, NONE, NONE)
    assert (int(slots[5]), int(slots[6]), int(slots[7])) == (0, 0, -1)
    assert (int(slots[8]), int(slots[9])) == (2, 0)
    index, _, parent, loaded, unloaded = carried[0]
    assert index == slots[1] and parent == unit
    assert (int(loaded), int(unloaded)) == (60, 120)
    # Lockout's placed weapons are in the world, the held one isn't loose
    count, held, loose = map(int, COUNTS.search(output).groups()[:3])
    assert held == 1 and loose >= 10 and count == held + loose


def test_rate_of_fire(tmp_path):
    for ticks in (1, 2, 3, 4, 29):
        output = units.lockout(tmp_path / str(ticks), 60, {
            "HALO_H2_ENGINE_INPUT": f"10 0 0 0 0 0 0;{ticks} 0 0 0 0 0x10000 1;20 0 0 0 0 0 0"})
        _, carried = weapons(output)
        # the trigger reaches the weapon for one tick past the line's end
        # (the control state is read before the line moves on)
        held = ticks + 1
        shots = (held + 1) // 2
        assert int(carried[0][3]) == 60 - shots, ticks
        assert int(carried[0][4]) == 120


def test_shots_hit_the_level(tmp_path):
    # aimed down at the floor in front of the start, every bullet stops on
    # the level (K projectile_path_has_collision: the collision BSP)
    output = units.lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": "10 1.5367 -0.6 0 0 0 0;30 1.5367 -0.6 0 0 0x10000 1;"
                                                                  "20 1.5367 -0.6 0 0 0 0"})
    counts = list(map(int, COUNTS.search(output).groups()))
    assert counts[3] == 16 and counts[4] == 0
    assert (counts[5], counts[6]) == (0, 16)


def test_pickup_offhand(tmp_path):
    output = units.lockout(tmp_path / "switch", 245, {"HALO_H2_ENGINE_INPUT": WALK.format(flags="0x20")})
    slots, carried = weapons(output)
    unit = units.PLAYER.search(output).groups()[10]
    assert slots[2] != NONE and int(slots[5]) == 0 and int(slots[7]) == 1
    assert carried[1][1] == carried[0][1] and carried[1][2] == unit
    assert COUNTS.search(output).group(2) == "2"
    output = units.lockout(tmp_path / "use", 245, {"HALO_H2_ENGINE_INPUT": WALK.format(flags="0x2")})
    slots, _ = weapons(output)
    assert slots[2] == NONE and int(slots[7]) == -1


def test_deterministic(tmp_path):
    runs = [units.lockout(tmp_path / str(run), 245, {"HALO_H2_ENGINE_INPUT": WALK.format(flags="0x20")})
            for run in range(2)]
    assert [weapons(run) for run in runs][0] == weapons(runs[1])
    assert units.PLAYERS.search(runs[0]).group(4) == units.PLAYERS.search(runs[1]).group(4)


# ---------- damage: a second biped in front of the player, the SMG held on it

TARGET = re.compile(r"end: target ([0-9a-f]{8}) tag ([0-9a-f]{8}): body (\S+) of (\S+), shield (\S+) of (\S+), flags ([0-9a-f]{4}), "
                    r"hits (\d+), depleted (\d+) at hit (\d+)")
FIRE = "60 1.5367 0 0 0 0x10000 1;10 1.5367 0 0 0 0 0"


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def tag_of_group(game_map, group):
    return next(index for index, (kind, _) in game_map.tags.items() if kind == group)


def armor(game_map, globals_address, material):
    """a global material's two armor groups (K s_global_material: 0xb4 each,
    the groups at 0xc and 0x10); None for NONE"""
    count, address = game_map.block(globals_address + 0x150)
    if material < 0 or material >= count:
        return None
    entry = address + material * 0xB4
    return game_map.u("i", entry + 0xC), game_map.u("i", entry + 0x10)


def armor_multiplier(game_map, globals_address, groups, armors):
    """K damage_get_armor_multiplier: the damage table's factor for each
    group against each armor, 1 for a pair it doesn't have"""
    count, address = game_map.block(globals_address + 0xD0)
    result = f32(1.0)
    if not count:
        return result
    group_count, group_address = game_map.block(address)
    table = {}
    for i in range(group_count):
        name = game_map.u("i", group_address + i * 0xC)
        modifier_count, modifier_address = game_map.block(group_address + i * 0xC + 4)
        table[name] = {game_map.u("i", modifier_address + j * 8): game_map.u("f", modifier_address + j * 8 + 4)
                       for j in range(modifier_count)}
    for group in groups:
        for kind in armors:
            if kind in table.get(group, {}):
                result = f32(result * table[group][kind])
    return result


def shots_to_kill(game_map, weapon_tag, biped_tag):
    """the SMG bullet's impact damage against the Lockout biped's shield then
    body, in the Xbox's single floats (K damage_apply_to_shield,
    damage_apply_to_body), with nothing shared with the engine"""
    weapon = game_map.tag(weapon_tag)
    _, barrels = game_map.block(weapon + 0x2D0)
    bullet = game_map.tag(game_map.u("i", barrels + 0x90))
    # the flight's falloff with distance is off for the bullet, so each hit
    # has the full scale (K projectile_resolve_collision)
    assert not (game_map.u("I", bullet + 0xBC) >> 4) & 1
    effect = game_map.tag(game_map.u("i", bullet + 0x14C)) + 0x10
    minimum, lower, upper = (game_map.u("f", effect + offset) for offset in (0xC, 0x10, 0x14))
    groups = (game_map.u("i", effect + 0x40), game_map.u("i", effect + 0x44))
    assert lower == upper
    amount = f32(f32((1.0 - 1.0) * minimum) + f32(lower * 1.0))
    globals_address = game_map.tag(tag_of_group(game_map, 0x6D617467))
    biped = game_map.tag(biped_tag)
    model = game_map.tag(game_map.u("i", biped + 0x38))
    _, info = game_map.block(model + 0x60)
    body_max, shield_max = game_map.u("f", info + 0x28), game_map.u("f", info + 0x8C)
    shield_material, body_material = game_map.u("h", info + 0xCC), game_map.u("h", info + 0xCE)
    shield_armor = armor(game_map, globals_address, shield_material)
    body_armor = armor(game_map, globals_address, body_material)
    shield_factor = armor_multiplier(game_map, globals_address, groups, shield_armor) if shield_armor else f32(1.0)
    body_factor = armor_multiplier(game_map, globals_address, groups, body_armor) if body_armor else f32(1.0)
    shield, body = f32(1.0), f32(1.0)
    for shot in range(1, 1000):
        damage = amount
        shield_damage = damage if shield > 0.0 else 0.0
        damage = f32(damage - shield_damage)
        shield_damage = f32(shield_factor * shield_damage)
        shield = f32(shield - f32(f32(1.0 / shield_max) * shield_damage))
        if shield < 0.0:
            overflow = f32((0.0 - shield) * shield_max)
            damage = f32(damage + f32(overflow * f32(1.0 / shield_factor)))
            shield = 0.0
        damage = f32(body_factor * damage)
        if damage > 0.0:
            body = f32(body - f32(f32(1.0 / body_max) * damage))
        if f32(body_max * body) <= 0.0:
            return shot, amount, body_max, shield_max
    raise AssertionError("the target never dies")


def test_target_dies(tmp_path):
    output = units.lockout(tmp_path / "a", 80, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_TARGET": "1"})
    target = TARGET.search(output).groups()[1:]
    shots = int(COUNTS.search(output).group(4))
    hits, depleted, killing_hit = int(target[6]), int(target[7]), int(target[8])
    _, carried = weapons(output)
    game_map = objects.Map(engine.MAPS / "lockout.map")
    # the target is the player's kind of biped, the SMG the Lockout start
    expected, amount, body_max, shield_max = shots_to_kill(game_map, int(carried[0][1], 16), int(target[0], 16))
    # 31 shots in 61 ticks of trigger, a hit at a metre until the biped
    # dies. The shots meet its collision model at its nodes (K
    # projectile_path_has_collision @retail 0xfc030, k_collision_shot_mask;
    # K collision_trace_object_chain @retail 0x169510), so once the body
    # drops in its death a spread shot can pass it to the level
    assert shots == 31 and killing_hit < hits <= shots and hits >= shots - 3
    assert int(COUNTS.search(output).group(6)) == hits and int(COUNTS.search(output).group(7)) == shots - hits
    # the shield goes first, then the body; the bullet that empties the
    # body is the reference's, and the biped is dead (body and shield
    # depleted: K object_mark_body_depleted)
    assert depleted == 1 and killing_hit == expected
    assert (float(target[2]), float(target[4])) == (body_max, shield_max)
    assert int(target[5], 16) & 0xC == 0xC
    assert float(target[3]) == 0.0
    # the hits past death go on emptying the body (K damage_apply_to_body)
    assert math.isclose(float(target[1]), 1.0 - (hits * amount - shield_max) / body_max, abs_tol=1e-4)


def test_target_deterministic(tmp_path):
    runs = [units.lockout(tmp_path / str(run), 80, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_TARGET": "1"})
            for run in range(2)]
    assert TARGET.search(runs[0]).groups() == TARGET.search(runs[1]).groups()
    assert units.PLAYERS.search(runs[0]).group(4) == units.PLAYERS.search(runs[1]).group(4)
