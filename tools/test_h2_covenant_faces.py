"""Halo 2 faces: the Covenant's mouths move with their lines, as the humans' do.

Two things kept them still in the cutscenes (00a's council, 03a's intro):

- The Prophets' graph (objects\\characters\\prophet\\prophet) and the Brutes'
  keep no "phonemes" or "emotions" animation of their own. They inherit both
  from their cinematic_parent_graph. Halo 2 looks an animation up by name in
  the graph, then in the graphs it inherits, in order
  (s_graph_tag::animation_by_name, Kirk's animation_graph_lookups.cpp:731,
  @0x1dd0b0). Ours looked in the graph alone, so the line found no phonemes
  and the face never started. face_graph_animation
  (port/linux/game/halo2/h2_cinematics.c) now walks the inheritance block too.
  It is compiled here with a made cache and run.
- The Elites' mouths are four mandible nodes, l_jaw_top, l_jaw_bot, r_jaw_top
  and r_jaw_bot. Our face kept only the model's nodes named f_*, jaw or eye*,
  so the Elites' phonemes moved their lips and never their mandibles. Halo 2
  samples an overlay's animated data on every node it has
  (animation_sample_clip_nodes, animation_node_sampling.cpp:236-251), so the
  face now maps every node the overlay animates.

    python3 -m pytest tools/test_h2_covenant_faces.py
"""
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
CINEMATICS = (ROOT / "port" / "linux" / "game" / "halo2" / "h2_cinematics.c").read_text(encoding="utf-8")
MAPS = Path(os.environ.get("HALO_H2_TEST_MAPS", str(Path.home() / "halo-maps")))


def function(source, signature):
    match = re.search(r"^" + re.escape(signature) + r"\([^;{]*?\)\s*\n\{", source, re.M | re.S)
    assert match, signature
    return source[match.start():source.index("\n}\n", match.end()) + 3]


# A made cache: graph tags at addresses 0x1000 * (tag + 1). An animation
# entry 0x60 bytes, its name a string id (the id is the string's index); a
# graph's inheritance block at 0x4C, 0x20 an entry, its graph a reference
# (the tag index at +4).
PROGRAM = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int boolean;
#define TRUE 1
#define FALSE 0
#define NONE (-1L)
#define H2_ALIGN
struct h2_cache { int unused; };
struct h2_cache_tag { unsigned long address; };
struct layout { long animation_size; };
static struct layout layout = { 0x60 };
#define h2_map_source_layout(cache) (&layout)
enum { JMAD_NODES = 0x0C, JMAD_NODE_SIZE = 0x20, JMAD_ANIMATIONS = 0x2C };
#define JMAD_ANIMATION_SIZE (h2_map_source_layout(cache)->animation_size)

static char const *strings[] = { "", "idle", "phonemes", "emotions", "talk" };
/* graph 0 inherits graph 1; graph 1 has phonemes and emotions; graph 2 its own phonemes, inherits 1 */
static long animations[3][3] = { { 1, 4, 0 }, { 3, 2, 0 }, { 2, 1, 0 } };
static long animation_count[3] = { 2, 2, 2 };
static long inherits[3] = { 1, NONE, 1 };
static char const *old;

char *getenv(char const *name) { return !strcmp(name, "HALO_H2_FACE_COVENANT_OLD") ? (char *)old : NULL; }
static boolean h2_cache_tag_get(struct h2_cache *c, long tag, struct h2_cache_tag *t)
{
	(void)c;
	if (tag < 0 || tag > 2)
		return FALSE;
	t->address = 0x1000UL * (unsigned long)(tag + 1);
	return TRUE;
}
static boolean h2_cache_block(struct h2_cache *c, unsigned long address, long size, long *count, unsigned long *elements)
{
	long tag = (long)(address / 0x1000) - 1;
	unsigned long field = address % 0x1000;

	(void)c, (void)size;
	if (field == JMAD_ANIMATIONS)
		return *count = animation_count[tag], *elements = 0x100000UL * (unsigned long)(tag + 1), TRUE;
	if (field == 0x4C)
		return *count = inherits[tag] == NONE ? 0 : 1, *elements = 0x200000UL * (unsigned long)(tag + 1), TRUE;
	return FALSE;
}
static long h2_cache_reference(struct h2_cache const *c, unsigned long address)
{
	(void)c;
	return inherits[(long)(address / 0x200000) - 1];
}
static unsigned long h2_cache_read32(struct h2_cache const *c, unsigned long address)
{
	long tag = (long)(address / 0x100000) - 1, index = (long)(address % 0x100000) / 0x60;

	(void)c;
	return (unsigned long)animations[tag][index];
}
static boolean h2_cache_string(struct h2_cache const *c, unsigned long id, char *text, long size)
{
	(void)c;
	snprintf(text, (size_t)size, "%s", strings[id]);
	return id != 0;
}
""" + function(CINEMATICS, "H2_ALIGN static boolean face_covenant_old") + function(CINEMATICS, "H2_ALIGN static long face_graph_animation") + r"""
int main(void)
{
	struct h2_cache cache;
	long found = NONE, index;
	int failures = 0;

	/* (a Prophet's: none of its own, its parent's) */
	index = face_graph_animation(&cache, 0, "phonemes", &found);
	if (index != 1 || found != 1)
		printf("FAIL inherited phonemes: %ld in %ld\n", index, found), failures++;
	index = face_graph_animation(&cache, 0, "emotions", &found);
	if (index != 0 || found != 1)
		printf("FAIL inherited emotions: %ld in %ld\n", index, found), failures++;
	/* (an Elite's: its own first, though its parent has one) */
	found = NONE;
	index = face_graph_animation(&cache, 2, "phonemes", &found);
	if (index != 0 || found != 2)
		printf("FAIL own phonemes: %ld in %ld\n", index, found), failures++;
	/* (none anywhere) */
	if (face_graph_animation(&cache, 0, "mouth_closed", &found) != NONE)
		printf("FAIL found a missing animation\n"), failures++;
	/* (before: the graph's own alone) */
	old = "1";
	if (face_graph_animation(&cache, 0, "phonemes", &found) != NONE)
		printf("FAIL the old way found the parent's\n"), failures++;
	printf("%d failures\n", failures);
	return failures != 0;
}
"""


@pytest.mark.skipif(not shutil.which("cc"), reason="no C compiler")
def test_an_animation_is_found_in_the_graphs_a_graph_inherits(tmp_path):
    source = tmp_path / "inherit.c"
    binary = tmp_path / "inherit"
    source.write_text(PROGRAM)
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wno-unused-function", "-o", str(binary), str(source)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout


def test_the_face_and_the_emotions_look_through_the_inherited_graphs():
    start = function(CINEMATICS, "boolean h2_cinematics_face_start")
    assert 'face_graph_animation(cache, jmad, "phonemes", &jmad)' in start
    assert CINEMATICS.count('face_graph_animation(cache, jmad, "emotions", &jmad)') == 1
    # (no search of the graph's own animations by name is left for either)
    assert '!strcmp(text, "phonemes")' not in CINEMATICS and '!strcmp(text, "emotions")' not in CINEMATICS


def test_the_face_maps_every_node_the_overlay_animates():
    start = function(CINEMATICS, "boolean h2_cinematics_face_start")
    # (the names alone only for the old way or an animation not an overlay)
    assert re.search(r"\(face_covenant_old\(\) \|\| type != 1\) && strncmp\(node->name, \"f_\", 2\)", start)
    assert "sets[k] & 7" in start
    # (the overlay's flags kept until the map is made, then freed)
    assert start.index("sets[k] & 7") < start.rindex("h2_build_heap_free(sets)")


def _cache(name):
    sys.path.insert(0, str(ROOT / "tools"))
    from h2_damage_table import Cache  # noqa: E402

    for folder in ("maps_halo2_mcc", "maps_halo2_xbox"):
        path = MAPS / folder / name
        if path.exists():
            return Cache(str(path))
    pytest.skip("no %s" % name)


def _graph_animations(c, biped):
    """[(graph name, [animation names])] of the biped's graph and the graphs it inherits"""
    size = 0x60 if c.kind == "mcc" else 0x6C
    t = c.find("bipd", biped)
    assert t, biped
    hlmt = c.tag(c.reference(t.address + 0x34))
    jmad = c.reference(hlmt.address + 0x10)
    graphs = [jmad]
    count, inherited = c.block(c.tag(jmad).address + 0x4C)
    graphs += [c.reference(inherited + 0x20 * i) for i in range(count)]
    out = []
    for g in graphs:
        n, animations = c.block(c.tag(g).address + 0x2C)
        out.append((c.name(g), [c.string(c.r32(animations + size * i)) for i in range(n)]))
    return out


def test_the_prophets_phonemes_are_their_parent_graphs():
    c = _cache("00a_introduction.map")
    graphs = _graph_animations(c, "objects\\characters\\prophet\\truth\\prophet_truth")
    assert "phonemes" not in graphs[0][1]
    assert any("phonemes" in names and "emotions" in names for _, names in graphs[1:])


def test_the_elites_mouths_are_mandibles_no_face_name_matched():
    c = _cache("00a_introduction.map")
    t = c.find("bipd", "objects\\characters\\elite\\elite")
    jmad = c.tag(c.reference(c.tag(c.reference(t.address + 0x34)).address + 0x10))
    n, nodes = c.block(jmad.address + 0x0C)
    names = [c.string(c.r32(nodes + 0x20 * i)) for i in range(n)]
    assert {"l_jaw_top", "l_jaw_bot", "r_jaw_top", "r_jaw_bot"} <= set(names)
    assert "jaw" not in names
    assert "phonemes" in _graph_animations(c, "objects\\characters\\elite\\elite")[0][1]
