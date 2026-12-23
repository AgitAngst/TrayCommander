"""Выбор коллажа через меню своей группы и сброс после перезапуска."""
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time
from check_clicks import wait_for
from check_resident import CALLBACK, CREATE, find, owner, user
from check_relaunch import build


def choose(app, steps, expected):
    proc = sp.Popen([app, "--portable", "--tray"], creationflags=CREATE)
    try:
        wait_for(lambda: find(proc.pid))
        win = find(proc.pid)
        time.sleep(.5)
        def post(msg, key, data=0):
            if owner(win) != proc.pid or not user.PostMessageW(win, msg, key, data):
                raise RuntimeError("Lost test panel")
            time.sleep(.12)
        post(CALLBACK, 0, (2 << 16) | 0x7b)
        for _ in range(steps):
            post(0x100, 40)
        post(0x100, 13)
        rules = app.with_name("tray-commander.tsv")
        wait_for(lambda: rules.read_text(encoding="utf8") == expected)
        post(CALLBACK, 0, (2 << 16) | 0x400)
        wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(win, 11)))
        post(0x12, 0)
        proc.wait(timeout=3)
    finally:
        if proc.poll() is None:
            proc.terminate()
            proc.wait()


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=exe.parent) as temp:
        folder = Path(temp)
        build(folder)
        app = folder / "trial.exe"
        shutil.copyfile(exe, app)
        (folder / "tray-commander.update").write_text("off")
        head = "tray-commander:1\nselect\tbase\nprofile\tbase\t-\n"
        items = "".join(f"app\t{folder / name}\tgroup:Test\tremember\n"
                        for name in ("Test App.exe", "trial.exe"))
        rules = folder / "tray-commander.tsv"
        rules.write_text(head + f"icon\tTest\t{folder / 'test.ico'}\n" + items, encoding="utf8")
        choose(app, 3, head + "icon\tTest\tcollage\n" + items)
        choose(app, 2, head + items)
        print("ico=loaded collage=saved number=restored group=accessible")
