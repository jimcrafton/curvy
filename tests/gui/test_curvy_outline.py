r"""GUI check of the Outline panel (docs/shell-plan.md S6) with the real mouse and keyboard: a click on a row selects its node and makes its
layer active, the eye hides a layer without selecting it (one undo step), the lock keeps a click on the canvas from picking the layer's shapes,
and the Layer button adds a layer. The layers are made and read back through the console.

    python tests\gui\test_curvy_outline.py --exe out\build\x64-release\curvy.exe

Rows are found by position: the tree lists the top layer first, each row 22 points high; the lock is the last 20 points of a row and the eye
the 20 before (src/ui/panels/outlinetree.cpp).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase
from test_curvy_keyboard import KeyboardCase

ROW = 22


class Outline(KeyboardCase):
    def setUp(self):
        self.make_settings_file("{ " + CurvyCase.TALL_WINDOW + "panels: { outline: {}, pyconsole: {}, pyeditor: { hidden: true }, document: { hidden: true }, "
                                "node: { hidden: true }, transform: { hidden: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                                "assets: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, preview: { hidden: true }, xsheet: { hidden: true } } }")
        CurvyCase.setUp(self)
        self.open_document()
        self.run_line("bottom = doc.add_layer('Bottom')")
        self.run_line("top = doc.add_layer('Top')")
        self.run_line("e = bottom.add_ellipse(150, 150, 40, 40, fill=(1, 0, 0, 1))")
        self.app.wait_until(lambda: self.app.find("outlineTree").h > ROW * 3, "the Outline's tree")
        self.app.wait_idle()

    def row_point(self, index, x=40):
        tree = self.app.find("outlineTree")
        return (tree.x + x, tree.y + index * ROW + ROW // 2)

    def toggle_point(self, index, from_right):
        tree = self.app.find("outlineTree")
        return (tree.x + tree.w - from_right, tree.y + index * ROW + ROW // 2)

    def screen(self, x, y):
        """A page point on the screen: the page is centred at the fit zoom until the first pan (as test_curvy_canvasselect.py)."""
        self.run_line("print('PAGE', doc.page_width, doc.page_height)")
        page = [l for l in self.transcript().splitlines() if l.startswith("PAGE ")][-1].split()
        pw, ph = float(page[1]), float(page[2])
        canvas = self.app.find("canvas")
        zoom = min((canvas.w - 80.0) / pw, (canvas.h - 80.0) / ph, 1.0)
        pan_x = (canvas.w - pw * zoom) * 0.5
        pan_y = (canvas.h - ph * zoom) * 0.5 if ph * zoom < canvas.h - 40.0 else 20.0
        return (int(canvas.x + pan_x + x * zoom), int(canvas.y + pan_y + y * zoom))

    def test_a_click_on_a_row_selects_it_and_makes_its_layer_active(self):
        self.app.click_at(self.row_point(0))
        self.app.wait_idle()
        self.assertEqual("Top", self.read("selection.primary.name"))
        self.assertEqual("Top", self.read("selection.active_layer.name"))
        self.app.click_at(self.row_point(1))
        self.app.wait_idle()
        self.assertEqual("Bottom", self.read("selection.active_layer.name"))

    def test_the_eye_hides_a_layer_without_selecting_it_and_undo_shows_it(self):
        self.app.click_at(self.toggle_point(0, 33))
        self.app.wait_idle()
        self.assertEqual("False", self.read("top.visible"))
        self.assertEqual("0", self.read("len(selection)"), "the eye is not a row click")
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("True", self.read("top.visible"))

    def test_the_lock_keeps_a_click_on_the_canvas_from_picking_the_layers_shapes(self):
        self.app.click_at(self.toggle_point(1, 13))
        self.app.wait_idle()
        self.assertEqual("True", self.read("bottom.locked"))
        self.app.click_at(self.screen(150, 150))
        self.app.wait_idle()
        self.assertEqual("0", self.read("len(selection)"), "a locked layer's shape is not picked")
        self.app.click_at(self.toggle_point(1, 13))
        self.app.wait_idle()
        self.app.click_at(self.screen(150, 150))
        self.app.wait_idle()
        self.assertEqual("1", self.read("len(selection)"), "unlocked, it is picked again")

    def test_the_layer_button_adds_a_layer_on_top(self):
        self.app.click("outlineNewLayer")
        self.app.wait_idle()
        self.assertEqual("3", self.read("len(doc.layers)"))
        self.assertEqual("True", self.read("selection.active_layer.name == doc.layers[-1].name"))


if __name__ == "__main__":
    newui_guitest.main()
