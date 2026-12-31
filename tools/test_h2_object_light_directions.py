"""An object's two lights fall as Halo 2's record has them (#4826).

Halo 2's light sample takes its direction from the normal of the surface the
ray hit (Kirk's surface_lighting_sample_triangle, object_surface_lighting.cpp,
surface_interpolate_normal). The primary light falls along that normal
reversed, kept the lighting parameters entry's steepness limit (0x20, degrees)
from straight up or down (object_lighting_apply_parameters :806,
vector3f_limit_steepness flexible_surface.cpp:498); the secondary falls the
other way, turned about up by the entry's turn (0x5C, degrees; :826). Without
an entry: 15 handed to the limit as it is, and 5 degrees (:895, :914).

The source tests read the source; the numeric test runs the same steps here
on a few normals."""
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIGHTING = ROOT / "port" / "linux" / "game" / "halo2" / "h2_lighting.c"


def directions_source():
    text = LIGHTING.read_text(encoding="utf-8")
    start = text.index("boolean h2_lighting_object_directions(")
    return text, text[start:text.index("\n}\n", start) + 3]


def test_the_entry_keeps_its_limit_and_turn():
    text, _ = directions_source()
    assert "memcpy(&out->steepness, e + 0x20, 4);" in text
    assert "memcpy(&out->turn, e + 0x5C, 4);" in text


def test_the_lights_follow_the_surface_normal():
    hooks = (ROOT / "port" / "linux" / "include" / "halo2_hooks.h").read_text(encoding="utf-8")
    lights = (ROOT / "source" / "objects" / "object_lights.c").read_text(encoding="utf-8")
    assert "radiosity_normal, surface_normal);" in lights
    assert "halo2_mode_object_directions((surface_normal)->n, (lighting)->distant_lights[0].direction.n," in hooks
    # (the old directions where the switch or the tuned shares say so)
    assert "(lighting)->distant_lights[1].direction = *(radiosity_normal); }" in hooks


def test_the_steps_are_halo_2s():
    _, body = directions_source()
    assert 'getenv("HALO_H2_OBJECT_LIGHT_INCIDENT")' in body
    assert "limit = (float)cos(entry ? entry->steepness * 0.017453293f : 15.0f);" in body
    assert "turn = (entry ? entry->turn : 5.0f) * 0.017453293f;" in body
    assert "if ((fabsf(i0) < 0.01f && fabsf(j0) < 0.01f) || horizontal < 0.0001f)" in body


def kirk(normal, steepness, turn):
    """object_lighting_apply_parameters' two directions, step by step"""
    limit = math.cos(math.radians(steepness))
    i, j, k = normal
    if abs(k) > limit:
        k = -limit if k < 0 else limit
    h = math.hypot(i, j)
    if (abs(i) < 0.01 and abs(j) < 0.01) or h < 0.0001:
        i, j = 1.0, 0.0
    else:
        i, j = i / h, j / h
    h = math.sqrt(max(0.0, 1.0 - k * k))
    primary = (-i * h, -j * h, -k)
    c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    d = tuple(-x for x in primary)
    # (vector3d_apply_axis_rotation about up: direction cos + projection axis - (direction x axis) sin)
    secondary = (d[0] * c - d[1] * s, d[1] * c + d[0] * s, d[2])
    return primary, secondary


def test_a_floor_lights_from_ten_degrees_off_straight_down():
    primary, secondary = kirk((0.0, 0.0, 1.0), 10.0, 5.0)
    assert math.isclose(primary[2], -math.cos(math.radians(10.0)), rel_tol=1e-6)
    assert math.isclose(primary[0], -math.sin(math.radians(10.0)), rel_tol=1e-6)
    # (the secondary from below, turned 5 degrees)
    assert math.isclose(math.degrees(math.atan2(secondary[1], secondary[0])), 5.0, abs_tol=1e-6)
    assert secondary[2] > 0.98


def test_a_slope_keeps_its_lean():
    n = (0.6, 0.0, 0.8)
    primary, _ = kirk(n, 10.0, 5.0)
    assert all(math.isclose(a, -b, abs_tol=1e-6) for a, b in zip(primary, n))
