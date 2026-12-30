r"""GUI check of the font card, variable fonts and the document's Fonts tab (docs/text-plan.md, TX-14), with the real mouse and keyboard:
Ctrl+T opens the card, typing searches, Enter keeps the font and Esc or a press beside the card puts it back; a row is clicked; the ring's
Font slot opens it too; E held over a letter of a variable font sets its weight; a slider of the Node panel does so as one step; Replace in the
Fonts tab gives every text in a missing font another one.

    python tests\gui\test_curvy_fontcard.py --exe C:\code\curvy\out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_textscrub as textscrub

VK_E = 0x45


class FontCard(textscrub.TextScrub):
    """"HAH" at (100, 300), 120 points, as test_curvy_textscrub."""

    vars().update({name: None for name in dir(textscrub.TextScrub) if name.startswith("test_")})

    def card_open(self):
        try:
            return self.app.find("fontCard").visible
        except newui_guitest.GuiTestError:
            return False

    def open_card(self):
        self.app.click_at(self.screen(*self.letter))   # selects the text
        self.app.wait_idle()
        self.app.key("ctrl+t")
        self.app.wait_until(self.card_open, "the font card to open")
        self.app.wait_idle()

    def wait_closed(self):
        self.app.wait_until(lambda: not self.card_open(), "the font card to close")
        self.app.wait_idle()

    def test_typing_finds_a_font_and_enter_keeps_it_in_one_step(self):
        self.open_card()
        self.assertEqual("fontCardSearch", self.app.focused_name())
        self.app.type("georgia")
        self.app.wait_until(lambda: self.app.prop("fontCardCount", "text").startswith("1 of"), "the search to narrow the list")
        self.app.key("enter")
        self.wait_closed()
        self.assertEqual("Georgia", self.read("t.font"))
        self.assertEqual("Set Font", self.read("doc.undo_description"))
        self.undo()
        self.assertEqual("Arial", self.read("t.font"))

    def test_escape_and_a_press_beside_the_card_put_the_font_back(self):
        before = self.read("doc.undo_description")
        self.open_card()
        self.app.key("down")
        self.app.key("down")
        self.app.key("escape")
        self.wait_closed()
        self.assertEqual("Arial", self.read("t.font"))
        self.open_card()
        self.app.key("down")
        self.focus_pasteboard()
        self.wait_closed()
        self.assertEqual("Arial", self.read("t.font"))
        self.assertEqual(before, self.read("doc.undo_description"))

    def test_a_clicked_row_is_kept_and_a_press_on_the_card_keeps_it_open(self):
        self.open_card()
        self.app.click("fontCardTitle")
        self.app.wait_idle()
        self.assertTrue(self.card_open())
        self.app.type("cour")
        self.app.wait_until(lambda: not self.app.prop("fontCardCount", "text").startswith("0 of"), "a font to match")
        rows = self.app.find("fontCardRows")
        self.app.click_at((rows.x + rows.w // 2, rows.y + 12))
        self.wait_closed()
        self.assertTrue(self.read("t.font").startswith("Cour"), "the first match was kept")

    def test_the_wheel_scrolls_the_list_and_the_scroll_bar_leaves_the_keyboard(self):
        self.open_card()
        rows = self.app.find("fontCardRows")
        scroll = self.app.find("fontCardScroll")
        self.assertLess(rows.x + rows.w, scroll.x + scroll.w, "a scroll bar beside the rows")
        third = (rows.x + rows.w // 2, rows.y + 28 * 2 + 14)
        self.app.wheel(third, 40)   # to the top
        self.app.wheel(third, -1)
        self.app.wait_idle()
        self.app.click_at((scroll.x + scroll.w - 6, scroll.y + scroll.h - 30))   # pages down
        self.app.wait_idle()
        self.assertTrue(self.card_open())
        self.assertEqual("fontCardSearch", self.app.focused_name())
        self.app.wheel(third, 40)
        self.app.wheel(third, -1)
        self.app.wait_idle()
        self.app.click_at(third)
        self.wait_closed()
        families = self.read("curvy.font_families()")
        self.assertEqual(eval(families)[5], self.read("t.font"), "one notch is three rows")

    def test_the_rings_font_slot_opens_it(self):
        self.rest_on(self.letter)
        self.app.key("space")
        self.app.wait_until(self.ring_open, "the ring to open")
        self.app.key("f")
        self.app.wait_until(self.card_open, "the font card to open")
        self.app.wait_idle()
        self.assertEqual("fontCardSearch", self.app.focused_name())
        self.app.key("escape")
        self.wait_closed()

    def test_e_held_and_the_node_panels_slider_set_the_weight(self):
        if self.read("'Bahnschrift' in curvy.font_families()") != "True":
            self.skipTest("Bahnschrift is not installed")
        self.run_line("t.font = 'Bahnschrift'")
        self.hold_and_move(VK_E, self.letter, 60)
        weight = float(self.read("t.weight"))
        self.assertGreater(weight, 450.0)
        self.assertEqual("Scrub Weight", self.read("doc.undo_description"))
        self.run_line("curvy.commands.run('panels.outline')")
        self.app.click_at(self.screen(*self.letter))
        self.run_line("curvy.commands.run('panels.node')")
        self.app.wait_until(lambda: self.app.find("textAxisSlider0").w > 50, "the weight's slider to show")
        slider = self.app.find("textAxisSlider0")
        middle = slider.y + slider.h // 2
        at = slider.x + int(slider.w * (weight - 300.0) / 400.0)
        self.app.drag((min(at, slider.x + slider.w - 8), middle), (slider.x + 4, middle))
        self.app.wait_idle()
        self.assertEqual("Set Weight", self.read("doc.undo_description"))
        self.assertLess(float(self.read("t.weight")), weight)
        self.undo()
        self.assertAlmostEqual(weight, float(self.read("t.weight")), delta=0.5)

    def test_the_fonts_tab_replaces_a_missing_font(self):
        self.run_line("u = doc.layers[0].add_text('gone', 100, 500, font='No Such Font', size=60)")
        self.run_line("v = doc.layers[0].add_text('too', 100, 600, font='No Such Font', size=60)")
        self.run_line("curvy.commands.run('panels.outline')")
        self.run_line("curvy.commands.run('panels.document')")
        tabs = self.app.find("documentTabs")
        self.app.click_at((tabs.x + 230, tabs.y + 14))   # the fourth header, "Fonts"
        self.app.wait_until(lambda: self.app.find("fontsTabRows").w > 100, "the Fonts tab to lay out")
        row = next(i for i in range(2) if self.app.prop("fontsTabName%d" % i, "text") == "No Such Font")
        self.assertEqual("not installed, 2 texts", self.app.prop("fontsTabNote%d" % row, "text"))
        self.app.click("fontsTabReplace%d" % row)
        self.app.wait_until(self.card_open, "the font card to open")
        self.app.wait_idle()
        self.app.type("georgia")
        self.app.key("enter")
        self.wait_closed()
        self.assertEqual("['Georgia', 'Georgia']", self.read("[u.font, v.font]"))
        self.assertEqual("Replace Font", self.read("doc.undo_description"))
        self.assertEqual("[]", self.read("doc.missing_fonts()"))


if __name__ == "__main__":
    newui_guitest.main()
