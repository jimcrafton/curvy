r"""GUI check of the recent documents in the middle of the top bar (docs/shell-plan.md S8 stage 3) with the real mouse: the pointer over
the snapshots opens the magnifying dock below the bar, a click on a magnified snapshot below the bar opens its document, moving away closes
the dock; + offers New... and Open..., the caret every recent document.

    python tests\gui\test_curvy_recentdocuments.py --exe out\build\x64-release\curvy.exe
"""
import json
import os
import shutil
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
from curvyCase import CurvyCase

TILE_WIDTH, TILE_HEIGHT, GAP, SPREAD = 44.0, 28.0, 6.0, 200.0   # DockMetrics and RecentDocumentsDock::kSpread
NAMES = ("layersAndGroups", "lots-o-shapes")


class RecentDocuments(CurvyCase):
    def setUp(self):
        self._files = tempfile.TemporaryDirectory()
        self.addCleanup(self._files.cleanup)
        self.paths = []
        for name in NAMES:
            path = os.path.join(self._files.name, name + ".curvy")
            shutil.copyfile(os.path.join(curvyPaths.SAMPLES_DIR, name + ".curvy"), path)
            self.paths.append(path)
        self.make_settings_file("{ workspace: { topBarMiddle: \"recent\", recentDocuments: %s } }" % json.dumps(self.paths))
        super().setUp()

    # Rest snapshot i's centre, and a point `below` DIPs under the bar in its column, in screen pixels.
    def tile_point(self, index, below=None):
        view = self.app.find("recentDocuments")
        dock = self.app.find("recentDocumentsDock")
        scale = view.h / TILE_HEIGHT
        x = dock.x + (SPREAD + index * (TILE_WIDTH + GAP) + TILE_WIDTH / 2.0) * scale
        y = view.y + (TILE_HEIGHT / 2.0 if below is None else TILE_HEIGHT + below) * scale
        return (int(x), int(y))

    def dock_shown(self):
        return self.app.find("recentDocumentsDock").visible

    def move(self, point):
        self.app.bring_to_front()
        self.app._move_to(point)
        time.sleep(0.05)

    def test_hovering_opens_the_dock_and_a_click_below_the_bar_opens_the_document(self):
        self.assertFalse(self.dock_shown())
        self.move(self.tile_point(1))
        self.app.wait_until(self.dock_shown, "the dock to open")
        for step in range(1, 7):                        # down the column of the magnified snapshot, out of the bar
            self.move(self.tile_point(1, below=step * 3.0))
        time.sleep(0.5)                                 # the springs settle
        self.assertTrue(self.dock_shown(), "the dock stays open while the pointer is on a magnified snapshot below the bar")
        self.app.click_at(self.tile_point(1, below=18.0))
        self.app.wait_until(lambda: self.hint_keys() == "Opened %s.curvy" % NAMES[1], "the document to open")

    def test_moving_away_closes_the_dock(self):
        self.move(self.tile_point(0))
        self.app.wait_until(self.dock_shown, "the dock to open")
        canvas = self.app.find("canvas")
        self.move((canvas.x + canvas.w // 2, canvas.y + canvas.h // 2))
        self.app.wait_until(lambda: not self.dock_shown(), "the dock to close")

    def menu_at(self, point):
        self.app.click_at(point, settle=False)
        entries = self.app.wait_until(self.app._popup_entries, "the menu to open")
        labels = [self.menu_label(e) for e in entries if not e.separator]
        self.app.key_raw("escape")
        self.app.wait_until(lambda: self.app._popup_entries() is None, "the menu to close")
        self.app.wait_idle()
        return labels

    def test_plus_and_the_caret_offer_their_menus(self):
        view = self.app.find("recentDocuments")
        scale = view.h / TILE_HEIGHT
        row_end = self.tile_point(len(NAMES) - 1)[0] + TILE_WIDTH / 2.0 * scale
        middle_y = int(view.y + view.h / 2)
        self.assertEqual(["New...", "Open..."], self.menu_at((int(row_end + (8 + 12) * scale), middle_y)))
        self.assertEqual(list(NAMES), self.menu_at((int(row_end + (8 + 24 + 8) * scale), middle_y)))


if __name__ == "__main__":
    newui_guitest.main()
