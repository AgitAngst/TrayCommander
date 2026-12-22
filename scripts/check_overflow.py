"""Сверка --probe с классическим треем Windows без открывания меню."""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import subprocess
import time


user = ct.WinDLL("user32", use_last_error=True)
user.FindWindowExW.argtypes = [wt.HWND, wt.HWND, wt.LPCWSTR, wt.LPCWSTR]
user.FindWindowExW.restype = wt.HWND
user.GetWindowRect.argtypes = [wt.HWND, ct.POINTER(wt.RECT)]
user.IsWindowVisible.argtypes = [wt.HWND]
user.SendMessageTimeoutW.argtypes = [
    wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM, wt.UINT, wt.UINT, ct.POINTER(ct.c_size_t)
]


def find(*classes):
    hwnd = None
    for name in classes:
        hwnd = user.FindWindowExW(hwnd, None, name, None)
        if not hwnd:
            raise RuntimeError(f"Window missing: {name}")
    return hwnd


def snapshot():
    hwnd = find("NotifyIconOverflowWindow", "ToolbarWindow32")
    rect = wt.RECT()
    total = ct.c_size_t()
    # TB_BUTTONCOUNT не требует доступа к памяти Explorer.
    if not user.SendMessageTimeoutW(hwnd, 0x418, 0, 0, 3, 500, ct.byref(total)):
        raise ct.WinError(ct.get_last_error())
    if not user.GetWindowRect(hwnd, ct.byref(rect)):
        raise ct.WinError(ct.get_last_error())
    return hwnd, bool(user.IsWindowVisible(hwnd)), bytes(rect), total.value


def check(exe, opened):
    before = snapshot()
    if before[1] != opened or not before[3]:
        raise RuntimeError("Expected a non-empty toolbar in the requested state")
    output = subprocess.check_output(
        [exe, "--probe"], text=True, timeout=10, creationflags=subprocess.CREATE_NO_WINDOW
    )
    after = snapshot()
    if before != after:
        raise RuntimeError("Toolbar changed during probe; repeat the check")
    row, = [s for s in output.splitlines() if s.startswith("overflow ")]
    fields = dict(pair.split("=", 1) for pair in row.split()[1:])
    if fields["status"] != "observed" or int(fields["buttons"]) != before[3]:
        raise RuntimeError(f"Expected {before[3]} buttons, got {row}")
    print(f"visible={opened} toolbar_unchanged=true {row}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("--open", action="store_true", help="Allow 5 seconds to open the menu manually")
    args = parser.parse_args()
    if args.open:
        print("Open the overflow menu now and leave it open.", flush=True)
        time.sleep(5)
    check(args.exe.resolve(strict=True), args.open)
