"""Проверяет только свою portable-копию и временное приложение без окон."""
import ctypes as ct
from ctypes import wintypes as wt
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import sys
import tempfile
import time

from check_clicks import wait_for
from check_order import user, find, owner, CREATE
from check_resident import CALLBACK

user.SendMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
user.GetDC.argtypes = [wt.HWND]
user.GetDC.restype = wt.HDC
user.ReleaseDC.argtypes = [wt.HWND, wt.HDC]
gdi = ct.WinDLL("gdi32")
gdi.GetPixel.argtypes = [wt.HDC, ct.c_int, ct.c_int]


def build(folder):
    # Насыщенный цвет в центре даёт однозначную проверку серого значка.
    image = struct.pack("<IiiHHIIiiII", 40, 16, 32, 1, 32, 0, 1024, 0, 0, 0, 0)
    image += bytes([30, 80, 224, 255]) * 256 + bytes(64)
    (folder / "test.ico").write_bytes(struct.pack("<HHHBBBBHHII", 0, 1, 1, 16, 16, 0, 0,
                                                  1, 32, len(image), 22) + image)
    (folder / "test.cs").write_text("""
using System.IO;
class Test {
    public static void Main(string[] args) {
        if (args.Length != 0) return;
        File.AppendAllText("starts", "1");
        for (int i=0; i<400 && !File.Exists("stop"); i++) System.Threading.Thread.Sleep(50);
    }
}
""", encoding="ascii")
    compiler = Path(os.environ["SystemRoot"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
    sp.run([compiler, "/nologo", "/target:winexe", "/win32icon:test.ico", "/out:Test App.exe",
            "test.cs"], cwd=folder, check=True, env=dict(os.environ, TEMP=str(folder), TMP=str(folder)))


def label(h):
    text = ct.create_unicode_buffer(400)
    user.SendMessageW(h, 0xd, len(text), ct.addressof(text))
    return text.value


def color(h, gray):
    r = wt.RECT()
    user.GetWindowRect(h, ct.byref(r))
    dc = user.GetDC(h)
    try:
        pixel = gdi.GetPixel(dc, (r.right-r.left)//2, (r.bottom-r.top)//2)
    finally:
        user.ReleaseDC(h, dc)
    rgb = [(pixel >> n) & 255 for n in (0, 8, 16)]
    if pixel == -1 or (gray and (len(set(rgb)) != 1 or abs(rgb[0]-114)>3)) or (
            not gray and max(abs(x-y) for x,y in zip(rgb,[224,80,30]))>3):
        raise RuntimeError(f"Unexpected tile {rgb}, expected gray={gray}")


def move_closed(folder):
    proc = sp.Popen([folder / "trial.exe", "--portable", "--panel"], creationflags=CREATE)
    try:
        wait_for(lambda: find(proc.pid))
        win = find(proc.pid)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 11)))
        tile = user.GetDlgItem(win, 11)
        if owner(tile) != proc.pid or not label(tile).startswith("test app.exe ·"):
            raise RuntimeError("Missing closed test tile")
        rect = wt.RECT()
        user.GetWindowRect(user.GetDlgItem(win, 12), ct.byref(rect))
        pt = wt.POINT((rect.left+rect.right)//2, rect.top+8)
        user.ScreenToClient(win, ct.byref(pt))
        xy = pt.x | (pt.y << 16)
        user.PostMessageW(tile, 0x201, 1, 0x80008)
        user.PostMessageW(win, 0x200, 1, xy)
        user.PostMessageW(win, 0x202, 0, xy)
        wait_for(lambda: label(tile).startswith("missing.exe"))
        if (folder / "starts").exists():
            raise RuntimeError("Drag started a process")
    finally:
        proc.terminate()
        proc.wait(timeout=3)


def check(folder, group):
    app = folder / "trial.exe"
    exe = folder / "Test App.exe"
    starts, stop = folder / "starts", folder / "stop"
    starts.unlink(missing_ok=True)
    stop.unlink(missing_ok=True)
    rules = folder / "tray-commander.tsv"
    original = rules.read_bytes()
    proc = sp.Popen([app, "--portable", "--tray" if group else "--panel"], creationflags=CREATE)
    try:
        wait_for(lambda: find(proc.pid))
        win = find(proc.pid)

        def post(h, msg, a, b):
            if not h or owner(h) != proc.pid or not user.PostMessageW(h, msg, a, b):
                raise RuntimeError("Lost panel")

        time.sleep(.35)
        if group:
            post(win, CALLBACK, 0, (2 << 16) | 0x400)
        wait_for(lambda: user.GetDlgItem(win, 11 if group else 12))
        tile = user.GetDlgItem(win, 11 if group else 12)
        wait_for(lambda: user.IsWindowVisible(tile))
        time.sleep(.4)
        pos = wt.RECT()
        user.GetWindowRect(tile, ct.byref(pos))
        if not label(tile).startswith("test app.exe ·"):
            raise RuntimeError("Expected a closed app in slot two")
        color(tile, True)

        def activate(mouse=False):
            if mouse:
                pt = wt.POINT(pos.left+8, pos.top+8)
                user.ScreenToClient(win, ct.byref(pt))
                post(tile, 0x201, 1, 0x80008)
                post(win, 0x202, 0, pt.x | (pt.y << 16))
            else:
                post(win, 0x111, 11 if group else 12, tile)

        def answer(button):
            def dialog():
                h = user.FindWindowExW(None, None, "#32770", "Tray Commander")
                return h if h and owner(h) == proc.pid else None
            wait_for(dialog)
            h = dialog()
            wait_for(lambda: user.IsWindowVisible(h))
            if button == 1:
                if user.GetDlgItem(h, 6):
                    raise RuntimeError("Expected a warning, got a launch prompt")
                post(h, 0x10, 0, 0)
            else:
                wait_for(lambda: user.GetDlgItem(h, button))
                post(h, 0x111, button, user.GetDlgItem(h, button))
            # Следующее предупреждение может открыться до возврата в стенд.
            wait_for(lambda: dialog() != h)

        activate()
        answer(7)  # Нет
        if starts.exists():
            raise RuntimeError("Launch after cancellation")
        for i in (1, 2):
            activate(mouse=i==1)
            if i == 1 or not group:
                answer(6)
            wait_for(lambda: starts.exists() and starts.read_text() == "1"*i)
            wait_for(lambda: label(tile) == "test app.exe")
            time.sleep(.1)
            color(tile, False)
            activate()  # У работающего приложения нет значка трея.
            time.sleep(.65)
            if starts.read_text() != "1"*i:
                raise RuntimeError("Duplicate launch")
            stop.touch()
            wait_for(lambda: " · " in label(tile))
            stop.unlink()
            time.sleep(.1)
            color(tile, True)
            after = wt.RECT()
            user.GetWindowRect(tile, ct.byref(after))
            if bytes(pos) != bytes(after) or rules.read_bytes() != original:
                raise RuntimeError("Position or rules changed")
        exe.rename(folder / "gone.exe")
        activate()
        answer(1)
        (folder / "gone.exe").rename(exe)
        rules.write_bytes(original+b"\n")
        activate()
        if not group:
            answer(6)
        answer(1)
        if starts.read_text() != "11":
            raise RuntimeError("Launch after file change")
        print(f"group={group} gray=ok relaunch=ok cancel=ok position=ok missing=ok")
    finally:
        stop.touch()
        if proc.poll() is None:
            w = find(proc.pid)
            if w:
                user.PostMessageW(w, 0x12, 0, 0)
            try:
                proc.wait(timeout=2)
            except sp.TimeoutExpired:
                proc.kill()
                proc.wait()
        time.sleep(.25)


if __name__ == "__main__":
    user.SetThreadDpiAwarenessContext(-4)
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as temp:
        root = Path(temp)
        build(root)
        shutil.copyfile(binary, root / "trial.exe")
        (root / "tray-commander.update").write_text("off")
        for group in (False, True):
            mode = "launch" if group else "remember"
            (root / "starts").unlink(missing_ok=True)
            (root / "tray-commander.tsv").write_text(
                "tray-commander:1\nselect\tbase\nprofile\tbase\t-\n"
                f"app\t{root / 'Test App.exe'}\tgroup:A\t{mode}\n"
                f"app\t{root / 'Missing.exe'}\tgroup:A\tremember\n", encoding="utf8")
            move_closed(root)
            check(root, group)
