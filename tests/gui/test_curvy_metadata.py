r"""GUI checks of the Metadata tab of the Document panel (docs/io-plan.md MD-2) with the real mouse and keyboard: editing the fields, adding
and removing a custom field, pasting coordinates and a map link, and undo of each.

    python tests\gui\test_curvy_metadata.py --exe out\build\x64-release\curvy.exe

The fields are read back from the tab itself; undo and redo are pressed on the canvas.
"""
import ctypes
import ctypes.wintypes
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from curvyCase import CurvyCase
import newui_guitest

CF_UNICODETEXT = 13
GMEM_MOVEABLE = 0x0002


def set_clipboard(text):
    user = ctypes.windll.user32
    kernel = ctypes.windll.kernel32
    kernel.GlobalAlloc.restype = ctypes.c_void_p
    kernel.GlobalLock.restype = ctypes.c_void_p
    kernel.GlobalLock.argtypes = [ctypes.c_void_p]
    kernel.GlobalUnlock.argtypes = [ctypes.c_void_p]
    user.SetClipboardData.argtypes = [ctypes.c_uint, ctypes.c_void_p]
    data = text.encode("utf-16-le") + b"\x00\x00"
    handle = kernel.GlobalAlloc(GMEM_MOVEABLE, len(data))
    pointer = kernel.GlobalLock(handle)
    ctypes.memmove(pointer, data, len(data))
    kernel.GlobalUnlock(handle)
    if not user.OpenClipboard(None):
        raise RuntimeError("the clipboard is busy")
    try:
        user.EmptyClipboard()
        user.SetClipboardData(CF_UNICODETEXT, handle)
    finally:
        user.CloseClipboard()


def window_title():
    user = ctypes.windll.user32
    title = ctypes.create_unicode_buffer(256)
    user.GetWindowTextW(user.GetForegroundWindow(), title, 256)
    return title.value


class MetadataTab(CurvyCase):
    def setUp(self):
        self.make_settings_file("{ " + self.TALL_WINDOW + "panels: { document: { userBodyHeight: 900 }, node: { collapsed: true }, "
                                "transform: { collapsed: true }, pyeditor: { hidden: true }, pyconsole: { hidden: true }, toolOptions: { hidden: true }, "
                                "select: { hidden: true }, assets: { collapsed: true }, outline: { hidden: true }, animLayers: { hidden: true } } }")
        super().setUp()
        self.new_a4()
        if self.app.find("rightArea").w <= 0:
            self.toggle_properties()
        self.app.wait_until(lambda: self.app.find("rightArea").w > 0, "the right dock")
        tabs = self.app.find("documentTabs")
        self.app.click_at((tabs.x + 162, tabs.y + 14))                 # the third tab strip header, "Metadata"
        self.app.wait_until(lambda: self.app.find("metaTitle").w > 100, "the Metadata tab to lay out")
        self.app.wait_idle()

    def present(self, name):
        try:
            found = self.app.find(name)
            return found.w > 0 and found.visible
        except newui_guitest.GuiTestError:
            return False

    def type_into(self, name, text):
        self.app.click(name)
        self.app.key("ctrl+a")
        self.app.type(text)
        self.app.key("enter")
        self.app.wait_idle()

    def on_canvas(self, keys):
        canvas = self.app.find("canvas")
        self.app.click_at((canvas.x + 40, canvas.y + canvas.h - 40))   # the canvas takes the keyboard; the field it leaves commits
        self.app.key(keys)
        self.app.wait_idle()

    def test_the_tab_shows_every_section_inside_the_panel(self):
        for name in ("metaTitle", "metaAuthors", "metaDescription", "metaKeywords", "metaCopyright", "metaLicence", "metaNewName",
                     "metaAddField", "metaCoordinates", "metaAltitude", "metaPlace", "metaClearLocation", "metaSavedBy"):
            self.assertTrue(self.present(name), name)
        self.assertEqual("not saved yet", self.app.prop("metaFormatVersion", "text"))
        dock = self.app.find("rightArea")
        title = self.app.find("metaTitle")
        self.assertLessEqual(title.x + title.w, dock.x + dock.w, "the fields fit the dock's width")

    def test_typed_fields_are_kept_and_each_is_one_undo_step(self):
        self.type_into("metaTitle", "Harbour at dusk")
        self.type_into("metaAuthors", "Ann Lee,  Bo Chen")
        self.assertEqual("Ann Lee, Bo Chen", self.app.text_of("metaAuthors"), "the list as stored")
        self.assertTrue(window_title().endswith("*"), "an edit marks the document modified")
        self.on_canvas("ctrl+z")
        self.app.wait_until(lambda: self.app.text_of("metaAuthors") == "", "undo to take the authors away")
        self.assertEqual("Harbour at dusk", self.app.text_of("metaTitle"), "one step at a time")
        self.app.key("ctrl+z")
        self.app.wait_until(lambda: self.app.text_of("metaTitle") == "", "undo to take the title away")
        self.app.key("ctrl+shift+z")
        self.app.wait_until(lambda: self.app.text_of("metaTitle") == "Harbour at dusk", "redo to put the title back")

    def test_a_custom_field_is_added_edited_and_removed(self):
        self.app.click("metaNewName")
        self.app.type("Client")
        self.app.click("metaNewValue")
        self.app.type("Acme")
        self.app.click("metaAddField")
        self.app.wait_until(lambda: self.present("metaCustomName0"), "the field's row")
        self.assertEqual("Client", self.app.prop("metaCustomName0", "text"))
        self.assertEqual("Acme", self.app.text_of("metaCustomValue0"))
        self.assertEqual("", self.app.text_of("metaNewName"), "the add row empties")

        self.type_into("metaCustomValue0", "Acme Ltd")
        self.assertEqual("Acme Ltd", self.app.text_of("metaCustomValue0"))
        self.app.click("metaCustomRemove0")
        self.app.wait_until(lambda: not self.present("metaCustomName0"), "the row to go")
        self.on_canvas("ctrl+z")
        self.app.wait_until(lambda: self.present("metaCustomName0"), "undo to bring the field back")
        self.assertEqual("Acme Ltd", self.app.text_of("metaCustomValue0"))

    def test_pasted_coordinates_and_a_map_link_are_read(self):
        set_clipboard("48\u00b051'30\"N 2\u00b017'40\"E")
        self.app.click("metaCoordinates")
        self.app.key("ctrl+a")
        self.app.key("ctrl+v")
        self.app.key("enter")
        self.app.wait_until(lambda: self.app.text_of("metaCoordinates") == "48.858333, 2.294444", "the pasted coordinates to be read")
        self.assertEqual("", self.app.prop("metaLocationNote", "text"))

        set_clipboard("https://www.google.com/maps/place/Eiffel+Tower/@48.8583701,2.2919064,17z/data=!3d48.8583701!4d2.2944813")
        self.app.click("metaCoordinates")
        self.app.key("ctrl+a")
        self.app.key("ctrl+v")
        self.app.key("enter")
        self.app.wait_until(lambda: self.app.text_of("metaCoordinates") == "48.858370, 2.294481", "the link's place to be read")
        self.type_into("metaPlace", "Champ de Mars")

        self.type_into("metaCoordinates", "somewhere nice")
        self.assertIn("Could not read those coordinates", self.app.prop("metaLocationNote", "text"))
        self.on_canvas("ctrl+z")                                         # the place
        self.app.wait_until(lambda: self.app.text_of("metaPlace") == "", "undo to take the place away")
        self.app.key("ctrl+z")
        self.app.wait_until(lambda: self.app.text_of("metaCoordinates") == "48.858333, 2.294444", "undo to the pasted coordinates")


if __name__ == "__main__":
    newui_guitest.main()
