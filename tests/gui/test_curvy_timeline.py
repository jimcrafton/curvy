r"""GUI check of the timeline strip, with real mouse and keyboard.

    python tests\gui\test_curvy_timeline.py --exe out\build\x64-release\curvy.exe

The View ring's Timeline slot (M) and the top bar's Timeline button show and hide the bottom dock, which holds the timeline. Its buttons, frame
field and ruler move the playhead, Play runs it, and after a click or Return the keyboard is back with the canvas. The right dock's Frame range
panel (id "timeline") sets the frame range, the frame rate and the work range.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class TimelineGui(CurvyCase):
    # The Frame range panel at the top of the right dock, open, and nothing under it that would push it out of the window.
    SETTINGS = ("{ panels: { timeline: { collapsed: false }, document: { collapsed: true }, node: { collapsed: true }, transform: { collapsed: true }, "
                "toolOptions: { hidden: true }, select: { hidden: true }, assets: { collapsed: true }, pyconsole: { collapsed: true }, "
                "pyeditor: { collapsed: true }, outline: { hidden: true } } }")

    def setUp(self):
        self.make_settings_file(self.SETTINGS)
        super().setUp()
        self.new_a4()
        self.assertFalse(self.app.find("bottomArea").visible, "the bottom dock is hidden by default")
        self.toggle_timeline()
        self.app.wait_until(lambda: self.app.find("bottomArea").visible, "the bottom dock to show")
        self.app.wait_idle()

    def toggle_timeline(self):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))   # the pasteboard
        self.tap_space()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: View", "the View ring")
        self.app.key("m")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")

    def frame(self):
        return int(self.app.prop("timelineFrame", "text"))

    def test_the_strip_lies_in_the_bottom_dock_under_the_canvas_and_m_hides_it(self):
        canvas = self.app.find("canvas")
        area = self.app.find("bottomArea")
        bar = self.app.find("timelineBar")
        self.assertGreaterEqual(bar.y, canvas.y + canvas.h)
        self.assertLessEqual(bar.y + bar.h, area.y + area.h)
        self.assertGreater(bar.w, area.w * 0.9)
        self.toggle_timeline()
        self.app.wait_until(lambda: not self.app.find("bottomArea").visible, "the bottom dock to hide")

    def test_the_buttons_step_and_the_keyboard_goes_back_to_the_canvas(self):
        self.app.click("timelineNext")
        self.app.click("timelineNext")
        self.app.wait_until(lambda: self.frame() == 2, "two frames on")
        self.app.double_click("timelineNext")
        self.app.wait_until(lambda: self.frame() == 4, "two more frames for two quick clicks")
        self.app.click("timelineLast")
        self.app.wait_until(lambda: self.frame() == 48, "the last frame")
        self.app.click("timelineFirst")
        self.app.wait_until(lambda: self.frame() == 0, "the first frame")
        self.tap_space()   # the canvas has the keyboard, not the button
        self.app.key("escape")

    def test_a_typed_frame_and_the_ruler_move_the_playhead(self):
        field = self.app.find("timelineFrame")
        self.app.click_at((field.x + field.w - 4, field.y + field.h // 2))
        self.app.key("ctrl+a")
        self.app.type("12")
        self.app.key("enter")
        self.app.wait_until(lambda: self.frame() == 12, "the typed frame")
        ruler = self.app.find("timelineRuler")
        middle = ruler.y + ruler.h // 2
        self.app.drag((ruler.x + ruler.w // 4, middle), (ruler.x + ruler.w - 2, middle))
        self.app.wait_until(lambda: self.frame() == 48, "the scrubbed frame")
        self.tap_space()
        self.app.key("escape")

    def type_into(self, name, text):
        field = self.app.find(name)
        self.app.click_at((field.x + field.w - 4, field.y + field.h // 2))
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def test_the_panel_sets_the_range_and_the_strip_follows(self):
        self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()
        self.type_into("timelineEnd", "100")
        self.type_into("timelineWorkStart", "20")
        self.type_into("timelineWorkEnd", "30")
        self.assertEqual("30", self.app.prop("timelineWorkEnd", "text"))
        self.app.click("timelineLast")
        self.app.wait_until(lambda: self.frame() == 30, "the end of the work range")
        self.app.click("timelineFirst")
        self.app.wait_until(lambda: self.frame() == 20, "its start")

    def test_the_view_menu_hides_and_shows_the_timeline(self):
        self.toggle_timeline()
        self.app.wait_until(lambda: not self.app.find("bottomArea").visible, "the bottom dock to hide")
        self.toggle_timeline()
        self.app.wait_until(lambda: self.app.find("bottomArea").visible, "the bottom dock to show")

    def test_play_runs_until_stopped(self):
        self.app.click("timelinePlay")
        self.app.wait_until(lambda: self.app.prop("timelinePlay", "text") == "Stop", "playback")
        self.app.wait_until(lambda: self.frame() > 3, "the playhead to move")
        self.app.click("timelinePlay")
        self.app.wait_until(lambda: self.app.prop("timelinePlay", "text") == "Play", "playback to stop")
        stopped = self.frame()
        self.app.wait_idle()
        self.assertEqual(self.frame(), stopped)


if __name__ == "__main__":
    newui_guitest.main()
