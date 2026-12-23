"""Пересобрать ресурсы Windows из исходных SVG. Для обычной сборки не требуется."""
from pathlib import Path
import struct
import subprocess


def make(svg, sizes):
    images = []
    entries = bytearray(struct.pack("<HHH", 0, 1, len(sizes)))
    offset = 6 + 16 * len(sizes)
    for size in sizes:
        png = subprocess.check_output(["resvg", "--width", str(size), str(svg), "-c"])
        if (png[:8] != b"\x89PNG\r\n\x1a\n" or
                struct.unpack_from(">IIBB", png, 16) != (size, size, 8, 6)):
            raise ValueError(f"Expected {size}px RGBA for {svg}")
        entries.extend(struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0,
                                   1, 32, len(png), offset))
        images.append(png)
        offset += len(png)
    svg.with_suffix(".ico").write_bytes(entries + b"".join(images))


if __name__ == "__main__":
    folder = Path(__file__).resolve().parents[1] / "native" / "icons"
    tray = (16, 20, 24, 28, 32, 40, 48, 64)
    make(folder / "app.svg", tray + (96, 128, 256))
    for name in ("dark-ink", "white-ink"):
        make(folder / (name + ".svg"), tray)
