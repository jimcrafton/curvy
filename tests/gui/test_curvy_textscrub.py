r"""GUI check of kerning, spacing and the text ring on the canvas (docs/text-plan.md, TX-13), with the real mouse and keyboard: K held on the
gap between two letters kerns that pair, on a letter it tracks the text; F held steps through the fonts and tapped is the Focus tool's key;
Alt+Right kerns at the caret; a kerning tick is dragged; Space over a text opens its ring, whose Style slot makes it bold; the Node panel's
text section sets the style and clears the kerning.

    python tests\gui\test_curvy_textscrub.py --exe C:\code\curvy\out\build\x64-release\curvy.exe
"""
import ast
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_texttool as texttool

VK_F = 0x46
VK_K = 0x4B


class TextScrub(texttool.TextTool):
    """"HAH" at (100, 300), 120 points: H and A are wide, so their middles are no gap."""

    vars().update({name: None for name in dir(texttool.TextTool) if name.startswith("test_")})

    def setUp(self):
        super().setUp()
        self.run_line("t = doc.add_layer('Ink').add_text('HAH', 100, 300, font='Arial', size=120, fill=(1, 0, 0, 1))")
        self.choose("v", "Select")
        # Where the letters are, from Arial's own widths: H 0.722, A 0.667 of the size.
        self.gap = (100 + 0.722 * 120, 260)
        self.letter = (100 + 0.361 * 120, 256)

    def kerning(self):
        return ast.literal_eval(self.read("t.kerning"))

    def rest_on(self, at):
        self.focus_pasteboard()   # the console took the keyboard
        self.app.wait_idle()
        point = self.screen(*at)
        self.app.bring_to_front()
        self.app._move_to((point[0] - 2, point[1]))
        time.sleep(0.05)
        self.app._move_to(point)
        time.sleep(0.4)
        self.app.wait_idle()
        return point

    def hold_and_move(self, vk, at, dx):
        start = self.rest_on(at)
        self.app._send([self.app._key(vk)])
        self.app.wait_idle()
        for step in range(1, 6):
            self.app._move_to((start[0] + dx * step // 5, start[1]))
            time.sleep(0.03)
        self.app.wait_idle()
        self.app._send([self.app._key(vk, up=True)])
        self.app.wait_idle()

    def test_k_kerns_the_pair_on_a_gap_and_tracks_on_a_letter(self):
        self.hold_and_move(VK_K, self.gap, 20)
        self.assertEqual([1], list(self.kerning()))
        self.assertAlmostEqual(60.0, self.kerning()[1], delta=4.0)
        self.assertEqual("Scrub Kerning", self.read("doc.undo_description"))
        self.hold_and_move(VK_K, self.letter, 20)
        self.assertAlmostEqual(60.0, float(self.read("t.tracking")), delta=4.0)
        self.undo()
        self.undo()
        self.assertEqual({}, self.kerning())

    def test_f_held_steps_through_the_fonts_and_tapped_does_not(self):
        self.hold_and_move(VK_F, self.letter, 60)
        self.assertNotEqual("Arial", self.read("t.font"))
        self.undo()
        self.assertEqual("Arial", self.read("t.font"))
        self.rest_on(self.letter)
        self.app.key("f")
        self.app.wait_idle()
        self.assertEqual("Arial", self.read("t.font"))

    def test_alt_right_kerns_at_the_caret(self):
        self.app.double_click(self.screen(*self.letter))
        self.app.wait_idle()
        self.app.key("home")
        self.app.key("right")
        self.app.key("alt+right")
        self.app.key("alt+right")
        self.app.wait_idle()
        self.assertEqual("Text", self.hint_tool())
        self.app.key("escape")
        self.app.wait_idle()
        self.assertEqual("Edit Text", self.read("doc.undo_description"))
        self.assertEqual({1: 40.0}, self.kerning())

    def test_a_tick_is_dragged(self):
        self.app.click_at(self.screen(*self.letter))
        self.run_line("curvy.commands.run('view.kerning')")
        x, y = self.screen(self.gap[0], 300)
        self.app.drag((x, y + 12), (x + 24, y + 12), steps=10)
        self.app.wait_idle()
        self.assertEqual("Kern", self.read("doc.undo_description"))
        self.assertGreater(self.kerning().get(1, 0.0), 0.0)
        self.run_line("curvy.commands.run('view.kerning')")

    def test_the_ring_makes_it_bold_and_the_panel_edits_it(self):
        self.run_line("t.kerning = {1: 50}")
        self.run_line("curvy.commands.run('panels.outline')")   # else the Node panel pushes the console out of the window
        self.rest_on(self.letter)
        self.app.key("space")
        self.app.wait_until(self.ring_open, "the ring to open")
        self.app.key("b")
        self.app.wait_idle()
        self.assertEqual("True", self.read("t.bold"))
        self.rest_on(self.letter)
        self.app.key("space")
        self.app.wait_until(self.ring_open, "the ring to open again")
        self.app.key("f")   # Font: shows the Node panel, the keyboard in its font list
        self.app.wait_until(lambda: self.app.find("textClearKerning") is not None, "the text section to show")
        self.app.wait_idle()
        self.app.key("down")
        self.app.wait_idle()
        self.assertNotEqual("Arial", self.read("t.font"), "the arrow keys pick a font")
        self.app.click("textClearKerning")
        self.app.wait_idle()
        self.assertEqual({}, self.kerning())


if __name__ == "__main__":
    newui_guitest.main()
