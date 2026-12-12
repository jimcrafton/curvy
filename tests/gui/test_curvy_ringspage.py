r"""GUI check of the Rings page of the Settings dialog (docs/ring-menu-designer-plan.md stage 4), with real mouse and keyboard.

    python tests\gui\test_curvy_ringspage.py --exe out\build\x64-release\curvy.exe

The test starts with a ring file of the user's own that makes the no-document context open the View ring instead of the New ring, so what
the page does can be seen on the canvas: Space with no document says "Ring: View" while the change is there and "Ring: New" once it is gone.
It exports the change through the page and the native save dialog, resets it and cancels (the change stays), resets it and presses OK (the
change goes, and so does the user's ring file), then imports the exported file and presses OK (the change is back).
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase

USER_RINGS = '{ version: 1, contexts: { noDocument: "ring.view" } }\n'


class RingsPageGui(CurvyCase):
    def setUp(self):
        self.make_settings_file()
        with open(os.path.join(os.path.dirname(self.settings_file), "rings.json5"), "w", encoding="utf-8") as f:
            f.write(USER_RINGS)
        super().setUp()

    def present(self, name):
        try:
            return self.app.find(name).w > 0
        except newui_guitest.GuiTestError:
            return False

    def settings_dir(self):
        return os.path.dirname(self.settings_file)

    def ring_title(self):
        """Space over the empty canvas: the title of the ring it opens; Esc closes it again."""
        self.focus_canvas()
        self.tap_space()
        self.app.wait_until(self.ring_open, "a ring to open")
        title = self.hint_keys()
        self.app.key("escape")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        return title

    def open_rings_page(self):
        self.focus_canvas()
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette to open")
        self.app.wait_idle()
        self.app.type("settings")
        self.app.wait_until(lambda: "Settings..." in self.app.prop("paletteHint", "text"), "the hint to name Settings...")
        self.app.key("enter")
        self.app.wait_until(lambda: self.present("settingsOk"), "the Settings dialog to open")
        self.app.click("navRings")
        self.app.wait_until(lambda: self.present("ringsChanges"), "the Rings page")
        self.app.wait_idle()

    def close_with(self, button):
        self.app.click(button)
        self.app.wait_until(lambda: not self.present("settingsOk"), "the dialog to close")
        self.app.wait_idle()

    def summary(self):
        return self.app.prop("ringsSummary", "text")

    def file_note(self):
        return self.app.prop("ringsFileNote", "text")

    def choose_file(self, path):
        self.app.wait_for_dialog()
        time.sleep(1.0)                                                # typing at once loses the first characters of the path
        self.app.type_raw(path)
        self.app.key_raw("enter")

    def test_the_page_exports_resets_and_imports_the_users_ring_changes(self):
        self.assertEqual("Ring: View", self.ring_title(), "the user's ring file makes the no-document context open the View ring")

        self.open_rings_page()
        self.assertEqual("0 rings changed, 0 rings of your own, 1 context opening another ring.", self.summary())
        exported = os.path.join(self.settings_dir(), "exported.json5")
        self.app.click("ringsExport", settle=False)                   # the save dialog's own loop cannot answer idle
        self.choose_file(exported)
        self.app.wait_until(lambda: self.file_note().startswith("Exported 1 change"), "the export to be reported")
        self.assertTrue(os.path.exists(exported), "Export writes the file chosen")
        with open(exported, encoding="utf-8") as f:
            self.assertIn("ring.view", f.read())

        self.app.click("ringsResetAll")
        self.app.wait_until(lambda: self.summary() == "The rings are as shipped.", "Reset all rings to empty the list")
        self.close_with("settingsCancel")
        self.assertEqual("Ring: View", self.ring_title(), "Cancel puts the change back")

        self.open_rings_page()
        self.app.click("ringsResetAll")
        self.app.wait_until(lambda: self.summary() == "The rings are as shipped.", "Reset all rings to empty the list")
        self.close_with("settingsOk")
        self.assertEqual("Ring: New", self.ring_title(), "OK keeps the reset")
        self.assertFalse(os.path.exists(os.path.join(self.settings_dir(), "rings.json5")), "with no changes left the user's ring file goes")

        self.open_rings_page()
        self.app.click("ringsImport", settle=False)
        self.choose_file(exported)
        self.app.wait_until(lambda: self.file_note() == "Imported 1 change", "the import to be reported")
        self.close_with("settingsOk")
        self.assertEqual("Ring: View", self.ring_title(), "the imported change is in use")
        with open(os.path.join(self.settings_dir(), "rings.json5"), encoding="utf-8") as f:
            self.assertIn("ring.view", f.read(), "and saved as the user's ring file")


if __name__ == "__main__":
    newui_guitest.main()
