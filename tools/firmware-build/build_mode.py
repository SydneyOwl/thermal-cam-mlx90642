"""Keep public, local service and non-flashable test packages separate."""
from pathlib import Path

FIRMWARE = Path(__file__).resolve().parents[2] / "firmware"


def select_mode(parser):
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--configured", action="store_const", const="configured", dest="mode",
                       help="package an explicitly configured private build under release/private")
    group.add_argument("--offline-test", action="store_const", const="offline-test", dest="mode",
                       help="write non-flashable test artifacts under .pio")
    parser.set_defaults(mode="public")


def destination(mode):
    return {
        "public": FIRMWARE / "release",
        "configured": FIRMWARE / "release/private",
        "offline-test": FIRMWARE / ".pio/host/ota-test-release",
    }[mode]


def check_mode(app, mode):
    public = b"MLX_RD_PUBLIC" in app
    test = b"MLX_RD_OTA_OFFLINE_TEST" in app
    if (public, test) != (mode == "public", mode == "offline-test"):
        raise ValueError("Image and requested build mode disagree. Rebuild before packaging.")
