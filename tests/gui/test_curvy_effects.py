r"""GUI check of the image effects (docs/image-effects-plan.md, EX-27), with the real keyboard and mouse.

    python tests\gui\test_curvy_effects.py --exe C:\code\curvy\out\build\x64-release\curvy.exe

A colour grade added from the Effects panel's menu, the timeline bar's Effects button in Camera view, the grip that reorders, and undo.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_artboards import ArtboardsCase

WHITE = (255, 255, 255)
HALF = (188, 188, 188)      # white one stop down: 0.5 of linear light in sRGB


class Effects(ArtboardsCase):
    def setUp(self):
        super().setUp()
        self.run_line("doc.add_layer().add_circle(75, 75, 20, (1, 0, 0, 1))")
        self.run_line("doc.add_camera(doc.artboards[0])")
        self.show_panel()

    def show_panel(self):
        self.run_line("curvy.commands.run('panels.effects')")   # away, then back: a panel it shows is expanded and scrolled to
        self.run_line("curvy.commands.run('panels.effects')")
        self.app.wait_until(lambda: self.app.find("effectsAdd").visible, "the Effects panel")
        self.app.wait_idle()

    def add(self, label):
        self.choose_from("effectsAdd", label)
        self.expect_hint("Added " + label)
        self.app.wait_idle()

    def end(self):
        return self.read("doc.image_display.type_name()")

    def undo(self):
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def picture_point(self):
        """A point of the artboard's white in Camera view, away from the circle."""
        canvas = self.app.find("canvas")
        return (int(canvas.x + canvas.w / 2.0), int(canvas.y + canvas.h / 2.0))

    def test_a_grade_is_added_and_undo_takes_it_away(self):
        self.assertEqual("curvyRender", self.end())
        self.add("Colour grade")
        self.assertEqual("Colour grade", self.app.prop("effectName0", "text"))
        self.assertEqual("curvyGrade", self.end())
        self.undo()
        self.assertEqual("curvyRender", self.end())
        self.assertFalse(self.app.find("effectRow0").visible)

    def test_the_effects_button_shows_the_picture_with_and_without_them(self):
        self.add("Colour grade")
        self.run_line("doc.image_display['exposure'] = -1")
        self.run_line("curvy.commands.run('view.timeline')")
        self.app.wait_until(lambda: self.app.find("timelineEffects").visible, "the timeline bar's Effects button")
        self.show_panel()                                       # the timeline made the dock shorter
        tick, dock = self.app.find("effectTick0"), self.app.find("rightArea")
        self.assertTrue(dock.y <= tick.y and tick.y + tick.h <= dock.y + dock.h, "the tick is in view")
        self.app.click("timelineCamera")
        self.expect_hint("Camera view: Camera 1")
        self.expect_pixel(self.picture_point(), HALF, "white one stop down")
        self.app.click("timelineEffects")
        self.expect_hint("Camera view shows the picture as it is drawn")
        self.expect_pixel(self.picture_point(), WHITE, "the plain picture")
        self.app.click("timelineEffects")
        self.expect_hint("Camera view shows the effects")
        self.expect_pixel(self.picture_point(), HALF, "the effects again")
        self.app.click("effectTick0")
        self.expect_pixel(self.picture_point(), WHITE, "the grade switched off")
        self.app.click("timelineCamera")
        self.expect_hint("Left the camera view")

    def test_a_drag_of_the_grip_reorders_and_undo_puts_it_back(self):
        self.add("Colour grade")
        self.add("Vignette")
        self.assertEqual("curvyVignette", self.end())
        first, grip = self.app.find("effectRow0"), self.app.find("effectGrip1")
        x = int(grip.x + grip.w / 2)
        self.app.drag((x, int(grip.y + grip.h / 2)), (x, int(first.y + 4)), steps=12)
        self.app.wait_idle()
        self.assertEqual("Vignette", self.app.prop("effectName0", "text"))
        self.assertEqual("curvyGrade", self.end())
        self.undo()
        self.assertEqual("Colour grade", self.app.prop("effectName0", "text"))
        self.assertEqual("curvyVignette", self.end())

    def test_the_cross_removes_one_and_joins_the_rest(self):
        self.add("Colour grade")
        self.add("Vignette")
        self.app.click("effectRemove0")
        self.expect_hint("Removed Colour grade")
        self.assertEqual("Vignette", self.app.prop("effectName0", "text"))
        self.assertEqual("curvyVignette", self.end())
        self.assertFalse(self.app.find("effectRow1").visible)


if __name__ == "__main__":
    newui_guitest.main()
