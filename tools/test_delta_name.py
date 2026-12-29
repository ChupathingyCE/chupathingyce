"""Names from other Delta networks (port/linux/include/delta_name.h,
docs/delta/federation-names.md).

- a name splits at its first colon; a handle alone is home's; the domain
  is 4 to 63 characters, lowercase labels, the last not all digits;
- home's players show bare, everyone else's as name:domain (the site's
  federation_nodes.show_name);
- a name fitted to a title's column keeps the domain whole or leaves it
  out with a colon after the name ("Milenko:"), never cut;
- the mark: home's is the Delta mark; another network's is its
  certificate's glyph and color; none checked, a glyph not known, or the
  Delta glyph off chupathingy.org is the plain unverified mark;
- the glyph order is the site's federation_nodes.MARK_GLYPHS;
- each glyph draws, and no two draw alike.

Needs a C compiler; no game assets.
"""

import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
INCLUDE = ROOT / "port" / "linux" / "include"

PROGRAM = r"""
#include "delta_name.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, text) do { if (!(condition)) { printf("FAIL: %s\n", text); failures++; } } while (0)

static const char *const home = "chupathingy.org";

static int parses(const char *typed, const char *handle, const char *domain)
{
	char h[DELTA_NAME_HANDLE_SIZE], d[DELTA_NAME_DOMAIN_SIZE];

	if (!delta_name_parse(typed, home, h, d))
		return handle == NULL;
	return handle && !strcmp(h, handle) && !strcmp(d, domain);
}

static int fits(const char *name, const char *domain, int most, const char *expected)
{
	char out[DELTA_NAME_SIZE];
	int length = delta_name_fit(name, domain, home, most, out, sizeof(out));

	if (strcmp(out, expected) || length != (int)strlen(expected))
	{
		printf("  fit(%s, %s, %d) = \"%s\"\n", name, domain ? domain : "", most, out);
		return 0;
	}
	return 1;
}

int main(void)
{
	char out[DELTA_NAME_SIZE];
	static unsigned char drawn[NUMBER_OF_DELTA_MARKS][24 * 24];
	struct delta_network_mark certified, mark;
	int glyph, other;

	/* (parsing) */
	CHECK(parses("bob:horrible.dev", "bob", "horrible.dev"), "handle:domain");
	CHECK(parses("  @Bob:Horrible.Dev ", "bob", "horrible.dev"), "spaces, @ and capitals");
	CHECK(parses("alice", "alice", "chupathingy.org"), "a handle alone is home's");
	CHECK(parses("kim:under.chupathingy.org", "kim", "under.chupathingy.org"), "a network under ours");
	CHECK(parses("bob:horrible.dev:80", NULL, NULL), "a second colon is no domain");
	CHECK(parses("bob:127.0.0.1", NULL, NULL), "never an address");
	CHECK(parses("bob:localhost", NULL, NULL), "one label is no network");
	CHECK(parses("bob:-bad.dev", NULL, NULL), "a label starting with -");
	CHECK(parses("bo:horrible.dev", NULL, NULL), "a handle too short");
	CHECK(parses("bob:a.b", NULL, NULL), "a domain too short");
	CHECK(parses("bob:" "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.dev", NULL, NULL),
		"a domain of 64 characters");
	CHECK(parses("bob:" "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.dev", "bob",
		"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.dev"), "a domain of 63");
	CHECK(parses("b b:horrible.dev", NULL, NULL), "a space in the handle");
	CHECK(parses("", NULL, NULL) && parses(":horrible.dev", NULL, NULL), "nothing");
	CHECK(DELTA_NAME_MOST == 84, "84 characters at most");

	/* (showing: home bare) */
	CHECK(delta_name_show("Milenko", "chupathingy.org", home, out, sizeof(out)) == 7 && !strcmp(out, "Milenko"),
		"home bare");
	CHECK(delta_name_show("Milenko", "", home, out, sizeof(out)) == 7 && !strcmp(out, "Milenko"), "no domain: home");
	CHECK(delta_name_show("bob", "horrible.dev", home, out, sizeof(out)) == 16 && !strcmp(out, "bob:horrible.dev"),
		"another network's with its domain");
	CHECK(delta_name_show("alice", "chupathingy.org", "horrible.dev", out, sizeof(out)) > 0 &&
		!strcmp(out, "alice:chupathingy.org"), "ours, seen from another network");
	CHECK(delta_name_show("bob", "horrible.dev", home, out, 8) == -1 && !out[0], "too small: empty");

	/* (fitting a column) */
	CHECK(fits("bob", "horrible.dev", 24, "bob:horrible.dev"), "room: the whole");
	CHECK(fits("Milenko", "horrible.dev", 11, "Milenko:"), "no room for the domain: the colon");
	CHECK(fits("Milenkoooooooo", "horrible.dev", 11, "Milenkoooo:"), "the name cut, the colon kept");
	CHECK(fits("Milenkoooooooo", "", 11, "Milenkooooo"), "home: cut, no colon");
	CHECK(fits("Milenko", home, 11, "Milenko"), "home fits");

	/* (marks) */
	mark = delta_network_mark_for(home, home, NULL);
	CHECK(mark.glyph == DELTA_MARK_DELTA && mark.verified && mark.color == 0xFFFFFFu, "home: the Delta mark");
	mark = delta_network_mark_for("horrible.dev", home, NULL);
	CHECK(mark.glyph == DELTA_MARK_NONE && !mark.verified && mark.color == DELTA_MARK_UNVERIFIED_COLOR,
		"no certificate: the plain unverified mark");
	certified.glyph = DELTA_MARK_CIRCLE;
	certified.color = 0x33CCAAu;
	certified.verified = 1;
	mark = delta_network_mark_for("horrible.dev", home, &certified);
	CHECK(mark.glyph == DELTA_MARK_CIRCLE && mark.color == 0x33CCAAu && mark.verified, "its certificate's mark");
	certified.verified = 0;
	mark = delta_network_mark_for("horrible.dev", home, &certified);
	CHECK(!mark.verified && mark.glyph == DELTA_MARK_NONE, "a certificate not checked: unverified");
	certified.verified = 1;
	certified.glyph = DELTA_MARK_DELTA;
	mark = delta_network_mark_for("horrible.dev", home, &certified);
	CHECK(!mark.verified && mark.glyph == DELTA_MARK_NONE, "the Delta glyph off chupathingy.org: refused");
	mark = delta_network_mark_for("under.chupathingy.org", home, &certified);
	CHECK(mark.verified && mark.glyph == DELTA_MARK_DELTA, "the Delta glyph under chupathingy.org");
	mark = delta_network_mark_for("evilchupathingy.org", home, &certified);
	CHECK(!mark.verified, "a lookalike domain is not under it");
	certified.glyph = NUMBER_OF_DELTA_MARKS;
	mark = delta_network_mark_for("horrible.dev", home, &certified);
	CHECK(!mark.verified, "a glyph not known: unverified");
	certified.glyph = DELTA_MARK_STAR;
	mark = delta_network_mark_for("horrible.dev", "horrible.dev", &certified);
	CHECK(mark.glyph == DELTA_MARK_STAR && mark.verified, "another network's own players: its own mark");
	CHECK(!delta_mark_glyph_name(-1)[0] && !delta_mark_glyph_name(NUMBER_OF_DELTA_MARKS)[0], "no name past the last");

	/* (drawing) */
	for (glyph = 0; glyph < NUMBER_OF_DELTA_MARKS; glyph++)
	{
		int index, sum = 0;

		memset(drawn[glyph], 0xAB, sizeof(drawn[glyph]));
		delta_mark_draw(drawn[glyph], glyph, 24, 24);
		for (index = 0; index < 24 * 24; index++)
			sum += drawn[glyph][index];
		if (sum < 255 * 12)
		{
			printf("FAIL: glyph %d draws nearly nothing\n", glyph);
			failures++;
		}
		/* (the corners clear: the 0xAB fill wiped) */
		CHECK(drawn[glyph][0] == 0 && drawn[glyph][24 * 24 - 1] == 0, "the corners clear");
		/* (an outline's middle empty; the plain mark's dot full) */
		if (glyph != DELTA_MARK_NONE && glyph != DELTA_MARK_DELTA)
			CHECK(drawn[glyph][12 * 24 + 12] == 0, "an outline, its middle empty");
	}
	CHECK(drawn[DELTA_MARK_NONE][12 * 24 + 12] == 255, "the plain mark: a dot");
	for (glyph = 0; glyph < NUMBER_OF_DELTA_MARKS; glyph++)
	{
		for (other = glyph + 1; other < NUMBER_OF_DELTA_MARKS; other++)
		{
			if (!memcmp(drawn[glyph], drawn[other], sizeof(drawn[glyph])))
			{
				printf("FAIL: glyphs %d and %d draw alike\n", glyph, other);
				failures++;
			}
		}
	}
	delta_mark_draw(drawn[0], NUMBER_OF_DELTA_MARKS, 24, 24);
	if (!failures)
		printf("ok\n");
	return failures != 0;
}
"""


def compiler():
    for name in ("cc", "clang", "gcc"):
        if shutil.which(name):
            return name
    pytest.skip("no C compiler")


def test_names_and_marks(tmp_path):
    # (the headers alone: port/linux/include's own stdio.h is the game's)
    for name in ("delta_name.h", "halo_delta_mark.h"):
        shutil.copy(INCLUDE / name, tmp_path / name)
    source = tmp_path / "delta_name_check.c"
    source.write_text(PROGRAM, encoding="utf-8")
    binary = tmp_path / "delta_name_check"
    subprocess.run([compiler(), "-std=gnu11", "-Wall", "-Wextra", "-Werror", f"-I{tmp_path}", str(source),
                    "-o", str(binary)], check=True)
    result = subprocess.run([str(binary)], capture_output=True, text=True)
    assert result.returncode == 0, result.stdout + result.stderr


def test_glyph_order_is_the_sites():
    """The node certificate's glyph index means the same here as on the
    site (federation_nodes.MARK_GLYPHS): the order is reserved."""
    header = (INCLUDE / "delta_name.h").read_text(encoding="utf-8")
    names = re.search(r'names\[NUMBER_OF_DELTA_MARKS\] =\s*\{([^}]*)\}', header).group(1)
    assert re.findall(r'"([a-z]+)"', names) == ["none", "delta", "circle", "square", "diamond", "triangle",
                                                 "star", "hex"]
    enum = header[header.index("DELTA_MARK_NONE = 0"):header.index("NUMBER_OF_DELTA_MARKS\n")]
    assert re.findall(r"DELTA_MARK_([A-Z]+)", enum) == ["NONE", "DELTA", "CIRCLE", "SQUARE", "DIAMOND",
                                                         "TRIANGLE", "STAR", "HEX"]
