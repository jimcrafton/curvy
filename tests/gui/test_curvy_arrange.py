r"""GUI check of the Arrange commands on the canvas (ED-05), with real mouse and keyboard.

    python tests\gui\test_curvy_arrange.py --exe out\build\x64-release\curvy.exe

Two Freehand strokes are drawn with the mouse, the Select tool picks the lower one by clicking its line, and Ctrl+] / Ctrl+Shift+[ move it
up and down within its layer; Ctrl+Z puts it back. The order is read through the console panel.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase

NAME_HELPER = "nm = lambda n: n.name() if callable(n.name) else n.name"


class ArrangeOnCanvas(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()

    def run_line(self, text):
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.app.key("enter")
        self.wait_script_done()

    def read(self, expression):
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.app.text_of("pyConsoleOutput").splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.app.text_of("pyConsoleOutput"))
        return found[-1][4:]

    def canvas_point(self, fx, fy):
        canvas = self.app.find("canvas")
        return (int(canvas.x + canvas.w * fx), int(canvas.y + canvas.h * fy))

    def order(self):
        """The names of the layer's items, bottom first."""
        return self.read("'|'.join(nm(n) for n in doc.layers[0].items)").split("|")     # a name may hold spaces ("Freehand Path")

    def test_the_arrange_keys_move_the_selected_stroke_and_undo_puts_it_back(self):
        self.app.click_at(self.canvas_point(0.1, 0.9))
        self.app.key("b")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "Freehand to be the tool")
        self.app.drag(self.canvas_point(0.25, 0.3), self.canvas_point(0.6, 0.3), steps=24)
        self.app.wait_idle()
        self.app.drag(self.canvas_point(0.25, 0.6), self.canvas_point(0.6, 0.6), steps=24)
        self.app.wait_idle()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be the tool")
        self.run_line(NAME_HELPER)
        first, second = self.order()

        self.app.click_at(self.canvas_point(0.42, 0.3))     # the first stroke, at the bottom; the canvas gets the keyboard
        self.app.wait_idle()
        self.app.key("ctrl+]")
        self.app.wait_until(lambda: self.hint_keys().startswith("Moved up 1 item"), "Ctrl+] to bring it forward")
        self.assertEqual([second, first], self.order())

        self.app.click_at(self.canvas_point(0.42, 0.3))
        self.app.wait_idle()
        self.app.key("ctrl+shift+]")
        self.app.wait_until(lambda: self.hint_keys().startswith("Already at the front"), "already at the front")
        self.app.key("ctrl+shift+[")
        self.app.wait_until(lambda: self.hint_keys().startswith("Moved down 1 item"), "Ctrl+Shift+[ to send it to the back")
        self.assertEqual([first, second], self.order())

        self.app.click_at(self.canvas_point(0.42, 0.3))
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual([second, first], self.order(), "undo puts the step back")


if __name__ == "__main__":
    newui_guitest.main()
