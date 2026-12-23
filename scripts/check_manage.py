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
from check_clicks import SOURCE, CREATE, user, find, owner, wait_for as wait_until


def wait_for(test):
    # Во время атомарной замены TSV Windows может кратковременно отказать в чтении.
    def ready():
        try:
            return test()
        except PermissionError:
            return False
    wait_until(ready)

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
            if panel.poll() is not None:
                raise RuntimeError(f"Panel exited: {panel.returncode}")
            h = None
            while True:
                h = user.FindWindowExW(None, h, cls, None)
                if not h or (owner(h) == panel.pid and user.IsWindowVisible(h)):
                    return h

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
        def options(command, action):
            post(0x111, 2)
            choose(command)
            if command == 22:
                choose("000test.exe")
            choose(action)

        original = file.read_bytes()
        options(22, 30)
        edit = user.GetDlgItem(win, 3)
        wait_for(lambda: user.IsWindowVisible(edit))
        text = ct.create_unicode_buffer("Example")
        user.SendMessageW(edit, 12, 0, ct.addressof(text))
        post(0x111, 8)
        wait_for(lambda: "\tremember\tExample" in file.read_text())
        assert file.with_suffix(".tsv.bak").read_bytes() == original
        post(0x111, 2)
        choose(40)
        wait_for(lambda: file.read_bytes() == original)
        options(22, 36)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 90)))
        assert not popup("#32770")
        post(0x111, 90)
        assert not (root / "events").exists()
        print("alias=ok undo=ok backup=ok diagnosis=ok")
        options(22, 16)
        wait_for(lambda: "\tlaunch" in file.read_text())
        options(22, 15)
        choose(100)
        wait_for(lambda: "\tpanel\tlaunch" in file.read_text())
        for action, name in ((20, "Work"), (21, "Office")):
            options(23, action)
            edit = user.GetDlgItem(win, 3)
            wait_for(lambda: user.IsWindowVisible(edit))
            text = ct.create_unicode_buffer(name)
            user.SendMessageW(edit, 12, 0, ct.addressof(text))
            post(0x111, 8)
            wait_for(lambda: not user.IsWindowVisible(edit))
            wait_for(lambda: f"profile\t{name}\t-" in file.read_text())
        options(23, 25)
        wait_for(lambda: "select\tOffice" in file.read_text())
        options(23, 22)
        wait_for(lambda: popup("#32770"))
        post(0x111, 6, popup("#32770"))
        wait_for(lambda: "Office" not in file.read_text())
        options(22, 17)
        wait_for(lambda: popup("#32770"))
        post(0x111, 6, popup("#32770"))
        wait_for(lambda: file.read_bytes() == before)
        print("move=ok launch=ok create=ok rename=ok default=ok delete=ok")
        options(23, 20)
        edit = user.GetDlgItem(win, 3)
        wait_for(lambda: user.IsWindowVisible(edit))
        text = ct.create_unicode_buffer("Local")
        user.SendMessageW(edit, 12, 0, ct.addressof(text))
        external = before + b"profile\tExternal\t-\n"
        file.write_bytes(external)
        post(0x111, 8)
        assert user.IsWindowVisible(edit) and file.read_bytes() == external
        post(0x111, 9)
        print("conflict=ok")
    finally:
        (root / "exit").touch()
        panel.kill()
        panel.wait()
        target.wait(timeout=4)


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as folder:
        run(binary, Path(folder))
