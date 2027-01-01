#!/usr/bin/env python3
"""Runs curvy's GUI tests (tests/gui) one file after another with the real mouse and keyboard, which nobody can use meanwhile: ask first.

    python tools/runGuiTests.py                      every file
    python tools/runGuiTests.py timeline topbar      these files (a feature's name, a file name or a path)
    python tools/runGuiTests.py --no-dialogs         without the tests marked @dialog_test (they show Windows' file dialog, EX-36)
    python tools/runGuiTests.py --runs 3             the same run three times, stopping after one that fails
    python tools/runGuiTests.py --list               the files with their dialog and flaky tests; starts nothing
    python tools/runGuiTests.py --self-test

Options: --exe <curvy.exe> (default out/build/x64-release/curvy.exe).

A failed test marked @flaky_test("cause") (tests/gui/marks.py) is run once more; when it passes it is reported as "flaky, passed on retry".
Any other failure stands. Each file's output is in out/guiResults/<file>.log (a retry's in <file>.retry.log). The last line of a run,
"GUI one run: ...", goes into the tracker row's verified (tools/stepCheck.py asks for it).
Before each file it waits while another program's GUI tests run on this desktop: two programs cannot share the mouse.
"""
import argparse
import ast
import csv
import glob
import io
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TESTS = os.path.join(ROOT, "tests", "gui")
RESULTS = os.path.join(ROOT, "out", "guiResults")
DEFAULT_EXE = os.path.join(ROOT, "out", "build", "x64-release", "curvy.exe")
OTHER_GUI_TESTS = re.compile(r"gui[_-]?tests?", re.I)
OTHERS_TIMEOUT = 1800.0

FAILED_TEST = re.compile(r"^(?:FAIL|ERROR): (\w+) \(([\w.]+)\)", re.M)
UNEXPECTED_SUCCESS = re.compile(r"^UNEXPECTED SUCCESS: (\w+) \(([\w.]+)\)", re.M)


def shortName(path):
    return re.sub(r"^test_curvy_|\.py$", "", os.path.basename(path))


def testFiles(names):
    if not names:
        return sorted(glob.glob(os.path.join(TESTS, "test_curvy_*.py")))
    files = []
    for name in names:
        path = os.path.join(TESTS, "test_curvy_%s.py" % shortName(name))
        if not os.path.exists(path):
            raise SystemExit("no such GUI test: %s" % name)
        files.append(path)
    return files


def marksOf(source):
    """{mark: {test or class: cause}} of the decorators @dialog_test and @flaky_test("cause"); a test is named Class.test."""
    marks = {"dialog_test": {}, "flaky_test": {}}

    def look(node, name):
        for decorator in node.decorator_list:
            called = decorator.func if isinstance(decorator, ast.Call) else decorator
            if isinstance(called, ast.Name) and called.id in marks:
                arguments = decorator.args if isinstance(decorator, ast.Call) else []
                marks[called.id][name] = arguments[0].value if arguments and isinstance(arguments[0], ast.Constant) else ""

    for node in ast.parse(source).body:
        if isinstance(node, ast.ClassDef):
            look(node, node.name)
            for inner in node.body:
                if isinstance(inner, ast.FunctionDef):
                    look(inner, node.name + "." + inner.name)
    return marks


def failedTests(output):
    """The failed tests as Class.test, once each; what fails outside a test (setUpClass, an import) keeps that name."""
    found = []
    for name, where in FAILED_TEST.findall(output) + UNEXPECTED_SUCCESS.findall(output):
        parts = where.split(".")
        if parts[-1] == name:   # Python 3.11 and later name the test in the brackets too
            parts.pop()
        test = parts[-1] + "." + name
        if test not in found:
            found.append(test)
    return found


def judge(output, exitCode):
    """(tests run, skipped, passed, failed tests) of a file's output. No verdict (the script died) is a failure."""
    ran = re.search(r"^Ran (\d+) tests?", output, re.M)
    verdict = re.findall(r"^(OK|FAILED)\b(.*)$", output, re.M)
    skipped = re.search(r"\bskipped=(\d+)", verdict[-1][1]) if verdict else None
    passed = bool(verdict) and verdict[-1][0] == "OK" and ran is not None and exitCode == 0
    return int(ran.group(1)) if ran else 0, int(skipped.group(1)) if skipped else 0, passed, failedTests(output)


def isFlaky(test, marks):
    return test in marks or test.split(".")[0] in marks


def oneRunLine(files, tests, skipped, failed, retried, leftOut):
    """What the tracker row's verified says of the run."""
    def count(number, what):
        return "%d %s%s" % (number, what, "" if number == 1 else "s")

    if failed:
        line = "GUI one run: failed %s, in T-15 (%s, %s)" % (", ".join(failed), count(files, "file"), count(tests, "test"))
    else:
        line = "GUI one run: OK, %s, %s" % (count(files, "file"), count(tests, "test"))
    if skipped:
        line += ", %d skipped" % skipped
    if leftOut:
        line += ", without the dialog tests"
    if retried:
        line += "; flaky, passed on retry: " + ", ".join(retried)
    return line


def otherGuiTests():
    """The programs running now whose name says they are GUI tests."""
    if os.name != "nt":
        return []
    listed = subprocess.run(["tasklist", "/FO", "CSV", "/NH"], capture_output=True, encoding="utf-8", errors="replace").stdout
    return sorted({row[0] for row in csv.reader(io.StringIO(listed)) if row and OTHER_GUI_TESTS.search(row[0])})


def waitForOthers():
    deadline = time.monotonic() + OTHERS_TIMEOUT
    others = otherGuiTests()
    if others:
        print("waiting for another program's GUI tests to end: " + ", ".join(others), flush=True)
    while others:
        if time.monotonic() > deadline:
            raise SystemExit("still running: " + ", ".join(others))
        time.sleep(2.0)
        others = otherGuiTests()


def runFile(path, exe, environment, log, only=()):
    arguments = [sys.executable, "-B", path, "--exe", exe] + [a for test in only for a in ("-k", test)]
    result = subprocess.run(arguments, cwd=ROOT, env=environment, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace")
    with open(os.path.join(RESULTS, log), "w", encoding="utf-8") as file:
        file.write(result.stdout)
    return judge(result.stdout, result.returncode)


def runAll(files, exe, noDialogs):
    os.makedirs(RESULTS, exist_ok=True)
    environment = dict(os.environ, PYTHONIOENCODING="utf-8")
    environment.pop("CURVY_GUI_NO_DIALOGS", None)
    if noDialogs:
        environment["CURVY_GUI_NO_DIALOGS"] = "1"
    began = time.monotonic()
    tests = skippedTests = 0
    failed, retried = [], []
    for path in files:
        waitForOthers()
        started = time.monotonic()
        name = os.path.basename(path)
        with open(path, encoding="utf-8") as file:
            flaky = marksOf(file.read())["flaky_test"]
        ran, skipped, passed, wrong = runFile(path, exe, environment, name + ".log")
        verdict = "OK" if passed else "FAILED"
        if not passed and wrong and all(isFlaky(test, flaky) for test in wrong):
            # One at a time: -k takes the tests whose name has every text given.
            if all(runFile(path, exe, environment, name + ".retry.log", [test])[2] for test in wrong):
                passed, verdict = True, "OK (flaky, passed on retry: %s)" % ", ".join(wrong)
                retried += [shortName(path) + " " + test for test in wrong]
        tests += ran
        skippedTests += skipped
        print("%-40s %3d tests  %s  %ds" % (name, ran, verdict, time.monotonic() - started), flush=True)
        if not passed:
            failed.append(name)
            for test in wrong or ["no result: see the log"]:
                print("    " + test, flush=True)
    print("%d min" % round((time.monotonic() - began) / 60.0))
    print(oneRunLine(len(files), tests, skippedTests, failed, retried, noDialogs), flush=True)
    return not failed


def selfTest():
    """What went wrong; nothing when every fixture is judged as it should be."""
    wrong = []

    def expect(what, got, wanted):
        if got != wanted:
            wrong.append("%s: expected %r, got %r" % (what, wanted, got))

    marks = marksOf("@dialog_test\nclass A(Case):\n    def test_a(self):\n        pass\n\nclass B(Case):\n"
                    "    @flaky_test('the cause')\n    def test_b(self):\n        pass\n    @property\n    def c(self):\n        pass\n")
    expect("the marks", marks, {"dialog_test": {"A": ""}, "flaky_test": {"B.test_b": "the cause"}})
    expect("a marked test", isFlaky("B.test_b", marks["flaky_test"]), True)
    expect("another test of its class", isFlaky("B.test_c", marks["flaky_test"]), False)
    expect("a test of a marked class", isFlaky("A.test_a", marks["dialog_test"]), True)
    bad = "FAIL: test_b (__main__.B.test_b)\nERROR: test_c (__main__.B)\nERROR: test_c (__main__.B)\nRan 3 tests in 1s\n\nFAILED (failures=1, errors=2, skipped=1)\n"
    expect("a failed file", judge(bad, 1), (3, 1, False, ["B.test_b", "B.test_c"]))
    expect("a class that could not start", judge("ERROR: setUpClass (__main__.B)\nRan 0 tests in 0s\n\nFAILED (errors=1)\n", 1), (0, 0, False, ["B.setUpClass"]))
    expect("a good file", judge("Ran 1 test in 1s\n\nOK (skipped=1)\n", 0), (1, 1, True, []))
    expect("a file that died", judge("Traceback\n", 1), (0, 0, False, []))
    expect("a good run", oneRunLine(90, 513, 4, [], ["x B.test_b"], False),
           "GUI one run: OK, 90 files, 513 tests, 4 skipped; flaky, passed on retry: x B.test_b")
    expect("a failed run", oneRunLine(1, 1, 0, ["test_curvy_x.py"], [], True),
           "GUI one run: failed test_curvy_x.py, in T-15 (1 file, 1 test), without the dialog tests")
    for name, other in (("codetools_guitests.exe", True), ("GuiTest.exe", True), ("curvyTests.exe", False), ("python.exe", False)):
        expect(name, bool(OTHER_GUI_TESTS.search(name)), other)
    for path in testFiles([]):
        with open(path, encoding="utf-8") as file:
            for test, cause in marksOf(file.read())["flaky_test"].items():
                if not cause:
                    wrong.append("%s: %s is marked flaky without a cause" % (os.path.basename(path), test))
    return wrong


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("tests", nargs="*")
    parser.add_argument("--exe", default=DEFAULT_EXE)
    parser.add_argument("--no-dialogs", action="store_true")
    parser.add_argument("--runs", type=int, default=1)
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    options = parser.parse_args()
    if options.self_test:
        problems = selfTest()
        print("\n".join(problems) or "runGuiTests: ok")
        return 1 if problems else 0
    files = testFiles(options.tests)
    if options.list:
        for path in files:
            with open(path, encoding="utf-8") as file:
                marks = marksOf(file.read())
            print(os.path.basename(path))
            for mark, tests in marks.items():
                for test, cause in tests.items():
                    print("    %s: %s%s" % (mark.split("_")[0], test, " (%s)" % cause if cause else ""))
        return 0
    if not os.path.exists(options.exe):
        raise SystemExit("not built: " + options.exe)
    for number in range(options.runs):
        if options.runs > 1:
            print("run %d of %d" % (number + 1, options.runs), flush=True)
        if not runAll(files, os.path.abspath(options.exe), options.no_dialogs):
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
