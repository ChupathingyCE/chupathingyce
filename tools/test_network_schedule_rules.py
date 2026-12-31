"""The host sends each client the other players and the moving objects as
seldom as keeps the error that adds to the client's copies within a pixel of
a 1920-wide view at Halo's 70 degree field of view (more often through a
zoomed view), and players out of sight as the slowest in sight
(NETCODE.md, "The schedule").

The rules are compiled from network_rules.c; the host is read for where it
asks them."""
import math
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
GAME = ROOT / "port/linux/game"
DISTRIBUTED = (GAME / "network_distributed.c").read_text(encoding="utf-8")
DISTRIBUTED_H = (GAME / "network_distributed.h").read_text(encoding="utf-8")
OBJECTS = (GAME / "network_objects.c").read_text(encoding="utf-8")
RULES_H = (GAME / "network_rules.h").read_text(encoding="utf-8")

RULES = r"""
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "port/linux/game/network_rules.h"
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static float sq(float x) { return x * x; }
int main(void)
{
	int last, d;

	/* players: every tick near, slower further off, never slower than the slowest */
	CHECK(network_rules_player_period(sq(5.0f), 1.0f) == 1);
	CHECK(network_rules_player_period(sq(13.0f), 1.0f) == 1);
	CHECK(network_rules_player_period(sq(15.0f), 1.0f) == 2);
	CHECK(network_rules_player_period(sq(20.0f), 1.0f) == 3);
	CHECK(network_rules_player_period(sq(40.0f), 1.0f) == 3);
	CHECK(network_rules_player_period(sq(45.0f), 1.0f) == 4);
	CHECK(network_rules_player_period(sq(110.0f), 1.0f) == 6);
	CHECK(network_rules_player_period(sq(160.0f), 1.0f) == 8);
	CHECK(network_rules_player_period(sq(5000.0f), 1.0f) == NETWORK_RULES_SLOWEST_PERIOD_TICKS);
	/* (the same player, the period never shorter further off) */
	for (last = 1, d = 0; d < 1000; d++)
	{
		int period = network_rules_player_period(sq((float)d), 1.0f);

		CHECK(period >= last);
		last = period;
	}
	/* a zoomed view: as if that many times nearer */
	CHECK(network_rules_player_period(sq(100.0f), 8.0f) == network_rules_player_period(sq(12.5f), 1.0f));
	CHECK(network_rules_player_period(sq(40.0f), 2.0f) == network_rules_player_period(sq(20.0f), 1.0f));
	/* (no magnification under 1, or not a number) */
	CHECK(network_rules_player_period(sq(40.0f), 0.0f) == network_rules_player_period(sq(40.0f), 1.0f));
	CHECK(network_rules_player_period(sq(40.0f), (float)NAN) == network_rules_player_period(sq(40.0f), 1.0f));
	/* objects: one tick more about every 59 world units */
	CHECK(network_rules_object_period(sq(50.0f)) == 1);
	CHECK(network_rules_object_period(sq(70.0f)) == 2);
	CHECK(network_rules_object_period(sq(130.0f)) == 3);
	CHECK(network_rules_object_period(sq(200.0f)) == 4);
	CHECK(network_rules_object_period(sq(300.0f)) == 6);
	CHECK(network_rules_object_period(sq(500.0f)) == 8);
	/* the zoomed view, to its corners: 38.8 degrees unzoomed, 5.7 at 8x */
	CHECK(network_rules_in_zoomed_view(0.80f, 1.0f, 1.0f));
	CHECK(!network_rules_in_zoomed_view(0.76f, 1.0f, 1.0f));
	CHECK(network_rules_in_zoomed_view(0.996f, 1.0f, 8.0f));
	CHECK(!network_rules_in_zoomed_view(0.993f, 1.0f, 8.0f));
	CHECK(!network_rules_in_zoomed_view(-1.0f, 1.0f, 8.0f));
	return 0;
}
"""


def test_the_rules(tmp_path):
    compiler = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not compiler:
        pytest.skip("no C compiler")
    source = tmp_path / "schedule.c"
    source.write_text(RULES)
    binary = tmp_path / "schedule"
    subprocess.run([compiler, "-std=c11", "-Wall", "-Werror", "-I", str(ROOT), str(source),
                    str(GAME / "network_rules.c"), "-o", str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout


def test_the_view_numbers():
    # (960 / tan 35 degrees, and the corner of a 16:9 view at 70 degrees across)
    pixels = float(RULES_H.split("#define NETWORK_RULES_VIEW_PIXELS_PER_RADIAN ")[1].split("f")[0])
    corner = float(RULES_H.split("#define NETWORK_RULES_VIEW_CORNER_TANGENT ")[1].split("f")[0])
    assert abs(pixels - 960.0 / math.tan(math.radians(35.0))) < 0.5
    assert abs(corner - math.tan(math.radians(35.0)) * math.hypot(1.0, 9.0 / 16.0)) < 0.0005


def test_the_host_asks_the_rules():
    start = DISTRIBUTED.index("static void distributed_host_plan_players(")
    body = DISTRIBUTED[start:DISTRIBUTED.index("\n}\n", start)]
    assert "network_rules_player_period(distance_squared, magnification)" in body
    assert "network_rules_in_zoomed_view(along, distance_squared, viewer_magnifications[index])" in body
    assert "weapon_get_zoom_magnification(" in body
    assert "HIDDEN_PLAYER_PERIOD_TICKS = NETWORK_RULES_HIDDEN_PERIOD_TICKS" in DISTRIBUTED
    start = OBJECTS.index("static short distributed_host_object_period(")
    body = OBJECTS[start:OBJECTS.index("\n}\n", start)]
    assert "network_rules_object_period(nearest)" in body
    assert "MAXIMUM_OBJECT_PERIOD_TICKS = NETWORK_RULES_SLOWEST_PERIOD_TICKS" in OBJECTS


def test_the_tolerances_keep_their_order():
    # (the host takes further than any client puts right, an older build's 3 too)
    local = float(RULES_H.split("#define NETWORK_RULES_LOCAL_CORRECTION_TOLERANCE ")[1].split("f")[0])
    accept = float(DISTRIBUTED.split("#define HOST_ACCEPT_TOLERANCE ")[1].split("f")[0])
    assert "#define LOCAL_CORRECTION_TOLERANCE NETWORK_RULES_LOCAL_CORRECTION_TOLERANCE" in DISTRIBUTED
    assert accept >= max(local, 3.0) + 3 * 0.11
    local_vehicle = float(OBJECTS.split("#define LOCAL_VEHICLE_TOLERANCE ")[1].split("f")[0])
    accept_vehicle = float(OBJECTS.split("#define HOST_VEHICLE_ACCEPT_TOLERANCE ")[1].split("f")[0])
    assert accept_vehicle >= max(local_vehicle, 4.0) + 3 * 0.23
    for name in ("HOST_BLEND_DISTANCE", "HOST_VEHICLE_BLEND_DISTANCE", "REMOTE_BLEND_DISTANCE",
                 "REMOTE_VEHICLE_BLEND_DISTANCE"):
        value = float(DISTRIBUTED_H.split("#define %s " % name)[1].split("f")[0])
        assert 0.0 < value < 5.0, name
