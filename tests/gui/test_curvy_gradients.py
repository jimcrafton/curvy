r"""GUI check of gradients in the Node panel (docs/gradients-plan.md, PN-11), with the real keyboard and mouse.

    python tests\gui\test_curvy_gradients.py --exe out\build\x64-release\curvy.exe

A rectangle's Fill node is selected from the Python console; then the paint kind is chosen, and stops are added, dragged and removed on the bar.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from curvyCase import CurvyCase
import newui_guitest


class GradientsGui(CurvyCase):
    def setUp(self):
        self.make_settings_file("{ panels: { pyconsole: { userBodyHeight: 120 }, node: {}, pyeditor: { collapsed: true }, document: { collapsed: true }, "
                                "transform: { collapsed: true }, toolOptions: { hidden: true }, select: { hidden: true }, assets: { collapsed: true }, outline: { hidden: true } } }")
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.run_line("s = (doc.layers[0] if doc.layers else doc.add_layer('A')).add_rect(150, 200, 300, 300, fill=(0, 0, 0, 1)); f = doc.fill_of(s); doc.selection.set(f.node)")
        self.app.wait_until(lambda: self.app.find("gradientKind").visible, "the paint row")
        self.app.wait_idle()

    def run_line(self, text):
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.app.key("enter")
        self.wait_script_done()

    def read(self, expression):
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.app.text_of("pyConsoleOutput").splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.app.text_of("pyConsoleOutput"))
        return found[-1][4:]

    def undo(self):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def choose_linear(self):
        self.app.click("gradientKind")
        self.app.key("down")
        self.app.key("enter")
        self.app.wait_idle()
        self.app.wait_until(lambda: self.app.find("gradientBar").visible, "the gradient bar")

    def offsets(self):
        return self.read("[round(s.offset, 1) for s in f.gradient.stops]")

    def on_bar(self, offset):
        """A point of the bar above the markers."""
        bar = self.app.find("gradientBar")
        return (int(bar.x + 6 + (bar.w - 12) * offset), int(bar.y + 8))

    def marker(self, offset):
        bar = self.app.find("gradientBar")
        return (self.on_bar(offset)[0], int(bar.y + bar.h - 8))

    def test_linear_is_chosen_and_a_stop_is_added_dragged_and_undone(self):
        self.assertEqual("None", self.read("f.gradient"))
        self.choose_linear()
        self.assertEqual("linear", self.read("f.gradient.kind"))
        self.assertEqual("[0.0, 1.0]", self.offsets())
        self.app.click_at(self.on_bar(0.5))
        self.app.wait_idle()
        self.assertEqual("[0.0, 0.5, 1.0]", self.offsets())
        self.app.drag(self.marker(0.5), self.marker(0.8), steps=8)
        self.app.wait_idle()
        self.assertEqual("[0.0, 0.8, 1.0]", self.offsets())
        self.undo()
        self.assertEqual("[0.0, 0.5, 1.0]", self.offsets())
        self.undo()
        self.assertEqual("[0.0, 1.0]", self.offsets())
        self.undo()
        self.assertEqual("None", self.read("f.gradient"))

    def test_a_stop_dragged_off_the_bar_or_deleted_goes(self):
        self.choose_linear()
        self.app.click_at(self.on_bar(0.3))
        self.app.wait_idle()
        self.app.click_at(self.on_bar(0.6))
        self.app.wait_idle()
        self.assertEqual("[0.0, 0.3, 0.6, 1.0]", self.offsets())
        start = self.marker(0.3)
        self.app.drag(start, (start[0], start[1] + 90), steps=8)
        self.app.wait_idle()
        self.assertEqual("[0.0, 0.6, 1.0]", self.offsets())
        self.app.click_at(self.marker(0.6))
        self.app.key("delete")
        self.app.wait_idle()
        self.assertEqual("[0.0, 1.0]", self.offsets())

    def test_a_stops_colour_is_typed(self):
        self.choose_linear()
        self.app.click("gradientStopColor")
        self.app.key("ctrl+a")
        self.app.type("#FF0000")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual("(1.0, 0.0, 0.0, 1.0)", self.read("f.gradient.stops[0].color"))


if __name__ == "__main__":
    newui_guitest.main()
