r"""GUI check of the Panels menu and of tearing panels off the dock, with the real mouse and keyboard: showing and hiding panels, a panel's own
"..." menu, floating by menu and by dragging its title bar out, and the layout coming back after a restart.

    python tests\gui\test_curvy_panelmenus.py --exe out\build\x64-release\curvy.exe

A floating panel lives in its own tool window, which the automation pipe does not look into, so it is found among the app's windows by its size
and place. Docking one again uses the Panels menu.
"""
import ctypes
import os
import sys
from ctypes import wintypes

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase


def windows_of_the_foreground_process():
    """(handle, title, left, top, right, bottom) of every visible window of the process in front."""
    user = ctypes.windll.user32
    pid = wintypes.DWORD()
    user.GetWindowThreadProcessId(user.GetForegroundWindow(), ctypes.byref(pid))
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def each(window, _):
        owner = wintypes.DWORD()
        user.GetWindowThreadProcessId(window, ctypes.byref(owner))
        if owner.value == pid.value and user.IsWindowVisible(window):
            title, rect = ctypes.create_unicode_buffer(256), wintypes.RECT()
            user.GetWindowTextW(window, title, 256)
            user.GetWindowRect(window, ctypes.byref(rect))
            if rect.right > rect.left and rect.bottom > rect.top:
                found.append((window, title.value, rect.left, rect.top, rect.right, rect.bottom))
        return True

    user.EnumWindows(each, 0)
    return found


class PanelMenus(CurvyCase):
    SETTINGS = ("{ window: { x: 40, y: 40, width: 1360, height: 980 }, panels: { pyconsole: {}, node: {}, pyeditor: { collapsed: true }, "
                "document: { collapsed: true }, transform: { collapsed: true }, toolOptions: { hidden: true }, select: { hidden: true }, "
                "assets: { collapsed: true } } }")

    def setUp(self):
        self.make_settings_file(self.SETTINGS)
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        self.app.wait_idle()

    def in_dock(self, name):
        try:
            r, dock = self.app.find(name), self.app.find("rightArea")
        except newui_guitest.GuiTestError:
            return False
        return r.visible and r.w > 0 and r.h > 0 and dock.x <= r.x < dock.x + dock.w

    def menu_entries(self):
        return self.app.wait_until(self.app._popup_entries, "the menu to open")

    def choose(self, label):
        entry = self.app.wait_until(lambda: next((e for e in (self.app._popup_entries() or []) if e.text == label), None),
                                    "the menu to offer " + label)
        self.app.click_at(entry.box.center, False, False)
        self.app.wait_until(lambda: self.app._popup_entries() is None, "the menu to close after a click on " + label)
        self.app.wait_idle()

    def panels_menu(self, label):
        self.app.click("panelsButton", settle=False)                # the top bar's Panels button
        self.choose(label)

    def open_panel_menu(self, panel):
        r = self.app.find(panel)
        self.app.click_at((int(r.x + r.w - 38), int(r.y + 11)), settle=False)   # the "..." of its title bar

    def tool_windows(self):
        main = self.app.find("rootview")
        return [w for w in windows_of_the_foreground_process() if (w[4] - w[2]) < main.w * 0.8 and (w[4] - w[2]) > 100]

    def test_the_panels_menu_ticks_what_is_shown(self):
        self.app.click("panelsButton", settle=False)
        entries = {e.text: e.checked for e in self.menu_entries() if not e.separator}
        self.app.key_raw("escape")
        self.assertTrue(entries["Node"], entries)
        self.assertTrue(entries["Python Console"], entries)
        self.assertFalse(entries.get("Select by", entries.get("Select", True)), entries)
        self.assertIn("Hide panel dock", entries)

    def test_the_panels_menu_hides_and_shows_a_panel(self):
        self.assertTrue(self.in_dock("node"))
        self.panels_menu("Node")
        self.assertFalse(self.in_dock("node"))
        self.panels_menu("Node")
        self.assertTrue(self.in_dock("node"))

    def test_the_panels_menu_hides_and_shows_the_dock(self):
        self.panels_menu("Hide panel dock")
        self.assertFalse(self.in_dock("node"))
        self.panels_menu("Show panel dock")
        self.assertTrue(self.in_dock("node"))

    def test_collapse_on_a_panels_menu_folds_it(self):
        before = self.app.find("node").h
        self.open_panel_menu("node")
        self.choose("Collapse")
        self.assertLess(self.app.find("node").h, before / 2)
        self.open_panel_menu("node")
        self.choose("Expand")
        self.assertGreater(self.app.find("node").h, before / 2)

    def test_hide_on_a_panels_menu_takes_it_away(self):
        self.open_panel_menu("node")
        self.choose("Hide")
        self.assertFalse(self.in_dock("node"))

    def test_float_makes_a_tool_window_and_the_session_brings_it_back(self):
        before = len(self.tool_windows())
        self.open_panel_menu("node")
        self.choose("Float")
        self.app.wait_until(lambda: len(self.tool_windows()) == before + 1, "the tool window")
        self.assertFalse(self.in_dock("node"))
        main = max(windows_of_the_foreground_process(), key=lambda w: (w[4] - w[2]) * (w[5] - w[3]))
        ctypes.windll.user32.PostMessageW(main[0], 0x0010, 0, 0)    # WM_CLOSE to the main window: Alt+F4 would close the tool window
        self.app.wait_until(lambda: not self.app.running, "the app to exit")
        self.app = self.launch()
        self.addCleanup(self.app.close)
        self.app.bring_to_front()
        self.app.wait_idle()
        print("windows after the restart:", [w[1:] for w in windows_of_the_foreground_process()])
        self.app.wait_until(lambda: len(self.tool_windows()) == before + 1, "the tool window to come back")

    def test_dragging_a_title_bar_out_of_the_dock_tears_the_panel_off(self):
        before = len(self.tool_windows())
        panel, canvas = self.app.find("node"), self.app.find("canvas")
        grab = (int(panel.x + 90), int(panel.y + 11))
        self.app.drag(grab, (canvas.x + canvas.w // 2, canvas.y + canvas.h // 3), steps=20)
        self.app.wait_until(lambda: len(self.tool_windows()) == before + 1, "the tool window")
        self.assertFalse(self.in_dock("node"))


if __name__ == "__main__":
    newui_guitest.main()
