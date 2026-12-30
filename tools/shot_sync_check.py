#!/usr/bin/env python3
"""Compares the machines' shots of a test game (debug.network_test_shots).

Every machine of a network game fires every player's and actor's weapon
itself. Each logs the rounds it fires ("network test: shot <unit> <tick>
<shot> <projectile> <i> <j> <k>": the firing unit, the host's tick of the
shot as that machine knows it, the shot of the tick, the round, and the
direction it left in) and where each went off ("network test: impact <unit>
<tick> <shot> <projectile> <x> <y> <z>"). A round is the same one on two
machines when its unit, tick, shot and projectile are.

For each pair of logs (the first, the host's, against each other) this
prints how many rounds both fired, the angle between their directions
(median and 90th percentile, in degrees) and the distance between where they
went off (world units), and how many of the pairs are within --angle and
--distance. With the shots' spread shared (network_distributed.c) the angle
is only the aim's difference; with debug.network_shots_own_random it is the
weapon's error.

    python3 tools/shot_sync_check.py host/out.log client1/out.log client2/out.log
    python3 tools/shot_sync_check.py --angle 0.5 --distance 0.5 --json result.json host.log client.log
"""
import argparse
import json
import math
import re
import sys

SHOT = re.compile(r"network test: shot ([0-9a-f]+) (-?\d+) (\d+) (\d+) (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)")
IMPACT = re.compile(r"network test: impact ([0-9a-f]+) (-?\d+) (\d+) (\d+) (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)")


def read(path):
    shots, impacts = {}, {}
    with open(path, errors="replace") as log:
        for line in log:
            for pattern, table in ((SHOT, shots), (IMPACT, impacts)):
                match = pattern.search(line)
                if match and match.group(2) != "-1":
                    key = (match.group(1), int(match.group(2)), int(match.group(3)), int(match.group(4)))
                    table.setdefault(key, tuple(float(match.group(n)) for n in (5, 6, 7)))
    return shots, impacts


def angle(a, b):
    dot = sum(x * y for x, y in zip(a, b))
    size = math.sqrt(sum(x * x for x in a) * sum(y * y for y in b)) or 1.0
    return math.degrees(math.acos(max(-1.0, min(1.0, dot / size))))


def percentile(values, fraction):
    if not values:
        return None
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(fraction * len(ordered)))]


def compare(first, other, limit_angle, limit_distance):
    shots = [angle(first[0][key], other[0][key]) for key in first[0].keys() & other[0].keys()]
    impacts = [math.dist(first[1][key], other[1][key]) for key in first[1].keys() & other[1].keys()]
    return {
        "rounds": len(shots),
        "angle_median": percentile(shots, 0.5),
        "angle_90": percentile(shots, 0.9),
        "rounds_within": sum(1 for value in shots if value <= limit_angle),
        "impacts": len(impacts),
        "distance_median": percentile(impacts, 0.5),
        "distance_90": percentile(impacts, 0.9),
        "impacts_within": sum(1 for value in impacts if value <= limit_distance),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("logs", nargs="+", help="the host's log first, then the clients'")
    parser.add_argument("--angle", type=float, default=0.5, help="degrees counted as the same direction")
    parser.add_argument("--distance", type=float, default=0.5, help="world units counted as the same place")
    parser.add_argument("--json", help="also write the results here")
    args = parser.parse_args()
    if len(args.logs) < 2:
        parser.error("two logs or more")
    logs = [read(path) for path in args.logs]
    results = {}
    for index in range(len(logs)):
        for other in range(index + 1, len(logs)):
            name = f"{args.logs[index]} / {args.logs[other]}"
            result = compare(logs[index], logs[other], args.angle, args.distance)
            results[name] = result

            def number(value):
                return "-" if value is None else f"{value:.3f}"

            print(f"{name}: {result['rounds']} rounds, angle median {number(result['angle_median'])} "
                  f"90% {number(result['angle_90'])} deg, {result['rounds_within']} within {args.angle}; "
                  f"{result['impacts']} impacts, median {number(result['distance_median'])} "
                  f"90% {number(result['distance_90'])} wu, {result['impacts_within']} within {args.distance}")
    if args.json:
        with open(args.json, "w") as out:
            json.dump(results, out, indent=1)
    return 0 if any(result["rounds"] for result in results.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
