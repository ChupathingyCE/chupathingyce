"""Halo 2's scenario lights are made on a converted level (#4825).

Halo 2 makes a scenario's lights as a game starts (Kirk's
lights_create_from_scenario, dynamic_lights.cpp:1290): every light placement
of a palette entry with a tag, unless its light is only a flare or the
placement is "only on request" (mode 3, the lightmaps' alone), which is still
made when its light has a lens flare (light_create_from_placement, :1218).
The level builder makes each one a machine of no model at the light's place
(h2_level.c scenario_lights_gather), and the effects builder gives that
machine the light as its one attachment (h2_effects.c).

The source tests read the source. The map test reads the rule off the shipped
maps when ~/halo-maps has them (HALO_MAP_ROOT): which of each map's
placements the rule makes."""
import os
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
HALO2 = ROOT / "port" / "linux" / "game" / "halo2"
ARK = ROOT / "port" / "common" / "ark"
sys.path.insert(0, str(Path(__file__).resolve().parent))


def source(name):
    # (Halo 2's own files, or the shared layer's, port/common/ark)
    return (HALO2 / name if (HALO2 / name).exists() else ARK / name).read_text(encoding="utf-8")


def function(text, signature):
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 3]


def test_the_lights_are_gathered_after_the_objects():
    text = source("h2_level.c")
    assert "\tobjects_gather(build);\n\tscenario_lights_gather(build);\n" in text


def test_the_rule_is_halo_2s():
    body = function(source("h2_level.c"), "H2_ALIGN static void scenario_lights_gather(struct build *build)")
    # (the placements and the palette)
    assert "scenario.address + 0xE8, 0x6C" in body and "scenario.address + 0xF0, 0x28" in body
    # (only a flare, or only on request: left out unless the light has a lens flare)
    assert ("if (((read32(d) & 1) || (short)read16(p + 0x40) == 3) && "
            "h2_cache_reference(cache, t.address + 0x90) == NONE)\n\t\t\tcontinue;") in body
    # (the placement's own shape where its flag says so, else the definition's)
    assert "own_shape = (p[0x3E] & 1) != 0;" in body
    assert "own_shape ? readf(p + 0x68) : readf(d + 0x30)" in body
    # (a holder of no model and no Halo 2 object tag, so nothing reads a light as an object)
    for part in ("o->h2_tag = NONE;", "o->model = NONE;", "o->scenario_light = TRUE;", "o->group = 'mach';"):
        assert part in body, part


def test_an_object_lookup_never_returns_a_light_holder():
    body = function(source("h2_level.c"), "H2_ALIGN static short object_for(struct build *build, long tag, boolean machine, unsigned long variant)")
    assert "build->objects[i].variant == variant && !build->objects[i].scenario_light" in body


def test_the_holder_gets_its_light_and_no_object_attachments():
    text = source("h2_effects.c")
    loop = text[text.index("/* (a scenario light's holder: the light at its origin"):]
    loop = loop[:loop.index("h2fx_attachment_purposes(build, build->objects[i].h2_tag")]
    assert "h2fx_scenario_light_for(build, build->objects[i].light_tag, build->objects[i].light_radius)" in loop
    assert "continue;" in loop
    # (the effects' context made at load carries the holder too)
    assert "f->scenario_light = o->scenario_light, f->light_tag = o->light_tag, f->light_radius = o->light_radius;" in text
    assert "o->scenario_light = (boolean)f->scenario_light, o->light_tag = f->light_tag, o->light_radius = f->light_radius;" in text


def made_by_halo2(cache):
    """the placements the rule makes: [(index, light's short name, mode)]"""
    scenario = next(iter(cache.tags_of("scnr"))).address
    count, placements = cache.block(scenario + 0xE8)
    palette_count, palette = cache.block(scenario + 0xF0)
    made = []
    for i in range(count):
        p = placements + 0x6C * i
        entry = cache.r16(p)
        if entry >= 0x8000 or entry >= palette_count:
            continue
        tag = cache.reference(palette + 0x28 * entry)
        if tag in (None, -1):
            continue
        d = cache.tag(tag).address
        only_flare = cache.r32(d) & 1
        on_request = cache.r16(p + 0x40) == 3
        lens = cache.r32(d + 0x94) & 0xFFFF
        if (only_flare or on_request) and lens == 0xFFFF:
            continue
        made.append((i, cache.name(tag).split("\\")[-1], cache.r16(p + 0x40)))
    return count, made


MAPS = Path(os.environ.get("HALO_MAP_ROOT", Path.home() / "halo-maps")) / "maps_halo2_xbox"


@pytest.mark.skipif(not (MAPS / "lockout.map").exists(), reason="no Halo 2 Xbox maps")
@pytest.mark.parametrize("name, placed, made", [
    ("lockout", 1, ["flickering_green"]),
    ("coagulation", 21, ["coag_underwater_light"]),
    ("midship", 13, []),
])
def test_the_shipped_maps(name, placed, made):
    from h2_damage_table import Cache

    count, lights = made_by_halo2(Cache(str(MAPS / f"{name}.map")))
    assert count == placed
    assert [light for _, light, _ in lights] == made
