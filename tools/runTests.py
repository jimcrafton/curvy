#!/usr/bin/env python3
"""Runs curvyTests faster: only the tests a change can affect while working, and everything in parallel before a task is done.

    python tools/runTests.py                  the tests the working tree's changes can affect (default)
    python tools/runTests.py --list           which test files and suites that is, without running them
    python tools/runTests.py --all            every test, split across processes
    python tools/runTests.py --times [N]      the N slowest suites and tests of the last run (default 15)
    python tools/runTests.py --self-test

Options: --exe <curvyTests>  (default out/build/x64-release/curvyTests.exe), --jobs N (default: the CPU count), --base <ref>
(also count what changed since <ref>, e.g. origin/v2), and gtest arguments after `--`.

Affected tests: the changed files are what `git status` shows. A header or source file stands for its module (include/curvy/<path>.h
and src/<path>.cpp are one module), and a module affects every module whose header or source includes it, all the way up. A test file is
affected when it includes an affected module's header, names a class declared in a changed header, includes a changed test helper, or is
itself changed. What the shared test helpers include (testsupport.h builds a whole workspace) is not followed, or nearly every UI change
would run 70 of the 105 test files; a test that reaches a feature only through them, without naming its class, is left to the full run.
A changed resource affects the files that name it. A change to CMake or the 3rdparty submodules runs everything.

Use the affected run while working and --all once before saying a task is done.

Parallel runs hand out whole test files, never single tests: a test file's tests share fixtures and fixed temp folders, so they stay in one
process (files that share a suite stay together too). Files are balanced by the times of the last run, kept in out/testResults/times.json.
Each process writes out/testResults/worker-<n>.log and .json; a failure prints the test, its message and the log to read.
"""

import argparse
import fnmatch
import json
import os
import re
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join("out", "testResults")
DEFAULT_EXE = os.path.join("out", "build", "x64-release", "curvyTests.exe" if os.name == "nt" else "curvyTests")

# Changes that can affect any test.
EVERYTHING = (re.compile(r"^CMakeLists\.txt$"), re.compile(r"^CMakePresets\.json$"), re.compile(r"^cmake/"), re.compile(r"^3rdparty/"))
# Changes that affect no test.
NOTHING = re.compile(r"^(docs/|tools/|attic/|tests/gui/|\.claude/|[^/]+\.md$)")
# Test suites that must not run beside others (shared machine state). Empty while every suite is safe in parallel.
SERIAL = set()

TEST_MACRO = re.compile(r"^\s*(TEST|TEST_F|TEST_P|TYPED_TEST|TYPED_TEST_P)\s*\(\s*(\w+)\s*,\s*(\w+)", re.M)
QUOTED_INCLUDE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)
CLASS_NAME = re.compile(r"^\s*(?:class|struct)\s+([A-Z]\w+)\s*(?:final\s*)?[:{]", re.M)


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


# --- the tree ----------------------------------------------------------------------------------------------------------------------

def walk(root, folder, extensions):
    out = []
    for base, dirs, files in os.walk(os.path.join(root, folder)):
        dirs.sort()
        for name in sorted(files):
            if name.endswith(extensions):
                out.append(os.path.relpath(os.path.join(base, name), root).replace(os.sep, "/"))
    return out


def moduleOf(path):
    """include/curvy/document/sketchdocument.h and src/document/sketchdocument.cpp are both module document/sketchdocument."""
    if path.startswith("include/curvy/") and path.endswith(".h"):
        return path[len("include/curvy/"):-2]
    if path.startswith("src/") and path.endswith((".cpp", ".h")):
        return os.path.splitext(path[len("src/"):])[0]
    return None


class Tree:
    """What the selection needs to know about the repository: the files, who includes whom, and the test suites per test file."""

    def __init__(self, files):
        """`files`: path -> text, for include/curvy, src, tests and resources."""
        self.files = files
        self.users = {}             # module or test header -> modules and test files that include it
        self.suites = {}            # test file -> {suite: macro}
        self.counts = {}            # suite -> number of tests
        self.classes = {}           # module -> the classes and structs its header declares
        for path, text in files.items():
            source = moduleOf(path) or (path if path.startswith("tests/") else None)
            if source is None:
                continue
            if path.startswith("include/curvy/"):
                self.classes[source] = set(CLASS_NAME.findall(text))
            # What the shared test helpers include (testsupport.h builds a whole workspace) is not followed: it would make every
            # test that uses them depend on nearly everything. Tests that use a class through them are found by name instead.
            if path.startswith("tests/") and path.endswith(".h"):
                continue
            for include in QUOTED_INCLUDE.findall(text):
                if include.startswith("curvy/"):
                    target = include[len("curvy/"):-2] if include.endswith(".h") else None
                elif path.startswith("tests/") and "/" not in include:
                    target = "tests/" + include
                else:
                    target = None
                if target and target != source:
                    self.users.setdefault(target, set()).add(source)
            if path.startswith("tests/") and path.endswith(".cpp"):
                found = {}
                for macro, suite, _ in TEST_MACRO.findall(text):
                    found.setdefault(suite, macro)
                    self.counts[suite] = self.counts.get(suite, 0) + 1
                if found:
                    self.suites[path] = found

    @staticmethod
    def load(root):
        files = {}
        for folder, extensions in (("include/curvy", (".h",)), ("src", (".cpp", ".h")), ("tests", (".cpp", ".h"))):
            for path in walk(root, folder, extensions):
                files[path] = read(os.path.join(root, path))
        return Tree(files)

    def affected(self, changed, root=None):
        """(test files, why): the test files the changed paths can affect; None for the test files when everything is."""
        start = set()
        for path in changed:
            if any(p.search(path) for p in EVERYTHING):
                return None, f"{path} changed"
            if NOTHING.search(path):
                continue
            module = moduleOf(path)
            if module:
                start.add(module)
            elif path.startswith("tests/"):
                start.add(path)
            else:
                # A resource (a .newui document, a sample script ...): whatever names it.
                name = os.path.basename(path)
                for other, text in self.files.items():
                    if name in text:
                        start.add(moduleOf(other) or other)
        seen, todo = set(start), list(start)
        while todo:
            for user in self.users.get(todo.pop(), ()):
                if user not in seen:
                    seen.add(user)
                    todo.append(user)
        # Tests that name a class of a changed header, e.g. one reached through the workspace testsupport.h builds. For UI code the
        # feature folder is the unit: a change in ui/swatches also runs the tests that name any class of ui/swatches.
        modules = set(start)
        for module in start:
            if module.startswith("ui/") and module.count("/") == 2:
                folder = module.rsplit("/", 1)[0] + "/"
                modules |= {m for m in self.classes if m.startswith(folder)}
        names = {n for module in modules for n in self.classes.get(module, ()) if len(n) > 3}
        if names:
            mention = re.compile(r"\b(" + "|".join(sorted(map(re.escape, names))) + r")\b")
            seen |= {f for f in self.suites if mention.search(self.files[f])}
        return sorted(p for p in seen if p in self.suites), None

    def units(self, test_files):
        """The test files grouped so that files sharing a suite stay together: [(files, suites)]."""
        parent = {f: f for f in test_files}

        def find(f):
            while parent[f] != f:
                parent[f] = parent[parent[f]]
                f = parent[f]
            return f

        owner = {}
        for f in test_files:
            for suite in self.suites[f]:
                if suite in owner:
                    parent[find(f)] = find(owner[suite])
                else:
                    owner[suite] = f
        groups = {}
        for f in test_files:
            groups.setdefault(find(f), []).append(f)
        out = []
        for files in groups.values():
            suites = {}
            for f in files:
                suites.update(self.suites[f])
            out.append((sorted(files), suites))
        return sorted(out)


def pattern(suite, macro):
    if macro == "TEST_P":
        return f"*/{suite}.*"
    if macro in ("TYPED_TEST", "TYPED_TEST_P"):
        return f"{suite}/*.*:*/{suite}/*.*"
    return f"{suite}.*"


def changedFiles(root, base):
    def git(*args):
        result = subprocess.run(["git", *args], cwd=root, capture_output=True, text=True)
        if result.returncode != 0:
            sys.exit(f"git {' '.join(args)} failed: {result.stderr.strip()}")
        return [l for l in result.stdout.splitlines() if l]
    changed = set(git("diff", "--name-only", "HEAD"))
    changed |= set(git("ls-files", "--others", "--exclude-standard"))
    if base:
        changed |= set(git("diff", "--name-only", f"{base}...HEAD"))
    return sorted(changed)


# --- running -----------------------------------------------------------------------------------------------------------------------

def seconds(text):
    try:
        return float(str(text).rstrip("s"))
    except ValueError:
        return 0.0


def baseSuite(name):
    """'Prefix/Suite' (TEST_P) -> 'Suite'; 'Suite/0' (typed) -> 'Suite'."""
    parts = name.split("/")
    if len(parts) == 2 and parts[1].isdigit():
        return parts[0]
    return parts[-1]


def plan(units, jobs, times, counts):
    """Split the units across at most `jobs` workers, longest first onto the least loaded."""
    def weight(unit):
        total = 0.0
        for suite in unit[1]:
            total += times.get(suite, 0.05 * counts.get(suite, 1))
        return total
    workers = [[0.0, []] for _ in range(max(1, min(jobs, len(units))))]
    for unit in sorted(units, key=weight, reverse=True):
        lightest = min(workers, key=lambda w: w[0])
        lightest[0] += weight(unit)
        lightest[1].append(unit)
    return [w[1] for w in workers if w[1]]


def command(exe):
    return [sys.executable, exe] if exe.endswith(".py") else [exe]


def run(exe, units, jobs, extra, out_dir, root, everything):
    """Runs the units; returns (exit code, summary lines)."""
    os.makedirs(out_dir, exist_ok=True)
    for name in os.listdir(out_dir):
        if name.startswith("worker-"):
            os.remove(os.path.join(out_dir, name))
    times_path = os.path.join(out_dir, "times.json")
    try:
        times = json.loads(read(times_path))
    except (OSError, ValueError):
        times = {}
    counts = {}
    for _, suites in units:
        for suite in suites:
            counts[suite] = counts.get(suite, 1)
    serial = [u for u in units if set(u[1]) & SERIAL]
    parallel = [u for u in units if u not in serial]
    batches = plan(parallel, jobs, times, counts)
    if serial:
        batches.append(serial)  # after the others, alone (see below)
    started = time.time()

    patterns = [[pattern(s, m) for _, suites in batch for s, m in sorted(suites.items())] for batch in batches]

    def launch(index, batch):
        args = command(exe)
        if everything and index == 0:
            # The first process takes everything the others don't, so a full run covers every test even where the parser
            # missed a TEST macro.
            others = [p for i, ps in enumerate(patterns) if i != 0 for p in ps]
            if others:
                args.append("--gtest_filter=*-" + ":".join(others))
        else:
            args.append("--gtest_filter=" + ":".join(patterns[index]))
        args += [f"--gtest_output=json:{os.path.join(out_dir, f'worker-{index}.json')}", *extra]
        log = open(os.path.join(out_dir, f"worker-{index}.log"), "w", encoding="utf-8", errors="replace")
        return subprocess.Popen(args, cwd=root, stdout=log, stderr=subprocess.STDOUT), log, batch

    running = [launch(i, b) for i, b in enumerate(batches[:-1] if serial else batches)]
    codes = {}
    for i, (process, log, _) in enumerate(running):
        codes[i] = process.wait()
        log.close()
    if serial:
        i = len(batches) - 1
        process, log, _ = launch(i, batches[-1])
        codes[i] = process.wait()
        log.close()
    wall = time.time() - started
    return summarise(out_dir, batches, codes, times, times_path, wall)


def summarise(out_dir, batches, codes, times, times_path, wall):
    passed = skipped = 0
    failures, crashes, lines = [], [], []
    suite_times = {}
    for index, batch in enumerate(batches):
        path = os.path.join(out_dir, f"worker-{index}.json")
        log = os.path.join(out_dir, f"worker-{index}.log")
        try:
            report = json.loads(read(path))
        except (OSError, ValueError):
            report = None
        if report is None:
            files = ", ".join(f for unit in batch for f in unit[0])
            crashes.append(f"worker {index} ended with code {codes.get(index)} and no results (it ran {files}): read {log}")
            continue
        for suite in report.get("testsuites", []):
            base = baseSuite(suite.get("name", ""))
            suite_times[base] = suite_times.get(base, 0.0) + seconds(suite.get("time"))
            for test in suite.get("testsuite", []):
                name = f"{suite.get('name')}.{test.get('name')}"
                if test.get("failures"):
                    message = test["failures"][0].get("failure", "").strip().splitlines()
                    failures.append((name, message[:6], log))
                elif test.get("result") == "SKIPPED":
                    skipped += 1
                else:
                    passed += 1
        if codes.get(index) not in (0, 1):
            crashes.append(f"worker {index} ended with code {codes.get(index)}: read {log}")
    times.update(suite_times)
    with open(times_path, "w", encoding="utf-8") as f:
        json.dump(dict(sorted(times.items())), f, indent=1)
    for name, message, log in failures:
        lines.append(f"FAILED  {name}   ({log})")
        lines += [f"        {m}" for m in message]
    lines += [f"CRASHED {c}" for c in crashes]
    lines.append(f"{passed} passed, {len(failures)} failed, {skipped} skipped in {wall:.1f}s with {len(batches)} process"
                 f"{'es' if len(batches) != 1 else ''}")
    return (1 if failures or crashes else 0), lines


def slowest(out_dir, count):
    rows, tests = [], []
    try:
        times = json.loads(read(os.path.join(out_dir, "times.json")))
    except (OSError, ValueError):
        return ["no times yet: run python tools/runTests.py --all first"]
    rows = sorted(times.items(), key=lambda kv: kv[1], reverse=True)[:count]
    for name in sorted(os.listdir(out_dir)):
        if name.startswith("worker-") and name.endswith(".json"):
            try:
                report = json.loads(read(os.path.join(out_dir, name)))
            except ValueError:
                continue
            for suite in report.get("testsuites", []):
                for test in suite.get("testsuite", []):
                    tests.append((seconds(test.get("time")), f"{suite.get('name')}.{test.get('name')}"))
    total = sum(times.values()) or 1.0
    lines = [f"slowest suites ({total:.1f}s in all, as last run):"]
    lines += [f"  {t:7.2f}s  {100 * t / total:4.1f}%  {s}" for s, t in rows]
    if tests:
        lines.append("slowest tests (last run):")
        lines += [f"  {t:7.2f}s  {n}" for t, n in sorted(tests, reverse=True)[:count]]
    return lines


# --- self-test ---------------------------------------------------------------------------------------------------------------------

FAKE_GTEST = r'''
import fnmatch, json, os, sys
TESTS = {"Units": ["parse", "format"], "Doc": ["open", "save"], "Inst/Param": ["holds/0", "holds/1"], "Broken": ["fails"],
         "Skipper": ["skips"]}
flt = next((a.split("=", 1)[1] for a in sys.argv if a.startswith("--gtest_filter=")), "*")
out = next((a.split("json:", 1)[1] for a in sys.argv if a.startswith("--gtest_output=json:")), None)
positive, _, negative = flt.partition("-")
pats, nots = (positive or "*").split(":"), [p for p in negative.split(":") if p]
suites, failed = [], 0
for suite, names in TESTS.items():
    rows = []
    for n in names:
        full = f"{suite}.{n}"
        if any(fnmatch.fnmatchcase(full, p) for p in pats) and not any(fnmatch.fnmatchcase(full, p) for p in nots):
            row = {"name": n, "result": "SKIPPED" if suite == "Skipper" else "COMPLETED", "time": "0.01s"}
            if suite == "Broken":
                row["failures"] = [{"failure": "test_broken.cpp:3\nExpected: 1\nActual: 2"}]
                failed += 1
            rows.append(row)
    if rows:
        suites.append({"name": suite, "time": "0.02s", "testsuite": rows})
if os.environ.get("FAKE_GTEST_CRASH") and any(s["name"] == "Doc" for s in suites):
    sys.exit(3)
json.dump({"testsuites": suites}, open(out, "w"))
print("ran", sum(len(s["testsuite"]) for s in suites))
sys.exit(1 if failed else 0)
'''


def selfTest():
    failed = 0

    def expect(title, got, want):
        nonlocal failed
        if got != want:
            print(f"self-test FAILED: {title}: got {got!r}, wanted {want!r}")
            failed += 1

    files = {
        "include/curvy/base/units.h": "",
        "src/base/units.cpp": '#include "curvy/base/units.h"\n',
        "include/curvy/document/doc.h": '#include "curvy/base/units.h"\n',
        "src/document/doc.cpp": '#include "curvy/document/doc.h"\n#include "curvy/document/rare.h"\n',
        "include/curvy/document/rare.h": "",
        "include/curvy/ui/panel.h": '#include "curvy/document/doc.h"\nnamespace curvy {\n    class PanelView : public Panel {\n    };\n}\n',
        "src/ui/panel.cpp": '#include "curvy/ui/panel.h"\nauto f = "panel.newui";\n',
        "tests/testsupport.h": '#include "curvy/ui/panel.h"\n',
        "tests/test_units.cpp": '#include "curvy/base/units.h"\nTEST(Units, parse) {}\nTEST(Units, format) {}\n',
        "tests/test_doc.cpp": '#include "curvy/document/doc.h"\nTEST_F(Doc, open) {}\nTEST_P(Param, holds) {}\n',
        "tests/test_doc2.cpp": '#include "curvy/document/doc.h"\nTEST_F(Doc, save) {}\n',
        "tests/test_panel.cpp": '#include "testsupport.h"\nTEST(PanelT, shows) { PanelView* p = nullptr; }\n',
        "tests/test_helper.cpp": '#include "testsupport.h"\nTEST(HelperT, works) {}\n',
    }
    tree = Tree(files)
    affected = lambda *changed: tree.affected(list(changed))[0]
    every = ["tests/test_doc.cpp", "tests/test_doc2.cpp", "tests/test_units.cpp"]
    expect("a base header affects the tests of everything above it", affected("include/curvy/base/units.h"), every)
    expect("a source counts as its module", affected("src/base/units.cpp"), every)
    expect("a header included only by a source still counts", affected("include/curvy/document/rare.h"),
           ["tests/test_doc.cpp", "tests/test_doc2.cpp"])
    expect("a test that names a class of a changed header runs, one that only shares the helper doesn't",
           affected("src/ui/panel.cpp"), ["tests/test_panel.cpp"])
    expect("a changed test helper runs the tests that include it", affected("tests/testsupport.h"),
           ["tests/test_helper.cpp", "tests/test_panel.cpp"])
    expect("a changed test file runs itself", affected("tests/test_units.cpp"), ["tests/test_units.cpp"])
    expect("a resource affects the tests of what names it", affected("resources/panel.newui"), ["tests/test_panel.cpp"])
    expect("docs and tools affect nothing", affected("docs/plan.md", "tools/x.py", "CLAUDE.md"), [])
    expect("CMake affects everything", tree.affected(["CMakeLists.txt"])[0], None)
    expect("files sharing a suite stay together", [u[0] for u in tree.units(every + ["tests/test_panel.cpp"])],
           [["tests/test_doc.cpp", "tests/test_doc2.cpp"], ["tests/test_panel.cpp"], ["tests/test_units.cpp"]])
    expect("TEST_P pattern", pattern("Param", "TEST_P"), "*/Param.*")
    expect("suite names", (baseSuite("Inst/Param"), baseSuite("Typed/0"), baseSuite("Doc")), ("Param", "Typed", "Doc"))
    expect("balancing", [len(b) for b in plan([("a", {"A": "TEST"}), ("b", {"B": "TEST"}), ("c", {"C": "TEST"})], 2,
                                             {"A": 5.0, "B": 3.0, "C": 3.0}, {})], [1, 2])

    with tempfile.TemporaryDirectory() as folder:
        exe = os.path.join(folder, "fakeGtest.py")
        with open(exe, "w") as f:
            f.write(FAKE_GTEST)
        units = [(["tests/a.cpp"], {"Units": "TEST"}), (["tests/b.cpp"], {"Doc": "TEST_F", "Param": "TEST_P"}),
                 (["tests/c.cpp"], {"Skipper": "TEST"})]
        code, lines = run(exe, units, 3, [], os.path.join(folder, "r"), folder, False)
        expect("a passing run", (code, lines[-1].split(" in ")[0]), (0, "6 passed, 0 failed, 1 skipped"))
        code, lines = run(exe, units + [(["tests/d.cpp"], {"Broken": "TEST"})], 2, [], os.path.join(folder, "r"), folder, False)
        expect("a failing test is reported with its message", (code, lines[0].split("   ")[0], "Expected: 1" in "\n".join(lines)),
               (1, "FAILED  Broken.fails", True))
        os.environ["FAKE_GTEST_CRASH"] = "1"
        try:
            code, lines = run(exe, units, 3, [], os.path.join(folder, "r"), folder, False)
        finally:
            del os.environ["FAKE_GTEST_CRASH"]
        expect("a crashed worker is reported with its files", (code, any("tests/b.cpp" in l and "CRASHED" in l for l in lines)), (1, True))
        times = json.loads(read(os.path.join(folder, "r", "times.json")))
        expect("times are kept per suite, across runs", sorted(times), ["Broken", "Doc", "Param", "Skipper", "Units"])
        partial = [(["tests/a.cpp"], {"Units": "TEST"}), (["tests/b.cpp"], {"Doc": "TEST_F"})]
        code, lines = run(exe, partial, 2, [], os.path.join(folder, "r"), folder, True)
        expect("a full run also covers tests the parser missed", (code, lines[-1].split(" in ")[0]),
               (1, "6 passed, 1 failed, 1 skipped"))
        code, lines = run(exe, partial, 1, [], os.path.join(folder, "r"), folder, True)
        expect("a full run in one process runs everything", lines[-1].split(" in ")[0], "6 passed, 1 failed, 1 skipped")
    return failed == 0


# --- main --------------------------------------------------------------------------------------------------------------------------

def main():
    argv = sys.argv[1:]
    extra = []
    if "--" in argv:
        extra = argv[argv.index("--") + 1:]
        argv = argv[:argv.index("--")]
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--times", nargs="?", const=15, type=int)
    parser.add_argument("--exe", default=DEFAULT_EXE)
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--base")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args(argv)

    if args.self_test:
        ok = selfTest()
        print("runTests: self-test passed" if ok else "runTests: self-test FAILED")
        return 0 if ok else 2
    out_dir = os.path.join(ROOT, RESULTS)
    if args.times is not None:
        print("\n".join(slowest(out_dir, args.times)))
        return 0

    tree = Tree.load(ROOT)
    everything = args.all
    if args.all:
        test_files = sorted(tree.suites)
    else:
        test_files, why = tree.affected(changedFiles(ROOT, args.base), ROOT)
        if test_files is None:
            print(f"runTests: {why}, so every test runs")
            test_files, everything = sorted(tree.suites), True
        elif not test_files:
            print("runTests: no test can be affected by the current changes")
            return 0
    units = tree.units(test_files)
    if args.list:
        for files, suites in units:
            print(f"{', '.join(files)}: {', '.join(sorted(suites))}")
        print(f"{len(test_files)} test files, {sum(len(s) for _, s in units)} suites")
        return 0
    exe = args.exe if os.path.isabs(args.exe) else os.path.join(ROOT, args.exe)
    if not os.path.exists(exe):
        print(f"runTests: {exe} not found: build first, or pass --exe")
        return 2
    print(f"runTests: {len(test_files)} test files{' (all)' if everything else ''}, up to {args.jobs} processes")
    code, lines = run(exe, units, args.jobs, extra, out_dir, ROOT, everything)
    print("\n".join(lines))
    return code


if __name__ == "__main__":
    sys.exit(main())
