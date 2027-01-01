# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Halo 2's engine runs the scenario's scripts (source/hs/hs_runtime_halo2.c).

The headless run (HALO_H2_ENGINE) logs the script runtime's state after its
ticks: a line per thread (its script, its type, its sleep), a line per
scenario global (its value), the counts, and the functions stubbed "not
yet" with their calls. This test reads the same map file itself, with no
engine code, and checks the run against it, as the Xbox would run it
(Kirk's Halo 2 decomp, kirklandsig/halo2-decompiled, commit 3768648,
K/src/scripts/hs_scheduler.cpp, hs_script_execution.cpp):

- a thread for each startup, dormant and continuous script, in the
  scenario's order, and none for the rest (command scripts wait for the AI);
- each global's first value, worked out here from its initializer
  (constants, other globals, begin and the arithmetic);
- the tutorial's own course over 900 ticks: mission_01a wakes the dormant
  training_fade, which runs its sleeps (30 + 150 thirtieths) and ends; the
  other dormant scripts stay asleep; mission_01a and icecream are still
  waiting on conditions the stubbed systems never make true;
- the stubbed functions are reported, each one a function the map's
  scripts call, and no cast is missing;
- two runs give the same lines (the scripts run deterministically);
- the player's and the cinematics' functions are bound (no longer stubs),
  and the cinematic state ("halo2 cinematics:" lines) is what the scripts
  leave: the tutorial's cutscene ended with the camera given back and the
  screen faded from white; the introduction's cutscene still playing on
  the scripted camera;
- Lockout has no scripts and runs as before; 00a_introduction's startup
  script plays its cinematic through and ends.

Needs HALO_H2_XBOX_MAPS (or ~/halo-maps/maps_halo2_xbox) and a built
binary; skips without them.
"""

import re
import struct

import pytest

import test_halo2_engine_main as engine
import test_halo2_engine_objects as objects

TICKS = 900
SCRIPT_KINDS = {0: "startup", 1: "dormant", 2: "continuous"}
# the scenario's blocks (definitions/scenario_definitions_halo2.h)
SCRIPTS, GLOBALS, NODES, LITERALS = 0x1B8, 0x1C0, 0x238, 0x1B4
ENGINE_GLOBAL_BIT = 0x8000
# the types (K e_hs_type) this test reads
VOID, BOOLEAN, REAL, SHORT, LONG, STRING = 4, 5, 6, 7, 8, 9
ARITHMETIC = {7: sum, 8: None, 9: None, 10: None, 11: min, 12: max}


class Scripts:
    """the scenario's scripts, globals and nodes, read from the map file"""

    def __init__(self, name):
        self.map = objects.Map(engine.MAPS / f"{name}.map")
        scenario = self.map.tag(self.map.scenario_index)
        self.literals = self.map.u("I", scenario + LITERALS)
        self.scripts = [self.record(scenario + SCRIPTS, i, "script") for i in range(self.map.block(scenario + SCRIPTS)[0])]
        self.globals = [self.record(scenario + GLOBALS, i, "global") for i in range(self.map.block(scenario + GLOBALS)[0])]
        self.node_count, self.nodes = self.map.block(scenario + NODES)

    def text(self, address, size=64):
        start = address - objects.TAG_MEMORY
        return bytes(self.map.memory[start:start + size]).split(b"\0")[0].decode("latin-1")

    def record(self, block, index, kind):
        _, address = self.map.block(block)
        at = address + index * 0x28
        record = {"name": self.text(at, 32), "type": self.map.u("h", at + 0x20)}
        record["root" if kind == "script" else "initial"] = self.map.u("i", at + 0x24)
        if kind == "script":
            record["kind"] = record.pop("type")
        return record

    def node(self, index):
        at = self.nodes + (index & 0xFFFF) * 0x14
        return {"function": self.map.u("h", at + 2), "type": self.map.u("h", at + 4), "flags": self.map.u("B", at + 6),
                "next": self.map.u("i", at + 8), "source": self.map.u("i", at + 12), "value": self.map.u("i", at + 16)}

    def called_functions(self):
        """every built-in a call node of the scripts names"""
        called = set()
        for i in range(self.node_count):
            at = self.nodes + i * 0x14
            if self.map.u("h", at) and not self.map.u("B", at + 6) & 3:
                called.add(self.map.u("h", at + 2))
        return called


def as_type(value, source, wanted):
    """a value (a Python number or text) in the type its parent wants"""
    if source == wanted or wanted not in (BOOLEAN, REAL, SHORT, LONG):
        return value
    if wanted == REAL:
        return float(value)
    if wanted in (SHORT, LONG):
        return int(value)
    return value


def constant(scripts, node):
    bits = node["value"] & 0xFFFFFFFF
    kind = node["function"]
    if kind == BOOLEAN:
        return bool(bits & 0xFF)
    if kind == REAL:
        return struct.unpack("<f", struct.pack("<I", bits))[0]
    if kind == SHORT:
        return struct.unpack("<h", struct.pack("<H", bits & 0xFFFF))[0]
    if kind == LONG:
        return struct.unpack("<i", struct.pack("<I", bits))[0]
    if kind == STRING:
        return scripts.text(scripts.literals + node["source"])
    raise LookupError(kind)


def evaluate(scripts, index, values):
    """a global's initializer: constants, globals, begin and arithmetic
    (LookupError for anything else)"""
    node = scripts.node(index)
    if node["flags"] & 1:
        if node["flags"] & 4:
            global_index = node["value"] & 0xFFFF
            if global_index & ENGINE_GLOBAL_BIT or global_index not in values:
                raise LookupError(global_index)
            return as_type(values[global_index], scripts.globals[global_index]["type"], node["type"])
        return as_type(constant(scripts, node), node["function"], node["type"])
    if node["flags"] & 2:
        raise LookupError("script call")
    arguments = []
    argument = scripts.node(node["value"])["next"]
    while argument != objects.NONE:
        arguments.append(evaluate(scripts, argument, values))
        argument = scripts.node(argument)["next"]
    function = node["function"]
    if function == 0:
        result, returned = (arguments[-1] if arguments else 0), node["type"]
    elif function in ARITHMETIC:
        result = float(arguments[0])
        for operand in arguments[1:]:
            result = {7: result + operand, 8: result - operand, 9: result * operand, 10: result / operand,
                      11: min(result, operand), 12: max(result, operand)}[function]
        returned = REAL
    else:
        raise LookupError(function)
    return as_type(result, returned, node["type"])


def first_values(scripts):
    """each global's first value, by index, where this test can work it out"""
    values = {}
    for index, global_ in enumerate(scripts.globals):
        try:
            values[index] = as_type(evaluate(scripts, global_["initial"], values), global_["type"], global_["type"])
        except (LookupError, ZeroDivisionError, IndexError):
            pass
    return values


def state(output):
    """the run's "halo2 scripts:" lines"""
    lines = [line.split("halo2 scripts: ", 1)[1] for line in output.splitlines() if "halo2 scripts: " in line]
    counts = re.search(r"^(\d+) scripts, (\d+) globals, (\d+) nodes; (\d+) threads started, (\d+) runs, (\d+) evaluations, "
                       r"(\d+) assignments$", "\n".join(lines), re.M)
    assert counts, output[-3000:]
    threads = [(m.group(1), int(m.group(2)), int(m.group(3)))
               for m in (re.match(r"thread (.*) type (-?\d+) sleep (-?\d+) node", line) for line in lines) if m]
    globals_ = {m.group(1): (int(m.group(2)), m.group(3))
                for m in (re.match(r"global (.*) type (\d+) = (.*) \([0-9a-f]{8}\)$", line) for line in lines) if m}
    stubbed = re.search(r"^stubbed: (\d+) calls to (\d+) functions \((\d+) of 911 slots not yet\), (\d+) missing casts$",
                        "\n".join(lines), re.M)
    assert stubbed, output[-3000:]
    stubs = {m.group(1): int(m.group(2)) for m in (re.match(r"stub (\w+) (\d+)$", line) for line in lines) if m}
    not_yet = {m.group(1): int(m.group(2)) for m in (re.match(r"not yet: (\w+) \(slot (\d+),", line) for line in lines) if m}
    return {"counts": [int(x) for x in counts.groups()], "threads": threads, "globals": globals_,
            "stubbed": [int(x) for x in stubbed.groups()], "stubs": stubs, "not_yet": not_yet, "lines": lines}


def cinematic_state(output):
    """the run's "halo2 cinematics:" lines (cinematics_halo2_log_state)"""
    text = "\n".join(line.split("halo2 cinematics: ", 1)[1] for line in output.splitlines() if "halo2 cinematics: " in line)
    cutscene = re.search(r"^cutscene (\w+), letterbox (\w+) fade ([\d.]+),", text, re.M)
    fade = re.search(r"^fade (\w+) (-?\d+) ticks from -?\d+, color ([\d.]+) ([\d.]+) ([\d.]+)", text, re.M)
    camera = re.search(r"^camera (\S+), mode (\d+),", text, re.M)
    counts = re.search(r"^(\d+) begun, (\d+) ended, (\d+) titles \((\d+) dropped\), (\d+) fades, (\d+) camera changes", text, re.M)
    assert cutscene and fade and camera and counts, output[-3000:]
    return {"cutscene": (cutscene.group(1), cutscene.group(2), float(cutscene.group(3))),
            "fade": (fade.group(1), int(fade.group(2)), tuple(float(fade.group(i)) for i in (3, 4, 5))),
            "camera": camera.group(1), "counts": tuple(int(x) for x in counts.groups())}


def read_value(type_, text):
    if type_ == BOOLEAN:
        return text == "true"
    if type_ == REAL:
        return float(text)
    if type_ in (SHORT, LONG):
        return int(text)
    if type_ == STRING:
        return text[1:-1]
    return text


def needs(name):
    if not (engine.MAPS / f"{name}.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")


def check_against_map(name, run):
    scripts = Scripts(name)
    counts = run["counts"]
    assert counts[:3] == [len(scripts.scripts), len(scripts.globals), scripts.node_count]
    # a thread per startup, dormant and continuous script, in order; the
    # globals' thread was started and released first
    scheduled = [(s["name"], s["kind"]) for s in scripts.scripts if s["kind"] in SCRIPT_KINDS]
    assert [(n, t) for n, t, _ in run["threads"]] == scheduled
    assert counts[3] == len(scheduled) + 1
    # each global's first value (none of these maps' globals change in the
    # run: what would change them waits on the stubbed systems)
    want = first_values(scripts)
    assert len(run["globals"]) == len(scripts.globals)
    for index, value in want.items():
        global_ = scripts.globals[index]
        type_, text = run["globals"][global_["name"]]
        assert type_ == global_["type"]
        got = read_value(type_, text)
        if type_ == REAL:
            assert got == pytest.approx(value, rel=1e-5), global_["name"]
        else:
            assert got == value, global_["name"]
    # the stubs: counted, each one a function these scripts call
    calls, functions, slots_left, missing_casts = run["stubbed"]
    called = scripts.called_functions()
    assert missing_casts == 0
    assert functions == len(run["not_yet"]) == len(run["stubs"])
    assert calls == sum(run["stubs"].values())
    assert set(run["not_yet"]) == set(run["stubs"])
    assert all(slot in called for slot in run["not_yet"].values())
    assert 0 < slots_left < 911
    return scripts, want


def test_tutorial_scripts(tmp_path):
    needs("01a_tutorial")
    result = engine.run(tmp_path / "first", "01a_tutorial", TICKS)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-3000:]
    run = state(output)
    scripts, want = check_against_map("01a_tutorial", run)
    # every global's initializer is one this test reads: the delays are
    # multiples of "seconds" (30)
    assert len(want) == len(scripts.globals)
    assert want[scripts.globals.index(next(g for g in scripts.globals if g["name"] == "delay_prompt_final"))] == 1800
    threads = {n: (t, sleep) for n, t, sleep in run["threads"]}
    # mission_01a woke training_fade (dormant), which slept 30 + 150
    # thirtieths and ended; the other dormant scripts were never woken
    assert threads["training_fade"] == (1, -1)
    assert all(sleep == -2 for n, (t, sleep) in threads.items() if t == 1 and n != "training_fade")
    # the two startup scripts are still waiting: polling each tick (their
    # next test due at the next tick or later)
    assert threads["mission_01a"][1] >= TICKS and threads["icecream"][1] >= TICKS
    assert run["counts"][4] > TICKS and run["counts"][5] > 0
    # the player's functions and the cinematics' are bound (S9b): the
    # player's unit list, where the player looks, the camera's control, the
    # cutscene, the fades. Since the players slice, the campaign player
    # has a unit, so the tests that need one (the unit's facing, its look)
    # are reached; since the weapons slice (S5e) they read the unit's look
    # (K unit_is_facing_point, the look's pitch), and the unit's health
    # limits are bound
    for function in ("player_units", "can_see_object", "player_looking_up", "player_enable_look", "player_look_only",
                     "players_enable_control", "camera_set_control", "fade_to_color", "fade_from_color", "cutscene_end",
                     "cutscene_set_letterbox", "cutscene_snap_letterbox", "cutscene_show_title", "game_shared_campaign",
                     # the sounds' (S8b): played once, the classes' fades, the preloads
                     "sound_play_impulse", "sound_class_gain", "sound_preload", "sound_permutation_time",
                     # the units' (S5e)
                     "unit_health_limits"):
        assert function not in run["stubs"], function
    assert "waiting: 0 unit facing tests, 0 unit look pitches" in run["lines"]
    # the AI's (S11): ai_place, the unit lookups, the alliances
    for function in ("ai_spawn", "ai_get_object", "ai_get_unit", "ai_create_alliance", "ai_allow_vocalizations"):
        assert function not in run["stubs"], function
    # what's left waits on the rest of the AI, the HUD, the objects: the
    # 2,541 calls before S9b are 41
    for function in ("ai_replace_scripts",):
        assert run["stubs"].get(function, 0) > 0, function
    assert run["stubbed"][0] < 100
    # the tutorial's cinematic state, as its scripts leave it: mission_01a's
    # cinematic_fade_from_white_bars ends the cutscene, gives the camera
    # back and fades from white over 15 thirtieths; training_fade then takes
    # the bars off (their fade a second long, so gone)
    cinematics = cinematic_state(output)
    assert cinematics["cutscene"] == ("stopped", "off", 0.0)
    assert cinematics["fade"] == ("from", 15, (1.0, 1.0, 1.0))
    assert cinematics["camera"] == "players'"
    assert cinematics["counts"][:2] == (0, 1)
    # the same again
    again = engine.run(tmp_path / "second", "01a_tutorial", TICKS)
    assert state(again.stdout + again.stderr)["lines"] == run["lines"]


def test_introduction_scripts(tmp_path):
    needs("00a_introduction")
    result = engine.run(tmp_path, "00a_introduction", TICKS)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-3000:]
    run = state(output)
    scripts, _ = check_against_map("00a_introduction", run)
    # its one startup script plays the cinematic (its sounds stubbed: no
    # waits on them) and ends with game_finish
    startup = [s["name"] for s in scripts.scripts if s["kind"] == 0]
    assert len(startup) == 1
    assert dict((n, sleep) for n, _, sleep in run["threads"])[startup[0]] == -1
    assert run["stubs"].get("game_finish") == 1
    # the cinematic's state: the cutscene begun and still playing (the map
    # finishes before it would end), the camera the script's, the bars up
    for function in ("cutscene_begin", "camera_set_control", "camera_duration", "camera_view_angle", "fade_to_color",
                     "cutscene_show_title", "cutscene_allow_revert", "cutscene_block_revert", "cutscene_revert_check"):
        assert function not in run["stubs"], function
    cinematics = cinematic_state(output)
    assert cinematics["cutscene"][:2] == ("playing", "on")
    assert cinematics["camera"] == "scripted"
    assert cinematics["counts"][0] == 1 and cinematics["counts"][2] > 0


def test_lockout_has_no_scripts(tmp_path):
    needs("lockout")
    result = engine.run(tmp_path, "lockout", TICKS)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-3000:]
    run = state(output)
    # no scripts, no globals; the map start's globals thread alone, as on
    # the Xbox; nothing evaluated or stubbed
    assert run["counts"][:2] == [0, 0]
    assert run["counts"][3:] == [1, 0, 0, 0]
    assert run["threads"] == [] and run["globals"] == {}
    assert run["stubbed"][:2] == [0, 0] and run["stubbed"][3] == 0
    # no cutscene, no fade (a multiplayer map starts without one), the
    # players' cameras
    cinematics = cinematic_state(output)
    assert cinematics["cutscene"] == ("stopped", "off", 0.0)
    assert cinematics["fade"][1] == -1
    assert cinematics["camera"] == "players'"
    assert cinematics["counts"] == (0, 0, 0, 0, 0, 0)
