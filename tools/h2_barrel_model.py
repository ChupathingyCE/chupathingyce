#!/usr/bin/env python3
"""Halo 2's trigger and barrel fire timing, as a model, for checking ours.

    python3 tools/h2_barrel_model.py MAP [WEAPON ...]

A step-by-step model of the trigger and barrel part of Halo 2's weapon
update, written from kirklandsig/halo2-decompiled 4efae55:

- src/weapons.cpp weapon_update @0xfdfb0: the triggers' requests, then each
  barrel's state (idle, firing, recovering, late recovery);
- src/weapon_holder.cpp weapon_barrel_shot_is_due @0x102100;
- src/weapons.cpp weapon_barrel_can_fire @0x102540, weapon_barrel_take_shot
  @0x102fb0, weapon_barrel_begin_recovery @0x103e60,
  weapon_barrel_begin_late_recovery @0x103f60 and weapon_barrel_reset
  @0x103dd0.

The weapon's values come from the map (the trigger and barrel blocks at
0x2C8 and 0x2D0, offsets as include/weapon_definition.h has them). It
fires with a full magazine and no heat: it stops at the magazine's last
round and does not model overheating, reloads or the plasma pistol's
analog pull (its press-and-hold trigger).

shots(weapon, down) gives the ticks a shot is taken on, for DOWN, the ticks
the trigger is down on (tick 0 the first). tools/h2_shot_times.py compares
these with the game's.
"""
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from h2_damage_table import Cache  # noqa: E402

TICKS = 30
TIMER_LIMIT = 127

AUTOMATIC, ONCE_PER_PULL, PRESS_AND_HOLD, CHARGE, ZOOM_SELECT, LOCK_ON = range(6)
IDLE, FIRING, RECOVERING, LATE_RECOVERY = range(4)
KEEPS_FIRE_REQUEST = 1 << 11
WAITS_FOR_BURST_END = 1 << 9
WAITS_FOR_RECOVERY_END = 1 << 10


def f32(x):
    import struct
    return struct.unpack("<f", struct.pack("<f", x))[0]


def read_weapon(cache, short_name):
    for tag in cache.tags_of("weap"):
        if tag.address and cache.name(tag.index).split("\\")[-1] == short_name:
            a = tag.address
            count, triggers = cache.block(a + 0x2C8)
            weapon = {"triggers": [], "barrels": []}
            for k in range(count):
                t = triggers + 0x40 * k
                weapon["triggers"].append({"behavior": cache.r16(t + 6), "barrel": cache.r16(t + 8), "primary": cache.r16(t + 10)})
            count, barrels = cache.block(a + 0x2D0)
            for k in range(count):
                b = barrels + 0xEC * k
                weapon["barrels"].append({
                    "flags": cache.r32(b), "sps": (cache.rf(b + 4), cache.rf(b + 8)),
                    "burst": (cache.r16(b + 0x1C), cache.r16(b + 0x1E)),
                    "recovery": cache.rf(b + 0x20), "late": cache.rf(b + 0x24),
                    "magazine": cache.r16(b + 0x28), "rounds": cache.r16(b + 0x2A),
                    "level": (cache.rf(b + 0xD4), cache.rf(b + 0xD8)),
                })
            count, magazines = cache.block(a + 0x2C0)
            weapon["loaded"] = cache.r16(magazines + 0xA) if count else 0
            return weapon
    return None


class Barrel:
    def __init__(self, tag):
        self.tag = tag
        self.state = IDLE
        self.requested = False
        self.ticks = 0
        self.timer = 0
        self.count = 0
        self.level = 0.0
        self.accumulator = 0.0
        self.shots_due = 0.0

    def can_fire(self, loaded):
        if self.state == RECOVERING:
            return False
        if self.tag["magazine"] >= 0 and loaded < self.tag["rounds"]:
            return False
        return True

    def begin_recovery(self):
        total = f32(TICKS * self.tag["recovery"])
        ticks = math.floor(f32((1.0 - self.tag["late"]) * total))
        self.accumulator = f32(self.accumulator + f32(total - math.floor(total)))
        if self.accumulator >= 1.0:
            whole = math.floor(self.accumulator)
            self.accumulator = f32(self.accumulator - whole)
            ticks += whole
        self.ticks = ticks
        self.state = RECOVERING

    def begin_late_recovery(self):
        total = math.floor(f32(TICKS * self.tag["recovery"]))
        skipped = math.floor(f32(f32(1.0 - self.tag["late"]) * f32(TICKS * self.tag["recovery"])))
        self.state = LATE_RECOVERY
        self.ticks = total - skipped
        if not self.ticks:
            self.reset()

    def reset(self):
        self.timer = 0
        self.count = 0
        self.state = IDLE
        if not self.tag["flags"] & KEEPS_FIRE_REQUEST:
            self.requested = False

    def shot_is_due(self):
        lower, upper = self.tag["sps"]
        sps = (upper - lower) * self.level + lower
        per_shot = TICKS / sps if sps > 1e-6 else 0.0
        due = not self.count or self.timer + 1.0 >= per_shot
        minimum, maximum = self.tag["burst"]
        if minimum and self.count < minimum:
            can_end, must_end = False, False
        elif maximum and self.count >= maximum:
            can_end, must_end, due = False, True, False
        else:
            can_end, must_end = True, False
        if due and 1.0 > per_shot > 1e-6:
            self.shots_due += 1.0 / per_shot
        return due, can_end, must_end


def shots(weapon, down, length=None):
    """the ticks shots are taken on (each barrel's: (tick, barrel)), DOWN the ticks the trigger is down"""
    trigger = weapon["triggers"][0]
    barrels = [Barrel(tag) for tag in weapon["barrels"]]
    loaded = weapon["loaded"]
    rearmed = True
    down = set(down)
    end = length if length is not None else (max(down) if down else 0) + 120
    taken = []
    for tick in range(end):
        pressed = tick in down
        behavior = trigger["behavior"]
        if behavior == AUTOMATIC:
            b = trigger["barrel"]
            if pressed and b >= 0 and barrels[b].can_fire(loaded):
                barrels[b].requested = True
        elif behavior in (ONCE_PER_PULL, ZOOM_SELECT):
            b = trigger["barrel"]
            if pressed:
                if rearmed and b >= 0 and barrels[b].can_fire(loaded):
                    barrels[b].requested = True
                    rearmed = False
            else:
                rearmed = True
        else:
            raise ValueError("trigger behavior %d is not modeled" % behavior)
        for i, barrel in enumerate(barrels):
            active = False
            if barrel.ticks > 0:
                barrel.ticks -= 1
            state = barrel.state
            if state == IDLE:
                if barrel.requested:
                    other = barrels[1 - i] if len(barrels) > 1 else None
                    wait = other is not None and (
                        (other.state == FIRING and barrel.tag["flags"] & WAITS_FOR_BURST_END) or
                        (other.state == LATE_RECOVERY and barrel.tag["flags"] & WAITS_FOR_RECOVERY_END))
                    if not wait:
                        barrel.state = FIRING
            if barrel.state == FIRING and state in (IDLE, FIRING):
                due, can_end, must_end = barrel.shot_is_due()
                if due:
                    if can_end and not barrel.requested:
                        barrel.begin_recovery()
                    else:
                        barrel.requested = False
                        active = True
                        # (the shot: a round, and its tick)
                        rounds = barrel.tag["rounds"]
                        burst = 0
                        if barrel.shots_due >= 1.0:
                            burst = math.floor(barrel.shots_due)
                            rounds *= burst + 1
                        if barrel.tag["magazine"] < 0 or loaded >= rounds:
                            loaded -= rounds if barrel.tag["magazine"] >= 0 else 0
                            barrel.shots_due -= burst
                            barrel.count += burst + 1
                            taken.append((tick, i))
                        barrel.timer = 0
                elif must_end:
                    barrel.begin_recovery()
                elif can_end and not barrel.requested:
                    barrel.begin_recovery()
                else:
                    active = True
                    barrel.timer = min(barrel.timer + 1, TIMER_LIMIT)
            elif state == RECOVERING:
                if not barrel.ticks:
                    barrel.begin_late_recovery()
            elif state == LATE_RECOVERY:
                if not barrel.ticks:
                    barrel.reset()
            rise, decay = barrel.tag["level"]
            if active:
                barrel.level = min(1.0, f32(barrel.level + f32(rise / TICKS)))
            elif barrel.level > 0.0:
                barrel.level = max(0.0, f32(barrel.level - f32(decay / TICKS)))
    return taken


def main():
    cache = Cache(sys.argv[1])
    for name in sys.argv[2:]:
        weapon = read_weapon(cache, name)
        if not weapon:
            print(name, "not found")
            continue
        print(name, weapon)
        print("  one tap:", shots(weapon, [0]))
        print("  held 75:", shots(weapon, range(75)))


if __name__ == "__main__":
    main()
