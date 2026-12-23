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

            def drag(src, dst, side=0):
                before = file.read_bytes()
                rect = wt.RECT()
                user.GetWindowRect(user.GetDlgItem(window, dst), ct.byref(rect))
                x = rect.left + 4 if side<0 else rect.right - 4 if side>0 else (rect.left+rect.right)//2
                pt = wt.POINT(x, rect.top + 8)
                user.ScreenToClient(window, ct.byref(pt))
                coords = pt.x | (pt.y << 16)
                post(user.GetDlgItem(window, src), 0x201, 1, 0x80008)
                post(window, 0x200, 1, coords)
                post(window, 0x202, 0, coords)
                # Перемещение завершено после сохранения, даже при нагрузке на диск.
                deadline = time.monotonic() + 3
                while file.read_bytes() == before:
                    if time.monotonic() >= deadline:
                        raise RuntimeError(f"Drag {src} -> {dst} did not save")
                    time.sleep(0.05)

            def verify(first, group):
                data = file.read_text(encoding="utf8")
                first_app=next(line for line in data.splitlines() if line.startswith("app\t"))
                if first not in first_app or f"One.exe\tgroup:{group}\tlaunch" not in data:
                    raise RuntimeError(f"Unexpected order or group: {data!r}")

            drag(11, 12)
            verify("Two.exe", "A")
            post(window, 0x104, 38, 1 << 29)
            verify("One.exe", "A")
            drag(11, 14, 1)
            verify("Two.exe", "B")
            if not file.read_text(encoding="utf8").splitlines()[-1].startswith("app\tC:\\Demo\\One.exe"):
                raise RuntimeError("Right edge insertion failed")
            drag(14, 13, -1)
            if not file.read_text(encoding="utf8").splitlines()[-1].startswith("app\tC:\\Demo\\Three.exe"):
                raise RuntimeError("Left edge insertion failed")
            drag(13, 10)
            verify("Two.exe", "A")
            def edit(name):
                field=user.GetDlgItem(window,3)
                if not user.IsWindowVisible(field):
                    raise RuntimeError("Missing group name field")
                user.SendMessageW.argtypes=[wt.HWND,wt.UINT,wt.WPARAM,wt.LPCWSTR]
                user.SendMessageW(field,12,0,name)
                post(window,273,8,0)

            def menu(id, n):
                post(window,0x7b,user.GetDlgItem(window,id),0)
                for key in [40]*n+[13]:
                    post(window,0x100,key,0)

            post(window,273,7,0)
            edit("C")
            menu(15,2)
            edit("D")
            if "group\tD\n" not in file.read_text(encoding="utf8"):
                raise RuntimeError("Rename failed")
            drag(12,15)
            verify("Two.exe","D")
            menu(14,3)
            post(window,273,9,0)
            verify("Two.exe","D")
            menu(14,3)
            post(window,273,8,0)
            contents=file.read_text(encoding="utf8")
            if "group\tD" in contents or "One.exe\tpanel\tlaunch" not in contents:
                raise RuntimeError("Delete did not preserve app")
            post(window, 0x10, 0, 0)
            if p.wait(timeout=3):
                raise RuntimeError("Exit failed")
            print("drag=ok edges=ok keyboard=ok groups=ok cancel=ok portable=ok")
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
