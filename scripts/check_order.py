"""Проверка переноса в отдельной portable-копии на Windows."""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from check_resident import CREATE, find, owner, user

user.GetWindowRect.argtypes = [wt.HWND, ct.POINTER(wt.RECT)]
user.ScreenToClient.argtypes = [wt.HWND, ct.POINTER(wt.POINT)]
user.SetThreadDpiAwarenessContext.argtypes = [wt.HANDLE]


def check(exe):
    user.SetThreadDpiAwarenessContext(-4)
    with tempfile.TemporaryDirectory(dir=exe.parent) as folder:
        app = Path(folder) / "trial.exe"
        shutil.copyfile(exe, app)
        file = app.with_name("tray-commander.tsv")
        file.write_text("tray-commander:1\nselect\tbase\nprofile\tbase\t-\n"
                        "app\tC:\\Demo\\One.exe\tgroup:A\tlaunch\n"
                        "app\tC:\\Demo\\Two.exe\tgroup:A\tremember\n"
                        "app\tC:\\Demo\\Three.exe\tgroup:B\tremember\n", encoding="utf8")
        p = subprocess.Popen([app, "--portable", "--panel"], creationflags=CREATE)
        try:
            time.sleep(0.6)
            window = find(p.pid)

            def post(hwnd, msg, a, b):
                if not hwnd or owner(hwnd) != p.pid or not user.PostMessageW(hwnd, msg, a, b):
                    raise RuntimeError("Test window unavailable")
                time.sleep(0.12)

            def drag(src, dst):
                rect = wt.RECT()
                user.GetWindowRect(user.GetDlgItem(window, dst), ct.byref(rect))
                pt = wt.POINT(rect.left + 8, rect.top + 8)
                user.ScreenToClient(window, ct.byref(pt))
                coords = pt.x | (pt.y << 16)
                post(user.GetDlgItem(window, src), 0x201, 1, 0x80008)
                post(window, 0x200, 1, coords)
                post(window, 0x202, 0, coords)

            def verify(first, group):
                data = file.read_text(encoding="utf8")
                if first not in data.splitlines()[3] or f"One.exe\tgroup:{group}\tlaunch" not in data:
                    raise RuntimeError(f"Unexpected order or group: {data!r}")

            drag(11, 12)
            verify("Two.exe", "A")
            post(window, 0x104, 38, 1 << 29)
            verify("One.exe", "A")
            drag(11, 13)
            verify("Two.exe", "B")
            post(window, 0x10, 0, 0)
            if p.wait(timeout=3):
                raise RuntimeError("Exit failed")
            print("drag=ok keyboard=ok group=ok portable=ok")
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
