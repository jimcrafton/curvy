r"""GUI check of symbols (docs/images-symbols-undo-plan.md, DG-55), with the real keyboard and mouse: made from the Object ring, a second
instance dragged from the Symbols panel, edited in place with a double-click, and undo; the Node panel's value of one instance.

    python tests\gui\test_curvy_symbols.py --exe out\build\x64-release\curvy.exe
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from test_curvy_canvasselect import CanvasSelectBase

RED, GREEN, BLUE = (255, 0, 0), (0, 255, 0), (0, 0, 255)


class Symbols(CanvasSelectBase):
    def setUp(self):
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()
        self.page = (595.0, 842.0)
        self.run_line("print('PAGE', doc.page_width, doc.page_height)")
        page = [l for l in self.transcript().splitlines() if l.startswith("PAGE ")][-1].split()
        self.page = (float(page[1]), float(page[2]))
        self.run_line("layer = doc.add_layer('L')")
        self.run_line("a = layer.add_ellipse(150, 200, 40, 40, fill=(1, 0, 0, 1))")
        self.run_line("b = layer.add_ellipse(250, 200, 40, 40, fill=(0, 1, 0, 1))")

    def expect_hint(self, text):
        self.app.wait_until(lambda: self.hint_keys().startswith(text), "the hint " + text)

    def expect_pixel(self, x, y, colour, what):
        def there():
            return not newui_guitest.screenshot.differs(self.app.screenshot().pixel(*self.screen(x, y)), colour)
        self.app.wait_until(there, what)

    def make(self):
        """Both ellipses, selected with the mouse, made a symbol through the Object ring's Symbol ring."""
        self.click_shape(150, 200)
        self.click_holding(self.screen(250, 200), 0x10)
        self.tap_space()
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Object", "the Object ring")
        self.app.key("s")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: Symbol", "the Symbol ring")
        self.app.key("m")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.app.wait_idle()

    def show_panel(self):
        self.run_line("curvy.commands.run('panels.symbols')")   # away, then back: a panel it shows is expanded and scrolled to
        self.run_line("curvy.commands.run('panels.symbols')")
        self.app.wait_until(lambda: self.app.find("symbolRow0").visible, "the symbol's row")
        self.app.wait_idle()

    def test_make_drag_a_second_edit_both_and_undo(self):
        self.make()
        self.show_panel()
        self.assertEqual("Symbol 1", self.app.prop("symbolName0", "text"))
        self.assertEqual("1 instance", self.app.prop("symbolCount0", "text"))
        self.app.drag(self.app.find("symbolName0").center, self.screen(200, 500), steps=12)
        self.app.wait_until(lambda: self.app.prop("symbolCount0", "text") == "2 instances", "the second instance")
        self.expect_pixel(150, 500, RED, "the second instance's first ellipse")
        self.expect_pixel(250, 500, GREEN, "the second instance's second ellipse")

        self.app.double_click(self.screen(150, 200))
        self.app.wait_until(lambda: self.app.find("symbolBar").visible, "the bar")
        self.assertEqual("Editing symbol Symbol 1", self.app.prop("symbolBarText", "text"))
        self.click_shape(150, 200)
        self.app.key("delete")
        self.app.wait_idle()
        self.app.click("symbolBarDone")
        self.app.wait_until(lambda: not self.app.find("symbolBar").visible, "the bar to go")
        self.expect_pixel(150, 200, (255, 255, 255), "the first instance changed")
        self.expect_pixel(150, 500, (255, 255, 255), "the second instance changed")
        self.app.key("ctrl+z")
        self.expect_pixel(150, 200, RED, "undo gave the first instance its ellipse back")
        self.expect_pixel(150, 500, RED, "undo gave the second instance its ellipse back")

    def test_a_colour_changed_inside_shows_on_both_and_escape_leaves(self):
        self.make()
        self.show_panel()
        self.app.drag(self.app.find("symbolName0").center, self.screen(200, 500), steps=12)
        self.app.wait_until(lambda: self.app.prop("symbolCount0", "text") == "2 instances", "the second instance")
        self.app.double_click(self.screen(150, 200))
        self.app.wait_until(lambda: self.app.find("symbolBar").visible, "the bar")
        self.click_shape(150, 200)
        self.app.wait_until(lambda: self.app.find("nodePanelSymbolSection").visible, "the Expose switches")
        self.run_line("doc.set_fill(selection.primary, (0, 0, 1, 1))")
        self.focus_symbol_and_leave()
        self.expect_pixel(150, 200, BLUE, "the first instance's new colour")
        self.expect_pixel(150, 500, BLUE, "the second instance's new colour")

    def focus_symbol_and_leave(self):
        self.click_shape(250, 200)
        self.app.key("escape")
        if self.app.find("symbolBar").visible:                  # the first Escape clears the selection inside
            self.app.key("escape")
        self.app.wait_until(lambda: not self.app.find("symbolBar").visible, "Escape to leave the symbol")

    def test_an_instances_own_value_and_reset(self):
        self.make()
        self.run_line("s = doc.symbols[0]")
        self.run_line("s.expose(s.items[0], 'fill', 'Dot')")
        self.run_line("curvy.commands.run('panels.node')")      # away, then back: it starts collapsed here
        self.run_line("curvy.commands.run('panels.node')")
        self.click_shape(150, 200)
        self.app.wait_until(lambda: self.app.find("symbolParamValue0").w > 40, "the exposed colour")
        self.app.click("symbolParamValue0")
        self.app.key("ctrl+a")
        self.app.type("#0000FF")
        self.app.key("enter")
        self.expect_pixel(150, 200, BLUE, "the instance's own colour")
        self.app.click("symbolReset0")
        self.expect_pixel(150, 200, RED, "the symbol's colour again")


if __name__ == "__main__":
    newui_guitest.main()
