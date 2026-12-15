# Halo 3 in Project Ark

Halo 3 is Project Ark's second game ([ark.md](ark.md)): the player's own
Halo 3 maps played on this engine, from the Xbox 360 disc or from MCC. It is
an early look, built only with `configure.py --ark`, and it comes in a series
of small pull requests. This page is its README: what is in so far, how to
build and try it, how to test a change, and what is still open.

## What is in so far

| Step | What it adds | State |
|---|---|---|
| 1 | The game picked (`halo3`), its maps found | in |
| - | A per-tick state trace, to check a change plays the same | in |
| - | The engine asks the mode for a Halo 3 map's level (made as it loads, no file) | in |
| 2 | Its maps' tags read (the 360's and MCC's cache files) | this page's pull request |
| 3 | Its levels made (structure, collision, objects), then drawn: textures, lighting, sky | next |
| 4 | Its objects: bipeds, weapons, vehicles, physics | later |
| 5 | Its AI | later |
| 6 | Its sounds and music | later |
| 7 | Its HUD | later |
| 8 | Its campaign scripts | later |

After step 1 the mode is picked and its maps are found, but nothing of Halo 3
is loaded yet: the game says so in its terminal output and plays Halo as before. Each
later step adds its part to this table and to "Try it" below.

## Build it

The 32-bit Linux desktop build, with the mode:

```sh
python3 configure.py --portable --ark
ninja linux
```

Without `--ark` (every other build) the mode's code isn't compiled at all,
and Halo plays exactly as it does without it.

## Bring your own Halo 3 maps

No Halo 3 file ships, and none is downloaded or copied. The mode reads the
player's own maps in place, from the first of these that holds them:

1. A `maps_halo3` folder in the data root (beside `maps`): a copy of, or a
   link to, the maps folder of your own Xbox 360 Halo 3 disc, or of MCC's
   `halo3/maps`.
2. MCC's install in your Steam library (`halo3/maps`), read in place.

A folder counts once it holds a Halo 3 `shared.map`: the Xbox 360's (a
big-endian cache file, version 11) or MCC's (version 13, with no
`textures.dat` beside it; Halo 2's MCC folder has one and is Project Ark's
Halo 2).

Never commit, attach or post game files, or pictures and recordings made from
them, in issues or pull requests.

## Try it

Pick the game for one run, skipping the setup screen:

```sh
HALO_PACK_MENUS=halo3 build/linux/chupathingy --play
```

The game's terminal output then says where the maps were found and that the
mode is on:

```
chupathingyce: ark: the player's Halo 3 maps are in maps_halo3
chupathingyce: ark: Halo 3 is on (an early look: offline and split screen), its maps in /path/to/maps_halo3
```

or, without the maps, `ark: Halo 3 is picked, but its maps are not here`.
The game itself plays Halo until the next steps land.

To ask for a Halo 3 map by name (a split screen game on it, no menus):

```sh
HALO_PACK_MENUS=halo3 HALO_NETWORK_TEST=local:guardian@halo3 build/linux/chupathingy --play
```

The engine asks the mode for the map's level: a Halo 3 level has no cache
file, it is made in memory from the player's map as it loads. Until its cache
files are read (step 2) and its levels made (step 3), the terminal says
`ark: halo3: guardian could not be made playable: ...` and the game stays on
its menu.

The setup screen's Play list offers Halo 3 only once its levels play
(`ARK_HALO3_PLAYABLE` in `port/linux/include/ark_names.h`); a local build can
add `-DARK_HALO3_PLAYABLE=1` to see the row. In the mode, games on other
machines aren't joined and machines from elsewhere are refused, as in
Project Ark's Halo 2.

### Check your maps

With step 2 the mode reads Halo 3's cache files (`port/linux/game/ark/h3_cache.c`):
MCC's as they are, the Xbox 360 disc's translated into MCC's layout in memory
(`h3_x360.c`: the header and sections big-endian, each tag rebuilt field by
field by the tables in `h3_x360_tags.inc`). To see that your maps read:

```sh
HALO_PACK_MENUS=halo3 HALO_ARK_H3_CHECK=1 build/linux/chupathingy --play
```

One line per map: its kind, how many tags it has and how many hold data,
its scenario, and how many scenarios, structure BSPs, bitmaps, models,
bipeds, vehicles, weapons and sounds it holds; a map that can't be read says
why.

### The 360 layout tables

`h3_x360_tags.inc` is generated: field offsets, sizes and byte-swap kinds of
each tag group on the 360 and in MCC, lined up by field name, from the
public Assembly plugins (XboxChaos/Assembly, used as a data-format map only).
`tools/h3_x360_tables.py` makes it again from Assembly at fd14ef3, byte for
byte (its docstring has the commands). Don't edit the file by hand: change the
generator, or the plugins' commit, and check the maps still read.

## Test a change

- `python3 -m pytest tools/test_ark_halo3_files.py`: where the maps are
  found, on made-up folders (no game file needed).
- `python3 -m pytest tools/test_ark_map_formats.py`: a map's format from its
  header (the 360's, MCC's), on made-up headers.
- `python3 tools/port_neutrality_check.py`: Halo itself must stay byte for
  byte the same. No game unit (`source/`) may differ.
- **Does it still play the same?** A build with `--ark` writes a per-tick trace
  of the game when asked (`port/linux/game/ark/ark_state_trace.c`):

  ```sh
  HALO_STATE_TRACE=before.csv HALO_PACK_MENUS=halo3 build/linux/chupathingy --play
  ```

  One row a tick per player: position, velocity, aim, vitality, weapon, and
  digests of every object's, actor's and the player unit's state.
  `HALO_STATE_TRACE_OBJECTS` and `HALO_STATE_TRACE_ACTORS` add a row per object
  and per AI actor. Play the same inputs before and after a change (a recorded
  game, or the scripted test input) and compare:

  ```sh
  python3 tools/state_trace_diff.py before.csv after.csv
  ```

  It prints the first tick and field that differ, or nothing and exit 0 when
  the runs agree. `python3 -m pytest tools/test_state_trace_diff.py` tests the
  tool itself.
- The CI tests (`.github/actions/linux-tests`) and
  `tools/test_determinism_local.py` (Halo's own replays).
- Code under `source/` is also built for the consoles: a change there needs
  `ninja xbox` before it is merged.
- **Hooks in the shared code.** A call from `source/` into the mode is one
  line, `ARK(code)` or `ARK_ELSE(with_mode, without)`
  (`port/linux/include/ark_hooks.h`): without `--ark` it is nothing, so each
  unit compiles line for line as before. A hook needing more than a line is a
  `#ifdef HALO_ARK` block calling into `port/linux/game/ark_mode.c`.
  `python3 -m pytest tools/test_ark_hooks.py` checks the macros and that every
  hook closes on its line.

## Where its Halo 3 knowledge comes from

- **The player's own maps.** Every count and offset is checked against the
  file.
- **Public data-format maps.** Assembly's public Halo 3 plugin layouts (field
  offsets and sizes) say where a tag's fields are; they are checked against the
  maps. ([permissions.md](permissions.md) lists it.)
- **Xenia's description of the 360's tiled textures**: one function,
  `tiled_offset` in `h3_x360.c`, restates Xenia's `GetTiledOffset2D` under
  its BSD-3-Clause license (`LICENSES/BSD-3-Clause-Xenia.txt`).
- **Watching Halo 3 play** on the Xbox 360 (or an emulator running the
  player's own disc): behaviour, timings and pictures are measured there and
  written down as rules in our own words.

It does not use leaked source code, symbols or builds, decompiled code, MCC's
or the editing kits' shader source, or code read out of any of the game's
programs. No binary, shader or other data of Microsoft's is copied into the
code.

## Open problems

- No Halo 3 level is made yet (step 3): its maps are read, but the engine
  is told "Halo 3 maps are not loaded in the engine yet".
- Online play: the mode is offline and split screen only for now. Halo 3's
  profiles and online features are meant to go through Delta
  ([delta.md](delta.md)), not Halo 1's guide screens.
