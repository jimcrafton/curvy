r"""GUI check of the point operations (docs/pen-plan.md, PI-26) with the real mouse and keyboard on an imported SVG path: points selected with A,
the point ring's slots and refusals, cut, join with Ctrl+J, the Edit menu's Path lines, simplify with its preview, and undo.

    python tests\gui\test_curvy_pathops.py --exe out\build\x64-release\curvy.exe
"""
import math
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths  # noqa: F401  (finds newui_guitest)
import newui_guitest
from test_curvy_traceimage import TraceImageGui

# A wave of 81 points, and a line with a bend.
WAVE = "M" + " L".join("%g %g" % (100 + i * 5, 450 + 40 * math.sin(i / 8.0)) for i in range(81))
SVG = ('<svg xmlns="http://www.w3.org/2000/svg" width="600pt" height="600pt" viewBox="0 0 600 600"><g fill="none" stroke="#000" stroke-width="2">'
       '<path d="M100 200 L200 200 L300 200 L400 300"/><path d="' + WAVE + '"/></g></svg>')


class PathOpsGui(TraceImageGui):
    def setUp(self):
        super().setUp()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        path = os.path.join(folder.name, "paths.svg").replace("\\", "/")
        with open(path, "w") as f:
            f.write(SVG)
        self.run_line("layers = doc.place(r'" + path + "')[0]")
        self.run_line("find = lambda o: [o] if isinstance(o, curvy.Path) else [p for i in getattr(o, 'items', []) for p in find(i)]")
        self.run_line("p, w = sorted(find(layers[0]), key=lambda q: len(q.points))")
        self.app.key("escape")
        self.app.click_at(self.pasteboard())
        self.app.key("a")
        self.wait_hint("Direct Select", starts=True)

    def wait_hint(self, text, starts=False):
        self.app.wait_until(lambda: self.hint_keys().startswith(text) if starts else self.hint_keys() == text,
                            "the hint " + repr(text) + ", it is " + repr(self.hint_keys()))

    def count(self):
        return int(self.read("len(find(layers[0]))"))

    def undo(self):
        self.app.click_at(self.pasteboard())
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def point_ring(self, x, y):
        """Opens the point ring over a point of the document. The click gives the canvas the keyboard, which reading a value took."""
        self.app.click_at(self.screen(x, y))
        self.app._move_to(self.app._point(self.screen(x, y)))
        self.tap_space()
        self.wait_hint("Ring: Points")

    def test_the_ring_converts_a_point_and_undo_takes_it_back(self):
        self.point_ring(200, 200)
        self.app.key("s")
        self.wait_hint("1 point: smooth")
        self.assertEqual("smooth", self.read("p.points[1].type"))
        self.assertNotEqual("None", self.read("p.points[1].out"))
        self.point_ring(200, 200)
        self.app.key("c")
        self.wait_hint("1 point: corner")
        self.assertEqual("None", self.read("p.points[1].out"))
        self.undo()
        self.assertEqual("smooth", self.read("p.points[1].type"))

    def test_the_ring_cuts_a_path_and_ctrl_j_joins_it_again(self):
        self.point_ring(100, 200)
        self.app.key("t")
        self.wait_hint("Ring: Points - An open path cannot be cut at its end")
        self.app.key("escape")
        self.point_ring(200, 200)
        self.app.key("t")
        self.wait_hint("Cut: 1 new path")
        self.app.key("ctrl+j")
        self.wait_hint("Joined into one path")
        self.assertEqual(2, self.count())
        self.assertEqual("4", self.read("len(p.points)"))
        self.undo()
        self.assertEqual(3, self.count())
        self.undo()
        self.assertEqual(2, self.count())

    def test_the_edit_menus_path_lines(self):
        self.app.click_at(self.screen(200, 200))
        self.wait_hint("1 point selected")
        lines = [self.menu_label(line) for line in self.open_top_menu("editMenuButton")]
        self.assertIn("Undo", lines)
        self.assertIn("Path", lines)
        path = next(line for line in self.app._popup_entries() if self.menu_label(line) == "Path")
        self.app.click_at(path.box.center, False, False)   # opens the submenu: the app answers only popupMenu until a line is chosen
        self.choose_in_menu("Close")
        self.wait_hint("Close Path")
        self.assertEqual("True", self.read("p.points[0].closed"))

    def test_simplify_with_its_preview(self):
        before = self.read("len(w.points)")
        self.assertEqual("81", before)
        self.app.click_at(self.screen(100, 450))
        self.wait_hint("1 point selected")
        self.app.click_at(self.pasteboard())
        self.run_line("doc.point_selection = [(w, [])]")
        self.app.click("option_simplifyPreview")
        self.wait_hint("Simplify: 81 to ", starts=True)
        self.assertEqual("81", self.read("len(w.points)"))
        self.app.key("escape")
        self.app.click("option_simplifyRun")
        self.wait_hint("Simplify: 81 to ", starts=True)
        self.assertLess(int(self.read("len(w.points)")), 25)
        self.undo()
        self.assertEqual("81", self.read("len(w.points)"))


# The base class is only the fixture here.
for name in [n for n in dir(TraceImageGui) if n.startswith("test_")]:
    setattr(PathOpsGui, name, None)
del TraceImageGui


if __name__ == "__main__":
    newui_guitest.main()
