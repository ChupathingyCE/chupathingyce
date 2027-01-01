"""Halo 2's effects in the headless run (kind 3: source/effects/effects_halo2.c,
the tag records in port/common/halo2/definitions/effect_definitions_halo2.h).

With HALO_H2_ENGINE_EFFECT_CHECK every effect (effe), particle (prt3),
particle model (PRTM), motion rules (pmov) and weather (weat) tag of the
loaded map is read with the records: every block lies in tag memory, the
references name tags of their groups, the emitters' shapes and the rules'
kinds are Kirk's, the weather's boxes are real. On the Xbox maps (Lockout,
the one with a weather, and two more) and on MCC's Lockout.

Firing the SMG on Lockout (HALO_H2_ENGINE_EFFECT_TRACE): each shot makes its
firing effect on the weapon on the tick it fires (K weapon_barrel_fire,
weapon_play_effect), the effect's one event goes active at once (no delay)
for 1/30 second and starts its part, the fire sound, at the weapon's
primary_trigger marker, and three of its four particle systems (the
first is the first person view's, which has no camera here); the effect
finishes with the event and is released once its systems end. With the
sound system on (HALO_H2_ENGINE_SOUND_WAV, as test_halo2_sound.py runs it)
every shot's sound plays. Two runs give the same
trace.

The particles (HALO_H2_ENGINE_PARTICLE_TRACE, source/effects/
particles_halo2.c): each system's live particle count and first particle
each tick. The counts match what the tags ask for, worked out here from
the effect's records: an emitter's rate (particles per 1/30 s, times the
distance fade, which is 1 this near) over the event's duration, one
emission step an event; the emitter-space bursts sit at their emitter and
the world-space smoke drifts off the muzzle. With the machine's seed fixed
(HALO_H2_ENGINE_LOCAL_SEED) two runs give the same places. Needs HALO_H2_XBOX_MAPS (and HALO_H2_MCC_MAPS for MCC) and a built
binary; skips without them. Isolated HOME, save and data folders; the maps
are linked, never copied; no network.
"""
import os
import re
from pathlib import Path

import pytest

import test_halo2_engine_main as engine
import test_halo2_engine_units as units
import test_halo2_sound as sound
import struct

CHECK = re.compile(r"effect tags effects (\d+) particles (\d+) models (\d+) motion (\d+) weather (\d+) "
                   r"blocks (\d+) failures (\d+)")
STATS = re.compile(r"halo2 effects: (\d+) made \((\d+) failed, (\d+) released, (\d+) live\), (\d+) events, (\d+) parts "
                   r"\((\d+) sounds, (\d+) waiting\), (\d+) particle systems \((\d+) ended, (\d+) live\)")
TRACE = re.compile(r"effect (?:new|event|part|system|release|weapon)[^\n]*")
# aimed down at the floor before the start, the trigger held for 30 ticks
FIRE = "10 1.5367 -0.6 0 0 0 0;30 1.5367 -0.6 0 0 0x10000 1;20 1.5367 -0.6 0 0 0 0"


@pytest.mark.parametrize("name", ["lockout", "zanzibar", "coagulation"])
def test_effect_tags_xbox(tmp_path, name):
    if not (engine.MAPS / f"{name}.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    result = engine.run(tmp_path, name, 2, {"HALO_H2_ENGINE_EFFECT_CHECK": "1"})
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    effects, particles, models, motion, weather, blocks, failures = map(int, CHECK.search(output).groups())
    assert failures == 0, output[-3000:]
    assert effects > 100 and particles > 50 and motion > 10 and blocks > 1000
    # (Lockout's snow: the one weather of the twelve maps)
    assert weather == (1 if name == "lockout" else 0)


def test_effect_tags_mcc(tmp_path):
    maps = os.environ.get("HALO_H2_MCC_MAPS")
    if not maps or not (Path(maps) / "lockout.map").is_file():
        pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps)")
    if not sound.game_binary().is_file():
        pytest.skip("no build")
    text, _ = sound.native_run(tmp_path, Path(maps), "maps_halo2_mcc", "lockout",
                               {"HALO_H2_ENGINE_EFFECT_CHECK": "1", "HALO_H2_ENGINE_TICKS": "2"})
    effects, particles, models, motion, weather, blocks, failures = map(int, CHECK.search(text).groups())
    assert failures == 0, text[-3000:]
    assert effects > 100 and particles > 50 and weather == 1


def fire(tmp_path):
    # (the machine's seed fixed: the particles' lifetimes, drawn from it,
    # decide when a system ends)
    output = units.lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_EFFECT_TRACE": "1",
                                          "HALO_H2_ENGINE_LOCAL_SEED": "0x5151"})
    return output, TRACE.findall(output)


PARTICLES = re.compile(r"particles tick (\d+) system (\d+) (\S+)( \(child\))? count (\d+)(?: first (\S+) (\S+) (\S+) age (\S+))?")
PARTICLE_STATS = re.compile(r"halo2 particles: (\d+) born \((\d+) failed\), (\d+) died, (\d+) live")
FIRE_BULLET = "effects\\objects\\weapons\\rifle\\smg\\fire_bullet"


def expected_births(game_map):
    """per third-person system of the SMG's firing effect, the particles one
    shot makes: each emitter's rate (a constant, particles per 1/30 s) times
    the distance fade (1 at the muzzle: inside the definition's near and far
    fades) over the event's one emission step, whole particles only (K
    particle_emitter_update_emission: a remainder within 0.0001 of one
    counts)"""
    def u(fmt, address):
        return struct.unpack_from("<" + fmt, game_map.tags, address - sound.BASE)

    effect = game_map.instances[game_map.names.index(FIRE_BULLET)][2]
    events, events_address = u("iI", effect + 0x14)
    births = {}
    for e in range(events):
        event = events_address + e * 0x38
        duration = u("f", event + 0x10)[0]
        count, systems = u("iI", event + 0x30)
        for s in range(count):
            system = systems + s * 0x38
            tag, location_mode = u("i", system + 4)[0], u("H", system + 0x12)[0]
            near, near_range, _, far, far_range, _ = u("6f", system + 0x18)
            emitters, emitters_address = u("iI", system + 0x30)
            if location_mode == 1:  # first person: no first person view here
                continue
            assert near + near_range < 0.5 < far - far_range
            total = 0
            for j in range(emitters):
                _, _, modifier, modifier_input, size, function = u("hhHhiI", emitters_address + j * 0xB8 + 8)
                kind, flags = u("BB", function)
                low, high = u("ff", function + 4)
                assert kind == 1 and low == high and not flags & 0xF0  # a constant
                rate = low * (1.0 if modifier_input in (-1, 7) or modifier == 0 else None)
                accumulated = rate * 30.0 * duration
                total += int(accumulated + 0.0001)
            name = game_map.names[tag & 0xFFFF]
            births[name] = births.get(name, 0) + total
    return births


def particle_fire(tmp_path):
    output = units.lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_PARTICLE_TRACE": "1",
                                          "HALO_H2_ENGINE_LOCAL_SEED": "0x5151"})
    return output, [m.groups() for m in PARTICLES.finditer(output)]


def test_smg_fire_particles(tmp_path):
    output, lines = particle_fire(tmp_path / "first")
    game_map = sound.XboxMap(str(engine.MAPS / "lockout.map"))
    births = expected_births(game_map)
    assert births == {"effects\\objects\\weapons\\rifle\\smg\\fire_burst_center": 2,
                      "effects\\objects\\weapons\\rifle\\smg\\fire_burst_long": 1,
                      "effects\\objects\\weapons\\rifle\\smg\\muzzle_smoke": 1}, births
    # each system's count while it lives is what one shot makes
    for tick, system, name, child, count, *_ in lines:
        assert not child and int(count) == births[name], (tick, system, name, count)
    born, failed, died, live = map(int, PARTICLE_STATS.search(output).groups())
    assert failed == 0 and born == 16 * sum(births.values()) and died == born and live == 0
    # the bursts are in their emitter's space: at it, barely moving (0.001
    # units a second); the smoke is in the world and leaves the muzzle
    bursts = [line for line in lines if "fire_burst" in line[2]]
    smoke = [line for line in lines if "muzzle_smoke" in line[2]]
    assert bursts and all(abs(float(v)) < 0.01 for line in bursts for v in line[5:8])
    first = {}
    for tick, system, name, _, _, x, y, z, age in smoke:
        first.setdefault(system, []).append((int(tick), float(x), float(y), float(z), float(age)))
    for track in first.values():
        if len(track) > 2:
            (_, x0, y0, z0, a0), (_, x1, y1, z1, a1) = track[0], track[-1]
            assert a1 > a0 and (x1 - x0) ** 2 + (y1 - y0) ** 2 + (z1 - z0) ** 2 > 0.001
    _, again = particle_fire(tmp_path / "second")
    assert lines == again


def test_smg_fire_effects(tmp_path):
    output, trace = fire(tmp_path / "first")
    made = [line for line in trace if line.startswith("effect new") and "fire_bullet" in line]
    # 16 shots in the 30 ticks (the weapons' test), an effect each
    assert len(made) == 16, "\n".join(trace[:40])
    ticks = [int(line.split()[3]) for line in made]
    assert all(b - a == 2 for a, b in zip(ticks, ticks[1:])), ticks
    first = made[0].split()[5]
    lines = [line for line in trace if f"effect {first} " in line or line.startswith(f"effect release tick") and
             line.endswith(f"effect {first}")]
    tick = ticks[0]
    # active at once for a tick (1/30 s), its sound and three systems then
    assert f"effect event tick {tick} effect {first} event 0 active for 0.0333" in lines
    assert any(f"effect part tick {tick} effect {first} event 0 sound sound\\weapons\\smg\\fire" in line for line in lines)
    systems = [line for line in lines if line.startswith(f"effect system tick {tick} effect {first} ")]
    assert len(systems) == 3 and " system 0 " not in "\n".join(systems), "\n".join(lines)
    stats = list(map(int, STATS.search(output).groups()))
    assert stats[0] == 16 and stats[1] == 0 and stats[6] == 16 and stats[8] == 48
    # every effect ends once its systems have (none left at the end)
    assert stats[2] == 16 and stats[3] == 0 and stats[10] == 0
    _, again = fire(tmp_path / "second")
    assert [line for line in trace] == [line for line in again]


def test_smg_fire_sounds_play(tmp_path):
    (tmp_path / "data" / "s8").mkdir(parents=True)
    output = units.lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_EFFECT_TRACE": "1",
                                          "HALO_H2_ENGINE_SOUND_WAV": "d:\\s8\\fire"})
    sounds = [line for line in TRACE.findall(output) if " sound sound\\weapons\\smg\\fire" in line]
    assert len(sounds) == 16 and not any("not played" in line for line in sounds), "\n".join(sounds)
