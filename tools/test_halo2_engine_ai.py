# SPDX-FileCopyrightText: 2027 The Chupathingy contributors
# SPDX-FileCopyrightText: 2027 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
"""Halo 2's AI in the headless run (source/ai/ai_*_halo2.c).

Kirk's Halo 2 decomp (kirklandsig/halo2-decompiled, commit 3768648,
K/src/ai) is the map: the scenario's squads are placed (K squad_spawn,
ai_place), each actor gets its unit as a biped, and each tick the actors
look and listen (K actor_perception: sight from the head marker through
the level's collision, the units' constant sounds and heard gunfire), pick
a target and run the behavior root (idle, combat, the ranged attack, hold position). The
squads' units take their characters' model variants (K
actor_choose_character_variant), else the model's default.

HALO_H2_ENGINE_AI_PLACE places squads by name ("name[:team],...", the team
an override to make an encounter where the map has none), and
HALO_H2_ENGINE_AI_TRACE writes a line per awake actor per tick: the
actor, its squad and team, its behavior stack, target, alertness, fire
state, position, weapon, rounds and vitality, its movement goal, claimed
firing position, route status and destination, the target's object kind,
the look direction and the facing; then each projectile in
flight and the shot and hit totals; ending with "end N lines hash X".
"ally=A-B" in the list makes the alliance a script's ai_allegiance would. The checks:

- 01a_tutorial's squads load and its startup script's ai_place spawns one;
- the trace is the same over two runs (fixed seed and input);
- on MCC's 01b_spacestation (with HALO_H2_MCC_MAPS) marines and Covenant
  on the atrium floor, armed from their characters, notice each other (the
  atrium's low walls block most sight lines: the elite on the front
  balcony sees the marines first), go to combat and fire S5e's weapons;
  the trace has the projectiles in flight and the shot and hit counts each
  tick, the same over two runs;
- without that elite the floor's actors still find each other as their
  gaze glances round (K actor_update_looking), but the unmanned turret on
  the floor is no one's enemy (K clump_score_prop_candidate: a vehicle
  without an actor is never a target); an idle gaze turns from the facing
  and a unit turns to its target;
- a ranged attack whose target isn't seen clearly gives way to hold
  position (K actor_behavior_combat_choose), which walks to a squad-area
  position; a target seen again starts a new ranged attack;
- in the ranged attack the actors choose firing positions from their
  squad's order areas (K actor_choose_firing_position), no two claim the
  same one, and an actor walks toward its position along its route (K
  actor_update_path_following, actor_update_movement), the same over two
  runs;
- no actor is traced with its unit's body at zero: a unit that dies is let
  go by its actor (K unit_on_death);
- with a Covenant squad out of range on the back balcony, an actor in the
  ranged attack walks in: its biped moves by its move animation's frame
  movement (K character_physics_initialize_movement_input), the same over
  two runs.

Needs HALO_H2_XBOX_MAPS (or ~/halo-maps/maps_halo2_xbox) and a built
binary; skips without them.
"""

import math
import os
import re
from pathlib import Path

import pytest

import test_halo2_engine_main as engine

STATE = re.compile(r"halo2 ai: active, enabled, (\d+) squads, (\d+) actors \((\d+) awake\), (\d+) props")
COUNTS = re.compile(r"halo2 ai: (\d+) squads spawned, (\d+) actors created \((\d+) failed\), (\d+) weapons given, "
                    r"(\d+) sight checks \((\d+) traces\), (\d+) noticed, (\d+) decisions, (\d+) behavior changes, "
                    r"(\d+) shots")
TRACE_LOG = re.compile(r"halo2 ai: trace (\d+) lines, hash ([0-9a-f]{8})")
LINE = re.compile(r"(\d+) actor (\d+) squad (\d+) team (-?\d+) behavior (-?\d+)/(-?\d+)/(-?\d+) target (-?\d+) (-?\d+) "
                  r"alert (\d+) fire (\d+) at (\S+) (\S+) (\S+) weapon (-?\d+) rounds (-?\d+) (-?\d+) "
                  r"vitality (\S+) (\S+) goal (\d+) claim (-?\d+) (-?\d+) route (\d+) to (\S+) (\S+) (\S+) "
                  r"kind (-?\d+) look (\S+) (\S+) (\S+) facing (\S+) (\S+) threat (-?\d+) search (-?\d+) (-?\d+) "
                  r"level3 (-?\d+)")
PROJECTILE = re.compile(r"(\d+) projectile (\d+) at (\S+) (\S+) (\S+) velocity (\S+) (\S+) (\S+)")
SHOTS = re.compile(r"(\d+) projectiles shots (\d+) hits (\d+) (\d+)")
END = re.compile(r"end (\d+) lines hash ([0-9a-f]{8})")
# K ai_behavior ids: _behavior_top, combat, ranged_attack, default, hold_position
TOP, COMBAT, RANGED, DEFAULT, HOLD = 1, 0xE, 0xF, 0x68, 0x5
# K _behavior_cover_group, _take_cover and _at_rest
COVER_GROUP, TAKE_COVER, AT_REST = 0x2A, 0x2B, 0x2
# K k_actor_combat_alertness
COMBAT_ALERT = 7
# K _behavior_target_search and _track_target, the remembered prop state
# (props.h), K e_prop_threat_level, K _goal_point and _goal_prop
TARGET_SEARCH, TRACK_TARGET, REMEMBERED = 0x22, 0x24, 3
THREAT_SEARCH_COMPLETE, THREAT_RECENTLY_SEEN, THREAT_PERCEIVED = 2, 5, 6
POINT_GOAL, PROP_GOAL = 2, 7
MCC = os.environ.get("HALO_H2_MCC_MAPS")
SPACESTATION = "d:\\maps_halo2_mcc\\01b_spacestation.map"
# the player's team and the humans allied (the level's scripts do it after
# the opening cutscene), then marines and Covenant on the atrium's floor,
# and the elite on the front balcony
FIGHT = "ally=1-2,atr2_hum_floor_mar,atr2_cov_floor_elt,atr2_cov_floor_grt,atr2_cov_fbalcony_elt"
# the floor alone: the walls hide them from each other
FLOOR = "ally=1-2,atr2_hum_floor_mar,atr2_cov_floor_elt,atr2_cov_floor_grt"
REPLANS = re.compile(r"halo2 ai: (\d+) incomplete routes, (\d+) replanned \((\d+) reached their last step first\), (\d+) failed; "
                     r"replanned ways: (\d+) arrived, (\d+) new goals, (\d+) actors gone; before a replan: (\d+) new goals, "
                     r"(\d+) actors gone; (\d+) open")
COVER = re.compile(r"halo2 ai: (\d+) cover edge checks, (\d+) cover edges; cover triggers: (\d+) pressure, (\d+) outmatched, "
                   r"(\d+) unreachable, (\d+) proximity; (\d+) cover groups, (\d+) takes of cover, (\d+) cover searches, "
                   r"(\d+) cover positions, (\d+) reached, (\d+) left, (\d+) exposed, (\d+) moves refused")
POSITIONS = re.compile(r"halo2 ai: (\d+) firing-position searches, (\d+) claims, (\d+) paths planned \((\d+) failed\)")
PATHS = re.compile(r"halo2 ai: (\d+) sectors, (\d+) path bindings, (\d+) path searches \((\d+) found, (\d+) nodes\), "
                   r"(\d+) routes \((\d+) steps, (\d+) incomplete\)")
# K object kinds (object_kinds.h)
KIND_BIPED, KIND_VEHICLE = 0, 1
# K _goal_firing_position, k_route_following, the atrium's zone
FIRING_POSITION_GOAL, FOLLOWING, ATRIUM_ZONE = 4, 1, 1

def run(tmp_path, name, ticks, extra=None, mcc=False):
    if not (engine.MAPS / "01a_tutorial.map").exists() or not engine.binary().exists():
        pytest.skip("needs the Xbox maps and a built binary")
    if mcc:
        if not MCC or not (Path(MCC) / "01b_spacestation.map").exists():
            pytest.skip("HALO_H2_MCC_MAPS is not set (MCC's Halo 2 maps folder)")
        link = tmp_path / "data" / "maps_halo2_mcc"
        link.parent.mkdir(parents=True, exist_ok=True)
        if not link.exists():
            link.symlink_to(Path(MCC), target_is_directory=True)
    trace = tmp_path / "trace.txt"
    env = {"HALO_H2_ENGINE_AI_TRACE": str(trace)}
    env.update(extra or {})
    result = engine.run(tmp_path, name, ticks, env)
    output = result.stdout + result.stderr
    assert result.returncode == 0, output[-2000:]
    lines = trace.read_text().splitlines() if trace.exists() else []
    return output, lines


def check_trace(output, lines, ticks):
    count, digest = TRACE_LOG.search(output).groups()
    assert lines, "no trace file"
    end = END.fullmatch(lines[-1])
    assert end and end.groups() == (count, digest)
    assert len(lines) - 1 == int(count)
    rows, projectiles, shots = [], [], []
    for line in lines[:-1]:
        match = LINE.fullmatch(line) or PROJECTILE.fullmatch(line) or SHOTS.fullmatch(line)
        assert match, line
        (rows if match.re is LINE else projectiles if match.re is PROJECTILE else shots).append(match.groups())
    # the ticks in order, each under the run's count, every position real
    times = [int(row[0]) for row in rows]
    assert times == sorted(times) and times[-1] < ticks
    assert all(abs(float(value)) < 5000.0 for row in rows for value in row[11:14])
    # the behavior root is always the top
    assert all(int(row[4]) == TOP for row in rows)
    # a shots line closes each tick with awake actors
    assert len(shots) == len(set(times))
    return rows, projectiles, shots


def test_tutorial_squads(tmp_path):
    output, lines = run(tmp_path / "a", "01a_tutorial", 300)
    squads, actors, awake, _ = map(int, STATE.search(output).groups())
    spawned, created, failed = map(int, COUNTS.search(output).groups()[:3])
    # 01a's six squads; its startup script places one marine (ai_place)
    assert squads == 6
    assert (spawned, created, failed) == (1, 1, 0) and actors == awake == 1
    assert "stub ai_spawn " not in output and "stub ai_get_unit" not in output
    rows, projectiles, _ = check_trace(output, lines, 300)
    assert not projectiles
    # a friendly alone: idle, not alert, no target
    assert {(int(row[5]), int(row[6]), int(row[7])) for row in rows} == {(DEFAULT, 2, -1)}
    again, lines_again = run(tmp_path / "b", "01a_tutorial", 300)
    assert lines_again == lines


def test_tutorial_placed_encounter_is_stable(tmp_path):
    # two squads set against each other (atr1_mar as the Covenant's team)
    extra = {"HALO_H2_ENGINE_AI_PLACE": "atr1_mar:3,mid_mar"}
    output, lines = run(tmp_path / "a", "01a_tutorial", 600, extra)
    assert "halo2 ai: placed 2 squads from HALO_H2_ENGINE_AI_PLACE" in output
    counts = list(map(int, COUNTS.search(output).groups()))
    # the two squads and the script's marine; sight traced through the level
    assert counts[0] == 3 and counts[1] >= 3 and counts[2] == 0
    assert counts[5] > 0
    rows, _, _ = check_trace(output, lines, 600)
    assert {int(row[3]) for row in rows} == {2, 3}
    _, lines_again = run(tmp_path / "b", "01a_tutorial", 600, extra)
    assert lines_again == lines


def test_spacestation_fight(tmp_path):
    # 900 ticks (the length is ours): since the shots meet the objects'
    # collision models (K projectile_path_has_collision @retail 0xfc030), a
    # crate or a wall the marines hide behind stops the Covenant's fire, so
    # they take cover later and stay longer; they come out by tick 750
    output, lines = run(tmp_path / "a", SPACESTATION, 900, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    squads = int(STATE.search(output).group(1))
    counts = list(map(int, COUNTS.search(output).groups()))
    assert squads == 117
    assert "halo2 ai: alliances: 1-2" in output
    # four squads, each actor armed from its character (K
    # actor_initialize_unit_loadout); they see each other and shoot
    assert counts[0] == 4 and counts[2] == 0 and counts[3] == counts[1]
    assert counts[6] > 0 and counts[9] > 0
    rows, projectiles, shots = check_trace(output, lines, 900)
    assert all(int(row[14]) != -1 for row in rows)
    # a unit whose body reaches zero dies, and its actor lets go of it (K
    # unit_on_death @retail 0xcaa60: actor_remove_and_adjust_drops): no
    # actor acts through a dead body
    assert all(float(row[17]) > 0.0 for row in rows)
    # combat's children (K actor_behavior_choose_prioritized @retail
    # 0x1a79e0 over g_actor_behavior_combat_child_table): a ranged attack
    # whose target isn't seen clearly ends (K
    # actor_behavior_ranged_attack_evaluate @retail 0x1af0a0) and hold
    # position takes over, walking to a squad-area position (K
    # actor_behavior_hold_position_move @retail 0x1b1f70); a target seen
    # again (high priority, K actor_behavior_ranged_attack_priority @retail
    # 0x1aef40) interrupts hold position with a new ranged attack. A target
    # lost from sight is remembered in the actor's tracking view (K
    # actor_remember_prop @retail 0x25c860) at its last known position, and
    # the target search (K @retail 0x1b5a20) sends its tracker there (K
    # actor_behavior_track_target_move @retail 0x1b2770). Pressure sends
    # actors into cover (K actor_behavior_cover_pressure_trigger @retail
    # 0x1b7210, the cover group @retail 0x1b7650, taking cover @retail
    # 0x1ac430 and 0x1acda0, out when the time is over and the shields are
    # back, @retail 0x1acfd0), so the old check that both teams were in a
    # ranged attack at the last tick, from before the cover, is now: both
    # teams still engaged at the last tick (combat or the cover group, at
    # combat alert, with a target), and each team in a ranged attack or
    # entering cover in the last 300 ticks (the window is ours)
    final_tick = int(rows[-1][0])
    last = [row for row in rows if int(row[0]) == final_tick]
    engaged = [row for row in last if int(row[5]) in (COMBAT, COVER_GROUP)]
    assert engaged and all(int(row[9]) == COMBAT_ALERT and int(row[7]) != -1 for row in engaged)
    assert {int(row[3]) for row in engaged} == {2, 3}
    late = {}
    previous = {}
    for row in rows:
        actor_key = int(row[1])
        if int(row[5]) == COMBAT and int(row[6]) == RANGED:
            late[int(row[3])] = int(row[0])
        elif int(row[5]) == COVER_GROUP and previous.get(actor_key) != COVER_GROUP:
            late[int(row[3])] = max(late.get(int(row[3]), -1), int(row[0]))
        previous[actor_key] = int(row[5])
    print(f"fight: last ranged attack or entry into cover by team {late}, engaged at tick {final_tick}: "
          f"{sorted((int(row[1]), int(row[5]), int(row[6])) for row in engaged)}")
    assert set(late) == {2, 3} and all(tick >= final_tick - 300 for tick in late.values())
    fighting = [row for row in last if int(row[5]) == COMBAT and int(row[6]) == RANGED]
    # the marines took cover and came out again
    marines_covered = {int(row[1]) for row in rows if int(row[3]) == 2 and int(row[5]) == COVER_GROUP and
                       int(row[6]) == TAKE_COVER}
    assert marines_covered and any(int(row[1]) in marines_covered and int(row[5]) == COMBAT and
                                   int(row[0]) > min(int(r[0]) for r in rows if int(r[1]) == int(row[1]) and
                                                     int(r[5]) == COVER_GROUP) for row in rows)
    groups, reached = (lambda c: (int(c[6]), int(c[10])))(COVER.search(output).groups())
    assert groups > 0 and reached > 0
    # a perceived target's threat is rated from its range and facing (K
    # prop_update_threat_level @retail 0x267180: perceived and above), a
    # remembered one's below (remembered, position checked, search over)
    assert all(int(row[32]) >= THREAT_PERCEIVED for row in fighting)
    searching = [row for row in rows if int(row[5]) == COMBAT and int(row[6]) == TARGET_SEARCH]
    assert searching and all(int(row[8]) >= REMEMBERED for row in searching)
    assert all(THREAT_SEARCH_COMPLETE <= int(row[32]) <= THREAT_RECENTLY_SEEN for row in searching)
    tracking = [row for row in searching if int(row[35]) == TRACK_TARGET and int(row[33]) == 0]
    assert tracking and {int(row[19]) for row in tracking} & {POINT_GOAL, PROP_GOAL}
    holding = [row for row in rows if int(row[5]) == COMBAT and int(row[6]) == HOLD]
    assert holding and any(row[20] != "-1" for row in holding)
    behaviors = {}
    interrupted = set()
    for row in rows:
        if behaviors.get(row[1]) == HOLD and int(row[6]) == RANGED:
            interrupted.add(int(row[3]))
        behaviors[row[1]] = int(row[6])
    assert interrupted == {2, 3}
    # projectiles from S5e's weapons fly and hit (K weapons don't spend an
    # actor's rounds: the magazines stay full)
    assert projectiles and int(shots[-1][1]) > 0
    assert int(shots[-1][2]) + int(shots[-1][3]) > 0
    _, lines_again = run(tmp_path / "b", SPACESTATION, 900, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    assert lines_again == lines


def test_spacestation_empty_turret_is_no_target(tmp_path):
    output, lines = run(tmp_path, SPACESTATION, 300, {"HALO_H2_ENGINE_AI_PLACE": FLOOR}, mcc=True)
    counts = list(map(int, COUNTS.search(output).groups()))
    assert counts[0] == 3 and counts[1] > 0
    rows, _, _ = check_trace(output, lines, 300)
    # the unmanned turret on the floor is never a target (K
    # clump_score_prop_candidate: a vehicle without an actor is no enemy);
    # the floor's actors glance round (K actor_update_looking) and find
    # each other's units over the low walls instead
    assert all(int(row[26]) != KIND_VEHICLE for row in rows if int(row[7]) != -1)
    assert counts[6] > 0 and {int(row[26]) for row in rows if int(row[7]) != -1} == {KIND_BIPED}


def test_spacestation_gaze(tmp_path):
    # K actor_update_looking (actor_aim_and_gaze.cpp @retail 0x298370):
    # with nothing to aim at, an actor's aim and gaze idle (K
    # actor_update_idle_direction @retail 0x2980d0, actor_choose_idle_direction
    # @retail 0x297660) along clear rays, each held for the character's
    # idle times, so an idle actor's look turns from its facing; once it
    # has a target its aim and gaze follow the target and the unit turns
    # to face it, far from where it started
    runs = [run(tmp_path / name, SPACESTATION, 300, {"HALO_H2_ENGINE_AI_PLACE": FLOOR}, mcc=True) for name in "ab"]
    assert runs[0][1] == runs[1][1]
    output, lines = runs[0]
    rows, _, _ = check_trace(output, lines, 300)
    tracks = {}
    for row in rows:
        tracks.setdefault(int(row[1]), []).append(row)
    def look(row):
        return float(row[27]), float(row[28])
    def facing(row):
        return float(row[30]), float(row[31])
    def angle(a, b):
        la, lb = math.hypot(*a), math.hypot(*b)
        if la == 0.0 or lb == 0.0:
            return 0.0
        return math.degrees(math.acos(max(-1.0, min(1.0, (a[0] * b[0] + a[1] * b[1]) / (la * lb)))))
    glanced, turned = [], []
    for actor, track in tracks.items():
        idle = [row for row in track if int(row[7]) == -1]
        # an idle gaze takes more than one direction, and leaves the facing
        if len({(round(look(row)[0], 2), round(look(row)[1], 2)) for row in idle}) > 2 and \
                max(angle(look(row), facing(row)) for row in idle) > 2.0:
            glanced.append(actor)
        start = facing(track[0])
        if any(int(row[7]) != -1 for row in track) and max(angle(start, facing(row)) for row in track) > 60.0:
            turned.append(actor)
    assert glanced, {actor: len(track) for actor, track in tracks.items()}
    assert turned


def test_spacestation_firing_positions(tmp_path):
    runs = [run(tmp_path / name, SPACESTATION, 600, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True) for name in "ab"]
    assert runs[0][1] == runs[1][1]
    output, lines = runs[0]
    searches, claims, planned, failed = map(int, POSITIONS.search(output).groups())
    assert searches > 0 and claims > 0 and planned > 0
    rows, _, _ = check_trace(output, lines, 600)
    by_tick = {}
    for row in rows:
        by_tick.setdefault(int(row[0]), []).append(row)
    claimed = set()
    for tick_rows in by_tick.values():
        held = [(int(row[20]), int(row[21])) for row in tick_rows if int(row[21]) != -1]
        # a position has one owner (K's firing-position owners table)
        assert len(held) == len(set(held))
        claimed.update(held)
    # the squads' order areas are in the atrium's zone
    assert claimed and all(zone == ATRIUM_ZONE for zone, _ in claimed)
    # an actor following its route to a firing position closes on it, a
    # walk's step a tick
    tracks = {}
    for row in rows:
        tracks.setdefault(int(row[1]), []).append(row)
    walked = []
    for actor, track in tracks.items():
        following = [row for row in track if int(row[19]) == FIRING_POSITION_GOAL and int(row[22]) == FOLLOWING]
        if len(following) < 2:
            continue
        steps = [((float(b[11]) - float(a[11])) ** 2 + (float(b[12]) - float(a[12])) ** 2) ** 0.5
                 for a, b in zip(track, track[1:])]
        assert max(steps) < 0.5
        first, last = following[0], following[-1]
        def gap(row):
            return ((float(row[23]) - float(row[11])) ** 2 + (float(row[24]) - float(row[12])) ** 2) ** 0.5
        moved = ((float(last[11]) - float(first[11])) ** 2 + (float(last[12]) - float(first[12])) ** 2) ** 0.5
        if moved > 1.0 and gap(last) < gap(first):
            walked.append(actor)
    assert walked, {actor: len(track) for actor, track in tracks.items()}


def test_spacestation_paths(tmp_path):
    """01b FIGHT's routes. A route longer than the actor's steps or 20 units
    is cut there and marked incomplete (K path_smooth_steps @retail
    0x2c2060); the actor plans it again on the way, before its last step
    (K actor_path_advance @retail 0x1f3100 sets the incomplete route status
    only when the last step comes first). This replaces the old check that
    no route was incomplete, which predates the tracking views: it held only
    while no actor walked to a remembered target's last known position
    across the atrium."""
    # the firing positions are ranked by the length of the way there: one
    # search over the level's sectors from the actor (K
    # firing_position_select_best_candidate, path_estimate_distance), which
    # the route to the winner reuses (K actor_plan_path,
    # path_finalize_actor_route)
    output, _ = run(tmp_path, SPACESTATION, 600, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    searches, claims, planned, failed = map(int, POSITIONS.search(output).groups())
    sectors, bindings, runs, found, nodes, routes, steps, incomplete = map(int, PATHS.search(output).groups())
    # 01b's structure has its sectors, and the three lift and door parts
    # with sectors of their own are bound to their nodes (K
    # path_bind_objects_to_bsp, path_rebuild_node_bindings)
    assert sectors > 10000 and bindings == 16
    # one search per selection, which the route reuses; a route being
    # followed is planned again with a search of its own when the actor's
    # path turn comes (K actor_update_path_following @retail 0x1f3190:
    # actor_plan_path(actor_index, 0))
    assert searches <= runs <= searches + planned and found == runs and nodes > 8 * runs
    # every route found, the way round corners in more than one step
    assert planned > 0 and failed == 0 and routes == planned
    assert steps > routes
    (incomplete_again, replanned, last_step_first, replan_failed, arrived, new_goals, gone, pending_new_goals,
     pending_gone, still_open) = map(int, REPLANS.search(output).groups())
    print(f"routes: {incomplete} incomplete, {replanned} replanned, {replan_failed} failed; replanned ways "
          f"{arrived} arrived, {new_goals} new goals, {gone} actors gone; before a replan {pending_new_goals} "
          f"new goals, {pending_gone} actors gone; {still_open} still going at the last tick")
    assert incomplete_again == incomplete and replanned > 0
    # every incomplete route is planned again before the actor reaches its
    # last step, and none fails
    assert last_step_first == 0 and replan_failed == 0
    # each way of a living actor ends in arrival or a new goal (K
    # actor_set_goal's reset): one incomplete route starts each way, each
    # replan continues one; at the last tick at most one way per actor is
    # still being walked. An actor that dies on the way takes its route with
    # it (K actor_release_and_unlink @retail 0x1e1a00 frees the actor and
    # its path state), so a way can also end with its actor gone
    ways = arrived + new_goals + gone + pending_new_goals + pending_gone + still_open
    assert ways > 0 and still_open <= 6
    assert arrived + new_goals + pending_new_goals == ways - still_open - gone - pending_gone


def test_spacestation_cover(tmp_path):
    """01b FIGHT's cover. Pressure, the target's threat felt through the
    globals' AI settings and smoothed (K actor_update_threat_and_friendly_fire
    @retail 0x267c50), rolls the combat trigger (K
    actor_behavior_cover_pressure_trigger @retail 0x1b7210); the cover group
    takes combat's place (K actor_behavior_cover_group_start @retail
    0x1b7650) and takes cover (K actor_behavior_cover_start @retail 0x1ac430)
    at a position from the cover search (K actor_find_and_enter_cover
    @retail 0x1acb50), crouched there (K actor_behavior_cover_face_and_take
    @retail 0x1ad130) until the time is out and the shields are back (K
    actor_behavior_cover_tick @retail 0x1acfd0); with no child left the
    group rests and ends (K actor_behavior_cover_group_choose @retail
    0x1b76d0, _evaluate @retail 0x1b75b0) and combat comes back."""
    # 900 ticks (the length is ours): since the shots meet the objects'
    # collision models (K projectile_path_has_collision @retail 0xfc030), a
    # crate or a wall the marines hide behind stops the Covenant's fire, so
    # they take cover later and stay longer; they come out by tick 750
    output, lines = run(tmp_path / "a", SPACESTATION, 900, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    _, lines_again = run(tmp_path / "b", SPACESTATION, 900, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    assert lines_again == lines
    (checks, edges, pressure, outmatched, unreachable, proximity, groups, takes, searches, positions, reached, left,
     exposed, refused) = map(int, COVER.search(output).groups())
    print(f"cover: {checks} edge checks, {edges} edges, {pressure} pressure triggers, {groups} groups, {searches} "
          f"searches, {positions} positions, {reached} reached, {left} left, {exposed} exposed")
    # the firing positions marked for cover are traced toward the target (K
    # firing_position_score_cover_edges @retail 0x25e430)
    assert checks > 0 and edges <= checks
    # each group comes from a trigger and takes cover once; every search
    # claims a position; cover is reached, and left or exposed
    assert groups == pressure + outmatched + unreachable + proximity and pressure > 0
    assert takes == groups and searches >= takes and positions == searches and refused == 0
    assert 0 < reached <= searches and left > 0 and exposed >= 0
    rows, _, _ = check_trace(output, lines, 900)
    covering = [row for row in rows if int(row[5]) == COVER_GROUP and int(row[6]) == TAKE_COVER]
    resting = [row for row in rows if int(row[5]) == COVER_GROUP and int(row[6]) == AT_REST]
    assert covering and resting
    # a target in cover, and combat again after the group (the cooldown's
    # timer is then set, K actor_behavior_cover_stop @retail 0x1ad400)
    assert all(int(row[7]) != -1 and int(row[9]) == COMBAT_ALERT for row in covering)
    after = {int(row[1]) for row in rows if int(row[5]) == COMBAT and
             any(int(r[1]) == int(row[1]) and int(r[0]) < int(row[0]) for r in resting)}
    assert after


CLUMPS = re.compile(r"halo2 ai: clumps: (\d+) created, (\d+) released, (\d+) regroups, (\d+) updates, (\d+) merges, "
                    r"(\d+) props shared, (\d+) released, (\d+) references, (\d+) first sightings; states entered: "
                    r"(\d+) idle, (\d+) postcombat, (\d+) alert, (\d+) combat; (\d+) tracking selections")
CLUMP = re.compile(r"halo2 ai: clump (\d+) team (-?\d+) members (\d+) state (\d+) active (\d+) props: (\d+) enemies, "
                   r"(\d+) allies, (\d+) projectiles, (\d+) vehicles, (\d+) enemy bodies, (\d+) ally bodies; "
                   r"(\d+) references")
# K e_clump_phase
CLUMP_COMBAT = 3


def test_spacestation_clumps(tmp_path):
    """01b FIGHT's clumps (K ai_clumps.cpp). The actors of each team form a
    clump when their squads spawn and once a second after (K
    clump_regroup_all @retail 0x268840, clump_assign_awake_actors @retail
    0x2689d0: a nonempty clump fits within 6 units of its center); on the
    tenth-second slices a clump lists the objects near it in the clusters
    its members see, by priority (K clump_update_prop_list @retail
    0x269870), and shares each prop with its members (K
    clump_share_object_with_members @retail 0x26a960); its state follows its
    members' threat levels (K clump_evaluate_alertness @retail 0x26b290)."""
    output, lines = run(tmp_path / "a", SPACESTATION, 600, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    _, lines_again = run(tmp_path / "b", SPACESTATION, 600, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    assert lines_again == lines
    (created, released, regroups, updates, merges, shared, props_released, references, sightings, idle, postcombat,
     alert, combat, selections) = map(int, CLUMPS.search(output).groups())
    clumps = [tuple(map(int, match.groups())) for match in CLUMP.finditer(output)]
    print(f"clumps: {created} created, {released} released, {regroups} regroups, {updates} updates, {shared} shared; "
          f"live {clumps}")
    # a regroup at each spawn and each second; a slice's update for a clump
    # on the tenth-second ticks between
    assert regroups >= 20 and updates > 0
    assert created - released == len(clumps) and shared > 0 and references >= shared
    # the tracked props are picked on the actors' tracking turns (K
    # actor_select_tracked_props @retail 0x263210, on K
    # actor_schedule_periodic_updates's turn, one actor a tick)
    assert 0 < selections <= 600
    rows, _, _ = check_trace(output, lines, 600)
    final_tick = max(int(row[0]) for row in rows)
    living = {}
    for row in rows:
        if int(row[0]) == final_tick:
            living[int(row[3])] = living.get(int(row[3]), 0) + 1
    # one clump per team, holding its living actors, each with the other
    # side's units among its props
    assert {clump[1]: clump[2] for clump in clumps} == living
    assert all(clump[5] > 0 for clump in clumps)
    # both clumps went to combat (a member's threat recently seen or more)
    # and are in it at the end
    assert combat >= 2 and all(clump[3] == CLUMP_COMBAT for clump in clumps)
    # the marine who died is a body to the Covenant's clump
    if len(living) == 2 and living[2] < 2:
        covenant = next(clump for clump in clumps if clump[1] == 3)
        assert covenant[9] >= 1


def test_tutorial_paths(tmp_path):
    # the Xbox map's pathfinding reads the same way (sbsp +0xC4)
    output, _ = run(tmp_path, "01a_tutorial", 30)
    sectors, bindings = map(int, PATHS.search(output).groups()[:2])
    assert sectors > 10000 and bindings == 16


BIPED = re.compile(r"end: player [0-9a-f]{8}'s biped: at (\S+) (\S+) (\S+),")


def test_spacestation_bipeds_have_bodies(tmp_path):
    # MCC's biped pills are 0x70 (the Xbox's 0x50): read at MCC's offsets,
    # every living biped gets its character body, and the player walks
    output, _ = run(tmp_path, SPACESTATION, 300, {"HALO_H2_ENGINE_INPUT": "300 0 0 1 0"}, mcc=True)
    start = BIPED.search(output)
    assert start
    x, y, _ = map(float, start.groups())
    # the player's start on 01b is 60.49 -9.18; forward for ten seconds
    assert ((x - 60.49) ** 2 + (y + 9.18) ** 2) ** 0.5 > 5.0


AI_GRENADES = re.compile(r"halo2 ai: grenades: (\d+) given, (\d+) trigger draws, (\d+) plans \((\d+) friends near, (\d+) no arc, "
                         r"(\d+) blocked; (\d+) traces, (\d+) friendly-fire blocks\), (\d+) planned, (\d+) requested, "
                         r"(\d+) released")
UNIT_GRENADES = re.compile(r"halo2 grenades: (\d+) requests, (\d+) started, (\d+) created, (\d+) thrown, refused (\d+) empty "
                           r"(\d+) animation; projectiles: \d+ bounces, \d+ fuses, \d+ detonations \((\d+) effects\), (\d+) blasts")


def test_spacestation_grenades(tmp_path):
    """The AI throws grenades (K actor_grenade_preparation.cpp): combat's infantry grenade
    trigger (@retail 0x1ae680) rolls its chance per tick after the cooldown and plans a throw (K
    actor_plan_grenade_throw @retail 0x255b10: a throw animation, a target in range, no friend
    near the point, a clear arc from the head, K ai_projectile_path_is_clear @retail 0x1c9290);
    the weapon fire's grenade attempt asks the unit for it (K actor_request_grenade_throw), and
    the unit's release asks the actor for the launch (K actor_get_grenade_launch_velocity
    @retail 0x1ff360). The floor's squads give no grenade type (K actor_initialize_unit_loadout:
    no grenades), so the run names frags for them (HALO_H2_ENGINE_AI_GRENADE_TYPE, a test aid);
    without it nobody has any. The same over two runs."""
    output, _ = run(tmp_path / "none", SPACESTATION, 300, {"HALO_H2_ENGINE_AI_PLACE": FIGHT}, mcc=True)
    assert AI_GRENADES.search(output).group(1) == "0"
    assert UNIT_GRENADES.search(output).group(1) == "0"
    runs = []
    for name in "ab":
        output, lines = run(tmp_path / name, SPACESTATION, 900,
                            {"HALO_H2_ENGINE_AI_PLACE": FIGHT, "HALO_H2_ENGINE_AI_GRENADE_TYPE": "0"}, mcc=True)
        runs.append((AI_GRENADES.search(output).groups(), UNIT_GRENADES.search(output).groups(), lines))
    assert runs[0] == runs[1]
    ai, unit, lines = runs[0]
    given, draws, plans, friends, no_arc, blocked, traces, friendly, planned, requested, released = map(int, ai)
    requests, started, created, thrown, empty, animation, effects, blasts = map(int, unit)
    # each actor gets its character's count of frags (K: minimum to maximum)
    assert given > 0
    assert draws > 0 and plans > 0 and traces > 0 and planned > 0
    # every plan that doesn't fail on a friend, the arc or the path is saved
    assert plans >= friends + no_arc + blocked + planned
    # the units take every request the actors make and throw each
    assert requested > 0 and requests == started == created == thrown == requested
    assert released > 0 and released <= thrown
    assert effects >= thrown and blasts >= thrown
