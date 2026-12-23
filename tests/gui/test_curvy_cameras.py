r"""GUI check of cameras (docs/artboards-plan.md, EX-25), with the real keyboard and mouse.

    python tests\gui\test_curvy_cameras.py --exe C:\code\curvy\out\build\x64-release\curvy.exe

The View ring adds a camera, 0 and the ring switch Camera view and Esc leaves it, and a drag of the frame's edge pans a keyed camera.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_artboards import GREEN, RED, ArtboardsCase

WHITE = (255, 255, 255)
VIEW_MARGIN = 20.0
VK_BACKQUOTE = 0xC0


class Cameras(ArtboardsCase):
    def setUp(self):
        super().setUp()
        self.run_line("doc.add_layer().add_circle(75, 75, 40, (1, 0, 0, 1))")
        self.ring_fit("0", "Fit all artboards")
        self.at = self.fitted(0, 0, 1000, 300)

    def view_ring(self, key, hint):
        self.focus_pasteboard()
        self.tap_space()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: View", "the View ring")
        self.app.key(key)
        self.expect_hint(hint)
        self.app.wait_idle()

    def go_to(self, button, frame):
        self.app.click(button)
        self.app.wait_until(lambda: self.app.prop("timelineFrame", "text") == str(frame), "frame %d" % frame)

    def center(self):
        return [float(v) for v in self.read("doc.cameras[0].center").strip("()").split(",")]

    def assertNear(self, expected, got, slack=10.0):
        for want, value in zip(expected, got):
            self.assertLessEqual(abs(want - value), slack, "%s, not %s" % (got, expected))

    def in_view(self, x, y):
        """Where a point of a 300 x 300 artboard framed by (75, 75) at zoom 2 is on screen in Camera view."""
        canvas = self.app.find("canvas")
        side = min(canvas.w, canvas.h) - 2 * VIEW_MARGIN
        return (int(canvas.x + canvas.w / 2.0 + (x - 75) * side / 150.0), int(canvas.y + canvas.h / 2.0 + (y - 75) * side / 150.0))

    def test_the_view_ring_adds_a_camera_and_undo_takes_it_away(self):
        self.assertEqual("0", self.read("len(doc.cameras)"))
        self.view_ring("w", "Added Camera 1")
        self.assertEqual("1", self.read("len(doc.cameras)"))
        self.assertNear((150, 150), self.center(), 0.01)
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("0", self.read("len(doc.cameras)"))

    def test_camera_view_shows_the_framed_part_and_blocks_editing(self):
        self.run_line("doc.add_camera(doc.artboards[0]).set_framing((75, 75), 2)")
        self.focus_pasteboard()
        self.app.key("0")
        self.expect_hint("Camera view: Camera 1")
        self.expect_pixel(self.in_view(75, 75), RED, "the circle in the middle of the picture")
        self.expect_pixel(self.in_view(75 + 34, 75), RED, "the circle twice as big")
        self.expect_pixel(self.in_view(75 + 50, 75), WHITE, "the artboard beside it")
        self.app.click_at(self.in_view(75, 75))
        self.expect_hint("Camera view: 0 or Esc")
        self.app.key("escape")
        self.expect_hint("Left the camera view")
        self.expect_pixel(self.at(550, 150), GREEN, "the second artboard again")
        self.view_ring("c", "Camera view: Camera 1")
        self.app.key("0")
        self.expect_hint("Left the camera view")

    def test_a_drag_of_the_edge_pans_a_keyed_camera(self):
        self.run_line("doc.add_camera(doc.artboards[0]).set_framing((75, 75), 2)")
        self.run_line("curvy.commands.run('view.timeline')")
        self.app.wait_until(lambda: self.app.find("timelineCamera").visible, "the timeline bar's Camera view button")
        self.ring_fit("0", "Fit all artboards")
        self.at = self.fitted(0, 0, 1000, 300)
        self.app.click_at(self.at(150, 110))
        self.app.key(VK_BACKQUOTE)
        self.expect_hint("Object mode")
        self.app.key("k")
        self.expect_hint("Keyed 1 transform")
        self.go_to("timelineLast", 48)
        self.app.drag(self.at(150, 110), self.at(230, 110), steps=12)
        self.app.wait_idle()
        self.assertNear((155, 75), self.center())
        self.go_to("timelineFirst", 0)
        self.assertNear((75, 75), self.center(), 0.01)
        self.go_to("timelineLast", 48)
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertNear((75, 75), self.center(), 0.01)

        self.app.click("timelineCamera")
        self.expect_hint("Camera view: Camera 1")
        self.app.click("timelineCamera")
        self.expect_hint("Left the camera view")


if __name__ == "__main__":
    newui_guitest.main()
