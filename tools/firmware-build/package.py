"""Validate and export separate bootloader, partition and application images."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import sys

from build_mode import check_mode, destination as output_dir, select_mode
from firmware_version import firmware_version

TOOLS = Path(__file__).resolve().parents[1]
ROOT = TOOLS.parent / "firmware"
sys.path.insert(0,str(TOOLS/"flasher"))
from upgrade import APP, LIMIT, OTA_DATA, OTA_TABLE, PARTITIONS, SECTOR, app_version, check_image


def package(pio, mode, english=False):
    if pio:
        env = "es3x28p-en" if english else "es3x28p"
        build = Path(os.environ.get("PLATFORMIO_BUILD_DIR",str(ROOT/".pio/build")))/env
    else:
        build = ROOT/"build"
    destination = output_dir(mode)
    if english:
        destination /= "en"
    if pio:
        destination /= "platformio"
    desc = json.loads((build/"project_description.json").read_text(encoding="utf-8"))
    args = json.loads((build/"flasher_args.json").read_text(encoding="utf-8"))
    version = desc["project_version"]
    if (desc["target"],desc["project_name"],args["flash_settings"]["flash_size"]) != (
            "esp32s3","mlx90642_es3x28p","16MB"):
        raise ValueError("Wrong target, project or flash size")
    if version != firmware_version():
        raise ValueError("Stale or invalid project version")
    built_mode = (build/"rd_build_mode.txt").read_text(encoding="ascii").strip()
    if built_mode != mode:
        raise ValueError("Select the package mode matching the OTA build configuration")
    cfg = json.loads((build/"config/sdkconfig.json").read_text(encoding="utf-8"))
    if not all(cfg.get(option) for option in ("BOOTLOADER_APP_ROLLBACK_ENABLE",
                                             "MBEDTLS_HAVE_TIME_DATE","MBEDTLS_CERTIFICATE_BUNDLE")):
        raise ValueError("Rebuild with rollback, TLS dates and certificate bundle enabled")
    files = {int(offset,0):name for offset,name in args["flash_files"].items()}
    if not {0,PARTITIONS,APP} <= files.keys() or files.keys()-{0,PARTITIONS,OTA_DATA,APP}:
        raise ValueError("Unexpected ESP32-S3 flash offsets")
    if pio:
        files = {0:"bootloader.bin",PARTITIONS:"partitions.bin",APP:"firmware.bin"}
    boot, table, app = ((build/files[offset]).read_bytes() for offset in (0,PARTITIONS,APP))
    if (len(boot)>PARTITIONS or len(table)>SECTOR or table.ljust(SECTOR,b"\xff")!=OTA_TABLE.ljust(SECTOR,b"\xff") or
            len(app)>LIMIT or app_version(app)!=version):
        raise ValueError("Unexpected OTA partition layout, image size or version")
    check_image(boot)
    check_image(app)
    check_mode(app, mode)
    if pio:
        zh = "正在检测探头".encode("utf-8") + b"\0"
        en = b"Checking sensor\0"
        if (zh in app, en in app) != (not english, english):
            raise ValueError("Sensor prompt does not match the selected UI language")
    destination /= f"v{version}"
    destination.mkdir(parents=True,exist_ok=True)
    sums = []
    for kind,data in (("bootloader",boot),("partitions",table),("app",app)):
        name = f"mlx90642-es3x28p-v{version}-{kind}.bin"
        (destination/name).write_bytes(data)
        sums.append(f"{sha256(data).hexdigest()}  {name}\n")
        print(name,len(data),"bytes")
    (destination/"SHA256SUMS").write_text("".join(sums),encoding="ascii",newline="\n")
    (destination/"VERSION.txt").write_text(version+"\n",encoding="ascii",newline="\n")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platformio",action="store_true")
    parser.add_argument("--english",action="store_true",help="Use the es3x28p-en PlatformIO build")
    select_mode(parser)
    options=parser.parse_args()
    if options.english and not options.platformio:
        parser.error("--english requires --platformio")
    package(options.platformio,options.mode,options.english)
