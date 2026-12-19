#!/usr/bin/env python3
"""Vendors libh2d (port/third_party/halo2-decompiled): the units of the Halo 2
decompilation (github.com/kirklandsig/halo2-decompiled, GPL-3.0-or-later) that
Halo 2 mode's leaf functions are in, from a checkout of it at one commit, with
their headers, and the traps that stand for every function and global those
units name but no vendored unit defines.

    tools/h2d_vendor.py --upstream <halo2-decompiled checkout> [--commit <sha>]

What it writes (each file says it is generated, and from what):

- src/<unit>.cpp and include/<header>.h: the units of UNITS as they are at the
  commit, and every upstream header they include (clang's dependency list);
- platform/: the native stand-ins the units compile with (MSVC spellings, the
  16-bit wide-character runtime, XDK declarations written from public docs; not
  the decompilation's and not an SDK's), from the halo2-vita native-boot work;
- glue/h2d_traps.S and glue/h2d_traps.tsv: one trap a function the units call
  and do not define (it names the retail address and stops), and zeroed
  storage a global they read and do not define;
- PIN.txt: the commit, its subject and the unit list.

The build (tools/linux_build.py, Halo 2 mode's 32-bit build only) compiles the
units and glue/ with the decompilation's own flags (H2D_CXX_FLAGS), joins them
into one object and keeps only the h2d_* functions global (glue/h2d_api.cpp,
port/linux/game/halo2/h2d_api.h): nothing else of the decompilation is visible
to the game's units, and no game symbol to it.

Bind by address: upstream renames functions as it reads them better, so the
traps and the API name retail addresses (// @retail 0x... markers).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEST = ROOT / "port" / "third_party" / "halo2-decompiled"

# the units holding M1's leaf functions and their callees (h2d_api.h says which)
UNITS = [
    "projectiles.cpp",              # 0xfd4c0 projectile_get_material_response
    "weapons.cpp",                  # 0x103dd0 / 0x103e60 / 0x103f60 the barrel's recovery
    "damage.cpp",                   # 0xd5bc0 the damage table
    "array_sort.cpp",               # 0x13ddd0 the binary search 0xd5bc0 uses
    "unknown_122870.cpp",           # 0x122cf0 cache_tag_group_compare
    "character_tag_accessors.cpp",  # 0x1e4990 ... 0x1e5450 a character's blocks
    "unknown_2729b0.cpp",           # 0x272a00 an actor's variant (the accessors' callee)
    # M2: the animation codecs' channel decoders (0x28c470..0x28d840, 0x2c4d60..0x2c4de0)
    "animation_channel_decoders.cpp",
    "animation_keyframe_decoders.cpp",
    "unknown_2c4d60.cpp",
]

# the decompilation's flags (the native-boot build's; docs in tools/linux_build.py)
H2D_CXX_FLAGS = [
    "--target=i686-linux-gnu", "-m32", "-msse2", "-mfpmath=sse", "-malign-double", "-mms-bitfields",
    "-fno-pic", "-fno-pie", "-std=gnu++14", "-fms-extensions", "-fms-compatibility",
    "-fms-compatibility-version=19", "-fshort-wchar", "-Xclang", "-fno-wchar", "-Wno-c++11-narrowing",
    "-Wno-address-of-temporary", "-fno-strict-aliasing", "-fwrapv", "-fno-exceptions", "-fno-rtti",
    "-fno-threadsafe-statics", "-ffp-contract=off", "-w", "-O1", "-g",
]

# the native-boot stand-ins (halo2-vita groundwork/native-boot): source path
# relative to that checkout -> path under platform/
PLATFORM_FILES = {
    "platform/include/h2_native.h": "include/h2_native.h",
    "platform/include/xtl.h": "include/xtl.h",
    "platform/include/win32_base.h": "include/win32_base.h",
    "platform/include/crt/wchar.h": "include/crt/wchar.h",
    "platform/include/crt/xmmintrin.h": "include/crt/xmmintrin.h",
    "platform/include/h2xdk/d3d8.h": "include/h2xdk/d3d8.h",
    "platform/include/h2xdk/dsound.h": "include/h2xdk/dsound.h",
    "platform/include/h2xdk/xapi.h": "include/h2xdk/xapi.h",
    "platform/include/h2xdk/xnet.h": "include/h2xdk/xnet.h",
    "platform/include/h2xdk/xonline.h": "include/h2xdk/xonline.h",
    "tools/portscan/compat/h2_portability.h": "compat/h2_portability.h",
    "tools/portscan/compat/xdk_shim/win32_types.h": "compat/xdk_shim/win32_types.h",
}
# (their relative includes, which assume the native-boot tree's layout)
PLATFORM_REWRITES = [
    ('"../../tools/portscan/compat/h2_portability.h"', '"../compat/h2_portability.h"'),
    ('"../../tools/portscan/compat/xdk_shim/win32_types.h"', '"../compat/xdk_shim/win32_types.h"'),
]

RETAIL = re.compile(r"^\s*//\s*@retail\s+(0x[0-9a-fA-F]+)")
NAME = re.compile(r"((?:[A-Za-z_]\w*::)*~?[A-Za-z_]\w*)\s*\(")
KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "__declspec", "__asm", "defined"}


def include_flags(dest):
    return ["-include", str(dest / "glue/h2d_prefix.h"), "-I", str(dest / "platform/include/crt"),
            "-I", str(dest / "platform/include"), "-I", str(dest / "platform/compat/crt_shim"),
            "-I", str(dest / "include"), "-I", str(dest / "src")]


def retail_names(upstream):
    """every // @retail marker's function name -> its address"""
    names = {}
    for folder in ("src", "include"):
        for path in sorted((upstream / folder).glob("*.*")):
            if path.suffix not in (".cpp", ".h"):
                continue
            lines = path.read_text(encoding="utf-8", errors="replace").split("\n")
            for i, line in enumerate(lines):
                m = RETAIL.match(line)
                if not m:
                    continue
                for j in range(i + 1, min(i + 8, len(lines))):
                    text = lines[j].split("//")[0]
                    if text.strip().startswith("//") or not text.strip():
                        continue
                    found = [n for n in NAME.findall(text) if n.rpartition("::")[2] not in KEYWORDS]
                    if found:
                        names.setdefault(found[0], int(m.group(1), 16))
                        names.setdefault(found[0].rpartition("::")[2], int(m.group(1), 16))
                        break
    return names


def library_symbols(sysroot):
    """what the C, maths and C++ libraries and the compiler's runtime define"""
    found = set()
    for lib in ("lib/i386-linux-gnu/libc.so.6", "lib/i386-linux-gnu/libm.so.6",
                "usr/lib/i386-linux-gnu/libstdc++.so.6"):
        path = sysroot / lib
        if path.exists():
            out = subprocess.run(["nm", "-D", "--defined-only", str(path)], capture_output=True, text=True).stdout
            found.update(line.split()[-1].split("@")[0] for line in out.splitlines() if line.strip())
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--upstream", required=True, type=Path, help="a halo2-decompiled checkout")
    parser.add_argument("--commit", default="HEAD", help="the commit to vendor (default: the checkout's HEAD)")
    parser.add_argument("--native-boot", type=Path, help="the halo2-vita native-boot checkout (platform/)")
    parser.add_argument("--sysroot", type=Path, default=ROOT / "build/linux/third_party/sysroot")
    parser.add_argument("--platform-only", action="store_true")
    args = parser.parse_args()

    commit = subprocess.run(["git", "-C", str(args.upstream), "rev-parse", args.commit], capture_output=True,
                            text=True, check=True).stdout.strip()
    subject = subprocess.run(["git", "-C", str(args.upstream), "log", "-1", "--format=%s %cs", commit],
                             capture_output=True, text=True, check=True).stdout.strip()
    with tempfile.TemporaryDirectory() as scratch:
        tree = Path(scratch) / "up"
        tree.mkdir()
        archive = subprocess.run(["git", "-C", str(args.upstream), "archive", commit], capture_output=True, check=True)
        subprocess.run(["tar", "-x", "-C", str(tree)], input=archive.stdout, check=True)

        # the stand-ins
        if args.native_boot:
            for source, target in PLATFORM_FILES.items():
                text = (args.native_boot / source).read_text(encoding="utf-8")
                for old, new in PLATFORM_REWRITES:
                    text = text.replace(old, new)
                out = DEST / "platform" / target
                out.parent.mkdir(parents=True, exist_ok=True)
                out.write_text(text, encoding="utf-8")
        if args.platform_only:
            return 0

        for folder in ("src", "include"):
            if (DEST / folder).exists():
                shutil.rmtree(DEST / folder)
            (DEST / folder).mkdir(parents=True)
        for name in ("LICENSE", "PROVENANCE.md", "LEGAL.md"):
            shutil.copy(tree / name, DEST / name)

        # the units, then the headers they include (as clang finds them in the
        # upstream tree, the stand-ins from here)
        flags = include_flags(DEST)
        flags = [f.replace(str(DEST / "include"), str(tree / "include")).replace(str(DEST / "src"), str(tree / "src"))
                 for f in flags]
        headers = set()
        for unit in UNITS:
            shutil.copy(tree / "src" / unit, DEST / "src" / unit)
            deps = subprocess.run(["clang++", *H2D_CXX_FLAGS, *flags, "-M", str(tree / "src" / unit)],
                                  capture_output=True, text=True)
            if deps.returncode:
                sys.exit(f"h2d_vendor: {unit} does not compile:\n{deps.stderr[:4000]}")
            for word in deps.stdout.replace("\\\n", " ").split():
                path = Path(word)
                if path.suffix == ".h" and tree in path.parents:
                    headers.add(path.relative_to(tree))
        for header in sorted(headers):
            (DEST / header).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(tree / header, DEST / header)

        # what the units (and the glue) leave undefined
        objects = []
        build = Path(scratch) / "obj"
        build.mkdir()
        flags = include_flags(DEST)
        for source in [*(DEST / "src" / u for u in UNITS), *sorted((DEST / "glue").glob("*.cpp"))]:
            obj = build / (source.stem + ".o")
            result = subprocess.run(["clang++", *H2D_CXX_FLAGS, *flags, "-I", str(ROOT / "port/linux/game/halo2"),
                                     "-c", str(source), "-o", str(obj)], capture_output=True, text=True)
            if result.returncode:
                sys.exit(f"h2d_vendor: {source.name} does not compile:\n{result.stderr[:4000]}")
            objects.append(obj)
        defined, undefined = set(), set()
        for obj in objects:
            out = subprocess.run(["nm", str(obj)], capture_output=True, text=True, check=True).stdout
            for line in out.splitlines():
                parts = line.split()
                if len(parts) == 2 and parts[0] == "U":
                    undefined.add(parts[1])
                elif len(parts) == 3 and parts[1] in "TtDdBbRrVvWwC":
                    defined.add(parts[2])
        libraries = library_symbols(args.sysroot)
        names = retail_names(tree)
        functions, data = [], []
        for symbol in sorted(undefined - defined):
            # (the libraries', the glue's own and the game's log, which the game defines)
            if symbol in libraries or symbol.startswith(("__", "_GLOBAL_OFFSET_TABLE_", "h2d_")) or symbol == "platform_log":
                continue
            if symbol.startswith("_Z"):
                demangled = subprocess.run(["c++filt", symbol], capture_output=True, text=True).stdout.strip()
                if "(" not in demangled:
                    data.append((symbol, demangled))
                    continue
                base = demangled.split("(")[0]
                functions.append((symbol, demangled, names.get(base, names.get(base.rpartition("::")[2], 0))))
            elif symbol.startswith(("g_", "k_")) or re.match(r"^[a-z_]\w*_globals$", symbol):
                data.append((symbol, symbol))
            else:
                functions.append((symbol, symbol, names.get(symbol, 0)))

    glue = DEST / "glue"
    glue.mkdir(exist_ok=True)
    lines = [f"/* generated by tools/h2d_vendor.py from halo2-decompiled {commit[:12]}: a trap for each function the",
             "   vendored units call and do not define (it names the retail address and stops: glue/h2d_api.cpp",
             "   h2d_trap), zeroed storage for each global they read and do not define */",
             "\t.text"]
    for index, (symbol, demangled, address) in enumerate(functions):
        lines += [f"\t.globl {symbol}", f"\t.type {symbol}, @function", "\t.p2align 4", f"{symbol}:",
                  f"\tpushl ${index}", "\tcall h2d_trap", "\tud2"]
    lines += ["\t.section .rodata", "\t.p2align 2", "\t.globl h2d_trap_addresses", "h2d_trap_addresses:"]
    lines += [f"\t.long 0x{address:x}" for _, _, address in functions] or ["\t.long 0"]
    lines += ["\t.globl h2d_trap_count", "h2d_trap_count:", f"\t.long {len(functions)}"]
    lines += ["\t.bss"]
    for symbol, _ in data:
        lines += [f"\t.globl {symbol}", f"\t.type {symbol}, @object", "\t.p2align 4", f"\t.size {symbol}, 4096",
                  f"{symbol}:", "\t.zero 4096"]
    lines += ['\t.section .note.GNU-stack,"",@progbits', ""]
    (glue / "h2d_traps.S").write_text("\n".join(lines), encoding="utf-8")
    table = ["kind\tsymbol\tretail\tname"]
    table += [f"function\t{s}\t0x{a:x}\t{d}" for s, d, a in functions]
    table += [f"global\t{s}\t\t{d}" for s, d in data]
    (glue / "h2d_traps.tsv").write_text("\n".join(table) + "\n", encoding="utf-8")

    (DEST / "PIN.txt").write_text(
        f"halo2-decompiled (github.com/kirklandsig/halo2-decompiled), GPL-3.0-or-later\n"
        f"commit {commit}\n{subject}\n\nunits (src/): {' '.join(UNITS)}\n"
        f"headers (include/): {len(headers)}, as the units include them\n"
        f"traps: {len(functions)} functions, {len(data)} globals (glue/h2d_traps.tsv)\n"
        f"regenerate: tools/h2d_vendor.py --upstream <checkout> --commit <sha>\n", encoding="utf-8")
    print(f"h2d_vendor: {len(UNITS)} units, {len(headers)} headers, {len(functions)} function traps, "
          f"{len(data)} global stand-ins from {commit[:12]} ({subject})")
    unnamed = [d for _, d, a in functions if not a]
    if unnamed:
        print(f"h2d_vendor: {len(unnamed)} traps without a retail address: {', '.join(unnamed[:12])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
