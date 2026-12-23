"""Окно настроек в изолированной копии. Без запросов обновлений и автозапуска."""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time
from check_clicks import wait_for
from check_resident import user, owner, find, CREATE


def check(root, exe, shot=None):
    app = root / "TestSettings.exe"
    shutil.copyfile(exe, app)
    (root / "tray-commander.update").write_text("off")
    proc = sp.Popen([app, "--portable"], cwd=root, creationflags=CREATE)
    try:
        wait_for(lambda: find(proc.pid))
        panel = find(proc.pid)
        user.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
        user.SendMessageW.restype = wt.LPARAM
        user.GetMenuState.argtypes = [wt.HMENU, wt.UINT, wt.UINT]

        def post(h, msg, key):
            assert h and owner(h) == proc.pid and user.PostMessageW(h, msg, key, 0)
            time.sleep(.11)

        def window(cls):
            w = None
            while True:
                w = user.FindWindowExW(None, w, cls, None)
                if not w or owner(w) == proc.pid and user.IsWindowVisible(w):
                    return w

        def open_settings():
            post(panel, 0x111, 2)
            wait_for(lambda: window("#32768"))
            menu = user.SendMessageW(window("#32768"), 0x1e1, 0, 0)
            assert user.GetMenuState(menu, 6, 0) == -1
            for _ in range(10):
                if user.GetMenuState(menu, 24, 0) & 128:
                    post(panel, 0x100, 13)
                    break
                post(panel, 0x100, 40)
            wait_for(lambda: window("TrayCommanderSettings"))
            return window("TrayCommanderSettings")

        w = open_settings()

        def click(key):
            h = user.GetDlgItem(w, 100+key)
            assert user.IsWindowVisible(h) and user.IsWindowEnabled(h), key
            post(h, 0xf5, 0)
            assert not window("#32770") and window("TrayCommanderSettings") == w

        def label(key):
            buf = ct.create_unicode_buffer(768)
            user.GetWindowTextW(user.GetDlgItem(w, 100+key), buf, len(buf))
            return buf.value

        for theme in (2, 3):
            click(theme)
            for lang in (4, 5):
                click(lang)
                assert label(60) == ("Общие" if lang == 4 else "General")
                if shot:
                    shot(w, f"settings{theme}{lang}")
        click(42)
        if sys.getwindowsversion().build < 22621:
            assert label(82)
        click(45)
        assert "Windows 11" in label(82)
        click(45)
        click(42)
        click(61)
        click(27)
        placement = root / "tray-commander.placement"
        assert placement.read_text() == "overflow" and "manual" in label(82)
        assert not user.IsWindowVisible(user.GetDlgItem(w, 118))
        click(28)
        assert placement.read_text() == "full" and user.IsWindowVisible(user.GetDlgItem(w, 118))
        assert user.IsWindowVisible(user.GetDlgItem(w, 120)) and "Standard apps" in label(82)
        click(30)
        assert (root / "tray-commander.collect-hide").read_text() == "off"
        click(30)
        assert (root / "tray-commander.collect-hide").read_text() == "on"
        click(15)
        assert label(82)
        if shot:
            shot(w, "groups29")
        click(62)
        click(17)
        assert label(82)
        if shot:
            shot(w, "notify29")
        click(63)
        click(10)
        assert "GitHub" in label(82)
        if shot:
            shot(w, "update29")
        class GuiInfo(ct.Structure):
            _fields_ = [("size", wt.DWORD), ("flags", wt.DWORD), ("active", wt.HWND),
                        ("focus", wt.HWND), ("other", wt.HWND*4), ("caret", wt.RECT)]

        def focus():
            info = GuiInfo(ct.sizeof(GuiInfo))
            thread = user.GetWindowThreadProcessId(w, None)
            assert user.GetGUIThreadInfo(thread, ct.byref(info))
            return info.focus

        before = focus()
        post(w, 0x100, 9)
        assert focus() != before and user.IsChild(w, focus())
        post(w, 0x100, 27)
        wait_for(lambda: not window("TrayCommanderSettings"))
        assert user.IsWindowVisible(panel)
        w = open_settings()
        assert user.IsWindowVisible(user.GetDlgItem(w, 109))
        post(w, 0x10, 0)
        wait_for(lambda: not window("TrayCommanderSettings"))
        print("settings=ok tabs=4 help=ok themes=2 languages=2 escape=ok reopen=ok")
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait(timeout=4)


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as tmp:
        check(Path(tmp), binary)
