"""The ragdolls' world meshes (port/common/modes/ragdolls/game/ragdolls.c) let
their arrays go through ragdoll_mesh_free alone.

A mesh's arrays are made only when a surface is added to it, so a mesh with
nothing in it - a Halo 2 level's breakable pane with no surface in the
structure's collision, as on Old Mombasa and the training level (#4803), or a
machine node with no triangles - holds NULLs. The debug memory's free
(source/cseries/debug_memory.c) halts on a NULL: an assert at line 165, then
a fault reading the header before it. Halo 2 keeps an instance's breakable
surfaces apart from the structure's and matches a pane's surfaces by their
flag and number (Kirk's halo2-decompiled, breakable_surface_matches_index),
so a pane with none in the structure's collision is a level as it ships.

These read the source."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RAGDOLLS = ROOT / "port" / "common" / "modes" / "ragdolls" / "game" / "ragdolls.c"


def source():
    return RAGDOLLS.read_text(encoding="utf-8")


def helper(text):
    start = text.index("static void ragdoll_mesh_free(struct ragdoll_mesh *mesh)")
    return text[start:text.index("\n}\n", start) + 3]


def test_the_helper_passes_over_an_array_never_made():
    body = helper(source())
    assert "if (mesh->vertices)\n\t\tfree(mesh->vertices);" in body
    assert "if (mesh->triangles)\n\t\tfree(mesh->triangles);" in body
    assert "mesh->vertices = NULL;" in body and "mesh->triangles = NULL;" in body


def test_no_mesh_array_is_freed_but_through_the_helper():
    text = source()
    rest = text.replace(helper(text), "")
    direct = re.findall(r"\bfree\s*\(\s*\w+(?:\.|->)(?:vertices|triangles)\s*\)", rest)
    assert direct == [], direct


def test_every_pane_mesh_is_let_go_through_the_helper():
    text = source()
    start = text.index("static void ragdoll_level_mesh(")
    body = text[start:text.index("\n}\n", start)]
    panes = body[body.index("/* (the panes that stand"):]
    assert "ragdoll_mesh_free(&mesh);" in panes
    # (the level's own mesh, and the path where its arrays were not made)
    assert body.count("ragdoll_mesh_free(&mesh);") == 3
