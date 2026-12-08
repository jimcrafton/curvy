#!/usr/bin/env python3
"""Moves curvy's flat include/curvy and src into layer folders (docs/reorganize-plan.md, step R5).

Reads tools/layout.txt (stem -> folder) and, with --apply:
  1. git mv include/curvy/<stem>.h -> include/curvy/<folder>/<stem>.h and src/<stem>.cpp -> src/<folder>/<stem>.cpp
  2. parks the unported v1 io code: include/curvy/io and src/io -> attic/v1-io/ (not built, not checked)
  3. rewrites #include "curvy/<stem>.h" everywhere (include, src, tests, attic)
  4. rewrites the source list and the reflectgen glob in CMakeLists.txt
  5. rewrites path mentions (include/curvy/<stem>.h, src/<stem>.cpp) in *.md and tools/*.py
  6. verifies: every curvy include resolves, every CMake source exists, nothing is left flat

Without --apply it only checks and prints what it would do. Run it on a clean working tree, commit the result on its own
("Move files into layer folders, no code changes"), and build before anything else.
"""

import argparse
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LAYOUT = os.path.join(ROOT, "tools", "layout.txt")
LAYERS = ["base", "document", "services", "scripting", "ui", "app"]
CODE_DIRS = ["include", "src", "tests", "attic"]
TEXT_GLOBS = [("", ".md"), ("docs", ".md"), ("tools", ".py"), ("tools", ".txt")]
INCLUDE_RE = re.compile(r'(#include\s*")curvy/([a-z0-9_]+)\.h(")')


def rel(path):
    return os.path.relpath(path, ROOT).replace(os.sep, "/")


def read_layout():
    layout = {}
    with open(LAYOUT, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            parts = line.split("#")[0].split()
            if not parts:
                continue
            if len(parts) != 2:
                sys.exit(f"tools/layout.txt:{n}: expected '<stem> <folder>'")
            stem, folder = parts
            if folder.split("/")[0] not in LAYERS:
                sys.exit(f"tools/layout.txt:{n}: unknown layer in '{folder}'")
            if stem in layout:
                sys.exit(f"tools/layout.txt:{n}: {stem} listed twice")
            layout[stem] = folder
    return layout


def flat_modules():
    mods = {}
    for name in os.listdir(os.path.join(ROOT, "include", "curvy")):
        if name.endswith(".h"):
            mods.setdefault(name[:-2], []).append(f"include/curvy/{name}")
    for name in os.listdir(os.path.join(ROOT, "src")):
        if name.endswith(".cpp"):
            mods.setdefault(name[:-4], []).append(f"src/{name}")
    return mods


def git(*args):
    # Another process (an IDE's git integration) can hold .git/index.lock for a moment.
    for attempt in range(20):
        result = subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True)
        if result.returncode == 0:
            return
        if "index.lock" not in result.stderr:
            break
        time.sleep(0.25)
    sys.exit(f"git {' '.join(args)} failed: {result.stderr.strip()}")


def code_files():
    for d in CODE_DIRS:
        for base, _, names in os.walk(os.path.join(ROOT, d)):
            for n in names:
                if n.endswith((".h", ".hpp", ".cpp")):
                    yield os.path.join(base, n)


def text_files():
    for d, ext in TEXT_GLOBS:
        folder = os.path.join(ROOT, d)
        for n in sorted(os.listdir(folder)):
            p = os.path.join(folder, n)
            if os.path.isfile(p) and n.endswith(ext) and n != "layout.txt":
                yield p


def rewrite(path, fn):
    with open(path, encoding="utf-8", newline="") as f:
        old = f.read()
    new = fn(old)
    if new != old:
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(new)
        return True
    return False


def preflight(layout):
    mods = flat_modules()
    problems = []
    unassigned = sorted(set(mods) - set(layout))
    if unassigned:
        problems.append("not in tools/layout.txt: " + ", ".join(unassigned))
    missing = sorted(set(layout) - set(mods))
    if missing:
        problems.append("in tools/layout.txt but no file (do steps R1-R2 first?): " + ", ".join(missing))
    status = subprocess.run(["git", "status", "--porcelain", "--untracked-files=no", "--ignore-submodules=dirty", "--", ".",
                             ":!tools/reorganize.py"], cwd=ROOT, capture_output=True, text=True)
    if status.returncode != 0:
        problems.append("not a git repository")
    elif status.stdout.strip():
        problems.append("the working tree is not clean: commit or stash first")
    return mods, problems


def verify(layout):
    problems = []
    for p in code_files():
        if os.sep + "attic" + os.sep in p:
            continue
        with open(p, encoding="utf-8", errors="replace") as f:
            for n, line in enumerate(f, 1):
                m = re.search(r'#include\s*"(curvy/[\w/]+\.h)"', line)
                if m and not os.path.exists(os.path.join(ROOT, "include", m.group(1))):
                    problems.append(f"{rel(p)}:{n}: {m.group(1)} does not exist")
    with open(os.path.join(ROOT, "CMakeLists.txt"), encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            for m in re.finditer(r"(?<![\w/])(src/[\w/]+\.cpp)\b", line):
                if not os.path.exists(os.path.join(ROOT, m.group(1))):
                    problems.append(f"CMakeLists.txt:{n}: {m.group(1)} does not exist")
    left = [n for n in os.listdir(os.path.join(ROOT, "include", "curvy")) if n.endswith(".h")]
    left += [n for n in os.listdir(os.path.join(ROOT, "src")) if n.endswith(".cpp")]
    if left:
        problems.append("still flat: " + ", ".join(sorted(left)))
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apply", action="store_true", help="move and rewrite (default: dry run)")
    ap.add_argument("--verify", action="store_true", help="only run the after-move checks")
    args = ap.parse_args()

    layout = read_layout()
    if args.verify:
        problems = verify(layout)
        print("\n".join(problems) if problems else "ok: every include and CMake source resolves")
        return 1 if problems else 0

    mods, problems = preflight(layout)
    moves = [(src, src.replace("include/curvy/", f"include/curvy/{layout[s]}/", 1) if src.startswith("include/")
              else src.replace("src/", f"src/{layout[s]}/", 1))
             for s, files in sorted(mods.items()) if s in layout for src in files]
    counts = {}
    for s in mods:
        if s in layout:
            counts[layout[s]] = counts.get(layout[s], 0) + 1
    print(f"{len(moves)} files in {len(counts)} folders:")
    for folder in sorted(counts, key=lambda f: (LAYERS.index(f.split('/')[0]), f)):
        print(f"  {folder:16} {counts[folder]} modules")
    has_io = os.path.isdir(os.path.join(ROOT, "src", "io"))
    if has_io:
        print("  attic/v1-io     the unported v1 io code (include/curvy/io, src/io)")
    if problems:
        print("\ncannot run:\n  " + "\n  ".join(problems))
        return 1
    if not args.apply:
        print("\ndry run: nothing changed (pass --apply)")
        return 0

    # 1-2. moves
    for folder in sorted({os.path.dirname(dst) for _, dst in moves}):
        os.makedirs(os.path.join(ROOT, folder), exist_ok=True)
    for src, dst in moves:
        git("mv", src, dst)
    if has_io:
        os.makedirs(os.path.join(ROOT, "attic", "v1-io", "include", "curvy"), exist_ok=True)
        os.makedirs(os.path.join(ROOT, "attic", "v1-io", "src"), exist_ok=True)
        git("mv", "include/curvy/io", "attic/v1-io/include/curvy/io")
        git("mv", "src/io", "attic/v1-io/src/io")

    # 3. includes
    def fix_includes(text):
        return INCLUDE_RE.sub(lambda m: f"{m.group(1)}curvy/{layout[m.group(2)]}/{m.group(2)}.h{m.group(3)}"
                              if m.group(2) in layout else m.group(0), text)
    changed = sum(rewrite(p, fix_includes) for p in code_files())

    # 4. CMake
    def fix_cmake(text):
        text = re.sub(r"(?<![\w/])src/([a-z0-9_]+)\.cpp\b",
                      lambda m: f"src/{layout[m.group(1)]}/{m.group(1)}.cpp" if m.group(1) in layout else m.group(0), text)
        text = text.replace("file(GLOB CURVY_REFLECT_HEADERS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/include/curvy/*.h)",
                            "file(GLOB_RECURSE CURVY_REFLECT_HEADERS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/include/curvy/*.h)")
        text = text.replace("# Only the headers directly in include/curvy are scanned (the io/ subfolder is left out); "
                            "reflectgen takes files as well as directories.",
                            "# Every header under include/curvy is scanned (the unported v1 io code is in attic/, outside it); "
                            "reflectgen takes files as well as directories.")
        return text
    rewrite(os.path.join(ROOT, "CMakeLists.txt"), fix_cmake)

    # 5. path mentions in docs and tools
    def fix_paths(text):
        text = re.sub(r"\binclude/curvy/([a-z0-9_]+)\.h\b",
                      lambda m: f"include/curvy/{layout[m.group(1)]}/{m.group(1)}.h" if m.group(1) in layout else m.group(0), text)
        text = re.sub(r"(?<![\w/])src/([a-z0-9_]+)\.cpp\b",
                      lambda m: f"src/{layout[m.group(1)]}/{m.group(1)}.cpp" if m.group(1) in layout else m.group(0), text)
        return text
    docs = sum(rewrite(p, fix_paths) for p in text_files())

    print(f"\nmoved {len(moves)} files, rewrote includes in {changed} files and paths in {docs} text files")
    problems = verify(layout)
    if problems:
        print("\nafter the move:\n  " + "\n  ".join(problems))
        return 1
    print("ok: every include and CMake source resolves. Next: configure from scratch, build (the check judges the layers now), "
          "run curvyTests and the GUI scripts, then commit on its own.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
