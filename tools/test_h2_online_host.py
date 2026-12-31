"""Halo 2's online menu has a way to host a game (port/linux/game/halo2/
h2_menu.c):

- XBOX LIVE > ONLINE GAMES lists a HOST GAME row under the listed games, on
  both sets of files (the Xbox's AVAILABLE GAMES and MCC's LIVE GAME
  BROWSER are the same screen in its online mode);
- HOST GAME opens the game select and map, then the one host flow Create
  Party and System Link use (network_test_request): no second host code;
- that game goes on the game list while its party is Open and
  network.host_public allows it; Create Party's and System Link's games
  never do, and every game hosted here starts off the list.

These read the source."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MENU = ROOT / "port" / "linux" / "game" / "halo2" / "h2_menu.c"


def source():
    return MENU.read_text(encoding="latin-1")


def function(text, name):
    """a static function's body, from its signature to its closing brace"""
    start = re.search(r"\nstatic [^\n]*\b" + re.escape(name) + r"\([^;{]*\)\n\{", text)
    assert start, name
    end = text.index("\n}\n", start.end())
    return text[start.end():end]


def test_online_games_lists_host_game():
    fill = function(source(), "h2_menu_squad_online_fill")
    host = fill.index('"delta_host"')
    assert 'N_("HOST GAME")' in fill
    # under the listed games, before matchmaking and friends
    assert fill.index("h2_menu_squad_online.count; k++") < host
    assert host < fill.index('"delta_quickmatch"') < fill.index('"delta_friends"')
    # a row with no game behind it (so A on it is never a join)
    assert "h2_menu_squad_row_clear(rows)" in fill[host:fill.index('"delta_quickmatch"')]


def test_host_game_reaches_the_host_flow():
    text = source()
    choose = function(text, "h2_menu_squad_choose")
    branch = choose[choose.index('"delta_host"'):choose.index("return;", choose.index('"delta_host"'))]
    assert "h2_menu.game_kind = 2" in branch
    assert "h2_menu.host_listed = TRUE" in branch
    assert "h2_menu_open(H2_MENU_SCREEN_GAME_SELECT)" in branch
    # its row is taken before a game row's join
    assert choose.index('"delta_host"') < choose.index("p2p_lobby_join")
    # the map select hosts through the one host flow, off the list first
    pick = text[text.index("case H2_MENU_SCREEN_MAP_SELECT:"):]
    pick = pick[:pick.index("return;")]
    assert pick.index("h2_menu_host_listing_set(FALSE)") < pick.index("network_test_request(")


def test_only_host_game_is_listed():
    text = source()
    update = function(text, "h2_menu_host_listing_update")
    for need in ("h2_menu.host_listed", "h2_menu.game_kind == 2", "global_network_game_server_get()",
                 "lobby_privacy == DELTA_LOBBY_OPEN", 'config_boolean("network.host_public")'):
        assert need in update, need
    setter = function(text, "h2_menu_host_listing_set")
    assert "p2p_set_hosting_public(listed)" in setter
    # Create Party (the XBOX LIVE row) and System Link's Create New Game host unlisted
    opens = text[text.index("if (h2_menu_opens[k].opens == H2_MENU_SCREEN_GAME_SELECT)"):]
    assert "h2_menu.host_listed = FALSE" in opens[:opens.index("}")]
    choose = function(text, "h2_menu_squad_choose")
    system_link = choose[choose.index("h2_menu.game_kind = 1"):]
    assert "h2_menu.host_listed = FALSE" in system_link[:system_link.index("return;")]
    # the hosted lobby keeps the listing in step with its privacy each frame
    assert "h2_menu_host_listing_update();" in text
