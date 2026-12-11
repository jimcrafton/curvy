r"""GUI check of the Dimension tool (CQ-07), with the real mouse and keyboard: M chooses it, a click selects a shape and labels its sizes, a
drag on a label scrubs it, a double-click types a value, Esc clears; the Select tool shows no labels.

    python tests\gui\test_curvy_dimension.py --exe out\build\x64-release\curvy.exe

The scene is the canvas-select suite's (drawn from the console). Sizes are read back with `selection.dimensions()` (points). A size label
sits kGap (8 px) off the box and is kPillHeight (18 px) tall (DimensionOverlay): the width label's middle is 17 px below the box's bottom
middle, the height label's 17 px right of the box's right middle.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_canvasselect import CanvasSelectBase, VK_SHIFT

LABEL_OFFSET = 17
RECT = (100, 300, 150, 80)                                         # the scene's rectangle `r`: x, y, width, height


class DimensionTool(CanvasSelectBase):
    def size(self, kind):
        """The selection's measurement `kind` in points, or None when there is none."""
        self.run_line("print('DIM', ([round(d.value, 1) for d in selection.dimensions() if d.kind == '%s'] or ['None'])[0])" % kind)
        line = [l for l in self.transcript().splitlines() if l.startswith("DIM ")][-1]
        value = line.split()[1]
        return None if value == "None" else float(value)

    def rect_point(self):
        x, y, w, h = RECT
        return self.screen(x + w * 0.5, y + h * 0.5)

    def width_label(self):
        x, y, w, h = RECT
        bx, by = self.screen(x + w * 0.5, y + h)
        return (bx, by + LABEL_OFFSET)

    def choose_dimension_tool(self):
        self.app.click_at(self.empty_point())                      # the canvas takes the keys (the console had them)
        self.app.key("m")
        self.app.wait_until(lambda: self.hint_tool() == "Dimension", "the Dimension tool")

    def select_rect(self):
        self.scene()
        self.choose_dimension_tool()
        self.app.click_at(self.rect_point())
        count, _, tag = self.selection()
        self.assertEqual((1, "r"), (count, tag))

    def test_m_chooses_the_tool_and_clicks_select_add_and_clear(self):
        self.select_rect()
        self.assertAlmostEqual(150.0, self.size("width"), delta=0.5)
        self.click_holding(self.screen(150, 150), VK_SHIFT)        # e1
        self.assertEqual(2, self.selection()[0])
        self.app.click_at(self.empty_point())
        self.assertEqual(0, self.selection()[0])

    def test_dragging_the_width_label_scrubs_it_and_one_undo_puts_it_back(self):
        self.select_rect()
        start = self.width_label()
        self.app.drag(start, (start[0] + 40, start[1]), steps=8)
        grown = self.size("width")
        self.assertGreater(grown, 155.0, "the drag widened the rectangle")
        self.assertAlmostEqual(80.0, self.size("height"), delta=0.5, msg="only the width changes")
        self.app.click_at(self.empty_point())
        self.app.key("ctrl+z")
        self.app.click_at(self.rect_point())
        self.assertAlmostEqual(150.0, self.size("width"), delta=0.5, msg="the whole drag was one undo step")

    def test_a_double_click_on_the_width_label_types_a_value(self):
        self.select_rect()
        self.app.double_click(self.width_label())
        self.app.wait_until(lambda: self.app.find("dimensionField").visible, "the field over the width label")
        self.assertTrue(self.app.text_of("dimensionField").startswith("150"), self.app.text_of("dimensionField"))
        self.app.key("ctrl+a")
        self.app.type("2 in")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertAlmostEqual(144.0, self.size("width"), delta=0.5, msg="2 in is 144 points")

    def test_escape_clears_the_selection(self):
        self.select_rect()
        self.app.click_at(self.empty_point())
        self.app.click_at(self.rect_point())                       # the canvas has the keys again, the rectangle is selected
        self.app.key("escape")
        self.assertEqual(0, self.selection()[0])

    def test_the_select_tool_shows_no_labels_so_a_drag_there_changes_no_size(self):
        self.select_rect()
        self.app.click_at(self.rect_point())                       # the canvas takes the keys back from the console
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "the Select tool")
        start = self.width_label()
        self.app.drag(start, (start[0] + 40, start[1]), steps=8)
        self.app.click_at(self.rect_point())
        self.assertAlmostEqual(150.0, self.size("width"), delta=0.5)


if __name__ == "__main__":
    newui_guitest.main()
