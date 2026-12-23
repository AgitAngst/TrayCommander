"""Стенд portable: проверка счётчика через меню своей группы."""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time
from check_clicks import wait_for
from check_resident import CALLBACK, CREATE, find, owner, user
from check_relaunch import build

user.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user.SendMessageW.restype = wt.LPARAM
user.GetMenuStringW.argtypes = [wt.HMENU, wt.UINT, wt.LPWSTR, ct.c_int, wt.UINT]


def check(root, exe):
    build(root)
    app = root / "panel.exe"
    shutil.copyfile(exe, app)
    (root / "tray-commander.update").write_text("off")
    (root / "tray-commander.events").write_text("on")
    (root / "tray-commander.tsv").write_text(
        "tray-commander:1\nselect\tbase\nprofile\tbase\t-\n"
        f"app\t{root / 'Test App.exe'}\tgroup:Test/Sub\tremember\n", encoding="utf8")
    panel = sp.Popen([app, "--portable", "--tray"], creationflags=CREATE)
    child = None
    try:
        wait_for(lambda: find(panel.pid))
        win = find(panel.pid)
        time.sleep(.6)
        def post(msg, key, data=0):
            if owner(win) != panel.pid or not user.PostMessageW(win, msg, key, data):
                raise RuntimeError("Lost test window")
            time.sleep(.16)

        def count(n):
            post(0x113, 10)
            post(CALLBACK, 0, (2 << 16) | 0x7b)
            popup = user.FindWindowExW(None, None, "#32768", None)
            if not popup or owner(popup) != panel.pid:
                raise RuntimeError("Lost test menu")
            menu = user.SendMessageW(popup, 0x1e1, 0, 0)
            text = ct.create_unicode_buffer(64)
            user.GetMenuStringW(menu, 1, text, 64, 0x400)
            post(0x100, 27)
            if not text.value.endswith(f": {n}"):
                raise RuntimeError(f"Expected count {n}, got {text.value}")

        count(0)
        child = sp.Popen([root / "Test App.exe"], cwd=root)
        wait_for(lambda: (root / "starts").exists())
        count(1)
        count(1)
        (root / "stop").touch()
        child.wait(timeout=3)
        count(2)
        post(CALLBACK, 0, (2 << 16) | 0x400)
        wait_for(lambda: user.IsWindowVisible(win))
        post(0x10, 0)
        count(0)
        print("events=0,1,1,2,0")
    finally:
        if child and child.poll() is None:
            child.kill()
            child.wait()
        if panel.poll() is None:
            user.PostMessageW(find(panel.pid), 0x12, 0, 0)
            try:
                panel.wait(timeout=2)
            except sp.TimeoutExpired:
                panel.kill()
                panel.wait()


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as temp:
        check(Path(temp), binary)
