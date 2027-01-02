# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Halo 2's animation state on objects in the headless run
(source/animations/animation_state_halo2.c,
source/units/unit_animation_halo2.c).

Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648) is the
map: an object with a graph gets its s_animation_state initialized at
creation (K object_creation.cpp), a biped's tick asks for its mode's idle or
the move set of its control's direction (K biped_apply_physics_movement,
biped_choose_movement_animation), the unit changes its base animation when
Kirk's lists allow it (K unit_animation_advance_channels) and the state
advances its channels each tick; a weapon drawn sets the state's weapon
names (K unit_animation_set_weapon).

HALO_H2_ENGINE_ANIMATION_TRACE writes a line per biped per tick: the base
channel's graph, clip and the clip's name, frame and rate, the state's mode
and set, the slow stride's clip and the movement blend, the position;
"end N lines hash X" closes it. The names are string ids, read here from the
map by tools/tag_diff.py. The checks:

- Lockout's player stands in combat:rifle:idle, its frame counting up, and
  walks a path in move_front, then move_right, then stands in idle again;
- MCC's 01b_spacestation (with HALO_H2_MCC_MAPS), with marines and
  Covenant placed on the atrium floor: every biped has a base clip from its
  own graph in the combat mode, the armed ones with their weapon's class;
- each trace is the same over two runs.

Needs HALO_H2_XBOX_MAPS (or ~/halo-maps/maps_halo2_xbox) and a built
binary; skips without them.
"""

import os
import re

import test_halo2_engine_ai as ai
import test_halo2_engine_main as engine
import test_halo2_engine_units as units

LINE = re.compile(r"(\d+) biped (\d+) graph (-?\d+) clip (-?\d+) (-?\d+) name ([0-9a-f]+) frame (\S+) rate (\S+) "
                  r"mode ([0-9a-f]+) set ([0-9a-f]+) slow (-?\d+) blend (\S+) at (\S+) (\S+) (\S+)")
END = re.compile(r"end (\d+) lines hash ([0-9a-f]{8})")
LOG = re.compile(r"halo2 animation: trace (\d+) lines, hash ([0-9a-f]{8})")


def trace(tmp_path, name, ticks, extra=None, mcc=False):
    path = tmp_path / "animation.txt"
    env = {"HALO_H2_ENGINE_ANIMATION_TRACE": str(path)}
    env.update(extra or {})
    output, _ = ai.run(tmp_path, name, ticks, env, mcc=mcc)
    lines = path.read_text().splitlines()
    end = END.fullmatch(lines[-1])
    assert end and int(end[1]) == len(lines) - 1
    assert LOG.search(output).groups() == end.groups()
    rows = []
    for line in lines[:-1]:
        match = LINE.fullmatch(line)
        assert match, line
        rows.append({"tick": int(match[1]), "biped": int(match[2]), "graph": int(match[3]),
                     "clip": (int(match[4]), int(match[5])), "name": int(match[6], 16), "frame": float(match[7]),
                     "rate": float(match[8]), "mode": int(match[9], 16), "set": int(match[10], 16),
                     "slow": int(match[11]), "at": tuple(float(v) for v in match.group(13, 14, 15))})
    return rows, end[2]


def twice(tmp_path, name, ticks, extra=None, mcc=False):
    runs = [trace(tmp_path / str(run), name, ticks, extra, mcc) for run in range(2)]
    assert runs[0] == runs[1]
    return runs[0][0]


def xbox_strings():
    from tag_diff import H2Xbox
    return H2Xbox(str(engine.MAPS), "lockout")


def test_lockout_player_idles(tmp_path):
    rows = twice(tmp_path, "lockout", 60)
    strings = xbox_strings()
    assert len(rows) == 60 and len({row["biped"] for row in rows}) == 1
    for row in rows:
        assert strings.string(row["name"]) == "combat:rifle:idle"
        assert (strings.string(row["mode"]), strings.string(row["set"])) == ("combat", "idle")
        assert row["clip"][1] >= 0 and row["rate"] == 1.0
    # the idle plays a frame a tick, looping
    frames = [row["frame"] for row in rows]
    assert frames[:5] == [1.0, 2.0, 3.0, 4.0, 5.0]


def test_lockout_player_walks(tmp_path):
    rows = twice(tmp_path, "lockout", 150, {"HALO_H2_ENGINE_INPUT": units.PATH})
    strings = xbox_strings()
    sets = []
    for row in rows:
        name = strings.string(row["set"])
        if not sets or sets[-1] != name:
            sets.append(name)
    # stand, forward (north, then east), the left stick's right, stand
    assert sets == ["idle", "move_front", "move_right", "idle"], sets
    walking = [row for row in rows if strings.string(row["set"]) == "move_front"]
    assert all(strings.string(row["name"]) == "combat:rifle:move_front" for row in walking)
    # the slow stride is looked up with the move, and the frames advance by
    # the blended rate
    assert all(row["slow"] >= 0 for row in walking)
    assert walking[-1]["frame"] != walking[0]["frame"]


def test_spacestation_bipeds_animate(tmp_path):
    if not ai.MCC:
        import pytest
        pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
    rows = twice(tmp_path, ai.SPACESTATION, 60, {"HALO_H2_ENGINE_AI_PLACE": ai.FIGHT}, mcc=True)
    from tag_diff import H2Mcc
    strings = H2Mcc(ai.MCC, "01b_spacestation")
    bipeds = {row["biped"] for row in rows}
    assert len(bipeds) >= 10
    classes = set()
    for row in rows:
        name = strings.string(row["name"])
        assert row["clip"][1] >= 0 and name.startswith("combat:"), (row, name)
        assert strings.string(row["mode"]) == "combat"
        classes.add(name.split(":")[1])
    # the placed squads' weapons give their classes
    assert {"pistol", "rifle"} <= classes, classes
    # the awake ones play: a frame a tick
    advancing = {row["biped"] for row in rows if row["tick"] == 59 and row["frame"] > 0.0}
    assert len(advancing) >= 5


# ---------- node matrices (source/objects/object_nodes_halo2.c)

NODE_HEAD = re.compile(r"(\d+) biped (\d+) nodes (\d+) awake (\d+) model (.+) render (.+) graph (.+)")
NODE_BASE = re.compile(r"base (-?\d+) (-?\d+) flags ([0-9a-f]+) rate (\S+) frame (\S+) slow (-?\d+) (-?\d+) flags ([0-9a-f]+) "
                       r"rate (\S+) frame (\S+) blend (\S+) transition (-?\d+) (-?\d+) frame (\S+) "
                       r"pose (\d+) (\d+) (\d+) (\d+)")
NODE_HELD = re.compile(r"held (\d+) parent (-?\d+) node (-?\d+) at (\S+) (\S+) (\S+) forward (\S+) (\S+) (\S+) "
                       r"up (\S+) (\S+) (\S+) nodes (\d+) base (-?\d+) (-?\d+) flags ([0-9a-f]+) rate (\S+) frame (\S+)")
NODE_AT = re.compile(r"at (\S+) (\S+) (\S+) forward (\S+) (\S+) (\S+) up (\S+) (\S+) (\S+) scale (\S+) flags ([0-9a-f]+)")
NODE_AIM = re.compile(r"aim (\S+) (\S+) (\S+) look (\S+) (\S+) (\S+) raised (-?\d+) (-?\d+) lowered (-?\d+) (-?\d+) "
                      r"looking (-?\d+) (-?\d+) fades ((?:\d+ ){11}\d+) weapon (-?\d+) player ([0-9a-f]+)")


def node_trace(tmp_path, name, ticks, extra=None, mcc=False):
    path = tmp_path / "nodes.txt"
    env = {"HALO_H2_ENGINE_NODE_TRACE": str(path)}
    env.update(extra or {})
    ai.run(tmp_path, name, ticks, env, mcc=mcc)
    text = path.read_text()
    return parse_node_trace(text), text


def parse_node_trace(text):
    """HALO_H2_ENGINE_NODE_TRACE's rows"""
    lines = text.splitlines()
    assert lines[-1] == "end"
    rows, at = [], 0
    while lines[at] != "end":
        head, base, where = NODE_HEAD.fullmatch(lines[at]), NODE_BASE.fullmatch(lines[at + 1]), NODE_AT.fullmatch(lines[at + 2])
        aim = NODE_AIM.fullmatch(lines[at + 3])
        assert head and base and where and aim, lines[at:at + 4]
        count = int(head[3])
        at += 4
        overlays = None
        if lines[at].startswith("overlays "):
            v = lines[at].split()
            channels = [(int(v[1 + 5 * c]), int(v[2 + 5 * c]), int(v[3 + 5 * c], 16), float.fromhex(v[4 + 5 * c]),
                         float.fromhex(v[5 + 5 * c])) for c in range(3)]
            assert v[16] == "dual" and v[21] == "grip" and v[26] == "fade", lines[at]
            assert v[31] == "mode" and v[33] == "class", lines[at]
            overlays = {"channels": channels, "dual": (int(v[18]), int(v[20])), "grip": (int(v[23]), int(v[25])),
                        "grip_graphs": (int(v[22]), int(v[24])), "fade_grip": tuple(int(x) for x in v[27:31]),
                        "mode": int(v[32], 16), "class": int(v[34], 16)}
            at += 1
        tints = None
        if lines[at].startswith("tints"):
            values = [float.fromhex(v) for v in lines[at].split()[1:]]
            tints = [values[i:i + 3] for i in range(0, len(values), 3)]
            at += 1
        held = None
        if lines[at].startswith("held "):
            h = NODE_HELD.fullmatch(lines[at])
            assert h, lines[at]
            n = int(h[13])
            held = {"weapon": int(h[1]), "parent": int(h[2]), "node": int(h[3]),
                    "at": [float.fromhex(h[i]) for i in (4, 5, 6)], "forward": [float.fromhex(h[i]) for i in (7, 8, 9)],
                    "up": [float.fromhex(h[i]) for i in (10, 11, 12)],
                    "base": (int(h[14]), int(h[15])), "flags": int(h[16], 16), "rate": float.fromhex(h[17]),
                    "frame": float.fromhex(h[18]),
                    "matrices": [[float.fromhex(v) for v in line.split()] for line in lines[at + 1:at + 1 + n]]}
            at += 1 + n
        ride = None
        if lines[at].startswith("ride "):
            v = lines[at].split()
            assert v[2] == "seat" and v[4] == "nodes" and v[6] == "fade", lines[at]
            n = int(v[5])
            assert v[11] == "overlays", lines[at]
            a = lines[at + 1].split()
            assert a[0] == "accel" and a[4] == "local", lines[at + 1]
            ride = {"vehicle": int(v[1]), "seat": int(v[3]), "fade": tuple(int(x) for x in v[7:11]),
                    "overlays": [(int(v[12 + 2 * i]), int(v[13 + 2 * i])) for i in range(3)], "flags": int(v[18], 16),
                    "smoothed": [float.fromhex(x) for x in a[1:4]], "local": [float.fromhex(x) for x in a[5:8]],
                    "matrices": [[float.fromhex(x) for x in line.split()] for line in lines[at + 2:at + 2 + n]]}
            at += 2 + n
        saved = None
        if lines[at].startswith("saved "):
            n = int(lines[at].split()[1])
            values = [[float.fromhex(v) for v in line.split()] for line in lines[at + 1:at + 1 + n]]
            saved = [[v[0:4], v[4:7], v[7]] for v in values]
            at += 1 + n
        matrices = [[float.fromhex(v) for v in line.split()] for line in lines[at:at + count]]
        fades = [int(v) for v in aim[13].split()]
        assert all(len(m) == 13 for m in matrices)
        rows.append({"tick": int(head[1]), "biped": int(head[2]), "awake": int(head[4]), "model": head[5],
                     "render": head[6], "graph": head[7],
                     "base": (int(base[1]), int(base[2])), "flags": int(base[3], 16), "rate": float.fromhex(base[4]),
                     "frame": float.fromhex(base[5]), "slow": int(base[7]), "blend": float.fromhex(base[11]),
                     "slow_flags": int(base[8], 16), "slow_rate": float.fromhex(base[9]),
                     "slow_frame": float.fromhex(base[10]), "transition": int(base[13]),
                     "pose": tuple(int(base[i]) for i in (15, 16, 17, 18)),
                     "at": [float.fromhex(where[i]) for i in (1, 2, 3)],
                     "forward": [float.fromhex(where[i]) for i in (4, 5, 6)],
                     "up": [float.fromhex(where[i]) for i in (7, 8, 9)], "scale": float.fromhex(where[10]),
                     "aim": [float.fromhex(aim[i]) for i in (1, 2, 3)], "look": [float.fromhex(aim[i]) for i in (4, 5, 6)],
                     "raised": (int(aim[7]), int(aim[8])), "lowered": (int(aim[9]), int(aim[10])),
                     "looking": (int(aim[11]), int(aim[12])),
                     "fade_aim": tuple(fades[0:4]), "fade_look": tuple(fades[4:8]), "fade_lowering": tuple(fades[8:12]),
                     "weapon": int(aim[14]), "player": int(aim[15], 16),
                     "saved": saved, "held": held, "ride": ride, "tints": tints, "overlays": overlays,
                     "matrices": matrices})
        at += count
    return rows


def blend_screens(src, graph):
    """a graph's aiming grids (K s_blend_screen after its name)"""
    import struct as st
    s, address = src.tags[("jmad", graph)]
    count, at = st.unpack_from("<iI", s.read(address, 0x2C), 0x24)
    return [st.unpack_from("<2f2h2f2h", s.read(at + 0x1C * n, 0x1C), 4) for n in range(count)]


def unit_angles(direction, forward, up):
    """K vector_to_unit_space and vector3f_get_yaw_and_pitch: a world direction's yaw and pitch for the unit"""
    import math
    left = [up[1] * forward[2] - up[2] * forward[1], up[2] * forward[0] - up[0] * forward[2],
            up[0] * forward[1] - up[1] * forward[0]]
    local = [sum(axis[i] * direction[i] for i in range(3)) for axis in (forward, left, up)]
    return math.atan2(local[1], local[0]), math.atan2(local[2], math.sqrt(local[1] ** 2 + local[0] ** 2))


def facing_in_world(row, parent_node=None):
    """The unit's forward and up in the world (K object_get_facing_in_world @0xb9fc0): an attached
    unit's traced axes are its parent node's, turned by that node's matrix"""
    if parent_node is None:
        return row["forward"], row["up"]

    def turn(v):
        return [parent_node[7 + i] * v[2] + parent_node[4 + i] * v[1] + parent_node[1 + i] * v[0] for i in range(3)]
    return turn(row["forward"]), turn(row["up"])


def aim_overlays(row, clips, screens, parent_node=None):
    """What K unit_adjust_node_orientations lays over the pose for the row, from the traced aim and look
    directions and fades: [(clip, screen, yaw, pitch, weight)]. The angles are from the unit's facing in
    the world (an attached unit's through parent_node, its parent node's matrix)."""
    import halo2_animation_reference as ref
    out = []
    forward, up = facing_in_world(row, parent_node)
    epsilon, full = 0.0001, 0.9999
    yaw, pitch = 0.0, 0.0
    raised, lowered = clips.get(row["raised"][1]), clips.get(row["lowered"][1])

    def grid(c):
        index = c[2][0x12] - 256 if c and c[2][0x12] > 127 else (c[2][0x12] if c else -1)
        return screens[index] if index >= 0 else None

    raised_screen, lowered_screen = grid(raised), grid(lowered)
    if raised_screen or lowered_screen:
        yaw, pitch = unit_angles(row["aim"], forward, up)
        centered = abs(yaw) < epsilon and abs(pitch) < epsilon
        weight = ref.blend_weight(*row["fade_aim"][:3])
        blend = ref.blend_weight(*row["fade_lowering"][:3])
        if row["fade_aim"][1] and weight > epsilon:
            if raised_screen and lowered_screen:
                raised_weight, lowered_weight = (1.0 - blend) * weight, blend * weight
                if epsilon > raised_weight:
                    lowered_weight = 1.0
                else:
                    if epsilon > lowered_weight:
                        raised_weight, lowered_weight = 1.0, 0.0
                    if raised_weight > epsilon and (raised_weight < full or not centered):
                        out.append((raised, raised_screen, yaw, pitch, raised_weight))
                if lowered_weight > epsilon:
                    out.append((lowered, lowered_screen, yaw, pitch, lowered_weight))
            elif raised_screen:
                if weight < full or not centered:
                    out.append((raised, raised_screen, yaw, pitch, weight))
            else:
                out.append((lowered, lowered_screen, yaw, pitch, weight))
    looking = clips.get(row["looking"][1])
    if (row["weapon"] != -1 or row["player"] != 0xFFFFFFFF) and looking and grid(looking):
        look_yaw, look_pitch = unit_angles(row["look"], forward, up)
        look_yaw, look_pitch = look_yaw - yaw, look_pitch - pitch
        weight = ref.blend_weight(*row["fade_look"][:3])
        if row["fade_look"][1] and weight > epsilon and (weight < full or not (abs(look_yaw) < epsilon and abs(look_pitch) < epsilon)):
            out.append((looking, grid(looking), look_yaw, look_pitch, weight))
    return out


def expected_matrices(src, folder, row, clip, posed=True, overlays=(), slow=None, previous=None, keep=None,
                      grips=(), rendered=False, reach=True, ride=(), parent_hold=None, parent_node=None):
    """The node matrices Kirk's math gives (K object_nodes_build_from_pose over
    object_sample_animation_pose) for a biped in its base clip, or its
    default pose (posed False), from the map's tags by the reference; with
    the slow stride's clip (K s_animation_state::sample) by the row's
    movement blend; then the unit's aim and look overlays (aim_overlays);
    then its grips (clips, K unit_adjust_node_orientations' last step);
    then the pose blend from previous, the pose saved when it began (the
    traced one if None), by the row's counter. The model's deferred nodes
    (fingers) keep the default pose unless rendered, when they are sampled
    the same way over the rest (K object_nodes_complete_for_rendering).
    keep, a list, receives the pose. With a held weapon the hand reaches
    for it (hand_reach, K unit_adjust_node_matrices) unless reach is False.
    ride: a rider's ride overlays, [(clip, ratio)], laid over the base
    before the aim (K unit_adjust_node_orientations, animation_sample_by_ratio);
    parent_hold(out, parents): a rider's hands pulled to its vehicle (K
    unit_animation_hold_parent) over the built nodes. parent_node: an
    attached object's parent node matrix, under its place."""
    import halo2_animation_reference as ref
    import struct as st
    s, address = src.tags[("mode", row["render"])]
    root = s.read(address, 0x84)
    count, nodes_at = st.unpack_from("<iI", root, 0x48)
    nodes = []
    for n in range(count):
        node = s.read(nodes_at + 0x60 * n, 0x60)
        parent, = st.unpack_from("<h", node, 4)
        nodes.append((parent, list(st.unpack_from("<3f", node, 0xC)), list(st.unpack_from("<4f", node, 0x18))))
    pose = [[rotation, translation, 1.0] for _, translation, rotation in nodes]
    if posed:
        s, address = src.tags[("hlmt", row["model"])]
        words = st.unpack("<8I", s.read(address + 0xA4, 32))
        deferred = [bool(words[n >> 5] >> (n & 31) & 1) for n in range(count)]
        mask = [not d for d in deferred] if any(deferred) else None
        limit = count
        if mask is not None:
            limit = max(n for n in range(count) if mask[n]) + 1
        tag, index, e, sizes, data, graph_nodes, parents = clip
        clip_type, clip_nodes, frame_count = e[0x10], e[0x13], st.unpack_from("<h", e, 0x14)[0]
        interpolate = bool(row["flags"] & 0x40) or (bool(row["flags"] & 1) and row["rate"] not in (0.0, 1.0))
        full, epsilon = 0.9999, 0.0001
        progress, duration, curve, flags = row.get("pose", (0, 0, 0, 0))
        if duration and not flags & 2 and previous is None:
            previous = row["saved"]
            assert previous is not None, row["tick"]

        def sample(head, mask):
            if slow is None or row["blend"] < full:
                ref.sample_clip(data, sizes, clip_type, clip_nodes, frame_count, row["frame"], interpolate, head,
                                graph_nodes, parents, mask)
            if slow is not None and row["blend"] > epsilon:
                _, _, e2, sizes2, data2, graph_nodes2, parents2 = slow
                slow_interpolate = bool(row["slow_flags"] & 0x40) or (bool(row["slow_flags"] & 1) and
                                                                       row["slow_rate"] not in (0.0, 1.0))
                slow_args = (data2, sizes2, e2[0x10], e2[0x13], st.unpack_from("<h", e2, 0x14)[0], row["slow_frame"],
                             slow_interpolate)
                if row["blend"] >= full:
                    ref.sample_clip(*slow_args, head, graph_nodes2, parents2, mask)
                else:
                    fraction = min(max(min(max(row["blend"] + epsilon, 0.0), full) * 1.0002, 0.0), 1.0)
                    ref.sample_blended(*slow_args, fraction, head, mask)
            # K animation_sample_by_ratio: the ratio's frame of the whole clip, at full weight
            for (_, _, e2, sizes2, data2, _, _), ratio in ride:
                frames = st.unpack_from("<h", e2, 0x14)[0]
                last = (frames - 1) + epsilon
                ref.sample_overlay(data2, sizes2, e2[0x13], frames, min(max(last * ratio, 0.0), last), 1.0, head, mask)
            for (_, _, e2, sizes2, data2, _, _), screen, yaw, pitch, weight in overlays:
                ref.sample_aiming(data2, sizes2, e2[0x13], st.unpack_from("<h", e2, 0x14)[0], screen, yaw, pitch, weight,
                                  head, mask)
            # a grip's one frame, full weight, onto the nodes it carries
            for _, _, e2, sizes2, data2, graph_nodes2, parents2 in grips:
                ref.sample_clip(data2, sizes2, e2[0x10], e2[0x13], st.unpack_from("<h", e2, 0x14)[0], 0.0, False, head,
                                graph_nodes2, parents2, mask)
            if duration and not flags & 2:
                ref.blend_poses(previous[:len(head)], head, ref.blend_weight(progress, duration, curve), mask)

        head = pose[:limit]
        sample(head, mask)
        pose[:limit] = head
        built = [list(n) for n in pose]
        if rendered and mask is not None:
            sample(pose, deferred)
    if keep is not None:
        keep[:] = [[list(n[0]), list(n[1]), n[2]] for n in pose]
    if not posed or not reach or not row.get("overlays") or not row.get("held"):
        built = pose
    root = ref.root_matrix(row["at"], row["forward"], row["up"])
    if parent_node is not None:
        root = ref.multiply(parent_node, root)
    out = [ref.multiply(root, ref.matrix(built[0]))]
    for n in range(1, count):
        out.append(ref.multiply(out[nodes[n][0]], ref.matrix(built[n])))
    if parent_hold is not None and posed:
        parent_hold(out, [parent for parent, _, _ in nodes])
    if built is not pose:
        # the hand's reach for the held weapon (K unit_adjust_node_matrices),
        # over the nodes built with the deferred ones in their default pose;
        # then the renderer's deferred nodes, sampled under the moved limbs
        hand_reach(src, row, out, [parent for parent, _, _ in nodes])
        for n in range(1, count):
            if rendered and deferred[n]:
                out[n] = ref.multiply(out[nodes[n][0]], ref.matrix(pose[n]))
    return out


LOCKOUT_SMG = "objects\\weapons\\rifle\\smg\\smg"


def hand_reach(src, row, out, parents):
    """K unit_adjust_node_matrices' weapon hold for a traced row, in place:
    by the grip fade's weight, each of the graph's weapon pairs for the
    row's mode and class (K animation_graph_next_weapon_pair) whose marker
    is on the unit and whose target is on the held weapon bends the
    marker's node to it (K unit_animation_pull_limbs_to_object); a node
    takes the first such pair"""
    import halo2_animation_reference as ref
    weight = ref.blend_weight(*row["overlays"]["fade_grip"][:3])
    if not row["overlays"]["fade_grip"][1] or abs(weight) < 0.0001:
        return
    weapon = row["held"]
    weapon_render = LOCKOUT_SMG  # (the one weapon these rows hold)
    claimed = set()
    for marker_name, target_name in ref.graph_pairs(src, row["graph"], row["overlays"]["mode"], row["overlays"]["class"]):
        if marker_name in (0, 0xFFFFFFFF) or target_name in (0, 0xFFFFFFFF):
            continue
        markers = render_model_markers(src, row["render"], src.string(marker_name))
        targets = render_model_markers(src, weapon_render, src.string(target_name))
        if not markers or markers[0][0] in claimed or not targets:
            continue
        (node, at, rotation), (target_node, target_at, target_rotation) = markers[0], targets[0]
        target = ref.multiply(weapon["matrices"][target_node], ref.matrix([target_rotation, target_at, 1.0]))
        ref.reach_marker_target(out, parents, node, ref.matrix([rotation, at, 1.0]), target, weight)
        claimed.add(node)


def test_lockout_biped_node_matrices(tmp_path):
    """Lockout's player over 60 ticks: the same node matrices twice, posed by
    its idle as Kirk's math poses it, and not the default pose."""
    (rows, first), (_, second) = [node_trace(tmp_path / str(run), "lockout", 60) for run in range(2)]
    assert first == second
    assert len(rows) == 60 and len({row["biped"] for row in rows}) == 1
    import test_halo2_animation as clips_reader
    from tag_diff import H2Xbox
    folder = str(engine.MAPS) + "/"
    src = H2Xbox(folder, "lockout")
    row = rows[0]
    wanted = {row["base"][1], row["raised"][1], row["lowered"][1], row["looking"][1]}
    clips = {c[1]: c for c in clips_reader.clips(src, folder, True, "lockout") if c[0] == row["graph"] and c[1] in wanted}
    screens = blend_screens(src, row["graph"])
    compared = 0
    for row in rows:
        assert row["awake"] == 0 and row["base"][0] == -1 and row["slow"] == -1 and row["blend"] == 0.0
        assert row["base"][1] in clips
        expected = expected_matrices(src, folder, row, clips[row["base"][1]], overlays=aim_overlays(row, clips, screens))
        assert len(expected) == len(row["matrices"])
        for n, (have, want) in enumerate(zip(row["matrices"], expected)):
            assert all(abs(h - w) <= 2e-4 + 2e-5 * abs(w) for h, w in zip(have, want)), (row["tick"], n, have, want)
            compared += 1
    # frame 0 of the idle: the clip plays a frame a tick from the first
    assert rows[0]["frame"] == 1.0
    # posed, not standing in the default pose
    rest = expected_matrices(src, folder, rows[0], None, posed=False)
    moved = sum(1 for have, want in zip(rows[0]["matrices"], rest)
                if max(abs(h - w) for h, w in zip(have, want)) > 0.01)
    assert moved >= 10, moved
    # and animated: the idle moves the nodes from tick to tick, the root's
    # placement aside (the player stands still)
    changed = sum(1 for n in range(1, len(rows[0]["matrices"]))
                  if max(abs(a - b) for a, b in zip(rows[0]["matrices"][n], rows[-1]["matrices"][n])) > 1e-4)
    assert changed >= 5, changed
    assert compared == 60 * len(rows[0]["matrices"])
    # the spawn's blend: the unit's first pose, built before the spawn has set
    # it up, blends into the armed idle over the first ticks, from the traced
    # saved pose, which isn't the default one
    blended = [row for row in rows if row["pose"][1]]
    assert blended and blended == rows[:len(blended)] and all(row["saved"] for row in blended)
    default = []
    expected_matrices(src, folder, rows[0], None, posed=False, keep=default)
    assert max(abs(a - b) for a, b in zip(blended[0]["saved"][0][0], default[0][0])) > 0.01


# ---------- aim and look (source/units/unit_animation_halo2.c)

# stand, aim up, aim down (the controls' pitch in radians)
AIM_UP_DOWN = "10 0 0 0 0;20 0 0.9 0 0;20 0 -0.9 0 0"
HEAD, RIGHT_HAND = 15, 20  # masterchief's render model nodes


def test_lockout_player_aims(tmp_path):
    """Lockout's player aims up, then down: K unit_adjust_node_orientations lays
    the rifle's aiming grid over the idle, so the head and the gun's hand
    follow the aim; every tick is the reference's rebuild from the map's tags
    and the traced aim, the fades count as K's blend counters, and two runs
    are the same."""
    import halo2_animation_reference as ref
    import test_halo2_animation as clips_reader
    from tag_diff import H2Xbox
    (rows, first), (_, second) = [node_trace(tmp_path / str(run), "lockout", 50, {"HALO_H2_ENGINE_INPUT": AIM_UP_DOWN})
                                  for run in range(2)]
    assert first == second
    assert len(rows) == 50 and len({row["biped"] for row in rows}) == 1
    folder = str(engine.MAPS) + "/"
    src = H2Xbox(folder, "lockout")
    strings = xbox_strings()
    row = rows[0]
    wanted = {row["base"][1], row["raised"][1], row["lowered"][1], row["looking"][1]}
    clips = {c[1]: c for c in clips_reader.clips(src, folder, True, "lockout") if c[0] == row["graph"] and c[1] in wanted}
    import struct as st
    names = {i: strings.string(st.unpack_from("<I", c[2], 0)[0]) for i, c in clips.items()}
    # K unit_animation_find_overlays: the idle's raised and lowered grids and the look
    assert names[row["raised"][1]] == "combat:rifle:aim_still_up"
    assert names[row["lowered"][1]] == "combat:rifle:any:aim_still_down"
    assert names[row["looking"][1]] == "combat:look"
    screens = blend_screens(src, row["graph"])
    aimed = {"up": 0, "down": 0}
    for n, row in enumerate(rows):
        # the fades: K's counter, a tick a build, 0.267 s in (7 stored ticks)
        if n:
            assert row["fade_aim"] == ref.blend_advance(rows[n - 1]["fade_aim"])
            assert row["fade_look"] == ref.blend_advance(rows[n - 1]["fade_look"])
        assert row["fade_aim"][1] == 7 and row["fade_aim"][3] & 1
        overlays = aim_overlays(row, clips, screens)
        expected = expected_matrices(src, folder, row, clips[row["base"][1]], overlays=overlays)
        for node, (have, want) in enumerate(zip(row["matrices"], expected)):
            assert all(abs(h - w) <= 2e-4 + 2e-5 * abs(w) for h, w in zip(have, want)), (row["tick"], node, have, want)
        raised = [o for o in overlays if o[0][1] == row["raised"][1]]
        if raised and raised[0][3] > 0.5:
            aimed["up"] += 1
        elif raised and raised[0][3] < -0.5:
            aimed["down"] += 1
    assert aimed["up"] >= 15 and aimed["down"] >= 15, aimed
    check_held(src, rows)

    def at(tick):
        return next(row for row in rows if row["tick"] == tick)
    still, up, down = at(rows[0]["tick"] + 8), at(rows[0]["tick"] + 28), at(rows[0]["tick"] + 48)
    # aiming up tilts the head and the gun hand up, aiming down tilts them down
    # (the world z of the node's forward axis, the pitch it points at)
    for node in (HEAD, RIGHT_HAND):
        tilt = [row["matrices"][node][3] for row in (still, up, down)]
        assert tilt[1] > tilt[0] + 0.05 and tilt[2] < tilt[0] - 0.05, (node, tilt)
    # the overlay did it: the same tick without the aim grid is not the traced pose
    bare = expected_matrices(src, folder, up, clips[up["base"][1]])
    assert max(abs(h - w) for h, w in zip(up["matrices"][HEAD], bare[HEAD])) > 0.05


# ---------- the pose blend (source/animations/animation_state_halo2.c)

# stand, then walk forward (the left stick up)
STAND_THEN_WALK = "30 0 0 0 0;30 1.5708 0 1 0"


def test_lockout_player_blends_into_walking(tmp_path):
    """Lockout's player stands, then walks: K unit_animation_base_change blends
    the pose from the idle into move_front over 0.267 s (K
    object_blend_node_orientations, 7 stored ticks). The blend starts from
    the last idle pose, counts as K's counter and ends; every tick is the
    reference's rebuild of the base, the slow stride, the aim and look and
    the blend from the saved pose; two runs are the same."""
    import halo2_animation_reference as ref
    import test_halo2_animation as clips_reader
    from tag_diff import H2Xbox
    import struct as st
    (rows, first), (_, second) = [node_trace(tmp_path / str(run), "lockout", 60, {"HALO_H2_ENGINE_INPUT": STAND_THEN_WALK})
                                  for run in range(2)]
    assert first == second
    assert len(rows) == 60 and len({row["biped"] for row in rows}) == 1
    folder = str(engine.MAPS) + "/"
    src = H2Xbox(folder, "lockout")
    strings = xbox_strings()
    graph = rows[0]["graph"]
    wanted = set()
    for row in rows:
        wanted |= {row["base"][1], row["slow"], row["raised"][1], row["lowered"][1], row["looking"][1]}
    clips = {c[1]: c for c in clips_reader.clips(src, folder, True, "lockout") if c[0] == graph and c[1] in wanted}
    names = {i: strings.string(st.unpack_from("<I", c[2], 0)[0]) for i, c in clips.items()}
    screens = blend_screens(src, graph)
    # the crossing: the last idle tick, then move_front's first
    cross = next(n for n, row in enumerate(rows) if names[row["base"][1]].endswith("move_front"))
    assert cross > 0 and names[rows[cross - 1]["base"][1]].endswith("idle"), names[rows[cross - 1]["base"][1]]
    # a player's unit takes no transition, only the pose blend
    assert all(row["transition"] == -1 for row in rows)
    assert all(row["pose"][1] == 0 for row in rows[6:cross])
    # K animation_blend_counter_set: 0.267 s at 30 ticks, 7 stored, counting
    # up from 1; each tick advances it; at its end it resets
    blended = [row for row in rows[cross:] if row["pose"][1]]
    assert rows[cross]["pose"][:2] == (1, 7) and rows[cross]["pose"][3] == 1, rows[cross]["pose"]
    assert [row["pose"][0] for row in blended] == [1, 2, 3, 4, 5, 6]
    assert rows[cross + len(blended)]["pose"] == (0, 0, rows[cross]["pose"][2], 0)
    previous, pose, compared = None, [], 0
    for n, row in enumerate(rows):
        if n == cross:
            # the saved pose is the last idle tick's, as rebuilt
            previous = [list(map(list, p[:2])) + [p[2]] for p in pose]
            for have, want in zip(row["saved"], previous):
                assert all(abs(h - w) <= 1e-4 for h, w in zip(have[0] + have[1] + [have[2]], want[0] + want[1] + [want[2]]))
        elif n < cross:
            previous = None
        slow = clips.get(row["slow"]) if row["slow"] >= 0 else None
        expected = expected_matrices(src, folder, row, clips[row["base"][1]], overlays=aim_overlays(row, clips, screens),
                                     slow=slow, previous=previous, keep=pose)
        for node, (have, want) in enumerate(zip(row["matrices"], expected)):
            assert all(abs(h - w) <= 2e-4 + 2e-5 * abs(w) for h, w in zip(have, want)), (row["tick"], node, have, want)
            compared += 1
    assert compared == 60 * len(rows[0]["matrices"])
    check_held(src, rows)
    # the blend did it: move_front's first tick without it is not the traced pose
    bare = expected_matrices(src, folder, dict(rows[cross], pose=(0, 0, 0, 0)), clips[rows[cross]["base"][1]],
                             overlays=aim_overlays(rows[cross], clips, screens), slow=clips.get(rows[cross]["slow"]))
    assert max(max(abs(h - w) for h, w in zip(have, want))
               for have, want in zip(rows[cross]["matrices"], bare)) > 0.01


# ---------- the held weapon (source/units/units_halo2.c, source/objects/objects_halo2.c)

def render_model_markers(src, render, name):
    """a render model's markers of the name: [(node, translation, rotation)] (K s_render_model_marker_group)"""
    import struct as st
    s, address = src.tags[("mode", render)]
    count, at = st.unpack_from("<iI", s.read(address, 0x84), 0x58)
    for g in range(count):
        group, markers, markers_at = st.unpack_from("<IiI", s.read(at + 0xC * g, 0xC), 0)
        if src.string(group) == name:
            out = []
            for m in range(markers):
                data = s.read(markers_at + 0x24 * m, 0x24)
                out.append((data[2], list(st.unpack_from("<3f", data, 4)), list(st.unpack_from("<4f", data, 0x10))))
            return out
    return []


def tag_render_model(src, group, name):
    """an object tag's model and its render model's name"""
    import struct as st
    s, address = src.tags[(group, name)]
    model_index, = st.unpack_from("<I", s.read(address + 0x34, 4), 0)
    return model_index


def check_held(src, rows):
    """K unit_attach_weapon_to_hand over the traced ticks: the weapon in the
    primary hand hangs from the right hand marker's node, and its origin is
    the marker's place and axes in the world (the SMG names no hand marker,
    and masterchief's preferred right_hand_mc isn't on it); its node
    matrices are built under it. The marker is rebuilt here from the render
    model's tag and the biped's traced node matrices."""
    import halo2_animation_reference as ref
    markers = render_model_markers(src, rows[0]["render"], "right_hand")
    assert len(markers) == 1
    node, translation, rotation = markers[0]
    import test_halo2_animation as clips_reader
    folder = str(engine.MAPS) + "/"
    smg = "objects\\weapons\\rifle\\smg\\smg"
    weapon_clips = {c[1]: c for c in clips_reader.clips(src, folder, True, "lockout") if c[0] == smg}
    held = 0
    for row in rows:
        weapon = row["held"]
        assert weapon is not None, row["tick"]
        assert weapon["parent"] == row["biped"] and weapon["node"] == node
        hand = ref.multiply(row["matrices"][node], ref.matrix([rotation, translation, 1.0]))
        root = ref.multiply(row["matrices"][weapon["node"]], ref.root_matrix(weapon["at"], weapon["forward"], weapon["up"]))
        assert all(abs(h - w) <= 1e-4 for h, w in zip(root[1:], hand[1:])), (row["tick"], root, hand)
        # its own pose (K weapon_update, weapon_change_state_and_animation):
        # the SMG's graph has only idles, so it holds any:idle's one frame;
        # its nodes are that pose under the hand marker, rebuilt here
        assert weapon["base"] == (-1, 1) and weapon["frame"] == 0.0, weapon["base"]
        place = {"render": smg, "model": smg, "flags": weapon["flags"], "rate": weapon["rate"], "frame": weapon["frame"],
                 "blend": 0.0, "at": hand[10:13], "forward": hand[1:4], "up": hand[7:10]}
        expected = expected_matrices(src, folder, place, weapon_clips[weapon["base"][1]])
        assert len(expected) == len(weapon["matrices"]) == 4
        for n, (have, want) in enumerate(zip(weapon["matrices"], expected)):
            assert all(abs(h - w) <= 2e-4 + 2e-5 * abs(w) for h, w in zip(have, want)), (row["tick"], n, have, want)
        held += 1
    assert held == len(rows)
    # the hand moves the weapon: it isn't at the pelvis (node 0)
    pelvis = rows[0]["matrices"][0]
    hand = rows[0]["held"]["matrices"][0]
    assert sum((pelvis[10 + i] - hand[10 + i]) ** 2 for i in range(3)) ** 0.5 > 0.1


# ---------- change colors (source/objects/objects_halo2.c, source/game/players_halo2.c)

def test_lockout_player_colors(tmp_path):
    """Lockout's player gets its colors at the spawn (K player_spawn_unit,
    game_engine_get_player_colors, player_get_appearance_colors, then K
    object_choose_tint_colors at creation): a new profile's colors (K
    player_profile_initialize: 10, 0, 0, 10) from the globals' player colors.
    In free for all each player is a side of its own (K
    session_player_table_build_entry: the roster index as team), so
    game_engine_get_player_colors keeps all four of the profile's colors:
    palette 10, 0, 0, 10. Base and current colors are the same every tick,
    and not zero."""
    import struct as st
    from tag_diff import H2Xbox
    rows, _ = node_trace(tmp_path, "lockout", 10)
    src = H2Xbox(str(engine.MAPS) + "/", "lockout")
    [(s, address)] = [v for k, v in src.tags.items() if k[0] == "matg"]
    count, at = st.unpack_from("<iI", s.read(address + 0x160, 8), 0)
    palette = [list(st.unpack_from("<3f", s.read(at + 0xC * n, 0xC), 0)) for n in range(count)]
    assert count > 10
    want = [palette[10], palette[0], palette[0], palette[10]]
    for row in rows:
        assert row["tints"] == want, (row["tick"], row["tints"], want)
    assert any(c > 0.0 for color in want for c in color)
    assert palette[10] != [1.0, 1.0, 1.0]


# ---------- the grips (source/units/unit_animation_halo2.c)

def graph_mode_ids(src, graph):
    """a graph's mode names (K s_graph_tag modes)"""
    import struct as st
    s, address = src.tags[("jmad", graph)]
    count, at = st.unpack_from("<iI", s.read(address + 0x34, 8))
    return [st.unpack_from("<I", s.read(at + 0x14 * m, 4))[0] for m in range(count)]


def graph_class_ids(src, graph, mode):
    """a graph mode's weapon class names"""
    import struct as st
    s, address = src.tags[("jmad", graph)]
    count, at = st.unpack_from("<iI", s.read(address + 0x34, 8))
    for m in range(count):
        entry = s.read(at + 0x14 * m, 0x14)
        if src.string(st.unpack_from("<I", entry, 0)[0]) == mode:
            classes, classes_at = st.unpack_from("<iI", entry, 4)
            return [st.unpack_from("<I", s.read(classes_at + 0x14 * c, 4))[0] for c in range(classes)]
    return []


def test_lockout_player_grips_the_smg(tmp_path):
    """Lockout's player aims up and down with the SMG, traced as the renderer
    sees its nodes (HALO_H2_ENGINE_NODE_TRACE_RENDERED: the deferred nodes
    completed, K object_nodes_complete_for_rendering). K
    unit_adjust_node_orientations' grip, combat:rifle:smg:grip (K
    unit_animation_find_overlays), poses the fingers over the idle and the
    aim. Then the hand's reach (K unit_adjust_node_matrices @retail
    0x1130f0): the grip's fade counts up over 0.267 seconds (K
    animation_blend_counter_set, smoothstep), and the graph's weapon pairs
    (combat:rifle's left_hand to left_hand_mc, which the SMG lacks, then
    any:any's left_hand to left_hand) bend the left arm by the fade's weight
    until the hand's marker is the SMG's (K unit_animation_pull_limbs_to_object,
    render_model_reach_marker_target, two_bone_chain_reach_target). Every
    node of every tick is the reference's rebuild; without the grip the
    fingers would be elsewhere, and without the reach the left hand would.
    Two runs are the same."""
    import halo2_animation_reference as ref
    import test_halo2_animation as clips_reader
    from tag_diff import H2Xbox
    import struct as st
    extra = {"HALO_H2_ENGINE_INPUT": AIM_UP_DOWN, "HALO_H2_ENGINE_NODE_TRACE_RENDERED": "1"}
    (rows, first), (_, second) = [node_trace(tmp_path / str(run), "lockout", 50, extra) for run in range(2)]
    assert first == second
    folder = str(engine.MAPS) + "/"
    src = H2Xbox(folder, "lockout")
    strings = xbox_strings()
    row = rows[0]
    grip = row["overlays"]["grip"][0]
    # no dual poses, no overlay channel playing, the grip on the graph's own clip
    assert all(r["overlays"]["dual"] == (-1, -1) and r["overlays"]["grip_graphs"][0] == -1 for r in rows)
    assert all(c[0] == -1 for r in rows for c in r["overlays"]["channels"])
    # the grip's fade: in over 0.267 seconds (8 ticks, one less stored), counting up, smoothstep
    fades = [r["overlays"]["fade_grip"] for r in rows]
    assert all(f[1] == 7 and f[2] == 1 and f[3] & 1 for f in fades), fades
    assert all(b[0] == min(a[0] + 1, 7) for a, b in zip(fades, fades[1:])), fades
    assert fades[0][0] < 7 and fades[-1] == (7, 7, 1, 3)
    wanted = {row["base"][1], row["raised"][1], row["lowered"][1], row["looking"][1], grip}
    clips = {c[1]: c for c in clips_reader.clips(src, folder, True, "lockout") if c[0] == row["graph"] and c[1] in wanted}
    assert strings.string(st.unpack_from("<I", clips[grip][2], 0)[0]) == "combat:rifle:smg:grip"
    screens = blend_screens(src, row["graph"])
    # the pairs as K's iterator gives them, and the markers they name
    smg = LOCKOUT_SMG
    mode, weapon_class = [next(k for k in ids if strings.string(k) == name) for ids, name in
                          ((graph_mode_ids(src, row["graph"]), "combat"),
                           (graph_class_ids(src, row["graph"], "combat"), "rifle"))]
    pairs = [(strings.string(a), strings.string(b)) for a, b in ref.graph_pairs(src, row["graph"], mode, weapon_class)]
    assert pairs[:2] == [("left_hand", "left_hand_mc"), ("left_hand", "left_hand")], pairs
    assert render_model_markers(src, smg, "left_hand_mc") == []
    (hand_node, hand_at, hand_rotation), = render_model_markers(src, row["render"], "left_hand")
    (smg_node, smg_at, smg_rotation), = render_model_markers(src, smg, "left_hand")
    hand_marker = ref.matrix([hand_rotation, hand_at, 1.0])
    fingers = reached = 0
    for row in rows:
        assert row["overlays"]["grip"][0] == grip
        assert (strings.string(row["overlays"]["mode"]), strings.string(row["overlays"]["class"])) == ("combat", "rifle")
        overlays = aim_overlays(row, clips, screens)
        weight = ref.blend_weight(*row["overlays"]["fade_grip"][:3])
        target = ref.multiply(row["held"]["matrices"][smg_node], ref.matrix([smg_rotation, smg_at, 1.0]))

        def rebuilt(grips, reach=True):
            return expected_matrices(src, folder, row, clips[row["base"][1]], overlays=overlays, grips=grips,
                                     rendered=True, reach=reach)
        expected = rebuilt([clips[grip]])
        for node, (have, want) in enumerate(zip(row["matrices"], expected)):
            assert all(abs(h - w) <= 2e-4 + 2e-5 * abs(w) for h, w in zip(have, want)), (row["tick"], node, have, want)
        bare = rebuilt([])
        if max(abs(h - w) for have, want in zip(row["matrices"], bare) for h, w in zip(have, want)) > 0.01:
            fingers += 1
        unreached = rebuilt([clips[grip]], reach=False)
        assert max(abs(h - w) for h, w in zip(row["matrices"][hand_node][10:], unreached[hand_node][10:])) > 0.001
        # at full weight the hand's marker is the SMG's, axes and place
        if weight == 1.0:
            placed = ref.multiply(row["matrices"][hand_node], hand_marker)
            assert all(abs(h - w) <= 1e-3 for h, w in zip(placed[1:], target[1:])), (row["tick"], placed, target)
            reached += 1
    assert fingers == len(rows) and reached >= len(rows) - 8


# ---------- hit reactions (source/units/unit_damage_halo2.c, unit_animation_halo2.c)

def test_lockout_shot_player_flinches_and_dies(tmp_path):
    """S9b's Slayer lab game (test_halo2_engine_game.play: two lab
    machines on loopback, the host's player firing the SMG at the joiner's),
    traced on the host. Each hit's report picks a reaction (K
    unit_set_reaction_to_damage @retail 0xc9e70, unit_choose_damage_reaction
    @retail 0xc9770): a player's is a soft flinch at most, played on the
    flinch channel from the front, the gut's clips (K
    unit_play_damage_reaction @retail 0xc98a0,
    unit_animation_play_hit_reaction @retail 0x10ff40,
    s_animation_state::channel_play_indexed @retail 0x1cbb50, the any:any:any
    set's s_ping items), and one still before its interrupt time isn't cut.
    The killing hit is a grounded death: the base plays s_kill from the
    front from frame 0, and the weapon waits for the clip's primary event
    (K weapon_drop_ticks, counted down in unit_update_weapon_control
    @retail 0xc58f0) before it leaves the hand. The killer never flinches."""
    import struct as st
    import test_halo2_engine_game as game
    from tag_diff import H2Xbox
    trace = tmp_path / "nodes.txt"
    text, report = game.play(tmp_path, 900, {"HALO_H2_ENGINE_SCORE_LIMIT": "1"},
                             host_extra={"HALO_H2_ENGINE_NODE_TRACE": str(trace)})
    rows = parse_node_trace(trace.read_text())
    src = H2Xbox(str(engine.MAPS) + "/", "lockout")
    names = graph_clip_names(src, rows[0]["graph"])
    dead = next(r for r in rows if r["player"] == 0xFFFFFFFF)
    victim = [r for r in rows if r["biped"] == dead["biped"]]
    killer = [r for r in rows if r["biped"] != dead["biped"]]
    alive = [r for r in victim if r["tick"] < dead["tick"]]

    def flinch(row):
        index = row["overlays"]["channels"][2][1] if row["overlays"] else -1
        return names[index] if index >= 0 else None
    assert not any(flinch(r) for r in killer), report
    flinches = [(r["tick"], flinch(r)) for r in alive if flinch(r)]
    # the host fires from tick 150; every flinch is a soft one from the front, at the gut
    assert flinches and flinches[0][0] >= 150, flinches
    assert all(name.startswith("s_ping:front:gut:") for _, name in flinches), flinches
    # several flinches, each a new start (K's variants of the clip)
    starts = [b["tick"] for a, b in zip(alive, alive[1:]) if flinch(b) and (flinch(a) != flinch(b) or
                                                                             b["overlays"]["channels"][2][3] < a["overlays"]["channels"][2][3])]
    assert len(starts) >= 2, flinches
    # the death: s_kill from the front, from its first frame
    death = names[dead["base"][1]]
    assert death.startswith("s_kill:front:") and dead["frame"] == 0.0, (death, dead["frame"])
    # the weapon leaves the hand at the clip's primary event (K's event type 0)
    s, address = src.tags[("jmad", rows[0]["graph"])]
    _, at = st.unpack_from("<iI", s.read(address + 0x2C, 8))
    entry = s.read(at + 0x6C * dead["base"][1], 0x6C)
    count, events = st.unpack_from("<iI", entry, 0x4C)
    primary = next(frame for kind, frame in (st.unpack_from("<hh", s.read(events + 4 * i, 4)) for i in range(count))
                   if kind == 0)
    held = [r["tick"] for r in victim if r["tick"] >= dead["tick"] and r["weapon"] != -1]
    assert alive[-1]["weapon"] != -1 and held == list(range(dead["tick"], dead["tick"] + max(primary, 1))), (held, primary)


# ---------- the action overlays (source/units/unit_animation_halo2.c, units_halo2.c)

def test_coagulation_driver_holds_the_wheel(tmp_path):
    """On Coagulation's seat test the player gets into a Warthog's driver
    seat, then drives. Seating (K unit_action_attach_to_seat @0xea1f0)
    stows the rifle, which warthog_d can't ready (K unit_can_ready_weapon
    @0xcd6a0: no warthog_d:rifle idle), takes the default weapon names (K
    unit_action_reset_weapon_animations @0xe8620), and changes the base to
    the seat label's mode, with the seat's entry clip first (K
    unit_choose_seat_entry_animation @0xc7160) and the parent hold from its
    end. The rider keeps its physics component out of
    the world (K object_physics_remove_from_world @0xb8840), so its biped
    tick runs (K biped_tick_movement_and_animation @0xdd360): the base
    frame and the fades advance, and its root, the Warthog, gets the update
    after physics (K object_request_late_update @0xbba20). find_overlays
    finds warthog_d's three ride overlays. The parent hold (K
    unit_animation_hold_parent @0x113c60, warthog_d's mode pairs) fades in
    over 0.267 seconds, then both hands' markers are the wheel grips'
    (axes and place) on every tick. The same twice."""
    import halo2_animation_reference as ref
    import test_halo2_engine_vehicles as vehicles
    from tag_diff import H2Xbox
    seat = {"HALO_H2_ENGINE_SEAT_TEST": "warthog"}
    placed = vehicles.SEAT_TEST.search(vehicles.run(tmp_path / "place", "coagulation", 100, seat))
    assert placed
    unit, vehicle, _, yaw, vehicle_yaw = placed.groups()
    extra = dict(seat, HALO_H2_ENGINE_INPUT=f"110 {yaw} 0 0 0 0 0 0;10 {yaw} 0 0 0 0 0 2;"
                                          f"20 {vehicle_yaw} 0 0 0 0 0 0;100 {vehicle_yaw} 0 1 0 0 0 0")
    (rows, first), (_, second) = [node_trace(tmp_path / str(run), "coagulation", 240, extra) for run in range(2)]
    assert first == second
    src = H2Xbox(str(engine.MAPS) + "/", "coagulation")
    rides = [row for row in rows if row["ride"]]
    assert len(rides) > 100 and all(row["ride"]["vehicle"] == int(vehicle, 16) & 0xFFFF for row in rides)
    assert all(row["ride"]["seat"] == 0 and row["weapon"] == -1 and row["held"] is None for row in rides)
    assert all((src.string(row["overlays"]["mode"]), src.string(row["overlays"]["class"])) == ("warthog_d", "unarmed")
               for row in rides)
    # the base: the seat's entry clip (K unit_action_vehicle_entry @0xea830,
    # warthog_d:enter), then from its end the seated idle, each a frame a
    # tick (the idle looping)
    names = graph_clip_names(src, rides[0]["graph"])
    bases = [row["base"] for row in rides]
    switch = next(i for i, base in enumerate(bases) if base != bases[0])
    assert names[bases[0][1]].endswith(":enter") and set(bases[switch:]) == {bases[switch]}, (names[bases[0][1]], set(bases))
    assert all(b["frame"] == a["frame"] + 1.0 or b["frame"] < a["frame"] for a, b in zip(rides[switch:], rides[switch + 1:]))
    assert all(b["frame"] == a["frame"] + 1.0 for a, b in zip(rides[:switch], rides[1:switch]))
    # the ride overlays: warthog_d's acc_front_back, acc_left_right, acc_up_down
    names = graph_clip_names(src, rides[0]["graph"])
    assert [names[i] for _, i in rides[0]["ride"]["overlays"]] == [
        "warthog_d:acc_front_back", "warthog_d:acc_left_right", "warthog_d:acc_up_down"]
    assert all(row["ride"]["flags"] & 2 for row in rides)
    # the ride's acceleration (K unit_update_ride_acceleration @0xce0c0):
    # the seating's jump from the rider's own last place (K zeroes only the
    # accelerations) in the first three samples, none while parked, then
    # forward along the seat's axes as the Warthog speeds up; the smoothed
    # value keeps 0.7 of itself and takes 0.3 of each sample
    parked = [row for row in rides[3:] if row["tick"] < 140]
    assert len(parked) > 20 and all(max(map(abs, row["ride"]["local"])) < 1e-3 for row in parked)
    assert all(row["ride"]["local"][0] > 0.1 for row in rides if 143 <= row["tick"] <= 155)
    for a, b in zip(rides, rides[1:]):
        for i in range(3):
            smoothed = a["ride"]["smoothed"][i] * 0.7 + b["ride"]["local"][i] * 0.3
            assert abs(b["ride"]["smoothed"][i] - smoothed) <= 1e-4 * max(1.0, abs(smoothed)), (b["tick"], i)
    # the parent hold's fade: none during the entry (K
    # unit_animation_can_hold_parent @0x111490 refuses a seat entry), then
    # from the seated idle it counts up to full
    fades = [row["ride"]["fade"] for row in rides]
    assert len(set(fades[:switch])) == 1, fades[:switch]
    fades = fades[switch:]
    assert fades[0] == (0, 7, 1, 1) and fades[7] == (7, 7, 1, 3), (fades[:8], switch)
    assert all(b == ref.blend_advance(a) for a, b in zip(fades, fades[1:]))
    warthog = "objects\\vehicles\\warthog\\warthog"
    held = 0
    for hand in ("right_hand", "left_hand"):
        (node, at, rotation), = render_model_markers(src, rows[0]["render"], hand)
        (target_node, target_at, target_rotation), = render_model_markers(src, warthog, hand + "_wheel_grip_mc")
        for row in rides[switch + 7:]:
            placed_hand = ref.multiply(row["matrices"][node], ref.matrix([rotation, at, 1.0]))
            target = ref.multiply(row["ride"]["matrices"][target_node], ref.matrix([target_rotation, target_at, 1.0]))
            assert all(abs(h - w) <= 1e-4 for h, w in zip(placed_hand[1:], target[1:])), (hand, row["tick"])
            held += 1
    assert held == 2 * len(rides[switch + 7:])
    # the rider's nodes move with the Warthog once it drives
    assert len({tuple(row["matrices"][0]) for row in rides}) > 50
    check_ride_nodes(src, rides, warthog)


def check_ride_nodes(src, rides, vehicle_render):
    """Every node of every seated tick rebuilt by the reference (K
    unit_adjust_node_orientations then unit_adjust_node_matrices): the
    base clip; each ride overlay at the frame its smoothed acceleration
    picks (ratio 0.5 + a/2 pinned to 0..1, none within 0.0001 of the
    middle: K animation_sample_by_ratio; the clip's graph index is NONE, the
    rider's own graph, which K's c_animation_in_graph::valid allows); the aim
    and look overlays, their angles from the rider's facing in the world
    (its seat node's turn on its axes, K object_get_facing_in_world); then
    the parent hold, by its fade's weight: warthog_d's mode pairs (K
    animation_graph_next_mode_pair) whose marker is on the rider and whose
    target is on the Warthog bend each limb to its grip (K
    unit_animation_pull_limbs_to_object, render_model_reach_marker_target).
    Driving makes the overlays move the pose: without them the rider's
    nodes would differ."""
    import halo2_animation_reference as ref
    import test_halo2_animation as clips_reader
    folder = str(engine.MAPS) + "/"
    graph = rides[0]["graph"]
    wanted = {r["base"][1] for r in rides} | {i for _, i in rides[0]["ride"]["overlays"]}
    wanted |= {r["raised"][1] for r in rides} | {r["lowered"][1] for r in rides} | {r["looking"][1] for r in rides}
    clips = {c[1]: c for c in clips_reader.clips(src, folder, True, "coagulation") if c[0] == graph and c[1] in wanted}
    screens = blend_screens(src, graph)
    epsilon = 0.0001
    moved = 0
    seat_node = None
    for row in rides:
        ride = []
        for axis, (_, index) in enumerate(row["ride"]["overlays"]):
            ratio = min(max(row["ride"]["smoothed"][axis] * 0.5 + 0.5, 0.0), 1.0)
            if index != -1 and not abs(ratio - 0.5) < epsilon:
                ride.append((clips[index], ratio))
        weight = ref.blend_weight(*row["ride"]["fade"][:3])

        def hold(out, parents, row=row, weight=weight):
            if not row["ride"]["fade"][1] or not weight > 0.0:
                return
            claimed = set()
            for marker_name, target_name in ref.graph_pairs(src, graph, row["overlays"]["mode"]):
                if marker_name in (0, 0xFFFFFFFF) or target_name in (0, 0xFFFFFFFF):
                    continue
                markers = render_model_markers(src, row["render"], src.string(marker_name))
                targets = render_model_markers(src, vehicle_render, src.string(target_name))
                if not markers or markers[0][0] in claimed or not targets:
                    continue
                (node, at, rotation), (target_node, target_at, target_rotation) = markers[0], targets[0]
                target = ref.multiply(row["ride"]["matrices"][target_node], ref.matrix([target_rotation, target_at, 1.0]))
                ref.reach_marker_target(out, parents, node, ref.matrix([rotation, at, 1.0]), target, weight)
                claimed.add(node)
        # the rider's place is on its seat marker's node of the Warthog: the one node that gives its root
        if seat_node is None:
            candidates = []
            for n, m in enumerate(row["ride"]["matrices"]):
                e = expected_matrices(src, folder, row, clips[row["base"][1]], overlays=aim_overlays(row, clips, screens, m),
                                      ride=ride, parent_node=m)
                if all(abs(h - w) <= 1e-4 for h, w in zip(row["matrices"][0], e[0])):
                    candidates.append(n)
            assert len(candidates) == 1, candidates
            seat_node = candidates[0]
        # the aim and look are from the rider's facing in the world (K object_get_facing_in_world)
        overlays = aim_overlays(row, clips, screens, row["ride"]["matrices"][seat_node])
        expected = expected_matrices(src, folder, row, clips[row["base"][1]], overlays=overlays, ride=ride,
                                     parent_hold=hold, parent_node=row["ride"]["matrices"][seat_node])
        for node, (have, want) in enumerate(zip(row["matrices"], expected)):
            assert all(abs(h - w) <= 2e-4 + 2e-5 * abs(w) for h, w in zip(have, want)), (row["tick"], node, have, want)
        if ride:
            bare = expected_matrices(src, folder, row, clips[row["base"][1]], overlays=overlays, parent_hold=hold,
                                     parent_node=row["ride"]["matrices"][seat_node])
            if max(abs(h - w) for have, want in zip(row["matrices"], bare) for h, w in zip(have, want)) > 1e-3:
                moved += 1
    assert moved > 20, moved


def graph_clip_names(src, graph):
    """a jmad's clip names by index (Xbox layout: the animations block at
    0x2C, 0x6C each, the name first)"""
    import struct as st
    s, address = src.tags[("jmad", graph)]
    count, at = st.unpack_from("<iI", s.read(address + 0x2C, 8))
    return [src.string(st.unpack_from("<I", s.read(at + 0x6C * i, 4))[0]) for i in range(count)]


def test_spacestation_actors_fire_overlays(tmp_path):
    """On MCC's 01b the atrium's marines and elites fight (as in
    test_halo2_engine_ai): each shot's weapon state tells its holder (K
    unit_on_weapon_state_changed), whose fire request (K
    unit_action_play_weapon_animation) plays the graph's fire_1 overlay on
    the first action channel (K unit_animation_play_name). The channel
    starts late, then advances a frame a tick until the next shot restarts
    it; the offhand channel stays empty (one weapon each), and the flinch
    channel holds only soft flinches from hits (K unit_play_damage_reaction
    @retail 0xc98a0, unit_animation_play_hit_reaction @retail 0x10ff40:
    s_ping on the flinch channel). Two runs are the same."""
    if not ai.MCC:
        import pytest
        pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
    import struct as st
    import test_halo2_animation as clips_reader
    from tag_diff import H2Mcc
    extra = {"HALO_H2_ENGINE_AI_PLACE": ai.FIGHT}
    (rows, first), (_, second) = [node_trace(tmp_path / str(run), ai.SPACESTATION, 120, extra, mcc=True)
                                  for run in range(2)]
    assert first == second
    folder = ai.MCC + "/"
    src = H2Mcc(folder, "01b_spacestation")
    playing = [row for row in rows if row["overlays"]["channels"][0][0] != -1 or row["overlays"]["channels"][0][1] != -1]
    assert all(row["overlays"]["channels"][1][1] == -1 for row in rows)
    flinched = {(row["graph"], row["overlays"]["channels"][2][1]) for row in rows if row["overlays"]["channels"][2][1] != -1}
    wanted = {(row["graph"], row["overlays"]["channels"][0][1]) for row in playing}
    names = {(c[0], c[1]): (src.string(st.unpack_from("<I", c[2], 0)[0]), c[2][0x10], st.unpack_from("<h", c[2], 0x14)[0])
             for c in clips_reader.clips(src, folder, False, "01b_spacestation") if (c[0], c[1]) in wanted}
    graphs = {graph for graph, _ in wanted}
    assert {"objects\\characters\\marine\\marine", "objects\\characters\\elite\\elite"} <= graphs, graphs
    # the flinch channel stays empty: K unit_animation_start_default_overlay
    # (@retail 0x114330, from K unit_animation_find_overlays) finds no
    # constant_overlay in these graphs (the map's are the cinematics')
    every = {(c[0], src.string(st.unpack_from("<I", c[2], 0)[0]))
             for c in clips_reader.clips(src, folder, False, "01b_spacestation")}
    assert not [n for g, n in every if g in graphs and n.endswith(":constant_overlay")]
    assert [n for g, n in every if n.endswith(":constant_overlay")]
    # a hit's soft flinch (K unit_animation_play_hit_reaction: s_ping on the
    # flinch channel; the hard ones and deaths play on the base)
    flinch_names = {(c[0], c[1]): src.string(st.unpack_from("<I", c[2], 0)[0])
                    for c in clips_reader.clips(src, folder, False, "01b_spacestation") if (c[0], c[1]) in flinched}
    assert len(flinch_names) == len(flinched)
    assert all(name.startswith("s_ping:") for name in flinch_names.values()), flinch_names
    for key, (name, clip_type, frames) in names.items():
        # the set's overlay for the actor's weapon class (and type)
        assert name.startswith("combat:") and name.endswith(":fire_1") and clip_type == 1, (key, name)
    # usual flags and starting late (K k_channel_usual_flags | k_channel_starts_late_flag)
    assert all(row["overlays"]["channels"][0][2] == 0x803F and row["overlays"]["channels"][0][3] == 1.0 for row in playing)
    # a biped's overlay frames: each tick the same, one on, or back to 0
    # at a shot, within the clip
    by_biped = {}
    for row in playing:
        by_biped.setdefault(row["biped"], []).append((row["tick"], row["overlays"]["channels"][0][4],
                                                      names[(row["graph"], row["overlays"]["channels"][0][1])][2]))
    advanced = 0
    for biped, frames in by_biped.items():
        for (t0, f0, n), (t1, f1, _) in zip(frames, frames[1:]):
            assert 0.0 <= f1 <= n - 1
            if t1 == t0 + 1 and f1 == f0 + 1.0:
                advanced += 1
            else:
                assert t1 != t0 + 1 or f1 in (0.0, f0), (biped, t0, f0, f1)
    assert advanced > 0
