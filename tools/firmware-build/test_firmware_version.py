import os
import unittest
from unittest.mock import patch

from firmware_version import firmware_version


class VersionTests(unittest.TestCase):
    @patch.dict(os.environ, {"MLX_VERSION": "12.0.999"})
    @patch("firmware_version.subprocess.check_output")
    def test_ci_overrides_checkout(self, git):
        self.assertEqual(firmware_version(), "12.0.999")
        git.assert_not_called()

    @patch.dict(os.environ)
    @patch("firmware_version.subprocess.check_output", return_value="v1.2.3\n")
    def test_local_tag(self, git):
        os.environ.pop("MLX_VERSION", None)
        self.assertEqual(firmware_version(), "1.2.3")

    @patch.dict(os.environ)
    @patch("firmware_version.subprocess.check_output", side_effect=FileNotFoundError)
    @patch("pathlib.Path.read_text", return_value="# Notes\n## Release v2.3.4\n## v2.3.3\n")
    def test_source_archive(self, notes, git):
        os.environ.pop("MLX_VERSION", None)
        self.assertEqual(firmware_version(), "2.3.4")

    def test_invalid_input_does_not_fall_back(self):
        for value in ("", "v1.2.3", "1.2", "1.02.3", "1.2.1000", "1.2.3-rc", "1.2.3\n"):
            with self.subTest(value=value), patch.dict(os.environ, MLX_VERSION=value):
                with self.assertRaises(ValueError):
                    firmware_version()
