"""Halo 2 particles' attached particle systems (port/linux/game/halo2/h2_effects.c,
h2_particle_styles.c, h2_particle_draw.c).

Halo 2 makes every attached system of a particle tag for each particle it
spawns: particle_emitter_spawn_at_point in kirklandsig/halo2-decompiled
3768648, src/effects/particle_spawning.cpp:93-117 (@0x247fd0), loops
particle_system_count(). The builder made only the first system's first
emitter. Now each enabled system's emitters are made, up to
H2_PARTICLE_CHILDREN_EACH a particle: the first kept in the parent's tag as
before, the rest in the level's table (h2_particle_more_children), and the
particles shed each of them.

On shipped maps the particles with more than one are 03a's sky flak (human
flak 5 systems, Covenant flak 4) and 01b's fleet ships' debris (2).

The level's table is compiled from the source and run here. The rest is
read from the source. The map test needs 03a (MCC, ~/halo-maps or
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
DRAW = HALO2 / "h2_particle_draw.c"
sys.path.insert(0, str(Path(__file__).resolve().parent))

MAP_ROOT = Path(os.environ.get("HALO_MAP_ROOT", Path.home() / "halo-maps"))
OLD_MOMBASA = MAP_ROOT / "maps_halo2_mcc" / "03a_oldmombasa.map"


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
struct h2_particle_child { long definition_index; float rate; float velocity[2]; float cone; float radius[2]; };
enum { H2_PARTICLE_CHILDREN_EACH = @EACH@, H2_PARTICLE_MORE_CHILDREN = @MORE@ };
@TABLE@
@CLEAR@
@ADD@
@GET@

int main(int count, char **arguments)
{
	int i;

	h2_particle_more_children_clear();
	/* (arguments: "parent:child" adds, "?parent" lists, "clear") */
	for (i = 1; i < count; i++)
	{
		if (!strcmp(arguments[i], "clear"))
			h2_particle_more_children_clear();
		else if (arguments[i][0] == '?')
		{
			struct h2_particle_child got[16];
			int n = h2_particle_more_children(atol(arguments[i] + 1), got, 16), k;

			printf("%s:", arguments[i] + 1);
			for (k = 0; k < n; k++)
				printf(" %ld", got[k].definition_index);
			printf("\n");
		}
		else
		{
			struct h2_particle_child c;

			memset(&c, 0, sizeof(c));
			c.definition_index = atol(strchr(arguments[i], ':') + 1);
			printf("%d\n", h2_particle_more_children_add(atol(arguments[i]), &c));
		}
	}
	return 0;
}
"""


@pytest.fixture(scope="module")
def table(tmp_path_factory):
    compiler = shutil.which("cc") or shutil.which("clang") or shutil.which("gcc")
    if not compiler:
        pytest.skip("no C compiler")
    styles, header = read(STYLES), read(STYLES_H)
    each = re.search(r"H2_PARTICLE_CHILDREN_EACH = (\d+),", header).group(1)
    more = re.search(r"H2_PARTICLE_MORE_CHILDREN = (\d+),", header).group(1)
    start = styles.index("static struct\n{\n\tstruct { long parent; struct h2_particle_child child; }")
    block = styles[start:styles.index("H2_MAKE_STATE(more_children);", start)]
    text = (HARNESS.replace("@EACH@", each).replace("@MORE@", more).replace("@TABLE@", block)
            .replace("@CLEAR@", c_function(styles, "h2_particle_more_children_clear"))
            .replace("@ADD@", c_function(styles, "h2_particle_more_children_add"))
            .replace("@GET@", c_function(styles, "h2_particle_more_children")))
    folder = tmp_path_factory.mktemp("more_children")
    (folder / "harness.c").write_text(text)
    subprocess.run([compiler, "-std=gnu99", "-o", str(folder / "harness"), str(folder / "harness.c")], check=True)

    def run(*arguments):
        return subprocess.run([str(folder / "harness")] + list(arguments), capture_output=True, text=True,
                              check=True).stdout.split()

    return run, int(each), int(more)


def test_a_parents_children_come_back_in_order(table):
    run, _, _ = table
    assert run("5:11", "7:20", "5:12", "5:13", "?5", "?7", "?9") == ["1", "1", "1", "1", "5:", "11", "12", "13", "7:", "20",
                                                                    "9:"]


def test_a_parent_takes_its_most_with_its_first(table):
    run, each, _ = table
    # (the first is in the parent's tag: the table holds each - 1)
    out = run(*["3:%d" % (100 + k) for k in range(each + 1)], "?3")
    assert out[:each + 1] == ["1"] * (each - 1) + ["0", "0"]
    assert out[each + 1:] == ["3:"] + [str(100 + k) for k in range(each - 1)]


def test_the_table_fills_and_empties(table):
    run, each, more = table
    adds = ["%d:%d" % (p, p) for p in range(1, more + 2)]
    out = run(*adds, "clear", "?1", "1:9", "?1")
    assert out[:more] == ["1"] * more and out[more] == "0"
    assert out[more + 1:] == ["1:", "1", "1:", "9"]


def test_the_builder_makes_every_system_up_to_the_most():
    text = read(EFFECTS)
    make = text[text.index("/* (its attached particle systems, 0x84"):text.index("/* whether an event's emitters (or their particles) change")]
    assert 'HALO_ENV_ONCE("HALO_H2_FIRST_ATTACHED_SYSTEM") ? 1 : H2_PARTICLE_CHILDREN_EACH' in make
    assert "for (n = 0; n < systems_count && made < most; n++)" in make
    assert "for (j = 0; j < child_emitter_count; j++)" in make
    assert "more_children[h2fx.emitters[self].more_child_count++] = child_index;" in make
    # (one deep, disabled ones skipped)
    assert "!h2fx_child_depth" in make and "(1UL << 3) | (1UL << 5)" in make
    write = c_function(text, "h2fx_particle_write")
    assert "h2_particle_more_children_add((long)tag_id(first + h2fx.target_count + index), &child);" in write
    gather = c_function(text, "h2_effects_gather")
    assert "h2_particle_more_children_clear();" in gather


def test_a_particle_sheds_each_of_them():
    shed = c_function(read(DRAW), "h2_particle_shed")
    assert "h2_particle_more_children(particle->definition_index, more, NUMBEROF(more))" in shed
    assert "h2_particle_shed_one(particle, &child, &child_fractions[slot], dt);" in shed
    assert "h2_particle_shed_one(particle, &more[k], &more_child_fractions[slot][k], dt);" in shed
    # (still Halo 2 levels' alone)
    assert "!h2_particle_children_written || !h2_particle_rules()" in shed


def test_old_mombasas_flak_has_several_systems():
    from h2_damage_table import Cache

    if not OLD_MOMBASA.exists():
        pytest.skip("no 03a_oldmombasa.map (MCC) in the maps folder")
    cache = Cache(str(OLD_MOMBASA))
    live = {}
    for name in ("effects\\scenery\\skies\\human_flak", "effects\\scenery\\skies\\cov_flak"):
        tag = cache.find("prt3", name)
        assert tag, name
        count, systems = cache.block(tag.address + 0x84)
        n = 0
        for i in range(count):
            system = systems + 0x38 * i
            if not (cache.r32(system + 0x16) & 0x28):
                n += cache.block(system + 0x30)[0]
        live[name.rsplit("\\", 1)[1]] = n
    assert live == {"human_flak": 5, "cov_flak": 4}
