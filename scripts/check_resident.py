"""Интерактивный стенд Windows 10: только кнопки запущенной копии --tray --demo."""
import ctypes as ct
from ctypes import wintypes as wt
import subprocess
import sys
import time

user = ct.WinDLL("user32", use_last_error=True)
user.FindWindowExW.argtypes = [wt.HWND, wt.HWND, wt.LPCWSTR, wt.LPCWSTR]
user.FindWindowExW.restype = wt.HWND
user.GetWindowThreadProcessId.argtypes = [wt.HWND, ct.POINTER(wt.DWORD)]
user.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user.GetDlgItem.argtypes = [wt.HWND, ct.c_int]
user.GetDlgItem.restype = wt.HWND
user.IsWindowVisible.argtypes = [wt.HWND]
user.RegisterWindowMessageW.argtypes = [wt.LPCWSTR]
CREATE = subprocess.CREATE_NO_WINDOW
CALLBACK = 0x8000 + 71


def owner(window):
    pid = wt.DWORD()
    user.GetWindowThreadProcessId(window, ct.byref(pid))
    return pid.value


def find(pid):
    w = None
    while True:
        w = user.FindWindowExW(None, w, "TrayCommanderPanel", None)
        if not w or owner(w) == pid:
            return w


def live(exe):
    line = subprocess.check_output([exe, "--owners"], text=True, timeout=10,
                                   creationflags=CREATE)
    return int(dict(pair.split("=") for pair in line.split())["live"])


def check(exe):
    user.SetThreadDpiAwarenessContext.argtypes = [wt.HANDLE]
    user.SetThreadDpiAwarenessContext(-4)
    baseline = live(exe)
    proc = subprocess.Popen([exe, "--tray", "--demo"], creationflags=CREATE)
    try:
        time.sleep(0.8)
        w = find(proc.pid)
        if not w or user.IsWindowVisible(w):
            raise RuntimeError("Expected hidden demo panel")

        def post(msg, a=0, b=0):
            if proc.poll() is not None or owner(w) != proc.pid:
                raise RuntimeError("Lost demo panel")
            if not user.PostMessageW(w, msg, a, b):
                raise ct.WinError(ct.get_last_error())
            time.sleep(0.15)

        def rows(expected):
            actual = sum(bool(user.IsWindowVisible(user.GetDlgItem(w, i)))
                         for i in range(10, 46))
            if actual != expected:
                raise RuntimeError(f"Visible controls: {actual}, expected {expected}")

        def registrations(expected):
            actual = live(exe) - baseline
            if actual != expected:
                raise RuntimeError(f"Live registration delta: {actual}, expected {expected}; "
                                   "check for unrelated tray changes")

        registrations(4)
        for index in (1, 2, 1):
            def popup():
                h = None
                while True:
                    h = user.FindWindowExW(None, h, "#32768", None)
                    if not h or (owner(h) == proc.pid and user.IsWindowVisible(h)):
                        return h
            start = time.monotonic()
            assert user.PostMessageW(w, CALLBACK, 0, (index << 16) | 0x7b)
            while not popup() and time.monotonic() - start < 2:
                time.sleep(.005)
            assert popup(), "Tray menu did not open"
            print("menu_ms", round(1000 * (time.monotonic() - start)))
            if index == 2:
                post(0x6, 0)  # WM_ACTIVATE / WA_INACTIVE
            else:
                post(0x100, 27)
            assert not popup() and not user.IsWindowVisible(w), "Tray menu did not close"
        # Удаляем только регистрации созданной здесь демо-копии.
        class Icon(ct.Structure):
            _fields_ = [("size", wt.DWORD), ("window", wt.HWND), ("id", wt.UINT),
                        ("flags", wt.UINT), ("message", wt.UINT), ("icon", wt.HICON),
                        ("tip", wt.WCHAR * 64)]

        notify = ct.WinDLL("shell32").Shell_NotifyIconW
        notify.argtypes = [wt.DWORD, ct.POINTER(Icon)]
        def lose(index):
            if proc.poll() is not None or owner(w) != proc.pid or not 1 <= index <= 4:
                raise RuntimeError("Lost demo owner")
            icon = Icon(Icon.tip.offset + 128, w, index)
            if not notify(2, ct.byref(icon)):
                raise RuntimeError("Could not remove demo registration")

        lose(3)
        registrations(3)
        post(0x218, 0x12)  # WM_POWERBROADCAST / PBT_APMRESUMEAUTOMATIC
        registrations(4)
        for index in range(1, 5):
            lose(index)
        registrations(0)
        post(user.RegisterWindowMessageW("TaskbarCreated"))
        registrations(4)
        other = subprocess.run([exe, "--tray", "--demo"], timeout=4, capture_output=True,
                               creationflags=CREATE)
        if other.returncode != 1 or b"already running" not in other.stderr:
            raise RuntimeError("Duplicate instance not rejected")
        user.GetWindowRect.argtypes = [wt.HWND, ct.POINTER(wt.RECT)]
        user.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]

        def bounds():
            r = wt.RECT()
            if not user.GetWindowRect(w, ct.byref(r)):
                raise ct.WinError(ct.get_last_error())
            return r.left, r.top, r.right-r.left, r.bottom-r.top

        class MonitorInfo(ct.Structure):
            _fields_ = [("size", wt.DWORD), ("monitor", wt.RECT), ("work", wt.RECT),
                        ("flags", wt.DWORD)]

        user.MonitorFromWindow.argtypes = [wt.HWND, wt.DWORD]
        user.MonitorFromWindow.restype = wt.HANDLE
        user.GetMonitorInfoW.argtypes = [wt.HANDLE, ct.POINTER(MonitorInfo)]
        user.GetDpiForWindow.argtypes = [wt.HWND]

        def editor_size():
            info = MonitorInfo(ct.sizeof(MonitorInfo))
            if not user.GetMonitorInfoW(user.MonitorFromWindow(w, 2), ct.byref(info)):
                raise ct.WinError(ct.get_last_error())
            area = info.work
            dpi = min(user.GetDpiForWindow(w), (area.right-area.left)*96//360,
                      (area.bottom-area.top)*96//420)
            return (344*dpi+48)//96, (404*dpi+48)//96

        post(CALLBACK, 0, (2 << 16) | 0x400)
        rows(3)
        if user.GetDlgItem(w, 13):
            raise RuntimeError("Extra tile allocated before first use")
        for group in (3, 4, 2) * 4:
            if not user.PostMessageW(w, CALLBACK, 0, (group << 16) | 0x400):
                raise ct.WinError(ct.get_last_error())
            until = time.monotonic() + 0.055
            while time.monotonic() < until:
                if bounds()[2] >= editor_size()[0]:
                    raise RuntimeError("Editor geometry during group switch")
                time.sleep(0.002)
        rows(3)
        post(0x10)
        rows(0)
        if bounds()[2] >= editor_size()[0]:
            raise RuntimeError("Hidden grid restored editor geometry")
        post(CALLBACK, 0, (3 << 16) | 0x400)  # NIN_SELECT: вторая группа
        rows(4)
        time.sleep(0.12)
        previous = None
        for i, name in enumerate(("wave.exe", "lens.exe", "screen.exe", "pocket.exe")):
            button = user.GetDlgItem(w, 10+i)
            buf = ct.create_unicode_buffer(256)
            user.SendMessageW(button, 13, len(buf), ct.addressof(buf))
            rect = wt.RECT()
            user.GetWindowRect(button, ct.byref(rect))
            if buf.value != name or (previous and (rect.left < previous.right or rect.top != previous.top)):
                raise RuntimeError("Expected named icons in a single row")
            previous = rect
        if user.IsWindowVisible(user.GetDlgItem(w, 1)):
            raise RuntimeError("Unexpected toolbar in icon grid")
        post(0x111, 10)  # Открыть группу в редакторе
        rows(5)
        if bounds()[2:] != editor_size():
            raise RuntimeError("Editor geometry not restored")
        before = bounds()
        post(0x7E)  # WM_DISPLAYCHANGE: повторная разметка на том же мониторе.
        if bounds() != before:
            raise RuntimeError("Editor moved after repeated layout")
        post(CALLBACK, 0, (1 << 16) | 0x401)  # NIN_KEYSELECT: корень
        rows(14)
        post(CALLBACK, 0, (1 << 16) | 0x400)
        rows(0)
        post(user.RegisterWindowMessageW("TaskbarCreated"))
        registrations(4)
        post(CALLBACK, 0, (1 << 16) | 0x400)
        rows(14)
        post(0x111, 4)  # Меню профиля
        for key in (40, 40, 13):
            post(0x100, key)
        registrations(2)
        post(0x100, 27)
        rows(0)
        post(CALLBACK, 0, (2 << 16) | 0x400)
        rows(1)  # Приложение из вложенной папки
        post(0x100, 27)
        rows(0)
        post(CALLBACK, 0, (2 << 16) | 0x401)
        rows(1)
        post(0x10)  # WM_CLOSE
        rows(0)
        time.sleep(3.3)
        if user.GetDlgItem(w, 10):
            raise RuntimeError("Hidden controls still allocated")
        post(CALLBACK, 0, (2 << 16) | 0x400)
        rows(1)
        post(0x10)
        rows(0)
        registrations(2)
        post(CALLBACK, 0, (2 << 16) | 0x7B)  # WM_CONTEXTMENU
        for key in (40, 40, 40, 40, 40, 13):  # Выход после настроек кнопки
            post(0x100, key)
        if proc.wait(timeout=3):
            raise RuntimeError("Exit failed")
        registrations(0)
        print("resident=ok registrations=4,3,4,0,4,4,2,0")
    finally:
        if proc.poll() is None:
            window = find(proc.pid)
            if window and owner(window) == proc.pid:
                user.PostMessageW(window, 0x12, 0, 0)
            try:
                proc.wait(timeout=2)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    check(sys.argv[1])
