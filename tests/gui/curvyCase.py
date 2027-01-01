r"""The vocabulary shared by curvy's GUI test suites (real mouse and keyboard through newui's automation pipe)."""
import os
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from newui_guitest import AppTestCase

FAILURES = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "out", "guiFailures")
WAIT_SECONDS = 10.0                                                # the harness default is 30; a stale test should fail fast


class CurvyCase(AppTestCase):
    def launch(self):
        return newui_guitest.App(newui_guitest.testing.Settings.exe or self.exe, ("--settings", self.settings_file), cwd=newui_guitest.testing.Settings.cwd)

    # The default window is too short for every panel of the right dock to show at once (the lower ones fall below the window), so a suite
    # that works in the script panels puts them on top and starts the other panels collapsed.
    # The Select by panel is hidden here too: one more title row is enough to push the console's input off the bottom of the short window.
    # So is the Outline, which starts open (test_curvy_outline.py shows it with settings of its own), and the Anim Layers panel
    # (test_curvy_animlayers.py shows it).
    # The default window (1360 x 860) ends above the lower panel buttons; a taller one keeps them on the window, so a click lands on the app.
    TALL_WINDOW = "window: { x: 40, y: 40, width: 1360, height: 1200 }, "
    SCRIPT_PANELS_SETTINGS = "{ " + TALL_WINDOW + "panels: { pyeditor: {}, pyconsole: {}, document: { collapsed: true }, node: { collapsed: true }, transform: { collapsed: true }, toolOptions: { hidden: true }, select: { hidden: true }, assets: { collapsed: true }, outline: { hidden: true }, animLayers: { hidden: true } } }"

    def make_settings_file(self, text=""):
        self._settings_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._settings_dir.cleanup)
        self.settings_file = os.path.join(self._settings_dir.name, "settings.json5")
        if text:
            with open(self.settings_file, "w") as f:
                f.write(text)

    def setUp(self):
        # A settings file of its own per test (the app keeps the editor's scratch.py next to it), so nothing a test saves or types reaches
        # another test or the user's own settings. A suite that made its own file before calling this keeps it.
        if getattr(self, "settings_file", None) is None:
            self.make_settings_file()

        original = newui_guitest.App.wait_until
        self.addCleanup(setattr, newui_guitest.App, "wait_until", original)
        newui_guitest.App.wait_until = lambda app, cond, what="the condition", timeout=WAIT_SECONDS, **kw: original(app, cond, what, timeout, **kw)
        super().setUp()
        self.addCleanup(self.keep_what_failed)                      # runs before the app is closed

    def keep_what_failed(self):
        """After a failure: a picture of the window, and a text file with what the app says of itself, in out/guiFailures."""
        result = getattr(self._outcome, "result", None)             # unittest has no public way to ask a test whether it failed
        if result is None or all(test is not self for test, _ in result.failures + result.errors):
            return
        os.makedirs(FAILURES, exist_ok=True)
        path = os.path.join(FAILURES, "%s-%s" % (time.strftime("%m%d-%H%M%S"), self.id().split(".", 1)[-1]))
        said = []
        for what, ask in (("picture", lambda: self.app.ask("screenshot", timeout=5.0, name="rootview", path=path + ".bmp") and path + ".bmp"),
                          ("tool", self.hint_tool), ("hint", self.hint_keys), ("focus", self.app.focused_name), ("pointer", self.app.pointer),
                          ("console", lambda: self.app.text_of("pyConsoleOutput"))):
            try:
                said.append("%s: %s" % (what, ask()))
            except Exception as error:                              # the app may be gone, or a native dialog may be up
                said.append("%s: not known (%s)" % (what, error))
                break                                               # the rest would wait as long
        with open(path + ".txt", "w", encoding="utf-8") as f:
            f.write("\n".join(said) + "\n")
        print("kept: %s.txt" % path, flush=True)

    def wait_script_done(self, timeout=WAIT_SECONDS):
        """Scripts run in the background: the console shows 'running...' until the result arrives."""
        self.app.wait_until(lambda: "running..." not in self.app.text_of("pyConsoleOutput"), "the script to finish", timeout)
        self.app.wait_idle()

    def press_alt_f4(self):
        """Alt+F4 to the app's main window (key_raw refuses it if the app is not in front: a stray one once closed Visual Studio)."""
        self.app.bring_to_front()
        self.app.key_raw("alt+f4")

    def ring_open(self):
        return self.app.find("radialMenu").visible

    def hint_tool(self):
        return self.app.prop("hintTool", "text")

    def hint_keys(self):
        return self.app.prop("hintKeys", "text")

    def focus_canvas(self):
        self.app.click("canvas")

    def tap_space(self):
        self.app.key("space")
        self.app.wait_until(self.ring_open, "the ring to open")

    def new_a4(self):
        self.focus_canvas()
        self.tap_space()
        self.app.key("2")                                          # the New ring's second slot
        self.app.wait_until(lambda: self.hint_tool() == "Select", "a document to open")

    def toggle_properties(self):
        """Shows or hides the right dock through the View ring (the top bar's Panels button opens a native menu that blocks). It needs a
        document open and nothing selected, with the pointer on the pasteboard so the Document ring comes up."""
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))
        self.tap_space()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: View", "the View ring")
        self.app.key("p")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")

    # The top bar's drop-downs (editMenuButton, viewButton, panelsButton, scriptsButton) are native popup menus: the app reports their lines while one is
    # up. A line's text may carry its key after a tab ("Graph\tTab"); these match on the text before it.
    @staticmethod
    def menu_label(entry):
        return entry.text.split("\t")[0]

    def open_top_menu(self, button):
        """Opens a top bar drop-down and returns its lines; close it with Escape or by choosing a line."""
        self.app.click(button, settle=False)
        return self.app.wait_until(self.app._popup_entries, "the %s menu to open" % button)

    def choose_in_menu(self, label):
        """Clicks a line of the popup menu that is open now."""
        entry = self.app.wait_until(lambda: next((e for e in (self.app._popup_entries() or []) if self.menu_label(e) == label), None),
                                    "the menu to offer " + label)
        self.app.click_at(entry.box.center, False, False)
        if not entry.has_submenu:
            self.app.wait_until(lambda: self.app._popup_entries() is None, "the menu to close after a click on " + label)
        self.app.wait_idle()

    def choose_from(self, button, label):
        """Opens a top bar drop-down and picks one of its lines."""
        self.app.click(button, settle=False)
        self.choose_in_menu(label)

    def toggle_graph(self):
        self.choose_from("viewButton", "Graph")

    def graph_shown(self):
        return self.app.find("graphView").visible                    # the overlay; graphNodes keeps its own flag while it hides

    def set_graph_shown(self, shown):
        """View > Graph, unless it is so already."""
        if self.graph_shown() != shown:
            self.toggle_graph()
        self.app.wait_until(lambda: self.graph_shown() == shown, "the graph to " + ("show" if shown else "hide"))
        self.app.wait_idle()

    def toggle_timeline(self):
        self.choose_from("viewButton", "Timeline")
