r"""GUI check of the middle of the top bar (docs/shell-plan.md S8 stage 1) with the real mouse and keyboard: the mode button's drop-down
chooses Path and search or the recent documents, with the current one ticked; typing into the search field opens the command palette with
what was typed, and choosing a shape there selects it; a link of the path goes up out of a group.

    python tests\gui\test_curvy_topbarmiddle.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_keyboard import KeyboardCase


class TopBarMiddle(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()

    def menu_lines(self):
        entries = self.open_top_menu("middleButton")
        lines = {self.menu_label(e): e.checked for e in entries if not e.separator}
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.app._popup_entries() is None, "the menu to close")
        self.app.wait_idle()
        return lines

    def path_shown(self):
        return self.app.find("pathAndSearch").visible             # a hidden view keeps its width

    def show_path(self):
        self.choose_from("middleButton", "Path and search")
        self.app.wait_until(self.path_shown, "Path and search to show")

    def test_the_drop_down_chooses_the_middle_and_ticks_it(self):
        self.assertEqual({"Path and search": False, "Recent documents": True}, self.menu_lines())
        self.assertFalse(self.path_shown())
        self.assertTrue(self.app.find("recentDocuments").visible)
        self.show_path()
        self.assertEqual({"Path and search": True, "Recent documents": False}, self.menu_lines())
        self.choose_from("middleButton", "Recent documents")
        self.app.wait_until(lambda: not self.path_shown(), "Path and search to hide")

    def test_typing_a_shapes_name_opens_the_palette_and_choosing_it_selects_it(self):
        self.run_line("sky = doc.add_layer('Sky')")
        self.run_line("sun = sky.add_ellipse(150, 150, 40, 40, fill=(1, 0.8, 0, 1))")
        self.run_line("selection.set(sun); doc.rename_node(selection.shape, 'Sun'); selection.clear()")   # the Outline names a shape by its shape node
        self.show_path()
        self.app.click("pathSearch")
        self.app.type("sun")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette to open")
        self.app.wait_until(lambda: self.app.prop("paletteSearch", "text") == "sun", "the palette to hold what was typed")
        self.app.wait_until(lambda: "Enter selects Sun" in self.app.prop("paletteHint", "text"), "the hint to name the shape")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.assertEqual("Sun", self.read("selection.primary.name()"))   # a shape's node: name is a method (a layer's or group's is a property)
        self.assertEqual("", self.app.prop("pathSearch", "text"))

    def test_a_link_of_the_path_goes_up_out_of_the_group(self):
        self.run_line("sky = doc.add_layer('Sky')")
        self.run_line("g = sky.add_group('Clouds'); puff = g.add_ellipse(150, 150, 40, 40, fill=(1, 1, 1, 1))")
        self.run_line("selection.reveal(puff)")
        self.show_path()
        self.app.wait_until(lambda: self.app.prop("pathCrumb", "text") == "Clouds", "the path to end at the group")
        self.app.click("pathCrumbsLink0")
        self.app.wait_until(lambda: self.read("selection.isolation") == "None", "the isolation to end")
        self.assertEqual("Clouds", self.read("selection.primary.name"))


if __name__ == "__main__":
    newui_guitest.main()
