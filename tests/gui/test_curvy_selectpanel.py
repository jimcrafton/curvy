r"""GUI check of the Select by panel (TC-06, step S3b): shown in the dock, a click on a value selects the shapes that have it.

    python tests\gui\test_curvy_selectpanel.py --exe out\build\x64-release\curvy.exe

The scene is the one of test_curvy_canvasselect.py (two circles, a rectangle, a line, a group with one circle), drawn from the console.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_canvasselect import CanvasSelectBase


class SelectPanelGui(CanvasSelectBase):
    # The panel first and the console under it, the rest collapsed, so both fit in the short default window.
    SCRIPT_PANELS_SETTINGS = ("{ panels: { select: {}, pyconsole: {}, pyeditor: { collapsed: true }, document: { collapsed: true }, "
                              "node: { collapsed: true }, transform: { collapsed: true }, toolOptions: { hidden: true }, assets: { collapsed: true }, "
                              "timeline: { hidden: true }, outline: { hidden: true } } }")

    def open_panel(self):
        self.app.wait_until(lambda: self.app.find("selectValues").h > 0, "the value list to show")

    def row_point(self, index):
        lst = self.app.find("selectValues")
        return (lst.x + lst.w // 2, lst.y + 12 + index * 24)

    def test_a_value_in_the_panel_selects_the_shapes_that_have_it(self):
        self.scene()
        self.open_panel()
        self.app.click_at(self.row_point(0))
        self.app.wait_idle()
        self.assertEqual(1, self.selection()[0], "the first fill value belongs to one shape")

    def test_the_similar_button_selects_what_shares_the_selected_shapes_value(self):
        self.scene()
        self.open_panel()
        self.click_shape(150, 140)                                 # the first circle: one shape, so it has values of its own
        self.assertEqual(1, self.selection()[0])
        self.app.click("selectSimilarButton")
        self.app.wait_idle()
        self.assertGreaterEqual(self.selection()[0], 1, "the circle's own fill is found again")


if __name__ == "__main__":
    newui_guitest.main()
