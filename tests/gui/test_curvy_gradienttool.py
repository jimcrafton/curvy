r"""GUI check of the Gradient tool and the colour card's gradient rows (docs/gradients-plan.md, PN-12), with the real keyboard and mouse.

    python tests\gui\test_curvy_gradienttool.py --exe out\build\x64-release\curvy.exe

A rectangle in the middle of the page is drawn on with the tool; the gradient is read back in the Python console.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from curvyCase import CurvyCase
import newui_guitest

VK_MENU = 0x12


class GradientToolGui(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS)
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.run_line("s = (doc.layers[0] if doc.layers else doc.add_layer('A')).add_rect(97, 221, 400, 400, fill=(0, 0, 0, 1)); f = doc.fill_of(s)")
        self.app.wait_idle()
        canvas = self.app.find("canvas")
        self.app.click_at((int(canvas.x + 40), int(canvas.y + canvas.h - 40)))
        self.app.key("g")
        self.app.wait_until(lambda: self.hint_tool() == "Gradient", "Gradient to be the tool")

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

    def at(self, dx, dy=0):
        """A place in pixels from the middle of the canvas, where the rectangle's middle is."""
        canvas = self.app.find("canvas")
        return (int(canvas.x + canvas.w / 2 + dx), int(canvas.y + canvas.h / 2 + dy))

    def draw_axis(self):
        self.app.drag(self.at(-80), self.at(80), steps=12)
        self.app.wait_idle()

    def offsets(self):
        return self.read("[round(s.offset, 1) for s in f.gradient.stops]")

    def test_a_drag_makes_a_gradient_and_its_stops_are_added_moved_and_deleted(self):
        self.draw_axis()
        self.assertEqual("linear True", self.read("f.gradient.kind, f.gradient.axis[0] < f.gradient.axis[2]").replace("(", "").replace(")", "").replace("'", "").replace(",", ""))
        self.app.click_at(self.at(0))
        self.app.wait_idle()
        self.assertEqual("[0.0, 0.5, 1.0]", self.offsets())
        self.app.drag(self.at(0, -13), self.at(48, -13), steps=8)
        self.app.wait_idle()
        self.assertEqual("[0.0, 0.8, 1.0]", self.offsets())
        self.app.drag(self.at(48, -13), self.at(48, -90), steps=8)
        self.app.wait_idle()
        self.assertEqual("[0.0, 1.0]", self.offsets())

    def test_a_double_click_on_a_stop_opens_the_card_which_chooses_the_kind(self):
        self.draw_axis()
        self.app.double_click(self.at(-80, -13))
        self.app.wait_until(lambda: self.app.find("colorCardRadial").visible, "the colour card")
        self.app.wait_idle()
        self.app.click("colorCardRadial")
        self.app.wait_idle()
        self.assertEqual("radial", self.read("f.gradient.kind"))

    def test_points_are_moved_added_and_deleted(self):
        self.run_line("P = curvy.GradientStop.point; f.gradient = curvy.Gradient('points', [P((0.3, 0.5), (1, 0, 0, 1)), P((0.7, 0.5), (0, 0, 1, 1))])")
        self.app.wait_idle()
        places = "[tuple(round(v, 1) for v in s.place) for s in f.gradient.stops]"
        self.app.click_at(self.at(0))
        self.app.wait_idle()
        # The rectangle is 400 points wide, and the page (595 x 842) is shown as large as fits.
        canvas = self.app.find("canvas")
        unit = 40.0 * min((canvas.w - 80.0) / 595.0, (canvas.h - 80.0) / 842.0, 1.0)   # a tenth of it
        self.app.drag(self.at(-2 * unit), self.at(-2 * unit, 2 * unit), steps=8)
        self.app.wait_idle()
        self.assertEqual("[(0.3, 0.7), (0.7, 0.5)]", self.read(places))
        self.app.bring_to_front()
        self.app._send([self.app._key(VK_MENU)])
        try:
            self.app.click_at(self.at(0, -2 * unit))
        finally:
            self.app._send([self.app._key(VK_MENU, up=True)])
        self.app.wait_idle()
        self.assertEqual("3", self.read("len(f.gradient.stops)"))
        # The console has the keyboard: a click on the new point gives it back to the canvas.
        self.app.click_at(self.at(0, -2 * unit))
        self.app.key("delete")
        self.app.wait_idle()
        self.assertEqual("[(0.3, 0.7), (0.7, 0.5)]", self.read(places))

    def test_a_conic_one_is_turned_and_gets_a_stop_on_its_ring(self):
        self.run_line("f.gradient = curvy.Gradient('conic', [(0, (1, 0, 0, 1)), (1, (0, 0, 1, 1))], axis=(0.5, 0.5, 0.8, 0.5))")
        self.app.wait_idle()
        self.app.click_at(self.at(0))
        self.app.wait_idle()
        canvas = self.app.find("canvas")
        ring = 120.0 * min((canvas.w - 80.0) / 595.0, (canvas.h - 80.0) / 842.0, 1.0)   # three tenths of the rectangle
        self.app.drag(self.at(ring), self.at(0, ring), steps=12)
        self.app.wait_idle()
        self.assertEqual("[0.5, 0.5, 0.5, 0.8]", self.read("[round(v, 1) for v in f.gradient.axis]"))
        # It starts downwards now and goes round clockwise: a quarter on is left.
        self.app.click_at(self.at(-ring))
        self.app.wait_idle()
        self.assertEqual("True", self.read("abs(f.gradient.stops[1].offset - 0.25) < 0.05"))
        self.assertEqual("3", self.read("len(f.gradient.stops)"))


if __name__ == "__main__":
    newui_guitest.main()
