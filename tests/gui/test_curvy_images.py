r"""GUI tests for pictures in the artwork (docs/images-symbols-undo-plan.md, DG-53 and DG-54) through the real file dialogs: Place a picture
from the Import ring, the Node panel's image section, Save As, a linked picture that is gone, and an SVG with a picture opened and
exported.

    python tests\gui\test_curvy_images.py --exe out\build\x64-release\curvy.exe
"""
import base64
import os
import struct
import sys
import zipfile
import zlib

from test_curvy_formats import FormatsCase
import newui_guitest


def write_png(path, width, height, rgb):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = (b"\x00" + bytes(rgb) * width) * height
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


class Images(FormatsCase):
    def launch(self):
        away = ("document", "transform", "toolOptions", "select", "assets", "animLayers", "effects", "sideView", "pyconsole", "pyeditor")
        with open(self.settings_file, "w") as f:   # the Outline and the Node panel in sight, without scrolling the dock
            f.write("{ " + self.TALL_WINDOW + "panels: { outline: {}, node: {}, " + ", ".join(name + ": { hidden: true }" for name in away) + " } }")
        return super().launch()

    def picture(self, name="photo.png"):
        path = os.path.join(self._dir.name, name)
        write_png(path, 200, 100, (200, 40, 40))
        return path

    def new_document(self):
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()

    def section_shows(self):
        return self.app.find("nodePanelImageSection").visible

    def place(self, key, path):
        self.document_ring("i", key)
        self.type_path(path)
        self.app.wait_until(lambda: self.hint_keys().startswith("Placed "), "the picture to be placed", timeout=30)
        self.app.wait_idle()

    def test_place_shows_the_section_and_ctrl_z_takes_it_back(self):
        self.new_document()
        self.place("p", self.picture())
        self.assertEqual("Placed photo.png", self.hint_keys())
        self.app.wait_until(lambda: self.section_shows(), "the image section")
        self.assertEqual("photo.png", self.app.prop("imageFile", "text"))
        self.assertEqual("200 \u00d7 100, embedded", self.app.prop("imageStore", "text"))
        self.app.key("ctrl+z")
        self.app.wait_until(lambda: not self.section_shows(), "the image to be gone")

    def test_save_as_writes_a_package(self):
        self.new_document()
        self.place("p", self.picture())
        package = os.path.join(self._dir.name, "one.curvy")
        self.app.key_raw("ctrl+shift+s")
        self.type_path(package)
        self.app.wait_until(lambda: os.path.exists(package), "the file", timeout=30)
        self.app.wait_idle()
        with zipfile.ZipFile(package) as z:
            self.assertIsNone(z.testzip())
            self.assertIn("drawing.json5", z.namelist())
            self.assertEqual(1, len([n for n in z.namelist() if n.startswith("pictures/")]))

    def test_a_missing_linked_picture_is_marked_and_a_double_click_on_the_mark_relinks_it(self):
        self.new_document()
        path = self.picture()
        self.place("k", path)
        self.assertEqual("200 \u00d7 100, linked", self.app.prop("imageStore", "text"))
        self.assertFalse(self.app.prop("imageMissingRow", "visible"))
        saved = os.path.join(self._dir.name, "linked.curvy")
        self.app.key_raw("ctrl+shift+s")
        self.type_path(saved)
        self.app.wait_until(lambda: os.path.exists(saved), "the file", timeout=30)
        self.app.wait_idle()
        with open(saved, "rb") as f:
            self.assertNotEqual(b"PK", f.read(2), "a linked picture leaves the file plain text")
        moved = os.path.join(self._dir.name, "moved.png")
        os.rename(path, moved)
        self.document_ring("o")
        self.type_path(saved)
        self.app.wait_until(lambda: self.hint_keys().startswith("Opened linked"), "the document to open", timeout=30)
        self.app.wait_idle()
        self.app.click("canvas")                                  # the picture is in the middle of the view
        self.app.wait_until(lambda: self.app.prop("imageMissingRow", "visible"), "the missing row")
        self.assertEqual("The file is missing", self.app.prop("imageMissing", "text"))
        tree = self.app.find("outlineTree")
        mark = (tree.x + tree.w - 13, tree.y + 22 + 11)           # the second row, under the layer's; the mark is its last 14 points but 6
        self.app.double_click(mark, settle=False)
        self.type_path(moved)
        self.app.wait_until(lambda: self.hint_keys() == "Linked 1 image to moved.png", "the picture to be linked", timeout=30)
        self.app.wait_until(lambda: not self.app.prop("imageMissingRow", "visible"), "the missing row to go")
        self.assertEqual("moved.png", self.app.prop("imageFile", "text"))

    def test_a_picture_comes_in_with_an_svg_and_goes_out_in_one(self):
        self.new_document()
        with open(self.picture(), "rb") as f:
            href = "data:image/png;base64," + base64.b64encode(f.read()).decode()
        source = os.path.join(self._dir.name, "with picture.svg")
        with open(source, "w", newline="\n") as f:
            f.write('<svg xmlns="http://www.w3.org/2000/svg" width="300" height="200"><image x="50" y="50" width="200" height="100" href="%s"/></svg>' % href)
        self.document_ring("o")
        self.type_path(source)
        self.app.wait_until(lambda: self.hint_keys().startswith("Opened with picture.svg"), "the SVG to open", timeout=30)
        self.app.wait_idle()
        self.assertEqual("Opened with picture.svg", self.hint_keys(), "nothing to warn about")
        self.app.click("canvas")
        self.app.wait_until(lambda: self.section_shows(), "the image section")
        self.assertEqual("200 \u00d7 100, embedded", self.app.prop("imageStore", "text"))
        out = os.path.join(self._dir.name, "out.svg")
        self.open_options(out)
        self.assertTrue(self.present("option_images"))
        self.app.click("ok", settle=False)
        self.app.wait_until(lambda: os.path.exists(out) and self.hint_keys().startswith("Exported"), "the export", timeout=30)
        with open(out, encoding="utf-8") as f:
            self.assertIn(href, f.read())


if __name__ == "__main__":
    sys.exit(newui_guitest.main())
