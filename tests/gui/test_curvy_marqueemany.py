r"""GUI check that a marquee takes many Paintbrush strokes, with the real mouse: 25 strokes drawn with the Paintbrush, then a freehand loop (and
afterwards a rectangle) dragged round all of them. It reports how long each mouse move took to be answered, so a slow marquee shows up as numbers.

    python D:\code\curvy\tests\gui\test_curvy_marqueemany.py --exe D:\code\curvy\out\build\x64-release\curvy.exe      (add -k Name, --list, --help)
"""
import math
import os
import sys
import time

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
from newui_guitest import _win32 as win32
from curvyCase import CurvyCase
from curvyPen import SyntheticPen

STROKES = 25
MOVE_LIMIT_SECONDS = 5.0


class ManyStrokes(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()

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

    def canvas_box(self):
        canvas = self.app.find("canvas")
        return canvas.x, canvas.y, canvas.w, canvas.h

    def draw_strokes(self):
        x, y, w, h = self.canvas_box()
        self.app.click_at((x + 40, y + h - 40))     # the pasteboard, so the canvas has the keyboard
        self.app.key("shift+b")
        self.app.wait_until(lambda: self.hint_tool() == "Paintbrush", "the Paintbrush")
        columns = 5
        for n in range(STROKES):
            left = x + w * (0.30 + 0.09 * (n % columns))
            top = y + h * (0.30 + 0.08 * (n // columns))
            self.app.drag((int(left), int(top)), (int(left + w * 0.07), int(top + h * 0.04)), steps=16)

    def drag_path(self, points):
        """Left button down at the first point, a move to each of the others, up at the last; the seconds each move took to be answered."""
        a = self.app
        a.bring_to_front()
        a._move_to(points[0])
        a._send([a._mouse(win32.MOUSEEVENTF_LEFTDOWN)])
        seconds = []
        try:
            for p in points[1:]:
                started = time.perf_counter()
                a._move_to(p)
                a.wait_idle()
                seconds.append(time.perf_counter() - started)
        finally:
            a._send([a._mouse(win32.MOUSEEVENTF_LEFTUP)])
        a.wait_idle()
        return seconds

    def report(self, what, seconds):
        print("%s: %d moves, mean %.0f ms, slowest %.0f ms" % (what, len(seconds), 1000 * sum(seconds) / len(seconds), 1000 * max(seconds)))

    def choose_select_region(self, name):
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "the Select tool")
        for _ in range(4):
            if self.hint_keys().startswith("Select region: " + name):
                return
            self.app.key("m")
        self.app.wait_until(lambda: self.hint_keys().startswith("Select region: " + name), "the region " + name)

    def selected(self):
        return int(self.read("len(doc.selection)"))

    def pen_strokes(self, pen):
        """The Paintbrush strokes again, drawn with the synthetic pen at pressures that rise along each stroke."""
        x, y, w, h = self.canvas_box()
        self.app.bring_to_front()
        self.app.click_at((x + 40, y + h - 40))
        self.app.key("shift+b")
        self.app.wait_until(lambda: self.hint_tool() == "Paintbrush", "the Paintbrush")
        for n in range(STROKES):
            left = x + w * (0.30 + 0.09 * (n % 5))
            top = y + h * (0.30 + 0.08 * (n // 5))
            count = 120   # a hand drawn stroke: many reports, a wobble, pressure that rises and falls
            points = [(left + w * 0.07 * i / count, top + h * 0.04 * i / count + 6.0 * math.sin(i * 0.25 + n),
                       0.15 + 0.7 * math.sin(3.1416 * i / count)) for i in range(count + 1)]
            pen.stroke(points)
            self.app.wait_idle()

    def pen_loop(self, pen, loop):
        """The pen pressed on the canvas and moved round `loop`, then lifted: the seconds each report took to be injected."""
        seconds = pen.stroke([(px, py, 0.5) for px, py in loop])
        self.app.wait_idle()
        return seconds

    def test_pen_a_stroke_is_drawn_with_the_paintbrush(self):
        with SyntheticPen(interval=0.002) as pen:
            x, y, w, h = self.canvas_box()
            self.app.bring_to_front()
            self.app.click_at((x + 40, y + h - 40))
            self.app.key("shift+b")
            self.app.wait_until(lambda: self.hint_tool() == "Paintbrush", "the Paintbrush")
            pen.stroke([(x + w * 0.3 + 6 * i, y + h * 0.3 + 3 * i, 0.2 + 0.03 * i) for i in range(30)])
            self.app.wait_idle()
        self.app.wait_until(lambda: self.hint_keys().startswith("Brush stroke added"), "the pen stroke to be added")

    def test_pen_a_freehand_loop_takes_every_stroke_it_encloses(self):
        with SyntheticPen(interval=0.002) as pen:
            self.pen_strokes(pen)
            self.choose_select_region("Freehand")
            x, y, w, h = self.canvas_box()
            cx, cy, rx, ry = x + w * 0.5, y + h * 0.5, w * 0.40, h * 0.32
            loop = [(int(cx + rx * math.cos(6.2831853 * i / 120.0)), int(cy + ry * math.sin(6.2831853 * i / 120.0))) for i in range(121)]
            seconds = self.pen_loop(pen, loop)
        self.report("pen freehand loop", seconds)
        self.assertEqual(STROKES, self.selected(), "the pen loop takes every stroke; status: " + self.hint_keys())

    def test_pen_a_rectangle_takes_every_stroke_it_contains(self):
        with SyntheticPen(interval=0.002) as pen:
            self.pen_strokes(pen)
            self.choose_select_region("Rectangle")
            x, y, w, h = self.canvas_box()
            a, b = (int(x + w * 0.1), int(y + h * 0.1)), (int(x + w * 0.9), int(y + h * 0.8))
            path = [(a[0] + (b[0] - a[0]) * i // 40, a[1] + (b[1] - a[1]) * i // 40) for i in range(41)]
            seconds = self.pen_loop(pen, path)
        self.report("pen rectangle", seconds)
        self.assertEqual(STROKES, self.selected(), "the pen rectangle takes every stroke; status: " + self.hint_keys())

    def test_a_freehand_loop_takes_every_stroke_it_encloses(self):
        self.draw_strokes()
        self.choose_select_region("Freehand")
        x, y, w, h = self.canvas_box()
        cx, cy, rx, ry = x + w * 0.5, y + h * 0.5, w * 0.40, h * 0.32
        loop = [(int(cx + rx * math.cos(6.2831853 * i / 120.0)), int(cy + ry * math.sin(6.2831853 * i / 120.0))) for i in range(121)]
        seconds = self.drag_path(loop)
        self.report("freehand loop", seconds)
        self.assertLess(max(seconds), MOVE_LIMIT_SECONDS)
        self.assertEqual(STROKES, self.selected(), "the loop takes every stroke; status: " + self.hint_keys())

    def test_a_rectangle_takes_every_stroke_it_contains(self):
        self.draw_strokes()
        self.choose_select_region("Rectangle")
        x, y, w, h = self.canvas_box()
        a, b = (int(x + w * 0.1), int(y + h * 0.1)), (int(x + w * 0.9), int(y + h * 0.8))
        path = [(a[0] + (b[0] - a[0]) * i // 40, a[1] + (b[1] - a[1]) * i // 40) for i in range(41)]
        seconds = self.drag_path(path)
        self.report("rectangle", seconds)
        self.assertLess(max(seconds), MOVE_LIMIT_SECONDS)
        self.assertEqual(STROKES, self.selected(), "the rectangle takes every stroke; status: " + self.hint_keys())


if __name__ == "__main__":
    newui_guitest.main()
