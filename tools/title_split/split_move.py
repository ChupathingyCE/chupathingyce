#!/usr/bin/env python3
"""#4377's moves-only change: Halo 2 in port/linux/game/halo2, Halo 3 and ODST in
port/linux/game/halo3, code both use in port/linux/game/titles. No code edits.

usage: python3 tools/title_split/split_move.py . [--no-commit]
On a branch that merged the split and still adds files under halo2/: it moves only
what is out of place, by plan.py's rules, and prints them. Four commits:
  1. git mv only (history follows the files)
  2. build lists, include paths and test paths
  3. paths in comments and docs (with the hook review list rewritten: comment-only lines)
  4. the host tests that copy or glob the folders (tests-fixup.patch)
The map is plan.py's (split.tsv); a file added since is placed by plan.py's rules and printed
as NEW, to check before pushing. After it: rm -rf build/*/lp64 once (stale copies of moved headers)."""
import json, re, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import plan  # noqa: E402

repo = Path(sys.argv[1]).resolve()
commit = "--no-commit" not in sys.argv
G = "port/linux/game"


def git(*args, **kw):
    return subprocess.run(["git", *args], cwd=repo, check=True, text=True, capture_output=True, **kw).stdout


if git("status", "--porcelain", "--untracked-files=no").strip():
    sys.exit("the tree has changes: start from a clean branch")

# ---- the map
moves = {}  # old inner path (under halo2/) -> new folder
for d in ("halo2", "halo3"):
    for f in sorted((repo / G / d).rglob("*")):
        if not f.is_file():
            continue
        rel = f.relative_to(repo).as_posix()
        where, why = plan.dest(rel)
        if why.startswith("NEW") or rel not in {l.split("\t")[0] for l in (HERE / "split.tsv").read_text().splitlines()}:
            print(f"NEW since the map: {rel} -> {where} ({why})")
        inner = rel.split("/", 4)[4]
        if d == "halo2" and where != "halo2":
            moves[inner] = where
        if d == "halo3" and where != "halo3":
            sys.exit(f"{rel}: the map moves a halo3/ file, which this script does not do")

# ---- 1. git mv
for inner, where in moves.items():
    target = repo / G / where / inner
    target.parent.mkdir(parents=True, exist_ok=True)
    git("mv", f"{G}/halo2/{inner}", f"{G}/{where}/{inner}")
if commit:
    git("commit", "-q", "-m", "Code: Halo 2, Halo 3 and their shared code in their own folders (moves)\n\n"
        "Files only: halo3/ takes Halo 3's and ODST's, titles/ the code both modes use. "
        "Paths follow in the next commit.\n\nPart of #4377")

# ---- 2 and 3. path rewrites
names = sorted(moves, key=len, reverse=True)
alt = "|".join(re.escape(n) for n in names)
# halo2/<moved>, as a path anywhere (port/linux/game/halo2/x, "halo2/x", ../game/halo2/x, ...)
PATH = re.compile(r"(?<![A-Za-z0-9_])halo2/(" + alt + r")(?![A-Za-z0-9_.])")
# tests: "halo2" / "x"
SEGMENT = re.compile(r'"halo2"(\s*/\s*)"(' + alt + r')"')


def tracked():
    out = git("ls-files", "-z")
    for p in out.split("\0"):
        if p and not p.startswith(("port/third_party/", ".git")):
            path = repo / p
            if path.is_file() and path.suffix in (".c", ".h", ".inc", ".inl", ".cpp", ".py", ".txt", ".json",
                                                  ".md", ".sh", ".yml", ".toml", ".gradle", ".java", ".mk", ""):
                yield p, path


def rewrite_paths(text):
    text = PATH.sub(lambda m: f"{moves[m.group(1)]}/{m.group(1)}", text)
    text = SEGMENT.sub(lambda m: f'"{moves[m.group(2)]}"{m.group(1)}"{m.group(2)}"', text)
    return text


# (a variable naming the tree's halo2/ folder: its value starts at the repository, ROOT, GAME or a port path)
HALO2_VAR = re.compile(r'^\s*([A-Za-z_]\w*)\s*=\s*(?:[A-Z][A-Z0-9_]*\b|"port|Path\()[^\n]*(?:"halo2"|game/halo2")\s*\)?\s*$', re.M)


def rewrite_python(text):
    halo2_vars = set(HALO2_VAR.findall(text))
    for var in halo2_vars:
        # VAR / "x"  ->  VAR.parent / "<folder>" / "x"
        text = re.sub(r"\b" + var + r'(\s*/\s*)"(' + alt + r')"',
                      lambda m: f'{var}.parent / "{moves[m.group(2)]}"{m.group(1)}"{m.group(2)}"', text)
        # "-I", str(VAR)  ->  and the two other folders
        text = re.sub(r'"-I",\s*str\(' + var + r'\)',
                      f'"-I", str({var}), "-I", str({var}.parent / "halo3"), "-I", str({var}.parent / "titles")', text)
        text = re.sub(r'f"-I\{' + var + r'\}"',
                      f'f"-I{{{var}}}", f"-I{{{var}.parent / \'halo3\'}}", f"-I{{{var}.parent / \'titles\'}}"', text)
    for expr in (r'GAME / "halo2"', r'ROOT / "port/linux/game/halo2"'):
        text = re.sub(r'"-I",\s*str\(' + re.escape(expr).replace(r"\ ", r"\s*") + r'\)',
                      lambda m, e=expr: f'"-I", str({e}), "-I", str({e[:-len(chr(34)+"halo2"+chr(34))]}"halo3"), '
                                        f'"-I", str({e[:-len(chr(34)+"halo2"+chr(34))]}"titles")'
                      if e.endswith('"halo2"') else
                      f'"-I", str({e}), "-I", str(ROOT / "port/linux/game/halo3"), "-I", str(ROOT / "port/linux/game/titles")',
                      text)
    # a test that reads every file of halo2/: every file of the three folders
    text = text.replace('sorted((GAME / "halo2").glob("*.[ch]"))',
                        'sorted(p for d in ("halo2", "halo3", "titles") for p in (GAME / d).glob("*.[ch]"))')
    text = text.replace('for folder in ("halo2",):', 'for folder in ("halo2", "halo3", "titles"):')
    for var in halo2_vars:
        text = text.replace(f"sorted({var}.glob(\"*.c\"))",
                            f'sorted(p for d in ("halo2", "halo3", "titles") for p in ({var}.parent / d).glob("*.c"))')
    return text


def rewrite_fuzz_json(text):
    data = json.loads(text)
    changed = False
    for key, value in list(data.items()):
        if isinstance(value, list) and f"{G}/halo2" in value:
            i = value.index(f"{G}/halo2")
            value[i + 1:i + 1] = [f"{G}/halo3", f"{G}/titles"]
            changed = True
    return json.dumps(data, indent=2) + "\n" if changed else text


def build_tools():
    lb = repo / "tools/linux_build.py"
    t = lb.read_text()
    t = t.replace('HALO2_DIR = PORT_DIR / "game" / "halo2"\n',
                  'HALO2_DIR = PORT_DIR / "game" / "halo2"\n'
                  '# (Halo 3\'s and ODST\'s units, and the code both modes use: the same set, built the same way)\n'
                  'HALO3_DIR = PORT_DIR / "game" / "halo3"\n'
                  'TITLES_DIR = PORT_DIR / "game" / "titles"\n'
                  'HALO2_DIRS = (HALO2_DIR, HALO3_DIR, TITLES_DIR)\n', 1)
    t = t.replace('HALO2_PORT_HEADER = HALO2_DIR.parent / "titles" / "h2_port.h"', 'HALO2_PORT_HEADER = TITLES_DIR / "h2_port.h"', 1)
    t = t.replace('*([f"-iquote {HALO2_DIR}"] if units.halo2 else []),',
                  '*([f"-iquote {d}" for d in HALO2_DIRS] if units.halo2 else []),', 1)
    lb.write_text(t)
    lp = repo / "tools/lp64_build.py"
    t = lp.read_text()
    t = t.replace("    HALO2_DIR,\n", "    HALO2_DIR,\n    HALO2_DIRS,\n", 1)
    t = t.replace('*([f"-iquote {_quote(lp64(HALO2_DIR))}"] if host.halo2 else []),',
                  '*([f"-iquote {_quote(lp64(d))}" for d in HALO2_DIRS] if host.halo2 else []),', 1)
    lp.write_text(t)
    wb = repo / "tools/windows_build.py"
    t = wb.read_text()
    t = t.replace("HALO2_DEFINES, HALO2_DIR,", "HALO2_DEFINES, HALO2_DIR, HALO2_DIRS,", 1)
    t = t.replace('*([f"-iquote {HALO2_DIR}"] if use_halo2 else []),',
                  '*([f"-iquote {d}" for d in HALO2_DIRS] if use_halo2 else []),', 1)
    wb.write_text(t)
    # the manifest's module column
    mt = repo / "tools/modules.txt"
    lines = []
    for line in mt.read_text().splitlines(keepends=True):
        m = re.match(rf"({G}/(halo3|titles)/\S+)(\s+)modes/halo2(\s)", line)
        if m:
            # (modes/titles is a letter longer: it takes one of the padding's spaces)
            line = line.replace("modes/halo2 ", "modes/halo3 " if m.group(2) == "halo3" else "modes/titles", 1)
        lines.append(line)
    mt.write_text("".join(lines))


changed_code, changed_text = [], []
for rel, path in tracked():
    try:
        old = path.read_text(encoding="utf-8")
    except UnicodeDecodeError:
        continue
    new = old
    code_file = rel.startswith(("tools/", "configure.py", ".github/")) or path.suffix in (".py", ".json")
    if path.suffix == ".py":
        new = rewrite_python(new)
    if path.suffix == ".json" and rel.startswith("tools/tests/host_fuzz/"):
        new = rewrite_fuzz_json(new)
    if path.suffix in (".c", ".h", ".inc", ".inl", ".cpp"):
        # include lines only in step 2; the rest (comments) in step 3
        new = re.sub(r'^(\s*#\s*include\s*")([^"]+)(")', lambda m: m.group(1) + rewrite_paths(m.group(2)) + m.group(3),
                     new, flags=re.M)
    else:
        if code_file or rel == "tools/modules.txt":
            new = rewrite_paths(new)
    if new != old:
        path.write_text(new, encoding="utf-8")
        changed_code.append(rel)
build_tools()
if commit:
    git("add", "-A")
    git("commit", "-q", "-m", "Code: build lists, include paths and tests follow the moved files\n\n"
        "tools/modules.txt's paths and modules (modes/halo3, modes/titles); the three folders on the "
        "mode's include path; h2_port.h from titles/; explicit include paths; the host tests' paths.\n\n"
        "Part of #4377")

# ---- 3. comments and docs
for rel, path in tracked():
    try:
        old = path.read_text(encoding="utf-8")
    except UnicodeDecodeError:
        continue
    new = rewrite_paths(old)
    if new != old:
        path.write_text(new, encoding="utf-8")
        changed_text.append(rel)
subprocess.run([sys.executable, "tools/test_halo2_hooks_reviewed.py", "--write"], cwd=repo, check=True)
if commit:
    git("add", "-A")
    git("commit", "-q", "-m", "Code: paths in comments and docs follow the moved files\n\n"
        "Comments only; the hook review list's hashes follow its comment-only lines.\n\nPart of #4377")
# the host tests the rules above cannot follow (folders copied or globbed): tests-fixup.patch
fix = HERE / "tests-fixup.patch"
if fix.exists():
    r = subprocess.run(["git", "apply", "--3way", str(fix)], cwd=repo, text=True, capture_output=True)
    print("tests-fixup.patch:", "applied" if r.returncode == 0 else "DID NOT APPLY, fix by hand:\n" + r.stderr)
if commit:
    git("add", "-A")
    git("commit", "-q", "-m", "Code: the host tests that copy the mode's folders follow them\n\n"
        "The native tag tests rewrite and include all three folders; the listings name the new paths.\n\n"
        "Part of #4377")
print(f"moved {len(moves)} files; step 2 changed {len(changed_code)} files, step 3 {len(changed_text)}")
