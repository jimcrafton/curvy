r"""GUI check of the current tool button on the top bar (docs/shell-plan.md S2) with the real mouse and keyboard: it names the current tool,
its drop-down lists the tools with the current one ticked, a line chooses its tool, the tool used most comes first, and "All tools..."
opens the command palette on the tools.

    python tests\gui\test_curvy_toolbutton.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_keyboard import KeyboardCase


class ToolButton(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()

    def tool_name(self):
        return self.app.prop("toolButton", "text")

    def menu_lines(self):
        entries = self.open_top_menu("toolButton")
        return [(self.menu_label(e), e.checked) for e in entries if not e.separator]

    def close_menu(self):
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.app._popup_entries() is None, "the menu to close")
        self.app.wait_idle()

    def test_the_button_names_the_current_tool_and_follows_a_change(self):
        self.assertEqual("Select", self.tool_name())
        width = self.app.find("toolButton").w
        self.focus_pasteboard()
        self.app.key("shift+b")
        self.app.wait_until(lambda: self.tool_name() == "Paintbrush", "the button to name the Paintbrush")
        self.assertGreater(self.app.find("toolButton").w, width, "a longer name, a wider button")

    def test_the_menu_ticks_the_current_tool_and_a_line_chooses_one(self):
        lines = self.menu_lines()
        self.close_menu()
        names = [name for name, _ in lines]
        self.assertEqual("Select", names[0], lines)
        self.assertTrue(lines[0][1], "the current tool is ticked")
        self.assertIn("Ellipse", names)
        self.assertEqual("All tools...", names[-1])
        self.choose_from("toolButton", "Ellipse")
        self.app.wait_until(lambda: self.tool_name() == "Ellipse", "the Ellipse to be chosen")
        self.expect_hint("Ellipse")

    def test_the_tool_used_most_comes_first(self):
        for _ in range(3):
            self.choose_from("toolButton", "Ellipse")                 # one of the first five of the toolbox, which fill the menu at first
            self.app.wait_until(lambda: self.tool_name() == "Ellipse", "the Ellipse")
            self.choose_from("toolButton", "Select")
            self.app.wait_until(lambda: self.tool_name() == "Select", "Select")
        self.choose_from("toolButton", "Ellipse")
        self.app.wait_until(lambda: self.tool_name() == "Ellipse", "the Ellipse")
        lines = self.menu_lines()
        self.close_menu()
        self.assertEqual(("Ellipse", True), lines[0], lines)
        self.assertEqual("Select", lines[1][0], lines)

    def test_all_tools_opens_the_palette_on_the_tools(self):
        self.choose_from("toolButton", "All tools...")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette to open")
        self.app.wait_idle()
        self.assertEqual("tools", self.app.prop("paletteSearch", "text"))
        self.app.type(" paintbrush")
        self.app.wait_until(lambda: "Paintbrush" in self.app.prop("paletteHint", "text"), "the hint to name the Paintbrush")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.app.wait_until(lambda: self.tool_name() == "Paintbrush", "the Paintbrush to be chosen")


if __name__ == "__main__":
    newui_guitest.main()
