r"""GUI check of the top bar's Scripts menu with the real mouse and keyboard: it lists the scripts of the user's scripts folder and the samples,
and picking one runs it. The menu is a native popup; the app reports its entries while it is open.

    python D:\code\curvy\tests\gui\test_curvy_scriptsmenu.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

"Open scripts folder" is only looked for: picking it would open an Explorer window.
"""
import os
import sys

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
from test_curvy_keyboard import KeyboardCase

OWN_SCRIPT = "layer = doc.add_layer('Made by my script')\nprint('my script ran')\n"


class ScriptsMenu(KeyboardCase):
    own = {}

    def setUp(self):
        super().setUp()
        folder = os.path.join(self._settings_dir.name, "scripts")   # the user's folder sits beside the settings file
        os.makedirs(folder, exist_ok=True)
        for name, text in self.own.items():
            with open(os.path.join(folder, name), "w") as f:
                f.write(text)
        self.open_document()

    def open_scripts_menu(self):
        self.app.click("scriptsToggle", settle=False)
        return self.app.wait_until(self.app._popup_entries, "the Scripts menu to open")

    def labels(self, entries):
        return [e.text for e in entries if not e.separator]

    def pick(self, label):
        entry = next((e for e in self.open_scripts_menu() if e.text == label), None)
        self.assertIsNotNone(entry, label + " is not on the menu")
        self.app.click_at(entry.box.center, False, False)
        self.app.wait_idle()
        self.wait_script_done()


class EmptyFolder(ScriptsMenu):
    def test_it_says_there_are_no_own_scripts_and_lists_the_samples(self):
        labels = self.labels(self.open_scripts_menu())
        self.app.key_raw("escape")
        self.assertEqual("No scripts in your scripts folder yet", labels[0])
        self.assertIn("shapes (sample)", labels)
        self.assertIn("brushCorners (sample)", labels)
        self.assertEqual("Open scripts folder", labels[-1])

    def test_escape_closes_the_menu_and_runs_nothing(self):
        self.open_scripts_menu()
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.app._popup_entries() is None, "the menu to close")
        self.app.wait_idle()
        self.assertEqual("0", self.read("len(doc.layers)"))

    def test_a_sample_picked_from_the_menu_runs(self):
        self.pick("shapes (sample)")
        self.assertNotEqual("0", self.read("len(doc.layers)"), self.transcript())
        self.assertNotIn("Traceback", self.transcript())


class OwnScripts(ScriptsMenu):
    own = {"zebra.py": OWN_SCRIPT, "apple.py": "print('apple')\n", "notes.txt": "not a script"}

    def test_own_scripts_come_first_in_name_order_and_only_python_files(self):
        labels = self.labels(self.open_scripts_menu())
        self.app.key_raw("escape")
        self.assertEqual(["apple", "zebra"], labels[:2])
        self.assertNotIn("notes", labels)

    def test_an_own_script_picked_from_the_menu_runs_and_one_undo_takes_it_back(self):
        self.pick("zebra")
        self.assertIn("my script ran", self.transcript())
        self.assertEqual("1", self.read("len(doc.layers)"))
        self.focus_pasteboard()
        self.app.key("ctrl+z")
        self.app.wait_idle()
        self.assertEqual("0", self.read("len(doc.layers)"))


if __name__ == "__main__":
    newui_guitest.main()
