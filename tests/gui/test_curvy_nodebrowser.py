r"""GUI check of the node browser (GD-16, docs/add-nodes-plan.md): opened from the Add node ring's hub and by typing a letter no slot
has, the search field takes the typing, Enter adds the match, Ctrl+L switches the view, Esc closes.

    python tests\gui\test_curvy_nodebrowser.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_addnode as addnode


class NodeBrowser(addnode.AddNodeRings):
    """In the circle shape object of Group1 in the sample, as test_curvy_addnode."""

    # The AddNodeRings tests are not run again here.
    test_the_ring_key_over_empty_graph_then_s_c_adds_a_circle = None
    test_a_wire_dropped_on_empty_graph_adds_a_wired_node_in_one_undo_step = None
    test_escape_after_a_wire_drop_adds_nothing = None
    test_a_loose_node_dragged_onto_a_wire_goes_into_it_in_one_undo_step = None

    def browser_open(self):
        try:
            return self.app.find("nodeBrowserCard").visible
        except newui_guitest.GuiTestError:
            return False

    def search_text(self):
        return self.app.text_of("nodeBrowserSearch")

    def wait_search(self, text, what):
        try:
            self.app.wait_until(lambda: self.search_text().lower() == text, what)   # "W" while Caps Lock is on
        except newui_guitest.GuiTestError:
            self.fail("{}: the field holds {!r}, the focus is on {!r}".format(what, self.search_text(), self.app.focused_name()))

    def open_add_node_ring(self, root):
        self.app.click_at(self.at(root, self.EMPTY))        # the graph takes the keyboard; the pointer stays there for the ring
        self.app.wait_idle()
        self.tap_space()
        self.wait_ring("Add node")

    def test_the_hub_opens_the_browser_and_sca_enter_adds_scatter(self):
        root = self.enter_shape()
        self.save()
        scatters = self.count_of("scatter")
        self.open_add_node_ring(root)
        self.app.click_at(self.at(root, self.EMPTY), to_front=False)   # the ring opened at the pointer: its hub is under it
        self.app.wait_until(self.browser_open, "the browser to open from the hub")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_idle()
        self.app.type("sca")
        self.wait_search("sca", "the search field to take the typing")
        self.assertEqual("Scatter", self.app.prop("nodeBrowserDetailName", "text"), "the shorter of the labels that start with sca")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.browser_open(), "the browser to close")
        self.app.wait_until(lambda: self.hint_keys().startswith("Added scatter"), "the add to be reported")
        self.save()
        self.assertEqual(scatters + 1, self.count_of("scatter"))

    def test_a_letter_no_slot_has_opens_the_browser_searching_for_it(self):
        root = self.enter_shape()
        self.save()
        waves = self.count_of("wave")
        self.open_add_node_ring(root)
        self.app.key("w")                                   # the Add node ring has no W slot
        self.app.wait_until(self.browser_open, "the browser to open from the typed letter")
        self.assertFalse(self.ring_open())
        self.wait_search("w", "the letter in the search field")
        self.app.type("ave")
        self.wait_search("wave", "the search field to keep the caret at its end")
        self.assertEqual("Wave", self.app.prop("nodeBrowserDetailName", "text"))
        self.app.key("ctrl+l")
        self.app.wait_until(lambda: not self.app.find("nodeBrowserDetail").visible, "the tile view to hide the detail pane")
        self.assertTrue(self.app.find("nodeBrowserStrip").visible)
        self.app.key("ctrl+l")
        self.app.wait_until(lambda: self.app.find("nodeBrowserDetail").visible, "the list view back")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.browser_open(), "the browser to close")
        self.save()
        self.assertEqual(waves + 1, self.count_of("wave"))

    def test_ctrl_b_stars_a_node_and_the_favourites_row_lists_it(self):
        root = self.enter_shape()
        self.open_add_node_ring(root)
        self.app.key("w")
        self.app.wait_until(self.browser_open, "the browser to open")
        self.app.type("ave")
        self.wait_search("wave", "the search")
        self.app.key("ctrl+b")
        self.app.wait_idle()
        self.app.key("ctrl+a")                              # empty the search, so Favourites lists what is starred
        self.app.key("backspace")
        self.wait_search("", "the search to empty")
        self.app.key("tab")                                 # from All to Favourites
        self.app.wait_until(lambda: self.app.prop("nodeBrowserDetailName", "text") == "Wave", "Favourites to list the starred Wave")
        self.app.key("ctrl+b")                              # unstarred, it leaves the list
        self.app.wait_until(lambda: self.app.prop("nodeBrowserDetailName", "text") == "", "the Favourites list to empty")
        self.app.key("escape")
        self.app.wait_until(lambda: not self.browser_open(), "the browser to close")

    def test_escape_closes_the_browser_and_adds_nothing(self):
        root = self.enter_shape()
        self.save()
        before = self.count_of("noise")
        self.open_add_node_ring(root)
        self.app.key("w")
        self.app.wait_until(self.browser_open, "the browser to open")
        self.app.key("escape")
        self.app.wait_until(lambda: not self.browser_open(), "Esc to close the browser")
        self.save()
        self.assertEqual(before, self.count_of("noise"))


if __name__ == "__main__":
    newui_guitest.main()
