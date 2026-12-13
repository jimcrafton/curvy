r"""GUI check of the scrub designer (docs/scrub-designer-plan.md stage 3, WR-27), with real mouse and keyboard.

    python tests\gui\test_curvy_scrubdesigner.py --exe out\build\x64-release\curvy.exe

The designer is a tool window of its own over the main one (as the ring designer), so clicks in it use to_front=False and keys are sent
without touching the foreground. It opens on the stroke (curvyStroke), whose third entry is the width (key W). The test gives the width the
key K, saves, starts the editor again with the same settings folder, rests the pointer on the outline of a line on the canvas and finds K in
the chip: holding K and moving sideways scrubs the line's width.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_canvasselect as canvasselect
import test_curvy_scrub as scrub

VK_BACK = 0x08
VK_RETURN = 0x0D
VK_END = 0x23
VK_DOWN = 0x28
VK_K = 0x4B


class ScrubDesignerGui(canvasselect.CanvasSelectBase):
    rest_on = scrub.Scrub.rest_on
    hold_and_move = scrub.Scrub.hold_and_move
    value = scrub.Scrub.value

    def present(self, name):
        try:
            return self.app.find(name).w > 0
        except newui_guitest.GuiTestError:
            return False

    def run_command(self, words, title):
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette to open")
        self.app.wait_idle()
        self.app.type(words)
        self.app.wait_until(lambda: title in self.app.prop("paletteHint", "text"), "the hint to name " + title)
        self.app.key("enter")
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.app.wait_idle()

    def tap(self, vk):
        self.app._send([self.app._key(vk), self.app._key(vk, up=True)])
        time.sleep(0.1)
        self.app.wait_idle()

    def type_raw(self, text):
        for c in text:
            self.app._send([self.app._key(0, unicode_char=c), self.app._key(0, up=True, unicode_char=c)])
        time.sleep(0.3)
        self.app.wait_idle()

    def chip_keys(self, shape, part):
        self.run_line(f"print('KEYS', ''.join(s['key'] for s in doc.scrubs({shape}, '{part}')))")
        line = [l for l in self.transcript().splitlines() if l.startswith("KEYS")][-1]
        return line[4:].strip()

    def test_a_new_stroke_width_key_is_saved_and_the_canvas_chip_offers_it(self):
        self.focus_canvas()
        self.run_command("design the scrub", "Design the scrub keys")
        self.app.wait_until(lambda: self.present("scrubDesignerCanvas"), "the designer window")
        self.app.wait_idle()
        self.assertIn("stroke", self.app.prop("previewCrumb", "text"), "the designer starts on the stroke")

        listed = self.app.find("entryList")
        self.app.click_at((int(listed.x + listed.w * 0.4), int(listed.y + 8)), to_front=False)
        self.app.wait_until(lambda: "(opacity)" in self.app.prop("entryHeading", "text"), "the first entry to be picked")
        self.tap(VK_DOWN)
        self.tap(VK_DOWN)
        self.app.wait_until(lambda: "(width)" in self.app.prop("entryHeading", "text"), "the width entry to be picked")

        self.app.click_at(self.app.find("entryKey").center, to_front=False)
        self.tap(VK_END)
        self.tap(VK_BACK)
        self.type_raw("K")
        self.tap(VK_RETURN)
        self.app.wait_until(lambda: "not saved" in self.app.prop("saveStatus", "text"), "the change to be in the draft")
        self.assertEqual("K", self.app.text_of("entryKey"))

        self.app.click_at(self.app.find("save").center, to_front=False)
        self.app.wait_until(lambda: self.app.prop("saveStatus", "text") == "Saved", "the save")
        scrub_file = os.path.join(os.path.dirname(self.settings_file), "scrubs.json5")
        self.assertTrue(os.path.exists(scrub_file), "Save writes the user's scrub file")
        with open(scrub_file, encoding="utf-8") as f:
            self.assertIn("K", f.read())

        # Read again: a new start of the editor with the same settings folder, and the line's outline on the canvas.
        self.app.close()
        self.app = self.launch()
        self.addCleanup(self.app.close)
        self.app.wait_idle()
        self.scene()
        keys = self.chip_keys("ln", "outline")
        self.assertIn("K", keys, "the line's outline chip offers the new key")
        self.assertNotIn("W", keys, "and no longer the old one")

        self.app.click_at(self.screen(500, 700))   # empty page: the canvas takes the focus back from the console
        self.app.wait_idle()
        start = self.rest_on(250, 500)
        self.hold_and_move(VK_K, start, 50)
        self.assertGreater(self.value("ln", "outline", "K"), 4.5, "holding K scrubbed the width")


if __name__ == "__main__":
    newui_guitest.main()
