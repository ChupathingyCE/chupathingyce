"""Bots and a Halo 3 turret they find no way up to (#3842).

On Valhalla the machine gun turret sits on its rock. A bot going for it from
the low ground south of it got a search that ended under the rock, and stood
there jumping at the rock's face until its 25 s for a vehicle ran out; the
next bot did the same. port/common/modes/mpbots/game/mpbots.c now gives such a turret up as
soon as the search says there is no way to it (its search finished, not out
of room), and leaves it be 30 s; and a bot that comes no nearer in 4 s, nor
walks 2 units, below the turret gives it up too - on a Halo 3 level only, so Halo 1 games
(Custom Edition gun towers) are as before.

These read the source."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BOTS = (ROOT / "port/common/modes/mpbots/game/mpbots.c").read_text(encoding="latin-1")


def search_take():
    start = BOTS.index("static void mpbots_search_take(struct mpbots_bot *bot, boolean alive)\n{")
    return BOTS[start:BOTS.index("\n}\n", start)]


def test_a_turret_with_no_way_up_is_given_up():
    body = search_take()
    start = body.index("bot->goal_kind == _mpbots_goal_vehicle && bot->vehicle_turret && !reached")
    rule = body[start:body.index("}", start)]
    for text in ("state->heap_count <= 1", "state->node_count < PATH_NODE_LIST_SIZE", "halo3_mode_active()",
                 "mpbots_vehicle_avoid(bot, bot->vehicle_index, TICKS_PER_SECOND * 30)", "mpbots_vehicle_forget(bot)"):
        assert text in rule, text


def test_the_rule_comes_before_the_path_is_followed():
    body = search_take()
    assert body.index("bot->vehicle_turret && !reached") < body.index("bot->path_tick = game_time_get();\n")


def approach():
    start = BOTS.index("static void mpbots_vehicle_approach(struct mpbots_bot *bot, struct mpbots_tick *tick)\n{")
    return BOTS[start:BOTS.index("\n}\n", start)]


def test_a_bot_stuck_below_a_turret_gives_it_up():
    body = approach()
    start = body.index("if (bot->vehicle_turret && halo3_mode_active())")
    rule = body[start:body.index("distance = mpbots_distance2d(target, position);", start)]
    for text in ("away < bot->vehicle_near_distance - 0.5f", "mpbots_distance2d(&bot->vehicle_near_point, position) > 2.0f",
                 "now - bot->vehicle_near_tick > TICKS_PER_SECOND * 4", "target->z - position->z > 1.5f",
                 "mpbots_vehicle_avoid(bot, bot->vehicle_index, TICKS_PER_SECOND * 30)"):
        assert text in rule, text
    # (each new vehicle goal starts its own watch)
    assert BOTS.count("bot->vehicle_near_tick = 0;") == 2
