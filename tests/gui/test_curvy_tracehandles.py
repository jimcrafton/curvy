r"""GUI check of the Trace select tool's on-canvas handles (the eight scale handles and the rotate knob) and of the card labels that scrub
(drag a label sideways to change its value), driven with the real mouse from a new document.

    python D:\code\curvy\tests\gui\test_curvy_tracehandles.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

The rectangle is added from the console. Click points come from the document coordinates and the canvas rectangle, never hard-coded pixels.
"""
import os
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
from curvyCase import CurvyCase


RECT = (100, 100, 300, 200)        # 200 x 100 points
KNOB_PIXELS = 26                   # the rotate knob stands this many screen pixels above the top edge


class TraceHandlesGui(CurvyCase):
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
        self.run_line("doc.add_trace_item(curvy.TraceItem(%g, %g, %g, %g))" % RECT)
        self.choose_trace_select()
        self.app.click_at(self.screen(150, RECT[1]))               # on the top edge, away from every handle
        self.app.wait_idle()

    def run_line(self, text):
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.app.key("enter")
        self.wait_script_done()

    def transcript(self):
        return self.app.text_of("pyConsoleOutput")

    def number(self, expression):
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.transcript().splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.transcript())
        return float(found[-1][4:])

    def text(self, expression):
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.transcript().splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.transcript())
        return found[-1][4:]

    def box(self):
        return [self.number("doc.trace_items[0]." + name) for name in ("x", "y", "width", "height")]

    def screen(self, x, y):
        canvas = self.app.find("canvas")
        pw, ph = self.page
        zoom = min((canvas.w - 80.0) / pw, (canvas.h - 80.0) / ph, 1.0)
        w_, h_ = pw * zoom, ph * zoom
        pan_x = (canvas.w - w_) * 0.5
        pan_y = (canvas.h - h_) * 0.5 if h_ < canvas.h - 40.0 else 20.0
        return (int(canvas.x + pan_x + x * zoom), int(canvas.y + pan_y + y * zoom))

    def pasteboard(self):
        canvas = self.app.find("canvas")
        return (canvas.x + 40, canvas.y + canvas.h - 40)

    def choose_trace_select(self):
        self.app.click_at(self.pasteboard())
        self.tap_space()
        self.app.key("t")                                          # Document ring: enter the trace layer
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.click_at(self.pasteboard())
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Trace", "the Trace ring")
        self.app.key("s")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the Trace select card")

    def label_of(self, option):
        """The card's caption is an unnamed label 90 px wide at the left of the field, so it is found from the field."""
        field = self.app.find("option_" + option)
        return (int(field.x - 51), int(field.center[1]))

    def scrub(self, option, pixels):
        start = self.label_of(option)
        self.app.drag(start, (start[0] + pixels, start[1]), steps=pixels // 2)
        self.app.wait_idle()

    def test_the_corner_handle_scales_in_proportion(self):
        x, y, w, h = self.box()
        self.app.drag(self.screen(RECT[2], RECT[3]), self.screen(400, 300))
        self.app.wait_idle()
        nx, ny, nw, nh = self.box()
        self.assertAlmostEqual(nx, x, delta=0.5, msg="the opposite corner stays")
        self.assertAlmostEqual(ny, y, delta=0.5)
        self.assertGreater(nw, w + 80, "wider")
        self.assertAlmostEqual(nw / nh, w / h, delta=0.02, msg="Keep proportions is on")

    def test_an_edge_handle_scales_one_way_with_proportions_unlocked(self):
        self.app.click("option_traceSelectLock")
        self.app.wait_idle()
        x, y, w, h = self.box()
        self.app.drag(self.screen(RECT[2], (RECT[1] + RECT[3]) / 2), self.screen(RECT[2] + 100, (RECT[1] + RECT[3]) / 2))
        self.app.wait_idle()
        nx, ny, nw, nh = self.box()
        self.assertGreater(nw, w + 80, "wider")
        self.assertAlmostEqual(nh, h, delta=0.5, msg="unlocked: the height is untouched")
        self.assertAlmostEqual(nx, x, delta=0.5, msg="the left edge stays")

    def test_a_scale_drag_is_one_undo_step(self):
        before = self.box()
        self.app.drag(self.screen(RECT[2], RECT[3]), self.screen(400, 300))
        self.app.wait_idle()
        self.assertGreater(self.box()[2], before[2] + 80)
        self.app.key("ctrl+z")
        self.app.wait_idle()
        for was, now in zip(before, self.box()):
            self.assertAlmostEqual(was, now, delta=0.01)

    def test_the_rotate_knob_turns_the_rectangle_a_quarter(self):
        knob = self.screen(200, RECT[1])
        self.app.drag((knob[0], knob[1] - KNOB_PIXELS), self.screen(300, 150))   # from straight above the centre to straight right of it
        self.app.wait_idle()
        self.assertEqual(self.text("doc.trace_items[0].kind"), "polyline", "a turned rectangle becomes a closed polyline")
        _, _, w, h = self.box()
        self.assertAlmostEqual(w, 100.0, delta=8.0, msg="200 x 100 turned 90 degrees is 100 x 200")
        self.assertAlmostEqual(h, 200.0, delta=8.0)
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(self.text("doc.trace_items[0].kind"), "rect", "one undo brings the rectangle back")

    def test_scrubbing_the_x_label_moves_the_shape_sideways(self):
        x, y, w, h = self.box()
        self.scrub("traceSelectX", 40)
        nx, ny, nw, nh = self.box()
        self.assertGreater(nx, x + 10, "dragging the label right moved the shape right")
        self.assertAlmostEqual(ny, y, delta=0.01)
        self.assertAlmostEqual(nw, w, delta=0.01)

    def test_scrubbing_the_width_label_resizes_it_and_one_undo_returns_it(self):
        x, y, w, h = self.box()
        self.scrub("traceSelectWidth", 50)
        nx, ny, nw, nh = self.box()
        self.assertGreater(nw, w + 10, "wider")
        self.assertAlmostEqual(nw / nh, w / h, delta=0.02, msg="Keep proportions is on")
        self.assertAlmostEqual(nx, x, delta=0.01, msg="the top left corner stays")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertAlmostEqual(self.box()[2], w, delta=0.01, msg="the whole scrub was one step")

    def test_scrubbing_the_rotate_label_turns_the_shape(self):
        self.scrub("traceSelectRotate", 30)
        self.assertEqual(self.text("doc.trace_items[0].kind"), "polyline")
        _, _, w, h = self.box()
        self.assertGreater(h, 100.0 + 10.0, "a rectangle turned 30 degrees is taller than before")
        self.assertGreater(w, 200.0, "and wider")


if __name__ == "__main__":
    newui_guitest.main()
