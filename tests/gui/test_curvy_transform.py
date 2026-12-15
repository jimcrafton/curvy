r"""GUI check of moving, nudging, scaling and rotating on the canvas with the Select tool (ED-06), with real mouse and keyboard.

    python tests\gui\test_curvy_transform.py --exe out\build\x64-release\curvy.exe

A Freehand stroke is drawn with the mouse; its first point and its length give the document-to-screen mapping. The Select tool drags it
(one "Move", undone with Ctrl+Z), Alt-drags a copy and Ctrl+D repeats that offset, nudges it with the arrow keys (a run of nudges is one
undo step), and a circle added through the console is scaled by a corner with Shift and rotated by the knob with Shift (15 degree steps).
A circle's pivot mark is dragged onto its box's corner (ED-07, one "Move Pivot") and a double-click on it puts it back at the centre.
Boxes and transforms are read through the console panel.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from newui_guitest import _win32 as w
from curvyCase import CurvyCase

VK_SHIFT = 0x10
VK_ALT = 0x12
KNOB_PIXELS = 26          # boxhandles::kRotateOffset


class TransformOnCanvas(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()
        self.draw_stroke()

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

    def canvas_point(self, fx, fy):
        canvas = self.app.find("canvas")
        return (int(canvas.x + canvas.w * fx), int(canvas.y + canvas.h * fy))

    def draw_stroke(self):
        self.app.click_at(self.canvas_point(0.1, 0.9))
        self.app.key("b")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "Freehand to be the tool")
        self.start, end = self.canvas_point(0.2, 0.3), self.canvas_point(0.45, 0.3)
        self.app.drag(self.start, end, steps=24)
        self.app.wait_idle()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be the tool")
        values = [float(v) for v in self.read("'%g %g %g' % (doc.points(doc.layers[0].items[0])[0][0], doc.points(doc.layers[0].items[0])[0][1], "
                                              "doc.points(doc.layers[0].items[0])[-1][0])").split()]
        self.origin = (values[0], values[1])
        self.zoom = (end[0] - self.start[0]) / (values[2] - values[0])
        self.mid = self.canvas_point(0.4, 0.3)   # on the stroke, away from its pivot marks at the box's centre (ED-07)

    def screen(self, x, y):
        return (int(round(self.start[0] + (x - self.origin[0]) * self.zoom)), int(round(self.start[1] + (y - self.origin[1]) * self.zoom)))

    def document(self, point):
        return (self.origin[0] + (point[0] - self.start[0]) / self.zoom, self.origin[1] + (point[1] - self.start[1]) / self.zoom)

    def box(self, index=0):
        return [float(v) for v in self.read("' '.join('%%.3f' %% v for v in doc.items_box([doc.layers[0].items[%d]]))" % index).split()]

    def item_count(self):
        return int(self.read("len(doc.layers[0].items)"))

    def drag_holding(self, vk, start, end, steps=12):
        """A drag with a modifier key held from before the press to after the release."""
        app = self.app
        app.bring_to_front()
        app._require_ours_at(start)
        app._move_to(start)
        app._send([app._key(vk), app._mouse(w.MOUSEEVENTF_LEFTDOWN)])
        for i in range(1, steps + 1):
            app._move_to((start[0] + (end[0] - start[0]) * i // steps, start[1] + (end[1] - start[1]) * i // steps))
            app.wait_idle()
        app._send([app._mouse(w.MOUSEEVENTF_LEFTUP), app._key(vk, up=True)])
        app.wait_idle()

    def assert_moved(self, before, after, dx, dy, places=1.5):
        self.assertAlmostEqual(after[0] - before[0], dx, delta=places, msg="%s -> %s" % (before, after))
        self.assertAlmostEqual(after[1] - before[1], dy, delta=places, msg="%s -> %s" % (before, after))

    def test_a_drag_moves_the_stroke_as_one_step_and_ctrl_z_puts_it_back(self):
        before = self.box()
        self.app.drag(self.mid, (self.mid[0] + 60, self.mid[1] + 40), steps=12)
        self.app.wait_idle()
        self.assert_moved(before, self.box(), 60 / self.zoom, 40 / self.zoom)
        self.assertEqual("Move", self.read("doc.undo_description"))
        self.app.click_at(self.canvas_point(0.9, 0.9))
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assert_moved(before, self.box(), 0.0, 0.0)

    def test_alt_drag_makes_a_moved_copy_and_ctrl_d_repeats_the_offset(self):
        self.app.click_at(self.mid)
        self.app.wait_idle()
        before = self.box()
        self.drag_holding(VK_ALT, self.mid, (self.mid[0] + 80, self.mid[1]))
        self.assertEqual(2, self.item_count())
        self.assert_moved(before, self.box(0), 0.0, 0.0)
        self.assert_moved(before, self.box(1), 80 / self.zoom, 0.0)
        self.assertEqual("Duplicate", self.read("doc.undo_description"))

        self.app.click_at((self.mid[0] + 80, self.mid[1]))                 # the copy, still selected; the canvas has the keyboard
        self.app.wait_idle()
        self.app.key("ctrl+d")
        self.app.wait_until(lambda: self.item_count() == 3, "Ctrl+D to repeat the Alt-drag")
        self.assert_moved(before, self.box(2), 160 / self.zoom, 0.0)

        self.app.click_at(self.canvas_point(0.9, 0.9))
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(1, self.item_count(), "the Alt-drag undoes as one step")

    def test_arrow_keys_nudge_and_a_run_of_nudges_is_one_step(self):
        before = self.box()
        self.app.click_at(self.mid)                                          # selects it and gives the canvas the keyboard
        self.app.wait_idle()
        self.app.key("right")
        self.app.key("right")
        self.app.key("right")
        self.app.key("shift+down")
        self.app.wait_idle()
        self.assert_moved(before, self.box(), 3.0, 10.0, places=0.01)
        self.app.click_at(self.mid)                                          # the console took the keyboard
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assert_moved(before, self.box(), 0.0, 0.0, places=0.01)

    def test_a_corner_with_shift_scales_in_proportion_and_the_knob_with_shift_turns_by_steps(self):
        cx, cy = self.document(self.canvas_point(0.6, 0.6))
        r = 50.0 / self.zoom
        self.run_line("doc.layers[0].add_circle(%g, %g, %g)" % (cx, cy, r))
        centre = self.screen(cx, cy)
        self.app.click_at(centre)
        self.app.wait_idle()

        corner = self.screen(cx + r, cy + r)
        self.drag_holding(VK_SHIFT, corner, (corner[0] + 50, corner[1] + 20))
        scaled = self.box(1)
        width, height = scaled[2] - scaled[0], scaled[3] - scaled[1]
        self.assertAlmostEqual(width, height, delta=0.5, msg="in proportion: %s" % scaled)
        self.assertGreater(width, 2 * r + 20 / self.zoom)
        self.assertAlmostEqual(scaled[0], cx - r, delta=1.0, msg="about the opposite corner")
        self.assertEqual("Scale", self.read("doc.undo_description"))

        self.app.click_at(centre)
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertAlmostEqual(self.box(1)[2] - self.box(1)[0], 2 * r, delta=0.5)

        self.app.click_at(centre)
        self.app.wait_idle()
        top = self.screen(cx, cy - r)
        knob = (top[0], top[1] - KNOB_PIXELS)
        self.drag_holding(VK_SHIFT, knob, (centre[0] + 120, centre[1] + 6))
        self.assertEqual("90.0", self.read("round(doc.shape_transform(doc.layers[0].items[1])['rot'], 3)"))
        self.assertEqual("Rotate", self.read("doc.undo_description"))
        self.app.click_at(centre)
        self.app.wait_idle()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("0.0", self.read("round(doc.shape_transform(doc.layers[0].items[1])['rot'], 3)"))

    def shape_pivot(self):
        return [float(v) for v in self.read("'%.3f %.3f' % [p[1:] for p in selection.pivots() if p[0] == 'shape'][0]").split()]

    def test_dragging_the_pivot_mark_moves_only_the_pivot_and_a_double_click_centres_it(self):
        cx, cy = self.document(self.canvas_point(0.6, 0.6))
        r = 50.0 / self.zoom
        self.run_line("doc.layers[0].add_circle(%g, %g, %g)" % (cx, cy, r))
        centre = self.screen(cx, cy)
        self.app.click_at(self.screen(cx + r * 0.6, cy))
        self.app.wait_idle()
        pivot = self.shape_pivot()
        self.assertAlmostEqual(pivot[0], cx, delta=0.5)
        self.assertAlmostEqual(pivot[1], cy, delta=0.5)

        before = self.box(1)
        corner = self.screen(cx + r, cy + r)
        self.app.drag(centre, (corner[0] + 2, corner[1] - 2), steps=12)
        self.app.wait_idle()
        self.assertEqual("Move Pivot", self.read("doc.undo_description"))
        pivot = self.shape_pivot()
        self.assertAlmostEqual(pivot[0], cx + r, delta=0.01, msg="snapped to the box's corner")
        self.assertAlmostEqual(pivot[1], cy + r, delta=0.01)
        self.assert_moved(before, self.box(1), 0.0, 0.0, places=0.01)

        self.app.double_click(corner)
        self.app.wait_idle()
        pivot = self.shape_pivot()
        self.assertAlmostEqual(pivot[0], cx, delta=0.05, msg="the double-click put it back at the centre")
        self.assertAlmostEqual(pivot[1], cy, delta=0.05)
        self.assert_moved(before, self.box(1), 0.0, 0.0, places=0.01)


if __name__ == "__main__":
    newui_guitest.main()
