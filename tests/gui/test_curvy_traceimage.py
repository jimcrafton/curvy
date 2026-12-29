r"""GUI check of the trace layer's reference images: the Image tool (place, choose, move, resize, the size card with its typed width and height and
proportions lock, Delete) and the Trace select card, driven with the real mouse and keyboard from a new document.

    python tests\gui\test_curvy_traceimage.py --exe out\build\x64-release\curvy.exe

The picture is placed from the console (the Place image command opens a native file dialog). Click points come from the document
coordinates and the canvas rectangle, never hard-coded pixels.
"""
import os
import struct
import sys
import tempfile
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


DIALOG_PICTURE = os.path.join(curvyPaths.SAMPLES_DIR, "trace", "city-rough-model.jpg")   # the photo the Place image dialog is given


def write_png(path, width, height):
    rows = b"".join(b"\x00" + bytes([200, 60, 60]) * width for _ in range(height))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


class TraceImageGui(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()
        self._pictures = tempfile.TemporaryDirectory()
        self.addCleanup(self._pictures.cleanup)
        self.picture = os.path.join(self._pictures.name, "ref.png").replace("\\", "/")
        write_png(self.picture, 200, 100)
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()
        self.run_line("print('PAGE', doc.page_width, doc.page_height)")
        page = [l for l in self.transcript().splitlines() if l.startswith("PAGE ")][-1].split()
        self.page = (float(page[1]), float(page[2]))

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

    def number(self, expression):
        return float(self.read(expression))

    def screen(self, x, y):
        canvas = self.app.find("canvas")
        pw, ph = self.page
        zoom = min((canvas.w - 80.0) / pw, (canvas.h - 80.0) / ph, 1.0)
        w_, h_ = pw * zoom, ph * zoom
        pan_x = (canvas.w - w_) * 0.5
        pan_y = (canvas.h - h_) * 0.5 if h_ < canvas.h - 40.0 else 20.0
        return (int(canvas.x + pan_x + x * zoom), int(canvas.y + pan_y + y * zoom))

    def pasteboard(self):
        canvas = self.app.find("canvas")
        return (canvas.x + 40, canvas.y + canvas.h - 40)

    def open_layer_ring(self):
        """Document ring T (enters the trace layer), then the Trace ring, whose centre item opens the Layer ring."""
        self.app.click_at(self.pasteboard())
        self.tap_space()
        self.app.key("t")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.click_at(self.pasteboard())
        canvas = self.app.find("canvas")
        middle = (canvas.x + canvas.w // 2, canvas.y + canvas.h // 2)   # the ring opens at the pointer; its hub is the pointer spot
        self.app._move_to(middle)
        self.app.wait_idle()                                       # the ring opens where the app last saw the pointer
        time.sleep(0.2)
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Trace", "the Trace ring")
        self.app.click_at(middle)
        try:
            self.app.wait_until(lambda: self.hint_keys() == "Ring: Layer", "the Layer ring", timeout=2.0)
        except newui_guitest.app.GuiTestError:
            self.app.click_at(middle)                              # the first press just after the ring opened is sometimes not taken
            self.app.wait_until(lambda: self.hint_keys() == "Ring: Layer", "the Layer ring, hint is " + repr(self.hint_keys()))

    def choose_image_tool(self):
        self.open_layer_ring()
        self.app.key("i")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")

    def place_picture(self):
        self.run_line("doc.add_trace_image(r'" + self.picture + "')")
        self.assertEqual(self.read("len(doc.trace_images)"), "1")

    def image_box(self):
        return [self.number("doc.trace_images[0]." + name) for name in ("x", "y", "width", "height")]

    def place_through_the_dialog(self, by_mouse=False):
        self.open_layer_ring()
        if by_mouse:
            canvas = self.app.find("canvas")
            hub = (canvas.x + canvas.w // 2, canvas.y + canvas.h // 2)
            self.app._move_to((hub[0] + 51, hub[1] + 106))         # Place image is slot 3 of 7, clockwise from the top
            self.app._send([self.app._mouse(0x0002)])              # left button down: the command runs on the press
        else:
            self.app.key_raw("p")                                  # the app blocks inside the modal dialog, so no wait_idle here
        self.app.wait_for_dialog()
        time.sleep(1.0)                                            # typing at once loses the first characters of the path
        self.app._wait_quiet()
        for c in DIALOG_PICTURE:                                   # one character at a time, with a pause, so none is lost
            self.app._send([self.app._key(0, unicode_char=c), self.app._key(0, up=True, unicode_char=c)])
            time.sleep(0.05)
        time.sleep(0.5)
        self.app.key_raw("enter")
        if by_mouse:
            time.sleep(1.0)
            self.app._send([self.app._mouse(0x0004)])              # the user's button comes up after the dialog is gone
        self.app.wait_idle()
        self.app.wait_until(lambda: self.read("len(doc.trace_images)") == "1", "the picture to be placed")

    def test_place_image_by_clicking_its_ring_slot_then_move_choose_and_leave(self):
        self.place_through_the_dialog(by_mouse=True)
        x, y, w, h = self.image_box()
        self.app.drag(self.screen(x + w / 2, y + h / 2), self.screen(x + w / 2 + 50, y + h / 2 + 30))
        self.app.wait_idle()
        moved = self.image_box()
        self.assertGreater(moved[0], x + 15, "dragged straight after placing with the mouse")
        self.app.click_at(self.screen(x + w + 80, y + h + 80))
        self.app.wait_idle()
        self.app.click_at(self.screen(moved[0] + moved[2] / 2, moved[1] + moved[3] / 2))
        self.app.wait_idle()
        self.app.drag(self.screen(moved[0] + moved[2] / 2, moved[1] + moved[3] / 2), self.screen(moved[0] + moved[2] / 2 - 40, moved[1] + moved[3] / 2))
        self.app.wait_idle()
        self.assertLess(self.image_box()[0], moved[0] - 10, "chosen and moved again")
        self.leave_trace()

    def test_place_image_through_the_dialog_then_move_choose_and_leave(self):
        self.place_through_the_dialog()
        x, y, w, h = self.image_box()
        self.app.drag(self.screen(x + w / 2, y + h / 2), self.screen(x + w / 2 + 50, y + h / 2 + 30))
        self.app.wait_idle()
        moved = self.image_box()
        self.assertGreater(moved[0], x + 15, "dragged straight after placing")
        self.app.click_at(self.screen(x + w + 80, y + h + 80))     # beside it: not chosen any more
        self.app.wait_idle()
        self.app.click_at(self.screen(moved[0] + moved[2] / 2, moved[1] + moved[3] / 2))
        self.app.wait_idle()
        self.app.drag(self.screen(moved[0] + moved[2] / 2, moved[1] + moved[3] / 2), self.screen(moved[0] + moved[2] / 2 - 40, moved[1] + moved[3] / 2))
        self.app.wait_idle()
        self.assertLess(self.image_box()[0], moved[0] - 10, "chosen and moved again")
        self.leave_trace()

    def test_a_click_then_a_drag_moves_the_picture(self):
        self.place_picture()
        self.choose_image_tool()
        x, y, w, h = self.image_box()
        centre = (x + w / 2, y + h / 2)
        self.app.drag(self.screen(*centre), self.screen(centre[0] + 60, centre[1] + 40))
        self.app.wait_idle()
        moved = self.image_box()
        self.assertGreater(moved[0], x + 20, "the picture moved right")
        self.assertGreater(moved[1], y + 15, "and down")

    def test_a_picture_is_chosen_again_by_clicking_it_after_a_click_beside_it(self):
        self.place_picture()
        self.choose_image_tool()
        x, y, w, h = self.image_box()
        self.app.click_at(self.screen(x - 5, y + h + 40))            # beside the picture: drops the choice
        self.app.wait_idle()
        self.app.click_at(self.screen(x + w / 2, y + h / 2))         # on it again: chosen
        self.app.wait_idle()
        self.app.key("delete")
        self.app.wait_idle()
        self.assertEqual(self.read("len(doc.trace_images)"), "0", "Delete removed the chosen picture")

    def leave_trace(self):
        self.app.click_at(self.pasteboard())
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Trace", "the Trace ring")
        self.app.key("x")                                          # Done
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "the Select tool")

    def test_the_image_tool_can_be_left_with_done_before_and_after_a_choice(self):
        self.place_picture()
        self.choose_image_tool()
        self.leave_trace()
        self.choose_image_tool()
        x, y, w, h = self.image_box()
        self.app.click_at(self.screen(x + w / 2, y + h / 2))
        self.app.wait_idle()
        self.app.key("escape")                                     # drops the choice
        self.app.wait_idle()
        self.leave_trace()

    def type_into(self, name, text):
        """Replaces what a card field holds: click it, select all, type, Enter."""
        self.app.click(name)
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def test_choosing_the_image_tool_opens_a_card_that_stays_open_while_working(self):
        self.place_picture()
        self.choose_image_tool()
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the card to open with the tool")
        for name in ("option_traceImageWidth", "option_traceImageHeight", "option_traceImageLock", "option_traceImageOpacity"):
            self.assertGreater(self.app.find(name).h, 0, name + " is on the card")
        x, y, w, h = self.image_box()
        self.app.click_at(self.screen(x + w / 2, y + h / 2))
        self.app.wait_idle()
        self.assertTrue(self.app.find("toolOptionsCard").visible, "a click on the picture leaves the card open")
        self.app.drag(self.screen(x + w / 2, y + h / 2), self.screen(x + w / 2 + 40, y + h / 2))
        self.app.wait_idle()
        self.assertTrue(self.app.find("toolOptionsCard").visible, "and so does a drag")

    def test_a_typed_width_resizes_the_picture_in_proportion_and_the_height_follows(self):
        self.place_picture()
        self.choose_image_tool()
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the card")
        x, y, w, h = self.image_box()
        self.app.click_at(self.screen(x + w / 2, y + h / 2))
        self.app.wait_idle()
        self.type_into("option_traceImageWidth", "300pt")
        nx, ny, nw, nh = self.image_box()
        self.assertAlmostEqual(nw, 300.0, delta=0.01)
        self.assertAlmostEqual(nh, 300.0 * h / w, delta=0.01, msg="the lock keeps the proportions")
        self.assertAlmostEqual(nx, x, delta=0.01, msg="the top left corner stays")
        self.assertIn("300", self.app.text_of("option_traceImageWidth"), "the field shows the new width")

    def test_unlocking_the_proportions_lets_the_height_change_alone(self):
        self.place_picture()
        self.choose_image_tool()
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the card")
        x, y, w, h = self.image_box()
        self.app.click_at(self.screen(x + w / 2, y + h / 2))
        self.app.wait_idle()
        self.app.click("option_traceImageLock")
        self.app.wait_idle()
        self.type_into("option_traceImageHeight", "40pt")
        _, _, nw, nh = self.image_box()
        self.assertAlmostEqual(nh, 40.0, delta=0.01)
        self.assertAlmostEqual(nw, w, delta=0.01, msg="unlocked: the width is untouched")

    def test_a_word_in_the_size_field_is_refused_and_the_old_value_returns(self):
        self.place_picture()
        self.choose_image_tool()
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the card")
        x, y, w, h = self.image_box()
        self.app.click_at(self.screen(x + w / 2, y + h / 2))
        self.app.wait_idle()
        before = self.app.text_of("option_traceImageWidth")
        self.type_into("option_traceImageWidth", "wide")
        self.assertEqual(self.image_box()[2], w)
        self.assertEqual(self.app.text_of("option_traceImageWidth"), before)

    def test_a_trace_shape_gets_its_size_typed_through_the_trace_select_card(self):
        self.run_line("doc.add_trace_item(curvy.TraceItem(100, 100, 200, 180))")
        self.open_layer_ring()
        self.app.key("escape")                                     # back to a plain canvas; the Trace ring's Select slot is next
        self.app.click_at(self.pasteboard())
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Trace", "the Trace ring")
        self.app.key("s")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the Trace select card")
        self.app.click_at(self.screen(150, 100))                   # on the rectangle's top edge
        self.app.wait_idle()
        self.type_into("option_traceSelectWidth", "300pt")
        self.assertAlmostEqual(self.number("doc.trace_items[0].width"), 300.0, delta=0.01)
        self.assertAlmostEqual(self.number("doc.trace_items[0].height"), 240.0, delta=0.01, msg="locked: 100 x 80 became 300 x 240")
        self.leave_trace()

    def test_a_corner_drag_resizes_in_proportion(self):
        self.place_picture()
        self.choose_image_tool()
        x, y, w, h = self.image_box()
        self.app.click_at(self.screen(x + w / 2, y + h / 2))
        self.app.wait_idle()
        self.app.drag(self.screen(x + w, y + h), self.screen(x + w + 60, y + h + 10))
        self.app.wait_idle()
        _, _, w2, h2 = self.image_box()
        self.assertGreater(w2, w + 20, "wider")
        self.assertAlmostEqual(w2 / h2, w / h, delta=0.01, msg="same proportions")

    def test_to_image_makes_it_an_image_in_the_drawing(self):
        self.place_picture()
        x, y, width, height = self.image_box()
        self.open_layer_ring()
        self.app.key("o")
        self.app.wait_until(lambda: self.hint_keys() == "ref.png is an image in the drawing now", "the image")
        self.app.wait_idle()
        self.assertEqual(self.read("len(doc.trace_images)"), "0")
        self.assertTrue(self.app.find("nodePanelImageSection").visible, "it is selected")
        self.assertIn("embedded", self.app.prop("imageStore", "text"))
        self.app.click_at(self.screen(x + width / 2, y + height / 2))
        self.app.key("ctrl+z")
        self.assertEqual(self.read("len(doc.trace_images)"), "1")


if __name__ == "__main__":
    newui_guitest.main()
