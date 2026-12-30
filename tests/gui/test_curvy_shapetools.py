r"""GUI check of the Rectangle and Ellipse tools (TC-14) with the real mouse and keyboard: R and E pick them on the canvas, a drag draws a live
shape that shows in the Outline panel as "Rectangle 1", "Ellipse 1" ... (TC-16 labels; the nodes are Rectangle1 ...), Shift keeps it square, Alt grows it from the press, the press snaps to a trace
rectangle's corner, two can be drawn in a row, and Ctrl+Z takes the last one away. TC-15: Y, Shift+Y and \ pick the Polygon, Star and Line
tools; the polygon and star drag from the centre (Shift upright), the line from end to end (Shift on 45 degrees, stroke only); Up / Down
while dragging a star change its points for the next star too; Ctrl+Z takes each away.

    python tests\gui\test_curvy_shapetools.py --exe out\build\x64-release\curvy.exe

setUp draws one rectangle to learn the document-to-screen mapping (its press, release and its x, y, width, height read through the console),
then undoes it. Shapes are read back through the console (`doc.shape_node(item)['width']`), the Outline's rows with the tree query.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from newui_guitest import _win32 as w
from curvyCase import CurvyCase
from test_curvy_keyboard import KeyboardCase

VK_SHIFT = 0x10
VK_ALT = 0x12
VK_UP = 0x26
VK_DOWN = 0x28
VK_BACKSLASH = 0xDC


class ShapeTools(KeyboardCase):
    def setUp(self):
        self.make_settings_file("{ " + CurvyCase.TALL_WINDOW + "panels: { outline: {}, pyconsole: {}, pyeditor: { hidden: true }, document: { hidden: true }, "
                                "node: { hidden: true }, transform: { hidden: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                                "assets: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, preview: { hidden: true }, xsheet: { hidden: true } } }")
        CurvyCase.setUp(self)
        self.open_document()
        self.choose("r", "Rectangle")
        start, end = self.canvas_point(0.3, 0.3), self.canvas_point(0.5, 0.45)
        self.app.drag(start, end, steps=12)
        self.app.wait_idle()
        x, y, width = self.params(0, "x", "y", "width")
        self.zoom = (end[0] - start[0]) / width
        self.start, self.origin = start, (x, y)
        self.undo()
        self.assertEqual("0", self.read("len(doc.layers)"), "the calibration rectangle and its layer were one step")

    def canvas_point(self, fx, fy):
        canvas = self.app.find("canvas")
        return (int(canvas.x + canvas.w * fx), int(canvas.y + canvas.h * fy))

    def screen(self, x, y):
        return (int(round(self.start[0] + (x - self.origin[0]) * self.zoom)), int(round(self.start[1] + (y - self.origin[1]) * self.zoom)))

    def choose(self, key, title):
        self.focus_pasteboard()
        self.app.key(key)
        self.app.wait_until(lambda: self.hint_tool() == title, title + " to be the tool")

    def undo(self):
        self.focus_pasteboard()                                   # the console took the keyboard; a click with a shape tool draws nothing
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def params(self, index, *names):
        expression = "' '.join('%%.4f' %% doc.shape_node(doc.layers[0].items[%d])[n] for n in %r)" % (index, list(names))
        return [float(v) for v in self.read(expression).split()]

    def item_count(self):
        return int(self.read("len(doc.layers[0].items) if doc.layers else 0"))

    def outline_names(self):
        return [row.text for row in self.app.tree("outlineTree")]

    def drag_holding(self, vk, start, end, steps=12):
        """A drag with a modifier key held from before the press to after the release. The key goes up only once the release was handled:
        newui reads Alt for a mouse event with GetAsyncKeyState, so a key-up sent with the button-up would already count."""
        app = self.app
        app.bring_to_front()
        app._require_ours_at(start)
        app._move_to(start)
        app._send([app._key(vk), app._mouse(w.MOUSEEVENTF_LEFTDOWN)])
        for i in range(1, steps + 1):
            app._move_to((start[0] + (end[0] - start[0]) * i // steps, start[1] + (end[1] - start[1]) * i // steps))
            app.wait_idle()
        app._send([app._mouse(w.MOUSEEVENTF_LEFTUP)])
        app.wait_idle()
        app._send([app._key(vk, up=True)])
        app.wait_idle()

    def test_r_and_e_draw_a_rectangle_and_an_ellipse_that_show_in_the_outline(self):
        self.choose("r", "Rectangle")
        self.app.drag(self.screen(100, 100), self.screen(220, 180), steps=12)
        self.app.wait_idle()
        x, y, width, height = self.params(0, "x", "y", "width", "height")
        self.assertAlmostEqual(100.0, x, delta=1.5)
        self.assertAlmostEqual(120.0, width, delta=1.5)
        self.assertAlmostEqual(80.0, height, delta=1.5)
        self.assertEqual("Add Rectangle", self.read("doc.undo_description"))

        self.choose("e", "Ellipse")
        self.app.drag(self.screen(300, 100), self.screen(400, 160), steps=12)
        self.app.wait_idle()
        cx, rx, ry = self.params(1, "cx", "rx", "ry")
        self.assertAlmostEqual(350.0, cx, delta=1.5)
        self.assertAlmostEqual(50.0, rx, delta=1.5)
        self.assertAlmostEqual(30.0, ry, delta=1.5)
        self.app.wait_until(lambda: any("Ellipse 1" in n for n in self.outline_names()), "Ellipse 1 in the Outline")
        names = self.outline_names()
        self.assertTrue(any("Rectangle 1" in n for n in names), names)
        self.assertEqual("Ellipse", self.hint_tool(), "the tool stays current")

    def test_shift_keeps_it_square_and_alt_grows_it_from_the_press(self):
        self.choose("r", "Rectangle")
        self.drag_holding(VK_SHIFT, self.screen(100, 100), self.screen(220, 160))
        width, height = self.params(0, "width", "height")
        self.assertAlmostEqual(width, height, delta=0.01)
        self.assertAlmostEqual(120.0, width, delta=1.5)

        self.choose("e", "Ellipse")
        self.drag_holding(VK_ALT, self.screen(350, 300), self.screen(410, 340))
        cx, cy, rx, ry = self.params(1, "cx", "cy", "rx", "ry")
        self.assertAlmostEqual(350.0, cx, delta=1.5, msg="the press is the centre")
        self.assertAlmostEqual(300.0, cy, delta=1.5)
        self.assertAlmostEqual(60.0, rx, delta=1.5)
        self.assertAlmostEqual(40.0, ry, delta=1.5)

    def test_the_press_snaps_to_a_trace_rectangles_corner(self):
        self.run_line("doc.add_trace_item(curvy.TraceItem(100, 100, 200, 180))")
        self.choose("r", "Rectangle")
        press = self.screen(200, 180)
        self.app.drag((press[0] + 3, press[1] - 2), self.screen(300, 260), steps=12)
        self.app.wait_idle()
        x, y = self.params(0, "x", "y")
        self.assertAlmostEqual(200.0, x, delta=0.01, msg="snapped onto the corner")
        self.assertAlmostEqual(180.0, y, delta=0.01)

    def drag_pressing(self, keys, start, end, steps=12):
        """A drag that presses the virtual keys `keys` (one after another) halfway, with the button held."""
        app = self.app
        app.bring_to_front()
        app._require_ours_at(start)
        app._move_to(start)
        app._send([app._mouse(w.MOUSEEVENTF_LEFTDOWN)])
        for i in range(1, steps + 1):
            app._move_to((start[0] + (end[0] - start[0]) * i // steps, start[1] + (end[1] - start[1]) * i // steps))
            app.wait_idle()
            if i == steps // 2:
                for vk in keys:
                    app._send([app._key(vk), app._key(vk, up=True)])
                    app.wait_idle()
        app._send([app._mouse(w.MOUSEEVENTF_LEFTUP)])
        app.wait_idle()

    def test_y_shift_y_and_backslash_draw_a_polygon_a_star_and_a_line_that_undo(self):
        self.choose("y", "Polygon")
        self.app.drag(self.screen(200, 200), self.screen(260, 200), steps=12)
        self.app.wait_idle()
        cx, cy, radius, rotation = self.params(0, "cx", "cy", "radius", "rotation")
        self.assertAlmostEqual(200.0, cx, delta=1.5, msg="the press is the centre")
        self.assertAlmostEqual(200.0, cy, delta=1.5)
        self.assertAlmostEqual(60.0, radius, delta=1.5)
        self.assertAlmostEqual(90.0, rotation, delta=2.0, msg="the first corner points at the pointer, to the right")
        self.assertEqual("Add Polygon", self.read("doc.undo_description"))

        self.choose("shift+y", "Star")
        self.app.drag(self.screen(400, 200), self.screen(400, 120), steps=12)   # clear of the polygon's corners, which it would line up with
        self.app.wait_idle()
        outer, rotation = self.params(1, "outer", "rotation")
        self.assertAlmostEqual(80.0, outer, delta=1.5)
        self.assertAlmostEqual(0.0, rotation, delta=2.0, msg="dragged straight up: a tip straight up")
        self.assertEqual("Add Star", self.read("doc.undo_description"))

        self.choose(VK_BACKSLASH, "Line")
        self.app.drag(self.screen(100, 350), self.screen(240, 380), steps=12)
        self.app.wait_idle()
        x1, y1, x2, y2 = self.params(2, "x1", "y1", "x2", "y2")
        self.assertAlmostEqual(100.0, x1, delta=1.5)
        self.assertAlmostEqual(350.0, y1, delta=1.5)
        self.assertAlmostEqual(240.0, x2, delta=1.5)
        self.assertAlmostEqual(380.0, y2, delta=1.5)
        self.assertEqual("Add Line", self.read("doc.undo_description"))
        self.assertEqual("True", self.read("doc.fill(doc.layers[0].items[2]) is None and doc.stroke(doc.layers[0].items[2]) is not None"),
                         "a line is stroke only")
        self.app.wait_until(lambda: any("Line 1" in n for n in self.outline_names()), "Line 1 in the Outline")
        names = self.outline_names()
        self.assertTrue(any("Polygon 1" in n for n in names), names)
        self.assertTrue(any("Star 1" in n for n in names), names)
        self.assertEqual("Line", self.hint_tool(), "the tool stays current")

        for left in (2, 1, 0):
            self.undo()
            self.assertEqual(left, self.item_count())

    def test_shift_keeps_the_polygon_and_star_upright_and_the_line_on_45_degrees(self):
        self.choose("y", "Polygon")
        self.drag_holding(VK_SHIFT, self.screen(200, 200), self.screen(250, 230))
        radius, rotation = self.params(0, "radius", "rotation")
        self.assertAlmostEqual(0.0, rotation, delta=0.01, msg="upright")
        self.assertAlmostEqual((50.0 ** 2 + 30.0 ** 2) ** 0.5, radius, delta=1.5)

        self.choose("shift+y", "Star")
        self.drag_holding(VK_SHIFT, self.screen(400, 200), self.screen(440, 240))
        (rotation,) = self.params(1, "rotation")
        self.assertAlmostEqual(0.0, rotation, delta=0.01)

        self.choose(VK_BACKSLASH, "Line")
        self.drag_holding(VK_SHIFT, self.screen(100, 350), self.screen(200, 362))
        x2, y2 = self.params(2, "x2", "y2")
        self.assertAlmostEqual(350.0, y2, delta=0.5, msg="nearly level is level")
        self.assertAlmostEqual(200.0, x2, delta=1.5)
        self.drag_holding(VK_SHIFT, self.screen(100, 450), self.screen(170, 512))
        x1, y1, x2, y2 = self.params(3, "x1", "y1", "x2", "y2")
        self.assertAlmostEqual(x2 - x1, y2 - y1, delta=0.5, msg="on the 45-degree ray")

    def test_up_and_down_while_dragging_a_star_change_its_points_and_the_next_star_keeps_them(self):
        self.choose("shift+y", "Star")
        self.app.drag(self.screen(200, 200), self.screen(200, 150), steps=12)
        self.app.wait_idle()
        (before,) = self.params(0, "points")
        self.drag_pressing([VK_UP, VK_UP, VK_UP, VK_DOWN], self.screen(400, 200), self.screen(400, 150))
        (points,) = self.params(1, "points")
        self.assertEqual(before + 2, points)
        self.assertEqual(2, self.item_count(), "the arrows did not nudge the shape the drag will make, nor the one before")
        x0 = self.params(0, "cx")[0]
        self.assertAlmostEqual(200.0, x0, delta=1.5, msg="the first star did not move")
        self.app.drag(self.screen(300, 350), self.screen(300, 300), steps=12)
        self.app.wait_idle()
        self.assertEqual(points, self.params(2, "points")[0], "kept for the next star")

    def test_two_in_a_row_and_ctrl_z_takes_the_last_away(self):
        self.choose("r", "Rectangle")
        self.app.drag(self.screen(100, 100), self.screen(180, 160), steps=12)
        self.app.wait_idle()
        self.app.drag(self.screen(250, 100), self.screen(330, 160), steps=12)
        self.app.wait_idle()
        self.assertEqual(2, self.item_count())
        self.app.wait_until(lambda: any("Rectangle 2" in n for n in self.outline_names()), "Rectangle 2 in the Outline")
        self.undo()
        self.assertEqual(1, self.item_count())
        self.app.wait_until(lambda: not any("Rectangle 2" in n for n in self.outline_names()), "Rectangle 2 to leave the Outline")
        self.assertTrue(any("Rectangle 1" in n for n in self.outline_names()))


if __name__ == "__main__":
    newui_guitest.main()
