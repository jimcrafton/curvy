"""Fails the build on a UI class that drives views without being one (docs/view-ownership-plan.md, CQ-02).

A class in include/curvy that keeps a view as a member (a pointer, a reference or a unique_ptr to a type derived from newui::View, also
inside a container member or a nested struct) must itself derive from a view, or from newui::Controller (controllers are owned by their
frame), or carry a marker on the line directly above it naming why it may:   // @ui role=dialog | session | builder | painter
Which types are views is worked out from the headers: every class that derives, directly or not, from newui's View.

Also refused, with no marker to exempt them:
- a class that is not a view or a controller keeping a Frame (a pointer or a reference) or a newui::Connections member;
- a class whose members are all static (make them free functions, or members of the class that uses them);
- a class named *Model that does not derive from newui::Model.

    python tools/checkViewOwnership.py --newui <newui include/newui> --headers <include/curvy> [--stamp <file>]
    python tools/checkViewOwnership.py --self-test

Classes not yet fixed are in ALLOWED; the plan's steps remove them one by one and the list must end empty. A class in ALLOWED
that no longer breaks the rule is an error too, so the list cannot go stale.
"""
import argparse
import os
import re
import sys

ALLOWED = {
    "views": {
        "TimelineView",
        "ToolOptionsCard",
        "PerspectivePicker",
        "SwatchesTab",
        "GeneratorPreviewStrip",
        "PointTable",
        "GraphCrumbs",
        "KeyboardPage",
        # Found by this check (2026-12-02), not yet decided (docs/view-ownership-plan.md, "Found by the check").
        "Session",                  # the asset properties, new document, palette from image and settings dialog sessions
        "CommandPaletteSession",
        "DimensionOverlay",
        "TraceDimensionTool",
        "GuideDrag",
        "SwatchPaletteController",
        "ToolOptionsForm",
    },
    # The same classes as above (a Connections member); each comes out with its step.
    "frame": {
        "DimensionOverlay",
        "GeneratorPreviewStrip",
        "GraphCrumbs",
        "PerspectivePicker",
        "PointTable",
        "SwatchesTab",
        "ToolOptionsCard",
        "ToolOptionsForm",
        "TraceDimensionTool",
    },
    # Found when the rule was added (2026-12-02), not yet decided (docs/view-ownership-plan.md, "Classes with only static members").
    "static": {
        # dialogs: a static run() that shows the window
        "AssetPropertiesDialog",
        "CommandPalette",
        "NewDocumentDialog",
        "PaletteImageDialog",
        "SettingsDialog",
        # painters and layout helpers
        "GraphOverlayChrome",
        "RadialLayout",
        "RampPainter",
        "Rulers",
        "TimelineCurves",
        # geometry, units and data helpers
        "BlendModes",
        "CurveFit",
        "DefaultPalette",
        "ObjectTree",
        "ScatterShapes",
        "SizeText",
        "StrokeProxy",
        "SwatchImport",
        "SwatchLinks",
        "TestStrokes",
        "TraceDimensions",
        "Units",
        "UserAssetLibrary",
    },
    "model": set(),
}

ROLES = {"dialog", "session", "builder", "painter"}

HEAD = re.compile(r"\b(class|struct)\s+(?:[A-Z_]+\s+)?(\w+)\s*(?:final\s*)?(?::\s*([^{;()]+))?\{")
MARKER = re.compile(r"//\s*@ui\s+role=(\w+)")
MEMBER = re.compile(r"(?:\b(?:\w+::)*)(\w+)\s*(?:<[^;{}()]*>)?\s*[*&]\s*(\w+_)\s*(?:=[^;]*)?;")
OWNED = re.compile(r"unique_ptr\s*<\s*(?:\w+::)*(\w+)\s*>\s*(\w+_)")
# A plain struct's fields have bare names (CLAUDE.md), so inside a nested struct any name counts.
FIELD = re.compile(r"(?:\b(?:\w+::)*)(\w+)\s*(?:<[^;{}()]*>)?\s*[*&]\s*(\w+)\s*(?:=[^;]*)?;")
CONTAINER = re.compile(r"\b(?:\w+::)*\w+\s*<(?P<args>[^;{}()]*)>\s*(?P<name>\w+_)\s*(?:=[^;]*|\{[^;]*\})?;")
POINTED = re.compile(r"(?:\w+::)*(\w+)\s*\*|unique_ptr\s*<\s*(?:\w+::)*(\w+)")
CONNECTIONS = re.compile(r"\b(?:\w+::)*Connections\s+(\w+_)\s*(?:\{\s*\})?;")
LABEL = re.compile(r"^(?:public|protected|private)\s*:\s*")


def stripCode(text):
    """Blanks comments and string literals, keeping the length and the line breaks (so offsets and line numbers hold)."""
    def blank(match):
        return re.sub(r"[^\n]", " ", match.group(0))
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', blank, text, flags=re.S)


def matchingBrace(code, open_at):
    depth = 0
    for i in range(open_at, len(code)):
        if code[i] == "{":
            depth += 1
        elif code[i] == "}":
            depth -= 1
            if depth == 0:
                return i
    return len(code) - 1


def bases(text):
    out = []
    if not text:
        return out
    for part in re.sub(r"<[^<>]*>", "", text).split(","):
        words = [w for w in part.replace("::", " ").split() if w not in ("public", "protected", "private", "virtual")]
        if words:
            out.append(words[-1])
    return out


def parse(path, text):
    """The classes of one header: name, bases, line, marker role, and its own members (nested classes' bodies left out)."""
    code = stripCode(text)
    raw_lines = text.splitlines()
    found = []
    for match in HEAD.finditer(code):
        open_at = match.end() - 1
        found.append({"name": match.group(2), "bases": bases(match.group(3)), "start": open_at, "end": matchingBrace(code, open_at),
                      "line": code.count("\n", 0, match.start()) + 1, "file": path})
    for cls in found:
        line = cls["line"]
        above = raw_lines[line - 2] if line >= 2 else ""
        marker = MARKER.search(above)
        cls["role"] = marker.group(1) if marker else None
        cls["own"] = ownBody(code, cls, found)
    for cls in found:
        own = cls["own"]
        cls["members"] = [(m.group(1), m.group(2)) for m in MEMBER.finditer(own)]
        cls["members"] += [(m.group(1), m.group(2)) for m in OWNED.finditer(own)]
        for m in CONTAINER.finditer(own):
            for pointed in POINTED.finditer(m.group("args")):
                cls["members"].append((pointed.group(1) or pointed.group(2), m.group("name") + " (in a container)"))
        for other in found:
            if other is not cls and other["start"] > cls["start"] and other["end"] < cls["end"] and not other["bases"]:
                for m in FIELD.finditer(other["own"]):
                    cls["members"].append((m.group(1), f"{other['name']}::{m.group(2)} (in a nested struct)"))
        cls["connections"] = [m.group(1) for m in CONNECTIONS.finditer(own)]
        cls["staticOnly"] = staticOnly(cls["name"], own)
    return found


def ownBody(code, cls, found):
    """The class's body with the bodies of the classes nested in it blanked."""
    body = list(code[cls["start"] + 1:cls["end"]])
    for other in found:
        if other is not cls and other["start"] > cls["start"] and other["end"] < cls["end"]:
            for i in range(other["start"] - cls["start"] - 1, other["end"] - cls["start"]):
                if 0 <= i < len(body):
                    body[i] = " "
    return "".join(body)


def statements(own):
    """The top-level declarations of a class body: split at ';' and after a '{...}' block (an inline function body)."""
    out = []
    current = []
    depth = 0
    for ch in own:
        if depth == 0 and ch == ";":
            out.append("".join(current))
            current = []
            continue
        if ch == "{":
            if depth == 0:
                out.append("".join(current) + "{}")
                current = []
            depth += 1
            continue
        if ch == "}":
            depth -= 1
            continue
        if depth == 0:
            current.append(ch)
    out.append("".join(current))
    return [s for s in (" ".join(t.split()) for t in out) if s]


def staticOnly(name, own):
    """True when every declaration is static (constructors that are deleted or defaulted aside), and there is a static function."""
    functions = 0
    for statement in statements(own):
        statement = LABEL.sub("", statement)
        while LABEL.match(statement):
            statement = LABEL.sub("", statement)
        statement = re.sub(r"^template\s*<[^>]*>\s*", "", statement)
        if not statement or statement.startswith(("using ", "typedef ", "friend ", "enum ", "struct ", "class ")):
            continue
        if re.match(rf"~?{name}\s*\(", statement) and re.search(r"=\s*(delete|default)", statement):
            continue
        if not statement.startswith("static "):
            return False
        if "(" in statement:
            functions += 1
    return functions > 0


def headers(folder, recursive):
    for root, dirs, files in os.walk(folder):
        for name in sorted(files):
            if name.endswith(".h"):
                yield os.path.join(root, name)
        if not recursive:
            break


def descendants(classes, roots):
    """Names deriving from any of `roots`, directly or not (roots included)."""
    result = set(roots)
    changed = True
    while changed:
        changed = False
        for cls in classes:
            if cls["name"] not in result and any(b in result for b in cls["bases"]):
                result.add(cls["name"])
                changed = True
    return result


RULES = ("views", "frame", "static", "model")


def check(newui_classes, curvy_classes, allowed):
    """`allowed`: rule -> the class names still let through for it (RULES)."""
    everything = newui_classes + curvy_classes
    views = descendants(everything, {"View"})
    controllers = descendants(everything, {"Controller"})
    frames = descendants(everything, {"Frame"})
    models = descendants(everything, {"Model"})
    problems = []
    breaking = {rule: set() for rule in RULES}

    def report(rule, cls, text):
        breaking[rule].add(cls["name"])
        if cls["name"] not in allowed.get(rule, set()):
            problems.append(f"{cls['file']}:{cls['line']}: {cls['name']} {text}")

    for cls in curvy_classes:
        isView = cls["name"] in views or cls["name"] in controllers
        held = sorted({f"{member} ({kind})" for kind, member in cls["members"] if kind in views})
        if held and not isView:
            if cls["role"] is not None:
                if cls["role"] not in ROLES:
                    problems.append(f"{cls['file']}:{cls['line']}: {cls['name']}: unknown @ui role '{cls['role']}' (one of {sorted(ROLES)})")
            else:
                report("views", cls, f"keeps views ({', '.join(held)}) but is not a view: derive it from newui::SubView (or Panel) and load "
                                     f"its content as its own child (docs/view-ownership-plan.md)")
        kept = sorted({f"{member} ({kind})" for kind, member in cls["members"] if kind in frames})
        kept += [f"{name} (Connections)" for name in cls["connections"]]
        if kept and not isView:
            report("frame", cls, f"keeps {', '.join(kept)} but is not a view or a controller: subscribe with Component::connect from "
                                 f"the view or controller the work belongs to (docs/view-ownership-plan.md)")
        if cls["staticOnly"]:
            report("static", cls, "has only static members: make them free functions, or members of the class that uses them")
        if cls["name"].endswith("Model") and cls["name"] not in models:
            report("model", cls, "is named a model but does not derive from newui::Model: derive it and fire onChanged, or rename it")
    for rule in RULES:
        for name in sorted(allowed.get(rule, set()) - breaking[rule]):
            problems.append(f"{name} is in ALLOWED['{rule}'] in tools/checkViewOwnership.py but no longer breaks that rule: take it out")
    return problems


def selfTest():
    newui = parse("newui.h", "class View {};\nclass SubView : public View {};\nclass Label : public SubView {};\nclass Controller {};\n"
                             "class Component {};\nclass Frame : public Component {};\nclass Model : public Component {};\n")
    cases = {
        "views in a nested struct": ("class Docks {\n  struct Part {\n    newui::Label* label = nullptr;\n  };\n  Part parts_[4];\n};\n",
                                     ["Docks"]),
        "views in a container": ("class Chips {\n  std::vector<newui::SubView*> chips_;\n};\n", ["Chips"]),
        "owned views in a container": ("class Rows {\n  std::map<std::string, std::unique_ptr<Label>> rows_;\n};\n", ["Rows"]),
        "a container of plain values": ("class Plain {\n  std::vector<int> values_;\n  std::map<std::string, double> named_;\n};\n", []),
        "a frame kept by a plain class": ("class Wrap {\n  newui::Frame& frame_;\n};\n", ["Wrap"]),
        "a Connections member": ("class Hooks {\n  newui::Connections connections_;\n};\n", ["Hooks"]),
        "a controller keeping its frame": ("class C2 : public newui::Controller {\n  newui::Frame& frame_;\n};\n", []),
        "static functions only": ("class Menus {\npublic:\n  static int a();\n  static void b(int x) { (void)x; }\n"
                                  "  static constexpr int kMax = 3;\n  Menus() = delete;\n};\n", ["Menus"]),
        "a static and a member function": ("class Mixed {\npublic:\n  static int a();\n  void b();\n};\n", []),
        "static constants only": ("class Limits {\npublic:\n  static constexpr int kMax = 3;\n};\n", []),
        "a member template is not static": ("class T1 {\n  static int a();\n  template <typename T>\n  T* find() const { return nullptr; }\n};\n",
                                            []),
        "a model that is not a newui::Model": ("class ThingModel {\n  int x_ = 0;\n};\n", ["ThingModel"]),
        "a newui::Model": ("class GoodModel : public newui::Model {\n  int x_ = 0;\n};\n", []),
        "a wrapper holding a loaded view": ("class Card {\n  newui::SubView* card_ = nullptr;\n};\n", ["Card"]),
        "a reference to its parent": ("class Strip {\n  newui::SubView& parent_;\n};\n", ["Strip"]),
        "owning a view in a unique_ptr": ("class Owner {\n  std::unique_ptr<newui::Label> label_;\n};\n", ["Owner"]),
        "a view": ("class Panel : public newui::SubView {\n  newui::Label* title_ = nullptr;\n};\n", []),
        "a view through a curvy base": ("class P : public newui::SubView {};\nclass Q : public P {\n  Label* l_;\n};\n", []),
        "a controller": ("class Ctl : public newui::Controller {\n  newui::SubView* v_;\n};\n", []),
        "a marked dialog": ("// @ui role=dialog\nclass Dlg {\n  newui::Label* l_;\n};\n", []),
        "an unknown role": ("// @ui role=helper\nclass H {\n  newui::Label* l_;\n};\n", ["unknown"]),
        "locals and parameters": ("class Free {\n  void f(newui::SubView& parent) { newui::View* found = nullptr; }\n};\n", []),
        "a nested struct's members are its own": ("class Outer {\n  struct In {\n    int x;\n  };\n  int y_;\n};\n", []),
        "a comment is not a member": ("class C {\n  // newui::SubView* old_;\n};\n", []),
    }
    failed = 0
    for title, (source, expected) in cases.items():
        problems = check(newui, parse("t.h", source), {})
        if len(problems) != len(expected) or any(e not in p for e, p in zip(expected, problems)):
            print(f"self-test FAILED: {title}: {problems}")
            failed += 1
    stale = check(newui, parse("t.h", "class Fine {};\n"), {"views": {"Fine"}})
    if len(stale) != 1 or "no longer breaks" not in stale[0]:
        print(f"self-test FAILED: a stale ALLOWED entry: {stale}")
        failed += 1
    other = check(newui, parse("t.h", "class Both {\n  static int a();\n};\n"), {"views": {"Both"}})
    if not any("only static" in p for p in other):
        print(f"self-test FAILED: an entry for one rule must not let a class through another: {other}")
        failed += 1
    return failed == 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--newui")
    parser.add_argument("--headers")
    parser.add_argument("--stamp")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if not selfTest():
        return 2
    if args.self_test:
        print("checkViewOwnership: self-test passed")
        return 0
    if not args.newui or not args.headers:
        parser.error("--newui and --headers are needed")
    newui_classes = []
    for path in headers(args.newui, True):
        with open(path, encoding="utf-8", errors="replace") as f:
            newui_classes += parse(path, f.read())
    curvy_classes = []
    for path in headers(args.headers, False):
        with open(path, encoding="utf-8", errors="replace") as f:
            curvy_classes += parse(path, f.read())
    problems = check(newui_classes, curvy_classes, ALLOWED)
    for problem in problems:
        print(f"error: {problem}")
    if problems:
        return 1
    if args.stamp:
        with open(args.stamp, "w") as f:
            f.write("ok\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
