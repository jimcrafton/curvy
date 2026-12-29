r"""GUI check of the Pen (docs/pen-plan.md, PI-25) with the real mouse and keyboard: a closed shape of corners and smooth points with P, Enter and
Escape, Backspace and Ctrl+Z while drawing, Space and Alt while a handle is dragged, drawing on from an open path's end, adding, converting
and deleting a point, and undo.

    python tests\gui\test_curvy_pen.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths  # noqa: F401  (finds newui_guitest)
import newui_guitest
from test_curvy_traceimage import TraceImageGui

VK_SPACE, VK_ALT = 0x20, 0x12


class PenGui(TraceImageGui):
    def setUp(self):
        super().setUp()
        self.run_line("layer = doc.add_layer('Ink')")
        self.start_pen()

    def start_pen(self):
        """The canvas has the keyboard after a click on the pasteboard with the Select tool."""
        self.app.key("escape")
        self.app.click_at(self.pasteboard())
        self.app.key("v")
        self.app.click_at(self.pasteboard())
        self.app.key("p")
        self.app.wait_until(lambda: self.hint_tool() == "Pen", "the Pen")

    def click(self, x, y):
        self.app.click_at(self.screen(x, y))
        self.app.wait_idle()

    def drag(self, a, b):
        self.app.drag(self.screen(*a), self.screen(*b))
        self.app.wait_idle()

    def hold(self, a, b):
        """The button down at a and moved to b, and left down."""
        self.app._move_to(self.screen(*a))
        self.app._send([self.app._mouse(0x0002)])
        self.move(b)

    def move(self, to):
        self.app._move_to(self.screen(*to))
        self.app.wait_idle()

    def let_go(self):
        self.app._send([self.app._mouse(0x0004)])
        self.app.wait_idle()

    def paths(self):
        return int(self.read("len(layer.items)"))

    def points(self, i=-1):
        text = self.read("[(round(q.x), round(q.y), q.type) for q in layer.items[%d].points]" % i)
        return eval(text)

    def assertAt(self, got, x, y, within=2):
        self.assertAlmostEqual(got[0], x, delta=within)
        self.assertAlmostEqual(got[1], y, delta=within)

    def test_a_closed_shape_of_corners_and_smooth_points(self):
        self.click(150, 200)
        self.drag((300, 150), (360, 150))
        self.click(450, 300)
        self.click(150, 200)
        self.app.wait_until(lambda: self.hint_keys() == "Add Path", "the path, hint is " + repr(self.hint_keys()))
        points = self.points()
        self.assertEqual(["corner", "symmetric", "corner"], [p[2] for p in points])
        self.assertAt(points[1], 300, 150)
        self.assertEqual("True", self.read("layer.items[0].points[0].closed"))
        self.start_pen()
        self.app.key("ctrl+z")
        self.app.wait_until(lambda: self.hint_keys() == "Undo Add Path", "the one step")
        self.assertEqual(0, self.paths())

    def test_backspace_and_undo_take_back_a_point_and_enter_ends_an_open_path(self):
        self.click(150, 200)
        self.click(250, 200)
        self.click(350, 200)
        self.click(350, 300)
        self.app.key("backspace")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.click(250, 350)
        self.app.key("enter")
        self.app.wait_until(lambda: self.hint_keys() == "Add Path", "the path")
        points = self.points()
        self.assertEqual(3, len(points))
        self.assertAt(points[2], 250, 350)
        self.assertEqual("False", self.read("layer.items[0].points[0].closed"))

    def test_space_moves_the_point_and_alt_breaks_its_handle_while_it_is_dragged(self):
        self.click(150, 200)
        self.hold((320, 200), (360, 200))
        self.app._send([self.app._key(VK_SPACE)])
        self.move((360, 260))
        self.app._send([self.app._key(VK_SPACE, up=True)])
        self.app.wait_idle()
        self.app._send([self.app._key(VK_ALT)])
        self.move((320, 320))
        self.let_go()
        self.app._send([self.app._key(VK_ALT, up=True)])
        self.app.wait_idle()
        self.assertFalse(self.ring_open(), "Space was the pen's")
        self.click(450, 260)
        self.app.key("enter")
        self.app.wait_until(lambda: self.hint_keys() == "Add Path", "the path, hint is " + repr(self.hint_keys()))
        points = self.points()
        self.assertAt(points[1], 320, 260)
        self.assertEqual("corner", points[1][2])
        into, out = eval(self.read("(layer.items[0].points[1].in_, layer.items[0].points[1].out)"))
        self.assertAt(into, 280, 260)
        self.assertAt(out, 320, 320)

    def test_draw_on_from_an_end_then_add_convert_and_delete_a_point(self):
        self.click(150, 200)
        self.click(300, 200)
        self.app.key("escape")
        self.app.wait_until(lambda: self.hint_keys() == "Add Path", "the path")
        self.click(300, 200)
        self.click(300, 350)
        self.app.key("enter")
        self.app.wait_until(lambda: self.hint_keys() == "Continue Path", "the longer path, hint is " + repr(self.hint_keys()))
        self.assertEqual(1, self.paths())
        self.assertEqual(3, len(self.points()))
        self.start_pen_on_the_path()
        self.click(225, 200)
        self.assertEqual("Add Point", self.hint_keys())
        self.assertEqual(4, len(self.points()))
        self.start_pen_on_the_path()
        self.app._send([self.app._key(VK_ALT)])
        self.click(300, 200)
        self.app._send([self.app._key(VK_ALT, up=True)])
        self.app.wait_idle()
        self.assertEqual("smooth", self.points()[2][2])
        self.start_pen_on_the_path()
        self.click(225, 200)
        self.assertEqual("Deleted 1 point", self.hint_keys())
        self.assertEqual(3, len(self.points()))
        self.start_pen()
        for _ in range(4):
            self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(2, len(self.points()))

    def start_pen_on_the_path(self):
        """The console took the keyboard; the path is selected again."""
        self.start_pen()
        self.run_line("selection.set(layer.items[0])")


# The base class is only the fixture here.
for name in [n for n in dir(TraceImageGui) if n.startswith("test_")]:
    setattr(PenGui, name, None)
del TraceImageGui


if __name__ == "__main__":
    newui_guitest.main()
