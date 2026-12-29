"""Typing a path into a native file dialog. The dialog comes to the front, and gives its file name box the keyboard, before it has set the
box up, so what is typed at once can lose its first characters: this looks at what the box holds and types again until it is the path."""
import ctypes
from ctypes import wintypes

from newui_guitest import GuiTestError

WM_GETTEXT, SMTO_ABORTIFHUNG = 0x000D, 0x0002


class GuiThreadInfo(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.DWORD), ("flags", wintypes.DWORD), ("hwndActive", wintypes.HWND), ("hwndFocus", wintypes.HWND),
                ("hwndCapture", wintypes.HWND), ("hwndMenuOwner", wintypes.HWND), ("hwndMoveSize", wintypes.HWND),
                ("hwndCaret", wintypes.HWND), ("rcCaret", wintypes.RECT)]


_user = ctypes.WinDLL("user32")
_user.GetGUIThreadInfo.argtypes = [wintypes.DWORD, ctypes.POINTER(GuiThreadInfo)]
_user.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
_user.SendMessageTimeoutW.argtypes = [wintypes.HWND, wintypes.UINT, ctypes.c_size_t, ctypes.c_void_p, wintypes.UINT, wintypes.UINT,
                                      ctypes.POINTER(ctypes.c_size_t)]


def _focused_box():
    """The text box that has the keyboard in the window in front, or None."""
    info = GuiThreadInfo(cbSize=ctypes.sizeof(GuiThreadInfo))
    if not _user.GetGUIThreadInfo(0, ctypes.byref(info)) or not info.hwndFocus:
        return None
    name = ctypes.create_unicode_buffer(64)
    _user.GetClassNameW(info.hwndFocus, name, 64)
    return info.hwndFocus if name.value == "Edit" else None


def _text(box):
    buffer, result = ctypes.create_unicode_buffer(1024), ctypes.c_size_t()
    _user.SendMessageTimeoutW(box, WM_GETTEXT, 1024, ctypes.cast(buffer, ctypes.c_void_p), SMTO_ABORTIFHUNG, 1000, ctypes.byref(result))
    return buffer.value


def choose_file(app, path):
    """Waits for the file dialog, types the path and presses Return once the box holds all of it."""
    app.wait_for_dialog()
    box = app.wait_until(_focused_box, "the file name box to take the keyboard")
    for _ in range(4):
        app.key_raw("ctrl+a")
        app.type_raw(path)
        try:
            app.wait_until(lambda: _text(box) == path, "the path", timeout=1.0)
            break
        except GuiTestError:
            pass   # the dialog was still setting itself up and replaced what was typed first
    else:
        raise GuiTestError("the file name box says %r, not %r" % (_text(box), path))
    app.key_raw("enter")
