r"""GUI check of animated text (docs/text-plan.md, TX-17) with the real mouse and keyboard: the Wave preset from the text ring moves the letters as
the timeline is scrubbed, and undo stops them; the Node panel's Add... menu says what animates the text.

    python tests\gui\test_curvy_textanimation.py --exe C:\code\curvy\out\build\x64-release\curvy.exe
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_texttool as texttool


class TextAnimation(texttool.TextTool):
    vars().update({name: None for name in dir(texttool.TextTool) if name.startswith("test_")})

    def a_text(self):
        self.run_line("doc.add_layer('L').add_text('HHHH', 150, 400, size=80)")
        self.choose("v", "Select")
        self.run_line("doc.selection.set(doc.layers[0].items[0])")
        self.app.wait_idle()

    def animators(self):
        return self.read("len(doc.layers[0].items[0].animators)")

    def picture(self):
        self.app.wait_idle()
        return self.app.screenshot()

    def scrub_to(self, start, end):
        """Drags along the ruler, both ends in parts of its width."""
        ruler = self.app.find("timelineRuler")
        middle = ruler.y + ruler.h // 2
        self.app.drag((int(ruler.x + 2 + (ruler.w - 4) * start), middle), (int(ruler.x + 2 + (ruler.w - 4) * end), middle), steps=12)
        self.app.wait_idle()

    def test_wave_from_the_ring_moves_the_letters_and_undo_stops_them(self):
        self.a_text()
        self.focus_pasteboard()   # the console took the keyboard
        self.app.wait_idle()
        self.app.bring_to_front()
        self.app._move_to(self.screen(157, 370))
        time.sleep(0.4)
        self.app.key("space")
        self.app.wait_until(self.ring_open, "the text ring")
        self.app.key("m")
        self.app.wait_until(lambda: "Animate" in self.hint_keys(), "the Animate ring")
        self.app.key("w")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.assertEqual("1", self.animators())
        self.assertEqual("Animate Text", self.read("doc.undo_description"))

        self.run_line("curvy.commands.run('view.timeline')")
        self.app.wait_until(lambda: self.app.find("timelineRuler").visible, "the timeline")
        self.scrub_to(0.3, 0.0)
        canvas = self.app.find("canvas")
        area = (canvas.x, canvas.y, canvas.x + canvas.w, canvas.y + canvas.h)
        rest = self.picture()
        moved, frame = 0, 0.0
        for part in (0.15, 0.3, 0.45):
            self.scrub_to(frame, part)
            frame = part
            moved = max(moved, self.picture().changed(rest, *area))
        self.assertGreater(moved, 20, "the letters move while the timeline is scrubbed")

        self.undo()
        self.assertEqual("0", self.animators())
        self.scrub_to(0.6, 0.3)
        still = self.picture()
        self.scrub_to(0.3, 0.45)
        self.assertEqual(0, self.picture().changed(still, *area), "the letters stay where they are")

    def test_the_node_panels_menu_adds_a_preset(self):
        self.a_text()
        self.run_line("curvy.commands.run('panels.outline')")   # else the Node panel pushes its own row out of the window
        self.run_line("curvy.commands.run('panels.node')")
        self.app.wait_until(lambda: self.app.find("textAnimate") is not None, "the text section to show")
        self.app.wait_idle()
        self.assertEqual("none", self.app.prop("textAnimators", "text"))
        self.choose_from("textAnimate", "Wave")
        self.app.wait_until(lambda: self.app.prop("textAnimators", "text") == "1 animator", "the panel to say that an animator was added")


if __name__ == "__main__":
    newui_guitest.main()
