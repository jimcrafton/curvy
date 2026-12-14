r"""GUI check of Delete on the canvas (ED-01), with real mouse and keyboard.

    python tests\gui\test_curvy_delete.py --exe out\build\x64-release\curvy.exe

Two Freehand strokes are drawn with the mouse, the Select tool picks one by clicking on its line, Delete (then Backspace) deletes it,
and Ctrl+Z / Ctrl+Y bring it back and take it away again. The document is read through the console panel.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class DeleteOnCanvas(CurvyCase):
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

    def shape_count(self):
        return int(self.read("sum(len(l.items) for l in doc.layers)"))

    def selected(self):
        return int(self.read("len(selection)"))

    def canvas_point(self, fx, fy):
        canvas = self.app.find("canvas")
        return (int(canvas.x + canvas.w * fx), int(canvas.y + canvas.h * fy))

    def focus_canvas_at(self, point):
        """A press with the Select tool away from the shapes: the canvas gets the keyboard and the selection empties."""
        self.app.click_at(point)
        self.app.wait_idle()

    def test_delete_takes_the_selected_stroke_and_undo_and_redo_follow(self):
        self.focus_canvas_at(self.canvas_point(0.1, 0.9))
        self.app.key("b")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "Freehand to be the tool")
        # Two horizontal strokes, well apart.
        self.app.drag(self.canvas_point(0.25, 0.3), self.canvas_point(0.6, 0.3), steps=24)
        self.app.wait_idle()
        self.app.drag(self.canvas_point(0.25, 0.6), self.canvas_point(0.6, 0.6), steps=24)
        self.app.wait_idle()
        self.app.key("v")                                   # the canvas still has the keyboard after drawing
        self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be the tool")
        self.assertEqual(2, self.shape_count())

        self.app.click_at(self.canvas_point(0.42, 0.3))     # on the first stroke's line
        self.app.wait_idle()
        self.assertEqual(1, self.selected(), "the click picks the stroke")

        self.app.click_at(self.canvas_point(0.42, 0.3))     # the console took the keyboard: give it back to the canvas, same stroke
        self.app.wait_idle()
        self.app.key("delete")
        self.app.wait_until(lambda: self.hint_keys().startswith("Deleted 1 item"), "the hint to say what was deleted")
        self.assertEqual(1, self.shape_count())
        self.assertEqual(0, self.selected(), "the selection is emptied")

        self.focus_canvas_at(self.canvas_point(0.1, 0.9))
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(2, self.shape_count(), "undo brings the stroke back")
        self.focus_canvas_at(self.canvas_point(0.1, 0.9))
        self.app.key("ctrl+y")
        self.app.wait_idle()
        self.assertEqual(1, self.shape_count(), "redo takes it away again")

    def test_backspace_deletes_too_and_with_nothing_selected_nothing_happens(self):
        self.focus_canvas_at(self.canvas_point(0.1, 0.9))
        self.app.key("b")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "Freehand to be the tool")
        self.app.drag(self.canvas_point(0.25, 0.4), self.canvas_point(0.6, 0.4), steps=24)
        self.app.wait_idle()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be the tool")
        self.assertEqual(1, self.shape_count())

        self.focus_canvas_at(self.canvas_point(0.1, 0.9))   # Select on empty canvas: nothing selected, the canvas has the keyboard
        self.assertEqual(0, self.selected())
        self.focus_canvas_at(self.canvas_point(0.1, 0.9))
        self.app.key("backspace")
        self.app.wait_idle()
        self.assertEqual(1, self.shape_count())

        self.app.click_at(self.canvas_point(0.42, 0.4))
        self.app.wait_idle()
        self.app.key("backspace")
        self.app.wait_until(lambda: self.hint_keys().startswith("Deleted 1 item"), "Backspace to delete")
        self.assertEqual(0, self.shape_count())


if __name__ == "__main__":
    newui_guitest.main()
