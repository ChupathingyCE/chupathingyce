"""Halo 2 object lighting's surface grid (port/linux/game/halo2/h2_object_lighting.c)
is made again for each map load.

The grid keeps lightmap, material and surface numbers of the structure it was
made of. A map loaded again (a network game's next round, a client's reload
of Ascension in #4804 and #4614) may put another structure, or the same tag
with other blocks, at the same address with the same surface count; a grid
kept from before then names a material past the lightmap's block ("#9 is not
a block element index in [#0,#7)") and reads a vertex from nowhere. So the
grid is current only for the structure and the map load it was made for, and
every look-up still checks the numbers it reads.

These read the source."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIGHTING = ROOT / "port" / "linux" / "game" / "halo2" / "h2_object_lighting.c"


def source():
    return LIGHTING.read_text(encoding="utf-8")


def function(text, signature):
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 3]


def test_the_grid_keeps_the_map_load_it_was_made_for():
    build = function(source(), "static boolean grid_build(struct structure_bsp *structure)")
    assert "grid.generation = halo_map_generation;" in build


def test_a_grid_of_an_earlier_map_load_is_not_current():
    current = function(source(), "static boolean grid_current(struct structure_bsp const *structure)")
    for part in ("grid.structure == structure", "grid.generation == halo_map_generation",
                 "grid.surface_count == structure->surfaces.count",
                 "!memcmp(&grid.surfaces, &structure->surfaces, sizeof(grid.surfaces))"):
        assert part in current, part


def test_both_look_ups_make_the_grid_again_when_it_is_not_current():
    text = source()
    for name in ("boolean h2_lighting_surface_at_point(", "boolean h2_lighting_surface_below_point("):
        body = function(text, name)
        assert "if (!grid_current(structure))\n\t\tgrid_build(structure);" in body, name
        # (and each triangle's numbers are checked before they are read)
        assert "!(material = grid_material(structure, g)) || !triangle_points(structure, material, g->surface, p)" in body, name
