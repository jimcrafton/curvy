r"""GUI check of the colour button on the top bar (docs/shell-plan.md S3) with the real mouse and keyboard: a click opens the colour card
under it, None and a click on the wheel edit the selected shape's fill (each one undo step), the Stroke tab edits the stroke, a selected
layer colours every shape inside it, and X on the canvas swaps fill and stroke. The shapes are made and read back through the console.

    python tests\gui\test_curvy_colorbutton.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_keyboard import KeyboardCase


class ColorButton(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()
        self.run_line("layer = doc.add_layer('L')")
        self.run_line("e = layer.add_ellipse(150, 150, 40, 40, fill=(1, 0, 0, 1))")
        self.run_line("selection.set(e)")

    def card_open(self):
        return self.app.find("colorCard").visible

    def open_card(self):
        self.app.click("colorButton")
        self.app.wait_until(self.card_open, "the colour card to open")
        self.app.wait_idle()

    def fill(self):
        return self.read("doc.fill(e)")

    def stroke(self):
        return self.read("doc.stroke(e)")

    def test_the_card_opens_under_the_button_and_closes_with_escape_or_a_press_on_the_canvas(self):
        self.assertFalse(self.card_open())
        self.open_card()
        button = self.app.find("colorButton")
        card = self.app.find("colorCard")
        self.assertGreaterEqual(card.y, button.y + button.h - 1, "under the button")
        self.app.key_raw("escape")
        self.app.wait_until(lambda: not self.card_open(), "Esc to close the card")
        self.open_card()
        self.focus_pasteboard()
        self.app.wait_until(lambda: not self.card_open(), "a press on the canvas to close the card")

    def test_none_and_the_wheel_edit_the_fill_and_undo_puts_it_back(self):
        self.assertEqual("(1.0, 0.0, 0.0, 1.0)", self.fill())
        self.open_card()
        self.app.click("colorCardNone")
        self.app.wait_idle()
        self.assertEqual("None", self.fill())
        if not self.card_open():
            self.open_card()
        wheel = self.app.find("colorCardWheel")
        self.app.click_at((wheel.x + wheel.w // 2, wheel.y + wheel.h // 4))
        self.app.wait_idle()
        picked = self.fill()
        self.assertNotEqual("None", picked, "a wheel click shows the fill again")
        self.assertNotEqual("(1.0, 0.0, 0.0, 1.0)", picked)
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("None", self.fill(), "the wheel click was one undo step")

    def test_the_stroke_tab_edits_the_stroke(self):
        self.assertEqual("None", self.stroke())
        self.open_card()
        self.app.click("colorCardStroke")
        self.app.wait_idle()
        wheel = self.app.find("colorCardWheel")
        self.app.click_at((wheel.x + wheel.w // 2, wheel.y + wheel.h // 4))
        self.app.wait_idle()
        self.assertNotEqual("None", self.stroke())
        self.assertEqual("(1.0, 0.0, 0.0, 1.0)", self.fill(), "the fill is left alone")

    def test_a_selected_layer_colours_every_shape_inside_it(self):
        self.run_line("g = layer.add_group('G')")
        self.run_line("e2 = g.add_ellipse(300, 150, 40, 40, fill=(0, 0, 1, 1))")
        self.run_line("selection.set(layer)")
        self.open_card()
        wheel = self.app.find("colorCardWheel")
        self.app.click_at((wheel.x + wheel.w // 2, wheel.y + wheel.h // 4))
        self.app.wait_idle()
        picked = self.fill()
        self.assertNotEqual("(1.0, 0.0, 0.0, 1.0)", picked)
        self.assertEqual(picked, self.read("doc.fill(e2)"), "the shape in the layer's group takes the same colour")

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

    def test_x_on_the_canvas_swaps_fill_and_stroke(self):
        self.app.click_at(self.screen(150, 150))   # selects the ellipse and gives the canvas the keys
        self.app.wait_idle()
        self.app.key("x")
        self.app.wait_idle()
        self.assertEqual("None", self.fill())
        self.assertEqual("(1.0, 0.0, 0.0, 1.0)", self.stroke())


if __name__ == "__main__":
    newui_guitest.main()
