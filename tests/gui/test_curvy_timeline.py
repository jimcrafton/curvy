r"""GUI check of the timeline strip, with real mouse and keyboard.

    python tests\gui\test_curvy_timeline.py --exe out\build\x64-release\curvy.exe

The View ring's Timeline slot (M) shows and hides the bottom dock, which holds the strip. Its buttons, frame field and scrubber move the
playhead, Play runs it, and after a click or Return the keyboard is back with the canvas.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class TimelineGui(CurvyCase):
    def setUp(self):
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
        self.app.click("timelineLast")
        self.app.wait_until(lambda: self.frame() == 48, "the last frame")
        self.app.click("timelineFirst")
        self.app.wait_until(lambda: self.frame() == 0, "the first frame")
        self.tap_space()   # the canvas has the keyboard, not the button
        self.app.key("escape")

    def test_a_typed_frame_and_the_scrubber_move_the_playhead(self):
        field = self.app.find("timelineFrame")
        self.app.click_at((field.x + field.w - 4, field.y + field.h // 2))
        self.app.key("ctrl+a")
        self.app.type("12")
        self.app.key("enter")
        self.app.wait_until(lambda: self.frame() == 12, "the typed frame")
        scrub = self.app.find("timelineScrub")
        middle = scrub.y + scrub.h // 2
        self.app.drag((scrub.x + scrub.w // 4, middle), (scrub.x + scrub.w - 2, middle))
        self.app.wait_until(lambda: self.frame() == 48, "the scrubbed frame")
        self.tap_space()
        self.app.key("escape")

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
