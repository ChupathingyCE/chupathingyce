"""Halo 2 multiplayer weapons' shot times against Kirk's barrel.

tools/h2_shot_times.json is a recording of this engine's shot ticks for nine
weapons and their trigger patterns (tools/h2_shot_times.py, Lockout, Xbox
map). tools/h2_barrel_model.py is Halo 2's trigger and barrel timing as a
model, from kirklandsig/halo2-decompiled. With the Halo 2 maps here
(HALO_H2_MAPS or ~/halo-maps/maps_halo2_xbox), the model runs on Lockout's
weapons and each pattern is compared with the recording.

KNOWN lists the patterns where ours and Kirk's differ today. Porting Kirk's
barrel (slice 7) should empty it: a pattern that starts to differ, or one
on the list that starts to agree, fails here until the list says so.
"""
import json
import os
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
RECORDING = ROOT / "tools" / "h2_shot_times.json"

KNOWN = {
    # (a press on the tick after a single shot, the barrel still firing, is kept by Kirk's barrel: its request
    # outlives the recovery, keeps_fire_request; ours drops it)
    ("covenant_carbine", "taps 3"),
    # (an automatic barrel asked on the last held tick fires once its shot is due, after the trigger is let go)
    ("needler", "hold 75"),
    # (an automatic barrel let go recovers for a tick, and a press then is refused: a tap every 2 ticks fires
    # every 4; ours fires every tap)
    ("smg", "taps 2"),
    # (the model stops at the magazine's last round; the game reloads and fires again)
    ("sniper_rifle", "taps 40"),
}


def lockout():
    if os.environ.get("HALO_H2_MAPS"):
        for folder in os.environ["HALO_H2_MAPS"].split(os.pathsep):
            if (Path(folder) / "lockout.map").is_file():
                return Path(folder) / "lockout.map"
    path = Path.home() / "halo-maps" / "maps_halo2_xbox" / "lockout.map"
    return path if path.is_file() else None


def test_the_recording_has_every_weapon():
    recorded = json.loads(RECORDING.read_text())
    for weapon in ("battle_rifle", "smg", "covenant_carbine", "needler", "plasma_pistol", "sniper_rifle"):
        assert recorded[weapon]["taps 40"], weapon
    assert recorded["battle_rifle"]["taps 40"][:3] == [2, 4, 6]  # (a burst: three rounds two ticks apart)


def test_ours_against_kirks_barrel():
    path = lockout()
    if not path:
        pytest.skip("no Halo 2 Lockout map (HALO_H2_MAPS)")
    sys.path.insert(0, str(ROOT / "tools"))
    import h2_shot_times

    recorded = json.loads(RECORDING.read_text())
    expected = h2_shot_times.kirk(str(path), recorded)
    differ = set()
    for weapon, patterns in expected.items():
        if patterns is None:
            continue
        for pattern, ticks in patterns.items():
            if recorded[weapon][pattern] != ticks:
                differ.add((weapon, pattern))
    assert differ == KNOWN
