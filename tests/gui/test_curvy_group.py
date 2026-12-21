r"""GUI check of Group and Ungroup on the canvas (ED-04), with real mouse and keyboard.

    python tests\gui\test_curvy_group.py --exe out\build\x64-release\curvy.exe

Two Freehand strokes are drawn with the mouse, the Select tool picks both (a click, then a Shift+click), Ctrl+G groups them and the group is
selected; the group is moved through the console, Ctrl+Shift+G ungroups it and each stroke keeps the move as its transform offset; Ctrl+Z
puts the group back. The layer's items are read through the console panel.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from newui_guitest import _win32 as w
from curvyCase import CurvyCase

VK_SHIFT = 0x10
NAME_HELPER = "nm = lambda n: n.name() if callable(n.name) else n.name"


class GroupOnCanvas(CurvyCase):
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

    def shift_click(self, point):
        """A Shift-click: on a stroke it joins the selection; on empty canvas it gives the canvas the keyboard and keeps the selection."""
        app = self.app
        app.bring_to_front()
        app._require_ours_at(point)
        app._move_to(point)
        app._send([app._key(VK_SHIFT), app._mouse(w.MOUSEEVENTF_LEFTDOWN), app._mouse(w.MOUSEEVENTF_LEFTUP), app._key(VK_SHIFT, up=True)])
        app.wait_idle()

    def item_count(self):
        return int(self.read("len(doc.layers[0].items)"))

    def test_ctrl_g_groups_the_strokes_and_ctrl_shift_g_ungroups_them_in_place(self):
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
        self.assertEqual(2, self.item_count())

        self.app.click_at(self.canvas_point(0.42, 0.3))     # the canvas gets the keyboard
        self.app.wait_idle()
        self.shift_click(self.canvas_point(0.42, 0.6))
        self.app.key("ctrl+g")
        self.app.wait_until(lambda: self.hint_keys().startswith("Grouped into"), "Ctrl+G to group")
        self.assertEqual(1, self.item_count())
        self.assertEqual("Object", self.read("type(doc.layers[0].items[0]).__name__"))

        self.run_line("doc.layers[0].items[0].set_transform(tx=30)")
        self.shift_click(self.canvas_point(0.9, 0.85))     # the console had the keyboard; the group stays selected
        self.app.key("ctrl+shift+g")
        self.app.wait_until(lambda: self.hint_keys().startswith("Ungrouped 1 group"), "Ctrl+Shift+G to ungroup")
        self.assertEqual(2, self.item_count())
        self.assertEqual("30.0 30.0", self.read("' '.join(str(round(doc.transform_offset(i)[4], 3)) for i in doc.layers[0].items)"))

        self.shift_click(self.canvas_point(0.9, 0.85))
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(1, self.item_count(), "undo puts the group back")

    def test_the_object_rings_group_slot_groups_the_whole_selection_in_one_step(self):
        """GP-01: the ring opened over one of two selected shapes keeps both selected, so Group takes both."""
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
        self.assertEqual(2, self.item_count())

        self.app.click_at(self.canvas_point(0.42, 0.3))
        self.app.wait_idle()
        self.shift_click(self.canvas_point(0.42, 0.6))
        self.app._move_to(self.canvas_point(0.42, 0.6))     # the pointer over the second stroke: Space opens the Object ring
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Object", "the Object ring")
        self.app.key("2")
        self.app.wait_until(lambda: self.hint_keys().startswith("Grouped into"), "the ring's Group to group")
        self.assertEqual(1, self.item_count(), "both strokes went into the group")
        self.assertEqual("Object", self.read("type(doc.layers[0].items[0]).__name__"))
        self.assertEqual("2", self.read("len(doc.layers[0].items[0].items)"))

        self.shift_click(self.canvas_point(0.9, 0.85))
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(2, self.item_count(), "one undo step takes the group away")


if __name__ == "__main__":
    newui_guitest.main()
