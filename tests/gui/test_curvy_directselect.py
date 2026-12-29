r"""GUI check of Direct Select (docs/pen-plan.md, PI-24) with the real mouse and keyboard on an imported SVG path: A, click and drag an anchor,
drag a handle, bend a segment, marquee, nudge, delete, undo of each, and the card's X field.

    python tests\gui\test_curvy_directselect.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths  # noqa: F401  (finds newui_guitest)
import newui_guitest
from test_curvy_traceimage import TraceImageGui

SVG = ('<svg xmlns="http://www.w3.org/2000/svg" width="600pt" height="600pt" viewBox="0 0 600 600"><path fill="none" stroke="#000" stroke-width="2" '
       'd="M200 300 C230 220 280 300 300 300 C360 300 400 380 420 300"/></svg>')


class DirectSelectGui(TraceImageGui):
    def setUp(self):
        super().setUp()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        path = os.path.join(folder.name, "wave.svg").replace("\\", "/")
        with open(path, "w") as f:
            f.write(SVG)
        self.run_line("layers = doc.place(r'" + path + "')[0]")
        self.run_line("p = [i for i in layers[0].items if isinstance(i, curvy.Path)][0]")
        self.app.key("escape")
        self.app.click_at(self.pasteboard())
        self.app.key("a")
        self.app.wait_until(lambda: self.hint_keys().startswith("Direct Select"), "the tool, hint is " + repr(self.hint_keys()))

    def anchor(self, i):
        return tuple(float(v) for v in self.read("p.points[%d].x, p.points[%d].y" % (i, i)).split())

    def drag(self, a, b):
        self.app.drag(self.screen(*a), self.screen(*b))
        self.app.wait_idle()

    def undo(self):
        self.app.click_at(self.pasteboard())
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def assertAt(self, got, x, y, within=2.0):
        self.assertAlmostEqual(got[0], x, delta=within)
        self.assertAlmostEqual(got[1], y, delta=within)

    def test_drag_an_anchor_then_its_handle_and_undo_each(self):
        self.app.click_at(self.screen(300, 300))
        self.app.wait_until(lambda: self.hint_keys() == "1 point selected", "one point, hint is " + repr(self.hint_keys()))
        self.drag((300, 300), (320, 340))
        self.assertEqual("Move Points", self.hint_keys())
        self.assertAt(self.anchor(1), 320, 340)
        self.undo()
        self.assertAt(self.anchor(1), 300, 300, 0.01)
        self.app.click_at(self.screen(300, 300))
        self.drag((360, 300), (300, 360))
        self.assertEqual("Move Handle", self.hint_keys())
        self.assertAt(tuple(float(v) for v in self.read("*p.points[1].in_").split()), 300, 280)
        self.undo()
        self.assertAt(tuple(float(v) for v in self.read("*p.points[1].in_").split()), 280, 300, 0.01)

    def test_bend_a_segment(self):
        # The first segment at its middle: (200 + 3 * 230 + 3 * 280 + 300) / 8, (300 + 3 * 220 + 3 * 300 + 300) / 8.
        self.drag((253.75, 270), (253.75, 230))
        self.assertEqual("Bend Segment", self.hint_keys())
        self.assertAt(self.anchor(0), 200, 300, 0.01)
        self.assertAt(self.anchor(1), 300, 300, 0.01)
        self.assertNotEqual("(230.0, 220.0)", self.read("p.points[0].out"))
        self.undo()
        self.assertEqual("(230.0, 220.0)", self.read("p.points[0].out"))

    def test_marquee_nudge_and_delete(self):
        self.drag((280, 330), (440, 270))
        self.assertEqual("2 points selected", self.hint_keys())
        self.app.key("right")
        self.app.key("shift+down")
        self.app.wait_idle()
        self.assertAt(self.anchor(1), 301, 310, 0.01)
        self.assertAt(self.anchor(2), 421, 310, 0.01)
        self.app.click_at(self.pasteboard())
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertAt(self.anchor(1), 300, 300, 0.01)
        self.app.click_at(self.screen(300, 300))
        self.app.key("delete")
        self.app.wait_until(lambda: self.hint_keys() == "Deleted 1 point", "the point to go")
        self.assertEqual("2", self.read("len(p.points)"))
        self.undo()
        self.assertEqual("3", self.read("len(p.points)"))

    def test_the_cards_x_field_moves_the_point(self):
        self.app.click_at(self.screen(300, 300))
        self.app.wait_until(lambda: self.hint_keys() == "1 point selected", "one point")
        self.app.click("option_pointX")
        self.app.key("ctrl+a")
        self.app.type("350")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertAt(self.anchor(1), 350, 300, 0.01)


# The base class is only the fixture here.
for name in [n for n in dir(TraceImageGui) if n.startswith("test_")]:
    setattr(DirectSelectGui, name, None)
del TraceImageGui


if __name__ == "__main__":
    newui_guitest.main()
