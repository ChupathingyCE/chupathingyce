"""Halo 3 mode's host migration (port/linux/game/halo2/h3_host_migration.c):
with network.host_migration on, a player-hosted Halo 3 game goes on when its
host leaves. The host keeps an order of the clients that offered to take the
game over and sends it with their addresses (the roster); when the host is
gone the first in the order becomes the host of the game it is already
running, and the others move their connections to it and get the game's
state the way a late joiner does.

Off by default, Halo 3 levels in Halo 3 mode alone, never a dedicated
server: with the setting off no machine sends the kind, and a client that
loses its host leaves the game as it always did.

These read the source. tools/h2_loopback_match.py plays the match."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME = ROOT / "port" / "linux" / "game"
MIGRATION = GAME / "halo2" / "h3_host_migration.c"
DISTRIBUTED = GAME / "network_distributed.c"
SOURCE = ROOT / "source"


def read(path):
    return path.read_text(encoding="utf-8", errors="replace")


def function(text, start):
    body = text[text.index(start):]
    return body[:body.index("\n}\n")]


def define(name):
    return int(re.search(r"\b%s = (\d+)," % name, read(MIGRATION)).group(1))


def test_the_setting_is_off_by_default():
    row = re.search(r'\{[^{}]*"network\.host_migration"[^{}]*\}', read(ROOT / "port" / "linux" / "src" / "port_config.c")).group(0)
    assert "HALO_NET_HOST_MIGRATION" in row and '"false"' in row
    assert "network.host_migration" in read(ROOT / "docs" / "settings.md")


def test_it_is_halo_3_levels_in_halo_3_mode_and_never_a_dedicated_server():
    on = function(read(MIGRATION), "static boolean h3hm_on(void)")
    for need in ("halo3_mode_active()", "h3_level_direct_loaded()", "!dedicated_server_active()",
                 'config_boolean("network.host_migration")'):
        assert need in on


def test_every_way_in_asks_the_setting_or_the_mode():
    text = read(MIGRATION)
    assert "!h3hm_on()" in function(text, "void h3_host_migration_host_tick(void)")
    assert "!h3hm_on()" in function(text, "boolean h3_host_migration_host_lost(void)")
    handle = function(text, "void h3_host_migration_handle(")
    assert "!halo3_mode_active() || !h3_level_direct_loaded()" in handle
    # (a client with the setting off hears the roster and offers nothing)
    assert "if (h3hm_on() && own_order == H3HM_NOT_IN_ORDER" in handle
    rejoin = function(text, "boolean h3_host_migration_rejoin_message(")
    assert "!halo3_mode_active() || !h3_level_direct_loaded()" in rejoin and "!h3hm_on()" in rejoin
    # (a client's tick does nothing unless this machine is moving, which only a lost host with the setting on starts)
    assert "if (h3hm.state != _h3hm_moving)\n\t\treturn;" in function(text, "void h3_host_migration_client_tick(void)")


def test_it_is_a_kind_of_the_modes_alone():
    kinds = function(read(GAME / "halo2" / "h2_net_kinds.c"), "boolean h2_net_kind(int type)")
    assert "case _distributed_message_h3_host_migration:" in kinds
    assert "_distributed_message_h3_host_migration = 63," in read(GAME / "network_distributed.h")


def test_the_layout_is_whole_entries():
    assert define("H3HM_ENTRY_SIZE") == 16
    # (the rejoin: the 8-byte header, "H3HM", version, machine, two zero bytes, the 8-byte key)
    assert define("H3HM_REJOIN_SIZE") == 24
    rejoin = function(read(MIGRATION), "static boolean h3hm_send_rejoin(long machine_index)")
    assert 'memcpy(&message.bytes[8], "H3HM", 4);' in rejoin and "memcpy(&message.bytes[16], h3hm.key" in rejoin


def test_the_order_is_those_that_offered_and_have_the_game():
    tick = function(read(MIGRATION), "void h3_host_migration_host_tick(void)")
    assert "!h3hm.offered[machine_index] || !network_distributed_machine_is_ready(machine_index)" in tick
    assert "trip / H3HM_ROUND_TRIP_STEP" in tick
    # (a split-screen game of one machine has no order)
    assert "network_game_is_splitscreen_local()" in tick


def test_a_lost_host_is_told_from_a_refused_join():
    lost = function(read(MIGRATION), "boolean h3_host_migration_host_lost(void)")
    assert "global_network_game_server_get()" in lost and "!game_in_progress()" in lost
    assert "!h3hm_roster_usable()" in lost
    refused = lost[lost.index("if (error == H3HM_ERROR_FAILED_TO_JOIN)"):]
    assert refused.index("display_error_when_main_menu_loaded(error);") < refused.index("return FALSE;")
    main = read(SOURCE / "main" / "main.c")
    assert ("if (!network_game_client_start_frame() "
            "HALO2(&& !(h3_level_direct_loaded() && h3_host_migration_host_lost())))") in main


def test_the_new_host_takes_the_game_it_is_running():
    take = function(read(MIGRATION), "static boolean h3hm_take_over(void)")
    order = ["create_global_network_game_server()", "update_server_port_take_over()",
             "network_game_server_port_adopt_game(game, update_number)",
             "game_connection_set(_game_connection_network_server);", "network_distributed_take_over();",
             "network_game_client_port_move_to_host(IPV4_LOOPBACK_ADDRESS"]
    places = [take.index(step) for step in order]
    assert places == sorted(places)
    # (a late joiner's state goes to every machine: a boundary of the next epoch)
    over = function(read(DISTRIBUTED), "void network_distributed_take_over(")
    assert "network_objects_take_over();" in over
    queues = function(read(SOURCE / "game" / "player_queues_new.c"), "long update_server_port_take_over(")
    assert "next_update_number_to_build" in queues and "latest_update_number_received" in queues


def test_a_rejoin_needs_the_games_key_and_a_place_that_is_waited_for():
    rejoin = function(read(MIGRATION), "boolean h3_host_migration_rejoin_message(")
    for need in ("h3hm.state != _h3hm_gathering", "bytes[12] != H3HM_VERSION", "!h3hm.key_known",
                 "memcmp(&bytes[16], h3hm.key, sizeof(h3hm.key))", "machine_index >= HALO_PORT_MAXIMUM_NETWORK_MACHINES",
                 "!h3hm.expected[machine_index]"):
        assert need in rejoin
    # (any other message from a connection that has not joined: unread, as before)
    assert rejoin.index("return TRUE;") < rejoin.index("machine_index = bytes[13];")
    handler = read(SOURCE / "networking" / "network_server_message_handler.c")
    assert ("HALO2(if (h3_level_direct_loaded() && "
            "!network_game_server_client_machine_is_joined_to_game(server, machine))") in handler


def test_those_that_do_not_come_leave_the_game():
    gather = function(read(MIGRATION), "static void h3hm_gather_tick(void)\n{")
    assert "index != h3hm.old_host_machine_index" in gather and "H3HM_REJOIN_WAIT" in gather
    assert "network_game_server_port_remove_virtual_machine(index);" in gather
    client = function(read(MIGRATION), "void h3_host_migration_client_tick(void)")
    assert "H3HM_ANSWER_WAIT" in client and "network_game_abort();" in client
