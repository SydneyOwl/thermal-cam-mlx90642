"""Run with PlatformIO Python. No real serial enumeration or hardware access."""
import contextlib
from hashlib import md5, sha256
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile
import zlib

import upgrade as u

from fixtures import APP, FULL, usb_zip


class MemoryBoard:
    """Implements only the RAM-backed stub operations used by esptool 4.9."""
    CHIP_NAME = "ESP32-S3"
    IMAGE_CHIP_ID = 9
    IS_STUB = True
    secure_download_mode = False
    BOOTLOADER_FLASH_OFFSET = 0
    FLASH_SECTOR_SIZE = 4096
    FLASH_WRITE_SIZE = 16384
    corruption = None

    def __init__(self):
        self.memory = bytearray(FULL)
        self.memory[0x9000:0xe000] = b"touch1-view2----" * 1280
        self.memory[u.APP + 48:u.APP + 53] = b"0.4.1"
        self.memory[u.APP + 112:] = b"\xff" * (len(self.memory) - u.APP - 112)
        self.writes = []

    def flash_id(self):
        return 0x1840ef

    def flash_set_parameters(self, size):
        assert size == 0x1000000

    def get_chip_revision(self):
        return 2

    def get_secure_boot_enabled(self):
        return False

    get_encrypted_download_disabled = get_secure_boot_enabled

    def read_flash(self, offset, length, cb=None):
        if cb:
            cb(length, length)
            if self.corruption:
                self.memory[self.corruption] ^= 1
        return bytes(self.memory[offset:offset+length])

    def flash_defl_begin(self, size, compressed, address):
        self.writes.append((address, size))
        self.pos = address
        self.z = zlib.decompressobj()
        return (compressed + self.FLASH_WRITE_SIZE - 1) // self.FLASH_WRITE_SIZE

    def flash_defl_block(self, block, seq, timeout):
        data = self.z.decompress(block)
        self.memory[self.pos:self.pos + len(data)] = data
        self.pos += len(data)

    def read_reg(self, addr, timeout):
        return 0

    def flash_md5sum(self, address, size):
        return md5(self.memory[address:address+size]).hexdigest()

    def flash_begin(self, size, address):
        assert size == address == 0

    def flash_defl_finish(self, reboot):
        assert not reboot


class OfflineTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tool, _ = u.load_tool()
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.bundle = usb_zip(Path(folder.name))
        cls.image = u.load_image(cls.bundle)

    def setUp(self):
        self.board = MemoryBoard()
        self.stdout = io.StringIO()
        output = contextlib.redirect_stdout(self.stdout)
        output.__enter__()
        self.addCleanup(output.__exit__, None, None, None)

    def test_initial_release(self):
        self.assertEqual(self.image.version, "0.1.0")
        self.assertEqual(self.image.digest, sha256(APP).hexdigest())
        with tempfile.TemporaryDirectory() as folder:
            with ZipFile(self.bundle) as archive:
                self.assertEqual(len(archive.namelist()), 3)
                self.assertTrue(all(n.endswith(".bin") for n in archive.namelist()))
                archive.extractall(folder)
                # A local package.py staging directory also has these metadata files.
                (Path(folder) / "VERSION.txt").write_text(self.image.version)
                (Path(folder) / "SHA256SUMS").write_bytes(archive.comment)
            self.assertEqual(self.image, u.load_image(folder))

    def test_version_sort(self):
        with tempfile.TemporaryDirectory() as d:
            for v in ["0.4.9", "0.4.10", "0.4.10-beta2"]:
                (Path(d) / f"mlx90642-es3x28p-v{v}-usb.zip").touch()
            self.assertIn("v0.4.10-usb", u.latest(Path(d)).name)

    def test_bad_files(self):
        with tempfile.TemporaryDirectory() as d:
            f = Path(d) / "测试.bin"
            f.write_bytes(self.image.app)
            with self.assertRaisesRegex(ValueError, "ZIP"):
                u.load_image(f)
            damaged = APP[:-1] + bytes([APP[-1] ^ 1])
            with self.assertRaisesRegex(ValueError, "SHA-256"):
                u.load_image(usb_zip(Path(d), damaged))
            other = bytearray(APP[:-32])
            other[80] ^= 1
            with self.assertRaisesRegex(ValueError, "热像仪"):
                u.load_image(usb_zip(Path(d), other + sha256(other).digest()))

    def test_changed_device_or_file(self):
        with patch.object(u, "devices", return_value=[("COM8", "B")]) as listing:
            with self.assertRaisesRegex(ValueError, "固件已变更"):
                u.flash("COM8", "A", 460800, self.bundle, "0"*64)
            listing.assert_not_called()
            with self.assertRaisesRegex(ValueError, "设备已变更"):
                u.flash("COM8", "A", 460800, self.bundle, self.image.fingerprint)

    def test_filter_non_native_usb_port(self):
        ports = [u.SimpleNamespace(device=device, vid=vid, pid=pid, serial_number="A")
                 for device, vid, pid in (("COM4", 0x1A86, 0x7523), ("COM5", 0x303A, 0x1001))]
        with patch("serial.tools.list_ports.comports", return_value=ports[:1]):
            self.assertEqual(u.devices(), [])
        with patch("serial.tools.list_ports.comports", return_value=ports[1:]):
            self.assertEqual(u.devices(), [("COM5", "A")])


if __name__ == "__main__":
    unittest.main(verbosity=2)
