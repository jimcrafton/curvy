r"""A synthetic pen for the GUI tests: Windows' pointer injection (CreateSyntheticPointerDevice / InjectSyntheticPointerInput, Windows 10 1809 or
later) makes the app receive real WM_POINTER pen messages with pressure and tilt, as a tablet does, instead of the plain mouse messages SendInput makes.

    with SyntheticPen() as pen:
        pen.hover((x, y))
        pen.stroke([(x0, y0, 0.2), (x1, y1, 0.6), (x2, y2, 0.9)])      # down at the first point, a move to each other one, up at the last

Points are screen pixels, the same ones `app.find(name)` gives; pressure runs from 0 to 1. A stroke sends `interval` seconds between points
(default 8 ms, about a pen's report rate) so the app gets the moves one by one, as it does from a real pen.
"""
import ctypes
import time
from ctypes import wintypes

PT_PEN = 3
POINTER_FEEDBACK_NONE = 3

POINTER_FLAG_NEW = 0x00000001
POINTER_FLAG_INRANGE = 0x00000002
POINTER_FLAG_INCONTACT = 0x00000004
POINTER_FLAG_FIRSTBUTTON = 0x00000010
POINTER_FLAG_PRIMARY = 0x00002000
POINTER_FLAG_CONFIDENCE = 0x00004000
POINTER_FLAG_DOWN = 0x00010000
POINTER_FLAG_UPDATE = 0x00020000
POINTER_FLAG_UP = 0x00040000

PEN_MASK_PRESSURE = 0x1
PEN_MASK_ROTATION = 0x2
PEN_MASK_TILT_X = 0x4
PEN_MASK_TILT_Y = 0x8

PEN_FLAG_ERASER = 0x4
PEN_FLAG_INVERTED = 0x2


class POINTER_INFO(ctypes.Structure):
    _fields_ = [
        ("pointerType", wintypes.DWORD),
        ("pointerId", wintypes.UINT),
        ("frameId", wintypes.UINT),
        ("pointerFlags", wintypes.DWORD),
        ("sourceDevice", wintypes.HANDLE),
        ("hwndTarget", wintypes.HWND),
        ("ptPixelLocation", wintypes.POINT),
        ("ptHimetricLocation", wintypes.POINT),
        ("ptPixelLocationRaw", wintypes.POINT),
        ("ptHimetricLocationRaw", wintypes.POINT),
        ("dwTime", wintypes.DWORD),
        ("historyCount", wintypes.UINT),
        ("InputData", wintypes.INT),
        ("dwKeyStates", wintypes.DWORD),
        ("PerformanceCount", ctypes.c_uint64),
        ("ButtonChangeType", wintypes.DWORD),
    ]


class POINTER_PEN_INFO(ctypes.Structure):
    _fields_ = [
        ("pointerInfo", POINTER_INFO),
        ("penFlags", wintypes.DWORD),
        ("penMask", wintypes.DWORD),
        ("pressure", wintypes.UINT),
        ("rotation", wintypes.UINT),
        ("tiltX", wintypes.INT),
        ("tiltY", wintypes.INT),
    ]


class POINTER_TOUCH_INFO(ctypes.Structure):
    _fields_ = [
        ("pointerInfo", POINTER_INFO),
        ("touchFlags", wintypes.DWORD),
        ("touchMask", wintypes.DWORD),
        ("rcContact", wintypes.RECT),
        ("rcContactRaw", wintypes.RECT),
        ("orientation", wintypes.UINT),
        ("pressure", wintypes.UINT),
    ]


class _INFO_UNION(ctypes.Union):
    _fields_ = [("touchInfo", POINTER_TOUCH_INFO), ("penInfo", POINTER_PEN_INFO)]


class POINTER_TYPE_INFO(ctypes.Structure):
    _anonymous_ = ("u",)
    _fields_ = [("type", wintypes.DWORD), ("u", _INFO_UNION)]


_user32 = ctypes.WinDLL("user32", use_last_error=True)
_user32.CreateSyntheticPointerDevice.argtypes = [wintypes.DWORD, wintypes.ULONG, wintypes.DWORD]
_user32.CreateSyntheticPointerDevice.restype = wintypes.HANDLE
_user32.InjectSyntheticPointerInput.argtypes = [wintypes.HANDLE, ctypes.POINTER(POINTER_TYPE_INFO), wintypes.UINT]
_user32.InjectSyntheticPointerInput.restype = wintypes.BOOL
_user32.DestroySyntheticPointerDevice.argtypes = [wintypes.HANDLE]
_user32.DestroySyntheticPointerDevice.restype = None


class SyntheticPenError(RuntimeError):
    pass


class SyntheticPen:
    """One injected pen. Use it as a context manager (the device is destroyed on exit)."""

    def __init__(self, interval=0.008):
        self.interval = interval
        self._device = None
        self._frame = 0
        self._in_range = False

    def __enter__(self):
        self._device = _user32.CreateSyntheticPointerDevice(PT_PEN, 1, POINTER_FEEDBACK_NONE)
        if not self._device:
            raise SyntheticPenError("CreateSyntheticPointerDevice failed (error %d): pointer injection needs Windows 10 1809 or later" %
                                    ctypes.get_last_error())
        return self

    def __exit__(self, *exc):
        if self._device:
            if self._in_range:
                try:
                    self._send(self._last, 0, POINTER_FLAG_UPDATE, 0.0)
                except SyntheticPenError:
                    pass
            _user32.DestroySyntheticPointerDevice(self._device)
            self._device = None
        return False

    def _send(self, point, pressure, flags, tilt, tilt_y=0.0):
        info = POINTER_TYPE_INFO()
        info.type = PT_PEN
        pen = info.penInfo
        pen.pointerInfo.pointerType = PT_PEN
        pen.pointerInfo.pointerId = 0
        pen.pointerInfo.frameId = self._frame
        pen.pointerInfo.pointerFlags = flags | POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE
        pen.pointerInfo.ptPixelLocation.x = int(point[0])
        pen.pointerInfo.ptPixelLocation.y = int(point[1])
        pen.penFlags = 0
        pen.penMask = PEN_MASK_PRESSURE | PEN_MASK_TILT_X | PEN_MASK_TILT_Y
        pen.pressure = int(max(0.0, min(1.0, pressure)) * 1024)
        pen.tiltX = int(tilt)
        pen.tiltY = int(tilt_y)
        self._frame += 1
        self._last = point
        if not _user32.InjectSyntheticPointerInput(self._device, ctypes.byref(info), 1):
            raise SyntheticPenError("InjectSyntheticPointerInput failed (error %d)" % ctypes.get_last_error())

    def hover(self, point):
        """The pen over `point` without touching: the first call brings it into range."""
        flags = POINTER_FLAG_INRANGE | (POINTER_FLAG_UPDATE if self._in_range else POINTER_FLAG_NEW)
        self._send(point, 0.0, flags, 0)
        self._in_range = True

    def down(self, point, pressure=0.5, tilt=0):
        if not self._in_range:
            self.hover(point)
        self._send(point, pressure, POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON | POINTER_FLAG_DOWN, tilt)

    def move(self, point, pressure=0.5, tilt=0):
        self._send(point, pressure, POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_FIRSTBUTTON | POINTER_FLAG_UPDATE, tilt)

    def up(self, point):
        self._send(point, 0.0, POINTER_FLAG_INRANGE | POINTER_FLAG_UP, 0)

    def stroke(self, points, tilt=0):
        """`points` are (x, y) or (x, y, pressure); down at the first, a move to each of the others, up at the last. Returns the seconds each
        point took to inject, so a caller can see a slow app."""
        def pressure(p):
            return p[2] if len(p) > 2 else 0.5
        self.hover(points[0][:2])
        time.sleep(self.interval)
        self.down(points[0][:2], pressure(points[0]), tilt)
        seconds = []
        try:
            for p in points[1:]:
                time.sleep(self.interval)
                started = time.perf_counter()
                self.move(p[:2], pressure(p), tilt)
                seconds.append(time.perf_counter() - started)
        finally:
            self.up(points[-1][:2])
        return seconds
