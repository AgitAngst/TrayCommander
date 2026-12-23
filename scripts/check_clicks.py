"""Стенд Windows 10: отдельный WinForms-владелец, панель и группа."""
import ctypes as ct
from ctypes import wintypes as wt
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time

from check_order import user, owner, find, CREATE
from check_resident import CALLBACK

SOURCE = r"""
using System;
using System.IO;
using System.Drawing;
using System.Windows.Forms;
class Owner {
    static void Log(string text) { File.AppendAllText("events", text + "\n"); }
    [STAThread] public static void Main(string[] args) {
        using (var icon = new NotifyIcon())
        using (var other = new NotifyIcon())
        using (var menu = new ContextMenuStrip()) {
            icon.Icon = SystemIcons.Application;
            icon.Text = "Tray test " + System.Diagnostics.Process.GetCurrentProcess().Id;
            icon.MouseUp += (s,e) => Log("up:" + e.Button);
            icon.MouseDown += (s,e) => Log("down:" + e.Button + ":" + e.Clicks);
            icon.DoubleClick += (s,e) => Log("double");
            menu.Items.Add("Test");
            menu.Opened += (s,e) => { Log("menu"); File.WriteAllText("popup", menu.Handle.ToInt64().ToString()); };
            menu.Closed += (s,e) => File.Delete("popup");
            icon.ContextMenuStrip = menu;
            icon.Visible = true;
            if (args.Length != 0) {
                other.Icon = SystemIcons.Application;
                other.Text = "Second";
                other.MouseDown += (s,e) => Log("wrong");
                other.Visible = true;
            }
            var timer = new Timer();
            timer.Interval = 100;
            timer.Tick += (s,e) => { if (File.Exists("exit")) Application.Exit(); };
            timer.Start();
            File.WriteAllText("ready", "");
            Application.Run();
        }
    }
}
"""


def wait_for(test):
    deadline = time.monotonic() + 5
    while not test():
        if time.monotonic() >= deadline:
            raise RuntimeError("Window or owner timeout")
        time.sleep(.05)


def check(exe, folder, xaml=False):
    app = folder / "trial.exe"
    fixture = folder / "Owner.exe"
    shutil.copyfile(exe, app)
    (folder / "owner.cs").write_text(SOURCE, encoding="ascii")
    sp.run(["powershell", "-NoProfile", "-Command",
            "Add-Type -OutputAssembly \"$PWD\\Owner.exe\" -OutputType WindowsApplication "
            "-ReferencedAssemblies System.Windows.Forms,System.Drawing -Path owner.cs -ErrorAction Stop"], cwd=folder, check=True,
           env=dict(os.environ, TEMP=str(folder), TMP=str(folder)))
    (folder / "tray-commander.update").write_text("off")
    (folder / "tray-commander.tsv").write_text(
        f"tray-commander:1\nselect\tbase\nprofile\tbase\t-\napp\t{fixture}\tgroup:A\tremember\n",
        encoding="utf8")
    events = folder / "events"
    for duplicate in (False, True):
        for name in ("ready", "exit", "events"):
            (folder / name).unlink(missing_ok=True)
        target = sp.Popen([fixture] + (["two"] if duplicate else []), cwd=folder)
        try:
            wait_for((folder / "ready").exists)
            # Дождаться окончания временного показа нового значка оболочкой.
            if xaml and not duplicate:
                input("Make the Tray test icon visible next to the clock, then press Enter: ")
            time.sleep(8 if not duplicate and not xaml else 1)
            for group in (False, True):
                process = sp.Popen([app, "--portable", "--tray" if group else "--panel"],
                                   creationflags=CREATE)
                try:
                    wait_for(lambda: find(process.pid))
                    win = find(process.pid)

                    def post(h, msg, wp, lp):
                        if not h or owner(h) != process.pid or not user.PostMessageW(h, msg, wp, lp):
                            raise RuntimeError("Lost test window")

                    time.sleep(.4)
                    if group:
                        post(win, CALLBACK, 0, (2 << 16) | 0x400)
                        time.sleep(.4)
                    tile = user.GetDlgItem(win, 10 if group else 11)
                    if not tile or not user.IsWindowVisible(tile):
                        raise RuntimeError("Missing test tile")
                    r = wt.RECT()
                    user.GetWindowRect(tile, ct.byref(r))
                    pt = wt.POINT(r.left + 8, r.top + 8)
                    user.ScreenToClient(win, ct.byref(pt))
                    xy = pt.x | (pt.y << 16)
                    for action in ("drag", "left", "double", "right"):
                        label = ct.create_unicode_buffer(260)
                        user.GetWindowTextW(tile, label, len(label))
                        if not user.IsWindowVisible(tile) or "owner.exe" not in label.value.lower():
                            raise RuntimeError(f"Test tile unavailable: {group=} {action=} {process.poll()=}")
                        started = time.monotonic()
                        events.unlink(missing_ok=True)
                        right = action == "right"
                        for n in range(2 if action == "double" else 1):
                            post(tile, 0x204 if right else 0x203 if n else 0x201, 2 if right else 1, 0x80008)
                            if action == "drag":
                                post(win, 0x200, 1, xy + 20)
                            post(win, 0x205 if right else 0x202, 0, xy)
                        if right and not duplicate:
                            popup = folder / "popup"
                            try:
                                wait_for(lambda: popup.exists() and popup.stat().st_size)
                            except RuntimeError:
                                print("menu timeout",group, process.poll(),user.IsWindowVisible(win),
                                      events.read_text() if events.exists() else "no events")
                                raise
                            menu = int(popup.read_text())
                            assert owner(menu) == target.pid
                            print("app_menu_ms", round(1000*(time.monotonic()-started)),
                                  "foreground", owner(user.GetForegroundWindow()) == target.pid)
                            assert user.PostMessageW(menu, 0x100, 27, 0)
                            wait_for(lambda: not popup.exists())
                        # Первый запуск процесса может занять всё отведённое ему время.
                        time.sleep(user.GetDoubleClickTime() / 1000 + .85)
                        if not duplicate and action != "drag" and not (xaml and action == "double"):
                            deadline = time.monotonic() + 2.5
                            while not events.exists() and time.monotonic() < deadline:
                                time.sleep(.05)
                            time.sleep(.1)
                        actual = events.read_text().splitlines() if events.exists() else []
                        expected = {"drag": [], "left": ["down:Left:1", "up:Left"],
                                    "double": ["down:Left:1", "up:Left", "double", "down:Left:2", "up:Left"],
                                    "right": ["down:Right:1", "menu", "up:Right"]}[action]
                        if xaml and action == "double":
                            expected = []
                        if duplicate:
                            expected = []
                        if actual != expected or target.poll() is not None:
                            raise RuntimeError(f"{group=} {duplicate=} {action}: {actual}")
                    print(f"{group=} {duplicate=} passed")
                finally:
                    if process.poll() is None:
                        if group and find(process.pid):
                            post(win, 0x12, 0, 0)
                        else:
                            process.terminate()
                        try:
                            process.wait(timeout=2)
                        except sp.TimeoutExpired:
                            process.kill()
                            process.wait()
        finally:
            (folder / "exit").touch()
            target.wait(timeout=3)


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("--xaml", action="store_true", help="Windows 11 with a visible XAML tray icon")
    args = parser.parse_args()
    if args.xaml and sys.getwindowsversion().build < 22000:
        parser.error("The XAML tray check requires Windows 11")
    user.SetThreadDpiAwarenessContext(-4)
    binary = args.exe.resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as temp:
        check(binary, Path(temp), args.xaml)
