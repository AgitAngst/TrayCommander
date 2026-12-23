"""Проверка автоматического профиля в отдельной portable-копии Windows 10."""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from check_resident import CALLBACK, CREATE, find, live, owner, user


def check(exe, long_path=False):
    before = live(exe)
    with tempfile.TemporaryDirectory(dir=exe.parent) as folder:
        panel = Path(folder) / "panel.exe"
        parent = Path(folder)
        if long_path:
            parent = parent.joinpath(*(["profile" * 16] * 5))
            parent.mkdir(parents=True)
        trigger = parent / "trigger.exe"
        for path in (panel, trigger):
            shutil.copyfile(exe, path)
        file = panel.with_name("tray-commander.tsv")
        panel.with_name("tray-commander.update").write_text("off")
        file.write_text("tray-commander:1\nselect\tauto\nprofile\tbase\t-\n"
                        f"profile\tTest\t{trigger}\napp\tC:\\Demo\\A.exe\tgroup:Apps\tremember\n",
                        encoding="utf8")
        original = file.read_bytes()
        proc = subprocess.Popen([panel, "--portable", "--tray"], creationflags=CREATE)
        child = None
        try:
            time.sleep(0.8)
            window = find(proc.pid)

            def post(msg, a=0, b=0):
                if not window or owner(window) != proc.pid or not user.PostMessageW(window, msg, a, b):
                    raise RuntimeError("Lost test window")
                time.sleep(0.15)

            def expect(n):
                actual = live(exe) - before
                if actual != n:
                    raise RuntimeError(f"Expected {n} icons, got {actual}")

            def select(index):
                post(CALLBACK, 0, (1 << 16) | 0x400)
                post(0x111, 4)
                for _ in range(index):
                    post(0x100, 40)
                post(0x100, 13)
                if index == 3:
                    label = ct.create_unicode_buffer(256)
                    user.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
                    user.SendMessageW(user.GetDlgItem(window, 4), 13, 256, ct.addressof(label))
                    if not label.value.startswith(("Auto", "Авто")):
                        raise RuntimeError("Automatic selection was not enabled")
                post(0x100, 27)
                if user.IsWindowVisible(window):
                    raise RuntimeError("Panel did not close after profile selection")

            expect(1)
            # Этот процесс ждёт стартовый байт и не обращается к оболочке.
            child = subprocess.Popen([trigger, "--worker", "main"], stdin=subprocess.PIPE,
                                     executable="\\\\?\\" + str(trigger) if long_path else None,
                                     creationflags=CREATE)
            time.sleep(5.4)
            expect(2)
            select(1)
            time.sleep(5.4)
            expect(1)
            select(3)
            expect(2)
            child.stdin.close()
            child.wait(timeout=3)
            time.sleep(5.4)
            expect(1)
            post(CALLBACK, 0, (1 << 16) | 0x7B)
            until = time.monotonic() + 3
            while time.monotonic() < until:
                popup = user.FindWindowExW(None, None, "#32768", None)
                if popup and owner(popup) == proc.pid and user.IsWindowVisible(popup):
                    break
                time.sleep(.03)
            else:
                raise RuntimeError("Tray menu did not open")
            for key in (40, 40, 13):
                post(0x100, key)
            if proc.wait(timeout=4) or original != file.read_bytes():
                raise RuntimeError("Exit or settings check failed")
            expect(0)
            print("auto=ok manual=ok restore=ok registrations=1,2,1,2,1,0")
        finally:
            for task in (child, proc):
                if task and task.poll() is None:
                    task.kill()
                    task.wait()


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve(), "--long" in sys.argv[2:])
