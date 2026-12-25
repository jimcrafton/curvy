r"""GUI check of the image effects (docs/image-effects-plan.md, EX-27, EX-29 and EX-32), with the real keyboard and mouse.

    python tests\gui\test_curvy_effects.py --exe C:\code\curvy\out\build\x64-release\curvy.exe

A colour grade added from the Effects panel's menu, the timeline bar's Effects button in Camera view, the grip that reorders, and undo;
bloom and grain added the same way, the grain changing while the ruler is scrubbed; a light dragged in Camera view with a lens flare on it.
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

    def camera_pixels(self):
        """A patch of Camera view's white, as the app draws it now."""
        x, y = self.picture_point()
        shot = self.app.screenshot()
        return [shot.pixel(x + i % 12, y + i // 12) for i in range(144)]

    def settled(self):
        """The patch once the picture is back in full size after the time moved."""
        self.app.wait_idle()
        last = [self.camera_pixels()]

        def still():
            before, last[0] = last[0], self.camera_pixels()
            return before == last[0]
        self.app.wait_until(still, "the picture to settle", interval=0.4)
        return last[0]

    def type_frame(self, frame):
        field = self.app.find("timelineFrame")
        self.app.click_at((field.x + field.w - 4, field.y + field.h // 2))
        self.app.key("ctrl+a")
        self.app.type(str(frame))
        self.app.key("enter")
        self.app.wait_until(lambda: self.app.prop("timelineFrame", "text") == str(frame), "frame %d" % frame)

    def test_bloom_and_grain_are_added_and_the_grain_changes_while_scrubbing(self):
        self.add("Bloom")
        self.assertEqual("curvyBloom", self.end())
        self.add("Grain")
        self.assertEqual("curvyGrain", self.end())
        self.assertEqual("Bloom", self.app.prop("effectName0", "text"))
        self.assertEqual("Grain", self.app.prop("effectName1", "text"))
        self.run_line("n = doc.image_display; n['amount'] = 1; n['response'] = 0; n['size'] = 0.01")
        self.run_line("curvy.commands.run('view.timeline')")
        self.app.wait_until(lambda: self.app.find("timelineCamera").visible, "the timeline")
        self.app.click("timelineCamera")
        self.expect_hint("Camera view: Camera 1")
        self.type_frame(3)
        third = self.settled()
        self.assertGreater(len(set(third)), 1, "there is grain on the white")
        self.type_frame(4)
        self.assertNotEqual(third, self.settled(), "another frame, other grain")
        ruler = self.app.find("timelineRuler")
        middle = ruler.y + ruler.h // 2
        self.app.drag((ruler.x + ruler.w // 4, middle), (ruler.x + ruler.w // 2, middle), steps=12)
        self.assertNotEqual("4", self.app.prop("timelineFrame", "text"))
        self.assertNotEqual(third, self.settled(), "the scrubbed frame")
        self.type_frame(3)
        self.assertEqual(third, self.settled(), "the same frame looks the same again")
        self.app.click("timelineCamera")
        self.expect_hint("Left the camera view")

    def test_undo_takes_grain_and_bloom_away_one_by_one(self):
        self.add("Bloom")
        self.add("Grain")
        self.undo()
        self.assertEqual("curvyBloom", self.end())
        self.assertFalse(self.app.find("effectRow1").visible)
        self.undo()
        self.assertEqual("curvyRender", self.end())
        self.assertFalse(self.app.find("effectRow0").visible)

    def test_a_light_is_dragged_in_camera_view_and_its_flare_follows(self):
        self.run_line("doc.artboards[0].background = (0, 0, 0, 1)")
        self.run_line("curvy.commands.run('object.addLight')")
        self.assertEqual("Light 1", self.read("doc.layers[0].items[-1].label"))
        self.run_line("l = doc.layers[0].items[-1]; r = doc.artboards[0].rect; l.x = r[0] + r[2] / 2; l.y = r[1] + r[3] / 2")
        self.run_line("curvy.commands.run('camera.view')")
        self.app.wait_idle()
        canvas = self.app.find("canvas")
        sun = (int(canvas.x + canvas.w / 2), int(canvas.y + canvas.h / 2))
        beside = (sun[0] + 24, sun[1] + 3)                       # off the sun, within the glow
        self.expect_pixel(beside, (0, 0, 0), "no flare yet")

        def lit(point):
            return sum(self.app.screenshot().pixel(*point)[:3]) > 60
        self.add("Lens flare")
        self.assertEqual("curvyFlare", self.end())
        self.app.wait_until(lambda: lit(beside), "the flare beside the sun")

        before = float(self.read("doc.layers[0].items[-1].x"))
        self.app.drag(sun, (sun[0] - 90, sun[1] + 40), steps=12)
        self.app.wait_idle()
        self.assertLess(float(self.read("doc.layers[0].items[-1].x")), before)
        self.app.wait_until(lambda: lit((beside[0] - 90, beside[1] + 40)), "the flare went with the sun")
        self.undo()
        self.assertAlmostEqual(before, float(self.read("doc.layers[0].items[-1].x")), places=2)
        self.app.wait_until(lambda: lit(beside), "the flare is back")
        self.undo()
        self.assertEqual("curvyRender", self.end())
        self.expect_pixel(beside, (0, 0, 0), "the flare is gone")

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
