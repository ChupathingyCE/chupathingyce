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
                       r"rate (\S+) frame (\S+) blend (\S+)")
NODE_AT = re.compile(r"at (\S+) (\S+) (\S+) forward (\S+) (\S+) (\S+) up (\S+) (\S+) (\S+) scale (\S+) flags ([0-9a-f]+)")


def node_trace(tmp_path, name, ticks, extra=None):
    path = tmp_path / "nodes.txt"
    env = {"HALO_H2_ENGINE_NODE_TRACE": str(path)}
    env.update(extra or {})
    ai.run(tmp_path, name, ticks, env)
    text = path.read_text()
    lines = text.splitlines()
    assert lines[-1] == "end"
    rows, at = [], 0
    while lines[at] != "end":
        head, base, where = NODE_HEAD.fullmatch(lines[at]), NODE_BASE.fullmatch(lines[at + 1]), NODE_AT.fullmatch(lines[at + 2])
        assert head and base and where, lines[at:at + 3]
        count = int(head[3])
        matrices = [[float.fromhex(v) for v in line.split()] for line in lines[at + 3:at + 3 + count]]
        assert all(len(m) == 13 for m in matrices)
        rows.append({"tick": int(head[1]), "biped": int(head[2]), "awake": int(head[4]), "model": head[5],
                     "render": head[6], "graph": head[7],
                     "base": (int(base[1]), int(base[2])), "flags": int(base[3], 16), "rate": float.fromhex(base[4]),
                     "frame": float.fromhex(base[5]), "slow": int(base[7]), "blend": float.fromhex(base[11]),
                     "at": [float.fromhex(where[i]) for i in (1, 2, 3)],
                     "forward": [float.fromhex(where[i]) for i in (4, 5, 6)],
                     "up": [float.fromhex(where[i]) for i in (7, 8, 9)], "scale": float.fromhex(where[10]),
                     "matrices": matrices})
        at += 3 + count
    return rows, text


def expected_matrices(src, folder, row, clip, posed=True):
    """The node matrices Kirk's math gives (K object_nodes_build_from_pose over
    object_sample_animation_pose) for a biped standing in its base clip, or its
    default pose (posed False), from the map's tags by the reference."""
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
        head = pose[:limit]
        ref.sample_clip(data, sizes, clip_type, clip_nodes, frame_count, row["frame"], interpolate, head,
                        graph_nodes, parents, mask)
        pose[:limit] = head
    out = [ref.multiply(ref.root_matrix(row["at"], row["forward"], row["up"]), ref.matrix(pose[0]))]
    for n in range(1, count):
        out.append(ref.multiply(out[nodes[n][0]], ref.matrix(pose[n])))
    return out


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
    wanted = {row["base"][1]}
    clips = {c[1]: c for c in clips_reader.clips(src, folder, True, "lockout") if c[0] == row["graph"] and c[1] in wanted}
    compared = 0
    for row in rows:
        assert row["awake"] == 0 and row["base"][0] == -1 and row["slow"] == -1 and row["blend"] == 0.0
        assert row["base"][1] in clips
        expected = expected_matrices(src, folder, row, clips[row["base"][1]])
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
