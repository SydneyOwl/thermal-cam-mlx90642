"""Synthetic, non-bootable ESP32-S3 images for in-memory USB tests."""
from hashlib import sha256
import struct
from zipfile import ZipFile

import upgrade as u


VERSION = "0.1.0"
BASE = f"mlx90642-es3x28p-v{VERSION}"


def segment(app):
    # One data segment, no executable code, with the same header locations
    # as an ESP-IDF image. Exercise checksums without shipping an old firmware.
    data = bytearray(8192 if app else 1024)
    if app:
        data[:4] = b"\x32\x54\xcd\xab"
        data[16:48] = VERSION.encode().ljust(32, b"\0")
        data[48:80] = u.PROJECT.ljust(32, b"\0")
    image = bytearray(24)
    image[:4] = bytes((0xe9, 1, 0, 0x4f))
    image[12] = 9
    image[17:19] = b"\xff\xff"  # No maximum chip revision
    image[23] = 1
    image.extend(struct.pack("<II", 0x3c000020, len(data)))
    image.extend(data)
    image.extend(bytes(15 - len(image) % 16))
    check = 0xef
    for byte in data:
        check ^= byte
    image.append(check)
    return bytes(image) + sha256(image).digest()


APP = segment(True)
BOOT = segment(False)
FULL = (BOOT.ljust(u.PARTITIONS, b"\xff") + u.OTA_TABLE).ljust(u.APP, b"\xff") + APP


def usb_zip(folder, app=APP):
    path = folder / (BASE + "-usb.zip")
    with ZipFile(path, "w") as package:
        hashes = []
        for part, data in (("app", app), ("bootloader", BOOT), ("partitions", u.OTA_TABLE)):
            name = f"{BASE}-{part}.bin"
            package.writestr(name, data)
            hashes.append(f"{sha256(data).hexdigest()}  {name}\n")
        package.comment = "".join(hashes).encode("ascii")
    return path
