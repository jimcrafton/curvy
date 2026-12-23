r"""GUI check of the actions and hotkeys work (docs/actions-plan.md), with the real keyboard and mouse: the default tool letters, the command palette
(Ctrl+Shift+P), the Keyboard page of the Settings dialog, and `curvy.commands` changing and registering shortcuts that then work from the keyboard.

    python tests\gui\test_curvy_keyboard.py --exe out\build\x64-release\curvy.exe

What a tool or command did is read from the hint line (`hintKeys` shows the message each command says), and the console reads back the key map.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


class KeyboardCase(CurvyCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        super().setUp()

    def open_document(self):
        self.new_a4()
        if self.app.find("rightArea").w <= 0:                      # the console lives in the right dock
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()

    def run_line(self, text):
        self.app.click("pyConsoleInput")
        self.app.type(text)
        self.app.key("enter")
        self.wait_script_done()

    def transcript(self):
        return self.app.text_of("pyConsoleOutput")

    def read(self, expression):
        """The value of a console expression, printed after a marker so older transcript lines cannot be mistaken for it."""
        self.run_line("print('VAL', " + expression + ")")
        found = [l for l in self.transcript().splitlines() if l.startswith("VAL ")]
        self.assertTrue(found, self.transcript())
        return found[-1][4:]

    def pasteboard(self):
        canvas = self.app.find("canvas")
        return (canvas.x + 40, canvas.y + canvas.h - 40)

    def focus_pasteboard(self):
        self.app.click_at(self.pasteboard())

    def hint_starts_with(self, text):
        return self.hint_keys().startswith(text)

    def expect_hint(self, text, what=None):
        self.app.wait_until(lambda: self.hint_starts_with(text), what or ("the hint to start with " + repr(text)))

    def choose_trace_line(self):
        """Document ring T: the trace line tool, which makes the trace context current."""
        self.focus_pasteboard()
        self.tap_space()
        self.app.key("t")
        self.app.wait_until(lambda: not self.ring_open(), "the ring to close")
        self.expect_hint("Trace line")

    def present(self, name):
        try:
            return self.app.find(name).w > 0
        except newui_guitest.GuiTestError:
            return False


class ToolLetters(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()

    def test_letters_switch_the_trace_tools_and_v_returns_to_select(self):
        self.choose_trace_line()
        self.focus_pasteboard()
        for key, hint in (("r", "Trace rectangle"), ("e", "Trace ellipse"), ("p", "Trace polyline"), ("c", "Trace curve"), ("a", "Trace arc"),
                          ("m", "Trace dimension"), ("s", "Trace select"), ("l", "Trace line")):
            self.app.key(key)
            self.expect_hint(hint, "%s to choose %s" % (key, hint))
        self.app.key("v")
        self.expect_hint("Select", "V to go back to Select")

    def test_g_chooses_the_perspective_tool(self):
        self.choose_trace_line()
        self.focus_pasteboard()
        self.app.key("g")
        self.expect_hint("Perspective")

    def test_letters_typed_in_a_text_field_do_not_change_the_tool(self):
        self.choose_trace_line()
        self.app.click("pyConsoleInput")
        self.app.type("rest")                                      # r, e, s, t are all tool letters in the trace context
        self.app.wait_idle()
        self.assertTrue(self.hint_starts_with("Trace line"), self.hint_keys())
        self.assertIn("rest", self.app.text_of("pyConsoleInput"))
        self.app.key("ctrl+a")
        self.app.key("delete")

    def test_a_letter_with_shift_or_ctrl_is_not_a_tool_key(self):
        self.choose_trace_line()
        self.focus_pasteboard()
        self.app.key("shift+r")
        self.app.key("ctrl+r")
        self.app.wait_idle()
        self.assertTrue(self.hint_starts_with("Trace line"), self.hint_keys())


class Palette(KeyboardCase):
    def palette_open(self):
        return self.present("paletteSearch")

    def open_palette(self):
        self.app.click("canvas")
        self.app.key("ctrl+shift+p")
        self.app.wait_until(self.palette_open, "the command palette to open")
        self.app.wait_idle()

    def test_a_typed_filter_and_enter_run_the_command(self):
        self.open_document()
        self.open_palette()
        self.app.type("fit artboard")
        self.app.wait_until(lambda: "Fit artboard" in self.app.prop("paletteHint", "text"), "the hint to name the first match")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.palette_open(), "the palette to close")
        self.expect_hint("Fit artboard")

    def test_escape_closes_the_palette_without_running_anything(self):
        self.open_document()
        self.focus_pasteboard()
        self.open_palette()
        self.app.type("select all")
        self.app.key("escape")
        self.app.wait_until(lambda: not self.palette_open(), "the palette to close")
        self.assertFalse(self.hint_starts_with("Select all"), self.hint_keys())

    def test_a_command_that_cannot_run_keeps_the_palette_open_and_says_why(self):
        self.app.click("canvas")                                   # no document is open
        self.open_palette()
        self.app.type("select all")
        self.app.wait_until(lambda: "Select all" in self.app.prop("paletteHint", "text"), "the filter to apply")
        self.app.key("enter")
        self.app.wait_until(lambda: "cannot run" in self.app.prop("paletteHint", "text"), "the palette to say why")
        self.assertTrue(self.palette_open())
        self.app.key("escape")
        self.app.wait_until(lambda: not self.palette_open(), "the palette to close")


class FreehandTools(KeyboardCase):
    """Freehand (B) and the Paintbrush (Shift+B, or the command palette) draw with the real mouse."""

    def setUp(self):
        super().setUp()
        self.open_document()

    def open_palette(self):
        self.app.click("canvas")
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the command palette to open")
        self.app.wait_idle()

    def drag_on_canvas(self):
        canvas = self.app.find("canvas")
        start = (canvas.x + canvas.w // 4, canvas.y + canvas.h // 4)
        end = (canvas.x + canvas.w // 2, canvas.y + canvas.h // 2)
        self.app.drag(start, end, steps=24)

    def layer_count(self):
        return int(self.read("len(doc.layers)"))

    def test_b_chooses_freehand_and_a_drag_draws_a_path(self):
        self.focus_pasteboard()
        self.app.key("b")
        self.expect_hint("Freehand")
        self.app.wait_until(lambda: self.hint_tool() == "Freehand", "the hint bar to name the tool")
        self.drag_on_canvas()
        self.expect_hint("Freehand path added")
        self.assertEqual(1, self.layer_count())

    def test_shift_b_chooses_the_paintbrush_and_a_drag_draws_a_stroke(self):
        self.focus_pasteboard()
        self.app.key("shift+b")
        self.expect_hint("Paintbrush")
        self.app.wait_until(lambda: self.hint_tool() == "Paintbrush", "the hint bar to name the tool")
        self.drag_on_canvas()
        self.expect_hint("Brush stroke added")
        self.assertEqual(1, self.layer_count())

    def test_the_palette_chooses_the_paintbrush_with_enter_and_a_drag_draws_a_stroke(self):
        self.open_palette()
        self.app.type("bru")
        self.app.wait_until(lambda: "Paintbrush" in self.app.prop("paletteHint", "text"), "the hint to name the Paintbrush")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.expect_hint("Paintbrush")
        self.drag_on_canvas()
        self.expect_hint("Brush stroke added")
        self.assertEqual(1, self.layer_count())

    def test_a_single_click_on_a_palette_row_only_picks_it_and_a_double_click_runs_it(self):
        self.open_palette()
        self.app.type("bru")
        self.app.wait_until(lambda: "Paintbrush" in self.app.prop("paletteHint", "text"), "the filter to apply")
        row = self.app.find("paletteList")
        self.app.click_at((row.x + 40, row.y + 12))                 # the first row, Paintbrush
        self.app.wait_idle()
        self.assertTrue(self.present("paletteSearch"), "one click must not run the command")
        self.app.key("enter")                                       # the list has the focus now: Enter runs the picked row
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.app.wait_until(lambda: self.hint_tool() == "Paintbrush", "the hint bar to name the tool")

    def test_a_double_click_on_a_palette_row_runs_it(self):
        self.open_palette()
        self.app.type("bru")
        self.app.wait_until(lambda: "Paintbrush" in self.app.prop("paletteHint", "text"), "the filter to apply")
        row = self.app.find("paletteList")
        self.app.double_click((row.x + 40, row.y + 12))
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.app.wait_until(lambda: self.hint_tool() == "Paintbrush", "the hint bar to name the tool")


class KeyboardPage(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()
        self.keymap_file = os.path.join(os.path.dirname(self.settings_file), "keymap.json5")

    def settings_open(self):
        return self.present("settingsOk")

    def open_keyboard_page(self):
        """View ring S (Settings...), then the Keyboard page."""
        self.focus_pasteboard()
        self.tap_space()
        self.app.key("v")
        self.app.wait_until(lambda: self.hint_keys() == "Ring: View", "the View ring")
        self.app.key("s")
        self.app.wait_until(self.settings_open, "the Settings dialog to open")
        self.app.click("navKeyboard")
        self.app.wait_until(lambda: self.present("keyboardSearch"), "the Keyboard page")
        self.app.wait_idle()

    def choose_command(self, words, title):
        self.app.click("keyboardSearch")
        self.app.key("ctrl+a")
        self.app.type(words)
        self.app.wait_until(lambda: self.app.prop("keyboardCommandTitle", "text") == title, "%s to be chosen" % title)

    def keys_label(self):
        return self.app.prop("keyboardKeys", "text")

    def capture(self, keys):
        self.app.click("keyboardCapture")
        self.app.key(keys)
        self.app.wait_idle()

    def close_with(self, button):
        self.app.click(button)
        self.app.wait_until(lambda: not self.settings_open(), "the dialog to close")
        self.app.wait_idle()

    def test_the_page_lists_a_command_with_its_default_keys(self):
        self.open_keyboard_page()
        self.choose_command("redo", "Redo")
        self.assertEqual("Ctrl+Y, Ctrl+Shift+Z", self.keys_label())
        self.assertEqual("edit.redo - Edit", self.app.prop("keyboardCommandInfo", "text"))
        self.close_with("settingsCancel")

    def test_a_captured_key_is_added_and_reset_command_puts_the_defaults_back(self):
        self.open_keyboard_page()
        self.choose_command("redo", "Redo")
        self.capture("ctrl+k")
        self.assertEqual("Ctrl+K", self.app.prop("keyboardCapture", "text"))
        self.app.click("keyboardAdd")
        self.app.wait_until(lambda: self.keys_label() == "Ctrl+Y, Ctrl+Shift+Z, Ctrl+K", "the key to be added")
        self.app.click("keyboardResetCommand")
        self.app.wait_until(lambda: self.keys_label() == "Ctrl+Y, Ctrl+Shift+Z", "the defaults to come back")
        self.close_with("settingsCancel")

    def test_a_key_another_command_uses_is_reported_and_esc_is_refused(self):
        self.open_keyboard_page()
        self.choose_command("redo", "Redo")
        self.capture("ctrl+z")
        self.assertIn("already used by Undo", self.app.prop("keyboardConflict", "text"))
        self.capture("escape")
        self.assertIn("cannot be assigned", self.app.prop("keyboardNote", "text"))
        self.assertTrue(self.settings_open(), "Esc in the capture field must not close the dialog")
        self.close_with("settingsCancel")

    def test_a_bare_letter_is_refused_in_the_global_context(self):
        self.open_keyboard_page()
        self.choose_command("redo", "Redo")
        self.capture("q")
        self.assertIn("needs Ctrl or Alt", self.app.prop("keyboardNote", "text"))
        self.assertEqual("", self.app.prop("keyboardCapture", "text"))
        self.close_with("settingsCancel")

    def test_then_key_builds_a_key_sequence_that_then_works(self):
        self.open_keyboard_page()
        self.choose_command("fit artboard", "Fit artboard")
        self.capture("ctrl+k")
        self.app.click("keyboardSecondKey")
        self.app.wait_until(lambda: self.app.prop("keyboardCapture", "text") == "Ctrl+K, ...", "the field to wait for the second key")
        self.app.key("q")
        self.app.wait_until(lambda: self.app.prop("keyboardCapture", "text") == "Ctrl+K, Q", "the key sequence to be captured")
        self.app.click("keyboardAdd")
        self.app.wait_until(lambda: "Ctrl+K, Q" in self.keys_label(), "the key sequence to be added")
        self.close_with("settingsOk")
        self.assertEqual("['Ctrl+K, Q']", self.read("curvy.commands.shortcut('view.fitPage')"))
        with open(self.keymap_file) as f:
            self.assertIn("Ctrl+K, Q", f.read())
        self.focus_pasteboard()
        self.app.key("ctrl+k")
        self.app.key("q")
        self.expect_hint("Fit artboard", "the key sequence to run Fit artboard")

    def test_cancel_throws_the_edit_away_and_ok_keeps_it_and_writes_the_file(self):
        self.open_keyboard_page()
        self.choose_command("redo", "Redo")
        self.capture("ctrl+k")
        self.app.click("keyboardAdd")
        self.app.wait_until(lambda: "Ctrl+K" in self.keys_label(), "the key to be added")
        self.close_with("settingsCancel")
        self.assertEqual("['Ctrl+Y', 'Ctrl+Shift+Z']", self.read("curvy.commands.shortcut('edit.redo')"))
        self.assertFalse(os.path.exists(self.keymap_file))

        self.open_keyboard_page()
        self.choose_command("redo", "Redo")
        self.capture("ctrl+k")
        self.app.click("keyboardAdd")
        self.app.wait_until(lambda: "Ctrl+K" in self.keys_label(), "the key to be added")
        self.close_with("settingsOk")
        self.assertEqual("['Ctrl+Y', 'Ctrl+Shift+Z', 'Ctrl+K']", self.read("curvy.commands.shortcut('edit.redo')"))
        with open(self.keymap_file) as f:
            text = f.read()
        self.assertIn("edit.redo", text)
        self.assertIn("Ctrl+K", text)


class ScriptShortcuts(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()

    def test_a_shortcut_set_from_a_script_works_from_the_keyboard(self):
        self.run_line("curvy.commands.set_shortcut('view.fitPage', 'Ctrl+K')")
        self.focus_pasteboard()
        self.app.key("ctrl+k")
        self.expect_hint("Fit artboard", "Ctrl+K to run Fit artboard")

    def test_a_script_registered_command_runs_its_callback_from_its_key(self):
        self.run_line("curvy.commands.register('my.hello', 'Say hello', lambda d: print('hello from my.hello'), shortcut='Ctrl+K')")
        self.focus_pasteboard()
        self.app.key("ctrl+k")
        self.app.wait_until(lambda: "hello from my.hello" in self.transcript(), "the callback's output")

    def test_a_script_registered_command_shows_in_the_palette(self):
        self.run_line("curvy.commands.register('my.hello', 'Say hello', lambda d: print('hello from the palette'))")
        self.app.click("canvas")
        self.app.key("ctrl+shift+p")
        self.app.wait_until(lambda: self.present("paletteSearch"), "the palette to open")
        self.app.type("say hello")
        self.app.wait_until(lambda: "Say hello" in self.app.prop("paletteHint", "text"), "the command to be chosen")
        self.app.key("enter")
        self.app.wait_until(lambda: not self.present("paletteSearch"), "the palette to close")
        self.app.wait_until(lambda: "hello from the palette" in self.transcript(), "the callback's output")


class KeySequences(KeyboardCase):
    def setUp(self):
        super().setUp()
        self.open_document()
        self.run_line("curvy.commands.register('my.hello', 'Say hello', lambda d: print('sequence ran', 40 + 2), shortcut='Ctrl+K, Q')")

    def test_the_second_key_runs_the_command_and_the_wait_shows_in_the_hint(self):
        self.focus_pasteboard()
        self.app.key("ctrl+k")
        self.expect_hint("Ctrl+K, ...", "the hint to show the wait for the second key")
        self.assertNotIn("sequence ran 42", self.transcript())
        self.app.key("q")
        self.app.wait_until(lambda: "sequence ran 42" in self.transcript(), "the callback's output")
        self.assertFalse(self.hint_starts_with("Ctrl+K, ..."), self.hint_keys())

    def test_a_wrong_second_key_cancels_and_is_swallowed(self):
        self.choose_trace_line()
        self.focus_pasteboard()
        self.app.key("ctrl+k")
        self.expect_hint("Ctrl+K, ...")
        self.app.key("r")                                          # a tool letter in the trace context: it must not switch the tool
        self.app.wait_idle()
        self.assertFalse(self.hint_starts_with("Trace rectangle"), self.hint_keys())
        self.assertNotIn("sequence ran 42", self.transcript())
        self.app.key("r")                                          # and the wait is over, so now it does
        self.expect_hint("Trace rectangle")

    def test_escape_cancels_the_key_sequence(self):
        self.focus_pasteboard()
        self.app.key("ctrl+k")
        self.expect_hint("Ctrl+K, ...")
        self.app.key("escape")
        self.app.wait_idle()
        self.assertFalse(self.hint_starts_with("Ctrl+K, ..."), self.hint_keys())
        self.app.key("q")
        self.app.wait_idle()
        self.assertNotIn("sequence ran 42", self.transcript())

    def test_the_key_sequence_is_not_started_while_typing_in_a_text_field(self):
        self.app.click("pyConsoleInput")
        self.app.key("ctrl+k")
        self.app.wait_idle()
        self.assertFalse(self.hint_starts_with("Ctrl+K, ..."), self.hint_keys())
        self.app.key("ctrl+a")
        self.app.key("delete")

    def test_a_key_sequence_shows_as_one_string(self):
        self.assertEqual("['Ctrl+K, Q']", self.read("curvy.commands.shortcut('my.hello', 'canvas')"))


class StartupFolder(KeyboardCase):
    def setUp(self):
        self.make_settings_file(self.SCRIPT_PANELS_SETTINGS.replace("height: 1200", "height: 980"))
        startup = os.path.join(os.path.dirname(self.settings_file), "startup")
        os.makedirs(startup)
        with open(os.path.join(startup, "02_second.py"), "w") as f:
            f.write("print('startup second')\n")
        with open(os.path.join(startup, "01_first.py"), "w") as f:
            f.write("print('startup first')\ncurvy.commands.register('my.boot', 'Boot command', lambda d: None)\n")
        with open(os.path.join(startup, "notes.txt"), "w") as f:
            f.write("print('never')\n")
        CurvyCase.setUp(self)
        self.open_document()

    def test_scripts_run_in_name_order_and_register_their_commands(self):
        self.app.wait_until(lambda: "startup second" in self.transcript(), "the startup scripts to run")
        text = self.transcript()
        self.assertLess(text.index("startup first"), text.index("startup second"))
        self.assertNotIn("never", text)
        self.assertEqual("['my.boot']", self.read("[c.id for c in curvy.commands.list('my.boot')]"))

    def test_unregister_removes_the_command(self):
        self.app.wait_until(lambda: "startup second" in self.transcript(), "the startup scripts to run")
        self.run_line("curvy.commands.unregister('my.boot')")
        self.assertEqual("[]", self.read("[c.id for c in curvy.commands.list('my.boot')]"))
        self.run_line("curvy.commands.unregister('edit.undo')")
        self.assertIn("built-in", self.transcript())


if __name__ == "__main__":
    newui_guitest.main()
