"""Fails on a new use of a jitnodes Primitive's `start` or `count` outside the geometry core (docs/indexed-primitives-plan.md, section 3).

    python tools/checkPrimitiveUses.py            # compares the sources with the list
    python tools/checkPrimitiveUses.py --uses     # prints every use: file(line), field
    python tools/checkPrimitiveUses.py --shrink   # takes uses that are gone out of the list; it never adds one
    python tools/checkPrimitiveUses.py --self-test

An indexed primitive's `start` is a place in the vertex list and not a point, so code reads points through Geometry::primPoints(prim) and
pointIndex(prim, i). tools/primitiveUses.txt lists the uses a file may have, as `<file> start=<n> count=<n>`; it is empty since DG-60 and stays so.

Found are `.start` and `.count` after a name declared in the same file as a Primitive, or as an element of primitives(), and after
primitives()[...], .front() and .back(), also of a name for the whole list. Making a plain primitive, {start, count, closed}, is no use. A name that another declaration in the file uses for something else is told apart by the nearest
declaration above it. Structured bindings and templates are not seen. curvyTests runs this (tests/test_primitiveuses.cpp), and stepCheck.py.
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDERS = ("src", "include", "3rdparty/jitnodes/src", "3rdparty/jitnodes/include", "3rdparty/jitnodes/python", "3rdparty/jitnodes/tools",
           "3rdparty/jitnodes/editor", "3rdparty/jitnodes/examples")
# The geometry core: it defines what start and count mean, stores them, or builds one form from the other.
CORE = {"3rdparty/jitnodes/include/jitnodes/geo/geometry.h", "3rdparty/jitnodes/src/geo/geometry.cpp", "3rdparty/jitnodes/src/geo/geoFile.cpp",
        "3rdparty/jitnodes/src/graph/serialize.cpp"}
LIST = os.path.join("tools", "primitiveUses.txt")

COMMENT_OR_TEXT = re.compile(r'//[^\n]*|/\*.*?\*/|R"(\w*)\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|(?<![0-9A-Fa-f])\'(?:\\.|[^\'\\\n])+\'', re.S)
BRACKETS = r"\[(?:[^\[\]]|\[(?:[^\[\]]|\[[^\[\]]*\])*\])*\]"
ELEMENT = r"primitives\(\)\s*(?:" + BRACKETS + r"|\.(?:front|back)\(\)|\.at\([^()]*(?:\([^()]*\))*[^()]*\))"
PRIMITIVE = r"(?:jitnodes\s*::\s*)?Primitive"
# A declaration: of a Primitive, of an element of primitives(), or of anything else (the last group).
DECLARATION = re.compile(
    r"\b(?:const\s+)?" + PRIMITIVE + r"\s*(?:const\s*)?[&*]?\s*(?P<typed>[A-Za-z_]\w*)\s*(?=[;,)=({:\[])"
    r"|\bauto\s*[&*]{0,2}\s*(?P<looped>[A-Za-z_]\w*)\s*:\s*[^;{}]*?\bprimitives\(\)\s*\)"
    r"|\bauto\s*[&*]?\s*(?P<element>[A-Za-z_]\w*)\s*=\s*[^;{}]*?\b" + ELEMENT + r"\s*;"
    r"|(?<![\w.>])(?!return\b|else\b|delete\b|new\b|case\b|goto\b|throw\b|using\b|typename\b)[A-Za-z_][\w:]*(?:<[^;{}()]*>)?(?:\s*[&*]+\s*|\s+)"
    r"(?:const\s+)?(?P<other>[A-Za-z_]\w*)\s*(?=[;,)=({:\[])")
MORE = re.compile(r"\b" + PRIMITIVE + r"\s*[&*]?\s*[A-Za-z_]\w*\s*=[^;{}()]*(?:\([^;{}]*?\))?[^;{}()]*?,\s*[&*]?\s*(?P<second>[A-Za-z_]\w*)\s*=")
# A name for the whole list, whose elements are then primitives.
LISTED = re.compile(r"\b(?:auto|(?:std\s*::\s*)?vector\s*<\s*" + PRIMITIVE + r"\s*>)\s*[&*]?\s*(?P<list>[A-Za-z_]\w*)\s*(?:=\s*[^;{}]*?\bprimitives\(\)\s*;|[;,)]|=)")
USE = re.compile(r"(?:\b(?P<name>[A-Za-z_]\w*)|\b(?P<listed>[A-Za-z_]\w*)\s*(?:" + BRACKETS + r"|\.(?:front|back)\(\))|(?P<element>" + ELEMENT + r"))\s*(?:\.|->)\s*(?P<field>start|count)\b(?!\s*\()")


def blank(match):
    return re.sub(r"[^\n]", " ", match.group())


def usesIn(text):
    """[(line, field)] of a source text"""
    code = COMMENT_OR_TEXT.sub(blank, text)
    declared = {}
    for match in DECLARATION.finditer(code):
        kind = match.lastgroup
        declared.setdefault(match.group(kind), []).append((match.start(kind), kind != "other"))
    for match in MORE.finditer(code):
        declared.setdefault(match.group("second"), []).append((match.start("second"), True))
    lists = {match.group("list") for match in LISTED.finditer(code) if "rimitive" in match.group()}
    for places in declared.values():
        places.sort()
    found = []
    for match in USE.finditer(code):
        if match.group("name"):
            before = [isPrimitive for at, isPrimitive in declared.get(match.group("name"), []) if at < match.start()]
            if not before or not before[-1]:
                continue
        if match.group("listed") and match.group("listed") not in lists:
            continue
        found.append((code.count("\n", 0, match.start("field")) + 1, match.group("field")))
    return found


def usesUnder(root):
    """(number of files read, {file: [(line, field)]})"""
    files = 0
    uses = {}
    for folder in FOLDERS:
        for path, _, entries in os.walk(os.path.join(root, folder)):
            for entry in sorted(entries):
                if not entry.endswith((".cpp", ".h")):
                    continue
                full = os.path.join(path, entry)
                name = os.path.relpath(full, root).replace("\\", "/")
                files += 1
                if name in CORE:
                    continue
                with open(full, encoding="utf-8", errors="replace") as file:
                    found = usesIn(file.read())
                if found:
                    uses[name] = found
    return files, uses


def counted(uses):
    return {name: {field: sum(1 for _, f in found if f == field) for field in ("start", "count")} for name, found in uses.items()}


def readList(root):
    allowed = {}
    with open(os.path.join(root, LIST), encoding="utf-8") as file:
        for line in file:
            match = re.match(r"(\S+) start=(\d+) count=(\d+)\s*$", line)
            if match:
                allowed[match.group(1)] = {"start": int(match.group(2)), "count": int(match.group(3))}
            elif line.strip() and not line.startswith("#"):
                raise ValueError("%s: cannot read the line %r" % (LIST, line))
    return allowed


def writeList(root, allowed):
    path = os.path.join(root, LIST)
    comments = []
    if os.path.exists(path):
        with open(path, encoding="utf-8") as file:
            comments = [line for line in file if line.startswith("#")]
    with open(path, "w", encoding="utf-8", newline="\n") as file:
        file.writelines(comments)
        for name in sorted(allowed):
            if allowed[name]["start"] or allowed[name]["count"]:
                file.write("%s start=%d count=%d\n" % (name, allowed[name]["start"], allowed[name]["count"]))


def problemsFor(uses, allowed):
    none = {"start": 0, "count": 0}
    now = counted(uses)
    problems = []
    for name in sorted(set(now) | set(allowed)):
        for field in ("start", "count"):
            have, may = now.get(name, none)[field], allowed.get(name, none)[field]
            if have > may:
                lines = ", ".join(str(line) for line, f in uses[name] if f == field)
                problems.append("%s: error: %d uses of a primitive's %s, and the list has %d (lines %s): read points through primPoints or pointIndex"
                                % (name, have, field, may, lines))
            elif have < may:
                problems.append("%s: error: %d uses of a primitive's %s, and the list still has %d: run tools/checkPrimitiveUses.py --shrink"
                                % (name, have, field, may))
    return problems


def problemsUnder(root):
    files, uses = usesUnder(root)
    return files, problemsFor(uses, readList(root))


def selfTest():
    """The snippets judged wrongly."""
    wanted = [
        ("for (const Primitive& p : g.primitives()) use(p.start, p.count);", ["start", "count"]),
        ("for (const auto& p : g->primitives()) { use(p.start + 1); }", ["start"]),
        ("const jitnodes::Primitive& prim = g.primitives()[at(i)];\nuse(prim.count);", ["count"]),
        ("const auto& prim = geo.primitives()[index[i]];\nuse(prim.start);", ["start"]),
        ("use(g.primitives()[0].count, g.primitives().front().start);", ["count", "start"]),
        ("void f(const Primitive& p) { use(p.start); }", ["start"]),
        ("const auto& prims = g.primitives();\nuse(prims[e / 2].count, other[0].count);", ["count"]),
        ("void f(const std::vector<Primitive>& all) { use(all[i].start, all.back().count); }", ["start", "count"]),
        ("const Primitive* p = find(g);\nuse(p->start);", ["start"]),
        ("Primitive p;\np.start += 3;", ["start"]),
        ("const Primitive &p = a.primitives()[i], &q = b.primitives()[i];\nuse(q.start);", ["start"]),
        ("Range p = range();\nuse(p.start);", []),
        ("void f(const Primitive& p) { use(p.start); }\nvoid g(const Span& p) { use(p.start); }", ["start"]),
        ("// for (const Primitive& p : all) use(p.start)", []),
        ("for (const Primitive& p : g.primitives()) use(g.primPoints(p).size(), p.closed);", []),
        ("for (const Primitive& p : g.primitives()) use(p.count());", []),
    ]
    wrong = [text for text, fields in wanted if [field for _, field in usesIn(text)] != fields]
    two = {"a.cpp": [(1, "start"), (2, "start")]}
    if len(problemsFor(two, {"a.cpp": {"start": 1, "count": 0}})) != 1 or len(problemsFor(two, {})) != 1:
        wrong.append("a new use is refused")
    if len(problemsFor(two, {"a.cpp": {"start": 3, "count": 0}})) != 1 or problemsFor(two, {"a.cpp": {"start": 2, "count": 0}}):
        wrong.append("a use that is gone leaves the list")
    return wrong


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", default=ROOT)
    parser.add_argument("--uses", action="store_true")
    parser.add_argument("--shrink", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    options = parser.parse_args()
    if options.self_test:
        wrong = selfTest()
        for text in wrong:
            print("self-test: wrong answer for " + repr(text))
        print("self-test " + ("FAILED" if wrong else "ok"))
        return 1 if wrong else 0
    files, uses = usesUnder(options.root)
    if options.uses:
        for name in sorted(uses):
            for line, field in uses[name]:
                print("%s(%d): %s" % (name, line, field))
        return 0
    allowed = readList(options.root)
    if options.shrink:
        now = counted(uses)
        allowed = {name: {field: min(number, now.get(name, {field: 0})[field]) for field, number in fields.items()} for name, fields in allowed.items()}
        writeList(options.root, allowed)
    problems = problemsFor(uses, allowed)
    for problem in problems:
        print(problem)
    if files == 0:
        print("checkPrimitiveUses: no sources under " + options.root)
    if problems or files == 0:
        return 1
    print("checkPrimitiveUses: ok, %d files, %d uses left in %d" % (files, sum(len(found) for found in uses.values()), len(uses)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
