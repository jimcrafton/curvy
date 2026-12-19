r"""GUI check of the Add node rings (GD-15, docs/add-nodes-plan.md): the ring key over empty graph, a wire dropped on empty graph, Esc,
and the ring designer showing the new rings.

    python tests\gui\test_curvy_addnode.py --exe out\build\x64-release\curvy.exe
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_graphview as graphview


class AddNodeRings(graphview.GraphViewCase):
    """In the circle shape object of Group1 in the sample (circle > fill), at the places test_curvy_graphview measured."""

    CIRCLE_OUTPUT = (508, 437)
    FILL_INPUT = (568, 438)
    EMPTY = (300, 600)              # empty graph, below and left of the shape object's boxes

    def enter_shape(self):
        layer = self.open_graph()
        self.app.double_click(layer)
        self.app.wait_idle()
        root = self.app.find("rootview")
        self.app.double_click((root.x + self.GROUP1[0], root.y + self.GROUP1[1]))
        self.app.wait_idle()
        self.app.double_click((root.x + self.SHAPE[0], root.y + self.SHAPE[1]))
        self.app.wait_idle()
        return root

    def at(self, root, point):
        return (root.x + point[0], root.y + point[1])

    def count_of(self, node_type):
        with open(self.path, encoding="utf-8") as f:
            return f.read().count('type: "{}"'.format(node_type))

    def transform_inputs(self):
        with open(self.path, encoding="utf-8") as f:
            found = re.search(r'type: "transform",[^\n]*?inputs: \[(.*?)\]', f.read())
        return re.sub(r"\s", "", found.group(1)) if found else None

    def wait_ring(self, title):
        self.app.wait_until(lambda: self.ring_open() and self.hint_keys() == "Ring: " + title, "the " + title + " ring")

    def test_the_ring_key_over_empty_graph_then_s_c_adds_a_circle(self):
        root = self.enter_shape()
        self.save()
        circles = self.count_of("circle")
        self.app.click_at(self.at(root, self.EMPTY))        # the graph takes the keyboard; a click on nothing selects nothing
        self.app.wait_idle()
        self.tap_space()
        self.wait_ring("Add node")
        self.app.key("s")
        self.wait_ring("Shapes")
        self.app.key("c")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_until(lambda: self.hint_keys().startswith("Added circle"), "the add to be reported")
        self.save()
        self.assertEqual(circles + 1, self.count_of("circle"))

    def test_a_wire_dropped_on_empty_graph_adds_a_wired_node_in_one_undo_step(self):
        root = self.enter_shape()
        self.save()
        self.assertEqual(0, self.count_of("transform"))
        self.app.drag(self.at(root, self.CIRCLE_OUTPUT), self.at(root, self.EMPTY))
        self.wait_ring("Add node")
        self.app.key("d")
        self.wait_ring("Deform")
        self.app.key("t")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.save()
        self.assertEqual(1, self.count_of("transform"))
        self.assertEqual(graphview.CIRCLE_ID, self.transform_inputs(), "the new node is wired from the dragged output")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual(0, self.count_of("transform"), "one undo takes the node and its wire")

    def test_a_loose_node_dragged_onto_a_wire_goes_into_it_in_one_undo_step(self):
        """GD-18: a transform added on empty graph, dragged onto the circle > fill wire."""
        root = self.enter_shape()
        self.app.click_at(self.at(root, self.EMPTY))
        self.app.wait_idle()
        self.tap_space()
        self.wait_ring("Add node")
        self.app.key("d")
        self.wait_ring("Deform")
        self.app.key("t")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.save()
        self.assertEqual(1, self.count_of("transform"))
        self.assertNotEqual(graphview.CIRCLE_ID, self.transform_inputs(), "added unwired")
        on_wire = ((self.CIRCLE_OUTPUT[0] + self.FILL_INPUT[0]) // 2, self.CIRCLE_OUTPUT[1])
        self.app.drag(self.at(root, self.EMPTY), self.at(root, on_wire))
        self.app.wait_until(lambda: self.hint_keys().startswith("Inserted"), "the insertion to be reported")
        self.save()
        self.assertEqual(graphview.CIRCLE_ID, self.transform_inputs(), "the circle now feeds the transform")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertNotEqual(graphview.CIRCLE_ID, self.transform_inputs(), "one undo takes the insertion and the move")
        self.assertEqual(1, self.count_of("transform"))

    def test_escape_after_a_wire_drop_adds_nothing(self):
        root = self.enter_shape()
        self.save()
        fills = self.count_of("curvyFill")
        self.app.drag(self.at(root, self.CIRCLE_OUTPUT), self.at(root, self.EMPTY))
        self.wait_ring("Add node")
        self.app.key("escape")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.save()
        self.assertEqual(0, self.count_of("transform"))
        self.assertEqual(fills, self.count_of("curvyFill"))


class AddNodeRingsInTheDesigner(graphview.GraphViewCase):
    def present(self, name):
        try:
            return self.app.find(name).w > 0
        except newui_guitest.GuiTestError:
            return False

    def open_designer(self):
        self.focus_canvas()
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette to open")
        self.app.wait_idle()
        self.app.type("design the ring")
        self.app.wait_until(lambda: "Design the ring menus" in self.app.prop("paletteHint", "text"), "the palette to find the designer")
        self.app.key("enter")
        self.app.wait_until(lambda: self.present("ringDesignerPreview"), "the designer window")
        self.app.wait_idle()

    def walk_to(self, ring_id, limit=80):
        """Down through the ring list until the preview shows `ring_id` (the crumb starts with the id and its slot count)."""
        for _ in range(limit):
            if self.app.prop("previewCrumb", "text").startswith(ring_id + "   "):
                return self.app.prop("previewCrumb", "text")
            self.app.key("down")
            self.app.wait_idle()
        self.fail("the ring list has no " + ring_id + "; the crumb says " + self.app.prop("previewCrumb", "text"))

    def test_the_designer_shows_the_add_node_ring_and_the_empty_assets_ring(self):
        self.open_designer()
        listed = self.app.find("ringList")
        self.app.click_at((int(listed.x + listed.w * 0.4), int(listed.y + 8)), to_front=False)
        self.app.wait_idle()
        self.assertIn("12 slots", self.walk_to("ring.nodes"))
        self.assertEqual("graph.browseNodes", self.app.text_of("hubCommand"))
        self.assertIn("6 slots", self.walk_to("ring.nodes.shapes"))
        self.assertIn("0 slots", self.walk_to("ring.nodes.assets"), "the Assets ring ships empty: its slots are made when it opens")
        self.assertTrue(self.present("ringDesignerPreview"), "the designer is still up after showing an empty ring")


if __name__ == "__main__":
    newui_guitest.main()
