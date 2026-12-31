#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Reads a tools/netcode_rig.sh run's traces (HALO_NET_TRACE) and prints its
numbers as JSON:

    python3 tools/netcode_measure.py OUT

Remote error: for each client, each tick both it and the host traced, each
other player alive on both, the distance between the client's copy and the
host's unit (world units), the host's tick matched to the client's every 150
ticks (a client's clock moves against the host's); and on screen (pixels of a
1920-wide view at Halo's 70 degree field of view, times the viewer's zoom
magnification) for those in the viewer's view. Also: the vehicles' copies,
the errors each correction met (by its glide distance and object type), a
client's own player against the host's word (its record of that tick), how
far the host's copy was from what a client said, the host's players' speeds,
fairness (Jain's index over each copy's mean error on screen), unit states
and bytes the host sent each client a second.
"""
import json, math, os, re, sys, collections

PX_PER_RAD = 960.0 / math.tan(math.radians(35.0))
HALF_FOV = math.radians(35.0)
ZOOM_MAG = {-1: 1.0, 0: 2.0, 1: 8.0}  # (a trace without the magnification: a sniper rifle's)


def read_trace(path):
    ticks = {}
    sends = collections.defaultdict(dict)  # tick -> machine -> (viewer, set)
    takes = collections.defaultdict(list)  # player -> ticks taken
    corrections = []
    accepts = []
    errors = collections.defaultdict(list)  # glide distance -> errors met
    own_divergence = []
    vehicles = {}
    radii = []
    tick = None
    with open(path, errors="replace") as f:
        for line in f:
            p = line.split()
            if not p:
                continue
            k = p[0]
            try:
                if k == "T":
                    tick = int(p[1]); ticks[tick] = {}
                elif k == "P" and tick is not None and len(p) >= 11:
                    ticks[tick][int(p[1])] = (float(p[2]), float(p[3]), float(p[4]), float(p[5]), float(p[6]), float(p[7]),
                                              int(p[8]), int(p[9]), int(p[10]), float(p[11]) if len(p) > 11 else None)
                elif k == "V" and tick is not None and len(p) >= 6:
                    vehicles.setdefault(tick, {})[int(p[1])] = (float(p[2]), float(p[3]), float(p[4]), float(p[5]))
                elif k == "U" and len(p) >= 3:
                    radii.append(float(p[2]))
                elif k == "S" and tick is not None:
                    sends[tick][int(p[1])] = (int(p[2]), set(int(x) for x in p[3:]))
                elif k == "R" and tick is not None:
                    takes[int(p[1])].append(tick)
                elif k == "C" and len(p) >= 4:
                    corrections.append((int(p[1]), float(p[2]), int(p[3])))
                elif k == "A" and len(p) >= 3:
                    accepts.append(float(p[2]))
                elif k == "E" and len(p) >= 4:
                    errors[(p[1], p[3])].append(float(p[2]))
                elif k == "O" and len(p) >= 2:
                    own_divergence.append(float(p[1]))
            except (IndexError, ValueError):
                pass  # (a line the copy was stopped writing)
    read_trace.errors = errors
    read_trace.own_divergence = own_divergence
    read_trace.vehicles = vehicles
    read_trace.radii = radii
    return ticks, sends, takes, corrections, accepts


def pct(values, q):
    if not values:
        return None
    v = sorted(values)
    return v[min(len(v) - 1, int(q * (len(v) - 1) + 0.5))]


def summary(values):
    if not values:
        return {"n": 0}
    return {"n": len(values), "mean": round(sum(values) / len(values), 4), "p50": round(pct(values, 0.5), 4),
            "p95": round(pct(values, 0.95), 4), "p99": round(pct(values, 0.99), 4), "max": round(max(values), 4)}


def main(run):
    host_ticks, host_sends, _, host_corr, accepts = read_trace(os.path.join(run, "host", "trace.txt"))
    host_vehicles = read_trace.vehicles
    radii = list(read_trace.radii)
    out = {"run": os.path.basename(run)}
    out["host_errors_met"] = {f"glide {g} type {t}": summary(v) for (g, t), v in sorted(read_trace.errors.items())}
    client_errors = collections.defaultdict(list)
    own_div = []
    err_foot, err_vehicle, err_px = [], [], []
    vehicle_objects_err = []
    per_client_foot = collections.defaultdict(list)
    by_age = collections.defaultdict(list)
    by_band = collections.defaultdict(list)
    px_by_band = collections.defaultdict(list)
    per_target_px = collections.defaultdict(list)
    own_corr, remote_corr, remote_snaps, own_snaps = [], [], 0, 0
    client_ticks_total = 0
    lag_means = collections.defaultdict(list)
    lags = {}
    own_lag_means = collections.defaultdict(list)
    for name in sorted(os.listdir(run)):
        if not name.startswith("client"):
            continue
        path = os.path.join(run, name, "trace.txt")
        if not os.path.exists(path):
            continue
        ticks, _, takes, corr, _ = read_trace(path)
        for key, v in read_trace.errors.items():
            client_errors[key].extend(v)
        own_div.extend(read_trace.own_divergence)
        client_vehicles = read_trace.vehicles
        own = None
        for t in ticks.values():
            for idx, v in t.items():
                if v[8] == 1:
                    own = idx
            if own is not None:
                break
        # (the client's tick numbers against the host's: the lag, -24 to 6
        # ticks, at which its copies of the others are nearest the host's
        # units, its clock's offset; every number below is at it)
        # (fitted again every 150 ticks: a client's clock moves against the host's)
        def fit(sample):
            best_lag, best_mean = 0, None
            for k in range(-24, 7):
                total, n = 0.0, 0
                for tick in sample:
                    h = host_ticks.get(tick - k)
                    if h is None:
                        continue
                    for p, cv in ticks[tick].items():
                        if p != own and p in h:
                            e = math.dist(cv[:3], h[p][:3])
                            if e <= 20.0:
                                total += e; n += 1
                if n and (best_mean is None or total / n < best_mean):
                    best_lag, best_mean = k, total / n
            return best_lag
        ordered = sorted(ticks)
        window_lag = {}
        for start in range(0, len(ordered), 150):
            window = ordered[start:start + 150]
            lag = fit(window[::3])
            for tick in window:
                window_lag[tick] = lag
        best_lag = fit(ordered[::5])
        lags[name] = sorted(collections.Counter(window_lag.values()).items())
        last_take = {}
        take_iter = {p: iter(sorted(ts)) for p, ts in takes.items()}
        pending = {p: next(take_iter[p], None) for p in take_iter}
        for tick in sorted(ticks):
            for p in pending:
                while pending[p] is not None and pending[p] <= tick:
                    last_take[p] = pending[p]
                    pending[p] = next(take_iter[p], None)
            h = host_ticks.get(tick - window_lag.get(tick, best_lag))
            if h is None or own not in h:
                continue
            client_ticks_total += 1
            vx, vy, vz, ai, aj, ak, zoom, _, _, magnification = h[own]
            # (the vehicles, each tick both have them; the empty ones too)
            cvs, hvs = client_vehicles.get(tick), host_vehicles.get(tick - window_lag.get(tick, best_lag))
            if cvs and hvs:
                for vi, cv in cvs.items():
                    if vi in hvs:
                        e = math.dist(cv[:3], hvs[vi][:3])
                        if e <= 20.0 and hvs[vi][3] > 0.01:
                            vehicle_objects_err.append(e)
            for p, cv in ticks[tick].items():
                if p == own or p not in h:
                    continue
                hv = h[p]
                e = math.dist(cv[:3], hv[:3])
                if e > 20.0:  # a respawn seen at different ticks
                    continue
                (err_vehicle if hv[7] else err_foot).append(e)
                if not hv[7]:
                    per_client_foot[name].append(e)
                if p in last_take:
                    by_age[min(tick - last_take[p], 12)].append(e)
                dx, dy, dz = hv[0] - vx, hv[1] - vy, hv[2] - vz
                d = math.sqrt(dx * dx + dy * dy + dz * dz)
                if d < 0.5:
                    continue
                band = "0-10" if d < 10 else "10-25" if d < 25 else "25-60" if d < 60 else "60-120" if d < 120 else "120+"
                by_band[band].append(e)
                along = (dx * ai + dy * aj + dz * ak) / d
                mag = magnification if magnification is not None else ZOOM_MAG.get(zoom, 1.0)
                if along > math.cos(math.atan(math.tan(HALF_FOV) / mag)):
                    # the error across the line of sight, as the screen shows it
                    ex, ey, ez = cv[0] - hv[0], cv[1] - hv[1], cv[2] - hv[2]
                    ux, uy, uz = dx / d, dy / d, dz / d
                    a = ex * ux + ey * uy + ez * uz
                    across = math.sqrt(max(0.0, ex * ex + ey * ey + ez * ez - a * a))
                    px = across / d * PX_PER_RAD * mag
                    err_px.append(px)
                    px_by_band[band + ("z" if mag > 1 else "")].append(px)
                    per_target_px[(name, p)].append(px)
        # (the same at a lag: the host's tick k before the client's, k the
        # best for the whole run; and the client's own player against the host's)
        for k in range(0, 8):
            total, n = 0.0, 0
            own_total, own_n = 0.0, 0
            for tick in list(sorted(ticks))[::7]:
                h = host_ticks.get(tick - k)
                if h is None:
                    continue
                for p, cv in ticks[tick].items():
                    if p not in h:
                        continue
                    e = math.dist(cv[:3], h[p][:3])
                    if e > 20.0:
                        continue
                    if p == own:
                        own_total += e; own_n += 1
                    else:
                        total += e; n += 1
            lag_means[k].append((total, n))
            own_lag_means[k].append((own_total, own_n))
        for kind, dist, snap in corr:
            if kind == 0:
                own_corr.append(dist); own_snaps += snap
            elif kind == 1:
                remote_corr.append(dist); remote_snaps += snap
    out["remote_error_mean_at_lag"] = {k: round(sum(t for t, n in v) / max(1, sum(n for t, n in v)), 4) for k, v in sorted(lag_means.items())}
    out["own_error_mean_at_lag"] = {k: round(sum(t for t, n in v) / max(1, sum(n for t, n in v)), 4) for k, v in sorted(own_lag_means.items())}
    out["client_clock_lag_ticks"] = lags
    out["per_client_foot_p95"] = {c: round(pct(v, 0.95), 4) for c, v in sorted(per_client_foot.items())}
    out["remote_error_foot"] = summary(err_foot)
    out["remote_error_vehicle"] = summary(err_vehicle)
    # (hit feel: the share of the copies on foot within the biped's collision
    # radius of the host's unit, so a shot at the copy's middle is a shot at it)
    radius = max(radii) if radii else 0.2
    if err_foot:
        out["foot_within_radius_share"] = round(sum(1 for e in err_foot if e < radius) / len(err_foot), 5)
        out["foot_within_half_radius_share"] = round(sum(1 for e in err_foot if e < radius / 2) / len(err_foot), 5)
    out["moving_vehicle_error"] = summary(vehicle_objects_err)
    out["biped_collision_radius"] = sorted(set(radii))
    # (how far the host's players move in a tick, on foot and riding)
    foot_speed, ride_speed = [], []
    prev = None
    for tick in sorted(host_ticks):
        if prev is not None and tick == prev + 1:
            for p, v in host_ticks[tick].items():
                if p in host_ticks[prev]:
                    d = math.dist(v[:3], host_ticks[prev][p][:3])
                    if d < 5.0:
                        (ride_speed if v[7] else foot_speed).append(d)
        prev = tick
    out["host_foot_speed_per_tick"] = summary(foot_speed)
    out["host_riding_speed_per_tick"] = summary(ride_speed)
    out["remote_error_by_age"] = {a: summary(v) for a, v in sorted(by_age.items())}
    out["remote_error_by_distance"] = {b: summary(v) for b, v in sorted(by_band.items())}
    out["screen_error_px"] = summary(err_px)
    out["screen_error_px_by_distance"] = {b: summary(v) for b, v in sorted(px_by_band.items())}
    means = [sum(v) / len(v) for v in per_target_px.values() if len(v) > 30]
    if means:
        out["fairness_jain"] = round(sum(means) ** 2 / (len(means) * sum(m * m for m in means)), 3)
    out["client_errors_met"] = {f"glide {g} type {t}": summary(v) for (g, t), v in sorted(client_errors.items())}
    out["own_divergence"] = summary(own_div)
    if own_div:
        out["own_divergence"]["p999"] = round(pct(own_div, 0.999), 4)
    if accepts:
        out["host_accept_p999"] = round(pct(accepts, 0.999), 4)
    # host tick rate: ticks traced over the wall seconds the copy ran (a starved run shows)
    out["host_ticks"] = len(host_ticks)
    out["own_corrections"] = summary(own_corr)
    out["own_snaps"] = own_snaps
    out["remote_corrections"] = summary(remote_corr)
    out["remote_snaps"] = remote_snaps
    out["client_ticks"] = client_ticks_total
    out["host_accept_distance"] = summary(accepts)
    out["host_corrections"] = summary([d for k, d, s in host_corr if k == 6])
    # state sends per client per second, and the host's bytes to each client
    sends = collections.Counter()
    for tick, machines in host_sends.items():
        for m, (viewer, players) in machines.items():
            sends[m] += len(players)
    seconds = max(1, len(host_ticks) / 30.0)
    out["unit_states_per_client_per_second"] = {m: round(c / seconds, 1) for m, c in sorted(sends.items())}
    try:
        with open(os.path.join(run, "count-start.txt")) as f:
            start = int(f.read())
        with open(os.path.join(run, "count-end.txt")) as f:
            end = int(f.read())
        per = collections.Counter()
        with open(os.path.join(run, "bytes.txt")) as f:
            for line in f:
                m = re.search(r"/\* (client\d+) \*/", line)
                if m:
                    per[m.group(1)] += int(line.split()[1])
        out["host_to_client_kbit_s"] = {c: round(b * 8 / 1000 / max(1, end - start), 1) for c, b in sorted(per.items())}
    except (OSError, ValueError):
        pass
    print(json.dumps(out, indent=1))


if __name__ == "__main__":
    main(sys.argv[1])
