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
(HALO_H2_ENGINE_LOCAL_SEED) two runs give the same places.

The impacts (source/effects/material_effects_halo2.c, the projectiles'
resolve_collision): each SMG round that hits Lockout's floor plays the
floor material's entry of the round's material effects ('foot') tag at
the hit point, for the event of the round's response to that material.
Both are worked out here from the tags: the response through the
material's parents (K projectile_get_material_response), the event's
entry the same way (K material_effects_find_inherited_entry), with the
event's fallbacks (K material_effects_resolve_event). Needs HALO_H2_XBOX_MAPS (and HALO_H2_MCC_MAPS for MCC) and a built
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
import math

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
    # each firing system's count while it lives is what one shot makes
    # (the rest are the impacts' systems)
    fired = [line for line in lines if line[2] in births]
    assert fired
    for tick, system, name, child, count, *_ in fired:
        assert not child and int(count) == births[name], (tick, system, name, count)
    born, failed, died, live = map(int, PARTICLE_STATS.search(output).groups())
    assert failed == 0 and born >= 16 * sum(births.values()) and died + live == born
    lines = fired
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
    assert lines == [line for line in again if line[2] in births]
    _, all_lines = particle_fire(tmp_path / "third")
    assert all_lines == again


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
    # the rounds' impact effects (the next test) are the rest
    impacts = [line for line in trace if line.startswith("effect new") and "fire_bullet" not in line]
    assert impacts and all("effects\\impact\\" in line for line in impacts), impacts
    assert stats[0] == 16 + len(impacts) and stats[1] == 0 and stats[6] == 16
    fired = {line.split()[5] for line in made}
    fire_systems = [line for line in trace if line.startswith("effect system tick") and line.split()[5] in fired and
                    "fire_bullet" not in line]
    assert len([line for line in fire_systems if "rifle\\smg" in line]) == 48, fire_systems[:6]
    # every firing effect ends once its systems have
    released = {line.split()[5] for line in trace if line.startswith("effect release")}
    assert fired <= released and stats[2] >= 16
    _, again = fire(tmp_path / "second")
    assert [line for line in trace] == [line for line in again]


def test_smg_fire_sounds_play(tmp_path):
    (tmp_path / "data" / "s8").mkdir(parents=True)
    output = units.lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_EFFECT_TRACE": "1",
                                          "HALO_H2_ENGINE_SOUND_WAV": "d:\\s8\\fire"})
    sounds = [line for line in TRACE.findall(output) if " sound sound\\weapons\\smg\\fire" in line]
    assert len(sounds) == 16 and not any("not played" in line for line in sounds), "\n".join(sounds)


MATERIAL_EFFECT = re.compile(r"material effect tick (\d+) projectile (\S+) material (-?\d+) event (\d+) effect (\S+) at (\S+) (\S+) (\S+)")
SMG_BULLET = "objects\\weapons\\rifle\\smg\\projectiles\\smg_bullet"
# K e_projectile_response -> e_material_effect_event
RESPONSE_EVENT = {0: 15, 1: 16, 2: 17, 3: 18, 4: 19, 5: 20, 6: 20}
EVENT_FALLBACK = {16: 15, 17: 15, 19: 16, 20: 19, 13: 14}


def material_effect_entries(game_map, material, event_index):
    """the SMG round's response to a material and its parents, and the
    entries (primary, secondary) its foot tag plays for an event"""
    def u(fmt, address):
        return struct.unpack_from("<" + fmt, game_map.tags, address - sound.BASE)

    def name(index):
        return game_map.names[index & 0xFFFF] if index != -1 else None

    globals_address = [i for i in game_map.instances if i[0] == 0x6D617467][0][2]
    material_count, materials = u("iI", globals_address + 0x150)

    def parents(index):
        while 0 <= index < material_count:
            yield index
            index = u("h", materials + index * 0xB4 + 8)[0]

    projectile = game_map.instances[game_map.names.index(SMG_BULLET)][2]
    foot = u("i", projectile + 0x58)[0]
    count, responses = u("iI", projectile + 0x19C)
    response = None
    for index in parents(material):
        for j in range(count):
            if u("h", responses + j * 0x58 + 0x10)[0] == index:
                response = responses + j * 0x58
                break
        if response:
            break
    main = u("h", response + 2)[0] if response else 0
    alternate = u("h", response + 0x14)[0] if response else 0
    chance = u("f", response + 0x18)[0] if response else 0.0
    events, events_address = u("iI", game_map.instances[foot & 0xFFFF][2])
    resolved = event_index
    while resolved is not None:
        if resolved < events and u("i", events_address + resolved * 0x18 + 0x10)[0] > 0:
            break
        resolved = EVENT_FALLBACK.get(resolved)
    entry_count, entries = u("iI", events_address + resolved * 0x18 + 0x10)
    for index in parents(material):
        for j in range(entry_count):
            entry = entries + j * 0x18
            if u("h", entry + 0x14)[0] == index:
                return name(foot), {RESPONSE_EVENT[main]} | ({RESPONSE_EVENT[alternate]} if chance > 0 else set()), \
                    [n for n in (name(u("i", entry + 4)[0]), name(u("i", entry + 0xC)[0])) if n]
    return name(foot), {RESPONSE_EVENT[main]}, []


def test_smg_rounds_play_the_floors_impact_effect(tmp_path):
    output = units.lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_EFFECT_TRACE": "1",
                                          "HALO_H2_ENGINE_LOCAL_SEED": "0x5151"})
    hits = [m.groups() for m in MATERIAL_EFFECT.finditer(output)]
    level_hits = re.search(r"hits (\d+) on objects, (\d+) on the level", output)
    assert level_hits and int(level_hits.group(2)) == 16, output[-2000:]
    game_map = sound.XboxMap(str(engine.MAPS / "lockout.map"))
    by_tick = {}
    for tick, foot, material, event, effect, x, y, z in hits:
        by_tick.setdefault(int(tick), []).append((foot, int(material), int(event), effect, (float(x), float(y), float(z))))
    # every round played, each its tags' entry for the material it hit
    assert len(by_tick) == 16, hits
    floors = set()
    for tick, effects in by_tick.items():
        foot, material, event, _, point = effects[0]
        expected_foot, events, expected = material_effect_entries(game_map, material, event)
        assert foot == expected_foot and event in events, (tick, effects)
        assert [e[3] for e in effects] == expected, (tick, effects, expected)
        assert all(e[4] == point for e in effects)
        floors.add((material, round(point[2], 3)))
        # the impact effect starts at the point, right after
        assert re.search(r"effect new tick %d effect \d+ %s object -1" % (tick, re.escape(expected[0])), output)
    # Lockout's floor here: one material, one height; its entry names it
    assert len(floors) == 1, floors
    (material, height), = floors
    assert expected[0].endswith("hard_terrain_concrete") and abs(height - -10.4) < 0.01, floors
    # the aim is fixed, so the hits stay close together
    points = [effects[0][4] for effects in by_tick.values()]
    assert max(math.dist(points[0], p) for p in points) < 0.5, points


SPRITES = re.compile(r"halo2 engine: particles: (\d+) locations queued, (\d+) drawn, (\d+) sprites; (\d+) passes missing, "
                     r"(\d+) models and (\d+) other stages not drawn")


def test_smg_fire_particles_drawn(tmp_path):
    # (the render: K particle_systems_queue_for_view puts the seen locations
    # in the transparent queue, and each is drawn as sprites through the
    # prt3's pass, port/common/halo2/render/particle_render_halo2.c; a
    # camera behind the player, 12 ticks into the burst)
    camera = tmp_path / "camera.txt"
    camera.write_text("-0.3 -0.9 -9.0 -0.487 0.752 -0.442 -0.240 0.370 0.898 1.2217\n")
    base = {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_LOCAL_SEED": "0x5151", "HALO_H2_ENGINE_TICKS_FIRST": "22",
            "HALO_H2_ENGINE_FRAMES": "2", "HALO_H2_ENGINE_CAMERA": str(camera), "HALO_H2_ENGINE_DEBUG": "16384"}
    if not (engine.MAPS / "lockout.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")

    def drawn_run(folder, extra):
        # (a run that draws frames ends at the data root's Halo 1 maps check:
        # its exit status isn't the test's)
        result = engine.run(folder, "lockout", 30, extra)
        output = result.stdout + result.stderr
        assert "halo2 engine: drew 2 frames" in output, output[-2000:]
        return output

    output = drawn_run(tmp_path / "on", base)
    frames = [tuple(map(int, groups)) for groups in SPRITES.findall(output)]
    assert len(frames) == 2, output[-3000:]
    queued, drawn, sprites, missing, models, other = frames[-1]
    # (the counts run on: the second frame's are both frames')
    assert queued > 0 and drawn == 2 * queued and sprites >= drawn, frames
    assert missing == 0 and models == 0, frames
    output = drawn_run(tmp_path / "off", dict(base, HALO_H2_ENGINE_PARTICLES="0"))
    assert all(int(groups[0]) == 0 and int(groups[2]) == 0 for groups in SPRITES.findall(output)), output[-2000:]


FOG_BANKS = re.compile(r"halo2 engine: weather: \d+ seen, .* particles, (\d+) fog banks drawn, (\d+) not")
WEATHER = re.compile(r"halo2 engine: weather: (\d+) seen, (\d+) volumes drawn \((\d+) not read\), (\d+) particles")


def test_lockout_weather_drawn(tmp_path):
    # (the render: K weather_update_and_render, the structure's weather for
    # the clusters the view sees, its particles moved and drawn,
    # port/common/halo2/render/weather_halo2.c; the headless frames' time
    # stands still, so HALO_H2_ENGINE_WEATHER_SECONDS moves it a tick a frame)
    if not (engine.MAPS / "lockout.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    camera = tmp_path / "camera.txt"
    camera.write_text("-8.992137 1.025707 -9.580014 0.695921 0.718118 0.0 0.0 0.0 1.0 1.22173\n")
    base = {"HALO_H2_ENGINE_FRAMES": "4", "HALO_H2_ENGINE_CAMERA": str(camera), "HALO_H2_ENGINE_DEBUG": "16384",
            "HALO_H2_ENGINE_WEATHER_SECONDS": "0.0333333"}
    result = engine.run(tmp_path / "on", "lockout", 2, base)
    output = result.stdout + result.stderr
    frames = [tuple(map(int, groups)) for groups in WEATHER.findall(output)]
    assert len(frames) == 4, output[-3000:]
    seen, drawn, missing, particles = frames[-1]
    # (Lockout's snow: one weather, one volume of 1024 particles)
    assert seen == 1 and drawn == 1 and missing == 0 and 900 < particles <= 1024, frames
    # (its one fog bank, K weather_layer_draw: drawn where the device reads the
    # depth as a color texture, bgfx in a window; headless here, counted)
    banks = [tuple(map(int, groups)) for groups in FOG_BANKS.findall(output)]
    assert len(banks) == 4 and all(drawn + skipped == 1 for drawn, skipped in banks), banks
    result = engine.run(tmp_path / "off", "lockout", 2, dict(base, HALO_H2_ENGINE_WEATHER="0"))
    assert all(int(groups[3]) == 0 for groups in WEATHER.findall(result.stdout + result.stderr))
