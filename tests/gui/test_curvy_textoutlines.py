r"""GUI check of text to outlines and text from a file (docs/text-plan.md, TX-16) with the real mouse and keyboard: Space, O over a text and the
Node panel's button make it a path, undo brings the text back; a text read from an SVG file is edited with the Text tool.

    python tests\gui\test_curvy_textoutlines.py --exe C:\code\curvy\out\build\x64-release\curvy.exe
"""
import os
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_texttool as texttool


class TextOutlines(texttool.TextTool):
    vars().update({name: None for name in dir(texttool.TextTool) if name.startswith("test_")})

    def a_text(self):
        self.run_line("doc.add_layer('L').add_text('HHHH', 150, 400, size=80)")
        self.run_line("curvy.commands.run('panels.outline')")   # else the Node panel pushes the console out of the window
        self.choose("v", "Select")
        self.run_line("doc.selection.set(doc.layers[0].items[0])")
        self.app.wait_idle()

    def kind(self):
        return self.read("doc.shape_node(doc.layers[0].items[0]).type_name()")

    def test_the_text_ring_makes_outlines_and_undo_brings_the_text_back(self):
        self.a_text()
        self.assertEqual("curvyText", self.kind())
        self.focus_pasteboard()   # the console took the keyboard
        self.app.wait_idle()
        self.app.bring_to_front()
        self.app._move_to(self.screen(157, 370))
        time.sleep(0.4)
        self.app.key("space")
        self.app.wait_until(self.ring_open, "the text ring")
        self.app.key("o")
        self.app.wait_idle()
        self.assertEqual("geometry", self.kind())
        self.assertEqual("Convert to Outlines", self.read("doc.undo_description"))
        self.undo()
        self.assertEqual("curvyText", self.kind())

    def test_the_node_panels_button_makes_outlines(self):
        self.a_text()
        self.run_line("curvy.commands.run('panels.node')")
        self.app.wait_until(lambda: self.app.find("textOutlines") is not None, "the text section to show")
        self.app.wait_idle()
        self.app.click("textOutlines")   # the console is out of the window here
        self.app.wait_until(lambda: self.hint_keys() == "Converted to outlines", "the hint to say that the text was converted")

    def test_a_text_from_an_svg_file_is_edited(self):
        page = (float(self.read("doc.page_width")), float(self.read("doc.page_height")))   # screen() is measured on this page
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "words.svg").replace("\\", "/")
            with open(path, "w", encoding="utf-8") as file:
                file.write('<svg xmlns="http://www.w3.org/2000/svg" width="%gpt" height="%gpt" viewBox="0 0 %g %g">'
                           '<text x="150" y="400" font-family="Arial" font-size="80">HHHH</text></svg>' % (page + page))
            self.run_line("doc.import_file('%s', discard_changes=True)" % path)
            self.app.wait_idle()
        self.assertEqual("curvyText", self.kind())
        self.choose("t", "Text")
        self.app.click_at(self.screen(157, 370))
        self.app.wait_idle()
        self.app.key("end")
        self.app.type("!")
        self.app.key("escape")
        self.app.wait_idle()
        self.assertEqual("HHHH!", self.read("doc.layers[0].items[0].text"))


if __name__ == "__main__":
    newui_guitest.main()
