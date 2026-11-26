r"""GUI check of the shipped input assets with the synthetic pen (real WM_POINTER pen messages with pressure): a horizontal stroke whose pressure
rises from light to full is drawn with the Freehand tool through an input asset, and the thickness of the finished outline is read back from the
console, near the start and near the end. The numbers are printed so the tuning can be judged.

    python D:\code\curvy\tests\gui\test_curvy_peninput.py --exe D:\code\curvy\out\build\x64-release\curvy.exe      (add -k Name, --list, --help)
"""
import os
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
import test_curvy_inputassets as base
from curvyPen import SyntheticPen

# the segments of the Input asset control: None, Clean, Pressure, Speed, Wobble
PRESSURE = 2
SPEED = 3

HELPERS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "penThickness.py")
DEFINE = "exec(open(r'" + HELPERS + "').read())"


class PenInputGui(base.KeyboardCase):
    open_card = base.InputAssetsGui.open_card
    close_card = base.InputAssetsGui.close_card

    def setUp(self):
        super().setUp()
        self.open_document()

    def choose(self, segment):
        self.open_card()
        control = self.app.find("option_inputAsset")
        self.app.click_at((control.x + int(control.w * (segment + 0.5) / 5), control.y + control.h // 2))
        self.app.wait_until(lambda: int(self.app.prop("option_inputAsset", "selectedIndex")) == segment, "the asset to be chosen")
        self.close_card()

    def draw(self, pressures, seconds):
        """A horizontal pen stroke of 80 reports lasting `seconds`; `pressures(i, count)` is the pressure of report i."""
        canvas = self.app.find("canvas")
        count = 80
        left, right, y = canvas.x + canvas.w * 0.2, canvas.x + canvas.w * 0.7, canvas.y + canvas.h * 0.5
        with SyntheticPen(interval=seconds / count) as pen:
            self.app.bring_to_front()
            pen.stroke([(left + (right - left) * i / count, y, pressures(i, count)) for i in range(count + 1)])
            self.app.wait_idle()
        self.app.wait_until(lambda: self.hint_keys().startswith("Stroke added"), "the pen stroke to be added")

    def thickness(self, before):
        self.run_line(DEFINE)
        return eval(self.read("th(%d)" % before))

    def points_now(self):
        self.run_line(DEFINE)
        return int(self.read("cnt()"))

    def test_pen_pressure_curve_makes_a_light_start_thin_and_a_full_end_wide(self):
        self.choose(PRESSURE)
        before = self.points_now()
        self.draw(lambda i, n: 0.05 + 0.95 * i / n, 0.8)
        start, middle, end = self.thickness(before)
        print("pressure curve, pressure 0.05 -> 1: thickness at 10%% %.2f, 50%% %.2f, 90%% %.2f" % (start, middle, end))
        self.assertGreater(end, start * 3, "full pressure draws at least three times the width of the lightest")

    def test_pen_speed_to_width_makes_a_fast_stroke_thinner_than_a_slow_one(self):
        self.choose(SPEED)
        before = self.points_now()
        self.draw(lambda i, n: 0.7, 2.4)
        slow_all = self.thickness(before)
        before = self.points_now()
        self.draw(lambda i, n: 0.7, 0.08)
        fast_all = self.thickness(before)
        print("speed to width at 10/50/90%%: slow stroke %s, fast stroke %s" % (slow_all, fast_all))
        slow, fast = slow_all[1], fast_all[1]
        self.assertLess(fast, slow * 0.7, "the fast stroke is clearly thinner")


if __name__ == "__main__":
    newui_guitest.main()
