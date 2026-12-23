"""Восстановление при выходе и аварии тестовой portable-копии."""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time
from check_resident import user, owner, find, CREATE, CALLBACK
from check_clicks import wait_for

user.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user.SendMessageW.restype = wt.LPARAM
user.GetMenuState.argtypes = [wt.HMENU, wt.UINT, wt.UINT]
user.GetMenuState.restype = wt.UINT


def check(folder, manager, fixture, scenario):
    app = folder / "panel.exe"
    test = folder / "owner.exe"
    shutil.copyfile(manager, app)
    shutil.copyfile(fixture, test)
    (folder / "tray-commander.update").write_text("off")
    auto=scenario.startswith("auto")
    (folder / "tray-commander.tsv").write_text(
        "tray-commander:1\nselect\tbase\nprofile\tbase\t-\n"+
        ("" if auto else f"app\t{test}\thide\tremember\n"), encoding="utf8")
    log = folder / "states"
    panel = sp.Popen([app, "--portable", "--tray"], creationflags=CREATE)
    child = None
    try:
        time.sleep(.7)
        win = find(panel.pid)

        def send(proc, h, msg, key=0, data=0):
            if not h or owner(h) != proc.pid or not user.PostMessageW(h, msg, key, data):
                raise RuntimeError("Lost test window")
            time.sleep(.08)

        def expect(text):
            deadline = time.monotonic()+10
            while time.monotonic() < deadline:
                if log.read_text().splitlines()[-1:] == [text]:
                    return
                if child.poll() is not None:
                    break
                time.sleep(.1)
            raise RuntimeError(f"{scenario}: expected {text}, states={log.read_text()}")

        with log.open("wb") as output:
            child = sp.Popen([test, app], stdout=output, creationflags=CREATE)
        if not auto:
            expect("original 1")
            time.sleep(.65)
            expect("original 1")
        def toggle():
            if not user.IsWindowVisible(win):
                send(panel, win, CALLBACK, 0, (1 << 16) | 0x400)
            wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 2)))
            send(panel, win, 0x111, 2)
            def popup():
                menu = user.FindWindowExW(None, None, "#32768", None)
                return menu if menu and owner(menu) == panel.pid and user.IsWindowVisible(menu) else None
            wait_for(popup)
            menu = user.SendMessageW(popup(), 0x1e1, 0, 0)
            for _ in range(24):
                state = user.GetMenuState(menu, 24, 0)
                if state == 0xffffffff:
                    raise RuntimeError("Missing visibility command")
                if state & 0x80:
                    send(panel, win, 0x100, 13)
                    wait_for(lambda: not popup())
                    def settings():
                        h = user.FindWindowExW(None, None, "TrayCommanderSettings", None)
                        return h if h and owner(h) == panel.pid and user.IsWindowVisible(h) else None
                    wait_for(settings)
                    prefs = settings()
                    send(panel, prefs, 0x111, 161)
                    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(prefs, 118)))
                    send(panel, prefs, 0x111, 118)
                    send(panel, prefs, 0x10, 0)
                    wait_for(lambda: not settings())
                    return
                send(panel, win, 0x100, 40)
            raise RuntimeError("Could not focus visibility command")
        if not auto:
            toggle()
        expect("original 0")
        if scenario=="auto-return":
            send(panel, win, CALLBACK, 0, (1 << 16) | 0x400)
            def tile():
                for i in range(10,46):
                    h=user.GetDlgItem(win,i)
                    if not h or not user.IsWindowVisible(h):
                        continue
                    label=ct.create_unicode_buffer(512)
                    user.GetWindowTextW(h,label,len(label))
                    if label.value.lower()=="owner.exe":
                        return i
            wait_for(tile)
            send(panel,win,0x111,tile())
            expect("original 1")
            time.sleep(.8)
            expect("original 1")
        if scenario == "exit":
            toggle()
            expect("original 1")
            toggle()
            expect("original 0")
        h = user.FindWindowExW(None, None, "TrayCommander.TestOwner", None)
        if scenario == "replace":
            send(child, h, 0x8000+15, 901)
            expect("replacement 0")
        if scenario == "exit":
            send(panel, win, 0x10)
            send(panel, win, CALLBACK, 0, (1 << 16) | 0x7b)
            for key in (40, 40, 13):
                send(panel, win, 0x100, key)
        else:
            panel.kill()
        panel.wait(timeout=4)
        time.sleep(.9)
        expect("replacement 0" if scenario == "replace" else "original 1")
        send(child, h, 0x12)
        if child.wait(timeout=3):
            raise RuntimeError("Fixture failure")
        print(scenario, log.read_text().splitlines())
    finally:
        for proc in (panel, child):
            if proc and proc.poll() is None:
                proc.kill()
                proc.wait()


if __name__ == "__main__":
    binary, fixture = [Path(s).resolve() for s in sys.argv[1:]]
    for case in ("exit", "crash", "replace","auto-return","auto-crash"):
        with tempfile.TemporaryDirectory(dir=binary.parent) as tmp:
            check(Path(tmp), binary, fixture, case)
