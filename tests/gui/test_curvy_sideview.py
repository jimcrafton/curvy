r"""GUI check of the Side view panel and the parallax option (docs/artboards-plan.md, EX-26), with the real keyboard and mouse.

    python tests\gui\test_curvy_sideview.py --exe C:\code\curvy\out\build\x64-release\curvy.exe

A plane and the camera dragged in the drawing, a depth typed in the list, and the artwork drawn with parallax, where only the camera moves.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_artboards import RED, ArtboardsCase

WHITE = (255, 255, 255)
INSET = 8.0             # SideView: from the drawing's edges to the ends of its range
VK_BACKQUOTE = 0xC0


class SideView(ArtboardsCase):
    def setUp(self):
        super().setUp()
        self.run_line("near = doc.add_layer('Near'); near.add_circle(150, 90, 20, (1, 0, 0, 1))")
        self.run_line("doc.add_camera(doc.artboards[0])")
        self.run_line("curvy.commands.run('panels.sideView')")   # away, then back: a panel it shows is expanded
        self.run_line("curvy.commands.run('panels.sideView')")
        self.app.wait_until(lambda: self.app.find("sideDepths").visible and self.app.find("sideDepths").h > 100, "the Side view panel")
        self.app.wait_idle()
        self.scroll_to("sideDepth0")

    def scroll_to(self, name):
        """The panel is the last in the right dock, below its end (as low as the canvas's) until the wheel scrolls the dock."""
        canvas = self.app.find("canvas")
        for _ in range(20):
            view = self.app.find(name)
            if view.y + view.h <= canvas.y + canvas.h:
                return
            self.app.wheel((canvas.x + canvas.w + 120, canvas.y + canvas.h // 2), -1)
            self.app.wait_idle()
        self.fail("could not scroll the dock to " + name)

    def depth(self):
        return float(self.read("near.depth"))

    def plane(self, depth, low=-1000.0, high=0.0):
        """A point of the drawing on the line of a depth, near its foot; low and high are the ends of what it shows."""
        drawing = self.app.find("sideDepths")
        span = high - low
        left, right = low - span * 0.08, high + span * 0.12
        return (int(round(drawing.x + INSET + (depth - left) / (right - left) * (drawing.w - 2 * INSET))), int(drawing.y + drawing.h - 16))

    def test_a_drag_of_a_plane_changes_its_layers_depth(self):
        self.app.drag(self.plane(0), self.plane(-400), steps=12)
        self.app.wait_idle()
        self.assertAlmostEqual(-400, self.depth(), delta=12)
        self.assertEqual(self.app.text_of("sideDepth0"), "%g" % self.depth())
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(0.0, self.depth())

    def test_a_drag_of_the_camera_changes_its_distance(self):
        start, end = self.plane(-1000), self.plane(-700)
        drawing = self.app.find("sideDepths")
        middle = int(drawing.y + 28 + (drawing.h - 38) / 2)
        self.app.drag((start[0] - 8, middle), (end[0] - 8, middle), steps=12)
        self.app.wait_idle()
        self.assertAlmostEqual(700, float(self.read("doc.cameras[0].distance")), delta=12)

    def test_a_depth_is_typed_in_the_list(self):
        self.app.click("sideDepth0")
        self.app.key("ctrl+a")
        self.app.type("250")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual(250.0, self.depth())

    def test_the_parallax_is_shown_and_only_the_camera_moves(self):
        self.run_line("near.depth = -500")
        self.ring_fit("a", "Fit artboard")
        at = self.fitted(0, 0, 300, 300)
        self.expect_pixel(at(150, 90), RED, "the circle where it is drawn")
        self.app.click("sideParallax")
        self.expect_hint("Parallax shown")
        self.expect_pixel(at(150, 30), RED, "the circle twice as far from the middle")
        self.expect_pixel(at(150, 90), WHITE, "no circle where it was drawn")
        self.app.click_at(at(150, 30))
        self.expect_hint("Parallax shown: turn it off")
        self.app.click_at(at(75, 300))
        self.app.key(VK_BACKQUOTE)
        self.expect_hint("Object mode")
        self.app.drag(at(75, 300), at(105, 300), steps=12)
        self.app.wait_idle()
        self.assertAlmostEqual(180, float(self.read("doc.cameras[0].center[0]")), delta=6)
        self.app.click("sideParallax")
        self.expect_hint("The artwork as it is drawn")
        self.expect_pixel(at(150, 90), RED, "the circle back in its place")


if __name__ == "__main__":
    newui_guitest.main()
