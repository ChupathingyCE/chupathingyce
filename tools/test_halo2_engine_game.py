"""Halo 2's multiplayer game engine (source/game/game_engine_halo2.c): the
match state, Slayer's scoring, the respawns and the game's end, as Kirk's
decomp runs them (kirklandsig/halo2-decompiled, commit 3768648,
K/src/game_rules).

Each test plays Lockout on two lab machines (test_halo2_net.lab_run: each
in its own folder, machine 1 hosting and machine 2 joining it on ports of
127.0.0.1 alone). The host's leader sets the lab's variant
(main_halo2_lab_variant: Slayer's defaults with HALO_H2_ENGINE_SCORE_LIMIT
and the others over them) before the countdown, so both machines play the
session's variant. The scripted input's "enemy" (a lab aid in
players_halo2.c) aims local player 0 at the nearest other living player on
another team: the host's player fires the starting weapon at the joiner's
player, who walks at the host's. The kill goes through the real damage
path (damage_halo2.c's aftermath, K game_engine_score_unit_death) and the
score, the respawn and the game's end are the engine's. Both machines run
the host's ticks, so every line the engine logs (the scores with their
tick, the spawns and their starting locations, the game's end) must be the
same on both. Needs the build and the Xbox maps; skips without them."""
import re
import sys
import time
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_engine_main as engine  # noqa: E402
import test_halo2_net as net  # noqa: E402

# the host's player waits while the joiner's walks over, then fires until the magazine is empty
HOST_INPUT = "150 enemy 0 0 0 0;800 enemy 0 0 0x10000 1"
PEER_INPUT = "1100 enemy 1 0 0 0"
ENGINE_LINE = re.compile(r"halo2 game engine: (tick \d+, .*|the game is over .*|end: .*)")
SCORES = re.compile(r"halo2 game engine: tick (\d+), game time (\d+), round state (\d), scores \(player:score/kills/deaths/suicides\)(.*)")
SPAWN = re.compile(r"halo2 game engine: tick (\d+), game time (\d+), player (\d+) spawned at start (\d+): (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)")
OVER = re.compile(r"halo2 game engine: the game is over at tick (\d+), game time (\d+)")


def play(tmp_path, ticks, variant, host_extra=None, peer_extra=None):
    """the two machines' logs after a game of ticks ticks at most"""
    if not engine.binary().is_file():
        pytest.skip("no build")
    if not (engine.MAPS / "lockout.map").is_file():
        pytest.skip("no Halo 2 Xbox maps")
    base = net.lab_base()
    # the game's id seeds the spawns (K player_choose_spawn_location): the
    # host's lab leader fixes it (HALO_H2_NET_LAB_GAME_ID, a lab aid) so the
    # players meet the same way on every run; a test can name its own
    host_env = dict(variant, HALO_H2_ENGINE_INPUT=HOST_INPUT, HALO_H2_NET_LAB_GAME_ID=variant.get("HALO_H2_NET_LAB_GAME_ID", "0"))
    host_env.update(host_extra or {})
    peer_env = dict(variant, HALO_H2_ENGINE_INPUT=PEER_INPUT)
    peer_env.update(peer_extra or {})
    host, host_log = net.lab_run(tmp_path / "host", 1, base, "host", ticks, extra=host_env)
    peer = None
    try:
        time.sleep(1.0)
        peer, peer_log = net.lab_run(tmp_path / "peer", 2, base, "join:192.0.2.1", ticks, extra=peer_env)
        for process in (peer, host):
            process.wait(timeout=ticks / 30 + 120)
    finally:
        for process in (host, peer):
            if process and process.poll() is None:
                process.kill()
                process.wait()
    host_text, peer_text = host_log.read_text(errors="replace"), peer_log.read_text(errors="replace")
    report = "--- host\n%s\n--- peer\n%s" % (host_text[-3000:], peer_text[-3000:])
    assert host.returncode == 0 and peer.returncode == 0, report
    assert "OUT OF SYNC" not in peer_text, report
    # every line of the engine's the same on both machines (the peer's leave at its end aside)
    host_lines = [m.group(1) for m in ENGINE_LINE.finditer(host_text)]
    peer_lines = [m.group(1) for m in ENGINE_LINE.finditer(peer_text)]
    assert host_lines and host_lines == peer_lines, report
    return host_text, report


def scores(text):
    """each score line: (tick, round state, {player: (score, kills, deaths, suicides)})"""
    lines = []
    for match in SCORES.finditer(text):
        players = {int(p): tuple(map(int, rest.split("/"))) for p, rest in re.findall(r" (\d+):([\d/-]+)", match.group(4).split(",")[0])}
        lines.append((int(match.group(1)), int(match.group(3)), players))
    return lines


def test_slayer_kill_to_the_score_limit(tmp_path):
    """Slayer to one: the host's player kills the joiner's, scores its point on
    both machines at the same tick, the round ends there (K
    game_engine_add_player_score's win at the score to win) and the game is
    over once the finish countdown's seven seconds run out (K
    game_finish_countdown_start: 7 s of ticks), when both runs end."""
    text, report = play(tmp_path, 900, {"HALO_H2_ENGINE_SCORE_LIMIT": "1"})
    assert "halo2 game engine: start: type 2, teams off, round 0 state 1 (requested 1)" in text, report
    lines = scores(text)
    assert lines[0][2] == {0: (0, 0, 0, 0), 1: (0, 0, 0, 0)}, report
    killed = [line for line in lines if line[2][0][1] == 1]
    assert killed, report
    tick, state, players = killed[0]
    # the kill: a point for the killer, a death for the victim, the round ended (2) with it
    assert players == {0: (1, 1, 0, 0), 1: (0, 0, 1, 0)} and state == 2, report
    over = OVER.search(text)
    assert over, report
    # (the countdown's first tick is the kill's own)
    assert int(over.group(1)) == tick + 7 * 30 - 1, report
    assert "halo2 engine: ran %d ticks" % (int(over.group(1)) + 1) in text, report
    assert re.search(r"halo2 game engine: end: type 2, teams off, round 0 state 2 \(requested 2\), round time \d+, finish started, done, "
                     r"finished", text), report
    assert "player 0 team 0: score 1 total 1 kills 1 deaths 0" in text, report
    assert "player 1 team 1: score 0 total 0 kills 0 deaths 1" in text, report


def test_slayer_respawn_and_time_limit(tmp_path):
    """Slayer to five in twenty seconds: after the kill the victim waits
    Slayer's five seconds (K game_engine_player_death: the respawn time in
    ticks) and comes back on the tick of its slot's stagger (K
    game_engine_update_player_respawn: one tick in 32 per slot), at the
    starting location the spawn influences choose (K
    player_choose_spawn_location), on both machines; at twenty seconds the
    round clock ends the round for its sole leader (K
    game_engine_update_round_clock) and the game is over seven seconds on."""
    text, report = play(tmp_path, 1100, {"HALO_H2_ENGINE_SCORE_LIMIT": "5", "HALO_H2_ENGINE_TIME_LIMIT": "20"})
    spawns = [(int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))) for m in SPAWN.finditer(text)]
    # both players at the round's start
    assert [s[2] for s in spawns[:2]] == [0, 1] and spawns[0][0] == spawns[1][0] == 0, report
    lines = scores(text)
    killed = [line for line in lines if line[2][1][2] == 1]
    assert killed and killed[0][2][0][:2] == (1, 1) and killed[0][1] == 1, report
    death_tick = killed[0][0]
    respawns = [s for s in spawns[2:] if s[2] == 1]
    assert respawns, report
    tick, game_time, _, location = respawns[0]
    # five seconds of countdown after the death, then the next tick of slot 1's stagger
    assert tick >= death_tick + 5 * 30 and tick - (death_tick + 5 * 30) <= 32, report
    # (the line's game time is the tick's end: the spawn ran at one less)
    assert (game_time - 1) % 32 == 1, report
    assert location != spawns[1][3], report
    # the round clock: the round ends at twenty seconds with the score still short of the limit
    ended = [line for line in lines if line[1] == 2]
    assert ended and ended[0][0] == 20 * 30, report
    over = OVER.search(text)
    assert over and int(over.group(1)) == 20 * 30 + 7 * 30 - 1, report
    assert "player 0 team 0: score 1 total 1 kills 1 deaths 0" in text, report
    # the HUD's score bars: against the leading opponent, with the round
    # clock in minutes and seconds (K game_engine_format_time: a space for
    # no minutes)
    assert re.search(r'score display: player 0: free for all, score "1" of 5, leading, rival yes "0", timer yes " :1\d"', text), report
    assert re.search(r'score display: player 1: free for all, score "0" of 5, not leading, rival yes "1", timer yes " :1\d"', text), report


TEAM_SCORES = re.compile(r", teams((?: \d+:-?\d+)+)")


def team_scores(text):
    """each score line's teams: [(tick, {team: score})]"""
    lines = []
    for match in SCORES.finditer(text):
        teams = TEAM_SCORES.search(match.group(4))
        if teams:
            lines.append((int(match.group(1)), {int(t): int(v) for t, v in re.findall(r"(\d+):(-?\d+)", teams.group(1))}))
    return lines


def test_team_slayer_kill(tmp_path):
    """Team Slayer to one with the joiner on the other team (its requested
    team, HALO_H2_NET_TEAM, the session's record): each team gets a base (K
    game_engine_assign_team_designators), the kill's point goes to the
    killer and to its team (K game_engine_add_team_score), and the team's
    score to win ends the game, the same on both machines."""
    text, report = play(tmp_path, 900, {"HALO_H2_ENGINE_SCORE_LIMIT": "1", "HALO_H2_ENGINE_TEAMS": "1"},
                        {"HALO_H2_NET_TEAM": "0"}, {"HALO_H2_NET_TEAM": "1"})
    assert "halo2 game engine: start: type 2, teams on, round 0 state 1 (requested 1)" in text, report
    assert re.search(r"halo2 game engine: start: teams: team 0 \(base \d\): score 0 total 0 kills 0 betrayals 0; team 1 \(base \d\): "
                     r"score 0", text), report
    teams = team_scores(text)
    assert teams[0][1] == {0: 0, 1: 0}, report
    scored = [line for line in teams if line[1][0] == 1]
    assert scored and scored[0][1] == {0: 1, 1: 0}, report
    assert "player 0 team 0: score 1 total 1 kills 1 deaths 0" in text, report
    assert "player 1 team 1: score 0 total 0 kills 0 deaths 1" in text, report
    assert re.search(r"team 0 \(base \d\): score 1 total 1 kills 1 betrayals 0; team 1 \(base \d\): score 0 total 0 kills 0", text), report
    # the HUD's score bars (K game_engine_build_score_display): the team's
    # score against the leading rival team, in the teams' colors
    assert re.search(r'score display: player 0: teams, score "1" of 1, leading, rival yes "0", timer yes "7:5\d"', text), report
    assert re.search(r'score display: player 1: teams, score "0" of 1, not leading, rival yes "1", timer yes "7:5\d"', text), report
    assert OVER.search(text), report


def test_team_slayer_betrayal(tmp_path):
    """Both players on team 0 with friendly fire: the host's player kills its
    teammate. The kill isn't credited (K game_engine_score_unit_death: not
    hostile), so Slayer takes a point from the killer and from its team (K
    c_kill_scoring_engine::on_player_kill), and the betrayal and the death
    are counted (K game_engine_record_death); the game ends on the clock."""
    text, report = play(tmp_path, 1000,
                        {"HALO_H2_ENGINE_SCORE_LIMIT": "5", "HALO_H2_ENGINE_TEAMS": "1", "HALO_H2_ENGINE_FRIENDLY_FIRE": "1",
                         "HALO_H2_ENGINE_TIME_LIMIT": "15", "HALO_H2_NET_TEAM": "0"},
                        {"HALO_H2_ENGINE_INPUT": HOST_INPUT.replace("enemy", "other")},
                        {"HALO_H2_ENGINE_INPUT": PEER_INPUT.replace("enemy", "other")})
    assert "teams on" in text, report
    lines = scores(text)
    betrayed = [line for line in lines if line[2][1][2] == 1]
    assert betrayed and betrayed[0][2][0] == (-1, 0, 0, 0), report
    assert "player 0 team 0: score -1 total -1 kills 0 deaths 0 suicides 0 betrayals 1" in text, report
    assert "player 1 team 0: score 0 total 0 kills 0 deaths 1 suicides 0 betrayals 0" in text, report
    assert re.search(r"team 0 \(base \d\): score -1 total -1 kills 0 betrayals 1", text), report
    assert OVER.search(text), report


JUGGERNAUT = re.compile(r"halo2 game engine: tick (\d+), game time \d+, juggernaut players ([0-9a-f]{4}) teams ([0-9a-f]{4})")


def juggernauts(text):
    """each change of the juggernaut: (tick, players mask, teams mask)"""
    return [(int(m.group(1)), int(m.group(2), 16), int(m.group(3), 16)) for m in JUGGERNAUT.finditer(text)]


def juggernaut_game(folder, host_extra=None, peer_extra=None):
    """a Juggernaut game to one in thirty seconds with the lab's seed fixed
    (HALO_H2_NET_LAB_SEED=1, a lab aid): (text, report, the juggernaut
    changes)"""
    text, report = play(folder, 1200, {"HALO_H2_ENGINE_GAME_TYPE": "7", "HALO_H2_ENGINE_SCORE_LIMIT": "1",
                                       "HALO_H2_ENGINE_TIME_LIMIT": "30", "HALO_H2_NET_LAB_SEED": "1"},
                        host_extra, peer_extra)
    assert "halo2 game engine: start: type 7, teams off" in text, report
    changes = juggernauts(text)
    # (which player the first choice took, so a change that moves it shows)
    print("test_juggernaut: seed 1, first juggernaut mask %s" % (changes[0][1] if changes else None))
    # the first update chooses one at tick 0: on this seed, the host's
    # player (eight seeds all chose it after the 01-01 merges)
    assert changes and changes[0] == (0, 0x1, 0x1), report
    return text, report, changes


def test_juggernaut(tmp_path):
    """Juggernaut (K c_juggernaut_engine, juggernaut.cpp) to one in thirty
    seconds, twice. The host's first update makes its player the
    juggernaut (K update: nobody holds the role, juggernaut_choose_random).
    First game: the host's player fires at the joiner's, and the
    juggernaut's kill scores the point and wins (K on_player_kill: the
    juggernaut's kill of another). Second game, the inputs swapped: the
    joiner's player kills the juggernaut, takes the role (the killer becomes
    the juggernaut, no point), and the round runs out on the clock. The
    juggernaut has Juggernaut's default triple shields (K
    game_engine_get_maximum_shield at the spawn, the variant's extra
    shields), so the same shots take longer to kill it. Each role change is
    logged by both machines at the same tick."""
    text, report, changes = juggernaut_game(tmp_path / "juggernaut_kills")
    killed = [line for line in scores(text) if line[2][1][2] == 1]
    assert killed, report
    juggernaut_kill_tick, state, players = killed[0]
    # the juggernaut's kill: a point and the round (the score to win is one)
    assert players == {0: (1, 1, 0, 0), 1: (0, 0, 1, 0)} and state == 2, report
    # the role stays with the host's player
    assert all(change[1] == 0x1 for change in changes), report
    assert OVER.search(text), report

    text, report, changes = juggernaut_game(tmp_path / "juggernaut_killed", {"HALO_H2_ENGINE_INPUT": PEER_INPUT},
                                            {"HALO_H2_ENGINE_INPUT": HOST_INPUT})
    lines = scores(text)
    killed = [line for line in lines if line[2][0][2] == 1]
    assert killed, report
    kill_tick, state, players = killed[0]
    # killing the juggernaut: a kill but no point, and the round goes on
    assert players == {0: (0, 0, 1, 0), 1: (0, 1, 0, 0)} and state == 1, report
    # the role passes to the killer, slot 1, at the kill's tick
    assert (kill_tick, 0x2, 0x2) in changes, report
    # the triple shields: the same aim and weapon need more shots than on
    # the first game's ordinary victim
    assert kill_tick > juggernaut_kill_tick, report
    # nobody scores, so the round ends on the clock
    ended = [line for line in lines if line[1] == 2]
    assert ended and ended[0][0] == 30 * 30 and ended[0][2][1][0] == 0, report
    assert OVER.search(text), report


ODDBALL = re.compile(r"halo2 game engine: tick (\d+), game time \d+, oddball homes (-?\d+) (-?\d+) (-?\d+); ball 0: object ([0-9a-f]{8}) "
                     r"carrier (-?\d+) intervals (-?\d+)")


def test_oddball(tmp_path):
    """Oddball (K c_ball_possession_engine, game_engine_defaults.cpp and
    team_ball_scoring.cpp) to five on Lockout, with the lab's game id and
    seed fixed (HALO_H2_NET_LAB_GAME_ID=6, HALO_H2_NET_LAB_SEED=1, lab aids)
    so the host's player starts on the ball's floor. The map's oddball
    homes (K set_up_for_map: markers of type 4 at base 8) give the ball a
    home; the first update makes it there from the multiplayer globals'
    held item and registers it as objective 0 (K oddball_spawn_ball,
    game_engine_register_objective). The host's player walks to it with
    use held (the headless input's "item", a lab aid that aims at the
    nearest loose objective) and takes it as a weapon (K
    player_perform_action_requests, then item_set_owner_unit's
    game_engine_on_objective_picked_up). The carrier scores a point each
    second (K oddball_update_ball's one-second timer, from the pickup) and
    wins at five; both machines log the same ticks."""
    text, report = play(tmp_path, 800, {"HALO_H2_ENGINE_GAME_TYPE": "3", "HALO_H2_ENGINE_SCORE_LIMIT": "5",
                                        "HALO_H2_ENGINE_TIME_LIMIT": "25", "HALO_H2_NET_LAB_GAME_ID": "6",
                                        "HALO_H2_NET_LAB_SEED": "1"},
                        {"HALO_H2_ENGINE_INPUT": "700 item 1 0 0 0 0x2"}, {"HALO_H2_ENGINE_INPUT": "800 0 0 0 0 0 0"})
    assert "halo2 game engine: start: type 3, teams off" in text, report
    states = [(int(m.group(1)), tuple(map(int, m.group(2, 3, 4))), m.group(5), int(m.group(6)), int(m.group(7)))
              for m in ODDBALL.finditer(text)]
    # three homes on Lockout, the ball made at tick 0 and loose
    assert states and states[0][0] == 0 and all(home >= 0 for home in states[0][1]) and states[0][3] == -1, report
    picked = [state for state in states if state[3] == 0]
    assert picked, report
    pickup_tick = picked[0][0]
    # the same ball object all game
    assert all(state[2] == states[0][2] for state in states), report
    lines = scores(text)
    points = [(tick, players[0][0]) for tick, state, players in lines if players[0][0] > 0]
    first = {}
    for tick, score in points:
        first.setdefault(score, tick)
    assert sorted(first) == [1, 2, 3, 4, 5], report
    # the first point a second after the pickup (the timer runs from the
    # pickup's tick), then one a second
    assert 0 < first[1] - pickup_tick <= 30, report
    assert [first[n + 1] - first[n] for n in range(1, 5)] == [30] * 4, report
    # the fifth point is the score to win: the round ends on it
    ended = [line for line in lines if line[1] == 2]
    assert ended and ended[0][0] == first[5], report
    assert OVER.search(text), report
    # kills don't score in Oddball: nobody died
    assert all(players[1][0] == 0 for _, _, players in lines), report


ODDBALL_LOOSE = re.compile(r"halo2 game engine: tick (\d+), game time \d+, oddball homes [-\d ]+; ball 0: object ([0-9a-f]{8}) "
                           r"carrier (-?\d+) intervals -?\d+, (away|home or carried)(?:, loose at (\S+) (\S+) (\S+))?")


def test_oddball_return_home(tmp_path):
    """Oddball's return home (K oddball_update_ball, team_ball_scoring.cpp
    @retail 0x2bc990): the host's player takes the ball as in test_oddball,
    walks off with it and holds primary fire, which drops a weapon that
    can't be put away (K player_perform_action_requests'
    k_drop_unstowable_weapon_buttons, player_drop_hand_weapon). The loose
    ball counts its ticks away from home (more than half a unit from its
    marker) and on the 1200th (K k_ball_return_seconds, 40 s of 30 ticks)
    goes back to its home marker (K oddball_return_ball_home,
    game_engine_return_objective: object_set_position_and_axes and
    object_reset_for_teleport). Both machines log the same ticks.
    The drop comes 19 ticks after the pickup, while the player still stands
    on the center's floor: the loose ball falls, bounces and comes to rest
    there (K item_update_motion, items.cpp @retail 0x10b850). Later, past the
    floor's edge, it would fall below the kill plane and go home at once
    (K oddball_update_ball's game_engine_item_is_below_kill_plane)."""
    text, report = play(tmp_path, 1600, {"HALO_H2_ENGINE_GAME_TYPE": "3", "HALO_H2_ENGINE_SCORE_LIMIT": "50",
                                         "HALO_H2_ENGINE_TIME_LIMIT": "120", "HALO_H2_NET_LAB_GAME_ID": "6",
                                         "HALO_H2_NET_LAB_SEED": "1"},
                        {"HALO_H2_ENGINE_INPUT": "160 item 1 0 0 0 0x2;10 0 0 0 0 0x10000 1 0;1500 0 0 0 0 0 0 0"},
                        {"HALO_H2_ENGINE_INPUT": "1700 0 0 0 0 0 0 0"})
    states = [(int(m.group(1)), m.group(2), int(m.group(3)), m.group(4),
               tuple(map(float, m.group(5, 6, 7))) if m.group(5) else None) for m in ODDBALL_LOOSE.finditer(text)]
    assert states and states[0][0] == 0 and states[0][2] == -1 and states[0][3] == "home or carried", report
    home = states[0][4]
    # the same ball all game
    assert all(state[1] == states[0][1] for state in states), report
    picked = [state for state in states if state[2] == 0]
    assert picked, report
    # the drop: loose and away, more than half a unit from home
    dropped = [state for state in states if state[0] > picked[0][0] and state[2] == -1]
    assert dropped and dropped[0][3] == "away", report
    drop_tick, _, _, _, place = dropped[0]
    assert sum((a - b) ** 2 for a, b in zip(place, home)) > 0.25, report
    # the 1200th tick away (the drop's tick the first) puts it home
    returned = [state for state in states if state[0] > drop_tick and state[4] == home]
    assert returned and returned[0][0] == drop_tick + 1199 and returned[0][3] == "away", report
    after = [state for state in states if state[0] > returned[0][0]]
    assert after and after[0][0] == returned[0][0] + 1 and after[0][3] == "home or carried", report
    # set on its marker and woken (K object_reset_for_teleport), it falls
    # onto the floor and rests where it rested at the start, its ground
    # point on the floor (K item_align_to_surface)
    first_rest = [state[4] for state in states if state[0] < picked[0][0]][-1]
    # (the log has a line only when the state changes: the last one is
    # where it lies)
    settled = [state for state in states if state[0] > returned[0][0]]
    assert settled[-1][0] < returned[0][0] + 30 and settled[-1][4] == first_rest and abs(first_rest[2] - home[2]) < 0.2, report
    # it comes to rest within the first second (K item_update_motion) and
    # nothing moves it after, until the return
    # (a line only when the state changes: none between the rest and the return)
    moving = [state for state in states if drop_tick <= state[0] < returned[0][0]]
    assert moving[-1][0] < drop_tick + 30, report
    assert sum((a - b) ** 2 for a, b in zip(moving[-1][4], home)) > 0.25, report


HILL = re.compile(r"halo2 game engine: tick (\d+), game time \d+, hill (-?\d+): markers (\d+), center (\S+) (\S+) (\S+), "
                  r"radius (\S+), heights \S+ to \S+, occupants ([0-9a-f]{4})")


def test_king_of_the_hill(tmp_path):
    """King of the Hill (K c_hill_game_engine, hill_game_engine.cpp and
    hill_and_territories.cpp) on Lockout for twenty seconds, the hill moving
    every eight (HALO_H2_ENGINE_MODE_PARAMETER, a lab aid), with the lab's
    game id and seed fixed (HALO_H2_NET_LAB_GAME_ID=6, HALO_H2_NET_LAB_SEED=1,
    lab aids) so the host's player starts on the first hill's floor. The
    round's start sets hill 0 from its marker pairs (K prepare_round,
    hill_set, hill_build_polygon: the spline's 32 points, the markers' mean
    as the center). The host's player walks at the hill (the headless
    input's "hill", a lab aid); inside the outline (K
    hill_has_player_in_bounds) its time on the hill counts (K update_player)
    and each whole second of it scores a point (K hill_update_scores). At
    eight seconds the hill moves to another of the map's hills (K update,
    hill_choose_next from the shared seed); off the new hill the player
    scores no more, and the round ends on the clock. Both machines log the
    same ticks."""
    text, report = play(tmp_path, 700, {"HALO_H2_ENGINE_GAME_TYPE": "4", "HALO_H2_ENGINE_SCORE_LIMIT": "50",
                                        "HALO_H2_ENGINE_TIME_LIMIT": "20", "HALO_H2_NET_LAB_GAME_ID": "6",
                                        "HALO_H2_NET_LAB_SEED": "1", "HALO_H2_ENGINE_MODE_PARAMETER": "8"},
                        {"HALO_H2_ENGINE_INPUT": "700 hill 1 0 0 0"}, {"HALO_H2_ENGINE_INPUT": "700 0 0 0 0 0 0"})
    assert "halo2 game engine: start: type 4, teams off" in text, report
    hills = [(int(m.group(1)), int(m.group(2)), int(m.group(3)), float(m.group(7)), int(m.group(8), 16))
             for m in HILL.finditer(text)]
    # (the hills the shared seed chose, so a change that moves them shows)
    print("test_king_of_the_hill: hills %s" % [(tick, index) for tick, index, _, _, _ in hills])
    # hill 0 at the round's start: an even count of four to sixteen markers
    assert hills and hills[0][:2] == (0, 0) and hills[0][4] == 0, report
    assert all(4 <= count <= 16 and count % 2 == 0 and radius > 0 for _, _, count, radius, _ in hills), report
    entered = [hill for hill in hills if hill[1] == 0 and hill[4] == 0x1]
    assert entered, report
    enter_tick = entered[0][0]
    # a move every eight seconds (240 ticks, the timer from the round's
    # start), each to another hill
    moves = []
    for previous, hill in zip(hills, hills[1:]):
        if hill[1] != previous[1]:
            moves.append((hill[0], previous[1], hill[1]))
    assert [tick for tick, _, _ in moves] == [239, 479], report
    assert all(before != after for _, before, after in moves), report
    # a point at each whole second on the hill, until it moves away
    lines = scores(text)
    first = {}
    for tick, state, players in lines:
        if players[0][0] > 0:
            first.setdefault(players[0][0], tick)
    expected = list(range(enter_tick + 29, moves[0][0] + 1, 30))
    assert expected and [first[n] for n in sorted(first)] == expected, report
    # the last tick before the move still counts for the old hill; the
    # tick after, the player isn't on the new one
    assert any(hill[0] == moves[0][0] + 1 and hill[4] == 0 for hill in hills), report
    # nobody else scored; the round ends on the clock
    ended = [line for line in lines if line[1] == 2]
    assert ended and ended[0][0] == 20 * 30 and ended[0][2][0][0] == len(expected) and ended[0][2][1][0] == 0, report


CTF_BASE = re.compile(r"halo2 game engine: start: (?:ctf|assault) base (\d): spawn (-?\d+) at (\S+) (\S+) (\S+), goals (-?\d+) (-?\d+), "
                      r"the first at (\S+) (\S+) (\S+)")
CTF_STATE = re.compile(r"halo2 game engine: tick (\d+), game time \d+, (?:ctf|assault) defender (-?\d+)((?:; slot .*?)*)$", re.M)
CTF_SLOT = re.compile(r"slot (\d): object ([0-9a-f]{8}) carrier (-?\d+) flags ([0-9a-f]+) seconds (-?\d+) charge (-?\d+)"
                      r"(?: at (-?[\d.]+) (-?[\d.]+) (-?[\d.]+))?")
# the host's player on team 1, from its base's room (x 15) out the front
# (x 9.5, y 0), across the creek, into team 0's base by its north corridor
# (y 3.4) and to team 0's flag, with use held (the headless input's
# "item" aims at it); the times are Beaver Creek's walls, found by walking
CTF_TO_THE_FLAG = ("110 -1.571 0 1 0 0 0;160 3.14 0 1 0 0 0;45 1.571 0 1 0 0 0;300 3.14 0 1 0 0 0;70 1.571 0 1 0 0 0;"
                   "70 3.14 0 1 0 0 0;60 item 1 0 0 0 0x2")
# back out, across, and into its base by the south corridor (y -3.5) to
# its goal (the headless input's "goal", a lab aid)
CTF_HOME = ("70 1.571 0 1 0 0 0;120 0 0 1 0 0 0;46 -1.571 0 1 0 0 0;400 0 0 1 0 0 0;70 -1.571 0 1 0 0 0;"
            "110 0 0 1 0 0 0;300 goal 1 0 0 0 0")


def ctf_game(tmp_path, ticks, host_input):
    return play(tmp_path, ticks, {"HALO_H2_ENGINE": "beavercreek", "HALO_H2_ENGINE_GAME_TYPE": "1", "HALO_H2_ENGINE_TEAMS": "1",
                                  "HALO_H2_ENGINE_SCORE_LIMIT": "3", "HALO_H2_ENGINE_TIME_LIMIT": "120",
                                  "HALO_H2_NET_LAB_GAME_ID": "0", "HALO_H2_NET_LAB_SEED": "1"},
                {"HALO_H2_ENGINE_INPUT": host_input, "HALO_H2_NET_TEAM": "1"},
                {"HALO_H2_ENGINE_INPUT": "60 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "0"})


def ctf_states(text):
    """each state line: (tick, defender, {slot: (object, carrier, flags, seconds, place or None, charge)})"""
    states = []
    for match in CTF_STATE.finditer(text):
        slots = {}
        for slot in CTF_SLOT.finditer(match.group(3)):
            place = tuple(map(float, slot.group(7, 8, 9))) if slot.group(7) else None
            slots[int(slot.group(1))] = (slot.group(2), int(slot.group(3)), int(slot.group(4), 16), int(slot.group(5)), place,
                                         int(slot.group(6)))
        states.append((int(match.group(1)), int(match.group(2)), slots))
    return states


def ctf_start(text, report):
    """the two bases' flags at home at tick 0: {slot: (object, home)}"""
    bases = {int(m.group(1)): (tuple(map(float, m.group(3, 4, 5))), tuple(map(float, m.group(8, 9, 10))))
             for m in CTF_BASE.finditer(text)}
    # Beaver Creek's two bases, each with a flag spawn and a goal at the same place
    assert sorted(bases) == [0, 1], report
    assert all(max(abs(a - b) for a, b in zip(spawn, goal)) < 0.02 for spawn, goal in bases.values()), report
    states = ctf_states(text)
    assert states and states[0][0] == 0, report
    first = states[0][2]
    # a flag for each team with players, at its base's spawn, at home
    assert sorted(first) == [0, 1], report
    for slot, (obj, carrier, flags, seconds, place, charge) in first.items():
        assert carrier == -1 and flags == 0 and seconds == -1, report
        assert max(abs(a - b) for a, b in zip(place, bases[slot][0])) < 0.01, report
    return states, {slot: (first[slot][0], first[slot][4]) for slot in first}


def test_ctf_capture(tmp_path):
    """Capture the Flag (K c_ctf_assault_engine, ctf_assault.cpp,
    ctf_carrier_scoring.cpp) on Beaver Creek, the host's player on team 1
    and the joiner's on team 0. set_up_for_map finds each base's flag
    spawn and goal (K ctf_find_scenario_markers, markers of types 0 and 1
    for the variant's team mode), the game's start makes each team's flag
    at its base (K on_game_started, ctf_slot_spawn_objective) and
    registers it in its team's slot. The host's player walks to team 0's
    flag and takes it with use held (K can_pick_up_objective allows only
    another team's flag; K on_objective_picked_up: away from home), walks
    it home, and at its own goal (under a unit from the marker: K
    update_player, ctf_find_nearby_goal) scores: a point for the player
    and team 1 (K ctf_award_objective_point), and the flag goes back to
    its spawn (K ctf_return_objective_home, game_engine_return_objective)
    as the same object, at home again. Both machines log the same ticks."""
    text, report = ctf_game(tmp_path, 2000, CTF_TO_THE_FLAG + ";" + CTF_HOME)
    assert "halo2 game engine: start: type 1, teams on" in text, report
    states, start = ctf_start(text, report)
    taken = [state for state in states if state[2][0][1] == 0]
    assert taken and taken[0][2][0][2] & 1 and taken[0][2][0][0] == start[0][0], report
    # team 1's own flag stays home all game
    assert all(state[2][1][:4] == (start[1][0], -1, 0, -1) for state in states), report
    lines = team_scores(text)
    scored = [line for line in lines if line[1].get(1) == 1]
    assert scored, report
    score_tick = scored[0][0]
    assert score_tick > taken[0][0], report
    assert "player 0 team 1: score 1" in text and "player 1 team 0: score 0" in text, report
    # on the scoring tick the flag is home again: no carrier, not away, at its spawn, the same object
    home = [state for state in states if state[0] == score_tick]
    assert home and home[0][2][0][:4] == (start[0][0], -1, 0, -1), report
    assert home[0][2][0][4] == start[0][1], report
    # carried from the pickup to the score
    assert all(state[2][0][1] == 0 for state in states if taken[0][0] <= state[0] < score_tick), report


def test_ctf_flag_returns(tmp_path):
    """Capture the Flag's dropped flag (K on_objective_dropped,
    ctf_objective_update, ctf_assault.cpp): the host's player takes team 0's
    flag as in test_ctf_capture, drops it with primary fire (a weapon that
    can't be put away: K player_perform_action_requests) and walks out of
    the pickup radius (the multiplayer globals' 6 units) to its base's
    door.
    The drop starts the variant's reset time (30 seconds by default) a
    second at a time; a player who may carry the flag within the pickup
    radius pauses it (K ctf_has_eligible_player_nearby). When it runs out
    the flag goes back to its spawn, at home again (K
    ctf_return_objective_home). Both machines log the same ticks."""
    text, report = ctf_game(tmp_path, 2100, CTF_TO_THE_FLAG + ";10 0 0 0 0 0x10000 1 0;90 1.571 0 1 0 0 0;120 0 0 1 0 0 0;1000 0 0 0 0 0 0")
    states, start = ctf_start(text, report)
    taken = [state for state in states if state[2][0][1] == 0]
    assert taken, report
    dropped = [state for state in states if state[0] > taken[0][0] and state[2][0][1] == -1]
    assert dropped, report
    drop = dropped[0]
    # loose and away, the countdown from the reset time, off its spawn
    assert drop[2][0][2] & 1 and drop[2][0][3] == 30 and drop[2][0][4] != start[0][1], report
    # the seconds count down one at a time, never up, to the return (a
    # falling flag's place adds lines of the same second)
    seconds = []
    for state in states:
        if state[0] >= drop[0] and state[2][0][2] & 1 and (not seconds or seconds[-1] != state[2][0][3]):
            seconds.append(state[2][0][3])
    assert seconds == list(range(30, 0, -1)), report
    ticks = {}
    for state in states:
        if state[0] >= drop[0] and state[2][0][2] & 1:
            ticks.setdefault(state[2][0][3], state[0])
    # paused while the dropping player stood within the radius, then a second each 30 ticks
    assert ticks[29] - drop[0] > 60, report
    assert [ticks[n] - ticks[n + 1] for n in range(1, 29)] == [30] * 28, report
    returned = [state for state in states if state[0] > drop[0] and not state[2][0][2] & 1]
    assert returned, report
    back = returned[0]
    assert back[0] - ticks[1] == 30, report
    # at least the 30 seconds after the drop; home at its spawn as the same object, no timer
    assert back[0] - drop[0] >= 29 * 30, report
    assert back[2][0][:4] == (start[0][0], -1, 0, -1) and back[2][0][4] == start[0][1], report
    # it came to rest within the first second and nothing moved it after
    lying = [state[2][0][4] for state in states if drop[0] + 30 <= state[0] < back[0]]
    assert lying and all(place == lying[0] for place in lying), report
    assert not any(line[1].get(1) for line in team_scores(text)), report


# Assault: the host's player (team 1, attacking) takes its own base's bomb
# with use held, then walks CTF_TO_THE_FLAG's way to team 0's base and
# stands on its goal (the headless input's "goal": the goal where its team
# scores)
ASSAULT_TO_THE_GOAL = ("30 -1.571 0 1 0 0 0;60 0 0 1 0 0 0;90 item 1 0 0 0 0x2;80 -1.571 0 1 0 0 0;160 3.14 0 1 0 0 0;"
                       "46 1.571 0 1 0 0 0;330 3.14 0 1 0 0 0;70 1.571 0 1 0 0 0;70 3.14 0 1 0 0 0;600 goal 1 0 0 0 0")


def test_assault_bomb_planted(tmp_path):
    """Assault (K c_ctf_assault_engine, ctf_assault.cpp) on Beaver Creek,
    team 0 defending (K get_first_team). The game's start makes a bomb at
    each base (K on_game_started, ctf_slot_spawn_objective). The host's
    player (team 1) takes its own base's bomb (K can_pick_up_objective: the
    attackers' bomb) and carries it to team 0's goal. There it charges a
    tick at a time for the variant's arming time, 5 seconds (K
    ctf_objective_update, ctf_is_in_arming_zone), then is planted (K
    ctf_plant_bomb: no carrier, planted and charged) and its fuse, 3
    seconds, counts down. When the fuse runs out it scores for team 1 and
    the player (K ctf_award_objective_point) and the bomb goes back to its
    spawn (K ctf_return_objective_home). The defenders' bomb stays home.
    Both machines log the same ticks."""
    text, report = play(tmp_path, 1300, {"HALO_H2_ENGINE": "beavercreek", "HALO_H2_ENGINE_GAME_TYPE": "9", "HALO_H2_ENGINE_TEAMS": "1",
                                         "HALO_H2_ENGINE_SCORE_LIMIT": "3", "HALO_H2_ENGINE_TIME_LIMIT": "120",
                                         "HALO_H2_NET_LAB_GAME_ID": "0", "HALO_H2_NET_LAB_SEED": "1"},
                        {"HALO_H2_ENGINE_INPUT": ASSAULT_TO_THE_GOAL, "HALO_H2_NET_TEAM": "1"},
                        {"HALO_H2_ENGINE_INPUT": "60 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "0"})
    assert "halo2 game engine: start: type 9, teams on" in text, report
    assert "start: assault pickup radius 6.000, reset time 30" in text, report
    states, start = ctf_start(text, report)
    goal = tuple(map(float, CTF_BASE.search(text).group(8, 9, 10)))
    assert all(state[1] == 0 for state in states), report
    # the defenders' bomb stays home all game
    assert all(state[2][0][:4] == (start[0][0], -1, 0, -1) for state in states), report
    taken = [state for state in states if state[2][1][1] == 0]
    assert taken and taken[0][2][1][0] == start[1][0] and taken[0][2][1][2] & 1, report
    # charged a tick at a time, on consecutive ticks, to 150 (5 seconds)
    charging = [(state[0], state[2][1][5]) for state in states if state[2][1][1] == 0 and state[2][1][5] >= 0]
    assert [charge for _, charge in charging] == list(range(151)), report
    assert [tick for tick, _ in charging] == list(range(charging[0][0], charging[0][0] + 151)), report
    # planted the next tick: no carrier, away, planted and charged, the fuse at 3, on team 0's goal
    planted = [state for state in states if state[0] > charging[-1][0] and state[2][1][2] & 2]
    assert planted and planted[0][0] == charging[-1][0] + 1, report
    plant = planted[0][2][1]
    assert plant[1] == -1 and plant[2] == 0xb and plant[3] == 3, report
    assert max(abs(a - b) for a, b in zip(plant[4], goal)) < 0.01, report
    fuse = {}
    for state in planted:
        if state[2][1][2] & 2:
            fuse.setdefault(state[2][1][3], state[0])
    assert sorted(fuse) == [1, 2, 3] and fuse[1] - fuse[2] == 30, report
    # on the tick the fuse runs out: a point for team 1 and the player, the bomb home as the same object
    lines = team_scores(text)
    scored = [line for line in lines if line[1].get(1) == 1]
    assert scored and scored[0][0] == fuse[1] + 30, report
    assert "player 0 team 1: score 1" in text and "player 1 team 0: score 0" in text, report
    home = [state for state in states if state[0] == scored[0][0]]
    assert home and home[0][2][1][:4] == (start[1][0], -1, 0, -1) and home[0][2][1][4] == start[1][1], report


TERRITORY = re.compile(r"halo2 game engine: start: territory (\d): marker (\d+) at (\S+) (\S+) ([^,\s]+), radius ([^,\s]+), "
                       r"below ([^,\s]+), above (\S+)")
TERRITORIES_STATE = re.compile(r"halo2 game engine: tick (\d+), game time \d+, territories:(.*)$", re.M)
TERRITORY_HOLDER = re.compile(r" (\d) holder ([0-9a-f]+) flag ([0-9a-f]+);")
TERRITORY_PROGRESS = re.compile(r" player (\d+): in (-?\d+) last (-?\d+) capture (\d+) neutralize (\d+) hud (\d+);")


def territories_states(text):
    """each state line: (tick, {territory: (holder slot or None, flag or None)}, {player: (in, capture, neutralize)})"""
    states = []
    for match in TERRITORIES_STATE.finditer(text):
        holders = {}
        for holder in TERRITORY_HOLDER.finditer(match.group(2)):
            slot = None if holder.group(2) == "ffffffff" else int(holder.group(2), 16) & 0xFFFF
            holders[int(holder.group(1))] = (slot, None if holder.group(3) == "ffffffff" else holder.group(3))
        players = {int(p.group(1)): (int(p.group(2)), int(p.group(4)), int(p.group(5)))
                   for p in TERRITORY_PROGRESS.finditer(match.group(2))}
        states.append((int(match.group(1)), holders, players))
    return states


def test_territories_capture_and_neutralize(tmp_path):
    """Territories (K c_territories_game_engine, hill_and_territories.cpp)
    on Midship, the host's player on team 0 and the joiner's on team 1.
    The game's start builds each territory's cylinder from its markers (K
    on_game_started). The host's player walks into territory 0 (the
    headless input's "hill": the nearest territory its team doesn't hold)
    and captures it in the variant's 5 seconds (K territories_update_players,
    territories_update_holders). The capture makes a flag at the territory
    (K territory_set_holder, territory_create_item) and clears everyone
    inside; the holder scores a point a second (K territories_update_scores).
    The joiner walks in too, but with the holder inside its progress stays
    at 0. When the host's player walks out, the joiner's player neutralizes
    the territory in 5 seconds (no holder, no flag), then captures it in 5
    more, with a new flag. Both machines log the same ticks."""
    text, report = play(tmp_path, 1000, {"HALO_H2_ENGINE": "midship", "HALO_H2_ENGINE_GAME_TYPE": "8", "HALO_H2_ENGINE_TEAMS": "1",
                                         "HALO_H2_ENGINE_SCORE_LIMIT": "100", "HALO_H2_ENGINE_TIME_LIMIT": "120",
                                         "HALO_H2_NET_LAB_GAME_ID": "0", "HALO_H2_NET_LAB_SEED": "1"},
                        {"HALO_H2_ENGINE_INPUT": "60 hill 1 0 0 0 0;540 0 0 0 0 0 0;60 1.571 0 1 0 0 0;1000 0 0 0 0 0 0",
                         "HALO_H2_NET_TEAM": "0"},
                        {"HALO_H2_ENGINE_INPUT": "175 -0.137 0 1 0 0 0;1500 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "1"})
    assert "halo2 game engine: start: type 8, teams on" in text, report
    assert "start: territories count 3, capture ticks 150, neutralization ticks 150" in text, report
    territories = {int(m.group(1)): tuple(map(float, m.group(3, 4, 5, 6))) for m in TERRITORY.finditer(text)}
    assert sorted(territories) == [0, 1, 2] and all(radius >= 1.0 for *_, radius in territories.values()), report
    states = territories_states(text)
    assert states and states[0][0] == 0 and all(holder == (None, None) for holder in states[0][1].values()), report
    # the host's capture: 150 ticks inside, then its flag
    started = next(state for state in states if state[2].get(0, (-1, 0, 0))[1] == 1)
    captured = next(state for state in states if state[1][0][0] == 0)
    assert captured[0] - started[0] == 149 and captured[1][0][1], report
    # everyone inside starts over on a change of hands
    assert all(progress[1:] == (0, 0) for progress in captured[2].values()), report
    left = next(state for state in states if state[0] > captured[0] and state[2][0][0] == -1)
    # with the holder inside, the joiner's player gains nothing
    held = [state for state in states if captured[0] <= state[0] < left[0]]
    assert any(state[2][1][0] == 0 for state in held), report
    assert all(state[2][1][1:] == (0, 0) and state[1][0] == captured[1][0] for state in held), report
    # the holder away: neutralized in 150 ticks, then captured in 150 more with a new flag
    assert left[2][1] == (0, 0, 1), report
    neutral = next(state for state in states if state[0] > left[0] and state[1][0][0] is None)
    assert neutral[0] - left[0] == 149 and neutral[1][0] == (None, None), report
    taken = next(state for state in states if state[0] > neutral[0] and state[1][0][0] == 1)
    assert taken[0] - neutral[0] == 150 and taken[1][0][1] not in (None, captured[1][0][1]), report
    # a point a second to the holder: team 0's while it held, team 1's after
    lines = team_scores(text)
    gains = [(tick, team) for (tick, scores), (_, before) in zip(lines[1:], lines) for team in scores
             if scores[team] != before.get(team, 0)]
    assert gains and all(team == 0 and captured[0] < tick <= neutral[0] for tick, team in gains if tick <= neutral[0]), report
    assert all(team == 1 and tick > taken[0] for tick, team in gains if tick > neutral[0]), report
    team0 = [tick for tick, team in gains if team == 0]
    assert all(b - a == 30 for a, b in zip(team0, team0[1:])) and abs(len(team0) - (neutral[0] - captured[0]) / 30) <= 1, report
    assert any(team == 1 for _, team in gains), report


GRENADE_LINES = re.compile(r"halo2 grenades: .*")


def test_grenade_throw_the_same_on_both_machines(tmp_path):
    """The host's player throws a frag at the joiner's (the grenade button for a tick, K
    player_perform_action_requests: _unit_request_throw_grenade): on both machines the throw, its
    release (game time, place and launch), its bounces, fuse, detonation and blast are the same, and
    the peer stays in sync."""
    throw = "150 enemy 0 0 0 0;1 enemy 0 0 0x4000000 0;249 enemy 0 0 0 0"
    text, report = play(tmp_path, 400, {}, host_extra={"HALO_H2_ENGINE_INPUT": throw})
    host_text = (tmp_path / "host" / "run.log").read_text(errors="replace")
    peer_text = (tmp_path / "peer" / "run.log").read_text(errors="replace")
    host_lines = GRENADE_LINES.findall(host_text)
    assert host_lines and host_lines == GRENADE_LINES.findall(peer_text), report
    assert "1 requests, 1 started, 1 created, 1 thrown" in host_lines[0], report
    assert "1 detonations (1 effects), 1 blasts" in host_lines[0], report
