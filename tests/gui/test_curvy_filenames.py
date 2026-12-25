r"""GUI checks of file names with any character (docs/unicode-text-plan.md TX-07): a document named in Japanese and Greek, in a folder with a
Cyrillic name, through the real Save and Open dialogs, the recent documents, the recovery of an autosave, and the command lines of curvy.exe
(--settings, --open, --run) and curvyCli.exe.

    python tests\gui\test_curvy_filenames.py --exe out\build\x64-release\curvy.exe
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase
import test_curvy_autosave
from test_curvy_autosave import foreground_title
from test_curvy_cli import EXE

FOLDER, STEM = "\u0416", "\u65e5\u672c \u03a9"
OTHER = "\u0391\u03b8\u03ae\u03bd\u03b1.curvy"
SAMPLE = os.path.join(curvyPaths.SAMPLES_DIR, "layersAndGroups.curvy")


class FileNames(CurvyCase):
    def setUp(self):
        files = tempfile.TemporaryDirectory()
        self.addCleanup(files.cleanup)
        self.folder = os.path.join(files.name, FOLDER)
        os.makedirs(self.folder)
        self.path = os.path.join(self.folder, STEM + ".curvy")
        self.settings_file = os.path.join(self.folder, "settings.json5")
        self.prepare()
        super().setUp()

    def prepare(self):
        pass

    def wait_for_hint(self, text):
        self.app.wait_until(lambda: self.hint_keys() == text, "the hint bar to say " + ascii(text))

    def dialog_path(self, key, path):
        """The Document ring's file command, then the path typed into the file dialog."""
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + canvas.w - 40, canvas.y + canvas.h - 40))
        self.tap_space()
        self.app.key_raw(key)
        self.app.wait_for_dialog()
        time.sleep(1.0)                                          # typing at once loses the first characters of the path
        self.app.type_raw(path)
        self.app.key_raw("enter")
        self.app.wait_idle()


class Dialogs(FileNames):
    def test_save_and_open_through_the_file_dialogs(self):
        self.new_a4()
        self.dialog_path("s", self.path)
        self.wait_for_hint("Saved " + STEM + ".curvy")
        self.assertIn(STEM + ".curvy", os.listdir(self.folder))
        other = os.path.join(self.folder, OTHER)
        shutil.copyfile(self.path, other)
        self.dialog_path("o", other)
        self.wait_for_hint("Opened " + OTHER)
        self.dialog_path("o", self.path)
        self.wait_for_hint("Opened " + STEM + ".curvy")


class Recent(FileNames):
    def prepare(self):
        shutil.copyfile(SAMPLE, self.path)
        with open(self.settings_file, "w", encoding="utf-8") as f:
            f.write("{ workspace: { topBarMiddle: \"recent\", recentDocuments: %s } }" % json.dumps([self.path], ensure_ascii=False))

    def test_a_recent_document_opens_from_the_top_bar(self):
        view = self.app.find("recentDocuments")
        scale = view.h / 28.0
        dock = self.app.find("recentDocumentsDock")
        self.app.click_at((int(dock.x + (200.0 + 22.0) * scale), int(view.y + 14.0 * scale)))
        self.wait_for_hint("Opened " + STEM + ".curvy")


class RecoveredName(FileNames):
    answer = test_curvy_autosave.Recovery.answer
    click_question = test_curvy_autosave.Recovery.click_question

    def prepare(self):
        self.autosaves = os.path.join(self.folder, "autosave")
        os.makedirs(self.autosaves)
        name = STEM + "-0badf00d.curvy"
        shutil.copyfile(SAMPLE, os.path.join(self.autosaves, name))
        with open(os.path.join(self.autosaves, name + ".source"), "w", encoding="utf-8") as f:
            f.write(self.path)

    def test_an_autosave_is_recovered_under_its_own_name(self):
        self.answer("y")
        self.app.wait_until(lambda: self.hint_keys().startswith("Recovered " + STEM + ".curvy"), "the recovery")
        self.app.wait_until(lambda: "(recovered)" in foreground_title(), "the title to say recovered")


class CommandLine(unittest.TestCase):
    """Starts the real programs; sends no input."""

    def setUp(self):
        files = tempfile.TemporaryDirectory()
        self.addCleanup(files.cleanup)
        self.folder = os.path.join(files.name, FOLDER)
        os.makedirs(self.folder)
        self.path = os.path.join(self.folder, STEM + ".curvy")
        shutil.copyfile(SAMPLE, self.path)

        self.exe = newui_guitest.testing.Settings.exe or EXE

    def run_program(self, exe, *args):
        return subprocess.run([exe, *args], capture_output=True, text=True, encoding="utf-8", timeout=120)

    def test_a_script_given_by_name_reads_its_arguments_and_the_open_document(self):
        script = os.path.join(self.folder, STEM + ".py")
        with open(script, "w", encoding="utf-8") as f:
            f.write("import os\nprint(ascii(args[0]), ascii(os.path.basename(doc.path)))\n")
        result = self.run_program(self.exe, "--settings", os.path.join(self.folder, "settings.json5"), "--open", self.path, "--run", script,
                                  "--exit-after-run", "--", STEM)
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertIn(ascii(STEM) + " " + ascii(STEM + ".curvy"), result.stdout)

    def test_the_command_line_renderer_renders_and_exports_it(self):
        cli = os.path.join(os.path.dirname(self.exe), "curvyCli.exe")
        result = self.run_program(cli, self.path, "--range", "0", "--out", os.path.join(self.folder, STEM + ".$F4.png"))
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertIn(STEM + ".0000.png", os.listdir(self.folder))
        result = self.run_program(cli, self.path, "--export", os.path.join(self.folder, STEM + ".svg"))
        self.assertEqual(0, result.returncode, result.stderr)
        self.assertIn(STEM + ".svg", os.listdir(self.folder))


if __name__ == "__main__":
    newui_guitest.main()
