"""Halo 2 effects' accelerations (port/linux/game/halo2/h2_effects.c,
h2_particle_styles.c, h2_vehicle_physics.c; source/effects/effects.c).

Halo 2 pushes an effect's object at every acceleration of the event that
is on, at every place of the acceleration's location, each update the
event is on: effect_apply_accelerations in kirklandsig/halo2-decompiled
3768648, src/effects/effect_instances.cpp:2404-2457 (@0x179fb0), called from the
event's update at :2164. The builder kept two locations of the last entry's
value, and effects.c never called its hook. Now every entry is in the
level's table (each event's in a row: its first and count at the event's
unused018) and effects.c calls the hook each update the event is on.

On shipped maps: Ascension's Banshee death (3 at once, each its own), the
Ghost's dying and damage (2 each), the Scorpion's and the Wraith's shots.

The level's table is compiled from the source and run here. The rest is
read from the source. The map test needs Ascension (Xbox, ~/halo-maps or
HALO_MAP_ROOT) and skips without it.
"""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
HALO2 = ROOT / "port" / "linux" / "game" / "halo2"
EFFECTS = HALO2 / "h2_effects.c"
STYLES = HALO2.parents[2] / "common" / "ark" / "h2_particle_styles.c"
STYLES_H = HALO2.parents[2] / "common" / "ark" / "h2_particle_styles.h"
PHYSICS = HALO2.parents[2] / "common" / "ark" / "h2_vehicle_physics.c"
WRECKS = HALO2 / "h2_vehicle_wrecks.c"
ENGINE = ROOT / "source" / "effects" / "effects.c"
sys.path.insert(0, str(Path(__file__).resolve().parent))

MAP_ROOT = Path(os.environ.get("HALO_MAP_ROOT", Path.home() / "halo-maps"))
ASCENSION = MAP_ROOT / "maps_halo2_xbox" / "ascension.map"


def read(path):
    return path.read_text(errors="replace")


def c_function(text, name):
    match = re.search(r"^(?:H2_ALIGN )?(?:static )?[a-z][^;\n(]*\b" + name + r"\((?:[^;{]*?)\)\s*\n\{", text, re.M | re.S)
    assert match, name
    return text[match.start():text.index("\n}\n", match.end()) + 3]


HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define H2_MAKE_STATE(block)
@STRUCT@
enum { H2_EFFECT_ACCELERATIONS = @MOST@ };
#define H2_EFFECT_ACCELERATION_MARK (('h' << 24) | ('2' << 16) | ('a' << 8) | 'c')
@TABLE@
@SET@
@ENTRY@

int main(int count, char **arguments)
{
	/* (arguments: "N" sets a table of N, entry k's location k and acceleration k / 4; then "mark first count n" looks
	up an event's n-th) */
	static struct h2_effect_acceleration entries[@MOST@ + 8];
	long n = atol(arguments[1]), i;

	for (i = 0; i < n && i < (long)(sizeof(entries) / sizeof(entries[0])); i++)
	{
		entries[i].location = (short)i;
		entries[i].h2_event = 0;
		entries[i].acceleration = (float)i / 4.0f;
		entries[i].inner_cone = 0.0f;
		entries[i].outer_cone = 1.0f;
	}
	h2_effect_accelerations_set(entries, n);
	for (i = 2; i + 3 < count; i += 4)
	{
		unsigned int words[3];
		short location, h2_event;
		float acceleration, inner, outer;

		words[0] = (unsigned int)strtoul(arguments[i], NULL, 0);
		words[1] = (unsigned int)atol(arguments[i + 1]);
		words[2] = (unsigned int)atol(arguments[i + 2]);
		if (h2_effect_acceleration_entry(words, atoi(arguments[i + 3]), &location, &acceleration, &inner, &outer, &h2_event))
			printf("%d:%.2f\n", (int)location, acceleration);
		else
			printf("-\n");
	}
	return 0;
}
"""

MARK = str(0x68326163)


@pytest.fixture(scope="module")
def table(tmp_path_factory):
    compiler = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
    if not compiler:
        pytest.skip("no C compiler")
    styles, header = read(STYLES), read(STYLES_H)
    most = re.search(r"H2_EFFECT_ACCELERATIONS = (\d+),", header).group(1)
    start = header.index("struct h2_effect_acceleration\n{")
    structure = header[start:header.index("};", start) + 2]
    start = styles.index("static struct\n{\n\tstruct h2_effect_acceleration entries[H2_EFFECT_ACCELERATIONS];")
    block = styles[start:styles.index("H2_MAKE_STATE(effect_accelerations);", start)]
    text = (HARNESS.replace("@STRUCT@", structure).replace("@MOST@", most).replace("@TABLE@", block)
            .replace("@SET@", c_function(styles, "h2_effect_accelerations_set"))
            .replace("@ENTRY@", c_function(styles, "h2_effect_acceleration_entry")))
    folder = tmp_path_factory.mktemp("accelerations")
    (folder / "harness.c").write_text(text)
    subprocess.run([compiler, "-std=gnu99", "-o", str(folder / "harness"), str(folder / "harness.c")], check=True)

    def run(*arguments):
        return subprocess.run([str(folder / "harness")] + [str(a) for a in arguments], capture_output=True, text=True,
                              check=True).stdout.split()

    return run, int(most)


def test_an_event_gives_each_of_its_own(table):
    run, _ = table
    # (an event of three from the fourth: each its own location and value, none past them)
    out = run(10, MARK, 4, 3, 0, MARK, 4, 3, 1, MARK, 4, 3, 2, MARK, 4, 3, 3)
    assert out == ["4:1.00", "5:1.25", "6:1.50", "-"]


def test_no_mark_or_past_the_table_is_none(table):
    run, most = table
    assert run(10, "0", 0, 1, 0, MARK, 9, 2, 1, MARK, 0, 1, -1) == ["-", "-", "-"]
    # (the table holds its most and no more)
    out = run(most + 5, MARK, most - 1, 1, 0, MARK, most, 1, 0)
    assert out == ["%d:%.2f" % (most - 1, (most - 1) / 4.0), "-"]


def test_the_builder_reads_every_one():
    text = read(EFFECTS)
    reader = c_function(text, "h2fx_accelerations_read")
    assert "for (q = 0; q < count && h2fx.acceleration_count < H2_EFFECT_ACCELERATIONS; q++)" in reader
    assert "o->acceleration_count++;" in reader
    assert "acceleration_count && q < 2" not in text and "acceleration_location" not in text
    write = c_function(text, "h2_effects_write")
    assert "h2_effect_accelerations_set(h2fx.accelerations, h2fx_halo3 ? 0 : h2fx.acceleration_count);" in write
    # (the event's mark, first and count)
    assert "write32(o + 0x1C, (unsigned long)ev->acceleration_first);" in text
    assert "write32(o + 0x20, (unsigned long)ev->acceleration_count);" in text
    assert not re.search(r"acceleration_location", read(HALO2.parent / "halo3" / "h3_effects.inc"))


def test_effects_push_each_update_the_event_is_on():
    engine = read(ENGINE)
    hook = engine[engine.index("HALO2(static void effect_h2_acceleration("):engine.index("HALO2(static void effect_h3_screen_effect(")]
    assert "h2_effect_acceleration_entry(event->unused018, n," in hook
    assert "while ((instance = effect_location_get_next_instance( effect, &location_datum_index, _effect_camera_mode_third_person_only)) != NULL)" in hook
    assert "h2_vehicle_physics_effect_push(effect->object_index," in hook
    # (no longer once for a long event alone: every update in its duration)
    assert "event_duration < 0.1f" not in hook
    duration = engine[engine.index("if (TEST_FLAG(flags, _effect_in_duration_bit))"):]
    duration = duration[:duration.index("if (!event_completed)")]
    assert "HALO2(effect_h2_acceleration(effect, TAG_BLOCK_GET_ELEMENT(&definition->events, effect->event_index," in duration


def test_the_push_is_the_games_and_the_roots():
    physics = read(PHYSICS)
    push = c_function(physics, "h2_vehicle_physics_effect_push")
    assert "network_game_distributed_client()" in push
    assert "object_get_ultimate_parent(object_index)" in push
    assert "_object_dead_bit" in push
    assert "h2_vehicle_physics_push(root, point, forward, acceleration, inner_cone, outer_cone)" in push
    shared = c_function(physics, "h2_vehicle_physics_push")
    # (the game's random numbers, not rand(): every machine the same)
    assert "real_random_range(" in shared and "rand()" not in shared
    assert "/ (real)TICKS_PER_SECOND" in shared
    assert "h2_vehicle_physics_push(vehicle_index, &at, &direction, d->death_push_acceleration" in c_function(
        physics, "h2_vehicle_physics_death_push")
    assert "h2_vehicle_effect_push" not in read(WRECKS)


def test_ascensions_banshee_death_has_three_of_its_own():
    from h2_damage_table import Cache

    if not ASCENSION.exists():
        pytest.skip("no ascension.map (Xbox) in the maps folder")
    cache = Cache(str(ASCENSION))
    tag = cache.find("effe", "effects\\objects\\vehicles\\banshee\\trans_hull_destroyed_damage")
    assert tag
    count, events = cache.block(tag.address + 0x14)
    got = {}
    for k in range(count):
        n, entries = cache.block(events + 0x38 * k + 0x28)
        if n > 1:
            got[k] = [(cache.r16(entries + 0x14 * q + 4), round(cache.rf(entries + 0x14 * q + 8), 2))
                      for q in range(n)]
    assert got == {4: [(1, 0.05), (2, 0.08), (3, 0.06)], 5: [(1, 0.05), (2, 0.15), (3, 0.09)],
                   6: [(1, 0.28), (2, 0.32), (3, 0.2)]}
