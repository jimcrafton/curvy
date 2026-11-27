r"""GUI check of publishing an input asset from the library graph's banner and of ramps on assets and in wrangle code, with the real mouse,
keyboard and synthetic pen: a ramp edited inside the Speed to width asset marks it unpublished, new strokes keep the published curve until the
banner's Publish button is pressed, and "update strokes" brings the older strokes along.

    python D:\code\curvy\tests\gui\test_curvy_librarypublish.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

The library graph draws its own boxes, so they are found relative to the middle of the graph view: it opens fitted on the asset's subnet, and
inside the subnet the "speed" remap is the right-hand box of the three.
"""
import os
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
import test_curvy_inputassets as inputassets
import test_curvy_peninput as peninput
from curvyCase import CurvyCase
from test_curvy_keyboard import KeyboardCase

SPEED_BOX = (209, 8)                    # the "speed" box from the middle of the graph view, inside the subnet
FULL_WIDTH = "0 1 linear, 1 1 linear"   # the asset's curve thins a fast stroke; this one keeps it at full width


class LibraryPublishCase(KeyboardCase):
    dock_width = 380                    # wide enough for every control of a ramp row

    def setUp(self):
        self.make_settings_file("{ window: { x: 40, y: 40, width: 1360, height: 980 }, docks: { right: { size: %d } }, "
                                "panels: { pyconsole: { userBodyHeight: 120 }, node: {}, pyeditor: { collapsed: true }, document: { collapsed: true }, "
                                "transform: { collapsed: true }, toolOptions: { hidden: true }, select: { hidden: true }, assets: { collapsed: true } } }"
                                % self.dock_width)
        CurvyCase.setUp(self)
        self.open_document()

    open_card = inputassets.InputAssetsGui.open_card
    close_card = inputassets.InputAssetsGui.close_card
    click_edit = inputassets.InputAssetsGui.click_edit
    run_command = inputassets.InputAssetsGui.run_command
    choose = peninput.PenInputGui.choose
    draw = peninput.PenInputGui.draw
    thickness = peninput.PenInputGui.thickness
    points_now = peninput.PenInputGui.points_now

    def unpublished(self):
        return self.app.prop("libraryUnpublished", "text")

    def publish_enabled(self):
        return str(self.app.prop("libraryPublishButton", "enabled")).lower() in ("true", "1")

    def open_library(self):
        self.keys_to_the_canvas()
        self.open_card()
        self.click_edit()
        self.expect_hint("Speed to width (subnet)")
        self.app.wait_until(lambda: self.app.find("libraryPublishButton").w > 0, "the library banner")
        self.app.wait_idle()

    def select_speed_node(self):
        nodes = self.app.find("graphNodes")
        self.app.double_click(nodes.center)
        self.expect_hint("Graph: inside")
        self.app.click_at((nodes.center[0] + SPEED_BOX[0], nodes.center[1] + SPEED_BOX[1]))
        self.app.wait_until(lambda: self.present("nodeRampThumb0"), "the speed node's ramp row")
        self.app.wait_idle()

    def set_ramp(self, text):
        self.app.click("nodeRampThumb0")
        self.app.wait_until(lambda: self.app.find("rampEditor").visible and self.app.find("rampText").w > 0, "the ramp card")
        self.app.wait_idle()
        self.app.click("rampText")
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()
        self.app.click("rampClose")
        self.app.wait_until(lambda: not self.app.find("rampEditor").visible, "the card to close")

    def back_to_document(self):
        self.app.click("libraryBackLink")
        self.app.wait_until(lambda: not self.app.find("libraryBanner").visible, "the library to close")
        self.app.wait_idle()
        if self.app.find("canvas").w <= 0 or self.app.find("graphNodes").visible:
            self.app.click("graphToggle")
            self.app.wait_idle()

    def fast_stroke(self):
        """Draws a fast pen stroke with the Freehand tool and gives (the point index it starts at, its thickness at the middle)."""
        before = self.points_now()
        self.keys_to_the_canvas()
        self.app.key("b")
        self.draw(lambda i, n: 0.7, 0.08)
        return before, self.thickness(before)[1]

    def keys_to_the_canvas(self):
        """A measurement leaves the keys in the console. A click on the canvas would add a dot while a drawing tool is current; showing and
        hiding the graph gives the canvas the keys without a press on it."""
        self.app.click("graphToggle")
        self.app.wait_idle()
        self.app.click("graphToggle")
        self.app.wait_idle()


class BannerPublish(LibraryPublishCase):
    def test_a_ramp_edit_marks_the_asset_unpublished_and_the_banner_button_publishes_it(self):
        self.choose(peninput.SPEED)
        self.open_library()
        self.assertIn("is published", self.unpublished())
        self.assertFalse(self.publish_enabled(), "nothing to publish yet")

        self.select_speed_node()
        self.set_ramp(FULL_WIDTH)
        self.app.wait_until(lambda: "unpublished changes" in self.unpublished(), "the banner to mark the change")
        self.assertTrue(self.publish_enabled())

        self.app.click("libraryPublishButton")
        self.app.wait_until(lambda: "is published" in self.unpublished(), "the banner to say published")
        self.assertFalse(self.publish_enabled())
        self.assertTrue(self.hint_keys().startswith("Published inputSpeedToWidth"), self.hint_keys())

    def edit_the_ramp(self):
        self.open_library()
        self.select_speed_node()
        self.set_ramp(FULL_WIDTH)

    def publish_with_the_button(self):
        self.app.wait_until(self.publish_enabled, "the Publish button")
        self.app.click("libraryPublishButton")
        self.app.wait_until(lambda: "is published" in self.unpublished(), "the banner to say published")

    def test_a_ramp_edit_reaches_new_strokes_only_after_publish(self):
        self.choose(peninput.SPEED)
        shipped = self.fast_stroke()[1]

        self.edit_the_ramp()
        self.back_to_document()
        unpublished = self.fast_stroke()[1]
        self.assertLess(unpublished, shipped * 1.3, "an unpublished edit changes no stroke")

        self.open_library()
        self.select_speed_node()
        self.publish_with_the_button()
        self.back_to_document()
        published = self.fast_stroke()[1]
        print("new fast stroke: shipped %.2f, edited but unpublished %.2f, published %.2f" % (shipped, unpublished, published))
        self.assertGreater(published, shipped * 1.5, "a new stroke follows the published curve")

    def test_an_old_stroke_changes_only_when_it_is_updated(self):
        self.choose(peninput.SPEED)
        start, shipped = self.fast_stroke()

        self.edit_the_ramp()
        self.publish_with_the_button()
        self.back_to_document()
        waiting = self.thickness(start)[1]
        self.assertAlmostEqual(shipped, waiting, delta=shipped * 0.2, msg="publishing alone leaves the old stroke")

        self.open_library()
        self.run_command("update strokes made", "Update strokes")
        self.expect_hint("1 strokes updated")
        self.back_to_document()
        updated = self.thickness(start)[1]
        print("old fast stroke: drawn %.2f, after publish %.2f, after update %.2f" % (shipped, waiting, updated))
        self.assertGreater(updated, shipped * 1.5, "the update brings the old stroke to the published curve")

    def test_promote_puts_the_ramp_on_the_subnet(self):
        self.choose(peninput.SPEED)
        self.open_library()
        self.select_speed_node()
        self.app.wait_until(lambda: self.app.find("nodeRampPromote0").visible, "the Promote button")
        self.app.click("nodeRampPromote0")
        self.app.wait_until(lambda: not self.app.find("nodeRampPromote0").visible, "the button to go once the ramp is promoted")
        self.app.wait_until(lambda: "unpublished changes" in self.unpublished(), "the banner to mark the change")
        self.app.key("backspace")
        self.app.wait_idle()
        self.app.click_at(self.app.find("graphNodes").center)
        self.app.wait_until(lambda: self.present("nodeRampThumb0"), "the subnet's own ramp row")


class NarrowDock(LibraryPublishCase):
    dock_width = 268                    # the width the dock opens with

    def test_the_promote_button_is_inside_the_node_panel_at_the_default_width(self):
        self.choose(peninput.SPEED)
        self.open_library()
        self.select_speed_node()
        self.app.wait_until(lambda: self.app.find("nodeRampPromote0").visible, "the Promote button")
        button, panel = self.app.find("nodeRampPromote0"), self.app.find("rightArea")
        self.assertLessEqual(button.x + button.w, panel.x + panel.w, "Promote %r is cut off by the dock %r" % (button, panel))


class WrangleRamp(LibraryPublishCase):
    """The dock is wider than it opens, as in the rest of this file."""

    def toggle_console(self):
        panel = self.app.find("pyconsole")
        self.app.click_at((int(panel.x + 14), int(panel.y + 12)))   # the caret at the left of its title bar
        self.app.wait_idle()

    def type_in_a_new_wrangle(self, lines):
        self.run_line("w = doc.add_node('wrangle', 'bend'); c = doc.add_node('circle', 'ring'); doc.connect(c, w); doc.selection.set(w)")
        self.app.wait_until(lambda: self.app.find("wrangleCodeToggle").w > 0, "the Code row")
        self.toggle_console()                                       # it makes room for the editor
        self.app.click("wrangleCodeToggle")
        self.app.wait_until(lambda: self.app.find("wrangleEditorText").w > 0, "the editor")
        self.app.wait_idle()
        self.app.click("wrangleEditorText")
        for i, line in enumerate(lines):
            if i:
                self.app.key("enter")
            self.app.type(line)

    def committed(self):
        self.toggle_console()
        self.run_line("print('CODE', repr(w.code))")
        return [l for l in self.transcript().splitlines() if l.startswith("CODE ")][-1]

    def test_a_ramp_declared_in_wrangle_code_gets_a_row(self):
        self.type_in_a_new_wrangle(['| profile = ramp("0 1, 1 1") |', "y = y * profile(0.5);"])
        self.app.key("ctrl+enter")
        self.app.wait_idle()
        self.app.wait_until(lambda: self.present("nodeRampThumb0"), "the declared ramp to get a row")
        self.assertEqual("profile", self.app.prop("nodeCaption0", "text"))
        self.assertIn("profile(0.5)", self.committed())

    def test_the_commit_button_commits_at_the_first_click(self):
        self.type_in_a_new_wrangle(["y = y * 0.5;"])
        self.app.click("wrangleCommit")
        self.app.wait_idle()
        self.assertIn("y * 0.5", self.committed(), "one click on Commit")


if __name__ == "__main__":
    newui_guitest.main()
