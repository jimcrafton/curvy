r"""GUI check that Shift (the 45 degree or square lock) in the trace tools still snaps where the locked ray meets another trace shape.

    python D:\code\curvy\tests\gui\test_curvy_traceshift.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

The line tool was fixed first (its Shift lock dropped every snap); the polyline and rectangle tools are checked here the same way. Trace
shapes are added and read back through the console panel. Click points come from the document coordinates and the canvas rectangle (the
page is centred at the fit zoom), never hard-coded pixels.
"""
import os
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
from curvyCase import CurvyCase

SHIFT = 0x10


class TraceShiftGui(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()
        self.run_line("print('PAGE', doc.page_width, doc.page_height)")
        page = [l for l in self.transcript().splitlines() if l.startswith("PAGE ")][-1].split()
        self.page = (float(page[1]), float(page[2]))

    def run_line(self, text):
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.app.key("enter")
        self.wait_script_done()

    def transcript(self):
        return self.app.text_of("pyConsoleOutput")

    def read(self, expression):
        """The value of a console expression, printed after a marker so older transcript lines cannot be mistaken for it."""
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.transcript().splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.transcript())
        return found[-1][4:]

    def number(self, expression):
        return float(self.read(expression))

    def screen(self, x, y):
        canvas = self.app.find("canvas")
        pw, ph = self.page
        zoom = min((canvas.w - 80.0) / pw, (canvas.h - 80.0) / ph, 1.0)
        w_, h_ = pw * zoom, ph * zoom
        pan_x = (canvas.w - w_) * 0.5
        pan_y = (canvas.h - h_) * 0.5 if h_ < canvas.h - 40.0 else 20.0
        return (int(canvas.x + pan_x + x * zoom), int(canvas.y + pan_y + y * zoom))

    def choose_trace_tool(self, key):
        """Document ring T (the trace line tool, which opens the Trace ring), then the Draw sub-ring and its key."""
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))   # gives the canvas the keyboard focus (the console had it)
        self.tap_space()
        self.app.key("t")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Trace", "the Trace ring")
        self.app.key("d")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Draw", "the Draw ring")
        self.app.key(key)
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")

    def holding_shift(self, action):
        """Runs the action with Shift held down (the driver's drag and click have no modifier argument)."""
        self.app.bring_to_front()
        self.app._send([self.app._key(SHIFT)])
        try:
            action()
        finally:
            self.app._send([self.app._key(SHIFT, up=True)])
        self.app.wait_idle()

    def test_a_shift_polyline_point_snaps_where_the_ray_meets_another_line(self):
        self.run_line("doc.add_trace_item(curvy.TraceItem.line(400, 50, 400, 400))")
        self.choose_trace_tool("p")
        self.app.click_at(self.screen(100, 100))
        self.holding_shift(lambda: self.app.click_at(self.screen(397, 103)))
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual(self.read("len(doc.trace_items)"), "2", "the polyline was added")
        self.assertAlmostEqual(self.number("doc.trace_items[1].points[1][0]"), 400.0, delta=0.5, msg="the end lands on the crossing")
        self.assertAlmostEqual(self.number("doc.trace_items[1].points[1][1]"), self.number("doc.trace_items[1].points[0][1]"), delta=0.01, msg="and stays on the horizontal ray")

    def test_a_shift_rectangle_corner_snaps_where_the_diagonal_meets_another_line(self):
        self.run_line("doc.add_trace_item(curvy.TraceItem.line(300, 100, 100, 300))")   # x + y = 400, so it crosses the diagonal at (200, 200)
        self.choose_trace_tool("r")
        self.holding_shift(lambda: self.app.drag(self.screen(100, 100), self.screen(198, 201)))
        self.assertEqual(self.read("len(doc.trace_items)"), "2", "the rectangle was added")
        self.assertAlmostEqual(self.number("doc.trace_items[1].width"), 100.0, delta=0.5, msg="the corner is on the crossing")
        self.assertAlmostEqual(self.number("doc.trace_items[1].height"), 100.0, delta=0.5, msg="and the shape is still square")


if __name__ == "__main__":
    newui_guitest.main()
