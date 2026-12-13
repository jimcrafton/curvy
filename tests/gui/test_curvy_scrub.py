r"""GUI check of hold-key scrubbing in the Select tool (shell plan S5, WR-18), with the real mouse and keyboard: the chip's keys win over
their commands only while the chip shows, a held key and a sideways move scrub, the release is one undo step, Esc puts the value back and
Shift snaps; the pointer is hidden while scrubbing and put back where the key went down; with scrubAxis vertical an up / down move scrubs.

    python tests\gui\test_curvy_scrub.py --exe C:\code\curvy\out\build\x64-release\curvy.exe

The scene is the one of test_curvy_canvasselect.py (e1 a red circle at 150, 150; ln a line of width 4 at y 500). Values are read back
with doc.scrubs in the console.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_canvasselect as canvasselect

VK_SHIFT = 0x10
VK_ESCAPE = 0x1B
VK_B = 0x42
VK_O = 0x4F
VK_W = 0x57


class Scrub(canvasselect.CanvasSelectBase):
    def setUp(self):
        super().setUp()
        self.scene()
        self.give_the_canvas_the_keys()

    def give_the_canvas_the_keys(self):
        self.app.click_at(self.screen(500, 700))   # empty page: clears the selection, the canvas takes the focus
        self.app.wait_idle()

    def rest_on(self, x, y):
        """The pointer comes to rest on a document point long enough for the chip (150 ms)."""
        point = self.screen(x, y)
        self.app.bring_to_front()
        self.app._move_to((point[0] - 3, point[1]))
        time.sleep(0.05)
        self.app._move_to(point)
        time.sleep(0.4)
        self.app.wait_idle()
        return point

    def hold_and_move(self, vk, start, dx, modifier=None, escape=False, dy=0, during=None):
        app = self.app
        app._send([app._key(vk)])
        app.wait_idle()
        if modifier is not None:
            app._send([app._key(modifier)])
        for step in range(1, 6):
            app._move_to((start[0] + dx * step // 5, start[1] + dy * step // 5))
            time.sleep(0.03)
        app.wait_idle()
        if during is not None:
            during()
        if escape:
            app._send([app._key(VK_ESCAPE), app._key(VK_ESCAPE, up=True)])
            app.wait_idle()
        if modifier is not None:
            app._send([app._key(modifier, up=True)])
        app._send([app._key(vk, up=True)])
        app.wait_idle()

    def value(self, shape, part, key):
        self.run_line(f"print('VAL', [s['value'] for s in doc.scrubs({shape}, '{part}') if s['key'] == '{key}'][0])")
        line = [l for l in self.transcript().splitlines() if l.startswith("VAL ")][-1]
        return float(line.split()[1])

    def test_b_is_freehand_off_the_shape_and_scrubs_brightness_on_it(self):
        start = self.rest_on(150, 150)
        self.hold_and_move(VK_B, start, -100)
        self.assertEqual("Select", self.hint_tool(), "the chip's B is not the Freehand key")
        self.assertAlmostEqual(70.0, self.value("e1", "fill", "B"), delta=1.0)

        self.give_the_canvas_the_keys()
        self.rest_on(500, 700)
        self.app.key("b")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "B to choose Freehand off the shape")

    def test_a_held_key_scrubs_and_the_release_is_one_undo_step(self):
        start = self.rest_on(150, 150)
        self.hold_and_move(VK_O, start, -50)
        self.assertAlmostEqual(80.0, self.value("e1", "fill", "O"), delta=1.0)
        self.give_the_canvas_the_keys()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertAlmostEqual(100.0, self.value("e1", "fill", "O"), delta=0.1)

    def test_escape_puts_the_value_back(self):
        start = self.rest_on(150, 150)
        self.hold_and_move(VK_O, start, -50, escape=True)
        self.assertAlmostEqual(100.0, self.value("e1", "fill", "O"), delta=0.1)
        self.assertEqual("Select", self.hint_tool())

    def test_shift_snaps(self):
        start = self.rest_on(250, 500)
        self.hold_and_move(VK_W, start, 30, modifier=VK_SHIFT)
        self.assertAlmostEqual(8.0, self.value("ln", "outline", "W"), delta=0.01)

    def test_the_pointer_is_hidden_while_scrubbing_and_put_back_after(self):
        for escape in (False, True):
            start = self.rest_on(150, 150)
            hidden, down = self.app.pointer()
            self.assertFalse(hidden, "shown while the chip shows")
            seen = {}

            def look():
                seen["hidden"], seen["at"] = self.app.pointer()

            self.hold_and_move(VK_O, start, -50, escape=escape, during=look)
            how = "Esc" if escape else "the release"
            self.assertTrue(seen["hidden"], "hidden while scrubbing")
            self.assertNotEqual(down, seen["at"], "the move took it away")
            hidden, at = self.app.pointer()
            self.assertFalse(hidden, "shown again after " + how)
            self.assertEqual(down, at, "back where the key went down after " + how)
            self.give_the_canvas_the_keys()


class VerticalScrub(Scrub):
    def make_settings_file(self, text=""):
        # Added to the scene's settings (CanvasSelectBase writes its own file), not instead of them.
        pen = 'pen: { scrubAxis: "vertical" }'
        super().make_settings_file(text.replace("{ ", "{ " + pen + ", ", 1) if text else "{ " + pen + " }")

    def test_an_up_or_down_move_scrubs_on_the_vertical_axis(self):
        start = self.rest_on(150, 150)
        self.hold_and_move(VK_O, start, 80)
        self.assertAlmostEqual(100.0, self.value("e1", "fill", "O"), delta=0.1, msg="sideways is not the axis")
        self.give_the_canvas_the_keys()
        start = self.rest_on(150, 150)
        self.hold_and_move(VK_O, start, 0, dy=50)
        self.assertAlmostEqual(80.0, self.value("e1", "fill", "O"), delta=1.0, msg="down lowers it")


# The other scrub tests move sideways: on the vertical axis they would not hold, so VerticalScrub runs only its own.
for _name in [n for n in dir(Scrub) if n.startswith("test_")]:
    setattr(VerticalScrub, _name, None)


if __name__ == "__main__":
    newui_guitest.main()
