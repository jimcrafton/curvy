r"""GUI check of AN-22's Copy reference / Paste reference in the Node panel, with the real mouse and the system clipboard: a right-click on
a circle's radius field offers Copy reference; on another circle's (in another layer, inside a group) Paste reference sets its radius to
read the first one's, relative from the pasting node, and the field shows the expression; Ctrl+Z takes it back as one step. Paste
reference (absolute) writes the path from the root.

    python tests\gui\test_curvy_references.py --exe out\build\x64-release\curvy.exe

The circles are made and the expected paths read through the console (doc.reference). The test overwrites the system clipboard.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase
from test_curvy_keyboard import KeyboardCase
from test_curvy_palettes import pick_from_popup, popup_labels


class References(KeyboardCase):
    def setUp(self):
        self.make_settings_file("{ " + CurvyCase.TALL_WINDOW + "panels: { node: {}, outline: { hidden: true }, pyconsole: {}, "
                                "pyeditor: { hidden: true }, document: { hidden: true }, transform: { hidden: true }, toolOptions: { hidden: true }, "
                                "select: { hidden: true }, assets: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, "
                                "preview: { hidden: true }, xsheet: { hidden: true } } }")
        CurvyCase.setUp(self)
        self.open_document()
        self.run_line("la = doc.add_layer('A'); fa = la.add_circle(150, 150, 40)")
        self.run_line("lb = doc.add_layer('B'); g = lb.add_group('G'); fb = g.add_circle(400, 400, 20)")
        self.run_line("sa = doc.shape_node(fa); sb = doc.shape_node(fb)")

    def row_of(self, caption):
        for i in range(40):
            try:
                if self.app.prop("nodeCaption%d" % i, "text").lower() == caption:
                    return i
            except newui_guitest.GuiTestError:
                break
        self.fail("no Node panel row " + caption)

    def show(self, shape):
        self.run_line("selection.set(%s)" % shape)
        row = self.row_of("radius")
        field = "nodeField%d" % row
        self.app.wait_until(lambda: self.app.find(field).w > 0, "the radius field")
        return field

    def right_click(self, field):
        box = self.app.find(field)
        self.app.click_at((box.x + box.w // 2, box.y + box.h // 2), button="right", settle=False)

    def test_copy_and_paste_a_reference_between_layers_and_groups(self):
        field = self.show("sa")
        self.right_click(field)
        labels = popup_labels(self)
        self.assertIn("Copy reference", labels)
        self.assertIn("Paste reference (absolute)", labels)
        pick_from_popup(self, "Copy reference")
        self.app.wait_idle()

        relative = self.read("doc.reference(sa, 'radius', relative_to=sb)")
        absolute = self.read("doc.reference(sa, 'radius')")
        self.assertTrue(relative.startswith('ch("../'), relative)

        field = self.show("sb")
        self.right_click(field)
        self.assertTrue(popup_labels(self)["Paste reference"], "the clipboard holds a reference")
        pick_from_popup(self, "Paste reference")
        self.app.wait_idle()
        self.assertEqual(relative, self.app.prop(field, "text"), "the field shows the expression")
        self.assertEqual("40.0", self.read("'%.1f' % sb['radius']"))

        self.focus_canvas()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("20.0", self.read("'%.1f' % sb['radius']"), "one undo takes the paste back")

        field = self.show("sb")
        self.right_click(field)
        pick_from_popup(self, "Paste reference (absolute)")
        self.app.wait_idle()
        self.assertEqual(absolute, self.app.prop(field, "text"))


if __name__ == "__main__":
    newui_guitest.main()
