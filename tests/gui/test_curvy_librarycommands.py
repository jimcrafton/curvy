r"""GUI check of the input asset library's commands run from the command palette (show, back, new, duplicate, revert, update strokes) and of
the input asset a tool remembers, with the real mouse, keyboard and synthetic pen.

    python D:\code\curvy\tests\gui\test_curvy_librarycommands.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

The library graph is read from library.curvy, which sits beside the temporary settings file.
"""
import os
import re
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
import test_curvy_librarypublish as publish
import test_curvy_peninput as peninput


class LibraryCommandCase(publish.LibraryPublishCase):
    publish_with_the_button = publish.BannerPublish.publish_with_the_button

    def subnets_in_library(self):
        """The names of the library graph's subnets, as saved after each library command."""
        path = os.path.join(self._settings_dir.name, "library", "library.curvy")
        if not os.path.exists(path):
            return []
        with open(path, encoding="utf-8") as f:
            return re.findall(r'"type":\s*"subnet",\s*"name":\s*"([^"]*)"', f.read())

    def select_the_subnet(self):
        self.app.click_at(self.app.find("graphNodes").center)
        self.app.wait_idle()


class LibraryCommands(LibraryCommandCase):
    def test_show_opens_the_library_and_alt_left_goes_back(self):
        self.run_command("show the input asset library", "library graph")
        self.app.wait_until(lambda: self.app.find("libraryBanner").visible, "the library banner")
        self.app.key("alt+left")
        self.app.wait_until(lambda: not self.app.find("libraryBanner").visible, "the library to close")

    def test_new_input_asset_adds_a_subnet(self):
        self.choose(peninput.SPEED)
        self.open_library()
        before = self.subnets_in_library()
        self.run_command("new input asset", "New input asset")
        self.expect_hint("New input asset added")
        after = self.subnets_in_library()
        self.assertIn("newInput", after, after)
        self.assertNotIn("newInput", before)

    def test_duplicate_adds_a_copy_of_the_selected_asset(self):
        self.choose(peninput.SPEED)
        self.open_library()
        self.run_command("duplicate the selected input", "Duplicate")
        self.expect_hint("Duplicated")
        names = self.subnets_in_library()
        self.assertEqual(2, len([n for n in names if n.startswith("Speed to width")]), names)

    def test_revert_takes_an_unpublished_edit_back(self):
        self.choose(peninput.SPEED)
        self.open_library()
        self.select_speed_node()
        self.set_ramp(publish.FULL_WIDTH)
        self.app.wait_until(lambda: "unpublished changes" in self.unpublished(), "the banner to mark the change")
        nodes = self.app.find("graphNodes")
        self.app.click_at((nodes.center[0], nodes.center[1] + 150))   # empty graph: the closed ramp card left the keys nowhere
        self.app.key("backspace")
        self.app.wait_idle()
        self.select_the_subnet()
        print("crumb %r, hint %r" % (self.app.prop("graphCrumb", "text"), self.hint_keys()[:60]))
        self.assertTrue(self.hint_keys().startswith("Speed to width (subnet)"), "back at the top with the asset selected: " + self.hint_keys())
        self.run_command("revert the selected input", "Revert")
        self.app.wait_idle()
        self.assertTrue(self.hint_keys().startswith("Reverted to the published asset"), "the hint says: " + self.hint_keys())
        self.app.wait_until(lambda: "is published" in self.unpublished(), "the banner to say published")
        self.assertFalse(self.publish_enabled())

    def test_publishing_says_how_many_strokes_are_older(self):
        self.choose(peninput.SPEED)
        self.fast_stroke()
        self.fast_stroke()
        self.open_library()
        self.select_speed_node()
        self.set_ramp(publish.FULL_WIDTH)
        self.publish_with_the_button()
        self.assertIn("2 in the document use an older version", self.hint_keys())


class UpdateFromTheDocument(LibraryCommandCase):
    def test_update_strokes_needs_a_selected_stroke_in_the_document(self):
        self.keys_to_the_canvas()
        self.run_command("update strokes made", "Update strokes")
        self.expect_hint("Select a stroke made with an input asset first")

    def test_update_strokes_works_from_a_selected_stroke(self):
        self.choose(peninput.SPEED)
        start, shipped = self.fast_stroke()
        self.open_library()
        self.select_speed_node()
        self.set_ramp(publish.FULL_WIDTH)
        self.publish_with_the_button()
        self.back_to_document()
        self.keys_to_the_canvas()
        self.app.key("v")
        self.app.key("ctrl+a")                                     # the one stroke on the canvas
        self.run_command("update strokes made", "Update strokes")
        self.app.wait_idle()
        said, selected = self.hint_keys(), self.read("(len(selection), selection.primary and selection.primary.type_name())")
        self.assertTrue(said.startswith("1 strokes updated"), "the hint says %r; selected: %s" % (said, selected))
        self.assertGreater(self.thickness(start)[1], shipped * 1.5)


class RememberedChoice(LibraryCommandCase):
    def asset_index(self):
        return int(self.app.prop("option_inputAsset", "selectedIndex"))

    def test_the_tool_keeps_its_input_asset_after_a_restart(self):
        self.choose(peninput.SPEED)
        self.app.close()
        with open(self.settings_file) as f:
            self.assertIn("inputSpeedToWidth", f.read())
        self.app = self.launch()
        self.addCleanup(self.app.close)
        self.open_document()
        self.open_card()
        self.assertEqual(peninput.SPEED, self.asset_index())

    def test_edit_does_nothing_while_no_asset_is_chosen(self):
        self.open_card()
        self.assertEqual(0, self.asset_index())
        self.click_edit()
        self.app.wait_idle()
        self.assertFalse(self.app.find("libraryBanner").visible, "no library opens for None")


if __name__ == "__main__":
    newui_guitest.main()
