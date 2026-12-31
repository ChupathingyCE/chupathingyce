#!/usr/bin/env python3
"""Halo 2 multiplayer weapons' shot times, recorded from the game.

    python3 tools/h2_shot_times.py --game build/macos/ChupathingyCE.app/Contents/MacOS/chupathingy \\
        --h2-maps ~/halo-maps/maps_halo2_xbox --halo-maps ~/halo-maps/maps --work /tmp/h2shots \\
        --out shots.json [--compare tools/h2_shot_times.json]
    python3 tools/h2_shot_times.py --recorded shots.json --kirk ~/halo-maps/maps_halo2_xbox/lockout.map

Plays a Halo 2 multiplayer map as a local game with the test probe
(h2_spec_probe.c) and fires each weapon below with the same trigger patterns:
one-tick taps far apart, the trigger held, and taps at a few fixed spacings
(and, for the plasma pistol, charges held for a while and let go). Each
pattern starts with a full magazine (or a fresh battery) and the weapon cool.
A shot is a tick on which the weapon's loaded rounds fall or its battery's
age rises. The ticks are written per weapon and pattern, from the pattern's
first tick.

With --compare it prints every pattern whose ticks differ from a recording
(the one in tools/ is the barrel timing before Kirk's barrel was ported) and
exits 1 when one does. With --kirk it prints each pattern beside Kirk's
barrel's ticks for it (tools/h2_barrel_model.py), shifted by the input's
latency: the battle rifle's first shot of its first pattern.

Its copy gets its own HOME, save, log and data folders under --work (links to
the maps, nothing copied); nothing reaches the network (a local split screen
game, no game list, no map repositories).
"""
import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

# (name for "@weapon", magazine, patterns' tap spacings)
WEAPONS = [
    ("battle_rifle", 36, (6, 8, 10, 12, 14)),
    ("smg", 60, (2, 3, 4, 5, 6)),
    ("covenant_carbine", 18, (3, 4, 5, 6, 7, 8)),
    ("needler", 20, (2, 3, 4, 5, 6)),
    ("plasma_pistol", 0, (2, 3, 4, 5, 6)),
    ("sniper_rifle", 4, (12, 16, 17, 18, 20)),
    ("magnum", 12, (3, 4, 5, 6)),
    ("plasma_rifle", 0, (2, 3, 4)),
    ("shotgun", 12, (20, 30, 32, 34)),
]
TAPS = 6          # taps a pattern
HOLD = 75         # ticks the trigger is held
REST = 120        # ticks between patterns (the weapon cools, its recovery ends)
CHARGES = (10, 20, 30, 60)
# (a battery all but spent, its age at the pattern's start: the plasma rifle 4 shots from spent, the pistol 3 - patterns
# "battery 75", the trigger held, and "battery-taps 4")
BATTERY = {"plasma_rifle": 0.9915, "plasma_pistol": 0.9890}
BATTERY_TAPS = 4

PROBE_LINE = re.compile(r"chupathingyce: probe (-?\d+): .*\| w\d+ ([a-z_]+) ld (-?\d+) tot (-?\d+) .*\| heat ([0-9.-]+) oh (-?\d+) age ([0-9.-]+)")


def probe_script(path):
    """the probe file; [(weapon, pattern, start tick, end tick)]"""
    lines = []
    patterns = []
    tick = 60

    def refill(name, magazine, age=0):
        lines.append(f"{tick} set R {magazine if magazine else -1} 200 {age}")

    for name, magazine, spacings in WEAPONS:
        lines.append(f"{tick} cmd @weapon 0 {name}")
        tick += 60
        refill(name, magazine)
        tick += 10
        start = tick
        for _ in range(TAPS):
            lines.append(f"{tick} hold 1 1")
            tick += 40
        patterns.append((name, "taps 40", start, tick))
        tick += REST
        refill(name, magazine)
        tick += 10
        start = tick
        lines.append(f"{tick} hold 1 {HOLD}")
        tick += HOLD
        patterns.append((name, f"hold {HOLD}", start, tick + 30))
        tick += REST
        for spacing in spacings:
            refill(name, magazine)
            tick += 10
            start = tick
            for _ in range(TAPS):
                lines.append(f"{tick} hold 1 1")
                tick += spacing
            patterns.append((name, f"taps {spacing}", start, tick + 30))
            tick += REST
        if name == "plasma_pistol":
            for held in CHARGES:
                refill(name, magazine)
                tick += 10
                start = tick
                lines.append(f"{tick} hold 1 {held}")
                tick += held
                patterns.append((name, f"charge {held}", start, tick + 40))
                tick += REST + 60
        if name in BATTERY:
            refill(name, magazine, BATTERY[name])
            tick += 10
            start = tick
            lines.append(f"{tick} hold 1 {HOLD}")
            tick += HOLD
            patterns.append((name, f"battery {HOLD}", start, tick + 30))
            tick += REST
            refill(name, magazine, BATTERY[name])
            tick += 10
            start = tick
            for _ in range(TAPS):
                lines.append(f"{tick} hold 1 1")
                tick += BATTERY_TAPS
            patterns.append((name, f"battery-taps {BATTERY_TAPS}", start, tick + 30))
            tick += REST
    lines.insert(0, f"50 trace {tick + 20}")
    path.write_text("\n".join(lines) + "\n")
    return tick + 60, patterns


def play(args, end, commands=""):
    """the game run on the probe file work/probe.txt to tick end (COMMANDS: test commands before its exit, "L<tick>:..;");
    the probe's rows [(tick, weapon, loaded, age)]"""
    work = Path(args.work)
    data = work / "data"
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": str(work / "home"),
        "HALO_DATA_ROOT": str(data), "HALO_SAVE_ROOT": str(work / "save"),
        "HALO_LOG_ROOT": str(work / "logs"), "HALO_SCREENSHOT_DIR": str(work / "shots"),
        "HALO_NET_ONLINE": "false", "HALO_NET_BROWSER": "http://127.0.0.1:9",
        "HALO_MAP_REPOSITORIES": "http://127.0.0.1:9", "HALO_NET_MAPS_URL": "",
        "HALO_UPDATE_AUTO": "false", "HALO_NET_LIST_GAMES": "false", "HALO_NET_ALLOW_UPNP": "false",
        "HALO_NET_REPORT_GAMES": "false", "HALO_NET_REPORT_EVENTS": "false",
        "HALO_PACK_MENUS": "halo2", "HALO_NETWORK_TEST": f"local:{args.map}:slayer",
        "HALO_TEST_COMMANDS": f"{commands}L{end}:@exit", "HALO_EXIT_AFTER": str(end + 200),
        "HALO_H2_PROBE": str(work / "probe.txt"), "HALO_WINDOW_SIZE": "1280x720",
    }
    (work / "logs" / "debug.txt").unlink(missing_ok=True)  # (the log of this run alone)
    subprocess.run([args.game], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   timeout=args.timeout, check=False)
    log = (work / "logs" / "debug.txt").read_text(errors="replace")
    rows = []
    for line in log.splitlines():
        m = PROBE_LINE.search(line)
        if m:
            rows.append((int(m[1]), m[2], int(m[3]), float(m[7])))
    return rows


def prepare(args):
    """the work folder's own HOME, save, log, shot and data folders (links to the maps)"""
    work = Path(args.work)
    for name in ("home", "save", "logs", "shots", "data"):
        (work / name).mkdir(parents=True, exist_ok=True)
    data = work / "data"
    for link, target in (("maps", args.halo_maps), ("maps_halo2", args.h2_maps)):
        if not (data / link).exists():
            os.symlink(target, data / link)
    return work


def run(args):
    work = prepare(args)
    end, patterns = probe_script(work / "probe.txt")
    rows = play(args, end)
    shots = []
    previous = None
    for row in rows:
        tick, weapon, loaded, age = row
        if previous and previous[1] == weapon and (loaded < previous[2] or age > previous[3] + 1e-5):
            shots.append((tick, weapon))
        previous = row
    result = {}
    for weapon, pattern, start, stop in patterns:
        ticks = [t - start for t, w in shots if w == weapon and start <= t < stop]
        result.setdefault(weapon, {})[pattern] = ticks
    return result


def pattern_down(pattern):
    """the ticks the trigger is down in a pattern, from its first tick"""
    kind, value = pattern.split()
    value = int(value)
    if kind in ("hold", "charge", "battery"):
        return list(range(value))
    return [k * value for k in range(TAPS)]


# (the input's latency, ticks from a press to the game's first round: the battle rifle's first tap, which every weapon shares)
LATENCY_FROM = "battle_rifle"
# (a reload is the unit's animation and this engine's, not the barrel's: the ticks from the shot that empties the magazine
# to the magazine full again, this engine's - the reload begins the tick after, its rounds in at the first-person
# animation's key frame, tools/test_h2_weapon_timing.py's)
# (the sniper rifle's: its reload's rounds in 71 updates after it begins, tools/test_h2_weapon_timing.py, begun the tick
# after the shot)
RELOADS = {"sniper_rifle": 72}


def kirk(maps, recorded):
    """Kirk's barrel's ticks for each recorded pattern (tools/h2_barrel_model.py), shifted by the input's latency (the
    battle rifle's first shot of its first pattern); None where the model has no such trigger"""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import h2_barrel_model as model
    from h2_damage_table import Cache

    cache = Cache(maps)
    weapons = {}
    for name, magazine, _ in WEAPONS:
        weapon = model.read_weapon(cache, name)
        if weapon:
            if magazine:
                weapon["loaded"] = magazine
            weapon["reload"] = RELOADS.get(name)
            weapons[name] = weapon
    first = recorded.get(LATENCY_FROM, {}).get("taps 40")
    if LATENCY_FROM not in weapons or not first:
        return {}
    latency = first[0] - model.shots(weapons[LATENCY_FROM], pattern_down("taps 40"))[0][0]
    expected = {}
    for name, weapon in weapons.items():
        patterns = recorded.get(name, {})
        if not patterns:
            continue
        expected[name] = {}
        for pattern in patterns:
            down = pattern_down(pattern)
            try:
                patterned = dict(weapon, age=BATTERY[name]) if pattern.startswith("battery") else weapon
                expected[name][pattern] = [t + latency for t, _ in model.shots(patterned, down, max(down) + 160)]
            except ValueError:
                expected[name] = None
                break
    return expected


def compare(new, old):
    differ = 0
    for weapon in sorted(set(new) | set(old)):
        for pattern in sorted(set(new.get(weapon, {})) | set(old.get(weapon, {}))):
            a, b = old.get(weapon, {}).get(pattern), new.get(weapon, {}).get(pattern)
            if a != b:
                differ += 1
                print(f"{weapon} / {pattern}:\n  before {a}\n  now    {b}")
    print(f"{differ} patterns differ")
    return differ


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--game")
    parser.add_argument("--h2-maps")
    parser.add_argument("--halo-maps")
    parser.add_argument("--work")
    parser.add_argument("--map", default="lockout")
    parser.add_argument("--timeout", type=int, default=900)
    parser.add_argument("--out")
    parser.add_argument("--compare")
    parser.add_argument("--recorded", help="a recording to read in place of a game run")
    parser.add_argument("--kirk", metavar="MAP", help="compare with Kirk's barrel (tools/h2_barrel_model.py) on MAP's weapons")
    args = parser.parse_args()
    result = json.loads(Path(args.recorded).read_text()) if args.recorded else run(args)
    if args.kirk:
        expected = kirk(args.kirk, result)
        for name in sorted(expected):
            if expected[name] is None:
                print(f"{name}: its trigger is not modeled")
                continue
            for pattern in sorted(expected[name]):
                a, b = result[name][pattern], expected[name][pattern]
                print(f"{'same' if a == b else 'DIFF'} {name} / {pattern}:\n  ours {a}\n  Kirk {b}")
        return 0
    text = json.dumps(result, indent=1, sort_keys=True)
    if args.out:
        Path(args.out).write_text(text + "\n")
    else:
        print(text)
    if args.compare:
        return 1 if compare(result, json.loads(Path(args.compare).read_text())) else 0
    return 0 if any(any(p for p in w.values()) for w in result.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
