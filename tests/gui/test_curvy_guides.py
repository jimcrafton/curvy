r"""GUI check of the guide drag gesture (GuideDrag) next to the trace tools, with real mouse and keyboard.

    python tests\gui\test_curvy_guides.py --exe out\build\x64-release\curvy.exe

Guides and trace shapes are added and read back through the console panel. Click points come from the drawn document coordinates and the
canvas rectangle (the page is centred at the fit zoom), never hard-coded pixels.
"""
import os
import re
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class GuideDragGui(CurvyCase):
    def setUp(self):
        # A window that fits this screen (the shared TALL_WINDOW reaches under the taskbar here, so the pasteboard click is covered).
        settings = self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980")
        self.make_settings_file(settings.replace("{ ", "{ workspace: { rulersVisible: true }, ", 1))
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()
        self.run_line("print('PAGE', doc.page_width, doc.page_height)")
        page = [l for l in self.transcript().splitlines() if l.startswith("PAGE ")][-1].split()
        self.page = (float(page[1]), float(page[2]))
        self.run_line("doc.guides_visible = True")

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

    def guides(self):
        return self.read("[(g.vertical, round(g.position, 1)) for g in doc.guides]")

    def trace_count(self):
        return int(self.read("len(doc.trace_items)"))

    def screen(self, x, y):
        canvas = self.app.find("canvas")
        pw, ph = self.page
        zoom = min((canvas.w - 80.0) / pw, (canvas.h - 80.0) / ph, 1.0)
        w_, h_ = pw * zoom, ph * zoom
        pan_x = (canvas.w - w_) * 0.5
        pan_y = (canvas.h - h_) * 0.5 if h_ < canvas.h - 40.0 else 20.0
        return (int(canvas.x + pan_x + x * zoom), int(canvas.y + pan_y + y * zoom))

    def choose_trace_line(self):
        """The Trace slot of the Document ring (Space with the pointer on the grey workspace)."""
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))   # gives the canvas the keyboard focus (the console had it)
        self.tap_space()
        self.app.key("t")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")

    def test_a_guide_is_picked_up_and_moved_by_the_select_tool(self):
        self.run_line("doc.add_guide(True, 200)")
        self.app.drag(self.screen(200, 300), self.screen(260, 300))
        self.assertEqual(self.read("len(doc.guides)"), "1")
        self.assertAlmostEqual(float(self.read("doc.guides[0].position")), 260.0, delta=3.0, msg="moved by the drag, give or take a pixel")

    def test_a_trace_tool_draws_from_a_press_on_a_guide_and_leaves_the_guide_alone(self):
        self.run_line("doc.add_guide(True, 200)")
        self.choose_trace_line()
        self.app.drag(self.screen(200, 300), self.screen(260, 340))
        self.assertEqual(self.guides(), "[(True, 200.0)]", "the guide did not move")
        self.assertEqual(self.trace_count(), 1, "a trace line was drawn")
        self.assertEqual(self.read("doc.trace_items[0].x"), "200.0", "and it starts on the guide")

    def test_a_trace_tool_still_pulls_a_new_guide_out_of_a_ruler(self):
        self.choose_trace_line()
        canvas = self.app.find("canvas")
        self.app.drag((canvas.x + 150, canvas.y + 6), self.screen(300, 250))
        self.assertEqual(len(re.findall(r"\(False", self.guides())), 1, self.guides())
        self.assertEqual(self.trace_count(), 0, "the drag made a guide, not a trace line")


if __name__ == "__main__":
    newui_guitest.main()
