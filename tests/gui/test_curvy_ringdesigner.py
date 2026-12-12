r"""GUI check of the ring designer (docs/ring-menu-designer-plan.md stage 3), with real mouse and keyboard.

    python tests\gui\test_curvy_ringdesigner.py --exe out\build\x64-release\curvy.exe

The designer is a tool window of its own over the main one (like the graph's Data window). The driver's typing brings the main window to the
front, which would take the keyboard back from it, so clicks in it use to_front=False and characters are sent without touching the foreground.
It opens on the first ring of the file, the New ring, whose slot 3 (Square, key 4) is turned to the bottom. The test drags "Show / hide
rulers" from the command list onto that slot, saves, starts the editor again and opens the New ring on the canvas: key 4 now toggles the
rulers instead of starting a square document.
"""
import ctypes
import os
import sys
import time
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase

RING_RADIUS = 118                                                  # radiallayout::ringRadius


class RingDesignerGui(CurvyCase):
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

    def open_designer(self):
        self.focus_canvas()
        self.run_command("design the ring", "Design the ring menus")
        self.app.wait_until(lambda: self.present("ringDesignerPreview"), "the designer window")
        self.app.wait_idle()

    def type_raw(self, text):
        for c in text:
            self.app._send([self.app._key(0, unicode_char=c), self.app._key(0, up=True, unicode_char=c)])
        time.sleep(0.3)
        self.app.wait_idle()

    def bottom_slot(self):
        preview = self.app.find("ringDesignerPreview")
        cx, cy = preview.center
        return (int(cx), int(cy + RING_RADIUS))

    def settings_dir(self):
        return os.path.dirname(self.settings_file)

    def test_a_command_dragged_into_a_slot_is_saved_and_the_ring_on_the_canvas_runs_it(self):
        self.open_designer()
        self.assertIn("ring.new", self.app.prop("previewCrumb", "text"), "the designer starts on the first ring")

        self.app.click_at(self.app.find("commandSearch").center, to_front=False)
        self.type_raw("hide rulers")
        listed = self.app.find("commandList")
        first_row = (int(listed.x + listed.w * 0.4), int(listed.y + 8))
        self.app.drag(first_row, self.bottom_slot(), steps=16)
        self.app.wait_until(lambda: self.app.text_of("slotCommand") == "view.toggleRulers", "the slot to take the dragged command")
        self.assertEqual("4", self.app.text_of("slotKey"), "the slot keeps its key")
        self.assertEqual("Not saved", self.app.prop("saveStatus", "text"))

        preview = self.app.find("ringDesignerPreview")
        self.app.drag(self.bottom_slot(), (int(preview.x + 12), int(preview.y + 12)), steps=12)
        self.app.wait_until(lambda: self.app.text_of("slotCommand") == "", "the slot dragged out of the ring to become a gap")
        self.app.click_at(self.app.find("designerUndo").center, to_front=False)
        self.app.wait_until(lambda: self.app.text_of("slotCommand") == "view.toggleRulers", "Undo to bring the slot back")

        time.sleep(ctypes.windll.user32.GetDoubleClickTime() / 1000.0 + 0.1)   # a second click on the same button would be a double click
        self.app.click_at(self.app.find("designerUndo").center, to_front=False)
        self.app.wait_until(lambda: self.app.text_of("slotCommand") == "new.square", "Undo to put the shipped slot back")
        self.app.click_at(self.app.find("designerRedo").center, to_front=False)
        self.app.wait_until(lambda: self.app.text_of("slotCommand") == "view.toggleRulers", "Redo to put it in again")

        self.app.click_at(self.app.find("save").center, to_front=False)
        self.app.wait_until(lambda: self.app.prop("saveStatus", "text") == "Saved", "the save")
        ring_file = os.path.join(self.settings_dir(), "rings.json5")
        self.assertTrue(os.path.exists(ring_file), "Save writes the user's ring file")
        with open(ring_file, encoding="utf-8") as f:
            self.assertIn("view.toggleRulers", f.read())

        # Read again: a new start of the editor with the same settings folder, and the New ring opened on the canvas.
        self.app.close()
        self.app = self.launch()
        self.addCleanup(self.app.close)
        self.app.wait_idle()
        self.focus_canvas()
        self.tap_space()
        self.assertEqual("Ring: New", self.hint_keys())
        self.app.key("4")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.assertIn(self.hint_keys(), ("Rulers shown", "Rulers hidden"), "key 4 ran the command put in the slot")
        self.assertNotEqual("Select", self.hint_tool(), "no square document was started")


if __name__ == "__main__":
    newui_guitest.main()
