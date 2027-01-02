"""Checks that a step is really finished, run at the end of every step with its tracker id. Lists every problem and exits with 1, or prints
"stepCheck: ok".

    python tools/stepCheck.py PI-26
    python tools/stepCheck.py --self-test

What it checks:
- checkViewOwnership, checkNoWin32, checkPrimitiveUses, newui's checkWin32Wide and projectTracker check pass;
- every #include of a curvy, newui or jitnodes header in src, include and tests names a file that is there, spelled the same; every
  loadView("x") and dialog loaded by its name has Resources/x.newui; every .cpp under src is built by a CMakeLists.txt (a glob counts only
  when a target uses it);
- git has no untracked file under src, include, tests, Resources, docs or tools (a file that is staged is tracked);
- each submodule has no uncommitted change, its commit is on its remote, and it is the commit curvy records (staged counts);
- the step's row is Done, its notes say "built", and its verified field has today's date, the unit test counts ("curvyTests 2903 pass") and
  what its GUI run said, the line tools/runGuiTests.py ends with: "GUI one run: OK, 90 files, 513 tests", or
  "GUI one run: failed test_curvy_pen.py, in T-15" with that file, the step's id and the cause in T-15's notes; "GUI: none touched" for a step
  that ran none;
- a plan the row names (docs/...plan....md) has an "As built" under the step's heading.
"""
import argparse
import datetime
import fnmatch
import os
import re
import stat
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
WATCHED = ("src", "include", "tests", "Resources", "docs", "tools")
INCLUDE_FOLDERS = ("include", "src", "3rdparty/newui/include", "3rdparty/jitnodes/include")
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*[<"]((?:curvy|newui|jitnodes)/[^>"\n]+)[>"]', re.M)
COMMENT_OR_STRING = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"', re.S)
LOAD_VIEW = re.compile(r'\bload(?:Root)?View\(\s*"([^"]+)"')
LOAD_DIALOG = re.compile(r'\b(\w+)\.setName\("([^"]+)"\);(?:(?!\.setName\().){0,300}?\bloadDialog\(\1\)', re.S)


def git(folder, *arguments):
    result = subprocess.run(["git", "-c", "core.quotepath=off", "-C", folder, *arguments], stdin=subprocess.DEVNULL, capture_output=True,
                            encoding="utf-8", errors="replace")
    if result.returncode != 0:
        raise RuntimeError("git %s in %s: %s" % (" ".join(arguments), folder, result.stderr.strip()))
    return result.stdout


def read(path):
    with open(path, encoding="utf-8", errors="replace") as file:
        return file.read()


def withoutComments(text):
    return COMMENT_OR_STRING.sub(lambda m: m.group() if m.group().startswith('"') else re.sub(r"[^\n]", " ", m.group()), text)


def filesUnder(root, folder, endings):
    found = []
    for path, _, names in os.walk(os.path.join(root, folder)):
        for name in names:
            if name.endswith(endings):
                found.append(os.path.relpath(os.path.join(path, name), root).replace(os.sep, "/"))
    return sorted(found)


# --- the sources -------------------------------------------------------------------------------------------------------------------

def includeProblems(root):
    # A set of names and not os.path.exists, which takes a name in the wrong case on Windows.
    there = set()
    for folder in INCLUDE_FOLDERS:
        there.update(path[len(folder) + 1:] for path in filesUnder(root, folder, (".h", ".hpp", ".inl")))
    problems = []
    for path in [p for folder in ("src", "include", "tests") for p in filesUnder(root, folder, (".h", ".cpp"))]:
        text = withoutComments(read(os.path.join(root, path)))
        for match in INCLUDE.finditer(text):
            if match.group(1) not in there:
                problems.append("%s:%d: no such header: %s" % (path, text.count("\n", 0, match.start()) + 1, match.group(1)))
    return problems


def viewProblems(root):
    folder = os.path.join(root, "Resources")
    there = set(os.listdir(folder)) if os.path.isdir(folder) else set()
    problems = []
    for path in [p for folder in ("src", "include", "tests") for p in filesUnder(root, folder, (".h", ".cpp"))]:
        text = withoutComments(read(os.path.join(root, path)))
        for name in LOAD_VIEW.findall(text) + [name for _, name in LOAD_DIALOG.findall(text)]:
            if name + ".newui" not in there:
                problems.append("%s: loads %r but there is no Resources/%s.newui" % (path, name, name))
    return problems


def builtSources(text):
    """The words of every add_library, add_executable and target_sources, with the variables they use replaced by their values."""
    text = re.sub(r"#[^\n]*", "", text)
    variables = {}
    for name, rest in re.findall(r"\bfile\s*\(\s*GLOB(?:_RECURSE)?\s+(\w+)([^)]*)\)", text) + re.findall(r"\bset\s*\(\s*(\w+)([^)]*)\)", text):
        variables[name] = rest
    words = []
    for arguments in re.findall(r"\b(?:add_library|add_executable|target_sources)\s*\(([^)]*)\)", text):
        arguments = re.sub(r"\$\{(\w+)\}", lambda m: variables.get(m.group(1), m.group()), arguments)
        words += arguments.replace('"', " ").split()
    return words


def unbuiltSources(root):
    patterns = []
    for path in ["CMakeLists.txt"] + filesUnder(root, "src", ("CMakeLists.txt",)):
        if os.path.exists(os.path.join(root, path)):
            folder = os.path.dirname(path)
            for word in builtSources(read(os.path.join(root, path))):
                word = re.sub(r"^\$\{(?:CMAKE_CURRENT_SOURCE_DIR|CMAKE_SOURCE_DIR|PROJECT_SOURCE_DIR)\}/", "", word)
                patterns.append(os.path.normpath(os.path.join(folder, word)).replace(os.sep, "/"))
    exact, globs = set(patterns), [p for p in patterns if "*" in p]
    return ["%s: in no CMakeLists.txt" % path for path in filesUnder(root, "src", (".cpp",))
            if path not in exact and not any(fnmatch.fnmatchcase(path, pattern) for pattern in globs)]


# --- git ---------------------------------------------------------------------------------------------------------------------------

def untrackedProblems(root):
    paths = [e[3:] for e in git(root, "status", "--porcelain", "-z", "--untracked-files=all").split("\0") if e.startswith("?? ")]
    return ["untracked: %s" % path for path in paths if path.split("/")[0] in WATCHED]


def submodulePaths(root):
    if not os.path.exists(os.path.join(root, ".gitmodules")):
        return []
    return re.findall(r"^\s*path\s*=\s*(\S+)\s*$", read(os.path.join(root, ".gitmodules")), re.M)


def submoduleProblems(root):
    problems = []
    for path in submodulePaths(root):
        folder = os.path.join(root, path)
        head = git(folder, "rev-parse", "HEAD").strip()
        changed = [line[3:] for line in git(folder, "status", "--porcelain").splitlines()]
        if changed:
            problems.append("%s: uncommitted changes: %s" % (path, ", ".join(changed[:6]) + (", ..." if len(changed) > 6 else "")))
        if not git(folder, "branch", "-r", "--contains", head).strip():
            problems.append("%s: commit %s is not pushed (on no remote branch)" % (path, head[:9]))
        recorded = git(root, "ls-files", "-s", "--", path).split()
        if len(recorded) < 2 or recorded[1] != head:
            problems.append("%s: is at %s but curvy records %s" % (path, head[:9], recorded[1][:9] if len(recorded) > 1 else "nothing"))
    return problems


# --- the tracker and the plan --------------------------------------------------------------------------------------------------------

def guiProblems(row, flakyNotes):
    """The step's GUI run passed in one go, or T-15's notes say of each file that failed what the cause was, in this step."""
    verified = row["verified"]
    if re.search(r"\bGUI one run: OK, \d+ files?, \d+ tests?\b", verified):
        return []
    failed = re.search(r"\bGUI one run: failed (.+?), in T-15\b", verified)
    if not failed:
        if re.search(r"\bGUI: none touched\b", verified):
            return []
        return ["%s: verified has no GUI result (\"GUI one run: OK, 90 files, 513 tests\", \"GUI one run: failed <file>, in T-15\" or "
                "\"GUI: none touched\")" % row["id"]]
    problems = []
    if not re.search(r"(?<![\w-])%s(?![\w-])" % re.escape(row["id"]), flakyNotes):
        problems.append("%s: a GUI test failed, and T-15's notes do not name this step" % row["id"])
    for name in failed.group(1).split(","):
        feature = re.sub(r"^test_curvy_|\.py$", "", name.strip())
        if not re.search(r"\b(?:test_curvy_)?%s\b" % re.escape(feature), flakyNotes):
            problems.append("%s: %s failed, and T-15's notes do not say why" % (row["id"], feature))
    return problems


def rowProblems(row, today, flakyNotes=""):
    problems = []
    if row["status"] != "Done":
        problems.append("%s: status is %r, not 'Done'" % (row["id"], row["status"]))
    if not re.search(r"\bbuilt\b", row["notes"], re.I):
        problems.append("%s: the notes do not say what was built (\"built: ...\")" % row["id"])
    verified = row["verified"]
    if not verified.strip():
        return problems + ["%s: verified is empty" % row["id"]]
    if today not in verified:
        problems.append("%s: verified does not have today's date (%s)" % (row["id"], today))
    if not re.search(r"\bcurvyTests\s+\d+\s+pass", verified):
        problems.append("%s: verified has no unit test counts (\"curvyTests N pass\")" % row["id"])
    return problems + guiProblems(row, flakyNotes)


def planSection(text, step):
    """The text under the step's heading, down to the next heading of its level or above; None without such a heading."""
    lines = text.splitlines()
    for number, line in enumerate(lines):
        match = re.match(r"(#+)\s", line)
        if match and re.search(r"(?<![\w-])%s(?![\w-])" % re.escape(step), line):
            section = []
            for following in lines[number + 1:]:
                next_ = re.match(r"(#+)\s", following)
                if next_ and len(next_.group(1)) <= len(match.group(1)):
                    break
                section.append(following)
            return "\n".join(section)
    return None


def planProblems(root, row):
    problems = []
    for plan in sorted(set(re.findall(r"docs/[\w./-]*plan[\w-]*\.md", row["item"] + " " + row["notes"]))):
        path = os.path.join(root, plan)
        if not os.path.exists(path):
            problems.append("%s: names %s, which is not there" % (row["id"], plan))
            continue
        section = planSection(read(path), row["id"])
        if section is None:
            problems.append("%s: has no heading for %s" % (plan, row["id"]))
        elif not re.search(r"\bas built\b", section, re.I):
            problems.append("%s: no \"As built\" under %s" % (plan, row["id"]))
    return problems


# --- the other checks ---------------------------------------------------------------------------------------------------------------

def toolProblems(root):
    newui = os.path.join(root, "3rdparty", "newui")
    commands = {
        "checkViewOwnership": [os.path.join(root, "tools", "checkViewOwnership.py"), "--newui", os.path.join(newui, "include", "newui"),
                               "--headers", os.path.join(root, "include", "curvy"), "--sources", os.path.join(root, "src")],
        "checkNoWin32": [os.path.join(root, "tools", "checkNoWin32.py")],
        "checkPrimitiveUses": [os.path.join(root, "tools", "checkPrimitiveUses.py")],
        "checkWin32Wide": [os.path.join(newui, "tools", "checkWin32Wide.py")],
        "projectTracker check": [os.path.join(root, "tools", "projectTracker.py"), "check"],
    }
    running = {name: subprocess.Popen([sys.executable] + command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                      cwd=root, encoding="utf-8", errors="replace") for name, command in commands.items()}
    problems = []
    for name, process in running.items():
        output = process.communicate()[0].strip()
        if process.returncode != 0:
            problems.append("%s failed:\n    %s" % (name, "\n    ".join(output.splitlines()[-8:])))
    return problems


def treeProblems(root):
    return includeProblems(root) + viewProblems(root) + unbuiltSources(root) + untrackedProblems(root) + submoduleProblems(root)


def stepProblems(root, step, today):
    sys.path.insert(0, HERE)
    import projectTracker
    problems = toolProblems(root) + treeProblems(root)
    try:
        tracker = projectTracker.Workbook(os.path.join(root, "docs", "project-tracker.xlsx"))
        row, flaky = tracker.findRow(step), tracker.findRow("T-15")
    except projectTracker.TrackerError as error:
        return problems + [str(error)]
    return problems + rowProblems(row, today, flaky["notes"]) + planProblems(root, row)


# --- self test ----------------------------------------------------------------------------------------------------------------------

def write(root, path, text):
    full = os.path.join(root, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "w", encoding="utf-8", newline="\n") as file:
        file.write(text)


def commit(folder, message):
    git(folder, "add", "-A")
    git(folder, "-c", "user.name=stepCheck", "-c", "user.email=stepCheck@example.invalid", "-c", "commit.gpgsign=false", "commit", "-q", "-m", message)


def makeWritable(folder):
    for path, _, names in os.walk(folder):   # git's objects are read-only, which stops Windows from deleting them
        for name in names:
            os.chmod(os.path.join(path, name), stat.S_IWRITE | stat.S_IREAD)


def selfTest():
    """What went wrong; nothing when every fixture is judged as it should be."""
    wrong = []

    def expect(what, problems, *parts):
        if len(problems) != len(parts) or any(part not in problem for part, problem in zip(parts, problems)):
            wrong.append("%s: expected %s, got %s" % (what, list(parts), problems))

    with tempfile.TemporaryDirectory(prefix="stepCheck-", ignore_cleanup_errors=True) as folder:
        remote, root = os.path.join(folder, "remote.git"), os.path.join(folder, "curvy")
        library = os.path.join(root, "3rdparty", "newui")
        git(folder, "init", "-q", "--bare", "-b", "main", remote)
        git(folder, "init", "-q", "-b", "main", root)
        git(folder, "init", "-q", "-b", "main", library)
        write(library, "include/newui/view.h", "")
        commit(library, "library")
        git(library, "remote", "add", "origin", remote)
        git(library, "push", "-q", "origin", "main")
        write(root, ".gitmodules", '[submodule "newui"]\n\tpath = 3rdparty/newui\n\turl = ../remote.git\n')
        write(root, ".gitignore", "*.log\n")
        write(root, "CMakeLists.txt", "file(GLOB CHECKED src/*.cpp)   # only a check's\nfile(GLOB TOOLS src/tools/*.cpp)\n"
              "add_library(core\n    src/a.cpp   # src/commented.cpp\n    ${TOOLS})\n")
        write(root, "include/curvy/a.h", "#include <newui/view.h>\n// #include \"curvy/gone.h\"\n")
        write(root, "src/a.cpp", '#include "curvy/a.h"\nvoid f() { loadView("panel"); dialog.setName("ask"); if (!loadDialog(dialog)) {} }\n')
        write(root, "src/tools/pen.cpp", "")
        write(root, "Resources/panel.newui", "{}")
        write(root, "Resources/ask.newui", "{}")
        write(root, "tests/test_a.cpp", '#include "curvy/a.h"\n')
        commit(root, "curvy")
        expect("a clean tree", treeProblems(root))

        write(root, "notes.txt", "outside the watched folders")
        write(root, "src/run.log", "ignored")
        expect("files that do not matter", treeProblems(root))

        write(root, "src/commented.cpp", "")
        expect("a new .cpp", treeProblems(root), "src/commented.cpp: in no CMakeLists.txt", "untracked: src/commented.cpp")
        git(root, "add", "src/commented.cpp")
        expect("a staged .cpp", treeProblems(root), "src/commented.cpp: in no CMakeLists.txt")
        git(root, "rm", "-q", "-f", "src/commented.cpp")

        write(root, "src/a.cpp", '#include "curvy/A.h"\n#include "curvy/b.h"\n#include <newui/none.h>\n#include <vector>\nvoid f() { loadView("list"); }\n')
        expect("missing headers and views", treeProblems(root), "src/a.cpp:1: no such header: curvy/A.h", "src/a.cpp:2: no such header: curvy/b.h",
               "src/a.cpp:3: no such header: newui/none.h", "there is no Resources/list.newui")
        write(root, "src/a.cpp", 'void f() { dialog.setName("answer"); loadDialog(dialog); }\n')
        expect("a missing dialog", treeProblems(root), "there is no Resources/answer.newui")
        git(root, "checkout", "-q", "--", "src/a.cpp")

        write(library, "include/newui/button.h", "")
        expect("a changed submodule", treeProblems(root), "3rdparty/newui: uncommitted changes: include/newui/button.h")
        commit(library, "a button")
        expect("a submodule not pushed", treeProblems(root), "is not pushed", "but curvy records")
        git(library, "push", "-q", "origin", "main")
        expect("a pointer not updated", treeProblems(root), "but curvy records")
        git(root, "add", "3rdparty/newui")
        expect("a staged pointer", treeProblems(root))

        good = {"id": "PI-26", "item": "The next one (docs/pen-plan.md, PI-26)", "status": "Done", "notes": "2026-12-29 built: it",
                "verified": "2026-12-29: curvyTests 2903 pass, 2 skipped; GUI one run: OK, 85 files, 490 tests, 4 skipped"}
        expect("a finished row", rowProblems(good, "2026-12-29"))
        for gui in ("GUI one run: OK, 1 file, 1 test", "GUI one run: OK, 2 files, 6 tests; flaky, passed on retry: pen Pen.test_a", "GUI: none touched"):
            expect("a row with " + gui, rowProblems(dict(good, verified="2026-12-29: curvyTests 2903 pass; " + gui), "2026-12-29"))
        for gui in ("GUI FAILED: symbols (1 file, 5 tests)", "GUI OK: symbols (1 file, 5 tests)", "whole GUI suite OK (85 files, 490 tests)"):
            expect("a row with " + gui, rowProblems(dict(good, verified="2026-12-29: curvyTests 2903 pass; " + gui), "2026-12-29"), "no GUI result")
        failed = dict(good, verified="2026-12-29: curvyTests 2903 pass; GUI one run: failed test_curvy_pen.py, test_curvy_text.py, in T-15 (85 files, 490 tests)")
        expect("a failed run not in T-15", rowProblems(failed, "2026-12-29", "PI-2: pencil"), "do not name this step", "pen failed", "text failed")
        expect("a failed run half in T-15", rowProblems(failed, "2026-12-29", "PI-26: pen, another window in front"), "text failed")
        expect("a failed run in T-15", rowProblems(failed, "2026-12-29", "PI-26: test_curvy_pen.py and text, another window in front"))
        expect("a row without verified", rowProblems(dict(good, verified=""), "2026-12-29"), "verified is empty")
        expect("an unfinished row", rowProblems(dict(good, status="In Progress", notes="Plan: docs/pen-plan.md"), "2026-12-29"), "status is", "what was built")
        expect("yesterday's row", rowProblems(good, "2026-12-30"), "today's date")
        expect("a row without the GUI suite", rowProblems(dict(good, verified="2026-12-29: curvyTests 2903 pass; whole GUI suite not run"), "2026-12-29"),
               "no GUI result")
        expect("a row without unit tests", rowProblems(dict(good, verified="2026-12-29: GUI one run: OK, 85 files, 490 tests"), "2026-12-29"),
               "unit test counts")
        write(root, "docs/pen-plan.md", "# Pen\n### PI-25 Pen\n**As built** it is.\n### PI-26 More\nText.\n#### Tests\nMore.\n### PI-27 Last\nAs built.\n")
        expect("a plan without its As built", planProblems(root, good), 'no "As built" under PI-26')
        expect("a plan with it", planProblems(root, dict(good, id="PI-25")))
        expect("a plan without the step", planProblems(root, dict(good, id="PI-2")), "no heading for PI-2")
        expect("a plan that is gone", planProblems(root, dict(good, notes="docs/other-plan.md", item="")), "which is not there")
        expect("no plan", planProblems(root, dict(good, item="A tidy step")))
        makeWritable(folder)
    return wrong


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("step", nargs="?", help="the step's tracker id, such as PI-26")
    parser.add_argument("--self-test", action="store_true")
    arguments = parser.parse_args()
    if arguments.self_test:
        problems = selfTest()
    elif arguments.step:
        problems = stepProblems(ROOT, arguments.step, datetime.date.today().isoformat())
    else:
        parser.error("give the step's tracker id")
    for problem in problems:
        print("PROBLEM:", problem)
    print("stepCheck: ok" if not problems else "stepCheck: FAILED, %d problem(s)" % len(problems))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
