import base64
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from ota_config import credentials, main
from build_mode import check_mode
from unittest.mock import patch


class ConfigTests(unittest.TestCase):
    def test_spelling_and_raw_key(self):
        with TemporaryDirectory() as folder:
            path=Path(folder)/"fixture.env"
            key, raw="a"*43, bytes(range(32))
            encoded=base64.b64encode(raw).decode("ascii")
            for name in ("CLENT_KEY","CLIENT_KEY"):
                path.write_text(f"export {name}='{key}' # device\nPUBKEY={encoded}\nRD_BASE_URL=https://updates.example.org:8443/\nUPLOAD_KEY=ignored\n",
                                encoding="utf-8-sig")
                self.assertEqual(credentials(path),(key,raw,"https://updates.example.org:8443"))

    def test_reject_conflicting_keys_and_bad_public_key(self):
        with TemporaryDirectory() as folder:
            path=Path(folder)/"fixture.env"
            key="a"*43
            for body in (f"CLENT_KEY={key}\nCLIENT_KEY="+("b"*43)+"\n",f"CLENT_KEY={key}\nPUBKEY=bad\n",
                         f"CLENT_KEY={key}\nCLENT_KEY={key}\n"):
                path.write_text(body+"RD_BASE_URL=https://updates.example.org\n",encoding="utf-8")
                with self.assertRaises(ValueError):
                    credentials(path)

    def test_reject_unsafe_origins(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.env"
            for origin in ("", "http://example.org", "https://example.org/api", "https://a@b",
                           "https://example.org:65536", "https://example.org?x", "https://%s",
                           'https://bad"host', "https://a..org"):
                path.write_text(f"CLIENT_KEY={'a'*43}\nPUBKEY={base64.b64encode(bytes(32)).decode()}\n"
                                f"RD_BASE_URL={origin}\n", encoding="utf-8")
                with self.subTest(origin=origin), self.assertRaises(ValueError):
                    credentials(path)

    def test_public_reset_after_private_build_and_test_priority(self):
        with TemporaryDirectory() as directory:
            folder = Path(directory)
            header, mode = folder / "header", folder / "mode"
            config = folder / "fixture.env"
            args = ["ota_config.py", "--header", str(header), "--mode", str(mode)]
            config.write_text(f"CLIENT_KEY={'q'*43}\nPUBKEY={base64.b64encode(bytes(32)).decode()}\n"
                              "RD_BASE_URL=https://updates.example.org\n", encoding="utf-8")
            with patch("sys.argv", args), patch.dict("os.environ", {"MLX_RD_CONFIG": str(config)}, clear=True):
                main()
                self.assertEqual(mode.read_text().strip(), "configured")
                self.assertIn("RD_ENABLED 1", header.read_text())
                self.assertIn("https://updates.example.org", header.read_text())
            config.unlink()
            with patch("sys.argv", args), patch.dict("os.environ", {"MLX_OTA_ENV_FILE": str(config)}, clear=True):
                main()
                self.assertEqual(mode.read_text().strip(), "public")
                self.assertIn("RD_ENABLED 0", header.read_text())
                self.assertNotIn("q"*43, header.read_text())
                self.assertNotIn("updates.example.org", header.read_text())
            with patch("sys.argv", args + ["--offline-test", "--env-file", str(config)]), patch.dict(os.environ, {}, clear=True):
                main()
                self.assertEqual(mode.read_text().strip(), "offline-test")

    def test_reject_mixed_build_modes(self):
        samples = {"public": b"MLX_RD_PUBLIC", "configured": b"private",
                   "offline-test": b"MLX_RD_OTA_OFFLINE_TEST"}
        for actual, image in samples.items():
            for requested in samples:
                if actual == requested:
                    check_mode(image, requested)
                else:
                    with self.assertRaises(ValueError):
                        check_mode(image, requested)
