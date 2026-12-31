"""Chupathingy's own Halo 3 front end (port/linux/game/halo2/h3_front_scene_rules.h): the background level's camera
held still while a matchmaking search is on or a game is being joined, the shot's clock held with it, and an invite's
join waiting for the level's first frames. A new view of the level can make a frame long enough, on a slow renderer,
to lose a matchmaking join (#4792: 48 s on llvmpipe, past the server's 45 s). The header is compiled with the
system's C compiler and its rules run."""
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
HALO3 = ROOT / "port" / "linux" / "game" / "halo3"

PROGRAM = r"""
#include <stdio.h>
#include "h3_front_scene_rules.h"

#define CHECK(x) do { if (!(x)) { printf("FAILED %s (line %d)\n", #x, __LINE__); failed++; } } while (0)

int main(void)
{
	int failed = 0;

	/* the camera moves (stills, shots) only with no search and no join */
	CHECK(!h3fs_rules_camera_held(0, 0));
	CHECK(h3fs_rules_camera_held(1, 0));
	CHECK(h3fs_rules_camera_held(0, 1));
	CHECK(h3fs_rules_camera_held(1, 1));
	/* this front end's level: settled only once its first frames are drawn; any other front end at once */
	CHECK(!h3fs_rules_scene_settled(1, 0));
	CHECK(!h3fs_rules_scene_settled(1, H3FS_SETTLED_FRAMES - 1));
	CHECK(h3fs_rules_scene_settled(1, H3FS_SETTLED_FRAMES));
	CHECK(h3fs_rules_scene_settled(0, 0));
	CHECK(H3FS_SETTLED_FRAMES >= 2);
	/* a held frame moves the shot's start on by its length: the shot is where it was when let go */
	CHECK(h3fs_rules_shot_at_held(1000, 0, 5000) == 1000);
	CHECK(h3fs_rules_shot_at_held(1000, 4000, 52000) == 49000);
	CHECK(h3fs_rules_shot_at_held(1000, 52000, 52000) == 1000);
	printf("%s\n", failed ? "FAILED" : "ok");
	return failed != 0;
}
"""


@pytest.mark.skipif(not shutil.which("cc"), reason="no C compiler")
def test_h3_front_scene_rules(tmp_path):
    source = tmp_path / "rules.c"
    source.write_text(PROGRAM)
    binary = tmp_path / "rules"
    subprocess.run(["cc", "-std=c99", "-Wall", "-Werror", "-I", str(HALO3), str(source), "-o", str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout
    assert result.stdout.strip() == "ok"


def test_front_end_uses_the_rules():
    """The front end holds its camera through the rules, and an invite's join waits for the level to settle."""
    scene = (HALO3 / "h3_front_scene.inc").read_text()
    net = (HALO3.parent / "halo2" / "h3_net.c").read_text()
    assert "h3fs_rules_camera_held(h3_match_busy(), h3_net_join_under_way())" in scene
    assert scene.index("h3fs_rules_camera_held(") < scene.index("if (h3fs_stills_take(now))")
    assert "h3_front_scene_settled()" in net
