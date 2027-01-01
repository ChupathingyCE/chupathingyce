"""Halo 2's particle motion rules (port/common/ark/h2_particle_styles.c,
h2_particle_draw.c, h2_effects.c), as Halo 2's particle_apply_motion_rules has
them (kirklandsig/halo2-decompiled 3768648, src/effects/particle_motion_rules.cpp):

- gravity and drag (@0x2b8e10, :473): gravity times the rule's scale, then
  the velocity and the spin each lose drag times the step, held to 0..1, so
  drag can stop a particle but never turn it back;
- collisions (@0x2b9060, :552): friction and bounce are read only when the
  rule's constant mask says they are the same for every particle, else 0;
- a property is its rule's by its place, a function of the particle's
  inputs (its age, its own randoms) like its other properties
  (src/effects/particle_properties.cpp:39), with its modifier added or multiplied.

The table's code is compiled from the source and run here. The rest is read:
the builder reads the rules at the tag's 0x14 stride, binds each particle
tag, and particles.c's hook asks for a Halo 2 level before it changes a
particle's point physics.
"""
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
HALO2 = ROOT / "port" / "linux" / "game" / "halo2"
STYLES = HALO2.parents[2] / "common" / "ark" / "h2_particle_styles.c"
DRAW = HALO2 / "h2_particle_draw.c"
EFFECTS = HALO2 / "h2_effects.c"
PARTICLES = ROOT / "source" / "effects" / "particles.c"

HARNESS = r"""
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define H2_MAKE_STATE(block)
#define HALO_ENV_ONCE(name) getenv(name)
#include "h2_particle_styles.h"
@RANDOM@
@MOTION@

static struct h2_particle_property constant(float value)
{
	struct h2_particle_property p;

	memset(&p, 0, sizeof(p));
	p.modifier_input = H2_PARTICLE_INPUT_NONE;
	p.same = 1;
	p.value = value;
	return p;
}

int main(void)
{
	struct h2_particle_motion m;
	float v[3], spin, low[H2_PARTICLE_MOTION_SAMPLES], high[H2_PARTICLE_MOTION_SAMPLES], friction, bounce;
	unsigned long mode;
	unsigned short a, b, c, d;
	int k;

	h2_particle_motions_clear();
	/* gravity and drag: scale 1, drag 6, spin drag 3, a thirtieth of a second */
	memset(&m, 0, sizeof(m));
	m.count = 1;
	m.rules[0].kind = H2_PARTICLE_RULE_GRAVITY_AND_DRAG;
	m.rules[0].count = 3;
	m.rules[0].properties[0] = constant(1.0f);
	m.rules[0].properties[1] = constant(6.0f);
	m.rules[0].properties[2] = constant(3.0f);
	a = h2_particle_motion_add(&m);
	b = h2_particle_motion_add(&m);
	v[0] = 3.0f, v[1] = 0.0f, v[2] = 0.0f, spin = 2.0f;
	h2_particle_motion_apply(a, 0.0f, 7, v, &spin, 1.0f / 30.0f);
	printf("gravity %d %d %.6f %.6f %.6f\n", (int)a, (int)b, v[0], v[2], spin);
	/* drag past the whole of a step: stopped, not turned back */
	m.rules[0].properties[1] = constant(90.0f);
	m.rules[0].properties[2] = constant(90.0f);
	c = h2_particle_motion_add(&m);
	v[0] = 3.0f, v[1] = -1.0f, v[2] = 0.0f, spin = 2.0f;
	m.rules[0].properties[0] = constant(0.0f);
	h2_particle_motion_apply(c, 0.0f, 7, v, &spin, 1.0f / 30.0f);
	printf("stopped %d %.6f %.6f %.6f\n", (int)c, v[0], v[1], spin);
	/* drag by the particle's age, 0 to 14 over its life: a half of the way, 7 */
	for (k = 0; k < H2_PARTICLE_MOTION_SAMPLES; k++)
		low[k] = high[k] = 14.0f * (float)k / (float)(H2_PARTICLE_MOTION_SAMPLES - 1);
	memset(&m, 0, sizeof(m));
	m.count = 1;
	m.rules[0].kind = H2_PARTICLE_RULE_GRAVITY_AND_DRAG;
	m.rules[0].count = 2;
	m.rules[0].properties[0] = constant(0.0f);
	m.rules[0].properties[1] = constant(0.0f);
	m.rules[0].properties[1].same = 0;
	m.rules[0].properties[1].input = H2_PARTICLE_INPUT_AGE;
	m.rules[0].properties[1].varying = h2_particle_motion_samples_add(low, high);
	d = h2_particle_motion_add(&m);
	v[0] = 1.0f, v[1] = 0.0f, v[2] = 0.0f;
	h2_particle_motion_apply(d, 0.5f, 7, v, NULL, 0.1f);
	printf("aged %.6f\n", v[0]);
	v[0] = 1.0f;
	h2_particle_motion_apply(d, 0.0f, 7, v, NULL, 0.1f);
	printf("young %.6f\n", v[0]);
	/* a random range: the same for a particle all its life, another for another */
	for (k = 0; k < H2_PARTICLE_MOTION_SAMPLES; k++)
		low[k] = -0.25f, high[k] = -0.1f;
	m.rules[0].properties[0] = constant(0.0f);
	m.rules[0].properties[0].same = 0;
	m.rules[0].properties[0].range = H2_PARTICLE_INPUT_RANDOM_3;
	m.rules[0].properties[0].varying = h2_particle_motion_samples_add(low, high);
	m.rules[0].properties[1] = constant(0.0f);
	d = h2_particle_motion_add(&m);
	{
		float first, again, other;

		v[2] = 0.0f; h2_particle_motion_apply(d, 0.1f, 11, v, NULL, 1.0f); first = v[2];
		v[2] = 0.0f; h2_particle_motion_apply(d, 0.9f, 11, v, NULL, 1.0f); again = v[2];
		v[2] = 0.0f; h2_particle_motion_apply(d, 0.1f, 12345, v, NULL, 1.0f); other = v[2];
		printf("random %.6f %.6f %.6f\n", first, again, other);
	}
	/* collisions: a varying friction is none, a constant bounce kept */
	memset(&m, 0, sizeof(m));
	m.count = 2;
	m.collision_mode = H2_PARTICLE_HITS_TEST | H2_PARTICLE_HITS_STRUCTURE;
	m.rules[0].kind = H2_PARTICLE_RULE_GRAVITY_AND_DRAG;
	m.rules[1].kind = H2_PARTICLE_RULE_COLLISIONS;
	m.rules[1].count = 2;
	m.rules[1].properties[0] = constant(0.6f);
	m.rules[1].properties[0].same = 0;
	m.rules[1].properties[1] = constant(0.4f);
	d = h2_particle_motion_add(&m);
	printf("collision %d", h2_particle_motion_collision(d, 0.0f, 0, &friction, &bounce, &mode));
	printf(" %.3f %.3f %lu %d\n", friction, bounce, mode, h2_particle_motion_collision(a, 0.0f, 0, &friction, &bounce, &mode));
	/* a modifier: plus the effect's scale, 1 */
	memset(&m, 0, sizeof(m));
	m.count = 1;
	m.rules[0].kind = H2_PARTICLE_RULE_GRAVITY_AND_DRAG;
	m.rules[0].count = 1;
	m.rules[0].properties[0] = constant(0.5f);
	m.rules[0].properties[0].modifier = H2_PARTICLE_MODIFIER_ADD;
	m.rules[0].properties[0].modifier_input = H2_PARTICLE_INPUT_EFFECT_A;
	d = h2_particle_motion_add(&m);
	v[0] = v[1] = v[2] = 0.0f;
	h2_particle_motion_apply(d, 0.0f, 7, v, NULL, 1.0f);
	printf("modified %.6f\n", v[2]);
	/* tags bound from the first, by index (the salt left out) */
	h2_particle_motion_bind(0x12340200L, a);
	h2_particle_motion_bind(0x12340205L, c);
	printf("bound %d %d %d %d\n", (int)h2_particle_motion_of(0x0200), (int)h2_particle_motion_of(0xABCD0205L),
		(int)h2_particle_motion_of(0x0201), (int)h2_particle_motion_of(0x01FF));
	h2_particle_motions_clear();
	printf("cleared %d\n", (int)h2_particle_motion_of(0x0200));
	return 0;
}
"""

GRAVITY = 3.2086613  # this engine's world gravity, world units a second squared


def function(source, name):
    match = re.search(r"^(?:static |H2_ALIGN )*[a-z][^;\n]*\b" + name + r"\((?:[^;{]*?)\)\s*\n\{", source, re.M | re.S)
    assert match, name
    return source[match.start():source.index("\n}\n", match.end()) + 3]


@pytest.fixture(scope="module")
def run(tmp_path_factory):
    compiler = shutil.which("cc") or shutil.which("clang")
    if not compiler:
        pytest.skip("no C compiler")
    text = STYLES.read_text(encoding="latin-1")
    start = text.index("/* ---------- Halo 2's motion rules (h2_particle_styles.h) */")
    end = text.index("/* whether h2_effects.c wrote the particle */", start)
    folder = tmp_path_factory.mktemp("particle_motion")
    source = HARNESS.replace("@RANDOM@", function(text, "acceleration_random")).replace("@MOTION@", text[start:end])
    (folder / "test.c").write_text(source, encoding="utf-8")
    subprocess.run([compiler, "-std=gnu99", "-Wall", "-Werror", "-Wno-unused-function", "-I", str(HALO2.parents[2] / "common" / "ark"), "-o",
        str(folder / "test"), str(folder / "test.c"), "-lm"], check=True)
    out = subprocess.run([str(folder / "test")], check=True, capture_output=True, text=True).stdout
    return {line.split()[0]: line.split()[1:] for line in out.splitlines()}


def test_gravity_then_drag_of_the_velocity_and_the_spin(run):
    a, b, vx, vz, spin = run["gravity"]
    assert a == b == "1"   # (one like it: the same number)
    keep = 1.0 - 6.0 / 30.0
    assert float(vx) == pytest.approx(3.0 * keep, abs=1e-5)
    assert float(vz) == pytest.approx(-GRAVITY / 30.0 * keep, abs=1e-5)
    assert float(spin) == pytest.approx(2.0 * (1.0 - 3.0 / 30.0), abs=1e-5)


def test_drag_stops_but_never_turns_back(run):
    number, vx, vy, spin = run["stopped"]
    assert number == "2"
    assert float(vx) == 0.0 and float(vy) == 0.0 and float(spin) == 0.0


def test_a_property_by_the_particles_age(run):
    assert float(run["aged"][0]) == pytest.approx(1.0 - 7.0 * 0.1, abs=1e-5)
    assert float(run["young"][0]) == pytest.approx(1.0, abs=1e-6)


def test_a_random_input_is_the_particles_own_for_all_its_life(run):
    first, again, other = (float(x) for x in run["random"])
    assert first == again
    assert first != other
    for value in (first, other):
        # (a scale of -0.25 to -0.1: it rises)
        assert 0.1 * GRAVITY - 1e-4 <= value <= 0.25 * GRAVITY + 1e-4


def test_collisions_read_only_the_constant_properties(run):
    has, friction, bounce, mode, none = run["collision"]
    assert has == "1" and none == "0"
    assert float(friction) == 0.0
    assert float(bounce) == pytest.approx(0.4)
    assert mode == "3"


def test_a_modifier_adds_its_input(run):
    assert float(run["modified"][0]) == pytest.approx(-GRAVITY * 1.5, abs=1e-4)


def test_tags_bound_by_their_index(run):
    assert run["bound"] == ["1", "2", "0", "0"]
    assert run["cleared"] == ["0"]


def test_the_builder_reads_every_rule_and_binds_each_particle():
    text = EFFECTS.read_text(encoding="latin-1")
    rules = function(text, "h2fx_motion_rules")
    assert "t.address + 0xC, 0x14" in rules            # (the rules, 0x14 each)
    assert "rule + 4, 0x14" in rules                   # (a rule's properties, 0x14 each)
    assert "rule + 0xC" in rules                       # (its constant mask)
    assert "h2_particle_motion_add(&motion)" in rules
    assert "h2_particle_motion_bind(particle_first + i, m->motion)" in text
    assert "h2_particle_motions_clear();" in text
    version = int(re.search(r"H2_EFFECTS_BUILDER_VERSION = (\d+)", text).group(1))
    assert version >= 83


def test_the_hooks_ask_for_a_halo_2_level():
    hook = [line for line in PARTICLES.read_text(encoding="latin-1").splitlines() if "h2_particle_physics(" in line]
    assert len(hook) == 1 and hook[0].strip().startswith("HALO2(")
    draw = DRAW.read_text(encoding="latin-1")
    physics = function(draw, "h2_particle_physics")
    assert "h2_particle_rules()" in physics and "h2_particle_marked(" in physics and "h2_particle_motion_old()" in physics
    assert physics.index("h2_particle_rules()") < physics.index("made = *physics")
    move = function(draw, "h2_particle_move")
    assert move.index("h2_particle_rules()") < move.index("h2_particle_motion_apply(")


def test_the_old_motion_stays_for_comparisons():
    styles = STYLES.read_text(encoding="latin-1")
    assert '"HALO_H2_PARTICLE_MOTION"' in function(styles, "h2_particle_motion_old")
    draw = DRAW.read_text(encoding="latin-1")
    # (old, or no set: gravity and drag as before)
    assert "h2_particle_style_motion(definition, &velocity->i, dt);" in function(draw, "h2_particle_move")
