"""Halo 2 and Halo 3 modes' build stamp (port/linux/game/titles/h2_net_stamp.c):
a host of those modes tells each machine that has loaded its stamp, one
number for what the level builders make and for the modes' message layouts,
and a joiner whose stamp is another leaves the game and says why. Additive: a
build before it drops the message, a Halo 1 game never carries it, and a
host before it sends none: its joiner leaves once the game has gone a while
without one, and says why.

These read the source. HALO_H2_BUILD_STAMP_TEST=<number> on one client of
tools/h2_loopback_match.py shows the refusal with one build."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME = ROOT / "port" / "linux" / "game"
STAMP = GAME / "titles" / "h2_net_stamp.c"
DISTRIBUTED = GAME / "network_distributed.c"


def read(path):
    return path.read_text(encoding="utf-8", errors="replace")


def function(text, start):
    body = text[text.index(start):]
    return body[:body.index("\n}\n")]


def test_the_stamp_is_a_number_from_1():
    assert int(re.search(r"#define H2_NET_BUILD_STAMP (\d+)", read(STAMP)).group(1)) >= 1


def test_the_host_tells_a_machine_that_has_loaded():
    text = read(DISTRIBUTED)
    ready = text[text.index("network_objects_client_asked(machine_index, header.count != 0);"):]
    ready = ready[:ready.index("case _distributed_message_damage_events:")]
    assert "HALO2(h2_net_stamp_send(machine_index);)" in ready
    send = function(read(STAMP), "void h2_net_stamp_send(long machine_index)")
    assert "!h2_net_kinds_on()" in send and "distributed_send_to_machine_reliably(" in send


def test_it_is_a_kind_of_the_modes_alone():
    kinds = function(read(GAME / "titles" / "h2_net_kinds.c"), "boolean h2_net_kind(int type)")
    assert "case _distributed_message_h2_build_stamp:" in kinds
    assert "_distributed_message_h2_build_stamp = 57," in read(GAME / "network_distributed.h")


def test_a_joiner_of_another_build_leaves_and_says_why():
    text = read(STAMP)
    handle = function(text, "void h2_net_stamp_handle(")
    # (the host's word alone, on a joiner)
    assert "machine_index != NONE" in handle and "global_network_game_server_get()" in handle
    assert "h2_net_stamp_say(theirs > mine);" in handle
    say = function(text, "static void h2_net_stamp_say(boolean newer)")
    assert "Update the game to join it." in say and "Pick another game." in say
    assert "h2_net_stamp.refused = TRUE;" in handle
    client = read(ROOT / "source" / "networking" / "network_client_manager.c")
    idle = function(client, "static boolean network_game_client_idle_ingame(\n\tstruct network_game_client *client)\n{")
    assert "h2_net_stamp_refused(started);" in idle and "_error_network_failed_to_join_game" in idle


def test_a_host_from_before_the_stamp_is_left_with_a_reason():
    text = read(STAMP)
    refused = function(text, "boolean h2_net_stamp_refused(boolean started)")
    # (a started game alone, on a joiner of the modes, and a stamp heard
    # since the last load is enough)
    assert "if (!started)" in refused and "global_network_game_server_get()" in refused
    assert "network_game_is_splitscreen_local()" in refused and "h2_net_kinds_on()" in refused
    assert "H2_NET_STAMP_WAIT" in refused and "h2_net_stamp_say(FALSE);" in refused
    assert "h2_net_stamp.heard_at = system_milliseconds() | 1;" in function(text, "void h2_net_stamp_handle(")


def test_the_host_tells_a_joiner_before_its_load():
    # (12-31: a 0.9.3c copy joined a 0.9.3a server's game in progress,
    # loaded it, spawned, and only then heard the stamp and left)
    server = read(ROOT / "source" / "networking" / "network_server_message_handler.c")
    accepted = server[server.index('"sent _message_type_server_machine_accepted message to %d"'):]
    # (after the acceptance, before the settings record and any start)
    assert accepted.index("h2_net_stamp_send_joined(machine_index);") < accepted.index(
        "network_game_server_settings_machine_joined(server, server_client_machine);")
    joined = function(read(STAMP), "void h2_net_stamp_send_joined(long machine_index)")
    assert "message.header.type = _distributed_message_h2_build_stamp;" in joined
    assert "network_distributed_share_widen(TRUE," in joined
    assert "network_distributed_server_send_to_machine_reliably(machine_index, wide," in joined
    # (the game's own send, after the load, stays: the joiners before this one)
    assert "distributed_send_to_machine_reliably(machine_index, &message, _distributed_message_h2_build_stamp" in function(
        read(STAMP), "void h2_net_stamp_send(long machine_index)")


def test_a_joiner_of_another_build_leaves_before_its_load():
    handler = read(ROOT / "source" / "networking" / "network_client_message_handler.c")
    # (read from the host's stream in the lobby alone: in a game it is the game's own message)
    assert ("network_game_client_get_state(client, NULL) == _network_game_client_state_pregame && __extension__ "
            "({ boolean h2_net_stamp_lobby_message(void const *, long); h2_net_stamp_lobby_message(message, message_size); })"
            ) in handler
    lobby = function(read(STAMP), "boolean h2_net_stamp_lobby_message(void const *message, long size)")
    assert "h2_net_stamp.early_refused = TRUE;" in lobby and "h2_net_stamp_say(theirs > mine);" in lobby
    assert "!= _distributed_message_h2_build_stamp" in lobby and "return FALSE;" in lobby
    # (the settings record, which comes first, and the start: left, nothing looked for or loaded)
    client = read(ROOT / "source" / "networking" / "network_client_manager.c")
    settings = function(client, "boolean network_game_client_game_settings_updated(")
    assert settings.index("h2_net_stamp_refused_early()") < settings.index("precaching map")
    begin = function(handler, "static boolean network_game_client_handle_message_server_begin_game(\n\tstruct network_game_client "
                     "*client,\n\tword *message,\n\tshort message_size,\n\tstruct transport_address *source_address)\n{")
    assert begin.index("h2_net_stamp_refused_early()") < begin.index("network_game_client_game_has_started(client)")
    # (each join forgets an earlier host's word)
    accepted = client[client.index("client->state = _network_game_client_state_pregame;\n\t\tHALO2("):]
    assert accepted.index("h2_net_stamp_joining();") < accepted.index("network_game_set_random_seed(")


def test_the_lists_mark_a_game_of_another_stamp():
    browser = read(ROOT / "port" / "linux" / "src" / "browser.c")
    # (the host says it in its announcement; the list's field 31 says it back)
    assert 'form_add(form, sizeof(form), "stamp", text);' in browser
    assert "/v1/games.txt?fields=31&coop=1&title=all" in browser
    parse = function(browser, "static int parse_game(char *line, struct browser_game *game)")
    assert "char *fields[31];" in parse and "game->has_stamp = 1;" in parse
    state = function(browser, "int browser_game_stamp_state(const struct browser_game *game)")
    assert "!game->has_stamp" in state and "title_current() == TITLE_HALO1" in state
    # (another version in the browser; not shown by Halo 2's and Halo 3's own lists, Quick Match's fallback too)
    assert "browser_game_stamp_state(game)" in function(browser, "int browser_game_version_state(const struct browser_game *game)")
    assert "browser_game_stamp_state(game)" in function(browser, "int browser_game_shown(const struct browser_game *game)")
    stubs = read(GAME / "titles" / "h2_port_stubs.c")
    assert "!browser_game_shown(&games[k])" in function(stubs, "void h2_menu_offline_browse(int on)")
