libh2d: Halo 2's own decompiled code in Halo 2 mode
===================================================

What this is
------------
A few units of the Halo 2 decompilation (github.com/kirklandsig/halo2-decompiled,
"Copyright (C) 2026 the halo2-decompiled contributors"), built into Halo 2 mode's
32-bit Linux build only (configure.py --halo2, HALO_HALO2 + HALO_H2_DECOMP;
tools/linux_build.py H2D_DIR). Halo 2 mode's units call its leaf functions through
port/linux/game/halo2/h2d_api.h; nothing else of it is visible to the game.

It is never built into a console (Warthog) build or any other build: the
decompilation's license grants no permission for console SDKs.

License
-------
GPL-3.0-or-later (LICENSE, the upstream file), which this project's
GPL-3.0-or-later fits. The decompilation was CC0 before 2026-10-27; the commit
pinned here is after that date, so all of it is GPL-3.0-or-later.

Where it comes from (provenance)
--------------------------------
- Pinned upstream commit: PIN.txt (84bef2f18, "10889 retail functions match;
  batch r950", 2026-11-23). Every recreated function there is checked byte for
  byte against the retail Xbox executable by upstream's own tools.
- PROVENANCE.md and LEGAL.md are upstream's own, as they are at that commit:
  what contributions may use, and the history it discloses (names once taken
  from a symbol atlas built on unreleased linker maps, renamed and rescanned;
  file grouping influenced by those maps; names that follow the Halo CE
  decompilation's earlier, pre-AGPL revisions). Its code is written from the
  retail executable.
- Nothing here is from an SDK, the H2EK, MCC or a retail image. platform/ is
  this project's own (the native stand-ins of the halo2-vita native-boot work:
  MSVC spellings, the 16-bit wide-character runtime, XDK declarations written
  from public documentation). glue/ is this project's own.

What is here
------------
- src/, include/: the units PIN.txt lists and the headers they include, as
  they are upstream (unmodified).
- glue/: this project's glue. h2d_api.cpp (the tag window given to the
  decompilation, the traps' landing, the scratch world a leaf call runs in);
  <unit>_api.cpp (a unit with its API wrapper in one translation unit, so the
  wrapper sees the unit's own types); h2d_prefix.h (force-included: an older
  glibc's and libstdc++'s headers under the decompilation's MSVC flags);
  h2d_traps.S / h2d_traps.tsv (generated: every function the units call and
  do not define is a trap that names its retail address; every global they
  read and do not define is zeroed storage).
- platform/: the native stand-ins (see above).

Regenerate on a new upstream commit
-----------------------------------
    tools/h2d_vendor.py --upstream <halo2-decompiled checkout> --commit <sha> \
        [--native-boot <halo2-vita native-boot checkout>]

The API binds by retail address (the "// @retail 0x..." markers), so upstream's
renames do not matter; a changed signature shows as a compile error in glue/.
