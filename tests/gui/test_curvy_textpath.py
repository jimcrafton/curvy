r"""GUI check of text on a path (docs/text-plan.md, TX-15) with the real mouse and keyboard: with the Text tool a click on a curve types along it and a
second click edits that text; the Select tool drags the amber handle along the curve; Space, P detaches the text and puts it back; the Node
panel's button does the same; a text follows its curve into a group; deleting the curve leaves point text.

    python tests\gui\test_curvy_textpath.py --exe C:\code\curvy\out\build\x64-release\curvy.exe
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_texttool as texttool

LINE = "doc.add_layer('L').add_path([(100, 400), (500, 400)])"


class TextPath(texttool.TextTool):
    vars().update({name: None for name in dir(texttool.TextTool) if name.startswith("test_")})

    def curve(self):
        self.run_line(LINE)
        self.app.wait_idle()

    def on_curve(self, words="Hello"):
        """A text typed on the line, 100 points from its start, and selected with the Select tool."""
        self.curve()
        self.write((200, 400), words)
        self.choose("v", "Select")
        self.run_line("doc.selection.set(doc.layers[0].items[1])")   # the click on the pasteboard cleared it
        self.app.wait_idle()

    def text(self, what):
        return self.read("[i for i in doc.layers[0].items if hasattr(i, 'path')][0]." + what)

    def test_a_click_on_a_curve_types_along_it_and_another_edits_it(self):
        self.curve()
        self.write((200, 400), "Hello")
        self.assertEqual("True", self.text("path.id == doc.layers[0].items[0].id"))
        self.assertAlmostEqual(25.0, float(self.text("path_offset")), delta=1.0)
        self.assertEqual("Add Text", self.read("doc.undo_description"))
        self.choose("t", "Text")
        self.app.click_at(self.screen(470, 400))
        self.app.wait_idle()
        self.app.key("end")
        self.app.type("!")
        self.app.key("escape")
        self.app.wait_idle()
        self.assertEqual(repr("Hello!"), repr(self.text("text")))
        self.assertEqual("2", self.read("len(doc.layers[0].items)"))

    def test_the_handle_slides_the_text_along_its_curve(self):
        self.on_curve()
        self.app.drag(self.screen(200, 400), self.screen(340, 440), steps=12)
        self.app.wait_idle()
        self.assertAlmostEqual(60.0, float(self.text("path_offset")), delta=1.5)
        self.assertEqual("Slide Text", self.read("doc.undo_description"))
        self.undo()
        self.assertAlmostEqual(25.0, float(self.text("path_offset")), delta=1.0)

    def test_the_text_ring_detaches_and_puts_it_back(self):
        self.on_curve("HHHH")
        self.run_line("curvy.commands.run('panels.outline')")   # else the Node panel pushes the console out of the window
        stem = self.screen(206, 385)
        for expected in ("None", "True"):
            self.focus_pasteboard()   # the console took the keyboard
            self.app.wait_idle()
            self.app.bring_to_front()
            self.app._move_to(stem)
            time.sleep(0.4)
            self.app.key("space")
            self.app.wait_until(self.ring_open, "the text ring")
            self.app.key("p")
            self.app.wait_idle()
            self.assertEqual(expected, self.text("path") if expected == "None" else self.text("path.id == doc.layers[0].items[0].id"))

    def test_the_node_panels_button_detaches(self):
        self.on_curve()
        self.run_line("curvy.commands.run('panels.node')")
        self.app.wait_until(lambda: self.app.find("textPathButton") is not None, "the text section to show")
        self.app.wait_idle()
        self.assertEqual("Detach", self.app.prop("textPathButton", "text"))
        self.app.click("textPathButton")
        self.app.wait_until(lambda: self.app.prop("textPathButton", "text") == "To path", "the button to offer the way back")
        self.assertEqual("none", self.app.prop("textPathName", "text"))   # the console is out of the window here

    def text_start(self):
        """Where the text starts on the page: detaching leaves a point text there."""
        self.run_line("t = [i for i in doc.layers[0].items if hasattr(i, 'path')][0]")
        self.run_line("t.path = None")
        x, y = float(self.read("doc.shape_node(t)['x']")), float(self.read("doc.shape_node(t)['y']"))
        self.run_line("doc.undo()")
        self.app.wait_idle()
        return x, y

    def test_the_text_follows_its_curve_after_that_is_grouped(self):
        self.on_curve()
        self.run_line("curvy.commands.run('panels.outline')")   # else the Node panel pushes the console out of the window
        self.app.click_at(self.screen(450, 400))
        self.app.wait_idle()
        self.app.key("ctrl+g")
        self.app.wait_idle()
        self.assertEqual("1", self.read("len(doc.layers[0].groups)"))
        x, y = self.text_start()
        self.assertAlmostEqual(200.0, x, delta=2.0)
        self.assertAlmostEqual(400.0, y, delta=0.5)
        self.app.drag(self.screen(450, 400), self.screen(450, 480), steps=12)
        self.app.wait_idle()
        self.assertAlmostEqual(480.0, self.text_start()[1], delta=3.0)
        self.run_line("c = doc.layers[0].groups[0].items[0]")   # there is no tool for single points yet
        self.run_line("doc.move_points(doc.shape_node(c), 0, 100, [0, 1])")
        self.app.wait_idle()
        self.assertAlmostEqual(580.0, self.text_start()[1], delta=3.0)

    def test_deleting_the_curve_leaves_point_text(self):
        self.on_curve()
        self.run_line("doc.remove_items([doc.layers[0].items[0]])")
        self.app.wait_idle()
        self.assertEqual("1", self.read("len(doc.layers[0].items)"))
        self.assertEqual("None", self.text("path"))
        x, y = self.params(0, "x", "y")
        self.assertAlmostEqual(200.0, x, delta=2.0)
        self.assertAlmostEqual(400.0, y, delta=0.5)


if __name__ == "__main__":
    newui_guitest.main()
