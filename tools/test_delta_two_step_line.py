"""Two-step sign-in in the game's Delta Profile (port/linux/src/delta_profile.c,
port/linux/game/profile_screen.c): optional since 12-31, so

- /v1/game/profile's "two_step" is read, and an older site's answer without
  it reads as "not said" (no line);
- the overview shows one quiet line while it is off, naming example apps,
  and nothing in the game waits on it.

Needs a C compiler; no game assets.
"""

import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "port" / "linux" / "src"
SERVICES = SRC / "delta_services"
INCLUDE = ROOT / "port" / "linux" / "include"
GAME = ROOT / "port" / "linux" / "game"

PROGRAM = r"""
#include "delta_profile.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, text) do { if (!(condition)) { printf("FAIL: %s\n", text); failures++; } } while (0)

int main(void)
{
	struct delta_profile profile;

	CHECK(delta_profile_parse("{\"linked\": true, \"handle\": \"tex\", \"display\": \"Tex\", \"two_step\": false}", &profile),
		"an answer with two_step off parses");
	CHECK(profile.has_two_step && !profile.two_step, "off, and said");
	CHECK(delta_profile_parse("{\"linked\": true, \"handle\": \"tex\", \"display\": \"Tex\", \"two_step\": true}", &profile),
		"an answer with two_step on parses");
	CHECK(profile.has_two_step && profile.two_step, "on");
	CHECK(delta_profile_parse("{\"linked\": true, \"handle\": \"tex\", \"display\": \"Tex\"}", &profile),
		"an older site's answer parses");
	CHECK(!profile.has_two_step, "an older site says nothing: no line");
	return failures ? 1 : 0;
}
"""


def compiler():
    found = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not found:
        pytest.skip("no C compiler")
    return found


SOURCES = [SERVICES / "delta_services.c", SERVICES / "delta_titles.c", SERVICES / "delta_identity.c",
           SERVICES / "delta_social.c", SERVICES / "delta_presence.c", SRC / "social.c", SRC / "discord_activity.c",
           SRC / "delta_profile.c"]


def test_the_answer_says_whether_two_step_is_on(tmp_path):
    shutil.copy(INCLUDE / "titles.h", tmp_path / "titles.h")
    source = tmp_path / "two_step_check.c"
    source.write_text(PROGRAM, encoding="utf-8")
    binary = tmp_path / "two_step_check"
    subprocess.run([compiler(), "-std=gnu11", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Werror", "-DHALO_GAME_BROWSER",
                    f"-I{tmp_path}", f"-I{SERVICES}", f"-I{SRC}", "-o", str(binary), str(source)]
                   + [str(path) for path in SOURCES], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout


def test_the_overview_reminds_and_never_blocks():
    screen = (GAME / "profile_screen.c").read_text(encoding="utf-8")
    line = screen.split("#define PROFILE_TWO_STEP_LINE ")[1].split("\n\n")[0]
    words = "".join(part for part in line.split('"')[1::2])
    assert words == ("Turn on two-step sign-in on the site to protect your account. "
                     "Use an app like Authy, Google Authenticator or Microsoft Authenticator.")
    # (one quiet line, only while the site says it is off)
    assert "if (profile->has_two_step && !profile->two_step)\n\t\tcount = add_line(lines, count, maximum, _profile_line_dim," in screen
    # (and nothing else in the game reads it: no gate)
    readers = [path for path in (ROOT / "port").rglob("*.c") if "two_step" in path.read_text(encoding="utf-8", errors="replace")]
    assert sorted(path.name for path in readers) == ["delta_profile.c", "profile_screen.c"]
