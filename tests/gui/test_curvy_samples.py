r"""GUI check of the layer and group sample files: a sound one opens quietly, a damaged one asks before it is repaired.

    python tests\gui\test_curvy_samples.py --exe out\build\x64-release\curvy.exe

The app opens copies in a temporary folder with the Document ring's Open, with --settings on a temporary file, so neither the samples nor
the user's settings are touched. The repair question is a native message box: Y answers Yes, N answers No.
"""
import ctypes
import os
import shutil
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase

SAMPLES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Resources", "samples")
OBJECT_MERGE = "object:merge"     # every layer and group has one (a shape object none); the damaged sample is missing Group2's


class Samples(CurvyCase):
    sample = None
    settings_text = ""     # the settings file the app starts with; empty: none, so the defaults

    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.addCleanup(self._dir.cleanup)
        self.settings_file = os.path.join(self._dir.name, "settings.json5")
        if self.settings_text:
            with open(self.settings_file, "w") as f:
                f.write(self.settings_text)
        self.path = os.path.join(self._dir.name, self.sample)
        shutil.copyfile(os.path.join(SAMPLES, self.sample), self.path)
        super().setUp()

    def launch(self):
        return newui_guitest.App(newui_guitest.testing.Settings.exe or self.exe, ("--settings", self.settings_file),
                                 cwd=newui_guitest.testing.Settings.cwd)

    def key_on_canvas(self, keys, raw=False):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + canvas.w - 40, canvas.y + canvas.h - 40))
        self.tap_space()
        (self.app.key_raw if raw else self.app.key)(keys)

    def open_sample(self):
        """Starts the open and leaves it there: the repair question is modal, so nothing may wait for idle."""
        self.app.answer_file_dialog(self.path, lambda: self.key_on_canvas("o", raw=True))

    def question_is_up(self):
        cls, ours = self.app.foreground_class()
        return cls == "#32770" and ours

    @staticmethod
    def foreground_title():
        window = ctypes.windll.user32.GetForegroundWindow()
        buffer = ctypes.create_unicode_buffer(256)
        ctypes.windll.user32.GetWindowTextW(window, buffer, 256)
        return buffer.value

    def wait_for_the_question(self):
        self.app.wait_until(lambda: self.foreground_title() == "Damaged objects", "the repair question")

    def doc_name(self):
        return self.app.prop("documentName", "text")

    def wait_until_open(self):
        self.app.wait_until(lambda: self.doc_name() not in ("", "Untitled"), "the sample to open")

    def merges_in_file(self):
        with open(self.path, encoding="utf-8") as f:
            return f.read().count(OBJECT_MERGE)

    def file_time(self):
        return os.stat(self.path).st_mtime_ns if os.path.exists(self.path) else 0

    def wait_until_saved(self, before):
        """before: file_time() from before the save, as the hint may still show the save before this one."""
        # The file is written on a worker thread, which wait_idle does not wait for.
        self.app.wait_until(lambda: self.hint_keys() == "Saved " + self.sample and self.file_time() != before, "the save to finish")
        self.app.wait_idle()

    def save(self):
        self.app.wait_idle()
        before = self.file_time()
        self.key_on_canvas("s")
        self.wait_until_saved(before)


class SoundSample(Samples):
    sample = "layersAndGroups.curvy"

    def save(self):
        self.app.wait_idle()
        self.set_graph_shown(False)    # this sample opens with the graph over the canvas, where the node ring ignores S
        super().save()

    def test_it_opens_without_a_question(self):
        self.open_sample()
        self.wait_until_open()
        self.assertFalse(self.question_is_up(), "a dialog came up for a sound file")
        self.save()
        self.assertEqual(self.merges_in_file(), 7)


class DamagedSampleRepaired(Samples):
    sample = "layersAndGroupsDamaged.curvy"

    def test_yes_repairs_it(self):
        self.open_sample()
        self.wait_for_the_question()
        self.app.key_raw("y")
        self.wait_until_open()
        self.save()
        self.assertEqual(self.merges_in_file(), 7)


class DamagedSampleLeftAlone(Samples):
    sample = "layersAndGroupsDamaged.curvy"

    def test_no_leaves_it_as_it_was(self):
        self.open_sample()
        self.wait_for_the_question()
        self.app.key_raw("n")
        self.wait_until_open()
        self.save()
        self.assertEqual(self.merges_in_file(), 6)


if __name__ == "__main__":
    newui_guitest.main()
