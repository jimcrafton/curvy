r"""GUI check of snapping to the artwork (docs/pen-plan.md, PI-28; TC-19) with the real mouse and keyboard: the Pen lands on a rectangle's corner and
says so, A drops an anchor on the midpoint of another path, a smart guide shows while a shape is moved level with another, Ctrl turns it off, the
View menu switches it off, and the Dimension tool types a segment's length.

    python tests\gui\test_curvy_snapping.py --exe out\build\x64-release\curvy.exe

The labels and lines are painted, not views, so they are looked for in the canvas's pixels: the same pointer place with and without Ctrl.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths  # noqa: F401  (finds newui_guitest)
import newui_guitest
from test_curvy_traceimage import TraceImageGui

VK_CTRL = 0x11
LEFT_DOWN, LEFT_UP = 0x0002, 0x0004


class SnappingGui(TraceImageGui):
    def setUp(self):
        super().setUp()
        self.run_line("layer = doc.add_layer('Art')")
        self.run_line("r = layer.add_rect(300, 300, 100, 60, fill=(0, 0.6, 0, 1))")
        self.run_line("w = layer.add_path([(100, 150), (200, 150), (240, 250)], stroke=(0, 0, 0, 1))")
        self.run_line("p = [i for i in layer.items if isinstance(i, curvy.Path)][0]")
        self.run_line("selection.clear()")

    def tool(self, key, title):
        """The canvas has the keyboard after a click on the pasteboard with the Select tool."""
        self.app.key("escape")
        self.app.click_at(self.pasteboard())
        self.app.key("v")
        self.app.click_at(self.pasteboard())
        self.app.key(key)
        self.app.wait_until(lambda: self.hint_tool() == title, title + ", hint is " + repr(self.hint_tool()))

    def move(self, point):
        self.app._move_to(point)
        self.app.wait_idle()

    def hold(self, a, b):
        """The button down at a and moved to b, and left down."""
        self.move(self.screen(*a))
        self.app._send([self.app._mouse(LEFT_DOWN)])
        end = self.screen(*b)
        start = self.screen(*a)
        for i in range(1, 6):
            self.move((start[0] + (end[0] - start[0]) * i // 5, start[1] + (end[1] - start[1]) * i // 5))

    def let_go(self):
        self.app._send([self.app._mouse(LEFT_UP)])
        self.app.wait_idle()

    def ctrl(self, down):
        self.app._send([self.app._key(VK_CTRL, up=not down)])
        self.app.wait_idle()

    def undo(self):
        self.app.click_at(self.pasteboard())
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def anchor(self, path, i):
        return tuple(float(v) for v in self.read("%s.points[%d].x, %s.points[%d].y" % (path, i, path, i)).split())

    def top_of_rect(self):
        """The rectangle is what is selected."""
        return self.number("[d.anchor[1] for d in selection.dimensions() if d.kind == 'width'][0]") - 60.0

    def with_and_without_ctrl(self, point):
        """The canvas with the pointer at a screen point, and the same with Ctrl held."""
        self.move((point[0] - 1, point[1]))
        self.move(point)
        snapped = self.app.screenshot()
        self.ctrl(True)
        self.move((point[0] - 1, point[1]))
        self.move(point)
        free = self.app.screenshot()
        self.ctrl(False)
        self.move((point[0] - 1, point[1]))
        self.move(point)
        return snapped, free

    def test_the_pen_starts_on_a_corner_and_the_label_shows(self):
        self.tool("p", "Pen")
        corner = self.screen(400, 300)
        near = (corner[0] + 4, corner[1] - 4)
        snapped, free = self.with_and_without_ctrl(near)
        label = (corner[0] + 4, corner[1] - 38, corner[0] + 40, corner[1] - 14)   # above and right of the point
        self.assertGreater(snapped.changed(free, *label), 10, "the label over the corner")
        self.app.click_at(near)
        self.app.click_at(self.screen(500, 420))
        self.app.key("enter")
        self.app.wait_until(lambda: self.hint_keys() == "Add Path", "the path, hint is " + repr(self.hint_keys()))
        self.run_line("q = [i for i in layer.items if isinstance(i, curvy.Path)][-1]")
        x, y = self.anchor("q", 0)
        self.assertAlmostEqual(400.0, x, delta=0.01)
        self.assertAlmostEqual(300.0, y, delta=0.01)

    def test_an_anchor_dropped_on_a_midpoint_and_undo(self):
        self.run_line("w2 = layer.add_path([(100, 500), (200, 460), (300, 500)], stroke=(0, 0, 1, 1))")
        self.run_line("q = [i for i in layer.items if isinstance(i, curvy.Path)][-1]")
        self.run_line("selection.clear()")
        self.tool("a", "Direct Select")
        middle = self.screen(150, 150)
        self.app.drag(self.screen(200, 460), (middle[0] + 4, middle[1] + 3))
        self.app.wait_idle()
        self.assertEqual("Move Points", self.hint_keys())
        x, y = self.anchor("q", 1)
        self.assertAlmostEqual(150.0, x, delta=0.01)
        self.assertAlmostEqual(150.0, y, delta=0.01)
        self.undo()
        self.assertAlmostEqual(460.0, self.anchor("q", 1)[1], delta=0.01)

    def test_a_smart_guide_shows_while_a_shape_is_moved_level_and_ctrl_turns_it_off(self):
        self.tool("v", "Select")
        self.hold((330, 320), (330, 173))   # the top comes to 153, near the path's 150
        shown = self.screen(330, 173)
        snapped, free = self.with_and_without_ctrl(shown)
        a, b = self.screen(250, 150), self.screen(290, 150)
        self.assertGreater(snapped.changed(free, a[0], a[1] - 2, b[0], b[1] + 3, tolerance=20, step=1), 20, "the line between the two")
        self.let_go()
        self.assertAlmostEqual(150.0, self.top_of_rect(), delta=0.05, msg="level with the path")
        self.undo()
        self.app.click_at(self.screen(330, 320))
        self.assertAlmostEqual(300.0, self.top_of_rect(), delta=0.05)

        self.app.click_at(self.pasteboard())
        self.hold((330, 320), (330, 200))
        self.ctrl(True)
        self.move(self.screen(330, 174))
        self.let_go()
        self.ctrl(False)
        self.assertGreater(self.top_of_rect(), 152.0, "with Ctrl it stays where it was dropped")

    def test_the_view_menu_switches_snapping_to_artwork_and_smart_guides(self):
        self.assertEqual("True True", self.read("doc.snap_options.artwork, doc.snap_options.smart_guides"))
        self.choose_from("viewButton", "Snap to artwork")
        self.choose_from("viewButton", "Smart guides")
        self.assertEqual("False False", self.read("doc.snap_options.artwork, doc.snap_options.smart_guides"))
        self.tool("a", "Direct Select")
        corner = self.screen(300, 300)
        self.app.drag(self.screen(200, 150), (corner[0] - 4, corner[1] - 4))
        self.app.wait_idle()
        self.assertGreater(300.0 - self.anchor("p", 1)[0], 1.5, "nothing pulls it onto the corner")

    def test_the_dimension_tool_types_the_length_of_a_segment(self):
        self.tool("a", "Direct Select")
        self.app.click_at(self.screen(150, 150))
        self.app.wait_until(lambda: self.hint_keys() == "2 points selected", "the segment, hint is " + repr(self.hint_keys()))
        self.app.key("m")
        self.app.wait_until(lambda: self.hint_tool() == "Dimension", "the Dimension tool")
        middle = self.screen(150, 150)
        self.app.double_click((middle[0], middle[1] + 17))
        self.app.wait_until(lambda: self.app.find("dimensionField").visible, "the field over the length")
        self.assertTrue(self.app.text_of("dimensionField").startswith("100"), self.app.text_of("dimensionField"))
        self.app.key("ctrl+a")
        self.app.type("130 pt")
        self.app.key("enter")
        self.app.wait_idle()
        x, y = self.anchor("p", 1)
        self.assertAlmostEqual(230.0, x, delta=0.05)
        self.assertAlmostEqual(150.0, y, delta=0.05)


# The base class is only the fixture here.
for name in [n for n in dir(TraceImageGui) if n.startswith("test_")]:
    setattr(SnappingGui, name, None)
del TraceImageGui


if __name__ == "__main__":
    newui_guitest.main()
