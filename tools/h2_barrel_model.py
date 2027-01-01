#!/usr/bin/env python3
"""Halo 2's trigger and barrel fire timing, as a model, for checking ours.

    python3 tools/h2_barrel_model.py MAP [WEAPON ...]

A step-by-step model of the trigger and barrel part of Halo 2's weapon
update, written from kirklandsig/halo2-decompiled 3768648:

- src/weapons/weapons.cpp weapon_tick @0xfdfb0: the heat, then the
  triggers' requests (automatic, once per pull, zoom select, press and hold,
  charge, lock-on without a target), then each barrel's state (idle, firing,
  recovering, late recovery), all in the same tick;
- src/weapons/weapon_holder.cpp weapon_barrel_shot_is_due @0x102100;
- src/weapons/weapons.cpp weapon_barrel_can_fire @0x102540, weapon_barrel_take_shot
  @0x102fb0, weapon_barrel_begin_recovery @0x103e60,
  weapon_barrel_begin_late_recovery @0x103f60, weapon_barrel_reset @0x103dd0;
- the press-and-hold trigger's analog pull and its charge:
  weapon_trigger_read_pull @0x1027b0, weapon_trigger_can_charge @0x103a90,
  weapon_trigger_begin_charging @0x103ce0, weapon_trigger_set_charged
  @0x102d60, weapon_trigger_fire_charged_shot @0x102e10.

The order is the retail XBE's: in weapon_tick every call of the trigger
loop to weapon_barrel_can_fire (0xfe6cb..0xfeeea) comes before the barrel
loop's state switch (0xff0bc), whose idle case falls into the firing case
on the same tick; weapon_barrel_can_fire refuses a barrel in state 2,
recovering (0x102653). The recoveries' arithmetic is the XBE's:
weapon_barrel_begin_recovery's in single precision (SSE),
weapon_barrel_begin_late_recovery's in the x87's (here, double).

The weapon's values come from the map (the weapon at 0x150..0x168, its
magazine, trigger and barrel blocks at 0x2C0, 0x2C8 and 0x2D0, offsets as
include/weapon_definition.h has them). Each pattern starts with a full
magazine (or a fresh battery) and no heat. A pull is digital: 255 on the
ticks the trigger is down, 0 on the others, a pad's trigger pulled all the
way. It does not model lock-on targets (a lock-on trigger fires as a player
with no target's) or dual wielding. A battery is weapon["age"] (0 fresh, 1
spent; this engine's age): a barrel's battery cost a shot (@A8) is added on a
shot taken, and where the weapon stops when depleted (@12C bit 11) a spent
battery's shot is a dry fire, and its barrel, dry fired, cannot fire again
until the trigger is let go (weapon_barrel_can_fire @0x102540,
weapon_barrel_take_shot @0x102fb0). A reload is the unit's
animation and this engine's (its 13-tick wait after a burst weapon's last
round is measured, h2_burst.c), not the barrel's: with weapon["reload"]
set, an emptied magazine is full again that many ticks after the shot that
emptied it; without it the model stops at the magazine's last round.

shots(weapon, down) gives the ticks a shot is taken on, for DOWN, the ticks
the trigger is down on (tick 0 the first). tools/h2_shot_times.py compares
these with the game's.
"""
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from h2_damage_table import Cache  # noqa: E402

TICKS = 30
TIMER_LIMIT = 127
HOLD_TICK_LIMIT = 255
PULL_REVERSAL = 20
FULL_PULL = 250

AUTOMATIC, ONCE_PER_PULL, PRESS_AND_HOLD, CHARGE, ZOOM_SELECT, LOCK_ON = range(6)
ACTION_FIRE, ACTION_CHARGE, ACTION_TRACK, ACTION_FIRE_REVERSED = range(4)
EXPIRED_FIRE = 2
T_IDLE, T_CHARGING, T_CHARGED, T_TIMED_RELEASE = 0, 1, 2, 4
IDLE, FIRING, RECOVERING, LATE_RECOVERY = range(4)
WAITS_FOR_BURST_END = 1 << 9
WAITS_FOR_RECOVERY_END = 1 << 10
KEEPS_FIRE_REQUEST = 1 << 11
PRESS_BLOCKS_HOLD = 1


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


SECONDS_PER_TICK = f32(1.0 / TICKS)


def read_weapon(cache, short_name):
    for tag in cache.tags_of("weap"):
        if tag.address and cache.name(tag.index).split("\\")[-1] == short_name:
            a = tag.address
            weapon = {"triggers": [], "barrels": [], "reload": None, "age": 0.0,
                      "stops_when_depleted": bool(cache.r32(a + 0x12C) >> 11 & 1),
                      "heat": {"recovery": cache.rf(a + 0x150), "overheat": cache.rf(a + 0x154),
                               "loss": cache.rf(a + 0x160), "overheated_loss": cache.rf(a + 0x168)}}
            count, triggers = cache.block(a + 0x2C8)
            for k in range(count):
                t = triggers + 0x40 * k
                weapon["triggers"].append({
                    "flags": cache.r32(t) & 0xFF, "behavior": cache.r16(t + 6), "barrel": cache.r16(t + 8),
                    "primary": cache.r16(t + 10), "hold_time": cache.rf(t + 0x10), "hold_threshold": cache.rf(t + 0x14),
                    "hold_action": cache.r16(t + 0x18), "press_action": cache.r16(t + 0x1A),
                    "charge_time": cache.rf(t + 0x1C), "charged_time": cache.rf(t + 0x20),
                    "expired_action": cache.r16(t + 0x24), "release_time": cache.rf(t + 0x2C),
                })
            count, barrels = cache.block(a + 0x2D0)
            for k in range(count):
                b = barrels + 0xEC * k
                weapon["barrels"].append({
                    "flags": cache.r32(b), "sps": (cache.rf(b + 4), cache.rf(b + 8)),
                    "burst": (cache.r16(b + 0x1C), cache.r16(b + 0x1E)),
                    "recovery": cache.rf(b + 0x20), "late": cache.rf(b + 0x24),
                    "magazine": cache.r16(b + 0x28), "rounds": cache.r16(b + 0x2A),
                    "heat": cache.rf(b + 0xA4), "battery": cache.rf(b + 0xA8), "level": (cache.rf(b + 0xD4), cache.rf(b + 0xD8)),
                })
            count, magazines = cache.block(a + 0x2C0)
            weapon["loaded"] = cache.r16(magazines + 0xA) if count else 0
            return weapon
    return None


def real_to_long(x):
    return int(math.floor(x + 0.5))


def signed_char(x):
    return ((x + 128) & 0xFF) - 128


class Barrel:
    def __init__(self, tag):
        self.tag = tag
        self.state = IDLE
        self.requested = False
        self.dry = False
        self.ticks = 0
        self.timer = 0
        self.count = 0
        self.level = 0.0
        self.accumulator = 0.0
        self.shots_due = 0.0

    def begin_recovery(self):
        # (0x103e60, single precision)
        total = f32(TICKS * f32(self.tag["recovery"]))
        partial = f32(f32(1.0 - self.tag["late"]) * total)
        ticks = math.floor(partial)
        self.accumulator = f32(self.accumulator + f32(total - math.floor(total)))
        if self.accumulator >= 1.0:
            whole = math.floor(self.accumulator)
            self.accumulator = f32(self.accumulator - whole)
            ticks += whole
        self.ticks = ticks
        self.state = RECOVERING

    def begin_late_recovery(self):
        # (0x103f60, the x87's precision)
        total = math.floor(TICKS * self.tag["recovery"])
        skipped = math.floor((1.0 - self.tag["late"]) * TICKS * self.tag["recovery"])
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
        sps = f32(f32(f32(upper - lower) * self.level) + lower)
        per_shot = f32(TICKS / sps) if sps > 1e-6 else 0.0
        due = not self.count or self.timer + 1.0 >= per_shot
        minimum, maximum = self.tag["burst"]
        if minimum and self.count < minimum:
            can_end, must_end = False, False
        elif maximum and self.count >= maximum:
            can_end, must_end, due = False, True, False
        else:
            can_end, must_end = True, False
        if self.dry:
            due, must_end = False, True
        elif due and 1.0 > per_shot > 1e-6:
            self.shots_due = f32(self.shots_due + f32(1.0 / per_shot))
        return due, can_end, must_end


class Weapon:
    def __init__(self, weapon):
        self.w = weapon
        self.trigger = weapon["triggers"][0]
        self.barrels = [Barrel(tag) for tag in weapon["barrels"]]
        self.loaded = weapon["loaded"]
        self.reload_at = None
        self.age = f32(weapon.get("age", 0.0))
        self.heat = 0.0
        self.overheated = False
        self.blocked = False
        # (the trigger)
        self.state = T_IDLE
        self.timer = 0
        self.rearmed = True
        self.detected_press = False
        self.detected_hold = False
        # (the weapon's pull)
        self.pull = 0
        self.previous = 0
        self.direction = 0
        self.baseline = 0
        self.hold_ticks = 0

    def can_fire(self, b):
        if b < 0 or b >= len(self.barrels):
            return False
        barrel = self.barrels[b]
        if self.depleted() and barrel.dry:
            return False
        if barrel.state == RECOVERING or self.overheated:
            return False
        if barrel.tag["magazine"] >= 0:
            if self.loaded < barrel.tag["rounds"] and barrel.dry:
                return False
            if self.reload_at is not None:
                return False
        return True

    def depleted(self):
        return self.w.get("stops_when_depleted") and self.age >= 1.0

    def can_charge(self):
        b = self.trigger["primary"]
        return not (0 <= b < len(self.barrels) and self.barrels[b].state) and self.age < 1.0

    def request(self, b):
        if 0 <= b < len(self.barrels):
            self.barrels[b].requested = True

    def clear_dry(self, b):
        if 0 <= b < len(self.barrels) and self.barrels[b].state != FIRING:
            self.barrels[b].dry = False

    def hold(self, ticks, threshold):
        delta = self.pull - self.baseline
        self.hold_ticks = signed_char(min(self.hold_ticks + 1, HOLD_TICK_LIMIT))
        if self.hold_ticks >= ticks:
            if delta < threshold and self.pull < FULL_PULL:
                return True, False
            return False, True
        return False, False

    def read_pull(self):
        """weapon_trigger_read_pull @0x1027b0: (press, hold, release)"""
        t = self.trigger
        ticks = real_to_long(f32(TICKS * t["hold_time"]))
        threshold = int(f32(t["hold_threshold"] * 255.0)) & 0xFF
        pressed = held = released = False
        if self.pull < self.previous:
            if self.direction == 1:
                if self.previous - self.baseline > PULL_REVERSAL:
                    pressed = True
                self.direction = -1
                self.baseline = self.previous
                self.hold_ticks = 0
        elif self.pull == self.previous:
            if self.direction == 1:
                pressed, held = self.hold(ticks, threshold)
        elif self.direction == -1:
            if self.baseline - self.previous > PULL_REVERSAL:
                released = True
            self.baseline = self.previous
            self.direction = 1
            self.hold_ticks = 0
        elif not self.direction:
            self.baseline = 0
            self.direction = 1
            self.hold_ticks = 0
        else:
            pressed, held = self.hold(ticks, threshold)
        if not self.pull and not pressed and not held:
            released = True
        elif not released:
            if pressed and (self.detected_press or self.detected_hold):
                pressed = False
            if held and (self.detected_hold or (t["flags"] & PRESS_BLOCKS_HOLD and self.detected_press)):
                held = False
        self.previous = self.pull
        self.pull = 0
        return pressed, held, released

    def action(self, action, press):
        t = self.trigger
        fire, reverse = (t["barrel"], t["primary"]) if press else (t["primary"], t["barrel"])
        if action == ACTION_FIRE:
            if self.can_fire(fire):
                self.request(fire)
        elif action == ACTION_FIRE_REVERSED:
            if self.can_fire(reverse):
                self.request(reverse)
        elif action == ACTION_CHARGE:
            if self.can_charge():
                self.state = T_CHARGING
                self.timer = real_to_long(f32(TICKS * t["charge_time"]))

    def fire_charged_shot(self):
        t = self.trigger
        if t["release_time"] > 0.0:
            self.state = T_TIMED_RELEASE
            self.timer = real_to_long(f32(TICKS * t["release_time"]))
            return
        self.request(t["primary"])
        self.state = T_IDLE
        self.timer = 0
        self.detected_press = self.detected_hold = False

    def heat_update(self):
        h = self.w["heat"]
        if self.heat > 0.0:
            if self.heat >= h["overheat"] and not self.overheated:
                self.overheated = True
            rate = h["overheated_loss"] if self.overheated and h["overheated_loss"] > 0.0 else h["loss"]
            self.heat = max(0.0, f32(self.heat - f32(SECONDS_PER_TICK * rate)))
            if self.overheated and h["recovery"] > self.heat:
                self.overheated = False

    def triggers_update(self, pressed):
        t = self.trigger
        down = pressed and not self.blocked
        if self.timer > 0:
            self.timer -= 1
        b = t["barrel"]
        if self.state == T_IDLE:
            behavior = t["behavior"]
            if behavior == AUTOMATIC:
                if down and self.can_fire(b):
                    self.request(b)
                if not down:
                    self.clear_dry(b)
            elif behavior in (ONCE_PER_PULL, ZOOM_SELECT, LOCK_ON):
                # (zoom select unzoomed; lock-on: a player with no target fires the trigger's barrel)
                if down:
                    if self.rearmed and self.can_fire(b):
                        self.request(b)
                        self.rearmed = False
                else:
                    self.rearmed = True
                    self.clear_dry(b)
            elif behavior == PRESS_AND_HOLD:
                if self.blocked:
                    self.previous = self.pull = 0
                    self.direction = 0
                elif self.pull > 0 or self.previous > 0:
                    press, hold, release = self.read_pull()
                    if press:
                        self.detected_press = True
                        self.action(t["press_action"], True)
                    if hold:
                        self.detected_hold = True
                        self.action(t["hold_action"], False)
                    if release:
                        self.detected_press = self.detected_hold = False
                        self.clear_dry(t["barrel"])
                        self.clear_dry(t["primary"])
                else:
                    self.detected_press = self.detected_hold = False
                    self.clear_dry(t["barrel"])
                    self.clear_dry(t["primary"])
            elif behavior == CHARGE:
                if down and self.can_charge():
                    self.state = T_CHARGING
                    self.timer = real_to_long(f32(TICKS * t["charge_time"]))
                else:
                    self.clear_dry(b)
        elif self.state == T_CHARGING:
            if self.timer:
                if not down:
                    self.request(b)
                    self.state, self.timer = T_IDLE, 0
            else:
                self.state = T_CHARGED
                self.timer = real_to_long(f32(TICKS * t["charged_time"]))
        elif self.state == T_CHARGED:
            if not down and not self.blocked:
                self.fire_charged_shot()
            if not self.timer and t["expired_action"] == EXPIRED_FIRE:
                self.fire_charged_shot()

    def take_shot(self, barrel):
        rounds = barrel.tag["rounds"]
        burst = 0
        if barrel.shots_due >= 1.0:
            burst = math.floor(barrel.shots_due)
            rounds *= burst + 1
        fired = True
        if barrel.tag["magazine"] >= 0:
            if self.loaded < rounds and self.loaded >= barrel.tag["rounds"]:
                burst, rounds = 0, barrel.tag["rounds"]
            fired = self.loaded >= rounds and not self.depleted()
            if fired:
                self.loaded -= rounds
        else:
            fired = not self.depleted()
        if fired:
            self.age = min(1.0, f32(self.age + f32(barrel.tag.get("battery", 0.0))))
            barrel.shots_due = f32(barrel.shots_due - burst)
            barrel.count += burst + 1
            self.heat = min(1.0, f32(self.heat + barrel.tag["heat"]))
        else:
            barrel.dry = True
        barrel.timer = 0
        return fired

    def barrels_update(self, tick, taken):
        for i, barrel in enumerate(self.barrels):
            active = False
            if barrel.ticks > 0:
                barrel.ticks -= 1
            if barrel.state == IDLE:
                if self.blocked:
                    barrel.requested = False
                elif barrel.requested:
                    other = self.barrels[1 - i] if len(self.barrels) > 1 else None
                    wait = other is not None and (
                        (other.state == FIRING and barrel.tag["flags"] & WAITS_FOR_BURST_END) or
                        (other.state == LATE_RECOVERY and barrel.tag["flags"] & WAITS_FOR_RECOVERY_END))
                    if not wait:
                        barrel.state = FIRING
            if barrel.state == FIRING:
                if self.blocked:
                    barrel.begin_recovery()
                else:
                    due, can_end, must_end = barrel.shot_is_due()
                    if due:
                        if can_end and not barrel.requested:
                            barrel.begin_recovery()
                        else:
                            barrel.requested = False
                            active = True
                            if self.take_shot(barrel):
                                taken.append((tick, i))
                                # (the magazine emptied: this engine's reload, full again weapon["reload"] ticks on)
                                if (barrel.tag["magazine"] >= 0 and self.loaded < barrel.tag["rounds"] and
                                        self.w.get("reload") is not None and self.reload_at is None):
                                    self.reload_at = tick + self.w["reload"]
                    elif must_end:
                        barrel.begin_recovery()
                    elif can_end and not barrel.requested:
                        barrel.begin_recovery()
                    else:
                        active = True
                        barrel.timer = min(barrel.timer + 1, TIMER_LIMIT)
            elif barrel.state == RECOVERING:
                if not barrel.ticks:
                    barrel.begin_late_recovery()
            elif barrel.state == LATE_RECOVERY:
                if not barrel.ticks:
                    barrel.reset()
            rise, decay = barrel.tag["level"]
            if active:
                barrel.level = min(1.0, f32(barrel.level + f32(rise * SECONDS_PER_TICK)))
            elif barrel.level > 0.0:
                barrel.level = max(0.0, f32(barrel.level - f32(decay * SECONDS_PER_TICK)))

    def step(self, tick, pressed, taken):
        self.heat_update()
        self.blocked = self.overheated
        # (the magazine's work, before the triggers: a reload done)
        if self.reload_at is not None and tick >= self.reload_at:
            self.loaded = self.w["loaded_full"]
            self.reload_at = None
        self.pull = 255 if pressed else 0
        self.triggers_update(pressed)
        self.barrels_update(tick, taken)


def shots(weapon, down, length=None):
    """the ticks shots are taken on (each barrel's: (tick, barrel)), DOWN the ticks the trigger is down"""
    behavior = weapon["triggers"][0]["behavior"]
    if behavior not in range(6):
        raise ValueError("trigger behavior %d is not modeled" % behavior)
    weapon = dict(weapon)
    weapon.setdefault("loaded_full", weapon["loaded"])
    state = Weapon(weapon)
    down = set(down)
    end = length if length is not None else (max(down) if down else 0) + 120
    taken = []
    for tick in range(end):
        state.step(tick, tick in down, taken)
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
