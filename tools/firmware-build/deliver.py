"""Bundle verified, split PlatformIO images with the data-preserving USB tool."""
import argparse
from hashlib import sha256
from pathlib import Path
import re
from zipfile import ZIP_DEFLATED, ZipFile

from build_mode import check_mode, destination, select_mode

TOOLS = Path(__file__).resolve().parents[1]
ROOT = TOOLS.parent / "firmware"

def deliver(mode):
    version = re.search(r'set\(PROJECT_VER "([^"]+)"\)',(ROOT/"CMakeLists.txt").read_text())[1]
    name = f"mlx90642-es3x28p-v{version}"
    dest = destination(mode)
    folder = dest/"platformio"/f"v{version}"
    sums = (folder/"SHA256SUMS").read_bytes()
    hashes = dict(line.split("  ")[::-1] for line in sums.decode("ascii").splitlines())
    files = {"VERSION.txt":(version+"\n").encode(),"SHA256SUMS":sums}
    for kind in ("bootloader","partitions","app"):
        key = f"{name}-{kind}.bin"
        data = (folder/key).read_bytes()
        if sha256(data).hexdigest()!=hashes[key]:
            raise ValueError(f"Digest mismatch for {key}")
        if kind=="app":
            check_mode(data, mode)
        files[key] = data
    for key in ("flash.ps1", "烧录说明.md"):
        files[key] = (ROOT/key).read_bytes()
    files["LICENSE"] = (ROOT.parent/"LICENSE").read_bytes()
    files["BUILD-MODE.txt"] = (mode + "\n").encode("ascii")
    files["upgrade.py"] = (TOOLS/"flasher/upgrade.py").read_bytes()
    # Keep the notices usable in the standalone USB archive.
    notices = (ROOT.parent/"THIRD_PARTY.md").read_text(encoding="utf-8")
    paths = {
        "firmware/FONT-LICENSE.txt": "FONT-LICENSE.txt",
        "firmware/components/melexis/LICENSE": "MELEXIS-LICENSE.txt",
        "firmware/components/monocypher/LICENCE.md": "MONOCYPHER-LICENSE.md",
        "LICENSES/esp-idf.txt": "ESP-IDF-LICENSE.txt",
    }
    for source, notice_name in paths.items():
        files[notice_name] = (ROOT.parent/source).read_bytes()
        notices = notices.replace(f"({source})", f"({notice_name})")
    files["THIRD_PARTY.md"] = notices.encode("utf-8")
    archive = dest/f"{name}-usb.zip"
    with ZipFile(archive,"w",compression=ZIP_DEFLATED) as zip_file:
        for key,value in files.items():
            zip_file.writestr(key,value)
    with ZipFile(archive) as zip_file:
        if zip_file.testzip() or set(zip_file.namelist())!=files.keys() or any(
                zip_file.read(key)!=value for key,value in files.items()):
            raise ValueError("Archive round trip failed")
    print(archive,archive.stat().st_size,sha256(archive.read_bytes()).hexdigest())

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    select_mode(parser)
    deliver(parser.parse_args().mode)
