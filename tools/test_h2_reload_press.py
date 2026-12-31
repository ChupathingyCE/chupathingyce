#!/usr/bin/env python3
"""A press interrupting the Halo 2 shotgun's reload.

    python3 tools/test_h2_reload_press.py --game build/macos/ChupathingyCE.app/Contents/MacOS/chupathingy \\
        --h2-maps ~/halo-maps/maps_halo2_xbox --halo-maps ~/halo-maps/maps --work /tmp/h2reload

On Lockout (a local game, the probe of h2_spec_probe.c) the shotgun's
magazine is emptied, so its reload begins, a shell at a time. Once two
shells are in, the trigger is tapped for one tick in the middle of the
third (the shot leaves a round, so no reload of an empty magazine follows).
Halo 2's shotgun reloads in stages (its reload style 1), and a press stops
the reload and fires (Kirk's weapon_barrel_can_fire @0x102540, h2_burst.c):
the round goes within a few ticks of the tap, and no shell goes in after
it. A reload no press interrupts lets the tap go (no round fired) and goes
on loading.

Its copy gets its own HOME, save, log and data folders under --work (links
to the maps, nothing copied); nothing reaches the network.
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import h2_shot_times  # noqa: E402

EMPTY, END = 120, 420
SPOT = "-9.569 -4.492 -10.1 0"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--game", required=True)
    parser.add_argument("--h2-maps", required=True)
    parser.add_argument("--halo-maps", required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--map", default="lockout")
    parser.add_argument("--tap", type=int, default=0, help="the tap's tick (default: half a shell after the second shell)")
    parser.add_argument("--shots", action="store_true", help="screenshots (work/shots) as the round goes, 4 and 12 ticks on")
    parser.add_argument("--timeout", type=int, default=600)
    args = parser.parse_args()
    work = h2_shot_times.prepare(args)

    def run(tap, commands=""):
        lines = [f"50 trace {END}", "60 cmd @weapon 0 shotgun", f"{EMPTY} set R 0 200 0"]
        if tap:
            lines.append(f"{tap} hold 1 1")
        (work / "probe.txt").write_text("\n".join(lines) + "\n")
        return [r for r in h2_shot_times.play(args, END, commands) if r[1] == "shotgun" and r[0] >= EMPTY]

    tap = args.tap
    if not tap:
        # (a run without the tap: the first two shells' ticks)
        rows = run(0)
        shells = [rows[i][0] for i in range(1, len(rows)) if rows[i][2] > rows[i - 1][2]]
        if len(shells) < 3:
            print(f"FAIL: the reload loaded {len(shells)} shells")
            return 1
        tap = (shells[1] + shells[2]) // 2
        print(f"shells in at ticks {shells[:4]}: the tap at {tap}")
    # (the screenshots from one spot, whatever the spawn: a corridor on Lockout)
    rows = run(tap, f"L100:@goto {SPOT};" + "".join(f"L{tap + k}:@shot reload_tap_plus_{k};" for k in (2, 6, 14))
               if args.shots else "")
    at_tap = next(r[2] for r in rows if r[0] >= tap)
    after = [r for r in rows if tap <= r[0] <= tap + 6]
    fired = any(r[2] < at_tap for r in after)
    shot = next((r[0] for r in after if r[2] < at_tap), None)
    later = [r[2] for r in rows if tap + 6 < r[0] <= tap + 90]
    print(f"rounds at the tap {at_tap}; the round fired at tick {shot}; rounds 90 ticks on: {later[-1] if later else None}")
    if not fired:
        print("FAIL: the tap fired no round (the reload kept the press out)")
        return 1
    if later and max(later) > at_tap - 1:
        print("FAIL: the reload went on after the shot")
        return 1
    print("ok   the press stopped the reload and fired")
    return 0


if __name__ == "__main__":
    sys.exit(main())
