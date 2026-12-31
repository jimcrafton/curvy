r"""GUI check of symbols (docs/images-symbols-undo-plan.md, DG-55 and DG-56), with the real keyboard and mouse: made from the Object ring, a second
instance dragged from the Symbols panel, edited in place with a double-click, and undo; the Node panel's value of one instance; an instance looping
with an offset while the timeline plays; an instance pasted into a new document.

    python tests\gui\test_curvy_symbols.py --exe out\build\x64-release\curvy.exe
"""
import ctypes
import os
import sys
import time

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

    def run_line(self, text):
        """Checks what was typed and that the script ran: a lost character would otherwise show up as something else, much later."""
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.assertEqual(text, self.app.text_of("pyConsoleInput"), "what was typed in the console")
        self.app.key("enter")
        self.wait_script_done()
        self.assertNotIn("Error", self.transcript().rsplit(">>> ", 1)[-1])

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

    def test_an_instance_with_an_offset_plays_out_of_step(self):
        """The red ellipse goes 10 to the right each frame, 24 frames long: twelve frames apart, the two instances show it 120 apart."""
        self.run_line("s = doc.make_symbol([a], name='Walk').symbol")
        self.run_line("it = s.items[0]")
        self.run_line("x = it.node['tx']")
        self.run_line("import jitnodes; k = [jitnodes.Keyframe(), jitnodes.Keyframe()]")
        self.run_line("k[0].value = x; k[1].time = 1; k[1].value = x + 240")
        self.run_line("it.node.set_keyframes('tx', k)")
        self.run_line("layer.add_instance(s, 150, 500)")
        self.run_line("doc.remove_items([b])")
        self.run_line("curvy.commands.run('view.timeline')")
        self.run_line("curvy.commands.run('panels.node')")
        self.run_line("curvy.commands.run('panels.node')")
        self.click_shape(150, 500)
        self.app.wait_until(lambda: self.app.text_of("symbolOffset") == "0", "the instance's offset")
        self.app.wait_idle()
        self.app.click("symbolOffset")
        self.assertEqual("symbolOffset", self.app.focused_name())
        self.app.key("ctrl+a")
        self.app.type("12")
        self.assertEqual("12", self.app.text_of("symbolOffset"), "what was typed")
        self.app.key("enter")
        self.app.wait_idle()
        self.expect_pixel(150, 200, RED, "the first instance at its start")
        self.expect_pixel(270, 500, RED, "the second one half a cycle away")

        self.app.click("timelinePlay")
        self.app.wait_until(lambda: self.app.prop("timelinePlay", "text") == "Stop", "playback")
        self.app.wait_until(lambda: int(self.app.prop("timelineFrame", "text")) > 26, "the second time round")
        self.app.click("timelinePlay")
        self.app.wait_until(lambda: self.app.prop("timelinePlay", "text") == "Play", "playback to stop")
        self.app.wait_idle()
        frame = int(self.app.prop("timelineFrame", "text"))
        first, second = 150 + 10 * (frame % 24), 150 + 10 * ((frame + 12) % 24)
        self.expect_pixel(first, 200, RED, "the first instance at frame %d" % frame)
        self.expect_pixel(second, 500, RED, "the second instance at frame %d" % frame)
        shot = self.app.screenshot()
        self.assertTrue(newui_guitest.screenshot.differs(shot.pixel(*self.screen(second, 200)), RED), "the two are out of step")

    def front_title(self):
        text = ctypes.create_unicode_buffer(256)
        ctypes.windll.user32.GetWindowTextW(ctypes.windll.user32.GetForegroundWindow(), text, 256)
        return text.value

    def test_an_instance_pasted_into_a_new_document_brings_its_symbol(self):
        self.make()
        self.click_shape(150, 200)
        self.app.key("ctrl+c")
        self.app.wait_until(lambda: self.hint_keys().startswith("Copied"), "Ctrl+C to copy")
        self.app.click_at(self.pasteboard_point())
        self.tap_space()
        self.app.key("n")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: New", "the New ring")
        self.app.key_raw("2")                                   # not key: the question holds the app until it is answered
        self.app.wait_until(lambda: self.front_title() == "Unsaved changes", "the question about the first document")
        time.sleep(1.0)
        self.app.key_raw("n")
        self.app.wait_until(lambda: self.front_title() != "Unsaved changes", "the question to go")
        self.app.wait_idle()
        self.run_line("print('SYMBOLS', len(doc.symbols), len(doc.layers))")
        self.assertIn("SYMBOLS 0 0", self.transcript())
        self.app.click_at(self.screen(300, 600))
        self.app.key("ctrl+shift+v")
        self.app.wait_until(lambda: self.hint_keys().startswith("Pasted 1 item"), "the paste")
        self.expect_pixel(150, 200, RED, "the pasted instance")
        self.expect_pixel(250, 200, GREEN, "the rest of it")
        self.show_panel()
        self.assertEqual("Symbol 1", self.app.prop("symbolName0", "text"))
        self.assertEqual("1 instance", self.app.prop("symbolCount0", "text"))


if __name__ == "__main__":
    newui_guitest.main()
