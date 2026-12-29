r"""GUI check of the node graph view: a real double-click on a node box enters it (the breadcrumb changes).

    python tests\gui\test_curvy_graphview.py --exe out\build\x64-release\curvy.exe
"""
import ctypes
import os
import re
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_samples import Samples


CIRCLE_ID = "2"     # the circle that feeds the first fill, in the id numbering of its shape object's network


class GraphViewCase(Samples):
    sample = "layersAndGroups.curvy"
    shots = os.path.join(tempfile.gettempdir(), "curvyGraphShots")

    # Points in the root view's own coordinates. The sample opens with the graph showing at the view saved in the file (zoom 1, pan 160.5/297.5)
    # and the right dock open beside it (showing the graph opens it); inside a layer the view is fitted to the graph's size. They were measured
    # with the left dock hidden, so the suite starts with the toolbox hidden.
    settings_text = "{ docks: { left: { collapsed: true } } }"
    LAYER1 = (338, 258)            # the Layer1 box at the root level
    GROUP1 = (432, 405)            # the Group1 box inside Layer1
    SHAPE = (432, 431)             # the circle shape object inside Group1

    def shot(self, name):
        os.makedirs(self.shots, exist_ok=True)
        path = os.path.join(self.shots, name + ".bmp")
        self.app.ask("screenshot", name="rootview", path=path)
        print("screenshot: " + path)

    def crumb(self):
        return self.app.prop("graphCrumb", "text")

    def positions_in_file(self):
        with open(self.path, encoding="utf-8") as f:
            return re.findall(r"pos:\s*\[\s*(-?[\d.e+-]+),\s*(-?[\d.e+-]+)\s*\]", f.read())

    def save(self):
        """With the graph up the canvas is covered and the ring that Space opens is the node ring, which swallows S."""
        self.toggle_graph()                    # hiding the graph gives the canvas the keyboard
        self.app.wait_idle()
        canvas = self.app.find("canvas")
        self.app._move_to((canvas.x + 40, canvas.y + canvas.h - 40))   # only a move: a press on empty canvas would clear the selection the save keeps; on the pasteboard Space opens the Document ring
        self.tap_space()
        self.app.key("s")
        self.wait_until_saved()
        self.toggle_graph()
        self.app.wait_idle()

    def graph_shown(self):
        return self.app.find("graphNodes").visible

    def show_graph(self):
        """Shows the graph whatever state it is in (the button flips it). Showing it opens the right dock, which holds the Node panel."""
        if not self.graph_shown():
            self.toggle_graph()
        self.app.wait_until(self.graph_shown, "the graph to show")
        self.app.wait_idle()
        self.assertTrue(self.app.find("rightArea").visible, "the dock opens with the graph, it holds the node properties")

    def open_graph(self):
        self.open_sample()
        self.wait_until_open()
        self.show_graph()
        root = self.app.find("rootview")
        return (root.x + self.LAYER1[0], root.y + self.LAYER1[1])


class GraphEditing(GraphViewCase):
    """Delete and wire-drag in the circle shape object of Group1 in the sample: circle > fill, boxes at fixed places once the view is fitted."""

    FILL = (642, 437)
    FILL_INPUT = (568, 438)
    CIRCLE_OUTPUT = (508, 437)      # one column (150 + 60) left of the fill, same row; the output dot is at the right middle

    def enter_shape(self):
        layer = self.open_graph()
        self.app.double_click(layer)                        # Layer1
        self.app.wait_idle()
        root = self.app.find("rootview")
        self.app.double_click((root.x + self.GROUP1[0], root.y + self.GROUP1[1]))   # Group1
        self.app.wait_idle()
        self.app.double_click((root.x + self.SHAPE[0], root.y + self.SHAPE[1]))     # its circle shape object
        self.app.wait_idle()
        return root

    def fills_in_file(self):
        with open(self.path, encoding="utf-8") as f:
            return f.read().count('type: "curvyFill"')

    def first_fill_inputs(self):
        with open(self.path, encoding="utf-8") as f:
            found = re.search(r'type: "curvyFill",\s*name: "fill",.*?inputs: \[(.*?)\]', f.read(), re.S)
        return re.sub(r"\s", "", found.group(1)) if found else None

    def test_delete_removes_the_selected_node_and_undo_brings_it_back(self):
        root = self.enter_shape()
        self.app.click_at((root.x + self.FILL[0], root.y + self.FILL[1]))
        self.app.key("delete")
        self.app.wait_idle()
        self.save()
        self.assertEqual(3, self.fills_in_file())
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual(4, self.fills_in_file())

    def test_dragging_a_wire_off_an_input_dot_unwires_it_and_undo_rewires(self):
        root = self.enter_shape()
        wired = self.first_fill_inputs_after_save()
        self.assertEqual(CIRCLE_ID, wired)
        self.app.drag((root.x + self.FILL_INPUT[0], root.y + self.FILL_INPUT[1]), (root.x + 300, root.y + 600))
        self.app.wait_idle()
        self.save()
        self.assertNotEqual(CIRCLE_ID, self.first_fill_inputs(), "the wire is off")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual(CIRCLE_ID, self.first_fill_inputs(), "undo puts it back")

    def first_fill_tags(self):
        with open(self.path, encoding="utf-8") as f:
            # Between the name and the floats come the node's uid, position and tags, whichever it has.
            header = re.search(r'type: "curvyFill",\s*name: "fill",(.*?)floats:', f.read(), re.S)
        tags = re.search(r'tags:\s*\[(.*?)\]', header.group(1), re.S) if header else None
        return re.findall(r'"([^"]*)"', tags.group(1)) if tags else []

    def type_tags(self, root, text):
        self.app.click_at((root.x + self.FILL[0], root.y + self.FILL[1]))
        self.app.wait_idle()
        self.app.click("graphTagsField")
        self.app.wait_until(lambda: self.app.focused_name() == "graphTagsField", "the tags field to take the keyboard")
        self.app.key("ctrl+a")
        self.app.type(text)
        self.wait_tags(text)
        self.app.key("enter")
        self.app.wait_idle()

    def wait_tags(self, text):
        self.app.wait_until(lambda: self.app.text_of("graphTagsField") == text, "the tags field to say %r" % text)

    def test_typing_tags_in_the_panel_sets_them_and_undo_takes_them_back(self):
        root = self.enter_shape()
        self.assertEqual([], self.first_fill_tags())
        self.type_tags(root, "hot warm hot")
        self.save()
        self.assertEqual(["hot", "warm"], self.first_fill_tags(), "words split on spaces, duplicates dropped")
        self.app.click_at((root.x + 300, root.y + 650))                 # out of the field, onto the background
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual([], self.first_fill_tags(), "one undo")

    def test_reserved_tags_are_refused(self):
        root = self.enter_shape()
        self.type_tags(root, "hot layer")
        self.save()
        self.assertEqual([], self.first_fill_tags(), "the whole edit is refused")

    def test_the_graph_view_comes_back_when_the_file_is_opened_again(self):
        """The file's "view" section: level, zoom, pan and selection. The save hides the graph first, so this is the graph-hidden case;
        the graph-open flag is covered by the unit tests (with the graph up, Space opens the node ring and swallows the S of Save)."""
        root = self.enter_shape()
        self.app.click_at((root.x + self.FILL[0], root.y + self.FILL[1]))
        self.app.wheel("graphNodes", 2)                     # a drag on empty space would clear the selection
        self.app.wait_idle()
        zoom = self.app.prop("graphZoom", "text")
        self.assertEqual("fill", self.app.text_of("graphNameField"))
        self.save()
        with open(self.path, encoding="utf-8") as f:
            self.assertIn("view", f.read())
        self.toggle_graph()                       # off: the Open below goes through the canvas
        self.app.wait_idle()
        self.open_sample()
        self.app.wait_until(lambda: not self.question_is_up(), "the Open dialog to close")
        time.sleep(1.0)                                     # the load runs as a task after the dialog closes
        self.app.wait_idle()
        self.toggle_graph()
        self.app.wait_idle()
        self.assertEqual("circle", self.crumb(), "the level")
        self.assertEqual(zoom, self.app.prop("graphZoom", "text"), "the zoom")
        self.assertEqual("fill", self.app.text_of("graphNameField"), "the selected node")

    def test_ctrl_z_works_with_the_focus_still_in_a_panel_field(self):
        root = self.enter_shape()
        self.type_tags(root, "hot")
        self.assertEqual("graphTagsField", self.app.focused_name(), "the test is about a key pressed while the field has focus")
        self.app.key("ctrl+z")
        self.wait_tags("")
        self.save()
        self.assertEqual([], self.first_fill_tags())

    def test_ctrl_z_undoes_one_step_at_a_time(self):
        root = self.enter_shape()
        self.type_tags(root, "hot")
        self.type_tags(root, "hot warm")
        self.app.key("ctrl+z")
        self.wait_tags("hot")
        self.save()
        self.assertEqual(["hot"], self.first_fill_tags(), "only the second edit is undone")

    def test_ctrl_y_redoes_with_the_focus_in_a_panel_field(self):
        root = self.enter_shape()
        self.type_tags(root, "hot")
        self.app.key("ctrl+z")
        self.app.key("ctrl+y")
        self.app.wait_idle()
        self.save()
        self.assertEqual(["hot"], self.first_fill_tags())

    def test_ctrl_shift_z_redoes_too(self):
        root = self.enter_shape()
        self.type_tags(root, "hot")
        self.app.key("ctrl+z")
        self.app.key("ctrl+shift+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual(["hot"], self.first_fill_tags())

    def test_ctrl_z_and_ctrl_y_with_nothing_to_do_change_nothing(self):
        root = self.enter_shape()
        self.app.key("ctrl+y")                              # nothing to redo yet
        self.type_tags(root, "hot")
        self.app.key("ctrl+y")                              # still nothing to redo
        self.app.wait_idle()
        self.save()
        self.assertEqual(["hot"], self.first_fill_tags())

    def drag_holding(self, key, start, end):
        """A drag with a key held down (the driver's drag has no modifier argument)."""
        vk = {"shift": 0x10, "ctrl": 0x11}[key]
        self.app.bring_to_front()
        self.app._send([self.app._key(vk)])
        try:
            self.app.drag(start, end)
        finally:
            self.app._send([self.app._key(vk, up=True)])
        self.app.wait_idle()

    def test_dragging_from_an_output_dot_to_an_input_dot_wires_it_and_undo_unwires(self):
        root = self.enter_shape()
        fill = (root.x + self.FILL[0], root.y + self.FILL[1])
        self.app.drag(fill, (fill[0], fill[1] + 100))           # the first move pins every box, so the unwired fill stays put
        self.app.wait_idle()
        input_dot = (root.x + self.FILL_INPUT[0], root.y + self.FILL_INPUT[1] + 100)
        circle_output = (root.x + self.CIRCLE_OUTPUT[0], root.y + self.CIRCLE_OUTPUT[1])
        self.app.drag(input_dot, (root.x + 300, root.y + 700))
        self.app.wait_idle()
        self.save()
        self.assertNotEqual(CIRCLE_ID, self.first_fill_inputs(), "the wire is off")
        self.app.drag(circle_output, input_dot)
        self.app.wait_idle()
        self.save()
        self.assertEqual(CIRCLE_ID, self.first_fill_inputs(), "the new wire is saved")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertNotEqual(CIRCLE_ID, self.first_fill_inputs(), "one undo takes the new wire off")

    def test_shift_dragging_a_marquee_selects_the_boxes_it_touches(self):
        root = self.enter_shape()
        self.drag_holding("shift", (root.x + 550, root.y + 390), (root.x + 740, root.y + 480))
        self.app.key("delete")
        self.app.wait_idle()
        self.save()
        self.assertEqual(3, self.fills_in_file(), "only the fill is inside the marquee")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual(4, self.fills_in_file())

    def first_fill_inputs_after_save(self):
        self.save()
        return self.first_fill_inputs()


class CopyPaste(GraphViewCase):
    """Ctrl+C, Ctrl+X and Ctrl+V in Group1's circle shape object. These use the real system clipboard, so they replace whatever it holds."""

    FILL = GraphEditing.FILL
    enter_shape = GraphEditing.enter_shape
    fills_in_file = GraphEditing.fills_in_file

    def setUp(self):
        user32 = ctypes.windll.user32
        user32.OpenClipboard(0)
        user32.EmptyClipboard()
        user32.CloseClipboard()
        super().setUp()

    def select_fill(self):
        root = self.enter_shape()
        self.app.click_at((root.x + self.FILL[0], root.y + self.FILL[1]))
        self.app.wait_idle()
        return root

    def test_copy_then_paste_adds_a_second_fill_and_undo_takes_it_out(self):
        self.select_fill()
        self.app.key("ctrl+c")
        self.app.key("ctrl+v")
        self.app.wait_idle()
        self.save()
        self.assertEqual(5, self.fills_in_file(), "the pasted copy")
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual(4, self.fills_in_file(), "one undo removes the whole paste")

    def test_copy_alone_changes_nothing(self):
        self.select_fill()
        self.app.key("ctrl+c")
        self.app.wait_idle()
        self.save()
        self.assertEqual(4, self.fills_in_file())

    def test_cut_removes_the_fill_and_paste_brings_it_back(self):
        self.select_fill()
        self.app.key("ctrl+x")
        self.app.wait_idle()
        self.save()
        self.assertEqual(3, self.fills_in_file(), "cut deletes the selection")
        self.app.key("ctrl+v")
        self.app.wait_idle()
        self.save()
        self.assertEqual(4, self.fills_in_file(), "paste puts a copy back")

    def test_a_layer_cannot_be_copied(self):
        layer = self.open_graph()
        self.app.click_at(layer)
        self.app.wait_idle()
        self.app.key("ctrl+c")
        self.app.key("ctrl+v")
        self.app.wait_idle()
        self.save()
        self.assertEqual(4, self.fills_in_file(), "no layer, and so no fills, were duplicated")
        self.assertEqual(1, self.layers_in_file())

    def layers_in_file(self):
        with open(self.path, encoding="utf-8") as f:
            return f.read().count('name: "Layer1"')


class DataWindow(GraphViewCase):
    """The Data window is a floating tool window of its own. The driver's own typing brings the main window to the front, which would take the
    keyboard back from it, so these tests click with to_front=False and send the characters themselves."""

    def open_data_window(self):
        layer = self.open_graph()
        self.app.click_at(layer)                                # select the layer box
        self.app.wait_idle()
        self.app.click("graphDataButton")
        self.app.wait_idle()
        self.assertTrue(self.app.find("pointTableFilter").visible)

    def type_raw(self, text):
        for c in text:
            self.app._send([self.app._key(0, unicode_char=c), self.app._key(0, up=True, unicode_char=c)])
        time.sleep(0.3)

    def test_the_filter_field_takes_typing(self):
        self.open_data_window()
        self.app.click_at(self.app.find("pointTableFilter").center, to_front=False)
        self.type_raw("fill")
        self.assertEqual("fill", self.app.text_of("pointTableFilter"))
        self.app.key_raw("enter")
        time.sleep(0.3)
        self.assertEqual("fill", self.app.text_of("pointTableFilter"), "Return applies the filter and leaves the text")


class GraphView(GraphViewCase):
    def test_double_click_on_a_box_enters_it(self):
        self.open_sample()
        self.wait_until_open()
        self.show_graph()
        nodes = self.app.find("graphNodes")
        print("\ngraphNodes x=%d y=%d w=%d h=%d visible=%s" % (nodes.x, nodes.y, nodes.w, nodes.h, nodes.visible))
        print("crumb before: %r" % self.crumb())
        self.shot("opened")
        self.assertGreater(nodes.w, 50)
        root = self.app.find("rootview")
        layer = (root.x + self.LAYER1[0], root.y + self.LAYER1[1])
        self.app.double_click(layer)
        self.app.wait_idle()
        self.shot("afterDoubleClick")
        print("crumb after: %r" % self.crumb())
        self.assertNotEqual("root", self.crumb())

    def test_double_click_on_the_preview_returns_to_the_artwork(self):
        self.open_graph()
        overlay = lambda: self.app.find("graphView").visible    # graphNodes keeps its own flag while the overlay hides
        self.assertTrue(overlay())
        self.app.double_click(self.app.find("graphPreview").center)
        self.app.wait_until(lambda: not overlay(), "the graph to hide")
        self.app.wait_idle()
        self.assertTrue(self.app.find("canvas").visible)
        self.assertEqual("root", self.crumb(), "the double-click did not enter a box under the preview")

    def test_dragging_a_node_is_one_undo_step(self):
        layer = self.open_graph()
        self.save()
        before = self.positions_in_file()    # the sample already carries its boxes' positions (it was saved with a view), so compare, not expect none
        self.app.drag(layer, (layer[0] + 60, layer[1] + 40))
        self.app.wait_idle()
        self.save()
        pinned = self.positions_in_file()
        self.assertNotEqual(before, pinned, "the drag moved the box")

        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.save()
        self.assertEqual(before, self.positions_in_file(), "one undo takes the whole drag back")

        self.app.key("ctrl+y")
        self.app.wait_idle()
        self.save()
        self.assertEqual(pinned, self.positions_in_file(), "redo puts the same positions back")

    def test_a_click_without_a_drag_moves_nothing(self):
        layer = self.open_graph()
        self.save()
        before = self.positions_in_file()
        self.app.click_at(layer)
        self.app.wait_idle()
        self.save()
        self.assertEqual(before, self.positions_in_file())


class ColourCard(GraphViewCase):
    """The colour card of a fill in the graph panel. Link and Unlink are entries of a native popup menu; the test drives it with the keyboard (Down, Enter)."""

    def links_in_file(self):
        with open(self.path, encoding="utf-8") as f:
            return len(re.findall(r"\blink:", f.read()))

    def open_colour_card_of_the_first_fill(self):
        root = GraphEditing.enter_shape(self)            # Group1's circle shape object: circle > fill
        self.app.click_at((root.x + GraphEditing.FILL[0], root.y + GraphEditing.FILL[1]))    # the fill box
        self.app.wait_idle()
        self.app.click("nodeSwatch0")                      # the colour swatch of the Node panel: the fill's first parameter
        self.app.wait_idle()
        self.assertTrue(self.app.find("SwatchTiles").visible)

    def pick_from_swatch_menu(self, tile, downs):
        tiles = self.app.find("SwatchTiles")
        self.app.click_at((tiles.x + 9 + 21 * tile, tiles.y + 9), button="right", settle=False)
        time.sleep(0.6)                                  # the popup runs its own loop: nothing to wait on
        for _ in range(downs):
            self.app.key_raw("down")
        self.app.key_raw("enter")
        time.sleep(0.6)
        self.app.wait_idle()

    def tile_point(self, tile):
        tiles = self.app.find("SwatchTiles")
        return (tiles.x + 9 + 21 * tile, tiles.y + 9)

    def panel_colour(self):
        """The fill's colour as the panel's swatch paints it: no node value is readable without saving, which closes the card."""
        return self.app.screenshot().pixel(*self.app.find("nodeSwatch0").center)

    def tile_colour(self, tile):
        return self.app.screenshot().pixel(*self.tile_point(tile))

    def assert_panel_shows_tile(self, tile, why):
        expected, actual = self.tile_colour(tile), self.panel_colour()
        self.assertFalse(newui_guitest.screenshot.differs(expected, actual), "%s: panel %r, tile %r" % (why, actual, expected))

    def test_number_keys_apply_the_recent_colours(self):
        self.open_colour_card_of_the_first_fill()
        black, red, green = 0, 5, 8
        for tile in (black, red, green):
            self.app.click_at(self.tile_point(tile))
            self.app.wait_idle()
        self.assert_panel_shows_tile(green, "clicking the last swatch")
        self.app.key("3")                                  # the recent list is now green, red, black
        self.app.wait_idle()
        self.assert_panel_shows_tile(black, "key 3 is the third most recent colour")
        self.app.key("2")                                  # applying black moved it to the front: black, green, red
        self.app.wait_idle()
        self.assert_panel_shows_tile(green, "key 2 after the list was reordered")
        self.app.key("8")                                  # only three colours are recent
        self.app.wait_idle()
        self.assert_panel_shows_tile(green, "a key past the end of the list changes nothing")

    def test_link_and_unlink_a_swatch_from_its_menu(self):
        self.open_colour_card_of_the_first_fill()
        self.assertEqual(0, self.links_in_file())
        self.pick_from_swatch_menu(tile=5, downs=4)      # Use, Select shapes using this, Replace with current colour, Link
        self.save()
        self.assertGreaterEqual(self.links_in_file(), 1, "the swatch is saved as linked")
        self.pick_from_swatch_menu(tile=5, downs=4)      # the same entry now reads Unlink
        self.save()
        self.assertEqual(0, self.links_in_file(), "unlinking removes it")

    def count_in_file(self, pattern):
        with open(self.path, encoding="utf-8") as f:
            return len(re.findall(pattern, f.read()))

    def palette_open(self):
        try:
            return self.app.find("paletteSearch").w > 0
        except newui_guitest.GuiTestError:
            return False

    def toggle_auto_key(self):
        """timeline.autoKey through the command palette: the timeline bar is not on screen in this layout."""
        self.app.key("ctrl+shift+p")
        self.app.wait_until(self.palette_open, "the command palette to open")
        self.app.wait_idle()
        self.app.type("auto-key")
        self.app.wait_until(lambda: "Auto-key on / off" in self.app.prop("paletteHint", "text"), "the palette to offer Auto-key")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.palette_open(), "the palette to close")
        self.app.wait_idle()

    def reopen_colour_card(self):
        root = self.app.find("rootview")
        self.app.click_at((root.x + GraphEditing.FILL[0], root.y + GraphEditing.FILL[1]))
        self.app.wait_idle()
        self.app.click("nodeSwatch0")
        self.app.wait_idle()
        self.assertTrue(self.app.find("SwatchTiles").visible)

    def answer_tie_question(self, key):
        """Clicks the linked red swatch on a keyed colour: a native Yes / No box asks first."""
        self.app.click_at(self.tile_point(5), settle=False)
        self.app.wait_for_dialog()
        time.sleep(0.4)
        self.app.key_raw(key)
        time.sleep(0.4)
        self.app.wait_idle()

    def test_a_linked_swatch_on_a_keyed_colour_asks_before_it_clears_the_keys(self):
        self.open_colour_card_of_the_first_fill()
        self.pick_from_swatch_menu(tile=5, downs=4)      # Link the red swatch
        self.toggle_auto_key()                           # on
        self.reopen_colour_card()
        self.app.click_at(self.tile_point(0))            # black, keyed by auto-key
        self.app.wait_idle()
        self.save()
        self.toggle_auto_key()                           # off
        self.assertGreaterEqual(self.count_in_file(r"\bkeyframes:"), 1, "auto-key keyed the colour")
        self.reopen_colour_card()                        # the save closed it

        self.answer_tie_question("n")                    # No: nothing changes
        self.assert_panel_shows_tile(0, "cancelled: the colour stays black")
        self.answer_tie_question("y")                    # Yes: the keys go and the row is tied
        self.assert_panel_shows_tile(5, "tied: the swatch's colour")
        self.save()
        self.assertEqual(0, self.count_in_file(r"\bkeyframes:"), "the animation was cleared")
        self.assertEqual(1, self.count_in_file(r'"swatch:\d+:color"'), "the row is tied")


if __name__ == "__main__":
    newui_guitest.main()
