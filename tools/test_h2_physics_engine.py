"""Halo 2 mode's physics engine switch, halo2.physics_engine
(port/linux/game/halo2/h2_jolt_hull.c): "classic", the default, plays the
vehicles as before; "rukus" puts the Warthogs' and the Scorpion's hulls on
Rukus. A joiner plays as its host does: the host says which in its build
stamp's fifth byte (h2_net_stamp.c), which builds before it sent as 0.

These read the source. The behavior is measured with the probe
(HALO_H2_PROBE, h2_spec_probe.c) on both engines."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HALO2 = ROOT / "port" / "linux" / "game" / "halo2"
HULL = HALO2 / "h2_jolt_hull.c"
STAMP = HALO2 / "h2_net_stamp.c"
CONFIG = ROOT / "port" / "linux" / "src" / "port_config.c"


def read(path):
    return path.read_text(encoding="utf-8", errors="replace")


def function(text, start):
    body = text[text.index(start):]
    return body[:body.index("\n}\n")]


def test_the_setting_defaults_to_classic():
    config = read(CONFIG)
    entry = config[config.index('{ "halo2.physics_engine", _config_string'):]
    entry = entry[:entry.index("},")]
    assert '"\\"classic\\""' in entry and '"HALO_H2_PHYSICS_ENGINE"' in entry
    assert '{ "halo2.physics_engine", { "classic", "rukus", NULL }, "\\"classic\\"" },' in config
    assert "`halo2.physics_engine`" in read(ROOT / "docs" / "settings.md")


def test_only_rukus_turns_the_hulls_on():
    setting = function(read(HULL), "boolean h2_jolt_hull_setting(void)\n{")
    assert 'getenv("HALO_H2_PHYSICS_ENGINE")' in setting
    assert 'config_string("halo2.physics_engine")' in setting
    assert '!strcasecmp(setting, "rukus")' in setting
    # (the older test variable still turns it on when nothing is set)
    assert 'getenv("HALO_H2_JOLT_HULLS")' in setting


def test_it_is_decided_as_a_map_starts_and_a_joiner_follows_its_host():
    enabled = function(read(HULL), "static boolean h2jh_enabled(void)\n{")
    assert "h2jh.decided_generation != halo_map_generation" in enabled
    assert "_game_connection_network_client" in enabled and "h2_net_stamp_host_physics()" in enabled
    # (a host that said nothing, -1, or 0: classic)
    assert "host > 0 && (host & H2_NET_STAMP_PHYSICS_RUKUS) != 0" in enabled
    # (turned off: the hulls' bodies let go)
    assert "h2_physics_jolt_remove_body(h2jh.hulls[i].body)" in enabled


def test_the_host_tells_it_in_the_stamp():
    text = read(STAMP)
    send = function(text, "void h2_net_stamp_send(long machine_index)")
    assert "message.entry[4] = h2_jolt_hull_engine_rukus() ? H2_NET_STAMP_PHYSICS_RUKUS : 0;" in send
    handle = function(text, "void h2_net_stamp_handle(")
    assert "h2_net_stamp.host_physics = (int)entry[4];" in handle
    assert re.search(r"H2_NET_STAMP_PHYSICS_RUKUS = 1,", read(HALO2 / "h2_jolt_hull.h"))


def test_the_hull_keeps_the_classic_drag():
    # (the Warthog's hull damping is 0: on it, it came off the level faster
    # than the original game and lost nothing in the air)
    make = function(read(HULL), "static struct h2jh_hull *h2jh_make(")
    assert ("desc.linear_damping = d->hull_linear_damping > d->linear_damping ? d->hull_linear_damping : d->linear_damping;"
            in make)
