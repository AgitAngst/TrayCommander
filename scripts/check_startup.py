"""Проверка обычного запуска EXE без параметров в изолированной папке."""
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time
from check_clicks import wait_for
from check_resident import user, find, owner, CALLBACK


def check(root, exe):
    app = root / "Test app.exe"
    shutil.copyfile(exe, app)
    local = root / "TrayCommander"
    local.mkdir()
    for folder in (root, local):
        (folder / "tray-commander.update").write_text("off")
    env = dict(os.environ, LOCALAPPDATA=str(root), TEMP=str(root), TMP=str(root))

    for args in ([], ["--portable"], ["--tray"]):
        restart = args == ["--tray"]
        launch_env = dict(env, TRAY_COMMANDER_RESTART="1") if restart else env
        with sp.Popen([app, *args], cwd=root, env=launch_env, stdout=sp.PIPE if restart else None) as proc:
            try:
                wait_for(lambda: find(proc.pid))
                w = find(proc.pid)

                def post(msg, a=0, b=0):
                    assert owner(w) == proc.pid and user.PostMessageW(w, msg, a, b)
                    time.sleep(.12)

                if args == ["--tray"]:
                    time.sleep(.4)
                    assert not user.IsWindowVisible(w)
                    assert proc.stdout.read(5) == b"READY"
                else:
                    wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(w, 2)))
                    post(0x100, 27)
                    wait_for(lambda: not user.IsWindowVisible(w))
                assert proc.poll() is None
                sp.run([app, *([] if args == ["--tray"] else args)], cwd=root,
                       env=env, timeout=5, check=True)
                wait_for(lambda: user.IsWindowVisible(user.GetDlgItem(w, 2)))
                assert owner(w) == proc.pid
                post(0x10)
                post(CALLBACK, 0, (1 << 16) | 0x7B)
                for key in (40, 40, 13):
                    post(0x100, key)
                assert proc.wait(timeout=5) == 0
                print(args or ["default"], "reopen=ok exit=ok")
            finally:
                if proc.poll() is None:
                    proc.kill()

    rules = local / "rules.tsv"
    rules.write_bytes(b"invalid")
    with sp.Popen([app], cwd=root, env=env) as proc:
        try:
            def dialog():
                w = user.FindWindowExW(None, None, "#32770", "Tray Commander")
                return w if w and owner(w) == proc.pid and user.IsWindowVisible(w) else None
            wait_for(dialog)
            # Для MB_OK Windows может назначить кнопке идентификатор IDCANCEL.
            button = user.FindWindowExW(dialog(), None, "Button", None)
            assert button and owner(button) == proc.pid
            assert user.PostMessageW(button, 0xF5, 0, 0)  # BM_CLICK
            assert proc.wait(timeout=5) == 1 and rules.read_bytes() == b"invalid"
            print("invalid settings=visible error, file intact")
        finally:
            if proc.poll() is None:
                proc.kill()


if __name__ == "__main__":
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(dir=binary.parent) as tmp:
        check(Path(tmp), binary)
