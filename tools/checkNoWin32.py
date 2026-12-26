"""Fails on Win32 in curvy's src and include: a Windows SDK header, a newui/win32/ header, toHWND and the rest of newui::win32, a Win32
call, type or constant, _WIN32 or a #pragma comment(lib). Win32 stays inside newui; curvy uses newui's platform-neutral API.

    python tools/checkNoWin32.py [--root <curvy>] [--stamp <file>]
    python tools/checkNoWin32.py --self-test

A call is found by its W name (3rdparty/newui/tools/win32WideNames.txt), by a global :: before a capital, or by its name in FUNCTIONS.
Comments and string literals are not looked at, nor a function name after "." or "->" or qualified by a class.
The build runs this (CMakeLists.txt), and so does curvyTests (tests/test_nowin32.cpp).
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

HEADER = re.compile(
    r"(?:windows|windowsx|windef|winbase|winuser|wingdi|winnt|winreg|winerror|winnls|winver|wincon|wincodec|wincrypt|winsock2?|ws2tcpip|wininet|"
    r"winhttp|winioctl|winspool|shellapi|shell?scalingapi|shlobj\w*|shlwapi|shobjidl\w*|shtypes|knownfolders|propsys|propkey|propvarutil|psapi|"
    r"tlhelp32|dbghelp|commctrl|commdlg|richedit|richole|textserv|ole2?|oleidl|oleauto|objbase|objidl|unknwn|combaseapi|comdef|comutil|"
    r"atl\w+|uxtheme|vssym32|vsstyle|dwmapi|imm|msctf|mmsystem|gdiplus|d2d1\w*|d3d\w+|dxgi\w*|dwrite\w*|dcomp\w*|dinput|xinput|"
    r"versionhelpers|sdkddkver|processthreadsapi|libloaderapi|fileapi|handleapi|errhandlingapi|synchapi|sysinfoapi|stringapiset|"
    r"memoryapi|minwindef|minwinbase|intsafe|tchar|uiautomation\w*|activscp|initguid|bcrypt|rpc|userenv|timeapi)\.h$|^(?:wrl|winrt)/", re.I)

FUNCTIONS = set("""
AdjustWindowRect AdjustWindowRectEx AllocConsole AttachConsole AttachThreadInput BeginPaint BitBlt BringWindowToTop ClientToScreen
CloseClipboard CloseHandle CoCreateInstance CoInitialize CoInitializeEx CoTaskMemFree CoUninitialize CreateCompatibleBitmap
CreateCompatibleDC CreateToolhelp32Snapshot DeleteDC DestroyCursor DestroyIcon DestroyMenu DestroyWindow DwmSetWindowAttribute
EmptyClipboard EnableWindow EndPaint EnumChildWindows EnumDisplayMonitors EnumThreadWindows EnumWindows FlashWindow FlashWindowEx
FreeConsole FreeLibrary GetACP GetActiveWindow GetAncestor GetAsyncKeyState GetCapture GetCaretBlinkTime GetClientRect GetClipboardData
GetConsoleWindow GetCurrentProcess GetCurrentProcessId GetCurrentThread GetCurrentThreadId GetCursorPos GetDC GetDesktopWindow
GetDeviceCaps GetDoubleClickTime GetDpiForMonitor GetDpiForSystem GetDpiForWindow GetExitCodeProcess GetForegroundWindow GetKeyState
GetKeyboardLayout GetKeyboardState GetLastError GetLocalTime GetMessagePos GetNativeSystemInfo GetOEMCP GetProcAddress GetProcessHeap
GetProcessMemoryInfo GetStdHandle GetSysColor GetSystemInfo GetSystemMetrics GetSystemTime GetTickCount GetTickCount64 GetUserDefaultLCID
GetWindowDC GetWindowPlacement GetWindowRect GetWindowThreadProcessId GlobalAlloc GlobalFree GlobalLock GlobalMemoryStatusEx GlobalUnlock
InvalidateRect IsIconic IsWindow IsWindowVisible IsZoomed KillTimer LocalFree MessageBeep MonitorFromPoint MonitorFromRect
MonitorFromWindow MoveWindow MsgWaitForMultipleObjects MultiByteToWideChar OleInitialize OpenClipboard OpenProcess PostQuitMessage
Process32First Process32Next QueryPerformanceCounter QueryPerformanceFrequency RedrawWindow RegCloseKey RegisterHotKey ReleaseCapture
ReleaseDC ScreenToClient SendInput SetActiveWindow SetCapture SetClipboardData SetCursor SetCursorPos SetForegroundWindow
SetProcessDpiAwarenessContext SetTimer SetWindowPlacement SetWindowPos ShowCursor ShowWindow TerminateProcess TrackPopupMenu
TrackPopupMenuEx TranslateMessage UpdateWindow VirtualAlloc VirtualFree WaitForMultipleObjects WaitForSingleObject WideCharToMultiByte
WindowFromPoint keybd_event mouse_event
""".split())

NEVER = re.compile(
    r"\b(?:to(?:HWND|HDC|HINSTANCE|HCURSOR|HICON|HMENU|HBITMAP|HFONT|RECT|POINT)|from(?:RECT|POINT)|win32(?=\s*::)|_?WIN(?:32|64)|_WIN32_WINNT|WINVER|NOMINMAX|WIN32_LEAN_AND_MEAN|"
    r"HWND|HINSTANCE|HMODULE|HMONITOR|HDC|HGDIOBJ|HBITMAP|HBRUSH|HICON|HCURSOR|HMENU|HFONT|HKEY|HRESULT|HGLOBAL|HHOOK|HKL|HIMC|HANDLE|"
    r"DWORD|DWORD_PTR|LONG_PTR|UINT_PTR|ULONG_PTR|LPARAM|WPARAM|LRESULT|LPCWSTR|LPWSTR|LPCSTR|LPSTR|LPVOID|LPRECT|LPPOINT|COLORREF|WNDPROC|"
    r"RECT|POINT|MSG|BOOL|WINAPI|CALLBACK|APIENTRY|WINDOWPLACEMENT|MONITORINFO|PAINTSTRUCT|SYSTEMTIME|FILETIME|LARGE_INTEGER|"
    r"PROCESS_MEMORY_COUNTERS\w*|INVALID_HANDLE_VALUE|MAX_PATH|"
    r"(?:VK|WM|SW|SWP|WS|WS_EX|SM|SPI|GWL|GWLP|HWND|HKEY|MONITOR|CP|PM|PROCESS|TH32CS|MB|IDC|IDI|KEYEVENTF|MOUSEEVENTF|INPUT|WPF|SEE_MASK|CF|"
    r"GMEM|MK|HT|RRF|WAIT|ERROR)_[A-Z][A-Z0-9_]*)\b")

COMMENT_OR_TEXT = re.compile(
    r'(//[^\n]*|/\*.*?\*/)|(R"(\w*)\(.*?\)\3"|"(?:\\.|[^"\\\n])*"|(?<![0-9A-Fa-f])\'(?:\\.|[^\'\\\n])+\')', re.S)
INCLUDE = re.compile(r'^\s*#\s*(?:include|import)\s*[<"]([^>"]+)[>"]')
PRAGMA = re.compile(r"^\s*#\s*pragma\s+comment\b")
GLOBAL_CALL = re.compile(r"(?<![\w>:])::\s*([A-Z]\w*)\s*\(")
CALL = re.compile(r"(?<![\w.])(?<!->)(?<!::)([A-Za-z_]\w*)\s*\(")


def blank(text):
    return re.sub(r"[^\n]", " ", text)


def problemsIn(text, wideNames):
    withoutComments = COMMENT_OR_TEXT.sub(lambda m: blank(m.group()) if m.group(1) else m.group(), text)
    code = COMMENT_OR_TEXT.sub(lambda m: blank(m.group()), text)
    found = []
    for number, (line, bare) in enumerate(zip(withoutComments.split("\n"), code.split("\n")), 1):
        include = INCLUDE.match(line)
        if include:
            path = include.group(1).replace("\\", "/")
            if HEADER.search(path) and not path.lower().startswith(("curvy/", "newui/", "jitnodes/")):
                found.append((number, path, "is a Windows header"))
            elif "newui/win32/" in path:
                found.append((number, path, "is newui's Win32 side"))
            continue
        if PRAGMA.match(bare):
            found.append((number, "#pragma comment", "links a Windows library"))
        names = {m.group(1) for m in GLOBAL_CALL.finditer(bare)}
        for match in CALL.finditer(bare):
            name = match.group(1)
            if name in FUNCTIONS or (name.endswith("W") and name[:-1] in wideNames):
                names.add(name)
        found += [(number, name, "is a Win32 call") for name in sorted(names)]
        found += [(number, name, "is Win32") for name in sorted({m.group() for m in NEVER.finditer(bare)} - names)]
    return found


def readWideNames(root):
    with open(os.path.join(root, "3rdparty", "newui", "tools", "win32WideNames.txt"), encoding="utf-8") as file:
        return set(file.read().split())


def problemsUnder(root):
    """(number of files read, one line of text per problem)"""
    wideNames = readWideNames(root)
    files = 0
    problems = []
    for folder in ("src", "include"):
        for path, _, entries in os.walk(os.path.join(root, folder)):
            for entry in sorted(entries):
                if entry.endswith((".cpp", ".h", ".in")):
                    files += 1
                    full = os.path.join(path, entry)
                    with open(full, encoding="utf-8", errors="replace") as file:
                        problems += ["%s(%d): error: %s %s" % (full, number, name, why) for number, name, why in problemsIn(file.read(), wideNames)]
    return files, problems


def selfTest(wideNames):
    """The snippets judged wrongly."""
    refused = ["#include <windows.h>", "#  include <Windows.h>  // why", '#include "shellapi.h"', "#include <psapi.h>",
               "#include <newui/win32/nativehandles.h>", '#include "newui/win32/geometryconv.h"', "auto h = toHWND(x);", "using namespace newui::win32::x;",
               "::Beep(1, 2);", "if (GetKeyState(k) < 0) {}", "x = ShellExecuteW(a);", "DWORD n = 0;", "f(VK_ESCAPE);", "#ifdef _WIN32",
               '#pragma comment(lib, "user32")', "::GetCursorPos(&at);", "#define NOMINMAX", "case WM_CLOSE:"]
    allowed = ["// GetKeyState(VK_SHIFT), windows.h", "/* #include <windows.h>\n */", 'log("GetACP() is not CP_UTF8, HWND");', "loop.GetMessageW();",
               "view->SetTimer(3);", "Clock::GetTickCount();", "#include <newui/system.h>", "#include <newui/frame.h>", "newui::isKeyDown(newui::vkEscape);",
               "NativeWindowHandle h = frame.frameHandle();", "::curvy::run();", "std::vector<int>::size_type n;", "const int n = 1'000;",
               "Rect where; Point at;", "frame.maximize();", "#include \"curvy/base/utf8.h\"", "a::B::C(1);"]
    return [t for t in refused if len(problemsIn(t, wideNames)) < 1] + [t for t in allowed if problemsIn(t, wideNames)]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", default=ROOT)
    parser.add_argument("--stamp")
    parser.add_argument("--self-test", action="store_true")
    options = parser.parse_args()
    if options.self_test:
        wrong = selfTest(readWideNames(options.root))
        for text in wrong:
            print("self-test: wrong answer for " + repr(text))
        print("self-test " + ("FAILED" if wrong else "ok"))
        return 1 if wrong else 0
    files, problems = problemsUnder(options.root)
    for problem in problems:
        print(problem)
    if files == 0:
        print("checkNoWin32: no sources under " + options.root)
    if problems or files == 0:
        return 1
    if options.stamp:
        with open(options.stamp, "w") as file:
            file.write("ok\n")
    print("checkNoWin32: ok, %d files" % files)
    return 0


if __name__ == "__main__":
    sys.exit(main())
