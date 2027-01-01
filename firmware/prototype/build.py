"""Build the offline LCD simulator from the working firmware. Requires Zig 0.15."""
import base64
from pathlib import Path
import sys
import subprocess

here = Path(__file__).resolve().parent
root = here.parent
src = root / "src"
build = root / ".pio" / "host" / "prototype"
build.mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(root.parent / "tools/firmware-build"))
from firmware_version import firmware_version
version = firmware_version()
major, minor, patch = map(int, version.split("."))

core_sources = (src / "core_sources.txt").read_text(encoding="utf-8").splitlines()
(build / "preview_version.h").write_text(
    f'#define PREVIEW_VERSION "{version}"\n#define PREVIEW_NEXT_VERSION "{major}.{minor}.{patch+1}"\n',
    encoding="ascii",
)
binary = build / "lcd.wasm"
subprocess.run([
    "zig", "cc", "-target", "wasm32-wasi", "-mexec-model=reactor", "-Oz",
    "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-DUI_NETWORK", "-Wall", "-Wextra", "-Werror",
    "-Isrc", "-I.pio/host/prototype", "-Wl,--strip-all",
    "prototype/bridge.c", "prototype/card.c", "prototype/media_port.c", "prototype/network.c",
    *(str(Path("src") / name) for name in core_sources),
    "-o", str(binary)
], cwd=root, check=True)
data = base64.b64encode(binary.read_bytes()).decode("ascii")
shell = (here / "panel.html").read_text(encoding="utf-8")
shell = shell.replace("@@VERSION@@", version).replace("@@WASM@@", data)
standalone = shell.replace("@@ENTRY@@", "launcher")
output = root / "prototype.html"
output.write_text(standalone, encoding="utf-8", newline="\n")
print(output.relative_to(root), version, len(standalone.encode("utf-8")), "bytes")
