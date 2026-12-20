r"""GUI check of the animation layers (AN-19, layout C), with real mouse and keyboard.

    python tests\gui\test_curvy_animlayers.py --exe out\build\x64-release\curvy.exe

The Anim Layers panel's + adds a layer, which becomes active: the timeline bar's chooser and the hint bar name it. With Auto-key on, Move X
typed into the Transform panel at frames 0 and 10 keys the layer, and the timeline gets a row for it in the layer's colour. The row's mode
drop-down and weight field change the layer; M mutes it (the timeline row is dimmed); L locks it, and a typed value is refused with the
reason in the hint bar. Merge down folds it into the Base, and Ctrl+Z undoes each step in turn. The chooser opens the same list as a popup
above it: a click on the Base row makes it active and closes the popup, Esc closes it too. The document is read through the console panel.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase

XF = "doc.transform_target(doc.layers[0].items[0], 'object')['node']"


class AnimLayersGui(CurvyCase):
    SETTINGS = ("{ " + CurvyCase.TALL_WINDOW + "panels: { animLayers: {}, pyconsole: {}, transform: {}, pyeditor: { hidden: true }, "
                "document: { collapsed: true }, node: { collapsed: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                "assets: { hidden: true }, outline: { hidden: true }, timeline: { hidden: true }, activity: { hidden: true }, "
                "preview: { hidden: true }, xsheet: { hidden: true } } }")

    def setUp(self):
        self.make_settings_file(self.SETTINGS)
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.toggle_timeline()
        self.app.wait_until(lambda: self.app.find("bottomArea").visible, "the timeline")
        self.run_line("(doc.layers[0] if doc.layers else doc.add_layer('A')).add_circle(200, 200, 40); doc.select_where(type='circle')")
        self.app.wait_until(lambda: self.app.find("objectXform_tx").w > 0, "the Transform panel's Object page")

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

    def type_into(self, name, text):
        field = self.app.find(name)
        self.app.click_at((field.x + field.w - 4, field.y + field.h // 2))
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def layer_count(self):
        return int(self.read("len(doc.anim_layers)"))

    def layer_keys(self):
        return int(self.read("len(doc.keys(%s, 'tx', layer='Layer'))" % XF))

    def layer_field(self, field):
        return self.read("doc.anim_layers[0]['%s']" % field)

    def undo(self):
        self.focus_canvas()
        self.app.key("ctrl+z")
        self.app.wait_idle()

    def add_layer(self):
        self.app.click("animLayersAdd")
        self.app.wait_until(lambda: "Layer" in self.app.prop("timelineLayer", "text"), "the chooser to name the new layer")

    def test_a_layer_is_keyed_changed_muted_locked_merged_and_each_step_undone(self):
        self.add_layer()
        self.assertEqual(1, self.layer_count())
        self.assertIn("Keying Layer", self.app.prop("hintInfo", "text"))

        # The Frame range panel's toggle has the bar button's name too (found first), so auto-key goes on through the console.
        self.run_line("doc.auto_key = True")
        self.type_into("objectXform_tx", "20")
        self.type_into("timelineFrame", "10")
        self.type_into("objectXform_tx", "50")
        self.assertEqual(2, self.layer_keys())
        self.assertEqual("True", self.read("any(r.layer and r.layer_colour and '[Layer]' in r.label for r in __import__('curvy').timeline.rows())"))

        self.type_into("animLayerWeight_Layer", "0.5")   # auto-key is on: the weight is keyed at the playhead
        self.assertEqual("[(10.0, 0.5)]", self.layer_field("weight_keys"))
        self.assertEqual("True", self.read("any(r.kind == 'weight' and r.layer for r in __import__('curvy').timeline.rows())"))
        self.app.click("animLayerMode_Layer")
        self.app.key("escape")
        self.app.key("down")
        self.app.key("down")
        self.app.wait_idle()
        self.assertEqual("add", self.layer_field("mode"))

        self.app.click("animLayerMute_Layer")
        self.app.wait_idle()
        self.assertEqual("True", self.layer_field("muted"))
        self.assertEqual("True", self.read("all(r.muted for r in __import__('curvy').timeline.rows() if r.layer)"))
        self.app.click("animLayerMute_Layer")
        self.app.wait_idle()

        self.app.click("animLayerLock_Layer")
        self.app.wait_until(lambda: "locked" in self.app.prop("timelineLayer", "text"), "the chooser to show the lock")
        self.type_into("objectXform_tx", "70")
        self.assertIn("locked", self.app.prop("hintKeys", "text"))
        self.assertEqual(2, self.layer_keys())
        self.app.click("animLayerLock_Layer")
        self.app.wait_idle()

        self.app.click("animLayersMerge")
        self.app.wait_idle()
        self.assertEqual(0, self.layer_count())
        # The keyed weight makes the merge key every frame of the range into the Base.
        self.assertEqual("True", self.read("len(doc.keys(%s, 'tx')) >= 2" % XF))

        self.undo()   # the merge
        self.assertEqual(1, self.layer_count())
        self.undo()   # unlock
        self.assertEqual("True", self.layer_field("locked"))
        self.undo()   # lock
        self.assertEqual("False", self.layer_field("locked"))
        self.undo()   # unmute
        self.assertEqual("True", self.layer_field("muted"))
        self.undo()   # mute
        self.assertEqual("False", self.layer_field("muted"))
        self.undo()   # the mode, one step per arrow key
        self.assertEqual("replace", self.layer_field("mode"))
        self.undo()
        self.assertEqual("auto", self.layer_field("mode"))
        self.undo()   # the weight's key
        self.assertEqual("[]", self.layer_field("weight_keys"))
        self.undo()   # the key at 10
        self.assertEqual(1, self.layer_keys())
        self.undo()   # the key at 0
        self.assertEqual(0, self.layer_keys())

    def test_the_chooser_opens_the_list_as_a_popup(self):
        self.add_layer()
        self.app.click("timelineLayer")
        self.app.wait_until(lambda: self.app.find("animLayersCard").visible, "the popup")
        card, chooser = self.app.find("animLayersCard"), self.app.find("timelineLayer")
        self.assertLessEqual(card.y + card.h, chooser.y, "above the chooser")
        self.app.click("cardanimLayerRow_Base")
        self.app.wait_until(lambda: not self.app.find("animLayersCard").visible, "the popup to close")
        self.assertIn("Base", self.app.prop("timelineLayer", "text"))
        self.assertEqual("0", self.read("doc.active_anim_layer"))
        self.app.click("timelineLayer")
        self.app.wait_until(lambda: self.app.find("animLayersCard").visible, "the popup")
        self.focus_canvas()
        self.app.wait_until(lambda: not self.app.find("animLayersCard").visible, "a press outside to close it")


if __name__ == "__main__":
    newui_guitest.main()
