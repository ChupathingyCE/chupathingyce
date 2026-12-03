#!/usr/bin/env python3
"""The rd_ draw hash's own check (debug.draw_hash's "rd hash" line, bgfx's
bg_rd_hash_draw): that it sees what it is there to see. Moving a calling
file onto render_device.h is checked by the rd_ hash staying the same, so a
field the hash left out would let a wrong move through unseen.

The build plays a map from its start to --tick under the fixed step, as
tools/draw_hash.py runs it, twice as it is (the ticks those two differ
on are left out) and once for each part of the lowering made wrong on
purpose (HALO_RD_HASH_FAULT: the pixel variant, the
pipeline key, the draw record's values). Each wrong run must leave the
Direct3D 8 draw hash as the plain run's on every tick (the game handed the
same draws over) and move the rd_ hash on every tick that drew.

    python3 tools/test_rd_hash.py --binary build/macos/ChupathingyCE.app/Contents/MacOS/chupathingy

Needs a build with bgfx and HALO_DATA_ROOT_SCRIPT (a script that makes a
data root of links to your maps, as tools/renderer_gate.py does); under
pytest it is skipped unless HALO_RD_HASH_BINARY names the build.
"""
import argparse
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import draw_hash  # noqa: E402

FAULTS = ("variant", "key", "record")
DEFAULT_MAP = "a10"
DEFAULT_TICK = 150


def play(binary, game_map, tick, work, label, settings, display=None):
    """the map played to tick under the fixed step, with the draw hash: its
    frames by tick"""
    import renderer_gate as gate
    folder = Path(work) / label
    environment = {"HALO_RENDERER": "bgfx", "HALO_DRAW_HASH": "1", "HALO_FIXED_STEP": "1",
                   "HALO_INTERPOLATION": "true", "HALO_HIDDEN_WINDOW": "1"}
    environment.update(settings)
    text = ""
    try:
        with gate.Game(binary, game_map, "bgfx", folder, "640x480", tick, environment, None, None, display):
            deadline = time.time() + 60
            while time.time() < deadline:
                text = (folder / "out.log").read_text(errors="replace")
                if text.count(f" tick {tick} ") >= 4:
                    break
                time.sleep(0.5)
        text = (folder / "out.log").read_text(errors="replace")
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    ticks = {}
    for frame in draw_hash.parse(text):
        if frame["tick"] > 0:
            ticks.setdefault(frame["tick"], frame)
    return ticks


def check(binary, game_map=DEFAULT_MAP, tick=DEFAULT_TICK, work=None, display=None):
    """problems found, and a line for each fault"""
    work = work or tempfile.mkdtemp(prefix="rd-hash-")
    plain = play(binary, game_map, tick, work, "plain", {}, display)
    again = play(binary, game_map, tick, work, "plain-again", {}, display)
    problems, lines = [], []
    if not plain or all(frame["rd_set"] is None for frame in plain.values()):
        return [f"the plain run on {game_map} has no rd hash lines (bgfx and debug.draw_hash?)"], lines
    # (the ticks two plain runs differ on prove nothing either way: a level's
    # load frames, what streams in on its own time; left out, as
    # tools/draw_hash.py's --repeat leaves them out)
    unsteady = {t for t in set(plain) & set(again) if draw_hash.key(plain[t]) != draw_hash.key(again[t])}
    lines.append(f"plain: {len(unsteady)} ticks differ between two plain runs, left out")
    for fault in FAULTS:
        wrong = play(binary, game_map, tick, work, fault, {"HALO_RD_HASH_FAULT": fault}, display)
        common = sorted((set(plain) & set(wrong)) - unsteady)
        drawn = [t for t in common if plain[t]["draws"]]
        d3d_moved = [t for t in common if (plain[t]["stream"], plain[t]["set"]) != (wrong[t]["stream"], wrong[t]["set"])]
        rd_still = [t for t in drawn if (plain[t]["rd_stream"], plain[t]["rd_set"]) ==
                    (wrong[t]["rd_stream"], wrong[t]["rd_set"])]
        lines.append(f"{fault}: {len(common)} ticks, {len(drawn)} drew; the draw hash moved on {len(d3d_moved)}, "
                     f"the rd hash stayed on {len(rd_still)}")
        if not common:
            problems.append(f"{fault}: no ticks in common with the plain run")
        if d3d_moved:
            problems.append(f"{fault}: the Direct3D 8 draw hash moved on ticks {draw_hash.ranges(d3d_moved)}")
        if rd_still:
            problems.append(f"{fault}: the rd hash did not move on ticks {draw_hash.ranges(rd_still)}")
    return problems, lines


def test_rd_hash_sees_the_lowering(tmp_path):
    """pytest: the check, when a build is named (CI's runners have no maps)"""
    import pytest

    binary = os.environ.get("HALO_RD_HASH_BINARY")
    if not binary or not os.path.exists(binary) or not os.environ.get("HALO_DATA_ROOT_SCRIPT"):
        pytest.skip("no build or maps (HALO_RD_HASH_BINARY, HALO_DATA_ROOT_SCRIPT)")
    problems, _ = check(binary, work=str(tmp_path))
    assert not problems, "\n".join(problems)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--binary", required=True)
    parser.add_argument("--map", default=DEFAULT_MAP)
    parser.add_argument("--tick", type=int, default=DEFAULT_TICK)
    parser.add_argument("--xvfb", help="an Xvfb display to start for each game (:96), on Linux")
    arguments = parser.parse_args()
    problems, lines = check(arguments.binary, arguments.map, arguments.tick, display=arguments.xvfb)
    for line in lines:
        print(line)
    for problem in problems:
        print("FAILED:", problem)
    print("rd hash: sees every part of the lowering" if not problems else "rd hash: problems above")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
