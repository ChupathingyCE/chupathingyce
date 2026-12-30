#!/usr/bin/env python3
"""Compares the machines' devices of a test game (debug.network_test_devices).

Each second every machine logs its devices ("network test: device <game
time> <absolute index> <position> <power>"), and the host flips each
device's position group every so often (doors open and close, elevators go up
and down). A device is the same one on every machine by its absolute index
(the map places them alike).

For each client log against the host's (the first) this takes each second's
lines of the client and the host's at the host's tick the client had last
heard of (what it shows of the host's devices is as of then; each machine
logs at its own frame's tick: the host's between its two lines around it),
and counts the devices whose position or power
differ by more than --tolerance (a platform's, that turns round and round,
round its circle), after --settle seconds of the client's
first second (a late joiner's start included), and how many of the
compared seconds had any device apart. With the host's devices sent
(Delta's mp_devices) the clients follow the host's; without, a client's
devices stay as its own machine moved them.

    python3 tools/device_sync_check.py host/out.log client1/out.log client2/out.log
    python3 tools/device_sync_check.py --tolerance 0.05 --settle 4 --json result.json host.log late.log
"""
import argparse
import json
import re
import sys

DEVICE = re.compile(r"network test: device (\d+) (\d+) (-?[\d.]+) (-?[\d.]+)(?: (-?\d+))?(?: (-?\d+))?")
PLATFORM = 2


def read(path):
    """each logged second's devices: {second: (game time, {index: (position, power, type)})}"""
    seconds = {}
    with open(path, errors="replace") as log:
        for line in log:
            match = DEVICE.search(line)
            if match:
                time = int(match.group(1))
                kind = int(match.group(5)) if match.group(5) else -1
                # (a client's devices are the host's as of the host's latest
                # tick it has had: compared with the host's then)
                if match.group(6) and int(match.group(6)) >= 0:
                    time = int(match.group(6))
                entry = seconds.setdefault(int(match.group(1)) // 30, (time, {}))
                entry[1][int(match.group(2))] = (float(match.group(3)), float(match.group(4)), kind)
    return seconds


def distance(a, b, kind):
    """how far apart two positions are: a platform's round its circle (it
    goes from 1 back to 0 as it turns)"""
    apart = abs(a - b)
    return min(apart, 1.0 - apart) if kind == PLATFORM else apart


def host_at(host, second, time, index):
    """the host's device at that game time: its two logged seconds around it,
    the position between them as far as the time is (a platform's the short
    way round its circle), as each machine logs at its own frame's tick"""
    before = after = None
    for other in (second - 1, second, second + 1):
        if other in host and index in host[other][1]:
            if host[other][0] <= time:
                before = host[other]
            elif after is None:
                after = host[other]
    if before is None or after is None:
        return None
    (start, devices), (end, later) = before, after
    position, power, kind = devices[index]
    target = later[index][0]
    step = target - position
    if kind == PLATFORM and abs(step) > 0.5:
        step -= 1.0 if step > 0 else -1.0
    fraction = (time - start) / (end - start) if end > start else 0.0
    position = position + step * fraction
    if kind == PLATFORM:
        position %= 1.0
    return position, power, kind


def compare(host, client, tolerance, settle):
    if not client:
        return {"seconds": 0}
    first = min(client)
    compared = apart_seconds = apart_devices = moved = 0
    for second in sorted(client):
        time, devices = client[second]
        if second < first + settle:
            continue
        expected = {index: host_at(host, time // 30, time, index) for index in devices}
        expected = {index: value for index, value in expected.items() if value is not None}
        if not expected:
            continue
        compared += 1
        apart = [index for index, value in expected.items()
                 if distance(devices[index][0], value[0], devices[index][2]) > tolerance or
                 abs(devices[index][1] - value[1]) > tolerance]
        moved += sum(1 for value in expected.values() if value[0] > 0.0)
        if apart:
            apart_seconds += 1
            apart_devices += len(apart)
    return {"seconds": compared, "seconds_apart": apart_seconds, "devices_apart": apart_devices,
            "first_second": first, "host_devices_away_from_0": moved}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("logs", nargs="+", help="the host's log first, then the clients'")
    parser.add_argument("--tolerance", type=float, default=0.05, help="position or power apart counted (0 to 1)")
    parser.add_argument("--settle", type=int, default=4, help="seconds of a client's start not compared")
    parser.add_argument("--json", help="also write the results here")
    args = parser.parse_args()
    if len(args.logs) < 2:
        parser.error("two logs or more")
    host = read(args.logs[0])
    results = {}
    for path in args.logs[1:]:
        result = compare(host, read(path), args.tolerance, args.settle)
        results[path] = result
        print(f"{path}: {result.get('seconds', 0)} seconds compared from second {result.get('first_second', '-')}, "
              f"{result.get('seconds_apart', 0)} with a device apart ({result.get('devices_apart', 0)} device-seconds); "
              f"host devices away from 0 {result.get('host_devices_away_from_0', 0)} device-seconds")
    if args.json:
        with open(args.json, "w") as out:
            json.dump(results, out, indent=1)
    return 0 if any(result.get("seconds") for result in results.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
