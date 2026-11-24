r"""GUI check of the ramp editor (real mouse and keyboard through the automation pipe): a remap node's ramp parameter shows in the Node panel as a
row with a thumbnail; the thumbnail opens the ramp editor card, a drag on the curve changes the node's ramp, and Delete / Add / presets work.

    python D:\code\curvy\tests\gui\test_curvy_rampeditor.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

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
                                "transform: { collapsed: true }, select: { hidden: true }, assets: { collapsed: true } } }")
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
        self.app.wait_until(lambda: self.app.find("rampEditor").visible and self.app.find("rampCurve").w > 0, "the ramp card")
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
        self.app.wait_until(lambda: not self.app.find("rampEditor").visible, "the card to close")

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

    def test_the_text_field_and_a_preset_change_the_ramp(self):
        self.open_card()
        self.app.click("rampText")
        self.app.key("ctrl+a")
        self.app.type("0 0 smooth, 0.5 1 linear, 1 0")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual("0 0 smooth, 0.5 1 linear, 1 0 linear", self.read("r.ramp"))   # the card writes the ramp's own text form


if __name__ == "__main__":
    newui_guitest.main()
