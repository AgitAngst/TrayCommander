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
        other = subprocess.run([exe, "--tray", "--demo"], timeout=4, capture_output=True,
                               creationflags=CREATE)
        if other.returncode != 1 or b"already running" not in other.stderr:
            raise RuntimeError("Duplicate instance not rejected")
        post(CALLBACK, 0, (3 << 16) | 0x400)  # NIN_SELECT: вторая группа
        rows(5)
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
        rows(4)
        post(0x10)  # WM_CLOSE
        rows(0)
        registrations(2)
        post(CALLBACK, 0, (2 << 16) | 0x7B)  # WM_CONTEXTMENU
        for key in (40, 40, 13):
            post(0x100, key)
        if proc.wait(timeout=3):
            raise RuntimeError("Exit failed")
        registrations(0)
        print("resident=ok registrations=4,4,2,0")
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


if __name__ == "__main__":
    check(sys.argv[1])
