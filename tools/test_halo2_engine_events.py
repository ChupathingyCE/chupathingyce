"""Halo 2's game engine events (source/game/game_engine_events_halo2.c, K
game_engine_event_responses.cpp), the announcer's queue
(source/sound/game_event_sounds_halo2.c, K game_event_sounds.cpp) and the
HUD's event text (port/common/halo2/ui/hud_messages_halo2.c, K
hud_message_display.cpp), as Kirk's decomp runs them (kirklandsig/
halo2-decompiled, commit 3768648).

Each test plays Lockout on two lab machines the way
test_halo2_engine_game.py does (loopback ports alone, the game's id
pinned). Both machines run the same ticks, so the events sent (the
"sent" lines: group, subtype, recipient, cause and effect) must be the
same on both; what each machine shows is its own player's response from
the map's multiplayer globals (the mulg's responses and the unic strings
of in_game_multiplayer_messages). Needs the build and the Xbox maps; skips
without them."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_halo2_engine_game as game  # noqa: E402

SENT = re.compile(r"halo2 game event: game time (\d+), sent group (\d+) subtype (\d+) to (-?\d+), cause (-?\d+)/(-?\d+), "
                  r"effect (-?\d+)/(-?\d+), count (-?\d+), territory (-?\d+)")
SHOWN = re.compile(r"halo2 game event: game time (\d+), to player (\d+) \(user (-?\d+), audience (\d+)\): message ([0-9a-f]+) "
                   r"\"(.*?)\", timed ([0-9a-f]+) \"(.*?)\", sound (-?\d+)")
SUMMARY = re.compile(r"halo2 game events: (\d+) sent, (\d+) presented \((\d+) messages, (\d+) timed texts, (\d+) sounds asked\); "
                     r"announcer (\d+) asked, (\d+) queued, (\d+) played now, (\d+) from the queue, (\d+) failed, (\d+) held back")
HUD_LINE = re.compile(r"halo2 hud message: end: user 0 slot \d+: \"(.*?)\"")

GENERAL, SLAYER = 0, 2
TEN_SECONDS = 33
KILL, TIME_UP, GAME_OVER, RESPAWN_COUNTDOWN, RESPAWNING, TOOK_LEAD, LOST_LEAD, ROUND_END = 0, 18, 19, 20, 21, 25, 27, 31


def sent(text):
    return [tuple(int(g) for g in m.groups()) for m in SENT.finditer(text)]


def shown(text):
    return [(int(m.group(1)), int(m.group(2)), m.group(6), m.group(8), int(m.group(9))) for m in SHOWN.finditer(text)]


def test_slayer_kill_events(tmp_path):
    """Slayer to five in twenty seconds: each player gets Slayer's opening announcement as
    its machine becomes ready (K c_kill_scoring_engine::on_player_ready);
    the kill is a general kill event caused by the host's player on the
    joiner's (K game_engine_player_death), which the host shows as "You
    killed" and the joiner as "You were killed by" (K
    game_engine_event_find_response: the audience of each response); the
    killer takes the lead (K game_engine_send_lead_events: the joiner, tied
    first before, loses it), the victim hears the respawn countdown (K
    game_engine_update_player_respawn: at three, two and one seconds, then
    respawning), the clock warns at ten seconds and runs out (time_up),
    the round ends (K game_engine_request_round_end: round_end, as the
    finish countdown hasn't started) and the game is over (K
    multiplayer_match_transitions.cpp: game_over once). Both machines send
    the same events at the same game times."""
    host_text, report = game.play(tmp_path, 1100, {"HALO_H2_ENGINE_SCORE_LIMIT": "5", "HALO_H2_ENGINE_TIME_LIMIT": "20"})
    # the peer's log (the first of its copies)
    peer_text = next(t for t in (p.read_text(errors="replace") for p in sorted((tmp_path / "peer").rglob("*.log")))
                     if "halo2 game events:" in t)
    host_events, peer_events = sent(host_text), sent(peer_text)
    assert host_events and host_events == peer_events, report
    kinds = [(e[1], e[2]) for e in host_events]
    # the openings, one to each player
    openings = [e for e in host_events if (e[1], e[2]) == (SLAYER, 0)]
    assert sorted(e[3] for e in openings) == [0, 1], report
    # the kill: cause 0 (team 0), effect 1 (team 1)
    kills = [e for e in host_events if (e[1], e[2]) == (GENERAL, KILL)]
    assert len(kills) == 1 and kills[0][4:8] == (0, 0, 1, 1), report
    assert (GENERAL, TOOK_LEAD) in kinds, report
    lead = [e for e in host_events if (e[1], e[2]) == (GENERAL, TOOK_LEAD)][0]
    # (the next tick's K game_engine_refresh_round_leaders: the rules run
    # before the objects, whose damage made the kill)
    assert lead[4] == 0 and lead[0] == kills[0][0] + 1, report
    lost = [e for e in host_events if (e[1], e[2]) == (GENERAL, LOST_LEAD)]
    assert lost and lost[0][4] == 1 and lost[0][0] == lead[0], report
    # the victim's respawn: three countdowns and the respawn, to and about player 1
    respawns = [e for e in host_events if (e[1], e[2]) in ((GENERAL, RESPAWN_COUNTDOWN), (GENERAL, RESPAWNING))]
    assert [e[2] for e in respawns] == [RESPAWN_COUNTDOWN] * 3 + [RESPAWNING], report
    assert all(e[3] == 1 and e[4] == 1 for e in respawns), report
    assert [b[0] - a[0] for a, b in zip(respawns, respawns[1:])] == [30, 30, 29], report
    assert (GENERAL, TEN_SECONDS) in kinds and (GENERAL, TIME_UP) in kinds, report
    # time up, then the game's end; the round's end isn't announced once the
    # finish countdown has started (K game_engine_request_round_end)
    assert kinds.index((GENERAL, TIME_UP)) < kinds.index((GENERAL, GAME_OVER)), report
    assert kinds.count((GENERAL, GAME_OVER)) == 1 and (GENERAL, ROUND_END) not in kinds, report
    # each machine shows its own player's text
    host_shown, peer_shown = shown(host_text), shown(peer_text)
    assert [s[2] for s in host_shown] == ["Slayer", "You killed Lab 2", "You took the lead!", "10 seconds remaining",
                                          "Game over"], report
    assert all(s[1] == 0 for s in host_shown) and all(s[1] == 1 for s in peer_shown), report
    assert [s[2] for s in peer_shown] == ["Slayer", "You were killed by Lab 1", "You lost the lead", "Lab 1 took the lead!", "",
                                          "10 seconds remaining", "", "", "", "Game over"], report
    # the respawn's countdown is the announcer's beep alone (no text)
    assert [s[4] for s in peer_shown if s[0] in (e[0] for e in respawns)] == [1733, 1733, 1733, 4029], report
    # the game over's response has the announcer's sound (the mulg's sounds)
    summary = SUMMARY.search(host_text)
    assert summary, report
    assert int(summary.group(1)) == len(host_events), report
    # the announcer's sounds asked for (the game over's and the others'; the
    # kill's response has none on Lockout)
    assert int(summary.group(6)) == 4 and int(summary.group(7)) == 4, report


TERRITORIES = 9
TERRITORY_START, TEAM_CAPTURED, TEAM_LOST = 0, 4, 5
TEAM_TOOK_LEAD, TEAM_LOST_LEAD = 26, 28


def test_territories_events(tmp_path):
    """Team Territories on Midship, played as test_halo2_engine_game.py's
    capture and neutralize: the host's player captures the center (K
    territory_set_holder: team_captured, naming territory 0), its team takes
    the lead; when it walks out, the joiner's team neutralizes it (the
    host's team lost it: team_lost, the effect the old holder) and captures
    it. The event text names the territory from the scenario's territory
    strings (K c_territories_game_engine::get_event_token_text:
    #territory_name, string id 0x1a0006c5 on), and each machine shows its
    own team's side of it."""
    host_text, report = game.play(tmp_path, 1000, {"HALO_H2_ENGINE": "midship", "HALO_H2_ENGINE_GAME_TYPE": "8", "HALO_H2_ENGINE_TEAMS": "1",
                                                   "HALO_H2_ENGINE_SCORE_LIMIT": "100", "HALO_H2_ENGINE_TIME_LIMIT": "120",
                                                   "HALO_H2_NET_LAB_GAME_ID": "0", "HALO_H2_NET_LAB_SEED": "1"},
                                  {"HALO_H2_ENGINE_INPUT": "60 hill 1 0 0 0 0;540 0 0 0 0 0 0;60 1.571 0 1 0 0 0;1000 0 0 0 0 0 0",
                                   "HALO_H2_NET_TEAM": "0"},
                                  {"HALO_H2_ENGINE_INPUT": "175 -0.137 0 1 0 0 0;1500 0 0 0 0 0 0", "HALO_H2_NET_TEAM": "1"})
    peer_text = next(t for t in (p.read_text(errors="replace") for p in sorted((tmp_path / "peer").rglob("*.log")))
                     if "halo2 game events:" in t)
    host_events, peer_events = sent(host_text), sent(peer_text)
    assert host_events and host_events == peer_events, report
    kinds = [(e[1], e[2]) for e in host_events]
    assert sorted(e[3] for e in host_events if (e[1], e[2]) == (TERRITORIES, TERRITORY_START)) == [0, 1], report
    captures = [e for e in host_events if (e[1], e[2]) == (TERRITORIES, TEAM_CAPTURED)]
    losses = [e for e in host_events if (e[1], e[2]) == (TERRITORIES, TEAM_LOST)]
    # captured by player 0 (team 0), lost by it to no one (the neutralization), captured by player 1 (team 1)
    assert [(e[4], e[5], e[9]) for e in captures] == [(0, 0, 0), (1, 1, 0)], report
    assert [(e[4], e[6], e[7], e[9]) for e in losses] == [(-1, 0, 0, 0)], report
    assert captures[0][0] < losses[0][0] < captures[1][0], report
    assert (GENERAL, TEAM_TOOK_LEAD) in kinds, report
    host_shown, peer_shown = [s[2] for s in shown(host_text)], [s[2] for s in shown(peer_text)]
    assert "You control the center" in host_shown and "You lost the center" in host_shown, report
    assert "Blue Team controls the center" in host_shown, report
    assert "Red Team controls the center" in peer_shown and "Your team lost the lead" in peer_shown, report
