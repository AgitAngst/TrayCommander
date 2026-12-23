"""Настройка через меню в отдельной portable-копии, только тестовый владелец."""
import ctypes as ct
from ctypes import wintypes as wt
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time
from check_clicks import SOURCE, CREATE, user, find, owner, wait_for

user.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user.SendMessageW.restype = wt.LPARAM
user.GetMenuState.argtypes = [wt.HMENU, wt.UINT, wt.UINT]
user.GetMenuStringW.argtypes = [wt.HMENU, wt.UINT, wt.LPWSTR, ct.c_int, wt.UINT]
user.GetMenuItemCount.argtypes = [wt.HMENU]
user.GetMenuItemID.argtypes = [wt.HMENU, ct.c_int]


def run(exe, root):
    app = root / "trial.exe"
    shutil.copyfile(exe, app)
    (root / "owner.cs").write_text(SOURCE, encoding="ascii")
    sp.run(["powershell", "-NoProfile", "-Command",
            'Add-Type -OutputAssembly "$PWD\\000test.exe" -OutputType WindowsApplication '
            '-ReferencedAssemblies System.Windows.Forms,System.Drawing -Path owner.cs -ErrorAction Stop'],
           cwd=root, check=True, env=dict(os.environ, TEMP=str(root), TMP=str(root)))
    file = root / "tray-commander.tsv"
    file.write_text("tray-commander:1\nselect\tbase\nprofile\tbase\t-\ngroup\tA/B\n")
    before = file.read_bytes()
    target = sp.Popen([root / "000test.exe", "two"], cwd=root)
    panel = sp.Popen([app, "--portable", "--panel"], creationflags=CREATE)
    try:
        wait_for((root / "ready").exists)
        wait_for(lambda: find(panel.pid))
        win = find(panel.pid)

        def post(message, key, h=win):
            if not h or owner(h) != panel.pid or not user.PostMessageW(h, message, key, 0):
                raise RuntimeError("Test window unavailable")
            time.sleep(.08)

        def popup(cls):
            h = user.FindWindowExW(None, None, cls, None)
            return h if h and owner(h) == panel.pid and user.IsWindowVisible(h) else None

        def choose(item):
            wait_for(lambda: popup("#32768"))
            m = user.SendMessageW(popup("#32768"), 0x1e1, 0, 0)
            count = user.GetMenuItemCount(m)
            if isinstance(item, str):
                label = ct.create_unicode_buffer(1025)
                matches = []
                for n in range(count):
                    user.GetMenuStringW(m, n, label, 1025, 0x400)
                    if label.value.lower() == item.lower():
                        matches.append(user.GetMenuItemID(m, n))
                if len(matches) != 1:
                    raise RuntimeError(f"Expected one match for {item}, got {len(matches)}")
                item = matches[0]
            for _ in range(count+2):
                state = user.GetMenuState(m, item, 0)
                if state == -1:
                    raise RuntimeError(f"Missing command {item}")
                if state & 128:
                    post(0x100, 13)
                    return
                post(0x100, 40)
            raise RuntimeError(f"Cannot focus {item}")

        for answer in (7, 6):
            post(0x111, 2)
            choose(21)
            choose("000test.exe")
            choose("A/B")
            wait_for(lambda: popup("#32770"))
            post(0x111, answer, popup("#32770"))
            if answer == 7 and file.read_bytes() != before:
                raise RuntimeError("Cancel changed settings")
        wait_for(lambda: file.read_bytes() != before)
        assert f"app\t{root / '000test.exe'}\tgroup:A/B\tremember".lower() in file.read_text().lower()
        assert not (root / "events").exists()
        print("catalog=ok duplicate=ok cancel=ok nested=ok")
    finally:
        (root / "exit").touch()
        panel.kill()
        panel.wait()
        target.wait(timeout=4)


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as folder:
        run(binary, Path(folder))
