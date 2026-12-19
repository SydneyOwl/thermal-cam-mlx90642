"""Generate a public configuration by default, or read an explicitly selected device file."""
import argparse
import base64
import binascii
import os
from pathlib import Path
import re
import sys


VARIABLES = {"CLENT_KEY", "CLIENT_KEY", "PUBKEY", "RD_BASE_URL"}


def credentials(path):
    if not path.is_file() or path.stat().st_size > 65536:
        raise ValueError("MLX_RD_CONFIG 必须指向可读取的配置文件。")
    values = {}
    for number, line in enumerate(path.read_text(encoding="utf-8-sig").splitlines(), 1):
        line = line.strip().removeprefix("export ").lstrip()
        name, sep, value = line.partition("=")
        name, value = name.strip(), value.strip()
        if name not in VARIABLES:
            continue
        if not sep or name in values:
            raise ValueError(f"OTA .env 第 {number} 行缺少赋值或变量重复。")
        if value.startswith(("'", '"')):
            quoted = re.fullmatch(r"""(['"])(.*?)\1(?:\s+#.*)?""", value)
            if not quoted:
                raise ValueError(f"OTA .env 第 {number} 行引号不完整。")
            value = quoted[2]
        else:
            value = re.split(r"\s+#", value, maxsplit=1)[0].rstrip()
        values[name] = value
    key = values.get("CLENT_KEY", values.get("CLIENT_KEY", ""))
    if "CLENT_KEY" in values and "CLIENT_KEY" in values and key != values["CLIENT_KEY"]:
        raise ValueError("CLENT_KEY 与 CLIENT_KEY 不一致。")
    if not re.fullmatch(r"[A-Za-z0-9_-]{43}", key):
        raise ValueError("OTA .env 需要 43 位设备 Client Key（CLENT_KEY 或 CLIENT_KEY）。")
    encoded = values.get("PUBKEY", "")
    try:
        public = base64.b64decode(encoded, validate=True)
    except (ValueError, binascii.Error):
        public = b""
    if len(public) != 32 or base64.b64encode(public).decode("ascii") != encoded:
        raise ValueError("PUBKEY 必须是标准 Base64 编码的 32 字节 Ed25519 原始公钥。")
    origin = values.get("RD_BASE_URL", "").removesuffix("/")
    # Insert only an HTTPS origin into the C string. Reject paths, userinfo,
    # format specifiers and control characters before creating any output.
    host = re.fullmatch(r"https://([a-zA-Z0-9.-]+)(?::([0-9]{1,5}))?", origin)
    if (not host or len(host[1]) > 253 or not 1 <= int(host[2] or 443) <= 65535 or
            not all(re.fullmatch(r"[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?", label)
                    for label in host[1].split("."))):
        raise ValueError("RD_BASE_URL 需要 HTTPS 域名，可带端口，不带路径。")
    return key, public, origin


def write_changed(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    content = text.encode("ascii")
    if not path.exists() or path.read_bytes() != content:
        path.write_bytes(content)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--env-file", type=Path, default=os.getenv("MLX_RD_CONFIG") or None)
    parser.add_argument("--header", type=Path, required=True)
    parser.add_argument("--mode", type=Path, required=True)
    parser.add_argument("--offline-test", action="store_true", default=os.getenv("MLX_OTA_OFFLINE_TEST") == "1")
    args = parser.parse_args()
    try:
        mode = "offline-test" if args.offline_test else ("configured" if args.env_file else "public")
        key, public, origin = "", bytes(32), "https://disabled.invalid"
        if mode == "configured":
            if not args.env_file.is_absolute():
                raise ValueError("请用绝对路径指定 MLX_RD_CONFIG。")
            key, public, origin = credentials(args.env_file)
        data = ",".join(f"0x{byte:02x}" for byte in public)
        write_changed(args.header, '#pragma once\n#include <stdint.h>\n'
                      f'#define RD_ENABLED {int(mode == "configured")}\n'
                      f'#define RD_OFFLINE_TEST {int(args.offline_test)}\n'
                      f'#define RD_BASE_URL "{origin}"\n'
                      f'#define RD_BEARER "Bearer {key}"\n'
                      f'static const uint8_t rd_public_key[32] = {{{data}}};\n')
        write_changed(args.mode, mode + "\n")
    except (OSError, UnicodeError):
        sys.exit("OTA 配置文件必须可读、使用 UTF-8，且构建目录必须可写。")
    except ValueError as error:
        sys.exit(str(error))


if __name__ == "__main__":
    main()
