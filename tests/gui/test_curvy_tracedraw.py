r"""GUI check of the Trace ring's drawing tools (ellipse, polyline, curve, arc, dimension) and of the trace look in Settings > Drawing, with
the real mouse and keyboard.

    python tests\gui\test_curvy_tracedraw.py --exe out\build\x64-release\curvy.exe

Click points come from document coordinates; the shapes are read back through the console. Snapping stays on, so the points are far apart.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_traceshift as traceshift


class TraceDrawCase(traceshift.TraceShiftGui):
    """The page, console and tool choosing of the Shift suite, without its tests."""
    test_a_shift_polyline_point_snaps_where_the_ray_meets_another_line = None
    test_a_shift_rectangle_corner_snaps_where_the_diagonal_meets_another_line = None

    def present(self, name):
        try:
            return self.app.find(name).w > 0
        except newui_guitest.GuiTestError:
            return False

    def click_page(self, *points):
        for x, y in points:
            self.app.click_at(self.screen(x, y))

    def items(self):
        return eval(self.read("[(i.kind, round(i.x), round(i.y), round(i.width), round(i.height)) for i in doc.trace_items]"))

    def assert_item(self, expected, actual, tolerance=4):
        self.assertEqual(expected[0], actual[0], actual)
        for want, got in zip(expected[1:], actual[1:]):
            self.assertAlmostEqual(want, got, delta=tolerance, msg="%r, wanted %r" % (actual, expected))


class DrawingTools(TraceDrawCase):
    def focus_canvas_clear_of_shapes(self):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + 40))

    def test_a_drag_with_the_ellipse_tool_draws_an_ellipse_and_one_undo_takes_it_back(self):
        self.choose_trace_tool("e")
        self.app.drag(self.screen(100, 120), self.screen(400, 320), steps=8)
        found = self.items()
        self.assertEqual(1, len(found), found)
        self.assert_item(("ellipse", 100, 120, 300, 200), found[0])
        self.app.click_at((self.app.find("canvas").x + 40, self.app.find("canvas").y + 40))
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual([], self.items())

    def test_clicks_and_enter_draw_a_polyline(self):
        self.choose_trace_tool("p")
        self.click_page((100, 100), (400, 150), (200, 450))
        self.app.key("enter")
        found = self.items()
        self.assertEqual(1, len(found), found)
        self.assert_item(("polyline", 100, 100, 300, 350), found[0])
        self.assertEqual("3", self.read("len(doc.trace_items[0].points)"))

    def test_clicks_and_enter_draw_a_curve(self):
        self.choose_trace_tool("c")
        self.click_page((100, 400), (300, 150), (500, 400))
        self.app.key("enter")
        found = self.items()
        self.assertEqual(["curve"], [i[0] for i in found], found)
        self.assertEqual("3", self.read("len(doc.trace_items[0].points)"))

    def test_escape_drops_a_polyline_that_is_being_drawn(self):
        self.choose_trace_tool("p")
        self.click_page((100, 100), (400, 150))
        self.app.key("escape")
        self.app.wait_idle()
        self.assertEqual([], self.items())

    def test_three_clicks_draw_an_arc_through_the_middle_one(self):
        self.choose_trace_tool("a")
        self.click_page((100, 300), (250, 150), (400, 300))
        found = self.items()
        self.assertEqual(["arc"], [i[0] for i in found], found)
        self.assert_item(("arc", 100, 150, 300, 150), found[0])

    def test_the_dimension_tool_labels_a_shape_and_a_typed_figure_resizes_it(self):
        self.choose_trace_tool("r")
        self.app.drag(self.screen(150, 200), self.screen(400, 350), steps=8)
        drawn = self.items()
        self.assertEqual(["rect"], [i[0] for i in drawn])
        self.drawn = drawn[0]
        self.focus_canvas_clear_of_shapes()
        self.app.key("m")
        self.app.wait_idle()
        self.click_page((150, 275))                                # on the rectangle's left side
        self.app.wait_idle()
        _, x, y, width, height = self.drawn
        self.app.double_click(self.screen(x + width / 2, y + height))   # the width label sits on the middle of the bottom side
        self.app.wait_until(lambda: self.present("traceDimensionField"), "the field over the width label")
        self.app.key("ctrl+a")
        self.app.type("300")
        self.app.key("enter")
        self.app.wait_idle()
        changed = self.items()[0]
        self.assertEqual(300, changed[3], changed)
        self.assertAlmostEqual(height, changed[4], delta=1, msg="the height stays")

    def open_the_sweep_field(self):
        self.choose_trace_tool("a")
        self.click_page((100, 300), (250, 150), (400, 300))       # the upper half of a circle round (250, 300), radius 150
        self.focus_canvas_clear_of_shapes()
        self.app.key("m")
        self.app.wait_idle()
        self.click_page((144, 194))                                # on the arc, 45 degrees up from its left end
        self.app.wait_idle()
        self.app.double_click(self.screen(250, 150))               # the sweep label sits on the middle of the arc
        self.app.wait_until(lambda: self.present("traceDimensionField"), "the field over the sweep label")

    def test_an_alt_code_on_the_number_pad_types_its_character(self):
        self.open_the_sweep_field()
        alt, numpad0 = 0x12, 0x60
        # 0176 and 0128 are code page 1252 (the ANSI code page of an English or Western European Windows); 7 is code page 437.
        for code, character in (("65", "A"), ("0176", "\N{DEGREE SIGN}"), ("0128", "\N{EURO SIGN}"), ("7", "\N{BULLET}")):
            self.app.key("ctrl+a")
            self.app.type("x")
            keys = [self.app._key(alt)]
            for digit in code:
                keys += [self.app._key(numpad0 + int(digit)), self.app._key(numpad0 + int(digit), up=True)]
            self.app._send(keys + [self.app._key(alt, up=True)])
            self.app.wait_idle()
            self.assertEqual("x" + character, self.app.text_of("traceDimensionField"), "Alt+" + code)

    def test_an_arcs_sweep_shows_degrees_and_takes_a_typed_degree_sign(self):
        self.choose_trace_tool("a")
        self.click_page((100, 300), (250, 150), (400, 300))       # the upper half of a circle round (250, 300), radius 150
        self.assertEqual(["arc"], [i[0] for i in self.items()])
        self.focus_canvas_clear_of_shapes()
        self.app.key("m")
        self.app.wait_idle()
        self.click_page((144, 194))                                # on the arc, 45 degrees up from its left end
        self.app.wait_idle()
        self.app.double_click(self.screen(250, 150))               # the sweep label sits on the middle of the arc
        self.app.wait_until(lambda: self.present("traceDimensionField"), "the field over the sweep label")
        shown = self.app.text_of("traceDimensionField")
        self.assertRegex(shown, "^1[78]\\d(\\.\\d+)?\N{DEGREE SIGN}$", "about 180, with the degree sign")
        self.app.key("ctrl+a")
        self.app.type("90\N{DEGREE SIGN}")
        self.app.key("enter")
        self.app.wait_idle()
        changed = self.items()[0]
        self.assert_item(("arc", 100, 150, 150, 150), changed)


class TraceLookSettings(TraceDrawCase):
    GREEN = (0, 255, 0)

    def open_settings_drawing_page(self):
        self.focus_clear()
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette")
        self.app.wait_idle()
        self.app.type("settings")
        self.app.wait_until(lambda: "Settings" in self.app.prop("paletteHint", "text"), "the palette to name Settings")
        self.app.key("enter")
        self.app.wait_until(lambda: self.present("settingsOk"), "the Settings dialog")
        self.app.click("navDrawing")
        self.app.wait_idle()

    def focus_clear(self):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + 40))

    def type_colour(self, field, text):
        self.app.click(field)
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def line_pixel(self):
        """The colour of the trace line near its middle: the least white of the pixels across it."""
        shot = self.app.screenshot()                              # its pixels are asked for in screen points
        x, y = self.screen(300, 400)
        across = [shot.pixel(x, y + d) for d in range(-6, 7)]
        return min(across, key=sum)

    def add_line(self):
        self.run_line("doc.add_trace_item(curvy.TraceItem.line(100, 400, 500, 400))")
        self.app.wait_idle()

    def test_a_new_line_colour_shows_on_the_canvas_and_is_saved_with_ok(self):
        self.add_line()
        before = self.line_pixel()
        self.open_settings_drawing_page()
        self.type_colour("traceLineHex", "#00FF00")
        self.app.click("settingsOk")
        self.app.wait_until(lambda: not self.present("settingsOk"), "the dialog to close")
        self.app.wait_idle()
        after = self.line_pixel()
        print("line pixel %r -> %r" % (before, after))
        self.assertGreater(after[1] - max(after[0], after[2]), 80, "the line is green now")
        with open(self.settings_file) as f:
            self.assertRegex(f.read().upper(), r'TRACELINECOLOR:\s*"#00FF00')

    def test_cancel_puts_the_line_colour_back(self):
        self.add_line()
        before = self.line_pixel()
        self.open_settings_drawing_page()
        self.type_colour("traceLineHex", "#00FF00")
        self.app.click("settingsCancel")
        self.app.wait_until(lambda: not self.present("settingsOk"), "the dialog to close")
        self.app.wait_idle()
        self.assertEqual(before, self.line_pixel())

    def test_the_guide_and_snap_marker_values_are_saved(self):
        self.open_settings_drawing_page()
        self.type_colour("traceGuideHex", "#112233")
        self.type_colour("snapMarkerHex", "#445566")
        self.type_colour("snapMarkerSize", "9")
        self.app.click("settingsOk")
        self.app.wait_until(lambda: not self.present("settingsOk"), "the dialog to close")
        with open(self.settings_file) as f:
            saved = f.read().upper()
        self.assertRegex(saved, r'TRACEGUIDECOLOR:\s*"#112233')
        self.assertRegex(saved, r'SNAPMARKERCOLOR:\s*"#445566')
        self.assertRegex(saved, r"SNAPMARKERSIZE:\s*9\b")


if __name__ == "__main__":
    newui_guitest.main()
