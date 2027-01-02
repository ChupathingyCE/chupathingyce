"""Halo 2's game results (source/game/game_results_halo2.c): Kirk's record
of a game (kirklandsig/halo2-decompiled, commit 3768648,
K/src/game_rules/game_results_recording.cpp,
game_results_record_and_updates.cpp, game_results_queries.cpp), as the
post-game carnage report reads it: each player's statistics, medals,
damage categories and counts against each other player, the teams' rows,
the standings and final scores, and the events (kills, a flag's score,
the objective's holders).

Each test plays a game on two lab machines (test_halo2_engine_game.play:
loopback only, a pinned game id) to its end. At the game's end the engine
records the final scores (K game_engine_record_final_scores) and the record
is final (K game_results_finish); game_results_halo2_describe logs it with
a hash of the whole record. Every machine runs the host's ticks, and the
results' clock is the game's seconds (ours: K reads the wall clock), so
both machines must log the same record, hash and all. Needs the build and
the Xbox maps; skips without them."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_engine_game as game  # noqa: E402

RESULTS = re.compile(r"halo2 game results: (.*)")
HEADER = re.compile(r"(final|open)( \(incomplete\))?, game type (\d+), (teams|free for all), (-?\d+) seconds, (\d+) events, hash ([0-9a-f]{8})")


def record(text, report):
    """the final record's lines, from the last "final" header on"""
    lines = [m.group(1) for m in RESULTS.finditer(text) if not m.group(1).startswith("start:")]
    starts = [i for i, line in enumerate(lines) if line.startswith("final")]
    assert starts, report
    return lines[starts[-1]:]


def both(tmp_path, ticks, variant, host_extra=None, peer_extra=None):
    """the host's final record, the same as the joiner's"""
    host_text, report = game.play(tmp_path, ticks, variant, host_extra, peer_extra)
    peer_text = (tmp_path / "peer" / "run.log").read_text(errors="replace")
    host_record, peer_record = record(host_text, report), record(peer_text, report)
    assert peer_record == host_record, report + "\n--- host record\n%s\n--- peer record\n%s" % ("\n".join(host_record),
                                                                                              "\n".join(peer_record))
    return host_record, host_text, report


def player_line(lines, slot):
    return next(line for line in lines if line.startswith("player %d:" % slot))


def test_slayer_results(tmp_path):
    """Slayer to one: the host's player (slot 0) kills the joiner's (slot 1).
    The record is final at the game's end: a free-for-all of game type 2,
    one kill event (by 0 of 1, the damage's category, K
    game_results_record_kill), player 0 first (standing 0) with a score of
    one, a kill, the game completed and won, a longest streak of one, and
    the kill counted against player 1 (K game_results_add_versus_statistic);
    player 1 second with a death and the game completed, not won. Both
    machines log the same record and hash."""
    lines, text, report = both(tmp_path, 900, {"HALO_H2_ENGINE_SCORE_LIMIT": "1"})
    header = HEADER.match(lines[0])
    assert header and header.group(1) == "final" and not header.group(2), report
    assert header.group(3) == "2" and header.group(4) == "free for all" and header.group(6) == "1", report
    killer, victim = player_line(lines, 0), player_line(lines, 1)
    assert killer.startswith("player 0: team 0, standing 0, score 1;"), report
    assert victim.startswith("player 1: team 1, standing 1, score 0;"), report
    for part in (" games-played 1", " games-completed 1", " games-won 1", " kills 1", " most-kills-in-a-row 1", " versus 1 1/0"):
        assert part in killer, (part, report)
    assert " deaths" not in killer, report
    for part in (" games-played 1", " games-completed 1", " deaths 1", " versus 0 0/1"):
        assert part in victim, (part, report)
    assert " games-won" not in victim and " kills " not in victim, report
    # the kill's category: the same one in the killer's kills and the victim's deaths
    kill_category = re.search(r" damage-kills/(\d+) 1", killer)
    death_category = re.search(r" damage-deaths/(\d+) 1", victim)
    assert kill_category and death_category and kill_category.group(1) == death_category.group(1), report
    events = [line for line in lines if line.startswith("event ")]
    assert len(events) == 1 and re.match(r"event 0: kill by 0 of 1 at .*, category %s, second \d+" % kill_category.group(1),
                                         events[0]), report


def test_ctf_results(tmp_path):
    """Capture the Flag to one on Beaver Creek: the host's player (team 1)
    takes team 0's flag and scores with it. The record has the flag's
    holders on the way (K game_results_record_objective_holder, type 1:
    the flag, slot 0; one a second at most) and the score (K game_results_record_flag_score), the
    flag statistics (the grab, the capture: K ctf_award_objective_point),
    and team 1 first with a score of one, team 0 second. Both machines log
    the same record."""
    lines, text, report = both(tmp_path, 2400,
                               {"HALO_H2_ENGINE": "beavercreek", "HALO_H2_ENGINE_GAME_TYPE": "1", "HALO_H2_ENGINE_TEAMS": "1",
                                "HALO_H2_ENGINE_SCORE_LIMIT": "1", "HALO_H2_ENGINE_TIME_LIMIT": "120",
                                "HALO_H2_NET_LAB_GAME_ID": "0", "HALO_H2_NET_LAB_SEED": "1"},
                               {"HALO_H2_ENGINE_INPUT": game.CTF_TO_THE_FLAG + ";" + game.CTF_HOME, "HALO_H2_NET_TEAM": "1"},
                               {"HALO_H2_ENGINE_INPUT": "60 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "0"})
    header = HEADER.match(lines[0])
    assert header and header.group(1) == "final" and header.group(3) == "1" and header.group(4) == "teams", report
    carrier = player_line(lines, 0)
    assert carrier.startswith("player 0: team 1, standing 0, score 1;"), report
    assert " games-won 1" in carrier, report
    team1 = next(line for line in lines if line.startswith("team 1:"))
    team0 = next(line for line in lines if line.startswith("team 0:"))
    assert team1.startswith("team 1: standing 0, score 1;") and team0.startswith("team 0: standing 1, score 0;"), report
    # the player's capture once, and the team's twice: K ctf_award_objective_point
    # (ctf_assault.cpp:2387) adds it to the player and team, and K
    # game_engine_add_team_score (game_engine_shared_rules.cpp:2816) adds the
    # team's score change to the same counter again
    assert " ctf-flag-scores 1" in carrier and " ctf-flag-grabs 1" in carrier, report
    assert " ctf-flag-scores 2" in team1 and " ctf-flag-grabs 1" in team1, report
    events = [line for line in lines if line.startswith("event ")]
    holders = [line for line in events if ": holder by 0 at" in line]
    scores = [line for line in events if ": score by 0 at" in line]
    assert holders and all("objective 0 type 1" in line for line in holders), report
    assert len(scores) == 1 and "objective 0 type 1" in scores[0], report
    # at most one holder a second: K's threshold test subtracts the new
    # second from the last as unsigned (K k_holder_time_threshold_seconds),
    # true whenever the second has moved on
    seconds = [int(re.search(r"second (-?\d+)", line).group(1)) for line in holders]
    assert len(seconds) > 3 and all(b > a for a, b in zip(seconds, seconds[1:])), report
    assert seconds[-1] <= int(re.search(r"second (-?\d+)", scores[0]).group(1)), report
