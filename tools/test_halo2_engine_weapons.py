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

import re

import test_halo2_engine_units as units

WEAPONS = re.compile(r"end: player ([0-9a-f]{8})'s weapons: ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}), "
                     r"primary (-?\d+), desired (-?\d+), offhand (-?\d+), grenades (\d+) (\d+)")
WEAPON = re.compile(r"end: player [0-9a-f]{8}'s weapon (\d+): ([0-9a-f]{8}) tag ([0-9a-f]{8}), parent ([0-9a-f]{8}), "
                    r"rounds (-?\d+) (-?\d+)")
COUNTS = re.compile(r"end: weapons: (\d+) \((\d+) held, (\d+) loose\); shots (\d+), waiting (\d+)")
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
    count, held, loose, _, _ = map(int, COUNTS.search(output).groups())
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
