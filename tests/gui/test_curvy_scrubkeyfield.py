r"""GUI check of a shape's own scrub key from the Node panel (docs/scrub-designer-plan.md stage 4, WR-28), with real mouse and keyboard.

    python tests\gui\test_curvy_scrubkeyfield.py --exe out\build\x64-release\curvy.exe

The scene is test_curvy_canvasselect.py's (e1 a red circle at 150, 150). The fill node of e1 is selected; the Node panel's colour row has a key field
at its right end. Typing S there and Enter gives that one fill its own saturation key: the chip on e1's fill then offers S, and holding S and moving
left lowers the red's saturation.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_canvasselect as canvasselect
import test_curvy_scrub as scrub

VK_RETURN = 0x0D
VK_S = 0x53


class ScrubKeyField(canvasselect.CanvasSelectBase):
    # The scene's settings start the Node panel collapsed (its rows then have no width); here it is open and the script editor is collapsed instead.
    SCRIPT_PANELS_SETTINGS = ("{ " + canvasselect.CanvasSelectBase.TALL_WINDOW + "panels: { pyconsole: {}, node: {}, pyeditor: { collapsed: true }, "
                              "document: { collapsed: true }, transform: { collapsed: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                              "assets: { collapsed: true }, outline: { hidden: true } } }")
    rest_on = scrub.Scrub.rest_on
    hold_and_move = scrub.Scrub.hold_and_move
    value = scrub.Scrub.value

    def tap(self, vk):
        self.app._send([self.app._key(vk), self.app._key(vk, up=True)])
        time.sleep(0.1)
        self.app.wait_idle()

    def type_raw(self, text):
        for c in text:
            self.app._send([self.app._key(0, unicode_char=c), self.app._key(0, up=True, unicode_char=c)])
        time.sleep(0.3)
        self.app.wait_idle()

    def printed(self, line, prefix):
        self.run_line(line)
        return [l for l in self.transcript().splitlines() if l.startswith(prefix)][-1][len(prefix):].strip()

    def row_of(self, caption):
        for i in range(40):
            try:
                if self.app.prop("nodeCaption%d" % i, "text") == caption:
                    return i
            except newui_guitest.GuiTestError:
                break
        self.fail("no Node panel row " + caption)

    def test_a_key_typed_in_a_colour_rows_field_scrubs_that_shapes_colour(self):
        self.scene()
        self.run_line("selection.set(e1)")
        self.run_line("selection.set(selection.fill)")
        self.app.wait_idle()
        row = self.row_of("color")
        key_field = "nodeScrubKey%d" % row
        self.app.wait_until(lambda: self.app.find(key_field).w > 0, "the colour row's key field")
        self.assertEqual("", self.app.text_of(key_field))

        self.app.click_at(self.app.find(key_field).center)
        self.app.wait_idle()
        self.type_raw("s")
        self.tap(VK_RETURN)
        self.app.wait_until(lambda: self.app.text_of(key_field) == "S", "the field to show the stored key")
        self.assertEqual("'S'", self.printed("print('OWN', repr(doc.scrub_keys(e1, 'color')))", "OWN"))
        self.assertIn("S", self.printed("print('KEYS', ''.join(s['key'] for s in doc.scrubs(e1, 'fill')))", "KEYS"),
                      "the fill's chip offers the shape's own key")

        self.app.click_at(self.screen(500, 700))   # empty page: the canvas takes the focus back
        self.app.wait_idle()
        start = self.rest_on(150, 150)
        self.hold_and_move(VK_S, start, -50)
        self.assertLess(self.value("e1", "fill", "S"), 99.0, "holding S lowered the saturation")


if __name__ == "__main__":
    newui_guitest.main()
