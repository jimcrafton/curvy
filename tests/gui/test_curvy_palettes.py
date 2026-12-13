r"""GUI check of the palettes with the real mouse and keyboard: the menus, rename field and drag of the Swatches tab, importing a palette file
and making a palette from a picture through the native file dialogs, and the swatch strip of the colour card.

    python tests\gui\test_curvy_palettes.py --exe out\build\x64-release\curvy.exe

The Swatches tab is read back through the console; the colour card's strip is read from the saved file.
"""
import ctypes
import os
import re
import struct
import sys
import time
import zlib
from ctypes import wintypes

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import curvyPaths
import newui_guitest
import test_curvy_graphview as graphview
from test_curvy_keyboard import KeyboardCase
from curvyCase import CurvyCase


def window_title():
    user = ctypes.windll.user32
    title = ctypes.create_unicode_buffer(256)
    user.GetWindowTextW(user.GetForegroundWindow(), title, 256)
    return title.value


def window_bottom():
    """The bottom edge of the foreground window's client area, in screen points."""
    user = ctypes.windll.user32
    window = user.GetForegroundWindow()
    client, corner = wintypes.RECT(), wintypes.POINT(0, 0)
    user.GetClientRect(window, ctypes.byref(client))
    user.ClientToScreen(window, ctypes.byref(corner))
    return corner.y + client.bottom


def pick_from_popup(case, label):
    entry = case.app.wait_until(lambda: next((e for e in (case.app._popup_entries() or []) if e.text == label), None),
                                "the menu to offer " + label)
    case.app.click_at(entry.box.center, False, False)
    time.sleep(0.3)


def popup_labels(case):
    entries = case.app.wait_until(case.app._popup_entries, "the menu to open")
    return {e.text: e.enabled for e in entries if not e.separator}


def write_png(path, colours, side=40):
    """A picture of equal vertical bands of the colours."""
    row = b"\x00" + b"".join(bytes(colours[x * len(colours) // side]) for x in range(side))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", side, side, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(row * side)) + chunk(b"IEND", b""))


def write_aco(path, colours):
    """A version 1 Photoshop colour table of RGB colours."""
    with open(path, "wb") as f:
        f.write(struct.pack(">HH", 1, len(colours)))
        for r, g, b in colours:
            f.write(struct.pack(">HHHHH", 0, r * 257, g * 257, b * 257, 0))


class SwatchesTabCase(KeyboardCase):
    def setUp(self):
        self.make_settings_file("{ window: { x: 40, y: 40, width: 1360, height: 980 }, panels: { document: { userBodyHeight: 520 }, pyconsole: { userBodyHeight: 120 }, "
                                "node: { collapsed: true }, transform: { collapsed: true }, pyeditor: { collapsed: true }, toolOptions: { hidden: true }, "
                                "select: { hidden: true }, assets: { collapsed: true }, outline: { hidden: true } } }")
        CurvyCase.setUp(self)
        self.open_document()
        tabs = self.app.find("documentTabs")
        self.app.click_at((tabs.x + 95, tabs.y + 14))                  # the "Swatches" header
        self.app.wait_until(lambda: self.app.find("swatchGrid").w > 100, "the Swatches tab to lay out")
        self.app.wait_idle()

    def names(self):
        return eval(self.read("[p.name for p in doc.palettes]"))

    def sizes(self):
        return eval(self.read("[len(p.swatches) for p in doc.palettes]"))

    def more(self, label):
        self.app.click("moreButton", settle=False)
        pick_from_popup(self, label)

    def tile(self, index):
        grid = self.app.find("swatchGrid")
        columns = max(1, int((grid.w + 5) // 34))
        return (int(grid.x + (index % columns) * 34 + 14), int(grid.y + (index // columns) * 34 + 14))


class PaletteMenus(SwatchesTabCase):
    def test_new_duplicate_and_delete(self):
        first = self.names()
        self.more("New palette")
        self.app.wait_idle()
        self.assertEqual(len(first) + 1, len(self.names()))
        self.more("Duplicate")
        self.app.wait_idle()
        self.assertEqual(len(first) + 2, len(self.names()))
        self.more("Delete")
        self.app.wait_idle()
        self.assertEqual(len(first) + 1, len(self.names()))

    def test_one_palette_cannot_be_deleted(self):
        self.app.click("moreButton", settle=False)
        labels = popup_labels(self)
        self.app.key_raw("escape")
        self.assertNotIn("Delete", labels)

    def test_rename_types_over_the_name(self):
        self.more("Rename...")
        self.app.wait_idle()
        self.app.type("Skies")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual(["Skies"], self.names())

    def test_rename_keeps_a_typed_accent(self):
        self.more("Rename...")
        self.app.wait_idle()
        self.app.type("Caf\N{LATIN SMALL LETTER E WITH ACUTE}")
        self.app.key("enter")
        self.app.wait_idle()
        self.assertEqual(["Caf\N{LATIN SMALL LETTER E WITH ACUTE}"], self.names())

    def test_the_name_button_switches_between_palettes_and_recent(self):
        self.more("New palette")
        self.app.wait_idle()
        names = self.names()
        self.app.click("paletteName", settle=False)
        pick_from_popup(self, names[0])
        self.app.wait_idle()
        self.assertEqual("0", self.read("doc.active_palette"))
        self.app.click("paletteName", settle=False)
        pick_from_popup(self, "Recent (automatic)")
        self.app.wait_idle()
        self.assertEqual("Recent", self.app.prop("paletteName", "text"))

    def test_delete_on_a_swatch_menu_removes_it(self):
        before = self.sizes()[0]
        self.app.click_at(self.tile(2), button="right", settle=False)
        pick_from_popup(self, "Delete")
        self.app.wait_idle()
        self.assertEqual(before - 1, self.sizes()[0])


class PaletteFiles(SwatchesTabCase):
    def choose_file(self, path):
        self.app.wait_for_dialog()
        time.sleep(1.0)                                                # typing at once loses the first characters of the path
        self.app.type_raw(path)
        self.app.key_raw("enter")

    def test_a_colour_table_file_is_imported_as_a_palette(self):
        path = os.path.join(self._settings_dir.name, "three.aco")
        write_aco(path, [(255, 0, 0), (0, 255, 0), (0, 0, 255)])
        self.more("Import palette (.ase, .aco)...")
        self.choose_file(path)
        self.app.wait_idle()
        self.assertEqual(2, len(self.names()))
        self.assertEqual(3, self.sizes()[-1])

    DIALOG = "New palette from image"

    def open_picture_dialog(self, colours):
        path = os.path.join(self._settings_dir.name, "bands.png")
        write_png(path, colours)
        self.more("New palette from image...")
        self.choose_file(path)
        self.app.wait_until(lambda: self.present("newName") and window_title() == self.DIALOG, "the palette dialog")
        self.app.wait_idle()
        time.sleep(0.5)

    def close_with_key(self, key):
        self.app.key_raw(key)
        self.app.wait_until(lambda: window_title() != self.DIALOG, "the dialog to close")
        self.app.wait_idle()

    def test_the_ok_and_cancel_buttons_are_inside_the_dialog_window(self):
        self.open_picture_dialog([(220, 40, 40), (40, 180, 60)])
        bottom = window_bottom()
        buttons = {name: self.app.find(name) for name in ("ok", "cancel")}
        self.close_with_key("escape")
        for name, r in buttons.items():
            self.assertLessEqual(r.y + r.h, bottom, "%s ends at %d, the window at %d" % (name, r.y + r.h, bottom))

    def test_create_makes_a_palette_of_the_pictures_colours(self):
        self.open_picture_dialog([(220, 40, 40), (40, 180, 60), (40, 60, 220), (240, 220, 40)])
        self.app.click("ok", settle=False)
        self.app.wait_until(lambda: window_title() != self.DIALOG, "the dialog to close")
        self.app.wait_idle()
        self.assertEqual(2, len(self.names()))
        self.assertEqual("bands", self.names()[-1])
        self.assertEqual(4, self.sizes()[-1])

    def test_escape_in_the_picture_dialog_adds_nothing(self):
        self.open_picture_dialog([(220, 40, 40), (40, 180, 60)])
        self.close_with_key("escape")
        self.assertEqual(1, len(self.names()))


class ColourCardStrip(graphview.GraphViewCase):
    """The swatch strip of the colour card in the graph's Node panel."""
    open_colour_card_of_the_first_fill = graphview.ColourCard.open_colour_card_of_the_first_fill

    def setUp(self):
        super().setUp()
        self.open_colour_card_of_the_first_fill()

    def more(self, label):
        strip = self.app.find("SwatchStrip")
        self.app.click_at((strip.x + strip.w - 12, strip.y + 11), settle=False)   # the "..." button at the right of the heading
        pick_from_popup(self, label)
        self.app.wait_idle()

    def palettes_in_file(self):
        """(name, colours) of each palette in the saved file."""
        self.save()
        with open(self.path, encoding="utf-8") as f:
            text = f.read()
        block = text[text.index("palettes:"):]
        parts = re.split(r'\{\s*name:\s*"([^"]*)",\s*swatches:\s*\[', block)
        return [(parts[i], len(re.findall(r"color:", parts[i + 1].split("]\n        }")[0]))) for i in range(1, len(parts), 2)]

    def test_rename_takes_typing_straight_away(self):
        before = [name for name, _ in self.palettes_in_file()]
        self.more("New palette")
        self.more("Rename...")
        self.app.key("ctrl+a")
        self.app.type("Dusk")
        self.app.key_raw("enter")                                  # if the "..." button kept the keys, this opens its menu again
        time.sleep(0.6)
        if self.app._popup_entries() is not None:
            self.app.key_raw("escape")
            time.sleep(0.3)
        self.app.wait_idle()
        self.assertEqual(before + ["Dusk"], [name for name, _ in self.palettes_in_file()])

    def test_delete_asks_before_the_palette_goes(self):
        self.more("New palette")
        before = [name for name, _ in self.palettes_in_file()]
        self.more("Delete...")
        self.assertEqual(before, [name for name, _ in self.palettes_in_file()], "nothing goes before OK")

    def test_dragging_a_tile_reorders_the_strip(self):
        first, fifth = self.tile_point(0), self.tile_point(4)
        before = [self.tile_colour(i) for i in range(5)]
        self.app.drag(first, fifth, steps=12)
        self.app.wait_idle()
        after = [self.tile_colour(i) for i in range(5)]
        self.assertEqual(before[0], after[4], "the dragged swatch landed on the drop tile")
        self.assertEqual(before[1:5], after[0:4])

    tile_point = graphview.ColourCard.tile_point
    tile_colour = graphview.ColourCard.tile_colour


if __name__ == "__main__":
    newui_guitest.main()
