r"""GUI check of cameras (docs/artboards-plan.md, EX-25), with the real keyboard and mouse.

    python tests\gui\test_curvy_cameras.py --exe C:\code\curvy\out\build\x64-release\curvy.exe

The View ring adds a camera, 0 and the ring switch Camera view and Esc leaves it, and a drag of the frame's edge pans a keyed camera.
The camera's haze and a layer's brightness, set in the Node panel, show in Camera view (docs/image-effects-plan.md, EX-30), and so do its
aperture and the layer clicked with the Focus tool (EX-31). The timeline bar's Preview motion blur button draws a frame with the camera's
motion blur, switched on in the Node panel, until the time moves (EX-33).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase
from test_curvy_artboards import GREEN, RED, ArtboardsCase
from test_curvy_keyboard import KeyboardCase

WHITE = (255, 255, 255)
VIEW_MARGIN = 20.0
VK_BACKQUOTE = 0xC0


class Cameras(ArtboardsCase):
    def setUp(self):
        super().setUp()
        self.run_line("doc.add_layer().add_circle(75, 75, 40, (1, 0, 0, 1))")
        self.ring_fit("0", "Fit all artboards")
        self.at = self.fitted(0, 0, 1000, 300)

    def view_ring(self, key, hint):
        self.focus_pasteboard()
        self.tap_space()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: View", "the View ring")
        self.app.key(key)
        self.expect_hint(hint)
        self.app.wait_idle()

    def go_to(self, button, frame):
        self.app.click(button)
        self.app.wait_until(lambda: self.app.prop("timelineFrame", "text") == str(frame), "frame %d" % frame)

    def center(self):
        return [float(v) for v in self.read("doc.cameras[0].center").strip("()").split(",")]

    def assertNear(self, expected, got, slack=10.0):
        for want, value in zip(expected, got):
            self.assertLessEqual(abs(want - value), slack, "%s, not %s" % (got, expected))

    def in_view(self, x, y):
        """Where a point of a 300 x 300 artboard framed by (75, 75) at zoom 2 is on screen in Camera view."""
        canvas = self.app.find("canvas")
        side = min(canvas.w, canvas.h) - 2 * VIEW_MARGIN
        return (int(canvas.x + canvas.w / 2.0 + (x - 75) * side / 150.0), int(canvas.y + canvas.h / 2.0 + (y - 75) * side / 150.0))

    def test_the_view_ring_adds_a_camera_and_undo_takes_it_away(self):
        self.assertEqual("0", self.read("len(doc.cameras)"))
        self.view_ring("w", "Added Camera 1")
        self.assertEqual("1", self.read("len(doc.cameras)"))
        self.assertNear((150, 150), self.center(), 0.01)
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("0", self.read("len(doc.cameras)"))

    def test_camera_view_shows_the_framed_part_and_blocks_editing(self):
        self.run_line("doc.add_camera(doc.artboards[0]).set_framing((75, 75), 2)")
        self.focus_pasteboard()
        self.app.key("0")
        self.expect_hint("Camera view: Camera 1")
        self.expect_pixel(self.in_view(75, 75), RED, "the circle in the middle of the picture")
        self.expect_pixel(self.in_view(75 + 34, 75), RED, "the circle twice as big")
        self.expect_pixel(self.in_view(75 + 50, 75), WHITE, "the artboard beside it")
        self.app.click_at(self.in_view(75, 75))
        self.expect_hint("Camera view: 0 or Esc")
        self.app.key("escape")
        self.expect_hint("Left the camera view")
        self.expect_pixel(self.at(550, 150), GREEN, "the second artboard again")
        self.view_ring("c", "Camera view: Camera 1")
        self.app.key("0")
        self.expect_hint("Left the camera view")

    def test_a_drag_of_the_edge_pans_a_keyed_camera(self):
        self.run_line("doc.add_camera(doc.artboards[0]).set_framing((75, 75), 2)")
        self.run_line("curvy.commands.run('view.timeline')")
        self.app.wait_until(lambda: self.app.find("timelineCamera").visible, "the timeline bar's Camera view button")
        self.ring_fit("0", "Fit all artboards")
        self.at = self.fitted(0, 0, 1000, 300)
        self.app.click_at(self.at(150, 110))
        self.app.key(VK_BACKQUOTE)
        self.expect_hint("Object mode")
        self.app.key("k")
        self.expect_hint("Keyed 1 transform")
        self.go_to("timelineLast", 48)
        self.app.drag(self.at(150, 110), self.at(230, 110), steps=12)
        self.app.wait_idle()
        self.assertNear((155, 75), self.center())
        self.go_to("timelineFirst", 0)
        self.assertNear((75, 75), self.center(), 0.01)
        self.go_to("timelineLast", 48)
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertNear((75, 75), self.center(), 0.01)

        self.app.click("timelineCamera")
        self.expect_hint("Camera view: Camera 1")
        self.app.click("timelineCamera")
        self.expect_hint("Left the camera view")


class NodePanelCamera(KeyboardCase):
    """An artboard of 300 x 300 with a grey circle on a layer, seen in Camera view, and the Node panel beside it."""

    def setUp(self):
        self.make_settings_file("{ " + CurvyCase.TALL_WINDOW + "panels: { node: {}, outline: { hidden: true }, pyconsole: {}, "
                                "pyeditor: { hidden: true }, document: { hidden: true }, transform: { hidden: true }, toolOptions: { hidden: true }, "
                                "select: { hidden: true }, assets: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, "
                                "preview: { hidden: true }, xsheet: { hidden: true }, sideView: { hidden: true }, effects: { hidden: true }, "
                                "animLayers: { hidden: true } } }")
        CurvyCase.setUp(self)
        self.open_document()
        self.run_line("doc.artboards[0].rect = (0, 0, 300, 300)")
        self.run_line("back = doc.add_layer('Back'); back.add_circle(150, 150, 100, (0.5, 0.5, 0.5, 1))")
        self.run_line("c = doc.add_camera(doc.artboards[0])")
        self.focus_pasteboard()
        self.app.key("0")
        self.expect_hint("Camera view: Camera 1")

    def expect_pixel(self, point, colour, what):
        def there():
            return not newui_guitest.screenshot.differs(self.app.screenshot().pixel(*point), colour)
        self.app.wait_until(there, what)

    def middle(self):
        canvas = self.app.find("canvas")
        return (int(canvas.x + canvas.w / 2.0), int(canvas.y + canvas.h / 2.0))

    def scroll_to(self, row):
        """The parameter rows scroll; find gives a row's place even when it is scrolled out."""
        for _ in range(20):
            rows, caption = self.app.find("graphParamScroll"), self.app.find("nodeCaption%d" % row)
            if caption.y >= rows.y and caption.y + caption.h <= rows.y + rows.h:
                return
            self.app.wheel(rows.center, 1 if caption.y < rows.y else -1)
        self.fail("row %d does not scroll into view" % row)

    def show(self, node, param):
        """Selects a node and brings its row of the Node panel into view; returns the row."""
        self.run_line("selection.set(%s)" % node)
        self.app.wait_idle()
        for i in range(40):
            try:
                if self.app.prop("nodeCaption%d" % i, "text") == param:
                    self.scroll_to(i)
                    return i
            except newui_guitest.GuiTestError:
                break
        self.fail("no Node panel row " + param)

    def type_in(self, row, text):
        self.app.click("nodeField%d" % row)
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def undo(self):
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()


class Haze(NodePanelCamera):
    """docs/image-effects-plan.md, EX-30: the haze of the camera and the brightness of a layer, set in the Node panel."""

    def test_the_cameras_haze_is_switched_on_in_the_node_panel_and_undone(self):
        self.expect_pixel(self.middle(), (128, 128, 128), "the grey circle")
        self.run_line("c.haze_colour = (1, 0, 0, 1); c.haze_density = 1; back.depth = 500")
        self.expect_pixel(self.middle(), (128, 128, 128), "no haze yet")
        row = self.show("c.node", "haze")
        self.app.click("nodeChoice%d" % row)
        self.app.key("down")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual("True", self.read("c.haze"))
        self.expect_pixel(self.middle(), RED, "the circle lost in red haze")
        row = self.show("c.node", "hazeStart")
        self.type_in(row, "2000")
        self.expect_pixel(self.middle(), (128, 128, 128), "the haze starts behind it")
        self.undo()
        self.expect_pixel(self.middle(), RED, "the haze from where it was")
        self.undo()
        self.assertEqual("False", self.read("c.haze"))
        self.expect_pixel(self.middle(), (128, 128, 128), "the haze off again")

    def test_a_layers_brightness_is_typed_in_the_node_panel_and_undone(self):
        self.expect_pixel(self.middle(), (128, 128, 128), "the grey circle")
        row = self.show("back", "brightness")
        self.type_in(row, "1")
        self.assertEqual("1.0", self.read("back.brightness"))
        self.expect_pixel(self.middle(), (176, 176, 176), "twice the light")
        self.undo()
        self.assertEqual("0.0", self.read("back.brightness"))
        self.expect_pixel(self.middle(), (128, 128, 128), "as it was")


class Focus(NodePanelCamera):
    """docs/image-effects-plan.md, EX-31: the lens opened in the Node panel, and the Focus tool."""

    def in_picture(self, x, y):
        """Where a point of the 300 x 300 artboard's plane is on screen in Camera view."""
        canvas = self.app.find("canvas")
        side = min(canvas.w, canvas.h) - 2 * VIEW_MARGIN
        return (int(canvas.x + canvas.w / 2.0 + (x - 150) * side / 300.0), int(canvas.y + canvas.h / 2.0 + (y - 150) * side / 300.0))

    def test_the_aperture_blurs_a_far_layer_until_a_click_focuses_on_it(self):
        self.run_line("back.depth = 1000")                         # the circle is seen half as big, 50 around the middle
        outside, grey = self.in_picture(150 + 56, 150), (128, 128, 128)
        self.expect_pixel(outside, WHITE, "a sharp edge")
        row = self.show("c.node", "aperture")
        self.type_in(row, "60")                                    # a radius of 15
        self.assertEqual("60.0", self.read("c.aperture"))

        def soft():
            level = self.app.screenshot().pixel(*outside)[0]
            return 150 < level < 250
        self.app.wait_until(soft, "a soft edge")
        self.expect_pixel(self.middle(), grey, "the circle's middle")

        self.focus_pasteboard()
        self.app.key("f")
        self.expect_hint("Focus: click the layer")
        self.assertEqual("Focus", self.hint_tool())
        self.app.click_at(self.middle())
        self.expect_hint("Focus at")
        self.expect_pixel(outside, WHITE, "the circle in focus")
        self.app.key("ctrl+z")
        self.app.wait_until(soft, "the soft edge again")
        self.app.key("escape")
        self.expect_hint("Left the camera view")
        self.assertEqual("Select", self.hint_tool())
        self.assertEqual("1000.0", self.read("c.focus"))

    def test_f_opens_camera_view_and_two_clicks_with_auto_key_rack_the_focus(self):
        self.run_line("back.depth = 1000; doc.auto_key = True")
        self.run_line("curvy.commands.run('view.timeline')")
        self.app.wait_until(lambda: self.app.find("timelineCamera").visible, "the timeline")
        self.focus_pasteboard()
        self.app.key("escape")
        self.expect_hint("Left the camera view")
        self.app.key("f")
        self.expect_hint("Focus: click the layer")
        self.app.click_at(self.in_picture(20, 20))
        self.expect_hint("Focus at")
        self.app.click("timelineLast")
        self.app.wait_until(lambda: self.app.prop("timelineFrame", "text") == "48", "frame 48")
        self.app.click_at(self.middle())
        self.app.wait_idle()
        self.assertEqual("[1000.0, 2000.0]", self.read("[k[1] for k in doc.keys(c.node, 'focus')]"))


class MotionBlur(NodePanelCamera):
    """docs/image-effects-plan.md, EX-33: a pan of 100 points a frame, the circle (50 to 250 across) in the middle at frame 5."""

    def setUp(self):
        super().setUp()
        self.run_line("doc.set_expression(c.node, 'x', '150 + (frame - 5) * 100')")
        self.run_line("curvy.commands.run('view.timeline')")
        self.app.wait_until(lambda: self.app.find("timelineMotionBlur").visible, "the Preview motion blur button")
        self.type_frame(5)

    def type_frame(self, frame):
        field = self.app.find("timelineFrame")
        self.app.click_at((field.x + field.w - 4, field.y + field.h // 2))
        self.app.key("ctrl+a")
        self.app.type(str(frame))
        self.app.key("enter")
        self.app.wait_until(lambda: self.app.prop("timelineFrame", "text") == str(frame), "frame %d" % frame)

    def beside(self):
        """5 points right of the circle: white, and grey for part of the time the shutter is open."""
        canvas = self.app.find("canvas")
        side = min(canvas.w, canvas.h) - 2 * VIEW_MARGIN
        return (int(canvas.x + canvas.w / 2.0 + 105 * side / 300.0), int(canvas.y + canvas.h / 2.0))

    def smeared(self):
        level = self.app.screenshot().pixel(*self.beside())[0]
        return 150 < level < 250

    def shown(self):
        return bool(self.app.prop("timelineMotionBlur", "checked"))

    def test_the_preview_button_shows_it_until_the_time_is_scrubbed(self):
        button, window = self.app.find("timelineMotionBlur"), self.app.find("timelineBar")
        self.assertLessEqual(button.x + button.w, window.x + window.w, "the button fits the bar")
        self.expect_pixel(self.beside(), WHITE, "the plain picture")
        self.app.click("timelineMotionBlur")
        self.expect_hint("The camera's motion blur is off")
        self.assertFalse(self.shown())

        row = self.show("c.node", "motionBlur")
        self.app.click("nodeChoice%d" % row)
        self.app.key("down")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual("(True, 180.0, 8, 0.0)", self.read("(c.motion_blur, c.shutter, c.samples, c.phase)"))
        self.expect_pixel(self.beside(), WHITE, "not drawn before it is asked for")
        self.app.click("timelineMotionBlur")
        self.app.wait_until(self.smeared, "the smeared edge")
        self.expect_hint("The frame with motion blur")
        self.assertTrue(self.shown())
        self.assertEqual("5", self.app.prop("timelineFrame", "text"))

        ruler = self.app.find("timelineRuler")
        middle = ruler.y + ruler.h // 2
        self.app.drag((ruler.x + ruler.w // 4, middle), (ruler.x + ruler.w // 2, middle), steps=12)
        self.app.wait_until(lambda: not self.shown(), "the plain picture while scrubbing")
        self.type_frame(5)
        self.expect_pixel(self.beside(), WHITE, "the plain picture again")

        self.app.click("timelineMotionBlur")
        self.app.wait_until(self.smeared, "the smeared edge again")
        self.undo()
        self.assertEqual("False", self.read("c.motion_blur"))
        self.expect_pixel(self.beside(), WHITE, "an edit ends it too")
        self.assertFalse(self.shown())


if __name__ == "__main__":
    newui_guitest.main()
