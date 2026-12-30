r"""GUI check of point edits on a live shape and of point animation (docs/pen-plan.md, PI-27) with the real mouse and keyboard: a rectangle's corner
dragged with A, its width changed, two poses with auto-key, Make path from the Node panel and the point ring, and the question before a point is
deleted.

    python tests\gui\test_curvy_pointanim.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths  # noqa: F401  (finds newui_guitest)
import newui_guitest
from test_curvy_traceimage import TraceImageGui


class PointAnimGui(TraceImageGui):
    SCRIPT_PANELS_SETTINGS = TraceImageGui.SCRIPT_PANELS_SETTINGS.replace("node: { collapsed: true }", "node: {}").replace("assets: { collapsed: true }", "assets: { hidden: true }")

    def setUp(self):
        super().setUp()
        self.run_line("layer = doc.add_layer()")
        self.run_line("n = layer.add_rect(100, 200, 100, 60)")
        self.run_line("find = lambda: [i for i in layer.items if getattr(i, 'is_shape', False)][-1]")
        # Its corners, without the handles of its sides.
        self.run_line("at = lambda x, y: min(abs(p[0] - x) + abs(p[1] - y) for p in doc.points(find())) < 2")
        self.app.key("escape")
        self.app.click_at(self.pasteboard())
        self.app.key("a")
        self.app.wait_until(lambda: self.hint_keys().startswith("Direct Select"), "the tool, hint is " + repr(self.hint_keys()))
        self.app.click_at(self.screen(150, 230))   # the fill: it shows the anchors, and is selected
        self.app.wait_idle()

    def wait_hint(self, text):
        self.app.wait_until(lambda: self.hint_keys() == text, "the hint " + repr(text) + ", it is " + repr(self.hint_keys()))

    def drag(self, a, b):
        self.app.drag(self.screen(*a), self.screen(*b))
        self.app.wait_idle()
        self.wait_hint("Move Points")

    def assertCorner(self, x, y):
        self.assertEqual("True", self.read("at(%g, %g)" % (x, y)), self.read("doc.points(find())"))

    def generator(self):
        return self.read("doc.shape_node(find()).type_name()")

    def undo(self):
        self.app.click_at(self.pasteboard())
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def test_a_moved_corner_rides_on_the_live_rectangle(self):
        self.drag((200, 260), (240, 300))
        self.assertEqual("rect", self.generator())
        self.assertEqual("1 point", self.app.prop("pointsEdits", "text"))
        self.assertTrue(self.app.find("pointsMakePath").visible)
        self.assertCorner(240, 300)
        self.run_line("doc.set_param(doc.shape_node(find()), 'width', 160)")
        self.assertCorner(300, 300)
        self.assertCorner(260, 200)
        self.app.click("pointsMakePath")
        self.app.wait_until(lambda: self.hint_keys().endswith("is a path now"), "the path, hint is " + repr(self.hint_keys()))
        self.assertEqual("geometry", self.generator())
        self.assertEqual("4", self.read("len(find().points)"))
        self.assertCorner(300, 300)
        self.undo()
        self.assertEqual("rect", self.generator())
        self.assertCorner(300, 300)

    def go_to(self, frame):
        field = self.app.find("timelineFrame")
        self.app.click_at((field.x + field.w - 4, field.y + field.h // 2))
        self.app.key("ctrl+a")
        self.app.type(str(frame))
        self.app.key("enter")
        self.app.wait_until(lambda: self.app.prop("timelineFrame", "text") == str(frame), "frame " + str(frame))
        self.app.wait_idle()

    def test_two_poses_with_auto_key(self):
        self.toggle_timeline()
        self.app.wait_until(lambda: self.app.find("bottomArea").visible, "the timeline")
        self.app.click_at(self.pasteboard())   # the canvas is smaller now: fit the page again
        self.tap_space()
        self.app.key("v")
        self.wait_hint("Ring: View")
        self.app.key("a")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_idle()
        self.app.click_at(self.screen(150, 230))
        self.app.wait_idle()
        self.app.click("timelineAutoKey")
        self.app.wait_until(lambda: self.read("doc.auto_key") == "True", "auto-key to go on")
        self.drag((200, 260), (200, 300))
        self.go_to(24)
        self.drag((200, 300), (280, 300))
        self.assertEqual("1 point, 2 poses", self.app.prop("pointsEdits", "text"))
        self.assertEqual("[0.0, 24.0]", self.read("[f for f, o in doc.poses(find())]"))
        for frame, x in ((0, 200), (12, 240), (24, 280), (40, 280)):
            self.go_to(frame)
            self.assertCorner(x, 300)
        self.assertEqual("True", self.read("any('Poses' in r.label for r in curvy.timeline.rows())"))
        self.assertEqual("rect", self.generator())
        self.undo()
        self.assertEqual("[0.0]", self.read("[f for f, o in doc.poses(find())]"))

    def test_deleting_a_point_asks_to_make_a_path(self):
        for key, kind in (("n", "rect"), ("y", "geometry")):
            self.app.click_at(self.screen(200, 260))
            self.wait_hint("1 point selected")
            self.app.key_raw("delete")
            self.app.wait_for_dialog()
            time.sleep(0.4)
            self.app.key_raw(key)
            time.sleep(0.4)
            self.app.wait_idle()
            self.assertEqual(kind, self.generator())
        self.assertEqual("3", self.read("len(find().points)"))
        self.undo()
        self.assertEqual("rect", self.generator())

    def test_make_path_in_the_point_ring(self):
        self.app.click_at(self.screen(200, 260))
        self.wait_hint("1 point selected")
        self.tap_space()
        self.wait_hint("Ring: Points")
        self.app.key("m")
        self.app.wait_until(lambda: self.hint_keys().endswith("is a path now"), "the path, hint is " + repr(self.hint_keys()))
        self.assertEqual("geometry", self.generator())


# The base class is only the fixture here.
for name in [n for n in dir(TraceImageGui) if n.startswith("test_")]:
    setattr(PointAnimGui, name, None)
del TraceImageGui


if __name__ == "__main__":
    newui_guitest.main()
