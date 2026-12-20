r"""GUI check of TC-16's live shapes with the real mouse and keyboard: a drawn star shows in the Outline as "Star 1"; its points change from
the Node panel's field and from the scrub chip (P), each as one undo step; the key diamond keys them and the chip's scrub then moves the
key; Ctrl+Z takes each step back. A drawn rectangle's corner radius changes from the chip (R). The Outline renames a row on a double-click:
typing a new name and Enter sets its label and its node name as one step.

    python tests\gui\test_curvy_liveshapes.py --exe out\build\x64-release\curvy.exe

The shapes are drawn as in test_curvy_shapetools.py (whose setUp learns the document-to-screen mapping); values are read through the console.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase
import test_curvy_scrub as scrub
import test_curvy_shapetools as shapetools
from test_curvy_keyboard import KeyboardCase

VK_P = 0x50
VK_R = 0x52


class LiveShapesBase(KeyboardCase):
    rest_on = scrub.Scrub.rest_on
    hold_and_move = scrub.Scrub.hold_and_move
    canvas_point = shapetools.ShapeTools.canvas_point
    screen = shapetools.ShapeTools.screen
    choose = shapetools.ShapeTools.choose
    undo = shapetools.ShapeTools.undo
    params = shapetools.ShapeTools.params
    outline_names = shapetools.ShapeTools.outline_names
    # The right dock holds two panels besides the console: with three, the console's input runs below the screen.
    PANELS = "node: {}, outline: { hidden: true }, "

    def setUp(self):
        self.make_settings_file("{ " + CurvyCase.TALL_WINDOW + "panels: { " + self.PANELS + "pyconsole: {}, pyeditor: { hidden: true }, "
                                "document: { hidden: true }, transform: { hidden: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                                "assets: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, preview: { hidden: true }, xsheet: { hidden: true } } }")
        CurvyCase.setUp(self)
        self.open_document()
        self.choose("r", "Rectangle")
        start, end = self.canvas_point(0.3, 0.3), self.canvas_point(0.5, 0.45)
        self.app.drag(start, end, steps=12)
        self.app.wait_idle()
        x, y, width = self.params(0, "x", "y", "width")
        self.zoom = (end[0] - start[0]) / width
        self.start, self.origin = start, (x, y)
        self.undo()
        self.assertEqual("0", self.read("len(doc.layers)"))

    def row_of(self, caption):
        for i in range(40):
            try:
                if self.app.prop("nodeCaption%d" % i, "text").lower() == caption:
                    return i
            except newui_guitest.GuiTestError:
                break
        self.fail("no Node panel row " + caption)

    def type_in(self, name, text):
        self.app.click(name)
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def key_count(self, param):
        return int(self.read("len(doc.keys(doc.shape_node(doc.layers[0].items[0]), '%s'))" % param))


class LiveShapes(LiveShapesBase):
    def test_a_stars_points_change_from_the_node_panel_and_the_chip_keyed_and_undone(self):
        self.choose("shift+y", "Star")
        self.app.drag(self.screen(300, 300), self.screen(300, 200), steps=12)
        self.app.wait_idle()
        self.assertEqual("Star 1", self.read("doc.layers[0].items[0].label"))
        (before,) = self.params(0, "points")

        self.choose("v", "Select")
        self.run_line("selection.set(doc.shape_node(doc.layers[0].items[0]))")
        row = self.row_of("points")
        field = "nodeField%d" % row
        self.app.wait_until(lambda: self.app.find(field).w > 0, "the points field")
        self.type_in(field, "7")
        self.assertEqual(7.0, self.params(0, "points")[0], "set from the Node panel")

        self.app.click("nodeKey%d" % row)
        self.app.wait_idle()
        self.assertEqual(1, self.key_count("points"), "the diamond keys the points")

        self.focus_pasteboard()
        start = self.rest_on(300, 200)   # its top tip: stroke only, so the outline is what is picked
        self.hold_and_move(VK_P, start, 60)
        (scrubbed,) = self.params(0, "points")
        self.assertGreater(scrubbed, 7.0, "the chip's P scrubs the points")
        self.assertEqual(1, self.key_count("points"), "the key at this frame is moved, no other is added")
        self.assertEqual(str(scrubbed), self.read("doc.keys(doc.shape_node(doc.layers[0].items[0]), 'points')[0][1]"))

        self.undo()
        self.assertEqual(7.0, self.params(0, "points")[0], "one undo takes the scrub back")
        self.undo()
        self.assertEqual(0, self.key_count("points"), "the next the key")
        self.undo()
        self.assertEqual(before, self.params(0, "points")[0], "the next the field's change")

    def test_a_rectangles_corner_radius_changes_from_the_chip(self):
        self.choose("r", "Rectangle")
        self.app.drag(self.screen(400, 400), self.screen(560, 500), steps=12)
        self.app.wait_idle()
        self.assertEqual("Rectangle 1", self.read("doc.layers[0].items[0].label"))
        self.choose("v", "Select")
        self.focus_pasteboard()
        start = self.rest_on(400, 450)   # its left edge: a new shape here is stroke only, so only its outline is picked
        self.hold_and_move(VK_R, start, 40)
        (radius,) = self.params(0, "radius")
        self.assertGreater(radius, 0.0, "the chip's R rounds the corners")
        self.undo()
        self.assertEqual(0.0, self.params(0, "radius")[0])


class OutlineRename(LiveShapesBase):
    PANELS = "outline: {}, node: { hidden: true }, "

    def test_a_double_click_on_an_outline_row_renames_it(self):
        self.choose("y", "Polygon")
        self.app.drag(self.screen(300, 300), self.screen(360, 300), steps=12)
        self.app.wait_idle()
        self.app.wait_until(lambda: "Polygon 1" in self.outline_names(), "Polygon 1 in the Outline")
        names = self.outline_names()
        self.app.double_click_row("outlineTree", "Polygon 1")
        self.app.wait_until(lambda: self.app.find("outlineRenameField").visible, "the rename field")
        self.app.key("ctrl+a")
        self.app.type("Front door")
        self.app.key("enter")
        self.app.wait_until(lambda: "Front door" in self.outline_names(), "the new label in the Outline: %r" % names)
        self.assertEqual("Front_door", self.read("doc.layers[0].items[0].name"))
        self.assertEqual("Front door", self.read("doc.layers[0].items[0].label"))
        self.assertEqual("Rename", self.read("doc.undo_description"))


if __name__ == "__main__":
    newui_guitest.main()
