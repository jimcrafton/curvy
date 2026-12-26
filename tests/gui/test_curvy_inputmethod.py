r"""GUI checks of typing Chinese and Japanese with a real input method (docs/unicode-text-plan.md TX-06), with real key codes: a layer renamed
in the Outline, and the single-letter shortcuts with the input method selected.

    python tests\gui\test_curvy_inputmethod.py --exe out\build\x64-release\curvy.exe

A language that is not installed is skipped. To install one: Settings, Time & language, Language & region, Add a language (Japanese, or
Chinese (Simplified, China)); "Basic typing" is the only part needed.
"""
import ctypes
import ctypes.wintypes
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_unicode import ROW, UnicodeCase
from curvyCase import CurvyCase

JAPANESE, CHINESE = 0x0411, 0x0804
WM_INPUTLANGCHANGEREQUEST = 0x0050
VK_IME_ON = 0x16

user = ctypes.WinDLL("user32", use_last_error=True)
user.GetKeyboardLayoutList.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_void_p)]
user.GetKeyboardLayout.argtypes = [ctypes.wintypes.DWORD]
user.GetKeyboardLayout.restype = ctypes.c_void_p
user.GetForegroundWindow.restype = ctypes.wintypes.HWND
user.GetWindowThreadProcessId.argtypes = [ctypes.wintypes.HWND, ctypes.c_void_p]
user.PostMessageW.argtypes = [ctypes.wintypes.HWND, ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]


def layout_for(language):
    """The installed keyboard layout of a language, or None."""
    count = user.GetKeyboardLayoutList(0, None)
    layouts = (ctypes.c_void_p * count)()
    user.GetKeyboardLayoutList(count, layouts)
    for layout in layouts:
        if (layout or 0) & 0xFFFF == language:
            return layout
    return None


def is_east_asian(text):
    return text != "" and all("\u3040" <= c <= "\u30ff" or "\u4e00" <= c <= "\u9fff" for c in text)


class InputMethod(UnicodeCase):
    def setUp(self):
        self.make_settings_file("{ " + CurvyCase.TALL_WINDOW + "panels: { outline: {}, pyconsole: {}, pyeditor: { hidden: true }, document: { hidden: true }, "
                                "node: { hidden: true }, transform: { hidden: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                                "assets: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, preview: { hidden: true }, xsheet: { hidden: true } } }")
        CurvyCase.setUp(self)

    def current_layout(self):
        return user.GetKeyboardLayout(user.GetWindowThreadProcessId(user.GetForegroundWindow(), None))

    def select_layout(self, layout):
        self.app.bring_to_front()
        user.PostMessageW(user.GetForegroundWindow(), WM_INPUTLANGCHANGEREQUEST, None, layout)
        self.app.wait_until(lambda: self.current_layout() == layout, "the keyboard layout to change")
        self.app.wait_idle()

    def use_language(self, language, name):
        layout = layout_for(language)
        if layout is None:
            self.skipTest(name + " is not installed in Windows (see the top of this file)")
        return layout

    def open_rename_field(self):
        self.open_document()
        self.run_line("top = doc.add_layer('Top')")
        self.app.wait_until(lambda: self.app.find("outlineTree").h > ROW * 2, "the Outline's tree")
        self.app.wait_idle()
        tree = self.app.find("outlineTree")
        self.app.double_click((tree.x + 40, tree.y + ROW // 2))
        self.app.wait_until(lambda: self.app.find("outlineRenameField").visible, "the rename field")
        self.app.key("ctrl+a")

    def compose(self, layout, letters, choose):
        """Types `letters` with the layout's input method and the keys of `choose`, and answers the rename field's text."""
        before = self.current_layout()
        self.select_layout(layout)
        try:
            self.app.key(VK_IME_ON)
            for letter in letters:
                self.app.key(letter)
            for key in choose:
                self.app.key(key)
            self.app.wait_until(lambda: is_east_asian(self.app.text_of("outlineRenameField")), "the chosen text in the field")
            return self.app.text_of("outlineRenameField")
        finally:
            self.select_layout(before)

    def check_name(self, layout, letters, choose):
        self.open_rename_field()
        text = self.compose(layout, letters, choose)
        self.assertTrue(self.app.find("outlineRenameField").visible, "choosing the text does not end the rename")
        self.app.key("enter")
        self.assertEqual(text, self.read_text("top.label"))
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("Top", self.read_text("top.label"))

    def test_a_layer_named_in_japanese(self):
        self.check_name(self.use_language(JAPANESE, "Japanese"), "nihon", ["space", "enter"])

    def test_a_layer_named_in_chinese(self):
        self.check_name(self.use_language(CHINESE, "Chinese (Simplified)"), "zhongwen", ["space"])

    def test_single_letter_shortcuts_work_with_an_input_method_selected(self):
        layout = layout_for(JAPANESE) or layout_for(CHINESE)
        if layout is None:
            self.skipTest("neither Japanese nor Chinese is installed in Windows (see the top of this file)")
        self.open_document()
        self.focus_pasteboard()
        before = self.current_layout()
        self.select_layout(layout)
        try:
            self.app.key("b")
            self.app.wait_until(lambda: self.hint_tool() == "Freehand", "B to choose Freehand")
        finally:
            self.select_layout(before)


if __name__ == "__main__":
    newui_guitest.main()
