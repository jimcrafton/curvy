r"""GUI check of Cut, Copy and Paste on the canvas (ED-03), with real mouse and keyboard and the system clipboard.

    python tests\gui\test_curvy_clipboard.py --exe out\build\x64-release\curvy.exe

A Freehand stroke is drawn and selected; Ctrl+C copies it, Ctrl+V with the pointer over the canvas pastes a copy centred on the pointer,
Ctrl+Shift+V pastes one where the original is. Ctrl+X cuts the selected copy and Ctrl+Z brings it back. Boxes are read through the
console panel (doc.copy_items). The test overwrites the system clipboard.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class ClipboardOnCanvas(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980")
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

    def count(self):
        return int(self.read("len(doc.layers[0].items)"))

    def box(self, index):
        """The box copy_items gives the item at `index` of the layer (bottom first)."""
        self.run_line("import re; t = doc.copy_items([doc.layers[0].items[%d]]); b = t[t.index('bounds'):t.index(']', t.index('bounds'))]" % index)
        text = self.read("' '.join(re.findall(r'-?[0-9.]+(?:e-?[0-9]+)?', b))")   # the array spans several lines of the text
        values = [float(v) for v in text.split()]
        self.assertEqual(4, len(values), text)
        return values

    def test_copy_paste_at_the_pointer_paste_in_place_cut_and_undo(self):
        self.app.click_at(self.canvas_point(0.1, 0.9))
        self.app.key("b")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "Freehand to be the tool")
        start, end = self.canvas_point(0.2, 0.3), self.canvas_point(0.45, 0.3)
        self.app.drag(start, end, steps=24)
        self.app.wait_idle()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be the tool")

        mid = self.canvas_point(0.33, 0.3)
        self.app.click_at(mid)                                          # selects the stroke; the canvas has the keyboard
        self.app.wait_idle()
        self.app.key("ctrl+c")
        self.app.wait_until(lambda: self.hint_keys().startswith("Copied"), "Ctrl+C to copy")
        target = self.canvas_point(0.55, 0.7)
        self.app._move_to(target)
        self.app.wait_idle()
        self.app.key("ctrl+v")
        self.app.wait_until(lambda: self.hint_keys().startswith("Pasted 1 item"), "Ctrl+V to paste")
        self.app.key("ctrl+shift+v")
        self.app.wait_idle()

        self.assertEqual(3, self.count())
        original, at_pointer, in_place = self.box(0), self.box(1), self.box(2)
        for a, b in zip(original, in_place):
            self.assertAlmostEqual(a, b, delta=0.05, msg="in place: %s and %s" % (original, in_place))
        # The document point under `target`, from the stroke: its left end was drawn at `start`.
        first = float(self.read("doc.points(doc.layers[0].items[0])[0][0]"))
        last = float(self.read("doc.points(doc.layers[0].items[0])[-1][0]"))
        first_y = float(self.read("doc.points(doc.layers[0].items[0])[0][1]"))
        zoom = (end[0] - start[0]) / (last - first)
        expected = (first + (target[0] - start[0]) / zoom, first_y + (target[1] - start[1]) / zoom)
        centre = ((at_pointer[0] + at_pointer[2]) / 2, (at_pointer[1] + at_pointer[3]) / 2)
        self.assertAlmostEqual(expected[0], centre[0], delta=3.0, msg="centred on the pointer: %s, %s" % (expected, centre))
        self.assertAlmostEqual(expected[1], centre[1], delta=3.0, msg="centred on the pointer: %s, %s" % (expected, centre))

        self.app.click_at(mid)                                          # the copy in place lies on top there
        self.app.wait_idle()
        self.app.key("ctrl+x")
        self.app.wait_until(lambda: self.hint_keys().startswith("Cut 1 item"), "Ctrl+X to cut")
        self.assertEqual(2, self.count())
        self.app.click_at(self.canvas_point(0.9, 0.9))
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(3, self.count(), "undo brings the cut stroke back")


if __name__ == "__main__":
    newui_guitest.main()
