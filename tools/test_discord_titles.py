"""Discord's activity by title (port/linux/src/discord_activity.c).

- Halo 1's activity is as it was: "Team Slayer on Blood Gulch", its map's
  picture, its Join;
- another title says itself first ("Halo 2 · Team Slayer on Lockout",
  "Stubbs the Zombie · Punchbowl", "Shadowrun · <game type> on <map>"),
  shows the logo with the title as its hover text, never a Halo map's or
  game type's picture;
- a Join only for a title whose games take one (Shadowrun's, not Project
  Ark's or Stubbs's);
- every title shows as Chupathingy's application until one of its own is
  set (NULL: discord.application_id's).

Needs a C compiler; no game assets.
"""

import json
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent

PROGRAM = r"""
#include "discord_activity.h"
#include "titles.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
	struct discord_activity_game game;
	struct discord_activity_options options;
	char json[DISCORD_ACTIVITY_JSON_SIZE];
	int title = argv[1][0] - '0';

	(void)argc;
	memset(&game, 0, sizeof(game));
	memset(&options, 0, sizeof(options));
	options.presence = DISCORD_PRESENCE_FULL;
	options.show_join = 1;
	game.title = title;
	game.screen = !strcmp(argv[2], "campaign") ? DISCORD_SCREEN_CAMPAIGN :
		!strcmp(argv[2], "menus") ? DISCORD_SCREEN_MENUS : DISCORD_SCREEN_MULTIPLAYER;
	snprintf(game.map, sizeof(game.map), "%s", argv[3]);
	snprintf(game.mode_name, sizeof(game.mode_name), "%s", argv[4]);
	game.mode = DISCORD_MODE_SLAYER;
	game.teams = 1;
	game.player_count = 2;
	game.maximum_player_count = 16;
	if (discord_activity_json(json, sizeof(json), 1, 2, &game, &options, "abcd",
		"halo://join/0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef") < 0)
		return 2;
	printf("%s\n%s\n", json, discord_activity_application(title) ? "own" : "chupathingy");
	return 0;
}
"""


@pytest.fixture(scope="module")
def program(tmp_path_factory):
    cc = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
    if not cc:
        pytest.skip("no C compiler")
    folder = tmp_path_factory.mktemp("discord_titles")
    source = folder / "main.c"
    source.write_text(PROGRAM)
    built = folder / "discord_titles"
    subprocess.run([cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                    "-iquote", str(ROOT / "port" / "linux" / "include"), "-iquote", str(ROOT / "port" / "linux" / "src"),
                    str(source), str(ROOT / "port" / "linux" / "src" / "discord_activity.c"), "-o", str(built)],
                   check=True)
    return built


def activity(program, title, screen, map_name, mode_name=""):
    out = subprocess.run([str(program), str(title), screen, map_name, mode_name or ""], capture_output=True, text=True,
                         check=True).stdout.splitlines()
    return json.loads(out[0])["args"]["activity"], out[1]


def test_halo1_is_as_it_was(program):
    shown, application = activity(program, 1, "multiplayer", "bloodgulch")
    assert shown["details"] == "Team Slayer on Blood Gulch"
    assert shown["assets"]["large_image"].endswith("/maps/bloodgulch.jpg")
    assert "secrets" in shown
    assert application == "chupathingy"


def test_halo2_says_its_title_and_shows_no_halo_art(program):
    shown, application = activity(program, 2, "multiplayer", "lockout")
    assert shown["details"] == "Halo 2 · Team Slayer on Lockout"
    assert shown["assets"]["large_image"].endswith("/icon.png")
    assert shown["assets"]["large_text"] == "Halo 2"
    assert shown["assets"]["small_image"].endswith("/icon.png")
    assert "secrets" not in shown  # (Project Ark hosts no games others join yet)
    assert application == "chupathingy"


def test_a_halo_map_name_in_another_title_is_not_halos(program):
    shown, _ = activity(program, 2, "multiplayer", "bloodgulch")
    assert shown["details"] == "Halo 2 · Team Slayer on Bloodgulch"
    assert "/maps/" not in shown["assets"]["large_image"]


def test_stubbs_campaign_names_its_level(program):
    shown, _ = activity(program, 4, "campaign", "levels\\stubbs\\punchbowl\\punchbowl")
    assert shown["details"] == "Stubbs the Zombie · Punchbowl"
    assert shown["state"] == "Campaign"
    assert shown["assets"]["large_text"] == "Stubbs the Zombie"


def test_shadowrun_takes_a_join_with_its_game_type(program):
    shown, _ = activity(program, 5, "multiplayer", "levels\\test\\missionlet\\missionlet", "Extraction")
    assert shown["details"] == "Shadowrun · Extraction on Missionlet"
    assert "secrets" in shown


def test_menus(program):
    shown, _ = activity(program, 3, "menus", "")
    assert shown["details"] == "Halo 3"
    assert shown["state"] == "In menus"
    shown, _ = activity(program, 1, "menus", "")
    assert "details" not in shown
