#!/usr/bin/env python3
"""The split map for #4377: every file of port/linux/game/halo2 and halo3 -> halo2 | halo3 | titles.
usage: plan.py <repo>  -> prints TSV (file, destination, why); writes split.tsv beside this script if it is missing.
Rules: h3_* -> halo3; h2_* -> halo2; any other name -> titles (the shared folder); a header goes with
its unit (same stem); then the overrides below, each decided from the include and symbol graph
(graph.py / report.py). A file not in the list on a later tree gets the default rule, flagged NEW."""
import sys
from pathlib import Path

TITLES = {  # h2_* (and their headers) that both titles' code uses for their main purpose
    "h2_host_compat": "host calls + the mode's C heap; 24 H3 units, 27 H2, 8 shared",
    "h2_heap": "the mode's heap header; 22 H3 includers, 23 H2",
    "h2_memory_files": "the mode's in-memory files (h2_files_fopen); 12 H3 units, 15 H2, 7 shared",
    "h2_port_stubs": "generation counters + stand-ins; 58 H3 units, 55 H2",
    "h2_engine_stubs": "stand-ins for Ark engine calls; 13 H3, 43 H2, 6 shared",
    "h2_port": "force-included into every unit of the set (HALO2_PORT_HEADER)",
    "h2_build_heap": "the level makers' heap; both makes (h3_level, h3_weapons, ...)",
    "h2_level_keep": "a server's kept levels; both makes (h3_level + 11 H3 registrars)",
    "h2_make_state": "make-state registry header; 15 H3 includers, 4 H2",
    "h2_map_source": "map sources' layouts and features; 21 H2, 3 H3",
    "h2_caps": "'the Halo 2 / Halo 3 converters' limits by platform tier'",
    "h2_state_trace": "per-tick state trace of a Halo 2 / Halo 3 game (tests)",
    "h2_animation": "the animation codec both makes decode with ('Halo 3's codecs are Halo 2's'): 10 H3 users",
    "h2_ce_check": "the kit from a Halo 1 map (scene_pack_ce.c only)",
    "h2_ce_convert": "the kit from a Halo 1 map (scene_pack_ce.c only)",
    "h2_ce_hud": "the kit from a Halo 1 map (scene_pack_ce.c only)",
    "h2_ce_map": "'the Halo 1 map Halo 2 and Halo 3 modes make their kit from'",
    "h2_ce_mcc_sounds": "the kit from a Halo 1 map (scene_pack_ce.c, scene_packs.c)",
    "h2_ce_pause_lists": "'the kit takes for Halo 2 and Halo 3 modes' own' pause menus",
    "h2_net_kinds": "'(Halo 2 and Halo 3 modes)' distributed message kinds",
    "h2_net_stamp": "'(Halo 2 and Halo 3 modes)' the host's build stamp",
    "h2_tag_map": "'(Halo 2 and Halo 3 modes)' name-keyed tag ids for cross-set play",
    "h2_match_loadout": "'a matchmaking game's starting weapons on a Halo 2 or Halo 3 level'",
    "h2_workshop_join": "'Halo 2 and Halo 3: a join's Workshop map got from Steam'",
    "h2_medals_protocol": "the medal keys shared reports read (title_report.c/.h, carnage_report.h, title_results_game.c)",
    "h2_emblem_protocol": "the emblem wire protocol both use (player_look_protocol.h; h3_appearance.c)",
}
HALO2 = {  # non-prefixed files only Halo 2 code uses, or that declare Halo 2 code
    "emblem_net.h": "H2 emblems only (h2_emblem.c, h2_emblem_net.c)",
    "halo2_menu_port.h": "H2 menus only (h2_menu.c, h2_port_stubs.c)",
    "load_profile.h": "h2_texture_stream.c only",
    "native_switch.h": "H2 tick savings switches (h2_ai.c, h2_phantoms.c, h2_render_nodes.c)",
    "units/dual_wield.h": "declares h2_dual_wield.c",
    "ragdolls_props.c": "Halo 2's physics props: 9 H2 headers in; H3 calls one send (h3_objphys.c)",
    "ragdolls_props.h": "with ragdolls_props.c",
    "ragdolls_solver.c": "ragdolls_props.c's solver",
    "ragdolls_solver.h": "with ragdolls_solver.c",
    "ptick.h": "H2 physics' tick (h2_collision_damage, h2_machine_riders, h2_object_sleep, h2_vehicle_physics, ragdolls_props)",
    "rasterizer/vita/rasterizer_vita_custom_programs.h": "the Vita twins of H2's material programs (h2_materials_render.c)",
}

def dest(rel: str):
    p = Path(rel)
    inner = rel.split("/game/", 1)[1].split("/", 1)[1]  # path inside halo2/ or halo3/
    if rel.startswith("port/linux/game/halo3/"):
        return "halo3", "already in halo3/"
    if inner in HALO2:
        return "halo2", HALO2[inner]
    stem = p.name.rsplit(".", 1)[0]
    if stem == "h2_physics_jolt":
        return "halo2", "Halo 2's C face on Rukus: its props (ragdolls_props.c) and vehicle hulls (h2_jolt_hull.c)"
    if stem in TITLES:
        return "titles", TITLES[stem]
    if p.name.startswith("h3_"):
        return "halo3", "Halo 3 / ODST"
    if p.name.startswith("h2_"):
        return "halo2", "Halo 2"
    if "/" in inner:
        return "titles", "engine header override (declares source/ code) for the mode's units"
    return "titles", "not one title's code (format, content, kit, physics, net, results, platform)"

if __name__ == "__main__":
    repo = Path(sys.argv[1]).resolve()
    known = set()
    listing = Path(__file__).with_name("split.tsv")
    if listing.exists():
        known = {line.split("\t")[0] for line in listing.read_text().splitlines()[1:] if line}
    rows = []
    for d in ("halo2", "halo3"):
        for f in sorted((repo / "port/linux/game" / d).rglob("*")):
            if f.is_file():
                rel = f.relative_to(repo).as_posix()
                where, why = dest(rel)
                if known and rel not in known:
                    why = "NEW since the map: " + why
                rows.append((rel, where, why))
    out = "file\tto\twhy\n" + "".join(f"{a}\t{b}\t{c}\n" for a, b, c in rows)
    if not known:
        listing.write_text(out)
    sys.stdout.write(out)
