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
trace. Needs HALO_H2_XBOX_MAPS (and HALO_H2_MCC_MAPS for MCC) and a built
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
    output = units.lockout(tmp_path, 60, {"HALO_H2_ENGINE_INPUT": FIRE, "HALO_H2_ENGINE_EFFECT_TRACE": "1"})
    return output, TRACE.findall(output)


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
