r"""GUI check of the toolbox in the left dock (docs/shell-plan.md S4) with the real mouse and keyboard: a click on a built tool makes it the
current tool and marks its button, a key does the same, a tool that is not built (Polygon) takes no click and its hint says so, and
Rectangle (built in TC-14) takes one.

    python tests\gui\test_curvy_toolbox.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class Toolbox(CurvyCase):
    def setUp(self):
        super().setUp()
        self.new_a4()

    def checked(self, name):
        return bool(self.app.prop(name, "checked"))

    def test_the_toolbox_shows_in_the_left_dock(self):
        dock, box = self.app.find("leftArea"), self.app.find("toolbox")
        self.assertTrue(dock.visible)
        self.assertGreater(dock.w, 60)
        self.assertLess(dock.w, 100, "the dock is the toolbox's width")
        for name in ("selectTool", "pencilTool", "zoomTool"):
            button = self.app.find(name)
            self.assertTrue(button.visible, name)
            self.assertTrue(dock.x <= button.x and button.x + button.w <= dock.x + dock.w, name + " inside the dock")
        self.assertTrue(self.checked("selectTool"), "Select is current")

    def test_a_click_chooses_the_tool_and_marks_only_its_button(self):
        self.app.click("pencilTool")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "Freehand to be the tool")
        self.assertTrue(self.checked("pencilTool"))
        self.assertFalse(self.checked("selectTool"))
        self.app.click("pencilTool")                                 # again: it stays the tool and stays marked
        self.app.wait_idle()
        self.assertEqual("Freehand", self.hint_tool())
        self.assertTrue(self.checked("pencilTool"))

        self.app.key("v")                                            # the canvas has the keyboard back after the click
        self.app.wait_until(lambda: self.hint_tool() == "Select", "V to choose Select")
        self.assertTrue(self.checked("selectTool"))
        self.assertFalse(self.checked("pencilTool"))

    def test_a_tool_that_is_not_built_says_so_and_takes_no_click(self):
        polygon = self.app.find("polygonTool")
        self.assertFalse(self.app.prop("polygonTool", "enabled"))
        self.app._move_to(polygon.center)
        self.app.wait_until(lambda: self.hint_keys() == "Polygon: not built yet", "the hint")
        self.app.click("polygonTool")
        self.app.wait_idle()
        self.assertEqual("Select", self.hint_tool())
        canvas = self.app.find("canvas")
        self.app._move_to((canvas.x + canvas.w // 2, canvas.y + canvas.h // 2))
        self.app.wait_until(lambda: self.hint_keys() != "Polygon: not built yet", "the hint to go with the pointer")

    def test_the_rectangle_button_is_built_now_and_chooses_its_tool(self):
        self.assertTrue(self.app.prop("rectangleTool", "enabled"))
        self.app.click("rectangleTool")
        self.app.wait_until(lambda: self.hint_tool() == "Rectangle", "the Rectangle tool")
        self.assertTrue(self.checked("rectangleTool"))

    def test_b_chooses_freehand_and_the_toolbox_follows(self):
        self.focus_canvas()
        self.app.key("b")
        self.app.wait_until(lambda: self.checked("pencilTool"), "the Freehand button to be marked")
        self.assertFalse(self.checked("selectTool"))


if __name__ == "__main__":
    newui_guitest.main()
