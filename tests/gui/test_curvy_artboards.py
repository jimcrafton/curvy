r"""GUI check of the artboards on the canvas (docs/artboards-plan.md, EX-21 and EX-22), with the real keyboard and mouse.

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


VK_CONTROL, VK_MENU = 0x11, 0x12


class ArtboardsCase(KeyboardCase):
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


class Artboards(ArtboardsCase):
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


class EditArtboards(ArtboardsCase):
    """EX-22: the Artboard tool, the rings, the Select tool and the Document panel's list, each change undone again."""

    # The Document panel is open and the script editor hidden, so the list and the console are both on screen.
    SCRIPT_PANELS_SETTINGS = CurvyCase.SCRIPT_PANELS_SETTINGS.replace("document: { collapsed: true }", "document: {}").replace(
        "pyeditor: {}", "pyeditor: { hidden: true }")

    def setUp(self):
        super().setUp()
        self.run_line("doc.add_layer().add_circle(150, 150, 30, (1, 0, 0, 1))")
        self.ring_fit("0", "Fit all artboards")
        self.at = self.fitted(0, 0, 1000, 300)

    def rect(self, index):
        return self.read("tuple(round(v) for v in doc.artboards[%d].rect)" % index)

    def names(self):
        return self.read("'|'.join(a.name for a in doc.artboards)").split("|")

    def art_on(self, index):
        return self.read("len(doc.artboards[%d].artwork)" % index)

    def undo(self):
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def artboard_tool(self):
        self.focus_pasteboard()
        self.app.key("o")
        self.app.wait_until(lambda: self.hint_tool() == "Artboard", "Artboard to be the tool")

    def drag_holding(self, start, end, vk):
        self.app.bring_to_front()
        self.app._send([self.app._key(vk)])
        try:
            self.app.drag(start, end, steps=12)
        finally:
            self.app._send([self.app._key(vk, up=True)])
        self.app.wait_idle()

    def assertNear(self, expected, text, slack=3):
        values = [float(v) for v in text.strip("()").split(",")]
        for want, got in zip(expected, values):
            self.assertLessEqual(abs(want - got), slack, "%s, not %s" % (text, expected))

    def show_list(self):
        self.app.wait_until(lambda: self.present("artboardList"), "the Artboards list")

    def test_a_drag_on_the_pasteboard_creates_one_and_undo_takes_it_away(self):
        self.artboard_tool()
        self.drag_holding(self.at(100, 380), self.at(300, 480), VK_CONTROL)
        self.assertEqual(4, len(self.names()))
        self.assertNear((100, 380, 200, 100), self.rect(3))
        self.undo()
        self.assertEqual(3, len(self.names()))

    def test_a_move_takes_the_artwork_unless_the_switch_is_off(self):
        self.artboard_tool()
        self.drag_holding(self.at(50, 50), self.at(50, 150), VK_CONTROL)
        self.assertNear((0, 100, 300, 300), self.rect(0))
        self.expect_pixel(self.at(150, 250), RED, "the circle to have moved along")
        self.undo()
        self.assertNear((0, 0, 300, 300), self.rect(0))
        self.expect_pixel(self.at(150, 150), RED, "the circle to be back")
        self.show_list()
        self.app.click("artboardsMoveArtwork")
        self.drag_holding(self.at(50, 50), self.at(50, 150), VK_CONTROL)
        self.assertNear((0, 100, 300, 300), self.rect(0))
        self.expect_pixel(self.at(150, 150), RED, "the circle to have stayed")

    def test_alt_drag_duplicates_it_with_its_artwork(self):
        self.artboard_tool()
        self.drag_holding(self.at(50, 50), self.at(50, 400), VK_MENU)
        self.assertEqual(["Artboard 1", "Second", "Third", "Artboard 1 copy"], self.names())
        self.assertEqual("1", self.art_on(3))
        self.assertEqual("1", self.art_on(0))
        self.undo()
        self.assertEqual(3, len(self.names()))

    def test_a_corner_handle_resizes_it(self):
        self.artboard_tool()
        self.app.click_at(self.at(50, 50))
        self.drag_holding(self.at(300, 300), self.at(350, 400), VK_CONTROL)
        self.assertNear((0, 0, 350, 400), self.rect(0))
        self.undo()
        self.assertNear((0, 0, 300, 300), self.rect(0))

    def test_the_select_tool_picks_one_by_its_name_and_delete_removes_it(self):
        x, y = self.at(400, 0)
        self.app.click_at((x + 8, y - 8))
        self.assertEqual("Second", self.active())
        self.app.click_at((x + 8, y - 8))
        self.app.key("delete")
        self.app.wait_idle()
        self.assertEqual(["Artboard 1", "Third"], self.names())
        self.undo()
        self.assertEqual(["Artboard 1", "Second", "Third"], self.names())

    def test_the_document_ring_makes_a_square_one(self):
        self.focus_pasteboard()
        self.tap_space()
        self.app.key("a")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: New artboard", "the New artboard ring")
        self.app.key("4")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.assertEqual(4, len(self.names()))
        self.assertIn("1080, 1080", self.rect(3))
        self.undo()
        self.assertEqual(3, len(self.names()))

    def test_the_list_renames_and_reorders(self):
        self.show_list()
        self.app.double_click("artboardName_Second")
        self.app.wait_until(lambda: self.present("artboardRename"), "the rename field")
        self.app.key("ctrl+a")
        self.app.type("Cover")
        self.app.key("enter")
        self.assertEqual(["Artboard 1", "Cover", "Third"], self.names())
        self.undo()
        self.assertEqual(["Artboard 1", "Second", "Third"], self.names())
        first = self.app.find("artboardRow_Artboard 1")
        grip = self.app.find("artboardGrip_Third").center
        self.app.drag(grip, (grip[0], first.y + 3), steps=12)
        self.app.wait_idle()
        self.assertEqual(["Third", "Artboard 1", "Second"], self.names())
        self.undo()
        self.assertEqual(["Artboard 1", "Second", "Third"], self.names())


if __name__ == "__main__":
    newui_guitest.main()
