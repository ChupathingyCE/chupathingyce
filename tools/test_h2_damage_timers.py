"""Halo 2's damage timers (port/linux/game/halo2/h2_damage.c): a body's and a
shield's stun and recharge, as Halo 2's object_advance_timers has them
(kirklandsig/halo2-decompiled src/damage.cpp @0xd5de0).

The campaign changed with it: a Halo 2 character's own vitality settings
(stun times, body recharge limit and rate, shield recharge rate) take the
place of its model's, a body recharge limit of 0 means no recharge, the
difficulty table's recharge factor scales a body's recharge, and stun times
are rounded to the nearest tick. These tests prove that multiplayer did not
change: every Halo 2 multiplayer biped and vehicle keeps the same stun
ticks, recharge limit and recharge a tick.

The stun rounding is compiled from the source and checked by number against
the old truncation. With HALO_H2_MAPS (or ~/halo-maps/maps_halo2_xbox and
maps_halo2_mcc) the multiplayer maps are read too, so a biped or vehicle
the table below lacks fails here.
"""
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent.parent
DAMAGE = ROOT / "port" / "linux" / "game" / "halo2" / "h2_damage.c"
ENGINE_DAMAGE = ROOT / "source" / "objects" / "damage.c"
AI_SPEC = ROOT / "port" / "linux" / "game" / "halo2" / "h2_ai_spec.inc"

# Every multiplayer biped and vehicle of Halo 2's (Xbox and MCC maps): its
# model's body stun time, body recharge time, body recharge limit and shield
# stun time, in seconds (read with tools/h2_damage_table.py's reader, the
# hlmt's damage info at 0x30, 0x34, 0x38 and 0x98).
MULTIPLAYER = {
    "objects\\characters\\dervish\\dervish": (10.0, 5.0, 1.0, 5.0),
    "objects\\characters\\elite\\elite": (10.0, 5.0, 1.0, 5.0),
    "objects\\characters\\elite\\elite_mp": (10.0, 5.0, 1.0, 5.0),
    "objects\\characters\\masterchief\\masterchief": (10.0, 5.0, 1.0, 5.0),
    "objects\\characters\\masterchief\\masterchief_mp": (10.0, 5.0, 1.0, 5.0),
    "objects\\vehicles\\banshee\\banshee": (2.0, 10.0, 0.2, 0.0),
    "objects\\vehicles\\c_turret_ap\\c_turret_ap": (0.0, 0.0, 1.0, 14.0),
    "objects\\vehicles\\ghost\\ghost": (2.0, 10.0, 0.125, 0.0),
    "objects\\vehicles\\scorpion\\scorpion": (2.0, 7.0, 0.125, 0.0),
    "objects\\vehicles\\scorpion\\turrets\\cannon\\cannon": (1.0, 1.0, 1.0, 0.0),
    "objects\\vehicles\\scorpion\\turrets\\cannon\\cannon_mp": (1.0, 1.0, 1.0, 0.0),
    "objects\\vehicles\\spectre\\spectre": (2.0, 10.0, 0.125, 0.0),
    "objects\\vehicles\\spectre\\turrets\\plasma\\plasma_turret": (0.1, 0.3, 1.0, 0.0),
    "objects\\vehicles\\warthog\\turrets\\chaingun\\chaingun": (0.1, 0.3, 1.0, 0.0),
    "objects\\vehicles\\warthog\\turrets\\gauss\\gauss": (0.1, 0.3, 1.0, 0.0),
    "objects\\vehicles\\warthog\\warthog": (2.0, 10.0, 0.125, 0.0),
    "objects\\vehicles\\wraith\\wraith": (2.0, 7.0, 0.125, 0.0),
}


def function(source, name):
    match = re.search(r"^(?:static |H2_ALIGN )*[a-z][^;\n]*\b" + name + r"\((?:[^;{]*?)\)\s*\n\{", source, re.M | re.S)
    assert match, name
    return source[match.start():source.index("\n}\n", match.end()) + 3]


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


HARNESS = r"""
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
typedef float real;
#define TICKS_PER_SECOND 30
@FUNCTIONS@
int main(int argc, char **argv)
{
	int i;

	for (i = 1; i < argc; i++)
	{
		real seconds = (real)atof(argv[i]);
		/* (before: a body's (short)(seconds x 30), a shield's through a double, both truncated) */
		short body = (short)(seconds * TICKS_PER_SECOND);
		short shield = (short)(long long)((double)seconds * TICKS_PER_SECOND);

		printf("%s %d %d %d\n", argv[i], (int)h2d_ticks(seconds), (int)body, (int)shield);
	}
	return 0;
}
"""


@pytest.fixture(scope="module")
def ticks(tmp_path_factory):
    compiler = shutil.which("cc") or shutil.which("clang")
    if not compiler:
        pytest.skip("no C compiler")
    text = DAMAGE.read_text(encoding="latin-1")
    folder = tmp_path_factory.mktemp("damage_timers")
    (folder / "test.c").write_text(HARNESS.replace("@FUNCTIONS@", function(text, "h2d_ticks")), encoding="utf-8")
    subprocess.run([compiler, "-std=c99", "-Wall", "-Werror", "-o", str(folder / "test"), str(folder / "test.c"), "-lm"],
        check=True)
    times = sorted({repr(f32(t)) for row in MULTIPLAYER.values() for t in (row[0], row[3])} | {"0.9833", "0.35", "0.016"})
    out = subprocess.run([str(folder / "test")] + times, check=True, capture_output=True, text=True).stdout
    return {line.split()[0]: tuple(int(x) for x in line.split()[1:]) for line in out.splitlines()}


def test_multiplayer_stun_ticks_are_unchanged(ticks):
    for name, (body_stun, _, _, shield_stun) in MULTIPLAYER.items():
        new, old_body, _ = ticks[repr(f32(body_stun))]
        assert new == old_body, name
        new, _, old_shield = ticks[repr(f32(shield_stun))]
        assert new == old_shield, name


def test_stun_ticks_round_to_the_nearest(ticks):
    # (29.499 ticks: 29 either way; 10.5 ticks: 10, to even as fistp; 0.48: 0)
    assert ticks["0.9833"][0] == 29
    assert ticks["0.35"][0] == 10 and ticks["0.35"][1] == 10
    assert ticks["0.016"][0] == 0


def test_multiplayer_limits_are_never_0():
    # (a limit of 0 is "no recharge" now, Halo 2's; it was "up to the whole")
    for name, (_, recharge, limit, _) in MULTIPLAYER.items():
        assert limit > 0.0, name


def test_a_model_keeps_its_rate_and_limit_as_written():
    text = DAMAGE.read_text(encoding="latin-1")
    rules = function(text, "h2d_body_rules_get")
    model = rules[rules.index("else"):]
    assert "rules->per_tick = resistance->port_body_recharge_velocity;" in model
    assert "rules->limit = resistance->port_body_recharge_fraction;" in model
    assert "rules->stun_time = resistance->port_body_stun_time;" in model
    # (a character's only where one drives the unit: no AI in multiplayer)
    assert rules.index("h2_ai_character_vitality(") < rules.index("else")


def test_the_difficulty_factor_is_left_out_of_a_multiplayer_game():
    update = function(DAMAGE.read_text(encoding="latin-1"), "h2_damage_body_update")
    assert "if (!game_engine_running())" in update
    factor = update.index("game_difficulty_get_team_value(")
    assert update.rindex("if (!game_engine_running())", 0, factor) > update.index("recharge = rules.per_tick;")


def test_a_shield_without_a_character_keeps_its_rate():
    recharge = function(DAMAGE.read_text(encoding="latin-1"), "h2_ai_spec_shield_recharge")
    assert "!h2_ai_character_vitality(object_index, &character))\n\t\treturn velocity;" in recharge


def test_only_the_machine_that_runs_the_shields_counts_the_stun_down():
    # (Halo 2: a client waits for the host to end the stun; here a client runs no body or shield update at all)
    text = ENGINE_DAMAGE.read_text(encoding="latin-1")
    assert "HALO2(if (objects_update_shields(object_index) && h2_damage_rules_fast()) h2_damage_body_update(object_index);)" in text
    assert "(!network_game_distributed_client() || network_damage_client_runs_shields(object_index))" in text


def test_the_measured_shield_table_is_gone():
    text = AI_SPEC.read_text(encoding="latin-1")
    assert "spec_shields[]" not in text and "spec_shield_of(" not in text


def map_folders():
    if os.environ.get("HALO_H2_MAPS"):
        return [Path(p) for p in os.environ["HALO_H2_MAPS"].split(os.pathsep)]
    home = Path.home() / "halo-maps"
    return [home / "maps_halo2_xbox", home / "maps_halo2_mcc"]


def multiplayer_maps():
    skip = ("mainmenu", "shared", "single_player_shared")
    for folder in map_folders():
        if folder.is_dir():
            for path in sorted(folder.glob("*.map")):
                if path.stem not in skip and not path.stem[:1].isdigit():
                    yield path


def test_the_maps_have_no_other_multiplayer_timers():
    maps = list(multiplayer_maps())
    if not maps:
        pytest.skip("no Halo 2 multiplayer maps (HALO_H2_MAPS)")
    sys.path.insert(0, str(ROOT / "tools"))
    from h2_damage_table import Cache

    for path in maps:
        cache = Cache(str(path))
        for group in ("bipd", "vehi"):
            for tag in cache.tags_of(group):
                if not tag.address:
                    continue
                model = cache.reference(tag.address + 0x34)
                if model is None:
                    continue
                count, info = cache.block(cache.tag(model).address + 0x60)
                if not count:
                    continue
                name = cache.name(tag.index)
                row = (cache.rf(info + 0x30), cache.rf(info + 0x34), cache.rf(info + 0x38), cache.rf(info + 0x98))
                if row[1] <= 0.0 and row[3] <= 0.0:
                    continue  # (no recharge, no shield: nothing these timers do)
                assert name in MULTIPLAYER, "%s: %s" % (path.name, name)
                assert row == pytest.approx(MULTIPLAYER[name], abs=1e-6), "%s: %s" % (path.name, name)
