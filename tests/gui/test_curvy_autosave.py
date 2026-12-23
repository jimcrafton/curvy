r"""GUI check of crash recovery (tracker DG-19) with the real keyboard: an autosave left in the autosave folder beside the settings file (as a
crash leaves it) is offered once at start; Yes opens it as its own file, unsaved, titled "recovered", and Save writes the file and deletes
the autosave; No deletes it. The autosave timer itself (minutes) is covered by the unit tests (tests/test_autosave.cpp).

    python tests\gui\test_curvy_autosave.py --exe out\build\x64-release\curvy.exe
"""
import ctypes
import os
import shutil
import sys
from ctypes import wintypes

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase

QUESTION = "Recover autosaved documents"
AUTOSAVE = "poster-0badf00d.curvy"


def foreground_title():
    window = ctypes.windll.user32.GetForegroundWindow()
    buffer = ctypes.create_unicode_buffer(256)
    ctypes.windll.user32.GetWindowTextW(window, buffer, 256)
    return buffer.value


class Recovery(CurvyCase):
    def setUp(self):
        self.make_settings_file()
        folder = os.path.dirname(self.settings_file)
        self.autosaves = os.path.join(folder, "autosave")
        self.poster = os.path.join(folder, "poster.curvy")
        os.makedirs(self.autosaves)
        shutil.copyfile(os.path.join(curvyPaths.SAMPLES_DIR, "layersAndGroups.curvy"), os.path.join(self.autosaves, AUTOSAVE))
        with open(os.path.join(self.autosaves, AUTOSAVE + ".source"), "w", encoding="utf-8") as f:
            f.write(self.poster)
        super().setUp()

    def wait_for_hint(self, condition, what):
        try:
            self.app.wait_until(lambda: condition(self.hint_keys()), what)
        except newui_guitest.GuiTestError:
            self.fail("timed out waiting for %s; the hint bar says %r" % (what, self.hint_keys()))

    def click_question(self):
        """Raises the question over the other windows and clicks its title bar: a real click always gets the foreground."""
        user32 = ctypes.windll.user32
        question = ctypes.c_void_p(user32.FindWindowW(None, QUESTION))
        HWND_TOPMOST, SWP_NOSIZE, SWP_NOMOVE, SWP_NOACTIVATE = ctypes.c_void_p(-1), 0x1, 0x2, 0x10
        user32.SetWindowPos(question, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE)
        box = wintypes.RECT()
        user32.GetWindowRect(question, ctypes.byref(box))
        self.app.click_at((box.left + 60, box.top + 15), to_front=False, settle=False)

    def answer(self, key):
        self.app.wait_until(lambda: ctypes.windll.user32.FindWindowW(None, QUESTION) != 0, "the recovery question")
        try:
            self.app.wait_until(lambda: foreground_title() == QUESTION, "the question to be in front", timeout=1.0)
        except newui_guitest.GuiTestError:
            self.click_question()                                # Windows may refuse the foreground to an app that was just started
            self.app.wait_until(lambda: foreground_title() == QUESTION, "the question to be in front")
        self.app.key_raw(key)
        self.app.wait_until(lambda: foreground_title() != QUESTION, "the question to close")
        self.app.wait_idle()

    def test_yes_recovers_the_document_as_its_own_file_unsaved_and_save_deletes_the_autosave(self):
        self.answer("y")
        self.wait_for_hint(lambda hint: hint.startswith("Recovered poster.curvy"), "the recovery")
        self.app.wait_until(lambda: "(recovered)" in foreground_title(), "the title to say recovered")
        self.assertIn("*", foreground_title(), "unsaved")
        self.assertFalse(os.path.exists(self.poster), "recovering writes nothing")
        self.app.key("ctrl+shift+p")                                                # file.save through the command palette
        self.app.wait_until(lambda: self.app.find("paletteSearch").visible, "the command palette to open")
        self.app.wait_idle()
        self.app.type("save")
        self.app.wait_until(lambda: self.app.prop("paletteHint", "text") == "Enter runs Save, Esc closes", "the palette to offer Save")
        self.app.key("enter")
        self.wait_for_hint(lambda hint: hint == "Saved poster.curvy", "the save")
        self.assertTrue(os.path.exists(self.poster))
        self.app.wait_until(lambda: not os.path.exists(os.path.join(self.autosaves, AUTOSAVE)), "the autosave to go")
        self.assertNotIn("(recovered)", foreground_title())

    def test_no_discards_the_autosave(self):
        self.answer("n")
        self.wait_for_hint(lambda hint: hint == "Discarded the autosaved document", "the discard")
        self.assertEqual([], os.listdir(self.autosaves))
        self.assertFalse(os.path.exists(self.poster))


if __name__ == "__main__":
    newui_guitest.main()
