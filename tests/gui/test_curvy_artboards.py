r"""GUI check of the artboards on the canvas (docs/artboards-plan.md, EX-21), with the real keyboard and mouse.

    python tests\gui\test_curvy_artboards.py --exe C:\code\curvy\out\build\x64-release\curvy.exe

Three artboards are drawn, artwork beside them shows, the fit commands and Page Up / Page Down move between them, and a drawn rectangle
snaps to an artboard's corner.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase
from test_curvy_keyboard import KeyboardCase

FIT_MARGIN = 40.0
GREEN, BLUE, RED = (0, 255, 0), (0, 0, 255), (255, 0, 0)


class Artboards(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()
        self.run_line("doc.artboards[0].rect = (0, 0, 300, 300)")
        self.run_line("doc.add_artboard(400, 0, 300, 300, 'Second').background = (0, 1, 0, 1)")
        self.run_line("doc.add_artboard(800, 0, 200, 300, 'Third').background = (0, 0, 1, 1)")

    def fitted(self, x, y, width, height):
        """Where a document point is on screen while the rectangle (x, y, width, height) is fitted."""
        canvas = self.app.find("canvas")
        zoom = min((canvas.w - 2 * FIT_MARGIN) / width, (canvas.h - 2 * FIT_MARGIN) / height)
        left = canvas.x + (canvas.w - width * zoom) / 2.0 - x * zoom
        top = canvas.y + (canvas.h - height * zoom) / 2.0 - y * zoom
        return lambda px, py: (int(round(left + px * zoom)), int(round(top + py * zoom)))

    def ring_fit(self, key, hint):
        self.focus_pasteboard()
        self.tap_space()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: View", "the View ring")
        self.app.key(key)
        self.expect_hint(hint)
        self.app.wait_idle()

    def expect_pixel(self, point, colour, what):
        def there():
            return not newui_guitest.screenshot.differs(self.app.screenshot().pixel(*point), colour)
        self.app.wait_until(there, what)

    def active(self):
        return self.read("doc.active_artboard.name")

    def test_fit_all_shows_the_three_artboards_and_the_artwork_beside_them(self):
        self.run_line("doc.add_layer().add_circle(350, 150, 30, (1, 0, 0, 1))")
        self.ring_fit("0", "Fit all artboards")
        at = self.fitted(0, 0, 1000, 300)
        self.expect_pixel(at(100, 100), (255, 255, 255), "the first artboard")
        self.expect_pixel(at(550, 150), GREEN, "the second artboard")
        self.expect_pixel(at(900, 150), BLUE, "the third artboard")
        self.expect_pixel(at(350, 150), RED, "the circle between two artboards")

    def test_page_down_and_page_up_go_through_the_artboards_and_fit_them(self):
        self.focus_pasteboard()
        self.app.key("pagedown")
        self.expect_hint("Second (2 of 3)")
        self.expect_pixel(self.fitted(400, 0, 300, 300)(410, 10), GREEN, "the second artboard to be fitted")
        self.app.key("pagedown")
        self.expect_hint("Third (3 of 3)")
        self.app.key("pagedown")
        self.app.wait_until(lambda: "(1 of 3)" in self.hint_keys(), "the first artboard again")
        self.app.key("pageup")
        self.expect_hint("Third (3 of 3)")
        self.assertEqual("Third", self.active())

    def test_fit_artboard_in_the_view_ring_fits_the_active_one(self):
        self.run_line("doc.active_artboard = doc.artboards[2]")
        self.ring_fit("a", "Fit artboard")
        self.expect_pixel(self.fitted(800, 0, 200, 300)(810, 10), BLUE, "the third artboard to be fitted")

    def test_a_drawn_rectangle_snaps_to_an_artboards_corner(self):
        self.ring_fit("0", "Fit all artboards")
        at = self.fitted(0, 0, 1000, 300)
        self.focus_pasteboard()
        self.app.key("r")
        self.app.wait_until(lambda: self.hint_tool() == "Rectangle", "Rectangle to be the tool")
        start, end = at(400, 0), at(700, 300)
        self.app.drag((start[0] + 4, start[1] + 4), (end[0] - 4, end[1] - 4), steps=16)
        self.app.wait_idle()
        self.assertEqual("(400, 0, 300, 300)", self.read(
            "tuple(round(doc.shape_node(doc.layers[0].items[0])[n]) for n in ('x', 'y', 'width', 'height'))"))


if __name__ == "__main__":
    newui_guitest.main()
