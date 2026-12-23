"""Измерение фоновой панели на Windows x64. Нужен свободный рабочий стол."""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from check_resident import CALLBACK, CREATE, find, owner, user

kernel = ct.WinDLL("kernel32", use_last_error=True)


class Counters(ct.Structure):
    # PROCESS_MEMORY_COUNTERS_EX
    _fields_ = [("size", wt.DWORD), ("faults", wt.DWORD),
                ("working_and_pagefile", ct.c_size_t * 8), ("private", ct.c_size_t)]


def sample(proc):
    mem = Counters()
    mem.size = ct.sizeof(mem)
    times = [ct.c_uint64() for _ in range(4)]
    handle = wt.HANDLE(int(proc._handle))
    if not kernel.K32GetProcessMemoryInfo(handle, ct.byref(mem), mem.size):
        raise ct.WinError(ct.get_last_error())
    if not kernel.GetProcessTimes(handle, *(ct.byref(t) for t in times)):
        raise ct.WinError(ct.get_last_error())
    return mem.private, (times[2].value + times[3].value) / 10_000_000, time.perf_counter()


def measure(args, mode):
    proc = subprocess.Popen(args, creationflags=CREATE)
    try:
        time.sleep(0.8)
        w = find(proc.pid)

        def post(msg, a, b):
            if not w or owner(w) != proc.pid or not user.PostMessageW(w, msg, a, b):
                raise RuntimeError("Test window unavailable")
            time.sleep(0.2)

        for state, seconds in (("idle", 11), ("open", 2), ("hidden", 11)):
            if state == "open":
                post(CALLBACK, 0, (1 << 16) | 0x400)
            if state == "hidden":
                post(0x10, 0, 0)
            if not w or bool(user.IsWindowVisible(w)) != (state == "open"):
                raise RuntimeError("Wrong initial visibility")
            start, cpu, tick = sample(proc)
            time.sleep(seconds)
            end, total, now = sample(proc)
            if proc.poll() is not None or bool(user.IsWindowVisible(w)) != (state == "open"):
                raise RuntimeError("Panel closed or lost focus")
            print(f"{mode} {state} seconds={now-tick:.2f} private={start},{end} "
                  f"cpu_ms={(total-cpu)*1000:.3f} core_percent={100*(total-cpu)/(now-tick):.4f}")
        post(CALLBACK, 0, (1 << 16) | 0x7B)
        for key in (40, 40, 13):
            post(0x100, key, 0)
        if proc.wait(timeout=3):
            raise RuntimeError("Resident exit failed")
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve(strict=True)
    print(f"windows_build={sys.getwindowsversion().build} exe_bytes={exe.stat().st_size}")
    measure([exe, "--tray", "--demo"], "demo")
    with tempfile.TemporaryDirectory(dir=exe.parent) as folder:
        app = Path(folder) / "panel.exe"
        shutil.copyfile(exe, app)
        # Сетевой запрос при запуске и обновление не должны искажать замер.
        app.with_name("tray-commander.update").write_text("off")
        app.with_name("tray-commander.tsv").write_text(
            "tray-commander:1\nselect\tauto\nprofile\tbase\t-\n"
            f"profile\tTest\t{app}\napp\tC:\\Demo\\A.exe\tgroup:Apps\tremember\n",
            encoding="utf8")
        measure([app, "--portable", "--tray"], "auto")
