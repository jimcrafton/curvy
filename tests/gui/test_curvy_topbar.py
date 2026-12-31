r"""GUI check of the top bar (docs/shell-plan.md S1) with the real mouse and keyboard: the View, Panels and Scripts drop-downs open under their
buttons, a ticked line toggles what it names, Escape closes each; the logo opens the About card and Escape closes it.
The drop-downs are native popups; the app reports their lines while one is open.

    python tests\gui\test_curvy_topbar.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_keyboard import KeyboardCase


class TopBar(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()

    def lines(self, button):
        self.button_box = self.app.find(button)                       # while a native menu is up the app answers only popupMenu
        entries = self.open_top_menu(button)
        return {self.menu_label(e): e.checked for e in entries if not e.separator}

    def escape_closes_the_menu(self):
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.app._popup_entries() is None, "the menu to close")
        self.app.wait_idle()

    def under(self):
        """The menu that lines() opened sits under its button."""
        entries = self.app.wait_until(self.app._popup_entries, "the menu")
        box, first = self.button_box, entries[0].box
        self.assertGreaterEqual(first.y, box.y + box.h - 2, "below the button")
        self.assertLess(abs(first.x - box.x), 400, "beside the button")

    def in_dock(self, name):
        try:
            r, dock = self.app.find(name), self.app.find("rightArea")
        except newui_guitest.GuiTestError:
            return False
        return r.visible and r.w > 0 and r.h > 0 and dock.x <= r.x < dock.x + dock.w

    def graph_shown(self):
        return self.app.find("graphView").visible                    # the overlay; graphNodes keeps its own flag while it hides

    def test_the_view_menu_ticks_the_graph_and_toggles_it(self):
        lines = self.lines("viewButton")
        self.under()
        self.escape_closes_the_menu()
        self.assertEqual(["Draw workspace", "Animate workspace", "Toolbox", "Graph", "Timeline", "Fit artboard", "Fit all artboards",
                          "Next artboard", "Previous artboard", "Snap to artwork", "Smart guides", "Show grid", "Snap to grid", "Camera view", "Focus tool",
                          "Effects in Camera view", "Preview motion blur", "Show parallax", "New camera"], list(lines))
        self.assertFalse(lines["Graph"])
        self.toggle_graph()
        self.app.wait_until(self.graph_shown, "the graph to show")
        self.assertTrue(self.lines("viewButton")["Graph"])
        self.choose_in_menu("Graph")
        self.app.wait_until(lambda: not self.graph_shown(), "the graph to hide")

    def test_the_panels_menu_hides_a_panel_and_shows_it_again(self):
        lines = self.lines("panelsButton")
        self.under()
        self.escape_closes_the_menu()
        self.assertTrue(lines["Python Console"], lines)
        self.assertIn("Reset panel layout", lines)
        self.assertTrue(self.in_dock("pyconsole"))
        self.choose_from("panelsButton", "Python Console")
        self.app.wait_until(lambda: not self.in_dock("pyconsole"), "the console to go")
        self.assertFalse(self.lines("panelsButton")["Python Console"])
        self.choose_in_menu("Python Console")
        self.app.wait_until(lambda: self.in_dock("pyconsole"), "the console to come back")

    def test_a_panel_shown_from_the_menu_is_scrolled_into_view(self):
        self.choose_from("panelsButton", "Xsheet")
        self.app.wait_until(lambda: not self.in_dock("xsheet"), "the Xsheet panel to go")
        self.choose_from("panelsButton", "Xsheet")
        self.app.wait_until(lambda: self.in_dock("xsheet"), "the Xsheet panel to come back")
        self.app.wait_idle()
        panel, dock = self.app.find("xsheet"), self.app.find("rightArea")
        self.assertGreaterEqual(panel.y, dock.y)
        self.assertLessEqual(panel.y + min(panel.h, dock.h - 40), dock.y + dock.h)

    def test_reset_panel_layout_brings_a_hidden_panel_back(self):
        self.choose_from("panelsButton", "Node")
        self.app.wait_until(lambda: not self.in_dock("node"), "the Node panel to go")
        self.choose_from("panelsButton", "Reset panel layout")
        self.app.wait_until(lambda: self.in_dock("node"), "the Node panel to come back")

    def test_the_scripts_menu_ticks_the_console_and_toggles_it(self):
        lines = self.lines("scriptsButton")
        self.under()
        self.escape_closes_the_menu()
        for label in ("Run script...", "Script editor", "Console", "Open scripts folder"):
            self.assertIn(label, lines)
        self.assertTrue(lines["Console"])
        self.choose_from("scriptsButton", "Console")
        self.app.wait_until(lambda: not self.in_dock("pyconsole"), "the console to go")
        self.assertFalse(self.lines("scriptsButton")["Console"])
        self.choose_in_menu("Console")
        self.app.wait_until(lambda: self.in_dock("pyconsole"), "the console to come back")

    def test_a_script_run_from_the_menu_comes_first_next_time(self):
        self.choose_from("scriptsButton", "shapes (sample)")
        self.wait_script_done()
        entries = [e for e in self.open_top_menu("scriptsButton") if not e.separator]
        self.escape_closes_the_menu()
        self.assertEqual("shapes (recent)", self.menu_label(entries[0]))

    def test_the_logo_opens_the_about_card_and_escape_closes_it(self):
        self.assertFalse(self.app.find("aboutCard").visible)
        self.app.click("appLogo")
        self.app.wait_until(lambda: self.app.find("aboutCard").visible, "the About card")
        self.assertTrue(self.app.prop("versionValue", "text"))
        self.assertIn("MB", self.app.prop("appMemoryValue", "text"))
        self.assertIn(" / ", self.app.prop("undoValue", "text"))
        self.assertIn(" / ", self.app.prop("shapesValue", "text"))
        self.app.key_raw("escape")
        self.app.wait_until(lambda: not self.app.find("aboutCard").visible, "the card to close")

    def test_the_about_cards_close_button_closes_it(self):
        self.app.click("appLogo")
        self.app.wait_until(lambda: self.app.find("aboutCard").visible, "the About card")
        self.app.click("aboutClose")
        self.app.wait_until(lambda: not self.app.find("aboutCard").visible, "the card to close")


if __name__ == "__main__":
    newui_guitest.main()
