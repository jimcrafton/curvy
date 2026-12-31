r"""GUI check of the float renderer (docs/image-effects-plan.md, EX-34), with the real keyboard and mouse.

    python tests\gui\test_curvy_floatrenderer.py --exe out\build\x64-release-float\curvy.exe

Needs a curvy built with a Blend2D that has float pixels (docs/building.md); with another build every test is skipped. The circle's fill is white
two stops up and a colour grade takes the picture two stops down: drawn in 8 bits the circle is clamped first and comes out grey, in floats it
is white again.
"""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_cameras import NodePanelCamera

WHITE = (255, 255, 255)
GREY = (137, 137, 137)      # white two stops down: 0.25 of linear light in sRGB


def exr_pixel(path, x, y):
    """The (r, g, b, a) of one pixel of an uncompressed 32-bit EXR of scanlines."""
    with open(path, "rb") as f:
        data = f.read()
    at, header = 8, {}
    while data[at] != 0:
        name_end = data.index(b"\0", at)
        type_end = data.index(b"\0", name_end + 1)
        size = struct.unpack_from("<i", data, type_end + 1)[0]
        header[data[at:name_end].decode()] = data[type_end + 5:type_end + 5 + size]
        at = type_end + 5 + size
    assert header["compression"] == b"\0", "an uncompressed file"
    left, top, right, bottom = struct.unpack("<4i", header["dataWindow"])
    width = right - left + 1
    line = struct.unpack_from("<Q", data, at + 1 + 8 * y)[0]
    a, b, g, r = (struct.unpack_from("<f", data, line + 8 + 4 * (channel * width + x))[0] for channel in range(4))
    return r, g, b, a


class FloatRenderer(NodePanelCamera):
    def setUp(self):
        super().setUp()
        self.run_line("r = doc.image_display; circle = back.items[0]")
        self.run_line("doc.set_fill(circle, (1, 1, 1, 1), intensity=2)")

    def grade(self):
        """Adds a colour grade two stops down."""
        self.run_line("n = doc.add_node('curvyGrade'); doc.connect(r, n); n['exposure'] = -2; doc.image_display = n")
        self.app.wait_idle()

    def need_floats(self):
        """Skips the test in a build whose Node panel has no `renderer` row."""
        self.run_line("selection.set(r)")
        self.app.wait_idle()
        for i in range(40):
            try:
                if self.app.prop("nodeCaption%d" % i, "text") == "renderer":
                    return
            except newui_guitest.GuiTestError:
                break
        raise unittest.SkipTest("this curvy has no float renderer")

    def choose(self, key):
        """Picks the next (`down`) or previous (`up`) choice of the render node's renderer in the Node panel."""
        row = self.show("r", "renderer")
        self.app.click("nodeChoice%d" % row)
        self.app.key(key)
        self.app.key("enter")
        self.app.wait_idle()

    def test_camera_view_settles_to_what_the_node_panel_says(self):
        self.need_floats()
        self.grade()
        self.expect_pixel(self.middle(), WHITE, "the circle in floats once the view settled")
        self.choose("up")
        self.assertEqual("0", self.read("int(r['renderer'])"))
        self.expect_pixel(self.middle(), GREY, "the circle clamped by the 8-bit renderer")
        self.choose("down")
        self.assertEqual("1", self.read("int(r['renderer'])"))
        self.expect_pixel(self.middle(), WHITE, "the circle in floats again")
        self.undo()
        self.expect_pixel(self.middle(), GREY, "the choice undone")

    def test_a_frame_rendered_in_floats_keeps_the_light_above_white(self):
        self.need_floats()
        self.run_line("r['renderer'] = 0")
        self.choose("down")
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "frame.$F4.exr").replace("\\", "/")
            self.run_line("out = doc.ensure_output_node('%s'); out['start'] = out['end'] = 1; out['half'] = 0; out['compress'] = 0" % path)
            self.run_line("selection.set(out)")
            self.app.wait_until(lambda: self.app.find("graphRenderButton").visible, "the Render frames to disk button")
            self.app.click("graphRenderButton")
            written = os.path.join(folder, "frame.0001.exr")
            self.app.wait_until(lambda: os.path.exists(written), "the frame on disk")
            red, green, blue, alpha = exr_pixel(written, 150, 150)
            self.assertAlmostEqual(4.0, red, delta=0.02)
            self.assertAlmostEqual(4.0, green, delta=0.02)
            self.assertAlmostEqual(4.0, blue, delta=0.02)
            self.assertAlmostEqual(1.0, alpha, places=3)

    def test_the_preview_panel_settles_to_floats(self):
        self.need_floats()
        self.grade()
        self.run_line("curvy.commands.run('panels.node')")       # hidden: with it the Preview can push the console's input out of the window
        self.run_line("curvy.commands.run('panels.preview')")
        self.app.wait_until(lambda: self.app.find("previewPicture").visible, "the Preview panel")
        self.app.wait_idle()
        view = self.app.find("previewPicture")
        point = (int(view.x + view.w / 2), int(view.y + view.h / 2))
        self.expect_pixel(point, WHITE, "the circle in floats in the Preview")
        self.run_line("r['renderer'] = 0")
        self.expect_pixel(point, GREY, "the circle in 8 bits in the Preview")


if __name__ == "__main__":
    newui_guitest.main()
