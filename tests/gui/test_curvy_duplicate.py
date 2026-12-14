r"""GUI check of Duplicate on the canvas (ED-02), with real mouse and keyboard.

    python tests\gui\test_curvy_duplicate.py --exe out\build\x64-release\curvy.exe

A Freehand stroke is drawn with the mouse, selected with the Select tool and duplicated with Ctrl+D. The copy is moved by typing its Move X
and Move Y in the Transform panel (v2 has no drag-move on the canvas yet), then Ctrl+D twice repeats that move: the four strokes are evenly
spaced. Ctrl+Z takes the last copy away. Positions are read through the console panel.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class DuplicateOnCanvas(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980")
                                .replace("transform: { collapsed: true }", "transform: {}")
                                .replace("pyeditor: {}", "pyeditor: { collapsed: true }"))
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

    def zoom(self, start, end):
        """Screen pixels per document unit, measured on the stroke just drawn from `start` to `end` (screen points)."""
        first, last = (float(v) for v in self.read("doc.points(doc.layers[0].items[0])[0][0], doc.points(doc.layers[0].items[0])[-1][0]").split())
        return (end[0] - start[0]) / (last - first)

    def positions(self):
        """(tx, ty) of each stroke of the layer, bottom first."""
        text = self.read("' '.join('%g,%g' % (doc.shape_transform(n)['tx'], doc.shape_transform(n)['ty']) for n in doc.layers[0].items)")
        return [tuple(float(v) for v in pair.split(",")) for pair in text.split()]

    def type_into(self, name, text):
        self.app.click(name)
        self.app.key("end")
        for _ in range(8):
            self.app.key("backspace")                                  # ctrl+a does not select in a text field here
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def test_ctrl_d_duplicates_and_repeats_the_move_of_the_copy_and_undo_takes_the_last(self):
        self.app.click_at(self.canvas_point(0.1, 0.9))
        self.app.key("b")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "Freehand to be the tool")
        start, end = self.canvas_point(0.2, 0.3), self.canvas_point(0.45, 0.3)
        self.app.drag(start, end, steps=24)
        self.app.wait_idle()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be the tool")
        zoom = self.zoom(start, end)

        mid = self.canvas_point(0.33, 0.3)
        self.app.click_at(mid)                                         # selects the stroke; the canvas has the keyboard
        self.app.wait_idle()
        self.app.key("ctrl+d")
        self.app.wait_until(lambda: self.hint_keys().startswith("Duplicated 1 item"), "Ctrl+D to duplicate")
        self.assertEqual([(0.0, 0.0), (10.0, 10.0)], self.positions(), "the default offset, 10 pt")

        tabs = self.app.find("transformTabs")
        self.app.click_at((tabs.x + 90, tabs.y + 14))                  # the Local page: the copy has a local transform
        self.app.wait_until(lambda: self.app.find("localXform_tx").w > 0, "the local rows")
        self.type_into("localXform_tx", "40")
        self.type_into("localXform_ty", "40")
        self.assertEqual([(0.0, 0.0), (40.0, 40.0)], self.positions())

        self.app.click_at((mid[0] + int(round(40 * zoom)), mid[1] + int(round(40 * zoom))))   # the moved copy again: it stays selected
        self.app.wait_idle()
        self.app.key("ctrl+d")
        self.app.key("ctrl+d")                                         # twice while the canvas has the keyboard (reading takes it)
        self.app.wait_until(lambda: len(self.positions()) == 4, "the second and third copies")
        self.assertEqual([(0.0, 0.0), (40.0, 40.0), (80.0, 80.0), (120.0, 120.0)], self.positions(), "evenly spaced")

        self.app.click_at(self.canvas_point(0.9, 0.9))
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual([(0.0, 0.0), (40.0, 40.0), (80.0, 80.0)], self.positions(), "undo takes the last copy away")


if __name__ == "__main__":
    newui_guitest.main()
