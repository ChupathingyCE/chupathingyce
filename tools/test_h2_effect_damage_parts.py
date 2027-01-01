"""Halo 2 effects' damage parts (port/linux/game/halo2/h2_effects.c).

An effect event's part that names a damage effect ('jpt!') is dealt as a
blast at the part's place: effect_create_part's damage case in
kirklandsig/halo2-decompiled 3768648, src/effects/effect_instances.cpp:2567-2583
(@0x17a8a0), which calls damage_apply_in_radius (src/weapons/damage.cpp:960,
@0xd6c80). The builder skipped them. Now each damage effect an effect's
parts name is made into a tag of this engine's, after the weathers, with
Halo 2's values (h2w_damage_values_write), and the part names it. This
engine's effects deal a damage part the same way (source/effects/effects.c).

On shipped maps these are the plasma pistol's, plasma rifle's and beam
rifle's overheating (a camera shake of the holder), the plasma pistol's
charge, Waterworks' crusher and 01b's hammer (shaking), and Triplicate's
train's cow catcher (500 collision damage: the train kills).

h2fx_damage_for is compiled from the source and run here. The rest is read
from the source. The map test needs Lockout (Halo 2 Xbox or MCC, in
~/halo-maps or HALO_MAP_ROOT) and skips without it.
"""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
EFFECTS = ROOT / "port" / "linux" / "game" / "halo2" / "h2_effects.c"
sys.path.insert(0, str(Path(__file__).resolve().parent))

MAP_ROOT = Path(os.environ.get("HALO_MAP_ROOT", Path.home() / "halo-maps"))
LOCKOUTS = [MAP_ROOT / "maps_halo2_xbox" / "lockout.map", MAP_ROOT / "maps_halo2_mcc" / "lockout.map"]


def source():
    return EFFECTS.read_text(errors="replace")


def function(text, name):
    match = re.search(r"^H2_ALIGN static [a-z][^;\n(]*\b" + name + r"\((?:[^;{]*?)\)\s*\n\{", text, re.M | re.S)
    assert match, name
    return text[match.start():text.index("\n}\n", match.end()) + 3]


HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define H2_ALIGN
#define TRUE 1
#define FALSE 0
#define NONE (-1)
typedef int boolean;
enum { H2FX_MAXIMUM_DAMAGES = @MAXIMUM@ };
struct h2_cache { int unused; };
struct build { struct h2_cache *cache; };
struct h2_cache_tag { unsigned long group_tag; unsigned long address; };
static struct { long damage_count; long damages[H2FX_MAXIMUM_DAMAGES]; char damage_names[H2FX_MAXIMUM_DAMAGES][64]; } h2fx;

/* (tags 0..99 damage effects, 100.. effects) */
static boolean h2_cache_tag_get(struct h2_cache const *cache, long tag, struct h2_cache_tag *t)
{
	(void)cache;
	if (tag < 0 || tag > 200)
		return FALSE;
	t->group_tag = tag < 100 ? 'jpt!' : 'effe';
	t->address = 0;
	return TRUE;
}
static char const *h2_cache_tag_name(struct h2_cache const *cache, long tag)
{
	static char name[64];

	(void)cache;
	snprintf(name, sizeof(name), "objects\\weapons\\damage_effects\\damage_%ld", tag);
	return name;
}
static char const *tag_short_name(char const *name)
{
	char const *slash = strrchr(name, '\\');

	return slash ? slash + 1 : name;
}
@FUNCTION@

int main(int count, char **arguments)
{
	struct h2_cache cache;
	struct build build;
	long i;

	build.cache = &cache;
	for (i = 1; i < count; i++)
	{
		short index = h2fx_damage_for(&build, atol(arguments[i]));

		printf("%d %s\n", (int)index, index >= 0 ? h2fx.damage_names[index] : "-");
	}
	printf("count %ld\n", h2fx.damage_count);
	return 0;
}
"""


@pytest.fixture(scope="module")
def damage_for(tmp_path_factory):
    compiler = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
    if not compiler:
        pytest.skip("no C compiler")
    text = source()
    maximum = re.search(r"H2FX_MAXIMUM_DAMAGES = (\d+),", text).group(1)
    folder = tmp_path_factory.mktemp("damage_for")
    (folder / "harness.c").write_text(HARNESS.replace("@MAXIMUM@", maximum).replace("@FUNCTION@", function(text, "h2fx_damage_for")))
    subprocess.run([compiler, "-std=gnu99", "-Wno-multichar", "-o", str(folder / "harness"), str(folder / "harness.c")], check=True)

    def run(*tags, env=None):
        environment = dict(os.environ)
        environment.pop("HALO_H2_NO_DAMAGE_PARTS", None)
        environment.update(env or {})
        out = subprocess.run([str(folder / "harness")] + [str(t) for t in tags], capture_output=True, text=True, check=True,
                             env=environment).stdout.split("\n")
        return [line for line in out if line and not line.startswith("count")], int(out[-2].split()[1])

    return run, int(maximum)


def test_each_damage_effect_is_made_once(damage_for):
    run, _ = damage_for
    lines, count = run(7, 9, 7, 9, 3)
    assert lines == ["0 damage_7", "1 damage_9", "0 damage_7", "1 damage_9", "2 damage_3"]
    assert count == 3


def test_only_damage_effects_are_made(damage_for):
    run, _ = damage_for
    lines, count = run(150, -1, 5000, 4)
    assert lines == ["-1 -", "-1 -", "-1 -", "0 damage_4"]
    assert count == 1


def test_the_list_stops_when_full(damage_for):
    run, maximum = damage_for
    lines, count = run(*range(maximum + 3))
    assert count == maximum
    assert lines[maximum - 1] == "%d damage_%d" % (maximum - 1, maximum - 1)
    assert lines[maximum:] == ["-1 -"] * 3


def test_the_switch_leaves_them_out(damage_for):
    run, _ = damage_for
    lines, count = run(1, 2, env={"HALO_H2_NO_DAMAGE_PARTS": "1"})
    assert lines == ["-1 -", "-1 -"] and count == 0


def test_the_parts_reader_makes_them():
    reader = function(source(), "h2fx_parts_read")
    assert re.search(r"else if \(group == 'jpt!'\)\s*index = h2fx_damage_for\(build, reference\);", reader)


def test_their_tags_follow_the_weathers_everywhere():
    text = source()
    after = "h2fx_light_first + h2fx.light_count + h2fx.lens_count + h2fx.volume_count + h2fx.weather_count"
    count = function(text, "h2_effects_tag_count")
    assert "h2fx.weather_count + h2fx.damage_count" in count
    name = function(text, "h2_effects_tag_name")
    assert "*group = 'jpt!';" in name
    assert "index >= h2fx.light_count + h2fx.lens_count + h2fx.volume_count + h2fx.weather_count" in name
    write = function(text, "h2_effects_write")
    made = write[write.index("the damage effects the effects' parts deal"):]
    assert after + " + i" in made
    assert "h2w_damage_values_write(build->cache, r, root, h2fx.damages[i]);" in made
    assert "damage.material_modifiers" in made
    effect = function(text, "h2fx_effect_write")
    part = effect[effect.index("else if (q->group == 'jpt!')"):]
    assert re.search(r"tag_id\(h2fx_light_first \+ h2fx\.light_count \+ h2fx\.lens_count \+\s*h2fx\.volume_count \+ h2fx\.weather_count \+ q->index\)",
                     part[:400])


def test_an_effect_with_a_damage_part_stays_deterministic():
    # (h2fx_effect_write: a part of 'jpt!' makes the effect must be
    # deterministic, its damage dealt the same everywhere)
    effect = function(source(), "h2fx_effect_write")
    assert "gameplay = kind == 'jpt!'" in effect


def test_lockouts_overheating_effects_have_damage_parts():
    from h2_damage_table import Cache

    path = next((p for p in LOCKOUTS if p.exists()), None)
    if not path:
        pytest.skip("no Lockout (Halo 2 Xbox or MCC) in the maps folder")
    cache = Cache(str(path))
    found = {}
    for name in ("effects\\objects\\weapons\\pistol\\plasma_pistol\\overheated",
                 "effects\\objects\\weapons\\rifle\\plasma_rifle\\overheated",
                 "effects\\objects\\weapons\\rifle\\beam_rifle\\overheated"):
        effect = cache.find("effe", name)
        assert effect, name
        count, events = cache.block(effect.address + 0x14)
        for k in range(count):
            parts_count, parts = cache.block(events + 0x38 * k + 0x18)
            for p in range(parts_count):
                reference = cache.reference(parts + 0x38 * p + 0xC)
                if reference is not None and cache.tag(reference).group == "jpt!":
                    found[name] = cache.name(reference)
    assert sorted(v.rsplit("\\", 1)[1] for v in found.values()) == ["beam_rifle_overheat", "plasma_pistol_overheat",
                                                                     "plasma_rifle_overheat"]
