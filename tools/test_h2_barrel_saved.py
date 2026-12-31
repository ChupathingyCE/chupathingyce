#!/usr/bin/env python3
"""A Halo 2 weapon's barrel kept by a core save and its load.

    python3 tools/test_h2_barrel_saved.py --game build/macos/ChupathingyCE.app/Contents/MacOS/chupathingy \\
        --h2-maps ~/halo-maps/maps_halo2_xbox --halo-maps ~/halo-maps/maps --work /tmp/h2saved

On Lockout (a local game, the probe of h2_spec_probe.c) the battle rifle's
trigger is tapped once: its barrel fires a burst of 3. A core save is made
after the burst's first round, and loaded once the burst is over. The game
is back on the tick of the save, its barrel firing: the burst's other two
rounds come again, as the barrel's state is in the saved game state
(h2_burst.c). A barrel lost at the load would sit idle, the magazine stuck
at the rounds of the save.

Its copy gets its own HOME, save, log and data folders under --work (links
to the maps, nothing copied); nothing reaches the network.
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import h2_shot_times  # noqa: E402

MAGAZINE = 36
BURST = 3
TAP, SAVE, LOAD, END = 130, 134, 260, 420


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--game", required=True)
    parser.add_argument("--h2-maps", required=True)
    parser.add_argument("--halo-maps", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--map", default="lockout")
    parser.add_argument("--timeout", type=int, default=600)
    args = parser.parse_args()
    work = h2_shot_times.prepare(args)
    (work / "probe.txt").write_text("\n".join([
        f"50 trace {END}",
        "60 cmd @weapon 0 battle_rifle",
        f"120 set R {MAGAZINE} 200 0",
        f"{TAP} hold 1 1",
        f"{SAVE} cmd core_save",
        f"{LOAD} cmd core_load",
    ]) + "\n")
    rows = [r for r in h2_shot_times.play(args, END) if r[1] == "battle_rifle"]
    # (the load: the first row whose tick is not past the one before)
    split = next((i for i in range(1, len(rows)) if rows[i][0] <= rows[i - 1][0]), None)
    if split is None:
        print("FAIL: no load seen (the game's ticks never went back)")
        return 1
    before, after = rows[:split], rows[split:]
    fired = MAGAZINE - min(r[2] for r in before)
    at_load = after[0][2]
    least = min(r[2] for r in after[:20])
    print(f"before the load: {fired} rounds fired (rounds {MAGAZINE} -> {MAGAZINE - fired})")
    print(f"the load: back to tick {after[0][0]} with {at_load} rounds; the 20 ticks after it: least {least}")
    if fired != BURST:
        print(f"FAIL: the burst before the save fired {fired}, not {BURST}")
        return 1
    if at_load >= MAGAZINE or at_load <= MAGAZINE - BURST:
        print(f"FAIL: the save was not made inside the burst ({at_load} rounds at the load)")
        return 1
    if least != MAGAZINE - BURST:
        print(f"FAIL: after the load the burst did not go on ({least} rounds, want {MAGAZINE - BURST})")
        return 1
    print("ok   the burst goes on after the load: its barrel was kept")
    return 0


if __name__ == "__main__":
    sys.exit(main())
