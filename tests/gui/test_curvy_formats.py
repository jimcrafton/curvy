r"""GUI tests for other file formats in the editor (docs/io-plan.md IO-2) through the real file dialogs: Open of an SVG, Esc part way
through a large one, Place into the open document, Export with the options dialog, and the dialog itself.

    python tests\gui\test_curvy_formats.py --exe out\build\x64-release\curvy.exe

The SVG files are the ones in tests/data/svg (see the README there).
"""
import ctypes
import os
import re
import shutil
import sys
import tempfile
import time

from curvyCase import CurvyCase
import newui_guitest

SVG_DATA = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "svg")
OPTIONS_TITLE = "Export"


def window_title():
    user = ctypes.windll.user32
    title = ctypes.create_unicode_buffer(256)
    user.GetWindowTextW(user.GetForegroundWindow(), title, 256)
    return title.value


class FormatsCase(CurvyCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.settings_file = os.path.join(self._dir.name, "settings.json5")
        super().setUp()

    def launch(self):
        return newui_guitest.App(newui_guitest.testing.Settings.exe or self.exe, ("--settings", self.settings_file),
                                 cwd=newui_guitest.testing.Settings.cwd)

    def copy_svg(self, name):
        path = os.path.join(self._dir.name, name)
        shutil.copyfile(os.path.join(SVG_DATA, name), path)
        return path

    def document_ring(self, *keys):
        """Space off the page opens the Document ring; then the keys (the last one may open a modal dialog, so it is sent raw)."""
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + canvas.w - 40, canvas.y + canvas.h - 40))
        self.tap_space()
        for key in keys[:-1]:
            self.app.key(key)
        self.app.key_raw(keys[-1])

    def type_path(self, path):
        self.app.wait_for_dialog()
        time.sleep(1.0)                                          # typing at once loses the first characters of the path
        self.app.type_raw(path)
        self.app.key_raw("enter")

    def doc_name(self):
        return self.app.prop("documentName", "text")

    def present(self, name):
        try:
            return self.app.find(name).w > 0
        except newui_guitest.GuiTestError:
            return False

    def open_svg(self, name):
        path = self.copy_svg(name)
        self.document_ring("o")
        self.type_path(path)
        self.app.wait_until(lambda: self.hint_keys().startswith("Opened " + name), "the SVG to open", timeout=30)
        self.app.wait_idle()

    def open_options(self, path):
        """Document ring, Export, SVG: the save dialog, then the options dialog."""
        self.document_ring("e", "s")
        self.type_path(path)
        self.app.wait_until(lambda: self.present("option_structure") and window_title() == OPTIONS_TITLE, "the options dialog")
        self.app.wait_idle()
        time.sleep(0.5)


class OpenSvg(FormatsCase):
    def test_an_svg_opens_as_a_new_untitled_modified_document(self):
        self.new_a4()
        self.open_svg("chinesePaintings.svg")
        self.assertEqual("Opened chinesePaintings.svg", self.hint_keys(), "no warnings for this file")
        self.assertEqual("chinesePaintings", self.doc_name())
        self.assertEqual("curvy - chinesePaintings *", window_title(), "untitled and modified: closing it asks to save it")

    def test_the_warnings_go_to_the_log_and_the_hint_counts_them(self):
        self.new_a4()
        self.open_svg("inkscapeLayers.svg")
        self.assertEqual("Opened inkscapeLayers.svg with 3 warnings: see the log", self.hint_keys())
        self.assertEqual("inkscapeLayers", self.doc_name())

    def test_esc_part_way_through_a_large_svg_keeps_the_open_document(self):
        self.new_a4()
        path = self.copy_svg("colorfulVortex.svg")
        self.document_ring("o")
        self.type_path(path)
        self.app.wait_until(lambda: self.hint_keys().startswith("Opening colorfulVortex.svg"), "the import to start", interval=0.02)
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.hint_keys() == "Open cancelled", "the import to stop", timeout=30)
        self.assertEqual("A4", self.doc_name(), "the document that was open is still there")
        self.assertEqual("Select", self.hint_tool())


class ImportPdf(FormatsCase):
    def import_pdf(self, name, pages):
        """A new A4, then Import ring, PDF / AI, of a file with this many pages, a red square on each."""
        self.new_a4()
        path = os.path.join(self._dir.name, name)
        content = "1 0 0 rg 10 10 30 30 re f"
        kids = " ".join("%d 0 R" % (4 + i) for i in range(pages))
        with open(path, "w", newline="\n") as f:
            f.write("%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n")
            f.write("2 0 obj << /Type /Pages /Kids [%s] /Count %d /MediaBox [0 0 100 100] >> endobj\n" % (kids, pages))
            f.write("3 0 obj << /Length %d >>\nstream\n%s\nendstream\nendobj\n" % (len(content), content))
            for i in range(pages):
                f.write("%d 0 obj << /Type /Page /Parent 2 0 R /Contents 3 0 R >> endobj\n" % (4 + i))
            f.write("trailer << /Root 1 0 R >>\n")
        self.document_ring("i", "f")
        self.type_path(path)

    def wait_for_pages(self):
        self.app.wait_until(lambda: self.present("pagesImportButton") and window_title() == "Import PDF Pages", "the page dialog", timeout=30)
        self.app.wait_idle()
        time.sleep(0.5)

    def test_a_pdf_of_several_pages_asks_which_and_enter_imports_them_all(self):
        self.import_pdf("three.pdf", 3)
        self.wait_for_pages()
        self.assertEqual("3", self.app.prop("pagesCountLabel", "text"))
        self.app.key_raw("enter")
        self.app.wait_until(lambda: self.hint_keys().startswith("Opened three.pdf"), "the PDF to open", timeout=30)
        self.assertEqual("Opened three.pdf", self.hint_keys(), "every page is an artboard: nothing to warn about")
        self.assertEqual("curvy - three *", window_title())

    def test_cancel_in_the_page_dialog_keeps_the_open_document(self):
        self.import_pdf("three.pdf", 3)
        self.wait_for_pages()
        self.app.click("pagesCancelButton", settle=False)
        self.app.wait_until(lambda: self.hint_keys() == "Open cancelled", "the import to stop")
        self.assertEqual("A4", self.doc_name())

    def test_the_import_ring_opens_a_pdf_of_one_page_without_asking(self):
        self.import_pdf("square.pdf", 1)
        self.app.wait_until(lambda: self.hint_keys().startswith("Opened square.pdf"), "the PDF to open", timeout=30)
        self.app.wait_idle()
        self.assertEqual("Opened square.pdf", self.hint_keys(), "no warnings for this file")
        self.assertEqual("curvy - square *", window_title())


class PlaceSvg(FormatsCase):
    def test_place_adds_the_drawing_to_the_open_document_as_one_step(self):
        self.new_a4()
        path = self.copy_svg("inkscapeLayers.svg")
        self.document_ring("i", "l")
        self.type_path(path)
        self.app.wait_until(lambda: self.hint_keys().startswith("Placed inkscapeLayers.svg"), "the SVG to be placed", timeout=30)
        self.app.wait_idle()
        self.assertEqual("Placed inkscapeLayers.svg with 3 warnings: see the log", self.hint_keys())
        self.assertEqual("A4", self.doc_name(), "the open document stays")
        self.assertEqual("curvy - A4 *", window_title())

    def test_esc_part_way_through_a_large_place_changes_nothing(self):
        self.new_a4()
        path = self.copy_svg("colorfulVortex.svg")
        self.document_ring("i", "l")
        self.type_path(path)
        self.app.wait_until(lambda: self.hint_keys().startswith("Placing colorfulVortex.svg"), "the import to start", interval=0.02)
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.hint_keys() == "Place cancelled", "the import to stop", timeout=30)
        self.assertEqual("curvy - A4", window_title(), "not even modified")


class ExportSvg(FormatsCase):
    def test_export_writes_the_file_with_the_options_chosen(self):
        self.open_svg("inkscapeLayers.svg")
        out = os.path.join(self._dir.name, "out.svg")
        self.open_options(out)
        self.app.click("option_metadata", settle=False)         # on by default: off
        self.app.click("option_precision", settle=False)
        self.app.key_raw("ctrl+a")
        self.app.type_raw("1")
        self.app.click("ok", settle=False)
        self.app.wait_until(lambda: window_title() != OPTIONS_TITLE, "the options dialog to close")
        self.app.wait_until(lambda: self.hint_keys().startswith("Exported out.svg"), "the export to finish", timeout=30)
        with open(out, encoding="utf-8") as f:
            text = f.read()
        self.assertNotIn("<metadata", text, "metadata was turned off")
        self.assertNotIn("<title", text)
        self.assertIn('inkscape:groupmode="layer"', text, "the layers are kept")
        self.assertIsNone(re.search(r'd="[^"]*\d\.\d\d', text), "one decimal at most")
        self.assertEqual("inkscapeLayers", self.doc_name(), "an export does not rename the document")
        self.assertTrue(window_title().endswith("*"), "nor save it")

    def test_each_page_of_a_pdf_is_exported_as_its_own_svg(self):
        self.new_a4()
        path = os.path.join(self._dir.name, "two.pdf")
        with open(path, "w", newline="\n") as f:
            f.write("%PDF-1.4\n1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                    "2 0 obj << /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 /MediaBox [0 0 100 100] >> endobj\n"
                    "3 0 obj << /Type /Page /Parent 2 0 R >> endobj\n4 0 obj << /Type /Page /Parent 2 0 R >> endobj\n"
                    "trailer << /Root 1 0 R >>\n")
        self.document_ring("i", "f")
        self.type_path(path)
        self.app.wait_until(lambda: self.present("pagesImportButton") and window_title() == "Import PDF Pages", "the page dialog", timeout=30)
        self.app.wait_idle()
        time.sleep(0.5)
        self.app.key_raw("enter")
        self.app.wait_until(lambda: self.hint_keys() == "Opened two.pdf", "the PDF to open", timeout=30)
        self.app.wait_idle()
        self.open_options(os.path.join(self._dir.name, "card.svg"))
        self.app.click("option_artboard", settle=False)
        time.sleep(0.5)
        self.app.key_raw("down")
        self.app.key_raw("enter")
        time.sleep(0.5)
        self.app.click("ok", settle=False)
        self.app.wait_until(lambda: self.hint_keys().startswith("Exported 2 files"), "both files", timeout=30)
        for name in ("card-Page 1.svg", "card-Page 2.svg"):
            self.assertTrue(os.path.exists(os.path.join(self._dir.name, name)), name)
        self.assertFalse(os.path.exists(os.path.join(self._dir.name, "card.svg")))

    def test_the_dialog_remembers_the_options_for_the_next_export(self):
        self.open_svg("chinesePaintings.svg")
        first = os.path.join(self._dir.name, "first.svg")
        self.open_options(first)
        self.app.click("option_metadata", settle=False)
        self.app.click("ok", settle=False)
        self.app.wait_until(lambda: self.hint_keys().startswith("Exported first.svg"), "the first export", timeout=30)
        self.open_options(os.path.join(self._dir.name, "second.svg"))
        self.assertFalse(self.app.prop("option_metadata", "checked"), "the choice made last time")
        self.app.key_raw("escape")
        self.app.wait_until(lambda: window_title() != OPTIONS_TITLE, "the options dialog to close")


class ExportPdf(FormatsCase):
    def test_the_export_ring_writes_a_pdf_with_the_options_chosen(self):
        self.open_svg("inkscapeLayers.svg")
        out = os.path.join(self._dir.name, "out.pdf")
        self.document_ring("e", "p")
        self.type_path(out)
        self.app.wait_until(lambda: self.present("option_pageColor") and window_title() == OPTIONS_TITLE, "the options dialog")
        self.app.wait_idle()
        time.sleep(0.5)
        self.app.click("option_metadata", settle=False)         # on by default: off
        self.app.click("ok", settle=False)
        self.app.wait_until(lambda: self.hint_keys().startswith("Exported out.pdf"), "the export to finish", timeout=30)
        with open(out, "rb") as f:
            data = f.read()
        self.assertTrue(data.startswith(b"%PDF-1.4"))
        self.assertTrue(data.endswith(b"%%EOF\n"))
        self.assertNotIn(b"/Info", data, "metadata was turned off")
        self.assertEqual("inkscapeLayers", self.doc_name(), "an export does not rename the document")


class OptionsDialog(FormatsCase):
    def test_the_dialog_has_a_row_per_option_inside_its_window_and_cancel_writes_nothing(self):
        self.new_a4()
        out = os.path.join(self._dir.name, "never.svg")
        self.open_options(out)
        for key in ("frame", "artboard", "fileName", "structure", "effects", "metadata", "includeLocation", "precision"):
            self.assertTrue(self.present("option_" + key), key)
        self.assertEqual("SVG options", self.app.prop("dialogTitle", "text"))
        self.assertEqual("never.svg", self.app.prop("target", "text"))
        self.assertTrue(self.app.prop("option_metadata", "checked"))
        self.assertFalse(self.app.prop("option_includeLocation", "checked"), "the location is off by default")
        self.assertEqual("0", self.app.text_of("option_frame"), "the current frame's number, not -1")
        self.assertGreaterEqual(self.app.find("option_structure").w, 150, "wide enough for its labels")
        precision = self.app.find("option_precision")
        ok = self.app.find("ok")
        self.assertGreater(ok.y, precision.y, "the buttons come after the rows")
        self.app.click("cancel", settle=False)
        self.app.wait_until(lambda: window_title() != OPTIONS_TITLE, "the options dialog to close")
        self.app.wait_idle()
        self.assertFalse(os.path.exists(out), "Cancel exports nothing")

    def test_a_number_that_does_not_read_keeps_the_dialog_open(self):
        self.new_a4()
        self.open_options(os.path.join(self._dir.name, "bad.svg"))
        self.app.click("option_frame", settle=False)
        self.app.key_raw("ctrl+a")
        self.app.type_raw("soon")
        self.app.click("ok", settle=False)
        time.sleep(0.5)
        self.assertEqual(OPTIONS_TITLE, window_title(), "still open")
        self.assertEqual("bad.svg - Frame: needs a whole number", self.app.prop("target", "text"))
        self.app.key_raw("escape")
        self.app.wait_until(lambda: window_title() != OPTIONS_TITLE, "the options dialog to close")


if __name__ == "__main__":
    sys.exit(newui_guitest.main())
