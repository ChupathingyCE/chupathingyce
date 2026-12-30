"""A client throws the grenades of other players and of the AI that it missed.

No grenade is sent between machines: a client's copy of another player's
unit throws its own from the relayed button, and only if it carries one.
The host's count, one less after the throw, could come before the button,
so a player's last grenade of a type was never seen on a client; a lost
packet did the same. An AI unit's throw is a flag of one tick, sent once.

Now a count of another player's grenades one less than the host said
before, with no throw on the client to account for it, starts the throw
there (network_objects.c's network_objects_client_grenade_count, for the
two grenade types and MCC's two more), and an AI unit's throw goes in a few
entries and is tried for a few ticks (network_actors.c). No message
changes. The source is read for the rules; no game assets."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OBJECTS = (ROOT / "port/linux/game/network_objects.c").read_text(encoding="latin-1")
ACTORS = (ROOT / "port/linux/game/network_actors.c").read_text(encoding="latin-1")
MCC = (ROOT / "port/common/mcc/game/mcc_network.c").read_text(encoding="latin-1")
UNITS = (ROOT / "source/units/units.c").read_text(encoding="latin-1")


def body(text, start, end="\n}\n"):
    at = text.index(start)
    return text[at:text.index(end, at)]


def test_a_throw_begun_here_is_noted():
    begin = body(UNITS, "boolean unit_throw_grenade_begin(")
    wind_up = begin.index("_unit_grenade_throw_wind_up;")
    note = begin.index("network_objects_note_grenade_throw(unit_index, unit->unit.current_grenade_index);")
    assert wind_up < note
    noted = body(OBJECTS, "void network_objects_note_grenade_throw(")
    assert "!network_game_distributed_client()" in noted
    assert "grenades->throw_times[grenade_type] = game_time_get();" in noted


def test_one_less_with_no_throw_here_is_a_missed_throw():
    count = body(OBJECTS, "short network_objects_client_grenade_count(")
    # only another player's unit, and only one fewer than the host said before
    assert "unit->unit.player_index == NONE" in count
    assert "if (host_count == NONE || count >= host_count)" in count
    assert "if (count != host_count - 1)" in count
    # no throw here within GRENADE_THROW_TICKS: thrown now
    assert "game_time_get() - throw_time > GRENADE_THROW_TICKS" in count
    assert "unit_throw_grenade_begin(unit_index, NULL)" in count
    # not with the weapons changed too, mid-throw, or for a zombie
    assert "!may_have_thrown" in count
    assert "unit->unit.grenade_throw_state != _unit_grenade_throw_idle" in count
    assert "NETWORK_RULES_INFECTION_ZOMBIE" in count
    # the grenade is the hand's to take while it winds up, a repeated count too
    assert "grenades->counted_type = grenade_type;" in count
    assert "return count + 1;" in count


def test_every_count_of_another_players_grenades_goes_through_it():
    apply = body(OBJECTS, "static void distributed_client_apply_inventory(")
    assert "same_weapons = FALSE;" in apply
    assert ("count = (char)network_objects_client_grenade_count(inventory->unit_index, grenade_type, count, "
            "same_weapons);") in apply
    take = body(MCC, "static void mcc_network_take_counts(")
    assert "network_objects_client_grenade_count(unit_index, (short)(type + 2), host_count, TRUE)" in take
    assert "mcc_grenades_set(unit_index, (short)(type + 2), host_count);" in take


def test_mcc_counts_go_again_on_a_change():
    due = body(MCC, "static boolean mcc_network_next_due(")
    assert "previous->repeats = MCC_NETWORK_INVENTORY_REPEATS + 1;" in due
    assert "if (previous->repeats > 0) previous->repeats--;" in due


def test_an_ai_throw_is_repeated_and_held():
    host = body(ACTORS, "void network_actors_host_tick(")
    assert "actor->throw_sends = IMPULSE_REPEAT_TICKS;" in host
    assert "SET_FLAG(states[state_count].control_flags, _unit_control_throw_grenade_bit, TRUE);" in host
    drive = body(ACTORS, "void network_actors_drive(")
    assert "now - actor->throw_time >= THROW_HELD_TICKS" in drive
    # (the flag is the held throw's alone: a stale one in the last control is cleared)
    assert "SET_FLAG(control.control_flags, _unit_control_throw_grenade_bit, actor->throw_time != NONE);" in drive
    assert "unit_control(actor->unit_index, &control);" in drive
