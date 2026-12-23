"""Сверка всех кадров ICO с ресурсами собранного EXE без его запуска."""
import ctypes as ct
from pathlib import Path
import struct
import sys


def api(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.argtypes, fn.restype = args, result
    return fn


ptr, num = ct.c_void_p, ct.c_uint
kernel = ct.WinDLL("kernel32", use_last_error=True)
user = ct.WinDLL("user32", use_last_error=True)
load = api(kernel, "LoadLibraryExW", ptr, ct.c_wchar_p, ptr, num)
find = api(kernel, "FindResourceW", ptr, ptr, ptr, ptr)
size_of = api(kernel, "SizeofResource", num, ptr, ptr)
read = api(kernel, "LoadResource", ptr, ptr, ptr)
lock = api(kernel, "LockResource", ptr, ptr)
free = api(kernel, "FreeLibrary", ct.c_int, ptr)
image = api(user, "LoadImageW", ptr, ptr, ptr, num, num, num, num)
destroy = api(user, "DestroyIcon", ct.c_int, ptr)


def resource(module, key, kind):
    entry = find(module, key, kind)
    if not entry or not (data := lock(read(module, entry))):
        raise ct.WinError(ct.get_last_error())
    return ct.string_at(data, size_of(module, entry))


def check(module, key, name):
    ico = (Path(__file__).resolve().parents[1] / "native" / "icons" / name).read_bytes()
    group = resource(module, key, 14)  # RT_GROUP_ICON
    assert group[:6] == ico[:6]
    count = struct.unpack_from("<H", group, 4)[0]
    for i in range(count):
        pos = 6 + i * 16
        width, height, _, _, _, _, length, offset = struct.unpack_from("<BBBBHHII", ico, pos)
        entry = 6 + i * 14
        assert group[entry:entry+2] == bytes([width, height])
        frame = struct.unpack_from("<H", group, entry + 12)[0]
        assert resource(module, frame, 3) == ico[offset:offset+length]  # RT_ICON
        handle = image(module, key, 1, width or 256, height or 256, 0)
        if not handle or not destroy(handle):
            raise ct.WinError(ct.get_last_error())
    print(f"{name}: {count} frames verified")


if __name__ == "__main__":
    exe = load(str(Path(sys.argv[1]).resolve()), None, 2)  # LOAD_LIBRARY_AS_DATAFILE
    if not exe:
        raise ct.WinError(ct.get_last_error())
    try:
        for number, filename in enumerate(("app.ico", "dark-ink.ico", "white-ink.ico"), 101):
            check(exe, number, filename)
    finally:
        free(exe)
