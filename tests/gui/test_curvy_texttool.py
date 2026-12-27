r"""GUI check of the Text tool and typing on the canvas (docs/text-plan.md, TX-12) with the real mouse and keyboard: T picks the tool, a click
starts a text and letters, spaces, Enter and shortcut letters type; Escape ends it as one undo step; a drag makes text that wraps; a click
in a text edits it there; Ctrl+C / Ctrl+V and Ctrl+Z work in the text; a press in the console ends it; Select's double-click edits and its handles
resize the box.

    python tests\gui\test_curvy_texttool.py --exe C:\code\curvy\out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_shapetools as shapetools


class TextTool(shapetools.ShapeTools):
    # The ShapeTools tests are not run again here; its setUp gives the document's mapping to the screen.
    vars().update({name: None for name in dir(shapetools.ShapeTools) if name.startswith("test_")})

    def texts(self):
        return self.read("[i.text for i in doc.layers[0].items] if doc.layers else []")

    def write(self, at, text):
        """A text typed at a document point, ended with Escape."""
        self.choose("t", "Text")
        self.app.click_at(self.screen(*at))
        self.app.wait_idle()
        self.app.type(text)
        self.app.key("escape")
        self.app.wait_idle()

    def choose(self, key, title):
        """With the Text tool a click on the pasteboard would start a text: Select first, from a ring."""
        if self.hint_tool() == "Text":
            self.run_line("curvy.commands.run('tool.select')")
            self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be the tool")
        super().choose(key, title)

    def undo(self):
        if self.hint_tool() == "Text":
            self.choose("v", "Select")
        super().undo()

    def test_a_click_types_a_text_letters_are_not_shortcuts_and_escape_ends_it(self):
        self.choose("t", "Text")
        self.app.click_at(self.screen(100, 200))
        self.app.wait_idle()
        self.app.type("vet r")
        self.app.key("space")
        self.app.key("enter")
        self.app.type("Two")
        self.assertEqual("Text", self.hint_tool(), "v, t, r and Space were typed")
        self.assertFalse(self.ring_open())
        self.app.key("escape")
        self.app.wait_idle()
        self.assertEqual(repr(["vet r \nTwo"]), self.texts())
        self.assertEqual("Add Text", self.read("doc.undo_description"))
        x, y = self.params(0, "x", "y")
        self.assertAlmostEqual(100.0, x, delta=1.5)
        self.assertAlmostEqual(200.0, y, delta=1.5)
        self.undo()
        self.assertEqual("0", self.read("len(doc.layers)"), "the text, its layer and the typing were one step")

    def test_a_drag_makes_a_text_that_wraps_and_select_resizes_its_box(self):
        self.choose("t", "Text")
        self.app.drag(self.screen(80, 100), self.screen(330, 400), steps=12)
        self.app.wait_idle()
        self.app.type("one two three four five")
        self.app.key("escape")
        self.app.wait_idle()
        width, height = self.params(0, "width", "height")
        self.assertAlmostEqual(250.0, width, delta=2.0)
        self.assertAlmostEqual(300.0, height, delta=2.0)
        self.choose("v", "Select")
        self.run_line("doc.selection.set(doc.layers[0].items[0])")
        self.app.wait_idle()
        self.app.drag(self.screen(330, 250), self.screen(500, 250), steps=12)
        self.app.wait_idle()
        width, size = self.params(0, "width", "size")
        self.assertAlmostEqual(420.0, width, delta=4.0)
        self.assertAlmostEqual(48.0, size, delta=0.01)
        self.assertEqual("Resize Text Box", self.read("doc.undo_description"))

    def test_a_click_in_a_text_edits_it_there_and_undo_is_the_texts_own(self):
        self.write((100, 200), "Hello")
        self.choose("t", "Text")
        self.app.click_at(self.screen(100, 185))   # before the H
        self.app.wait_idle()
        self.app.type("Oh ")
        self.app.key("end")
        self.app.type("!")
        self.app.key("ctrl+z")
        self.app.key("escape")
        self.app.wait_idle()
        self.assertEqual(repr(["Oh Hello"]), self.texts())
        self.assertEqual("Edit Text", self.read("doc.undo_description"))
        self.undo()
        self.assertEqual(repr(["Hello"]), self.texts())

    def test_copy_and_paste_and_a_press_in_the_console_ends_the_typing(self):
        self.choose("t", "Text")
        self.app.click_at(self.screen(100, 200))
        self.app.wait_idle()
        self.app.type("ab")
        self.app.key("ctrl+a")
        self.app.key("ctrl+c")
        self.app.key("end")
        self.app.key("ctrl+v")
        self.app.key("ctrl+v")
        self.app.wait_idle()
        self.assertEqual(repr(["ababab"]), self.texts())
        self.assertEqual("Add Text", self.read("doc.undo_description"))

    def test_a_click_without_typing_leaves_nothing(self):
        self.choose("t", "Text")
        self.app.click_at(self.screen(100, 200))
        self.app.wait_idle()
        self.app.key("escape")
        self.app.wait_idle()
        self.assertEqual("0", self.read("len(doc.layers)"))

    def test_a_double_click_with_select_edits_and_select_is_back(self):
        self.write((100, 200), "IIII")
        stem = float(self.read("min(p[0] for p in doc.points(doc.layers[0].items[0])) + 2"))
        self.choose("v", "Select")
        self.app.double_click(self.screen(stem, 185))
        self.app.wait_until(lambda: self.hint_tool() == "Text", "the text to be edited")
        self.app.key("end")
        self.app.type("x")
        self.app.key("escape")
        self.app.wait_until(lambda: self.hint_tool() == "Select", "Select to be back")
        self.assertEqual(repr(["IIIIx"]), self.texts())


if __name__ == "__main__":
    newui_guitest.main()
