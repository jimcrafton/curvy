r"""GUI check of the Python node's trust question with the real mouse and keyboard: code that arrives from a script or a file does not run until
the user allows it, in the question or later with the Node panel's Allow button.

    python D:\code\curvy\tests\gui\test_curvy_pythonnode.py --exe D:\code\curvy\out\build\x64-release\curvy.exe

The question is a native message box: Y answers Yes, N answers No.
"""
import ctypes
import os
import re
import sys
import time

sys.path.insert(0, r"D:\code\newui\tools\guitest")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import newui_guitest
from curvyCase import CurvyCase
from test_curvy_keyboard import KeyboardCase

QUESTION = "Run Python node code?"
VK_ESCAPE = 0x1B
MAKE = ("p = doc.add_node('python', 'stretch'); doc.connect(doc.add_node('circle', 'ring'), p); "
        "doc.set_string(p, 'code', 'x = geo.point_attrib(\"x\")\\nx *= 2'); doc.selection.set(p)")


def foreground_title():
    window = ctypes.windll.user32.GetForegroundWindow()
    buffer = ctypes.create_unicode_buffer(256)
    ctypes.windll.user32.GetWindowTextW(window, buffer, 256)
    return buffer.value


class PythonNodeTrustGui(KeyboardCase):
    def setUp(self):
        self.make_settings_file("{ window: { x: 40, y: 40, width: 1360, height: 980 }, panels: { pyconsole: { userBodyHeight: 120 }, node: {}, "
                                "pyeditor: { collapsed: true }, document: { collapsed: true }, transform: { collapsed: true }, "
                                "toolOptions: { hidden: true }, select: { hidden: true }, assets: { collapsed: true } } }")
        CurvyCase.setUp(self)
        self.open_document()

    def make_a_python_node(self):
        """The question is modal, so nothing may wait for the app to go idle until it is answered."""
        self.app.click("pyConsoleInput")
        self.app.type(MAKE)
        self.app.key_raw("enter")
        self.app.wait_until(lambda: foreground_title() == QUESTION, "the trust question")

    def answer(self, key):
        self.app.key_raw(key)
        self.app.wait_until(lambda: foreground_title() != QUESTION, "the question to close")
        self.app.wait_idle()
        self.wait_script_done()

    def allow_button_shows(self):
        return self.present("wrangleAllow") and self.app.find("wrangleAllow").visible

    def open_code(self):
        panel = self.app.find("pyconsole")
        self.app.click_at((int(panel.x + 14), int(panel.y + 12)))   # the console makes room
        self.app.wait_idle()
        self.app.click("wrangleCodeToggle")
        self.app.wait_until(lambda: self.app.find("wrangleEditorText").w > 0, "the editor")
        self.app.wait_idle()

    def trusted_lines(self):
        for folder, _, files in os.walk(self._settings_dir.name):
            for name in files:
                if "trust" in name.lower():
                    with open(os.path.join(folder, name)) as f:
                        return [line for line in f.read().splitlines() if line]
        return []

    def test_yes_runs_the_code_and_remembers_it(self):
        self.make_a_python_node()
        self.answer("y")
        self.open_code()
        self.assertFalse(self.allow_button_shows())
        self.assertEqual("", (self.app.prop("wrangleProblem", "text") or "").strip())
        self.assertEqual(1, len(self.trusted_lines()))

    def test_no_leaves_it_refused_until_the_allow_button(self):
        self.make_a_python_node()
        self.answer("n")
        self.open_code()
        self.app.wait_until(self.allow_button_shows, "the Allow button")
        self.assertNotEqual("", (self.app.prop("wrangleProblem", "text") or "").strip(), "the panel says why it did not run")
        self.assertEqual([], self.trusted_lines())
        self.app.click("wrangleAllow")
        self.app.wait_until(lambda: not self.allow_button_shows(), "the Allow button to go")
        self.assertEqual("", (self.app.prop("wrangleProblem", "text") or "").strip())
        self.assertEqual(1, len(self.trusted_lines()))


class PythonNodeBehaviour(PythonNodeTrustGui):
    """The rest of docs/python-node-manual-checks.md: asking once, results, errors, the time limit, Esc and a saved file."""
    test_yes_runs_the_code_and_remembers_it = None
    test_no_leaves_it_refused_until_the_allow_button = None

    def allowed_node(self):
        self.make_a_python_node()
        self.answer("y")

    def problem(self):
        return (self.app.prop("wrangleProblem", "text") or "").strip()

    def values(self, expression):
        return eval(self.read(expression))

    def xs(self, node="p"):
        return self.values("[round(float(v), 3) for v in network.cook(%s).point_attrib('x')[:4]]" % node)

    def sample(self, name):
        """Runs a shipped sample script from the console and answers Yes to its question."""
        path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Resources", "samples", "scripts", name + ".py")
        self.app.click("pyConsoleInput")
        self.app.type("exec(open(r'%s').read())" % os.path.abspath(path))
        self.app.key_raw("enter")
        self.app.wait_until(lambda: foreground_title() == QUESTION, "the trust question")

    def test_a_refused_node_is_not_asked_about_again(self):
        self.make_a_python_node()
        self.answer("n")
        self.run_line("other = doc.add_node('circle', 'other'); doc.selection.set(other); doc.selection.set(p)")
        self.assertNotEqual(QUESTION, foreground_title())

    def test_code_already_allowed_is_not_asked_about_for_a_second_node(self):
        self.allowed_node()
        self.run_line("q = doc.add_node('python', 'again'); doc.connect(doc.add_node('circle', 'ring2'), q); "
                      "doc.set_string(q, 'code', p.code); doc.selection.set(q)")
        self.assertNotEqual(QUESTION, foreground_title())
        self.assertEqual(1, len(self.trusted_lines()))

    def test_the_code_changes_the_points_and_a_parameter_drives_it(self):
        self.run_line("c = doc.add_node('circle', 'base')")
        before = self.values("[round(float(v), 3) for v in network.cook(c).point_attrib('x')[:4]]")
        self.app.click("pyConsoleInput")
        self.app.type("p = doc.add_node('python', 'scale'); doc.connect(c, p); doc.set_param(p, 'a', 3); "
                      "doc.set_string(p, 'code', 'x = geo.point_attrib(\"x\")\\nx *= params[\"a\"]'); doc.selection.set(p)")
        self.app.key_raw("enter")
        self.app.wait_until(lambda: foreground_title() == QUESTION, "the trust question")
        self.answer("y")
        for scale in (3, 5):
            self.run_line("doc.set_param(p, 'a', %d)" % scale)
            for was, now in zip(before, self.xs()):
                self.assertAlmostEqual(was * scale, now, delta=0.01)

    def test_an_error_shows_under_the_editor(self):
        self.sample("pythonNodeError")
        self.answer("y")
        self.open_code()
        self.app.wait_until(lambda: self.problem().startswith("ValueError: this node always fails"), "the error line")
        self.assertFalse(self.allow_button_shows(), "Allow is only for refused code")

    def test_the_shapes_sample_makes_ten_points_and_a_parameter_changes_them(self):
        self.sample("pythonNodeShapes")
        self.answer("y")
        self.run_line("star = selection.primary")
        self.assertEqual(10, self.values("len(network.cook(star).point_attrib('x'))"))
        self.run_line("doc.set_param(star, 'a', 6)")
        self.assertEqual(6, self.values("len(network.cook(star).point_attrib('x'))"))

    def runaway(self, limit):
        self.app.close()
        with open(self.settings_file) as f:
            text = f.read()
        # The app saved its settings, the default limit included, when it closed.
        text, changed = re.subn(r"pythonNodeSeconds:\s*\d+", "pythonNodeSeconds: %d" % limit, text)
        self.assertEqual(1, changed, "the saved settings hold the limit")
        with open(self.settings_file, "w") as f:
            f.write(text)
        self.app = self.launch()
        self.addCleanup(self.app.close)
        self.open_document()
        self.sample("pythonNodeRunaway")

    def test_a_node_that_never_ends_is_stopped_at_the_time_limit(self):
        self.runaway(3)
        self.app.key_raw("y")
        self.app.wait_until(lambda: foreground_title() != QUESTION, "the question to close")
        self.app.wait_idle()
        self.wait_script_done()
        self.open_code()
        self.app.wait_until(lambda: "ran longer than 3 seconds" in self.problem(), "the stop message")

    def test_esc_stops_a_running_node(self):
        self.runaway(25)                                           # long, so only Esc can have stopped it in time; never unlimited
        self.app.key_raw("y")
        self.app.wait_until(lambda: foreground_title() != QUESTION, "the question to close")
        time.sleep(1.5)                                            # the node is running now and the window does not answer
        self.app._send([self.app._key(VK_ESCAPE)])
        try:
            time.sleep(1.0)
        finally:
            self.app._send([self.app._key(VK_ESCAPE, up=True)])
        started = time.time()
        self.app.wait_idle()
        self.assertLess(time.time() - started, 10, "the window came back long before the limit")
        self.wait_script_done()
        self.open_code()
        self.app.wait_until(lambda: self.problem().startswith("Python node stopped"), "the stop message")
        self.assertNotIn("longer than", self.problem())

    def test_a_saved_document_asks_again_when_its_code_is_not_on_the_list(self):
        self.allowed_node()
        path = os.path.join(self._settings_dir.name, "pynode.curvy")
        self.run_line("doc.save(r'%s')" % path)
        self.app.close()
        for folder, _, files in os.walk(self._settings_dir.name):
            for name in files:
                if "trust" in name.lower():
                    os.remove(os.path.join(folder, name))
        self.app = self.launch()
        self.addCleanup(self.app.close)
        self.open_document()
        self.app.click("pyConsoleInput")
        self.app.type("doc.open(r'%s'); doc.selection.set(network['stretch'])" % path)
        self.app.key_raw("enter")
        self.app.wait_until(lambda: foreground_title() == QUESTION, "the question for the file's code")
        self.answer("n")
        self.assertEqual([], self.trusted_lines())


if __name__ == "__main__":
    newui_guitest.main()
