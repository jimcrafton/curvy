r"""GUI check of the Perspective tool: the setup picker (nine cells, close button, Esc), choosing a setup, dragging the setup box, that a click on
empty canvas no longer touches the guides, and the tool's options (Spacing, Guide style, Choose type...), driven with the real mouse and
keyboard from a new document.

    python tests\gui\test_curvy_perspective.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class PerspectiveGui(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()

    def run_line(self, text):
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.app.key("enter")
        self.wait_script_done()

    def transcript(self):
        return self.app.text_of("pyConsoleOutput")

    def read(self, expression):
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.transcript().splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.transcript())
        return found[-1][4:]

    def point_count(self):
        return int(self.read("len(doc.vanishing_points)"))

    def points(self):
        return self.read("doc.vanishing_points")

    def pasteboard(self):
        canvas = self.app.find("canvas")
        return (canvas.x + 40, canvas.y + canvas.h - 40)

    def middle(self):
        canvas = self.app.find("canvas")
        return (canvas.x + canvas.w // 2, canvas.y + canvas.h // 2)

    def open_trace_ring(self, in_trace=False):
        """in_trace: a trace tool is already current, so Space opens the Trace ring at once (no Document ring step)."""
        self.app.click_at(self.pasteboard())                       # puts the key focus on the canvas (the console had it)
        if not in_trace:
            self.tap_space()
            self.app.key("t")                                      # Document ring: enter the trace layer
            self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
            self.app.click_at(self.pasteboard())
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Trace", "the Trace ring")

    def choose_perspective(self):
        self.open_trace_ring()
        self.app.key("p")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")

    def picker_open(self):
        return self.app.find("perspectivePicker").visible

    def wait_picker(self):
        self.app.wait_until(self.picker_open, "the picker")

    def wait_picker_gone(self):
        self.app.wait_until(lambda: not self.picker_open(), "the picker to close")

    def pick(self, kind, variant):
        self.wait_picker()
        self.app.click("thumb_%d_%d" % (kind, variant))
        self.wait_picker_gone()
        self.app.wait_idle()

    def set_up(self, kind, variant):
        self.choose_perspective()
        self.pick(kind, variant)

    def test_choosing_the_tool_on_an_empty_rig_opens_the_picker_with_nine_cells(self):
        self.choose_perspective()
        self.wait_picker()
        for kind in (1, 2, 3):
            for variant in (1, 2, 3):
                self.assertGreater(self.app.find("thumb_%d_%d" % (kind, variant)).h, 0, "cell %d_%d" % (kind, variant))
        self.assertEqual(self.point_count(), 0, "nothing is placed until a setup is chosen")

    def test_the_one_point_cell_sets_up_one_vanishing_point(self):
        self.set_up(1, 1)
        self.assertEqual(self.point_count(), 1)

    def test_the_two_point_cell_sets_up_two_points_and_a_horizon(self):
        self.set_up(2, 1)
        self.assertEqual(self.point_count(), 2)
        self.assertNotEqual(self.read("doc.horizon"), "None", "a horizon once there are points")

    def test_the_three_point_cell_sets_up_three_points(self):
        self.set_up(3, 2)
        self.assertEqual(self.point_count(), 3)

    def test_the_close_button_dismisses_the_picker_without_placing_anything(self):
        self.choose_perspective()
        self.wait_picker()
        self.app.click("pickerClose")
        self.wait_picker_gone()
        self.assertEqual(self.point_count(), 0)

    def test_escape_dismisses_the_picker(self):
        self.choose_perspective()
        self.wait_picker()
        self.app.key("escape")
        self.wait_picker_gone()
        self.assertEqual(self.point_count(), 0)

    def test_a_click_on_empty_canvas_after_the_setup_leaves_the_guides_alone(self):
        self.set_up(2, 1)
        before = self.points()
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 60, canvas.y + 60))
        self.app.wait_idle()
        self.app.click_at((canvas.x + canvas.w - 60, canvas.y + 60))
        self.app.wait_idle()
        self.assertEqual(self.point_count(), 2, "no point was added")
        self.assertEqual(self.points(), before, "and none moved")

    def test_dragging_the_setup_box_moves_the_vanishing_points_in_one_undo_step(self):
        self.set_up(2, 1)
        before = self.points()
        mx, my = self.middle()
        self.app.drag((mx - 25, my), (mx + 55, my))
        self.app.wait_idle()
        self.assertNotEqual(self.points(), before, "the drag changed the setup")
        self.assertEqual(self.point_count(), 2)
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual(self.points(), before, "one undo returns it")

    def test_f_steps_the_fan_spacing(self):
        self.set_up(1, 1)
        start = self.read("doc.perspective_step")
        self.app.click_at(self.pasteboard())                       # the console had the key focus
        self.app.key("f")
        self.app.wait_idle()
        self.assertNotEqual(self.read("doc.perspective_step"), start, "F moved to the next spacing")

    def test_b_is_the_setup_boxs_key_not_freehands(self):
        self.set_up(1, 1)
        self.app.click_at(self.pasteboard())
        self.app.key("enter")
        self.app.wait_until(lambda: self.hint_keys().startswith("Perspective guides shown"), "the setup box to go")
        self.app.key("b")
        self.app.wait_idle()
        self.assertEqual("Perspective", self.hint_tool())

    def test_the_options_card_changes_the_guide_style(self):
        self.set_up(1, 1)
        self.open_trace_ring(in_trace=True)
        self.app.key("shift+p")                                    # Shift + the slot's key = its option box
        self.app.wait_until(lambda: self.app.find("option_style").h > 0, "the options card")
        self.app.click_segment("option_style", 4)
        self.app.wait_idle()
        self.assertEqual(self.read("doc.perspective_style"), "rays")
        self.app.click_segment("option_style", 1)
        self.app.wait_idle()
        self.assertEqual(self.read("doc.perspective_style"), "faint")

    def test_choose_type_on_the_options_card_opens_the_picker_again(self):
        self.set_up(1, 1)
        self.open_trace_ring(in_trace=True)
        self.app.key("shift+p")
        self.app.wait_until(lambda: self.app.find("option_setup").h > 0, "the options card")
        self.app.click("option_setup")                           # Choose type...
        self.wait_picker()
        self.pick(3, 1)
        self.assertEqual(self.point_count(), 3, "the new setup replaced the old one")


if __name__ == "__main__":
    newui_guitest.main()
