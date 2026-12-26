"""Halo 3's Banshee flown as the game's fighter control has it (#3841).

- its strafe: the fighter block's second speed (0x24..0x30: left and right
  limits, then the rates away from and back toward rest), not the forward
  limit with the strafe's two limits read as its rates
  (port/linux/game/halo2/h3_vehicles.c);
- its tricks' wait and lengths and its dive scale from the block on a Halo 3
  level (2.2 s, 1.8 s, 0), Halo 2's constants kept on a Halo 2 level
  (h2_vehicle_physics.c);
- no turn cap of its own, and the governor's trick chosen as the force
  model chooses it, 2.2 s apart (h3_spec_vehicles.c);
- HALO_H3_FIGHTER_TAG=0 undoes all of it.

These read the source."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HALO2 = ROOT / "port/linux/game/halo2"
VEHICLES = (HALO2 / "h3_vehicles.c").read_text(encoding="latin-1")
PHYSICS = (HALO2 / "h2_vehicle_physics.c").read_text(encoding="latin-1")
SPEC = (HALO2 / "h3_spec_vehicles.c").read_text(encoding="latin-1")


def fighter_branch():
    start = VEHICLES.index("else if (types[q].offset == H3V_VEHI_FIGHTER)")
    return VEHICLES[start:VEHICLES.index("else if (types[q].offset == H3V_VEHI_TANK)", start)]


def test_the_strafe_is_the_blocks_second_speed():
    branch = fighter_branch()
    assert "p->slide[q] = fabsf(h3_cache_readf(cache, at + 0x24 + 4 * q));" in branch
    # (the old reading kept only behind the switch)
    old = branch.index("p->slide[0] = p->slide[1] = p->speed[0];")
    assert branch.rfind('getenv("HALO_H3_FIGHTER_TAG")', 0, old) > branch.index("at + 0x24 + 4 * q")


def test_halo2_keeps_its_fighter_constants():
    assert "#define H2VP_TRICK_WAIT 1.5f" in PHYSICS
    assert "#define H2VP_DIVE_CLIMB 0.4f" in PHYSICS
    assert re.search(r"static boolean h2vp_h3_fighter\(void\)\n\{.*?return h2vp\.halo3 && on;", PHYSICS, re.S)
    for use in ("h2vp_h3_fighter() ? H2VP_H3_TRICK_WAIT : H2VP_TRICK_WAIT",
                "h2vp_h3_fighter() ? H2VP_H3_DIVE_CLIMB : H2VP_DIVE_CLIMB",
                "if (h2vp_h3_fighter() && s->trick)"):
        assert use in PHYSICS, use
    assert "#define H2VP_H3_TRICK_WAIT 2.2f" in PHYSICS
    assert "#define H2VP_H3_TRICK_SECONDS 1.8f" in PHYSICS
    assert "#define H2VP_H3_DIVE_CLIMB 0.0f" in PHYSICS


def test_the_banshee_has_no_turn_cap_of_its_own():
    row = re.search(r'\{ "banshee", SV_BANSHEE, [^\n]*\n\t\t([^\n]*)', SPEC).group(1)
    assert row.split(",")[3].strip() == "0.0f", row
    assert "rule->kind == SV_BANSHEE && !sv_fighter_tag() ? 127.0f : rule->yaw_cap_degrees" in SPEC
    assert "if (apply && sv_yaw_cap(rule) > 0.0f &&" in SPEC


def test_the_governors_trick_is_the_force_models():
    start = SPEC.index("static boolean sv_banshee_trick(")
    body = SPEC[start:SPEC.index("\n}\n", start)]
    for text in ("fabs(i) > 0.75f || fabs(j) > 0.7f", "direction >= 2.5132742f && direction <= 3.7699113f",
                 "direction >= 0.08726646f && direction <= 6.195919f", "SV_TRICK_GAP_SECONDS * TICKS_PER_SECOND"):
        assert text in body, text
    assert "#define SV_TRICK_GAP_SECONDS 2.2f" in SPEC
