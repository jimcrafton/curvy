r"""GUI check of the input assets, with the real mouse and keyboard: the Freehand tool's options card chooses an input asset, a drag draws
through it, the card's Edit button opens the asset in the library graph, and the library commands (publish, update strokes, restore default)
run from the command palette.

    python D:\code\curvy\tests\gui\test_curvy_inputassets.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

What a command did is read from the hint line; the console reads back the document.
"""
import os
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
from test_curvy_keyboard import KeyboardCase

ASSET = 3                                                          # the segment of "inputSpeedToWidth" (None, Clean, Pressure, Speed, Wobble)
ASSET_NAME = "inputSpeedToWidth"


class InputAssetsGui(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()

    def open_card(self):
        canvas = self.app.find("canvas")
        self.app.key("v")                                          # back to Select: a click of the drawing tool would draw
        self.app.click_at((canvas.x + canvas.w // 2, canvas.y + canvas.h * 3 // 4))   # on the page, clear of the stroke: the Create ring
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Create", "the Create ring")
        self.app.key("shift+b")                                    # the Freehand slot's option box
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_until(lambda: self.app.find("toolOptionsCard").visible, "the options card to show")

    def choose_asset(self):
        self.open_card()
        control = self.app.find("option_inputAsset")
        self.app.click_at((control.x + int(control.w * (ASSET + 0.5) / 5), control.y + control.h // 2))
        self.app.wait_until(lambda: int(self.app.prop("option_inputAsset", "selectedIndex")) == ASSET, "the asset to be chosen")

    def click_edit(self):
        row = self.app.find("option_editInputAsset")
        self.app.click_at((row.x + row.w // 2, row.y + row.h - 12))           # the button is the lower part of the row, under its label

    def close_card(self):
        card = self.app.find("toolOptionsCard")
        self.app.click_at((card.x + 6, card.y + 6))                # the card's own corner: takes the focus off the segmented control, which keeps Esc
        self.app.key("escape")
        self.app.wait_until(lambda: not self.app.find("toolOptionsCard").visible, "the card to close")
        self.app.wait_idle()

    def draw(self):
        canvas = self.app.find("canvas")
        start = (canvas.x + canvas.w // 4, canvas.y + canvas.h // 4)
        end = (canvas.x + canvas.w // 2, canvas.y + canvas.h // 2)
        self.app.drag(start, end, steps=24)

    def run_command(self, words, title):
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette to open")
        self.app.wait_idle()
        self.app.type(words)
        self.app.wait_until(lambda: title in self.app.prop("paletteHint", "text"), "the hint to name " + title)
        self.app.key("enter")
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.app.wait_idle()

    def test_the_card_chooses_an_asset_and_a_drag_draws_through_it(self):
        self.open_card()
        self.assertEqual(0, int(self.app.prop("option_inputAsset", "selectedIndex")), "None to start with")
        self.assertGreater(self.app.find("option_editInputAsset").h, 0, "the Edit button is on the card")
        self.close_card()
        self.choose_asset()
        self.close_card()
        self.draw()
        self.expect_hint("Stroke added with " + ASSET_NAME)
        self.assertEqual(1, int(self.read("len(doc.layers)")))

    def test_the_edit_button_opens_the_asset_in_the_library_graph(self):
        self.choose_asset()
        self.click_edit()
        self.expect_hint("Speed to width (subnet)")                # the library's subnet of the asset is selected
        self.app.wait_until(lambda: self.app.find("graphNodes").visible, "the graph to show")
        self.assertFalse(self.app.find("toolOptionsCard").visible, "Edit closes the card")

    def test_the_library_graph_shows_the_test_stroke_strip(self):
        self.choose_asset()
        self.click_edit()
        self.expect_hint("Speed to width (subnet)")
        self.app.wait_until(lambda: self.app.find("strokePlots").w > 0, "the test stroke strip")
        self.assertGreater(self.app.find("strokePlots").h, 60)
        self.assertGreater(self.app.find("strokeSample").w, 100)
        self.app.click("previewStrokeChoice")                      # opens the list of test strokes; Esc closes it again
        self.app.key("escape")
        self.run_command("back to the document", "Back to the document")
        self.app.wait_until(lambda: not self.app.find("generatorPreview").visible, "the strip to go")

    def test_publish_then_update_strokes_then_restore_default(self):
        self.choose_asset()
        self.close_card()
        self.draw()
        self.expect_hint("Stroke added with " + ASSET_NAME)

        self.open_card()
        self.click_edit()                  # shows the library graph with the asset's subnet selected
        self.expect_hint("Speed to width (subnet)")
        self.app.wait_until(lambda: self.app.find("graphNodes").visible, "the graph to show")
        self.run_command("publish the selected input", "Publish")
        self.expect_hint("Published " + ASSET_NAME)
        self.assertIn("older version", self.hint_keys())

        self.run_command("update strokes made", "Update strokes")
        self.expect_hint("1 strokes updated to the current " + ASSET_NAME)

        self.run_command("restore the shipped", "Restore")
        self.expect_hint("Restored the shipped " + ASSET_NAME)


if __name__ == "__main__":
    newui_guitest.main()
