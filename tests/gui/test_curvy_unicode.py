r"""GUI checks of typing any character (docs/unicode-text-plan.md TX-05), with real key events (SendInput, KEYEVENTF_UNICODE): a name typed
into the New document dialog, a layer renamed in the Outline, undo right after, and the text editor's keys over whole characters.

    python tests\gui\test_curvy_unicode.py --exe out\build\x64-release\curvy.exe

Names are read back through the console as ascii() text, so a wrong character shows as its code.
"""
import ast
import ctypes
import ctypes.wintypes
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase
from test_curvy_keyboard import KeyboardCase

E_ACUTE, OMEGA, ZHE, ZHONG, GRIN = "\u00e9", "\u03a9", "\u0416", "\u4e2d", "\U0001F600"
ACCENTED = "e\u0301"
EVERY = E_ACUTE + OMEGA + ZHE + ZHONG + GRIN + ACCENTED
ROW = 22


class UnicodeCase(KeyboardCase):
    def read_text(self, expression):
        return ast.literal_eval(self.read("ascii(" + expression + ")"))


class Names(UnicodeCase):
    def setUp(self):
        self.make_settings_file("{ " + CurvyCase.TALL_WINDOW + "panels: { outline: {}, pyconsole: {}, pyeditor: { hidden: true }, document: { hidden: true }, "
                                "node: { hidden: true }, transform: { hidden: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                                "assets: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, preview: { hidden: true }, xsheet: { hidden: true } } }")
        CurvyCase.setUp(self)

    def show_console(self):
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()

    def test_a_name_typed_in_the_new_document_dialog_is_kept(self):
        self.focus_canvas()
        self.tap_space()
        canvas = self.app.find("canvas")
        self.app.click_at(canvas.center, to_front=False, settle=False)     # the ring opened at the pointer: its hub is under it
        self.app.wait_until(lambda: self.present("newDocumentName"), "the New document dialog")
        self.app.wait_idle()
        self.app.click("newDocumentName")
        self.app.key("ctrl+a")
        self.app.type(EVERY)
        self.assertEqual(EVERY, self.app.text_of("newDocumentName"))
        self.app.click("createButton")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "the document to open")
        self.show_console()
        self.assertEqual(EVERY, self.read_text("doc.name"))

    def test_a_layer_renamed_in_the_outline_and_undo_right_after(self):
        self.open_document()
        self.run_line("top = doc.add_layer('Top')")
        self.app.wait_until(lambda: self.app.find("outlineTree").h > ROW * 2, "the Outline's tree")
        self.app.wait_idle()
        tree = self.app.find("outlineTree")
        self.app.double_click((tree.x + 40, tree.y + ROW // 2))
        self.app.wait_until(lambda: self.app.find("outlineRenameField").visible, "the rename field")
        self.app.key("ctrl+a")
        self.app.type(EVERY)
        self.assertEqual(EVERY, self.app.text_of("outlineRenameField"))
        self.app.key("shift+left")                                         # the accented letter, whole
        self.app.type(ZHE)
        self.app.key("backspace")
        self.app.key("backspace")                                          # the emoji, whole
        self.app.type(GRIN + ACCENTED)
        self.app.key("enter")
        self.assertEqual(EVERY, self.read_text("top.label"))
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("Top", self.read_text("top.label"))

    def test_two_layers_named_without_a_latin_letter(self):
        self.open_document()
        self.run_line("a = doc.add_layer('A'); b = doc.add_layer('B')")
        self.app.wait_until(lambda: self.app.find("outlineTree").h > ROW * 3, "the Outline's tree")
        self.app.wait_idle()
        tree = self.app.find("outlineTree")
        for row, name in ((0, ZHE + OMEGA), (1, ZHONG)):
            self.app.double_click((tree.x + 40, tree.y + row * ROW + ROW // 2))
            self.app.wait_until(lambda: self.app.find("outlineRenameField").visible, "the rename field")
            self.app.key("ctrl+a")
            self.app.type(name)
            self.app.key("enter")
        self.assertEqual([ZHE + OMEGA, ZHONG], [self.read_text("b.label"), self.read_text("a.label")])
        self.assertEqual("True", self.read("a.name != b.name and a.name.isidentifier() and b.name.isidentifier()"))

    def row_picture(self, name):
        """The pixels of the first Outline row's name with the layer called `name`."""
        self.run_line("a.label = " + ascii(name))
        self.focus_pasteboard()
        self.app.wait_idle()
        tree = self.app.find("outlineTree")
        shot = self.app.screenshot()
        return [shot.pixel(x, y) for y in range(int(tree.y) + 3, int(tree.y) + ROW - 3) for x in range(int(tree.x) + 20, int(tree.x) + 90)]

    def test_characters_the_ui_font_lacks_are_drawn_and_not_as_boxes(self):
        self.open_document()
        self.run_line("a = doc.add_layer('A')")
        self.app.wait_until(lambda: self.app.find("outlineTree").h > ROW * 2, "the Outline's tree")
        self.app.wait_idle()
        # Boxes for characters no font has all look the same.
        for first, second in (("\u65e5\u672c", "\u4e2d\u6587"), ("\u3072\u3089", "\u30ab\u30bf"), ("\ud55c", "\uae00")):
            picture = self.row_picture(first)
            self.assertEqual(picture, self.row_picture(first), "the same name is drawn the same")
            self.assertNotEqual(picture, self.row_picture(second), ascii(first) + " and " + ascii(second) + " look the same")

    def test_every_window_of_the_app_is_a_unicode_window(self):
        self.open_document()
        user = ctypes.windll.user32
        user.IsWindowUnicode.argtypes = [ctypes.wintypes.HWND]
        user.GetClassNameW.argtypes = [ctypes.wintypes.HWND, ctypes.wintypes.LPWSTR, ctypes.c_int]
        user.GetWindowThreadProcessId.argtypes = [ctypes.wintypes.HWND, ctypes.POINTER(ctypes.wintypes.DWORD)]
        user.GetAncestor.argtypes = [ctypes.wintypes.HWND, ctypes.c_uint]
        user.GetAncestor.restype = ctypes.wintypes.HWND
        user.FindWindowW.restype = ctypes.wintypes.HWND
        found = {}
        visitor = ctypes.WINFUNCTYPE(ctypes.wintypes.BOOL, ctypes.wintypes.HWND, ctypes.wintypes.LPARAM)

        def visit(window, _):
            name = ctypes.create_unicode_buffer(256)
            user.GetClassNameW(window, name, 256)
            if name.value.startswith(("Frame", "View", "PopupFrame", "ToolFrame", "Dialog", "Application-dummy-")):
                found[name.value] = bool(user.IsWindowUnicode(window))
            return True

        callback = visitor(visit)
        owner = ctypes.wintypes.DWORD()
        front = user.GetForegroundWindow()
        thread = user.GetWindowThreadProcessId(front, ctypes.byref(owner))
        user.EnumThreadWindows(thread, callback, 0)
        user.EnumChildWindows(front, callback, 0)
        self.assertIn("Frame", found)
        self.assertTrue(any(name.startswith("View") for name in found), found)
        self.assertEqual([], [name for name, is_unicode in found.items() if not is_unicode])


class Editor(UnicodeCase):
    def setUp(self):
        super().setUp()
        self.open_document()
        self.app.click("pyEditorText")
        self.app.key("ctrl+a")
        self.app.key("delete")

    def text(self):
        return self.app.text_of("pyEditorText")

    def test_ctrl_z_undoes_right_after_a_non_english_character(self):
        self.app.type("a = 1")
        self.app.key("home")                                               # ends the typing run
        self.app.key("end")
        self.app.type(OMEGA + ZHE)
        self.assertEqual("a = 1" + OMEGA + ZHE, self.text())
        self.app.key("ctrl+z")
        self.assertEqual("a = 1", self.text())
        self.app.key("ctrl+y")
        self.assertEqual("a = 1" + OMEGA + ZHE, self.text())
        self.app.type(GRIN)
        self.app.key("ctrl+z")
        self.assertEqual("a = 1" + OMEGA + ZHE, self.text())

    def test_the_keys_never_split_a_character(self):
        self.app.type(GRIN + ACCENTED + ZHONG)
        self.app.key("left")
        self.app.key("backspace")
        self.assertEqual(GRIN + "e" + ZHONG, self.text(), "Backspace takes the accent first")
        self.app.key("ctrl+z")
        self.app.key("home")
        self.app.key("right")
        self.app.key("delete")
        self.assertEqual(GRIN + ZHONG, self.text(), "Delete takes the letter with its accent")
        self.app.key("backspace")
        self.assertEqual(ZHONG, self.text())

    def test_the_editor_clipboard_shortcuts_still_go_by_key(self):
        self.app.type(ZHE + GRIN)
        self.app.key("ctrl+a")
        self.app.key("ctrl+x")
        self.assertEqual("", self.text())
        self.app.key("ctrl+v")
        self.app.key("ctrl+v")
        self.assertEqual((ZHE + GRIN) * 2, self.text())


if __name__ == "__main__":
    newui_guitest.main()
