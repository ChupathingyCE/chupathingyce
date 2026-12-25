"""display.crosshair_position on a Halo 3 level (#3855).

A Halo 3 level draws its own lowered reticle (its camera turned up over the
aim, zoomed too: port/linux/game/halo2/h3_frame.c). "lowered" moved its view
a second time - the reticle off the aim - and the view jumped back as a zoom
began. source/main/main.c's first_person_aim_offset now gives 0 on a Halo 3
level, in a HALO2() hook that asks the mode (a build without the modes is as
before).

These read the source."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAIN = (ROOT / "source/main/main.c").read_text(encoding="latin-1")


def test_halo3_keeps_its_own_reticle():
    start = MAIN.index("real first_person_aim_offset(")
    body = MAIN[start:MAIN.index("\n}\n", start)]
    hook = "HALO2(if (__extension__ ({ boolean halo3_mode_active(void); halo3_mode_active(); })) return 0.0f;)"
    assert hook in body
    # (asked before the view's bounds are read)
    assert body.index(hook) < body.index("viewport_middle = (viewport_bounds->y0")
