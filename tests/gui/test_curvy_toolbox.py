r"""GUI check of the toolbox in the left dock (docs/shell-plan.md S4) with the real mouse and keyboard: a click on a built tool makes it the
current tool and marks its button, a key does the same, a tool that is not built (Pen) takes no click and its hint says so, and
Rectangle (built in TC-14), Polygon, Star and Line (TC-15) take one.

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
        pen = self.app.find("scissorsTool")
        self.assertFalse(self.app.prop("scissorsTool", "enabled"))
        self.app._move_to(pen.center)
        self.app.wait_until(lambda: self.hint_keys() == "Scissors: not built yet", "the hint")
        self.app.click("scissorsTool")
        self.app.wait_idle()
        self.assertEqual("Select", self.hint_tool())
        canvas = self.app.find("canvas")
        self.app._move_to((canvas.x + canvas.w // 2, canvas.y + canvas.h // 2))
        self.app.wait_until(lambda: self.hint_keys() != "Scissors: not built yet", "the hint to go with the pointer")

    def test_the_shape_buttons_are_built_now_and_choose_their_tools(self):
        for name, title in (("rectangleTool", "Rectangle"), ("polygonTool", "Polygon"), ("starTool", "Star"), ("lineTool", "Line")):
            self.assertTrue(self.app.prop(name, "enabled"), name)
            self.app.click(name)
            self.app.wait_until(lambda: self.hint_tool() == title, "the " + title + " tool")
            self.assertTrue(self.checked(name), name)

    def test_b_chooses_freehand_and_the_toolbox_follows(self):
        self.focus_canvas()
        self.app.key("b")
        self.app.wait_until(lambda: self.checked("pencilTool"), "the Freehand button to be marked")
        self.assertFalse(self.checked("selectTool"))


if __name__ == "__main__":
    newui_guitest.main()
