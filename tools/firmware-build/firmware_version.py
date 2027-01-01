"""Resolve one numeric version for ESP-IDF, the simulator and USB packages."""
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PART = r"(?:0|[1-9][0-9]{0,2})"
VERSION = rf"{PART}\.{PART}\.{PART}"


def firmware_version():
    version = os.environ.get("MLX_VERSION")
    if version is None:
        try:
            tag = subprocess.check_output(
                ["git", "describe", "--tags", "--exact-match", "--match", "v[0-9]*"],
                cwd=ROOT, stderr=subprocess.DEVNULL, text=True,
            ).strip()
            version = tag[1:]
        except (FileNotFoundError, subprocess.CalledProcessError):
            # An untagged checkout or source ZIP still needs a numeric USB version.
            notes = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
            match = re.search(rf"^## .*?v({VERSION})(?![\w.-])", notes, re.MULTILINE)
            version = match[1] if match else ""
    if not re.fullmatch(VERSION, version):
        raise ValueError("Set MLX_VERSION to X.Y.Z (each component 0-999, no leading zeros)")
    return version


if __name__ == "__main__":
    print(firmware_version())
