r"""GUI check of the script editor's saved settings (PY-03), with the real mouse and keyboard: the editor's text and background colours from
Settings > Script editor, and the open file coming back after a restart.

    python D:\code\curvy\tests\gui\test_curvy_scripteditorsettings.py --exe D:\code\curvy\out\build\x64-release\curvy.exe
"""
import os
import sys
import time

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
from curvyCase import CurvyCase

BACKGROUND = (32, 96, 64)


class ScriptEditorSettings(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()
        self.open_editor()

    def open_editor(self):
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_until(lambda: self.app.find("pyEditorText").w > 0, "the script editor")
        self.app.wait_idle()

    def present(self, name):
        try:
            return self.app.find(name).w > 0
        except newui_guitest.GuiTestError:
            return False

    def open_script_editor_page(self):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + 40))
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette")
        self.app.wait_idle()
        self.app.type("settings")
        self.app.wait_until(lambda: "Settings" in self.app.prop("paletteHint", "text"), "the palette to name Settings")
        self.app.key("enter")
        self.app.wait_until(lambda: self.present("settingsOk"), "the Settings dialog")
        self.app.click("navScriptEditor")
        self.app.wait_idle()

    def type_colour(self, field, text):
        self.app.reveal(field, "pageScriptEditor")
        self.app.click(field)
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def close_settings(self, button):
        self.app.click(button)
        self.app.wait_until(lambda: not self.present("settingsOk"), "the dialog to close")
        self.app.wait_idle()

    def editor_background(self):
        """A pixel low in the editor's text area, where there is no text."""
        editor = self.app.find("pyEditorText")
        parent = self.app.find("pyeditor")
        return tuple(self.app.screenshot().pixel(editor.x + editor.w // 2, min(editor.y + 80, parent.y + parent.h - 60)))[:3]

    def assert_colour(self, expected, actual):
        for want, got in zip(expected, actual):
            self.assertAlmostEqual(want, got, delta=8, msg="%r, wanted %r" % (actual, expected))

    def test_the_background_colour_shows_in_the_editor_and_is_saved(self):
        self.open_script_editor_page()
        self.type_colour("syntaxHex_background", "#206040")
        self.close_settings("settingsOk")
        self.assert_colour(BACKGROUND, self.editor_background())
        with open(self.settings_file) as f:
            saved = f.read().lower()
        self.assertIn("206040", saved.replace("0x", ""))

    def test_the_identifier_colour_shows_in_the_editor(self):
        self.app.click("pyEditorText")
        self.app.type("MMMMMMMMMMMM")
        self.open_script_editor_page()
        self.type_colour("syntaxHex_identifier", "#ff00ff")           # names have their own colour; "Text" only covers what has none
        self.close_settings("settingsOk")
        editor, shot = self.app.find("pyEditorText"), self.app.screenshot()
        left, top = int(editor.x), int(editor.y)
        pixels = [tuple(shot.pixel(x, y))[:3] for x in range(left + 2, left + 120) for y in range(top + 2, top + 20)]
        self.assertTrue(any(r > 180 and b > 180 and g < 90 for r, g, b in pixels), "no magenta in the first line")

    def test_cancel_puts_the_colours_back(self):
        before = self.editor_background()
        self.open_script_editor_page()
        self.type_colour("syntaxHex_background", "#206040")
        self.close_settings("settingsCancel")
        self.assertEqual(before, self.editor_background())

    def test_the_open_file_comes_back_after_a_restart_with_what_is_on_disk(self):
        path = os.path.join(self._settings_dir.name, "kept.py")
        with open(path, "w") as f:
            f.write("print('first')\n")
        self.app.click("pyEditorOpen", settle=False)
        self.app.wait_for_dialog()
        time.sleep(1.0)                                            # typing at once loses the first characters of the path
        self.app.type_raw(path)
        self.app.key_raw("enter")
        self.app.wait_until(lambda: "first" in self.app.text_of("pyEditorText"), "the file to open")
        self.app.wait_idle()
        self.app.close()
        with open(path, "w") as f:
            f.write("print('second')\n")
        self.app = self.launch()
        self.addCleanup(self.app.close)
        self.open_editor()
        self.assertIn("second", self.app.text_of("pyEditorText"))


if __name__ == "__main__":
    newui_guitest.main()
