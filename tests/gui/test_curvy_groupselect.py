r"""GUI check of Tab and the selection drags while a group has been entered (TC-06), with the real mouse and keyboard: only the group's shapes
can be reached.

    python D:\code\curvy\tests\gui\test_curvy_groupselect.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

The scene is the one of test_curvy_canvasselect.py with a second circle in the group.
"""
import os
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
import test_curvy_canvasselect as canvasselect


class InsideAGroup(canvasselect.CanvasSelectBase):
    def setUp(self):
        super().setUp()
        self.scene()
        self.run_line("second = grp.add_ellipse(450, 450, 30, 30, fill=(0, 1, 1, 1)); shapes['second'] = second; selection.clear()")
        self.click_shape(450, 350)
        self.app.double_click(self.screen(450, 350))                # enters the group
        self.assertEqual((1, "inner"), (self.selection()[0], self.selection()[2]))
        self.focus_the_canvas_keeping_the_selection()

    def focus_the_canvas_keeping_the_selection(self):
        """The console had the keys; a click on the selected shape gives them back and selects nothing new."""
        self.click_shape(450, 350)

    def test_tab_steps_only_through_the_groups_shapes(self):
        seen = []
        for _ in range(4):
            self.app.key("tab")
            self.app.wait_idle()
            count, _, tag = self.selection()
            self.assertEqual(1, count)
            seen.append(tag)
            self.run_line("kept = selection.primary")
            self.click_shape_of(tag)
        self.assertEqual({"inner", "second"}, set(seen), seen)
        self.assertNotEqual(seen[0], seen[1], seen)

    def click_shape_of(self, tag):
        self.click_shape(*{"inner": (450, 350), "second": (450, 450)}[tag])

    def test_a_rectangle_over_everything_takes_only_the_groups_shapes(self):
        self.app.drag(self.screen(20, 20), self.screen(580, 600), steps=12)
        self.app.wait_idle()
        if self.ring_open():
            self.app.key("escape")
        self.assertEqual(2, self.selection()[0])

    def test_a_touching_drag_over_everything_takes_only_the_groups_shapes(self):
        self.drag_right(self.screen(20, 20), self.screen(580, 600))
        self.assertEqual(2, self.selection()[0])

    def test_ctrl_a_takes_only_the_groups_shapes(self):
        self.app.key("ctrl+a")
        self.app.wait_idle()
        self.assertEqual(2, self.selection()[0])


if __name__ == "__main__":
    newui_guitest.main()
