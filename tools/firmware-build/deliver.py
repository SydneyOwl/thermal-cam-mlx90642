"""Bundle verified, split PlatformIO images for USB installation and upgrades."""
import argparse
from hashlib import sha256
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from build_mode import check_mode, destination, select_mode
from firmware_version import firmware_version

TOOLS = Path(__file__).resolve().parents[1]
ROOT = TOOLS.parent / "firmware"

def deliver(mode, english=False):
    version = firmware_version()
    name = f"mlx90642-es3x28p-v{version}"
    dest = destination(mode)
    if english:
        dest /= "en"
    folder = dest/"platformio"/f"v{version}"
    sums = (folder/"SHA256SUMS").read_bytes()
    hashes = dict(line.split("  ")[::-1] for line in sums.decode("ascii").splitlines())
    files = {}
    for kind in ("bootloader","partitions","app"):
        key = f"{name}-{kind}.bin"
        data = (folder/key).read_bytes()
        if sha256(data).hexdigest()!=hashes[key]:
            raise ValueError(f"Digest mismatch for {key}")
        if kind=="app":
            check_mode(data, mode)
        files[key] = data
    # Keep the three flash images as the only extractable files.
    comment = sums + b"\n" + mode.encode("ascii") + b"\n"
    for source in ("LICENSE", "THIRD_PARTY.md", "firmware/FONT-LICENSE.txt",
                   "firmware/components/melexis/LICENSE", "firmware/components/monocypher/LICENCE.md",
                   "LICENSES/esp-idf.txt"):
        comment += b"\n" + source.encode("ascii") + b"\n" + (ROOT.parent/source).read_bytes()
    if len(comment) > 65535:
        raise ValueError("USB archive notices exceed the ZIP comment limit")
    suffix = "-en" if english else ""
    archive = dest/f"{name}{suffix}-usb.zip"
    with ZipFile(archive,"w",compression=ZIP_DEFLATED) as zip_file:
        zip_file.comment = comment
        for key,value in files.items():
            zip_file.writestr(key,value)
    with ZipFile(archive) as zip_file:
        if zip_file.comment != comment or zip_file.testzip() or set(zip_file.namelist())!=files.keys() or any(
                zip_file.read(key)!=value for key,value in files.items()):
            raise ValueError("Archive round trip failed")
    print(archive,archive.stat().st_size,sha256(archive.read_bytes()).hexdigest())

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    select_mode(parser)
    parser.add_argument("--english",action="store_true",help="Bundle the English images")
    args=parser.parse_args()
    deliver(args.mode,args.english)
