"""Пик приватной выделенной памяти всей группы процессов на Windows x64."""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path
import subprocess
import sys
import _winapi


class BasicLimits(ct.Structure):
    _fields_ = [
        ("process_time", ct.c_int64), ("job_time", ct.c_int64),
        ("flags", wt.DWORD), ("min_ws", ct.c_size_t), ("max_ws", ct.c_size_t),
        ("active", wt.DWORD), ("affinity", ct.c_size_t),
        ("priority", wt.DWORD), ("scheduling", wt.DWORD),
    ]


class Limits(ct.Structure):
    _fields_ = [
        ("basic", BasicLimits), ("io", ct.c_uint64 * 6),
        ("process_limit", ct.c_size_t), ("job_limit", ct.c_size_t),
        ("peak_process", ct.c_size_t), ("peak_job", ct.c_size_t),
    ]


def check(result):
    if not result:
        raise ct.WinError(ct.get_last_error())


def measure(exe):
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    kernel.CreateJobObjectW.restype = wt.HANDLE
    job = kernel.CreateJobObjectW(None, None)
    check(job)
    try:
        # CREATE_SUSPENDED: всё дерево попадёт в группу до исполнения первой инструкции.
        proc, thread, _, _ = _winapi.CreateProcess(
            str(exe), subprocess.list2cmdline([str(exe), "--probe"]),
            None, None, False, 4, None, None, subprocess.STARTUPINFO(),
        )
        try:
            check(kernel.AssignProcessToJobObject(wt.HANDLE(job), wt.HANDLE(proc)))
            if kernel.ResumeThread(wt.HANDLE(thread)) == -1:
                raise ct.WinError(ct.get_last_error())
            if _winapi.WaitForSingleObject(proc, 12000) != 0 or _winapi.GetExitCodeProcess(proc):
                raise RuntimeError("Probe failed or timed out")
            info = Limits()
            check(kernel.QueryInformationJobObject(
                wt.HANDLE(job), 9, ct.byref(info), ct.sizeof(info), None))
            print(f"exe_bytes={exe.stat().st_size} peak_job_bytes={info.peak_job}", flush=True)
        finally:
            if _winapi.WaitForSingleObject(proc, 0) != 0:
                _winapi.TerminateProcess(proc, 1)
            _winapi.CloseHandle(thread)
            _winapi.CloseHandle(proc)
    finally:
        _winapi.CloseHandle(job)


if __name__ == "__main__":
    measure(Path(sys.argv[1]).resolve(strict=True))
