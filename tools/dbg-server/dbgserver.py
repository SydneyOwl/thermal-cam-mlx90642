"""Receive local diagnostics from one paired MLX90642 at a time."""
import argparse
from getpass import getpass
from ipaddress import IPv4Address
import json
from pathlib import Path
import ssl
import sys
from threading import Thread

from dbgserver_lib import DebugServer, DEFAULT_PORT, LogError, OPERATIONS, Status, listen_address, pairing_key


def read_commands(server):
    while not server.stopping:
        try:
            operation = input().strip()
        except EOFError:
            return
        if operation == "help":
            print("  ".join(OPERATIONS), file=sys.stderr, flush=True)
        elif operation and not server.submit(operation):
            print("指令未提交。请检查仪器授权和指令名称（help）。", file=sys.stderr, flush=True)


def console_event(event):
    name = event["type"]
    if name == "hello":
        print("已连接 · 只读", file=sys.stderr, flush=True)
        return
    if name == "permission":
        message = "执行指令已授权，输入 help 查看指令" if event["lease"] else "已恢复只读"
        print(message, file=sys.stderr, flush=True)
    print(json.dumps(event, separators=(",", ":")), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", required=True, type=IPv4Address, help="电脑的局域网 IPv4 地址")
    parser.add_argument("--port", default=DEFAULT_PORT, type=int)
    parser.add_argument("--jsonl", type=Path, help="追加已验证的诊断数据")
    args = parser.parse_args()
    try:
        listen_address(args.bind, args.port)
    except ValueError as exc:
        parser.error(str(exc))
    if not sys.stdin.isatty():
        parser.error("请在交互终端中输入仪器配对码")
    try:
        key = pairing_key(getpass("仪器配对码（6 位数字）: "))
        server = DebugServer(args.bind, args.port, key, log_path=args.jsonl)
    except (ValueError, ssl.SSLError) as exc:
        parser.error(str(exc))

    statuses = {
        Status.LISTENING: f"等待仪器连接 {args.bind}:{args.port}",
        Status.PAIRING: "正在配对",
        Status.PAIR_FAILED: "配对失败，等待重连",
        Status.SESSION_ERROR: "连接中断或报文无效，等待重连",
        Status.DISCONNECTED: "仪器已断开，等待重连",
        Status.CODE_EXPIRED: "配对码已过期，请生成新码后重新开始监听",
    }
    Thread(target=read_commands, args=(server,), daemon=True).start()
    try:
        server.run(on_event=console_event, on_status=lambda state: print(statuses[state], file=sys.stderr, flush=True))
    except (OSError, LogError) as exc:
        parser.exit(1, f"{exc}\n")
    finally:
        server.stop()


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
