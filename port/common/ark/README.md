# Ark: the shared layer Halo 3 and ODST run on

This folder is Project Ark's shared code: the part of the old Halo 2 layer
that Halo 3 and ODST are built on. It was moved here from
`port/linux/game/halo2` and `port/linux/game/titles` as-is, so nothing in it
plays any differently. Halo 2 itself is moving to its own decompiled code,
and the Halo 2 files that only Halo 2 uses stay behind in
`port/linux/game/halo2`.

**Lead:** BirchWood (BirchWoodGod), Halo 3 lead. Talk to him before a big change here.

## What lives where

| Folder | What it holds |
|---|---|
| `port/common/ark/` (this folder) | Files Halo 3 and ODST call or include: the level maker (`h2_level.c`), menus, HUD, sound, lighting and materials, the game types (assault, territories), vehicle physics, props (`ragdolls_props.c`) and the rest. Most still have Halo 2 names because they began as Halo 2 code. |
| `port/common/ark/titles/` | Code shared by both titles: the map readers and loaders, the title rules, the heaps, the sound decoders (FSB5, CELT, Ogg), results and reports, and `h2_port.h`, which is included ahead of every unit of the mode. |
| `port/linux/game/halo3/` | Halo 3's and ODST's own code (`h3_` files). |
| `port/linux/game/halo2/` | Halo 2's own code in the Ark layer. |
| `port/linux/game/halo2_mode.c` | The switch that turns the mode on and picks the title. |

Some files here still call Halo 2-only code in `port/linux/game/halo2`, and
some mix Halo 2 and Halo 3 code in one file. They were moved whole. Those
calls are the next thing to route through the title rules
(`titles/title_rules.h`).

## Building

Everything here builds only with Halo 2 mode on:

    python3 configure.py --halo2
    ninja

Without `--halo2` none of these units is compiled, and the rest of the game
builds exactly as it does without the mode.

## Trying Halo 3 or ODST

You need your own copy of the game files: Halo 3 or ODST from MCC on Steam,
or the Xbox 360 discs' maps. See [Maps](../../../docs/maps.md) for the
folder names. Then pick the game in **Play**, or for one run:

    HALO_PACK_MENUS=halo3_mcc ./chupathingy

A quick local game with no menus:

    HALO_PACK_MENUS=halo3_mcc HALO_NETWORK_TEST=local:guardian:slayer ./chupathingy

Use a scratch save folder (`HALO_SAVE_ROOT`) while testing so your own
settings and saves stay as they are.

## Testing

The host tests for this code run without game files (the ones that need maps skip):

    python3 -m pytest tools/test_h3_*.py tools/test_ark_map_formats.py

`python3 tools/modules.py check` checks that every file here is listed in
`tools/modules.txt` (set `ark`). More on the mode is in
[Halo 2 and Halo 3](../../../docs/halo2.md) and [Project Ark](../../../docs/ark.md).
