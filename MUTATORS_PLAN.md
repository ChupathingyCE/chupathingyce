# Plan: porting GulchCE's mutators and add-ons to Chupathingy

This is the working plan for the rest of the port. It replaces the plan in
`origin/mods:AGENTS.md` (2026-12-16), which was written before any code was
ported. Keep this file out of upstream pull requests. When a step lands,
update "Status" at the end.

## Sources

| What | Where | Revision |
| --- | --- | --- |
| The code to port | `../GulchCE`, branch `mutators-playground-gulchce` | `f4ae23ca4` (GulchCE main `6fb0a0363` plus clmb's 9 commits: 193 files, +25,512/−363) |
| Its specification | `../GulchCE/docs/mutators.md`, `../GulchCE/docs/addons.md` | the same |
| Real mutators to test with | `../clmb-mutator-repo` | `530e1e9` |
| The work so far | `mutators` (local and `origin/mutators`) | `92ee586bc`: 18 commits on `22fe04b36` (2026-12-16) |
| The work, on `main` | `mutators-next` (local only, worktree `../chupathingyce-next`) | the same commits plus the plan and step C, on `ae73b0c88` (step A) |
| Upstream | `main` | `095e5b967` (2026-12-26): **3,555 commits after `mutators`' base** |

The GulchCE change: `git -C ../GulchCE diff 6fb0a0363...f4ae23ca4`.
Ours so far: `git diff main...mutators` (69 files, +7,867/−24).

## Terms

- A **mod** is Chupathingy's local resource pack (`docs/mods.md`, `game.mods`,
  `mods/`). It never goes over the network and never changes the rules.
- A **mutator** changes the rules, so every machine in a game plays the same
  ones (`docs/mutators.md`, `game.mutators`, `stock_mutators/`, `mutators/`).
- An **add-on** is a `.cevehicle` or `.ceweapon` file that a mutator names.
  It holds one vehicle or weapon and every tag it uses.

Keep mods and mutators apart in code, folders, settings and menus.

## Where it stands

From the `mutators` branch's commits and docs. Not built or tested again for
this plan.

| Old phase | State | Commits | Notes |
| --- | --- | --- | --- |
| 0. Agreement | **Not done** | | No upstream issue. No row in `docs/permissions.md` for clmb's GulchCE mutator code. Module still `content`, not reviewed |
| 1. Files and tag edits, local | Done | `4e8e03973`…`d97ba276d`, `66d0085f7`, `c9916534e` | `port_mutators.c`, `mutators.c`, `mutator_tags.c` (on `tag_schema`, no separate `tag_walk.c`), `mutator_tag_memory.c`, the four stock mutators, settings, `HALO_PORT_MUTATORS`. Tests: `mutators_test.c`, `mutator_tag_memory_test.c`, `tools/test_mutators.py`. **No parser fuzzer yet** (`mutators_fuzz.c`) |
| 2. Poses, deaths, explosions, options | Done | `1991332ff`, `df5985229`, `a37ba2335`, `0dfeb1e5f` | `object_pose.c` (with the node-matrix memo), `object_death.c`, `explosion_decals.c`, `[[option]]`, paintball |
| 3. Menus | Done (with step C) | `552870e9c`, `70b4a4ff0`, `08f315687`, step C | MUTATORS in GAME SETUP (both menu sets, before the lobby and from it) and the Guide's MODS page; the mods' load order on the same page. See "Step C" |
| 4. Network games | Done, with a new design | `92ee586bc` | See "The network design as built". Tests: `delta_mutators_test.c`, `delta_fuzz.c`, `tools/test_delta_mutators.py` |
| 5. Add-ons and stock tags | Not started | | A mutator with `addon`, `addon_weapon_menu` or `place` shows CAN'T PLAY |
| 6. Native HS scripts | Not started | | A mutator with `script` shows CAN'T PLAY |
| 7. Downloads and repositories | Not started | | |
| 8. Dedicated server | Partly | | The server hosts and sends the mutators in its `game.mutators`. Playlists and game types can't name mutators yet |

The `mutators` branch also commits `.xibe/memory.jsonl`; `mutators-next`
doesn't. Leave it out of every pull request.

### The network design as built

This replaces the old plan's MUTATOR_LIST/MUTATOR_STATE design. Every
capability bit is taken, and sending the edits means a client needs no files.

- **Opt-in.** Bit `0x10` of the modes field of HELLO and WELCOME
  (`DELTA_WIRE_MODES_MUTATORS`). It comes after the game modes' bits 0–3.
- **One message.** Type 48, MUTATORS, host to client. It carries the host's
  resolved edit bytes (at most 32 KiB) in 1 KiB pieces, with a generation
  number. All pieces are sent at once on a change, at most 4 to a client a
  frame, then the whole set again every 5 seconds.
- **The client checks the bytes.** Its own build checks each edit with the
  same rules as a local `mutator.toml`, then plays the set in place of its
  own `game.mutators`.
- **Room-wide.** A host whose set isn't empty drops machines without Delta or
  without the bit, after their handshake window ends. A machine joining a game
  in progress waits until it has the whole set, for at most 10 s.
- **Docs.** `docs/delta/peer.md` "Mutators", `registry.md`/`.json` (type 48
  marked "proposal, built in Chupathingy, not released").

What this means for later phases:

- An add-on (10–14 MB) can't go in a 32 KiB set.
- A script is code, not checked data.

Both need more than "send the edits" (phases 5 and 6 below).

## Rules for this work

From `CONTRIBUTING.md` and the old plan. They still apply:

1. **The legacy protocol doesn't change.** None of GulchCE's session
   agreement is ported: network versions 32747/32748, the admission envelope,
   distributed messages 112/113, script input in relayed actions, and mutator
   files over map sharing. Networked mutators use Delta Peer only.
2. **The 32-bit builds stay byte-identical.**
   - Every `source/` hook goes under `HALO_PORT_MUTATORS` (or
     `HALO_GAME_BROWSER && HALO_PORT_MUTATORS`) and calls one function, which
     returns at once when no mutator is on.
   - Run `tools/port_neutrality_check.py` before each pull request.
   - List every changed `source/` unit in the pull request.
3. **Every new compiled file** gets a row in `tools/modules.txt` and the
   compile-flags baseline (`docs/modules.md`).
4. **One change per pull request**, against `main`.
   - Say which platforms you built and ran it on.
   - Say that it was largely written by an AI agent.
   - Commit messages use the house style, `Mutators: what changed, in plain
     words`.
5. **Inert when off.**
   - Nothing new is sent and no tag changes.
   - The only file written is `stock_mutators/`.
   - `tools/test_determinism.py` replays a stock game identically.
6. **Port the behaviour, not the code.** Write against Chupathingy's own code
   (`tag_schema*`, `ce_*`, `pal_tags.c`, Delta).
7. **Licence.**
   - GulchCE is AGPL-3.0-or-later; Chupathingy is GPL-3.0-or-later.
   - Only clmb's own lines come over, relicensed by him. Add his row to
     `docs/permissions.md` in the first pull request.
   - Anything of chestahh's, OpenCE's or other contributors' in those files is
     rewritten or covered by an existing permission row.
   - Never read OpenCE code from after its licence change.
8. **64-bit first.** Tag pointers in LP64 builds are 32-bit Xbox addresses
   (`xbox_pointer()`/`xbox_address()`). GulchCE has no 64-bit build.
9. **Keep `../clmb-mutator-repo` playable** by both GulchCE and Chupathingy:
   the same folders, the same `mutator.toml` keys and the same index format.

## Step A: bring `mutators` up to `main`

**Done** on `mutators-next`, cut from `upstream/main` `ae73b0c88`
(2026-12-26). All 20 commits were replayed in order, including this plan and
step C. `.xibe/memory.jsonl` was left out. The table below is where each file
went. One more commit adds the new units to `tools/compile_flags/`.

Conflicts resolved by hand:

- `guide.c`: Shadowrun's EXTRAS rows (`extra_of`) now come before the
  mutators' rows. `settings_before_mutators()` counts them.
- `menu_functions.c`: `main`'s ITEM RESPAWN and HOST SPECTATES rows are kept
  beside MUTATORS.
- `delta_wire.h`, `delta_peer.c`: HELLO sends `local_modes(peer)` and the
  local-players byte.
- `network_client_manager.c`: the mutators' client frame goes after
  Shadowrun's console link, in the Delta client frame.
- `game.c`, `server_stubs.c`, `docs/settings.md`, `docs/delta/peer.md`
  (type 48 after 44–47), `test_port_config.py`, `test_mutators.py`.

Checked on Linux in the sandbox:

- `ninja linux linux64 server` builds and links, with no warnings in the
  mutators' units.
- `tools/test_mutators.py` and `tools/test_delta_mutators.py` pass, except
  the two C checks. ASan can't start in the sandbox (`personality()`), so
  those were run with UBSan alone instead, and print `ok`. The maps test
  skipped: no maps here.
- `tools/test_port_config.py`: 328 ok, `test_rows_mutators` on all six kinds.
- `tools/test_console_gates.py`: 44 passed. `tools/modules.py check`: ok.
- `tools/compile_flags.py check`: linux, linux64 and android64 match the
  new baseline. server-x64 differs only by this machine's toolchain
  (`-DHALO_MUSL` for `--target`); its baseline gained only the 7 new units.
  server-x86 isn't configured here.
- `tools/port_neutrality_check.py --base upstream/main` (with
  `--include-after` the FFmpeg headers in `build/linux/ffmpeg/{src,build,va/include}`):
  917 of 935 units byte-identical. Nine `source/` units differ:
  `cache_files`, `effects`, `game`, `network_client_manager`,
  `network_server_manager`, `object_types`, `objects`, `render_objects`
  (through `objects.h`'s inline `object_get_render_bounding_sphere`) and
  `units`. This is because `HALO_PORT_MUTATORS` is on in the 32-bit desktop
  build. **Decide before step B**: turn the gate off for 32-bit builds, or
  agree that rule 2 means the byte-matching build only and list the nine
  units in each pull request.

Not run: windows64, macos and android64_apk (no toolchains; Android's FFmpeg
fails in the sandbox), `tools/test_determinism.py` (needs maps), the fuzzers
(`tools/test_host_fuzz.py`: ASan again), and nothing was played in a game.

The original instructions follow.

`main` has moved a long way. Most importantly, units are moving into
`port/common/<module>/{game,host}/` (`docs/modules.md`). Don't merge 3,555
commits into `mutators`. Instead, cut `mutators-next` from `main` and replay
the 18 commits onto it, fixing paths as you go.

New units go to the content module's folders (or `port/common/modes/mutators/`
if review picks that module; see the open questions). Headers stay in
`port/linux/game/` and are named by relative path, as moved units do now
(`../../../linux/game/mods.h`).

| On `mutators` | On `main` now |
| --- | --- |
| `port/linux/src/port_mutators.c` | `port/common/content/host/port_mutators.c` (beside `port_mods.c`) |
| `port/linux/game/mutators.c`, `mutator_tags.c`, `mutator_tag_memory.c`, `object_pose.c`, `object_death.c`, `explosion_decals.c` | `port/common/content/game/` (beside `mods.c`, `tag_schema_*.c`, `content_sha256.c`) |
| edits to `port/linux/game/guide.c` | `port/common/ui/game/guide.c` (moved by `ae7bb54d7`) |
| edits to `port/linux/game/menu_game_setup.c` | `port/common/ui/game/menu_game_setup.c` |
| edits to `port/linux/game/menu_functions.c`, `port/linux/src/settings_rows.c`, `port_config.c`, `delta_*`, `network_rules.h` | same paths, but heavily changed on `main` (`port_config.c` ±574, `settings_rows.c` ±308): re-apply by hand |
| `source/` hooks (9 units, 17 `#ifdef` blocks) | same units; re-find each by function name (`scenario_tags_load`/`unload`, `unit_died`, `effect_generate_part`, `object_compute_node_matrices`, `object_type_preprocess_node_orientations`, the game's new-game path, the server's late-joiner wait and frame) |

Check again on `main` before replaying:

- `HALO_PORT_MUTATORS`'s console exclusions against the current
  `halo_port_features.h` (26 lines changed there), `tools/console_build.py` and
  `tools/test_console_gates.py`.
- Delta numbers. As of `095e5b967`, `main` ends at type 47
  (`_delta_message_shadowrun_request`) and uses mode bits `0x01`–`0x08`, so 48
  and `0x10` are still free.
  - `main` has added `NETWORK_RULES_MODE_HEADHUNTER` without a mode bit.
    Agree with whoever takes the next mode bit that `0x10` is the mutators'.
  - HELLO now has a local-players byte and 3 reserved bytes after the modes
    field. MUTATORS doesn't touch them.
- `tools/embed_assets.py`, `tools/port_settings.py`,
  `tools/test_port_config.py`, `menus.json` and `docs/settings.md`, which all
  changed on `main`.
- The test locations and runners: `port/linux/tests/*_test.c` and
  `tools/test_*.py`.

Then rebuild with `ninja linux linux64 windows64 macos android64_apk server`
and run `tools/test_mutators.py`, `tools/test_delta_mutators.py`,
`tools/test_port_config.py`, `tools/test_console_gates.py`,
`tools/test_determinism.py` and `tools/port_neutrality_check.py`.

## Step B: upstream what is done

Phase 0 comes first:

- Open an upstream issue covering the scope, Delta's type 48 and mode bit
  `0x10`, and the order of the work.
- Add the permissions row.
- Settle the module name.

Then split `mutators-next` into these pull requests, each cut from `main`:

1. `Mutators: mutator.toml files and their tag edits, in local games`. Phase 1,
   with the parser fuzzer added (`port/linux/tests/mutators_fuzz.c`, run by
   `tools/test_mutators.py`) and `docs/mutators.md` without its network
   section.
2. `Mutators: poses, deaths, explosions and options`. Phase 2.
3. `Mutators: MUTATORS in GAME SETUP and the Guide's MODS page`. Phase 3 as
   far as it goes.
4. `Mutators: network games play the host's mutators, over Delta Peer`.
   Phase 4, with the `peer.md`/registry rows and `tools/crossplay_test.py`
   (our builds play together; OpenCE and 1.0.10 clients are refused cleanly).

Once each pull request is merged, merge `main` back into `mutators-next`.

## Step C: finish phase 3 (menus)

Done:

- **The server settings are GAME SETUP.** GulchCE put MUTATOR OPTIONS in the
  PC menus' Server Setup. Chupathingy's counterpart is GAME SETUP
  (`host_setup.xml`, `menu_functions.c`). In both menu sets it opens between
  Select Map and the lobby when you host (`host_setup_patch` in
  `menu_tags.c`). The lobby's GAME SETUP row (`lobby_screen.c`, beside CHANGE
  MAP and ADD PLAYERS) and split screen open it too. Its MUTATORS list was
  already there from phase 3's commits: each mutator ON, OFF or CAN'T PLAY,
  with the reason as its help, then the options of those that are on.
  Nothing more was needed.
- **The Mods menu is the Guide's MODS page.** Neither the Chupathingy main
  menu (six rows with DELTA, the last at y 427) nor SETTINGS (nine rows,
  SAVE CHANGES fixed at y 368) has room for another row. So under MODS
  FOLDER, LOAD ORDER lists every mod, the one loaded last at the top:
  - A, left and right turn it on and off; Y and X move it.
  - It shows CAN'T PLAY, or says why it plays out of order or conflicts.
  - Each change is kept in `load_order.toml` and played at once
    (`mods_apply`), in local games only.
  - Code: `port/linux/game/guide.c` (`mod_rows`, `mod_toggle`, `mod_move`),
    under `HALO_MODS`. Docs: `docs/mods.md` "The Mods menu".

Left for later:

- The setup screen's Settings still shows MUTATORS and MUTATOR OPTIONS as
  text (`_kind_text` in `settings_rows.c`).
- A main-menu row, if the main menu is ever laid out with room for one.

## Phase 5: add-ons and stock tags

GulchCE: `addons.c` (2,420), `addon_file.h`, `stock_tags.c` (1,072),
`custom_edition_geometry.c`, `tools/addon_build.c` (2,297),
`tools/inspect_addon_pose.py`.

Settle these first, as prototypes:

1. **Tags in the Xbox window (64-bit).**
   - GulchCE `malloc`s an add-on's tags and writes host pointers into them.
   - Here they must go in the free end of the tag cache: take room as
     `mutator_tag_memory.c` already does for copied blocks.
   - Every block, data and reference address written goes through
     `xbox_address()`.
   - Prove it with the Falcon on `linux64` before writing the rest.
2. **The file format.**
   - Compare each group's layout in `addon_file.h` (GulchCE's layouts, "but
     for gbxmodels") with `tag_schema*.c`.
   - Rule 9 wins: read GulchCE's format version as it is, converting on load
     wherever a layout differs. Don't bump the version, so the `falcon`,
     `dmr` and `grappling_hook` files in `../clmb-mutator-repo` keep working
     in both games.
   - Bump the version only if conversion can't be done. In that case the
     repository carries both files.
3. **Converters.**
   - Map GulchCE's `custom_edition_addon_models_convert`,
     `custom_edition_bitmap_channel_order`, `custom_edition_sounds_decode`,
     `custom_edition_stock_model_make` and `custom_edition_cache_*` onto
     `port/common/content/game/ce_models.c`, `ce_resources.c`, `ce_hud.c`
     and `content_vorbis.c`.
   - Write the missing pieces against those files, not GulchCE's.

Then, one pull request each where practical:

- **The loader.**
  - Check the sections, lay the tags out as a Custom Edition map's, and run
    `tag_validate` on the add-on's tags only.
  - Resolve imports, append to the table in mutator order, and re-index
    references.
  - Add icon texts and seat labels.
  - Undo everything at unload, in reverse order, beside `mutator_tags_unloaded`.
  - Add-ons go in before `menu_tags_loaded`, whose indices differ between
    machines.
  - MCC maps are left out at first.
- **Reads.**
  - `cache_file_read` (`source/cache/cache_files_windows.c`) for samples.
  - `texture_cache_bitmap_valid`/`texture_cache_start_loading_bitmap`
    (`source/cache/xbox_texture_cache.c`) for pixels.
- **The game's hooks** (`source/game/game_engine.c`/`.h`):
  - `game_engine_vehicle_placement_allowed`,
    `game_engine_loadout_weapon_definition`, `game_engine_remap_vehicle`,
    `game_engine_remap_weapon`, `game_engine_get_starting_location_rating`
    and `handle_custom_starting_equipment`;
  - `object_types_place_objects` (`[[place]]`);
  - the ITEM OPTIONS and VEHICLE OPTIONS spinners (`source/interface/ui_widget.c`,
    `source/saved games/playlist_profile.c`);
  - the HUD and messaging icons (`hud_draw.c`, `hud_messaging.c`,
    `hud_weapon.c`);
  - `addon_weapon_menu = false`.
- **Stock tags** on `pal_tags.c`. Off on consoles that set
  `HALO_CONSOLE_CE_SHARED_TAG_CACHE` (they compile no mutator code anyway).
- **The builder.** `tools/addon_build.c` as a host tool reading maps with
  `port/linux/src/ce_reader.c`, built by `configure.py` like `map_validate.c`.
- **Network.**
  - The MUTATORS set can't carry add-on bytes. Add a record to the set naming
    each add-on by file name, size and SHA-256, in play order (MUTATORS
    version 2).
  - A client without a matching file leaves with "The host plays an add-on
    you don't have: <name>" until phase 7 gives downloads.
  - Update `peer.md`, `delta_fuzz.c` and `delta_mutators_test.c`.
- **Result:** `falcon` and `dmr` from `../clmb-mutator-repo` play locally and
  online on `linux64`, `windows64` and `android64_apk`.

## Phase 6: native HS scripts

GulchCE: `mutator_hs.c` (421), `mutator_scripts.c` (1,831), plus hooks in
`hs_compile.c` (+220) and `hs_runtime.c` (+123).

- **The compiler.**
  - Mutator scripts get their own tables, stack and context.
  - Map scripts must compile and run exactly as before, including MCC's and
    OpenSauce's extensions (`port/common/modes/opensauce/game/opensauce_survey.c`)
    and Lua's `execute_script`.
  - "Host functions before engine functions" applies to mutator scripts only.
- **`--check-script <file>`** in `port/common/server/host/server_platform.c`,
  with `tools/test_mutator_scripts.py`. Exit 0 if it compiles, 1 if not.
- **Controls.**
  - `[script.menu]` rows on Controls Setup
    (`port/common/ui/game/controls_screen.c`, `menu_controls.c`), with input
    from `port/common/input/host/xinput_sdl.c` and `touch_input.c`.
  - A player's settings go in `settings.toml` beside the script.
- **The view.**
  - Hook `render_window` (`render.c`), `director.c`,
    `port/common/ui/game/follow_camera.c` / `following_camera.c`,
    `aim_assist.c`, `player_control.c`, `players.c` and `hud_weapon.c`.
  - A third-person view while alive is new here: `follow_camera`'s host rule
    covers only waiting to respawn.
- **Script models** are never networked or saved (`object_new`, and
  `source/saved games/game_state.c` before save and after load).
- **Network.**
  - The client needs the script to run it.
  - Proposal: the set carries the script's source (at most 32,767 bytes) and
    SHA-256.
  - A client runs a host's script only with `network.mutator_host_scripts`
    on (asked once, as Lua is), and otherwise leaves with a reason.
  - Controls held go client to host in a new MUTATOR_INPUT (type 49,
    proposal): sequence (2), count (1), then for each local player its index
    (1) and controls held (1). Sent on each change (three times), and every
    500 ms while a control is held.
  - Prototype the grappling hook's velocity against client prediction and
    corrections first (old risk 4).
- **Result:** `third_person` and `grappling_hook` play locally and online.

## Phase 7: downloads and repositories

- `mutator_downloads/`, quarantined as map downloads are
  (`port/linux/src/map_download.c`).
- A mutator repository given by link: read its `mutator-index.toml` (format 1,
  as `../clmb-mutator-repo` has it), list its mutators, and install the chosen
  ones into `mutators/`. Check every file's size and SHA-256. Follow
  `port/linux/src/map_repo.c`.
- A client missing a host's add-on or script fetches it by SHA-256 from a
  repository the host names. Fetching from the host itself waits until a
  transport is agreed (Delta pieces at TABLE's rate would take over 40
  minutes for the 13.4 MB DMR).
- `network.mutator_download` (off means missing content refuses the join).
- `tools/mutator_index.py` and `--check`, ported as they are.

## Phase 8: the dedicated server

- Playlist entries and game type files name their mutators and option
  percentages (`server/docs/playlists.md`, `server/gametypes/`, `server/playlists/`).
- The web UI and `rcon` show what is on.
- `server/CHANGELOG.md`.

## Not ported

- GulchCE's session agreement and `port/linux/mutator_network_format.txt`.
- `network_mutators.c`, `mutator_share.c`, `mutator_protocol.c`, and the map
  sharing changes for mutators.
- MCC sharing, the web port, and the camera-protocol changes
  (`third_person_protocol.c`, `test_camera_*`, `test_mcc_*`).
- `port/android/guest/runtime/guest_setjmp.c` (only the unreleased 32-bit
  `android_apk` needs it).
- `tools/harness`. Its tests are rewritten as `port/linux/tests/*_test.c` and
  `tools/test_*.py`.
- More grenade types (GulchCE's "Planned"; not started there either).

## Each pull request

- Builds with `ninja linux linux64 windows64 macos android64_apk server`.
- Passes the existing tests, `tools/port_neutrality_check.py` and
  `tools/test_determinism.py`.
- Leaves a stock game unchanged with no mutator on.
- Updates `docs/mutators.md` (and a new `docs/addons.md` from phase 5),
  `docs/settings.md`, `port/linux/README.md`'s settings table, the links in
  `docs/mods.md` and `docs/developers.md`, and the release notes.
- In the agent sandbox, give pytest `TMPDIR` and `--basetemp` inside the
  workspace, because nothing runs from `/tmp`.

## Open questions

1. **Module:** `content` (as now) or a new `modes/mutators`
   (`port/common/modes/mutators/`)? Ask in the phase 0 issue.
2. **Registry:** approval for type 48 and mode bit `0x10`, and later type 49
   and MUTATORS version 2. All are proposals until the registry takes them.
3. **Add-on format:** can every group convert on load from GulchCE's
   layouts, so that one `.cevehicle`/`.ceweapon` plays in both games?
4. **Scripts online:** send the source in the set, or require the file
   locally by SHA-256?
5. **Add-on bytes:** ever over Delta, or only from repositories?

## Status

- [x] A. `mutators-next` cut from `main`, the commits replayed onto the new paths, built and tested on Linux (see "Step A" for what wasn't)
- [ ] B0. Upstream issue, permissions row, module agreed
- [ ] B1. Files and tag edits, local (with the parser fuzzer)
- [ ] B2. Poses, deaths, explosions, options
- [ ] B3. GAME SETUP and Guide menus
- [ ] B4. Network games over Delta (type 48, mode bit `0x10`)
- [x] C. Mods menu (the Guide's MODS page: mods' load order and on/off, beside the mutators); MUTATORS in GAME SETUP in both menu sets (already there)
- [ ] 5. Add-ons and stock tags (prototypes first: Xbox window, format, converters)
- [ ] 6. Native HS scripts (prototype first: script motion against prediction)
- [ ] 7. Downloads and repositories
- [ ] 8. Dedicated server playlists and game types

*Last edited: 2026-12-26*
