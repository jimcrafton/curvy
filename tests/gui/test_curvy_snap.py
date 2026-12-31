r"""GUI check of the snap toggles of the Trace ring, with real mouse and keyboard.

    python tests\gui\test_curvy_snap.py --exe out\build\x64-release\curvy.exe

The Snap slot (key N) switches snapping on or off; its option box (Shift + N) opens the Snap card with the individual snaps. The flags are
read back through the console's `doc.snap_options`, which is the editor's own settings, so the check sees what the card changed.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class SnapGui(CurvyCase):
    def setUp(self):
        # A window that fits this screen (the shared TALL_WINDOW reaches under the taskbar here).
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

    def flag(self, name):
        return self.read("doc.snap_options." + name) == "True"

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

    def open_trace_ring(self):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Trace", "the Trace ring")

    def test_the_snap_slot_switches_snapping_off_and_on(self):
        self.choose_trace_line()
        self.assertTrue(self.flag("enabled"))
        self.open_trace_ring()
        self.app.key("n")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.assertFalse(self.flag("enabled"))
        self.open_trace_ring()
        self.app.key("n")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.assertTrue(self.flag("enabled"))

    def test_the_option_box_opens_the_card_and_a_toggle_changes_one_snap(self):
        self.choose_trace_line()
        self.open_trace_ring()
        self.app.key("shift+n")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the Snap card to show")
        for name in ("snapEnabled", "snapPoints", "snapEdges", "snapCrossings", "snapGuides", "snapLineUp", "snapPerspective"):
            self.assertGreater(self.app.find("option_" + name).h, 0, name + " is on the card")
        self.app.click("option_snapPoints")
        self.app.wait_idle()
        self.app.key("escape")   # before any console read: the console would take the key focus
        self.app.wait_until(lambda: not self.app.find("toolOptionsCard").visible, "the card to close")
        self.assertFalse(self.flag("points"))
        self.assertTrue(self.flag("edges"), "only the one snap changed")

    def test_the_keys_switch_the_grid_and_a_line_starts_on_it(self):
        self.run_line("o = doc.snap_options; o.grid_size = 50; o.artboards = False; doc.snap_options = o")
        self.assertFalse(self.flag("grid"))
        self.choose_trace_line()
        self.app.key("ctrl+shift+'")
        self.app.wait_idle()
        corner = self.screen(150, 250)
        self.app.drag((corner[0] + 4, corner[1] + 4), self.screen(330, 330))
        self.assertTrue(self.flag("grid"))
        self.assertEqual(self.read("doc.trace_items[0].x"), "150.0")
        self.assertEqual(self.read("doc.trace_items[0].y"), "250.0")

    def test_with_snapping_off_a_trace_line_starts_where_the_pointer_is(self):
        self.run_line("doc.add_trace_item(curvy.TraceItem(100, 100, 300, 250))")
        self.choose_trace_line()
        corner = self.screen(100, 100)
        near = (corner[0] + 3, corner[1] + 3)
        self.app.drag(near, self.screen(400, 400))
        self.assertEqual(self.read("doc.trace_items[1].x"), "100.0", "on, the start snaps to the corner")

        self.run_line("o = doc.snap_options; o.enabled = False; doc.snap_options = o")
        self.app.drag(near, self.screen(420, 420))
        self.assertNotEqual(self.read("doc.trace_items[2].x"), "100.0", "off, it stays where the pointer was")


if __name__ == "__main__":
    newui_guitest.main()
