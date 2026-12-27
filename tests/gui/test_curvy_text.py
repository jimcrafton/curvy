r"""GUI check of texts (docs/text-plan.md, TX-11), with the real keyboard and mouse: one added from Python is seen on the canvas, clicked,
dragged and undone; one whose font is not installed says so when it is clicked; the node browser adds one to a group.

    python tests\gui\test_curvy_text.py --exe C:\code\curvy\out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_addnode as addnode
import test_curvy_nodebrowser as nodebrowser
from test_curvy_artboards import RED, ArtboardsCase

WHITE = (255, 255, 255)


class TextOnTheCanvas(ArtboardsCase):
    """A capital I in a sans face: its stem is under the middle of its advance."""

    def add(self, font="Arial"):
        self.run_line("t = doc.add_layer('Ink').add_text('IIII', 40, 200, font='%s', size=120, fill=(1, 0, 0, 1))" % font)
        self.ring_fit("a", "Fit artboard")
        self.at = self.fitted(0, 0, 300, 300)
        # The first letter's stem, half way up it, from the outline itself.
        self.stem = (float(self.read("min(p[0] for p in doc.points(t)) + 6")), 160.0)

    def offset(self):
        return float(self.read("t.transform['tx']"))

    def test_a_text_from_python_is_seen_clicked_dragged_and_undone(self):
        self.add()
        x, y = self.stem
        self.expect_pixel(self.at(x, y), RED, "the first letter")
        self.expect_pixel(self.at(x - 15, y), WHITE, "nothing before it")
        self.focus_pasteboard()   # the console has the keyboard
        self.app.key("v")
        self.app.click_at(self.at(x, y))
        self.app.wait_idle()
        self.assertEqual("(1, 'glyphs')", self.read("(len(doc.selection), doc.selection.primary.name())"), "a click picks the node that made the letter")
        self.app.drag(self.at(x, y), self.at(x, y + 60), steps=12)
        self.app.wait_idle()
        self.expect_pixel(self.at(x, y + 90), RED, "the letter lower down")
        self.expect_pixel(self.at(x, y - 30), WHITE, "nothing where its top was")
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.expect_pixel(self.at(x, y - 30), RED, "the letter back in its place")

    def test_a_missing_font_is_drawn_in_another_and_said_when_it_is_clicked(self):
        self.add("No Such Font 123")
        self.assertEqual("['No Such Font 123']", self.read("doc.missing_fonts()"))
        self.expect_pixel(self.at(*self.stem), RED, "the first letter")
        self.focus_pasteboard()
        self.app.key("v")
        self.app.click_at(self.at(*self.stem))
        self.app.wait_until(lambda: "No Such Font 123 is not installed" in self.hint_keys(), "the hint to name the font")


class TextFromTheNodeBrowser(addnode.AddNodeRings):
    """In Group1 of the sample, as test_curvy_addnode."""

    # The AddNodeRings tests are not run again here.
    test_the_ring_key_over_empty_graph_then_s_c_adds_a_circle = None
    test_a_wire_dropped_on_empty_graph_adds_a_wired_node_in_one_undo_step = None
    test_escape_after_a_wire_drop_adds_nothing = None
    test_a_loose_node_dragged_onto_a_wire_goes_into_it_in_one_undo_step = None

    browser_open = nodebrowser.NodeBrowser.browser_open

    def enter_group(self):
        layer = self.open_graph()
        self.app.double_click(layer)
        self.app.wait_idle()
        root = self.app.find("rootview")
        self.app.double_click((root.x + self.GROUP1[0], root.y + self.GROUP1[1]))
        self.app.wait_idle()
        return root

    def canvas_samples(self):
        """Colours of a grid of points over the canvas."""
        canvas = self.app.find("canvas")
        shot = self.app.screenshot()
        return [shot.pixel(x, y) for y in range(int(canvas.y) + 4, int(canvas.y + canvas.h) - 4, 3)
                for x in range(int(canvas.x) + 4, int(canvas.x + canvas.w) - 4, 3)]

    def test_the_browser_adds_a_text_to_the_group_that_shows_on_the_canvas_and_one_undo_takes_it(self):
        before = self.canvas_samples()
        root = self.enter_group()
        self.save()
        fills = self.count_of("curvyFill")
        self.app.click_at(self.at(root, self.EMPTY))
        self.app.wait_idle()
        self.tap_space()
        self.wait_ring("Add node")
        self.app.click_at(self.at(root, self.EMPTY), to_front=False)
        self.app.wait_until(self.browser_open, "the browser to open from the hub")
        self.app.wait_idle()
        self.app.type("text")
        self.app.wait_until(lambda: self.app.prop("nodeBrowserDetailName", "text") == "Text", "Text to be found")
        self.app.key("enter")
        self.app.wait_until(lambda: self.hint_keys().startswith("Added text"), "the add to be reported")
        self.save()
        self.assertEqual((1, 1, fills + 1), tuple(self.count_of(t) for t in ("curvyText", "curvyGlyphs", "curvyFill")))
        self.toggle_graph()
        self.app.wait_idle()
        self.app.wait_until(lambda: self.canvas_samples() != before, "the text to show on the canvas")
        self.toggle_graph()
        self.app.click_at(self.at(root, self.EMPTY))
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual((0, 0, fills), tuple(self.count_of(t) for t in ("curvyText", "curvyGlyphs", "curvyFill")))


if __name__ == "__main__":
    newui_guitest.main()
