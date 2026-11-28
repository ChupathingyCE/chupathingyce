"""display.mcc_hud_safe_zone: an MCC map's corner and edge-center anchors in
display.hud_safe_zone's frame when it is on, MCC's own frame as before when it
is off (mcc_hud_anchor_point, port/linux/game/mcc_hud_draw.c)."""
import pytest

from tools.harness import build, function, mutated, read, run


def _sources(source):
    return (("under_test.inc", function(source, "mcc_hud_frame_inset") + "\n" +
             function(source, "mcc_hud_anchor_point")),)


SOURCE = read("port/linux/game/mcc_hud_draw.c")


@pytest.mark.parametrize("case", ["off", "on", "native"])
def test_mcc_hud_safe_zone(case):
    status, output = run(build("mcc_hud_safe_zone", _sources(SOURCE)), case)
    assert status == 0, output


def test_negative_control_setting_ignored():
    # (the setting never read: on draws MCC's frame, and the case fails)
    broken = mutated(SOURCE, 'config_boolean("display.mcc_hud_safe_zone")', "0")
    status, output = run(build("mcc_hud_safe_zone", _sources(broken)), "on")
    assert status == 1, output


def test_setting_is_off_by_default():
    config = read("port/linux/src/port_config.c")
    assert '{ "display.mcc_hud_safe_zone", _config_boolean, "false",' in config
