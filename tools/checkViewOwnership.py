"""Fails the build on a UI class that drives views without being one (docs/view-ownership-plan.md, CQ-02).

A class in include/curvy that keeps a view as a member (a pointer, a reference or a unique_ptr to a type derived from newui::View, also
inside a container member or a nested struct) must itself derive from a view, or from newui::Controller (controllers are owned by their
frame), or carry a marker on the line directly above it naming why it may:   // @ui role=dialog | session | builder | painter
Which types are views is worked out from the headers: every class that derives, directly or not, from newui's View.

Also refused, with no marker to exempt them:
- a class that is not a view or a controller keeping a Frame (a pointer or a reference) or a newui::Connections member;
- a class whose members are all static (make them free functions, or members of the class that uses them);
- a class named *Model that does not derive from newui::Model.

With --sources it also reads src/ (headers and sources alike):
- owned:   a newui::Component (a view, controller, model, frame ...) in std::unique_ptr / shared_ptr, or made with make_unique /
           make_shared: it gets an owner (addChild, createOwned) and others keep a plain pointer.
- events:  a std::function member of a Component: an event is a newui::Delegate (or a Callback when one handler returns a value),
           so listeners subscribe with connect and are dropped when either side goes.
- lambdas: a lambda capturing this (or [&] / [=]) stored in another object's onX: nothing removes it when this is freed.
- text:    a byte-by-byte std::string <-> std::wstring copy, or a local widen / narrow helper: use utf8ToWide / wideToUtf8.
- layers:  once headers and sources are in layer folders (docs/reorganize-plan.md), an include that goes up the layers
           (base < document < services < scripting < ui < app), or a newui view header below ui.
ALLOWED keys for these: the held type (owned), Class::member (events), "<file stem>: <expression>" (lambdas, text, layers).

    python tools/checkViewOwnership.py --newui <newui include/newui> --headers <include/curvy> [--sources <src>] [--stamp <file>]
    python tools/checkViewOwnership.py --self-test
    python tools/checkViewOwnership.py --hook     (Claude Code PostToolUse hook: checks the tree after an edit, reports on stderr)

The unported v1 io code (include/curvy/io, src/io) is not built and is not checked.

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
    # Added 2026-12-08 with the source rules (docs/cleanup-plan.md says which step removes each).
    "owned": {
        "AssetManagerModel",        # shared between WorkspaceController and AssetManagerPanel: the panel should own it
    },
    # Events: become Delegates (or Callbacks) together with their listeners in "lambdas".
    "events": {
        "CanvasView::isolatedUid", "CanvasView::onKeyFilter", "CanvasView::onPaintTop",
        "CodeEditorView::onCheckSyntax", "CodeEditorView::onExecuteKey", "CodeEditorView::onHistoryChanged",
        "CodeEditorView::onProblemChanged", "CodeEditorView::onSelectionChanged",
        "DocumentsController::askStopTasks", "DocumentsController::taskFinish_",
        "GraphView::getClipboard", "GraphView::setClipboard",
        "PanelsController::presentMenu",
        "SwatchStrip::onAdd", "SwatchStrip::onAddColorsInUse", "SwatchStrip::onDeletePalette", "SwatchStrip::onDeleteSwatch",
        "SwatchStrip::onDuplicatePalette", "SwatchStrip::onHeightChanged", "SwatchStrip::onImportPalette", "SwatchStrip::onMove",
        "SwatchStrip::onNewPalette", "SwatchStrip::onPaletteFromImage", "SwatchStrip::onRenamePalette", "SwatchStrip::onRenameSwatch",
        "SwatchStrip::onReplace", "SwatchStrip::onSaveToPalette", "SwatchStrip::onSelectPalette", "SwatchStrip::onSelectUsers",
        "SwatchStrip::onSetLinked", "SwatchStrip::onUse", "SwatchStrip::typed_", "SwatchStrip::yes_",
        "SwatchTiles::onAdd", "SwatchTiles::onHover", "SwatchTiles::onMenu", "SwatchTiles::onMove", "SwatchTiles::onUse",
    },
    # The targets that are plain classes the listener owns (guideDrag_, tools_, loop_, layout_, form_) cannot outlive it;
    # they still become Delegates so that the list can end empty (docs/cleanup-plan.md, step 8).
    "lambdas": {
        "assetpropertiesdialogsession: editor_->onCheckSyntax", "assetpropertiesdialogsession: editor_->onHistoryChanged",
        "canvasinputcontroller: guideDrag_->onCornerClick", "canvasinputcontroller: optionsCard_->onDismissed",
        "canvasinputcontroller: optionsCard_->onToggled", "canvasinputcontroller: perspectivePicker_->onDismissed",
        "canvasinputcontroller: tools_.onCurrentChanged",
        "colorpickercard: strip_->onHeightChanged",
        "commandscontroller: loop_.onChordPending",
        "graphcontroller: crumbs_->onNavigate", "graphcontroller: pointTable_->onHidden",
        "nodepanel: editor->onExecuteKey", "nodepanel: editor->onHistoryChanged", "nodepanel: pythonEditor_->onCheckSyntax",
        "nodepanel: swatches_->onMessage", "nodepanel: swatches_->onUse",
        "panelscontroller: layout_.onChanged",
        "scripteditorpanel: editor_->onCheckSyntax", "scripteditorpanel: editor_->onExecuteKey",
        "scripteditorpanel: editor_->onHistoryChanged", "scripteditorpanel: editor_->onProblemChanged",
        "scripteditorpanel: editor_->onSelectionChanged",
        "swatchescontroller: tab_->onContentHeightChanged", "swatchescontroller: tab_->onMessage", "swatchescontroller: tab_->onUse",
        "swatchpalettecontroller: strip_.onAdd", "swatchpalettecontroller: strip_.onAddColorsInUse",
        "swatchpalettecontroller: strip_.onDeletePalette", "swatchpalettecontroller: strip_.onDeleteSwatch",
        "swatchpalettecontroller: strip_.onDuplicatePalette", "swatchpalettecontroller: strip_.onImportPalette",
        "swatchpalettecontroller: strip_.onMove", "swatchpalettecontroller: strip_.onNewPalette",
        "swatchpalettecontroller: strip_.onPaletteFromImage", "swatchpalettecontroller: strip_.onRenamePalette",
        "swatchpalettecontroller: strip_.onRenameSwatch", "swatchpalettecontroller: strip_.onReplace",
        "swatchpalettecontroller: strip_.onSaveToPalette", "swatchpalettecontroller: strip_.onSelectPalette",
        "swatchpalettecontroller: strip_.onSelectUsers", "swatchpalettecontroller: strip_.onSetLinked",
        "swatchpalettecontroller: strip_.onUse",
        "swatchstrip: tiles_->onAdd", "swatchstrip: tiles_->onHover", "swatchstrip: tiles_->onMenu", "swatchstrip: tiles_->onMove",
        "swatchstrip: tiles_->onUse",
        "tooloptionscard: form_.onToggled",
        "tooloptionspanel: form_.onToggled",
        "workspacecontroller: canvas_->onKeyFilter", "workspacecontroller: canvas_->onPaintTop",
    },
    # All of these go in one step (docs/cleanup-plan.md, step 1).
    "text": {
        "assetmanagerpanel: narrow()", "assetmanagerpanel: text", "assetmanagerpanel: widen()",
        "assetpropertiesdialogsession: narrow()", "assetpropertiesdialogsession: text", "assetpropertiesdialogsession: widen()",
        "colorpickercard: text",
        "commandpalette: narrow()",
        "dimensionoverlay: narrowText()", "dimensionoverlay: text", "dimensionoverlay: typed",
        "keyboardpage: narrow()", "keyboardpage: text", "keyboardpage: widen()",
        "newdocumentdialogsession: narrow()", "newdocumentdialogsession: text", "newdocumentdialogsession: widen()",
        "nodepanel: text",
        "paletteimagedialogsession: narrow()", "paletteimagedialogsession: text", "paletteimagedialogsession: widen()",
        "pointtable: text",
        "rampeditorcard: narrow()", "rampeditorcard: text", "rampeditorcard: widen()",
        "settingsdialogsession: narrow()", "settingsdialogsession: text", "settingsdialogsession: widen()",
        "swatchestab: narrow()", "swatchestab: text", "swatchestab: widen()",
        "swatchstrip: initial", "swatchstrip: text",
        "tooloptionsform: narrow()", "tooloptionsform: text", "tooloptionsform: widen()",
        "tracedimensiontool: narrowText()", "tracedimensiontool: text", "tracedimensiontool: typed",
        "transformpanel: text",
    },
    "layers": set(),
}

ROLES = {"dialog", "session", "builder", "painter"}
LAYERS = ("base", "document", "services", "scripting", "ui", "app")
NEWUI_VIEW_HEADERS = {"view", "subview", "controls", "frame", "rootview", "controllers", "dialog", "textfield", "listview",
                      "scrollview", "menus", "toolframe", "popup", "tabview", "treeview", "tableview", "splitview",
                      "application", "automation"}
SKIPPED = {"io"}

EVENT = re.compile(r"^(?:mutable\s+)?std::function\s*<.*>\s+(\w+)\s*(?:=.*|\{\})?$")
SMART = re.compile(r"\b(?:std::)?(unique_ptr|shared_ptr|make_unique|make_shared)\s*<\s*(?:const\s+)?((?:\w+::)*\w+)\s*>")
FOREIGN_LAMBDA = re.compile(r"(?<![\w>.])((?!this\b)[A-Za-z_]\w*(?:\(\))?(?:(?:->|\.)[A-Za-z_]\w*(?:\(\))?)*(?:->|\.)(on[A-Z]\w*))"
                            r"\s*=\s*\[([^\]]*)\]")
BYTEWISE = re.compile(r"std::w?string\s*[({]\s*([A-Za-z_][\w.\->()]*)\.begin\(\)\s*,\s*\1\.end\(\)\s*[)}]")
LOCAL_CONVERSION = re.compile(r"^\s*(?:static\s+|inline\s+)*std::w?string\s+(widen|narrow|narrowText|widenText|toWide|toNarrow)\s*\(")
CURVY_INCLUDE = re.compile(r'^\s*#\s*include\s*"curvy/(\w+)/[\w/]+\.h"')
NEWUI_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]newui/(\w+)\.h[>"]')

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
        cls["events"] = events(code, cls, own)
    return found


def events(code, cls, own):
    """(name, line) of the class's own std::function data members (parameters, return types and nested classes left out)."""
    out = []
    for statement in statements(own):
        while LABEL.match(statement):
            statement = LABEL.sub("", statement)
        match = EVENT.match(statement)
        if match:
            name = match.group(1)
            where = re.search(r"std::function\s*<[^;]*?>\s+" + re.escape(name) + r"\b", code[cls["start"]:cls["end"]])
            out.append((name, code.count("\n", 0, cls["start"] + (where.start() if where else 0)) + 1))
    return out


def layerOf(path, roots):
    """The layer a file sits in, from the folder under include/curvy or src; None while the files are flat."""
    for root in roots:
        if not root:
            continue
        relative = os.path.relpath(path, root).replace(os.sep, "/")
        if not relative.startswith("../"):
            first = relative.split("/")[0]
            return first if first in LAYERS and "/" in relative else None
    return None


def scan(path, text, layer):
    """The source-level findings of one header or source file: (rule, key, line, message)."""
    code = stripCode(text)
    stem = os.path.splitext(os.path.basename(path))[0]
    raw = text.splitlines()
    out = []
    for n, line in enumerate(code.splitlines(), 1):
        for match in SMART.finditer(line):
            out.append(("owned?", match.group(2).split("::")[-1], n, match.group(1)))
        for match in FOREIGN_LAMBDA.finditer(line):
            if re.search(r"\bthis\b|^\s*[&=]", match.group(3)):
                out.append(("lambdas", f"{stem}: {match.group(1)}", n,
                            f"`{match.group(1)} = [{match.group(3).strip()}]` stores a lambda that can outlive what it captures: make "
                            f"{match.group(2)} a newui::Delegate and subscribe with connect"))
        for match in BYTEWISE.finditer(line):
            out.append(("text", f"{stem}: {match.group(1)}", n,
                        f"byte-by-byte string conversion of `{match.group(1)}` garbles non-ASCII text: use utf8ToWide / wideToUtf8 "
                        f"(curvy/utf8.h)"))
        match = LOCAL_CONVERSION.match(line)
        if match and not line.rstrip().endswith(";") and not re.search(r"utf8ToWide|wideToUtf8", "\n".join(code.splitlines()[n - 1:n + 4])):
            out.append(("text", f"{stem}: {match.group(1)}()", n,
                        f"local `{match.group(1)}` helper: use utf8ToWide / wideToUtf8 (curvy/utf8.h)"))
        if layer is not None and n <= len(raw):
            match = CURVY_INCLUDE.match(raw[n - 1])
            if match and match.group(1) in LAYERS and LAYERS.index(match.group(1)) > LAYERS.index(layer):
                target = raw[n - 1].split('"')[1]
                out.append(("layers", f"{stem}: {target}", n,
                            f"{layer} includes {target} from {match.group(1)}, a layer above it: move the shared part down, or reach up "
                            f"through a host or a Delegate (docs/reorganize-plan.md)"))
            match = NEWUI_INCLUDE.match(raw[n - 1])
            if match and match.group(1) in NEWUI_VIEW_HEADERS and LAYERS.index(layer) < LAYERS.index("ui"):
                out.append(("layers", f"{stem}: newui/{match.group(1)}.h", n, f"{layer} includes newui/{match.group(1)}.h: views belong in ui"))
    return out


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


def headers(folder, recursive, extensions=(".h",)):
    for root, dirs, files in os.walk(folder):
        dirs[:] = sorted(d for d in dirs if not (root == folder and d in SKIPPED))
        for name in sorted(files):
            if name.endswith(extensions):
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


RULES = ("views", "frame", "static", "model", "owned", "events", "lambdas", "text", "layers")
SOURCE_RULES = ("owned", "lambdas", "text", "layers")


def check(newui_classes, curvy_classes, allowed, files=(), sources_read=True):
    """`allowed`: rule -> the names still let through for it (RULES). `files`: (path, text, layer) of every curvy header and
    source to scan line by line. Without the sources, SOURCE_RULES are not judged complete, so their ALLOWED entries are not
    reported as stale."""
    everything = newui_classes + curvy_classes
    views = descendants(everything, {"View"})
    controllers = descendants(everything, {"Controller"})
    frames = descendants(everything, {"Frame"})
    models = descendants(everything, {"Model"})
    components = descendants(everything, {"Component"})
    problems = []
    breaking = {rule: set() for rule in RULES}

    def report(rule, cls, text):
        breaking[rule].add(cls["name"])
        if cls["name"] not in allowed.get(rule, set()):
            problems.append(f"{cls['file']}:{cls['line']}: {cls['name']} {text}")

    def reportKey(rule, key, where, text):
        breaking[rule].add(key)
        if key not in allowed.get(rule, set()):
            problems.append(f"{where}: {text}")

    for path, text, layer in files:
        for rule, key, line, message in scan(path, text, layer):
            if rule == "owned?":
                if key in components:
                    reportKey("owned", key, f"{path}:{line}", f"{key} is a newui::Component in std::{message}: give it an owner "
                                                               f"(addChild, createOwned) and keep a plain pointer")
                continue
            reportKey(rule, key, f"{path}:{line}", message)
    for cls in curvy_classes:
        if cls["name"] in components:
            for name, line in cls["events"]:
                reportKey("events", f"{cls['name']}::{name}", f"{cls['file']}:{line}",
                          f"{cls['name']}::{name} is a std::function event: make it a newui::Delegate (or a Callback when one handler "
                          f"returns a value) so listeners subscribe with connect")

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
        if rule in SOURCE_RULES and not sources_read:
            continue
        for name in sorted(allowed.get(rule, set()) - breaking[rule]):
            problems.append(f"{name} is in ALLOWED['{rule}'] in tools/checkViewOwnership.py but no longer breaks that rule: take it out")
    return problems


def selfTest():
    newui = parse("newui.h", "class View : public Component {};\nclass SubView : public View {};\nclass Label : public SubView {};\nclass Controller {};\n"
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
    # The rules that read every file: (title, path, source, layer, the texts expected in the problems).
    files = [
        ("an event on a view", "t.h", "class V : public newui::SubView {\npublic:\n  std::function<void(int)> onDone;\n"
                                      "  std::function<bool()> filter_ = nullptr;\n};\n", None, ["V::onDone", "V::filter_"]),
        ("a std::function in a plain struct", "t.h", "struct Row {\n  std::function<void()> run;\n};\n", None, []),
        ("a std::function parameter or result", "t.h", "class W : public newui::SubView {\npublic:\n  void set(std::function<void()> f = {});\n"
                                                        "  std::function<void()> make() const;\n};\n", None, []),
        ("a model in a shared_ptr", "t.cpp", "void f() {\n  auto m = std::make_shared<GoodModel>();\n  std::unique_ptr<int> n;\n}\n",
         None, ["GoodModel"]),
        ("a lambda stored in another object's event", "t.cpp",
         "void A::f() {\n  strip_->onUse = [this](int i) { use(i); };\n  option.get = [this]() { return 1; };\n"
         "  onLocal = [this]() {};\n  other.onDone = [](int) {};\n}\n", None, ["strip_->onUse"]),
        ("a byte-wise conversion", "t.cpp", "std::wstring w(const std::string& name) {\n  return std::wstring(name.begin(), name.end());\n}\n",
         None, ["`name`"]),
        ("a local widen helper", "t.cpp", "static std::wstring widen(const std::string& s) {\n  std::wstring out;\n  return out;\n}\n",
         None, ["local `widen`"]),
        ("a widen that forwards to utf8", "t.cpp", "static std::wstring widen(const std::string& s) {\n  return utf8ToWide(s);\n}\n",
         None, []),
        ("an include up the layers", "include/curvy/document/t.h",
         '#include "curvy/base/units.h"\n#include "curvy/ui/canvas/canvasview.h"\n#include <newui/subview.h>\n#include <newui/delegate.h>\n',
         "document", ["curvy/ui/canvas/canvasview.h", "newui/subview.h"]),
        ("ui may include views, not app", "src/ui/t.cpp", '#include "curvy/app/x.h"\n#include <newui/subview.h>\n', "ui", ["curvy/app/x.h"]),
        ("flat files have no layer", "t.cpp", '#include "curvy/ui/canvas/canvasview.h"\n', None, []),
    ]
    model = parse("m.h", "class GoodModel : public newui::Model {};\n")
    for title, path, source, layer, expected in files:
        classes = (parse(path, source) if path.endswith(".h") else []) + model
        problems = check(newui, classes, {}, [(path, source, layer)])
        if len(problems) != len(expected) or any(e not in p for e, p in zip(expected, problems)):
            print(f"self-test FAILED: {title}: {problems}")
            failed += 1
    unread = check(newui, [], {"lambdas": {"x: y->onZ"}}, [], sources_read=False)
    if unread:
        print(f"self-test FAILED: without the sources a source rule's entries are not stale: {unread}")
        failed += 1
    return failed == 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--newui")
    parser.add_argument("--headers")
    parser.add_argument("--sources")
    parser.add_argument("--stamp")
    parser.add_argument("--self-test", action="store_true")
    parser.add_argument("--hook", action="store_true")
    args = parser.parse_args()
    if args.hook:
        import json
        try:
            edited = json.load(sys.stdin).get("tool_input", {}).get("file_path", "")
        except ValueError:
            return 0
        if not edited.endswith((".h", ".cpp")):
            return 0
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        args.newui = os.path.join(root, "3rdparty", "newui", "include", "newui")
        args.headers = os.path.join(root, "include", "curvy")
        args.sources = os.path.join(root, "src")
        if not os.path.isdir(args.newui):
            return 0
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
    files = []
    for path in headers(args.headers, True):
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
        curvy_classes += parse(path, text)
        files.append((path, text, layerOf(path, (args.headers, args.sources))))
    if args.sources:
        for path in headers(args.sources, True, (".cpp", ".h")):
            with open(path, encoding="utf-8", errors="replace") as f:
                files.append((path, f.read(), layerOf(path, (args.headers, args.sources))))
    problems = check(newui_classes, curvy_classes, ALLOWED, files, bool(args.sources))
    out = sys.stderr if args.hook else sys.stdout
    for problem in problems:
        print(f"error: {problem}", file=out)
    if problems:
        if args.hook:
            print("Fix the design rather than adding to ALLOWED (CLAUDE.md, 'UI classes are views').", file=sys.stderr)
            return 2
        return 1
    if args.stamp:
        with open(args.stamp, "w") as f:
            f.write("ok\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
