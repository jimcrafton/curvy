r"""GUI check of the export check (docs/gradients-plan.md, PN-17): a conic gradient goes to SVG as a picture, which is asked about first.

    python tests\gui\test_curvy_exportcheck.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from test_curvy_formats import FormatsCase, OPTIONS_TITLE, window_title
import newui_guitest


class ExportCheck(FormatsCase):
    def launch(self):
        with open(self.settings_file, "w", encoding="utf-8") as f:
            f.write(self.SCRIPT_PANELS_SETTINGS)
        return super().launch()

    def setUp(self):
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.click("pyConsoleInput")
        self.app.type("s = doc.add_layer('A').add_rect(100, 100, 200, 200, name='Halo'); "
                      "doc.fill_of(s).gradient = curvy.Gradient('conic', [(0, (1, 0, 0, 1)), (1, (0, 0, 1, 1))]); doc.selection.clear()")
        self.app.key("enter")
        self.wait_script_done()

    def open_check(self, path):
        self.open_options(path)
        self.app.click("ok", settle=False)
        self.app.wait_until(lambda: self.present("checkExport") and window_title() == OPTIONS_TITLE, "the export check", timeout=30)
        self.app.wait_idle()
        time.sleep(0.5)

    def test_it_names_the_object_and_export_writes_the_file(self):
        out = os.path.join(self._dir.name, "sky.svg")
        self.open_check(out)
        self.assertEqual("1 object will be a picture in sky.svg", self.app.prop("checkTitle", "text"))
        self.assertFalse(os.path.exists(out), "nothing is written before the answer")
        self.assertGreater(self.app.find("checkList").h, 60, "room for a few rows")
        self.app.click("checkResolution", settle=False)
        self.app.key_raw("ctrl+a")
        self.app.type_raw("72")
        self.app.key_raw("enter")
        self.app.wait_until(lambda: self.hint_keys().startswith("Exported sky.svg"), "the export to finish", timeout=30)
        with open(out, encoding="utf-8") as f:
            self.assertIn("<pattern", f.read())

    def test_escape_writes_nothing_and_show_selects_the_object(self):
        out = os.path.join(self._dir.name, "never.svg")
        self.open_check(out)
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.hint_keys() == "Export cancelled", "the export to stop")
        self.open_check(out)
        self.app.click("checkShow", settle=False)
        self.app.wait_until(lambda: self.hint_keys() == "Export cancelled: Halo is selected", "the object to be shown")
        self.assertFalse(os.path.exists(out))


if __name__ == "__main__":
    sys.exit(newui_guitest.main())
