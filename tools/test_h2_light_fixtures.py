"""Halo 2's scenario light fixtures are placed on a converted level (#4824).

A light fixture is a device of Halo 2's (Kirk's g_object_type_light_fixture,
scenario_light_fixtures.cpp:77), its placements in the scenario at 0xC8 (0x54
each) and its palette at 0xD0; light_fixture_place_from_scenario (:45) places
them with the scenario's other objects. The level builder reads them as it
reads the machines and controls (h2_level.c objects_gather's kinds).

No shipped map places one: the map test reads that off the maps when
~/halo-maps has them (HALO_MAP_ROOT)."""
import os
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
HALO2 = ROOT / "port" / "linux" / "game" / "halo2"
sys.path.insert(0, str(Path(__file__).resolve().parent))


def objects_gather():
    text = (HALO2.parents[2] / "common" / "ark" / "h2_level.c").read_text(encoding="utf-8")
    start = text.index("H2_ALIGN static void objects_gather(struct build *build)")
    return text[start:text.index("\n}\n", start) + 3]


def test_the_fixtures_are_a_kind_of_placement():
    body = objects_gather()
    assert "{ 0xC8, 0x54, 0xD0, TRUE }," in body


def test_they_can_be_left_out_for_a_comparison():
    body = objects_gather()
    assert 'kinds[k].placements == 0xC8 && getenv("HALO_H2_NO_LIGHT_FIXTURES")' in body


MAP_ROOT = Path(os.environ.get("HALO_MAP_ROOT", Path.home() / "halo-maps"))


@pytest.mark.skipif(not (MAP_ROOT / "maps_halo2_xbox" / "lockout.map").exists(), reason="no Halo 2 Xbox maps")
@pytest.mark.parametrize("name", ["lockout", "coagulation", "midship", "zanzibar"])
def test_no_shipped_map_places_one(name):
    from h2_damage_table import Cache

    cache = Cache(str(MAP_ROOT / "maps_halo2_xbox" / f"{name}.map"))
    scenario = next(iter(cache.tags_of("scnr"))).address
    count, _ = cache.block(scenario + 0xC8)
    assert count == 0
