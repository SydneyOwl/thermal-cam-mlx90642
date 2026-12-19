"""Receive and validate diagnostics from a paired MLX90642 instrument."""
from collections import deque
from contextlib import ExitStack
from enum import Enum
from ipaddress import IPv4Address
import json
from pathlib import Path
import re
from select import select
import socket
import ssl
from threading import Event, Lock
from time import monotonic

IDENTITY = "mlx90642-debug-v1"
CIPHER = "ECDHE-PSK-AES128-CBC-SHA256"
MAX_LINE = 511
LOG_FIELDS = {
    "hz", "capture_fps10", "display_fps10", "probe_errors", "display_skipped",
    "recorded", "record_dropped", "ota", "heap_internal", "heap_largest",
    "log_dropped",
}
OPERATIONS = ("snapshot", "logs-normal", "logs-warnings")
STATUSES = {"done", "read-only", "busy", "duplicate"}
DEFAULT_PORT = 8765
CODE_TTL_SECONDS = 300

class LogError(RuntimeError):
    """The diagnostic stream could not be written to the selected file."""

class ListenError(OSError):
    """The server could not bind or start the listening socket."""

class Status(Enum):
    LISTENING = "listening"
    PAIRING = "pairing"
    PAIR_FAILED = "pair-failed"
    SESSION_ERROR = "session-error"
    DISCONNECTED = "disconnected"
    CODE_EXPIRED = "code-expired"

def listen_address(address, port):
    address = IPv4Address(address)
    if address.is_unspecified or address.is_loopback or address.is_multicast or not 1 <= port <= 65535:
        raise ValueError("请指定电脑的局域网 IPv4 地址和有效端口")
    return str(address), port

def pairing_key(text):
    code = text.strip()
    if re.fullmatch(r"[0-9]{6}", code):
        return code.encode("ascii")
    legacy = "".join(text.split())
    if re.fullmatch(r"[0-9a-fA-F]{32}", legacy):
        return bytes.fromhex(legacy)
    raise ValueError("请输入 6 位数字配对码，旧固件仍可使用 32 位十六进制密钥")

def server_context(key):
    if not getattr(ssl, "HAS_PSK", False):
        raise ValueError("需要 Python 3.13 或更新版本，并启用 OpenSSL TLS-PSK")
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.minimum_version = context.maximum_version = ssl.TLSVersion.TLSv1_2
    context.set_ciphers(CIPHER)
    context.set_psk_server_callback(lambda identity: key if identity == IDENTITY else b"")
    return context

def uint32(value):
    return type(value) is int and 0 <= value <= 0xFFFFFFFF

def decode(line):
    if len(line) > MAX_LINE or not line.endswith(b"\n"):
        raise ValueError("invalid diagnostic frame")
    event = json.loads(line)
    if not isinstance(event, dict):
        raise ValueError("invalid diagnostic object")
    name = event.get("type")
    fields = set(event) - {"type"}
    if name == "hello" and fields == {"protocol"}:
        if type(event["protocol"]) is int and event["protocol"] == 1:
            return event
    elif name == "log" and fields == LOG_FIELDS:
        if all(uint32(event[field]) for field in fields):
            return event
    elif name == "permission" and fields == {"lease"}:
        if uint32(event["lease"]):
            return event
    elif name == "result" and fields == {"id", "status"}:
        if (uint32(event["id"]) and event["id"]
                and isinstance(event["status"], str) and event["status"] in STATUSES):
            return event
    raise ValueError("unsupported diagnostic fields")

class Commands:
    def __init__(self):
        self.lock = Lock()
        self.lease = 0
        self.pending = deque()

    def set_permission(self, lease):
        with self.lock:
            self.lease = lease
            self.pending.clear()

    def submit(self, operation):
        if operation not in OPERATIONS:
            return False
        with self.lock:
            if not self.lease or len(self.pending) >= 4:
                return False
            self.pending.append((self.lease, operation))
            return True

    def take(self):
        with self.lock:
            return self.pending.popleft() if self.pending else None

def receive(channel, log, commands, *, on_event=None, on_send=None, stop=None):
    pending = bytearray()
    greeted = False
    request_id = 0
    last_data = monotonic()
    try:
        while stop is None or not stop.is_set():
            if monotonic() - last_data >= 10:
                raise TimeoutError("diagnostic stream idle")
            command = commands.take()
            if command:
                lease, operation = command
                request_id += 1
                channel.sendall(f"run {request_id} {lease} {operation}\n".encode("ascii"))
                if on_send is not None:
                    on_send(request_id, operation)
            if not channel.pending() and not select([channel], [], [], 0.15)[0]:
                continue
            batch = channel.recv(1024)
            if not batch:
                return
            last_data = monotonic()
            pending.extend(batch)
            while (end := pending.find(b"\n")) >= 0:
                event = decode(pending[:end + 1])
                del pending[:end + 1]
                name = event["type"]
                if not greeted:
                    if name != "hello":
                        raise ValueError("missing protocol greeting")
                    greeted = True
                elif name == "hello":
                    raise ValueError("unexpected protocol greeting")
                if name == "permission":
                    commands.set_permission(event["lease"])
                if log is not None and name != "hello":
                    try:
                        print(json.dumps(event, separators=(",", ":")), file=log, flush=True)
                    except OSError as exc:
                        raise LogError("无法写入选定的 JSONL 文件") from exc
                if on_event is not None:
                    on_event(event)
            if len(pending) >= MAX_LINE:
                raise ValueError("diagnostic frame too long")
    finally:
        commands.set_permission(0)

class DebugServer:
    """A single listening run, with callbacks on the thread calling run()."""

    def __init__(self, address, port, key, *, log_path=None):
        self._endpoint = listen_address(address, port)
        if not isinstance(key, bytes) or not (len(key) == 16 or (len(key) == 6 and key.isdigit())):
            raise ValueError("请通过 pairing_key() 读取仪器的配对码")
        self._context = server_context(key)
        self._uses_code = len(key) == 6
        self._log_path = Path(log_path) if log_path is not None else None
        self._commands = Commands()
        self._stop = Event()

    @property
    def stopping(self):
        return self._stop.is_set()

    def submit(self, operation):
        """Queue a named command if the current instrument has granted permission."""
        return not self.stopping and self._commands.submit(operation)

    def stop(self):
        """Request shutdown and revoke the local command queue from any thread."""
        self._stop.set()
        self._commands.set_permission(0)

    def _handshake(self, channel, code_until):
        channel.setblocking(False)
        deadline = min(monotonic() + 5, code_until)
        while not self.stopping and monotonic() < deadline:
            try:
                channel.do_handshake()
            except ssl.SSLWantReadError:
                select([channel], [], [], 0.15)
            except ssl.SSLWantWriteError:
                select([], [channel], [], 0.15)
            else:
                channel.settimeout(2)
                return True
        return False

    def _serve(self, listener, log, on_event, on_send, on_status):
        def status(value):
            if on_status is not None and not self.stopping:
                on_status(value)

        listener.settimeout(0.2)
        code_until = monotonic() + CODE_TTL_SECONDS if self._uses_code else float("inf")
        status(Status.LISTENING)
        while not self.stopping:
            if monotonic() >= code_until:
                status(Status.CODE_EXPIRED)
                return
            try:
                connection, _ = listener.accept()
            except TimeoutError:
                continue
            with connection:
                if self.stopping:
                    return
                status(Status.PAIRING)
                try:
                    channel = self._context.wrap_socket(connection, server_side=True, do_handshake_on_connect=False)
                except OSError:
                    status(Status.PAIR_FAILED)
                    continue
                with channel:
                    try:
                        connected = self._handshake(channel, code_until)
                    except OSError:
                        connected = False
                    if not connected:
                        status(Status.PAIR_FAILED)
                        continue
                    try:
                        receive(channel, log, self._commands, on_event=on_event, on_send=on_send, stop=self._stop)
                    except (OSError, ValueError):
                        status(Status.SESSION_ERROR)
                    else:
                        status(Status.DISCONNECTED)

    def run(self, *, on_status=None, on_event=None, on_send=None):
        """Listen until stop() is called. Events contain only validated diagnostic fields."""
        if self.stopping:
            return
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as listener, ExitStack() as resources:
            try:
                listener.bind(self._endpoint)
                listener.listen(1)
            except OSError as exc:
                raise ListenError("无法监听。请检查电脑地址和端口是否可用。") from exc
            log = None
            if self._log_path is not None:
                try:
                    log = resources.enter_context(self._log_path.open("a", encoding="utf-8"))
                except OSError as exc:
                    raise LogError("无法打开选定的 JSONL 文件") from exc
            self._serve(listener, log, on_event, on_send, on_status)
