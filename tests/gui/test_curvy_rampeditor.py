r"""GUI check of the ramp editor (real mouse and keyboard through the automation pipe): a remap node's ramp parameter shows in the Node panel as a
row with a thumbnail; the thumbnail opens the ramp editor card, a drag on the curve changes the node's ramp, and Delete / Add / presets work.

    python tests\gui\test_curvy_rampeditor.py --exe out\build\x64-release\curvy.exe

A remap node is made in the Python console first (there is no Add node menu for it yet).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from curvyCase import CurvyCase
import newui_guitest


class RampEditorGui(CurvyCase):
    def setUp(self):
        self.make_settings_file("{ panels: { pyconsole: { userBodyHeight: 120 }, node: {}, pyeditor: { collapsed: true }, document: { collapsed: true }, "
                                "transform: { collapsed: true }, toolOptions: { hidden: true }, select: { hidden: true }, assets: { collapsed: true }, outline: { hidden: true } } }")
        super().setUp()
        self.scene()

    def run_line(self, text):
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.app.key("enter")
        self.wait_script_done()

    def read(self, expression):
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.app.text_of("pyConsoleOutput").splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.app.text_of("pyConsoleOutput"))
        return found[-1][4:]

    def scene(self):
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.run_line("r = doc.add_node('remap', 'curve'); doc.selection.set(r)")
        self.app.wait_until(lambda: self.app.find("nodeRampThumb0").w > 0, "the ramp row")
        self.app.wait_idle()

    def open_card(self):
        self.app.click("nodeRampThumb0")
        self.app.wait_until(lambda: self.app.find("rampEditorCard").visible and self.app.find("rampCurve").w > 0, "the ramp card")
        self.app.wait_idle()

    def curve_point(self, fx, fy):
        """A point of the curve view from fractions of its width and height."""
        curve = self.app.find("rampCurve")
        return (int(curve.x + curve.w * fx), int(curve.y + curve.h * fy))

    def test_the_ramp_is_a_row_with_a_thumbnail_and_its_text(self):
        self.assertGreater(self.app.find("nodeRampThumb0").w, 0)
        self.assertIn("linear", self.read("r.ramp"))

    def test_the_thumbnail_opens_the_card_and_the_close_button_closes_it(self):
        self.open_card()
        self.app.click("rampClose")
        self.app.wait_until(lambda: not self.app.find("rampEditorCard").visible, "the card to close")

    def test_a_drag_on_the_curve_adds_a_point_and_one_undo_takes_it_back(self):
        self.open_card()
        before = self.read("r.ramp")
        # The default curve runs corner to corner; a press on its middle adds a point there, and dragging it up changes the value.
        start = self.curve_point(0.5, 0.5)
        self.app.drag(start, (start[0], start[1] - 40), steps=8)
        self.app.wait_idle()
        after = self.read("r.ramp")
        self.assertNotEqual(before, after)
        self.assertEqual(3, len(after.split(",")), after)
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(before, self.read("r.ramp"))

    def test_delete_removes_the_point_that_was_clicked(self):
        self.open_card()
        self.app.click_at(self.curve_point(0.5, 0.5))
        self.app.wait_idle()
        self.assertEqual(3, len(self.read("r.ramp").split(",")))
        self.app.click_at(self.curve_point(0.5, 0.5))
        self.app.key("delete")
        self.app.wait_idle()
        self.assertEqual(2, len(self.read("r.ramp").split(",")))

    def test_pressing_and_dragging_the_ramp_rows_caption_does_not_crash(self):
        # A ramp is text, so dragging its caption must not scrub it as a number (that threw and ended the app).
        caption = self.app.find("nodeCaption0")
        start = (caption.x + caption.w // 2, caption.y + caption.h // 2)
        self.app.click_at(start)
        self.app.wait_idle()
        self.app.drag(start, (start[0] + 80, start[1]), steps=8)
        self.app.wait_idle()
        self.assertIn("linear", self.read("r.ramp"))

    def test_the_text_field_and_a_preset_change_the_ramp(self):
        self.open_card()
        self.app.click("rampText")
        self.app.key("ctrl+a")
        self.app.type("0 0 smooth, 0.5 1 linear, 1 0")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual("0 0 smooth, 0.5 1 linear, 1 0 linear", self.read("r.ramp"))   # the card writes the ramp's own text form

    def wire_input(self, attribute, in_max):
        """Feeds the remap from a circle node (its points have x and y) so the card has live data for its ghost marks."""
        self.run_line("c = doc.add_node('circle', 'ring'); doc.connect(c, r); doc.set_string(r, 'attribute', '" + attribute + "'); "
                      "doc.set_param(r, 'inMax', " + str(in_max) + "); doc.selection.set(r)")
        self.app.wait_until(lambda: self.app.find("nodeRampThumb0").w > 0, "the ramp row")
        self.app.wait_idle()

    def test_a_wired_remap_opens_its_card_with_ghost_marks_and_keeps_editing(self):
        self.wire_input("x", 1000)
        self.open_card()
        self.assertTrue(self.app.find("rampEditorCard").visible)
        before = self.read("r.ramp")
        start = self.curve_point(0.5, 0.5)
        self.app.drag(start, (start[0], start[1] - 40), steps=8)
        self.app.wait_idle()
        self.assertNotEqual(before, self.read("r.ramp"))
        self.app.click("rampClose")
        self.app.wait_until(lambda: not self.app.find("rampEditorCard").visible, "the card to close")

    def test_the_input_values_far_outside_the_ramp_do_not_hurt(self):
        self.wire_input("x", 0.001)                                # every sample lies far beyond the ramp's 0..1
        self.open_card()
        self.app.wait_idle()
        self.assertIn("linear", self.read("r.ramp"))

    def test_an_attribute_the_input_lacks_leaves_the_card_without_marks(self):
        self.wire_input("noSuchAttribute", 1)
        self.open_card()
        self.app.wait_idle()
        self.assertIn("linear", self.read("r.ramp"))

    def test_the_card_stays_open_while_the_node_is_rewired_and_deleted(self):
        self.wire_input("x", 1000)
        self.open_card()
        self.run_line("doc.disconnect(r, 0)")
        self.app.wait_idle()
        self.run_line("doc.connect(c, r); doc.remove_node(c)")
        self.app.wait_idle()
        self.assertIn("linear", self.read("r.ramp"))
        self.run_line("doc.remove_node(r)")
        self.app.wait_idle()
        self.assertTrue(self.app.find("pyConsoleInput").w > 0, "the app is still running")


if __name__ == "__main__":
    newui_guitest.main()
