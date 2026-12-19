"""Create the Windows app icon and build the one-file, windowed executable."""
from math import hypot, sin
from pathlib import Path
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parent


def mark(n):
    def pixel(x, y):
        if hypot(max(abs(x-24)-12, 0), max(abs(y-24)-12, 0)) > 12:
            return (0, 0, 0, 0)
        for i, color in enumerate(((97, 234, 208), (250, 201, 96), (255, 125, 91))):
            low, high = ((15, 34), (10, 37), (13, 32))[i]
            t = max(low, min(y, high))
            if hypot(x - (15 + i*9 + 1.9*sin((t-22)/3.7)), y-t) < 2.15:
                return (*color, 255)
        return (19, 45, 64, 255)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    raw = bytearray()
    for row in range(n):
        raw.append(0)
        for col in range(n):
            pixels = [pixel((col+dx)*48/n, (row+dy)*48/n)
                      for dx in (0.25, 0.75) for dy in (0.25, 0.75)]
            raw.extend(sum(values)//4 for values in zip(*pixels))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


if __name__ == "__main__":
    assets = ROOT / "build"
    assets.mkdir(exist_ok=True)
    png = mark(192)
    (assets / "mark.png").write_bytes(png)
    (assets / "mark.ico").write_bytes(struct.pack("<HHHBBBBHHII", 0, 1, 1, 192, 192, 0, 0, 1, 32, len(png), 22) + png)
    subprocess.run([sys.executable, "-m", "PyInstaller", "--onefile", "--windowed", "--noconfirm", "--clean",
                    "--name", "MLX-Flasher", "--specpath", "build", "--icon", str(assets / "mark.ico"),
                    "--add-data", f"{assets / 'mark.png'}:.", "--add-data", f"{ROOT / 'upgrade.py'}:.",
                    str(ROOT / "app.py")], cwd=ROOT, check=True)
