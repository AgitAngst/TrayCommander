"""Проверка автоматических плиток без изменения реальных значков."""
import ctypes as ct
from ctypes import wintypes as wt
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time
from check_clicks import SOURCE, CREATE, user, find, owner, CALLBACK, wait_for


def run(root, binary):
    app = root / "FixtureCollector30.exe"
    fixture = root / "000Owner.exe"
    shutil.copyfile(binary, app)
    (root / "owner.cs").write_text(SOURCE, encoding="ascii")
    sp.run(["powershell", "-NoProfile", "-Command",
            'Add-Type -OutputAssembly "$PWD\\000Owner.exe" -OutputType WindowsApplication '
            '-ReferencedAssemblies System.Windows.Forms,System.Drawing -Path owner.cs -ErrorAction Stop'],
           cwd=root, check=True, env=dict(os.environ, TEMP=str(root), TMP=str(root)))
    (root / "tray-commander.update").write_text("off")
    rules = root / "tray-commander.tsv"
    rules.write_text("tray-commander:1\nselect\tbase\nprofile\tbase\t-\ngroup\tInbox\n")
    before = rules.read_bytes()
    child = sp.Popen([fixture], cwd=root)
    panel = None
    try:
        wait_for((root / "ready").exists)
        panel = sp.Popen([app, "--portable", "--tray"], cwd=root, creationflags=CREATE)
        wait_for(lambda: find(panel.pid))
        win = find(panel.pid)

        def post(h, msg, wp, lp=0):
            assert h and owner(h) == panel.pid and user.PostMessageW(h, msg, wp, lp)
            time.sleep(.1)

        def named(name):
            matches = []
            for i in range(10, 46):
                h = user.GetDlgItem(win, i)
                if h and user.IsWindowVisible(h):
                    label = ct.create_unicode_buffer(260)
                    user.GetWindowTextW(h, label, len(label))
                    if name in label.value.lower():
                        matches.append(h)
            assert len(matches) <= 1
            return matches[0] if matches else None

        post(win, CALLBACK, 0, (1 << 16) | 0x400)
        wait_for(lambda: named("000owner.exe"))
        assert rules.read_bytes() == before
        assert not named("fixturecollector30.exe")
        post(win, 0x111, 8)
        def dialog():
            h = user.FindWindowExW(None, None, "#32770", None)
            return h if h and owner(h) == panel.pid else None
        wait_for(dialog)
        post(dialog(), 0x111, 2)
        wait_for(lambda: not dialog())
        assert rules.read_bytes() == before
        # Выбрать копию EXE и проверить сохранение без запуска.
        sample = root / "Sample.exe"
        sample.write_bytes(b"test")
        post(win, 0x111, 8)
        wait_for(dialog)
        box = dialog()
        def filename():
            parent = user.GetDlgItem(box, 1148)
            if not parent:
                return user.GetDlgItem(box, 1152)
            combo = user.FindWindowExW(parent, None, "ComboBox", None)
            return user.FindWindowExW(combo or parent, None, "Edit", None)
        wait_for(filename)
        edit = filename()
        assert owner(edit)==panel.pid
        text=ct.create_unicode_buffer(str(sample))
        user.SendMessageW.argtypes=[wt.HWND,wt.UINT,wt.WPARAM,wt.LPARAM]
        user.SendMessageW(edit, 12, 0, ct.addressof(text))
        post(box, 0x111, 1)
        wait_for(lambda: not dialog() and b"Sample.exe" in rules.read_bytes())
        assert named("sample.exe")
        tile, heading = named("000owner.exe"), named("inbox")
        pos = wt.POINT(10, 10)
        user.ClientToScreen(heading, ct.byref(pos))
        user.ScreenToClient(win, ct.byref(pos))
        xy = pos.x | (pos.y << 16)
        post(tile, 0x201, 1, 0x80008)
        post(win, 0x200, 1, xy)
        post(win, 0x202, 0, xy)
        wait_for(lambda: b"group:Inbox" in rules.read_bytes())
        assert rules.read_bytes().lower().count(b"000owner.exe") == 1
        assert not (root / "events").exists()
        print("collection=ok cancel=ok live-to-group=ok")
    finally:
        for proc in (panel, child):
            if proc and proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=exe.parent) as folder:
        run(Path(folder), exe)
